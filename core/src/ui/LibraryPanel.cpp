// @file LibraryPanel.cpp
// @brief LibraryPanel: sources and categories, search, thumbnails, click to arm, drag to drop, recently used parts.
#include "ui/LibraryPanel.h"
#include "ui/AppSettingsStore.h"
#include "ui/SheetView.h"
#include <QAction>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMimeData>
#include <QSplitter>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		QString language()
		{
			return QLocale().name().section(QLatin1Char('_'), 0, 0);
		}

		QString idText(const QUuid& id)
		{
			return id.toString(QUuid::WithoutBraces);
		}

		// The part list: a drag carries the definition id (SheetView::kDefinitionMimeType).
		class PartList : public QListWidget
		{
		public:
			using QListWidget::QListWidget;

		protected:
			QStringList mimeTypes() const override
			{
				return { QString::fromLatin1(SheetView::kDefinitionMimeType) };
			}

			QMimeData* mimeData(const QList<QListWidgetItem*>& items) const override
			{
				if (items.isEmpty())
					return nullptr;
				QMimeData* data = new QMimeData;
				const QString id = items.front()->data(LibraryPanel::kDefinitionRole).toString();
				data->setData(QString::fromLatin1(SheetView::kDefinitionMimeType), id.toUtf8());
				data->setText(id);
				return data;
			}
		};

		// Every word of `query` is in the name or category name, or is the tag letter.
		bool matches(const Definition& part, const QStringList& words, const QString& shown)
		{
			const QString name = localized(part.name, shown) + QLatin1Char(' ') + localized(part.name, QStringLiteral("en"));
			const QString category = localized(part.categoryName, shown) + QLatin1Char(' ') + localized(part.categoryName, QStringLiteral("en"));
			for (const QString& word : words)
				if (!name.contains(word, Qt::CaseInsensitive) && !category.contains(word, Qt::CaseInsensitive)
					&& part.tagLetter.compare(word, Qt::CaseInsensitive) != 0)
					return false;
			return true;
		}
	}

	LibraryPanel::LibraryPanel(ActionHub& hub, QWidget* parent)
		: QWidget(parent)
		, m_hub(hub)
	{
		setObjectName(QStringLiteral("library"));
		m_search = new QLineEdit(this);
		m_search->setObjectName(QStringLiteral("library.search"));
		m_search->setPlaceholderText(tr("Search parts (/)"));
		m_search->setClearButtonEnabled(true);

		m_tree = new QTreeWidget(this);
		m_tree->setObjectName(QStringLiteral("library.tree"));
		m_tree->setHeaderHidden(true);
		m_tree->setRootIsDecorated(true);

		m_list = new PartList(this);
		m_list->setObjectName(QStringLiteral("library.list"));
		m_list->setIconSize(QSize(kThumbnailPixels, kThumbnailPixels));
		m_list->setDragEnabled(true);
		m_list->setDragDropMode(QAbstractItemView::DragOnly);
		m_list->setDefaultDropAction(Qt::CopyAction);
		m_list->setSelectionMode(QAbstractItemView::SingleSelection);
		m_list->setUniformItemSizes(true);

		QSplitter* split = new QSplitter(Qt::Vertical, this);
		split->setChildrenCollapsible(false);
		split->addWidget(m_tree);
		split->addWidget(m_list);
		split->setStretchFactor(1, 3);
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(4, 4, 4, 4);
		layout->addWidget(m_search);
		layout->addWidget(split, 1);

		connect(m_search, &QLineEdit::textChanged, this, [this]() { applyFilter(); });
		connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this]() { applyFilter(); });
		connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { arm(item); });
		connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) { arm(item); });

		// The part shortcuts in the tooltips follow the settings (T-052).
		connect(&AppSettingsStore::instance(), &AppSettingsStore::partShortcutChanged, this, [this]() { updateTooltips(); });
		ProjectSession& session = m_hub.session();
		connect(&session, &ProjectSession::documentChanged, this, [this]() { rebuildIfPartsChanged(); });
		connect(&m_hub, &ActionHub::commandSucceeded, this, [this](const QString& id, const QVariantMap& arguments) {
			if (id != QLatin1String("edit.place"))
				return;
			const QString definition = arguments.value(QStringLiteral("definition")).toString();
			QUuid placed = QUuid::fromString(definition);
			if (placed.isNull())	// by English name (as edit.place takes it)
				for (int k = 0; k < m_list->count() && placed.isNull(); ++k)
				{
					const QUuid listed = QUuid::fromString(m_list->item(k)->data(kDefinitionRole).toString());
					const Definition* part = definitionOf(m_list->item(k)->data(kSourceRole).toInt(), listed);
					if (part && localized(part->name, QStringLiteral("en")) == definition)
						placed = listed;
				}
			if (!placed.isNull())
				notePlaced(placed);
		});

		QAction* place = m_hub.action(QStringLiteral("tool.place"));
		for (int n = 1; n <= kMaxRecent; ++n)
		{
			QAction* action = new QAction(this);
			action->setObjectName(QStringLiteral("insert.recent.%1").arg(n));
			action->setVisible(false);
			connect(action, &QAction::triggered, this, [this, action]() {
				const QString id = action->data().toString();
				if (!id.isEmpty())
					m_hub.run(QStringLiteral("tool.place"), { { "definition", id } });
			});
			if (place)
			{
				action->setEnabled(place->isEnabled());
				connect(place, &QAction::changed, action, [action, place]() { action->setEnabled(place->isEnabled()); });
			}
			m_recentActions.append(action);
		}
		refresh();
	}

	LibraryPanel::~LibraryPanel() = default;

	const Definition* LibraryPanel::definitionOf(int source, const QUuid& id) const
	{
		const CommandContext& context = m_hub.session().context();
		if (source == kProjectSource)
			return context.project.definition(id);
		if (source >= 0 && std::size_t(source) < context.libraries.size())
			return context.libraries[std::size_t(source)].definition(id);
		return nullptr;
	}

	QIcon LibraryPanel::iconOf(const Definition& definition)
	{
		auto found = m_icons.find(definition.id());
		if (found == m_icons.end())
			found = m_icons.emplace(definition.id(), PlaceTool::partIcon(definition, m_theme, 2 * kThumbnailPixels)).first;
		return found->second;
	}

	QKeySequence LibraryPanel::shortcutOf(const QUuid& id) const
	{
		// A part with an Insert action has a setting (T-052); read it, not the action, which may not have it yet.
		if (m_partActions.count(id))
			return AppSettingsStore::instance().partShortcut(id);
		const auto standard = PlaceTool::defaultPartShortcuts().find(id);
		return standard != PlaceTool::defaultPartShortcuts().end() ? standard->second : QKeySequence();
	}

	void LibraryPanel::setTheme(Theme::Kind theme)
	{
		if (theme == m_theme && !m_icons.empty())
			return;
		m_theme = theme;
		m_icons.clear();
		for (int k = 0; k < m_list->count(); ++k)
		{
			QListWidgetItem* item = m_list->item(k);
			if (const Definition* part = definitionOf(item->data(kSourceRole).toInt(), QUuid::fromString(item->data(kDefinitionRole).toString())))
				item->setIcon(iconOf(*part));
		}
		updateRecentActions();
	}

	void LibraryPanel::setPartActions(const std::vector<PlaceTool::PartAction>& actions)
	{
		const QString prefix = QStringLiteral("tool.place.");
		m_partActions.clear();
		for (const PlaceTool::PartAction& part : actions)
		{
			m_partActions[QUuid::fromString(part.action->objectName().mid(prefix.size()))] = part.action;
		}
		updateTooltips();
	}

	void LibraryPanel::focusSearch()
	{
		QWidget* dock = parentWidget();
		if (dock && dock->isHidden())
			dock->show();
		if (dock)
			dock->raise();
		m_search->setFocus(Qt::ShortcutFocusReason);
		m_search->selectAll();
	}

	void LibraryPanel::refresh()
	{
		const CommandContext& context = m_hub.session().context();
		const QString shown = language();
		m_projectParts.clear();
		for (const Definition* part : PlaceTool::sortedParts(context.project))
			m_projectParts.push_back(part->id());

		QString selectedSource;	// keeps the tree selection across the rebuild
		if (!m_tree->selectedItems().isEmpty())
			selectedSource = m_tree->selectedItems().front()->data(0, kSourceRole).toString() + QLatin1Char('/')
							 + m_tree->selectedItems().front()->data(0, kCategoryRole).toString();
		const QSignalBlocker treeBlocker(m_tree);
		m_tree->clear();
		m_list->clear();

		const auto addSource = [&](int source, const QString& title, const Project& project) {
			QTreeWidgetItem* top = new QTreeWidgetItem(m_tree, { title });
			top->setData(0, kSourceRole, source);
			top->setData(0, kCategoryRole, QString());
			std::map<QString, QTreeWidgetItem*> categories;
			for (const Definition* part : PlaceTool::sortedParts(project))
			{
				QTreeWidgetItem*& category = categories[part->category];
				if (!category)
				{
					category = new QTreeWidgetItem(top, { localized(part->categoryName, shown) });
					category->setData(0, kSourceRole, source);
					category->setData(0, kCategoryRole, part->category);
				}
				QListWidgetItem* item = new QListWidgetItem(iconOf(*part), localized(part->name, shown), m_list);
				item->setData(kDefinitionRole, idText(part->id()));
				item->setData(kSourceRole, source);
			}
			top->setExpanded(true);
		};
		if (!m_projectParts.empty())
			addSource(kProjectSource, tr("This project"), context.project);
		for (std::size_t k = 0; k < context.libraries.size(); ++k)
			addSource(int(k), k == 0 ? tr("Standard library") : tr("Library %1").arg(int(k) + 1), context.libraries[k]);

		for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
			if ((*it)->data(0, kSourceRole).toString() + QLatin1Char('/') + (*it)->data(0, kCategoryRole).toString() == selectedSource)
				(*it)->setSelected(true);
		updateTooltips();
		applyFilter();
	}

	void LibraryPanel::rebuildIfPartsChanged()
	{
		std::vector<QUuid> parts;
		for (const Definition* part : PlaceTool::sortedParts(m_hub.session().context().project))
			parts.push_back(part->id());
		if (parts != m_projectParts)
			refresh();
	}

	void LibraryPanel::applyFilter()
	{
		const QString shown = language();
		const QStringList words = m_search->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
		const QTreeWidgetItem* selected = m_tree->selectedItems().isEmpty() ? nullptr : m_tree->selectedItems().front();
		std::set<QUuid> inLibraries;
		for (const Project& library : m_hub.session().context().libraries)
			for (const auto& entry : library.definitions())
				inLibraries.insert(entry.first);

		std::set<std::pair<int, QString>> shownCategories;	// (source, category) with a matching part
		for (int k = 0; k < m_list->count(); ++k)
		{
			QListWidgetItem* item = m_list->item(k);
			const int source = item->data(kSourceRole).toInt();
			const QUuid id = QUuid::fromString(item->data(kDefinitionRole).toString());
			const Definition* part = definitionOf(source, id);
			const bool found = part && matches(*part, words, shown);
			if (found)
				shownCategories.insert({ source, part->category });
			bool visible = found;
			if (selected)
				visible = visible && source == selected->data(0, kSourceRole).toInt()
						  && (selected->data(0, kCategoryRole).toString().isEmpty() || part->category == selected->data(0, kCategoryRole).toString());
			else if (source == kProjectSource)
				visible = visible && !inLibraries.count(id);
			item->setHidden(!visible);
		}
		for (int t = 0; t < m_tree->topLevelItemCount(); ++t)
		{
			QTreeWidgetItem* top = m_tree->topLevelItem(t);
			bool any = false;
			for (int c = 0; c < top->childCount(); ++c)
			{
				QTreeWidgetItem* category = top->child(c);
				// The selected item stays, so the search does not drop the selection.
				const bool has = category == selected
								 || shownCategories.count({ category->data(0, kSourceRole).toInt(), category->data(0, kCategoryRole).toString() }) > 0;
				category->setHidden(!has);
				any = any || has;
			}
			top->setHidden(!any && top != selected);
		}
	}

	void LibraryPanel::updateTooltips()
	{
		for (int k = 0; k < m_list->count(); ++k)
		{
			QListWidgetItem* item = m_list->item(k);
			const QKeySequence key = shortcutOf(QUuid::fromString(item->data(kDefinitionRole).toString()));
			item->setToolTip(key.isEmpty() ? tr("%1: click or drag onto the sheet").arg(item->text())
										   : tr("%1 (%2): click or drag onto the sheet").arg(item->text(), key.toString(QKeySequence::NativeText)));
			item->setStatusTip(item->toolTip());
		}
	}

	void LibraryPanel::arm(QListWidgetItem* item)
	{
		if (!item || !m_hub.isEnabled(QStringLiteral("tool.place")))
			return;
		m_hub.run(QStringLiteral("tool.place"), { { "definition", item->data(kDefinitionRole).toString() } });
	}

	void LibraryPanel::notePlaced(const QUuid& definition)
	{
		m_recent.removeAll(definition);
		m_recent.prepend(definition);
		while (m_recent.size() > kMaxRecent)
			m_recent.removeLast();
		updateRecentActions();
		emit recentChanged();
	}

	void LibraryPanel::updateRecentActions()
	{
		const CommandContext& context = m_hub.session().context();
		const QString shown = language();
		for (int n = 0; n < m_recentActions.size(); ++n)
		{
			QAction* action = m_recentActions[n];
			const Definition* part = nullptr;
			if (n < m_recent.size())
			{
				for (const Project& library : context.libraries)
					if (!part)
						part = library.definition(m_recent[n]);
				if (!part)
					part = context.project.definition(m_recent[n]);
			}
			action->setVisible(part != nullptr);
			action->setData(part ? idText(part->id()) : QString());
			if (!part)
				continue;
			action->setText(localized(part->name, shown));
			action->setIcon(PlaceTool::partIcon(*part, m_theme));
			action->setToolTip(tr("Place: %1").arg(action->text()));
			action->setStatusTip(action->toolTip());
		}
	}
}

// @file LibraryPanel.cpp
// @brief LibraryPanel: sources and categories, search, thumbnails, click to arm, drag to drop, recently used parts.
#include "ui/LibraryPanel.h"
#include "file/ProjectFile.h"
#include "model/Keys.h"
#include "ui/AppSettingsStore.h"
#include "ui/MessagesPanel.h"
#include "ui/SheetView.h"
#include "ui/Translations.h"
#include <QAction>
#include <QDir>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QSplitter>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <algorithm>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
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

		// The category of a list entry: a part's own; the project's blocks have one of their own (T-070).
		const QString kBlockCategory = QStringLiteral("@blocks");

		QString categoryOf(const Definition& definition)
		{
			return definition.kind() == Definition::Kind::Block ? kBlockCategory : definition.category;
		}

		QString categoryName(const Definition& definition, const QString& language)
		{
			if (definition.kind() == Definition::Kind::Block)
				return language == QLatin1String("en") ? QStringLiteral("Blocks") : LibraryPanel::tr("Blocks");
			return localized(definition.categoryName, language);
		}

		// The entries of a source: its parts (Insert-tab order); for the project and the user libraries also its blocks
		// except the root, by name. A user library lists only what it offers (`offeredOnly`: no definition with an origin).
		std::vector<const Definition*> entriesOf(const Project& project, bool withBlocks, bool offeredOnly = false)
		{
			std::vector<const Definition*> entries = PlaceTool::sortedParts(project);
			if (offeredOnly)
				entries.erase(std::remove_if(entries.begin(), entries.end(), [](const Definition* part) { return part->readOnly(); }), entries.end());
			if (!withBlocks)
				return entries;
			std::vector<const Definition*> blocks;
			for (const auto& entry : project.definitions())
				if (entry.second.kind() == Definition::Kind::Block && entry.first != project.root && !(offeredOnly && entry.second.readOnly()))
					blocks.push_back(&entry.second);
			const QString shown = uiLanguage();
			std::stable_sort(blocks.begin(), blocks.end(),
							 [&shown](const Definition* a, const Definition* b) { return localized(a->name, shown) < localized(b->name, shown); });
			entries.insert(entries.end(), blocks.begin(), blocks.end());
			return entries;
		}

		// Every word of `query` is in the name or category name, or is the tag letter.
		bool matches(const Definition& part, const QStringList& words, const QString& shown)
		{
			const QString name = localized(part.name, shown) + QLatin1Char(' ') + localized(part.name, QStringLiteral("en"));
			const QString category = categoryName(part, shown) + QLatin1Char(' ') + categoryName(part, QStringLiteral("en"));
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
		// Edit Symbol and Edit Copy (T-118).
		m_list->setContextMenuPolicy(Qt::CustomContextMenu);
		connect(m_list, &QListWidget::customContextMenuRequested, this, [this](const QPoint& at) {
			QMenu* menu = contextMenu(m_list->itemAt(at));
			menu->setAttribute(Qt::WA_DeleteOnClose);
			menu->popup(m_list->viewport()->mapToGlobal(at));
		});

		// The part shortcuts in the tooltips follow the settings (T-052).
		connect(&AppSettingsStore::instance(), &AppSettingsStore::partShortcutChanged, this, [this]() { updateTooltips(); });
		ProjectSession& session = m_hub.session();
		connect(&session, &ProjectSession::documentChanged, this, [this](const QList<QUuid>& definitions) {
			// A changed block draws its thumbnail again (its ports and appearance may have changed); so does a fan-out
			// part regenerated by bus.edit (T-081: same id, new name and pins).
			bool blockChanged = false;
			for (const QUuid& id : definitions)
				if (const Definition* changed = m_hub.session().context().project.definition(id);
					changed && (changed->kind() == Definition::Kind::Block || changed->behaviour == Keys::kFanOut))
					blockChanged = m_icons.erase(id) > 0 || blockChanged;
			if (blockChanged)
				refresh();
			else
				rebuildIfPartsChanged();
		});
		connect(&AppSettingsStore::instance(), &AppSettingsStore::libraryFoldersChanged, this, [this]() { reloadLibraries(); });
		connect(&m_hub, &ActionHub::commandSucceeded, this, [this](const QString& id, const QVariantMap& arguments) {
			if (id == QLatin1String("library.export"))	// the file may be in a library folder
				reloadLibraries();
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
		m_builtInLibraries = session.context().libraries.size();
		reloadLibraries();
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

	const Project* LibraryPanel::projectOf(int source) const
	{
		const CommandContext& context = m_hub.session().context();
		if (source == kProjectSource)
			return &context.project;
		if (source >= 0 && std::size_t(source) < context.libraries.size())
			return &context.libraries[std::size_t(source)];
		return nullptr;
	}

	QIcon LibraryPanel::iconOf(const Definition& definition, const Project* source)
	{
		auto found = m_icons.find(definition.id());
		if (found == m_icons.end())
		{
			// A block's source supplies the Port parts its pins come from.
			const Project* ports = definition.kind() == Definition::Kind::Block ? source : nullptr;
			found = m_icons.emplace(definition.id(), PlaceTool::partIcon(definition, m_theme, 2 * kThumbnailPixels, ports)).first;
		}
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
			const int source = item->data(kSourceRole).toInt();
			if (const Definition* part = definitionOf(source, QUuid::fromString(item->data(kDefinitionRole).toString())))
				item->setIcon(iconOf(*part, projectOf(source)));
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
		const QString shown = uiLanguage();
		m_projectParts.clear();
		for (const Definition* part : entriesOf(context.project, true))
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
			const QString file = libraryFile(source);
			top->setToolTip(0, QDir::toNativeSeparators(file));
			std::map<QString, QTreeWidgetItem*> categories;
			for (const Definition* part : entriesOf(project, source == kProjectSource || !file.isEmpty(), !file.isEmpty()))
			{
				QTreeWidgetItem*& category = categories[categoryOf(*part)];
				if (!category)
				{
					category = new QTreeWidgetItem(top, { categoryName(*part, shown) });
					category->setData(0, kSourceRole, source);
					category->setData(0, kCategoryRole, categoryOf(*part));
				}
				QListWidgetItem* item = new QListWidgetItem(iconOf(*part, &project), localized(part->name, shown), m_list);
				item->setData(kDefinitionRole, idText(part->id()));
				item->setData(kSourceRole, source);
			}
			top->setExpanded(true);
		};
		if (!m_projectParts.empty())
			addSource(kProjectSource, tr("This project"), context.project);
		for (std::size_t k = 0; k < context.libraries.size(); ++k)
		{
			const Project& library = context.libraries[k];
			QString title = k == 0 ? tr("Standard library") : tr("Library %1").arg(int(k) + 1);
			if (k >= m_builtInLibraries && !library.properties.title.isEmpty())
				title = library.properties.title;
			addSource(int(k), title, library);
		}

		for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
			if ((*it)->data(0, kSourceRole).toString() + QLatin1Char('/') + (*it)->data(0, kCategoryRole).toString() == selectedSource)
				(*it)->setSelected(true);
		updateTooltips();
		applyFilter();
	}

	void LibraryPanel::reloadLibraries()
	{
		ProjectSession& session = m_hub.session();
		const std::vector<Project>& current = session.context().libraries;
		std::vector<Project> libraries(current.begin(), current.begin() + std::ptrdiff_t(std::min(m_builtInLibraries, current.size())));
		m_libraryFiles.clear();
		m_unreadable.clear();
		std::set<QString> loaded;
		std::set<QString> unreadable;	// file and reason of each file that failed, to report each once
		std::vector<Diagnostic> fresh;
		for (const QString& folder : AppSettingsStore::instance().libraryFolders())
			for (const QFileInfo& file : QDir(folder).entryInfoList({ QStringLiteral("*.csim") }, QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase))
			{
				const QString path = file.canonicalFilePath();
				if (path.isEmpty() || !loaded.insert(path.toLower()).second)
					continue;
				Project library;
				Diagnostic problem;
				if (!loadLibrary(path, library, problem))
				{
					const Diagnostic diagnostic = unreadableLibrary(path, problem);
					const QString key = diagnostic.arguments.join(QLatin1Char('\n'));
					unreadable.insert(key);
					if (m_reported.count(key) == 0)
						fresh.push_back(diagnostic);
					m_unreadable.push_back(diagnostic);
					continue;
				}
				libraries.push_back(std::move(library));
				m_libraryFiles.append(path);
			}
		m_reported = std::move(unreadable);
		session.setLibraries(std::move(libraries));
		m_icons.clear();	// a library block may have changed with its file
		refresh();
		if (!fresh.empty())
			emit librariesUnreadable(fresh);
	}

	Diagnostic LibraryPanel::unreadableLibrary(const QString& file, const Diagnostic& problem)
	{
		return { Diagnostic::Severity::Warning, QStringLiteral("library.unreadable"),
				 { QDir::toNativeSeparators(file), MessagesPanel::messageText(problem, false) }, {}, Diagnostic::Source::File };
	}

	QString LibraryPanel::libraryFile(int source) const
	{
		const qsizetype index = qsizetype(source) - qsizetype(m_builtInLibraries);
		return source >= 0 && index >= 0 && index < m_libraryFiles.size() ? m_libraryFiles[index] : QString();
	}

	void LibraryPanel::rebuildIfPartsChanged()
	{
		std::vector<QUuid> parts;
		for (const Definition* part : entriesOf(m_hub.session().context().project, true))
			parts.push_back(part->id());
		if (parts != m_projectParts)
			refresh();
	}

	void LibraryPanel::applyFilter()
	{
		const QString shown = uiLanguage();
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
				shownCategories.insert({ source, categoryOf(*part) });
			bool visible = found;
			if (selected)
				visible = visible && source == selected->data(0, kSourceRole).toInt()
						  && (selected->data(0, kCategoryRole).toString().isEmpty() || categoryOf(*part) == selected->data(0, kCategoryRole).toString());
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

	QMenu* LibraryPanel::contextMenu(QListWidgetItem* item)
	{
		QMenu* menu = new QMenu(this);
		menu->setObjectName(QStringLiteral("library.menu"));
		const int source = item ? item->data(kSourceRole).toInt() : kProjectSource;
		const QString id = item ? item->data(kDefinitionRole).toString() : QString();
		const Definition* definition = item ? definitionOf(source, QUuid::fromString(id)) : nullptr;
		const bool part = definition && definition->kind() == Definition::Kind::Part;
		const QString symbolEditor = QStringLiteral("view.symbolEditor");

		QAction* editSymbol = menu->addAction(tr("Edit Symbol"));
		editSymbol->setObjectName(QStringLiteral("library.menu.editSymbol"));
		editSymbol->setEnabled(part && source == kProjectSource && !definition->readOnly() && m_hub.isEnabled(symbolEditor));
		connect(editSymbol, &QAction::triggered, this, [this, id, symbolEditor]() { m_hub.run(symbolEditor, { { QStringLiteral("definition"), id } }); });

		// A copy in the project (part.new {from}, named "<name> (copy)" in English), opened in the symbol editor.
		QAction* editCopy = menu->addAction(tr("Edit Copy"));
		editCopy->setObjectName(QStringLiteral("library.menu.editCopy"));
		editCopy->setEnabled(part && m_hub.isEnabled(QStringLiteral("part.new")) && m_hub.isEnabled(symbolEditor));
		const QString name = part ? localized(definition->name, QStringLiteral("en")) + QStringLiteral(" (copy)") : QString();
		connect(editCopy, &QAction::triggered, this, [this, id, name, symbolEditor]() {
			const CommandResult made = m_hub.run(QStringLiteral("part.new"), { { QStringLiteral("name"), name }, { QStringLiteral("from"), id } });
			if (made.ok)
				m_hub.run(symbolEditor, { { QStringLiteral("definition"), made.data.toString() } });
		});
		return menu;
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
		const QString shown = uiLanguage();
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
			action->setIcon(PlaceTool::partIcon(*part, m_theme, PlaceTool::kThumbnailPixels, part->kind() == Definition::Kind::Block ? &context.project : nullptr));
			action->setToolTip(tr("Place: %1").arg(action->text()));
			action->setStatusTip(action->toolTip());
		}
	}
}

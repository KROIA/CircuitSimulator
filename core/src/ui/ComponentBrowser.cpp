// @file ComponentBrowser.cpp
// @brief ComponentBrowser: groups by domain and source, category and subcategory sections, tile grids, filter, click to
// arm, drag to drop, user libraries, recently used parts.
#include "ui/ComponentBrowser.h"
#include "file/ProjectFile.h"
#include "model/Keys.h"
#include "ui/AppSettingsStore.h"
#include "ui/MessagesPanel.h"
#include "ui/SheetView.h"
#include "ui/Translations.h"
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDrag>
#include <QEvent>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>
#include <memory>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kIndent = 8;		// left indent of a group's and a category's content
		constexpr int kSpacing = 2;		// between tiles
		constexpr int kMargin = 4;		// around the content

		// Blocks share the category of the Port parts (the standard library's "blocks", named Blocks), so a library or
		// project with both shows one Blocks header with the subcategories Ports and Blocks (I-029), not two.
		const QString kBlockCategory = QStringLiteral("blocks");
		const QString kOtherCategory = QStringLiteral("@other");

		QString idText(const QUuid& id)
		{
			return id.toString(QUuid::WithoutBraces);
		}

		// The domains in the order of their groups; others follow by key.
		struct DomainName
		{
			const char* key;
			const char* title;
		};
		const DomainName kDomains[] = {
			{ "electrical", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Electrical") },
			{ "electronics", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Electronics") },
			{ "logic", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Logic") },
			{ "pneumatic", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Pneumatics") },
			{ "hydraulic", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Hydraulics") },
			{ "mechanical", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Mechanics") },
		};

		int domainRank(const QString& domain)
		{
			for (int k = 0; k < int(std::size(kDomains)); ++k)
				if (domain == QLatin1String(kDomains[k].key))
					return k;
			return int(std::size(kDomains));
		}

		QString domainTitle(const QString& domain)
		{
			for (const DomainName& name : kDomains)
				if (domain == QLatin1String(name.key))
					return ComponentBrowser::tr(name.title);
			return domain.isEmpty() ? domain : domain.left(1).toUpper() + domain.mid(1);
		}

		// A part's domain: the first pin domain other than electrical, else electrical; a Port's from its parameter.
		QString domainOf(const Project& project, const Definition& part)
		{
			if (part.behaviour == Keys::kPort)
				if (const ParameterDecl* domain = part.parameter(Keys::kDomain))
					if (const QString* value = std::get_if<QString>(&domain->defaultValue); value && !value->isEmpty())
						return *value;
			for (const PinDecl& pin : pinsOf(project, part))
				if (pin.domain != Keys::kElectrical && !pin.domain.isEmpty())
					return pin.domain;
			return Keys::kElectrical;
		}

		// The derived second level (the parts carry none): key and English name (translated in context ComponentBrowser).
		struct Subcategory
		{
			const char* key;
			const char* name;
		};

		Subcategory subcategoryOf(const Project& project, const Definition& part)
		{
			if (part.kind() == Definition::Kind::Block)
				return { "blocks", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Blocks") };
			const QString& behaviour = part.behaviour;
			const bool multiPole = pinsOf(project, part).size() > 2;
			if (behaviour == Keys::kPort)
				return { "ports", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Ports") };
			if (behaviour == QLatin1String("Source"))
				return { "supplies", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Supplies") };
			if (behaviour == QLatin1String("Earth"))
				return { "earthing", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Earthing") };
			if (behaviour == QLatin1String("Transformer"))
				return { "transformers", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Transformers") };
			if (behaviour == QLatin1String("Contact"))
			{
				if (!part.drives.isEmpty())	// operated by hand
					return multiPole ? Subcategory{ "multiPoleSwitches", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Multi-pole switches") }
									 : Subcategory{ "pushbuttonsSwitches", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Pushbuttons and switches") };
				return multiPole ? Subcategory{ "mainContacts", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Main contacts") }
								 : Subcategory{ "auxContacts", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Auxiliary contacts") };
			}
			if (behaviour == QLatin1String("Coil"))
			{
				const ParameterDecl* timing = part.parameter(QStringLiteral("timing"));
				const QString* value = timing ? std::get_if<QString>(&timing->defaultValue) : nullptr;
				if (value && !value->isEmpty() && *value != QLatin1String("none"))
					return { "timers", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Timing relays") };
				return { "coils", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Coils") };
			}
			if (behaviour == QLatin1String("Motor3") || (behaviour == QLatin1String("Load") && part.tagLetter == QLatin1String("M")))
				return { "motors", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Motors") };
			if (behaviour == QLatin1String("Load"))
				return part.tagLetter == QLatin1String("P") ? Subcategory{ "indicators", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Indicators") }
															: Subcategory{ "loads", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Loads") };
			return { "other", QT_TRANSLATE_NOOP("CircuitSimulator::ComponentBrowser", "Other") };
		}

		QString subcategoryName(const Project& project, const Definition& part, const QString& language)
		{
			const char* name = subcategoryOf(project, part).name;
			return language == QLatin1String("en") ? QString::fromLatin1(name) : ComponentBrowser::tr(name);
		}

		QString categoryOf(const Definition& definition)
		{
			if (definition.kind() == Definition::Kind::Block)
				return kBlockCategory;
			return definition.category.isEmpty() ? kOtherCategory : definition.category;
		}

		QString categoryName(const Definition& definition, const QString& language)
		{
			const bool english = language == QLatin1String("en");
			if (definition.kind() == Definition::Kind::Block)
				return english ? QStringLiteral("Blocks") : ComponentBrowser::tr("Blocks");
			const QString name = localized(definition.categoryName, language);
			if (!name.isEmpty())
				return name;
			if (!definition.category.isEmpty())
				return definition.category;
			return english ? QStringLiteral("Other") : ComponentBrowser::tr("Other");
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

		// Every word of `query` is in the name, category or subcategory name, or is the tag letter.
		bool matches(const Project& project, const Definition& part, const QStringList& words, const QString& shown)
		{
			if (words.isEmpty())
				return true;
			const QString english = QStringLiteral("en");
			const QString text = localized(part.name, shown) + QLatin1Char(' ') + localized(part.name, english) + QLatin1Char(' ')
								 + categoryName(part, shown) + QLatin1Char(' ') + categoryName(part, english) + QLatin1Char(' ')
								 + subcategoryName(project, part, shown) + QLatin1Char(' ') + subcategoryName(project, part, english);
			for (const QString& word : words)
				if (!text.contains(word, Qt::CaseInsensitive) && part.tagLetter.compare(word, Qt::CaseInsensitive) != 0)
					return false;
			return true;
		}

		// What the tile of a project part shows and is filtered and sorted by, as one text: compared after an edit to tell
		// a rename (rebuild) from a symbol edit (new thumbnail only).
		QString shownOf(const Project& project, const Definition& part)
		{
			QString text;
			const auto add = [&text](const QString& field) { text += field + QChar(0x1F); };
			const auto addText = [&add](const LocalizedText& localizedText) {
				for (const auto& [language, value] : localizedText)
					add(language + QLatin1Char('=') + value);
				add(QString());
			};
			addText(part.name);
			addText(part.description);
			addText(part.categoryName);
			add(part.category);
			add(part.tagLetter);
			add(QString::fromLatin1(subcategoryOf(project, part).key));
			return text;
		}

		// The short name of a tile: up to two lines of `width`, the second elided.
		QString twoLines(const QString& text, const QFontMetrics& metrics, int width)
		{
			const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
			QString first;
			qsizetype used = 0;
			for (; used < words.size(); ++used)
			{
				const QString candidate = first.isEmpty() ? words[used] : first + QLatin1Char(' ') + words[used];
				if (!first.isEmpty() && metrics.horizontalAdvance(candidate) > width)
					break;
				first = candidate;
			}
			first = metrics.elidedText(first, Qt::ElideRight, width);
			const QString rest = words.mid(used).join(QLatin1Char(' '));
			QString shown = rest.isEmpty() ? first : first + QLatin1Char('\n') + metrics.elidedText(rest, Qt::ElideRight, width);
			return shown.replace(QLatin1Char('&'), QStringLiteral("&&"));
		}

		// A tile: icon above the short name; a drag carries the definition; a double click calls `onDoubleClick`.
		class PartTile : public QToolButton
		{
		public:
			PartTile(const QString& definition, const QString& name, QWidget* parent)
				: QToolButton(parent)
				, m_definition(definition)
				, m_name(name)
			{
				setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
				setAutoRaise(true);
				setIconSize(QSize(ComponentBrowser::kThumbnailPixels, ComponentBrowser::kThumbnailPixels));
				setFixedHeight(ComponentBrowser::kThumbnailPixels + 2 * fontMetrics().lineSpacing() + 14);
				setContextMenuPolicy(Qt::CustomContextMenu);
				updateText();
			}

			std::function<void()> onDoubleClick;

		protected:
			void mousePressEvent(QMouseEvent* event) override
			{
				if (event->button() == Qt::LeftButton)
					m_pressAt = event->position().toPoint();
				QToolButton::mousePressEvent(event);
			}

			void mouseMoveEvent(QMouseEvent* event) override
			{
				if ((event->buttons() & Qt::LeftButton) && (event->position().toPoint() - m_pressAt).manhattanLength() >= QApplication::startDragDistance())
				{
					setDown(false);	// no click after the drag
					QDrag* drag = new QDrag(this);
					drag->setMimeData(ComponentBrowser::dragData(m_definition));
					drag->setPixmap(icon().pixmap(iconSize()));
					drag->setHotSpot(QPoint(iconSize().width() / 2, iconSize().height() / 2));
					drag->exec(Qt::CopyAction);
					return;
				}
				QToolButton::mouseMoveEvent(event);
			}

			void mouseDoubleClickEvent(QMouseEvent* event) override
			{
				if (event->button() == Qt::LeftButton && onDoubleClick)
				{
					onDoubleClick();
					return;
				}
				QToolButton::mouseDoubleClickEvent(event);
			}

			void resizeEvent(QResizeEvent* event) override
			{
				QToolButton::resizeEvent(event);
				updateText();
			}

		private:
			void updateText() { setText(twoLines(m_name, fontMetrics(), std::max(16, width() - 8))); }

			QString m_definition;
			QString m_name;
			QPoint m_pressAt;
		};
	}

	// A collapsible section: a header button (checked = open) and its body; a subcategory's body is a tile grid.
	struct ComponentBrowser::Section
	{
		QString key;
		Section* parent = nullptr;
		int level = 0;
		QWidget* widget = nullptr;
		QToolButton* header = nullptr;
		QWidget* body = nullptr;
		QVBoxLayout* sections = nullptr;	// levels 0 and 1: the child sections
		QGridLayout* grid = nullptr;		// level 2: the tiles
		std::vector<Section*> children;
		std::vector<Tile*> tiles;
		bool shown = false;	// has a tile that matches the filter
	};

	struct ComponentBrowser::Tile
	{
		QToolButton* button = nullptr;
		Section* section = nullptr;
		int source = kProjectSource;
		QString definition;
		bool matched = true;
	};

	ComponentBrowser::ComponentBrowser(ActionHub& hub, QWidget* parent)
		: QWidget(parent)
		, m_hub(hub)
	{
		setObjectName(QStringLiteral("componentBrowser"));
		m_filter = new QLineEdit(this);
		m_filter->setObjectName(QStringLiteral("componentBrowser.filter"));
		m_filter->setPlaceholderText(tr("Filter parts (/)"));
		m_filter->setClearButtonEnabled(true);

		m_scroll = new QScrollArea(this);
		m_scroll->setObjectName(QStringLiteral("componentBrowser.scroll"));
		m_scroll->setWidgetResizable(true);
		m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		m_scroll->setFrameShape(QFrame::NoFrame);
		m_scroll->viewport()->installEventFilter(this);

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
		QHBoxLayout* top = new QHBoxLayout;
		top->setContentsMargins(0, 0, 0, 0);
		top->addWidget(m_filter, 1);
		// New Part... (dialog.newPart, T-119) beside the filter, when the window has the command.
		if (QAction* newPart = m_hub.action(QStringLiteral("dialog.newPart")))
		{
			QToolButton* button = new QToolButton(this);
			button->setObjectName(QStringLiteral("componentBrowser.newPart"));
			button->setDefaultAction(newPart);
			button->setToolButtonStyle(Qt::ToolButtonIconOnly);
			button->setAutoRaise(true);
			top->addWidget(button);
		}
		layout->addLayout(top);
		layout->addWidget(m_scroll, 1);

		connect(m_filter, &QLineEdit::textChanged, this, [this]() { applyFilter(); });
		connect(m_filter, &QLineEdit::returnPressed, this, [this]() {	// Enter arms the first shown part
			for (const Tile* tile : m_tiles)
				if (tile->matched)
				{
					arm(tile->source, tile->definition);
					return;
				}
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
				for (const Tile* tile : m_tiles)
				{
					const QUuid listed = QUuid::fromString(tile->definition);
					const Definition* part = definitionOf(tile->source, listed);
					if (part && localized(part->name, QStringLiteral("en")) == definition)
					{
						placed = listed;
						break;
					}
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

	ComponentBrowser::~ComponentBrowser()
	{
		for (Section* section : m_sections)
			delete section;
		for (Tile* tile : m_tiles)
			delete tile;
	}

	const Definition* ComponentBrowser::definitionOf(int source, const QUuid& id) const
	{
		const Project* project = projectOf(source);
		return project ? project->definition(id) : nullptr;
	}

	const Project* ComponentBrowser::projectOf(int source) const
	{
		const CommandContext& context = m_hub.session().context();
		if (source == kProjectSource)
			return &context.project;
		if (source >= 0 && std::size_t(source) < context.libraries.size())
			return &context.libraries[std::size_t(source)];
		return nullptr;
	}

	QIcon ComponentBrowser::iconOf(const Definition& definition, const Project* source)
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

	QKeySequence ComponentBrowser::shortcutOf(const QUuid& id) const
	{
		// A part with an Insert action has a setting (T-052); read it, not the action, which may not have it yet.
		if (m_partActions.count(id))
			return AppSettingsStore::instance().partShortcut(id);
		const auto standard = PlaceTool::defaultPartShortcuts().find(id);
		return standard != PlaceTool::defaultPartShortcuts().end() ? standard->second : QKeySequence();
	}

	void ComponentBrowser::setTheme(Theme::Kind theme)
	{
		if (theme == m_theme && !m_icons.empty())
			return;
		m_theme = theme;
		m_icons.clear();
		for (Tile* tile : m_tiles)
			if (const Definition* part = definitionOf(tile->source, QUuid::fromString(tile->definition)))
				tile->button->setIcon(iconOf(*part, projectOf(tile->source)));
		updateRecentActions();
	}

	void ComponentBrowser::setPartActions(const std::vector<PlaceTool::PartAction>& actions)
	{
		const QString prefix = QStringLiteral("tool.place.");
		m_partActions.clear();
		for (const PlaceTool::PartAction& part : actions)
			m_partActions[QUuid::fromString(part.action->objectName().mid(prefix.size()))] = part.action;
		updateTooltips();
	}

	void ComponentBrowser::focusSearch()
	{
		QWidget* dock = parentWidget();
		if (dock && dock->isHidden())
			dock->show();
		if (dock)
			dock->raise();
		m_filter->setFocus(Qt::ShortcutFocusReason);
		m_filter->selectAll();
	}

	ComponentBrowser::Section* ComponentBrowser::addSection(const QString& key, const QString& name, const QString& title, QWidget* parent, QVBoxLayout* into,
															int level)
	{
		Section* section = new Section;
		section->key = key;
		section->level = level;
		section->widget = new QWidget(parent);
		section->widget->setObjectName(name);
		QVBoxLayout* layout = new QVBoxLayout(section->widget);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(0);
		section->header = new QToolButton(section->widget);
		section->header->setObjectName(name + QStringLiteral(".header"));
		section->header->setText(mnemonicSafe(title));	// a category or library name may hold '&' (I-026)
		section->header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		section->header->setAutoRaise(true);
		section->header->setCheckable(true);
		section->header->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		if (level == 0)
		{
			QFont bold = section->header->font();
			bold.setBold(true);
			section->header->setFont(bold);
		}
		layout->addWidget(section->header);
		section->body = new QWidget(section->widget);
		if (level < 2)
		{
			section->sections = new QVBoxLayout(section->body);
			section->sections->setContentsMargins(kIndent, 0, 0, 0);
			section->sections->setSpacing(0);
		}
		else
		{
			section->grid = new QGridLayout(section->body);
			section->grid->setContentsMargins(0, 0, 0, kSpacing);
			section->grid->setSpacing(kSpacing);
			section->grid->setAlignment(Qt::AlignLeft | Qt::AlignTop);
		}
		layout->addWidget(section->body);
		into->addWidget(section->widget);
		connect(section->header, &QToolButton::clicked, this, [this, key](bool open) { setSectionOpen(key, open); });
		m_sections.push_back(section);
		return section;
	}

	void ComponentBrowser::addTile(Section& section, const Definition& part, int source, const Project& project)
	{
		const QString id = idText(part.id());
		PartTile* button = new PartTile(id, localized(part.name, uiLanguage()), section.body);
		button->setObjectName(QStringLiteral("componentBrowser.part.") + id);
		button->setProperty("definition", id);
		button->setProperty("source", source);
		button->setProperty("name", localized(part.name, uiLanguage()));
		button->setIcon(iconOf(part, &project));
		connect(button, &QToolButton::clicked, this, [this, source, id]() { arm(source, id); });
		button->onDoubleClick = [this, source, id]() { activate(source, id); };
		connect(button, &QWidget::customContextMenuRequested, this, [this, button, source, id](const QPoint& at) {
			QMenu* menu = contextMenu(source, id);
			menu->setAttribute(Qt::WA_DeleteOnClose);
			menu->popup(button->mapToGlobal(at));
		});
		Tile* tile = new Tile;
		tile->button = button;
		tile->section = &section;
		tile->source = source;
		tile->definition = id;
		section.tiles.push_back(tile);
		m_tiles.push_back(tile);
	}

	void ComponentBrowser::refresh()
	{
		const CommandContext& context = m_hub.session().context();
		const QString shown = uiLanguage();
		m_projectParts.clear();
		for (const Definition* part : entriesOf(context.project, true))
			m_projectParts.push_back({ part->id(), part->stamp(), shownOf(context.project, *part) });

		// Groups in order, each with its entries (source, definition, project).
		struct Entry
		{
			int source;
			const Definition* definition;
			const Project* project;
		};
		struct Group
		{
			QString key;
			QString name;
			QString title;
			QString tooltip;
			std::vector<Entry> entries;
		};
		std::vector<Group> groups;
		std::map<QString, std::size_t> domains;
		for (std::size_t k = 0; k < std::min(m_builtInLibraries, context.libraries.size()); ++k)
			for (const Definition* part : entriesOf(context.libraries[k], false))
			{
				const QString domain = domainOf(context.libraries[k], *part);
				auto found = domains.find(domain);
				if (found == domains.end())
				{
					found = domains.emplace(domain, groups.size()).first;
					groups.push_back({ QStringLiteral("domain:") + domain, QStringLiteral("componentBrowser.group.") + domain, domainTitle(domain), {}, {} });
				}
				groups[found->second].entries.push_back({ int(k), part, &context.libraries[k] });
			}
		std::stable_sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) {
			const QString domainA = a.key.mid(int(qstrlen("domain:")));
			const QString domainB = b.key.mid(int(qstrlen("domain:")));
			const int rankA = domainRank(domainA);
			const int rankB = domainRank(domainB);
			return rankA != rankB ? rankA < rankB : domainA < domainB;
		});

		std::set<QUuid> inLibraries;
		for (const Project& library : context.libraries)
			for (const auto& entry : library.definitions())
				inLibraries.insert(entry.first);
		Group project{ QStringLiteral("project"), QStringLiteral("componentBrowser.group.project"), tr("This project"), {}, {} };
		for (const Definition* entry : entriesOf(context.project, true))
			if (!inLibraries.count(entry->id()))
				project.entries.push_back({ kProjectSource, entry, &context.project });
		if (!project.entries.empty())
			groups.push_back(std::move(project));
		for (std::size_t k = m_builtInLibraries; k < context.libraries.size(); ++k)
		{
			const Project& library = context.libraries[k];
			const QString file = libraryFile(int(k));
			QString title = library.properties.title.isEmpty() ? QFileInfo(file).completeBaseName() : library.properties.title;
			Group group{ QStringLiteral("library:") + file, QStringLiteral("componentBrowser.group.library.%1").arg(k - m_builtInLibraries + 1), title,
						 QDir::toNativeSeparators(file), {} };
			for (const Definition* entry : entriesOf(library, true, true))
				group.entries.push_back({ int(k), entry, &library });
			groups.push_back(std::move(group));
		}

		// Rebuild the widgets.
		const int scrolled = m_scroll->verticalScrollBar()->value();
		for (Section* section : m_sections)
			delete section;
		for (Tile* tile : m_tiles)
			delete tile;
		m_sections.clear();
		m_tiles.clear();
		// Later: a tile may be in its drag (a drop that embeds a library part rebuilds); nothing finds it by name.
		if (QWidget* old = m_scroll->takeWidget())
		{
			for (QObject* child : old->findChildren<QObject*>())
				child->setObjectName(QString());
			old->setObjectName(QString());
			old->deleteLater();
		}
		m_content = new QWidget;
		m_content->setObjectName(QStringLiteral("componentBrowser.content"));
		QVBoxLayout* content = new QVBoxLayout(m_content);
		content->setContentsMargins(0, 0, 0, 0);
		content->setSpacing(0);
		for (const Group& group : groups)
		{
			Section* top = addSection(group.key, group.name, group.title, m_content, content, 0);
			top->header->setToolTip(group.tooltip);
			std::map<QString, Section*> categories;
			std::map<QString, Section*> subcategories;
			for (const Entry& entry : group.entries)
			{
				const Definition& part = *entry.definition;
				const QString categoryKey = categoryOf(part);
				Section*& category = categories[categoryKey];
				if (!category)
				{
					category = addSection(group.key + QLatin1Char('/') + categoryKey, group.name + QLatin1Char('.') + categoryKey, categoryName(part, shown), top->body,
										  top->sections, 1);
					category->parent = top;
					top->children.push_back(category);
				}
				const QString subKey = QString::fromLatin1(subcategoryOf(*entry.project, part).key);
				Section*& sub = subcategories[categoryKey + QLatin1Char('/') + subKey];
				if (!sub)
				{
					sub = addSection(category->key + QLatin1Char('/') + subKey, category->widget->objectName() + QLatin1Char('.') + subKey,
									 subcategoryName(*entry.project, part, shown), category->body, category->sections, 2);
					sub->parent = category;
					category->children.push_back(sub);
				}
				addTile(*sub, part, entry.source, *entry.project);
			}
		}
		m_empty = new QLabel(tr("No parts match the filter."), m_content);
		m_empty->setObjectName(QStringLiteral("componentBrowser.empty"));
		m_empty->setWordWrap(true);
		m_empty->setEnabled(false);
		content->addWidget(m_empty);
		content->addStretch(1);
		m_scroll->setWidget(m_content);
		updateTooltips();
		applyFilter();
		m_scroll->verticalScrollBar()->setValue(scrolled);
		updateGeometry();	// the size hint follows the names
	}

	void ComponentBrowser::reloadLibraries()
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

	Diagnostic ComponentBrowser::unreadableLibrary(const QString& file, const Diagnostic& problem)
	{
		return { Diagnostic::Severity::Warning, QStringLiteral("library.unreadable"),
				 { QDir::toNativeSeparators(file), MessagesPanel::messageText(problem, false) }, {}, Diagnostic::Source::File };
	}

	QMimeData* ComponentBrowser::dragData(const QString& definition)
	{
		QMimeData* data = new QMimeData;
		data->setData(QString::fromLatin1(SheetView::kDefinitionMimeType), definition.toUtf8());
		data->setText(definition);
		return data;
	}

	QString ComponentBrowser::libraryFile(int source) const
	{
		const qsizetype index = qsizetype(source) - qsizetype(m_builtInLibraries);
		return source >= 0 && index >= 0 && index < m_libraryFiles.size() ? m_libraryFiles[index] : QString();
	}

	QToolButton* ComponentBrowser::tile(const QString& definition, int source) const
	{
		for (const Tile* tile : m_tiles)
			if (tile->matched && tile->definition == definition && (source == kAnySource || tile->source == source))
				return tile->button;
		return nullptr;
	}

	std::multiset<QString> ComponentBrowser::shownParts() const
	{
		std::multiset<QString> shown;
		for (const Tile* tile : m_tiles)
			if (tile->matched)
				shown.insert(tile->definition);
		return shown;
	}

	QWidget* ComponentBrowser::section(const QString& key) const
	{
		for (const Section* section : m_sections)
			if (section->key == key)
				return section->widget;
		return nullptr;
	}

	QStringList ComponentBrowser::collapsedSections() const
	{
		QStringList keys;
		for (const QString& key : m_collapsed)
			keys.append(key);
		return keys;
	}

	void ComponentBrowser::setCollapsedSections(const QStringList& keys)
	{
		m_collapsed = std::set<QString>(keys.begin(), keys.end());
		applyFilter();
	}

	void ComponentBrowser::setSectionOpen(const QString& key, bool open)
	{
		if (m_filter->text().trimmed().isEmpty())	// while filtering a header only shows or hides, nothing is kept
		{
			if (open)
				m_collapsed.erase(key);
			else
				m_collapsed.insert(key);
		}
		for (Section* section : m_sections)
			if (section->key == key)
			{
				section->header->setChecked(open);
				section->header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
				section->body->setVisible(open);
			}
	}

	bool ComponentBrowser::eventFilter(QObject* watched, QEvent* event)
	{
		if (m_scroll && watched == m_scroll->viewport() && event->type() == QEvent::Resize)
			layoutTiles();
		return QWidget::eventFilter(watched, event);
	}

	void ComponentBrowser::rebuildIfPartsChanged()
	{
		const Project& project = m_hub.session().context().project;
		const std::vector<const Definition*> parts = entriesOf(project, true);
		bool changed = parts.size() != m_projectParts.size();
		std::vector<const Definition*> edited;
		for (std::size_t k = 0; k < parts.size() && !changed; ++k)
		{
			ProjectPart& known = m_projectParts[k];
			if (parts[k]->id() != known.id)
				changed = true;
			else if (parts[k]->stamp() != known.stamp)	// edited: compare what the tile shows only then
			{
				m_icons.erase(known.id);	// the symbol or the pins may have changed
				changed = shownOf(project, *parts[k]) != known.shown;
				known.stamp = parts[k]->stamp();
				edited.push_back(parts[k]);
			}
		}
		if (changed)
		{
			refresh();
			return;
		}
		if (edited.empty())
			return;
		for (const Definition* part : edited)
			for (Tile* shown : m_tiles)	// filtered out ones too
				if (shown->source == kProjectSource && shown->definition == idText(part->id()))
					shown->button->setIcon(iconOf(*part, &project));
		updateRecentActions();
	}

	void ComponentBrowser::applyFilter()
	{
		const QString shown = uiLanguage();
		const QStringList words = m_filter->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
		bool any = false;
		for (Tile* tile : m_tiles)
		{
			const Definition* part = definitionOf(tile->source, QUuid::fromString(tile->definition));
			tile->matched = part && matches(*projectOf(tile->source), *part, words, shown);
			tile->button->setHidden(!tile->matched);
			any = any || tile->matched;
		}
		for (Section* section : m_sections)
			if (section->level == 0)
				updateSection(*section, !words.isEmpty());
		if (m_empty)
			m_empty->setVisible(!any);
		layoutTiles();
	}

	void ComponentBrowser::updateSection(Section& section, bool filtering)
	{
		section.shown = std::any_of(section.tiles.begin(), section.tiles.end(), [](const Tile* tile) { return tile->matched; });
		for (Section* child : section.children)
		{
			updateSection(*child, filtering);
			section.shown = section.shown || child->shown;
		}
		const bool open = filtering || !m_collapsed.count(section.key);
		section.widget->setHidden(!section.shown);
		section.header->setChecked(open);
		section.header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
		section.body->setVisible(open);
	}

	void ComponentBrowser::layoutTiles()
	{
		const int width = m_scroll->viewport()->width();
		m_columns = width >= viewportWidthFor(4) ? 4 : 3;
		// The grids sit two indents in; the tiles share the rest.
		const int available = width - 2 * kIndent;
		const int tileWidth = std::max(32, (available - (m_columns - 1) * kSpacing) / m_columns);
		for (Section* section : m_sections)
		{
			if (!section->grid)
				continue;
			while (section->grid->count() > 0)
				delete section->grid->takeAt(0);
			int index = 0;
			for (Tile* tile : section->tiles)
			{
				tile->button->setFixedWidth(tileWidth);
				if (!tile->matched)
					continue;
				section->grid->addWidget(tile->button, index / m_columns, index % m_columns);
				++index;
			}
		}
	}

	int ComponentBrowser::readableTileWidth() const
	{
		// A tile shows its name in two lines of (tile width - 8), see PartTile::updateText. The narrowest lines of a
		// name: the best split into a first and a second line.
		const QFontMetrics metrics = fontMetrics();
		const int maxLine = kMaxTileTextChars * metrics.averageCharWidth();
		int widest = 0;
		for (const Tile* tile : m_tiles)
		{
			const QStringList words = tile->button->property("name").toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
			int best = words.isEmpty() ? 0 : maxLine;
			for (qsizetype split = 1; split <= words.size(); ++split)
			{
				const int first = metrics.horizontalAdvance(words.mid(0, split).join(QLatin1Char(' ')));
				const int second = metrics.horizontalAdvance(words.mid(split).join(QLatin1Char(' ')));
				best = std::min(best, std::max(first, second));
			}
			widest = std::max(widest, best);
		}
		return std::max(int(kMinTilePixels), widest + 8);
	}

	int ComponentBrowser::viewportWidthFor(int columns) const
	{
		// As layoutTiles: the grids sit two indents in, kSpacing between the tiles.
		return columns * readableTileWidth() + (columns - 1) * kSpacing + 2 * kIndent;
	}

	QSize ComponentBrowser::sizeHint() const
	{
		const QMargins margins = layout()->contentsMargins();
		const int scrollBar = style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, m_scroll->verticalScrollBar());
		return QSize(viewportWidthFor(3) + scrollBar + 2 * m_scroll->frameWidth() + margins.left() + margins.right(), QWidget::sizeHint().height());
	}

	void ComponentBrowser::updateTooltips()
	{
		const QString shown = uiLanguage();
		for (Tile* tile : m_tiles)
		{
			const Definition* part = definitionOf(tile->source, QUuid::fromString(tile->definition));
			if (!part)
				continue;
			const QString name = localized(part->name, shown);
			const QKeySequence key = shortcutOf(part->id());
			QStringList lines{ key.isEmpty() ? name : tr("%1 (%2)").arg(name, key.toString(QKeySequence::NativeText)) };
			const QString description = localized(part->description, shown);
			if (!description.isEmpty())
				lines.append(description);
			lines.append(tr("Click or drag onto the sheet."));
			tile->button->setToolTip(lines.join(QLatin1Char('\n')));
			tile->button->setStatusTip(lines.front());
		}
	}

	void ComponentBrowser::arm(int source, const QString& definition)
	{
		CS_UNUSED(source);
		if (!m_hub.isEnabled(QStringLiteral("tool.place")))
			return;
		m_hub.run(QStringLiteral("tool.place"), { { "definition", definition } });
	}

	void ComponentBrowser::activate(int source, const QString& definition)
	{
		std::unique_ptr<QMenu> menu(contextMenu(source, definition));
		QAction* editSymbol = menu->findChild<QAction*>(QStringLiteral("library.menu.editSymbol"));
		if (editSymbol && editSymbol->isEnabled())
			editSymbol->trigger();
	}

	QMenu* ComponentBrowser::contextMenu(int source, const QString& id)
	{
		QMenu* menu = new QMenu(this);
		menu->setObjectName(QStringLiteral("library.menu"));
		const Definition* definition = definitionOf(source, QUuid::fromString(id));
		const bool part = definition && definition->kind() == Definition::Kind::Part;
		const QString symbolEditor = QStringLiteral("view.symbolEditor");

		// A project part, or a project block below the root (its own symbol, T-119) where view.symbolEditor takes blocks;
		// where it does not, a block has no Edit Symbol entry.
		const bool block = definition && definition->kind() == Definition::Kind::Block && definition->id() != m_hub.session().context().project.root;
		// Its own description says so (T-119: "... of a part or block of the project ...").
		const CommandInfo* editorInfo = m_hub.session().registry().info(symbolEditor);
		const bool editorTakesBlocks = editorInfo && editorInfo->description.contains(QLatin1String("block"), Qt::CaseInsensitive);
		if (!block || editorTakesBlocks)
		{
			QAction* editSymbol = menu->addAction(tr("Edit Symbol"));
			editSymbol->setObjectName(QStringLiteral("library.menu.editSymbol"));
			editSymbol->setEnabled((part || block) && source == kProjectSource && !definition->readOnly() && m_hub.isEnabled(symbolEditor));
			connect(editSymbol, &QAction::triggered, this, [this, id, symbolEditor]() { m_hub.run(symbolEditor, { { QStringLiteral("definition"), id } }); });
		}

		// A copy in the project (part.new {from}, named "<name> (copy)" in English), opened in the symbol editor.
		QAction* editCopy = menu->addAction(tr("Edit Copy"));
		editCopy->setObjectName(QStringLiteral("library.menu.editCopy"));
		editCopy->setEnabled(part && m_hub.isEnabled(QStringLiteral("part.new")) && m_hub.isEnabled(symbolEditor));
		const QString name = part ? localized(definition->name, QStringLiteral("en")) + QStringLiteral(" (copy)") : QString();
		connect(editCopy, &QAction::triggered, this, [this, id, name, symbolEditor]() {
			const CommandResult made = m_hub.run(QStringLiteral("part.new"), { { QStringLiteral("name"), name }, { QStringLiteral("from"), id } });
			if (made.ok)
				m_hub.run(symbolEditor, { { QStringLiteral("definition"), made.data.toString() }, { QStringLiteral("created"), true } });	// T-144
		});

		// New Part... (dialog.newPart, T-119), when the window has the command.
		if (m_hub.session().registry().info(QStringLiteral("dialog.newPart")))
		{
			menu->addSeparator();
			QAction* newPart = menu->addAction(tr("New Part..."));
			newPart->setObjectName(QStringLiteral("library.menu.newPart"));
			newPart->setEnabled(m_hub.isEnabled(QStringLiteral("dialog.newPart")));
			connect(newPart, &QAction::triggered, this, [this]() { m_hub.run(QStringLiteral("dialog.newPart")); });
		}
		return menu;
	}

	void ComponentBrowser::notePlaced(const QUuid& definition)
	{
		m_recent.removeAll(definition);
		m_recent.prepend(definition);
		while (m_recent.size() > kMaxRecent)
			m_recent.removeLast();
		updateRecentActions();
		emit recentChanged();
	}

	void ComponentBrowser::updateRecentActions()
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
			action->setText(mnemonicSafe(localized(part->name, shown)));
			action->setIcon(PlaceTool::partIcon(*part, m_theme, PlaceTool::kThumbnailPixels, part->kind() == Definition::Kind::Block ? &context.project : nullptr));
			action->setToolTip(tr("Place: %1").arg(localized(part->name, shown)));
			action->setStatusTip(action->toolTip());
		}
	}
}

// @file CentreViews.cpp
// @brief CentreViews: the sheet views and editor tabs of the centre, their commands and the open tabs per project.
#include "ui/CentreViews.h"
#include "commands/ProjectSession.h"
#include "ui/ActionHub.h"
#include "ui/AppearanceEditor.h"
#include "ui/AppSettingsStore.h"
#include "ui/CentreArea.h"
#include "ui/SheetView.h"
#include "ui/SymbolEditor.h"
#include "ui/SymbolEditors.h"
#include "ui/Translations.h"
#include <QTabWidget>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

		QString iconPath(const char* id)
		{
			return QStringLiteral(":/icons/commands/") + QString::fromLatin1(id) + QStringLiteral(".svg");
		}

		CommandResult success()
		{
			return CommandResult();
		}
	}

	CentreViews::CentreViews(ProjectSession& session, CentreArea& centre)
		: m_session(session)
		, m_centre(centre)
	{
		connect(&m_centre, &CentreArea::pageActivated, this, [this](QWidget* page) {
			setActivePage(page);	// the Properties dock follows (T-143)
			if (SheetView* view = qobject_cast<SheetView*>(page))
				setCurrentView(view);
			else if (SymbolEditor* editor = qobject_cast<SymbolEditor*>(page))
				editor->canvas().setFocus(Qt::OtherFocusReason);	// shows the Symbol ribbon tab
		});
		connect(&m_centre, &CentreArea::closeRequested, this, [this](QWidget* page) { closePage(page); });
		connect(&m_centre, &CentreArea::splitRequested, this, [this](QWidget* page, Qt::Orientation orientation) { splitPage(page, orientation); });
	}

	CentreViews::~CentreViews() = default;

	void CentreViews::addCommands(CommandRegistry& registry, std::function<CentreViews*()> views)
	{
		const unsigned anyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;
		// Sheet tabs (T-065).
		registry.add({ QStringLiteral("view.split"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the current sheet in a second view beside the current one.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Split")), {}, iconPath("view.split") },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [views](CommandContext&, const QVariantMap&) {
						 views()->splitPage(views()->m_view, Qt::Horizontal);
						 return success();
					 });
		registry.add({ QStringLiteral("view.splitDown"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the current sheet in a second view below the current one.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Split Down")), {}, iconPath("view.splitDown") },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [views](CommandContext&, const QVariantMap&) {
						 views()->splitPage(views()->m_view, Qt::Vertical);
						 return success();
					 });
		registry.add({ QStringLiteral("view.closeTab"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Closes the current sheet tab; the last one stays.")), {}, anyMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Close Tab")), QKeySequence(Qt::CTRL | Qt::Key_F4), iconPath("view.closeTab") },
					 [views](const CommandContext&) { return views()->m_views.size() > 1; },
					 [views](CommandContext&, const QVariantMap&) {
						 views()->closeView(views()->m_view);
						 return success();
					 });
		// Open in New Tab (T-145): edit mode only; while simulating a block is entered in the view itself.
		registry.add({ QStringLiteral("view.openInNewTab"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the block of a block instance in a tab of its own, or shows the tab that shows that block already.")),
					   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("block instance id on the current sheet; default: the only selected instance") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Open in New Tab")), {}, {} },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [views](CommandContext& context, const QVariantMap& args) {
						 CentreViews* centre = views();
						 Id instance = Id(args.value(QStringLiteral("instance")).toULongLong());
						 if (!args.contains(QStringLiteral("instance")) && context.selection.size() == 1)
							 instance = context.selection.front();
						 const std::optional<SheetView::Place> place = centre->m_view->instancePlace(instance);
						 CommandResult refused;
						 refused.ok = false;
						 if (!place)
						 {
							 refused.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.notBlock"), { QStringLiteral("#%1").arg(instance) }, {}, Diagnostic::Source::Command });
							 return refused;
						 }
						 if (SheetView* shown = centre->viewShowing(centre->m_view, place->block, place->sheet, place->path, true))
						 {
							 centre->activateView(*shown);
							 return success();
						 }
						 const Definition* target = context.project.definition(place->block);
						 if (target && target->locked)
						 {
							 refused.diagnostics.push_back(SheetView::lockedRefusal(*target));
							 return refused;
						 }
						 SheetView* view = centre->addView(place->block, place->sheet, nullptr, place->path);
						 centre->updateTabs();
						 centre->activateView(*view);
						 return success();
					 });
	}

	void CentreViews::installActions(ActionHub& hub)
	{
		hub.setEnabledCondition(QStringLiteral("view.openInNewTab"), [this]() {	// one block instance selected (T-145)
			const CommandContext& context = m_session.context();
			return m_view && context.selection.size() == 1 && m_view->instancePlace(context.selection.front()).has_value();
		});
	}

	void CentreViews::setActionHub(ActionHub* hub)
	{
		m_hub = hub;
	}

	void CentreViews::setSymbolEditors(SymbolEditors* editors)
	{
		m_symbolEditors = editors;
	}

	void CentreViews::setToolChooser(std::function<SheetTool*()> chooser)
	{
		m_toolChooser = std::move(chooser);
	}

	void CentreViews::setTheme(Theme::Kind kind)
	{
		m_theme = kind;
		for (SheetView* sheet : m_views)
			sheet->setTheme(kind);
		for (const auto& entry : m_appearanceTabs)
			if (entry.second)
				entry.second->setTheme(kind);
	}

	void CentreViews::setTabsPersistent(bool persistent)
	{
		m_tabsPersistent = persistent;
	}

	SheetView* CentreViews::addView(const QUuid& block, Id sheet, SheetView* splitFrom, const InstancePath& path, Qt::Orientation split)
	{
		const int number = m_nextViewNumber++;
		SheetView* view = new SheetView(number, &m_centre);
		view->setCurrent(false);	// setCurrentView decides
		view->setSession(&m_session);
		if (!block.isNull())
			view->setLocation(block, sheet, true, path);
		if (m_theme)
			view->setTheme(*m_theme);
		if (m_toolChooser)
			view->setTool(m_toolChooser());
		view->refreshFrame();	// the frame at its instance path while simulating

		// A tab of the current view's group; a split goes into a new group beside the splitting view's.
		if (splitFrom && m_centre.groupOf(splitFrom))
			m_centre.splitPage(view, tabTitle(*view), m_centre.groupOf(splitFrom), split);
		else
			m_centre.addPage(view, tabTitle(*view), m_view ? m_centre.groupOf(m_view) : nullptr);
		m_views.push_back(view);

		connect(view, &SheetView::locationMoved, this, [this, view]() {	// pushed into or out of a block (T-070)
			updateTabs();
			emit viewLocationMoved(view);
		});
		// Tab reuse (T-145): in edit mode a double click, view.down or a breadcrumb click shows the tab that shows the
		// place already instead of moving this view; while simulating each view moves itself (its instance's state).
		view->setRedirect([this](SheetView& from, const QUuid& toBlock, Id toSheet, const InstancePath& toPath, bool anySheet) {
			if (m_session.context().simulating())
				return false;
			SheetView* shown = viewShowing(&from, toBlock, toSheet, toPath, anySheet);
			if (!shown)
				return false;
			activateView(*shown);
			return true;
		});
		emit viewAdded(view);
		return view;
	}

	bool CentreViews::closeView(SheetView* view)
	{
		if (std::find(m_views.begin(), m_views.end(), view) == m_views.end() || m_views.size() <= 1)
			return false;
		if (view == m_view)
		{
			// Another tab of its group, else the newest other view.
			SheetView* next = nullptr;
			for (QWidget* sibling : m_centre.pages(m_centre.groupOf(view)))
				if (SheetView* other = qobject_cast<SheetView*>(sibling); other && other != view && !next)
					next = other;
			if (!next)
				for (SheetView* other : m_views)
					if (other != view)
						next = other;
			activateView(*next);
		}
		m_views.erase(std::find(m_views.begin(), m_views.end(), view));
		// Deleted later: the close may come from its tab's button or from a key the view is handling.
		view->setTool(nullptr);
		view->setSession(nullptr);
		view->setObjectName(QString());
		m_centre.removePage(view);
		view->deleteLater();
		updateTabs();
		return true;
	}

	void CentreViews::setCurrentView(SheetView* view)
	{
		if (!view || view == m_view)
			return;
		SheetView* previous = m_view;
		m_view = view;
		if (previous)
			previous->setCurrent(false);
		view->setCurrent(true);	// writes its location, selection and cursor into the session
		emit currentViewChanged(view);
	}

	void CentreViews::activateView(SheetView& view)
	{
		m_centre.showPage(&view);
		setCurrentView(&view);
		setActivePage(&view);
		view.setFocus(Qt::OtherFocusReason);
	}

	SheetView* CentreViews::showLocation(const QUuid& block, Id sheet, const InstancePath& path)
	{
		// A view at the same instance path first; else one of the same sheet moves to the path. A block below the root
		// without a path is any instance of it (a new view takes the first, SheetView's instance chooser).
		const bool anyPath = path.empty() && block != m_session.context().project.root;
		// A locked block (T-085) is not opened; a view that shows it already (locked while shown) may come forward.
		const Definition* target = m_session.context().project.definition(block);
		if (target && target->locked && std::none_of(m_views.begin(), m_views.end(), [&block](const SheetView* view) { return view->block() == block; }))
		{
			emit lockRefused(SheetView::lockedRefusal(*target));
			return nullptr;
		}
		for (const bool samePath : { true, false })
		{
			const auto shows = [&block, sheet, &path, samePath, anyPath](const SheetView* view) {
				return view->block() == block && view->sheet() == sheet && (!samePath || anyPath || view->instancePath() == path);
			};
			SheetView* found = m_view && shows(m_view) ? m_view : nullptr;
			for (SheetView* view : m_views)
				if (!found && shows(view))
					found = view;
			if (!found)
				continue;
			if (!anyPath && found->instancePath() != path)
				found->setLocation(block, sheet, false, path);
			if (found == m_view)
				m_session.setLocation(block, sheet, found->instancePath());
			if (found != m_view)
				activateView(*found);
			return found;
		}
		SheetView* view = addView(block, sheet, nullptr, path);
		updateTabs();
		activateView(*view);
		return view;
	}

	SheetView* CentreViews::viewShowing(const SheetView* except, const QUuid& block, Id sheet, const InstancePath& path, bool anySheet) const
	{
		// The same sheet at the same path first, then the same sheet, then (anySheet) another sheet; the oldest view wins a tie.
		SheetView* best = nullptr;
		int bestScore = 0;
		for (SheetView* view : m_views)
		{
			if (view == except || view->block() != block)
				continue;
			const int score = view->sheet() == sheet ? (view->instancePath() == path ? 3 : 2) : anySheet ? 1 : 0;
			if (score > bestScore)
			{
				best = view;
				bestScore = score;
			}
		}
		return best;
	}

	void CentreViews::addCentreTab(QWidget* widget, const QString& title)
	{
		m_centre.addPage(widget, title, m_view ? m_centre.groupOf(m_view) : nullptr);
		m_centre.showPage(widget);
	}

	void CentreViews::closePage(QWidget* page)
	{
		if (SheetView* view = qobject_cast<SheetView*>(page))
		{
			closeView(view);
			return;
		}
		for (auto entry = m_appearanceTabs.begin(); entry != m_appearanceTabs.end(); ++entry)
			if (entry->second == page)
			{
				m_appearanceTabs.erase(entry);
				break;
			}
		if (SymbolEditor* editor = qobject_cast<SymbolEditor*>(page))
		{
			QPointer<QWidget> alive(page);
			if (!m_symbolEditors->confirmClose(editor) || !alive)	// T-144: Save / Discard / Cancel
				return;
		}
		emit pageClosing(page);	// the report view (T-157)
		m_symbolEditors->forget(page);
		m_centre.removePage(page);
		page->deleteLater();
	}

	void CentreViews::splitPage(QWidget* page, Qt::Orientation orientation)
	{
		if (SheetView* from = qobject_cast<SheetView*>(page))
		{
			// A second view of the same place, in a new group beside the view's.
			SheetView* view = addView(from->block(), from->sheet(), from, from->instancePath(), orientation);
			updateTabs();
			activateView(*view);
			return;
		}
		// Another page (an editor) has one view: it moves into the new group.
		QTabWidget* group = m_centre.groupOf(page);
		const QString title = group ? plainText(group->tabText(group->indexOf(page))) : QString();
		m_centre.splitPage(page, title, group, orientation);
		m_centre.showPage(page);
		updateTabs();
	}

	QString CentreViews::tabTitle(const SheetView& view) const
	{
		const Project* project = view.project();
		const Definition* block = project ? project->definition(view.block()) : nullptr;
		if (!block)
			return tr("Sheet");
		QString name;
		int number = 0;
		for (const Sheet& sheet : block->sheets())
		{
			++number;
			if (sheet.id() == view.sheet())
			{
				name = sheet.name.isEmpty() ? tr("Sheet %1").arg(number) : sheet.name;
				break;
			}
		}
		if (block->id() == project->root)
			return name;
		// Below the root the short instance path goes first ("A1/A3 Stage / Sheet 1").
		const QString path = instancePathText(*project, view.instancePath());
		const QString blockName = localized(block->name, uiLanguage());
		return tr("%1 / %2").arg(path.isEmpty() ? blockName : path + QLatin1Char(' ') + blockName, name);
	}

	void CentreViews::updateTabs()
	{
		const bool closable = m_views.size() > 1;	// the last tab stays
		for (SheetView* view : m_views)
		{
			m_centre.setTitle(view, tabTitle(*view));
			m_centre.setClosable(view, closable);
		}
		for (const auto& [definition, editor] : m_appearanceTabs)
			if (const Definition* block = editor && m_hub ? m_session.context().project.definition(definition) : nullptr)	// no hub: closing
				m_centre.setTitle(editor, tr("Appearance: %1").arg(localized(block->name, uiLanguage())));
		if (m_hub)
			m_hub->refresh();
	}

	void CentreViews::followSession(const QString& id)
	{
		if (!m_view)
			return;
		const CommandContext& context = m_session.context();
		if (id == QLatin1String("file.open") || id == QLatin1String("file.new") || id == QLatin1String("file.close"))
		{
			resetViews();
			return;
		}
		// Undo and redo (later also view.open) move the session: show the place they moved to.
		if (!context.block.isNull() && context.project.definition(context.block)
			&& (m_view->block() != context.block || m_view->sheet() != context.sheet || m_view->instancePath() != context.instancePath))
			showLocation(context.block, context.sheet, context.instancePath);
	}

	void CentreViews::resetViews()
	{
		saveTabs();	// of the project before
		closeAppearanceEditors(true);
		emit resetting();	// the report view (T-157)
		m_symbolEditors->closeAll();
		const CommandContext& context = m_session.context();
		m_tabsProject = context.project.id;
		// The first view goes to the new project's location before it becomes current (and writes it back).
		SheetView* first = m_views.front();
		first->setLocation(context.block, context.sheet, false, context.instancePath);
		setCurrentView(first);
		while (m_views.size() > 1)
			closeView(m_views.back());
		restoreTabs();
		for (SheetView* view : m_views)
			view->clearHistory();	// places of the project before
		updateTabs();
	}

	void CentreViews::saveTabs() const
	{
		if (!m_tabsPersistent || m_tabsProject.isNull())
			return;
		AppSettingsStore::OpenTabs open;
		for (const SheetView* view : m_views)
			if (!view->block().isNull())
			{
				if (view == m_view)
					open.current = int(open.tabs.size());
				open.tabs.emplace_back(view->block(), view->sheet());
			}
		if (!open.tabs.empty())
			AppSettingsStore::instance().setOpenTabs(m_tabsProject, open);
	}

	void CentreViews::restoreTabs()
	{
		const Project& project = m_session.context().project;
		if (!m_tabsPersistent || project.id.isNull())
			return;
		const AppSettingsStore::OpenTabs open = AppSettingsStore::instance().openTabs(project.id);
		bool first = true;
		SheetView* current = nullptr;
		for (std::size_t index = 0; index < open.tabs.size(); ++index)
		{
			const auto& [block, sheet] = open.tabs[index];
			const Definition* definition = project.definition(block);
			if (!definition || !definition->sheet(sheet) || definition->locked)
				continue;	// removed or locked since
			SheetView* view = m_view;
			if (first)
			{
				m_view->setLocation(block, sheet, true);
				m_session.setLocation(block, sheet, m_view->instancePath());	// the current view's location
				first = false;
			}
			else
				view = addView(block, sheet, nullptr);
			if (int(index) == open.current)
				current = view;
		}
		if (current && current != m_view)
			activateView(*current);
	}

	void CentreViews::refit()
	{
		for (SheetView* view : m_views)
			view->setLocation(view->block(), view->sheet(), true, view->instancePath());
	}

	void CentreViews::followFocus(QWidget* now)
	{
		for (SheetView* view : m_views)	// the focused view becomes current
			if (now && (view == now || view->isAncestorOf(now)))
				setCurrentView(view);
		for (QWidget* widget = now; widget; widget = widget->parentWidget())	// a centre page is active (T-143)
			if (m_centre.groupOf(widget))
			{
				setActivePage(widget);
				break;
			}
	}

	AppearanceEditor* CentreViews::appearanceEditor(const QUuid& definition) const
	{
		const auto found = m_appearanceTabs.find(definition);
		return found != m_appearanceTabs.end() ? found->second.data() : nullptr;
	}

	AppearanceEditor* CentreViews::openAppearanceEditor(const QUuid& definition)
	{
		const Project& project = m_session.context().project;
		const Definition* block = project.definition(definition);
		if (!block || block->kind() != Definition::Kind::Block || definition == project.root)
			return nullptr;
		AppearanceEditor* editor = appearanceEditor(definition);
		if (!editor)
		{
			// A centre tab beside the sheet tabs; its close button deletes it.
			editor = new AppearanceEditor(*m_hub, definition, &m_centre);
			if (m_theme)
				editor->setTheme(*m_theme);
			m_appearanceTabs[definition] = editor;
			addCentreTab(editor, QString());
			updateTabs();	// its title
		}
		m_centre.showPage(editor);
		return editor;
	}

	void CentreViews::closeAppearanceEditors(bool all)
	{
		const Project& project = m_session.context().project;
		for (auto entry = m_appearanceTabs.begin(); entry != m_appearanceTabs.end();)
		{
			AppearanceEditor* editor = entry->second;
			const Definition* block = project.definition(entry->first);
			if (editor && !all && block && block->kind() == Definition::Kind::Block)
			{
				++entry;
				continue;
			}
			if (editor)
			{
				m_centre.removePage(editor);
				editor->deleteLater();
			}
			entry = m_appearanceTabs.erase(entry);
		}
	}

	void CentreViews::setActivePage(QWidget* page)
	{
		m_activePage = page;
		emit activePageChanged(page);
	}
}

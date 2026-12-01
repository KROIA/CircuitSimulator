// @file TST_commandFrontEnd.h
// @brief The command front end (T-040): action hub, ribbon names and icons, mode switch of the tabs, context menu
// builder, panels and About. Unthreaded simulation; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "ParityHelpers.h"
#include <QAction>
#include <QDockWidget>
#include <QFile>
#include <QIcon>
#include <QImage>
#include <QMenu>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <algorithm>

namespace CommandFrontEndTestHelpers
{
	using namespace CircuitSimulator;

	// The buttons on the ribbon tabs (not the tab bar's scroll buttons or the toolbar's extension button).
	inline QList<QToolButton*> ribbonButtons()
	{
		QList<QToolButton*> buttons;
		QToolBar* ribbon = UnitTest::Gui::find<QToolBar>("ribbon");
		if (!ribbon)
			return buttons;
		for (QToolButton* button : ribbon->findChildren<QToolButton*>())
		{
			QWidget* parent = button->parentWidget();
			while (parent && !parent->objectName().startsWith(QLatin1String("ribbon.tab.")))
				parent = parent->parentWidget();
			if (parent)
				buttons.append(button);
		}
		return buttons;
	}

	// The ribbon tab page with object name `tab` and its tab widget.
	inline QTabWidget* tabsOf(QWidget* page)
	{
		QWidget* parent = page ? page->parentWidget() : nullptr;
		while (parent && !qobject_cast<QTabWidget*>(parent))
			parent = parent->parentWidget();
		return qobject_cast<QTabWidget*>(parent);
	}

	inline bool tabVisible(const QString& tab)
	{
		QWidget* page = UnitTest::Gui::find<QWidget>(tab);
		QTabWidget* tabs = tabsOf(page);
		return tabs && tabs->isTabVisible(tabs->indexOf(page));
	}

	inline bool tabCurrent(const QString& tab)
	{
		QWidget* page = UnitTest::Gui::find<QWidget>(tab);
		QTabWidget* tabs = tabsOf(page);
		return tabs && tabs->currentWidget() == page;
	}

	inline bool buttonEnabled(const QString& id)
	{
		QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + id);
		return button && button->isEnabled();
	}

	// Opens the latch example unthreaded and selects K1's first instance.
	inline bool openLatchAndSelectK1(MainWindow& window)
	{
		window.session().setThreaded(false);
		if (!window.openProject(QStringLiteral(":/examples/latch.csim")))
			return false;
		const std::optional<QPointF> k1 = window.sheetView().viewportPosition(QStringLiteral("K1"));
		const Id element = k1 ? window.sheetView().elementAt(*k1) : 0;
		if (element == 0)
			return false;
		window.session().setSelection({ element });
		return true;
	}
}

class TST_commandFrontEnd : public UnitTest::Test
{
	TEST_CLASS(TST_commandFrontEnd)
public:
	TST_commandFrontEnd()
		: Test("TST_commandFrontEnd")
	{
		ADD_TEST(TST_commandFrontEnd::ribbonNamesAndIcons);
		ADD_TEST(TST_commandFrontEnd::newPartHasOwnIcon);
		ADD_TEST(TST_commandFrontEnd::editButtonsDisabledWhileSimulating);
		ADD_TEST(TST_commandFrontEnd::tabsSwitchWithMode);
		ADD_TEST(TST_commandFrontEnd::actionFollowsEnabledCheck);
		ADD_TEST(TST_commandFrontEnd::contextMenu);
		ADD_TEST(TST_commandFrontEnd::panelsAndAbout);
	}

private:
	TEST_FUNCTION(ribbonNamesAndIcons)
	{
		TEST_START;
		using namespace CommandFrontEndTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		for (const char* tab : { "file", "home", "insert", "view", "simulation", "tools" })
			TEST_ASSERT_M(UnitTest::Gui::find<QWidget>(QStringLiteral("ribbon.tab.") + tab) != nullptr, std::string("ribbon tab ") + tab);

		const QStringList expected = { "file.new", "file.open", "file.openRecent", "file.save", "file.saveAs", "file.close", "file.print", "dialog.export", "dialog.exportReports", "file.exportPdf", "file.exportSvg", "file.exportPng", "file.openExample", "dialog.projectProperties", "dialog.projectSettings", "dialog.settings", "help.about",
									   "edit.paste", "edit.cut", "edit.copy", "edit.duplicate", "edit.copyImage", "edit.delete", "edit.undo", "edit.redo", "tool.select", "tool.wire", "tool.bind", "edit.rotate", "edit.mirror", "edit.selectAll", "view.find", "view.commandPalette",
									   "view.fit", "view.fitPage", "view.zoomIn", "view.zoomOut", "view.split", "view.splitDown", "view.closeTab", "view.previousPage", "view.nextPage", "view.panel.library", "view.panel.project", "view.panel.pages", "view.panel.properties", "view.panel.messages", "view.panel.scope", "view.panel.phasor", "dialog.newPart", "block.new", "sheet.add", "bus.types",
									   "tool.netLabel", "tool.pageReference", "tool.potential", "tool.line", "tool.polyline", "tool.rect", "tool.circle", "tool.arc", "tool.text", "tool.image", "dialog.blockAppearance", "dialog.blockParameters", "block.lock",
									   "symbol.select", "symbol.line", "symbol.polyline", "symbol.rect", "symbol.circle", "symbol.arc", "symbol.text", "symbol.textField", "symbol.pin",
									   "symbol.toFront", "symbol.toBack", "symbol.forward", "symbol.backward", "symbol.group", "symbol.ungroup", "symbol.fitBounds",
									   "view.toggleFlow", "view.toggleLegend", "view.theme.system", "view.theme.light", "view.theme.dark", "sim.start", "sim.stop", "sim.pause", "sim.step", "sim.speed", "dialog.runUntil", "sim.pauseWhen", "sim.saveRecording", "sim.replay", "dialog.saveTestScript", "sim.snapshot", "sim.restore", "scope.clear", "scope.export", "phasor.export", "erc.run",
									   "library.open", "library.export", "library.update", "dialog.renumber",
									   "view.panel.scripts", "view.panel.tests", "test.runAll" };
		for (const QString& id : expected)
			TEST_ASSERT_M(UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + id) != nullptr, "ribbon button " + id.toStdString());

		// The overlay switches are in the Simulation tab too, named "ribbon.simulation.<id>".
		const QStringList simulation = { "view.toggleFlow", "view.toggleLegend", "view.panel.scope", "view.panel.phasor" };
		for (const QString& id : simulation)
			TEST_ASSERT_M(UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.simulation.") + id) != nullptr, "simulation ribbon button " + id.toStdString());

		// Every other button is named "ribbon.<id>" after its action; a command's icon file exists.
		const QList<QToolButton*> buttons = ribbonButtons();
		// Besides these, the Insert tab's port buttons "ribbon.tool.place.<definition id>" (TST_wireAndPlaceTools; the
		// other parts are in the component browser, T-127) and its recently used parts "ribbon.insert.recent.<n>"
		// (TST_componentBrowser; no icon while unused).
		const qsizetype partButtons = std::count_if(buttons.begin(), buttons.end(), [](QToolButton* button) {
			return button->objectName().startsWith(QStringLiteral("ribbon.tool.place.")) || button->objectName().startsWith(QStringLiteral("ribbon.insert.recent."));
		});
		TEST_COMPARE(buttons.size() - partButtons, expected.size() + simulation.size());
		for (QToolButton* button : buttons)
		{
			QAction* action = button->defaultAction();
			TEST_ASSERT_M(action != nullptr, "button " + button->objectName().toStdString() + " has an action");
			if (!action || button->objectName().startsWith(QStringLiteral("ribbon.insert.recent.")))
				continue;
			const QString prefix = button->objectName().startsWith(QStringLiteral("ribbon.simulation.")) ? QStringLiteral("ribbon.simulation.")
																										   : QStringLiteral("ribbon.");
			TEST_COMPARE(button->objectName(), prefix + action->objectName());
			TEST_ASSERT_M(!action->icon().isNull(), "icon of " + action->objectName().toStdString());
			if (const CommandInfo* info = window.session().registry().info(action->objectName()))
			{
				TEST_ASSERT_M(QFile::exists(info->icon), "icon file of " + info->id.toStdString());
				TEST_COMPARE(action, window.actionHub().action(info->id));
			}
		}
		TEST_ASSERT(QFile::exists(ActionHub::genericIconPath()));
		// A missing file falls back to the generic icon.
		TEST_ASSERT(!ActionHub::iconFor(QStringLiteral(":/icons/commands/no.such.svg")).isNull());
	}

	// T-228: New Part... (component browser button and ribbon) has its own icon, not the generic one.
	TEST_FUNCTION(newPartHasOwnIcon)
	{
		TEST_START;
		using namespace CommandFrontEndTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatchAndSelectK1(window));
		const CommandInfo* info = window.session().registry().info(QStringLiteral("dialog.newPart"));
		TEST_ASSERT(info != nullptr);
		if (!info)
			return;
		TEST_COMPARE(info->icon, QStringLiteral(":/icons/commands/dialog.newPart.svg"));
		TEST_ASSERT(QFile::exists(info->icon));
		const QImage generic = QIcon(ActionHub::genericIconPath()).pixmap(24, 24).toImage();
		QAction* action = window.actionHub().action(QStringLiteral("dialog.newPart"));
		TEST_ASSERT(action != nullptr);
		if (!action)
			return;
		const QImage own = action->icon().pixmap(24, 24).toImage();
		TEST_ASSERT(!own.isNull());
		TEST_ASSERT_M(own != generic, "dialog.newPart does not show the generic icon");
		// The component browser's button and the ribbon's show that action.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.library"), { { "visible", true } }).ok);
		QToolButton* button = nullptr;
		TEST_ASSERT(UnitTest::Gui::waitFor([&button]() { return (button = UnitTest::Gui::find<QToolButton>("componentBrowser.newPart")) != nullptr; }));
		TEST_ASSERT(button && button->defaultAction() == action);
		QToolButton* ribbon = UnitTest::Gui::find<QToolButton>("ribbon.dialog.newPart");
		TEST_ASSERT(ribbon && ribbon->defaultAction() == action);
	}

	TEST_FUNCTION(editButtonsDisabledWhileSimulating)
	{
		TEST_START;
		using namespace CommandFrontEndTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// T-098: the real mouse and activation stay out

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(!buttonEnabled("edit.rotate"));	// nothing open, nothing selected
		TEST_ASSERT(openLatchAndSelectK1(window));
		const std::vector<Id> k1 = window.session().context().selection;
		for (const char* id : { "edit.rotate", "edit.mirror", "edit.delete", "file.open", "sim.start" })
			TEST_ASSERT_M(buttonEnabled(id), std::string(id) + " enabled while editing");
		TEST_ASSERT(!buttonEnabled("edit.undo"));
		TEST_ASSERT(window.actionHub().action(QStringLiteral("edit.rotate"))->isEnabled());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.rotate")).ok);	// one step to undo
		TEST_ASSERT(buttonEnabled("edit.undo"));

		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("sim.start"))));
		TEST_ASSERT(window.session().context().simulating());
		for (const char* id : { "edit.rotate", "edit.mirror", "edit.delete", "edit.undo", "edit.redo", "file.open", "sim.start", "tool.select",
								"tool.wire", "tool.bind" })
		{
			TEST_ASSERT_M(!buttonEnabled(id), std::string(id) + " disabled while simulating");
			TEST_ASSERT_M(!window.actionHub().action(QString::fromLatin1(id))->isEnabled(), std::string(id) + " action disabled while simulating");
		}
		for (const char* id : { "sim.stop", "sim.step", "view.fit", "erc.run" })
			TEST_ASSERT_M(buttonEnabled(id), std::string(id) + " enabled while simulating");
		// Clipboard (T-055) and library (T-044): only copying is left while simulating.
		window.session().setSelection(k1);
		for (const char* id : { "edit.cut", "edit.paste", "edit.duplicate", "insert.part", "view.searchParts" })
			TEST_ASSERT_M(!window.actionHub().action(QString::fromLatin1(id))->isEnabled(), std::string(id) + " action disabled while simulating");
		for (const char* id : { "edit.copy", "edit.copyImage" })
			TEST_ASSERT_M(window.actionHub().action(QString::fromLatin1(id))->isEnabled(), std::string(id) + " action enabled while simulating");
		TEST_COMPARE(window.actionHub().run(QStringLiteral("edit.duplicate")).ok, false);
		TEST_ASSERT(!buttonEnabled("sim.pause"));	// unthreaded runs cannot run on

		TEST_ASSERT(ParityTestHelpers::clickRibbonButton(QStringLiteral("ribbon.sim.stop")));	// the Simulation tab is current
		TEST_ASSERT(!window.session().context().simulating());
		TEST_ASSERT_M(window.actionHub().action(QStringLiteral("edit.rotate"))->isEnabled(),
					  "edit.rotate disabled after the stop; selection size " + std::to_string(window.session().context().selection.size()));
		TEST_ASSERT(window.actionHub().action(QStringLiteral("edit.undo"))->isEnabled());
	}

	TEST_FUNCTION(tabsSwitchWithMode)
	{
		TEST_START;
		using namespace CommandFrontEndTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatchAndSelectK1(window));
		for (const char* tab : { "ribbon.tab.file", "ribbon.tab.home", "ribbon.tab.insert", "ribbon.tab.view", "ribbon.tab.simulation" })
			TEST_ASSERT_M(tabVisible(tab), std::string(tab) + " visible while editing");
		TEST_ASSERT(!tabCurrent("ribbon.tab.simulation"));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(!tabVisible("ribbon.tab.home"));
		TEST_ASSERT(!tabVisible("ribbon.tab.insert"));
		TEST_ASSERT(tabVisible("ribbon.tab.file") && tabVisible("ribbon.tab.view") && tabVisible("ribbon.tab.simulation"));
		TEST_ASSERT(tabCurrent("ribbon.tab.simulation"));

		// Through the stop action, which has the start action's shortcut (Space).
		QAction* stop = window.actionHub().action(QStringLiteral("sim.stop"));
		TEST_COMPARE(stop->shortcut(), QKeySequence(Qt::Key_Space));
		TEST_ASSERT(UnitTest::Gui::triggerAction(stop));
		TEST_ASSERT(!window.session().context().simulating());
		TEST_ASSERT(tabVisible("ribbon.tab.home") && tabVisible("ribbon.tab.insert"));
	}

	TEST_FUNCTION(actionFollowsEnabledCheck)
	{
		TEST_START;
		using namespace CircuitSimulator;

		ProjectSession session;
		ActionHub hub(session);
		bool allowed = false;
		int runs = 0;
		// Registered after the hub: its action is made on first use.
		TEST_ASSERT(session.registry().add({ QStringLiteral("test.probe"), QStringLiteral("A probe."), {}, CommandFlag::EditMode, QStringLiteral("Probe"),
											 QKeySequence(Qt::CTRL | Qt::Key_K), QStringLiteral(":/icons/commands/view.fit.svg") },
										   [&allowed](const CommandContext&) { return allowed; },
										   [&runs](CommandContext&, const QVariantMap&) {
											   ++runs;
											   return CommandResult();
										   }));
		QAction* probe = hub.action(QStringLiteral("test.probe"));
		TEST_ASSERT(probe != nullptr);
		TEST_ASSERT(hub.action(QStringLiteral("no.such.command")) == nullptr);
		TEST_COMPARE(probe->objectName(), QStringLiteral("test.probe"));
		TEST_COMPARE(probe->text(), QStringLiteral("Probe"));
		TEST_COMPARE(probe->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_K));
		TEST_ASSERT(!probe->icon().isNull());
		TEST_ASSERT(!probe->isEnabled());

		// After any command.
		allowed = true;
		TEST_ASSERT(session.run(QStringLiteral("query.parts")).ok);
		TEST_ASSERT(probe->isEnabled());
		// On a project-level change (documentChanged with an empty list).
		allowed = false;
		emit session.documentChanged(QList<QUuid>());
		TEST_ASSERT(!probe->isEnabled());
		// On a selection change.
		allowed = true;
		session.setSelection({});
		TEST_ASSERT(probe->isEnabled());

		// The UI condition is ANDed with the registry's check.
		bool condition = false;
		hub.setEnabledCondition(QStringLiteral("test.probe"), [&condition]() { return condition; });
		TEST_ASSERT(!probe->isEnabled());
		condition = true;
		hub.refresh();
		TEST_ASSERT(probe->isEnabled());

		// A trigger runs the command, a handler replaces that.
		probe->trigger();
		TEST_COMPARE(runs, 1);
		bool handled = false;
		hub.setHandler(QStringLiteral("test.probe"), [&handled](bool) { handled = true; });
		probe->trigger();
		TEST_ASSERT(handled);
		TEST_COMPARE(runs, 1);

		// edit.undo follows the undo stack, also after a project-level undo.
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		QAction* undo = hub.action(QStringLiteral("edit.undo"));
		TEST_ASSERT(!undo->isEnabled());
		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"), { { "gridMm", 7.5 } }).ok);
		TEST_ASSERT(undo->isEnabled());
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(!undo->isEnabled());
		TEST_ASSERT(hub.action(QStringLiteral("edit.redo"))->isEnabled());
	}

	TEST_FUNCTION(contextMenu)
	{
		TEST_START;
		using namespace CircuitSimulator;

		MainWindow window;
		ActionHub& hub = window.actionHub();
		std::unique_ptr<QMenu> menu(hub.createMenu({ "-", "edit.rotate", "-", "-", "edit.mirror", "no.such.command", "-", "view.fit", "-" }));
		const QList<QAction*> items = menu->actions();
		TEST_COMPARE(items.size(), qsizetype(5));
		if (items.size() != 5)
			return;
		TEST_COMPARE(items[0], hub.action(QStringLiteral("edit.rotate")));
		TEST_ASSERT(items[1]->isSeparator());
		TEST_COMPARE(items[2], hub.action(QStringLiteral("edit.mirror")));
		TEST_ASSERT(items[3]->isSeparator());
		TEST_COMPARE(items[4], hub.action(QStringLiteral("view.fit")));
		TEST_ASSERT(!items[0]->isEnabled());	// nothing selected
		TEST_ASSERT(items[4]->isEnabled());
	}

	TEST_FUNCTION(panelsAndAbout)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		QDockWidget* messages = UnitTest::Gui::find<QDockWidget>("dock.messages");
		TEST_ASSERT(messages && messages->isHidden());
		TEST_ASSERT(UnitTest::Gui::find<QDockWidget>("dock.library") && UnitTest::Gui::find<QDockWidget>("dock.properties"));
		QAction* toggle = window.actionHub().action(QStringLiteral("view.panel.messages"));
		TEST_ASSERT(toggle->isCheckable() && !toggle->isChecked());
		TEST_ASSERT(UnitTest::Gui::triggerAction(toggle));
		TEST_ASSERT(!messages->isHidden());
		TEST_ASSERT(toggle->isChecked());
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.messages"), { { "visible", false } }).ok);
		TEST_ASSERT(messages->isHidden());
		TEST_ASSERT(!toggle->isChecked());

		// About opens modal; the test closes it through its button.
		bool seen = false;
		UnitTest::Gui::onNextWindow(QStringLiteral("dialog.about"), [&seen](QWidget* dialog) {
			seen = UnitTest::Gui::find<QWidget>("dialog.about.licences", dialog) != nullptr;
			UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>("dialog.about.ok", dialog));
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("help.about"))));
		TEST_ASSERT(seen);
	}
};

TEST_INSTANTIATE(TST_commandFrontEnd);

// @file TST_navigationBindings.h
// @brief Nested block navigation from user feedback (T-094) on the fixture unittests/fixtures/nestedSlice.csim (A1 and
// A2 of "Light", each with A3 of "Stage"): the breadcrumb is a clickable path (links above the shown level, the shown
// level bold and inert, one click = one history step), PageUp / PageDown (view.up's second key, view.down) go up and
// down, the mouse Back and Forward buttons walk the history anywhere in the window (also while simulating), and the
// Settings group Navigation rebinds keys and mouse buttons (a capture field fed with a synthetic press), refuses a
// clash, persists and resets. I-013: real key presses through Qt's shortcut map with the focus on the view and on the
// Project panel, PageDown into the block instance under the mouse, and a 0.3.0 settings file. Synthetic events on the
// test's own windows only; unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "KeyRouting.h"
#include "TST_navigation.h"
#include "TST_settings.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequenceEdit>
#include <QTemporaryDir>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QToolButton>
#include <optional>

namespace NavigationBindingsTestHelpers
{
	using namespace CircuitSimulator;

	// A press and release of `button` on `target` (Back, Forward or an extra button), as the mouse sends it.
	inline void clickButton(QWidget* target, Qt::MouseButton button)
	{
		const QPointF at(target->width() / 2.0, target->height() / 2.0);
		QMouseEvent press(QEvent::MouseButtonPress, at, target->mapToGlobal(at), button, button, Qt::NoModifier);
		QApplication::sendEvent(target, &press);
		QMouseEvent release(QEvent::MouseButtonRelease, at, target->mapToGlobal(at), button, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(target, &release);
		QApplication::processEvents();
	}

	// Counts the mouse presses that reach the watched widget (its tool would get them).
	class PressCounter : public QObject
	{
	public:
		int presses = 0;

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override
		{
			if (event->type() == QEvent::MouseButtonPress)
				++presses;
			return QObject::eventFilter(watched, event);
		}
	};

	inline QLineEdit* mouseField(QWidget* dialog, const QString& command)
	{
		return dialog->findChild<QLineEdit*>(QStringLiteral("settings.mouseButton.") + command);
	}

	// A mouse move without a button to `at` in the view (mouse tracking: the hover the view sees).
	inline void hover(QWidget* target, const QPointF& at)
	{
		QMouseEvent move(QEvent::MouseMove, at, target->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(target, &move);
		QApplication::processEvents();
	}

	// The application settings in a temporary folder that holds `content` as settings.json; back afterwards (I-013).
	struct SettingsFile
	{
		QTemporaryDir dir;
		QString previous = FileWorkflow::settingsDirectory();
		explicit SettingsFile(const QJsonObject& content)
		{
			QFile file(QDir(dir.path()).filePath(QStringLiteral("settings.json")));
			if (file.open(QIODevice::WriteOnly))
				file.write(QJsonDocument(content).toJson());
			file.close();
			FileWorkflow::setSettingsDirectory(dir.path());
		}
		~SettingsFile()
		{
			FileWorkflow::setSettingsDirectory(previous);
			AppSettingsStore::instance().resetAllShortcuts();
		}
	};
}

class TST_navigationBindings : public UnitTest::Test
{
	TEST_CLASS(TST_navigationBindings)
public:
	TST_navigationBindings()
		: Test("TST_navigationBindings")
	{
		ADD_TEST(TST_navigationBindings::pathLinks);
		ADD_TEST(TST_navigationBindings::pageUpAndDown);
		ADD_TEST(TST_navigationBindings::mouseBackAndForward);
		ADD_TEST(TST_navigationBindings::rebindInSettings);
		ADD_TEST(TST_navigationBindings::realKeysInViewAndPanel);
		ADD_TEST(TST_navigationBindings::pageDownUnderMouse);
		ADD_TEST(TST_navigationBindings::oldSettingsMigrate);
	}

private:
	// I-013: real key presses through Qt's shortcut map (KeyRoutingTestHelpers::realKeyClick), with the focus on the
	// sheet view and on the Project panel's tree, in edit mode and while simulating. PageDown enters the selected block
	// instance, else the child level last left; PageUp and Alt+Up go to the parent; a locked block is refused.
	TEST_FUNCTION(realKeysInViewAndPanel)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using KeyRoutingTestHelpers::realKeyClick;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* view = &window.sheetView();

		// The focus on the sheet view: a selected block instance, PageDown; PageUp back.
		session.setSelection({ ids.a1 });
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageUp));
		TEST_ASSERT(at(*view, ids.root, {}));
		// Nothing selected: back into the level last left; Alt+Up goes up as PageUp.
		TEST_ASSERT(session.context().selection.empty());
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_Up, Qt::AltModifier));
		TEST_ASSERT(at(*view, ids.root, {}));

		// The focus on the Project panel's tree.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.project"), { { "visible", true } }).ok);
		QApplication::processEvents();
		QWidget* tree = UnitTest::Gui::find<QWidget>(QStringLiteral("project.tree"));
		TEST_ASSERT(tree != nullptr);
		if (!tree)
			return;
		session.setSelection({ ids.a2 });
		TEST_ASSERT(realKeyClick(window, *tree, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		TEST_ASSERT(realKeyClick(window, *tree, Qt::Key_PageUp));
		TEST_ASSERT(at(*view, ids.root, {}));

		// While simulating.
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		session.setSelection({ ids.a1 });
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageUp));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();

		// A locked block is refused: the view stays, the refusal is reported.
		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", ids.light.toString(QUuid::WithoutBraces) } }).ok);
		session.setSelection({ ids.a1 });
		realKeyClick(window, *view, Qt::Key_PageDown);
		TEST_ASSERT(at(*view, ids.root, {}));
	}

	// I-013: without a selection, PageDown enters the block instance under the mouse; that wins over the level last
	// left. Leaving the view forgets the hover.
	TEST_FUNCTION(pageDownUnderMouse)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace NavigationBindingsTestHelpers;
		using KeyRoutingTestHelpers::realKeyClick;
		// The guard drops every Leave; it pauses for the test's own Leave below.
		std::optional<ForeignInputGuardTestHelpers::ForeignInputGuard> guard(std::in_place);

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* view = &window.sheetView();
		// Left A1 last; the mouse over A2.
		session.setSelection({ ids.a1 });
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageUp));
		const std::optional<QPointF> a2 = view->viewportPosition(ids.a2);
		TEST_ASSERT(a2.has_value());
		if (!a2)
			return;
		hover(view, *a2);
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageUp));
		// The mouse left the view: back to the level last left (A2 now).
		QEvent leave(QEvent::Leave);
		guard.reset();
		QApplication::sendEvent(view, &leave);
		guard.emplace();
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		// Over empty space (the hover is no block instance): the level last left.
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageUp));
		hover(view, QPointF(1, 1));
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
	}

	// I-013: a settings file of 0.3.0 (no group "navigation"; view.up, view.back and view.forward in "shortcuts")
	// keeps the defaults, so PageUp and PageDown work at start; custom keys from there move once into "navigation".
	TEST_FUNCTION(oldSettingsMigrate)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace NavigationBindingsTestHelpers;
		using KeyRoutingTestHelpers::realKeyClick;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		AppSettingsStore& settings = AppSettingsStore::instance();
		{
			// Defaults in 0.3.0: nothing custom, the navigation defaults apply.
			SettingsFile old(QJsonObject{ { "shortcuts", QJsonObject{ { "view.up", "Alt+Up" }, { "view.back", "Alt+Left" }, { "view.forward", "Alt+Right" },
																		{ "view.fit", "F" } } } });
			TEST_ASSERT(settings.shortcuts(QStringLiteral("view.up")).contains(QKeySequence(Qt::Key_PageUp)));
			TEST_ASSERT(settings.shortcuts(QStringLiteral("view.down")).contains(QKeySequence(Qt::Key_PageDown)));
			MainWindow window;
			Fixture ids;
			TEST_ASSERT(openFixture(window, ids));
			SheetView* view = &window.sheetView();
			window.session().setSelection({ ids.a1 });
			TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
			TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
			TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageUp));
			TEST_ASSERT(at(*view, ids.root, {}));
		}
		{
			// Custom keys in 0.3.0: they move into "navigation"; the next save writes the group, so it happens once.
			SettingsFile old(QJsonObject{ { "shortcuts", QJsonObject{ { "view.up", "Ctrl+Up" }, { "view.back", "Ctrl+Alt+Left" }, { "view.forward", "Alt+Right" } } } });
			TEST_COMPARE(settings.shortcut(QStringLiteral("view.up")), QKeySequence(Qt::CTRL | Qt::Key_Up));
			TEST_ASSERT(settings.shortcuts(QStringLiteral("view.up")).contains(QKeySequence(Qt::Key_PageUp)));	// the second key stays
			TEST_COMPARE(settings.shortcut(QStringLiteral("view.back")), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Left));
			TEST_COMPARE(settings.shortcut(QStringLiteral("view.forward")), QKeySequence(Qt::ALT | Qt::Key_Right));
			TEST_ASSERT(settings.save());
			const QJsonObject navigation = SettingsTestHelpers::settingsFile().value("navigation").toObject();
			TEST_COMPARE(navigation.value("view.up").toString(), QStringLiteral("Ctrl+Up"));
			TEST_COMPARE(navigation.value("view.back").toString(), QStringLiteral("Ctrl+Alt+Left"));
		}
		TEST_ASSERT(settings.shortcut(QStringLiteral("view.up")) == QKeySequence(Qt::ALT | Qt::Key_Up));
	}

	// "Main › A1 (Light) › A3 (Stage)": the levels above are links (pointing hand, tooltip "Go to ..."), the shown one
	// is bold and does nothing; clicking the root goes straight there as one history step.
	TEST_FUNCTION(pathLinks)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		const Project& project = window.session().context().project;
		SheetView* view = &window.sheetView();
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		const QString separator = QStringLiteral(" ") + QChar(0x203A) + QStringLiteral(" ");
		const QString lightName = localized(project.definition(ids.light)->name, uiLanguage());
		const QString stageName = localized(project.definition(ids.stage)->name, uiLanguage());
		const QString rootName = localized(project.definition(ids.root)->name, uiLanguage());
		TEST_COMPARE(view->breadcrumbText(),
					 rootName + separator + QStringLiteral("A1 (%1)").arg(lightName) + separator + QStringLiteral("A3 (%1)").arg(stageName));

		QToolButton* root = crumb(*view, 0);
		QToolButton* light = crumb(*view, 1);
		QToolButton* shown = crumb(*view, 2);
		TEST_ASSERT(root && light && shown);
		if (!root || !light || !shown)
			return;
		for (QToolButton* link : { root, light })
		{
			TEST_COMPARE(link->cursor().shape(), Qt::PointingHandCursor);
			TEST_ASSERT_M(link->toolTip().startsWith(QStringLiteral("Go to ")), link->toolTip().toStdString());
			TEST_ASSERT(!link->font().bold());
		}
		TEST_COMPARE(light->toolTip(), QStringLiteral("Go to A1 (%1)").arg(lightName));
		TEST_ASSERT(shown->font().bold());
		TEST_COMPARE(shown->cursor().shape(), Qt::ArrowCursor);
		TEST_ASSERT(shown->toolTip().isEmpty());
		// The shown level does nothing.
		TEST_ASSERT(UnitTest::Gui::click(shown));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		// A theme change keeps the links (their colours follow).
		view->setTheme(Theme::Kind::Light);
		TEST_COMPARE(root->cursor().shape(), Qt::PointingHandCursor);
		// The root straight away, one history step: Back returns to A1/A3.
		TEST_ASSERT(UnitTest::Gui::click(root));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(view->back());
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
	}

	// PageUp goes up (view.up keeps Alt+Up); PageDown goes into the selected block instance, else back down towards
	// the place the view came up from, and is disabled when there is nowhere to go; also while simulating.
	TEST_FUNCTION(pageUpAndDown)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* view = &window.sheetView();
		view->setFocus();
		const auto press = [&](Qt::Key key) { return KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(key)); };
		QAction* up = window.actionHub().action(QStringLiteral("view.up"));
		QAction* down = window.actionHub().action(QStringLiteral("view.down"));
		TEST_ASSERT(up && down);
		if (!up || !down)
			return;
		TEST_ASSERT(up->shortcuts().contains(QKeySequence(Qt::ALT | Qt::Key_Up)) && up->shortcuts().contains(QKeySequence(Qt::Key_PageUp)));
		TEST_ASSERT(down->shortcuts() == QList<QKeySequence>{ QKeySequence(Qt::Key_PageDown) });
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.down")));	// the root, nothing selected, nothing left

		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_ASSERT(press(Qt::Key_PageUp));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(press(Qt::Key_PageUp));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(!press(Qt::Key_PageUp));	// disabled at the root: the key goes to the view
		TEST_ASSERT(at(*view, ids.root, {}));
		// Back down the way it came, one level per key.
		TEST_ASSERT(session.isEnabled(QStringLiteral("view.down")));
		TEST_ASSERT(press(Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(press(Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.down")));
		TEST_ASSERT(!press(Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		// Alt+Up still works next to PageUp.
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(Qt::ALT | Qt::Key_Up)));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(press(Qt::Key_PageUp));
		TEST_ASSERT(at(*view, ids.root, {}));

		// A selected block instance wins: A2 instead of A1. A selected plain part does not count.
		session.setSelection({ ids.a2 });
		TEST_ASSERT(press(Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		session.setSelection({ ids.a3 });
		TEST_ASSERT(press(Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		session.setSelection({ ids.k1 });
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.down")));

		// While simulating.
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		TEST_ASSERT(press(Qt::Key_PageUp));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		TEST_ASSERT(press(Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(view->frame() != nullptr);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// The mouse Back and Forward buttons walk the history over the sheet view and over another pane of the window,
	// in edit mode and while simulating; the tool never sees them, and a window of its own is not affected.
	TEST_FUNCTION(mouseBackAndForward)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace NavigationBindingsTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* view = &window.sheetView();
		TEST_COMPARE(AppSettingsStore::instance().mouseButton(QStringLiteral("view.back")), Qt::BackButton);
		TEST_COMPARE(AppSettingsStore::instance().mouseButton(QStringLiteral("view.forward")), Qt::ForwardButton);

		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		PressCounter counter;
		view->installEventFilter(&counter);
		clickButton(view, Qt::BackButton);
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		clickButton(view, Qt::BackButton);
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_COMPARE(counter.presses, 0);	// taken before the view and its tool
		view->removeEventFilter(&counter);
		clickButton(view, Qt::ForwardButton);
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		// Over another pane of the window.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		QApplication::processEvents();
		QWidget* properties = UnitTest::Gui::find<QWidget>(QStringLiteral("dock.properties"));
		TEST_ASSERT(properties != nullptr);
		if (properties)
		{
			clickButton(properties, Qt::ForwardButton);
			TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		}
		// A window of its own is not the main window.
		QWidget other;
		other.resize(100, 100);
		clickButton(&other, Qt::BackButton);
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));

		// While simulating.
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		clickButton(view, Qt::BackButton);
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		clickButton(view, Qt::ForwardButton);
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		TEST_ASSERT(view->frame() != nullptr);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Settings > Navigation: the Up row gets Extra button 3 through the capture field (a synthetic press), Back loses
	// its mouse button, Up's second key becomes Ctrl+Shift+PageUp. Saved, they apply at once and are in the file.
	// The same mouse button twice is refused. Reset of the group brings the defaults back.
	TEST_FUNCTION(rebindInSettings)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace NavigationBindingsTestHelpers;
		using namespace SettingsTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		SheetView* view = &window.sheetView();
		AppSettingsStore& settings = AppSettingsStore::instance();
		QAction* settingsAction = window.actionHub().action(QStringLiteral("dialog.settings"));
		QAction* up = window.actionHub().action(QStringLiteral("view.up"));

		bool edited = false;
		QString captured;
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			QLineEdit* upMouse = showGroup(dialog, QStringLiteral("Navigation")) ? mouseField(dialog, QStringLiteral("view.up")) : nullptr;
			QLineEdit* backMouse = mouseField(dialog, QStringLiteral("view.back"));
			QKeySequenceEdit* upSecond = keyEditOf(dialog, QStringLiteral("Up One Level, second key"));
			if (upMouse && backMouse && upSecond)
			{
				edited = true;
				UnitTest::Gui::click(upMouse);	// the left button only focuses
				clickButton(upMouse, Qt::ExtraButton3);
				captured = upMouse->text();
				UnitTest::Gui::keyClick(upMouse, Qt::Key_X);	// typing does nothing
				UnitTest::Gui::click(backMouse);
				UnitTest::Gui::keyClick(backMouse, Qt::Key_Delete);
				upSecond->setKeySequence(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_PageUp));
				UnitTest::Gui::click(button(dialog, "save_pushButton"));
			}
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(settingsAction));
		TEST_ASSERT_M(edited, "the Navigation group shows the capture fields and the second key");
		TEST_COMPARE(captured, QStringLiteral("Extra button 3"));
		TEST_COMPARE(settings.mouseButton(QStringLiteral("view.up")), Qt::ExtraButton3);
		TEST_COMPARE(settings.mouseButton(QStringLiteral("view.back")), Qt::NoButton);
		TEST_ASSERT(up->shortcuts().contains(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_PageUp)));
		TEST_ASSERT(!up->shortcuts().contains(QKeySequence(Qt::Key_PageUp)));
		const QJsonObject navigation = settingsFile().value("navigation").toObject();
		TEST_COMPARE(navigation.value("view.up.mouseButton").toString(), QStringLiteral("extra3"));
		TEST_COMPARE(navigation.value("view.back.mouseButton").toString(), QString());
		TEST_COMPARE(navigation.value("view.forward.mouseButton").toString(), QStringLiteral("forward"));
		TEST_COMPARE(navigation.value("view.up.secondKey").toString(), QStringLiteral("Ctrl+Shift+PgUp"));

		// The new bindings work at once; the Back button does nothing now.
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		clickButton(view, Qt::BackButton);
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		clickButton(view, Qt::ExtraButton3);
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_PageUp)));
		TEST_ASSERT(at(*view, ids.root, {}));

		// Forward set to Extra button 3 as well: refused with a message, nothing saved.
		bool warned = false;
		bool stillOpen = false;
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			QLineEdit* forwardMouse = showGroup(dialog, QStringLiteral("Navigation")) ? mouseField(dialog, QStringLiteral("view.forward")) : nullptr;
			if (forwardMouse)
			{
				clickButton(forwardMouse, Qt::ExtraButton3);
				UnitTest::Gui::onNextWindowOfClass("QMessageBox", [&warned](QWidget* box) {
					QMessageBox* message = qobject_cast<QMessageBox*>(box);
					warned = message && message->text().contains(QStringLiteral("Extra button 3"));
					if (message)
						message->accept();
				});
				UnitTest::Gui::click(button(dialog, "save_pushButton"));
				stillOpen = dialog->isVisible();
				UnitTest::Gui::click(button(dialog, "cancel_pushButton"));
			}
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(settingsAction));
		TEST_ASSERT_M(warned, "a message box names the doubled mouse button");
		TEST_ASSERT(stillOpen);
		TEST_COMPARE(settings.mouseButton(QStringLiteral("view.forward")), Qt::ForwardButton);

		// Reset the group: the defaults are back, in the actions and in the file.
		bool reset = false;
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			if (showGroup(dialog, QStringLiteral("Navigation")))
			{
				reset = UnitTest::Gui::click(button(dialog, "resetGroup_pushButton"));
				UnitTest::Gui::click(button(dialog, "save_pushButton"));
			}
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(settingsAction));
		TEST_ASSERT(reset);
		TEST_COMPARE(settings.mouseButton(QStringLiteral("view.up")), Qt::NoButton);
		TEST_COMPARE(settings.mouseButton(QStringLiteral("view.back")), Qt::BackButton);
		TEST_ASSERT(up->shortcuts().contains(QKeySequence(Qt::Key_PageUp)));
		TEST_COMPARE(settingsFile().value("navigation").toObject().value("view.back.mouseButton").toString(), QStringLiteral("back"));
		clickButton(view, Qt::BackButton);
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		settings.resetAllShortcuts();	// nothing left for the other tests
		TEST_ASSERT(settings.findClash().isEmpty());
	}
};
TEST_INSTANTIATE(TST_navigationBindings);

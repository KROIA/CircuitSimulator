// @file TST_moveModeGui.h
// @brief Move mode in the window (T-137): M moves the selection with the mouse, a click places it as one undo step
// (the drag-move's command, so the wires stay attached), R turns it meanwhile, Esc or a right click cancels without a
// step; M does nothing without a selection or while simulating. The motor's part key is A now, and a saved M of the
// motor gives way to edit.moveSelection. MainWindow with the latch example, unthreaded; real key routing for the
// keys, synthetic mouse input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QTemporaryDir>

namespace MoveModeGuiTestHelpers
{
	using namespace CircuitSimulator;
	using KeyRoutingTestHelpers::realKeyClick;

	constexpr Id kCoil = 8;	// K1 of the latch, at (8, 17)
	const QUuid kMotor = QUuid::fromString(QStringLiteral("bec06456-8384-5d27-a455-ed51c254350a"));

	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.openProject(QStringLiteral(":/examples/latch.csim"));
	}

	inline const Definition& root(MainWindow& window)
	{
		const CommandContext& context = window.session().context();
		return *context.project.definition(context.project.root);
	}

	// The instance at a grid point of the root block's sheets.
	inline const Instance* instanceAt(MainWindow& window, const QPoint& position)
	{
		for (const Sheet& sheet : root(window).sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.position == position)
					return &instance;
		return nullptr;
	}

	inline QByteArray bytesOf(MainWindow& window)
	{
		return writeProject(window.session().context().project);
	}

	inline SelectTool* selectTool(MainWindow& window)
	{
		return dynamic_cast<SelectTool*>(&window.sheetView().tool());
	}

	inline bool floating(MainWindow& window)
	{
		const SelectTool* tool = selectTool(window);
		return tool && tool->floating();
	}

	inline void mouse(SheetView& view, QEvent::Type type, const QPointF& grid, Qt::MouseButton button, Qt::MouseButtons buttons)
	{
		const QPointF position = view.toViewport(grid);
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, Qt::NoModifier);
		QApplication::sendEvent(&view, &event);
		QApplication::processEvents();
	}

	inline void moveTo(SheetView& view, const QPointF& grid)
	{
		mouse(view, QEvent::MouseMove, grid, Qt::NoButton, Qt::NoButton);
	}

	inline void clickAt(SheetView& view, const QPointF& grid, Qt::MouseButton button = Qt::LeftButton)
	{
		moveTo(view, grid);
		mouse(view, QEvent::MouseButtonPress, grid, button, button);
		mouse(view, QEvent::MouseButtonRelease, grid, button, Qt::NoButton);
	}

	// Selects K1 with a click on it; the view's cursor is then where the click was.
	inline bool selectCoil(MainWindow& window)
	{
		SheetView& view = window.sheetView();
		const std::optional<QPointF> at = view.viewportPosition(QStringLiteral("K1"));
		if (!at || !UnitTest::Gui::clickAt(&view, at->toPoint()))
			return false;
		QApplication::processEvents();
		return window.session().context().selection == std::vector<Id>{ kCoil };
	}

	// The settings in a temporary folder whose settings.json is `content`; back afterwards (as TST_navigationBindings).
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

class TST_moveModeGui : public UnitTest::Test
{
	TEST_CLASS(TST_moveModeGui)
public:
	TST_moveModeGui()
		: Test("TST_moveModeGui")
	{
		ADD_TEST(TST_moveModeGui::moveAndClickIsTheDragMove);
		ADD_TEST(TST_moveModeGui::rotateWhileMoving);
		ADD_TEST(TST_moveModeGui::escAndRightClickCancel);
		ADD_TEST(TST_moveModeGui::nothingWithoutSelectionOrWhileSimulating);
		ADD_TEST(TST_moveModeGui::motorKeyIsA);
		ADD_TEST(TST_moveModeGui::savedMotorKeyGivesWay);
	}

private:
	// M, the mouse 3 right and 2 up, a click: K1 at (11, 15), one undo step, exactly what edit.move by (3, -2) leaves
	// (the attached wire ends follow). Nothing changes before the click, and the drag preview stays off.
	TEST_FUNCTION(moveAndClickIsTheDragMove)
	{
		TEST_START;
		using namespace MoveModeGuiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(selectCoil(window));
		const QByteArray before = bytesOf(window);
		const QPointF start(view.cursorGrid());

		TEST_ASSERT(realKeyClick(window, view, Qt::Key_M));	// the window's shortcut of edit.moveSelection
		TEST_ASSERT(floating(window));
		TEST_ASSERT(selectTool(window)->moveMode() != nullptr);
		moveTo(view, start + QPointF(1.1, -0.8));
		moveTo(view, start + QPointF(3.2, -1.9));
		TEST_ASSERT(floating(window));
		TEST_COMPARE(selectTool(window)->moveMode()->offset(), QPoint(3, -2));
		TEST_ASSERT(selectTool(window)->previewBlock() == nullptr);	// the ghost is the overlay's, not the static layers'
		TEST_ASSERT(bytesOf(window) == before);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		clickAt(view, start + QPointF(3.2, -1.9));
		TEST_ASSERT(!floating(window));
		TEST_COMPARE(root(window).instance(kCoil)->position, QPoint(11, 15));
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kCoil });
		const QByteArray after = bytesOf(window);

		// The same as the drag-move's command.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(window) == before);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.move"), { { "elements", QVariantList{ qulonglong(kCoil) } }, { "dx", 3 }, { "dy", -2 } }).ok);
		TEST_ASSERT(bytesOf(window) == after);
	}

	// M, R, a click where the move started: K1 turned by 90 degrees in place, one undo step (= edit.rotate).
	TEST_FUNCTION(rotateWhileMoving)
	{
		TEST_START;
		using namespace MoveModeGuiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(selectCoil(window));
		const QByteArray before = bytesOf(window);
		const QPointF start(view.cursorGrid());
		const int rotation = root(window).instance(kCoil)->rotation;

		TEST_ASSERT(realKeyClick(window, view, Qt::Key_M));
		TEST_ASSERT(floating(window));
		TEST_ASSERT(!realKeyClick(window, view, Qt::Key_R));	// move mode takes R, not the window's edit.rotate
		TEST_ASSERT(floating(window));
		TEST_COMPARE(selectTool(window)->moveMode()->turns(), 1);
		TEST_ASSERT(bytesOf(window) == before);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		clickAt(view, start);
		TEST_ASSERT(!floating(window));
		TEST_COMPARE(root(window).instance(kCoil)->rotation, (rotation + 90) % 360);
		TEST_COMPARE(window.session().undoStack().count(), 1);
		const QByteArray after = bytesOf(window);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(window) == before);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.rotate"), { { "elements", QVariantList{ qulonglong(kCoil) } } }).ok);
		TEST_ASSERT(bytesOf(window) == after);
	}

	// Esc, and a right click, end move mode: the document as before, no undo step, no menu left open.
	TEST_FUNCTION(escAndRightClickCancel)
	{
		TEST_START;
		using namespace MoveModeGuiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(selectCoil(window));
		const QByteArray before = bytesOf(window);
		const QPointF start(view.cursorGrid());

		TEST_ASSERT(realKeyClick(window, view, Qt::Key_M));
		moveTo(view, start + QPointF(4, 3));
		TEST_ASSERT(floating(window));
		TEST_ASSERT(!realKeyClick(window, view, Qt::Key_Escape));
		TEST_ASSERT(!floating(window));
		TEST_ASSERT(bytesOf(window) == before);
		TEST_COMPARE(window.session().undoStack().count(), 0);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kCoil });	// Esc ends the move only

		TEST_ASSERT(realKeyClick(window, view, Qt::Key_M));
		moveTo(view, start + QPointF(4, 3));
		TEST_ASSERT(floating(window));
		clickAt(view, start + QPointF(4, 3), Qt::RightButton);
		TEST_ASSERT(!floating(window));
		TEST_ASSERT(QApplication::activePopupWidget() == nullptr);	// the right click opened no context menu
		TEST_ASSERT(bytesOf(window) == before);
		TEST_COMPARE(window.session().undoStack().count(), 0);
	}

	// M without a selection, and M while simulating: no move mode, nothing changes.
	TEST_FUNCTION(nothingWithoutSelectionOrWhileSimulating)
	{
		TEST_START;
		using namespace MoveModeGuiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const QByteArray before = bytesOf(window);
		TEST_ASSERT(window.session().context().selection.empty());
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("edit.moveSelection"))->isEnabled());
		realKeyClick(window, view, Qt::Key_M);
		TEST_ASSERT(!floating(window));
		TEST_ASSERT(bytesOf(window) == before);

		TEST_ASSERT(selectCoil(window));
		TEST_ASSERT(window.actionHub().action(QStringLiteral("edit.moveSelection"))->isEnabled());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		window.session().setSelection({ kCoil });
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("edit.moveSelection"))->isEnabled());
		realKeyClick(window, view, Qt::Key_M);
		TEST_ASSERT(!floating(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
		TEST_ASSERT(!floating(window));
		TEST_ASSERT(bytesOf(window) == before);
		TEST_COMPARE(window.session().undoStack().count(), 0);
	}

	// The motor's part key is A (M is edit.moveSelection): A and a click place a motor; no shortcut clashes.
	TEST_FUNCTION(motorKeyIsA)
	{
		TEST_START;
		using namespace MoveModeGuiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		TEST_COMPARE(AppSettingsStore::instance().partShortcut(kMotor), QKeySequence(Qt::Key_A));
		TEST_COMPARE(window.actionHub().action(QStringLiteral("edit.moveSelection"))->shortcut(), QKeySequence(Qt::Key_M));
		TEST_ASSERT(AppSettingsStore::instance().findClash().isEmpty());

		TEST_ASSERT(realKeyClick(window, view, Qt::Key_A));
		TEST_ASSERT(dynamic_cast<PlaceTool*>(&view.tool()) != nullptr);
		TEST_ASSERT(instanceAt(window, QPoint(48, 16)) == nullptr);
		clickAt(view, QPointF(48, 16));
		const Instance* placed = instanceAt(window, QPoint(48, 16));
		TEST_ASSERT(placed && placed->definition == kMotor);
		TEST_COMPARE(window.session().undoStack().count(), 1);
		realKeyClick(window, view, Qt::Key_Escape);	// back to the select tool
	}

	// A settings.json that keeps M for the motor (saved before T-137): the motor gets its default A back, as M is
	// edit.moveSelection's now; nothing clashes.
	TEST_FUNCTION(savedMotorKeyGivesWay)
	{
		TEST_START;
		using namespace MoveModeGuiTestHelpers;
		AppSettingsStore& settings = AppSettingsStore::instance();
		{
			MainWindow window;	// registers the commands and the parts with the settings
			CS_UNUSED(window);
		}
		{
			SettingsFile old(QJsonObject{ { "partShortcuts", QJsonObject{ { kMotor.toString(QUuid::WithoutBraces), "M" } } } });
			TEST_COMPARE(settings.partShortcut(kMotor), QKeySequence(Qt::Key_A));
			TEST_COMPARE(settings.shortcut(QStringLiteral("edit.moveSelection")), QKeySequence(Qt::Key_M));
			TEST_ASSERT(settings.findClash().isEmpty());
		}
		{
			// A custom key that clashes with nothing stays.
			SettingsFile custom(QJsonObject{ { "partShortcuts", QJsonObject{ { kMotor.toString(QUuid::WithoutBraces), "Shift+J" } } } });
			TEST_COMPARE(settings.partShortcut(kMotor), QKeySequence(Qt::SHIFT | Qt::Key_J));
		}
		TEST_COMPARE(settings.partShortcut(kMotor), QKeySequence(Qt::Key_A));
	}
};

TEST_INSTANTIATE(TST_moveModeGui);

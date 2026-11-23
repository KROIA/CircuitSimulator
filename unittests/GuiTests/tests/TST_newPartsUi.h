// @file TST_newPartsUi.h
// @brief Lamp colour and new parts in the window (T-163, T-164, D-058): the Properties colour picker of H1 (latch)
// offers the six presets with "Other colour...", a preset is one undo step and tints the drawn lamp; the selector
// switch steps 0 -> I -> II by clicks in the simulation, a bound key selects a position, Properties shows the position;
// a position switch closes only while held; terminals placed with the place tool number themselves X1:1, X1:2, X1:3
// and the Properties row "Strip" moves one to X2. Latch example, unthreaded; no sleeps; synthetic input inside
// ForeignInputGuard, the window exposed first; the colour dialog is never opened.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_latchSlice.h"
#include "tests/TST_selectTool.h"
#include "tests/TST_simulationUi.h"
#include "tests/TST_wireAndPlaceTools.h"
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>

namespace NewPartsUiTestHelpers
{
	using namespace CircuitSimulator;

	const QString kSelector = QStringLiteral("ff3631ee-30de-5134-9231-ba7f2c95f8e0");
	const QString kPositionNo = QStringLiteral("744f9c94-0195-500c-871c-a737d388f030");
	const QString kTerminal = QStringLiteral("57a968b8-7f6a-5fc8-873a-39d329807a17");

	// The lamp H1's colour value; empty when it has none.
	inline QString colourOf(MainWindow& window, Id lamp)
	{
		const Definition* block = WireAndPlaceTestHelpers::root(window.session().context());
		const Instance* instance = block ? block->instance(lamp) : nullptr;
		if (!instance)
			return QStringLiteral("<none>");
		const auto found = instance->parameters.find(QStringLiteral("colour"));
		const QString* text = found == instance->parameters.end() ? nullptr : std::get_if<QString>(&found->second);
		return text ? *text : QString();
	}

	// Selects `instance` and lets the Properties panel rebuild.
	inline void select(MainWindow& window, Id instance)
	{
		window.session().setSelection({ instance });
		QApplication::processEvents();
		QApplication::processEvents();
	}

	inline double number(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok ? result.data.toDouble() : -1.0;
	}

	// The tag of `instance`'s device ("S3").
	inline QString tagOf(MainWindow& window, Id instance)
	{
		const Definition* block = WireAndPlaceTestHelpers::root(window.session().context());
		const Instance* placed = block ? block->instance(instance) : nullptr;
		const Device* device = placed ? block->device(placed->device()) : nullptr;
		return device ? device->tag : QString();
	}

	// The tag of `instance`'s device and its pin's designation, "X1:2".
	inline QString stripOf(MainWindow& window, Id instance)
	{
		const CommandContext& context = window.session().context();
		const Definition* block = WireAndPlaceTestHelpers::root(context);
		const Instance* placed = block ? block->instance(instance) : nullptr;
		const Device* device = placed ? block->device(placed->device()) : nullptr;
		if (!device)
			return QString();
		return device->tag + QLatin1Char(':') + block->terminal(context.project, { instance, 1 });
	}

	// The colour drawn at grid point `grid` of the sheet view.
	inline QColor pixelAt(SheetView& view, const QPointF& grid)
	{
		const QImage image = view.grab().toImage();
		const QPointF at = view.toViewport(grid) * image.devicePixelRatio();
		return image.pixelColor(at.toPoint());
	}
}

class TST_newPartsUi : public UnitTest::Test
{
	TEST_CLASS(TST_newPartsUi)
public:
	TST_newPartsUi()
		: Test("TST_newPartsUi")
	{
		ADD_TEST(TST_newPartsUi::lampColourPicker);
		ADD_TEST(TST_newPartsUi::selectorAndPositionSwitch);
		ADD_TEST(TST_newPartsUi::terminalNumbering);
	}

private:
	TEST_FUNCTION(lampColourPicker)
	{
		TEST_START;
		using namespace NewPartsUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Id lamp = WireAndPlaceTestHelpers::instanceAt(window, { 30, 15 });
		TEST_ASSERT(lamp != 0);
		SheetView& view = window.sheetView();
		const QColor yellow = pixelAt(view, QPointF(30.4, 15));	// inside the circle, off the cross

		// Six presets and "Other colour...", at yellow (the default).
		select(window, lamp);
		QComboBox* combo = UnitTest::Gui::find<QComboBox>("properties.parameter.colour");
		TEST_ASSERT(combo != nullptr);
		if (!combo)
			return;
		TEST_COMPARE(combo->count(), 7);
		TEST_COMPARE(combo->currentIndex(), 2);
		TEST_COMPARE(combo->itemData(0).toString(), QString("#e03131"));
		TEST_ASSERT(!combo->itemData(6).isValid());	// "Other colour..."
		TEST_ASSERT(!combo->itemIcon(0).isNull());

		// Red: one undo step; the combo shows it after the rebuild; the lamp is drawn reddish.
		const int steps = window.session().undoStack().count();
		combo->setCurrentIndex(0);
		QApplication::processEvents();
		TEST_COMPARE(colourOf(window, lamp), QString("#e03131"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		combo = UnitTest::Gui::find<QComboBox>("properties.parameter.colour");
		TEST_ASSERT(combo && combo->currentIndex() == 0);
		window.session().setSelection({});
		QApplication::processEvents();
		const QColor red = pixelAt(view, QPointF(30.4, 15));
		TEST_ASSERT_M(red.red() > red.green() + 20 && red != yellow, red.name().toStdString() + " vs " + yellow.name().toStdString());

		// Undo: the default again.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(colourOf(window, lamp), QString());
		QApplication::processEvents();
		TEST_COMPARE(pixelAt(view, QPointF(30.4, 15)), yellow);
	}

	TEST_FUNCTION(selectorAndPositionSwitch)
	{
		TEST_START;
		using namespace NewPartsUiTestHelpers;
		using LatchSliceTestHelpers::advance;
		using LatchSliceTestHelpers::flag;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		ProjectSession& session = window.session();
		const CommandResult selector = session.run(QStringLiteral("edit.place"), { { "definition", kSelector }, { "x", 40 }, { "y", 8 } });
		const CommandResult position = session.run(QStringLiteral("edit.place"), { { "definition", kPositionNo }, { "x", 48 }, { "y", 8 } });
		TEST_ASSERT(selector.ok && position.ok);
		const Id s3 = Id(selector.data.toULongLong());
		const Id b1 = Id(position.data.toULongLong());
		const QString selectorTag = tagOf(window, s3);
		const QString switchTag = tagOf(window, b1);
		TEST_COMPARE(switchTag, QString("B1"));
		// F7 selects position II (a hold binding of select2).
		TEST_ASSERT(session.run(QStringLiteral("edit.setActionBinding"),
								{ { "instance", QStringLiteral("#%1").arg(s3) }, { "key", "select2" },
								  { "binding", QVariantList{ QVariantMap{ { "kind", "key" }, { "key", "F7" }, { "mode", "hold" } } } } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		SheetView& view = window.sheetView();
		const std::optional<QPointF> atSelector = view.viewportPosition(s3);
		const std::optional<QPointF> atSwitch = view.viewportPosition(b1);
		TEST_ASSERT(atSelector && atSwitch);
		if (!atSelector || !atSwitch)
			return;

		// Clicks step 0 -> I -> II -> 0; the position latches.
		TEST_ASSERT(advance(session, 0.1));
		TEST_COMPARE(number(session, selectorTag + ".position"), 0.0);
		for (const double expected : { 1.0, 2.0, 0.0, 1.0 })
		{
			LatchSliceTestHelpers::press(view, *atSelector);
			TEST_ASSERT(advance(session, 0.1));
			LatchSliceTestHelpers::release(view, *atSelector);
			TEST_ASSERT(advance(session, 0.1));
			TEST_COMPARE(number(session, selectorTag + ".position"), expected);
		}
		select(window, s3);
		QLabel* state = UnitTest::Gui::find<QLabel>("properties.live.text.state");
		TEST_ASSERT(state != nullptr);
		if (state)
			TEST_ASSERT_M(state->text().endsWith(QStringLiteral(" I")), state->text().toStdString());

		// F7: position II.
		SimulationUiTestHelpers::keyPress(window, view, Qt::Key_F7);
		TEST_ASSERT(advance(session, 0.1));
		SimulationUiTestHelpers::keyRelease(view, Qt::Key_F7);
		TEST_ASSERT(advance(session, 0.1));
		TEST_COMPARE(number(session, selectorTag + ".position"), 2.0);
		QApplication::processEvents();
		if (state)
			TEST_ASSERT_M(state->text().endsWith(QStringLiteral(" II")), state->text().toStdString());

		// The position switch B1 is closed only while held.
		TEST_ASSERT(!flag(session, switchTag + ".closed"));
		LatchSliceTestHelpers::press(view, *atSwitch);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(flag(session, switchTag + ".closed"));
		LatchSliceTestHelpers::release(view, *atSwitch);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, switchTag + ".closed"));
		window.session().setSelection({});
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
	}

	TEST_FUNCTION(terminalNumbering)
	{
		TEST_START;
		using namespace NewPartsUiTestHelpers;
		using WireAndPlaceTestHelpers::clickGrid;
		using WireAndPlaceTestHelpers::instanceAt;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		SheetView& view = window.sheetView();
		QAction* place = WireAndPlaceTestHelpers::partAction(window, kTerminal);
		TEST_ASSERT(place != nullptr);
		if (!place)
			return;
		const int steps = window.session().undoStack().count();
		place->trigger();
		QApplication::processEvents();
		for (int k = 0; k < 3; ++k)
			clickGrid(view, QPointF(40 + 2 * k, 24));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		const Id first = instanceAt(window, { 40, 24 });
		const Id second = instanceAt(window, { 42, 24 });
		const Id third = instanceAt(window, { 44, 24 });
		TEST_ASSERT(first != 0 && second != 0 && third != 0);
		TEST_COMPARE(window.session().undoStack().count(), steps + 3);
		TEST_COMPARE(stripOf(window, first), QString("X1:1"));
		TEST_COMPARE(stripOf(window, second), QString("X1:2"));
		TEST_COMPARE(stripOf(window, third), QString("X1:3"));

		// The Strip row moves the third terminal to X2 (X2:1) in one step; undo returns it.
		select(window, third);
		QLineEdit* strip = UnitTest::Gui::find<QLineEdit>("properties.strip");
		TEST_ASSERT(strip != nullptr && strip->text() == QStringLiteral("X1"));
		TEST_ASSERT(UnitTest::Gui::find<QLineEdit>("properties.tag") == nullptr);
		if (!strip)
			return;
		strip->setText(QStringLiteral("X2"));
		emit strip->editingFinished();
		QApplication::processEvents();
		TEST_COMPARE(stripOf(window, third), QString("X2:1"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 4);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(stripOf(window, third), QString("X1:3"));
		window.session().setSelection({});
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_newPartsUi);

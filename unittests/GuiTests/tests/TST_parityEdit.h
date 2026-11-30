// @file TST_parityEdit.h
// @brief Web-app parity, editing side (T-058; design-planning "Web-app parity baseline"): auto-tag on placing,
// the "unbound" marker until the bind tool binds the contact, a rename through the Properties panel that keeps the
// contacts working, the status-bar hints per mode, and the latch drawn from scratch with the tools, tagged and bound
// through the GUI and then operated. MainWindow, unthreaded (sim.advance drives the time); no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/ParityHelpers.h"
#include "tests/TST_propertiesPanel.h"
#include "tests/TST_wireAndPlaceTools.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QTemporaryDir>

namespace ParityEditTestHelpers
{
	using namespace CircuitSimulator;
	using namespace ParityTestHelpers;

	// Arms the place tool with the part key `key` and clicks at `at`; the new instance (0 on failure).
	inline Id placeWithKey(MainWindow& window, Qt::Key part, const QPoint& at)
	{
		if (!key(window, QKeySequence(part)) || !dynamic_cast<PlaceTool*>(&window.sheetView().tool()))
			return 0;
		clickGrid(window.sheetView(), QPointF(at));
		return instanceAt(window, at);
	}

	// Selects `instance` with a click and renames its device through the Properties panel's tag field.
	inline bool renameInPanel(MainWindow& window, Id instance, const QString& tag)
	{
		if (!window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok)
			return false;
		QApplication::processEvents();
		window.sheetView().fit();	// the panel took room from the view
		if (!clickInstance(window.sheetView(), instance))
			return false;
		// The form of this selection (not the one before): its tag field shows the current tag.
		const QString current = tagOf(window, instance);
		QLineEdit* field = nullptr;
		UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			field = UnitTest::Gui::find<QLineEdit>("properties.tag");
			return field && field->isVisible() && field->text() == current;
		});
		return field && field->text() == current && PropertiesPanelTestHelpers::enter(field, tag);
	}

	// Pixels of `warn` left of an instance's box, where its tag (or "unbound") goes since T-216 (the latch embeds that
	// contact since its re-sync in T-224).
	inline int warnBesideTag(MainWindow& window, Id instance)
	{
		SheetView& view = window.sheetView();
		const QRectF box = boxOf(window, instance);
		const QImage image = shot(view);
		return count(view, image, QRectF(box.left() - 4, box.center().y() - 0.5, 4, 1), themeOf(view).warn, 60);
	}

	inline int labelBesideTag(MainWindow& window, Id instance)
	{
		SheetView& view = window.sheetView();
		const QRectF box = boxOf(window, instance);
		const QImage image = shot(view);
		return count(view, image, QRectF(box.left() - 4, box.center().y() - 0.5, 4, 1), themeOf(view).label, 60);
	}
}

class TST_parityEdit : public UnitTest::Test
{
	TEST_CLASS(TST_parityEdit)
public:
	TST_parityEdit()
		: Test("TST_parityEdit")
	{
		ADD_TEST(TST_parityEdit::autoTagOnPlace);
		ADD_TEST(TST_parityEdit::unboundMarkerUntilBound);
		ADD_TEST(TST_parityEdit::renameKeepsLinksWorking);
		ADD_TEST(TST_parityEdit::statusHintsFollowMode);
		ADD_TEST(TST_parityEdit::latchDrawnBoundAndRun);
	}

private:
	// Web app autoTag(): a part with a tag letter gets the letter with the lowest free number; contacts start
	// unbound; a duplicated contact stays bound to its coil, a duplicated part gets its own new tag. (The desktop
	// letters follow C6, e.g. P for a lamp and K for a timer relay; the numbering is the web app's.)
	TEST_FUNCTION(autoTagOnPlace)
	{
		TEST_START;
		using namespace ParityEditTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, QStringLiteral(":/examples/latch.csim")));	// G1 S1 S2 K1 M1 T1 H1
		SheetView& view = window.sheetView();
		showArea(view, QRectF(-1, 1, 56, 22));	// the latch and the free room right of it

		const struct
		{
			Qt::Key key;
			QPoint at;
			const char* tag;
		} parts[] = {
			{ Qt::Key_L, { 40, 6 }, "P1" },	 { Qt::Key_L, { 44, 6 }, "P2" }, { Qt::Key_6, { 48, 6 }, "Q1" }, { Qt::Key_9, { 52, 6 }, "K2" },
			{ Qt::Key_1, { 40, 16 }, "G2" }, { Qt::Key_3, { 44, 16 }, "S3" }, { Qt::Key_A, { 48, 16 }, "M2" },
		};
		for (const auto& part : parts)
		{
			const Id placed = placeWithKey(window, part.key, part.at);
			TEST_ASSERT_M(placed != 0, std::string("placed ") + part.tag);
			TEST_COMPARE(tagOf(window, placed), QString::fromLatin1(part.tag));
		}
		// A contact has no tag letter: it starts unbound, without a device.
		const Id contact = placeWithKey(window, Qt::Key_7, { 52, 16 });
		TEST_ASSERT(contact != 0);
		TEST_COMPARE(partOf(window, contact)->device(), Id(0));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(dynamic_cast<SelectTool*>(&view.tool()) != nullptr);

		// Duplicate (Ctrl+D, then a click) of a bound contact keeps its coil; of a lamp, the next free tag.
		const Id k1Contact = 10;	// K1's self-hold contact
		TEST_ASSERT(clickInstance(view, k1Contact));
		TEST_ASSERT(key(window, QKeySequence(Qt::CTRL | Qt::Key_D)));
		clickGrid(view, QPointF(view.cursorGrid()));	// the copy follows the mouse until a click places it (T-138)
		std::vector<Id> copy = window.session().context().selection;
		TEST_ASSERT(copy.size() == 1 && copy.front() != k1Contact);
		if (copy.size() == 1)
			TEST_COMPARE(partOf(window, copy.front())->device(), partOf(window, k1Contact)->device());
		TEST_ASSERT(clickInstance(view, instanceAt(window, { 40, 6 })));
		TEST_ASSERT(key(window, QKeySequence(Qt::CTRL | Qt::Key_D)));
		clickGrid(view, QPointF(view.cursorGrid()));	// the copy follows the mouse until a click places it (T-138)
		copy = window.session().context().selection;
		TEST_ASSERT(copy.size() == 1);
		if (copy.size() == 1)
			TEST_COMPARE(tagOf(window, copy.front()), QString("P3"));
	}

	// Web app drawComp(): a contact without a tag shows "unbound" in the warning colour where its tag goes; once
	// bound it shows the coil's tag in the label colour.
	TEST_FUNCTION(unboundMarkerUntilBound)
	{
		TEST_START;
		using namespace ParityEditTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, QStringLiteral(":/examples/latch.csim")));
		SheetView& view = window.sheetView();
		showArea(view, QRectF(-1, 1, 42, 23));
		const Id bound = 10;	// K1's self-hold contact: no marker
		TEST_COMPARE(warnBesideTag(window, bound), 0);

		const Id contact = placeWithKey(window, Qt::Key_7, { 37, 12 });
		TEST_ASSERT(contact != 0);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ contact });
		const int marker = warnBesideTag(window, contact);
		TEST_ASSERT_M(marker > 5, "\"unbound\" in the warning colour, pixels " + std::to_string(marker));

		// The bind tool from the selection (key B), then a click on K1's coil: the marker gives way to the tag.
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_B)));
		TEST_ASSERT(dynamic_cast<BindTool*>(&view.tool()) != nullptr);
		TEST_ASSERT(clickPart(view, QStringLiteral("K1")));
		TEST_COMPARE(tagOf(window, contact), QString("K1"));
		TEST_COMPARE(warnBesideTag(window, contact), 0);
		TEST_ASSERT(labelBesideTag(window, contact) > 5);

		// Undo brings the marker back.
		TEST_ASSERT(key(window, QKeySequence(Qt::CTRL | Qt::Key_Z)));
		TEST_COMPARE(partOf(window, contact)->device(), Id(0));
		TEST_ASSERT(warnBesideTag(window, contact) > 5);
	}

	// Web app setTag(): renaming a coil renames its contacts with it, so they keep working: K1 renamed K7 in the
	// Properties panel, then the latch still latches and the motor still runs through the renamed contacts.
	TEST_FUNCTION(renameKeepsLinksWorking)
	{
		TEST_START;
		using namespace ParityEditTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, QStringLiteral(":/examples/latch.csim")));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		const Id coil = 8;
		TEST_ASSERT(renameInPanel(window, coil, QStringLiteral("K7")));
		TEST_COMPARE(tagOf(window, coil), QString("K7"));
		for (const Id contact : { Id(10), Id(11), Id(14) })
			TEST_COMPARE(tagOf(window, contact), QString("K7"));
		TEST_ASSERT(!view.viewportPosition(QStringLiteral("K1")).has_value());

		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(session.context().simulating());
		const QPointF s2 = view.viewportPosition(QStringLiteral("S2")).value_or(QPointF());
		press(view, s2);
		TEST_ASSERT(advance(session, 0.1));
		release(view, s2);
		TEST_ASSERT(advance(session, 0.5));
		TEST_ASSERT_M(flag(session, QStringLiteral("K7.output")), "K7 holds itself through its renamed contact");
		TEST_ASSERT_M(flag(session, QStringLiteral("M1.on")), "the motor runs through K7's contact");
		const QPointF s1 = view.viewportPosition(QStringLiteral("S1")).value_or(QPointF());
		press(view, s1);
		TEST_ASSERT(advance(session, 0.1));
		release(view, s1);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, QStringLiteral("K7.output")));
		TEST_ASSERT(!flag(session, QStringLiteral("M1.on")));
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(!session.context().simulating());
	}

	// Web app status line: one hint per mode. Select, the place tool (with its turn), back to select with Esc, the
	// simulation with Space and back. (Wire: TST_wireAndPlaceTools::wireToolHintInStatusBar; bind, orange:
	// TST_bindTool::multiBindWithShift; short circuit, red: TST_messagesPanel::shortCircuitShowsErrorState.)
	TEST_FUNCTION(statusHintsFollowMode)
	{
		TEST_START;
		using namespace ParityEditTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, QStringLiteral(":/examples/latch.csim")));
		SheetView& view = window.sheetView();
		QLabel* hint = UnitTest::Gui::find<QLabel>("statusBar.hint");
		QLabel* mode = UnitTest::Gui::find<QLabel>("statusBar.mode");
		TEST_ASSERT(hint && mode);
		if (!hint || !mode)
			return;
		const QString selectHint = hint->text();
		const QString editMode = mode->text();
		TEST_ASSERT(!selectHint.isEmpty());
		TEST_COMPARE(selectHint, view.tool().statusHint());

		// Placing: the part tool's hint, which follows the turn (R).
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_L)));
		PlaceTool* place = dynamic_cast<PlaceTool*>(&view.tool());
		TEST_ASSERT(place != nullptr);
		if (!place)
			return;
		const QString placeHint = hint->text();
		TEST_ASSERT(placeHint != selectHint);
		TEST_COMPARE(placeHint, place->statusHint());
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));
		TEST_ASSERT(hint->text() != placeHint);
		TEST_COMPARE(hint->text(), place->statusHint());
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_COMPARE(hint->text(), selectHint);

		// Simulation: the operate tool's hint and the mode.
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(window.session().context().simulating());
		OperateTool* operate = dynamic_cast<OperateTool*>(&view.tool());
		TEST_ASSERT(operate != nullptr);
		if (operate)
			TEST_COMPARE(hint->text(), operate->statusHint());
		TEST_ASSERT(hint->text() != selectHint);
		TEST_ASSERT(mode->text() != editMode);
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_COMPARE(hint->text(), selectHint);
		TEST_COMPARE(mode->text(), editMode);
	}

	// The latch drawn from scratch with the hooks (T-042's drawing, here finished through the GUI): parts by their
	// keys, wires with the wire tool, the timer and the lamp renamed in the Properties panel, K1's contacts bound
	// with B and Shift+click, the timer contact bound to the timer by clicking it. Then operated: S2 latches K1,
	// H1 lights after the timer, S1 releases.
	TEST_FUNCTION(latchDrawnBoundAndRun)
	{
		TEST_START;
		using namespace ParityEditTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = WireAndPlaceTestHelpers::emptyProject(dir);
		TEST_ASSERT(!path.isEmpty());
		MainWindow window;
		TEST_ASSERT(open(window, path));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -2));

		// Parts by their keys at the example's places.
		const struct
		{
			Qt::Key key;
			QPoint at;
		} parts[] = {
			{ Qt::Key_1, { 2, 10 } },  { Qt::Key_3, { 8, 7 } },	 { Qt::Key_2, { 8, 12 } }, { Qt::Key_6, { 8, 17 } },
			{ Qt::Key_7, { 12, 12 } }, { Qt::Key_7, { 18, 8 } }, { Qt::Key_A, { 18, 15 } }, { Qt::Key_7, { 24, 8 } },
			{ Qt::Key_9, { 24, 15 } }, { Qt::Key_7, { 30, 8 } }, { Qt::Key_L, { 30, 15 } },
		};
		for (const auto& part : parts)
			TEST_ASSERT_M(placeWithKey(window, part.key, part.at) != 0, "placed at " + std::to_string(part.at.x()) + "," + std::to_string(part.at.y()));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));

		// Wires with the wire tool (W): a click per corner; the click on the last point, a pin, completes the chain
		// (T-093).
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_W)));
		TEST_ASSERT(dynamic_cast<WireTool*>(&view.tool()) != nullptr);
		const std::vector<std::vector<QPoint>> chains = {
			{ { 2, 8 }, { 2, 4 }, { 30, 4 }, { 30, 6 } },	 { { 8, 4 }, { 8, 5 } },	 { { 18, 4 }, { 18, 6 } },	 { { 24, 4 }, { 24, 6 } },
			{ { 12, 10 }, { 8, 9 } },						 { { 12, 14 }, { 8, 15 } },	 { { 2, 12 }, { 2, 20 }, { 30, 20 }, { 30, 17 } },
			{ { 8, 19 }, { 8, 20 } },						 { { 18, 17 }, { 18, 20 } }, { { 24, 17 }, { 24, 20 } }, { { 18, 10 }, { 18, 13 } },
			{ { 24, 10 }, { 24, 13 } },						 { { 30, 10 }, { 30, 13 } },
		};
		for (const std::vector<QPoint>& chain : chains)
		{
			for (const QPoint& point : chain)
				clickGrid(view, QPointF(point));
		}
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(dynamic_cast<SelectTool*>(&view.tool()) != nullptr);

		// Auto tags: the coil got Q1 (IEC 81346-2, T-102), the timer relay K1 and the lamp P1; renamed as in the
		// example through the panel.
		const Id coil = instanceAt(window, { 8, 17 });
		const Id timer = instanceAt(window, { 24, 15 });
		const Id lamp = instanceAt(window, { 30, 15 });
		const Id timerContact = instanceAt(window, { 30, 8 });
		TEST_COMPARE(tagOf(window, coil), QString("Q1"));
		TEST_COMPARE(tagOf(window, timer), QString("K1"));
		TEST_COMPARE(tagOf(window, lamp), QString("P1"));
		TEST_ASSERT(renameInPanel(window, timer, QStringLiteral("T1")));
		TEST_ASSERT(renameInPanel(window, lamp, QStringLiteral("H1")));
		TEST_ASSERT(renameInPanel(window, coil, QStringLiteral("K1")));
		TEST_COMPARE(tagOf(window, timer), QString("T1"));
		TEST_COMPARE(tagOf(window, lamp), QString("H1"));

		// K1's three contacts: B on the coil, Shift+click on each, Esc.
		TEST_ASSERT(clickInstance(view, coil));
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_B)));
		TEST_ASSERT(dynamic_cast<BindTool*>(&view.tool()) != nullptr);
		for (const QPoint& at : { QPoint(12, 12), QPoint(18, 8), QPoint(24, 8) })
		{
			TEST_ASSERT(clickInstance(view, instanceAt(window, at), Qt::ShiftModifier));
			TEST_COMPARE(tagOf(window, instanceAt(window, at)), QString("K1"));
		}
		TEST_ASSERT(dynamic_cast<BindTool*>(&view.tool()) != nullptr);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		// The timer contact: B on it, a click on the timer.
		TEST_ASSERT(clickInstance(view, timerContact));
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_B)));
		TEST_ASSERT(clickInstance(view, timer));
		TEST_COMPARE(tagOf(window, timerContact), QString("T1"));
		TEST_ASSERT(dynamic_cast<SelectTool*>(&view.tool()) != nullptr);

		// The drawing is the example: the same nets and devices.
		Project example;
		Diagnostic problem;
		TEST_ASSERT(loadProject(QStringLiteral(":/examples/latch.csim"), example, problem));
		TEST_ASSERT(WireAndPlaceTestHelpers::modelNets(session.context().project) == WireAndPlaceTestHelpers::modelNets(example));
		std::map<QString, QString> drawnTags;
		std::map<QString, QString> exampleTags;
		TEST_ASSERT(WireAndPlaceTestHelpers::compiledNets(session.context().project, &drawnTags) == WireAndPlaceTestHelpers::compiledNets(example, &exampleTags));
		TEST_ASSERT(drawnTags == exampleTags);

		// Operated with the mouse: S2 latches K1, the timer lights H1, S1 releases.
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(session.context().simulating());
		const QPointF s2 = view.viewportPosition(QStringLiteral("S2")).value_or(QPointF());
		const QPointF s1 = view.viewportPosition(QStringLiteral("S1")).value_or(QPointF());
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, QStringLiteral("K1.output")));
		press(view, s2);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(flag(session, QStringLiteral("K1.output")));
		TEST_ASSERT(flag(session, QStringLiteral("M1.on")));
		release(view, s2);
		TEST_ASSERT(advance(session, 1.0));
		TEST_ASSERT_M(flag(session, QStringLiteral("K1.output")), "K1 holds itself");
		TEST_ASSERT(!flag(session, QStringLiteral("H1.on")));
		TEST_ASSERT(advance(session, 2.5));
		TEST_ASSERT_M(flag(session, QStringLiteral("H1.on")), "H1 lights after the timer");
		press(view, s1);
		TEST_ASSERT(advance(session, 0.1));
		release(view, s1);
		TEST_ASSERT(advance(session, 0.2));
		TEST_ASSERT(!flag(session, QStringLiteral("K1.output")));
		TEST_ASSERT(!flag(session, QStringLiteral("M1.on")));
		TEST_ASSERT(!flag(session, QStringLiteral("H1.on")));
		TEST_COMPARE(session.context().runner->stimulusLog().size(), size_t(4));
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(!session.context().simulating());
	}
};

TEST_INSTANTIATE(TST_parityEdit);

// @file TST_logicParts.h
// @brief The logic library in the window (T-198): the component browser shows its parts in the Logic group (gates,
// operating and display parts, the logic variants included); an AND and two logic switches placed from the browser, an
// indicator on the AND's output, wired, simulated: clicks on the switches toggle them and the indicator follows the
// AND of both. Unthreaded; sim.advance drives the time; no sleeps; no dialog or menu opens.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/TST_m3Helpers.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QToolButton>

namespace LogicPartsTestHelpers
{
	using namespace CircuitSimulator;

	// stableId of the logic library's part types (logic-basics.csim).
	inline const QString kAnd2 = QStringLiteral("dc4a3fa8-078f-5b19-a4d6-dd0f7fd00462");
	inline const QString kAnd3 = QStringLiteral("7b84d453-2292-5033-a6ec-7fcaf70cacdd");	// removed by T-234
	inline const QString kLogicSwitch = QStringLiteral("ff0191ab-5d91-5938-84e3-b69575d01dce");
	inline const QString kIndicator = QStringLiteral("e830ec5c-857b-5c97-9599-3bb8ec78a181");
	inline const QString kClockEnable = QStringLiteral("4f7a1623-3025-5076-819c-59993b1ed5f3");

	inline QVariantList points(std::initializer_list<QPoint> list)
	{
		QVariantList result;
		for (const QPoint& p : list)
			result.push_back(QVariantList{ p.x(), p.y() });
		return result;
	}

	// The part of the component browser tile `definition` placed at `at` (a click on the tile arms the place tool, a
	// click on the sheet places, Esc returns to the select tool); its instance id, 0 when it failed.
	inline Id placeFromBrowser(MainWindow& window, const QString& definition, const QPoint& at)
	{
		QToolButton* tile = window.componentBrowser().tile(definition);
		if (!tile || !UnitTest::Gui::click(tile))
			return 0;
		ParityTestHelpers::clickGrid(window.sheetView(), QPointF(at));
		UnitTest::Gui::keyClick(&window.sheetView(), Qt::Key_Escape);
		return ParityTestHelpers::instanceAt(window, at);
	}

	// The widget's nearest ancestor (or itself) whose object name starts with `prefix`; empty when there is none.
	inline QString ancestorName(QWidget* widget, const QString& prefix)
	{
		for (QWidget* at = widget; at; at = at->parentWidget())
			if (at->objectName().startsWith(prefix))
				return at->objectName();
		return QString();
	}
}

class TST_logicParts : public UnitTest::Test
{
	TEST_CLASS(TST_logicParts)
public:
	TST_logicParts()
		: Test("TST_logicParts")
	{
		ADD_TEST(TST_logicParts::browserShowsLogicParts);
		ADD_TEST(TST_logicParts::switchesDriveAndIndicator);
	}

private:
	// The window loads both standard libraries; the browser lists the logic parts in the Logic group, in the categories
	// Gates and Operating and display; the logic variant (clock with enable) has a tile and an action. The AND has no
	// variants since T-234.
	TEST_FUNCTION(browserShowsLogicParts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace LogicPartsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.session().context().libraries.size() >= 2);
		TEST_ASSERT(showPanel(window, QStringLiteral("library")));
		TEST_ASSERT(window.componentBrowser().tile(kAnd3) == nullptr);
		for (const QString& part : { kAnd2, kLogicSwitch, kIndicator, kClockEnable })
		{
			QToolButton* tile = window.componentBrowser().tile(part);
			TEST_ASSERT_M(tile != nullptr, "tile " + part.toStdString());
			if (!tile)
				continue;
			TEST_COMPARE(ancestorName(tile, QStringLiteral("componentBrowser.group.")).section(QLatin1Char('.'), 0, 2),
						 QStringLiteral("componentBrowser.group.logic"));
			TEST_ASSERT_M(window.findChild<QAction*>(QStringLiteral("tool.place.") + part) != nullptr, "action " + part.toStdString());
		}
		QToolButton* gate = window.componentBrowser().tile(kAnd2);
		QToolButton* lamp = window.componentBrowser().tile(kIndicator);
		TEST_ASSERT(gate && lamp);
		if (gate && lamp)
		{
			TEST_COMPARE(ancestorName(gate, QStringLiteral("componentBrowser.group.logic.")), QStringLiteral("componentBrowser.group.logic.logic.gates"));
			TEST_COMPARE(ancestorName(lamp, QStringLiteral("componentBrowser.group.logic.")), QStringLiteral("componentBrowser.group.logic.logic.operate"));
		}
	}

	// S1 and S2 (logic switches) into the AND K1, its output on the indicator P1. Simulating, a click on S1 alone leaves
	// P1 dark, a click on S2 too lights it, a second click on S1 darkens it again.
	TEST_FUNCTION(switchesDriveAndIndicator)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace LogicPartsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.new")));
		SheetView& view = window.sheetView();
		view.setZoom(2, QPointF());
		view.setOrigin(QPointF(0, 0));
		TEST_ASSERT(showPanel(window, QStringLiteral("library")));

		// K1 at (20, 10): IN1 (17, 9), IN2 (17, 11), OUT (23, 10). S1 at (8, 6): OUT (11, 6); S2 at (8, 14): OUT (11, 14).
		// P1 at (30, 10): IN (28, 10).
		const Id k1 = placeFromBrowser(window, kAnd2, QPoint(20, 10));
		const Id s1 = placeFromBrowser(window, kLogicSwitch, QPoint(8, 6));
		const Id s2 = placeFromBrowser(window, kLogicSwitch, QPoint(8, 14));
		const Id p1 = placeFromBrowser(window, kIndicator, QPoint(30, 10));
		TEST_ASSERT(k1 && s1 && s2 && p1);
		if (!k1 || !s1 || !s2 || !p1)
			return;
		for (const QVariantList& wire : { points({ { 11, 6 }, { 14, 6 }, { 14, 9 }, { 17, 9 } }), points({ { 11, 14 }, { 14, 14 }, { 14, 11 }, { 17, 11 } }),
										  points({ { 23, 10 }, { 28, 10 } }) })
			TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", wire } }).ok);
		const QString gateTag = ParityTestHelpers::tagOf(window, k1);
		const QString lampTag = ParityTestHelpers::tagOf(window, p1);
		TEST_COMPARE(gateTag, QStringLiteral("K1"));
		TEST_COMPARE(lampTag, QStringLiteral("P1"));
		TEST_COMPARE(ParityTestHelpers::tagOf(window, s1), QStringLiteral("S1"));
		TEST_COMPARE(ParityTestHelpers::tagOf(window, s2), QStringLiteral("S2"));

		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.01));
		TEST_ASSERT(!ParityTestHelpers::flag(session, lampTag + QStringLiteral(".on")));

		TEST_ASSERT(ParityTestHelpers::clickInstance(view, s1));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.01));
		TEST_ASSERT(ParityTestHelpers::flag(session, QStringLiteral("S1.on")));
		TEST_ASSERT(!ParityTestHelpers::flag(session, lampTag + QStringLiteral(".on")));

		TEST_ASSERT(ParityTestHelpers::clickInstance(view, s2));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.01));
		TEST_ASSERT(ParityTestHelpers::flag(session, QStringLiteral("S2.on")));
		TEST_ASSERT(ParityTestHelpers::flag(session, lampTag + QStringLiteral(".on")));
		TEST_COMPARE(ParityTestHelpers::signal(session, gateTag + QStringLiteral(".OUT")).toBool(), true);

		TEST_ASSERT(ParityTestHelpers::clickInstance(view, s1));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.01));
		TEST_ASSERT(!ParityTestHelpers::flag(session, QStringLiteral("S1.on")));
		TEST_ASSERT(!ParityTestHelpers::flag(session, lampTag + QStringLiteral(".on")));

		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_logicParts);

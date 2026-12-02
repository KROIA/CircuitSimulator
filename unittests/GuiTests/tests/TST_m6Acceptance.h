// @file TST_m6Acceptance.h
// @brief The GUI M6 acceptance suite (T-211): one test per M6 item, each starting from a clean start (File > New or a
// built-in example through File > Open Example) and driven the way a user does: the component browser, the Simulation
// ribbon, clicks and presses on the symbols, the operate tool's menu (Add to Scope), the Properties panel, Tools >
// Automation (Scripts and Tests panels and their buttons), the command palette by its shortcut. Core APIs are only read
// (query.signal, the frame, the model); scene setup of the parts around the one under test goes through edit.place /
// edit.addWire (as TST_m4Acceptance / TST_m5Acceptance do), and file-taking actions use the panels' path-taking methods
// (no file dialog). The unit-level detail stays with each item's own tests (TST_logicParts, TST_logicVisualsUi,
// TST_replayUi, TST_automationUi, TST_commandPalette, TST_m6DoneWhen).
// Items: every logic part kind placed from the browser and wired (T-198, T-199), X and Z on wires, tooltip, Properties
// and display (T-197, T-201), each bridge kind di/do/relay/ai/ao in a circuit (T-200), Scope logic lanes bit/int/X/Z
// (T-201), a macro from the Scripts dock (T-206), a test from the Tests panel passing and failing (T-206), replay and
// save as test script (T-204), the command palette for a command, a device tag and a library part (T-207), and the M6
// done-when again from a clean start (T-208).
//
// Gap tests document M6 behaviour that does not work through the GUI. They are registered always but skip with a
// message unless the environment variable CS_M6_GAPS is set; each names its proposed issue.
//
// Unthreaded simulation (sim.advance drives the time) unless a test needs the threaded runner (replay, Run Visibly).
// Synthetic input inside a ForeignInputGuard, the window exposed first; condition-based waits only, no sleeps; menus
// are built and deleted, never shown; the palette is closed by a guard; no dialog opens.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/ExampleHelpers.h"
#include "tests/ParityHelpers.h"
#include "tests/TST_m4Helpers.h"
#include "tests/TST_m5Acceptance.h"
#include "tests/TST_logicParts.h"
#include "tests/TST_logicVisualsUi.h"
#include "tests/TST_replayUi.h"
#include "tests/TST_automationUi.h"
#include "tests/TST_commandPalette.h"
#include "tests/TST_m6DoneWhen.h"
#include "render/TraceRenderer.h"
#include "ui/OperateTool.h"
#include "ui/ScopePanel.h"
#include <QApplication>
#include <QDockWidget>
#include <QFile>
#include <QJsonObject>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QTemporaryDir>
#include <algorithm>
#include <QToolButton>
#include <QTreeWidget>
#include <cmath>
#include <map>
#include <vector>

namespace M6AcceptanceTestHelpers
{
	using namespace CircuitSimulator;
	using M4TestHelpers::waitUntil;

	// stableId of the logic library's parts used around the parts under test (logic-basics.csim).
	inline const QString kLogicSwitch = QStringLiteral("ff0191ab-5d91-5938-84e3-b69575d01dce");
	inline const QString kIndicator = QStringLiteral("e830ec5c-857b-5c97-9599-3bb8ec78a181");
	inline const QString kAnd2 = QStringLiteral("dc4a3fa8-078f-5b19-a4d6-dd0f7fd00462");
	inline const QString kConstInt = QStringLiteral("f757a88b-f2bb-54cf-9f21-087a0823167e");
	inline const QString kConstReal = QStringLiteral("ce1b3fbd-ccc9-5a37-bc8f-76bf4167bb6b");
	inline const QString kDisplay = QStringLiteral("33a168bb-06ec-5a82-a3a2-b9506252e348");		// Numeric display (int)
	inline const QString kDisplayReal = QStringLiteral("d32d8c6e-2655-55f3-984b-ac7d7227c13a");	// Numeric display (real)
	inline const QString kDivInt = QStringLiteral("dd1f9643-9565-5ee5-8cb5-0cf266eb5704");
	inline const QString kCtu = QStringLiteral("222769d2-5576-5ca5-8a5d-e3a152d87528");
	inline const QString kClock = QStringLiteral("e0af91b9-a046-5fdb-8b90-1bcec2f01542");
	inline const QString kTon = QStringLiteral("1c9da950-42f8-5824-b856-f3ee799424a7");
	// The bridges (T-200).
	inline const QString kDi = QStringLiteral("145d2189-94b2-5749-95ed-772365a482f5");
	inline const QString kDo = QStringLiteral("00d17b70-e403-5a18-b98b-858bcaaf5c2b");
	inline const QString kRelay = QStringLiteral("5e40d9b6-0ce5-5b62-93c2-4b1fecb95295");
	inline const QString kAi = QStringLiteral("decd5cfa-3da7-55bd-a103-1b463e7da4dd");
	inline const QString kAo = QStringLiteral("5dec8307-372b-5b92-ac57-8cd54e8a1dd1");

	constexpr int kTolerance = 40;	// the largest colour distance that still counts as a wire's colour

	inline bool gapsEnabled()
	{
		return !qEnvironmentVariable("CS_M6_GAPS").isEmpty();
	}

	inline QVariant read(MainWindow& window, const QString& signal)
	{
		return ParityTestHelpers::signal(window.session(), signal);
	}

	inline bool flag(MainWindow& window, const QString& signal)
	{
		return ParityTestHelpers::flag(window.session(), signal);
	}

	inline bool advance(MainWindow& window, double seconds)
	{
		return ParityTestHelpers::advance(window.session(), seconds);
	}

	inline QString tag(MainWindow& window, Id instance)
	{
		return ParityTestHelpers::tagOf(window, instance);
	}

	// The grid point of pin `name` of the root's `instance`; (-1000, -1000) when there is none.
	inline QPoint pin(MainWindow& window, Id instance, const QString& name)
	{
		const Definition* root = ParityTestHelpers::rootBlock(window);
		return root ? M3TestHelpers::pinAt(window.session().context().project, *root, instance, name) : QPoint(-1000, -1000);
	}

	// Clicks the ribbon button "ribbon.<id>" on its tab ("ribbon.tab.<tab>"), making the tab current first.
	inline bool ribbon(const QString& tab, const QString& id)
	{
		return M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.") + tab, id);
	}

	// Tools > Automation > Scripts or Tests (the button toggles): the dock "dock.<name>" shown in front.
	inline QDockWidget* showAutomationPanel(MainWindow& window, const QString& name)
	{
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.") + name);
		if (!dock)
			return nullptr;
		for (int click = 0; click < 2 && !dock->isVisible(); ++click)
		{
			if (!ribbon(QStringLiteral("tools"), QStringLiteral("view.panel.") + name))
				return nullptr;
			QApplication::processEvents();
		}
		dock->raise();
		QApplication::processEvents();
		return dock->isVisible() ? dock : nullptr;
	}

	// A click on the visible, enabled push button `name` (waiting for it).
	inline bool clickButton(const QString& name)
	{
		QPushButton* button = M4TestHelpers::waitFind<QPushButton>(name, 5000);
		return button && waitUntil([button]() { return button->isEnabled(); }, 5000) && UnitTest::Gui::click(button);
	}

	// Selects the Tests panel's list entry `entry` (an embedded test's name or a file's path) with a click on its row.
	inline bool selectTest(MainWindow& window, const QString& entry)
	{
		QListWidget* list = UnitTest::Gui::find<QListWidget>("tests.list");
		const int row = int(window.testsPanel().entries().indexOf(entry));
		if (!list || row < 0 || row >= list->count())
			return false;
		list->scrollToItem(list->item(row));
		return UnitTest::Gui::clickCell(list, row) && list->item(row)->isSelected();
	}

	// The operate tool's menu on `instance` (built and deleted, never shown): Add to Scope > pin `pinName`.
	inline bool addPinToScope(MainWindow& window, Id instance, const QString& pinName)
	{
		SheetView& view = window.sheetView();
		OperateTool* tool = dynamic_cast<OperateTool*>(&view.tool());
		const Instance* placed = ParityTestHelpers::partOf(window, instance);
		if (!tool || !placed)
			return false;
		QMenu* menu = tool->contextMenu(view, view.toViewport(instanceBounds(window.session().context().project, *placed).center()));
		if (!menu)
			return false;
		QAction* entry = ScopeUiTestHelpers::actionNamed(menu, QStringLiteral("operate.menu.scope.pin.") + pinName);
		if (entry)
			entry->trigger();
		delete menu;
		QApplication::processEvents();
		return entry != nullptr;
	}

	// The logic standard library (the one holding the AND); nullptr when not loaded.
	inline const Project* logicLibrary(MainWindow& window)
	{
		for (const Project& library : window.session().context().libraries)
			if (library.definition(QUuid::fromString(kAnd2)))
				return &library;
		return nullptr;
	}

	inline QString textParameter(const Definition& part, const QString& key)
	{
		for (const ParameterDecl& parameter : part.parameters)
			if (parameter.key == key)
				if (const QString* text = std::get_if<QString>(&parameter.defaultValue))
					return *text;
		return QString();
	}

	// The driver of a logic input of `type` (a logic switch for a bit, a constant otherwise) and the sink of an output
	// (an indicator for a bit, a numeric display otherwise); the sink's input pin offset to the left.
	inline QString driverOf(const QString& type)
	{
		return type == QLatin1String("int") ? kConstInt : type == QLatin1String("real") ? kConstReal : kLogicSwitch;
	}

	inline QString sinkOf(const QString& type)
	{
		return type == QLatin1String("int") ? kDisplay : type == QLatin1String("real") ? kDisplayReal : kIndicator;
	}

	inline int sinkInputOffset(const QString& type)
	{
		return type == QLatin1String("int") || type == QLatin1String("real") ? 3 : 2;
	}

	// The tooltip the operate tool shows at a grid point of the current view.
	inline QString hoverText(MainWindow& window, const QPointF& grid)
	{
		SheetView& view = window.sheetView();
		OperateTool* tool = dynamic_cast<OperateTool*>(&view.tool());
		return tool ? tool->toolTip(view, view.toViewport(grid)) : QStringLiteral("<no operate tool>");
	}
}

class TST_m6Acceptance : public UnitTest::Test
{
	TEST_CLASS(TST_m6Acceptance)
public:
	TST_m6Acceptance()
		: Test("TST_m6Acceptance")
	{
		ADD_TEST(TST_m6Acceptance::t198EveryLogicPartPlacedAndWired);
		ADD_TEST(TST_m6Acceptance::t201XAndZDisplay);
		ADD_TEST(TST_m6Acceptance::t200EachBridgeInCircuit);
		ADD_TEST(TST_m6Acceptance::t201ScopeLogicLanes);
		ADD_TEST(TST_m6Acceptance::t206MacroFromScriptsDock);
		ADD_TEST(TST_m6Acceptance::t206TestsPanelPassAndFail);
		ADD_TEST(TST_m6Acceptance::t204ReplayAndSaveAsTestScript);
		ADD_TEST(TST_m6Acceptance::t207PaletteCommandTagPart);
		ADD_TEST(TST_m6Acceptance::doneWhenFromCleanStart);
	}

private:
// Gap tests start with this: without CS_M6_GAPS they pass at once with a message naming the gap.
#define M6_GAP_START(issue)                                                    \
	TEST_START;                                                                \
	if (!M6AcceptanceTestHelpers::gapsEnabled())                               \
	{                                                                          \
		TEST_MESSAGE("SKIPPED: gap \"" issue "\" (set CS_M6_GAPS to run it)"); \
		TEST_ASSERT(true);                                                     \
		return;                                                                \
	}

	// T-198, T-199: every logic part of the logic library but the bridges (gates and their variants, operating and
	// display parts, IEC blocks) is placed from its component browser tile (a click on the tile, a click on the sheet,
	// Esc), one part per row. Each logic input gets a driver of its signal type (a logic switch, an integer or a real
	// constant) and each output a sink (an indicator, a numeric display), wired pin to pin. Simulation > Start compiles
	// it; every sink reads a value; the gates show their truth with all inputs 0, the constants their value.
	TEST_FUNCTION(t198EveryLogicPartPlacedAndWired)
	{
		TEST_START;
		using namespace M6AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(M5AcceptanceTestHelpers::blank(window));
		ProjectSession& session = window.session();
		TEST_ASSERT(M3TestHelpers::showPanel(window, QStringLiteral("library")));
		window.componentBrowser().setCollapsedSections({});	// every Logic category open (a tile in a closed one is hidden)
		const Project* library = logicLibrary(window);
		TEST_ASSERT(library != nullptr);
		if (!library)
			return;

		struct Sink
		{
			Id instance = 0;
			QString type;
		};
		struct Row
		{
			QString name;
			QString behaviour;
			QString kind;
			Id part = 0;
			std::vector<Sink> sinks;
		};
		std::vector<Row> rows;
		SheetView& view = window.sheetView();
		int y = 10;
		for (const auto& [id, definition] : library->definitions())
		{
			if (definition.behaviour.isEmpty() || definition.behaviour == QLatin1String("Bridge") || !definition.category.startsWith(QLatin1String("logic.")))
				continue;
			Row row;
			row.name = localized(definition.name, QStringLiteral("en"));
			row.behaviour = definition.behaviour;
			row.kind = textParameter(definition, QStringLiteral("kind"));
			const QString idText = M4TestHelpers::idText(id);
			const QPoint at(40, y);
			M4TestHelpers::showPoint(view, QPointF(at));
			row.part = LogicPartsTestHelpers::placeFromBrowser(window, idText, at);
			TEST_ASSERT_M(row.part != 0, "placed from the browser: " + row.name.toStdString());
			if (!row.part)
			{
				y += 12;
				continue;
			}
			// The pins first: placing the drivers and sinks changes the document (no pointer into it is kept).
			struct LogicPin
			{
				QString name;
				QString type;
				bool input = false;
				QPoint at;
			};
			std::vector<LogicPin> logicPins;
			{
				const Instance* placed = ParityTestHelpers::partOf(window, row.part);
				const Definition* part = placed ? session.context().project.definition(placed->definition) : nullptr;
				TEST_ASSERT_M(part != nullptr && part->id() == id, "the browser placed the tile's part: " + row.name.toStdString());
				if (placed && part)
					for (const PinDecl& declared : pinsOf(session.context().project, *part))
						if (!signalTypeOf(declared).isEmpty())
							logicPins.push_back({ declared.name, signalTypeOf(declared), declared.position.x() < 0, placed->pinPosition(declared) });
			}
			int inputs = 0;
			int outputs = 0;
			for (const LogicPin& logic : logicPins)
			{
				const std::string what = row.name.toStdString() + "." + logic.name.toStdString();
				if (logic.input)
				{
					// A driver per input, staggered to the left: its output (x + 3) wired straight to the input.
					const int x = 20 - 8 * inputs++;
					const Id driver = M4TestHelpers::place(session, driverOf(logic.type), x, logic.at.y());
					TEST_ASSERT_M(driver != 0 && M4TestHelpers::addWire(session, { QPoint(x + 3, logic.at.y()), logic.at }), "driver of " + what);
				}
				else
				{
					const int x = logic.at.x() + 6 + 8 * outputs++;
					const Id sink = M4TestHelpers::place(session, sinkOf(logic.type), x, logic.at.y());
					TEST_ASSERT_M(sink != 0 && M4TestHelpers::addWire(session, { logic.at, QPoint(x - sinkInputOffset(logic.type), logic.at.y()) }), "sink of " + what);
					row.sinks.push_back({ sink, logic.type });
				}
			}
			rows.push_back(row);
			y += 12;
		}
		// The C7 list: 14 gates (AND, OR, NAND and NOR with 2 to 8 inputs since T-234), 8 operating and display parts, 26
		// IEC blocks.
		TEST_ASSERT_M(rows.size() >= 48u, std::to_string(rows.size()) + " logic part kinds");

		TEST_ASSERT(M4AcceptanceTestHelpers::startSimulation(window));
		TEST_ASSERT(advance(window, 0.05));
		for (const Row& row : rows)
		{
			for (const Sink& sink : row.sinks)
			{
				const QString name = tag(window, sink.instance);
				const QVariant value = read(window, name + (sink.type == QLatin1String("bit") ? QStringLiteral(".on") : QStringLiteral(".value")));
				TEST_ASSERT_M(value.isValid(), "the sink " + name.toStdString() + " of " + row.name.toStdString() + " reads a value");
			}
			if (row.sinks.empty())
				continue;
			const QString first = tag(window, row.sinks.front().instance);
			if (row.behaviour == QLatin1String("Gate"))
			{
				const bool inverted = row.kind == QLatin1String("not") || row.kind == QLatin1String("nand") || row.kind == QLatin1String("nor");
				TEST_ASSERT_M(flag(window, first + QStringLiteral(".on")) == inverted, row.name.toStdString() + " with all inputs 0");
			}
			else if (row.behaviour == QLatin1String("Constant"))
			{
				const QString shown = row.sinks.front().type == QLatin1String("bit") ? read(window, first + QStringLiteral(".on")).toString()
																					  : read(window, first + QStringLiteral(".value")).toString();
				const QString expected = row.sinks.front().type == QLatin1String("bit") ? QStringLiteral("true")
										 : row.sinks.front().type == QLatin1String("int") ? QStringLiteral("0")
																						  : QStringLiteral("0.00");
				TEST_ASSERT_M(shown == expected, row.name.toStdString() + " shows " + shown.toStdString());
			}
		}
		TEST_ASSERT(M4AcceptanceTestHelpers::stopSimulation(window));
	}

	// T-197, T-201: 0 / 0 of an integer DIV is X; two indicator inputs joined without a driver are Z. Simulating, X
	// reaches the display ("X"), the hover on the DIV's output wire says X and the wire is drawn in the theme's warn
	// colour; the Properties live row of the DIV's output shows X (selected through the operate menu); the undriven net
	// reads Z, its hover says Z and it is drawn (dashed) in the dead colour.
	TEST_FUNCTION(t201XAndZDisplay)
	{
		TEST_START;
		using namespace M6AcceptanceTestHelpers;
		using namespace ParityTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(M5AcceptanceTestHelpers::blank(window));
		ProjectSession& session = window.session();
		// Constants 0 at (8, 8) and (8, 12), OUT (11, 8) / (11, 12); DIV at (20, 10): IN1 (17, 9), IN2 (17, 11), OUT (23, 9);
		// the display at (30, 9), IN (27, 9). Indicators at (20, 20) and (20, 26), IN (18, 20) / (18, 26), joined.
		const Id a = M4TestHelpers::place(session, kConstInt, 8, 8);
		const Id b = M4TestHelpers::place(session, kConstInt, 8, 12);
		const Id div = M4TestHelpers::place(session, kDivInt, 20, 10);
		const Id display = M4TestHelpers::place(session, kDisplay, 30, 9);
		const Id p1 = M4TestHelpers::place(session, kIndicator, 20, 20);
		const Id p2 = M4TestHelpers::place(session, kIndicator, 20, 26);
		TEST_ASSERT(a && b && div && display && p1 && p2);
		if (!a || !b || !div || !display || !p1 || !p2)
			return;
		TEST_ASSERT(M5AcceptanceTestHelpers::wires(window, { { QPoint(11, 8), QPoint(14, 8), QPoint(14, 9), QPoint(17, 9) },
															 { QPoint(11, 12), QPoint(14, 12), QPoint(14, 11), QPoint(17, 11) },
															 { QPoint(23, 9), QPoint(27, 9) },
															 { QPoint(18, 20), QPoint(15, 20), QPoint(15, 26), QPoint(18, 26) } }));
		const QString divTag = tag(window, div);
		const QString displayTag = tag(window, display);
		const QString lampTag = tag(window, p1);

		TEST_ASSERT(M4AcceptanceTestHelpers::startSimulation(window));
		TEST_ASSERT(advance(window, 0.05));
		TEST_COMPARE(read(window, divTag + QStringLiteral(".OUT")).toString(), QStringLiteral("X"));
		TEST_COMPARE(read(window, displayTag + QStringLiteral(".value")).toString(), QStringLiteral("X"));
		TEST_COMPARE(read(window, lampTag + QStringLiteral(".IN")).toString(), QStringLiteral("Z"));
		TEST_ASSERT(!flag(window, lampTag + QStringLiteral(".on")));

		SheetView& view = window.sheetView();
		showArea(view, QRectF(4, 4, 32, 26));
		const QString xText = hoverText(window, QPointF(25, 9));
		TEST_ASSERT_M(xText.contains(QStringLiteral(": X")), xText.toStdString());
		const QString zText = hoverText(window, QPointF(15, 23));
		TEST_ASSERT_M(zText.contains(QStringLiteral(": Z")), zText.toStdString());

		const Theme& theme = themeOf(view);
		const QImage image = shot(view);
		TEST_ASSERT_M(count(view, image, QRectF(14.6, 21, 0.8, 4), theme.dead, kTolerance) > 0, "Z wire in dead");
		// The X wire closer up: at the whole circuit's zoom it can be thinner than a pixel (antialiased), depending on
		// the view's size, which the style's widget sizes change (T-214).
		showArea(view, QRectF(16, 5, 14, 9));
		const QImage close = shot(view);
		const int warn = nearest(view, close, QPointF(25, 9), theme.warn, 2);
		TEST_ASSERT_M(warn <= kTolerance, "X wire " + std::to_string(warn));

		// Properties: the operate menu on the DIV selects it; its live row OUT shows X.
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		OperateTool* tool = dynamic_cast<OperateTool*>(&view.tool());
		const Instance* placed = partOf(window, div);
		TEST_ASSERT(tool != nullptr && placed != nullptr);
		if (tool && placed)
		{
			delete tool->contextMenu(view, view.toViewport(instanceBounds(session.context().project, *placed).center()));
			QApplication::processEvents();
			TEST_ASSERT(advance(window, 0.01));
			QString shown;
			TEST_ASSERT_M(M5AcceptanceTestHelpers::labelShows(QStringLiteral("properties.live.pin.OUT"), [](const QString& text) { return text == QLatin1String("X"); }, &shown),
						  shown.toStdString());
		}
		TEST_ASSERT(M4AcceptanceTestHelpers::stopSimulation(window));
	}

	// T-200: one circuit with each bridge kind. 24 V G1 -> pushbutton S1 -> the digital input; its OUT drives the
	// digital output (G2 -> lamp) and the relay output (G3 -> its contact -> lamp). A real constant set to 5 in the
	// Properties panel drives the analog output, whose 0-10 V terminals feed the analog input, whose OUT shows on a real
	// display. Holding S1 switches the DI, the DO and its lamp, the relay and its lamp on; releasing it switches them off.
	// The AI reads 5 V back as 5.00.
	TEST_FUNCTION(t200EachBridgeInCircuit)
	{
		TEST_START;
		using namespace M6AcceptanceTestHelpers;
		using M4TestHelpers::kLamp;
		using M4TestHelpers::kPushbuttonNo;
		using M4TestHelpers::kSupply;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(M5AcceptanceTestHelpers::blank(window));
		ProjectSession& session = window.session();
		// DI: G1 (10, 20) L+ (10, 18) M (10, 22); S1 (16, 14) 1 (16, 12) 2 (16, 16); DI (16, 24) I (16, 21) M (16, 27) OUT (19, 24).
		const Id g1 = M4TestHelpers::place(session, kSupply, 10, 20);
		const Id s1 = M4TestHelpers::place(session, kPushbuttonNo, 16, 14);
		const Id di = M4TestHelpers::place(session, kDi, 16, 24);
		// DO: (30, 24) L+ (29, 21) Q (29, 27) IN (27, 24); G2 (40, 20); lamp (29, 34) X1 (29, 32) X2 (29, 36).
		const Id dout = M4TestHelpers::place(session, kDo, 30, 24);
		const Id g2 = M4TestHelpers::place(session, kSupply, 40, 20);
		const Id lampDo = M4TestHelpers::place(session, kLamp, 29, 34);
		// Relay: (30, 50) 11 (31, 47) 14 (31, 53) IN (27, 50); G3 (40, 50); lamp (31, 60) X1 (31, 58) X2 (31, 62).
		const Id relay = M4TestHelpers::place(session, kRelay, 30, 50);
		const Id g3 = M4TestHelpers::place(session, kSupply, 40, 50);
		const Id lampRelay = M4TestHelpers::place(session, kLamp, 31, 60);
		// AO/AI: constant (62, 24) OUT (65, 24); AO (72, 24) U (72, 21) M (72, 27) IN (69, 24); AI (82, 24) U (82, 21)
		// M (82, 27) OUT (85, 24); display (92, 24) IN (89, 24).
		const Id constant = M4TestHelpers::place(session, kConstReal, 62, 24);
		const Id ao = M4TestHelpers::place(session, kAo, 72, 24);
		const Id ai = M4TestHelpers::place(session, kAi, 82, 24);
		const Id display = M4TestHelpers::place(session, kDisplayReal, 92, 24);
		TEST_ASSERT(g1 && s1 && di && dout && g2 && lampDo && relay && g3 && lampRelay && constant && ao && ai && display);
		if (!(g1 && s1 && di && dout && g2 && lampDo && relay && g3 && lampRelay && constant && ao && ai && display))
			return;
		// The pins where the layout expects them (the wires below join pin points only).
		TEST_COMPARE(pin(window, di, QStringLiteral("OUT")), QPoint(19, 24));
		TEST_COMPARE(pin(window, dout, QStringLiteral("IN")), QPoint(27, 24));
		TEST_COMPARE(pin(window, dout, QStringLiteral("Q")), QPoint(29, 27));
		TEST_COMPARE(pin(window, relay, QStringLiteral("14")), QPoint(31, 53));
		TEST_COMPARE(pin(window, ai, QStringLiteral("OUT")), QPoint(85, 24));
		TEST_ASSERT(M5AcceptanceTestHelpers::wires(window, {
			{ QPoint(10, 18), QPoint(10, 10), QPoint(16, 10), QPoint(16, 12) },	// G1 L+ -> S1
			{ QPoint(16, 16), QPoint(16, 21) },									// S1 -> DI I
			{ QPoint(16, 27), QPoint(16, 30), QPoint(10, 30), QPoint(10, 22) },	// DI M -> G1 M
			{ QPoint(19, 24), QPoint(27, 24) },									// DI OUT -> DO IN
			{ QPoint(19, 24), QPoint(19, 50), QPoint(27, 50) },					// DI OUT -> relay IN
			{ QPoint(40, 18), QPoint(40, 14), QPoint(29, 14), QPoint(29, 21) },	// G2 L+ -> DO L+
			{ QPoint(29, 27), QPoint(29, 32) },									// DO Q -> lamp
			{ QPoint(29, 36), QPoint(29, 40), QPoint(40, 40), QPoint(40, 22) },	// lamp -> G2 M
			{ QPoint(40, 48), QPoint(40, 44), QPoint(31, 44), QPoint(31, 47) },	// G3 L+ -> relay 11
			{ QPoint(31, 53), QPoint(31, 58) },									// relay 14 -> lamp
			{ QPoint(31, 62), QPoint(31, 66), QPoint(40, 66), QPoint(40, 52) },	// lamp -> G3 M
			{ QPoint(65, 24), QPoint(69, 24) },									// constant -> AO IN
			{ QPoint(72, 21), QPoint(72, 18), QPoint(82, 18), QPoint(82, 21) },	// AO U -> AI U
			{ QPoint(72, 27), QPoint(72, 30), QPoint(82, 30), QPoint(82, 27) },	// AO M -> AI M
			{ QPoint(85, 24), QPoint(89, 24) } }));								// AI OUT -> display
		window.sheetView().fit();
		QApplication::processEvents();
		// The constant's value from the Properties panel (a click selects it, Return confirms).
		TEST_ASSERT(M5AcceptanceTestHelpers::editParameter(window, constant, QStringLiteral("value"), QStringLiteral("5")));
		const std::optional<double> value = M5AcceptanceTestHelpers::numberParameter(window, constant, QStringLiteral("value"));
		TEST_ASSERT(value && std::abs(*value - 5.0) < 1e-12);

		const QString button = tag(window, s1);
		const QString diTag = tag(window, di);
		const QString doTag = tag(window, dout);
		const QString relayTag = tag(window, relay);
		const QString aiTag = tag(window, ai);
		const QString aoTag = tag(window, ao);
		const QString lamp1 = tag(window, lampDo);
		const QString lamp2 = tag(window, lampRelay);
		const QString shown = tag(window, display);
		TEST_ASSERT(M4AcceptanceTestHelpers::startSimulation(window));
		TEST_ASSERT(advance(window, 0.05));
		for (const QString& off : { diTag, doTag, relayTag, lamp1, lamp2 })
			TEST_ASSERT_M(!flag(window, off + QStringLiteral(".on")), off.toStdString() + " off at rest");

		// Hold S1: the DI sees 24 V, the DO and the relay (after its pull-in) switch, both lamps light.
		SheetView& view = window.sheetView();
		const std::optional<QPointF> at = view.viewportPosition(s1);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		ParityTestHelpers::press(view, *at);
		TEST_ASSERT(advance(window, 0.05));
		TEST_ASSERT(flag(window, button + QStringLiteral(".closed")) || flag(window, button + QStringLiteral(".switchManual")));
		for (const QString& on : { diTag, doTag, relayTag, lamp1, lamp2 })
			TEST_ASSERT_M(flag(window, on + QStringLiteral(".on")), on.toStdString() + " on while S1 is held");
		ParityTestHelpers::release(view, *at);
		TEST_ASSERT(advance(window, 0.05));
		for (const QString& off : { diTag, doTag, relayTag, lamp1, lamp2 })
			TEST_ASSERT_M(!flag(window, off + QStringLiteral(".on")), off.toStdString() + " off after the release");

		// AO 5 -> 5 V -> AI 5.
		const double volts = read(window, aoTag + QStringLiteral(".U")).toDouble() - read(window, aoTag + QStringLiteral(".M")).toDouble();
		TEST_ASSERT_M(std::abs(volts - 5.0) < 1e-3, std::to_string(volts));
		TEST_ASSERT_M(std::abs(read(window, aiTag + QStringLiteral(".OUT")).toDouble() - 5.0) < 1e-3, read(window, aiTag + QStringLiteral(".OUT")).toString().toStdString());
		TEST_COMPARE(read(window, shown + QStringLiteral(".value")).toString(), QStringLiteral("5.00"));
		TEST_ASSERT(M4AcceptanceTestHelpers::stopSimulation(window));
	}

	// T-201: clock G1 (1 s, half duty) -> CTU K1 (reset by a logic switch), its CV on a display; 0 / 0 of an integer DIV
	// (X); two joined indicator inputs (Z). Simulating, the operate menu adds G1.OUT, K1.CV, the DIV's OUT and the
	// undriven input to the Scope: a bit lane that follows the clock, an int lane that counts its rising edges, an int
	// lane with X and a bit lane with Z. Saved and opened again, the lanes come back (I-059).
	TEST_FUNCTION(t201ScopeLogicLanes)
	{
		TEST_START;
		using namespace M6AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(M5AcceptanceTestHelpers::blank(window));
		ProjectSession& session = window.session();
		const Id clock = M4TestHelpers::place(session, kClock, 8, 10);		// OUT (11, 10)
		const Id counter = M4TestHelpers::place(session, kCtu, 20, 10);		// CU (17, 9), R (17, 11), Q (23, 9), CV (23, 11)
		const Id reset = M4TestHelpers::place(session, kLogicSwitch, 8, 16);	// OUT (11, 16)
		const Id counted = M4TestHelpers::place(session, kDisplay, 30, 11);		// IN (27, 11)
		const Id done = M4TestHelpers::place(session, kIndicator, 30, 5);		// IN (28, 5)
		const Id a = M4TestHelpers::place(session, kConstInt, 8, 22);			// OUT (11, 22)
		const Id b = M4TestHelpers::place(session, kConstInt, 8, 26);			// OUT (11, 26)
		const Id div = M4TestHelpers::place(session, kDivInt, 20, 24);		// IN1 (17, 23), IN2 (17, 25), OUT (23, 23)
		const Id quotient = M4TestHelpers::place(session, kDisplay, 30, 23);	// IN (27, 23)
		const Id p1 = M4TestHelpers::place(session, kIndicator, 20, 32);		// IN (18, 32)
		const Id p2 = M4TestHelpers::place(session, kIndicator, 20, 38);		// IN (18, 38)
		TEST_ASSERT(clock && counter && reset && counted && done && a && b && div && quotient && p1 && p2);
		if (!(clock && counter && reset && counted && done && a && b && div && quotient && p1 && p2))
			return;
		TEST_ASSERT(M5AcceptanceTestHelpers::wires(window, { { QPoint(11, 10), QPoint(14, 10), QPoint(14, 9), QPoint(17, 9) },
															 { QPoint(11, 16), QPoint(14, 16), QPoint(14, 11), QPoint(17, 11) },
															 { QPoint(23, 11), QPoint(27, 11) },
															 { QPoint(23, 9), QPoint(25, 9), QPoint(25, 5), QPoint(28, 5) },
															 { QPoint(11, 22), QPoint(14, 22), QPoint(14, 23), QPoint(17, 23) },
															 { QPoint(11, 26), QPoint(14, 26), QPoint(14, 25), QPoint(17, 25) },
															 { QPoint(23, 23), QPoint(27, 23) },
															 { QPoint(18, 32), QPoint(15, 32), QPoint(15, 38), QPoint(18, 38) } }));
		window.sheetView().fit();
		ScopePanel& scope = window.scopePanel();
		scope.clear();

		TEST_ASSERT(M4AcceptanceTestHelpers::startSimulation(window));
		TEST_ASSERT(advance(window, 0.01));
		TEST_ASSERT(addPinToScope(window, clock, QStringLiteral("OUT")));
		TEST_ASSERT(addPinToScope(window, counter, QStringLiteral("CV")));
		TEST_ASSERT(addPinToScope(window, div, QStringLiteral("OUT")));
		TEST_ASSERT(addPinToScope(window, p1, QStringLiteral("IN")));
		TEST_COMPARE(scope.signalNames(), QStringList({ tag(window, clock) + QStringLiteral(".OUT"), tag(window, counter) + QStringLiteral(".CV"),
													   tag(window, div) + QStringLiteral(".OUT"), tag(window, p1) + QStringLiteral(".IN") }));
		TEST_ASSERT(window.findChild<QDockWidget*>(QStringLiteral("dock.scope"))->isVisible());

		TEST_ASSERT(advance(window, 2.29));	// to 2.3 s
		scope.refresh();
		const TraceRenderer* renderer = scope.renderer();
		TEST_ASSERT(renderer != nullptr && renderer->lanes().size() == 4);
		if (!renderer || renderer->lanes().size() != 4)
			return;
		const std::vector<TimingLane>& lanes = renderer->lanes();
		TEST_COMPARE(lanes[0].logic, QStringLiteral("bit"));
		TEST_COMPARE(lanes[1].logic, QStringLiteral("int"));
		TEST_COMPARE(lanes[2].logic, QStringLiteral("int"));
		TEST_COMPARE(lanes[3].logic, QStringLiteral("bit"));
		TEST_ASSERT(TraceRenderer::kindOf(lanes[1].trace) == TraceRenderer::LaneKind::Number);	// int: a step line
		// The clock: high in the first half of each period.
		for (const double time : { 0.25, 1.25, 2.25 })
			TEST_COMPARE(renderer->valueText(0, time), QStringLiteral("1"));
		for (const double time : { 0.75, 1.75 })
			TEST_COMPARE(renderer->valueText(0, time), QStringLiteral("0"));
		// The count: one more per period.
		bool early = false;
		bool late = false;
		const int c1 = renderer->valueText(1, 0.75).toInt(&early);
		const int c3 = renderer->valueText(1, 2.75 - 0.5).toInt(&late);
		TEST_ASSERT_M(early && late && c3 - c1 == 2, renderer->valueText(1, 0.75).toStdString() + " " + renderer->valueText(1, 2.25).toStdString());
		TEST_ASSERT_M(renderer->valueText(2, 1.0).contains(QStringLiteral("X")), renderer->valueText(2, 1.0).toStdString());
		TEST_ASSERT_M(renderer->valueText(3, 1.0).contains(QStringLiteral("Z")), renderer->valueText(3, 1.0).toStdString());
		TEST_ASSERT(!scope.diagram().image().isNull());
		TEST_ASSERT(M4AcceptanceTestHelpers::stopSimulation(window));

		// I-059: the four lanes on logic pins are stored as "potential" traces; saved and opened in another window, the
		// Scope shows them again.
		const QStringList names = scope.signalNames();
		const std::vector<ScopeTrace>& saved = session.context().project.scope.traces;
		TEST_COMPARE(saved.size(), std::size_t(4));
		TEST_ASSERT(std::all_of(saved.begin(), saved.end(), [](const ScopeTrace& trace) { return trace.kind == ScopeTrace::Kind::Potential; }));
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("logic-lanes.csim"));
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", path } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("file.close")).ok);
		MainWindow reopened;
		reopened.session().setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(reopened));
		TEST_ASSERT(reopened.session().run(QStringLiteral("file.open"), { { "path", path } }).ok);
		QApplication::processEvents();
		TEST_COMPARE(reopened.scopePanel().signalNames(), names);
		TEST_ASSERT(reopened.session().run(QStringLiteral("file.close")).ok);
	}

	// T-206: Tools > Automation > Scripts shows the dock; a macro typed into its editor (the code set, as pasted) and run
	// with its Run button places two logic switches, an AND and an indicator and wires them: one undo step "Run Script".
	// The circuit it built works (clicks on both switches light the indicator); one undo removes all of it.
	TEST_FUNCTION(t206MacroFromScriptsDock)
	{
		TEST_START;
		using namespace M6AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(M5AcceptanceTestHelpers::blank(window));
		ProjectSession& session = window.session();
		TEST_ASSERT(showAutomationPanel(window, QStringLiteral("scripts")) != nullptr);
		TEST_COMPARE(AutomationUiTestHelpers::rootContent(session), std::make_pair(0, 0));
		const int steps = session.undoStack().index();

		ScriptsPanel& scripts = window.scriptsPanel();
		scripts.setCode(QStringLiteral("const k = edit.place({definition: '%1', x: 20, y: 10});\n"
									   "edit.place({definition: '%2', x: 8, y: 6});\n"
									   "edit.place({definition: '%2', x: 8, y: 14});\n"
									   "edit.place({definition: '%3', x: 30, y: 10});\n"
									   "edit.addWire({points: [[11, 6], [14, 6], [14, 9], [17, 9]]});\n"
									   "edit.addWire({points: [[11, 14], [14, 14], [14, 11], [17, 11]]});\n"
									   "edit.addWire({points: [[23, 10], [28, 10]]});\n"
									   "return query.parts().length;\n")
							.arg(kAnd2, kLogicSwitch, kIndicator));
		QJsonObject result;
		bool finished = false;
		QObject::connect(&scripts, &ScriptsPanel::finished, &window, [&](const QJsonObject& r) {
			result = r;
			finished = true;
		});
		TEST_ASSERT(clickButton(QStringLiteral("scripthost_scriptEditorRun")));
		TEST_ASSERT(waitUntil([&]() { return finished; }, 30000));
		TEST_COMPARE(result.value("status").toString(), QStringLiteral("ok"));
		TEST_COMPARE(result.value("result").toInt(), 4);
		const std::pair<int, int> content = AutomationUiTestHelpers::rootContent(session);
		TEST_ASSERT_M(content.first == 4 && content.second >= 3, std::to_string(content.first) + " parts, " + std::to_string(content.second) + " wires");
		TEST_COMPARE(session.undoStack().index(), steps + 1);
		TEST_COMPARE(session.undoStack().undoText(), QStringLiteral("Run Script"));

		// The macro's circuit runs: S1 and S2 clicked, the indicator P1 lights.
		const Id s1 = ParityTestHelpers::instanceAt(window, QPoint(8, 6));
		const Id s2 = ParityTestHelpers::instanceAt(window, QPoint(8, 14));
		const Id p1 = ParityTestHelpers::instanceAt(window, QPoint(30, 10));
		TEST_ASSERT(s1 && s2 && p1);
		window.sheetView().fit();
		QApplication::processEvents();
		TEST_ASSERT(M4AcceptanceTestHelpers::startSimulation(window));
		TEST_ASSERT(advance(window, 0.01));
		const QString lamp = tag(window, p1);
		TEST_ASSERT(!flag(window, lamp + QStringLiteral(".on")));
		TEST_ASSERT(ParityTestHelpers::clickInstance(window.sheetView(), s1));
		TEST_ASSERT(advance(window, 0.01));
		TEST_ASSERT(!flag(window, lamp + QStringLiteral(".on")));
		TEST_ASSERT(ParityTestHelpers::clickInstance(window.sheetView(), s2));
		TEST_ASSERT(advance(window, 0.01));
		TEST_ASSERT(flag(window, lamp + QStringLiteral(".on")));
		TEST_ASSERT(M4AcceptanceTestHelpers::stopSimulation(window));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(AutomationUiTestHelpers::rootContent(session), std::make_pair(0, 0));
	}

	// T-206: File > Open Example > Logic gates; Tools > Automation > Tests lists its embedded test "Truth table": selected
	// and run with the panel's Run button it passes privately (24 / 24, the document untouched). A test script file whose
	// expectation is wrong (P1, the AND, on with only S1 set) added to the list and run fails: FAIL got false, listed in
	// Messages, and its result row goes to P1.
	TEST_FUNCTION(t206TestsPanelPassAndFail)
	{
		TEST_START;
		using namespace M6AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(M4TestHelpers::show(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-gates")));
		TEST_ASSERT(showAutomationPanel(window, QStringLiteral("tests")) != nullptr);
		TestsPanel& tests = window.testsPanel();
		TEST_COMPARE(tests.entries(), QStringList({ "Truth table" }));
		const int steps = session.undoStack().count();

		TEST_ASSERT(selectTest(window, QStringLiteral("Truth table")));
		TEST_ASSERT(clickButton(QStringLiteral("tests.run")));
		TEST_ASSERT(waitUntil([&]() { return !tests.isBusy(); }, 60000));
		TEST_ASSERT(tests.results().size() == 1 && tests.results().front().passed());
		QTreeWidget* tree = tests.resultTree();
		TEST_ASSERT(tree->topLevelItemCount() == 1);
		if (tree->topLevelItemCount() == 1)
		{
			TEST_COMPARE(tree->topLevelItem(0)->text(1), QStringLiteral("passed"));
			TEST_COMPARE(tree->topLevelItem(0)->text(2), QStringLiteral("24 / 24"));
		}
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(session.isClean());

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("wrong.test.js"));
		{
			QFile file(path);
			TEST_ASSERT(file.open(QIODevice::WriteOnly));
			file.write("test.name('wrong');\nset('S1.switchManual', true);\nwait(0.01);\ntest.expect('P1.on', true);\n");
		}
		TEST_ASSERT(tests.addFile(path));
		TEST_ASSERT(tests.entries().contains(path));
		session.setSelection({});
		TEST_ASSERT(selectTest(window, path));
		TEST_ASSERT(clickButton(QStringLiteral("tests.run")));
		TEST_ASSERT(waitUntil([&]() { return !tests.isBusy(); }, 60000));
		TEST_ASSERT(tests.results().size() == 1 && !tests.results().front().passed());
		QTreeWidgetItem* row = AutomationUiTestHelpers::resultRow(tests.resultTree(), QStringLiteral("expect"));
		TEST_ASSERT(row != nullptr);
		if (!row)
			return;
		TEST_COMPARE(row->text(1), QStringLiteral("FAIL"));
		TEST_COMPARE(row->text(3), QStringLiteral("got false"));
		TEST_COMPARE(ReplayUiTestHelpers::rowsWith(QStringLiteral("test.failed")), 1);
		TEST_ASSERT(tests.jumpToResult(row));
		TEST_ASSERT(session.context().selection.size() == 1);
		if (session.context().selection.size() == 1)
			TEST_COMPARE(tag(window, session.context().selection.front()), QStringLiteral("P1"));
		TEST_ASSERT(session.isClean());
	}

	// T-204: File > Open Example > Logic gates, threaded at 10x; Replay of logic-gates.stim.json shows its 24
	// expectations passed in Messages. With P1.on and P5.on in the Scope, Save as Test Script writes the run as a
	// .test.js (the switch stimuli and checks of both lanes); added to the Tests panel and run, it passes.
	TEST_FUNCTION(t204ReplayAndSaveAsTestScript)
	{
		TEST_START;
		using namespace M6AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		session.setThreaded(true);
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-gates")));
		SimulationControls& controls = window.simulationControls();
		TEST_ASSERT(controls.chooseSpeed(10));
		const CommandResult replayed = controls.replay(QStringLiteral(":/examples/logic-gates.stim.json"));
		TEST_ASSERT_M(replayed.ok, replayed.ok || replayed.diagnostics.empty() ? "" : replayed.diagnostics.front().code.toStdString());
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(waitUntil([&]() { return ReplayUiTestHelpers::rowsWith(QStringLiteral("test.passed")) == 24; }, 60000));
		TEST_COMPARE(ReplayUiTestHelpers::rowsWith(QStringLiteral("test.failed")), 0);
		TEST_ASSERT(waitUntil([&]() { return !session.run(QStringLiteral("query.replay")).data.toMap().value("active").toBool(); }, 10000));

		ScopePanel& scope = window.scopePanel();
		scope.clear();
		TEST_ASSERT(scope.addSignal(QStringLiteral("P1.on")));
		TEST_ASSERT(scope.addSignal(QStringLiteral("P5.on")));
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("gates-replay.test.js"));
		TEST_ASSERT(controls.saveTestScript(path).ok);
		const QString script = M4TestHelpers::textOf(path);
		TEST_ASSERT_M(script.contains(QStringLiteral("test.name('gates-replay');")) && script.contains(QStringLiteral("'S1.switchManual'"))
						  && script.contains(QStringLiteral("'S2.switchManual'")) && script.contains(QStringLiteral("test.expect('P1.on'"))
						  && script.contains(QStringLiteral("test.expect('P5.on'")),
					  script.toStdString());
		TEST_ASSERT(M4AcceptanceTestHelpers::stopSimulation(window));

		TEST_ASSERT(showAutomationPanel(window, QStringLiteral("tests")) != nullptr);
		TestsPanel& tests = window.testsPanel();
		TEST_ASSERT(tests.addFile(path));
		TEST_ASSERT(selectTest(window, path));
		TEST_ASSERT(clickButton(QStringLiteral("tests.run")));
		TEST_ASSERT(waitUntil([&]() { return !tests.isBusy(); }, 60000));
		TEST_ASSERT(tests.results().size() == 1);
		if (tests.results().size() == 1)
			TEST_ASSERT_M(tests.results().front().passed(), script.toStdString());
	}

	// T-207: File > Open Example > Logic-controlled contactor, the power sheet shown. Ctrl+Shift+P opens the palette:
	// "@K4" jumps to the RS flip-flop K4 on the control sheet and pulses it; "+TON" arms the place tool with the TON
	// timer of the logic library; the title of Simulation > Start runs it. Unthreaded; the palette closes every time.
	TEST_FUNCTION(t207PaletteCommandTagPart)
	{
		TEST_START;
		using namespace M6AcceptanceTestHelpers;
		using namespace CommandPaletteTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(M4TestHelpers::show(window));
		CommandPalette& palette = window.commandPalette();
		const ClosePalette closer{ palette };
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-contactor")));
		const Definition* root = ParityTestHelpers::rootBlock(window);
		TEST_ASSERT(root != nullptr && root->sheets().size() == 2);
		if (!root || root->sheets().size() != 2)
			return;
		const Id control = M6DoneWhenTestHelpers::kControlSheet;
		Id power = 0;
		for (const Sheet& sheet : root->sheets())
			if (sheet.id() != control)
				power = sheet.id();
		TEST_ASSERT(window.showLocation(session.context().project.root, power) != nullptr);
		TEST_COMPARE(window.sheetView().sheet(), power);

		// A device tag.
		TEST_ASSERT(openPalette(window));
		TEST_ASSERT(UnitTest::Gui::type(&palette.textField(), QStringLiteral("@K4")));
		TEST_ASSERT(palette.results().topLevelItemCount() >= 1);
		if (palette.results().topLevelItemCount() >= 1)
		{
			TEST_COMPARE(palette.results().topLevelItem(0)->data(0, CommandPalette::kKindRole).toInt(), int(CommandPalette::Kind::Device));
			TEST_ASSERT(palette.results().topLevelItem(0)->text(0).startsWith(QStringLiteral("K4 ")));
		}
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Return));
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, control]() { return window.sheetView().sheet() == control; }));
		TEST_ASSERT(!palette.isVisible());
		const Id pulsed = window.sheetView().attention();
		const Instance* instance = root->instance(pulsed);
		const Device* device = instance ? root->device(instance->device()) : nullptr;
		const Definition* part = instance ? session.context().project.definition(instance->definition) : nullptr;
		TEST_ASSERT(device != nullptr && device->tag == QStringLiteral("K4"));
		TEST_ASSERT(part != nullptr && part->behaviour == QStringLiteral("FlipFlop"));

		// A library part of the logic library.
		TEST_ASSERT(openPalette(window));
		TEST_ASSERT(UnitTest::Gui::type(&palette.textField(), QStringLiteral("+TON")));
		TEST_ASSERT(palette.results().topLevelItemCount() >= 1);
		if (palette.results().topLevelItemCount() >= 1)
			TEST_COMPARE(palette.results().topLevelItem(0)->data(0, CommandPalette::kKindRole).toInt(), int(CommandPalette::Kind::Part));
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Return));
		TEST_ASSERT(!palette.isVisible());
		PlaceTool* place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == QUuid::fromString(kTon));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);

		// A command by its title.
		QAction* start = window.actionHub().action(QStringLiteral("sim.start"));
		TEST_ASSERT(start != nullptr);
		if (!start)
			return;
		const QString title = start->text().remove(QLatin1Char('&'));
		TEST_ASSERT(openPalette(window));
		TEST_ASSERT(UnitTest::Gui::type(&palette.textField(), title));
		TEST_COMPARE(keys(palette).value(0), QStringLiteral("sim.start"));
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Return));
		TEST_ASSERT(UnitTest::Gui::waitFor([&palette]() { return !palette.isVisible(); }));
		TEST_ASSERT(waitUntil([&session]() { return session.context().simulating(); }));
		TEST_ASSERT(M4AcceptanceTestHelpers::stopSimulation(window));
	}

	// T-208 again, from a clean start and by the buttons: File > Open Example > Logic-controlled contactor; Tools >
	// Automation > Tests; "Start and stop" selected and run with Run: passed, 16 / 16, the document clean. Threaded at
	// 10x, Run Visibly replays it in the window's simulation: the 10 expectations pass in Messages; Simulation > Stop.
	TEST_FUNCTION(doneWhenFromCleanStart)
	{
		TEST_START;
		using namespace M6AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		session.setThreaded(true);
		TEST_ASSERT(ExampleTestHelpers::openExample(window, M6DoneWhenTestHelpers::kExample));
		TEST_COMPARE(session.context().project.properties.title, QStringLiteral("Logic-controlled contactor"));
		TEST_ASSERT(showAutomationPanel(window, QStringLiteral("tests")) != nullptr);
		TestsPanel& tests = window.testsPanel();
		TEST_COMPARE(tests.entries(), QStringList({ M6DoneWhenTestHelpers::kTest }));

		TEST_ASSERT(selectTest(window, M6DoneWhenTestHelpers::kTest));
		TEST_ASSERT(clickButton(QStringLiteral("tests.run")));
		TEST_ASSERT(waitUntil([&]() { return !tests.isBusy(); }, 60000));
		TEST_ASSERT(tests.results().size() == 1 && tests.results().front().passed());
		QTreeWidget* tree = tests.resultTree();
		TEST_ASSERT(tree->topLevelItemCount() == 1);
		if (tree->topLevelItemCount() == 1)
		{
			TEST_COMPARE(tree->topLevelItem(0)->text(1), QStringLiteral("passed"));
			TEST_COMPARE(tree->topLevelItem(0)->text(2), QStringLiteral("16 / 16"));
		}
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(!session.context().simulating());

		TEST_ASSERT(window.simulationControls().chooseSpeed(10));
		bool finished = false;
		QObject::connect(&tests, &TestsPanel::finished, &window, [&finished]() { finished = true; });
		TEST_ASSERT(selectTest(window, M6DoneWhenTestHelpers::kTest));
		TEST_ASSERT(clickButton(QStringLiteral("tests.runVisibly")));
		TEST_ASSERT(waitUntil([&]() { return finished; }, 60000));
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(waitUntil([&]() { return ReplayUiTestHelpers::rowsWith(QStringLiteral("test.passed")) == 10; }, 60000));
		TEST_COMPARE(ReplayUiTestHelpers::rowsWith(QStringLiteral("test.failed")), 0);
		TEST_ASSERT(M4AcceptanceTestHelpers::stopSimulation(window));
		QApplication::processEvents();
	}

#undef M6_GAP_START
};

TEST_INSTANTIATE(TST_m6Acceptance);

// @file TST_m4Acceptance.h
// @brief The GUI M4 acceptance suite (T-124): one test per M4 item, each driving the real MainWindow the way a user
// does (ribbon, dialogs, panels, tools, synthetic mouse and key input) and checking what the user sees: the view's
// pixels, the panels, the written files and the simulation. The unit-level detail stays with each item's own tests.
// Items without GUI behaviour: T-098 (test infrastructure: ForeignInputGuard is used throughout), T-123 (user docs).
// T-119's done-when and the M4 done-when are in TST_m4DoneWhen.h.

// Unthreaded simulation; synthetic input inside a ForeignInputGuard; condition-based waits only, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m4Helpers.h"
#include "tests/TST_busUi.h"
#include "tests/TST_componentBrowser.h"
#include "tests/TST_fileWorkflow.h"
#include "tests/TST_insertTools.h"
#include "tests/TST_latchSlice.h"
#include "tests/TST_nestedSlice.h"
#include "tests/TST_olderFormat.h"
#include "tests/TST_selectTool.h"
#include "tests/TST_symbolEditor.h"
#include "tests/TST_symbolEditorPages.h"
#include "tests/TST_wireEditor.h"
#include <QAbstractItemModel>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPointer>
#include <QPrinter>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QToolButton>
#include <algorithm>
#include <memory>

namespace M4AcceptanceTestHelpers
{
	using namespace CircuitSimulator;
	using namespace M4TestHelpers;

	// The pins of `instance` on the root, top first (then left first).
	inline std::vector<QPoint> pinsTopFirst(MainWindow& window, Id instance)
	{
		std::vector<QPoint> points;
		const Project& project = window.session().context().project;
		const Definition* root = rootBlock(window);
		const Instance* placed = root ? root->instance(instance) : nullptr;
		const Definition* definition = placed ? project.definition(placed->definition) : nullptr;
		if (definition)
			for (const PinDecl& pin : pinsOf(project, *definition))
				points.push_back(placed->pinPosition(pin));
		std::sort(points.begin(), points.end(), [](const QPoint& a, const QPoint& b) { return a.y() != b.y() ? a.y() < b.y() : a.x() < b.x(); });
		return points;
	}

	// Places a label through edit.placeLabel (scene setup only); 0 when refused.
	inline Id placeLabel(ProjectSession& session, const QString& name, const QString& kind, const QPoint& at, Id sheet = 0)
	{
		QVariantMap args{ { "name", name }, { "kind", kind }, { "x", at.x() }, { "y", at.y() } };
		if (sheet)
			args.insert(QStringLiteral("sheet"), qulonglong(sheet));
		const CommandResult placed = session.run(QStringLiteral("edit.placeLabel"), args);
		return placed.ok ? Id(placed.data.toULongLong()) : 0;
	}

	// A supply, a pushbutton (NO) and a lamp in a row on the current sheet, the lamp wired over the pushbutton through
	// a chain of several segments: supply + -> pushbutton, pushbutton -> (x, ..) corners -> lamp, lamp -> supply -.
	struct LampCircuit
	{
		Id supply = 0;
		Id button = 0;
		Id lamp = 0;
		QPoint supplyPlus;
		QPoint midWire;	// a point inside a segment between the pushbutton and the lamp
	};

	inline bool lampCircuit(MainWindow& window, LampCircuit& c)
	{
		ProjectSession& session = window.session();
		c.supply = place(session, kSupply, 10, 10);
		c.button = place(session, kPushbuttonNo, 20, 10);
		c.lamp = place(session, kLamp, 30, 10);
		if (!c.supply || !c.button || !c.lamp)
			return false;
		const std::vector<QPoint> s = pinsTopFirst(window, c.supply);
		const std::vector<QPoint> b = pinsTopFirst(window, c.button);
		const std::vector<QPoint> l = pinsTopFirst(window, c.lamp);
		if (s.size() != 2 || b.size() != 2 || l.size() != 2 || s[0].y() != b[0].y())
			return false;
		c.supplyPlus = s[0];
		const int right = (b[1].x() + l[0].x()) / 2;
		const int below = std::max(s[1].y(), l[1].y()) + 4;
		c.midWire = QPoint(right, (b[1].y() + l[0].y()) / 2);
		if (c.midWire.y() == b[1].y() || c.midWire.y() == l[0].y())
			c.midWire.setY(b[1].y() + 1);
		return addWire(session, { s[0], b[0] }) && addWire(session, { b[1], QPoint(right, b[1].y()), QPoint(right, l[0].y() - 1), QPoint(l[0].x(), l[0].y() - 1), l[0] })
			   && addWire(session, { l[1], QPoint(l[1].x(), below), QPoint(s[1].x(), below), s[1] });
	}

	// Starts the simulation through Simulation > Start.
	inline bool startSimulation(MainWindow& window)
	{
		return M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start"))
			   && waitUntil([&window]() { return window.session().context().simulating(); });
	}

	inline bool stopSimulation(MainWindow& window)
	{
		return M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop"))
			   && waitUntil([&window]() { return !window.session().context().simulating(); });
	}

	// A momentary press of the part drawn at `instance` in `view` for `seconds` of simulation time.
	inline bool tap(MainWindow& window, SheetView& view, Id instance, double seconds = 0.1)
	{
		const std::optional<QPointF> at = view.viewportPosition(instance);
		if (!at)
			return false;
		ParityTestHelpers::mouse(view, QEvent::MouseMove, *at, Qt::NoButton, Qt::NoButton);
		LatchSliceTestHelpers::press(view, *at);
		const bool advanced = LatchSliceTestHelpers::advance(window.session(), seconds);
		LatchSliceTestHelpers::release(view, *at);
		return advanced && LatchSliceTestHelpers::advance(window.session(), 0.01);
	}

	inline bool flag(MainWindow& window, const QString& signal)
	{
		return LatchSliceTestHelpers::flag(window.session(), signal);
	}

	inline QString signalText(MainWindow& window, const QString& signal)
	{
		return ParityTestHelpers::signal(window.session(), signal).toString();
	}

	// The probe at a grid point of the root's current sheet in the latest frame.
	inline ProbeResult probeAt(MainWindow& window, const QPointF& point)
	{
		const CommandContext& context = window.session().context();
		const Definition* root = rootBlock(window);
		const std::shared_ptr<const Frame> frame = context.runner ? context.runner->frame() : nullptr;
		if (!root || !frame)
			return ProbeResult();
		return probe(*frame, context.project, *root, window.sheetView().sheet(), {}, point);
	}

	// The component browser shown, the view at zoom 1 with (-2, -2) at its top left.
	inline bool browserAndView(MainWindow& window)
	{
		if (!window.actionHub().run(QStringLiteral("view.panel.library"), { { "visible", true } }).ok)
			return false;
		window.sheetView().setZoom(1, QPointF());
		window.sheetView().setOrigin(QPointF(-2, -2));
		QApplication::processEvents();
		return waitFind<QLineEdit>(QStringLiteral("componentBrowser.filter")) != nullptr;
	}

	// Arms the place tool through the browser tile of `definition` (filtered by its name first); false when it does not take.
	inline bool armFromBrowser(MainWindow& window, const QString& definition, int source = ComponentBrowser::kAnySource)
	{
		QLineEdit* filter = UnitTest::Gui::find<QLineEdit>(QStringLiteral("componentBrowser.filter"));
		if (!filter)
			return false;
		ComponentBrowserTestHelpers::setSearch(*filter, QString());	// a filtered-out part has no tile
		QToolButton* tile = window.componentBrowser().tile(definition, source);
		if (!tile)
			return false;
		ComponentBrowserTestHelpers::setSearch(*filter, tile->property("name").toString());
		tile = window.componentBrowser().tile(definition, source);
		if (!tile || !waitUntil([tile]() { return tile->isVisible(); }) || !UnitTest::Gui::click(tile))
			return false;
		const PlaceTool* tool = dynamic_cast<const PlaceTool*>(&window.sheetView().tool());
		return tool && tool->definition() == QUuid::fromString(definition);
	}

	// The current sheet's frame left line (x = 4 on every format at 2.5 mm; 8 before T-218) drawn in ink in the light theme.
	inline bool frameDrawn(SheetView& view)
	{
		view.setTheme(Theme::Kind::Light);
		view.fitRect(QRectF(0, 0, 20, 20));
		QApplication::processEvents();
		return pixelAt(view, QPointF(4, 12.3)) == Theme::get(Theme::Kind::Light).ink;
	}
}

class TST_m4Acceptance : public UnitTest::Test
{
	TEST_CLASS(TST_m4Acceptance)
public:
	TST_m4Acceptance()
		: Test("TST_m4Acceptance")
	{
		ADD_TEST(TST_m4Acceptance::t095DocumentationDataShows);
		ADD_TEST(TST_m4Acceptance::t096LockFromSheetMenu);
		ADD_TEST(TST_m4Acceptance::t097BusTypesFromInsertTab);
		ADD_TEST(TST_m4Acceptance::t099LabelsAndGraphicsSaved);
		ADD_TEST(TST_m4Acceptance::t100SheetFormatInProperties);
		ADD_TEST(TST_m4Acceptance::t101OlderFormatOpenAndSave);
		ADD_TEST(TST_m4Acceptance::t102CoilPlacedAsQ);
		ADD_TEST(TST_m4Acceptance::t103LabelsJoinSheetsInSimulation);
		ADD_TEST(TST_m4Acceptance::t104PaperFrameTitleBlock);
		ADD_TEST(TST_m4Acceptance::t105ReportsToCsv);
		ADD_TEST(TST_m4Acceptance::t106AuthoredPartListedAndPlaced);
		ADD_TEST(TST_m4Acceptance::t107MirrorFollowsMovedContact);
		ADD_TEST(TST_m4Acceptance::t108CheckCoversProject);
		ADD_TEST(TST_m4Acceptance::t109LabelDotAndGraphicHit);
		ADD_TEST(TST_m4Acceptance::t110QuickExports);
		ADD_TEST(TST_m4Acceptance::t111CrossReferenceTextsDrawn);
		ADD_TEST(TST_m4Acceptance::t112ReportPagesInPdf);
		ADD_TEST(TST_m4Acceptance::t113DrawingAndPageReferences);
		ADD_TEST(TST_m4Acceptance::t114ProjectPropertiesInTitleBlock);
		ADD_TEST(TST_m4Acceptance::t115DocSliceRuns);
		ADD_TEST(TST_m4Acceptance::t116MirrorRowJumps);
		ADD_TEST(TST_m4Acceptance::t117ReplaceAllPageReferences);
		ADD_TEST(TST_m4Acceptance::t118EditCopyOfLibraryPart);
		ADD_TEST(TST_m4Acceptance::t119InfoPageRenamesTile);
		ADD_TEST(TST_m4Acceptance::t119TileFollowsRename);
		ADD_TEST(TST_m4Acceptance::t119TileFollowsSymbolEdit);
		ADD_TEST(TST_m4Acceptance::t120PrintRangeAndReports);
		ADD_TEST(TST_m4Acceptance::t121StarDeltaDocRuns);
		ADD_TEST(TST_m4Acceptance::t122StaticLayersFollowEdits);
		ADD_TEST(TST_m4Acceptance::t127BrowserFilterAndDrop);
		ADD_TEST(TST_m4Acceptance::t128RibbonAdditions);
		ADD_TEST(TST_m4Acceptance::t129WireChainSelectDelete);
		ADD_TEST(TST_m4Acceptance::t130IdealWires);
	}

private:
	// T-095: the documentation data of a v2 file shows in the UI: the coil's article in the Properties panel, the
	// project's title-block fields in the Project Properties dialog; Save As writes format version 2 with the article.
	TEST_FUNCTION(t095DocumentationDataShows)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		const Definition* root = rootBlock(window);
		const Id control = sheetNamed(*root, QStringLiteral("Control"));
		const Id coil = instanceOf(*root, QStringLiteral("Q1"), kCoil, control);
		TEST_ASSERT(coil != 0);
		SheetView* view = showSheet(window, QStringLiteral("Control"));
		TEST_ASSERT(view != nullptr);
		if (!view || !coil)
			return;
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);
		TEST_ASSERT(ParityTestHelpers::clickInstance(*view, coil));
		TEST_ASSERT(waitUntil([&]() { return window.session().context().selection == std::vector<Id>{ coil }; }));
		QLineEdit* order = waitFind<QLineEdit>(QStringLiteral("properties.device.orderNumber"));
		QLineEdit* maker = waitFind<QLineEdit>(QStringLiteral("properties.device.manufacturer"));
		TEST_ASSERT(order && maker);
		if (order && maker)
		{
			TEST_COMPARE(order->text(), QStringLiteral("3RT2026-1BB40"));
			TEST_COMPARE(maker->text(), QStringLiteral("Siemens"));
		}

		// The Project Properties dialog (File > Settings) holds the file's title-block fields.
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("dialog.projectProperties")));
		ProjectPropertiesDialog* dialog = waitFind<ProjectPropertiesDialog>(QStringLiteral("dialog.projectProperties"));
		TEST_ASSERT(dialog != nullptr);
		if (dialog)
		{
			TEST_COMPARE(dialog->findChild<QLineEdit*>(QStringLiteral("projectProperties.company"))->text(), QStringLiteral("Example Automation Ltd."));
			TEST_COMPARE(dialog->findChild<QLineEdit*>(QStringLiteral("projectProperties.drawingNumber"))->text(), QStringLiteral("SD-0011-E"));
			dialog->reject();
		}

		// Save As: version 2, the article written.
		const QString path = dir.filePath(QStringLiteral("doc.csim"));
		TEST_ASSERT(window.files().saveAs(path));
		TEST_COMPARE(formatVersionOf(path), 2);
		TEST_ASSERT(textOf(path).contains(QStringLiteral("3RT2026-1BB40")));
	}

	// T-096: the select tool's context menu on a block instance locks and unlocks its block, one step each.
	TEST_FUNCTION(t096LockFromSheetMenu)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		using SelectToolTestHelpers::menuItems;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		M3TestHelpers::Nested ids;
		TEST_ASSERT(M3TestHelpers::openNested(window, ids));
		SheetView& view = window.sheetView();
		view.fit();
		QApplication::processEvents();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);
		SelectTool* select = SelectToolTestHelpers::selectTool(window);
		const std::optional<QPointF> a1 = view.viewportPosition(ids.a1);
		TEST_ASSERT(select != nullptr && a1.has_value());
		if (!select || !a1)
			return;
		const Project& project = window.session().context().project;
		const int before = steps(window);
		std::unique_ptr<QMenu> menu(select->contextMenu(view, *a1));
		QAction* lock = menu ? menu->findChild<QAction*>(QStringLiteral("sheet.menu.lock")) : nullptr;
		TEST_ASSERT(lock && lock->isEnabled());
		if (!lock)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(lock));
		TEST_ASSERT(waitUntil([&]() { return project.definition(ids.light)->locked; }));
		TEST_COMPARE(steps(window), before + 1);
		// A locked block is not entered: a double click stays on the root.
		TEST_ASSERT(NestedSliceUiTestHelpers::doubleClickOn(view, QStringLiteral("A1")));
		QApplication::processEvents();
		TEST_ASSERT(view.block() == project.root);

		menu.reset(select->contextMenu(view, *a1));
		QAction* unlock = menu ? menu->findChild<QAction*>(QStringLiteral("sheet.menu.unlock")) : nullptr;
		TEST_ASSERT(unlock && unlock->isEnabled());
		if (!unlock)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(unlock));
		TEST_ASSERT(waitUntil([&]() { return !project.definition(ids.light)->locked; }));
		TEST_COMPARE(steps(window), before + 2);
	}

	// T-097: Insert > Bus Types without bus types opens the Project panel's dialog; the new type is one step and
	// listed in the Project panel's Bus types section.
	TEST_FUNCTION(t097BusTypesFromInsertTab)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.insert"), QStringLiteral("bus.types")));
		BusTypeDialog* dialog = nullptr;
		TEST_ASSERT(waitUntil([&]() {
			dialog = window.projectNavigator().findChild<BusTypeDialog*>(QStringLiteral("dialog.busType"));
			return dialog && dialog->isVisible();
		}));
		if (!dialog)
			return;
		const int before = steps(window);
		TEST_ASSERT(BusUiTestHelpers::fillAndOk(*dialog, QStringLiteral("3W"), { QStringLiteral("L1"), QStringLiteral("L2"), QStringLiteral("L3") }));
		TEST_ASSERT(waitUntil([&]() { return findBusType(window.session().context().project, QStringLiteral("3W")) != nullptr; }));
		TEST_COMPARE(steps(window), before + 1);
		QTreeWidgetItem* section = window.projectNavigator().section(ProjectNavigator::Section::BusTypes);
		TEST_ASSERT(waitUntil([&]() {
			section = window.projectNavigator().section(ProjectNavigator::Section::BusTypes);
			return section && section->childCount() == 1;
		}));
	}

	// T-099: a net label and a rectangle drawn with the Insert tools survive Save As and opening the file again.
	TEST_FUNCTION(t099LabelsAndGraphicsSaved)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("labels.csim"));
		{
			MainWindow window;
			TEST_ASSERT(newProject(window) && withoutFrame(window));
			ProjectSession& session = window.session();
			TEST_ASSERT(addWire(session, { QPoint(4, 5), QPoint(10, 5) }));
			SheetView& view = window.sheetView();
			view.setZoom(1, QPointF());
			view.setOrigin(QPointF(-2, -2));
			TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.netLabel"))));
			InsertToolsTestHelpers::clickGrid(view, QPointF(10, 5));
			QLineEdit* edit = view.textEdit();
			TEST_ASSERT(edit != nullptr);
			if (!edit)
				return;
			TEST_ASSERT(UnitTest::Gui::clearAndType(edit, QStringLiteral("K1_IN")) && UnitTest::Gui::keyClick(edit, Qt::Key_Return));
			TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.rect"))));
			InsertToolsTestHelpers::dragGrid(view, QPointF(14, 2), QPointF(22, 8));
			const Sheet& sheet = rootBlock(window)->sheets().front();
			TEST_COMPARE(sheet.labels().size(), std::size_t(1));
			TEST_COMPARE(sheet.graphics().size(), std::size_t(1));
			TEST_ASSERT(window.files().saveAs(path));
		}
		const QString text = textOf(path);
		TEST_ASSERT(text.contains(QStringLiteral("\"labels\"")) && text.contains(QStringLiteral("\"graphics\"")) && text.contains(QStringLiteral("K1_IN")));

		MainWindow again;
		TEST_ASSERT(show(again));
		TEST_ASSERT(again.openProject(path));
		const Definition* root = rootBlock(again);
		TEST_ASSERT(root && !root->sheets().empty());
		if (!root || root->sheets().empty())
			return;
		const Sheet& sheet = root->sheets().front();
		TEST_ASSERT(sheet.labels().size() == 1 && sheet.labels().front().name == QStringLiteral("K1_IN") && sheet.labels().front().kind == Label::Kind::Net);
		TEST_ASSERT(sheet.graphics().size() == 1 && sheet.graphics().front().shape.type == SymbolShape::Type::Rect);
		TEST_ASSERT(sheet.graphics().size() == 1 && sheet.graphics().front().shape.points == (std::vector<QPointF>{ QPointF(14, 2), QPointF(22, 8) }));
	}

	// T-100: the Properties panel's sheet format (nothing selected) sets A4 portrait: the paper is 84 x 118.8 grid,
	// the frame is drawn, View > Fit Page shows the whole paper; one undo step.
	TEST_FUNCTION(t100SheetFormatInProperties)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		const CommandContext& context = window.session().context();
		QComboBox* format = waitFind<QComboBox>(QStringLiteral("properties.sheet.format"));
		TEST_ASSERT(format != nullptr);
		if (!format)
			return;
		const int before = steps(window);
		TEST_ASSERT(UnitTest::Gui::selectComboIndex(format, format->findData(QStringLiteral("A4-portrait"))));
		TEST_ASSERT(waitUntil([&]() { return context.project.definition(context.block)->sheet(context.sheet)->format == QStringLiteral("A4-portrait"); }));
		TEST_COMPARE(steps(window), before + 1);
		const SheetLayout layout = sheetLayout(context.project, context.block, context.sheet);
		TEST_ASSERT(layout.hasPaper());
		TEST_ASSERT(qAbs(layout.paper.width() - 84) < 1e-6 && qAbs(layout.paper.height() - 118.8) < 1e-6);
		SheetView& view = window.sheetView();
		TEST_ASSERT(frameDrawn(view));

		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.view"), QStringLiteral("view.fitPage")));
		QApplication::processEvents();
		const QRectF shown(QPointF(0, 0), QSizeF(view.size()));
		TEST_ASSERT(shown.adjusted(-1, -1, 1, 1).contains(view.toViewport(layout.paper.topLeft())));
		TEST_ASSERT(shown.adjusted(-1, -1, 1, 1).contains(view.toViewport(layout.paper.bottomRight())));
	}

	// T-101: File > Open on a v1 file asks; Only load leaves the file as it is; File > Save then asks again and Save in
	// new format writes v2.
	TEST_FUNCTION(t101OlderFormatOpenAndSave)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		using namespace OlderFormatTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;

		QTemporaryDir folder;
		const QString path = copyV1(folder, QStringLiteral("old.csim"));
		TEST_ASSERT(!path.isEmpty());
		const QByteArray v1 = M4TestHelpers::contentOf(path);
		MainWindow window;
		TEST_ASSERT(show(window));
		window.files().setPathPrompt([&path](bool save, const QString&) { return save ? QString() : path; });
		bool asked = false;
		choose(QStringLiteral("dialog.olderFormat"), QStringLiteral("dialog.olderFormat.loadOnly"), asked);
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.open")));
		TEST_ASSERT(waitUntil([&]() { return asked && !window.session().context().project.root.isNull(); }));
		TEST_ASSERT(M4TestHelpers::contentOf(path) == v1);
		TEST_COMPARE(window.session().context().olderFormat, 1);

		window.session().markModified();
		window.actionHub().refresh();
		choose(QStringLiteral("dialog.olderFormatSave"), QStringLiteral("dialog.olderFormatSave.saveNew"), asked);
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.save")));
		TEST_ASSERT(waitUntil([&]() { return asked && formatVersionOf(path) == 2; }));
		TEST_ASSERT(M4TestHelpers::contentOf(path + QStringLiteral(".bak")) == v1);
	}

	// T-102: a contactor coil placed from the component browser is tagged Q1, the next Q2 (IEC 81346-2).
	TEST_FUNCTION(t102CoilPlacedAsQ)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(browserAndView(window));
		TEST_ASSERT(armFromBrowser(window, kCoil));
		ComponentBrowserTestHelpers::clickGrid(window.sheetView(), QPointF(20, 20));
		ComponentBrowserTestHelpers::clickGrid(window.sheetView(), QPointF(36, 20));
		const Id first = ComponentBrowserTestHelpers::instanceAt(window, QPoint(20, 20));
		const Id second = ComponentBrowserTestHelpers::instanceAt(window, QPoint(36, 20));
		TEST_ASSERT(first && second);
		TEST_COMPARE(tagOf(*rootBlock(window), first), QStringLiteral("Q1"));
		TEST_COMPARE(tagOf(*rootBlock(window), second), QStringLiteral("Q2"));
	}

	// T-103: two sheets of the root joined only by net labels: the pushbutton on sheet 1 lights the lamp on sheet 2,
	// whose own tab shows it lit.
	TEST_FUNCTION(t103LabelsJoinSheetsInSimulation)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		const Id sheet1 = session.context().sheet;
		const CommandResult added = session.run(QStringLiteral("sheet.add"));
		TEST_ASSERT(added.ok);
		const Id sheet2 = Id(added.data.toULongLong());
		const Id supply = place(session, kSupply, 10, 10, sheet1);
		const Id button = place(session, kPushbuttonNo, 20, 10, sheet1);
		const Id lamp = place(session, kLamp, 20, 10, sheet2);
		TEST_ASSERT(supply && button && lamp);
		const std::vector<QPoint> s = pinsTopFirst(window, supply);
		const std::vector<QPoint> b = pinsTopFirst(window, button);
		const std::vector<QPoint> l = pinsTopFirst(window, lamp);
		TEST_ASSERT(s.size() == 2 && b.size() == 2 && l.size() == 2);
		if (s.size() != 2 || b.size() != 2 || l.size() != 2)
			return;
		const int below = std::max(s[1].y(), l[1].y()) + 4;
		TEST_ASSERT(addWire(session, { s[0], b[0] }, sheet1));
		TEST_ASSERT(addWire(session, { b[1], QPoint(b[1].x() + 6, b[1].y()) }, sheet1));
		TEST_ASSERT(addWire(session, { s[1], QPoint(s[1].x(), below), QPoint(s[1].x() + 16, below) }, sheet1));
		TEST_ASSERT(placeLabel(session, QStringLiteral("A"), QStringLiteral("net"), QPoint(b[1].x() + 6, b[1].y()), sheet1));
		TEST_ASSERT(placeLabel(session, QStringLiteral("R"), QStringLiteral("net"), QPoint(s[1].x() + 16, below), sheet1));
		TEST_ASSERT(addWire(session, { QPoint(l[0].x() - 6, l[0].y()), l[0] }, sheet2));
		TEST_ASSERT(addWire(session, { l[1], QPoint(l[1].x(), below), QPoint(l[1].x() - 6, below) }, sheet2));
		TEST_ASSERT(placeLabel(session, QStringLiteral("A"), QStringLiteral("net"), QPoint(l[0].x() - 6, l[0].y()), sheet2));
		TEST_ASSERT(placeLabel(session, QStringLiteral("R"), QStringLiteral("net"), QPoint(l[1].x() - 6, below), sheet2));

		const QUuid root = session.context().project.root;
		SheetView* lampView = window.showLocation(root, sheet2);
		SheetView* buttonView = window.showLocation(root, sheet1);
		TEST_ASSERT(lampView && buttonView && lampView != buttonView);
		if (!lampView || !buttonView || lampView == buttonView)
			return;
		buttonView->fit();
		TEST_ASSERT(startSimulation(window));
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.05));
		const QString lampTag = tagOf(*rootBlock(window), lamp);
		TEST_ASSERT(!flag(window, lampTag + QStringLiteral(".on")));
		const std::optional<QPointF> at = buttonView->viewportPosition(button);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		LatchSliceTestHelpers::press(*buttonView, *at);
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.1));
		TEST_ASSERT_M(flag(window, lampTag + QStringLiteral(".on")), "the lamp on sheet 2 is lit through the labels");
		TEST_ASSERT(waitUntil([&]() { return NestedSliceUiTestHelpers::viewFlag(*lampView, lamp, QStringLiteral("on")) == std::optional<bool>(true); }));
		LatchSliceTestHelpers::release(*buttonView, *at);
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.1));
		TEST_ASSERT(!flag(window, lampTag + QStringLiteral(".on")));
		TEST_ASSERT(stopSimulation(window));
	}

	// T-104: each sheet of the documentation example draws its paper, frame and title block; View > Fit Page shows the
	// whole paper.
	TEST_FUNCTION(t104PaperFrameTitleBlock)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		const CommandContext& context = window.session().context();
		const Theme& light = Theme::get(Theme::Kind::Light);
		for (const char* name : { "Power", "Control", "Lamps" })
		{
			SheetView* view = showSheet(window, QString::fromLatin1(name));
			TEST_ASSERT_M(view != nullptr, name);
			if (!view)
				return;
			TEST_ASSERT_M(frameDrawn(*view), std::string("frame on ") + name);
			const SheetLayout layout = sheetLayout(context.project, context.project.root, view->sheet());
			TEST_ASSERT(layout.hasPaper());
			view->fitRect(layout.titleBlock);
			QApplication::processEvents();
			TEST_ASSERT_M(inkIn(*view, layout.titleBlock.adjusted(1, 1, -1, -1), light.ink) > 200, std::string("title block texts on ") + name);
			TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.view"), QStringLiteral("view.fitPage")));
			QApplication::processEvents();
			const QRectF shown = QRectF(QPointF(0, 0), QSizeF(view->size())).adjusted(-1, -1, 1, 1);
			TEST_ASSERT(shown.contains(view->toViewport(layout.paper.topLeft())) && shown.contains(view->toViewport(layout.paper.bottomRight())));
		}
	}

	// T-105: File > Export Reports writes the BOM and the wire list as CSV: one line per row plus the header.
	TEST_FUNCTION(t105ReportsToCsv)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		using OutputUiTestHelpers::choose;
		using OutputUiTestHelpers::openDialog;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		const int bomRows = int(window.session().run(QStringLiteral("query.bom")).data.toList().size());
		const int wireRows = int(window.session().run(QStringLiteral("query.wireList")).data.toList().size());
		TEST_ASSERT(bomRows >= 8 && wireRows >= 10);
		for (const char* kind : { "bom", "wireList" })
		{
			ReportExportDialog* dialog = openDialog<ReportExportDialog>(window, QStringLiteral("dialog.exportReports"));
			TEST_ASSERT(dialog != nullptr);
			if (!dialog)
				return;
			TEST_ASSERT(choose(*dialog, QStringLiteral("dialog.exportReports.kind"), QString::fromLatin1(kind)));
			TEST_ASSERT(choose(*dialog, QStringLiteral("dialog.exportReports.format"), QStringLiteral("csv")));
			const QString file = dir.filePath(QString::fromLatin1(kind) + QStringLiteral(".csv"));
			dialog->findChild<QLineEdit*>(QStringLiteral("dialog.exportReports.file"))->setText(file);
			QPointer<ReportExportDialog> shown(dialog);
			TEST_ASSERT(UnitTest::Gui::click(dialog->findChild<QPushButton*>(QStringLiteral("dialog.exportReports.ok"))));
			TEST_ASSERT(waitUntil([&]() { return !shown || !shown->isVisible(); }));
			const QStringList lines = linesOf(file);
			TEST_COMPARE(int(lines.size()), (QString::fromLatin1(kind) == QStringLiteral("bom") ? bomRows : wireRows) + 1);
		}
		TEST_ASSERT(textOf(dir.filePath(QStringLiteral("bom.csv"))).contains(QStringLiteral("3RT2026-1BB40")));
	}

	// T-106: Insert > New Part makes a contact part; the component browser lists it under "This project", and it is
	// placed from there; a library part offers no Edit Symbol (read-only).
	TEST_FUNCTION(t106AuthoredPartListedAndPlaced)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(browserAndView(window));
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.insert"), QStringLiteral("dialog.newPart")));
		NewPartDialog* dialog = waitFind<NewPartDialog>(QStringLiteral("dialog.newPart"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(dialog->setBehaviour(QStringLiteral("Contact")));
		TEST_ASSERT(UnitTest::Gui::clearAndType(&dialog->nameField(), QStringLiteral("Key switch")));
		QDialogButtonBox* buttons = UnitTest::Gui::find<QDialogButtonBox>(QStringLiteral("newPart.buttons"));
		TEST_ASSERT(buttons && UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
		QUuid part;
		TEST_ASSERT(waitUntil([&]() {
			for (const auto& [id, definition] : window.session().context().project.definitions())
				if (definition.kind() == Definition::Kind::Part && localized(definition.name, "en") == QStringLiteral("Key switch"))
					part = id;
			return !part.isNull() && window.componentBrowser().tile(idText(part), ComponentBrowser::kProjectSource) != nullptr;
		}));
		if (part.isNull())
			return;
		QWidget* rootPage = SymbolEditorPagesTestHelpers::pageOf(window, window.sheetViews().front());
		TEST_ASSERT(rootPage != nullptr);
		if (!rootPage)
			return;
		window.centreArea().showPage(rootPage);
		TEST_ASSERT(waitUntil([&]() { return &window.sheetView() == window.sheetViews().front() && window.sheetView().isVisible(); }));
		window.sheetView().setZoom(1, QPointF());
		window.sheetView().setOrigin(QPointF(-2, -2));
		TEST_ASSERT(armFromBrowser(window, idText(part), ComponentBrowser::kProjectSource));
		const int before = steps(window);
		ComponentBrowserTestHelpers::clickGrid(window.sheetView(), QPointF(24, 16));
		TEST_COMPARE(ComponentBrowserTestHelpers::definitionAt(window, QPoint(24, 16)), part);
		TEST_COMPARE(steps(window), before + 1);

		QLineEdit* filter = UnitTest::Gui::find<QLineEdit>(QStringLiteral("componentBrowser.filter"));
		TEST_ASSERT(filter != nullptr);
		if (filter)
			ComponentBrowserTestHelpers::setSearch(*filter, QString());
		TEST_ASSERT(waitUntil([&]() { return window.componentBrowser().tile(kLamp) != nullptr; }));
		std::unique_ptr<QMenu> menu(SymbolEditorTestHelpers::tileMenu(window, kLamp));
		QAction* editSymbol = menu ? menu->findChild<QAction*>(QStringLiteral("library.menu.editSymbol")) : nullptr;
		TEST_ASSERT(editSymbol != nullptr);
		if (editSymbol)
			TEST_ASSERT(!editSymbol->isEnabled());
	}

	// T-107: dragging a contact into another column with the select tool moves its row in the coil's contact mirror
	// (the cross-references follow the edit).
	TEST_FUNCTION(t107MirrorFollowsMovedContact)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		const Id coil = place(session, kCoil, 20, 20);
		const Id contact = place(session, QStringLiteral("Aux contact NO"), 40, 20);
		TEST_ASSERT(coil && contact);
		const QString tag = tagOf(*rootBlock(window), coil);
		TEST_ASSERT(session.run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(contact) }, { "device", tag } }).ok);
		const auto row = [&]() {
			const std::shared_ptr<const CrossReferences> references = crossReferences(session.context().project, *rootBlock(window));
			const DeviceCrossReference* device = references ? references->deviceOfInstance(coil) : nullptr;
			return device && device->mirror().size() == 1 ? device->mirror().front() : QString();
		};
		const QString before = row();
		TEST_ASSERT(!before.isEmpty());
		SheetView& view = window.sheetView();
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(10, 10));
		QApplication::processEvents();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);
		const QRectF box = instanceBounds(session.context().project, *rootBlock(window)->instance(contact));
		WireEditorTestHelpers::dragGrid(view, box.center(), box.center() + QPointF(20, 0), Qt::NoModifier);
		TEST_ASSERT(waitUntil([&]() { return rootBlock(window)->instance(contact)->position == QPoint(60, 20); }));
		const QString after = row();
		TEST_ASSERT_M(!after.isEmpty() && after != before, (before + QStringLiteral(" -> ") + after).toStdString());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(row(), before);
	}

	// T-108: Simulation > Check covers the project: a lone page reference gives erc.unpairedPageReference in the
	// Messages panel; the documentation example gives no ERC finding.
	TEST_FUNCTION(t108CheckCoversProject)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		{
			MainWindow window;
			TEST_ASSERT(newProject(window) && withoutFrame(window));
			TEST_ASSERT(addWire(window.session(), { QPoint(4, 10), QPoint(12, 10) }));
			TEST_ASSERT(placeLabel(window.session(), QStringLiteral("X9"), QStringLiteral("pageReference"), QPoint(12, 10)));
			TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("erc.run")));
			TEST_ASSERT(waitUntil([]() { return messageRows(QStringLiteral("erc.unpairedPageReference")) == 1; }));
		}
		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("erc.run")));
		QApplication::processEvents();
		TEST_COMPARE(messageRowsWithPrefix(QStringLiteral("erc.")), 0);
	}

	// T-109: a net label placed on a wire end draws a junction dot; a text drawn with the text tool is hit by a click
	// of the select tool and drawn in ink.
	TEST_FUNCTION(t109LabelDotAndGraphicHit)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		TEST_ASSERT(addWire(session, { QPoint(14, 10), QPoint(20, 10) }));
		SheetView& view = window.sheetView();
		view.setTheme(Theme::Kind::Light);
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -2));
		QApplication::processEvents();
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.netLabel"))));
		InsertToolsTestHelpers::clickGrid(view, QPointF(20, 10));
		TEST_ASSERT(view.textEdit() != nullptr);
		if (!view.textEdit())
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(view.textEdit(), QStringLiteral("N7")) && UnitTest::Gui::keyClick(view.textEdit(), Qt::Key_Return));
		const auto dots = junctionDots(session.context().project, *rootBlock(window), session.context().sheet);
		TEST_ASSERT(dots && std::find(dots->begin(), dots->end(), QPoint(20, 10)) != dots->end());

		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.text"))));
		InsertToolsTestHelpers::clickGrid(view, QPointF(16, 19));
		TEST_ASSERT(view.textEdit() != nullptr);
		if (!view.textEdit())
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(view.textEdit(), QStringLiteral("Cabinet A")) && UnitTest::Gui::keyClick(view.textEdit(), Qt::Key_Return));
		const Sheet& sheet = rootBlock(window)->sheets().front();
		TEST_COMPARE(sheet.graphics().size(), std::size_t(1));
		if (sheet.graphics().size() != 1)
			return;
		const Graphic text = sheet.graphics().front();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);
		session.setSelection({});
		InsertToolsTestHelpers::clickGrid(view, graphicBounds(text).center());
		TEST_ASSERT(waitUntil([&]() { return session.context().selection == std::vector<Id>{ text.id() }; }));
		session.setSelection({});
		view.setZoom(SheetView::kMaxZoom, view.toViewport(graphicBounds(text).center()));	// the small text large enough for solid ink pixels
		QApplication::processEvents();
		TEST_ASSERT(inkIn(view, graphicBounds(text), Theme::get(Theme::Kind::Light).ink) > 20);
	}

	// T-110: File > Export PDF/SVG/PNG (prompt injected): the PDF has every page, the SVG the title, the PNG A3 at 150 dpi.
	TEST_FUNCTION(t110QuickExports)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		ExportTools* tools = window.findChild<ExportTools*>(QStringLiteral("exportTools"));
		TEST_ASSERT(tools != nullptr);
		if (!tools)
			return;
		QString answer;
		tools->setFilePrompt([&answer](const QString&, const QString&) { return answer; });
		answer = dir.filePath(QStringLiteral("quick.pdf"));
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.exportPdf")));
		TEST_ASSERT(waitUntil([&]() { return OutputUiTestHelpers::pdfPageCount(answer) == 6; }));
		answer = dir.filePath(QStringLiteral("quick.svg"));
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.exportSvg")));
		TEST_ASSERT(waitUntil([&]() { return textOf(answer).contains(QStringLiteral("Star-delta starter 11 kW")); }));
		answer = dir.filePath(QStringLiteral("quick.png"));
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.exportPng")));
		TEST_ASSERT(waitUntil([&]() { return QImage(answer).size() == QSize(2480, 1754); }));
	}

	// T-111: the Control sheet draws the contact mirror under Q1's coil: a mirror row is found and drawn in ink.
	TEST_FUNCTION(t111CrossReferenceTextsDrawn)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;

		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		const Definition* root = rootBlock(window);
		const Id control = sheetNamed(*root, QStringLiteral("Control"));
		const Id coil = instanceOf(*root, QStringLiteral("Q1"), kCoil, control);
		SheetView* view = showSheet(window, QStringLiteral("Control"));
		TEST_ASSERT(view && coil);
		if (!view || !coil)
			return;
		const QRectF box = instanceBounds(window.session().context().project, *root->instance(coil));
		const std::optional<QPointF> row = findReference(window, control, box.adjusted(-6, 0, 6, 14), CrossReferenceHit::Kind::Contact);
		TEST_ASSERT(row.has_value());
		if (!row)
			return;
		view->setTheme(Theme::Kind::Light);
		showPoint(*view, *row);
		// Cross-reference texts are drawn in the theme's label colour.
		TEST_ASSERT(inkIn(*view, QRectF(*row - QPointF(1, 1), QSizeF(4, 2)), Theme::get(Theme::Kind::Light).label) > 5);
	}

	// T-112: the Export dialog's PDF has the BOM and wire list pages by default and only the sheets without them.
	TEST_FUNCTION(t112ReportPagesInPdf)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		using OutputUiTestHelpers::openDialog;
		using OutputUiTestHelpers::pdfPageCount;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		for (const bool withReports : { true, false })
		{
			ExportDialog* dialog = openDialog<ExportDialog>(window, QStringLiteral("dialog.export"));
			TEST_ASSERT(dialog != nullptr);
			if (!dialog)
				return;
			QCheckBox* reports = dialog->findChild<QCheckBox*>(QStringLiteral("dialog.export.reports"));
			TEST_ASSERT(reports && reports->isChecked());
			if (!withReports)
				TEST_ASSERT(UnitTest::Gui::setChecked(reports, false));
			const QString file = dir.filePath(withReports ? QStringLiteral("with.pdf") : QStringLiteral("without.pdf"));
			dialog->findChild<QLineEdit*>(QStringLiteral("dialog.export.file"))->setText(file);
			QPointer<ExportDialog> shown(dialog);
			TEST_ASSERT(UnitTest::Gui::click(dialog->findChild<QPushButton*>(QStringLiteral("dialog.export.ok"))));
			TEST_ASSERT(waitUntil([&]() { return !shown || !shown->isVisible(); }));
			TEST_COMPARE(pdfPageCount(file), withReports ? 6 : 3);
		}
	}

	// T-113: a circle dragged with Insert > Circle is one undo step; two page references "L1" typed in place join two
	// wires into one net.
	TEST_FUNCTION(t113DrawingAndPageReferences)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window) && withoutFrame(window));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -2));
		QApplication::processEvents();
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.insert"), QStringLiteral("tool.circle")));
		const int before = steps(window);
		InsertToolsTestHelpers::dragGrid(view, QPointF(30, 10), QPointF(33, 10));
		const Sheet& sheet = rootBlock(window)->sheets().front();
		TEST_ASSERT(sheet.graphics().size() == 1 && sheet.graphics().front().shape.type == SymbolShape::Type::Circle);
		TEST_COMPARE(steps(window), before + 1);

		TEST_ASSERT(addWire(session, { QPoint(4, 5), QPoint(10, 5) }));
		TEST_ASSERT(addWire(session, { QPoint(4, 15), QPoint(10, 15) }));
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.insert"), QStringLiteral("tool.pageReference")));
		for (const QPoint at : { QPoint(10, 5), QPoint(10, 15) })
		{
			InsertToolsTestHelpers::clickGrid(view, QPointF(at));
			QLineEdit* edit = view.textEdit();
			TEST_ASSERT(edit != nullptr);
			if (!edit)
				return;
			TEST_ASSERT(UnitTest::Gui::clearAndType(edit, QStringLiteral("L1")) && UnitTest::Gui::keyClick(edit, Qt::Key_Return));
		}
		const std::vector<Net> nets = rootBlock(window)->nets(session.context().project);
		const Sheet& now = rootBlock(window)->sheets().front();
		TEST_COMPARE(now.labels().size(), std::size_t(2));
		TEST_COMPARE(now.wires().size(), std::size_t(2));
		const bool joined = std::any_of(nets.begin(), nets.end(), [](const Net& net) { return net.wires.size() >= std::size_t(2); });
		TEST_ASSERT(joined);
	}

	// T-114 (and T-122's key): Project Properties changes the title, and the title block on the sheet shows it at once;
	// undo brings the old title block back, pixel for pixel. The keyboard cursor is an overlay at the session cursor,
	// which the fit, a Leave and the dialog's focus moves shift when the real mouse is over the view (it then landed in
	// the title block after the undo only): the guard keeps the real mouse out and the view takes no focus, so the grabs
	// show the document only.
	TEST_FUNCTION(t114ProjectPropertiesInTitleBlock)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		SheetView* view = showSheet(window, QStringLiteral("Power"));
		TEST_ASSERT(view != nullptr);
		if (!view)
			return;
		const CommandContext& context = window.session().context();
		const SheetLayout layout = sheetLayout(context.project, context.project.root, view->sheet());
		view->setTheme(Theme::Kind::Light);
		view->fitRect(layout.titleBlock);
		view->setFocusPolicy(Qt::NoFocus);	// no keyboard cursor in the grabs
		view->clearFocus();
		// The title block as the idle view draws it: the same in two grabs in a row.
		QImage before;
		TEST_ASSERT(waitUntil([&]() {
			const QImage now = pixelsIn(*view, layout.titleBlock);
			const bool stable = !before.isNull() && now == before;
			before = now;
			return stable;
		}));

		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("dialog.projectProperties")));
		ProjectPropertiesDialog* dialog = waitFind<ProjectPropertiesDialog>(QStringLiteral("dialog.projectProperties"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		const int steps0 = steps(window);
		dialog->findChild<QLineEdit*>(QStringLiteral("projectProperties.title"))->setText(QStringLiteral("Conveyor drive 2"));
		QDialogButtonBox* buttons = dialog->findChild<QDialogButtonBox*>(QStringLiteral("projectProperties.buttons"));
		TEST_ASSERT(buttons && UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
		TEST_ASSERT(waitUntil([&]() { return context.project.properties.title == QStringLiteral("Conveyor drive 2"); }));
		TEST_COMPARE(steps(window), steps0 + 1);
		TEST_ASSERT(!view->hasFocus());
		TEST_ASSERT(waitUntil([&]() { return pixelsIn(*view, layout.titleBlock) != before; }));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(context.project.properties.title != QStringLiteral("Conveyor drive 2"));
		TEST_ASSERT(waitUntil([&]() { return pixelsIn(*view, layout.titleBlock) == before; }));
	}

	// T-115: the documentation slice opens with both A3 sheets framed; pressing S1 on Control closes Q1's main
	// contacts on Power (the coil is fed through page references).
	TEST_FUNCTION(t115DocSliceRuns)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;

		MainWindow window;
		TEST_ASSERT(show(window));
		TEST_ASSERT(window.openProject(QStringLiteral(CS_FIXTURES_DIR "/docSlice.csim")));
		for (const char* name : { "Power", "Control" })
		{
			SheetView* view = showSheet(window, QString::fromLatin1(name));
			TEST_ASSERT_M(view && frameDrawn(*view), std::string("frame on ") + name);
		}
		SheetView* control = showSheet(window, QStringLiteral("Control"));
		TEST_ASSERT(control != nullptr);
		if (!control)
			return;
		const Id s1 = instanceOf(*rootBlock(window), QStringLiteral("S1"));
		TEST_ASSERT(s1 != 0);
		TEST_ASSERT(startSimulation(window));
		TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.05));
		TEST_ASSERT(!flag(window, QStringLiteral("Q1.output")));
		const std::optional<QPointF> at = control->viewportPosition(s1);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		LatchSliceTestHelpers::press(*control, *at);
		TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.2));
		TEST_ASSERT(flag(window, QStringLiteral("Q1.output")));
		TEST_ASSERT(flag(window, QStringLiteral("M1.on")));
		LatchSliceTestHelpers::release(*control, *at);
		TEST_ASSERT(stopSimulation(window));
	}

	// T-116: a double click on a contact mirror row under Q1's coil (Control) shows the contact's sheet with the
	// contact selected; Back returns to Control.
	TEST_FUNCTION(t116MirrorRowJumps)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		const Definition* root = rootBlock(window);
		const Id control = sheetNamed(*root, QStringLiteral("Control"));
		const Id power = sheetNamed(*root, QStringLiteral("Power"));
		const Id coil = instanceOf(*root, QStringLiteral("Q1"), kCoil, control);
		SheetView* view = showSheet(window, QStringLiteral("Control"));
		TEST_ASSERT(view && coil);
		if (!view || !coil)
			return;
		// A main contact row: its contact is on Power.
		Id target = 0;
		const QRectF box = instanceBounds(window.session().context().project, *root->instance(coil));
		std::optional<QPointF> row;
		const std::shared_ptr<const CrossReferences> references = crossReferences(window.session().context().project, *root);
		const DeviceCrossReference* device = references ? references->deviceOfInstance(coil) : nullptr;
		TEST_ASSERT(device != nullptr);
		if (!device)
			return;
		for (const CrossReferenceContact& contact : device->contacts)
			if (!row && contact.place.sheet == power)
			{
				target = contact.instance;
				row = findReference(window, control, box.adjusted(-8, 0, 8, 16), CrossReferenceHit::Kind::Contact, target);
			}
		TEST_ASSERT(row.has_value() && target != 0);
		if (!row)
			return;
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);
		showPoint(*view, *row);
		InsertToolsTestHelpers::doubleClickGrid(*view, *row);
		TEST_ASSERT(waitUntil([&]() { return window.sheetView().sheet() == power; }));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ target });
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.back")).ok);
		TEST_ASSERT(waitUntil([&]() { return window.sheetView().sheet() == control; }));
	}

	// T-117: Find and Replace (labels only) renames all page references "L+" on the three sheets in one undo step; they
	// stay paired (no ERC finding); undo restores them.
	TEST_FUNCTION(t117ReplaceAllPageReferences)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		const auto named = [&](const QString& name) {
			int count = 0;
			for (const Sheet& sheet : rootBlock(window)->sheets())
				for (const Label& label : sheet.labels())
					if (label.name == name)
						++count;
			return count;
		};
		const int plus = named(QStringLiteral("L+"));
		TEST_ASSERT(plus >= 3);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("view.find"))));
		TEST_ASSERT(waitUntil([&]() { return window.findBar().isVisible(); }));
		for (const char* scope : { "tags", "labels", "texts" })
		{
			QCheckBox* box = window.findChild<QCheckBox*>(QStringLiteral("findBar.scope.") + QLatin1String(scope));
			TEST_ASSERT(box != nullptr);
			if (box)
				box->setChecked(QLatin1String(scope) == QLatin1String("labels"));
		}
		window.findBar().textField().setText(QStringLiteral("L+"));
		window.findBar().replaceField().setText(QStringLiteral("P24"));
		QPushButton* replaceAll = window.findChild<QPushButton*>(QStringLiteral("findBar.replaceAll"));
		TEST_ASSERT(replaceAll && waitUntil([replaceAll]() { return replaceAll->isEnabled(); }));
		if (!replaceAll)
			return;
		const int before = steps(window);
		TEST_ASSERT(UnitTest::Gui::click(replaceAll));
		TEST_ASSERT(waitUntil([&]() { return named(QStringLiteral("P24")) == plus; }));
		TEST_COMPARE(named(QStringLiteral("L+")), 0);
		TEST_COMPARE(steps(window), before + 1);
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("erc.run")));
		QApplication::processEvents();
		TEST_COMPARE(messageRowsWithPrefix(QStringLiteral("erc.")), 0);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(named(QStringLiteral("L+")), plus);
	}

	// T-118: Edit Copy on the lamp's browser tile opens the copy in the symbol editor (Symbol tab shown); a rectangle
	// dragged with Symbol > Rectangle is one step and is stored in the copy, which is placed from the browser.
	TEST_FUNCTION(t118EditCopyOfLibraryPart)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(browserAndView(window));
		SheetView* rootView = &window.sheetView();
		std::unique_ptr<QMenu> menu(SymbolEditorTestHelpers::tileMenu(window, kLamp));
		QAction* editCopy = menu ? menu->findChild<QAction*>(QStringLiteral("library.menu.editCopy")) : nullptr;
		TEST_ASSERT(editCopy && editCopy->isEnabled());
		if (!editCopy)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(editCopy));
		TEST_ASSERT(waitUntil([&]() { return window.symbolEditors().editors().size() == 1; }));
		if (window.symbolEditors().editors().size() != 1)
			return;
		SymbolEditor* editor = window.symbolEditors().editors().front();
		TEST_ASSERT(SymbolEditorTestHelpers::symbolTabShown(window));
		const QUuid copy = editor->part() ? editor->part()->id() : QUuid();
		TEST_ASSERT(!copy.isNull());
		const std::size_t shapes = editor->draft().symbol.shapes.size();
		const int before = steps(window);
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.symbol"), QStringLiteral("symbol.rect")));
		SymbolEditorTestHelpers::dragGrid(editor->canvas(), QPointF(-3, -3), QPointF(3, 3));
		TEST_ASSERT(waitUntil([&]() { return editor->draft().symbol.shapes.size() == shapes + 1; }));
		TEST_COMPARE(steps(window), before + 1);
		const Symbol* stored = SymbolEditorPagesTestHelpers::storedSymbol(window, copy);
		TEST_ASSERT(stored && stored->shapes.size() == shapes + 1 && stored->shapes.back().type == SymbolShape::Type::Rect);

		QWidget* rootPage = SymbolEditorPagesTestHelpers::pageOf(window, rootView);
		TEST_ASSERT(rootPage != nullptr);
		if (!rootPage)
			return;
		window.centreArea().showPage(rootPage);
		TEST_ASSERT(waitUntil([&]() { return &window.sheetView() == rootView && rootView->isVisible(); }));
		rootView->setZoom(1, QPointF());
		rootView->setOrigin(QPointF(-2, -2));
		TEST_ASSERT(armFromBrowser(window, idText(copy), ComponentBrowser::kProjectSource));
		ComponentBrowserTestHelpers::clickGrid(*rootView, QPointF(20, 20));
		TEST_COMPARE(ComponentBrowserTestHelpers::definitionAt(window, QPoint(20, 20)), copy);
	}

	// T-119: the Info page's English name renames the part, and its component browser tile follows.
	TEST_FUNCTION(t119InfoPageRenamesTile)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(browserAndView(window));
		const QUuid part = SymbolEditorPagesTestHelpers::newPart(window, QStringLiteral("Horn"), QStringLiteral("Load"));
		TEST_ASSERT(!part.isNull());
		SymbolEditor* editor = SymbolEditorPagesTestHelpers::openEditor(window, part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		TEST_ASSERT(SymbolEditorPagesTestHelpers::showEditorPage(*editor, QStringLiteral(".page.info")));
		QLineEdit* english = waitFind<QLineEdit>(editor->objectName() + QStringLiteral(".info.name.en"));
		TEST_ASSERT(english != nullptr);
		if (!english)
			return;
		const int before = steps(window);
		TEST_ASSERT(UnitTest::Gui::clearAndType(english, QStringLiteral("Signal horn")) && UnitTest::Gui::keyClick(english, Qt::Key_Return));
		TEST_ASSERT(waitUntil([&]() { return localized(window.session().context().project.definition(part)->name, "en") == QStringLiteral("Signal horn"); }));
		TEST_COMPARE(steps(window), before + 1);
	}

	// T-119/T-127 (I-022): renaming a project part on the Info page (en, then de) renames its component browser tile;
	// the filter and the collapsed sections survive the rebuild.
	TEST_FUNCTION(t119TileFollowsRename)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(browserAndView(window));
		const QUuid part = SymbolEditorPagesTestHelpers::newPart(window, QStringLiteral("Horn"), QStringLiteral("Load"));
		TEST_ASSERT(!part.isNull());
		ComponentBrowser& browser = window.componentBrowser();
		QLineEdit* filter = waitFind<QLineEdit>(QStringLiteral("componentBrowser.filter"));
		TEST_ASSERT(filter != nullptr);
		if (!filter)
			return;
		TEST_ASSERT(waitUntil([&]() { return browser.tile(idText(part), ComponentBrowser::kProjectSource) != nullptr; }));
		browser.setSectionOpen(QStringLiteral("project"), false);	// kept only while not filtering
		TEST_ASSERT(browser.collapsedSections().contains(QStringLiteral("project")));
		TEST_ASSERT(UnitTest::Gui::clearAndType(filter, QStringLiteral("horn")));
		TEST_ASSERT(waitUntil([&]() { return browser.shownParts().size() == 2; }));	// and the standard Horn / buzzer (T-164)
		SymbolEditor* editor = SymbolEditorPagesTestHelpers::openEditor(window, part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		TEST_ASSERT(SymbolEditorPagesTestHelpers::showEditorPage(*editor, QStringLiteral(".page.info")));
		QLineEdit* english = waitFind<QLineEdit>(editor->objectName() + QStringLiteral(".info.name.en"));
		QLineEdit* german = waitFind<QLineEdit>(editor->objectName() + QStringLiteral(".info.name.de"));
		TEST_ASSERT(english && german);
		if (!english || !german)
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(english, QStringLiteral("Signal horn")) && UnitTest::Gui::keyClick(english, Qt::Key_Return));
		TEST_ASSERT(UnitTest::Gui::clearAndType(german, QStringLiteral("Signalhupe")) && UnitTest::Gui::keyClick(german, Qt::Key_Return));
		const QString expected = localized(window.session().context().project.definition(part)->name, uiLanguage());
		QString shown;
		TEST_ASSERT_M(waitUntil([&]() {
			QToolButton* tile = browser.tile(idText(part), ComponentBrowser::kProjectSource);
			shown = tile ? tile->property("name").toString() : QString();
			return shown == expected;
		}, 3000), (QStringLiteral("tile shows '") + shown + QStringLiteral("', expected '") + expected + QStringLiteral("'")).toStdString());
		TEST_COMPARE(filter->text(), QStringLiteral("horn"));
		TEST_ASSERT(browser.collapsedSections().contains(QStringLiteral("project")));
		TEST_COMPARE(browser.shownParts().size(), std::size_t(2));
	}

	// T-118/T-127 (I-022): a symbol edit draws the project part's browser thumbnail again, in place (same tile).
	TEST_FUNCTION(t119TileFollowsSymbolEdit)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(browserAndView(window));
		const QUuid part = SymbolEditorPagesTestHelpers::newPart(window, QStringLiteral("Beacon"), QStringLiteral("Load"));
		TEST_ASSERT(!part.isNull());
		ComponentBrowser& browser = window.componentBrowser();
		QToolButton* tile = nullptr;
		TEST_ASSERT(waitUntil([&]() { return (tile = browser.tile(idText(part), ComponentBrowser::kProjectSource)) != nullptr; }));
		if (!tile)
			return;
		const QPointer<QToolButton> before = tile;
		const QImage thumbnail = tile->icon().pixmap(QSize(40, 40)).toImage();
		SymbolEditor* editor = SymbolEditorPagesTestHelpers::openEditor(window, part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const int base = steps(window);
		TEST_ASSERT(SymbolEditorPagesTestHelpers::drawCircle(window, *editor, QPointF(1, 1)) >= 0);
		TEST_ASSERT(waitUntil([&]() { return steps(window) > base; }));
		TEST_ASSERT(waitUntil([&]() {
			QToolButton* now = browser.tile(idText(part), ComponentBrowser::kProjectSource);
			return now && now->icon().pixmap(QSize(40, 40)).toImage() != thumbnail;
		}, 3000));
		TEST_ASSERT(!before.isNull() && before == browser.tile(idText(part), ComponentBrowser::kProjectSource));
	}

	// T-120: File > Print (test hook) prints the page range 4 to 5 (BOM onwards) and the current page; Export Reports
	// writes the XLSX workbook.
	TEST_FUNCTION(t120PrintRangeAndReports)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		using OutputUiTestHelpers::openDialog;
		using OutputUiTestHelpers::pdfPageCount;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		PrintTools* print = window.findChild<PrintTools*>(QStringLiteral("printTools"));
		TEST_ASSERT(print != nullptr);
		if (!print)
			return;
		QString output;
		QPrinter::PrintRange range = QPrinter::PageRange;
		print->setPrintPrompt([&](QPrinter& printer, int, int) {
			printer.setOutputFormat(QPrinter::PdfFormat);
			printer.setOutputFileName(output);
			printer.setPrintRange(range);
			printer.setFromTo(range == QPrinter::PageRange ? 4 : 0, range == QPrinter::PageRange ? 5 : 0);
			return true;
		});
		output = dir.filePath(QStringLiteral("range.pdf"));
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.print")));
		TEST_ASSERT(waitUntil([&]() { return pdfPageCount(output) == 2; }));
		output = dir.filePath(QStringLiteral("current.pdf"));
		range = QPrinter::CurrentPage;
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.print")));
		TEST_ASSERT(waitUntil([&]() { return pdfPageCount(output) == 1; }));

		ReportExportDialog* dialog = openDialog<ReportExportDialog>(window, QStringLiteral("dialog.exportReports"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		const QString workbook = dir.filePath(QStringLiteral("reports.xlsx"));
		dialog->findChild<QLineEdit*>(QStringLiteral("dialog.exportReports.file"))->setText(workbook);
		QPointer<ReportExportDialog> shown(dialog);
		TEST_ASSERT(UnitTest::Gui::click(dialog->findChild<QPushButton*>(QStringLiteral("dialog.exportReports.ok"))));
		TEST_ASSERT(waitUntil([&]() { return !shown || !shown->isVisible(); }));
		TEST_ASSERT(contentOf(workbook).startsWith("PK"));
	}

	// T-121: the example's three A3 sheets; S1 on Control starts star (Q1, Q2), K1 changes to delta (Q2 off, Q3 on),
	// never both; the Lamps sheet shows P2 then P3; S0 stops everything.
	TEST_FUNCTION(t121StarDeltaDocRuns)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		const Definition* root = rootBlock(window);
		for (const char* name : { "Power", "Control", "Lamps" })
		{
			const Sheet* sheet = root->sheet(sheetNamed(*root, QString::fromLatin1(name)));
			TEST_ASSERT_M(sheet && sheet->format == QStringLiteral("A3-landscape"), name);
		}
		SheetView* lamps = showSheet(window, QStringLiteral("Lamps"));
		SheetView* control = showSheet(window, QStringLiteral("Control"));
		TEST_ASSERT(lamps && control && lamps != control);
		if (!lamps || !control || lamps == control)
			return;
		const Id s1 = instanceOf(*root, QStringLiteral("S1"));
		const Id s0 = instanceOf(*root, QStringLiteral("S0"));
		const Id p2 = instanceOf(*root, QStringLiteral("P2"));
		const Id p3 = instanceOf(*root, QStringLiteral("P3"));
		TEST_ASSERT(s1 && s0 && p2 && p3);
		TEST_ASSERT(startSimulation(window));
		// T-174: the protective devices F1 and Q0 start open; a click each switches them on.
		for (const bool down : { true, false })
		{
			for (const char* target : { "F1.switchManual", "Q0.switchManual" })
				TEST_ASSERT(window.session().run(QStringLiteral("sim.input"), { { "target", target }, { "value", down } }).ok);
			TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.01));
		}
		TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.05));
		TEST_ASSERT(flag(window, QStringLiteral("P1.on")) && !flag(window, QStringLiteral("M1.on")));
		TEST_ASSERT(tap(window, *control, s1));
		TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.1));
		TEST_ASSERT(flag(window, QStringLiteral("Q1.output")) && flag(window, QStringLiteral("Q2.output")) && !flag(window, QStringLiteral("Q3.output")));
		TEST_COMPARE(signalText(window, QStringLiteral("M1.mode")), QStringLiteral("star"));
		TEST_ASSERT(NestedSliceUiTestHelpers::viewFlag(*lamps, p2, QStringLiteral("on")) == std::optional<bool>(true));
		bool both = false;
		bool delta = false;
		for (int step = 0; step < 40 && !delta; ++step)
		{
			TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.1));
			both = both || (flag(window, QStringLiteral("Q2.output")) && flag(window, QStringLiteral("Q3.output")));
			delta = flag(window, QStringLiteral("Q3.output"));
		}
		TEST_ASSERT(delta && !both);
		TEST_COMPARE(signalText(window, QStringLiteral("M1.mode")), QStringLiteral("delta"));
		TEST_ASSERT(NestedSliceUiTestHelpers::viewFlag(*lamps, p3, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT(NestedSliceUiTestHelpers::viewFlag(*lamps, p2, QStringLiteral("on")) == std::optional<bool>(false));
		TEST_ASSERT(tap(window, *control, s0));
		TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.1));
		TEST_ASSERT(!flag(window, QStringLiteral("Q1.output")) && !flag(window, QStringLiteral("Q3.output")) && !flag(window, QStringLiteral("M1.on")));
		TEST_ASSERT(stopSimulation(window));
	}

	// T-122: with the static layers cached, a running simulation keeps the frame and title block drawn while the
	// dynamic layers change; an edit (a text drawn) and a theme switch show at once.
	TEST_FUNCTION(t122StaticLayersFollowEdits)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		SheetView* view = showSheet(window, QStringLiteral("Lamps"));
		TEST_ASSERT(view != nullptr);
		if (!view)
			return;
		const CommandContext& context = window.session().context();
		const SheetLayout layout = sheetLayout(context.project, context.project.root, view->sheet());
		const Theme& light = Theme::get(Theme::Kind::Light);
		view->setTheme(Theme::Kind::Light);
		view->fitRect(layout.paper);
		QApplication::processEvents();
		// The upper half of the title block (company, title, drawing number): the simulation's legend overlay sits in the
		// view's bottom-right corner, over the title block's last row.
		const QRectF staticArea(layout.titleBlock.topLeft(), QSizeF(layout.titleBlock.width(), layout.titleBlock.height() / 2));
		const QImage titleBlock = pixelsIn(*view, staticArea);
		const Id p1 = instanceOf(*rootBlock(window), QStringLiteral("P1"));
		const QRectF lampBox = instanceBounds(context.project, *rootBlock(window)->instance(p1));
		const int idleLamp = inkIn(*view, lampBox, light.lamp, 60);	// 60: the lit fill is the lamp colour at 90 % over the paper (T-163)

		TEST_ASSERT(startSimulation(window));
		// T-174: the protective devices F1 and Q0 start open; a click each switches them on.
		for (const bool down : { true, false })
		{
			for (const char* target : { "F1.switchManual", "Q0.switchManual" })
				TEST_ASSERT(window.session().run(QStringLiteral("sim.input"), { { "target", target }, { "value", down } }).ok);
			TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.01));
		}
		TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.1));
		TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.1));	// a second frame: the lit fill fades in on simulation time (T-163)
		TEST_ASSERT(waitUntil([&]() { return inkIn(*view, lampBox, light.lamp, 60) > idleLamp + 5; }));	// P1 lit: dynamic layer
		TEST_ASSERT(pixelsIn(*view, staticArea) == titleBlock);	// static layers unchanged
		TEST_ASSERT(stopSimulation(window));

		// An edit: a text drawn in an empty corner of the paper shows at once.
		const QPointF spot(layout.frame.left() + 3, layout.frame.top() + 3);
		const QRectF around(spot - QPointF(0.5, 1), QSizeF(6, 2));
		showPoint(*view, spot + QPointF(5, 0));
		const QImage empty = pixelsIn(*view, around);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.text"))));
		InsertToolsTestHelpers::clickGrid(*view, spot);
		TEST_ASSERT(view->textEdit() != nullptr);
		if (!view->textEdit())
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(view->textEdit(), QStringLiteral("WWWWWW")) && UnitTest::Gui::keyClick(view->textEdit(), Qt::Key_Return));
		const Sheet* edited = rootBlock(window)->sheet(view->sheet());
		TEST_ASSERT(edited && !edited->graphics().empty());
		window.session().setSelection({});
		TEST_ASSERT(waitUntil([&]() { return pixelsIn(*view, around) != empty; }));

		// A theme switch redraws the paper.
		const QColor paper = pixelAt(*view, spot + QPointF(6.5, 3.5));
		view->setTheme(Theme::Kind::Dark);
		TEST_ASSERT(waitUntil([&]() { return pixelAt(*view, spot + QPointF(6.5, 3.5)) != paper; }));
	}

	// T-127: the browser filter narrows the tiles and restores them; a tile's drag data dropped on the sheet places
	// the part with one undo step.
	TEST_FUNCTION(t127BrowserFilterAndDrop)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(browserAndView(window));
		QLineEdit* filter = UnitTest::Gui::find<QLineEdit>(QStringLiteral("componentBrowser.filter"));
		TEST_ASSERT(filter != nullptr);
		if (!filter)
			return;
		const auto shown = [&](const QString& id) {
			QToolButton* tile = window.componentBrowser().tile(id);
			return tile && tile->isVisibleTo(&window.componentBrowser());
		};
		ComponentBrowserTestHelpers::setSearch(*filter, QStringLiteral("lamp"));
		TEST_ASSERT(waitUntil([&]() { return shown(kLamp) && !shown(kCoil); }));
		ComponentBrowserTestHelpers::setSearch(*filter, QString());
		TEST_ASSERT(waitUntil([&]() { return shown(kLamp) && shown(kCoil); }));

		std::unique_ptr<QMimeData> data(ComponentBrowser::dragData(kCoil));
		TEST_ASSERT(data != nullptr);
		if (!data)
			return;
		const int before = steps(window);
		TEST_ASSERT(ComponentBrowserTestHelpers::drop(window.sheetView(), QPointF(30.2, 19.8), *data));
		TEST_COMPARE(ComponentBrowserTestHelpers::definitionAt(window, QPoint(30, 20)), QUuid::fromString(kCoil));
		TEST_COMPARE(steps(window), before + 1);
	}

	// T-128: the Insert tab's groups (New Part, New Block, New Sheet with the format dropdown, labels, drawing, bus)
	// and the File tab's Settings group; placing a part lists it first under Recently used; the format dropdown sets
	// A4 portrait in one step.
	TEST_FUNCTION(t128RibbonAdditions)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(browserAndView(window));
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.insert")));
		for (const char* id : { "dialog.newPart", "block.new", "sheet.add", "tool.netLabel", "tool.rect", "bus.types" })
		{
			QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + QLatin1String(id));
			TEST_ASSERT_M(button && button->isVisible() && button->isEnabled(), std::string("Insert: ") + id);
		}
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.file")));
		for (const char* id : { "dialog.projectProperties", "dialog.projectSettings", "dialog.settings" })
		{
			QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + QLatin1String(id));
			TEST_ASSERT_M(button && button->isVisible(), std::string("File: ") + id);
		}

		TEST_ASSERT(armFromBrowser(window, kLamp));
		ComponentBrowserTestHelpers::clickGrid(window.sheetView(), QPointF(20, 20));
		UnitTest::Gui::keyClick(&window.sheetView(), Qt::Key_Escape);
		QAction* recent = window.findChild<QAction*>(QStringLiteral("insert.recent.1"));
		TEST_ASSERT(recent != nullptr);
		if (recent)
			TEST_ASSERT(waitUntil([&]() { return recent->isVisible() && recent->data().toString() == kLamp; }));

		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.insert")));
		QComboBox* format = UnitTest::Gui::find<QComboBox>(QStringLiteral("ribbon.sheet.format"));
		TEST_ASSERT(format && format->isVisible() && format->isEnabled());
		if (!format)
			return;
		const CommandContext& context = window.session().context();
		const int before = steps(window);
		TEST_ASSERT(UnitTest::Gui::selectComboIndex(format, format->findData(QStringLiteral("A4-portrait"))));
		TEST_ASSERT(waitUntil([&]() { return context.project.definition(context.block)->sheet(context.sheet)->format == QStringLiteral("A4-portrait"); }));
		TEST_COMPARE(steps(window), before + 1);
	}

	// T-129: the wire tool draws a chain pin to pin by clicks as one undo step; the select tool selects one segment,
	// U selects the connection, Delete removes the selected segment.
	TEST_FUNCTION(t129WireChainSelectDelete)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		const Id left = place(session, kLamp, 10, 10);
		const Id right = place(session, kLamp, 30, 10);
		TEST_ASSERT(left && right);
		const std::vector<QPoint> a = pinsTopFirst(window, left);
		const std::vector<QPoint> b = pinsTopFirst(window, right);
		TEST_ASSERT(a.size() == 2 && b.size() == 2 && a[1].y() == b[1].y());
		if (a.size() != 2 || b.size() != 2)
			return;
		SheetView& view = window.sheetView();
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -2));
		QApplication::processEvents();
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("tool.wire")));
		const int below = a[1].y() + 4;
		const int before = steps(window);
		TEST_ASSERT(drawWire(window, { a[1], QPoint(a[1].x(), below), QPoint(b[1].x(), below), b[1] }));
		TEST_COMPARE(steps(window), before + 1);
		const auto wires = [&]() { return rootBlock(window)->sheets().front().wires().size(); };
		TEST_COMPARE(wires(), std::size_t(3));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);
		const QPointF middle((a[1].x() + b[1].x()) / 2.0, below);
		WireEditorTestHelpers::clickGrid(view, middle);
		const Id segment = WireEditorTestHelpers::segment(*rootBlock(window), QPoint(a[1].x(), below), QPoint(b[1].x(), below));
		TEST_ASSERT(segment != 0);
		TEST_ASSERT(waitUntil([&]() { return session.context().selection == std::vector<Id>{ segment }; }));
		ParityTestHelpers::key(window, QKeySequence(Qt::Key_U));	// select the connection
		TEST_ASSERT(waitUntil([&]() { return session.context().selection.size() == 3; }));
		WireEditorTestHelpers::clickGrid(view, middle);
		TEST_ASSERT(waitUntil([&]() { return session.context().selection == std::vector<Id>{ segment }; }));
		ParityTestHelpers::key(window, QKeySequence(Qt::Key_Delete));
		TEST_ASSERT(waitUntil([&]() { return wires() == 2; }));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(wires(), std::size_t(3));
	}

	// T-130 (D-053): wires and closed contacts are ideal: with the lamp lit, the hover probe on a wire after the
	// pushbutton reads exactly the supply's + potential.
	TEST_FUNCTION(t130IdealWires)
	{
		TEST_START;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		LampCircuit c;
		TEST_ASSERT(lampCircuit(window, c));
		SheetView& view = window.sheetView();
		view.fit();
		QApplication::processEvents();
		TEST_ASSERT(startSimulation(window));
		TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.05));
		const std::optional<QPointF> at = view.viewportPosition(c.button);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		LatchSliceTestHelpers::press(view, *at);
		TEST_ASSERT(LatchSliceTestHelpers::advance(window.session(), 0.1));
		const QString lampTag = tagOf(*rootBlock(window), c.lamp);
		TEST_ASSERT(flag(window, lampTag + QStringLiteral(".on")));
		const ProbeResult source = probeAt(window, QPointF(c.supplyPlus));
		const ProbeResult wire = probeAt(window, QPointF(c.midWire));
		TEST_ASSERT(source.potential.has_value() && wire.kind == ProbeResult::Kind::Wire && wire.potential.has_value());
		if (source.potential && wire.potential)
		{
			TEST_ASSERT(source.potential->dc > 1);
			TEST_ASSERT_M(qAbs(wire.potential->dc - source.potential->dc) < 1e-9,
						  QStringLiteral("wire %1 V, supply %2 V").arg(wire.potential->dc, 0, 'g', 15).arg(source.potential->dc, 0, 'g', 15).toStdString());
		}
		// The hover text shows the potential.
		const QString hover = view.tool().toolTip(view, view.toViewport(QPointF(c.midWire)));
		TEST_ASSERT_M(hover.contains(QStringLiteral("V")), hover.toStdString());
		LatchSliceTestHelpers::release(view, *at);
		TEST_ASSERT(stopSimulation(window));
	}
};

TEST_INSTANTIATE(TST_m4Acceptance);

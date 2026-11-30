// @file TST_wireAndPlaceTools.h
// @brief The wire and place tools (T-042): the latch drawn from scratch with the tools compiles to the example's nets;
// the ghost turns with R (the view claims R from the window shortcut); Esc and right click return to select; a part
// dropped on a wire splits it; the Insert tab and the part shortcuts; a wire completes on a pin or wire and goes on
// from a click in free space (T-093), one undo step per chain (T-129). Synthetic input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QApplication>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QToolButton>
#include <functional>
#include <algorithm>
#include <map>
#include <numeric>
#include <set>

namespace WireAndPlaceTestHelpers
{
	using namespace CircuitSimulator;

	const QString kLibrary = QStringLiteral(":/library/electrical-basics.csim");
	const QString kSupply = QStringLiteral("4b09b051-b238-513a-9539-39ffd9d43662");
	const QString kPushbuttonNc = QStringLiteral("2a000b75-15d1-56ee-8396-ded8e8cd261c");
	const QString kPushbuttonNo = QStringLiteral("bcdeff93-a58a-5773-b4ca-d4e99aea198d");
	const QString kCoil = QStringLiteral("1410d0ad-08bc-54da-8118-09f866f5b249");
	const QString kContactNo = QStringLiteral("0851a98f-c79d-5ff2-881b-035d11a1f750");
	const QString kMotor = QStringLiteral("bec06456-8384-5d27-a455-ed51c254350a");
	const QString kTimerOn = QStringLiteral("f415e688-4179-578d-88d0-9e22a1376eae");
	const QString kLamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");

	inline void mouse(QWidget& view, QEvent::Type type, const QPointF& position, Qt::MouseButton button, Qt::MouseButtons buttons)
	{
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, Qt::NoModifier);
		QApplication::sendEvent(&view, &event);
	}

	// Moves to the grid point, then clicks there with `button` (offset in grid units, to test snapping).
	inline void clickGrid(SheetView& view, const QPointF& grid, Qt::MouseButton button = Qt::LeftButton)
	{
		const QPointF at = view.toViewport(grid);
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, at, button, button);
		mouse(view, QEvent::MouseButtonRelease, at, button, Qt::NoButton);
		QApplication::processEvents();
	}

	// True when the view takes the key from the window's shortcuts (QEvent::ShortcutOverride accepted).
	inline bool viewClaims(SheetView& view, Qt::Key key)
	{
		QKeyEvent event(QEvent::ShortcutOverride, key, Qt::NoModifier);
		event.ignore();
		QApplication::sendEvent(&view, &event);
		return event.isAccepted();
	}

	inline QAction* partAction(MainWindow& window, const QString& definition)
	{
		return window.findChild<QAction*>(QStringLiteral("tool.place.") + definition);
	}

	template<typename Tool>
	Tool* toolOf(MainWindow& window)
	{
		return dynamic_cast<Tool*>(&window.sheetView().tool());
	}

	inline const Definition* root(const CommandContext& context)
	{
		return context.project.definition(context.project.root);
	}

	// The instance of the root block at a grid point (0 = none).
	// Whether the straight run a-b is drawn on the block's first sheet: wires are segments (T-129), and collinear
	// pieces are merged, so the run lies inside one segment.
	inline bool drawnRun(const Definition& block, const QPoint& a, const QPoint& b)
	{
		const auto inside = [](const QPoint& p, const QPoint& s, const QPoint& e) {
			const QPoint d = e - s;
			const QPoint v = p - s;
			return d.x() * v.y() - d.y() * v.x() == 0 && v.x() * d.x() + v.y() * d.y() >= 0 && v.x() * d.x() + v.y() * d.y() <= d.x() * d.x() + d.y() * d.y();
		};
		for (const Wire& w : block.sheets().front().wires())
			if (w.points.size() == 2 && inside(a, w.points[0], w.points[1]) && inside(b, w.points[0], w.points[1]))
				return true;
		return false;
	}

	inline Id instanceAt(MainWindow& window, const QPoint& position)
	{
		const Definition* block = root(window.session().context());
		if (block)
			for (const Sheet& sheet : block->sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.position == position)
						return instance.id();
		return 0;
	}

	// A pin named by what it is, not by ids: definition @ position . pin id (the pin ids come with the definition).
	inline QString pinKey(const Definition& block, const PinRef& pin)
	{
		const Instance* instance = block.instance(pin.instance);
		if (!instance)
			return QStringLiteral("?");
		return QStringLiteral("%1@%2,%3.%4")
			.arg(instance->definition.toString(QUuid::WithoutBraces))
			.arg(instance->position.x())
			.arg(instance->position.y())
			.arg(pin.pin);
	}

	using Partition = std::set<std::set<QString>>;

	// The model's nets of the root block by pin key; nets without pins are left out.
	inline Partition modelNets(const Project& project)
	{
		Partition nets;
		const Definition* block = project.definition(project.root);
		for (const Net& net : block->nets(project))
		{
			std::set<QString> pins;
			for (const PinRef& pin : net.pins)
				pins.insert(pinKey(*block, pin));
			if (!pins.empty())
				nets.insert(pins);
		}
		return nets;
	}

	// The compiled nets: nodes joined by wire segments, by the pin keys of the components on them; and the device
	// tag of each component (by its first pin key's instance part). Empty partition when the compile failed.
	inline Partition compiledNets(const Project& project, std::map<QString, QString>* tags = nullptr)
	{
		const CompileResult result = compile(project, project.root);
		if (!result.model)
			return {};
		const RuntimeModel& model = *result.model;
		const Definition* block = project.definition(project.root);
		std::vector<int> parent(model.nodes.size());
		std::iota(parent.begin(), parent.end(), 0);
		const std::function<int(int)> find = [&](int node) { return parent[node] == node ? node : parent[node] = find(parent[node]); };
		for (const RuntimeModel::WireSegment& segment : model.segments)
			parent[find(segment.a)] = find(segment.b);
		std::map<int, std::set<QString>> byNet;
		for (const RuntimeModel::Component& component : model.components)
		{
			for (std::size_t k = 0; k < component.pins.size(); ++k)
				byNet[find(component.nodes[k])].insert(pinKey(*block, PinRef{ component.path.back(), component.pins[k] }));
			if (tags)
			{
				const QString key = pinKey(*block, PinRef{ component.path.back(), 0 }).section(QLatin1Char('.'), 0, 0);
				(*tags)[key] = component.device >= 0 ? model.devices[std::size_t(component.device)].tag : QString();
			}
		}
		Partition nets;
		for (const auto& entry : byNet)
			nets.insert(entry.second);
		return nets;
	}

	// An empty project (one block with one sheet) saved to `dir`; the path.
	inline QString emptyProject(const QTemporaryDir& dir)
	{
		Project project;
		Definition block(Definition::Kind::Block);
		block.name[QStringLiteral("en")] = QStringLiteral("Drawn latch");
		block.addSheet(QStringLiteral("Sheet 1"));
		project.root = block.id();
		project.addDefinition(block);
		const QString path = dir.filePath(QStringLiteral("empty.csim"));
		Diagnostic problem;
		return saveProject(path, project, problem) ? path : QString();
	}

	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.openProject(QStringLiteral(":/examples/latch.csim"));
	}
}

class TST_wireAndPlaceTools : public UnitTest::Test
{
	TEST_CLASS(TST_wireAndPlaceTools)
public:
	TST_wireAndPlaceTools()
		: Test("TST_wireAndPlaceTools")
	{
		ADD_TEST(TST_wireAndPlaceTools::drawLatchFromScratch);
		ADD_TEST(TST_wireAndPlaceTools::ghostTurnsWithR);
		ADD_TEST(TST_wireAndPlaceTools::dropOnWireSplitsIt);
		ADD_TEST(TST_wireAndPlaceTools::escAndRightClickReturnToSelect);
		ADD_TEST(TST_wireAndPlaceTools::insertTabAndPartShortcuts);
		ADD_TEST(TST_wireAndPlaceTools::wireToolHintInStatusBar);
		ADD_TEST(TST_wireAndPlaceTools::wireCompletesOnConnection);
	}

private:
	TEST_FUNCTION(drawLatchFromScratch)
	{
		TEST_START;
		using namespace WireAndPlaceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = emptyProject(dir);
		TEST_ASSERT(!path.isEmpty());
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		window.session().setThreaded(false);
		TEST_ASSERT(window.openProject(path));
		SheetView& view = window.sheetView();
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -2));	// the latch (0..32, 2..22) lies inside the view
		const CommandContext& context = window.session().context();

		// Parts, by their part shortcuts (the action behind the key), at the example's places.
		const struct
		{
			QString definition;
			const char* key;
			QPoint at;
		} parts[] = {
			{ kSupply, "1", { 2, 10 } },	   { kPushbuttonNc, "3", { 8, 7 } }, { kPushbuttonNo, "2", { 8, 12 } }, { kCoil, "6", { 8, 17 } },
			{ kContactNo, "7", { 12, 12 } }, { kContactNo, "7", { 18, 8 } },	{ kMotor, "A", { 18, 15 } },	   { kContactNo, "7", { 24, 8 } },
			{ kTimerOn, "9", { 24, 15 } },   { kContactNo, "7", { 30, 8 } },	{ kLamp, "L", { 30, 15 } },
		};
		int steps = 0;
		for (const auto& part : parts)
		{
			QAction* action = partAction(window, part.definition);
			TEST_ASSERT_M(action != nullptr, "part action " + part.definition.toStdString());
			if (!action)
				return;
			TEST_COMPARE(action->shortcut(), QKeySequence(QString::fromLatin1(part.key)));
			TEST_ASSERT(UnitTest::Gui::triggerAction(action));
			PlaceTool* place = toolOf<PlaceTool>(window);
			TEST_ASSERT(place != nullptr && place->definition() == QUuid::fromString(part.definition));
			clickGrid(view, QPointF(part.at) + QPointF(0.3, -0.2));	// snapped to the grid point
			TEST_ASSERT_M(instanceAt(window, part.at) != 0, "placed at " + std::to_string(part.at.x()) + "," + std::to_string(part.at.y()));
			TEST_COMPARE(window.session().undoStack().count(), ++steps);	// one step per part
			TEST_ASSERT(context.selection == std::vector<Id>{ instanceAt(window, part.at) });
		}
		// Esc leaves the place tool.
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);

		// Wires with the wire tool: a click in free space is a corner the chain goes on from, the click on a pin at its
		// end completes it (T-093) and commits the whole chain as one edit.addWire (one undo step, T-129). Two L-shaped
		// clicks put S2's pins on the corners.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		WireTool* wire = toolOf<WireTool>(window);
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		const std::vector<std::vector<QPoint>> chains = {
			{ { 2, 8 }, { 2, 4 }, { 30, 4 }, { 30, 6 } },
			{ { 8, 4 }, { 8, 5 } },
			{ { 18, 4 }, { 18, 6 } },
			{ { 24, 4 }, { 24, 6 } },
			{ { 12, 10 }, { 8, 9 } },	// L via S2's upper pin (8, 10)
			{ { 12, 14 }, { 8, 15 } },	// L via S2's lower pin (8, 14)
			{ { 2, 12 }, { 2, 20 }, { 30, 20 }, { 30, 17 } },
			{ { 8, 19 }, { 8, 20 } },
			{ { 18, 17 }, { 18, 20 } },
			{ { 24, 17 }, { 24, 20 } },
			{ { 18, 10 }, { 18, 13 } },
			{ { 24, 10 }, { 24, 13 } },
			{ { 30, 10 }, { 30, 13 } },
		};
		for (const std::vector<QPoint>& chain : chains)
		{
			for (std::size_t i = 0; i < chain.size(); ++i)
			{
				clickGrid(view, QPointF(chain[i]) + QPointF(0.2, 0.2));	// a pin or the grid point nearby
				if (i + 1 < chain.size())
				{
					TEST_ASSERT(wire->start() == chain[i]);
				}
				else
				{
					TEST_ASSERT(!wire->start().has_value());	// the last point lies on a pin or wire: complete
				}
				if (i + 1 == chain.size())
					++steps;	// the chain is committed when it completes
				TEST_COMPARE(window.session().undoStack().count(), steps);
			}
			TEST_ASSERT(toolOf<WireTool>(window) == wire);	// finishing keeps the tool
		}
		// The L: two segments, the corner where S2's pin is.
		const Definition* block = root(context);
		TEST_ASSERT(drawnRun(*block, { 12, 10 }, { 8, 10 }) && drawnRun(*block, { 8, 10 }, { 8, 9 }));
		// Undo takes back one chain.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(window.session().undoStack().index(), steps - 1);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.redo")).ok);
		// A right click with no wire in progress returns to select.
		clickGrid(view, QPointF(5, 16), Qt::RightButton);
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);

		// Tags and binding through the edit commands: the coil got Q1 (IEC 81346-2, T-102), the timer K1, the lamp P1;
		// renamed to the example's K1, T1 and H1.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.setTag"), { { "device", "K1" }, { "tag", "T1" } }).ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.setTag"), { { "device", "Q1" }, { "tag", "K1" } }).ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.setTag"), { { "device", "P1" }, { "tag", "H1" } }).ok);
		for (const QPoint& contact : { QPoint(12, 12), QPoint(18, 8), QPoint(24, 8) })
			TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(instanceAt(window, contact)) }, { "device", "K1" } }).ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(instanceAt(window, { 30, 8 })) }, { "device", "T1" } }).ok);

		// The same nets as the example, by pin; compiled the same, with the same device tags.
		Project example;
		Diagnostic problem;
		TEST_ASSERT(loadProject(QStringLiteral(":/examples/latch.csim"), example, problem));
		TEST_ASSERT(modelNets(context.project) == modelNets(example));
		std::map<QString, QString> drawnTags;
		std::map<QString, QString> exampleTags;
		const Partition drawn = compiledNets(context.project, &drawnTags);
		TEST_ASSERT(!drawn.empty());
		TEST_ASSERT(drawn == compiledNets(example, &exampleTags));
		TEST_ASSERT(drawnTags == exampleTags);
		TEST_COMPARE(drawnTags.size(), std::size_t(11));
	}

	TEST_FUNCTION(ghostTurnsWithR)
	{
		TEST_START;
		using namespace WireAndPlaceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = instanceAt(window, { 8, 17 });
		window.session().setSelection({ k1 });
		TEST_ASSERT(window.actionHub().action(QStringLiteral("edit.rotate"))->isEnabled());
		TEST_ASSERT(!viewClaims(view, Qt::Key_R));	// the select tool leaves R to edit.rotate

		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.place"), { { "definition", "Contactor / relay coil" } }).ok);	// by English name
		PlaceTool* place = toolOf<PlaceTool>(window);
		TEST_ASSERT(place != nullptr);
		if (!place)
			return;
		TEST_COMPARE(place->definition(), QUuid::fromString(kCoil));
		TEST_ASSERT(window.focusWidget() == &view);	// keys go to the view, not the ribbon
		const QPointF at = view.toViewport(QPointF(14, 17));
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		TEST_ASSERT(place->ghostVisible());
		TEST_COMPARE(place->ghostPosition(), QPoint(14, 17));
		const QImage upright = view.grab().toImage();

		// R turns the ghost, not the selected K1: the view claims R from the window shortcut.
		TEST_ASSERT(viewClaims(view, Qt::Key_R));
		TEST_ASSERT(viewClaims(view, Qt::Key_Escape));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));
		TEST_COMPARE(place->rotation(), 90);
		TEST_COMPARE(root(window.session().context())->instance(k1)->rotation, 0);
		TEST_COMPARE(window.session().undoStack().count(), 0);
		TEST_ASSERT(view.grab().toImage() != upright);	// the ghost is drawn turned
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));
		TEST_COMPARE(place->rotation(), 0);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));

		// The click places the part turned, with the next free tag; it becomes the selection.
		clickGrid(view, QPointF(14, 17));
		const Id placed = instanceAt(window, { 14, 17 });
		TEST_ASSERT(placed != 0);
		const Definition* block = root(window.session().context());
		TEST_COMPARE(block->instance(placed)->rotation, 90);
		TEST_COMPARE(block->device(block->instance(placed)->device())->tag, QString("Q1"));	// a new coil gets Q (T-102); the latch's K1 keeps its tag
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ placed });
		TEST_COMPARE(window.session().undoStack().text(0), QString("edit.place"));

		// Leaving the tool resets the turn; an unknown definition is refused and keeps the tool.
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);
		TEST_COMPARE(place->rotation(), 0);
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("tool.place"), { { "definition", "no such part" } }).ok);
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);
		// The action alone re-arms the last part.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.place"))));
		TEST_ASSERT(toolOf<PlaceTool>(window) != nullptr);
	}

	TEST_FUNCTION(dropOnWireSplitsIt)
	{
		TEST_START;
		using namespace WireAndPlaceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();

		// A contact turned a quarter lies on the upper rail (2, 4)-(30, 4) with its pins at (13, 4) and (17, 4).
		TEST_ASSERT(UnitTest::Gui::triggerAction(partAction(window, kContactNo)));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));
		clickGrid(view, QPointF(15, 4));
		const Id placed = instanceAt(window, { 15, 4 });
		TEST_ASSERT(placed != 0);
		TEST_COMPARE(window.session().undoStack().count(), 1);

		// No wire runs through the contact any more; both pins are on the rail.
		const Definition* block = root(window.session().context());
		for (const Wire& wire : block->sheets().front().wires())
			for (std::size_t i = 1; i < wire.points.size(); ++i)
			{
				const QPoint a = wire.points[i - 1];
				const QPoint b = wire.points[i];
				const bool through = a.y() == 4 && b.y() == 4 && std::min(a.x(), b.x()) < 15 && std::max(a.x(), b.x()) > 15;
				TEST_ASSERT_M(!through, "wire " + std::to_string(wire.id()) + " still runs through the contact");
			}
		std::set<std::size_t> pinNets;
		const std::vector<Net> nets = block->nets(window.session().context().project);
		for (std::size_t n = 0; n < nets.size(); ++n)
			for (const PinRef& pin : nets[n].pins)
				if (pin.instance == placed)
				{
					pinNets.insert(n);
					TEST_ASSERT_M(nets[n].pins.size() > 1, "contact pin connected");
				}
		TEST_COMPARE(pinNets.size(), std::size_t(2));

		// One undo step brings the rail back.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(instanceAt(window, { 15, 4 }), Id(0));
	}

	TEST_FUNCTION(escAndRightClickReturnToSelect)
	{
		TEST_START;
		using namespace WireAndPlaceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("tool.wire"))->isEnabled());	// nothing open
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		ActionHub& hub = window.actionHub();
		QAction* wireAction = hub.action(QStringLiteral("tool.wire"));
		TEST_ASSERT(wireAction->isEnabled());
		TEST_COMPARE(wireAction->shortcut(), QKeySequence(Qt::Key_W));

		// Wire tool: Esc while drawing discards the chain (T-129), the next Esc returns to select.
		TEST_ASSERT(UnitTest::Gui::triggerAction(wireAction));
		TEST_ASSERT(toolOf<WireTool>(window) != nullptr);
		TEST_ASSERT(viewClaims(view, Qt::Key_Escape));
		clickGrid(view, QPointF(40, 5));
		TEST_ASSERT(toolOf<WireTool>(window)->start().has_value());
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(toolOf<WireTool>(window) != nullptr && !toolOf<WireTool>(window)->start().has_value());
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// A right click returns too, and the release opens no context menu.
		TEST_ASSERT(UnitTest::Gui::triggerAction(wireAction));
		clickGrid(view, QPointF(40, 5), Qt::RightButton);
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);
		TEST_ASSERT(QApplication::activePopupWidget() == nullptr);

		// Place tool: Esc and right click return to select.
		TEST_ASSERT(UnitTest::Gui::triggerAction(partAction(window, kLamp)));
		TEST_ASSERT(toolOf<PlaceTool>(window) != nullptr);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);
		TEST_ASSERT(UnitTest::Gui::triggerAction(partAction(window, kLamp)));
		clickGrid(view, QPointF(40, 5), Qt::RightButton);
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);
		TEST_ASSERT(QApplication::activePopupWidget() == nullptr);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// Simulation takes the tools away: the operate tool, the part actions disabled; back to select on stop.
		TEST_ASSERT(UnitTest::Gui::triggerAction(wireAction));
		TEST_ASSERT(hub.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(toolOf<OperateTool>(window) != nullptr);
		TEST_ASSERT(!wireAction->isEnabled());
		TEST_ASSERT(!partAction(window, kLamp)->isEnabled());
		TEST_ASSERT(hub.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);
		TEST_ASSERT(partAction(window, kLamp)->isEnabled());
	}

	TEST_FUNCTION(insertTabAndPartShortcuts)
	{
		TEST_START;
		using namespace WireAndPlaceTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		Project library;
		Diagnostic problem;
		TEST_ASSERT(loadProject(kLibrary, library, problem));

		// One action per part of the standard library with a thumbnail icon, and one component browser tile (T-127);
		// only the ports keep a ribbon button (the Insert tab's Block group), named after the action.
		std::size_t partCount = 0;
		for (const auto& [id, definition] : library.definitions())
		{
			if (definition.kind() != Definition::Kind::Part)
				continue;
			const QString idText = id.toString(QUuid::WithoutBraces);
			if (!definition.variantOf.isNull())	// a contact variant (T-162): reached through the Contacts property only
			{
				TEST_ASSERT_M(partAction(window, idText) == nullptr && window.componentBrowser().tile(idText) == nullptr, "variant " + idText.toStdString());
				continue;
			}
			++partCount;
			QAction* action = partAction(window, idText);
			TEST_ASSERT_M(action != nullptr, "action " + idText.toStdString());
			if (action)
				TEST_ASSERT(!action->icon().isNull());
			TEST_ASSERT_M(window.componentBrowser().tile(idText) != nullptr, "tile " + idText.toStdString());
			const QString name = QStringLiteral("ribbon.tool.place.") + idText;
			QToolButton* button = UnitTest::Gui::find<QToolButton>(name);
			TEST_COMPARE(button != nullptr, definition.behaviour == Keys::kPort);
			if (!button)
				continue;
			TEST_ASSERT(button->defaultAction() == action);
			QWidget* tab = button->parentWidget();
			while (tab && !tab->objectName().startsWith(QLatin1String("ribbon.tab.")))
				tab = tab->parentWidget();
			TEST_ASSERT(tab && tab->objectName() == QLatin1String("ribbon.tab.insert"));
		}
		TEST_COMPARE(partCount, std::size_t(51));	// with the protective devices of T-165 and T-171, the passive parts of T-175, the instruments of T-178, the power supply of T-179, the motor 1~ of T-189 and the signal source of T-219
		TEST_ASSERT(!partAction(window, kLamp)->isEnabled());	// nothing open

		// The part shortcuts of D-039 Q5 (with the web app's D), unique and not taken by any command.
		const std::map<QUuid, QKeySequence>& shortcuts = PlaceTool::defaultPartShortcuts();
		TEST_COMPARE(shortcuts.size(), std::size_t(18));
		std::set<QString> keys;
		for (const auto& [id, key] : shortcuts)
		{
			TEST_ASSERT_M(library.definition(id) != nullptr, "library has " + id.toString().toStdString());
			keys.insert(key.toString());
			TEST_COMPARE(partAction(window, id.toString(QUuid::WithoutBraces))->shortcut(), key);
		}
		TEST_COMPARE(keys, (std::set<QString>{ "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "G", "E", "T", "Q", "K", "L", "A", "D" }));
		for (QAction* action : window.actionHub().actions())
			TEST_ASSERT_M(action->shortcut().isEmpty() || !keys.count(action->shortcut().toString()), "shortcut clash: " + action->objectName().toStdString());

		// The action arms the place tool with its part.
		TEST_ASSERT(openLatch(window));
		QAction* lamp = partAction(window, kLamp);
		TEST_ASSERT(lamp->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(lamp));
		TEST_ASSERT(toolOf<PlaceTool>(window) != nullptr && toolOf<PlaceTool>(window)->definition() == QUuid::fromString(kLamp));
		TEST_ASSERT(!toolOf<PlaceTool>(window)->statusHint().isEmpty());
	}

	// The status-bar hint field follows the active tool (SheetTool::statusHint, SheetView::toolStateChanged): the
	// wire tool's hint when it starts, another one while a wire is drawn, the select tool's again after Esc.
	// T-093: a click whose point lands on a pin or on a wire completes the wire (committed, the tool stops drawing it
	// but stays active); a click in free space adds a corner and the wire goes on following the mouse. T-129: the chain
	// is committed once, when it completes (one undo step per chain).
	TEST_FUNCTION(wireCompletesOnConnection)
	{
		TEST_START;
		using namespace WireAndPlaceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		ProjectSession& session = window.session();
		// A lamp off to the right, with free pins at (40, 8) and (40, 12).
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", kLamp }, { "x", 40 }, { "y", 10 } }).ok);
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -4));	// the latch and the lamp (0..48, -2..24) lie inside the view
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		WireTool* wire = toolOf<WireTool>(window);
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		int steps = session.undoStack().count();

		// Pin: from free space to the lamp's upper pin.
		TEST_ASSERT(!WireTool::connectsAt(view, { 44, 6 }));
		TEST_ASSERT(WireTool::connectsAt(view, { 40, 8 }));
		clickGrid(view, QPointF(44, 6));
		TEST_ASSERT(wire->start() == QPoint(44, 6));
		clickGrid(view, QPointF(40.2, 8.2));	// snaps to the pin
		TEST_ASSERT(!wire->start().has_value());
		TEST_COMPARE(session.undoStack().count(), ++steps);
		TEST_ASSERT(toolOf<WireTool>(window) == wire);

		// Wire: from free space onto the rail (2, 4)-(30, 4), inside a segment.
		TEST_ASSERT(WireTool::connectsAt(view, { 20, 4 }));
		clickGrid(view, QPointF(20, 0));
		TEST_ASSERT(wire->start() == QPoint(20, 0));
		clickGrid(view, QPointF(20, 4));
		TEST_ASSERT(!wire->start().has_value());
		TEST_COMPARE(session.undoStack().count(), ++steps);
		TEST_ASSERT(toolOf<WireTool>(window) == wire);

		// Free space: each click is a corner and the drawing goes on; the click on the last point finishes and commits.
		clickGrid(view, QPointF(46, 16));
		clickGrid(view, QPointF(46, 20));
		TEST_ASSERT(wire->start() == QPoint(46, 20));
		TEST_COMPARE(session.undoStack().count(), steps);
		clickGrid(view, QPointF(42, 22));
		TEST_ASSERT(wire->start() == QPoint(42, 22));
		TEST_COMPARE(session.undoStack().count(), steps);
		clickGrid(view, QPointF(42, 22));
		TEST_ASSERT(!wire->start().has_value());
		TEST_COMPARE(session.undoStack().count(), ++steps);

		// The end of an earlier wire counts too: from free space to (46, 16), where the last chain began.
		clickGrid(view, QPointF(46, 12));
		clickGrid(view, QPointF(46, 16));
		TEST_ASSERT(!wire->start().has_value());
		TEST_COMPARE(session.undoStack().count(), ++steps);

		// The wires as committed: one piece per click after the first, stored as straight segments (T-129); the runs
		// (46, 12)-(46, 16) and (46, 16)-(46, 20) are merged into one.
		const Definition* block = root(session.context());
		for (const std::vector<QPoint>& piece : std::vector<std::vector<QPoint>>{
				 { { 44, 6 }, { 40, 6 }, { 40, 8 } }, { { 20, 0 }, { 20, 4 } }, { { 46, 16 }, { 46, 20 } }, { { 46, 20 }, { 42, 20 }, { 42, 22 } },
				 { { 46, 12 }, { 46, 16 } } })
			for (std::size_t i = 0; i + 1 < piece.size(); ++i)
				TEST_ASSERT_M(drawnRun(*block, piece[i], piece[i + 1]), "wire from " + std::to_string(piece[i].x()) + "," + std::to_string(piece[i].y()));
	}

	TEST_FUNCTION(wireToolHintInStatusBar)
	{
		TEST_START;
		using namespace WireAndPlaceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		QLabel* hint = UnitTest::Gui::find<QLabel>("statusBar.hint");
		TEST_ASSERT(hint != nullptr);
		if (!hint)
			return;
		const QString selectHint = hint->text();
		TEST_ASSERT(!selectHint.isEmpty());
		TEST_COMPARE(selectHint, view.tool().statusHint());

		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		WireTool* wire = toolOf<WireTool>(window);
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		const QString wireHint = hint->text();
		TEST_ASSERT(wireHint != selectHint);
		TEST_COMPARE(wireHint, wire->statusHint());

		clickGrid(view, QPointF(40, 30));	// starts a wire in empty space
		TEST_ASSERT(wire->start().has_value());
		TEST_ASSERT(hint->text() != wireHint);
		TEST_COMPARE(hint->text(), wire->statusHint());

		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));	// discards the chain
		TEST_COMPARE(hint->text(), wireHint);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));	// back to select
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);
		TEST_COMPARE(hint->text(), selectHint);
	}
};

TEST_INSTANTIATE(TST_wireAndPlaceTools);

// @file TST_m3Helpers.h
// @brief Helpers of the GUI M3 acceptance suite (T-090, TST_m3*.h): the nested example opened through the ribbon
// with its ids, ribbon buttons, wires drawn with the wire tool through grid points, and the gate of the known-gap
// tests. Builds on the helpers of the parity suite (ParityHelpers.h) and of the M3 unit-level GUI tests.
//
// Known-gap tests (as in T-058): a test of M3 behaviour the plan or the design asks for but the app does not do yet.
// They fail today and are registered only when the environment variable CS_M3_GAPS is set; each names its reference.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/ParityHelpers.h"
#include "tests/TST_blockLockUi.h"
#include "tests/TST_blockRibbon.h"
#include "tests/TST_busUi.h"
#include "tests/TST_commandFrontEnd.h"
#include "tests/TST_findBar.h"
#include "tests/TST_libraryUi.h"
#include "tests/TST_libraryUpdateUi.h"
#include "tests/TST_messagesPanel.h"
#include "tests/TST_navigation.h"
#include "tests/TST_projectNavigator.h"
#include "tests/TST_selectTool.h"
#include <QApplication>
#include <QDockWidget>
#include <QToolButton>
#include <initializer_list>

namespace M3TestHelpers
{
	using namespace CircuitSimulator;

	inline bool gapsEnabled()
	{
		return qEnvironmentVariableIsSet("CS_M3_GAPS");
	}

	inline QString idText(const QUuid& id)
	{
		return id.toString(QUuid::WithoutBraces);
	}

	// The ids of the nested example (:/examples/nested.csim): the root with G1, S1, S2 and A1 (delay 2 s), A2
	// (delay 5 s) of "Delayed light" (light), which holds the port "start", A3 of "Timer stage" (stage) and the lamp
	// H1; the stage holds the port "start", the timer T1, its contact and the ports "out" and "M".
	struct Nested
	{
		QUuid root;
		QUuid light;
		QUuid stage;
		Id rootSheet = 0;
		Id lightSheet = 0;
		Id stageSheet = 0;
		Id s1 = 0;
		Id s2 = 0;
		Id a1 = 0;
		Id a2 = 0;
		Id a3 = 0;	// in light
		Id h1 = 0;	// in light
		Id t1 = 0;	// in stage (the coil)
	};

	// Clicks the ribbon button of command `id` on the tab `tab` ("ribbon.tab.<name>"), making the tab current first.
	inline bool clickRibbon(const QString& tab, const QString& id)
	{
		if (!ParityTestHelpers::selectRibbonTab(tab))
			return false;
		QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + id);
		return button && button->isVisible() && button->isEnabled() && UnitTest::Gui::click(button);
	}

	// Shows the panel `name` (dock "dock.<name>") in front through View > <panel>: the button toggles, so a hidden panel
	// takes one click and one behind a tabbed neighbour two (hide, then show in front).
	inline bool showPanel(MainWindow& window, const QString& name)
	{
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.") + name);
		if (!dock)
			return false;
		for (int click = 0; click < 2 && !(dock->isVisible() && !dock->visibleRegion().isEmpty()); ++click)
		{
			if (!clickRibbon(QStringLiteral("ribbon.tab.view"), QStringLiteral("view.panel.") + name))
				return false;
			QApplication::processEvents();
		}
		return dock->isVisible();
	}

	// Reads the ids of the open nested example; false when one is missing.
	inline bool readNested(MainWindow& window, Nested& ids)
	{
		using NestedSliceUiTestHelpers::taggedId;
		const Project& project = window.session().context().project;
		const Definition* root = project.definition(project.root);
		if (!root || root->sheets().empty())
			return false;
		ids.root = project.root;
		ids.rootSheet = root->sheets().front().id();
		ids.s1 = taggedId(*root, QStringLiteral("S1"));
		ids.s2 = taggedId(*root, QStringLiteral("S2"));
		ids.a1 = taggedId(*root, QStringLiteral("A1"));
		ids.a2 = taggedId(*root, QStringLiteral("A2"));
		const Instance* a1 = root->instance(ids.a1);
		const Definition* light = a1 ? project.definition(a1->definition) : nullptr;
		if (!light || light->sheets().empty())
			return false;
		ids.light = light->id();
		ids.lightSheet = light->sheets().front().id();
		ids.a3 = taggedId(*light, QStringLiteral("A3"));
		ids.h1 = taggedId(*light, QStringLiteral("H1"));
		const Instance* a3 = light->instance(ids.a3);
		const Definition* stage = a3 ? project.definition(a3->definition) : nullptr;
		if (!stage || stage->sheets().empty())
			return false;
		ids.stage = stage->id();
		ids.stageSheet = stage->sheets().front().id();
		ids.t1 = taggedId(*stage, QStringLiteral("T1"));
		return ids.s1 && ids.s2 && ids.a2 && ids.h1 && ids.t1;
	}

	// Shows the window and opens the nested example the way a user does: File > Examples > Nested blocks. Unthreaded
	// (sim.advance drives the time).
	inline bool openNested(MainWindow& window, Nested& ids)
	{
		window.session().setThreaded(false);
		if (!UnitTest::Gui::showAndWait(&window))
			return false;
		if (!clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.example.nested")))
			return false;
		QApplication::processEvents();
		return readNested(window, ids);
	}

	// Makes `view` current (its tab raised, focused) and fits the sheet into it through View > Fit.
	inline bool focusAndFit(MainWindow& window, SheetView& view)
	{
		window.activateView(view);
		QApplication::processEvents();
		if (&window.sheetView() != &view)
			return false;
		view.fit();
		QApplication::processEvents();
		return true;
	}

	// Draws one wire with the wire tool (armed by the caller) through the grid points `points`: a click on each. The
	// last point must lie on a pin or a wire, which completes the wire (T-093). True when the tool stopped drawing.
	inline bool drawWire(MainWindow& window, std::initializer_list<QPoint> points)
	{
		SheetView& view = window.sheetView();
		WireTool* tool = dynamic_cast<WireTool*>(&view.tool());
		if (!tool)
			return false;
		for (const QPoint& point : points)
			ParityTestHelpers::clickGrid(view, QPointF(point));
		return !tool->start().has_value();
	}

	// The grid point of pin `name` of `instance` in `block`; (-1000, -1000) when there is none.
	inline QPoint pinAt(const Project& project, const Definition& block, Id instance, const QString& name)
	{
		const Instance* placed = block.instance(instance);
		const Definition* definition = placed ? project.definition(placed->definition) : nullptr;
		if (definition)
			for (const PinDecl& pin : pinsOf(project, *definition))
				if (pin.name == name)
					return placed->pinPosition(pin);
		return QPoint(-1000, -1000);
	}

	inline const Definition* shownBlock(MainWindow& window)
	{
		const CommandContext& context = window.session().context();
		return context.project.definition(window.sheetView().block());
	}

	// The instances of the shown sheet whose definition is `definition`.
	inline std::vector<Id> instancesOf(MainWindow& window, const QUuid& definition)
	{
		std::vector<Id> found;
		const Definition* block = shownBlock(window);
		const Sheet* sheet = block ? block->sheet(window.sheetView().sheet()) : nullptr;
		if (sheet)
			for (const Instance& instance : sheet->instances())
				if (instance.definition == definition)
					found.push_back(instance.id());
		return found;
	}

	// The tag of the device of `instance` in `block`; empty when it has none.
	inline QString tagIn(const Definition& block, Id instance)
	{
		const Instance* placed = block.instance(instance);
		const Device* device = placed ? block.device(placed->device()) : nullptr;
		return device ? device->tag : QString();
	}

	// The hover text of `element` in `view` (the active tool's tooltip at its centre); empty when it is not drawn.
	inline QString hoverText(SheetView& view, Id element)
	{
		const std::optional<QPointF> at = view.viewportPosition(element);
		return at ? view.tool().toolTip(view, *at) : QString();
	}

	// Pixels within `tolerance` of `colour` inside `box` (grid units) as the view draws it now.
	inline int colourInBox(SheetView& view, const QRectF& box, const QColor& colour, int tolerance = 40)
	{
		const QImage image = ParityTestHelpers::shot(view);
		return ParityTestHelpers::count(view, image, box, colour, tolerance);
	}

	// A localized definition name as the views show it.
	inline QString nameOf(const Project& project, const QUuid& definition)
	{
		const Definition* found = project.definition(definition);
		return found ? localized(found->name, uiLanguage()) : QString();
	}
}

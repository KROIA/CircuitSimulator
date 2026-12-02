// @file TST_logicVisuals.h
// @brief Logic visuals (T-201, D-065 Q6) on the logic library parts (T-198): the logic theme tokens read on the
// background and apart from each other in the three themes; while running, a wire on a 1, 0, X and Z net is drawn in
// logicHigh, logicLow, warn and dashed dead, 0.7 times the electrical width, in Dark, Light and Print; an integer net
// shows a value badge at its driver; the probe names the type and value; the legend grows a Logic row; the SVG of a
// clock lane changes at the clock's toggles; edit.setInputs swaps a gate between its input variants and refuses to drop
// a wired input. No sleeps, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "render/Overlays.h"
#include "render/TraceRenderer.h"
#include "tests/TST_blockFromSelection.h"
#include "tests/TST_logicEngine.h"
#include "tests/TST_logicLibrary.h"
#include "tests/TST_newParts.h"
#include "tests/TST_pushbuttonContacts.h"
#include "tests/TST_simulation.h"
#include "tests/TST_timingDiagram.h"
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <cmath>

namespace LogicVisualsTestHelpers
{
	using namespace CircuitSimulator;
	using LibraryTestHelpers::PartAt;
	using LibraryTestHelpers::WireAt;

	// WCAG relative luminance and contrast ratio.
	inline double luminance(const QColor& colour)
	{
		const auto channel = [](double c) { return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
		return 0.2126 * channel(colour.redF()) + 0.7152 * channel(colour.greenF()) + 0.0722 * channel(colour.blueF());
	}

	inline double contrast(const QColor& a, const QColor& b)
	{
		const double la = luminance(a);
		const double lb = luminance(b);
		return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
	}

	inline double distance(const QColor& a, const QColor& b)
	{
		const double dr = a.red() - b.red();
		const double dg = a.green() - b.green();
		const double db = a.blue() - b.blue();
		return std::sqrt(dr * dr + dg * dg + db * db);
	}

	inline bool similar(const QColor& a, const QColor& b, int tolerance = 8)
	{
		return std::abs(a.red() - b.red()) <= tolerance && std::abs(a.green() - b.green()) <= tolerance && std::abs(a.blue() - b.blue()) <= tolerance;
	}

	// One net per row, each from x 13 to 27 (an indicator at 29) and read in the middle at x 16:
	//   y 10: a bit constant 1;  y 20: a bit constant 0;  y 30: constants 1 and 0 that clash (X, the 0 joined at (20, 30));
	//   y 40: nobody drives it (Z);  y 50: an integer constant 42 to a numeric display (IN at 26).
	inline Project valueRows()
	{
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		return LibraryTestHelpers::buildCircuit(library,
			{ { "logic_const_bit", 10, 10, "C1", { { Keys::kValue, 1.0 } } }, { "logic_indicator", 29, 10, "H1" },
			  { "logic_const_bit", 10, 20, "C2", { { Keys::kValue, 0.0 } } }, { "logic_indicator", 29, 20, "H2" },
			  { "logic_const_bit", 10, 30, "C3", { { Keys::kValue, 1.0 } } }, { "logic_const_bit", 10, 34, "C4", { { Keys::kValue, 0.0 } } },
			  { "logic_indicator", 29, 30, "H3" }, { "logic_indicator", 29, 40, "H4" },
			  { "logic_const_int", 10, 50, "C5", { { Keys::kValue, 42.0 } } }, { "logic_display_int", 29, 50, "P1" } },
			{ { 13, 10, 27, 10 }, { 13, 20, 27, 20 }, { 13, 30, 27, 30 }, { 13, 34, 20, 34 }, { 20, 34, 20, 30 }, { 13, 40, 27, 40 },
			  { 13, 50, 26, 50 } });
	}

	constexpr double kPixels = 40;	// px per grid

	// The grid rect `area` of the root sheet in `kind`, with `frame`, at kPixels.
	inline QImage render(const Project& project, const Frame* frame, const QRectF& area, Theme::Kind kind)
	{
		const Definition& block = *project.definition(project.root);
		const Theme& theme = Theme::get(kind);
		SheetRenderer renderer(project, block, block.sheets().front().id(), theme);
		renderer.setFrame(frame);
		QImage image((area.size() * kPixels).toSize(), QImage::Format_ARGB32_Premultiplied);
		image.fill(theme.bg);
		QPainter painter(&image);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.scale(kPixels, kPixels);
		painter.translate(-area.topLeft());
		renderer.paint(painter, area);
		return image;
	}

	inline QPoint pixelOf(const QRectF& area, const QPointF& point)
	{
		const QPointF at = (point - area.topLeft()) * kPixels;
		return QPoint(int(std::floor(at.x())), int(std::floor(at.y())));
	}

	// A session with the electrical and the logic library and `project` opened from a temporary file.
	inline bool openWithLogic(ProjectSession& session, const Project& project, const QTemporaryDir& dir)
	{
		session.addLibrary(LogicLibraryTestHelpers::logicLibrary());
		return BlockFromSelectionTestHelpers::openProject(session, project, dir, QStringLiteral("logic.csim"));
	}
}

class TST_logicVisuals : public UnitTest::Test
{
	TEST_CLASS(TST_logicVisuals)
public:
	TST_logicVisuals()
		: Test("TST_logicVisuals")
	{
		ADD_TEST(TST_logicVisuals::themeContrast);
		ADD_TEST(TST_logicVisuals::wireColoursAndWidth);
		ADD_TEST(TST_logicVisuals::valueBadge);
		ADD_TEST(TST_logicVisuals::probeNamesTypeAndValue);
		ADD_TEST(TST_logicVisuals::legendLogicRow);
		ADD_TEST(TST_logicVisuals::clockLaneSvg);
		ADD_TEST(TST_logicVisuals::setInputs);
	}

private:
	// logicHigh, logicLow and logicData read on the background (at least 3:1, WCAG for graphics) and stay apart from each
	// other and from warn (X) and dead (Z): RGB distance at least 100.
	TEST_FUNCTION(themeContrast)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicVisualsTestHelpers;

		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
		{
			const Theme& theme = Theme::get(kind);
			const std::vector<std::pair<const char*, QColor>> colours = {
				{ "logicHigh", theme.logicHigh }, { "logicLow", theme.logicLow }, { "logicData", theme.logicData }, { "warn", theme.warn }, { "dead", theme.dead }
			};
			for (std::size_t i = 0; i < 3; ++i)
			{
				const double ratio = contrast(colours[i].second, theme.bg);
				TEST_ASSERT_M(ratio >= 3.0, std::string(colours[i].first) + " on bg: " + std::to_string(ratio));
				TEST_COMPARE(theme.token(QString::fromLatin1(colours[i].first)).rgb(), colours[i].second.rgb());
			}
			for (std::size_t i = 0; i < colours.size(); ++i)
				for (std::size_t j = i + 1; j < colours.size(); ++j)
				{
					const double apart = distance(colours[i].second, colours[j].second);
					TEST_ASSERT_M(apart >= 100.0, std::string(colours[i].first) + " / " + colours[j].first + ": " + std::to_string(apart));
				}
		}
	}

	// While running, the wire of each net in the middle (x 16): 1 logicHigh, 0 logicLow, X warn, all solid; Z dashed in
	// dead (along the wire both dead and background pixels); a bit wire 0.7 of the electrical 0.1, the integer wire 0.09
	// (the wire styles of T-233). In edit mode the bit wires are in the theme's bit colour (T-233). Three themes.
	TEST_FUNCTION(wireColoursAndWidth)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicVisualsTestHelpers;

		const Project project = valueRows();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		LogicEngineTestHelpers::stepOnce(simulation);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		TEST_COMPARE(LogicEngineTestHelpers::valueText(*frame, project, "H1.IN"), std::string("1"));
		TEST_COMPARE(LogicEngineTestHelpers::valueText(*frame, project, "H2.IN"), std::string("0"));
		TEST_COMPARE(LogicEngineTestHelpers::valueText(*frame, project, "H3.IN"), std::string("X"));
		TEST_COMPARE(LogicEngineTestHelpers::valueText(*frame, project, "H4.IN"), std::string("Z"));

		const Definition& root = *project.definition(project.root);
		const Id sheet = root.sheets().front().id();
		for (const Wire& wire : root.sheets().front().wires())
			TEST_COMPARE_F(SheetRenderer(project, root, sheet, Theme::get(Theme::Kind::Dark)).wireWidth(wire.id()), wire.points.front().y() == 50 ? 0.09 : 0.07, 1e-9);

		const QRectF area(12, 8, 18, 34);
		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
		{
			const Theme& theme = Theme::get(kind);
			const std::string name = kind == Theme::Kind::Dark ? "dark" : kind == Theme::Kind::Light ? "light" : "print";
			const QImage running = render(project, frame.get(), area, kind);
			const QImage editing = render(project, nullptr, area, kind);
			const std::pair<double, QColor> solid[] = { { 10, theme.logicHigh }, { 20, theme.logicLow }, { 30, theme.warn } };
			for (const auto& [y, colour] : solid)
			{
				const QColor got = running.pixelColor(pixelOf(area, QPointF(16.01, y)));
				TEST_ASSERT_M(similar(got, colour), name + " y " + std::to_string(int(y)) + ": " + got.name().toStdString() + ", want " + colour.name().toStdString());
				TEST_ASSERT_M(similar(editing.pixelColor(pixelOf(area, QPointF(16.01, y))), theme.bitWire), name + " edit y " + std::to_string(int(y)));
				// Solid: every pixel along the middle of the wire is the colour.
				// (From x 15.5, right of the device tag, to x 24, left of a lit indicator's glow.)
				std::string gaps;
				for (double x = 15.5; x < 24; x += 0.05)
					if (!similar(running.pixelColor(pixelOf(area, QPointF(x, y))), colour))
						gaps += " " + std::to_string(x) + running.pixelColor(pixelOf(area, QPointF(x, y))).name().toStdString();
				TEST_ASSERT_M(gaps.empty(), name + " y " + std::to_string(int(y)) + " gaps at" + gaps);
				// Thinner than the electrical 0.1: the pixel 0.05 off the centre line is no longer the colour.
				TEST_ASSERT_M(!similar(running.pixelColor(pixelOf(area, QPointF(16.01, y + 0.06))), colour), name + " width at y " + std::to_string(int(y)));
			}
			int dead = 0;
			int background = 0;
			for (double x = 15.5; x < 24; x += 0.05)
			{
				const QColor got = running.pixelColor(pixelOf(area, QPointF(x, 40)));
				dead += similar(got, theme.dead) ? 1 : 0;
				background += similar(got, theme.bg) ? 1 : 0;
			}
			TEST_ASSERT_M(dead > 20 && background > 20, name + " Z dashes: dead " + std::to_string(dead) + ", bg " + std::to_string(background));
		}
	}

	// The integer net (42) shows a badge just above its driver's pin (13, 50): logicData pixels there while running, none
	// in edit mode.
	TEST_FUNCTION(valueBadge)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicVisualsTestHelpers;

		const Project project = valueRows();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_COMPARE(LogicEngineTestHelpers::valueText(*simulation.frame(), project, "P1.IN"), std::to_string(42.0));
		const QRectF area(12, 47, 6, 4);
		const Theme& theme = Theme::get(Theme::Kind::Light);
		const QRect badge = QRect(pixelOf(area, QPointF(13.2, 49.15)), pixelOf(area, QPointF(14.6, 49.75)));
		const auto count = [&](const QImage& image) {
			int found = 0;
			for (int y = badge.top(); y <= badge.bottom(); ++y)
				for (int x = badge.left(); x <= badge.right(); ++x)
					found += similar(image.pixelColor(x, y), theme.logicData, 24) ? 1 : 0;
			return found;
		};
		const int running = count(render(project, simulation.frame().get(), area, Theme::Kind::Light));
		const int editing = count(render(project, nullptr, area, Theme::Kind::Light));
		TEST_ASSERT_M(running > 30, std::to_string(running));
		TEST_COMPARE(editing, 0);
	}

	// The probe on a logic wire and on a logic pin: the net's type and value, no potential.
	TEST_FUNCTION(probeNamesTypeAndValue)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicVisualsTestHelpers;

		const Project project = valueRows();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		LogicEngineTestHelpers::stepOnce(simulation);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const Definition& root = *project.definition(project.root);
		const Id sheet = root.sheets().front().id();
		const struct
		{
			QPointF at;
			ProbeResult::Kind kind;
			QString type;
			QString text;
		} rows[] = { { QPointF(16, 10), ProbeResult::Kind::Wire, Keys::kBit, "1" },
					 { QPointF(16, 20), ProbeResult::Kind::Wire, Keys::kBit, "0" },
					 { QPointF(16, 30), ProbeResult::Kind::Wire, Keys::kBit, "X" },
					 { QPointF(16, 40), ProbeResult::Kind::Wire, Keys::kBit, "Z" },
					 { QPointF(20, 50), ProbeResult::Kind::Wire, Keys::kInt, "42" },
					 { QPointF(27, 10), ProbeResult::Kind::Pin, Keys::kBit, "1" } };
		for (const auto& row : rows)
		{
			const ProbeResult probed = probe(*frame, project, root, sheet, {}, row.at);
			TEST_ASSERT(probed.kind == row.kind);
			TEST_ASSERT_M(probed.logic.has_value(), row.text.toStdString());
			TEST_ASSERT(!probed.potential && !probed.current);
			TEST_COMPARE(probed.logicType, row.type);
			if (probed.logic)
				TEST_COMPARE(logicValueText(*probed.logic), row.text);
		}
		TEST_COMPARE(logicValueText(LogicValue::fromReal(2.5)), QLocale().toString(2.5, 'g', 6));
	}

	// The legend of a run with logic nets has a second row (1, 0, int/real, X, Z) under the electrical one: taller, at
	// least as wide, still in the bottom-right corner; without logic it is as before.
	TEST_FUNCTION(legendLogicRow)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const QRectF viewport(0, 0, 900, 600);
		const QRectF plain = legendRect(viewport);
		const QRectF logic = legendRect(viewport, true);
		TEST_ASSERT_M(logic.height() > plain.height() * 1.5, std::to_string(logic.height()) + " / " + std::to_string(plain.height()));
		TEST_ASSERT(logic.width() >= plain.width());
		TEST_COMPARE_F(logic.right(), plain.right(), 1e-9);
		TEST_COMPARE_F(logic.bottom(), plain.bottom(), 1e-9);
		const Theme& theme = Theme::get(Theme::Kind::Dark);
		QImage image(900, 600, QImage::Format_ARGB32_Premultiplied);
		image.fill(theme.bg);
		QPainter painter(&image);
		drawLegend(painter, viewport, theme, true);
		painter.end();
		int high = 0;
		int data = 0;
		const QRect box = logic.toRect();
		for (int y = box.top(); y <= box.bottom(); ++y)
			for (int x = box.left(); x <= box.right(); ++x)
			{
				high += image.pixelColor(x, y) == theme.logicHigh ? 1 : 0;
				data += image.pixelColor(x, y) == theme.logicData ? 1 : 0;
			}
		TEST_ASSERT(high > 5 && data > 5);
	}

	// A clock (period 0.2 s, duty 0.5) run to 1 s: its pin's lane is a logic bit lane; after the first step (high) it
	// toggles every 0.1 s; the SVG has polyline points at each toggle (within 1 px) and none in between.
	TEST_FUNCTION(clockLaneSvg)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TimingDiagramTestHelpers;

		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const Project project = LibraryTestHelpers::buildCircuit(library,
			{ { "logic_clock", 10, 10, "CK", { { Keys::kPeriod, 0.2 }, { Keys::kDuty, 0.5 } } }, { "logic_indicator", 29, 10, "H1" } },
			{ { 13, 10, 27, 10 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		simulation.advance(1.0);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const SignalLookup lookup = signalFromText(project, project.root, QStringLiteral("CK.OUT"));
		const std::vector<TimingLane> lanes = { timingLane(*frame, lookup.ref, QStringLiteral("CK.OUT")) };
		TEST_COMPARE(lanes.front().logic, Keys::kBit);
		TEST_ASSERT(lanes.front().unit.isEmpty());
		std::vector<double> toggles;
		std::optional<LiteralValue> last;
		for (const TracePoint& point : lanes.front().trace)
		{
			if (last && point.value != *last && point.time > 0.01)	// not the first step's (the run starts at 0)
				toggles.push_back(point.time);
			last = point.value;
		}
		TEST_ASSERT_M(toggles.size() >= 8, std::to_string(toggles.size()));
		for (std::size_t k = 0; k < toggles.size(); ++k)
			TEST_ASSERT_M(std::abs(toggles[k] - 0.1 * double(k + 1)) < 0.002, std::to_string(toggles[k]));

		const TraceRenderer renderer(lanes, Theme::Kind::Print);
		TimingView view;
		view.from = 0.0;
		view.to = 1.0;
		view.end = frame->time;
		const QSize size(1000, renderer.preferredHeight());
		const TraceRenderer::Layout layout = renderer.layout(QSizeF(size), view);
		TEST_ASSERT(layout.lanes.size() == 1);
		if (layout.lanes.size() != 1)
			return;
		const QByteArray svg = renderer.svg(size, view, QStringLiteral("clock"));
		const std::vector<QPointF> points = polylinePoints(svg);
		for (const double toggle : toggles)
			TEST_ASSERT_M(hasPointAt(points, layout.lanes[0], layout.xOf(toggle)), std::to_string(toggle));
		TEST_ASSERT(!hasPointAt(points, layout.lanes[0], layout.xOf(0.15)));
		TEST_COMPARE(renderer.valueText(0, 0.05), QStringLiteral("1"));
		TEST_COMPARE(renderer.valueText(0, 0.15), QStringLiteral("0"));
	}

	// edit.setInputs: AND (2 inputs) K1 with IN1 and IN2 wired becomes AND (3 inputs) from the library and back (the
	// wires stay); 5 inputs is edit.noInputVariant; with IN3 wired, back to 2 is edit.inputWired. A NOT gate has no
	// input variants.
	TEST_FUNCTION(setInputs)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicVisualsTestHelpers;
		using PushbuttonContactsTestHelpers::partOf;

		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const Definition* and2 = library.definition(stableId("logic_and2"));
		const Definition* inverter = library.definition(stableId("logic_not"));
		TEST_ASSERT(and2 && inverter);
		if (!and2 || !inverter)
			return;
		const std::vector<Project> libraries{ library };
		const std::vector<InputVariant> variants = inputVariants(Project(), libraries, *and2);
		TEST_COMPARE(int(variants.size()), 3);
		if (variants.size() == 3)
			TEST_ASSERT(variants[0].inputs == 2 && variants[1].inputs == 3 && variants[2].inputs == 4 && variants[1].definition->id() == stableId("logic_and3"));
		TEST_COMPARE(inputCount(library, *and2), 2);
		TEST_ASSERT(inputVariants(Project(), libraries, *inverter).empty());

		{
			QTemporaryDir dir;
			ProjectSession session;
			const Project circuit = buildCircuit(library,
				{ { "logic_const_bit", 10, 9, "C1" }, { "logic_const_bit", 10, 11, "C2" }, { "logic_and2", 30, 10, "K1" }, { "logic_indicator", 35, 10, "H1" } },
				{ { 13, 9, 27, 9 }, { 13, 11, 27, 11 } });
			TEST_ASSERT(openWithLogic(session, circuit, dir));
			const CommandResult three = session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 3 } });
			TEST_ASSERT_M(three.ok, NewPartsTestHelpers::firstCode(three).toStdString());
			const Definition* part = partOf(session, "K1");
			TEST_ASSERT(part && part->id() == stableId("logic_and3"));
			const CommandResult five = session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 5 } });
			TEST_ASSERT(!five.ok && NewPartsTestHelpers::firstCode(five) == QStringLiteral("edit.noInputVariant"));
			const CommandResult two = session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 2 } });
			TEST_ASSERT_M(two.ok, NewPartsTestHelpers::firstCode(two).toStdString());
			part = partOf(session, "K1");
			TEST_ASSERT(part && part->id() == stableId("logic_and2"));
			TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
			TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		}
		{
			QTemporaryDir dir;
			ProjectSession session;
			const Project circuit = buildCircuit(library,
				{ { "logic_const_bit", 10, 9, "C1" }, { "logic_const_bit", 10, 11, "C2" }, { "logic_const_bit", 10, 13, "C3" }, { "logic_and3", 30, 10, "K1" } },
				{ { 13, 9, 27, 9 }, { 13, 11, 27, 11 }, { 13, 13, 27, 13 } });
			TEST_ASSERT(openWithLogic(session, circuit, dir));
			const CommandResult two = session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 2 } });
			TEST_ASSERT(!two.ok && NewPartsTestHelpers::firstCode(two) == QStringLiteral("edit.inputWired"));
			const Definition* part = partOf(session, "K1");
			TEST_ASSERT(part && part->id() == stableId("logic_and3"));
		}
	}
};

TEST_INSTANTIATE(TST_logicVisuals);

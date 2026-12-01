// @file TST_timingDiagram.h
// @brief The timing diagram (T-173, render/TraceRenderer.h): the SVG of the star-delta run has its three lanes with
// the star-to-delta changes at the expected x (within 1 px at a known scale); the three themes draw; the PNG export has
// the export width and the lanes' height; trace.exportTiming and CircuitSimCli --export-timing write it.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "render/TraceRenderer.h"
#include "tests/TST_traces.h"
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace TimingDiagramTestHelpers
{
	using namespace CircuitSimulator;

	// The star-delta example after its stimulus run (Q0 switched on at 0 s, T-195; S1 pressed 0.1 .. 0.2 s) to 4 s,
	// through the commands.
	inline std::shared_ptr<const Frame> starDeltaRun(CommandRegistry& registry, CommandContext& context)
	{
		if (!registry.run(QStringLiteral("file.open"), context, { { "path", TraceTestHelpers::kStarDeltaProject } }).ok
			|| !registry.run(QStringLiteral("sim.start"), context).ok)
			return nullptr;
		registry.run(QStringLiteral("sim.input"), context, { { "target", "Q0.switchManual" }, { "value", true }, { "time", 0.0 } });
		registry.run(QStringLiteral("sim.input"), context, { { "target", "Q0.switchManual" }, { "value", false }, { "time", 0.01 } });
		registry.run(QStringLiteral("sim.input"), context, { { "target", "S1.switchManual" }, { "value", true }, { "time", 0.1 } });
		registry.run(QStringLiteral("sim.input"), context, { { "target", "S1.switchManual" }, { "value", false }, { "time", 0.2 } });
		if (!registry.run(QStringLiteral("sim.advance"), context, { { "to", 4.0 } }).ok || !context.runner)
			return nullptr;
		return context.runner->frame();
	}

	// The time of the first point of `trace` after `after` whose value is `value`; -1 when none.
	inline double changeTo(const Trace& trace, const LiteralValue& value, double after)
	{
		for (const TracePoint& point : trace)
			if (point.time > after && point.value == value)
				return point.time;
		return -1.0;
	}

	// Every point of every <polyline> of an SVG.
	inline std::vector<QPointF> polylinePoints(const QByteArray& svg)
	{
		std::vector<QPointF> points;
		const QRegularExpression polyline(QStringLiteral("<polyline[^>]*points=\"([^\"]*)\""));
		for (QRegularExpressionMatchIterator it = polyline.globalMatch(QString::fromUtf8(svg)); it.hasNext();)
			for (const QString& pair : it.next().captured(1).split(QLatin1Char(' '), Qt::SkipEmptyParts))
			{
				const QStringList xy = pair.split(QLatin1Char(','));
				if (xy.size() == 2)
					points.emplace_back(xy[0].toDouble(), xy[1].toDouble());
			}
		return points;
	}

	// The texts of an SVG joined in order (QSvgGenerator splits a text where the font falls back, e.g. at "Δ").
	inline QString svgText(const QByteArray& svg)
	{
		QString text;
		const QRegularExpression item(QStringLiteral(">([^<]*)</text>"));
		for (QRegularExpressionMatchIterator it = item.globalMatch(QString::fromUtf8(svg)); it.hasNext();)
			text += it.next().captured(1);
		return text;
	}

	// Whether a polyline point lies in `lane` (vertically) within 1 px of x.
	inline bool hasPointAt(const std::vector<QPointF>& points, const QRectF& lane, double x)
	{
		return std::any_of(points.begin(), points.end(), [&](const QPointF& point) {
			return std::abs(point.x() - x) <= 1.0 && point.y() >= lane.top() - 0.5 && point.y() <= lane.bottom() + 0.5;
		});
	}
}

class TST_timingDiagram : public UnitTest::Test
{
	TEST_CLASS(TST_timingDiagram)
public:
	TST_timingDiagram()
		: Test("TST_timingDiagram")
	{
		ADD_TEST(TST_timingDiagram::starDeltaSvg);
		ADD_TEST(TST_timingDiagram::themes);
		ADD_TEST(TST_timingDiagram::pngExport);
		ADD_TEST(TST_timingDiagram::cliExport);
		ADD_TEST(TST_timingDiagram::zoomMath);
		ADD_TEST(TST_timingDiagram::deltaMarker);
	}

private:
	// K2.output, K3.output and M1.mode from 0 to 4 s in 1000 px: K2 drops and K3 pulls in around 3.13 s, M1.mode
	// crosses from star to delta; each change has a polyline point in its lane at x = plot left + t * px/s (+-1 px).
	TEST_FUNCTION(starDeltaSvg)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TimingDiagramTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		const std::shared_ptr<const Frame> frame = starDeltaRun(registry, context);
		TEST_ASSERT(frame != nullptr);
		if (!frame)
			return;
		const QUuid root = context.project.root;
		std::vector<TimingLane> lanes;
		for (const char* name : { "K2.output", "K3.output", "M1.mode" })
			lanes.push_back(timingLane(*frame, signalFromText(context.project, root, QString::fromLatin1(name)).ref, QString::fromLatin1(name)));
		TEST_COMPARE(lanes.size(), std::size_t(3));
		const double k2Off = changeTo(lanes[0].trace, LiteralValue(false), 1.0);
		const double k3On = changeTo(lanes[1].trace, LiteralValue(true), 1.0);
		const double delta = changeTo(lanes[2].trace, LiteralValue(QStringLiteral("delta")), 1.0);
		const double star = changeTo(lanes[2].trace, LiteralValue(QStringLiteral("star")), 0.0);
		TEST_ASSERT_M(k2Off > 3.1 && k2Off < 3.2, std::to_string(k2Off));
		TEST_ASSERT_M(k3On > k2Off && k3On < 3.2, std::to_string(k3On));
		TEST_ASSERT_M(delta >= k3On && delta < 3.2, std::to_string(delta));
		TEST_ASSERT_M(star > 0.1 && star < 0.2, std::to_string(star));

		const TraceRenderer renderer(lanes, Theme::Kind::Print);
		TEST_ASSERT(renderer.kindOf(lanes[0].trace) == TraceRenderer::LaneKind::Bool);
		TEST_ASSERT(renderer.kindOf(lanes[2].trace) == TraceRenderer::LaneKind::Choice);
		TimingView view;
		view.from = 0.0;
		view.to = 4.0;
		view.end = frame->time;
		const QSize size(1000, renderer.preferredHeight());
		TEST_COMPARE(size.height(), 3 * TraceRenderer::kBarHeight + TraceRenderer::kTopMargin + TraceRenderer::kAxisHeight);
		const TraceRenderer::Layout layout = renderer.layout(QSizeF(size), view);
		TEST_ASSERT(layout.lanes.size() == 3 && layout.plot.width() > 600);
		if (layout.lanes.size() != 3)
			return;
		const double perSecond = layout.plot.width() / 4.0;
		const auto xOf = [&](double time) { return layout.plot.left() + time * perSecond; };
		TEST_COMPARE_F(layout.xOf(3.0), xOf(3.0), 1e-9);

		const QByteArray svg = renderer.svg(size, view, QStringLiteral("stardelta"));
		TEST_ASSERT(svg.startsWith("<?xml") && svg.contains("<svg"));
		TEST_ASSERT(svg.contains(QStringLiteral("viewBox=\"0 0 %1 %2\"").arg(size.width()).arg(size.height()).toUtf8()));
		const std::vector<QPointF> points = polylinePoints(svg);
		TEST_ASSERT_M(points.size() >= 12, std::to_string(points.size()));
		TEST_ASSERT_M(hasPointAt(points, layout.lanes[0], xOf(k2Off)), std::to_string(xOf(k2Off)));
		TEST_ASSERT_M(hasPointAt(points, layout.lanes[1], xOf(k3On)), std::to_string(xOf(k3On)));
		TEST_ASSERT_M(hasPointAt(points, layout.lanes[2], xOf(delta)), std::to_string(xOf(delta)));
		TEST_ASSERT_M(hasPointAt(points, layout.lanes[2], xOf(star)), std::to_string(xOf(star)));
		// The crossing of the choice lane is at its middle.
		const double middle = layout.lanes[2].center().y();
		TEST_ASSERT(std::any_of(points.begin(), points.end(), [&](const QPointF& point) {
			return std::abs(point.x() - xOf(delta)) <= 1.0 && std::abs(point.y() - middle) <= 1.0;
		}));
		// No change where there is none: K3 stays off before the change.
		TEST_ASSERT(!hasPointAt(points, layout.lanes[1], xOf(2.0)));
		const QString text = QString::fromUtf8(svg);
		TEST_ASSERT(text.contains(QRegularExpression(QStringLiteral(">\\s*star\\s*<"))));
		TEST_ASSERT(text.contains(QRegularExpression(QStringLiteral(">\\s*delta\\s*<"))));
		TEST_ASSERT(text.contains(QStringLiteral("K2.output")) && text.contains(QStringLiteral("M1.mode")));
		// The values a cursor reads and the snap to the nearest change.
		TEST_COMPARE(renderer.valueText(2, 2.0), QString("star"));
		TEST_COMPARE(renderer.valueText(2, 3.5), QString("delta"));
		const std::optional<double> snapped = renderer.nearestChange(k2Off + 0.004, 0.01);
		TEST_ASSERT(snapped && std::abs(*snapped - k2Off) < 1e-9);
		TEST_ASSERT(!renderer.nearestChange(2.0, 0.01));
		registry.run(QStringLiteral("sim.stop"), context);
	}

	// Dark, Light and Print draw the same lanes in their own colours; the background follows the theme.
	TEST_FUNCTION(themes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TimingDiagramTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		const std::shared_ptr<const Frame> frame = starDeltaRun(registry, context);
		TEST_ASSERT(frame != nullptr);
		if (!frame)
			return;
		std::vector<TimingLane> lanes;
		for (const char* name : { "K1.output", "M1.mode", "M1.speed" })
			lanes.push_back(timingLane(*frame, signalFromText(context.project, context.project.root, QString::fromLatin1(name)).ref, QString::fromLatin1(name)));
		TimingView view;
		view.from = 0.0;
		view.to = 4.0;
		view.cursors = { 0.5, 3.5 };
		std::vector<QImage> images;
		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
		{
			const TraceRenderer renderer(lanes, kind);
			const QSize size(640, renderer.preferredHeight());
			const QImage image = renderer.image(size, view);
			TEST_COMPARE(image.size(), size);
			TEST_COMPARE(image.pixelColor(2, 2), Theme::get(kind).bg);
			images.push_back(image);
		}
		TEST_ASSERT(images.size() == 3 && images[0] != images[1] && images[0] != images[2]);	// Light and Print may share their tokens
		// A number lane (M1.speed) is taller than a bar.
		const TraceRenderer renderer(lanes, Theme::Kind::Dark);
		TEST_COMPARE(renderer.preferredHeight(), 2 * TraceRenderer::kBarHeight + TraceRenderer::kNumberHeight + TraceRenderer::kTopMargin + TraceRenderer::kAxisHeight);
		registry.run(QStringLiteral("sim.stop"), context);
	}

	// trace.exportTiming writes the PNG kExportWidth wide (or `width`) and as high as the lanes; the CSV of the lanes
	// (timingCsv) over a window; another suffix and an unknown signal are refused.
	TEST_FUNCTION(pngExport)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TimingDiagramTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(starDeltaRun(registry, context) != nullptr);
		const QString png = dir.filePath(QStringLiteral("stardelta.png"));
		const CommandResult written = registry.run(QStringLiteral("trace.exportTiming"), context, { { "file", png }, { "signals", "K1.output,K2.output,K3.output,M1.mode" } });
		TEST_ASSERT_M(written.ok, TraceTestHelpers::firstCode(written).toStdString());
		TEST_COMPARE(written.data.toInt(), 4);
		const QImage image(png);
		TEST_COMPARE(image.width(), TraceRenderer::kExportWidth);
		TEST_COMPARE(image.height(), 4 * TraceRenderer::kBarHeight + TraceRenderer::kTopMargin + TraceRenderer::kAxisHeight);
		TEST_COMPARE(image.pixelColor(1, 1), Theme::get(Theme::Kind::Print).bg);
		const QString narrow = dir.filePath(QStringLiteral("narrow.png"));
		TEST_ASSERT(registry.run(QStringLiteral("trace.exportTiming"), context, { { "file", narrow }, { "signals", "K1.output" }, { "width", 400 } }).ok);
		TEST_COMPARE(QImage(narrow).width(), 400);
		// CSV (the Scope panel's scope.export): the window's start row, then the changes; trace.exportTiming refuses it.
		const std::shared_ptr<const Frame> frame = context.runner->frame();
		const std::vector<TimingLane> lanes = { timingLane(*frame, signalFromText(context.project, context.project.root, "K1.output").ref, "K1.output"),
												timingLane(*frame, signalFromText(context.project, context.project.root, "M1.mode").ref, "M1.mode") };
		TimingView shown;
		shown.from = 3.0;
		shown.to = 3.5;
		shown.end = frame->time;
		const QByteArray rows = timingCsv(lanes, shown);
		TEST_COMPARE(TraceTestHelpers::firstCode(registry.run(QStringLiteral("trace.exportTiming"), context, { { "file", dir.filePath("x.csv") }, { "signals", "K1.output" } })), QString("command.badArgument"));
		TEST_ASSERT_M(rows.startsWith("time,K1.output,M1.mode\r\n3,true,star\r\n") && rows.contains(",true,delta\r\n"), rows.toStdString());
		TEST_COMPARE(TraceTestHelpers::firstCode(registry.run(QStringLiteral("trace.exportTiming"), context, { { "file", dir.filePath("x.pdf") }, { "signals", "K1.output" } })), QString("command.badArgument"));
		TEST_COMPARE(TraceTestHelpers::firstCode(registry.run(QStringLiteral("trace.exportTiming"), context, { { "file", png }, { "signals", "K9.output" } })), QString("notation.unknownName"));
		registry.run(QStringLiteral("sim.stop"), context);
	}

	// CircuitSimCli --export-timing with --signals after the stimulus run: "timing 3 lanes <file>", an SVG.
	TEST_FUNCTION(cliExport)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TraceTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		CliOptions options;
		options.project = kStarDeltaProject;
		options.stimuli = kStarDeltaStimuli;
		options.watch = QStringList{ "K2.output", "K3.output", "M1.mode" };
		options.exportTiming = dir.filePath(QStringLiteral("stardelta-timing.svg"));
		QString output;
		QTextStream out(&output);
		TEST_COMPARE(runCli(options, out), 0);
		TEST_ASSERT_M(output.contains(QStringLiteral("timing 3 lanes ") + options.exportTiming), output.toStdString());
		QFile written(options.exportTiming);
		TEST_ASSERT(written.open(QIODevice::ReadOnly));
		const QByteArray svg = written.readAll();
		TEST_ASSERT(svg.contains("<svg") && svg.contains("M1.mode") && svg.contains("delta"));
	}

	// T-229: zoomTime keeps the anchor time at its place, the width within kMinWindow .. the recorded end and the start
	// within 0 .. end - width; a window of 0 (all) zooms from the whole recording.
	TEST_FUNCTION(zoomMath)
	{
		TEST_START;
		using namespace CircuitSimulator;
		const auto same = [](double a, double b) { return std::abs(a - b) < 1e-9; };

		TraceRenderer::Zoom zoom = TraceRenderer::zoomTime(0.0, 10.0, 5.0, 0.5, 20.0);
		TEST_ASSERT(same(zoom.width, 5.0) && same(zoom.from, 2.5));
		zoom = TraceRenderer::zoomTime(0.0, 10.0, 8.0, 0.5, 20.0);	// 8 s stays at 80 % of the width
		TEST_ASSERT(same(zoom.width, 5.0) && same(zoom.from, 4.0));
		zoom = TraceRenderer::zoomTime(4.0, 5.0, 8.0, 2.0, 20.0);	// and back
		TEST_ASSERT(same(zoom.width, 10.0) && same(zoom.from, 0.0));
		zoom = TraceRenderer::zoomTime(1.0, 0.02, 1.01, 0.1, 20.0);	// not below 10 ms
		TEST_ASSERT(same(zoom.width, TraceRenderer::kMinWindow) && same(zoom.from, 1.005));
		zoom = TraceRenderer::zoomTime(2.0, 10.0, 5.0, 10.0, 12.0);	// not beyond the recorded end
		TEST_ASSERT(same(zoom.width, 12.0) && same(zoom.from, 0.0));
		zoom = TraceRenderer::zoomTime(0.0, 0.0, 6.0, 0.5, 12.0);	// "All": from the whole recording
		TEST_ASSERT(same(zoom.width, 6.0) && same(zoom.from, 3.0));
		zoom = TraceRenderer::zoomTime(10.0, 2.0, 11.5, 4.0, 12.0);	// the start stays within 0 .. end - width
		TEST_ASSERT(same(zoom.width, 8.0) && same(zoom.from, 4.0));
		zoom = TraceRenderer::zoomTime(0.0, 1.0, 0.5, 0.5, 0.0);	// nothing recorded: the narrowest window
		TEST_ASSERT(same(zoom.width, TraceRenderer::kMinWindow) && same(zoom.from, 0.0));
	}

	// T-229: the duration and frequency texts pick s / ms / µs and Hz / kHz / MHz with 4 significant digits; deltaText
	// leaves the frequency out for Δt = 0; the SVG of two set cursors carries the Δt arrow's text, of equal cursors
	// without 1/Δt, of one cursor none.
	TEST_FUNCTION(deltaMarker)
	{
		TEST_START;
		using namespace CircuitSimulator;
		const QLocale locale;

		TEST_COMPARE(TraceRenderer::durationText(3.0), QString("3 s"));
		TEST_COMPARE(TraceRenderer::durationText(-3.0), locale.toString(-3.0) + QStringLiteral(" s"));
		TEST_COMPARE(TraceRenderer::durationText(0.0255), locale.toString(25.5) + QStringLiteral(" ms"));
		TEST_COMPARE(TraceRenderer::durationText(0.00002), QString("20 µs"));
		TEST_COMPARE(TraceRenderer::durationText(1234.4), QString("1234 s"));	// no group separator
		TEST_COMPARE(TraceRenderer::durationText(0.0), QString("0 s"));
		TEST_COMPARE(TraceRenderer::frequencyText(50.0), QString("50 Hz"));
		TEST_COMPARE(TraceRenderer::frequencyText(2500.0), locale.toString(2.5) + QStringLiteral(" kHz"));
		TEST_COMPARE(TraceRenderer::frequencyText(4e6), QString("4 MHz"));
		TEST_COMPARE(TraceRenderer::deltaText(0.02), QString("Δt = 20 ms   1/Δt = 50 Hz"));
		TEST_COMPARE(TraceRenderer::deltaText(-0.5), QStringLiteral("Δt = ") + locale.toString(-500.0) + QStringLiteral(" ms   1/Δt = 2 Hz"));
		TEST_COMPARE(TraceRenderer::deltaText(0.0), QString("Δt = 0 s"));

		const std::vector<TimingLane> lanes = { TimingLane{ QStringLiteral("A"), {}, {}, {} } };
		const TraceRenderer renderer(lanes, Theme::Kind::Print);
		const QSize size(800, renderer.preferredHeight());
		TimingView view;
		view.from = 0.0;
		view.to = 4.0;
		view.cursors = { 1.0, 1.25 };
		const QString both = TimingDiagramTestHelpers::svgText(renderer.svg(size, view, QStringLiteral("t")));
		TEST_ASSERT_M(both.contains(QStringLiteral("Δt = 250 ms   1/Δt = 4 Hz")), both.toStdString());
		view.cursors = { 1.0, 1.0 };
		const QString equal = TimingDiagramTestHelpers::svgText(renderer.svg(size, view, QStringLiteral("t")));
		TEST_ASSERT_M(equal.contains(QStringLiteral("Δt = 0 s")) && !equal.contains(QStringLiteral("Hz")), equal.toStdString());
		view.cursors = { 1.0, std::nan("") };
		TEST_ASSERT(!TimingDiagramTestHelpers::svgText(renderer.svg(size, view, QStringLiteral("t"))).contains(QStringLiteral("Δt")));
		// A cursor right of the shown time: the arrow ends at the plot's edge, the text is still there.
		view.cursors = { 3.0, 6.0 };
		TEST_ASSERT(TimingDiagramTestHelpers::svgText(renderer.svg(size, view, QStringLiteral("t"))).contains(QStringLiteral("Δt = 3 s   1/Δt = ")));
	}
};

TEST_INSTANTIATE(TST_timingDiagram);

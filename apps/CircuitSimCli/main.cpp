// @file main.cpp
// @brief CircuitSimCli: command-line front end of the library (runs without a window). Parses the arguments and
// hands them to runCli, which works through registry commands only (`--export-report <kind> <file>` writes the BOM or
// wire list instead of simulating, T-105). `--bench` measures compile, solve and step
// times instead (T-021; `--generate-nested` a block hierarchy against the flat ladder, T-089; `--generate-logic` gate
// chains with a clock, T-197), `--bench-render` frame
// times of the sheet renderer (T-030; `--instance` the view of a block instance, T-089; `--generate-logic` the gate
// chains animating, T-201), `--bench-edit` the cost of
// busNets() and block.fromSelection (T-089); `--profile` writes an easy_profiler capture of any run (profile build only).
// `--doc` generates the ladder as an M4 document (T-122: A3 sheets with frame, title block, labels, cross-references
// and graphics) for --bench, --bench-render and `--bench-doc`, which times crossReferences, query.bom and PDF export.
// The generated circuits are in BenchGenerators.h. `--trace <file.csv>` writes the recorded traces of the `--signals` (T-172),
// `--export-timing <file.svg|png>` their timing diagram (T-173; `--scope <lanes>` adds one to the --bench-render frames);
// `--script <file.js>` runs a JavaScript macro against a private copy of the project (T-202: ScenarioRunner; file-writing
// commands only with `--allow-files`, wall time `--timeout <s>`, default 60 s). `--test <file.test.js | name | all>` runs
// scenario tests, each against a private copy (T-203: a test file, a test embedded in the project, or all of them).
// `--grade <test.js> --submissions <folder | pattern> --report <file>` grades student solutions into an XLSX or CSV
// report (T-205: commands/Grading.h; `--isolate` a child process per submission, `--grade-child` is that child).
// `--help` prints the usage.
#include "BenchGenerators.h"
#include "CircuitSimulator.h"
#include "CommandLineParser.h"
#include "render/TraceRenderer.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QTextStream>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>

namespace
{
	using namespace CircuitSimulator;
	using namespace CircuitSimulator::Bench;

	// The value of `--name`; commas split values, so they are joined back for paths.
	QString value(const CommandLineParser::ArgumentList& arguments, const char* name)
	{
		const CommandLineParser::Argument argument = arguments.getArgument(name);	// a copy: keep it alive while reading
		QStringList parts;
		if (arguments.hasArgument(name))
			for (const std::string& part : argument.getValues())
				parts.append(QString::fromStdString(part));
		return parts.join(',');
	}

	using Clock = std::chrono::steady_clock;

	double msSince(Clock::time_point start)
	{
		return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
	}

	const char* const kUsage =
		"Usage: CircuitSimCli --project <file or :/resource> [--stimuli <file>] [--time <s>] [--signals <a,b,...>] [--trace <file.csv>]\n"
		"                     [--export-timing <file.svg | file.png>] [--profile <out.prof>]\n"
		"       CircuitSimCli --project <file> --export-report (bom | wireList | all) <file.csv | file.xlsx>\n"
		"       CircuitSimCli --project <file> [--export-pdf <file.pdf>] [--export-svg <file.svg>] [--export-png <file.png>] [--reports | --no-reports]\n"
		"       CircuitSimCli [--project <file>] --script <file.js> [--allow-files] [--timeout <s>]\n"
		"       CircuitSimCli [--project <file>] --test (<file.test.js> | <embedded test name> | all) [--timeout <s>]\n"
		"       CircuitSimCli --grade <test.js> --submissions (<folder> | <pattern>) --report <file.xlsx | file.csv> [--report-checks <file.csv>]\n"
		"                     [--timeout <s>] [--isolate]\n"
		"       CircuitSimCli --bench (--project <file> | --generate <rungs> | --generate-nested <depth>x<fanout> | --generate-logic <chains>) [--steps <n>] [--profile <out.prof>]\n"
		"       CircuitSimCli --bench-render (--project <file> | --generate <rungs> [--instance | --doc] | --generate-logic <chains>) [--frames <n>] [--image <png>] [--no-layer-cache] [--plain-paint] [--scope <lanes>] [--profile <out.prof>]\n"
		"       CircuitSimCli --bench-edit --generate <rungs> [--repeat <n>] [--profile <out.prof>]\n"
		"       CircuitSimCli --bench-doc (--project <file> | --generate <rungs>) [--repeat <n>] [--profile <out.prof>]\n"
		"       (--bench --generate <rungs> --doc: the ladder as a documented project)\n"
		"       (--bench --generate-logic <chains>: that many chains of 10 logic gates fed by one clock, idle and toggling;\n"
		"        --bench-render --generate-logic <chains>: the sheet of them with the clock toggling every 2 ms, T-201)\n"
		"       CircuitSimCli --version | --help\n"
		"  --trace <file.csv>: the recorded values of the --signals over the whole run, a row at every change (time column,\n"
		"  one column per signal, decimal point); potentials (Q1.13) and pin currents (Q1.13.i) are recorded on request.\n"
		"  --export-timing <file.svg | file.png>: the timing diagram of the --signals over the whole run, one lane per signal\n"
		"  (booleans and choices as bars, numbers as lines), written after the run.\n"
		"  --scope <lanes> (--bench-render): the animated frames also draw a timing diagram of that many lanes, as the Scope\n"
		"  panel does (follow-live, 10 s window), and their frame times include it.\n"
		"  --plain-paint (--bench-render): grid dots filled one by one and texts laid out on every draw, as before I-039.\n"
		"  --script <file.js>: runs the script against a private copy of the project (the project file is never changed;\n"
		"  without --project a new empty project); edit.place also takes parts of the standard library by name or id;\n"
		"  every command is a method named by its id with one object argument, e.g.\n"
		"  sim.input({target: \"S1.switchManual\", value: true}). Prints the script's log and `result pass | fail`.\n"
		"  --allow-files: the script may write files (file.save*, file.export*, report.export, trace.export*,\n"
		"  sim.saveRecording, library.export). --timeout <s>: wall time limit of the script, default 60, 0 = none.\n"
		"  --test: runs a scenario test against a private copy of the project, with test.expect, test.check, press, wait,\n"
		"  waitUntil, ... (files group off): a .test.js file, a test embedded in the project by name, or all embedded tests.\n"
		"  Prints one line per result (expect ...: pass | FAIL got ...), `points <got>/<max>` and `result pass | fail`.\n"
		"  --grade: runs the test script against every submission (the .csim files of a folder, or a pattern such as\n"
		"  hand-in/*.csim), each on its own, and writes the report: .xlsx with the sheets Summary and Checks, .csv the\n"
		"  summary (--report-checks <file.csv>: the checks table). A file that does not open, a script error or the\n"
		"  --timeout scores 0 with the reason. Prints `grade <file> <points>/<max> <pass | fail | error>` per submission\n"
		"  and `graded <n> submissions <report>`. --isolate: each submission in a child process (a crash scores 0).\n";

	// Median, min and max of `values` (sorted in place) as "median (min - max)" with two decimals.
	QString spread(std::vector<double>& values)
	{
		if (values.empty())
			return QStringLiteral("-");
		std::sort(values.begin(), values.end());
		return QStringLiteral("%1 (%2 - %3)")
			.arg(values[values.size() / 2], 0, 'f', 3)
			.arg(values.front(), 0, 'f', 3)
			.arg(values.back(), 0, 'f', 3);
	}

	// Compile, construct, cold solve, idle steps (nothing dirty) and toggle steps (S1 flips every step, so every
	// step solves). steady_clock summary on stdout; the easy_profiler capture has the per-block detail. `prefix`: the
	// notation of the block holding S1 and K1 ("A1/A1/" nested, T-089).
	int bench(const Project& project, const QString& name, int steps, QTextStream& out, const QString& prefix = {})
	{
		Clock::time_point start = Clock::now();
		const CompileResult compiled = compile(project, project.root);
		const double compileMs = msSince(start);
		if (!compiled.model)
		{
			for (const Diagnostic& diagnostic : compiled.diagnostics)
				out << diagnosticLine(diagnostic) << '\n';
			return 1;
		}
		const SignalLookup button = signalFromText(project, project.root, prefix + QStringLiteral("S1.switchManual"));
		if (!button.ok())
		{
			out << diagnosticLine(button.diagnostics.front()) << '\n';
			return 1;
		}
		Stimulus toggle;
		toggle.target = button.ref.path;
		toggle.target.push_back(button.ref.instance);
		toggle.action = button.ref.name;
		toggle.kind = Stimulus::Kind::ToggleInput;

		start = Clock::now();
		Simulation simulation(compiled.model);
		const double constructMs = msSince(start);
		start = Clock::now();
		simulation.step();	// dirty from construction: the cold solve
		const double firstStepMs = msSince(start);
		simulation.advance(0.05);	// settle (coil delays), then publish for the counts

		int solves = simulation.solveCount();
		start = Clock::now();
		for (int k = 0; k < steps; ++k)
			simulation.step();
		const double idleUs = 1000 * msSince(start) / steps;
		const int idleSolves = simulation.solveCount() - solves;

		solves = simulation.solveCount();
		start = Clock::now();
		for (int k = 0; k < steps; ++k)
		{
			toggle.time = simulation.time();
			simulation.post(toggle);
			simulation.step();
		}
		const double toggleMs = msSince(start) / steps;
		const int toggleSolves = simulation.solveCount() - solves;

		// Sanity check of the circuit: S1 held for 50 ms latches K1.
		Simulation check(compiled.model);
		toggle.time = 0;
		check.post(toggle);
		check.advance(0.05);
		const std::optional<SignalValue> latched = check.frame()->value(project, project.root, prefix + QStringLiteral("K1.output"));

		const std::shared_ptr<const Frame> frame = simulation.frame();
		const RuntimeModel& model = *compiled.model;
		out << "circuit " << name << '\n'
			<< "  components " << model.components.size() << ", nodes " << model.nodes.size() << ", solver nodes "
			<< frame->electrical->solverNodes << ", segments " << model.segments.size() << ", elements "
			<< frame->electrical->currents.size() << ", compile findings " << compiled.diagnostics.size() << '\n'
			<< "  check          " << prefix << "K1.output after " << prefix << "S1 " << (latched ? valueText(*latched) : QStringLiteral("nothing")) << '\n'
			<< "  compile        " << compileMs << " ms\n"
			<< "  construct      " << constructMs << " ms\n"
			<< "  first step     " << firstStepMs << " ms (cold solve)\n"
			<< "  idle step      " << idleUs << " us avg over " << steps << " steps, " << idleSolves << " solves\n"
			<< "  toggle step    " << toggleMs << " ms avg over " << steps << " steps, " << toggleSolves << " solves\n";
		out.flush();
		return 0;
	}

	// Logic engine cost (T-197): `chains` gate chains (Bench::generateLogic). Idle: the clock's period is far beyond the
	// run, so only the clock is evaluated and no net changes; toggling: a 2 ms period at the 1 ms step, so every step
	// flips the clock and the edge runs through every chain (kGatesPerChain delta cycles). Check: the end of chain 1
	// (U10.OUT) follows the clock, so it differs between two consecutive toggling steps.
	int benchLogic(int chains, int steps, QTextStream& out)
	{
		Project idle;
		Project toggling;
		generateLogic(chains, 1e6, idle);
		generateLogic(chains, 0.002, toggling);

		Clock::time_point start = Clock::now();
		const CompileResult compiled = compile(idle, idle.root);
		const double compileMs = msSince(start);
		const CompileResult compiledToggling = compile(toggling, toggling.root);
		if (!compiled.model || !compiledToggling.model)
		{
			for (const Diagnostic& diagnostic : compiled.diagnostics)
				out << diagnosticLine(diagnostic) << '\n';
			return 1;
		}
		start = Clock::now();
		Simulation simulation(compiled.model);
		const double constructMs = msSince(start);
		start = Clock::now();
		simulation.step();	// every logic part evaluated once: the first settle
		const double firstStepMs = msSince(start);
		simulation.step();
		start = Clock::now();
		for (int k = 0; k < steps; ++k)
			simulation.step();
		const double idleUs = 1000 * msSince(start) / steps;

		Simulation flipping(compiledToggling.model);
		flipping.step();
		flipping.step();
		start = Clock::now();
		for (int k = 0; k < steps; ++k)
			flipping.step();
		const double toggleUs = 1000 * msSince(start) / steps;
		const QString end = QStringLiteral("U%1.OUT").arg(kGatesPerChain);
		flipping.advance(0);	// publishes the frame
		const std::optional<SignalValue> before = flipping.frame()->value(toggling, toggling.root, end);
		flipping.advance(0.001);
		const std::optional<SignalValue> after = flipping.frame()->value(toggling, toggling.root, end);

		const RuntimeModel& model = *compiled.model;
		out << "circuit logic " << chains << " chains x " << kGatesPerChain << " gates\n"
			<< "  components " << model.components.size() << ", logic nets " << model.logicNets.size() << ", compile findings "
			<< compiled.diagnostics.size() << ", runtime conditions " << flipping.frame()->active.size() << '\n'
			<< "  check          " << end << " " << (before ? valueText(*before) : QStringLiteral("nothing")) << " then "
			<< (after ? valueText(*after) : QStringLiteral("nothing")) << (before && after && *before != *after ? " (follows the clock)" : " (STUCK)") << '\n'
			<< "  compile        " << compileMs << " ms\n"
			<< "  construct      " << constructMs << " ms\n"
			<< "  first step     " << firstStepMs << " ms (first settle)\n"
			<< "  idle step      " << idleUs << " us avg over " << steps << " steps\n"
			<< "  toggling step  " << toggleUs << " us avg over " << steps << " steps\n";
		out.flush();
		return 0;
	}

	// The part of the sheet a frame shows: the grid point at the image's top-left and the zoom (1 = 20 px per grid).
	struct View
	{
		QPointF origin;
		double zoom = 1;
	};

	// Draws the root sheet into a 1920x1080 image as a sheet view would (T-030): fit view, a 100-frame pan,
	// zoom 25/100/300 %, first frames after a scroll (8 px per frame at fit) and after a wheel zoom (I-024), and animated
	// frames from a running simulation (all start buttons pressed, one 1 ms step per frame, the step not timed;
	// current-flow dots on, T-049), still, scrolling and zooming. Configured as SheetView::paintEvent (T-059): the library's
	// symbols, animation values kept in an AnimationState (updated per frame outside the timed paint, as
	// SheetView::setFrame; its time is reported apart), grid and texts switched at the view's zoom thresholds (T-032).
	// steady_clock ms per frame (painter begin to end) on stdout; the easy_profiler capture splits it per layer, under
	// one block per scenario. `imagePath` (optional) receives the last frame. With a `generated.path` (--instance, T-089)
	// it draws the block's sheet as the view of that instance (its frame values and animation), the start buttons of
	// both Panel instances pressed. Layers 1 to 3 come from a StaticLayerCache as in the view (T-122); `layerCache` false
	// (--no-layer-cache) draws every frame whole, as before T-122. `scopeLanes` > 0 (--scope, T-173): every animated frame
	// also draws the timing diagram of that many lanes (K1.output, K2.output, ...; else the first signals) into a
	// 1920-px-wide image, as the Scope panel's follow-live 10 s window; the frame time is the sheet plus the scope.
	int benchRender(const Project& project, const Generated& generated, const QString& name, int rungs, int frames, const QString& imagePath,
					bool layerCache, int scopeLanes, QTextStream& out)
	{
		constexpr int kWidth = 1920;
		constexpr int kHeight = 1080;
		constexpr double kPixelsPerGrid = 20;
		const Definition& block = *project.definition(generated.view);
		const Id sheetId = generated.sheet;
		const Sheet& sheet = *block.sheet(sheetId);

		QRectF bounds = contentBounds(project, block, sheetId);
		bounds.adjust(-2, -2, 2, 2);

		Clock::time_point start = Clock::now();
		const CompileResult compiled = compile(project, project.root);
		if (!compiled.model)
		{
			for (const Diagnostic& diagnostic : compiled.diagnostics)
				out << diagnosticLine(diagnostic) << '\n';
			return 1;
		}
		Simulation simulation(compiled.model);
		const QStringList prefixes = generated.path.empty() ? QStringList{ QString() } : QStringList{ QStringLiteral("A1/"), QStringLiteral("A2/") };
		for (const QString& prefix : prefixes)
			for (int k = 1; k <= rungs; ++k)
			{
				const SignalLookup button = signalFromText(project, project.root, prefix + QStringLiteral("S%1.switchManual").arg(k));
				if (!button.ok())
					continue;
				Stimulus press;
				press.target = button.ref.path;
				press.target.push_back(button.ref.instance);
				press.action = button.ref.name;
				press.kind = Stimulus::Kind::ToggleInput;
				simulation.post(press);
			}
		simulation.advance(0.05);	// the presses latch the coils
		const double simulationMs = msSince(start);

		QImage image(kWidth, kHeight, QImage::Format_ARGB32_Premultiplied);	// the raster backing store's format
		SheetRenderer renderer(project, block, sheetId, Theme::get(Theme::Kind::Dark));
		renderer.setFlowVisible(true);	// as the sheet view while simulating (T-049); without a frame it draws nothing
		AnimationState animation;
		StaticLayerCache staticLayers;
		const auto draw = [&](const View& view, const Frame* frame)
		{
			const double scale = kPixelsPerGrid * view.zoom;
			renderer.setFrame(frame, generated.path);
			renderer.setAnimation(frame ? &animation : nullptr);
			renderer.setGridVisible(view.zoom >= SheetView::kGridMinZoom);
			renderer.setTextsVisible(view.zoom >= SheetView::kTextMinZoom);
			const Clock::time_point begin = Clock::now();
			QPainter painter(&image);
			painter.scale(scale, scale);
			painter.translate(-view.origin);
			const QRectF visible(view.origin, QSizeF(kWidth / scale, kHeight / scale));
			if (layerCache)
				staticLayers.paint(painter, renderer, visible);
			else
				renderer.paint(painter, visible);
			painter.end();
			return msSince(begin);
		};
		// The Scope panel's share of a frame (T-173): the lanes' renderer from the frame, painted into its image.
		std::vector<SignalRef> scopeRefs;
		std::vector<QString> scopeNames;
		for (int k = 1; int(scopeRefs.size()) < scopeLanes && k <= std::max(rungs, scopeLanes); ++k)
			if (const SignalLookup lookup = signalFromText(project, project.root, QStringLiteral("K%1.output").arg(k)); lookup.ok())
			{
				scopeRefs.push_back(lookup.ref);
				scopeNames.push_back(QStringLiteral("K%1.output").arg(k));
			}
		for (std::size_t k = 0; int(scopeRefs.size()) < scopeLanes && k < compiled.model->signalTable.size(); ++k)
		{
			scopeRefs.push_back(compiled.model->signalTable[k]);
			scopeNames.push_back(QStringLiteral("signal %1").arg(k));
		}
		constexpr double kScopeWindow = 10.0;	// s, follow-live
		QImage scopeImage;
		const auto drawScope = [&](const Frame& frame)
		{
			const Clock::time_point begin = Clock::now();
			std::vector<TimingLane> lanes;
			for (std::size_t k = 0; k < scopeRefs.size(); ++k)
				lanes.push_back(timingLane(frame, scopeRefs[k], scopeNames[k]));
			const TraceRenderer scope(std::move(lanes), Theme::Kind::Dark);
			if (scopeImage.isNull())
				scopeImage = QImage(kWidth, scope.preferredHeight(), QImage::Format_ARGB32_Premultiplied);
			TimingView shown;
			shown.end = frame.time;
			shown.to = std::max(kScopeWindow, frame.time);
			shown.from = shown.to - kScopeWindow;
			QPainter painter(&scopeImage);
			scope.paint(painter, QSizeF(scopeImage.size()), shown);
			painter.end();
			return msSince(begin);
		};
		const auto centred = [&](double zoom)
		{
			const double scale = kPixelsPerGrid * zoom;
			return View{ bounds.center() - QPointF(kWidth / scale / 2, kHeight / scale / 2), zoom };
		};
		const double fitZoom = std::clamp(std::min(kWidth / bounds.width(), kHeight / bounds.height()) / kPixelsPerGrid,
										  SheetView::kMinFitZoom, SheetView::kMaxZoom);	// as SheetView::fit

		out << "render " << name << (generated.path.empty() ? "" : ", view of instance A1") << ", " << sheet.instances().size() << " parts, " << sheet.wires().size() << " wires, "
			<< kWidth << "x" << kHeight << ", fit zoom " << 100 * fitZoom << " %\n"
			<< "  simulation setup " << simulationMs << " ms (not part of the frames)\n";
		draw(centred(1), nullptr);	// warm-up: fonts and glyph caches

		// `firstVisits` > 1 (I-039): frames 1 to firstVisits - 1 (each at a scale not drawn before; frame 0 is at the fit
		// zoom drawn by the scenarios before) are also given apart from the later ones (scales drawn before).
		const auto scenario = [&](const char* label, int count, bool animated, const std::function<View(int)>& viewOf, int firstVisits = 0)
		{
			CS_GENERAL_PROFILING_BLOCK(label, CS_COLOR_STAGE_1);
			std::vector<double> ms;
			double updateMs = 0;
			double scopeMs = 0;
			double scopeMax = 0;
			for (int k = 0; k < count; ++k)
			{
				std::shared_ptr<const Frame> frame;
				if (animated)
				{
					simulation.advance(Simulation::defaultStep);
					frame = simulation.frame();
					const Clock::time_point begin = Clock::now();
					animation.update(project, block, generated.path, *frame);
					updateMs += msSince(begin);
				}
				ms.push_back(draw(viewOf(k), frame.get()));
				if (frame && !scopeRefs.empty())
				{
					const double scope = drawScope(*frame);
					scopeMs += scope;
					scopeMax = std::max(scopeMax, scope);
					ms.back() += scope;
				}
			}
			const auto medianMax = [](std::vector<double> values)
			{
				std::sort(values.begin(), values.end());
				return QStringLiteral("median %1, max %2").arg(values[values.size() / 2], 0, 'f', 2).arg(values.back(), 0, 'f', 2);
			};
			QString visits;
			if (firstVisits > 1 && firstVisits < count)
				visits = QStringLiteral(", first visit of a scale %1, scale seen before %2")
							 .arg(medianMax({ ms.begin() + 1, ms.begin() + firstVisits }), medianMax({ ms.begin() + firstVisits, ms.end() }));
			std::sort(ms.begin(), ms.end());
			double sum = 0;
			for (double value : ms)
				sum += value;
			out << "  " << QString::fromLatin1(label).leftJustified(16) << QString::number(sum / count, 'f', 2).rightJustified(8)
				<< " ms/frame avg, median " << QString::number(ms[ms.size() / 2], 'f', 2) << ", max "
				<< QString::number(ms.back(), 'f', 2) << " (" << count << " frames)" << visits;
			if (animated)
				out << ", animation update " << QString::number(updateMs / count, 'f', 2) << " ms/frame avg";
			if (animated && !scopeRefs.empty())
				out << ", scope (" << scopeRefs.size() << " lanes, in the frame times) " << QString::number(scopeMs / count, 'f', 2) << " ms/frame avg, max "
					<< QString::number(scopeMax, 'f', 2);
			out << '\n';
			out.flush();
		};
		scenario("fit", frames, false, [&](int) { return centred(fitZoom); });
		scenario("pan 100%", 100, false, [&](int k)
				 {
					 View view = centred(1);
					 view.origin.setX(bounds.left() + 0.4 * k);	// 8 px per frame from the left edge
					 return view;
				 });
		// First frames after a scroll or a zoom (I-024): each frame scrolls 8 px at fit zoom, or zooms a wheel notch from
		// fit up to 7 notches in, then back to fit.
		const auto panFit = [&](int k)
		{
			View view = centred(fitZoom);
			view.origin.setX(view.origin.x() + 8.0 * k / (kPixelsPerGrid * fitZoom));
			return view;
		};
		const auto zoomWheel = [&](int k) { return centred(fitZoom * std::pow(SheetView::kWheelFactor, k % 8)); };
		scenario("pan fit", 100, false, panFit);
		scenario("zoom wheel", frames, false, zoomWheel, 8);
		// The first frame of a wheel notch in after the view was idle (I-039), at scales drawn nowhere else (each variant
		// its own factor): "zoom idle" without a prebuild; "idle warm" after the glyph warm-up of both next wheel scales in
		// kWarmBands bands (the mouse moved, so the prebuilt image does not fit); "idle prebuilt" after the warm-up and
		// the prebuilt static image of both next scales, taken by the frame (the mouse stayed). The slices are what the
		// sheet view runs per event loop pass while idle; their worst time is how long an input event may wait.
		const auto zoomIdle = [&](const char* label, double factor, int mode)
		{
			constexpr int kSteps = 8;
			constexpr int kWarmBands = 6;
			std::vector<double> ms;
			std::vector<double> slices;
			StaticLayerCache prebuilt[2];
			const auto transformOf = [&](const View& view)
			{
				const double scale = kPixelsPerGrid * view.zoom;
				QTransform transform;
				transform.scale(scale, scale);
				transform.translate(-view.origin.x(), -view.origin.y());
				return transform;
			};
			const auto configure = [&](const View& view)
			{
				renderer.setFrame(nullptr, generated.path);
				renderer.setAnimation(nullptr);
				renderer.setGridVisible(view.zoom >= SheetView::kGridMinZoom);
				renderer.setTextsVisible(view.zoom >= SheetView::kTextMinZoom);
			};
			for (int k = 0; k < kSteps; ++k)
			{
				const double zoom = fitZoom * factor * std::pow(SheetView::kWheelFactor, k);
				draw(centred(zoom), nullptr);
				if (mode > 0)
				{
					int slot = 0;
					for (const double next : { zoom * std::pow(SheetView::kWheelFactor, 1.0), zoom * std::pow(SheetView::kWheelFactor, -1.0) })
					{
						const View view = centred(next);
						configure(view);
						for (int band = 0; band < kWarmBands; ++band)
						{
							const Clock::time_point begin = Clock::now();
							warmGlyphs(renderer, transformOf(view), image.size(), 1, band, kWarmBands);
							slices.push_back(msSince(begin));
						}
						if (mode > 1)
						{
							const Clock::time_point begin = Clock::now();
							prebuilt[slot].prepare(renderer, transformOf(view), image.size(), 1);
							slices.push_back(msSince(begin));
						}
						++slot;
					}
				}
				const View view = centred(zoom * std::pow(SheetView::kWheelFactor, 1.0));
				const Clock::time_point begin = Clock::now();
				if (mode > 1)
				{
					configure(view);
					for (StaticLayerCache& cache : prebuilt)
						if (cache.matches(renderer, transformOf(view), image.size(), 1))
						{
							staticLayers.adopt(cache);
							break;
						}
				}
				const double adoptMs = msSince(begin);
				ms.push_back(adoptMs + draw(view, nullptr));
			}
			std::sort(ms.begin(), ms.end());
			std::sort(slices.begin(), slices.end());
			out << "  " << QString::fromLatin1(label).leftJustified(16) << " first frame after idle: median " << QString::number(ms[ms.size() / 2], 'f', 2)
				<< ", max " << QString::number(ms.back(), 'f', 2) << " (" << kSteps << " frames)";
			if (!slices.empty())
				out << ", idle slices median " << QString::number(slices[slices.size() / 2], 'f', 2) << ", max " << QString::number(slices.back(), 'f', 2)
					<< " (" << slices.size() << ")";
			out << '\n';
			out.flush();
		};
		zoomIdle("zoom idle", 1.013, 0);
		zoomIdle("idle warm", 1.029, 1);
		zoomIdle("idle prebuilt", 1.047, 2);
		scenario("zoom 25%", frames, false, [&](int) { return centred(0.25); });
		scenario("zoom 100%", frames, false, [&](int) { return centred(1); });
		scenario("zoom 300%", frames, false, [&](int) { return centred(3); });
		scenario("animated fit", frames, true, [&](int) { return centred(fitZoom); });
		scenario("animated 100%", frames, true, [&](int) { return centred(1); });
		scenario("animated pan", 100, true, panFit);
		scenario("animated zoom", frames, true, zoomWheel, 0);
		if (!imagePath.isEmpty() && !image.save(imagePath))
			out << "could not save " << imagePath << '\n';
		return 0;
	}

	// Edit-side costs on the generated ladder plus a bus section of 10 fan-out pairs (T-089). ms per call as median
	// (min - max) over `repeat` runs:
	//   busNets cold: after a new stamp of the block, so computed again (T-081); warm: the cache hit each frame pays;
	//   block.fromSelection on the first half of the rungs, split into the transaction's snapshot of the block (its first
	//   edit()), the operation itself (edit/BlockOperations.h) and the commit (before/after pairs, port placements).
	int benchEdit(Project project, const Generated& generated, const QString& name, int repeat, QTextStream& out)
	{
		addBusSection(project, generated, 10);
		Definition& block = *project.definition(generated.view);
		const Sheet& sheet = *block.sheet(generated.sheet);
		std::vector<double> cold;
		std::vector<double> warm;
		std::size_t busWires = 0;
		for (int k = 0; k < repeat; ++k)
		{
			block.renewStamp();
			Clock::time_point start = Clock::now();
			busWires = busNets(project, block)->wires.size();
			cold.push_back(msSince(start));
			start = Clock::now();
			busNets(project, block);
			warm.push_back(msSince(start));
		}
		out << "edit " << name << ", " << sheet.instances().size() << " parts, " << sheet.wires().size() << " wires, " << busWires << " bus wires\n"
			<< "  busNets cold        " << spread(cold) << " ms\n"
			<< "  busNets warm        " << spread(warm) << " ms\n";

		// The selection: instances and wires of the rungs 1 .. rungs / 2 (every point at x 8 .. and above the bus section).
		const int right = 8 + 10 * std::max(1, generated.rungs / 2);
		const auto inside = [right](const QPoint& point) { return point.x() >= 8 && point.x() < right && point.y() <= 20; };
		std::vector<Id> selection;
		for (const Instance& instance : sheet.instances())
			if (inside(instance.position))
				selection.push_back(instance.id());
		for (const Wire& wire : sheet.wires())
			if (std::all_of(wire.points.begin(), wire.points.end(), inside))
				selection.push_back(wire.id());
		std::vector<Project> libraries(1);
		Diagnostic error;
		if (!loadProject(QStringLiteral(":/library/electrical-basics.csim"), libraries.front(), error))
		{
			out << diagnosticLine(error) << '\n';
			return 1;
		}
		std::vector<double> snapshot;
		std::vector<double> operation;
		std::vector<double> commit;
		for (int k = 0; k < repeat; ++k)
		{
			Project copy = project;
			Transaction transaction(copy, QStringLiteral("bench"));
			Clock::time_point start = Clock::now();
			transaction.edit(generated.view);
			snapshot.push_back(msSince(start));
			start = Clock::now();
			const Id created = createBlockFromSelection(transaction, generated.view, selection, QStringLiteral("Bench"), libraries);
			operation.push_back(msSince(start));
			if (created == 0)
			{
				out << "block.fromSelection refused: " << (transaction.refusal() ? diagnosticLine(*transaction.refusal()) : QStringLiteral("no reason")) << '\n';
				return 1;
			}
			start = Clock::now();
			const CommitResult result = transaction.commit();
			commit.push_back(msSince(start));
			if (!result.errors.empty())
			{
				out << "commit failed: " << diagnosticLine(result.errors.front()) << '\n';
				return 1;
			}
		}
		std::vector<double> total;
		for (std::size_t k = 0; k < snapshot.size(); ++k)
			total.push_back(snapshot[k] + operation[k] + commit[k]);
		out << "  fromSelection      " << selection.size() << " elements selected\n"
			<< "    snapshot         " << spread(snapshot) << " ms\n"
			<< "    operation        " << spread(operation) << " ms\n"
			<< "    commit           " << spread(commit) << " ms\n"
			<< "    total            " << spread(total) << " ms (" << repeat << " runs)\n";
		out.flush();
		return 0;
	}

	// Documentation costs (T-122) as median (min - max) over `repeat` runs: crossReferences() of the view's block cold
	// (after a new stamp, so computed again) and warm (the cache hit a frame pays), query.bom, and file.exportPdf of the
	// whole document (sheets and report pages) into a temporary file that is removed again.
	int benchDoc(const Project& project, const Generated& generated, const QString& name, int repeat, QTextStream& out)
	{
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		context.project = project;
		context.block = generated.view;
		context.sheet = generated.sheet;
		Definition& block = *context.project.definition(generated.view);
		std::vector<double> cold;
		std::vector<double> warm;
		std::vector<double> bom;
		std::vector<double> pdf;
		std::size_t devices = 0;
		int rows = 0;
		int pages = 0;
		const QString file = QDir::temp().filePath(QStringLiteral("CircuitSimCli-bench-%1.pdf").arg(QCoreApplication::applicationPid()));
		for (int k = 0; k < repeat; ++k)
		{
			block.renewStamp();
			Clock::time_point start = Clock::now();
			devices = crossReferences(context.project, block)->devices.size();
			cold.push_back(msSince(start));
			start = Clock::now();
			crossReferences(context.project, block);
			warm.push_back(msSince(start));
			start = Clock::now();
			const CommandResult listed = registry.run(QStringLiteral("query.bom"), context, {});
			bom.push_back(msSince(start));
			rows = int(listed.data.toList().size());
			start = Clock::now();
			const CommandResult exported = registry.run(QStringLiteral("file.exportPdf"), context, { { QStringLiteral("file"), file }, { QStringLiteral("scope"), QStringLiteral("all") } });
			pdf.push_back(msSince(start));
			if (!listed.ok || !exported.ok)
			{
				for (const Diagnostic& diagnostic : listed.ok ? exported.diagnostics : listed.diagnostics)
					out << diagnosticLine(diagnostic) << '\n';
				QFile::remove(file);
				return 1;
			}
			pages = exported.data.toMap().value(QStringLiteral("pages")).toInt();
		}
		QFile::remove(file);
		out << "doc " << name << ", " << block.sheets().size() << " sheets, " << devices << " cross-referenced devices\n"
			<< "  crossReferences cold " << spread(cold) << " ms\n"
			<< "  crossReferences warm " << spread(warm) << " ms\n"
			<< "  query.bom            " << spread(bom) << " ms (" << rows << " rows)\n"
			<< "  file.exportPdf       " << spread(pdf) << " ms (" << pages << " pages, " << repeat << " runs)\n";
		out.flush();
		return 0;
	}

	// "3x4" -> {3, 4}; {0, 0} when it is not <depth>x<fanout> with both at least 1.
	std::pair<int, int> depthAndFanout(const QString& text)
	{
		const QStringList parts = text.split(QLatin1Char('x'));
		const int depth = parts.size() == 2 ? parts[0].toInt() : 0;
		const int fanout = parts.size() == 2 ? parts[1].toInt() : 0;
		return depth >= 1 && fanout >= 1 ? std::make_pair(depth, fanout) : std::make_pair(0, 0);
	}
}

int main(int argc, char* argv[])
{
	CommandLineParser::Argument::setValueListSeparator(",");
	CommandLineParser::ArgumentList arguments;
	arguments.parse(argc, argv);
	// Text drawn into a QImage (or a PDF, an SVG) needs a QGuiApplication; the default platform (qwindows) opens no window.
	const bool renderRun = arguments.hasArgument("bench-render");
	const bool docRun = arguments.hasArgument("bench-doc");	// exports a PDF
	const bool pageExportRun = arguments.hasArgument("export-pdf") || arguments.hasArgument("export-svg") || arguments.hasArgument("export-png")
							   || arguments.hasArgument("export-timing")
							   || (arguments.hasArgument("script") && arguments.hasArgument("allow-files"));	// a script may export pages
	const std::unique_ptr<QCoreApplication> app = renderRun || docRun || pageExportRun ? std::make_unique<QGuiApplication>(argc, argv)
																			 : std::make_unique<QCoreApplication>(argc, argv);
	CircuitSimulator::initResources();

	if (arguments.hasArgument("help"))
	{
		std::cout << kUsage;
		return 0;
	}
	if (arguments.hasArgument("version"))
	{
		std::cout << CircuitSimulator::LibraryInfo::name << " " << CircuitSimulator::LibraryInfo::versionText() << "\n";
		return 0;
	}

	CircuitSimulator::CliOptions options;
	options.project = value(arguments, "project");
	options.stimuli = value(arguments, "stimuli");
	options.time = value(arguments, "time").toDouble();
	const QString watch = value(arguments, "signals");
	if (!watch.isEmpty())
		options.watch = watch.split(',');
	options.trace = value(arguments, "trace");
	options.exportTiming = value(arguments, "export-timing");	// T-173
	// --export-report <kind> <file> takes two values; the parser keeps one per argument, so they are read here (T-105).
	const QStringList words = QCoreApplication::arguments();
	const qsizetype report = words.indexOf(QStringLiteral("--export-report"));
	if (report >= 0)
	{
		if (report + 2 >= words.size())
		{
			std::cerr << "--export-report needs <kind> <file>\n";
			return 1;
		}
		options.reportKind = words.at(report + 1);
		options.reportFile = words.at(report + 2);
	}
	// Page export (T-110): the whole document as PDF, SVG or PNG (one file per page when there are several).
	options.exportPdf = value(arguments, "export-pdf");
	options.exportSvg = value(arguments, "export-svg");
	options.exportPng = value(arguments, "export-png");
	options.reports = !arguments.hasArgument("no-reports");	// T-112: the BOM and wire list pages by default (--reports states it)
	options.script = value(arguments, "script");	// T-202
	options.allowFiles = arguments.hasArgument("allow-files");
	options.test = value(arguments, "test");	// T-203
	if (arguments.hasArgument("timeout"))
		options.timeoutMs = int(std::max(0.0, value(arguments, "timeout").toDouble()) * 1000.0);
	options.grade = value(arguments, "grade");	// T-205
	options.submissions = value(arguments, "submissions");
	options.report = value(arguments, "report");
	options.reportChecks = value(arguments, "report-checks");
	options.isolate = arguments.hasArgument("isolate");
	options.gradeChild = value(arguments, "grade-child");	// internal: the child of --isolate
	if (!options.grade.isEmpty() && options.gradeChild.isEmpty() && (options.submissions.isEmpty() || options.report.isEmpty()))
	{
		std::cerr << kUsage;
		return 1;
	}
	const int rungs = value(arguments, "generate").toInt();
	const auto [depth, fanout] = depthAndFanout(value(arguments, "generate-nested"));
	const bool benchRun = arguments.hasArgument("bench");
	const bool editRun = arguments.hasArgument("bench-edit");
	const int logicChains = value(arguments, "generate-logic").toInt();	// T-197
	const bool generatedRun = (benchRun && (rungs > 0 || depth > 0 || logicChains > 0)) || ((renderRun || editRun || docRun) && rungs > 0) || (renderRun && logicChains > 0);
	if (options.project.isEmpty() && !generatedRun && options.script.isEmpty() && options.test.isEmpty() && options.grade.isEmpty())
	{
		std::cerr << kUsage;
		return 1;
	}

	const QString profile = value(arguments, "profile");
	if (!profile.isEmpty())
		CircuitSimulator::Profiler::start();
	QTextStream out(stdout);
	int exitCode = 0;
	if (benchRun || renderRun || editRun || docRun)
	{
		CircuitSimulator::Project project;
		CircuitSimulator::Diagnostic error;
		CircuitSimulator::Bench::Generated generated;
		const QString steps = value(arguments, "steps");
		const int stepCount = steps.isEmpty() ? 1000 : std::max(1, steps.toInt());
		bool loaded = false;
		QString name = options.project;
		if (benchRun && logicChains > 0)
		{
			loaded = true;
			exitCode = benchLogic(logicChains, stepCount, out);
		}
		else if (benchRun && depth > 0)
		{
			// The hierarchy, then the flat ladder of as many rungs (T-089).
			loaded = CircuitSimulator::Bench::generateNested(depth, fanout, project, error, &generated);
			if (loaded)
			{
				exitCode = bench(project, QStringLiteral("nested %1x%2 (%3 rungs)").arg(depth).arg(fanout).arg(generated.rungs), stepCount, out, generated.prefix);
				CircuitSimulator::Project flat;
				loaded = CircuitSimulator::Bench::generateLadder(generated.rungs, flat, error);
				if (loaded && exitCode == 0)
					exitCode = bench(flat, QStringLiteral("ladder %1").arg(generated.rungs), stepCount, out);
			}
		}
		else
		{
			if (renderRun && logicChains > 0)	// T-201: the logic visuals animating
			{
				CircuitSimulator::Bench::generateLogic(logicChains, 0.002, project, &generated);
				loaded = true;
				name = QStringLiteral("logic %1 gates").arg(generated.rungs);
			}
			else if (rungs > 0 && (docRun || arguments.hasArgument("doc")))
			{
				loaded = CircuitSimulator::Bench::generateDocLadder(rungs, project, error, &generated);
				name = QStringLiteral("documented ladder %1").arg(rungs);
			}
			else if (rungs > 0)
			{
				loaded = CircuitSimulator::Bench::generateLadder(rungs, project, error, renderRun, arguments.hasArgument("instance"), &generated);
				name = QStringLiteral("ladder %1").arg(rungs);
			}
			else if ((loaded = CircuitSimulator::loadProject(options.project, project, error)))
			{
				const CircuitSimulator::Definition* root = project.definition(project.root);
				loaded = root && !root->sheets().empty();
				if (loaded)
					generated = { project.root, root->sheets().front().id(), {}, {}, 0 };
			}
			const QString frames = value(arguments, "frames");
			const QString repeat = value(arguments, "repeat");
			if (loaded && renderRun && arguments.hasArgument("plain-paint"))
			{
				setDirectGridEnabled(false);	// I-039's paths off: compare with the frames before them
				setTextLayoutCacheEnabled(false);
			}
			if (loaded && renderRun)
				exitCode = benchRender(project, generated, name, rungs, frames.isEmpty() ? 50 : std::max(1, frames.toInt()), value(arguments, "image"),
									   !arguments.hasArgument("no-layer-cache"), std::max(0, value(arguments, "scope").toInt()), out);
			else if (loaded && editRun)
				exitCode = benchEdit(project, generated, name, repeat.isEmpty() ? 20 : std::max(1, repeat.toInt()), out);
			else if (loaded && docRun)
				exitCode = benchDoc(project, generated, name, repeat.isEmpty() ? 7 : std::max(1, repeat.toInt()), out);
			else if (loaded)
				exitCode = bench(project, name, stepCount, out);
		}
		if (!loaded)
		{
			out << CircuitSimulator::diagnosticLine(error) << '\n';
			exitCode = 1;
		}
	}
	else
		exitCode = CircuitSimulator::runCli(options, out);
	if (!profile.isEmpty())
		CircuitSimulator::Profiler::stop(profile.toLocal8Bit().constData());
	return exitCode;
}

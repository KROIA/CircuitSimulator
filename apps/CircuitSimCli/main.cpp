// @file main.cpp
// @brief CircuitSimCli: command-line front end of the library (runs without a window). Parses the arguments and
// hands them to runCli, which works through registry commands only. `--bench` measures compile, solve and step
// times instead (T-021), `--bench-render` frame times of the sheet renderer (T-030); `--profile` writes an easy_profiler
// capture of any run (profile build only).
#include "CircuitSimulator.h"
#include "CommandLineParser.h"
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QTextStream>
#include <algorithm>
#include <chrono>
#include <functional>
#include <iostream>
#include <memory>

namespace
{
	using namespace CircuitSimulator;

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

	// Id of a library part by its web-app type (as LibraryTestHelpers::stableId).
	QUuid stableId(const char* name)
	{
		static const QUuid space("3ed3a733-e2bd-4102-930a-40a957c35297");
		return QUuid::createUuidV5(space, QString::fromLatin1(name));
	}

	// `rungs` rungs between a 24 V rail (y 4) and a 0 V rail (y 20), fed by G1. Rung k: start button Sk with the
	// self-holding contact of Kk in parallel, coil Kk, and lamp Hk switched by a second contact of Kk.
	// `unlimitedSupply` (--bench-render, T-059) lifts G1's short-circuit limit (50 A) so that every rung stays live:
	// from about 185 rungs the load would trip it and nothing would animate.
	bool generateLadder(int rungs, Project& project, Diagnostic& error, bool unlimitedSupply = false)
	{
		Project library;
		if (!loadProject(QStringLiteral(":/library/electrical-basics.csim"), library, error))
			return false;
		project.root = stableId("bench:ladder");
		Definition root(Definition::Kind::Block, project.root);
		root.name = { { "en", "Ladder" } };
		const Id sheet = root.addSheet("Main");
		std::map<QString, Id> devices;
		const auto part = [&](const char* type, int x, int y, const QString& tag)
		{
			Definition definition = *library.definition(stableId(type));
			if (unlimitedSupply)
				for (ParameterDecl& parameter : definition.parameters)
					if (parameter.key == Keys::kShortCircuitLimit)
						parameter.defaultValue = 1e9;	// read-only: the instance cannot override it
			project.addDefinition(definition);
			Instance instance;
			instance.definition = stableId(type);
			instance.position = QPoint(x, y);
			const Id id = root.addInstance(sheet, instance);
			Id& device = devices[tag];
			if (device == 0)
				device = root.addDevice(tag);
			root.setDevice(id, device);
		};
		const auto wire = [&](int x1, int y1, int x2, int y2) { root.addWire(sheet, { {}, { QPoint(x1, y1), QPoint(x2, y2) } }); };

		const int right = 10 * rungs + 4;	// the lamp column of the last rung
		part("supply", 2, 12, QStringLiteral("G1"));
		wire(2, 10, 2, 4);
		wire(2, 14, 2, 20);
		wire(2, 4, right, 4);
		wire(2, 20, right, 20);
		for (int k = 0; k < rungs; ++k)
		{
			const int x = 8 + 10 * k;
			const QString n = QString::number(k + 1);
			part("pb_no", x, 8, "S" + n);
			part("no", x + 3, 8, "K" + n);
			part("coil", x, 14, "K" + n);
			part("no", x + 6, 8, "K" + n);
			part("lamp", x + 6, 14, "H" + n);
			wire(x, 4, x, 6);
			wire(x + 3, 4, x + 3, 6);
			wire(x, 10, x + 3, 10);
			wire(x, 10, x, 12);
			wire(x, 16, x, 20);
			wire(x + 6, 4, x + 6, 6);
			wire(x + 6, 10, x + 6, 12);
			wire(x + 6, 16, x + 6, 20);
		}
		project.addDefinition(root);
		return true;
	}

	// Compile, construct, cold solve, idle steps (nothing dirty) and toggle steps (S1 flips every step, so every
	// step solves). steady_clock summary on stdout; the easy_profiler capture has the per-block detail.
	int bench(const Project& project, const QString& name, int steps, QTextStream& out)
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
		const SignalLookup button = signalFromText(project, project.root, QStringLiteral("S1.switchManual"));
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
		const std::optional<SignalValue> latched = check.frame()->value(project, project.root, QStringLiteral("K1.output"));

		const std::shared_ptr<const Frame> frame = simulation.frame();
		const RuntimeModel& model = *compiled.model;
		out << "circuit " << name << '\n'
			<< "  components " << model.components.size() << ", nodes " << model.nodes.size() << ", solver nodes "
			<< frame->electrical->nodes.size() << ", segments " << model.segments.size() << ", elements "
			<< frame->electrical->currents.size() << ", compile findings " << compiled.diagnostics.size() << '\n'
			<< "  check          K1.output after S1 " << (latched ? valueText(*latched) : QStringLiteral("nothing")) << '\n'
			<< "  compile        " << compileMs << " ms\n"
			<< "  construct      " << constructMs << " ms\n"
			<< "  first step     " << firstStepMs << " ms (cold solve)\n"
			<< "  idle step      " << idleUs << " us avg over " << steps << " steps, " << idleSolves << " solves\n"
			<< "  toggle step    " << toggleMs << " ms avg over " << steps << " steps, " << toggleSolves << " solves\n";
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
	// zoom 25/100/300 %, and animated frames from a running simulation (all start buttons pressed, one 1 ms step per
	// frame, the step not timed; current-flow dots on, T-049). Configured as SheetView::paintEvent (T-059): the library's
	// symbols, animation values kept in an AnimationState (updated per frame outside the timed paint, as
	// SheetView::setFrame; its time is reported apart), grid and texts switched at the view's zoom thresholds (T-032).
	// steady_clock ms per frame (painter begin to end) on stdout; the easy_profiler capture splits it per layer, under
	// one block per scenario. `imagePath` (optional) receives the last frame.
	int benchRender(const Project& project, const QString& name, int rungs, int frames, const QString& imagePath, QTextStream& out)
	{
		constexpr int kWidth = 1920;
		constexpr int kHeight = 1080;
		constexpr double kPixelsPerGrid = 20;
		const Definition& block = *project.definition(project.root);
		const Id sheetId = block.sheets().front().id();
		const Sheet& sheet = block.sheets().front();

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
		for (int k = 1; k <= rungs; ++k)
		{
			const SignalLookup button = signalFromText(project, project.root, QStringLiteral("S%1.switchManual").arg(k));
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
		const auto draw = [&](const View& view, const Frame* frame)
		{
			const double scale = kPixelsPerGrid * view.zoom;
			renderer.setFrame(frame);
			renderer.setAnimation(frame ? &animation : nullptr);
			renderer.setGridVisible(view.zoom >= SheetView::kGridMinZoom);
			renderer.setTextsVisible(view.zoom >= SheetView::kTextMinZoom);
			const Clock::time_point begin = Clock::now();
			QPainter painter(&image);
			painter.scale(scale, scale);
			painter.translate(-view.origin);
			renderer.paint(painter, QRectF(view.origin, QSizeF(kWidth / scale, kHeight / scale)));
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

		out << "render " << name << ", " << sheet.instances().size() << " parts, " << sheet.wires().size() << " wires, "
			<< kWidth << "x" << kHeight << ", fit zoom " << 100 * fitZoom << " %\n"
			<< "  simulation setup " << simulationMs << " ms (not part of the frames)\n";
		draw(centred(1), nullptr);	// warm-up: fonts and glyph caches

		const auto scenario = [&](const char* label, int count, bool animated, const std::function<View(int)>& viewOf)
		{
			CS_GENERAL_PROFILING_BLOCK(label, CS_COLOR_STAGE_1);
			std::vector<double> ms;
			double updateMs = 0;
			for (int k = 0; k < count; ++k)
			{
				std::shared_ptr<const Frame> frame;
				if (animated)
				{
					simulation.advance(Simulation::defaultStep);
					frame = simulation.frame();
					const Clock::time_point begin = Clock::now();
					animation.update(project, block, {}, *frame);
					updateMs += msSince(begin);
				}
				ms.push_back(draw(viewOf(k), frame.get()));
			}
			std::sort(ms.begin(), ms.end());
			double sum = 0;
			for (double value : ms)
				sum += value;
			out << "  " << QString::fromLatin1(label).leftJustified(16) << QString::number(sum / count, 'f', 2).rightJustified(8)
				<< " ms/frame avg, median " << QString::number(ms[ms.size() / 2], 'f', 2) << ", max "
				<< QString::number(ms.back(), 'f', 2) << " (" << count << " frames)";
			if (animated)
				out << ", animation update " << QString::number(updateMs / count, 'f', 2) << " ms/frame avg";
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
		scenario("zoom 25%", frames, false, [&](int) { return centred(0.25); });
		scenario("zoom 100%", frames, false, [&](int) { return centred(1); });
		scenario("zoom 300%", frames, false, [&](int) { return centred(3); });
		scenario("animated fit", frames, true, [&](int) { return centred(fitZoom); });
		scenario("animated 100%", frames, true, [&](int) { return centred(1); });
		if (!imagePath.isEmpty() && !image.save(imagePath))
			out << "could not save " << imagePath << '\n';
		return 0;
	}
}

int main(int argc, char* argv[])
{
	CommandLineParser::Argument::setValueListSeparator(",");
	CommandLineParser::ArgumentList arguments;
	arguments.parse(argc, argv);
	// Text drawn into a QImage needs a QGuiApplication; the default platform (qwindows) opens no window.
	const bool renderRun = arguments.hasArgument("bench-render");
	const std::unique_ptr<QCoreApplication> app = renderRun ? std::make_unique<QGuiApplication>(argc, argv)
															: std::make_unique<QCoreApplication>(argc, argv);
	CircuitSimulator::initResources();

	if (arguments.hasArgument("version"))
	{
		std::cout << CircuitSimulator::LibraryInfo::name << " " << CircuitSimulator::LibraryInfo::version.toString() << "\n";
		return 0;
	}

	CircuitSimulator::CliOptions options;
	options.project = value(arguments, "project");
	options.stimuli = value(arguments, "stimuli");
	options.time = value(arguments, "time").toDouble();
	const QString watch = value(arguments, "signals");
	if (!watch.isEmpty())
		options.watch = watch.split(',');
	const int rungs = value(arguments, "generate").toInt();
	const bool benchRun = arguments.hasArgument("bench");
	if (options.project.isEmpty() && !((benchRun || renderRun) && rungs > 0))
	{
		std::cerr << "Usage: CircuitSimCli --project <file or :/resource> [--stimuli <file>] [--time <s>] [--signals <a,b,...>] [--profile <out.prof>]\n"
					 "       CircuitSimCli --bench (--project <file> | --generate <rungs>) [--steps <n>] [--profile <out.prof>]\n"
					 "       CircuitSimCli --bench-render (--project <file> | --generate <rungs>) [--frames <n>] [--image <png>] [--profile <out.prof>]\n"
					 "       CircuitSimCli --version\n";
		return 1;
	}

	const QString profile = value(arguments, "profile");
	if (!profile.isEmpty())
		CircuitSimulator::Profiler::start();
	QTextStream out(stdout);
	int exitCode = 0;
	if (benchRun || renderRun)
	{
		CircuitSimulator::Project project;
		CircuitSimulator::Diagnostic error;
		const bool loaded = rungs > 0 ? generateLadder(rungs, project, error, renderRun) : CircuitSimulator::loadProject(options.project, project, error);
		const QString name = rungs > 0 ? QStringLiteral("ladder %1").arg(rungs) : options.project;
		const QString steps = value(arguments, "steps");
		const QString frames = value(arguments, "frames");
		if (loaded && renderRun)
			exitCode = benchRender(project, name, rungs, frames.isEmpty() ? 50 : std::max(1, frames.toInt()), value(arguments, "image"), out);
		else if (loaded)
			exitCode = bench(project, name, steps.isEmpty() ? 1000 : std::max(1, steps.toInt()), out);
		else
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

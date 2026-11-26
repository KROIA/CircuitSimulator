// @file TraceCommands.cpp
// @brief trace.add, trace.remove, trace.list, query.trace and trace.exportCsv (T-172); trace.exportTiming (T-173).
#include "TraceCommands.h"
#include "file/SafeWrite.h"
#include "render/TraceRenderer.h"
#include "simulation/SignalNotation.h"
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <limits>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr double kTimeEpsilon = 1e-9;		// s; times this close are one row
		constexpr double kMaxRows = 10000000;

		CommandResult failure(std::vector<Diagnostic> diagnostics)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics = std::move(diagnostics);
			return result;
		}

		CommandResult failure(const QString& code, const QStringList& arguments, Diagnostic::Source source = Diagnostic::Source::Command)
		{
			Diagnostic diagnostic;
			diagnostic.source = source;
			diagnostic.code = code;
			diagnostic.arguments = arguments;
			return failure(std::vector<Diagnostic>{ diagnostic });
		}

		CommandResult badArgument(const QString& command, const QString& argument)
		{
			return failure(QStringLiteral("command.badArgument"), { command, argument });
		}

		CommandResult success(const QVariant& data)
		{
			CommandResult result;
			result.data = data;
			return result;
		}

		// The trace `notation` names in the latest frame; on failure the result to return.
		struct Lookup
		{
			std::shared_ptr<const Frame> frame;	// keeps the trace alive
			const Trace* trace = nullptr;
			SignalRef ref;
			std::optional<CommandResult> problem;
		};

		Lookup lookupTrace(const CommandContext& context, const QString& notation)
		{
			Lookup result;
			const SignalLookup lookup = signalFromText(context.project, context.simulationRoot, notation);
			if (!lookup.ok())
			{
				result.problem = failure(lookup.diagnostics);
				return result;
			}
			result.ref = lookup.ref;
			result.frame = context.runner->frame();
			result.trace = result.frame->trace(lookup.ref);
			if (!result.trace)
				result.problem = failure(QStringLiteral("query.noValue"), { notation });
			return result;
		}

		QVariant toVariant(const SignalValue& value)
		{
			return std::visit([](const auto& held) { return QVariant(held); }, value);
		}

		QString notationOf(const CommandContext& context, const SignalRef& ref)
		{
			return signalToText(context.project, context.simulationRoot, ref);
		}

		QString timeText(double time)
		{
			return QString::number(std::abs(time) < kTimeEpsilon ? 0.0 : time, 'g', 12);
		}

		// A CSV cell: quoted when it holds a comma, a quote or a line end, its quotes doubled.
		QString csvCell(const QString& text)
		{
			if (!text.contains(QLatin1Char(',')) && !text.contains(QLatin1Char('"')) && !text.contains(QLatin1Char('\r')) && !text.contains(QLatin1Char('\n')))
				return text;
			QString quoted = text;
			quoted.replace(QLatin1Char('"'), QStringLiteral("\"\""));
			return QLatin1Char('"') + quoted + QLatin1Char('"');
		}
	}

	void addTraceCommands(CommandRegistry& registry)
	{
		const unsigned query = CommandFlag::SimulationMode | CommandFlag::Query;

		registry.add({ QStringLiteral("trace.add"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Records a potential, pin current or measurement quantity from now on; signals, actions and device commands are always recorded.")),
					   { { QStringLiteral("signal"), Type::Text, true, QStringLiteral("notation, e.g. Q1.13, Q1.13.i or M1.p") } },
					   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Add Trace")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const QString notation = args.value(QStringLiteral("signal")).toString();
						 const SignalLookup lookup = signalFromText(context.project, context.simulationRoot, notation);
						 if (!lookup.ok())
							 return failure(lookup.diagnostics);
						 if (!context.runner->addTrace(lookup.ref))
							 return failure(QStringLiteral("query.noValue"), { notation });
						 const QString text = notationOf(context, lookup.ref);
						 return success(text.isEmpty() ? notation : text);
					 });

		registry.add({ QStringLiteral("trace.remove"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Stops recording a potential, pin current or measurement quantity that was added as a trace.")),
					   { { QStringLiteral("signal"), Type::Text, true, QStringLiteral("notation of an added trace") } },
					   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Remove Trace")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const QString notation = args.value(QStringLiteral("signal")).toString();
						 const SignalLookup lookup = signalFromText(context.project, context.simulationRoot, notation);
						 if (!lookup.ok())
							 return failure(lookup.diagnostics);
						 if (!context.runner->removeTrace(lookup.ref))
							 return badArgument(QStringLiteral("trace.remove"), QStringLiteral("signal"));
						 return success(QVariant());
					 });

		registry.add({ QStringLiteral("trace.list"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The recorded traces: signal, number of points and whether it was added as a trace.")), {},
					   query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Traces")), {}, {} },
					 {}, [](CommandContext& context, const Args&) {
						 const std::shared_ptr<const Frame> frame = context.runner->frame();
						 QVariantList list;
						 const std::size_t signalCount = frame->model ? frame->model->signalTable.size() : 0;
						 for (std::size_t k = 0; k < frame->traces.size(); ++k)
						 {
							 const bool added = k >= signalCount;
							 const SignalRef& ref = added ? frame->addedTraces[k - signalCount] : frame->model->signalTable[k];
							 const QString text = notationOf(context, ref);
							 if (text.isEmpty())
								 continue;
							 list.append(QVariantMap{ { QStringLiteral("signal"), text }, { QStringLiteral("points"), qlonglong(frame->traces[k].size()) },
													  { QStringLiteral("added"), added } });
						 }
						 return success(list);
					 });

		registry.add({ QStringLiteral("query.trace"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The recorded changes of a signal (time, value) from `from` to `to`, with the value at `from`.")),
					   { { QStringLiteral("signal"), Type::Text, true, QStringLiteral("notation, e.g. K1.output") },
						 { QStringLiteral("from"), Type::Number, false, QStringLiteral("s, default the start") },
						 { QStringLiteral("to"), Type::Number, false, QStringLiteral("s, default the end") } },
					   query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Signal Trace")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const double from = args.value(QStringLiteral("from"), -std::numeric_limits<double>::infinity()).toDouble();
						 const double to = args.value(QStringLiteral("to"), std::numeric_limits<double>::infinity()).toDouble();
						 if (std::isnan(from) || std::isnan(to) || from > to)
							 return badArgument(QStringLiteral("query.trace"), QStringLiteral("to"));
						 const Lookup lookup = lookupTrace(context, args.value(QStringLiteral("signal")).toString());
						 if (lookup.problem)
							 return *lookup.problem;
						 const Trace& trace = *lookup.trace;
						 const TracePoint* first = trace.after(from);	// the first point after `from`
						 if (first != trace.begin())
							 --first;	// the point in effect at `from` (at it or before it)
						 QVariantList points;
						 for (const TracePoint* point = first; point != trace.end() && point->time <= to + kTimeEpsilon; ++point)
							 points.append(QVariantMap{ { QStringLiteral("time"), point->time }, { QStringLiteral("value"), toVariant(point->value) } });
						 return success(points);
					 });

		registry.add({ QStringLiteral("trace.exportCsv"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Writes recorded traces as CSV: a time column and one column per signal, every `step` seconds or at every change.")),
					   { { QStringLiteral("file"), Type::Text, true, QStringLiteral(".csv") },
						 { QStringLiteral("signals"), Type::Text, true, QStringLiteral("notations separated by commas") },
						 { QStringLiteral("step"), Type::Number, false, QStringLiteral("s between rows; default: a row at every change") } },
					   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export Traces")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("trace.exportCsv");
						 const QString path = args.value(QStringLiteral("file")).toString();
						 if (QFileInfo(path).suffix().toLower() != QLatin1String("csv"))
							 return badArgument(id, QStringLiteral("file"));
						 QStringList names;
						 for (const QString& name : args.value(QStringLiteral("signals")).toString().split(QLatin1Char(',')))
							 if (!name.trimmed().isEmpty())
								 names.append(name.trimmed());
						 if (names.isEmpty())
							 return badArgument(id, QStringLiteral("signals"));
						 std::vector<Lookup> traces;
						 for (const QString& name : names)
						 {
							 traces.push_back(lookupTrace(context, name));
							 if (traces.back().problem)
								 return *traces.back().problem;
						 }
						 const double end = traces.front().frame->time;
						 std::vector<double> times;
						 if (args.contains(QStringLiteral("step")))
						 {
							 const double step = args.value(QStringLiteral("step")).toDouble();
							 if (!(step > 0) || end / step > kMaxRows)
								 return badArgument(id, QStringLiteral("step"));
							 const auto count = std::int64_t(std::floor(end / step + kTimeEpsilon));
							 for (std::int64_t k = 0; k <= count; ++k)
								 times.push_back(double(k) * step);
						 }
						 else
						 {
							 for (const Lookup& lookup : traces)
								 for (const TracePoint& point : *lookup.trace)
									 if (point.time <= end + kTimeEpsilon)
										 times.push_back(point.time);
							 std::sort(times.begin(), times.end());
							 times.erase(std::unique(times.begin(), times.end(), [](double a, double b) { return b - a < kTimeEpsilon; }), times.end());
						 }

						 QString text = QStringLiteral("time");
						 for (const QString& name : names)
							 text += QLatin1Char(',') + csvCell(name);
						 text += QStringLiteral("\r\n");
						 for (const double time : times)
						 {
							 text += timeText(time);
							 for (const Lookup& lookup : traces)
							 {
								 text += QLatin1Char(',');
								 if (const std::optional<SignalValue> value = lookup.trace->valueAt(time))
									 text += csvCell(valueText(*value));
							 }
							 text += QStringLiteral("\r\n");
						 }
						 Diagnostic error;
						 if (!writeFileBytes(path, text.toUtf8(), error))
							 return failure(std::vector<Diagnostic>{ error });
						 return success(int(times.size()));
					 });

		registry.add({ QStringLiteral("trace.exportTiming"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Writes recorded traces as a timing diagram (SVG or PNG): one lane per signal over the time from `from` to `to`.")),
					   { { QStringLiteral("file"), Type::Text, true, QStringLiteral(".svg or .png") },
						 { QStringLiteral("signals"), Type::Text, true, QStringLiteral("notations separated by commas") },
						 { QStringLiteral("from"), Type::Number, false, QStringLiteral("s, default 0") },
						 { QStringLiteral("to"), Type::Number, false, QStringLiteral("s, default the time reached") },
						 { QStringLiteral("width"), Type::Number, false, QStringLiteral("px, 200 to 10000; default 1200") } },
					   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export Timing Diagram")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("trace.exportTiming");
						 const QString path = args.value(QStringLiteral("file")).toString();
						 const QString suffix = QFileInfo(path).suffix().toLower();
						 if (suffix != QLatin1String("svg") && suffix != QLatin1String("png"))
							 return badArgument(id, QStringLiteral("file"));
						 const int width = args.value(QStringLiteral("width"), TraceRenderer::kExportWidth).toInt();
						 if (width < 200 || width > 10000)
							 return badArgument(id, QStringLiteral("width"));
						 std::vector<TimingLane> lanes;
						 std::shared_ptr<const Frame> frame;
						 for (const QString& name : args.value(QStringLiteral("signals")).toString().split(QLatin1Char(',')))
						 {
							 if (name.trimmed().isEmpty())
								 continue;
							 const Lookup lookup = lookupTrace(context, name.trimmed());
							 if (lookup.problem)
								 return *lookup.problem;
							 frame = lookup.frame;
							 lanes.push_back(timingLane(*frame, lookup.ref, name.trimmed()));
						 }
						 if (lanes.empty())
							 return badArgument(id, QStringLiteral("signals"));
						 TimingView view;
						 view.end = frame->time;
						 view.from = args.value(QStringLiteral("from"), 0.0).toDouble();
						 view.to = args.value(QStringLiteral("to"), view.end).toDouble();
						 if (std::isnan(view.from) || std::isnan(view.to) || view.from < 0)
							 return badArgument(id, QStringLiteral("from"));
						 if (!(view.to > view.from))
						 {
							 if (args.contains(QStringLiteral("to")))
								 return badArgument(id, QStringLiteral("to"));
							 view.to = view.from + 1.0;	// nothing simulated yet: one second
						 }
						 Diagnostic error;
						 if (!writeFileBytes(path, timingFileBytes(path, lanes, view, width), error))
							 return failure(std::vector<Diagnostic>{ error });
						 return success(int(lanes.size()));
					 });
	}
}

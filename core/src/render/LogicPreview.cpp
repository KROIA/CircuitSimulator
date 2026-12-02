// @file LogicPreview.cpp
// @brief The signal preview of a logic block (T-235): stimulus per behaviour, the one-part run and the caches.
#include "render/LogicPreview.h"
#include "model/Keys.h"
#include "model/Project.h"
#include "simulation/Compile.h"
#include "simulation/Runtime.h"
#include <QPainter>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kDuration = 1.0;		// s, every preview
		constexpr double kStep = 0.02;			// s, timers, counters, flip-flops, gates
		constexpr double kEdgeStep = 0.04;		// s, edge detectors: their one-step pulse stays visible
		constexpr double kClockStep = 0.01;		// s, clocks
		constexpr double kTimerPreset = 0.3;	// s, PT of the timers
		constexpr double kCounterPreset = 3;	// PV of the counters
		constexpr double kClockPeriod = 0.2;	// s
		constexpr double kClockDuty = 0.5;
		constexpr int kMaxGateInputs = 3;
		constexpr std::size_t kCacheLimit = 512;	// entries; the cache starts again beyond it

		// The fixed stimulus of one preview: per input the times at which it toggles (it starts at 0), the step and the
		// parameter defaults set on the part's copy.
		struct Stimuli
		{
			std::vector<std::vector<double>> toggles;
			double step = kStep;
			std::map<QString, double> parameters;
		};

		// A pulse train: on at each time for `width` s.
		std::vector<double> pulses(const std::vector<double>& starts, double width)
		{
			std::vector<double> times;
			for (const double start : starts)
			{
				times.push_back(start);
				times.push_back(start + width);
			}
			return times;
		}

		QString kindOf(const Definition& part)
		{
			const ParameterDecl* kind = part.parameter(Keys::kKind);
			const QString* text = kind ? std::get_if<QString>(&kind->defaultValue) : nullptr;
			return text ? *text : QString();
		}

		// The logic pins of `part` (a part: pinsOf() needs no project): inputs and outputs, each in declared order.
		void logicPins(const Definition& part, std::vector<PinDecl>& inputs, std::vector<PinDecl>& outputs)
		{
			const QStringList outputNames = behaviourLogicOutputs(part.behaviour);
			for (const PinDecl& pin : pinsOf(Project(), part))
			{
				if (pin.domain != QLatin1String("logic"))
					continue;
				(outputNames.contains(pin.name) ? outputs : inputs).push_back(pin);
			}
		}

		// The stimulus of `part`; nullopt when it has no preview.
		std::optional<Stimuli> stimuliOf(const Definition& part)
		{
			if (part.kind() != Definition::Kind::Part)
				return std::nullopt;
			std::vector<PinDecl> inputs;
			std::vector<PinDecl> outputs;
			logicPins(part, inputs, outputs);
			if (outputs.empty())
				return std::nullopt;
			const QString kind = kindOf(part);
			Stimuli stimuli;
			if (part.behaviour == Keys::kTimer && inputs.size() == 1)
			{
				stimuli.parameters[Keys::kPreset] = kTimerPreset;
				if (kind == Keys::kTon)
					stimuli.toggles = { { 0.1, 0.6, 0.75, 0.9 } };
				else if (kind == Keys::kTof)
					stimuli.toggles = { { 0.1, 0.3, 0.45, 0.5 } };
				else if (kind == Keys::kTp)
					stimuli.toggles = { { 0.1, 0.2, 0.3, 0.35, 0.55, 0.95 } };
				else
					return std::nullopt;
				return stimuli;
			}
			if (part.behaviour == Keys::kCounter && inputs.size() == 2)
			{
				stimuli.parameters[Keys::kPreset] = kCounterPreset;
				if (kind == Keys::kCtu)
					stimuli.toggles = { pulses({ 0.1, 0.2, 0.3, 0.4, 0.85 }, 0.04), pulses({ 0.7 }, 0.04) };
				else if (kind == Keys::kCtd)
					stimuli.toggles = { pulses({ 0.3, 0.45, 0.6 }, 0.04), pulses({ 0.1 }, 0.04) };
				else
					return std::nullopt;
				return stimuli;
			}
			if (part.behaviour == Keys::kFlipFlop && inputs.size() == 2 && (kind == Keys::kSr || kind == Keys::kRs))
			{
				stimuli.toggles = { { 0.1, 0.2, 0.7, 0.8 }, { 0.4, 0.5, 0.7, 0.8 } };
				return stimuli;
			}
			if (part.behaviour == Keys::kEdge && inputs.size() == 1 && (kind == Keys::kRising || kind == Keys::kFalling))
			{
				stimuli.step = kEdgeStep;
				stimuli.toggles = { { 0.2, 0.6 } };
				return stimuli;
			}
			if (part.behaviour == Keys::kClock && inputs.size() <= 1)
			{
				stimuli.step = kClockStep;
				stimuli.parameters[Keys::kPeriod] = kClockPeriod;
				stimuli.parameters[Keys::kDuty] = kClockDuty;
				if (inputs.size() == 1)
					stimuli.toggles = { { 0.2, 0.8 } };
				return stimuli;
			}
			if (part.behaviour == Keys::kGate && !inputs.empty() && int(inputs.size()) <= kMaxGateInputs)
			{
				// A binary count: input k (0 = the most significant) toggles every duration / 2^(k+1).
				const int count = int(inputs.size());
				const int segments = 1 << count;
				for (int k = 0; k < count; ++k)
				{
					std::vector<double> times;
					const int period = segments >> (k + 1);	// segments per level
					for (int segment = period; segment < segments; segment += period)
						times.push_back(kDuration * segment / segments);
					stimuli.toggles.push_back(times);
				}
				return stimuli;
			}
			return std::nullopt;
		}

		std::optional<LogicPreview> run(const Definition& part, const Stimuli& stimuli)
		{
			std::vector<PinDecl> inputs;
			std::vector<PinDecl> outputs;
			logicPins(part, inputs, outputs);

			// The part under preview, its parameters as the preview's defaults.
			Definition block = part.withId(part.id());
			for (ParameterDecl& parameter : block.parameters)
				if (const auto found = stimuli.parameters.find(parameter.key); found != stimuli.parameters.end())
					parameter.defaultValue = found->second;
			// The driver: a logic switch with no symbol, its output at its origin.
			Definition driver(Definition::Kind::Part, QUuid(QStringLiteral("{6c0f7e3a-2b35-4c1e-9a52-7d1e0b4f2235}")));
			driver.behaviour = Keys::kLogicSwitch;
			PinDecl out;
			out.name = QStringLiteral("OUT");
			out.domain = QStringLiteral("logic");
			driver.addPin(out);
			ActionDecl operate;
			operate.key = Keys::kSwitchManual;
			driver.actions.push_back(operate);

			const QUuid rootId(QStringLiteral("{0b6f1e5c-7a43-4d8e-b1a2-5e9c3d7f2235}"));
			Definition root(Definition::Kind::Block, rootId);
			const Id sheet = root.addSheet(QStringLiteral("Preview"));
			Instance placed;
			placed.definition = block.id();
			placed.position = QPoint(10, 0);
			const Id partId = root.addInstance(sheet, placed);
			std::vector<Id> switches;
			for (const PinDecl& pin : inputs)
			{
				const QPoint at = placed.pinPosition(pin);
				Instance source;
				source.definition = driver.id();
				source.position = at - QPoint(4, 0);
				switches.push_back(root.addInstance(sheet, source));
				Wire wire;
				wire.points = { source.position, at };
				root.addWire(sheet, wire);
			}
			Project project;
			project.root = rootId;
			project.addDefinition(block);
			project.addDefinition(driver);
			project.addDefinition(root);

			const CompileResult compiled = compile(project, rootId);
			if (!compiled.model)
				return std::nullopt;
			Simulation simulation(compiled.model, stimuli.step);
			for (std::size_t k = 0; k < switches.size() && k < stimuli.toggles.size(); ++k)
				for (const double time : stimuli.toggles[k])
				{
					// Applied by the step before `time`, so the change is recorded at `time` (stamped after its step).
					Stimulus stimulus;
					stimulus.time = std::max(0.0, time - 1.5 * stimuli.step);
					stimulus.target = { switches[k] };
					stimulus.action = Keys::kSwitchManual;
					stimulus.kind = Stimulus::Kind::ToggleInput;
					simulation.post(stimulus);
				}
			simulation.advance(kDuration);
			const std::shared_ptr<const Frame> frame = simulation.frame();

			LogicPreview preview;
			preview.duration = kDuration;
			preview.step = stimuli.step;
			preview.inputs = int(inputs.size());
			std::vector<PinDecl> pins = inputs;
			pins.insert(pins.end(), outputs.begin(), outputs.end());
			for (const PinDecl& pin : pins)
			{
				SignalRef ref;
				ref.kind = SignalRef::Kind::Potential;
				ref.instance = partId;
				ref.pin = pin.id();
				TimingLane lane = timingLane(*frame, ref, pin.name);
				// The nets are settled by the first step: the diagram starts with that value (not the open net before it).
				auto points = std::make_shared<std::vector<TracePoint>>();
				if (const std::optional<LiteralValue> settled = lane.trace.valueAt(stimuli.step))
					points->push_back({ 0.0, *settled });
				for (const TracePoint* point = lane.trace.after(stimuli.step); point != lane.trace.end(); ++point)
					points->push_back(*point);
				const std::size_t count = points->size();
				lane.trace = Trace(std::move(points), 0, count);
				preview.lanes.push_back(std::move(lane));
			}
			return preview;
		}

		using Key = std::pair<QUuid, quint64>;	// definition id, content stamp
		using ImageKey = std::tuple<QUuid, quint64, int, int>;	// and theme, ratio in hundredths

		std::mutex& cacheMutex()
		{
			static std::mutex mutex;
			return mutex;
		}

		std::map<Key, std::optional<LogicPreview>>& previews()
		{
			static std::map<Key, std::optional<LogicPreview>> cache;
			return cache;
		}

		std::map<ImageKey, QImage>& images()
		{
			static std::map<ImageKey, QImage> cache;
			return cache;
		}
	}

	bool hasLogicPreview(const Definition& part)
	{
		return stimuliOf(part).has_value();
	}

	std::optional<LogicPreview> logicPreview(const Definition& part)
	{
		const std::optional<Stimuli> stimuli = stimuliOf(part);
		if (!stimuli)
			return std::nullopt;
		const Key key(part.id(), part.stamp());
		{
			const std::lock_guard<std::mutex> lock(cacheMutex());
			if (const auto found = previews().find(key); found != previews().end())
				return found->second;
		}
		std::optional<LogicPreview> preview = run(part, *stimuli);
		const std::lock_guard<std::mutex> lock(cacheMutex());
		if (previews().size() >= kCacheLimit)
			previews().clear();
		previews()[key] = preview;
		return preview;
	}

	QImage logicPreviewImage(const Definition& part, Theme::Kind theme, qreal devicePixelRatio)
	{
		const qreal ratio = devicePixelRatio > 0 ? devicePixelRatio : 1.0;
		const ImageKey key(part.id(), part.stamp(), int(theme), int(std::lround(ratio * 100)));
		{
			const std::lock_guard<std::mutex> lock(cacheMutex());
			if (const auto found = images().find(key); found != images().end())
				return found->second;
		}
		QImage image;
		if (const std::optional<LogicPreview> preview = logicPreview(part))
		{
			TraceRenderer renderer(preview->lanes, theme);
			renderer.setCompact(true);
			const QSize size(kLogicPreviewWidth, renderer.preferredHeight());
			TimingView view;
			view.from = 0.0;
			view.to = preview->duration;
			view.end = preview->duration;
			image = QImage(QSize(int(std::ceil(size.width() * ratio)), int(std::ceil(size.height() * ratio))), QImage::Format_ARGB32_Premultiplied);
			image.setDevicePixelRatio(ratio);
			image.fill(Theme::get(theme).bg);
			QPainter painter(&image);
			renderer.paint(painter, QSizeF(size), view);
			painter.end();
		}
		const std::lock_guard<std::mutex> lock(cacheMutex());
		if (images().size() >= kCacheLimit)
			images().clear();
		images()[key] = image;
		return image;
	}
}

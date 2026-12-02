// @file TST_logicPreview.h
// @brief The signal previews of the logic blocks (T-235): which library parts have one, the lanes (inputs, then outputs)
// with points, the expected edges per behaviour (to within one step: TON's Q rises PT after IN, TOF's falls PT after the
// fall, TP's pulses, the counters' Q, the flip-flops with both inputs on, the one-step edge pulses, the clock periods
// and enable, the gates' truth tables), and the cached image in both themes. No sleeps, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "render/LogicPreview.h"
#include "tests/TST_logicLibrary.h"
#include <cmath>

namespace LogicPreviewTestHelpers
{
	using namespace CircuitSimulator;

	// The library parts with a preview, and some without.
	inline const std::vector<const char*>& coveredParts()
	{
		static const std::vector<const char*> parts = { "logic_ton", "logic_tof", "logic_tp", "logic_ctu", "logic_ctd", "logic_sr", "logic_rs",
														"logic_r_trig", "logic_f_trig", "logic_clock", "logic_clock_en", "logic_and2", "logic_or2",
														"logic_xor2", "logic_not", "logic_nand2", "logic_nor2" };
		return parts;
	}

	inline const std::vector<const char*>& uncoveredParts()
	{
		static const std::vector<const char*> parts = { "logic_switch", "logic_button", "logic_const_bit", "logic_indicator", "logic_display_int",
														"logic_di", "logic_do", "logic_gt_int", "logic_add_real", "logic_int_to_real" };
		return parts;
	}

	inline const Definition* part(const Project& library, const char* type)
	{
		return library.definition(LibraryTestHelpers::stableId(type));
	}

	// The times a bit lane changes to `to` (its first point is no change).
	inline std::vector<double> changes(const TimingLane& lane, bool to)
	{
		std::vector<double> times;
		std::optional<bool> last;
		for (const TracePoint& point : lane.trace)
		{
			const bool* bit = std::get_if<bool>(&point.value);
			if (!bit)
				continue;
			if (last && *last != *bit && *bit == to)
				times.push_back(point.time);
			last = *bit;
		}
		return times;
	}

	// The times given (commas in a macro argument stay inside the parentheses).
	template <typename... Times>
	std::vector<double> at(Times... times)
	{
		return { double(times)... };
	}

	inline bool closeTo(const std::vector<double>& times, const std::vector<double>& expected, double tolerance)
	{
		if (times.size() != expected.size())
			return false;
		for (std::size_t k = 0; k < times.size(); ++k)
			if (std::abs(times[k] - expected[k]) > tolerance + 1e-9)
				return false;
		return true;
	}

	inline std::string text(const std::vector<double>& times)
	{
		std::string result;
		for (const double time : times)
			result += std::to_string(time) + " ";
		return result;
	}

	inline const TimingLane* lane(const LogicPreview& preview, const char* name)
	{
		for (const TimingLane& candidate : preview.lanes)
			if (candidate.name == QLatin1String(name))
				return &candidate;
		return nullptr;
	}

	// The last value of a lane as a number (a bit as 0 or 1).
	inline double last(const TimingLane& lane)
	{
		if (lane.trace.empty())
			return std::nan("");
		const LiteralValue& value = lane.trace.back().value;
		if (const double* number = std::get_if<double>(&value))
			return *number;
		if (const bool* bit = std::get_if<bool>(&value))
			return *bit ? 1.0 : 0.0;
		return std::nan("");
	}
}

class TST_logicPreview : public UnitTest::Test
{
	TEST_CLASS(TST_logicPreview)
public:
	TST_logicPreview()
		: Test("TST_logicPreview")
	{
		ADD_TEST(TST_logicPreview::coverage);
		ADD_TEST(TST_logicPreview::timers);
		ADD_TEST(TST_logicPreview::counters);
		ADD_TEST(TST_logicPreview::flipFlops);
		ADD_TEST(TST_logicPreview::edges);
		ADD_TEST(TST_logicPreview::clocks);
		ADD_TEST(TST_logicPreview::gates);
		ADD_TEST(TST_logicPreview::images);
	}

private:
	// Every covered part has a preview with its inputs, then its outputs, each lane with points; the others have none.
	TEST_FUNCTION(coverage)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicPreviewTestHelpers;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		for (const char* type : coveredParts())
		{
			const Definition* definition = part(library, type);
			TEST_ASSERT_M(definition, type);
			if (!definition)
				continue;
			TEST_ASSERT_M(hasLogicPreview(*definition), type);
			const std::optional<LogicPreview> preview = logicPreview(*definition);
			TEST_ASSERT_M(preview.has_value(), type);
			if (!preview)
				continue;
			int logicPins = 0;
			for (const PinDecl& pin : definition->pins())
				logicPins += pin.domain == QLatin1String("logic") ? 1 : 0;
			TEST_COMPARE(int(preview->lanes.size()), logicPins);
			for (const TimingLane& timing : preview->lanes)
			{
				TEST_ASSERT_M(!timing.trace.empty(), std::string(type) + " " + timing.name.toStdString());
				TEST_ASSERT_M(!timing.logic.isEmpty(), std::string(type) + " " + timing.name.toStdString());
			}
			TEST_COMPARE(preview->duration, 1.0);
		}
		for (const char* type : uncoveredParts())
		{
			const Definition* definition = part(library, type);
			TEST_ASSERT_M(definition, type);
			if (!definition)
				continue;
			TEST_ASSERT_M(!hasLogicPreview(*definition), type);
			TEST_ASSERT_M(!logicPreview(*definition).has_value(), type);
			TEST_ASSERT_M(logicPreviewImage(*definition, Theme::Kind::Light).isNull(), type);
		}
		// Inputs above, outputs below.
		const std::optional<LogicPreview> ton = logicPreview(*part(library, "logic_ton"));
		TEST_ASSERT(ton.has_value());
		if (ton)
		{
			QStringList names;
			for (const TimingLane& timing : ton->lanes)
				names.append(timing.name);
			TEST_COMPARE(names.join(QLatin1Char(',')).toStdString(), std::string("IN,Q,ET"));
			TEST_COMPARE(ton->inputs, 1);
		}
	}

	// TON: Q rises PT (0.3 s) after IN and falls with it; the short pulse gives no Q. TOF: Q falls PT after the last fall.
	// TP: a pulse of PT from each rise outside a pulse.
	TEST_FUNCTION(timers)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicPreviewTestHelpers;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		struct Case
		{
			const char* type;
			std::vector<double> inRises;
			std::vector<double> rises;
			std::vector<double> falls;
		};
		const Case cases[] = {
			{ "logic_ton", { 0.1, 0.75 }, { 0.4 }, { 0.6 } },
			{ "logic_tof", { 0.1, 0.45 }, { 0.1 }, { 0.8 } },
			{ "logic_tp", { 0.1, 0.3, 0.55 }, { 0.1, 0.55 }, { 0.4, 0.85 } },
		};
		for (const Case& test : cases)
		{
			const std::optional<LogicPreview> preview = logicPreview(*part(library, test.type));
			TEST_ASSERT_M(preview.has_value(), test.type);
			if (!preview)
				continue;
			const double step = preview->step;
			const TimingLane* in = lane(*preview, "IN");
			const TimingLane* q = lane(*preview, "Q");
			TEST_ASSERT(in && q);
			if (!in || !q)
				continue;
			TEST_ASSERT_M(closeTo(changes(*in, true), test.inRises, step), std::string(test.type) + " IN " + text(changes(*in, true)));
			TEST_ASSERT_M(closeTo(changes(*q, true), test.rises, step), std::string(test.type) + " Q rises " + text(changes(*q, true)));
			TEST_ASSERT_M(closeTo(changes(*q, false), test.falls, step), std::string(test.type) + " Q falls " + text(changes(*q, false)));
		}
		// TON: the delay is PT after the input edge.
		const std::optional<LogicPreview> ton = logicPreview(*part(library, "logic_ton"));
		if (ton && lane(*ton, "IN") && lane(*ton, "Q") && !changes(*lane(*ton, "IN"), true).empty() && !changes(*lane(*ton, "Q"), true).empty())
		{
			const double delay = changes(*lane(*ton, "Q"), true).front() - changes(*lane(*ton, "IN"), true).front();
			TEST_ASSERT_M(std::abs(delay - 0.3) <= ton->step + 1e-9, std::to_string(delay));
		}
	}

	// CTU (PV 3): Q from the third count to the reset, CV 1 at the end. CTD (PV 3): Q (CV <= 0) until the load, again
	// after the third count down.
	TEST_FUNCTION(counters)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicPreviewTestHelpers;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const std::optional<LogicPreview> ctu = logicPreview(*part(library, "logic_ctu"));
		TEST_ASSERT(ctu.has_value());
		if (ctu && lane(*ctu, "Q") && lane(*ctu, "CV"))
		{
			TEST_ASSERT_M(closeTo(changes(*lane(*ctu, "Q"), true), at(0.3), ctu->step), text(changes(*lane(*ctu, "Q"), true)));
			TEST_ASSERT_M(closeTo(changes(*lane(*ctu, "Q"), false), at(0.7), ctu->step), text(changes(*lane(*ctu, "Q"), false)));
			TEST_COMPARE(last(*lane(*ctu, "CV")), 1.0);
			TEST_COMPARE(lane(*ctu, "CV")->logic.toStdString(), std::string("int"));
		}
		const std::optional<LogicPreview> ctd = logicPreview(*part(library, "logic_ctd"));
		TEST_ASSERT(ctd.has_value());
		if (ctd && lane(*ctd, "Q") && lane(*ctd, "CV"))
		{
			TEST_ASSERT_M(closeTo(changes(*lane(*ctd, "Q"), false), at(0.1), ctd->step), text(changes(*lane(*ctd, "Q"), false)));
			TEST_ASSERT_M(closeTo(changes(*lane(*ctd, "Q"), true), at(0.6), ctd->step), text(changes(*lane(*ctd, "Q"), true)));
			TEST_COMPARE(last(*lane(*ctd, "CV")), 0.0);
		}
	}

	// SR and RS: set at 0.1 s, reset at 0.4 s; with both inputs on from 0.7 s SR stays set, RS reset.
	TEST_FUNCTION(flipFlops)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicPreviewTestHelpers;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const std::optional<LogicPreview> sr = logicPreview(*part(library, "logic_sr"));
		const std::optional<LogicPreview> rs = logicPreview(*part(library, "logic_rs"));
		TEST_ASSERT(sr.has_value() && rs.has_value());
		if (!sr || !rs || !lane(*sr, "Q1") || !lane(*rs, "Q1"))
			return;
		TEST_ASSERT_M(closeTo(changes(*lane(*sr, "Q1"), true), at(0.1, 0.7), sr->step), text(changes(*lane(*sr, "Q1"), true)));
		TEST_ASSERT_M(closeTo(changes(*lane(*sr, "Q1"), false), at(0.4), sr->step), text(changes(*lane(*sr, "Q1"), false)));
		TEST_COMPARE(last(*lane(*sr, "Q1")), 1.0);
		TEST_ASSERT_M(closeTo(changes(*lane(*rs, "Q1"), true), at(0.1), rs->step), text(changes(*lane(*rs, "Q1"), true)));
		TEST_ASSERT_M(closeTo(changes(*lane(*rs, "Q1"), false), at(0.4), rs->step), text(changes(*lane(*rs, "Q1"), false)));
		TEST_COMPARE(last(*lane(*rs, "Q1")), 0.0);
	}

	// R_TRIG: a one-step pulse at CLK's rise (0.2 s); F_TRIG at its fall (0.6 s).
	TEST_FUNCTION(edges)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicPreviewTestHelpers;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const std::pair<const char*, double> cases[] = { { "logic_r_trig", 0.2 }, { "logic_f_trig", 0.6 } };
		for (const auto& [type, edgeAt] : cases)
		{
			const std::optional<LogicPreview> preview = logicPreview(*part(library, type));
			TEST_ASSERT_M(preview.has_value(), type);
			if (!preview || !lane(*preview, "Q"))
				continue;
			const std::vector<double> rises = changes(*lane(*preview, "Q"), true);
			const std::vector<double> falls = changes(*lane(*preview, "Q"), false);
			TEST_ASSERT_M(closeTo(rises, at(edgeAt), preview->step), std::string(type) + " " + text(rises));
			TEST_ASSERT_M(rises.size() == 1 && falls.size() == 1 && std::abs(falls[0] - rises[0] - preview->step) < 1e-6,
						  std::string(type) + " " + text(falls));
		}
	}

	// The clock: period 0.2 s, so five rises in 1 s (one at the start); with enable only while EN is on (0.2-0.8 s).
	TEST_FUNCTION(clocks)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicPreviewTestHelpers;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const std::optional<LogicPreview> clock = logicPreview(*part(library, "logic_clock"));
		TEST_ASSERT(clock.has_value());
		if (clock && lane(*clock, "OUT"))
		{
			const std::vector<double> rises = changes(*lane(*clock, "OUT"), true);
			const std::vector<double> falls = changes(*lane(*clock, "OUT"), false);
			TEST_ASSERT_M(rises.size() >= 4 && rises.size() <= 5, text(rises));
			TEST_ASSERT_M(falls.size() == 5, text(falls));
			for (std::size_t k = 1; k < rises.size(); ++k)
				TEST_ASSERT_M(std::abs(rises[k] - rises[k - 1] - 0.2) < 1e-6, text(rises));
		}
		const std::optional<LogicPreview> enabled = logicPreview(*part(library, "logic_clock_en"));
		TEST_ASSERT(enabled.has_value());
		if (enabled && lane(*enabled, "OUT") && lane(*enabled, "EN"))
		{
			TEST_COMPARE(enabled->inputs, 1);
			TEST_COMPARE(enabled->lanes.front().name.toStdString(), std::string("EN"));
			const std::vector<double> rises = changes(*lane(*enabled, "OUT"), true);
			TEST_ASSERT_M(rises.size() == 3, text(rises));
			TEST_ASSERT_M(!rises.empty() && std::abs(rises.front() - 0.2) <= enabled->step + 1e-9, text(rises));
			TEST_ASSERT_M(!rises.empty() && rises.back() < 0.8, text(rises));
		}
	}

	// The gates count through their input combinations, a quarter second each (00, 01, 10, 11; NOT 0, 1).
	TEST_FUNCTION(gates)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicPreviewTestHelpers;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		struct Case
		{
			const char* type;
			std::vector<double> rises;
			std::vector<double> falls;
		};
		const Case cases[] = {
			{ "logic_and2", { 0.75 }, {} },
			{ "logic_or2", { 0.25 }, {} },
			{ "logic_xor2", { 0.25 }, { 0.75 } },
			{ "logic_nand2", {}, { 0.75 } },
			{ "logic_nor2", {}, { 0.25 } },
			{ "logic_not", {}, { 0.5 } },
		};
		for (const Case& test : cases)
		{
			const std::optional<LogicPreview> preview = logicPreview(*part(library, test.type));
			TEST_ASSERT_M(preview.has_value(), test.type);
			if (!preview || !lane(*preview, "OUT"))
				continue;
			TEST_ASSERT_M(closeTo(changes(*lane(*preview, "OUT"), true), test.rises, preview->step),
						  std::string(test.type) + " rises " + text(changes(*lane(*preview, "OUT"), true)));
			TEST_ASSERT_M(closeTo(changes(*lane(*preview, "OUT"), false), test.falls, preview->step),
						  std::string(test.type) + " falls " + text(changes(*lane(*preview, "OUT"), false)));
		}
		const std::optional<LogicPreview> andGate = logicPreview(*part(library, "logic_and2"));
		if (andGate && lane(*andGate, "IN1") && lane(*andGate, "IN2"))
		{
			TEST_ASSERT_M(closeTo(changes(*lane(*andGate, "IN1"), true), at(0.5), andGate->step), text(changes(*lane(*andGate, "IN1"), true)));
			TEST_ASSERT_M(closeTo(changes(*lane(*andGate, "IN2"), true), at(0.25, 0.75), andGate->step), text(changes(*lane(*andGate, "IN2"), true)));
		}
	}

	// The image: kLogicPreviewWidth wide (times the ratio), as high as its lanes, the theme's background, cached.
	TEST_FUNCTION(images)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicPreviewTestHelpers;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const Definition* ton = part(library, "logic_ton");
		TEST_ASSERT(ton);
		if (!ton)
			return;
		const QImage light = logicPreviewImage(*ton, Theme::Kind::Light);
		const QImage dark = logicPreviewImage(*ton, Theme::Kind::Dark);
		TEST_ASSERT(!light.isNull() && !dark.isNull());
		TEST_COMPARE(light.width(), kLogicPreviewWidth);
		// IN and Q bars, the ET number lane (compact), the axis.
		TEST_COMPARE(light.height(), 2 * TraceRenderer::kBarHeight + TraceRenderer::kCompactNumberHeight + TraceRenderer::kTopMargin + TraceRenderer::kAxisHeight);
		TEST_ASSERT(light.pixelColor(1, 1) == Theme::get(Theme::Kind::Light).bg);
		TEST_ASSERT(dark.pixelColor(1, 1) == Theme::get(Theme::Kind::Dark).bg);
		TEST_ASSERT(light.cacheKey() == logicPreviewImage(*ton, Theme::Kind::Light).cacheKey());
		const QImage sharp = logicPreviewImage(*ton, Theme::Kind::Light, 2.0);
		TEST_COMPARE(sharp.width(), 2 * kLogicPreviewWidth);
		TEST_COMPARE(sharp.devicePixelRatio(), 2.0);
		// Something is drawn in the plot besides the background: the waveforms.
		int drawn = 0;
		for (int x = 60; x < light.width() - 20; ++x)
			for (int y = 0; y < light.height(); ++y)
				drawn += light.pixelColor(x, y) != Theme::get(Theme::Kind::Light).bg ? 1 : 0;
		TEST_ASSERT_M(drawn > 500, std::to_string(drawn));
	}
};

TEST_INSTANTIATE(TST_logicPreview);

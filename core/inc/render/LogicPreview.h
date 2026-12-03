// @file LogicPreview.h
// @brief The signal preview of a logic block (T-235, Review 4 item 10): a small timing diagram of what the block does,
// made by running its real behaviour on a one-part model with a fixed stimulus, drawn by TraceRenderer and cached. The
// component browser shows it in the tile tooltip, the Properties panel under the parameters.
#pragma once

#include "CircuitSimulator_base.h"
#include "render/Theme.h"
#include "render/TraceRenderer.h"
#include <QImage>
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	class Definition;

	// A finished preview run: the lanes top to bottom, inputs first (in declared pin order) then outputs (in declared
	// pin order), over 0 .. duration s. Each lane starts at 0 with the value its net has after the first step (the nets
	// are open before it), then its changes.
	struct LogicPreview
	{
		std::vector<TimingLane> lanes;
		int inputs = 0;			// the first `inputs` lanes are inputs
		double duration = 1.0;	// s, the time shown
		double step = 0.02;		// s, the simulation step of the run
	};

	// Which parts have a preview, and the stimulus of each. A part qualifies by its behaviour, its `kind` parameter's
	// default and its logic pins (the inputs are those that are no output of the behaviour, behaviourLogicOutputs()):
	//   Timer ton   IN on 0.1-0.6 s and 0.75-0.9 s, PT 0.3 s: Q rises PT after IN and falls with it; the short pulse
	//               gives none. tof: IN on 0.1-0.3 s and 0.45-0.5 s: Q falls PT after the last fall. tp: IN on 0.1-0.2,
	//               0.3-0.35 and 0.55-0.95 s: Q is on for PT from each rise outside a pulse (not retriggerable).
	//   Counter ctu CU pulses at 0.1, 0.2, 0.3, 0.4 and 0.85 s, R at 0.7 s, PV 3: Q from the third count to the
	//               reset. ctd: LD at 0.1 s, CD pulses at 0.3, 0.45 and 0.6 s, PV 3: CV 3, 2, 1, 0, Q at 0.
	//   FlipFlop    sr / rs: the set input on 0.1-0.2 and 0.7-0.8 s, the reset input on 0.4-0.5 and 0.7-0.8 s: both on
	//               keeps Q1 set (sr) or reset (rs).
	//   Edge        rising / falling: CLK on 0.2-0.6 s, step 0.04 s, so the one-step pulse is visible.
	//   Clock       period 0.2 s, duty 0.5, step 0.01 s; with an enable input EN on 0.2-0.8 s.
	//   Gate        1 to 3 inputs counting in binary over the second (IN1 the most significant bit).
	// Timers, counters, flip-flops and gates run with a step of 0.02 s, all over 1 s. The parameters (PT, PV, period,
	// duty) are set as the defaults of a copy of the part, so they apply whatever their exposure; the initial state of a
	// flip-flop stays the part's.
	// Not covered: comparisons, arithmetic and conversions (their outputs follow the input values, not time), constants,
	// switches, buttons, indicators, displays, the electrical/logic bridges, blocks and gates with more than 3 inputs.
	CIRCUIT_SIMULATOR_API bool hasLogicPreview(const Definition& part);

	// The preview of `part`: the part (a copy) at the origin of a fresh one-sheet project, each input driven by a logic
	// switch through a short wire, the switches set by Stimulus at the stimulus times; compiled and run headless with
	// Simulation. nullopt when the part has none (hasLogicPreview) or the model does not compile. Cached per definition
	// id and content stamp, so a part is run once per process while it does not change.
	CIRCUIT_SIMULATOR_API std::optional<LogicPreview> logicPreview(const Definition& part);

	// The width of a preview image in px (device independent).
	constexpr int kLogicPreviewWidth = 280;

	// The preview of `part` drawn by TraceRenderer (compact, in `theme`), kLogicPreviewWidth px wide and as high as its
	// lanes need, at `devicePixelRatio`. Null when the part has no preview. Cached like logicPreview() per theme and ratio.
	CIRCUIT_SIMULATOR_API QImage logicPreviewImage(const Definition& part, Theme::Kind theme, qreal devicePixelRatio = 1.0);
}

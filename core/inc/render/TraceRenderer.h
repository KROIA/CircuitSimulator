// @file TraceRenderer.h
// @brief The timing diagram of recorded traces (06-ui-layout section 3 dock.scope, D-060 Q6; T-173): lanes over a time
// axis, headless with QPainter, for the Scope panel and the SVG, PNG and CSV exports (scope.export, trace.exportTiming,
// CircuitSimCli --export-timing).
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Diagnostic.h"
#include "render/Theme.h"
#include "simulation/Recorder.h"
#include "simulation/SignalNotation.h"
#include <QByteArray>
#include <QImage>
#include <QRectF>
#include <QSize>
#include <QString>
#include <limits>
#include <optional>
#include <vector>

class QPainter;

namespace CircuitSimulator
{
	struct Frame;

	// One lane: a recorded trace and how it is named.
	struct TimingLane
	{
		QString name;	// the notation, e.g. "K1.output"
		QString unit;	// numbers: "V" (potential), "A" (pin current); empty for other signals
		Trace trace;
		QString logic;	// a logic pin's net (T-201): its type, Keys::kBit, kInt or kReal; empty for any other signal
		bool highlighted = false;	// T-232: the lane of the selected wire; its row is tinted in the selection colour
	};

	// The part of the time axis a diagram shows.
	struct TimingView
	{
		double from = 0.0;	// s, left edge of the plot
		double to = 1.0;	// s, right edge (> from)
		double end = std::numeric_limits<double>::infinity();	// s, the time recorded so far: the waveforms stop there
		std::vector<double> cursors;	// up to two cursor times, s (cursor 1, cursor 2); NaN: not set
	};

	// Draws lanes top to bottom: a name column on the left (the notation; numbers also their scale), the waveforms in
	// the plot right of it, and the time axis with "nice" ticks (1, 2, 5 x 10^n s) and vertical grid lines below.
	//   Boolean lanes: a timing-diagram bar, high (filled) while true, low while false.
	//   Choice lanes: a bus bar with a crossing at each change and the value as a label inside each segment; a lane
	//   segment without a value (empty text) is a line in the middle.
	//   Number lanes: a step line (the value holds until the next change), scaled to the minimum and maximum of the
	//   shown window (rounded outwards to nice values), the scale with the unit in the name column. Where more points fall
	//   on one pixel column than can be seen, the column is drawn as its range (minimum to maximum).
	// The lane kind follows the type of the trace's last point (the first point of a run is `false` until the first
	// step); a boolean point reads 0 / 1 in a number lane and as no value in a choice lane.
	//   Logic lanes (T-201, D-065 Q6; TimingLane::logic): a bit as a timing bar (high while 1, low while 0), an int or real
	//   net as a step line like a number; on both, X is a hatched full-height bar in `warn` and Z a line at mid-level.
	// Cursors are vertical lines in the theme's selection (cursor 1) and highlight (cursor 2) colours, labelled 1 and 2.
	// With both set (T-229), a dimension arrow between them below the labels carries deltaText ("Δt = 3 s   1/Δt =
	// 0.3333 Hz") on the background colour, between the lines when it fits, else beside them; a
	// cursor outside the plot ends the arrow at the plot's edge without a head there.
	// The themes: the sheet's Dark, Light and Print tokens (background, grid, label, border) with eight lane colours
	// from them. Exports use Print (A15).
	class CIRCUIT_SIMULATOR_API TraceRenderer
	{
	public:
		enum class LaneKind
		{
			Empty,	// no point
			Bool,
			Choice,
			Number,
			Logic	// a logic bit lane (T-201); an int or real logic lane is a Number lane
		};

		static constexpr int kBarHeight = 26;		// px, a boolean or choice lane
		static constexpr int kNumberHeight = 64;	// px, a number lane
		static constexpr int kAxisHeight = 22;		// px, the time axis below the lanes
		static constexpr int kTopMargin = 4;		// px above the first lane
		static constexpr int kRightMargin = 14;		// px right of the plot
		static constexpr int kExportWidth = 1200;	// px, the default width of an export
		static constexpr double kMinWindow = 0.01;	// s, the narrowest window zoomTime gives (T-229)

		// Where things are for a size and a view.
		struct Layout
		{
			QRectF plot;				// the waveform area of all lanes (x: from .. to)
			std::vector<QRectF> lanes;	// per lane its row, name column included
			QRectF axis;				// the time axis row below the plot
			double from = 0.0;
			double to = 1.0;

			double xOf(double time) const;
			double timeAt(double x) const;
			// The lane at height `y`; -1 when none.
			int laneAt(double y) const;
		};

		TraceRenderer(std::vector<TimingLane> lanes, Theme::Kind theme);

		const std::vector<TimingLane>& lanes() const { return m_lanes; }
		static LaneKind kindOf(const Trace& trace);
		static int laneHeight(LaneKind kind);
		// The height that shows every lane at its height, with the axis.
		int preferredHeight() const;

		// T-235: the compact form of the logic block previews (LogicPreview.h): the name column at least
		// kCompactNameWidth px wide (else 90 px) and number lanes kCompactNumberHeight px high (else kNumberHeight).
		static constexpr int kCompactNameWidth = 36;
		static constexpr int kCompactNumberHeight = 52;
		void setCompact(bool compact) { m_compact = compact; }
		bool compact() const { return m_compact; }

		Layout layout(const QSizeF& size, const TimingView& view) const;
		// Background, names, grid, waveforms, axis and the view's cursors.
		void paint(QPainter& painter, const QSizeF& size, const TimingView& view) const;
		// The cursors alone (the Scope panel draws them over its cached image).
		void paintCursors(QPainter& painter, const Layout& layout, const std::vector<double>& cursors) const;

		// The value of lane `lane` at `time` as shown to the user (locale numbers with the unit, true / false, the
		// choice text; on a logic lane 1, 0, the number, X or Z); "-" before the lane's first point.
		QString valueText(std::size_t lane, double time) const;
		// The change of any boolean or choice lane, or of a number lane with few points, nearest to `time` within
		// `tolerance` s; nullopt when none. The Scope panel snaps its cursors to it.
		std::optional<double> nearestChange(double time, double tolerance) const;

		// Tick times from `from` to `to`: steps of 1, 2 or 5 x 10^n s, at most `maxTicks` of them (at least 2).
		static std::vector<double> niceTicks(double from, double to, int maxTicks);

		// T-229: a duration with 4 significant digits in s, ms or µs ("2.5 s", "25 ms"); a frequency in Hz, kHz or MHz;
		// the cursor distance as "Δt = <duration>   1/Δt = <frequency>" (the frequency of |Δt|, left out when Δt is 0).
		static QString durationText(double seconds);
		static QString frequencyText(double hertz);
		static QString deltaText(double seconds);

		// T-229: the window `width` s (0: all, taken as `end`) starting at `from`, zoomed by `factor` (< 1 narrower)
		// around the time `anchor`, which stays where it is: the width is kept within kMinWindow .. `end` (the recorded
		// end, at least kMinWindow), the start within 0 .. end - width.
		struct Zoom
		{
			double from = 0.0;
			double width = 1.0;
		};
		static Zoom zoomTime(double from, double width, double anchor, double factor, double end);

		// The diagram as SVG (size in px) and as an image.
		QByteArray svg(const QSize& size, const TimingView& view, const QString& title) const;
		QImage image(const QSize& size, const TimingView& view) const;

	private:
		void paintDelta(QPainter& painter, const Layout& layout, double first, double second) const;
		int heightOf(LaneKind kind) const;

		std::vector<TimingLane> m_lanes;
		std::vector<LaneKind> m_kinds;
		const Theme& m_theme;
		bool m_compact = false;
	};

	// The lane of `ref` in `frame` (its trace; unit V for a potential, A for a pin current), named `name`. An empty trace
	// when the frame does not record it. A logic pin (T-201) gives its net's trace, no unit and the net's type in `logic`.
	CIRCUIT_SIMULATOR_API TimingLane timingLane(const Frame& frame, const SignalRef& ref, const QString& name);

	// The lanes as CSV over the view's window: a time column and one column per lane, a row at the window's start and at
	// every change inside it up to the end (comma, decimal point, CRLF, UTF-8; cells true / false, 6 significant
	// digits, the choice text, empty before a lane's first point), as trace.exportCsv.
	CIRCUIT_SIMULATOR_API QByteArray timingCsv(const std::vector<TimingLane>& lanes, const TimingView& view);

	// The file content for `path` by its suffix: .svg and .png the diagram in the Print theme, `width` px wide (at least
	// 200) and as high as the lanes need; .csv as timingCsv; empty for another suffix (the commands refuse those first).
	// The commands write it with writeFileBytes (file/SafeWrite.h; render does not include file).
	CIRCUIT_SIMULATOR_API bool isTimingFile(const QString& path);	// .svg, .png or .csv
	CIRCUIT_SIMULATOR_API QByteArray timingFileBytes(const QString& path, const std::vector<TimingLane>& lanes, const TimingView& view, int width);
}

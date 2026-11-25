// @file PhasorRenderer.h
// @brief The phasor diagram (D9, D-060; T-177): the AC voltages and currents of a selected part or net as arrows in
// the complex plane with a table of magnitude and angle, headless with QPainter, for the Phasors panel and its SVG and
// PNG exports (phasor.export).
#pragma once

#include "CircuitSimulator_base.h"
#include "render/Theme.h"
#include "simulation/Compile.h"
#include <QByteArray>
#include <QCoreApplication>
#include <QImage>
#include <QSize>
#include <QString>
#include <complex>
#include <memory>
#include <vector>

class QPainter;

namespace CircuitSimulator
{
	struct Frame;

	// One arrow of the diagram. The entries are made once per selection (names and where the value comes from);
	// PhasorRenderer::update fills `value` and `shown` from every frame without allocating.
	struct Phasor
	{
		enum class Kind
		{
			Voltage,	// a pin voltage against N (a part) or a net's potential
			Current		// the current into a pin
		};

		QString name;			// the notation, e.g. "M1.U" (voltage) or "M1.U.i" (current)
		Kind kind = Kind::Voltage;
		int node = -1;			// voltage: the node (RuntimeModel::nodes)
		int component = -1;		// current: the component and its pin index
		int pin = -1;
		int colour = 0;			// palette index; a pin's voltage and current share it
		std::complex<double> value;	// RMS phasor (V or A), turned so that L1 of the first AC source is at 0 degrees
		bool shown = false;		// it has an AC value this frame
	};

	// Draws the phasors of one selection: a polar diagram (circles at the full and half scale, axes, 0/90/180/-90
	// degree labels) with voltages as solid arrows and currents as dashed arrows, and beside or below it a table that is
	// also the legend: per shown phasor a line sample in its colour, the name, the magnitude (SI prefix, V or A) and the
	// angle in degrees (-180 .. 180, counter-clockwise positive). Voltages and currents have separate auto scales
	// (niceScale of the largest magnitude: 1, 2 or 5 x 10^n), stated above the table; the outer circle is the full scale.
	// Angles are relative to L1 of the first AC source (the first component of behaviour Source with an AC potential on
	// a pin, that pin's phasor), so a 3~ source reads 0, -120 and 120 degrees.
	// What a selection shows:
	//   a part: the voltage of each pin against N (the part's own N pin, else the first node labelled N, else the
	//           reference), except the N pin itself and PE pins; then the current into each pin.
	//   a net:  its potential (against the reference) and the current into every pin on it: the node's ideal net as
	//           solved (I-045, D-053; ElectricalSolution::nets: wires, net labels, potentials, page references and ports
	//           across sheets and blocks, and the closed contacts of the frame), in model order; before the first
	//           solve the points joined by wire segments.
	// A phasor without an AC value (DC, a switched-off part, below 1e-6 of the largest of its kind) is left out. With
	// none left the diagram shows "No AC values" and the hint (setHint) instead.
	// Themes: the sheet's Dark, Light and Print tokens; the palette is L1, L2, L3, N, highlight, DC+, M and PE green.
	// Exports use Print (A15).
	class CIRCUIT_SIMULATOR_API PhasorRenderer
	{
		Q_DECLARE_TR_FUNCTIONS(PhasorRenderer)
	public:
		static constexpr int kExportWidth = 960;	// px, an export
		static constexpr int kExportHeight = 540;
		static constexpr double kRelativeFloor = 1e-6;	// of the largest of a kind: smaller phasors are left out
		static constexpr double kAbsoluteFloor = 1e-9;	// V or A

		explicit PhasorRenderer(Theme::Kind theme = Theme::Kind::Dark);

		void setTheme(Theme::Kind theme);
		Theme::Kind theme() const { return m_kind; }
		// The second line of the empty state, e.g. "Select a part or a wire while the simulation runs."
		void setHint(const QString& hint) { m_hint = hint; }
		// The heading above the table, e.g. "M1" or "Net K1.A1".
		void setTitle(const QString& title) { m_title = title; }
		const QString& title() const { return m_title; }

		// The phasors of the part at `part` (instance path in the frame's model) or of the ideal net of `node`, named in
		// `root` of `project` (the simulated block). False (and nothing selected) when the model has no such part or
		// node. Allocates; call once per selection or run, then update() per frame.
		bool selectPart(const Frame& frame, const Project& project, const QUuid& root, const InstancePath& part);
		bool selectNet(const Frame& frame, const Project& project, const QUuid& root, int node);
		// A net is selected and `frame` (same model) joins other points to it than the selection holds, e.g. a contact
		// switched: select the net again. No allocation.
		bool netChanged(const Frame& frame) const;
		void clear();
		// The model the selection was made for; null after clear().
		const std::shared_ptr<const RuntimeModel>& model() const { return m_model; }

		// The values of `frame` (the selection's model; another model shows nothing). No allocation.
		void update(const Frame& frame);

		const std::vector<Phasor>& phasors() const { return m_phasors; }
		// Shown phasors of a kind.
		int shownCount(Phasor::Kind kind) const;
		bool hasValues() const { return m_shownCount > 0; }
		// The full-scale magnitudes of the last update (0 without a phasor of the kind).
		double voltageScale() const { return m_scaleU; }
		double currentScale() const { return m_scaleI; }
		// True when the part's voltages were taken against an N node in the last update.
		bool againstNeutral() const { return m_againstN; }

		void paint(QPainter& painter, const QSizeF& size) const;
		QByteArray svg(const QSize& size, const QString& title) const;
		QImage image(const QSize& size) const;

		// The least of 1, 2, 5 x 10^n at or above `largest`; 1 for 0 or less.
		static double niceScale(double largest);
		// The angle of `value` in degrees, -180 < a <= 180 (0 for 0).
		static double degrees(std::complex<double> value);
		// "230 V", "1.5 A": measurementText with 4 significant digits.
		static QString magnitudeText(const Phasor& phasor);
		// "-120.0°" in the locale.
		static QString angleText(const Phasor& phasor);

	private:
		enum class Mode
		{
			None,
			Part,
			Net
		};

		void addCurrent(const Project& project, const QUuid& root, int component, int pin, int colour);

		std::vector<Phasor> m_phasors;
		std::shared_ptr<const RuntimeModel> m_model;
		Mode m_mode = Mode::None;
		Theme::Kind m_kind;
		QString m_title;
		QString m_hint;
		int m_shownCount = 0;
		double m_scaleU = 0;
		double m_scaleI = 0;
		bool m_againstN = false;
		std::vector<char> m_onNet;	// a net selection: the model nodes on it
		int m_netNode = -1;			// a net selection: its node
	};

	// .svg or .png.
	CIRCUIT_SIMULATOR_API bool isPhasorFile(const QString& path);
	// The file content for `path` by its suffix: the diagram of `renderer` in the Print theme, kExportWidth x
	// kExportHeight; empty for another suffix. The commands write it with writeFileBytes (file/SafeWrite.h).
	CIRCUIT_SIMULATOR_API QByteArray phasorFileBytes(const QString& path, const PhasorRenderer& renderer);
}

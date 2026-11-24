// @file PhasorPanel.h
// @brief The Phasors panel (06-ui-layout section 3 dock.phasor, D9; T-177): the phasor diagram of the selected part or
// wire while simulating (render/PhasorRenderer.h), live at frame rate, with its export.
#pragma once

#include "CircuitSimulator_base.h"
#include "render/PhasorRenderer.h"
#include "ui/ActionHub.h"
#include <QImage>
#include <QWidget>
#include <functional>
#include <memory>

class QTimer;

namespace CircuitSimulator
{
	class PhasorDiagram;

	// What it shows follows the session: while simulating, with exactly one element selected in a view of the simulated
	// tree (livePath), a part shows its pin voltages against N and its pin currents, a wire shows its net's potential and
	// the currents into the pins on that net (PhasorRenderer). Otherwise, and in a DC-only circuit, the diagram reads
	// "No AC values" with a hint what to do.
	// Layout: a tool row with the export button, then the diagram.
	//   phasor               this panel
	//   phasor.exportButton  QToolButton of phasor.export
	//   phasor.diagram       the diagram (PhasorDiagram), the cached image
	// Repaint (D-038): the selection is resolved and the frame's values read (PhasorRenderer::update, no allocation)
	// and the diagram drawn into its cached image at most once per kRepaintInterval and only while the panel is visible;
	// a hidden panel costs nothing per frame. The image is reused while its size stays.
	// Command (the session's registry, simulation mode):
	//   phasor.export {file?}  writes the diagram (the latest frame, the current selection) in the Print theme as .svg or
	//                          .png; without `file` the ribbon asks for one (test hook setFilePrompt).
	//                          command.badArgument (phasor.export, file) for another suffix; file.writeFailed.
	class CIRCUIT_SIMULATOR_API PhasorPanel : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr int kRepaintInterval = 16;	// ms, at most one render per frame (60 Hz)

		explicit PhasorPanel(ActionHub& hub, QWidget* parent = nullptr);
		~PhasorPanel() override;

		// The phasors of the last render (or prepare()).
		const PhasorRenderer& renderer() const { return m_renderer; }
		int shownCount(Phasor::Kind kind) const { return m_renderer.shownCount(kind); }

		// Resolves the selection when it changed and reads the latest frame into the renderer (render() does this).
		void prepare();
		// Writes the export by the suffix (see phasor.export).
		bool exportTo(const QString& path, Diagnostic& error);
		using FilePrompt = std::function<QString(const QString& suggested)>;
		void setFilePrompt(FilePrompt prompt) { m_prompt = std::move(prompt); }

		void setTheme(Theme::Kind kind);
		// Renders the diagram now (normally at most every kRepaintInterval ms, only while visible).
		void refresh();
		// How often the diagram was rendered into its cache (for the repaint budget tests).
		int renderCount() const { return m_renders; }
		PhasorDiagram& diagram() const { return *m_diagram; }

	protected:
		void showEvent(QShowEvent* event) override;

	private:
		friend class PhasorDiagram;

		void registerCommands();
		// The renderer's phasors for the session's selection (allocates; only after the selection, mode or run changed).
		void select();
		void selectionChanged();
		void scheduleRender();
		void render();

		ActionHub& m_hub;
		PhasorRenderer m_renderer;
		std::shared_ptr<const Frame> m_frame;	// the latest frame while simulating
		bool m_selectionDirty = true;
		bool m_dirty = true;
		int m_renders = 0;
		FilePrompt m_prompt;
		PhasorDiagram* m_diagram = nullptr;
		QTimer* m_timer = nullptr;
	};

	// The diagram widget of the Phasors panel: paints the cached image.
	class CIRCUIT_SIMULATOR_API PhasorDiagram : public QWidget
	{
		Q_OBJECT
	public:
		explicit PhasorDiagram(PhasorPanel& panel);

		const QImage& image() const { return m_image; }

	protected:
		void paintEvent(QPaintEvent* event) override;
		void resizeEvent(QResizeEvent* event) override;

	private:
		friend class PhasorPanel;
		PhasorPanel& m_panel;
		QImage m_image;
	};
}

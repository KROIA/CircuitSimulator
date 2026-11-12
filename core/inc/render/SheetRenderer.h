// @file SheetRenderer.h
// @brief Draws one sheet with QPainter (05-editor-architecture section 7). v0: layers 1 (paper, grid), 4 (wires,
// junction dots), 5 (stand-in symbols) and 6 (tags).
#pragma once

#include "render/Theme.h"
#include "simulation/Runtime.h"
#include <QRectF>

class QPainter;

namespace CircuitSimulator
{
	// The painter maps grid units to the device: the caller sets the transform, the renderer draws in grid units.
	// Sizes follow the web app at 20 px per grid (wire 2 px = 0.1 grid, tag 12 px = 0.6 grid).
	class CIRCUIT_SIMULATOR_API SheetRenderer
	{
	public:
		// `block` holds the sheet; all references must outlive the renderer.
		SheetRenderer(const Project& project, const Definition& block, Id sheet, const Theme& theme);

		// The frame to colour from (nullptr = edit mode) and the instance path of `block` in the frame's model.
		// Wires and leads take the colour of their potential label, else `dead`; a box is filled with `on`
		// while its part's `on` signal is true.
		void setFrame(const Frame* frame, const InstancePath& blockPath = {});
		// The grid can be switched off (e.g. when zoomed out); the theme decides too.
		void setGridVisible(bool visible) { m_gridVisible = visible; }
		// Benchmark only (T-030): stand-ins at the web app's symbol complexity (about 8 strokes, 1 fill and 2 texts
		// per part: five more strokes inside the box and the first pin's name) until real symbols are drawn.
		void setBenchSymbols(bool on) { m_benchSymbols = on; }
		// Texts (tags) can be switched off; the sheet view does so at very low zoom (T-032).
		void setTextsVisible(bool visible) { m_textsVisible = visible; }

		// Draws everything that touches `visible` (grid units).
		void paint(QPainter& painter, const QRectF& visible) const;

	private:
		const Project& m_project;
		const Definition& m_block;
		Id m_sheet;
		const Theme& m_theme;
		const Frame* m_frame = nullptr;
		InstancePath m_blockPath;
		bool m_gridVisible = true;
		bool m_benchSymbols = false;
		bool m_textsVisible = true;
	};
}

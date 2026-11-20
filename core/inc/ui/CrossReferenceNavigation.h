// @file CrossReferenceNavigation.h
// @brief Jumps along a cross-reference (T-116, D-045 Q2): a double click on a contact mirror row, a follower's
// "/sheet.column" text or a page reference's partner text shows the place it names.
#pragma once

#include "commands/ProjectSession.h"
#include "render/HitTest.h"
#include <QPointF>
#include <optional>

namespace CircuitSimulator
{
	class SheetView;

	// The cross-reference text (HitTest::crossReferenceAt, T-111) at the viewport point `viewport` of the sheet `view`
	// shows; nullopt when there is none, also below the text zoom (SheetView::kTextMinZoom), where none is drawn.
	CIRCUIT_SIMULATOR_API std::optional<CrossReferenceHit> crossReferenceUnder(const SheetView& view, const QPointF& viewport);

	// Shows the place `hit` names in `view`: another sheet of the shown block becomes the view's location at the same
	// instance path (one step of the view's history, so view.back returns; the session follows when the view is the
	// current one), then the target is brought into view (SheetView::bringIntoView, T-135) and the target pulses (SheetView::attend; parts
	// only). In edit mode, with `session` and the view current, the target (the contact, the driver or the partner
	// label) becomes the selection. False (nothing changes) when the hit's sheet is not a schematic sheet of the shown
	// block.
	CIRCUIT_SIMULATOR_API bool followCrossReference(SheetView& view, const CrossReferenceHit& hit, ProjectSession* session);
}

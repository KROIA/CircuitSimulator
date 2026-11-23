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
	// current one), then the target is brought into view (SheetView::bringIntoView, T-135) and the target pulses (SheetView::attend; a part
	// or a label). In edit mode, with `session` and the view current, the target (the contact, the driver or the partner
	// label) becomes the selection; in simulation mode the selection is cleared, so the pulse marks it (T-158). False (nothing changes) when the hit's sheet is not a schematic sheet of the shown
	// block.
	CIRCUIT_SIMULATOR_API bool followCrossReference(SheetView& view, const CrossReferenceHit& hit, ProjectSession* session);

	// The page reference label with at least one partner at the viewport point `viewport` of the sheet `view` shows
	// (T-156); 0 when there is none.
	CIRCUIT_SIMULATOR_API Id pageReferenceUnder(const SheetView& view, const QPointF& viewport);
	// The status hint over the page reference `label` of `block` (T-156); empty when `block` has no such label.
	CIRCUIT_SIMULATOR_API QString pageReferenceHint(const Definition* block, Id label);

	// Ctrl+click along page references, shared by the select tool (T-156) and the operate tool (T-158). follow() jumps
	// from `label` to CrossReferences::nextPageReference(label, previous): on the label jumped from last the partner
	// after the one reached then (so several partners cycle), else the first partner after the label. The jump is
	// followCrossReference's (another sheet is one history step; the partner is brought into view, selected in edit
	// mode and pulsed). False (nothing changes) when the label has no partner on a schematic sheet.
	class CIRCUIT_SIMULATOR_API PageReferenceJumps
	{
	public:
		bool follow(SheetView& view, Id label, ProjectSession* session);

	private:
		Id m_from = 0;	// the page reference the last jump started on, and the one it reached
		Id m_to = 0;
	};
}

// @file CrossReferenceNavigation.cpp
// @brief crossReferenceUnder and followCrossReference (T-116): the cross-reference jump of the select and operate tools.
#include "ui/CrossReferenceNavigation.h"
#include "ui/SheetView.h"

namespace CircuitSimulator
{
	std::optional<CrossReferenceHit> crossReferenceUnder(const SheetView& view, const QPointF& viewport)
	{
		const Project* project = view.project();
		const Definition* block = project ? project->definition(view.block()) : nullptr;
		if (!block || view.zoom() < SheetView::kTextMinZoom)	// the texts are not drawn
			return std::nullopt;
		return crossReferenceAt(*project, *block, view.sheet(), view.toGrid(viewport));
	}

	bool followCrossReference(SheetView& view, const CrossReferenceHit& hit, ProjectSession* session)
	{
		const Project* project = view.project();
		const QUuid block = view.block();
		const Definition* definition = project ? project->definition(block) : nullptr;
		const Sheet* target = definition ? definition->sheet(hit.sheet) : nullptr;
		if (!target || target->kind != Sheet::Kind::Schematic)
			return false;
		const bool current = session && view.isCurrent();
		if (hit.sheet != view.sheet())
		{
			view.setLocation(block, hit.sheet, false, view.instancePath());	// one history step
			if (current)
				session->setLocation(view.block(), view.sheet(), view.instancePath());
		}
		// The target comes into view as a message's element does (T-135); else its point is centred.
		if (!view.bringIntoView({ hit.target }))
			view.setOrigin(hit.point - QPointF(view.width(), view.height()) / 2 / view.pixelsPerGrid());
		if (current)
			session->setSelection(session->context().simulating() ? std::vector<Id>{} : std::vector<Id>{ hit.target });
		view.attend(hit.target);
		return true;
	}
}

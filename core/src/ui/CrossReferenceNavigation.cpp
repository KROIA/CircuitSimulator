// @file CrossReferenceNavigation.cpp
// @brief crossReferenceUnder and followCrossReference (T-116): the cross-reference jump of the select and operate tools;
// the Ctrl+click along page references (T-156, T-158).
#include "ui/CrossReferenceNavigation.h"
#include "model/CrossReferences.h"
#include "ui/SheetView.h"
#include <QCoreApplication>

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

	Id pageReferenceUnder(const SheetView& view, const QPointF& viewport)
	{
		const Project* project = view.project();
		const Definition* block = project ? project->definition(view.block()) : nullptr;
		if (!block || !block->sheet(view.sheet()))
			return 0;
		const Id hit = view.elementAt(viewport);
		const Label* label = hit != 0 ? block->label(hit) : nullptr;
		if (!label || label->kind != Label::Kind::PageReference)
			return 0;
		const PageReferenceCrossReference* reference = crossReferences(*project, *block)->pageReference(hit);
		return reference && !reference->partners.empty() ? hit : 0;
	}

	QString pageReferenceHint(const Definition* block, Id label)
	{
		const Label* found = block && label != 0 ? block->label(label) : nullptr;
		if (!found)
			return QString();
		return QCoreApplication::translate("CircuitSimulator::SelectTool", "Page reference %1: Ctrl+click goes to its counterpart, Back returns").arg(found->name);
	}

	bool PageReferenceJumps::follow(SheetView& view, Id label, ProjectSession* session)
	{
		const Project* project = view.project();
		const Definition* block = project ? project->definition(view.block()) : nullptr;
		if (!block || !block->sheet(view.sheet()))
			return false;
		const std::shared_ptr<const CrossReferences> references = crossReferences(*project, *block);
		const PageReferenceCrossReference* target = references->nextPageReference(label, label == m_from ? m_to : Id(0));
		if (!target)
			return false;
		CrossReferenceHit hit;
		hit.kind = CrossReferenceHit::Kind::PageReference;
		hit.source = label;
		hit.target = target->label;
		hit.sheet = target->place.sheet;
		hit.point = target->place.point;
		hit.location = target->place.location;
		if (!followCrossReference(view, hit, session))
			return false;
		m_from = label;
		m_to = target->label;
		return true;
	}
}

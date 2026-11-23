// @file InstanceLabels.cpp
// @brief The movable texts of placed parts (T-134, T-133, D-055): where they are drawn, which one lies under a point,
// and the links a selected part draws to them. Offsets are in the part's own frame.
#include "render/HitTest.h"
#include "model/Binding.h"
#include "render/AnimationState.h"
#include "render/SheetRenderer.h"
#include "CrossReferenceLayout.h"
#include "Geometry.h"
#include "SymbolPainter.h"
#include <algorithm>
#include <map>

namespace CircuitSimulator
{
	namespace Painting
	{
		QPointF labelOffset(const Instance& instance, const QString& key)
		{
			const auto found = instance.texts.find(key);
			return found != instance.texts.end() ? found->second.offset : QPointF();
		}

		bool labelHidden(const Instance& instance, const QString& key)
		{
			const auto found = instance.texts.find(key);
			return found != instance.texts.end() && found->second.hidden;
		}
	}

	QPointF labelOffsetToSheet(const Instance& instance, const QPointF& offset)
	{
		return Geometry::toSheetVector(instance, offset);
	}

	QPointF labelOffsetFromSheet(const Instance& instance, const QPointF& sheetVector)
	{
		return Geometry::toPartVector(instance, sheetVector);
	}

	std::vector<InstanceLabel> instanceLabels(const Project& project, const Definition& block, Id sheet, const QString& standard, Id only)
	{
		using namespace Painting;
		std::vector<InstanceLabel> labels;
		const Sheet* shown = block.sheet(sheet);
		if (!shown)
			return labels;
		const std::shared_ptr<const CrossReferenceLayout> layout = crossReferenceLayout(project, block, sheet, standard);
		const QString tagKey = QStringLiteral("tag");
		std::map<QUuid, Symbol> generated;
		for (const Instance& instance : shown->instances())
		{
			if (only != 0 && instance.id() != only)
				continue;
			// The language only names a block's title, which is a shape, not a text field.
			const Symbol* symbol = drawnSymbol(project, project.definition(instance.definition), standard, QStringLiteral("en"), 0.0, generated);
			if (!symbol)
				continue;	// a stand-in box: its texts stay where they are
			const auto designationFound = layout->designations.find(instance.id());
			const QString designation = designationFound != layout->designations.end() ? designationFound->second : QString();
			const bool unbound = isUnboundFollower(project, instance);
			const int turns = ((instance.rotation / 90) % 4 + 4) % 4;
			bool tagShown = false;
			for (const SymbolText& field : symbol->texts)
			{
				const bool tagField = field.text.contains(QLatin1String("{tag}"));
				tagShown = tagShown || tagField;
				if (labelHidden(instance, field.key))
					continue;
				const QString text = unbound && tagField ? unboundText() : instanceText(project, block, instance, field.text, nullptr, {}, &designation).trimmed();
				if (text.isEmpty())
					continue;
				const QPointF offset = labelOffset(instance, field.key);
				InstanceLabel label;
				label.kind = tagField ? InstanceLabel::Kind::Tag : InstanceLabel::Kind::Field;
				label.instance = instance.id();
				label.key = field.key;
				label.box = uprightTextBox(Geometry::toSheet(instance, field.position + offset), text, orientAnchor(field.anchor, turns, instance.mirrored),
										   field.size > 0 ? field.size : kLabelSize, QFont::DemiBold);
				label.offset = offset;
				labels.push_back(label);
			}
			if (!tagShown && (!designation.isEmpty() || unbound) && !labelHidden(instance, tagKey))
			{
				const QPointF offset = labelOffset(instance, tagKey);
				InstanceLabel label;
				label.kind = InstanceLabel::Kind::Tag;
				label.instance = instance.id();
				label.key = tagKey;
				label.box = uprightTextBox(Geometry::toSheet(instance, QPointF(symbol->bounds.right() + kTagGap, 0) + offset), unbound ? unboundText() : designation,
										   orientAnchor(TextAnchor::Left, turns, instance.mirrored), kLabelSize, QFont::DemiBold);
				label.offset = offset;
				labels.push_back(label);
			}
		}

		// The cross-reference texts, drawn after the parts' texts: a driver's mirror as one, a follower's "/1.3".
		const auto add = [&](InstanceLabel::Kind kind, Id id, const QRectF& box) {
			if (only != 0 && id != only)
				return;
			const Instance* instance = block.instance(id);
			if (!instance)
				return;
			InstanceLabel label;
			label.kind = kind;
			label.instance = id;
			label.key = crossReferenceTextKey();
			label.box = box;
			label.offset = labelOffset(*instance, label.key);
			labels.push_back(label);
		};
		for (const ContactMirrorLook& mirror : layout->mirrors)
			add(InstanceLabel::Kind::ContactMirror, mirror.driver, mirror.bounds);
		for (const CrossReferenceText& text : layout->texts)
			if (text.kind == CrossReferenceText::Kind::Driver)
				add(InstanceLabel::Kind::CrossReference, text.source, text.box);
		return labels;
	}

	std::optional<InstanceLabel> instanceLabelAt(const Project& project, const Definition& block, Id sheet, const QPointF& point, const QString& standard)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const std::vector<InstanceLabel> labels = instanceLabels(project, block, sheet, standard);
		for (auto it = labels.rbegin(); it != labels.rend(); ++it)
		{
			if (!it->box.contains(point))
				continue;
			const bool text = it->kind == InstanceLabel::Kind::Field || it->kind == InstanceLabel::Kind::Tag;
			if (const Instance* instance = block.instance(it->instance); text && instance && drawingBounds(project, *instance, standard).contains(it->box.center()))
				continue;	// inside its part's drawing: the press takes the part
			return *it;
		}
		return std::nullopt;
	}

	std::vector<LabelLink> labelLinks(const Project& project, const Definition& block, Id sheet, const std::vector<Id>& selection, const QString& standard)
	{
		std::vector<LabelLink> links;
		const Sheet* shown = block.sheet(sheet);
		if (selection.size() != 1 || !shown || block.sheetOf(selection.front()) != shown)
			return links;
		const Instance* instance = block.instance(selection.front());
		if (!instance)
			return links;
		const QPointF origin(instance->position);
		for (const InstanceLabel& label : instanceLabels(project, block, sheet, standard, instance->id()))
		{
			if (label.key != Painting::crossReferenceTextKey() && label.offset.isNull())
				continue;
			const QPointF nearest(std::clamp(origin.x(), label.box.left(), label.box.right()), std::clamp(origin.y(), label.box.top(), label.box.bottom()));
			links.push_back({ label.instance, label.key, label.box, QLineF(origin, nearest) });
		}
		return links;
	}
}

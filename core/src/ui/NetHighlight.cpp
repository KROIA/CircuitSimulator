// @file NetHighlight.cpp
// @brief The net highlight of the sheet view (T-132): view.highlightNet (H) and SheetView's highlightNet, picking and
// overlay. The net comes from sheetNet (model/Wires), the same nets edit.selectConnection uses.
#include "render/HitTest.h"
#include "ui/SheetView.h"
#include <QPainter>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kPickPixels = 6;				// a pin is picked within this many pixels (at least 0.4 grid)
		constexpr double kWirePixels = 8;				// pen of a highlighted wire
		constexpr double kPinRadiusPixels = 6;			// disc on a highlighted pin
		constexpr double kLabelPenPixels = 2;			// outline of a highlighted label
		constexpr double kLabelMargin = 0.2;			// grid units around a highlighted label's box
		constexpr float kWireAlpha = 0.55f;
		constexpr float kFillAlpha = 0.35f;

		QVariantList idList(const std::vector<Id>& ids)
		{
			QVariantList list;
			for (Id id : ids)
				list.append(qulonglong(id));
			return list;
		}
	}

	const SheetNet* SheetView::netHighlight() const
	{
		if (!m_netHighlight || m_netHighlight->block != block() || m_netHighlight->sheet != sheet())
			return nullptr;
		return &m_netHighlight->net;
	}

	bool SheetView::highlightNet(Id element)
	{
		const Definition* definition = blockDefinition();
		const Sheet* on = definition ? definition->sheetOf(element) : nullptr;
		if (!on || on->id() != sheet())
			return false;
		SheetNet net = sheetNet(*m_project, *definition, element);
		if (net.empty())
			return false;
		endNetPicking();
		m_netHighlight = NetHighlight{ block(), sheet(), std::move(net) };
		update();
		return true;
	}

	bool SheetView::highlightNet(const PinRef& pin)
	{
		const Definition* definition = blockDefinition();
		const Sheet* on = definition ? definition->sheetOf(pin.instance) : nullptr;
		const Instance* instance = definition ? definition->instance(pin.instance) : nullptr;
		const Definition* part = instance ? m_project->definition(instance->definition) : nullptr;
		if (!on || on->id() != sheet() || !part || !pinOf(*m_project, *part, pin.pin))
			return false;
		SheetNet net = sheetNet(*m_project, *definition, pin);
		if (net.empty())
			return false;
		endNetPicking();
		m_netHighlight = NetHighlight{ block(), sheet(), std::move(net) };
		update();
		return true;
	}

	bool SheetView::highlightNetAt(const QPointF& viewport)
	{
		const Definition* definition = blockDefinition();
		if (!definition)
			return false;
		const Id hit = elementAt(viewport);
		if (hit != 0 && definition->label(hit))
			return highlightNet(hit);
		const double pick = std::max(0.4, kPickPixels / pixelsPerGrid());
		if (const std::optional<PinHit> pin = nearestPin(*m_project, *definition, sheet(), toGrid(viewport), pick))
			return highlightNet(pin->pin);
		return hit != 0 && definition->wire(hit) && highlightNet(hit);
	}

	void SheetView::armNetHighlight()
	{
		m_netHighlight.reset();
		m_netPicking = true;
		setCursor(Qt::PointingHandCursor);
		emit statusHintChanged(tr("Highlight net: click a wire, pin or label. Esc cancels."));
		update();
	}

	void SheetView::endNetPicking()
	{
		if (!m_netPicking)
			return;
		m_netPicking = false;
		toolStateChanged();	// the tool's cursor and hint
	}

	void SheetView::clearNetHighlight()
	{
		endNetPicking();
		if (!m_netHighlight)
			return;
		m_netHighlight.reset();
		update();
	}

	void SheetView::paintNetHighlight(QPainter& painter, const Theme& theme) const
	{
		const SheetNet* net = netHighlight();
		const Definition* definition = blockDefinition();
		if (!net || !definition || m_tool->previewBlock())	// a drag shows the sheet as it will be: the net may differ
			return;
		const double pixel = 1 / pixelsPerGrid();
		QColor wireColour = theme.hl;
		wireColour.setAlphaF(kWireAlpha);
		QColor fill = theme.hl;
		fill.setAlphaF(kFillAlpha);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setBrush(Qt::NoBrush);
		painter.setPen(QPen(wireColour, kWirePixels * pixel, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		for (Id id : net->wires)
			if (const Wire* wire = definition->wire(id))
			{
				QPolygonF line;
				for (const QPoint& point : wire->points)
					line.append(QPointF(point));
				painter.drawPolyline(line);
			}
		painter.setPen(QPen(theme.hl, kLabelPenPixels * pixel));
		painter.setBrush(fill);
		for (Id id : net->labels)
			if (const Label* label = definition->label(id))
				painter.drawRect(labelBounds(*label).adjusted(-kLabelMargin, -kLabelMargin, kLabelMargin, kLabelMargin));
		painter.setBrush(wireColour);
		const double radius = kPinRadiusPixels * pixel;
		for (const PinRef& ref : net->pins)
		{
			const Instance* instance = definition->instance(ref.instance);
			const Definition* part = instance ? m_project->definition(instance->definition) : nullptr;
			const std::optional<PinDecl> pin = part ? pinOf(*m_project, *part, ref.pin) : std::nullopt;
			if (pin)
				painter.drawEllipse(QPointF(instance->pinPosition(*pin)), radius, radius);
		}
		painter.restore();
	}

	void addViewHighlightNetCommand(CommandRegistry& registry, std::function<SheetView*()> view)
	{
		CommandInfo info;
		info.id = QStringLiteral("view.highlightNet");
		info.description = QStringLiteral(QT_TRANSLATE_NOOP(
			"Commands", "Highlights the whole net of the wire, pin or label under the mouse on this sheet: its wires, pins, labels and page references; without one, the next click picks it. Esc or the next click clears it."));
		info.arguments = { { QStringLiteral("element"), ArgumentInfo::Type::Id, false, QStringLiteral("wire or label id on the shown sheet; default: under the mouse") } };
		info.flags = CommandFlag::EditMode | CommandFlag::SimulationMode;
		info.title = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Highlight Net"));
		info.defaultShortcut = QKeySequence(Qt::Key_H);
		registry.add(
			info, [view](const CommandContext&) { return view() && view()->project(); },
			[view](CommandContext&, const QVariantMap& arguments) {
				SheetView* shown = view();
				CommandResult result;
				bool done = false;
				if (arguments.contains(QStringLiteral("element")))
				{
					const Id element = Id(arguments.value(QStringLiteral("element")).toULongLong());
					done = shown->highlightNet(element);
					if (!done)
					{
						Diagnostic refusal;
						refusal.source = Diagnostic::Source::Edit;
						refusal.code = QStringLiteral("edit.unknownElement");
						refusal.arguments = QStringList{ QString::number(element) };
						result.ok = false;
						result.diagnostics.push_back(refusal);
						return result;
					}
				}
				else if (shown->netHighlightArmed())
					shown->clearNetHighlight();	// pressed again: no picking
				else
				{
					if (const std::optional<QPointF> pointer = shown->pointer())
						done = shown->highlightNetAt(*pointer);
					else
					{
						// The mouse is elsewhere (the context menu, the keyboard): the first selected wire or label.
						const Definition* block = shown->project()->definition(shown->block());
						for (Id id : shown->selection())
							if (block && (block->wire(id) || block->label(id)) && shown->highlightNet(id))
							{
								done = true;
								break;
							}
					}
					if (!done)
						shown->armNetHighlight();	// the next click picks
				}
				QVariantMap data;
				if (const SheetNet* net = shown->netHighlight())
				{
					data.insert(QStringLiteral("wires"), idList(net->wires));
					data.insert(QStringLiteral("labels"), idList(net->labels));
					QVariantList pins;
					for (const PinRef& pin : net->pins)
						pins.append(QVariant(QVariantList{ qulonglong(pin.instance), qulonglong(pin.pin) }));
					data.insert(QStringLiteral("pins"), pins);
				}
				data.insert(QStringLiteral("armed"), shown->netHighlightArmed());
				result.data = data;
				return result;
			});
	}
}

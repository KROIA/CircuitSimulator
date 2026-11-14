// @file LabelTool.h
// @brief The label tool (B3, D-045 Q9; T-113): places net labels, page references and potentials with edit.placeLabel,
// the name typed in place with completion.
#pragma once

#include "ui/ActionHub.h"
#include "ui/SheetTool.h"
#include "ui/ShapeTools.h"
#include <QPoint>
#include <QStringList>
#include <optional>

namespace CircuitSimulator
{
	// Edit mode only. The point snaps to a pin nearby, else to the nearest grid point (WireTool::snap); a label point
	// connects like a pin, so a label on a wire end or a pin joins that net.
	// - With a name set (setName, tool.netLabel {name}): each click places a label of that name.
	// - Without: a click opens the in-place editor (SheetView::editText) at the point, holding the last name placed and
	//   offering nameSuggestions(); Enter places the label (edit.placeLabel, one undo step; an empty name is refused
	//   with edit.badLabelName), Esc drops it.
	// The placed label becomes the selection. R turns the label by 90 degrees (where its text goes). The preview is the
	// label as it will be drawn. Esc or a right click returns to the select tool (tool.select).
	class CIRCUIT_SIMULATOR_API LabelTool : public SheetTool
	{
	public:
		LabelTool(ActionHub& hub, Label::Kind kind);

		Label::Kind kind() const { return m_kind; }
		// The command argument of the kind: "net", "pageReference" or "potential".
		static QString kindName(Label::Kind kind);
		void setName(const QString& name);
		const QString& name() const { return m_name; }
		int rotation() const { return m_rotation; }
		// The names the editor offers: PE, N, L1, L2, L3, then the other label names of the project's definitions, sorted.
		static QStringList nameSuggestions(const Project& project);

		void activate(SheetView& view) override;
		void deactivate(SheetView& view) override;
		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseMove(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		bool keyPress(SheetView& view, QKeyEvent* event) override;
		bool shortcutOverride(SheetView& view, QKeyEvent* event) override;
		void paintOverlay(const SheetView& view, QPainter& painter) const override;
		QCursor cursor() const override;
		QString statusHint() const override;

	private:
		bool active() const;
		void place(const QPoint& point, const QString& name);
		void updateGhost();

		ActionHub& m_hub;
		Label::Kind m_kind;
		QString m_name;		// set: placed without asking
		QString m_lastName;	// the editor's default
		int m_rotation = 0;
		std::optional<QPoint> m_mouse;	// snapped
		ToolGhost m_ghost;
	};
}

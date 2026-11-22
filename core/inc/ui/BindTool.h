// @file BindTool.h
// @brief The bind tool (05-editor-architecture, section 4; 02 section 5; 01 rule 3; T-043; web app startBind,
// bindTarget): binds contacts to the device of a coil through edit.bindDevice.
#pragma once

#include "ui/ActionHub.h"
#include "ui/SheetTool.h"
#include <QPointF>
#include <optional>

namespace CircuitSimulator
{
	// Armed with a source instance (setSource, the command tool.bind); edit mode only. Roles: model/Binding.h.
	// - Source a driver (coil, timer, pushbutton): a click on a contact binds the contact to the source's device;
	//   with Shift the tool stays armed so several contacts can be bound, without Shift it returns to the select
	//   tool. One edit.bindDevice (one undo step) per click; a contact already on that device is left alone.
	//   Sticky (setSticky, "Link Contacts..." of a pushbutton or switch, T-162): the tool stays armed after each
	//   bound contact without Shift, until Esc, a right click or a click on empty space.
	// - Source a contact: a click on a driver binds the contact to the driver's device and returns to select.
	// - A click on empty space, a right click or Esc returns to the select tool (tool.select); a click on a part
	//   that is no target does nothing.
	// The overlay draws a dashed rubber band from the source's origin to the mouse and a dashed backdrop on every
	// valid target of the shown sheet. The source stays the selection, so the renderer shows its links.
	class CIRCUIT_SIMULATOR_API BindTool : public SheetTool
	{
	public:
		explicit BindTool(ActionHub& hub);

		// Arms the tool with an instance of the session's current block; false (tool unchanged) when it is not
		// bindable (BindRole::None) or unknown.
		bool setSource(Id instance);
		Id source() const { return m_source; }
		// Stays armed after binding (see above) until the tool is left; setSource does not change it.
		void setSticky(bool sticky) { m_sticky = sticky; }
		bool sticky() const { return m_sticky; }
		// `instance` of the current block is a valid target for the source.
		bool isTarget(Id instance) const;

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
		const Definition* block() const;
		const Instance* sourceInstance() const;
		bool active() const;
		void leave();

		ActionHub& m_hub;
		Id m_source = 0;
		bool m_sticky = false;
		std::optional<QPointF> m_mouse;	// grid; none until the mouse is over the view
	};
}

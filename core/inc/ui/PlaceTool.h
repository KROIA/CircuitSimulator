// @file PlaceTool.h
// @brief The place tool (05-editor-architecture, section 4; T-042; web app ghost and place): a ghost of the part
// follows the mouse, a click places it through edit.place. Also the part actions of the Insert tab and the part
// shortcuts (D-039 Q5).
#pragma once

#include "model/Project.h"
#include "render/Theme.h"
#include "ui/ActionHub.h"
#include "ui/SheetTool.h"
#include <QIcon>
#include <QKeySequence>
#include <QPoint>
#include <QUuid>
#include <map>
#include <vector>

class QAction;

namespace CircuitSimulator
{
	// Armed with a definition (setDefinition, the command tool.place {definition}); edit mode only.
	// - A ghost of the part at 50 % opacity, in the selection colour, follows the mouse snapped to the grid.
	// - R turns the ghost clockwise by 90 degrees (the view claims R from the window's edit.rotate shortcut).
	// - A left click runs edit.place with the definition, the grid point and the rotation: the part gets its tag
	//   (K1, K2, ...), a definition of a library is embedded, a wire under a pin is split (all edit.place, T-038).
	//   The placed part becomes the selection; the tool stays armed for the next one.
	// - Esc or a right click returns to the select tool (tool.select), as the web app does.
	class CIRCUIT_SIMULATOR_API PlaceTool : public SheetTool
	{
	public:
		static constexpr double kGhostOpacity = 0.5;

		explicit PlaceTool(ActionHub& hub);

		// Arms the tool with a definition of the session's project, else of one of its libraries, given by id or
		// English name (as edit.place takes it): a part, or a block other than the root (T-070). Keeps the ghost's
		// rotation. False when there is no such definition.
		bool setDefinition(const QString& definition);
		QUuid definition() const { return m_definition; }
		// Rotation of the ghost and of the next part, in degrees clockwise.
		int rotation() const { return m_rotation; }
		// Grid point of the ghost; shown once the mouse moved over the view (or was there on activation).
		QPoint ghostPosition() const { return m_position; }
		bool ghostVisible() const { return m_visible; }
		// The ghost reaches outside the frame's drawing area (page mode, T-136): the status hint says that a click
		// there is refused (edit.place refuses with edit.outsideFrame, reported in the status bar).
		bool ghostOutside() const { return m_outside; }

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

		// The default part shortcuts of the web app (D-039 Q5), keyed by the definition id of the standard library:
		// 1 DC supply, 2 pushbutton NO, 3 pushbutton NC, 4 switch NO, 5 switch NC, 6 coil, 7 aux contact NO, 8 aux
		// contact NC, 9 timer on-delay, 0 timer off-delay, G mains 3/N/PE, E earth, T transformer 1~, Q main switch
		// 3-pole, K main contacts 3-pole, L lamp, M motor DC / 1~, D motor 3~ Y/Delta. The settings dialog's "Part
		// shortcuts" make them editable (T-052).
		static const std::map<QUuid, QKeySequence>& defaultPartShortcuts();

		// One action per part definition of `library`, in Insert-tab order: grouped by category in the order of D-058
		// (sources, switches and pushbuttons, contactors and relays, loads, transformers; others after them by key),
		// within a category in the web app's order (contactors and relays: coil, main contacts, aux contacts, timers).
		// Contact variants (Definition::variantOf, T-162) are not listed: they are reached through the part's contact
		// count; logic variants (the clock with enable, T-198; a gate variant a project embeds from before T-234) are. The logic library's
		// categories (logic.gates "Gates", logic.operate "Operating and display") follow the electrical ones. Object
		// name "tool.place.<definition id without braces>", text the part name in the UI language, icon a thumbnail of
		// its symbol (renderThumbnail, in the dark or light theme as the palette is), shortcut: the part's setting in
		// AppSettingsStore (default from defaultPartShortcuts; the parts are registered there; a changed setting applies
		// at once). A trigger runs tool.place {definition}. Each action is enabled while tool.place is. `category` is
		// the shown category name.
		struct PartAction
		{
			QString category;
			QAction* action = nullptr;
		};
		static std::vector<PartAction> createPartActions(ActionHub& hub, const Project& library, QObject* parent);
		// The part definitions of `project` in Insert-tab order (see createPartActions), without contact and setting-range
		// variants (logic variants are listed).
		static std::vector<const Definition*> sortedParts(const Project& project);
		// The shown name of a part's category in `language` (D-058, T-161): the standard keys have fixed names (sources
		// "Sources", manualControls "Switches and pushbuttons", contactorsTimers "Contactors and relays", loads "Loads",
		// transformers "Transformers", blocks "Blocks"; translated in context PlaceTool), so older files and user
		// libraries that carry an earlier name of a standard key ("Manual controls", "Contactors & timers") show the
		// current one. Any other key shows the part's categoryName, else the key; a block "Blocks"; none "Other".
		static QString categoryName(const Definition& part, const QString& language);
		// A thumbnail of the part's symbol in `theme` (renderThumbnail), `pixels` square. A block needs `source`, the project or
		// library it is listed from, for its pins (T-070).
		static QIcon partIcon(const Definition& part, Theme::Kind theme, int pixels = kThumbnailPixels, const Project* source = nullptr);
		// Draws the icons of part actions (createPartActions) again in `theme`, e.g. after a theme switch (T-044).
		static void setPartIcons(const std::vector<PartAction>& actions, const Project& library, Theme::Kind theme);
		static constexpr int kThumbnailPixels = 64;	// icon source; the ribbon scales it down

	private:
		const Definition* findDefinition(const QString& text) const;
		void buildGhost(const Definition& definition);
		bool active() const;
		void leave();
		// Sets m_position and m_outside for the ghost at `position` on the sheet of `view`; true when either changed.
		bool moveGhost(const SheetView& view, const QPoint& position);

		ActionHub& m_hub;
		QUuid m_definition;
		QString m_name;		// shown in the status hint
		int m_rotation = 0;
		QPoint m_position;
		bool m_visible = false;
		bool m_outside = false;
		Project m_ghost;	// the definition and a block with one instance of it at the origin
		QUuid m_ghostBlock;
		Id m_ghostSheet = 0;
		Id m_ghostInstance = 0;
	};
}

// @file SheetToolSet.h
// @brief The sheet tools of the main window (T-226): operate, select, wire, place, bind and insert tools, their
// commands and enabled conditions, the move-mode commands and the part actions of the standard libraries.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/CommandRegistry.h"
#include "ui/PlaceTool.h"
#include <functional>
#include <memory>
#include <vector>

class QWidget;

namespace CircuitSimulator
{
	class ActionHub;
	class BindTool;
	class InsertTools;
	class OperateTool;
	class ProjectSession;
	class SelectTool;
	class SheetTool;
	class SheetView;
	class WireTool;

	// One set per window, shared by all its sheet views. The commands tool.select (V), tool.wire (W), tool.place
	// {definition}, tool.bind (B) {instance?}, tool.linkContacts {instance?}, insert.part (the component browser's name
	// for tool.place) and the insert tools' commands (InsertTools::addCommands) set the tool of the current view. While
	// simulating every view operates (OperateTool); back in edit mode they select again.
	// tool.select is the select tool (T-041), tool.wire the wire tool (T-042), tool.place {definition} the place tool
	// armed with a part, by id or English name (the action alone re-arms the last part), tool.bind {instance?} the bind
	// tool armed with a coil or contact, default the only selected instance (enabled for one selected coil or contact,
	// T-043). edit.unbind is enabled for a bound contact in the selection.
	// Each part of the standard libraries has a window action (PlaceTool::createPartActions) "tool.place.<definition id
	// without braces>"; the part shortcuts (1-0, G, E, T, Q, K, L, M, D) are window shortcuts of these actions. The
	// parts have no ribbon buttons (T-127) except the three Port parts in the Insert tab's group "Block".
	class CIRCUIT_SIMULATOR_API SheetToolSet
	{
	public:
		SheetToolSet(ProjectSession& session, ActionHub& hub);
		~SheetToolSet();
		SheetToolSet(const SheetToolSet&) = delete;
		SheetToolSet& operator=(const SheetToolSet&) = delete;

		// Registers the tool commands; `tools` gives the window's set, `view` the current sheet view.
		static void addCommands(CommandRegistry& registry, std::function<SheetToolSet*()> tools, std::function<SheetView*()> view);
		// The move-mode commands (addMoveModeCommands, after the clipboard's), the enabled conditions of tool.wire,
		// tool.place, tool.bind, tool.linkContacts, edit.addContact, edit.removeContact, edit.unlinkContacts and edit.unbind,
		// and the tool.place button (without a part: the last one again).
		void installActions(std::function<SheetView*()> view);
		// The part actions "tool.place.<definition id>" of the standard libraries, children of `window` and added to it
		// (after the hub actions; keys 1-0 and the letter keys of PlaceTool::createPartActions).
		const std::vector<PlaceTool::PartAction>& createPartActions(QWidget& window);
		const std::vector<PlaceTool::PartAction>& partActions() const { return m_partActions; }
		// The part icons in `theme`.
		void setTheme(Theme::Kind theme);
		// Every view operates while simulating, the current one last (a tool may take the focus); back in edit mode the
		// operating views select.
		void followMode(const std::vector<SheetView*>& views, const SheetView* current, bool simulating);
		// The tool of a new view: operate while simulating, else select.
		SheetTool& modeTool(bool simulating);
		SelectTool& selectTool() { return *m_select; }
		bool isBindTool(const SheetTool& tool) const;

	private:
		ProjectSession& m_session;
		ActionHub& m_hub;
		std::unique_ptr<OperateTool> m_operate;
		std::unique_ptr<SelectTool> m_select;
		std::unique_ptr<WireTool> m_wire;
		std::unique_ptr<PlaceTool> m_place;
		std::unique_ptr<BindTool> m_bind;
		std::unique_ptr<InsertTools> m_insert;	// labels and drawing (T-113)
		std::vector<PlaceTool::PartAction> m_partActions;
	};
}

// @file InsertTools.h
// @brief The Insert tab's label and drawing tools (06-ui-layout section 2; T-113): owns the label and shape tools of
// the sheet and registers their tool.* commands.
#pragma once

#include "ui/LabelTool.h"
#include "ui/ShapeTools.h"
#include <QStringList>
#include <functional>
#include <memory>
#include <vector>

namespace CircuitSimulator
{
	class SheetView;

	// The commands (edit mode; enabled with a project open) make the tool the focused view's tool:
	//   tool.netLabel {name?}, tool.pageReference {name?}, tool.potential {name?}   LabelTool; with `name` each click
	//                                                                                places that name without asking
	//   tool.line, tool.polyline, tool.rect, tool.circle, tool.arc, tool.text       ShapeTool on the sheet
	//   tool.image {file?}    ShapeTool for images; without `file` a file dialog asks (cancelled: nothing changes); a
	//                         file that is no image is refused with file.notImage
	class CIRCUIT_SIMULATOR_API InsertTools
	{
	public:
		// The Insert tab's groups Labels and Drawing, in button order.
		static const QStringList kLabelCommands;
		static const QStringList kDrawingCommands;

		// Sets the enabled conditions of the commands on `hub` (registered before with addCommands).
		explicit InsertTools(ActionHub& hub);
		~InsertTools();
		InsertTools(const InsertTools&) = delete;
		InsertTools& operator=(const InsertTools&) = delete;

		LabelTool& labelTool(Label::Kind kind);
		ShapeTool& shapeTool(SymbolShape::Type type);

		// Registers the commands; `view` gives the focused sheet view and `tools` the window's InsertTools (both are
		// looked up when a command runs).
		static void addCommands(CommandRegistry& registry, std::function<SheetView*()> view, std::function<InsertTools*()> tools);

	private:
		SheetShapeTarget m_target;
		std::vector<std::unique_ptr<LabelTool>> m_labels;
		std::vector<std::unique_ptr<ShapeTool>> m_shapes;
	};
}

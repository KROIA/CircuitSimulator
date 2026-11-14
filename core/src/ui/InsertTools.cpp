// @file InsertTools.cpp
// @brief InsertTools: the label and shape tools of the sheet and their tool.* commands (Insert tab, Labels and Drawing).
#include "ui/InsertTools.h"
#include "ui/SheetView.h"
#include <QCoreApplication>
#include <QFileDialog>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

		QString iconPath(const QString& id)
		{
			return QStringLiteral(":/icons/commands/") + id + QStringLiteral(".svg");
		}

		CommandResult refused(const QString& code, const QStringList& arguments)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back({ Diagnostic::Severity::Error, code, arguments, {}, Diagnostic::Source::File });
			return result;
		}

		struct LabelCommand
		{
			const char* id;
			Label::Kind kind;
			const char* description;
			const char* title;
		};
		const LabelCommand kLabels[] = {
			{ "tool.netLabel", Label::Kind::Net,
			  QT_TRANSLATE_NOOP("Commands", "Places net labels: click a wire end or pin and type the name; labels of the same name connect across the block's sheets."),
			  QT_TRANSLATE_NOOP("Commands", "Net Label") },
			{ "tool.pageReference", Label::Kind::PageReference,
			  QT_TRANSLATE_NOOP("Commands", "Places page references: click a wire end or pin and type the name; the references of the same name connect, also on other sheets."),
			  QT_TRANSLATE_NOOP("Commands", "Page Reference") },
			{ "tool.potential", Label::Kind::Potential,
			  QT_TRANSLATE_NOOP("Commands", "Places potentials (PE, N, L1 to L3, ...): click a wire end or pin and type the name; they connect across all blocks."),
			  QT_TRANSLATE_NOOP("Commands", "Potential") },
		};

		struct ShapeCommand
		{
			const char* id;
			SymbolShape::Type type;
			const char* description;
			const char* title;
		};
		const ShapeCommand kShapes[] = {
			{ "tool.line", SymbolShape::Type::Line, QT_TRANSLATE_NOOP("Commands", "Draws lines on the sheet: drag, or click the start and the end."), QT_TRANSLATE_NOOP("Commands", "Line") },
			{ "tool.polyline", SymbolShape::Type::Polyline,
			  QT_TRANSLATE_NOOP("Commands", "Draws polylines on the sheet: click the corners, double-click to finish, click the first corner to close."),
			  QT_TRANSLATE_NOOP("Commands", "Polyline") },
			{ "tool.rect", SymbolShape::Type::Rect, QT_TRANSLATE_NOOP("Commands", "Draws rectangles on the sheet: drag, or click two opposite corners."),
			  QT_TRANSLATE_NOOP("Commands", "Rectangle") },
			{ "tool.circle", SymbolShape::Type::Circle, QT_TRANSLATE_NOOP("Commands", "Draws circles on the sheet: drag from the centre, or click the centre and a point on the circle."),
			  QT_TRANSLATE_NOOP("Commands", "Circle") },
			{ "tool.arc", SymbolShape::Type::Arc, QT_TRANSLATE_NOOP("Commands", "Draws arcs on the sheet: click the centre, the start and the end (clockwise)."),
			  QT_TRANSLATE_NOOP("Commands", "Arc") },
			{ "tool.text", SymbolShape::Type::Text, QT_TRANSLATE_NOOP("Commands", "Writes texts on the sheet: click and type, Enter adds the text."), QT_TRANSLATE_NOOP("Commands", "Text") },
			{ "tool.image", SymbolShape::Type::Image,
			  QT_TRANSLATE_NOOP("Commands", "Inserts an image file into the sheet: drag the box it fills, or click to place it; the image is stored in the project."),
			  QT_TRANSLATE_NOOP("Commands", "Image") },
		};

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
		}
	}

	const QStringList InsertTools::kLabelCommands = { QStringLiteral("tool.netLabel"), QStringLiteral("tool.pageReference"), QStringLiteral("tool.potential") };
	const QStringList InsertTools::kDrawingCommands = { QStringLiteral("tool.line"), QStringLiteral("tool.polyline"), QStringLiteral("tool.rect"),
														QStringLiteral("tool.circle"), QStringLiteral("tool.arc"), QStringLiteral("tool.text"),
														QStringLiteral("tool.image") };

	InsertTools::InsertTools(ActionHub& hub)
		: m_target(hub)
	{
		for (const LabelCommand& label : kLabels)
			m_labels.push_back(std::make_unique<LabelTool>(hub, label.kind));
		for (const ShapeCommand& shape : kShapes)
			m_shapes.push_back(std::make_unique<ShapeTool>(m_target, shape.type));
		for (const QString& id : kLabelCommands + kDrawingCommands)
			hub.setEnabledCondition(id, [&hub]() { return projectOpen(hub.session().context()); });
	}

	InsertTools::~InsertTools() = default;

	LabelTool& InsertTools::labelTool(Label::Kind kind)
	{
		for (const std::unique_ptr<LabelTool>& tool : m_labels)
			if (tool->kind() == kind)
				return *tool;
		return *m_labels.front();
	}

	ShapeTool& InsertTools::shapeTool(SymbolShape::Type type)
	{
		for (const std::unique_ptr<ShapeTool>& tool : m_shapes)
			if (tool->type() == type)
				return *tool;
		return *m_shapes.front();
	}

	void InsertTools::addCommands(CommandRegistry& registry, std::function<SheetView*()> view, std::function<InsertTools*()> tools)
	{
		for (const LabelCommand& label : kLabels)
		{
			const QString id = QString::fromLatin1(label.id);
			const Label::Kind kind = label.kind;
			registry.add({ id, QString::fromLatin1(label.description),
						   { { QStringLiteral("name"), Type::Text, false, QStringLiteral("the name each click places; default: typed after each click") } },
						   CommandFlag::EditMode, QString::fromLatin1(label.title), {}, iconPath(id) },
						 projectOpen, [view, tools, kind](CommandContext&, const QVariantMap& args) {
							 LabelTool& tool = tools()->labelTool(kind);
							 tool.setName(args.value(QStringLiteral("name")).toString());
							 view()->setTool(&tool);
							 return CommandResult();
						 });
		}
		for (const ShapeCommand& shape : kShapes)
		{
			const QString id = QString::fromLatin1(shape.id);
			const SymbolShape::Type type = shape.type;
			std::vector<ArgumentInfo> arguments;
			if (type == SymbolShape::Type::Image)
				arguments.push_back({ QStringLiteral("file"), Type::Text, false, QStringLiteral("path of a PNG, JPEG, GIF, SVG, ... image; default: asked with a file dialog") });
			registry.add({ id, QString::fromLatin1(shape.description), arguments, CommandFlag::EditMode, QString::fromLatin1(shape.title), {}, iconPath(id) },
						 projectOpen, [view, tools, type](CommandContext&, const QVariantMap& args) {
							 ShapeTool& tool = tools()->shapeTool(type);
							 if (type == SymbolShape::Type::Image)
							 {
								 QString file = args.value(QStringLiteral("file")).toString();
								 if (!args.contains(QStringLiteral("file")))
								 {
									 file = QFileDialog::getOpenFileName(view(), QCoreApplication::translate("CircuitSimulator::InsertTools", "Insert Image"), QString(),
																		 QCoreApplication::translate("CircuitSimulator::InsertTools", "Images (*.png *.jpg *.jpeg *.gif *.bmp *.svg);;All files (*)"));
									 if (file.isEmpty())
										 return CommandResult();	// cancelled
								 }
								 if (!tool.setImageFile(file))
									 return refused(QStringLiteral("file.notImage"), { file });
							 }
							 view()->setTool(&tool);
							 return CommandResult();
						 });
		}
	}
}

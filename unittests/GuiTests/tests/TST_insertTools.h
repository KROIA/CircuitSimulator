// @file TST_insertTools.h
// @brief The Insert tab's label and drawing tools (T-113): a rectangle dragged and clicked, then undone; two page
// references "L1" typed in place join their wires into one net; a text written and edited in place; an image file
// imported. MainWindow with a new project, unthreaded; synthetic input in a ForeignInputGuard, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QAbstractItemModel>
#include <QApplication>
#include <QCompleter>
#include <QFile>
#include <QImage>
#include <QLineEdit>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QToolButton>
#include <algorithm>

namespace InsertToolsTestHelpers
{
	using namespace CircuitSimulator;

	inline void mouse(QWidget& view, QEvent::Type type, const QPointF& position, Qt::MouseButton button, Qt::MouseButtons buttons)
	{
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, Qt::NoModifier);
		QApplication::sendEvent(&view, &event);
	}

	// A left click at the grid point (moved there first).
	inline void clickGrid(SheetView& view, const QPointF& grid)
	{
		const QPointF at = view.toViewport(grid);
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
	}

	inline void doubleClickGrid(SheetView& view, const QPointF& grid)
	{
		const QPointF at = view.toViewport(grid);
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
	}

	inline void dragGrid(SheetView& view, const QPointF& from, const QPointF& to)
	{
		const QPointF a = view.toViewport(from);
		const QPointF b = view.toViewport(to);
		mouse(view, QEvent::MouseMove, a, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
		for (int step = 1; step <= 4; ++step)
			mouse(view, QEvent::MouseMove, a + (b - a) * step / 4, Qt::NoButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
	}

	inline const Definition* root(MainWindow& window)
	{
		const CommandContext& context = window.session().context();
		return context.project.definition(context.project.root);
	}

	inline const Sheet* rootSheet(MainWindow& window)
	{
		const Definition* block = root(window);
		return block ? block->sheet(window.session().context().sheet) : nullptr;
	}

	inline bool newProject(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.actionHub().run(QStringLiteral("file.new")).ok
			&& window.actionHub().run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(window.session().context().sheet) }, { "format", "none" } }).ok;	// no frame (T-136)
	}

	inline QVariantList points(std::initializer_list<QPoint> list)
	{
		QVariantList result;
		for (const QPoint& p : list)
			result.append(p);
		return result;
	}
}

class TST_insertTools : public UnitTest::Test
{
	TEST_CLASS(TST_insertTools)
public:
	TST_insertTools()
		: Test("TST_insertTools")
	{
		ADD_TEST(TST_insertTools::rectangleThenUndo);
		ADD_TEST(TST_insertTools::pageReferencesConnect);
		ADD_TEST(TST_insertTools::textEditedInPlace);
		ADD_TEST(TST_insertTools::imageImport);
	}

private:
	// Insert > Drawing > Rectangle: a drag and two clicks draw one rectangle each (one undo step each); the new one is
	// selected; Esc returns to the select tool.
	TEST_FUNCTION(rectangleThenUndo)
	{
		TEST_START;
		using namespace InsertToolsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("tool.rect"))->isEnabled());	// nothing open
		TEST_ASSERT(newProject(window));
		for (const QString& id : InsertTools::kLabelCommands + InsertTools::kDrawingCommands)
		{
			TEST_ASSERT_M(UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + id) != nullptr, "ribbon button " + id.toStdString());
			TEST_ASSERT_M(window.actionHub().action(id)->isEnabled(), id.toStdString() + " enabled");
		}
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.rect"))));
		SheetView& view = window.sheetView();
		const ShapeTool* tool = dynamic_cast<const ShapeTool*>(&view.tool());
		TEST_ASSERT(tool != nullptr && tool->type() == SymbolShape::Type::Rect);

		dragGrid(view, QPointF(4, 4), QPointF(12.2, 8.9));	// snaps to (12, 9)
		const Sheet* sheet = rootSheet(window);
		TEST_ASSERT(sheet != nullptr);
		if (!sheet)
			return;
		TEST_COMPARE(sheet->graphics().size(), std::size_t(1));
		if (sheet->graphics().size() != 1)
			return;
		const Graphic first = sheet->graphics().front();
		TEST_ASSERT(first.shape.type == SymbolShape::Type::Rect);
		TEST_ASSERT(first.shape.points == (std::vector<QPointF>{ QPointF(4, 4), QPointF(12, 9) }));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ first.id() });
		TEST_ASSERT(&view.tool() == tool);	// stays for the next one

		// Two clicks.
		clickGrid(view, QPointF(20, 4));
		TEST_COMPARE(tool->points().size(), std::size_t(1));
		clickGrid(view, QPointF(26, 8));
		sheet = rootSheet(window);
		TEST_COMPARE(sheet->graphics().size(), std::size_t(2));
		TEST_ASSERT(tool->points().empty());

		// One undo per rectangle.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(rootSheet(window)->graphics().size(), std::size_t(1));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(rootSheet(window)->graphics().size(), std::size_t(0));

		// Esc with nothing drawn: the select tool.
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(dynamic_cast<SelectTool*>(&view.tool()) != nullptr);
	}

	// Two page references named "L1" in place (the second one offered the last name) join two separate wires into one
	// net; the editor offers PE, N, L1-L3.
	TEST_FUNCTION(pageReferencesConnect)
	{
		TEST_START;
		using namespace InsertToolsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		const Id upper = session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(4, 5), QPoint(10, 5) }) } }).data.toULongLong();
		const Id lower = session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(4, 15), QPoint(10, 15) }) } }).data.toULongLong();
		TEST_ASSERT(upper != 0 && lower != 0);
		const auto sameNet = [&]() {
			const std::vector<Net> nets = root(window)->nets(session.context().project);
			return std::any_of(nets.begin(), nets.end(), [&](const Net& net) {
				return std::count(net.wires.begin(), net.wires.end(), upper) == 1 && std::count(net.wires.begin(), net.wires.end(), lower) == 1;
			});
		};
		TEST_ASSERT(!sameNet());

		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.pageReference")).ok);
		SheetView& view = window.sheetView();
		TEST_ASSERT(dynamic_cast<LabelTool*>(&view.tool()) != nullptr);
		clickGrid(view, QPointF(10, 5));
		QLineEdit* edit = view.textEdit();
		TEST_ASSERT(edit != nullptr);
		if (!edit)
			return;
		const QAbstractItemModel* offered = edit->completer() ? edit->completer()->model() : nullptr;
		TEST_ASSERT(offered != nullptr && offered->rowCount() == 5);
		edit->setText(QStringLiteral("L1"));
		TEST_ASSERT(UnitTest::Gui::keyClick(edit, Qt::Key_Return));
		TEST_ASSERT(view.textEdit() == nullptr);
		TEST_ASSERT(!sameNet());

		clickGrid(view, QPointF(10, 15));
		edit = view.textEdit();
		TEST_ASSERT(edit != nullptr);
		if (!edit)
			return;
		TEST_COMPARE(edit->text(), QString("L1"));
		TEST_ASSERT(UnitTest::Gui::keyClick(edit, Qt::Key_Return));

		const Sheet* sheet = rootSheet(window);
		TEST_COMPARE(sheet->labels().size(), std::size_t(2));
		for (const Label& label : sheet->labels())
		{
			TEST_COMPARE(label.name, QString("L1"));
			TEST_ASSERT(label.kind == Label::Kind::PageReference);
		}
		TEST_ASSERT(sameNet());
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ sheet->labels().back().id() });

		// Esc in the editor places nothing.
		clickGrid(view, QPointF(20, 20));
		TEST_ASSERT(view.textEdit() != nullptr);
		TEST_ASSERT(UnitTest::Gui::keyClick(view.textEdit(), Qt::Key_Escape));
		TEST_ASSERT(view.textEdit() == nullptr);
		TEST_COMPARE(rootSheet(window)->labels().size(), std::size_t(2));

		// One undo takes the second label: the nets part again.
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(!sameNet());
	}

	// Insert > Text: a click opens the editor, Enter adds the text. A double click on it with the select tool edits it in
	// place (edit.setGraphic, one undo step).
	TEST_FUNCTION(textEditedInPlace)
	{
		TEST_START;
		using namespace InsertToolsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.text")).ok);
		SheetView& view = window.sheetView();
		clickGrid(view, QPointF(6, 6));
		TEST_ASSERT(view.textEdit() != nullptr);
		if (!view.textEdit())
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(view.textEdit(), QStringLiteral("Hello")));
		TEST_ASSERT(UnitTest::Gui::keyClick(view.textEdit(), Qt::Key_Return));
		const Sheet* sheet = rootSheet(window);
		TEST_COMPARE(sheet->graphics().size(), std::size_t(1));
		if (sheet->graphics().size() != 1)
			return;
		const Graphic text = sheet->graphics().front();
		TEST_ASSERT(text.shape.type == SymbolShape::Type::Text);
		TEST_COMPARE(text.shape.text, QString("Hello"));
		TEST_ASSERT(text.shape.position == QPointF(6, 6));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);
		doubleClickGrid(view, graphicBounds(text).center());
		TEST_ASSERT(view.textEdit() != nullptr);
		if (!view.textEdit())
			return;
		TEST_COMPARE(view.textEdit()->text(), QString("Hello"));
		TEST_ASSERT(UnitTest::Gui::clearAndType(view.textEdit(), QStringLiteral("World")));
		TEST_ASSERT(UnitTest::Gui::keyClick(view.textEdit(), Qt::Key_Return));
		TEST_COMPARE(rootSheet(window)->graphics().front().shape.text, QString("World"));
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(rootSheet(window)->graphics().front().shape.text, QString("Hello"));

		// F2 edits the selected text too.
		window.session().setSelection({ text.id() });
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_F2));
		TEST_ASSERT(view.textEdit() != nullptr && view.textEdit()->text() == QStringLiteral("Hello"));
		view.closeTextEdit();
		TEST_ASSERT(view.textEdit() == nullptr);
		TEST_COMPARE(rootSheet(window)->graphics().front().shape.text, QString("Hello"));
	}

	// Insert > Image with a file: a click places it 10 grid wide with its aspect ratio; the file is embedded as a
	// resource of the block. A file that is no image is refused.
	TEST_FUNCTION(imageImport)
	{
		TEST_START;
		using namespace InsertToolsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		const QString png = folder.filePath(QStringLiteral("logo.png"));
		QImage image(40, 20, QImage::Format_ARGB32);
		image.fill(Qt::red);
		TEST_ASSERT(image.save(png));
		const QString notImage = folder.filePath(QStringLiteral("notes.txt"));
		{
			QFile file(notImage);
			TEST_ASSERT(file.open(QIODevice::WriteOnly) && file.write("no image") > 0);
		}

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(newProject(window));
		const CommandResult refused = window.session().run(QStringLiteral("tool.image"), { { "file", notImage } });
		TEST_ASSERT(!refused.ok && !refused.diagnostics.empty() && refused.diagnostics.front().code == QStringLiteral("file.notImage"));

		TEST_ASSERT(window.session().run(QStringLiteral("tool.image"), { { "file", png } }).ok);
		SheetView& view = window.sheetView();
		clickGrid(view, QPointF(5, 5));
		const Definition* block = root(window);
		const Sheet* sheet = rootSheet(window);
		TEST_COMPARE(sheet->graphics().size(), std::size_t(1));
		if (sheet->graphics().size() != 1)
			return;
		const SymbolShape& shape = sheet->graphics().front().shape;
		TEST_ASSERT(shape.type == SymbolShape::Type::Image);
		TEST_ASSERT(shape.points == (std::vector<QPointF>{ QPointF(5, 5), QPointF(15, 10) }));
		TEST_ASSERT(!shape.resource.isEmpty());
		const auto resource = std::find_if(block->resources.begin(), block->resources.end(), [&shape](const Resource& r) { return r.id == shape.resource; });
		TEST_ASSERT(resource != block->resources.end());
		if (resource != block->resources.end())
			TEST_COMPARE(resource->type, QString("image/png"));

		// A drag sets the box.
		dragGrid(view, QPointF(20, 2), QPointF(30, 12));
		TEST_COMPARE(rootSheet(window)->graphics().size(), std::size_t(2));
		TEST_ASSERT(rootSheet(window)->graphics().back().shape.points == (std::vector<QPointF>{ QPointF(20, 2), QPointF(30, 12) }));
	}
};

TEST_INSTANTIATE(TST_insertTools);

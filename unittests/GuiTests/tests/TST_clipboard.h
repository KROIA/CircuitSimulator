// @file TST_clipboard.h
// @brief The clipboard (T-055, B8): Ctrl+C / Ctrl+V through QClipboard with the app's MIME type, a fragment from
// another app instance, Ctrl+D, copy as image, and the Clipboard group of the Home tab. MainWindow with the latch
// example, unthreaded; synthetic input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "KeyRouting.h"
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QImage>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>

namespace ClipboardTestHelpers
{
	using namespace CircuitSimulator;

	constexpr Id kCoil = 8;	// K1 of the latch, at (8, 17)

	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.openProject(QStringLiteral(":/examples/latch.csim"));
	}

	inline const Definition& root(MainWindow& window)
	{
		const CommandContext& context = window.session().context();
		return *context.project.definition(context.project.root);
	}

	inline QString tagOf(MainWindow& window, Id instance)
	{
		const Instance* found = root(window).instance(instance);
		const Device* device = found ? root(window).device(found->device()) : nullptr;
		return device ? device->tag : QString();
	}

	using KeyRoutingTestHelpers::pressKey;

	inline void moveMouse(SheetView& view, const QPointF& grid)
	{
		const QPointF position = view.toViewport(grid);
		QMouseEvent event(QEvent::MouseMove, position, view.mapToGlobal(position), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(&view, &event);
	}

	inline bool clipboardHasFragment()
	{
		const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
		return mime && mime->hasFormat(QString::fromLatin1(kFragmentMimeType));
	}
}

class TST_clipboard : public UnitTest::Test
{
	TEST_CLASS(TST_clipboard)
public:
	TST_clipboard()
		: Test("TST_clipboard")
	{
		ADD_TEST(TST_clipboard::copyPasteThroughClipboard);
		ADD_TEST(TST_clipboard::pasteFromAnotherInstance);
		ADD_TEST(TST_clipboard::duplicateKey);
		ADD_TEST(TST_clipboard::copyAsImage);
	}

private:
	TEST_FUNCTION(copyPasteThroughClipboard)
	{
		TEST_START;
		using namespace ClipboardTestHelpers;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		ActionHub& hub = window.actionHub();
		QGuiApplication::clipboard()->clear();
		TEST_ASSERT(!hub.action(QStringLiteral("edit.paste"))->isEnabled());
		TEST_ASSERT(!hub.action(QStringLiteral("edit.copy"))->isEnabled());	// nothing selected
		for (const char* id : { "edit.paste", "edit.cut", "edit.copy", "edit.duplicate", "edit.copyImage", "edit.delete" })
			TEST_ASSERT_M(window.findChild<QWidget*>(QStringLiteral("ribbon.") + QString::fromLatin1(id)) != nullptr, std::string(id) + " in the ribbon");

		// Ctrl+C on the selected coil puts the fragment on the system clipboard; Paste becomes enabled.
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.viewportPosition(QStringLiteral("K1")).value_or(QPointF()).toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kCoil });
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_C)));
		TEST_ASSERT(clipboardHasFragment());
		TEST_ASSERT(hub.action(QStringLiteral("edit.paste"))->isEnabled());
		Project fragment;
		Diagnostic problem;
		TEST_ASSERT(readFragment(QGuiApplication::clipboard()->mimeData()->data(QString::fromLatin1(kFragmentMimeType)), fragment, problem));
		TEST_COMPARE(int(fragmentSheet(fragment)->instances().size()), 1);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// Ctrl+V pastes at the mouse (grid-snapped): K2, selected, one undo step.
		moveMouse(view, QPointF(40.2, 9.8));
		TEST_COMPARE(window.session().context().cursor, QPoint(40, 10));
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_V)));
		const std::vector<Id> pasted = window.session().context().selection;
		TEST_ASSERT(pasted.size() == 1 && pasted.front() != kCoil);
		if (pasted.size() != 1)
			return;
		TEST_COMPARE(root(window).instance(pasted.front())->position, QPoint(40, 10));
		TEST_COMPARE(tagOf(window, pasted.front()), QString("K2"));
		TEST_COMPARE(window.session().undoStack().count(), 1);

		// Ctrl+X cuts it again: gone, on the clipboard, one more step.
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_X)));
		TEST_ASSERT(root(window).instance(pasted.front()) == nullptr);
		TEST_ASSERT(clipboardHasFragment());
		TEST_COMPARE(window.session().undoStack().count(), 2);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(root(window).instance(pasted.front()) != nullptr);
	}

	// A fragment another app instance put on the clipboard pastes into a new project with its definitions.
	TEST_FUNCTION(pasteFromAnotherInstance)
	{
		TEST_START;
		using namespace ClipboardTestHelpers;

		// The other instance: its own registry and project.
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext other;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), other, { { "path", ":/examples/latch.csim" } }).ok);
		other.selection = { kCoil, 10, 28 };
		const CommandResult copied = registry.run(QStringLiteral("edit.copy"), other);
		TEST_ASSERT(copied.ok);
		QMimeData* mime = new QMimeData;
		mime->setData(QString::fromLatin1(kFragmentMimeType), copied.data.toString().toUtf8());
		QGuiApplication::clipboard()->setMimeData(mime);

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		window.session().setThreaded(false);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_COMPARE(int(window.session().context().project.definitions().size()), 1);
		TEST_ASSERT(window.actionHub().action(QStringLiteral("edit.paste"))->isEnabled());
		moveMouse(window.sheetView(), QPointF(4, 4));
		TEST_ASSERT(pressKey(window, window.sheetView(), QKeySequence(Qt::CTRL | Qt::Key_V)));
		TEST_COMPARE(int(window.session().context().selection.size()), 3);
		TEST_COMPARE(int(window.session().context().project.definitions().size()), 3);	// root, coil, aux contact
		TEST_COMPARE(int(root(window).devices().size()), 1);
		TEST_COMPARE(root(window).devices().front().tag, QString("K1"));
	}

	TEST_FUNCTION(duplicateKey)
	{
		TEST_START;
		using namespace ClipboardTestHelpers;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("edit.duplicate"))->isEnabled());
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.viewportPosition(QStringLiteral("K1")).value_or(QPointF()).toPoint()));
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_D)));
		const std::vector<Id> copy = window.session().context().selection;
		TEST_ASSERT(copy.size() == 1 && copy.front() != kCoil);
		if (copy.size() != 1)
			return;
		TEST_COMPARE(root(window).instance(copy.front())->position, QPoint(10, 19));
		TEST_COMPARE(tagOf(window, copy.front()), QString("K2"));
		TEST_COMPARE(window.session().undoStack().count(), 1);
	}

	TEST_FUNCTION(copyAsImage)
	{
		TEST_START;
		using namespace ClipboardTestHelpers;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		QAction* action = window.actionHub().action(QStringLiteral("edit.copyImage"));
		TEST_ASSERT(action && action->isEnabled());
		if (!action)
			return;
		TEST_COMPARE(action->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));

		// Nothing selected: the whole sheet, PNG-able image and SVG.
		TEST_ASSERT(UnitTest::Gui::triggerAction(action));
		const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
		TEST_ASSERT(mime && mime->hasImage() && mime->hasFormat(QStringLiteral("image/svg+xml")));
		if (!mime)
			return;
		const QImage sheet = qvariant_cast<QImage>(mime->imageData());
		TEST_ASSERT(!sheet.isNull());
		TEST_ASSERT(mime->data(QStringLiteral("image/svg+xml")).contains("<svg"));
		// The print theme: white paper in the corner.
		TEST_COMPARE(qRgb(qRed(sheet.pixel(1, 1)), qGreen(sheet.pixel(1, 1)), qBlue(sheet.pixel(1, 1))), qRgb(255, 255, 255));

		// The selected coil only: a smaller image.
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.viewportPosition(QStringLiteral("K1")).value_or(QPointF()).toPoint()));
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C)));
		const QImage coil = qvariant_cast<QImage>(QGuiApplication::clipboard()->mimeData()->imageData());
		TEST_ASSERT(!coil.isNull() && coil.width() < sheet.width() && coil.height() < sheet.height());
	}
};

TEST_INSTANTIATE(TST_clipboard);

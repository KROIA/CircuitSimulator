// @file TST_clipboard.h
// @brief The clipboard (T-055, B8): Ctrl+C / Ctrl+V through QClipboard with the app's MIME type, a fragment from
// another app instance, Ctrl+D, copy as image, and the Clipboard group of the Home tab. MainWindow with the latch
// example, unthreaded; synthetic input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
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
	// The system clipboard is shared with every other program, also with the GuiTests of parallel builds, which put the
	// same formats on it (T-098). An attempt in which the clipboard changed under the test is repeated: ours is the
	// clipboard only while this process owns it (QClipboard::ownsClipboard), and a fragment after the clear came from
	// elsewhere. The results of the last attempt count.
	void withClipboardRetries(TestResults& results, void (TST_clipboard::*attemptOnce)(TestResults&, bool&))
	{
		constexpr int kAttempts = 5;
		for (int attempt = 1; attempt <= kAttempts; ++attempt)
		{
			TestResults tried;
			bool foreign = false;
			(this->*attemptOnce)(tried, foreign);
			if (!foreign || attempt == kAttempts)
			{
				for (const TestResult& result : tried.results)
					results.results.push_back(result);
				if (!tried.getSuccess())
					results.setSuccess(false);
				TEST_ASSERT_M(!foreign, "another program changed the clipboard in each of " + std::to_string(kAttempts) + " attempts");
				return;
			}
			TEST_MESSAGE("attempt " + std::to_string(attempt) + ": another program changed the clipboard; repeated");
		}
	}

	TEST_FUNCTION(copyPasteThroughClipboard)
	{
		TEST_START;
		withClipboardRetries(results, &TST_clipboard::copyPasteAttempt);
	}

	// One attempt of copyPasteThroughClipboard; `foreign` when the clipboard changed under it (its results are void then).
	void copyPasteAttempt(TestResults& results, bool& foreign)
	{
		using namespace ClipboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// the real mouse and activation stay out
		QClipboard& clipboard = *QGuiApplication::clipboard();

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		ActionHub& hub = window.actionHub();
		clipboard.clear();
		// Paste follows the clipboard's change notice, which the platform may deliver later.
		UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			return !hub.action(QStringLiteral("edit.paste"))->isEnabled() || clipboardHasFragment();
		});
		if (clipboardHasFragment())
		{
			foreign = true;
			return;
		}
		TEST_ASSERT(!hub.action(QStringLiteral("edit.paste"))->isEnabled());
		TEST_ASSERT(!hub.action(QStringLiteral("edit.copy"))->isEnabled());	// nothing selected
		for (const char* id : { "edit.paste", "edit.cut", "edit.copy", "edit.duplicate", "edit.copyImage", "edit.delete" })
			TEST_ASSERT_M(window.findChild<QWidget*>(QStringLiteral("ribbon.") + QString::fromLatin1(id)) != nullptr, std::string(id) + " in the ribbon");

		// Ctrl+C on the selected coil puts the fragment on the system clipboard; Paste becomes enabled.
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.viewportPosition(QStringLiteral("K1")).value_or(QPointF()).toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kCoil });
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_C)));
		Project fragment;
		Diagnostic problem;
		const QMimeData* copied = clipboard.mimeData();
		const bool read = copied && readFragment(copied->data(QString::fromLatin1(kFragmentMimeType)), fragment, problem);
		if (!clipboard.ownsClipboard())
		{
			foreign = true;
			return;
		}
		TEST_ASSERT(clipboardHasFragment());
		TEST_ASSERT(hub.action(QStringLiteral("edit.paste"))->isEnabled());
		TEST_ASSERT(read);
		TEST_COMPARE(int(fragmentSheet(fragment)->instances().size()), 1);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// Ctrl+V pastes at the mouse (grid-snapped): K2, selected, one undo step.
		moveMouse(view, QPointF(40.2, 9.8));
		TEST_COMPARE(window.session().context().cursor, QPoint(40, 10));
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_V)));
		if (!clipboard.ownsClipboard())	// the paste may have taken another program's fragment
		{
			foreign = true;
			return;
		}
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
		const bool cutOnClipboard = clipboardHasFragment();
		if (!clipboard.ownsClipboard())
		{
			foreign = true;
			return;
		}
		TEST_ASSERT(cutOnClipboard);
		TEST_COMPARE(window.session().undoStack().count(), 2);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(root(window).instance(pasted.front()) != nullptr);
	}

	// A fragment another app instance put on the clipboard pastes into a new project with its definitions.
	TEST_FUNCTION(pasteFromAnotherInstance)
	{
		TEST_START;
		withClipboardRetries(results, &TST_clipboard::pasteFromAnotherInstanceAttempt);
	}

	// One attempt of pasteFromAnotherInstance; `foreign` when the clipboard changed under it (its results are void then).
	void pasteFromAnotherInstanceAttempt(TestResults& results, bool& foreign)
	{
		using namespace ClipboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// the real mouse and activation stay out
		QClipboard& clipboard = *QGuiApplication::clipboard();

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
		clipboard.setMimeData(mime);

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		window.session().setThreaded(false);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_COMPARE(int(window.session().context().project.definitions().size()), 1);
		const bool pasteEnabled = window.actionHub().action(QStringLiteral("edit.paste"))->isEnabled();
		if (!clipboard.ownsClipboard())
		{
			foreign = true;
			return;
		}
		TEST_ASSERT(pasteEnabled);
		moveMouse(window.sheetView(), QPointF(4, 4));
		TEST_ASSERT(pressKey(window, window.sheetView(), QKeySequence(Qt::CTRL | Qt::Key_V)));
		if (!clipboard.ownsClipboard())	// the paste may have taken another program's fragment
		{
			foreign = true;
			return;
		}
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
		withClipboardRetries(results, &TST_clipboard::copyAsImageAttempt);
	}

	// One attempt of copyAsImage; `foreign` when the clipboard changed under it (its results are void then).
	void copyAsImageAttempt(TestResults& results, bool& foreign)
	{
		using namespace ClipboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// the real mouse and activation stay out
		QClipboard& clipboard = *QGuiApplication::clipboard();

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
		const QMimeData* mime = clipboard.mimeData();
		const bool both = mime && mime->hasImage() && mime->hasFormat(QStringLiteral("image/svg+xml"));
		const QImage sheet = mime ? qvariant_cast<QImage>(mime->imageData()) : QImage();
		const QByteArray svg = mime ? mime->data(QStringLiteral("image/svg+xml")) : QByteArray();
		if (!clipboard.ownsClipboard())
		{
			foreign = true;
			return;
		}
		TEST_ASSERT(both);
		TEST_ASSERT(!sheet.isNull());
		TEST_ASSERT(svg.contains("<svg"));
		if (sheet.isNull())
			return;
		// The print theme: white paper in the corner.
		TEST_COMPARE(qRgb(qRed(sheet.pixel(1, 1)), qGreen(sheet.pixel(1, 1)), qBlue(sheet.pixel(1, 1))), qRgb(255, 255, 255));

		// The selected coil only: a smaller image.
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.viewportPosition(QStringLiteral("K1")).value_or(QPointF()).toPoint()));
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C)));
		const QMimeData* selected = clipboard.mimeData();
		const QImage coil = selected ? qvariant_cast<QImage>(selected->imageData()) : QImage();
		if (!clipboard.ownsClipboard())
		{
			foreign = true;
			return;
		}
		TEST_ASSERT(!coil.isNull() && coil.width() < sheet.width() && coil.height() < sheet.height());
	}
};

TEST_INSTANTIATE(TST_clipboard);

// @file TST_clipboard.h
// @brief The clipboard (T-055, B8): Ctrl+C / Ctrl+V through QClipboard with the app's MIME type, a fragment from
// another app instance, Ctrl+D (paste and duplicate follow the mouse until a click places them, T-138), copy as image, and the Clipboard group of the Home tab. MainWindow with the latch
// example, unthreaded; synthetic input, no sleeps.
//
// The system clipboard is shared with every other program (I-019): a clipboard history or sync tool, another app, or
// the GuiTests of a parallel build can write to it or hold it open while a test uses it. The rule: an attempt in which
// another program got in the way is repeated (up to 5 times, the next attempt starts once the clipboard is quiet;
// each write of the test or the app also waits for a quiet clipboard, so it does not run into a reader holding it);
// when every attempt was spoiled that way the test is skipped with the cause (the UnitTest library has no skip state:
// a "SKIPPED:" line, no failure). Any other mismatch is a failure: interference is only "the clipboard changed and
// another process owns it" or "another program held it open so the app could not write", never just "the app did
// not write", so a broken copy or paste still fails.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QImage>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <string>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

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

	// A left click at `grid` (the mouse moves there first), as the user places a floating paste.
	inline void clickGridAt(SheetView& view, const QPointF& grid)
	{
		moveMouse(view, grid);
		const QPointF position = view.toViewport(grid);
		QMouseEvent press(QEvent::MouseButtonPress, position, view.mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(&view, &press);
		QMouseEvent release(QEvent::MouseButtonRelease, position, view.mapToGlobal(position), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(&view, &release);
		QApplication::processEvents();
	}

	inline bool floating(MainWindow& window)
	{
		const SelectTool* tool = dynamic_cast<const SelectTool*>(&window.sheetView().tool());
		return tool && tool->floating();
	}

	inline bool clipboardHasFragment()
	{
		const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
		return mime && mime->hasFormat(QString::fromLatin1(kFragmentMimeType));
	}

	// Watches the system clipboard for another program from its construction on (I-019): interference() names what it
	// did, empty while nothing foreign happened. Foreign is: the clipboard changed and its owner window belongs to
	// another process (it wrote over ours), or the platform could not write ours because another program held the
	// clipboard open (Qt warns "OleSetClipboard: Failed ..."). A write of the app that simply did not happen is not
	// foreign.
	class ForeignClipboardWatch
	{
	public:
		ForeignClipboardWatch()
		{
			s_refused = false;
			s_previous = qInstallMessageHandler(&ForeignClipboardWatch::handler);
#ifdef Q_OS_WIN
			m_sequence = GetClipboardSequenceNumber();
#endif
		}
		~ForeignClipboardWatch()
		{
			qInstallMessageHandler(s_previous);
		}
		ForeignClipboardWatch(const ForeignClipboardWatch&) = delete;
		ForeignClipboardWatch& operator=(const ForeignClipboardWatch&) = delete;

		// Changes before now are not foreign (e.g. the clipboard as the test's own clear left it).
		void restart()
		{
#ifdef Q_OS_WIN
			m_sequence = GetClipboardSequenceNumber();
#endif
		}

		std::string interference() const
		{
			if (s_refused)
				return "another program held the clipboard open, the app could not write to it";
#ifdef Q_OS_WIN
			if (GetClipboardSequenceNumber() == m_sequence)
				return {};
			DWORD process = 0;
			if (HWND owner = GetClipboardOwner())
				GetWindowThreadProcessId(owner, &process);
			if (process == GetCurrentProcessId())
				return {};
			return "another program (" + processName(process) + ") wrote to the clipboard";
#else
			return {};
#endif
		}

	private:
		static void handler(QtMsgType type, const QMessageLogContext& context, const QString& message)
		{
			if (message.startsWith(QStringLiteral("OleSetClipboard: Failed")))
				s_refused = true;
			if (s_previous)
				s_previous(type, context, message);
		}

#ifdef Q_OS_WIN
		// The executable of `process` for the message (it names the clipboard tool).
		static std::string processName(DWORD process)
		{
			if (process == 0)
				return "no owner window";
			std::string name = "process " + std::to_string(process);
			if (HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process))
			{
				wchar_t path[MAX_PATH];
				DWORD size = MAX_PATH;
				if (QueryFullProcessImageNameW(handle, 0, path, &size))
					name += " " + QString::fromWCharArray(path, int(size)).section(QLatin1Char('\\'), -1).toStdString();
				CloseHandle(handle);
			}
			return name;
		}

		DWORD m_sequence = 0;
#endif
		static inline QtMessageHandler s_previous = nullptr;
		static inline bool s_refused = false;
	};

	// Waits until the clipboard is quiet: nobody holds it open and it has not changed for `quietMs` (a history or sync
	// tool reacting to the last write, which reads it and so holds it open for a moment, is done). Used before each
	// write of the app, so the write does not run into such a reader, and before a repeated attempt. Writes nothing
	// itself (no entries in the user's clipboard history). Gives up after `timeoutMs`; the write then finds the
	// interference by itself.
	inline void waitForQuietClipboard(int quietMs = 150, int timeoutMs = 3000)
	{
#ifdef Q_OS_WIN
		DWORD sequence = GetClipboardSequenceNumber();
		QElapsedTimer quiet;
		quiet.start();
		UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();	// the app's own change notices
			const DWORD now = GetClipboardSequenceNumber();
			if (now != sequence || GetOpenClipboardWindow() != nullptr)
			{
				sequence = now;
				quiet.restart();
				return false;
			}
			return quiet.elapsed() >= quietMs;
		}, timeoutMs);
#else
		CS_UNUSED(quietMs);
		UnitTest::Gui::waitFor([]() {
			QApplication::processEvents();
			return true;
		}, timeoutMs);
#endif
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
	// One attempt of a clipboard test: its results, and why it is void (another program got in the way; empty when it
	// counts).
	using Attempt = void (TST_clipboard::*)(TestResults&, std::string&);

	// Runs `attemptOnce` until an attempt was not spoiled by another program (the rule at the top of the file); that
	// attempt's results count, pass or fail. After kAttempts spoiled ones the test is skipped with the cause.
	void withClipboardRetries(TestResults& results, Attempt attemptOnce)
	{
		constexpr int kAttempts = 5;
		std::string foreign;
		for (int attempt = 1; attempt <= kAttempts; ++attempt)
		{
			if (attempt > 1)
				ClipboardTestHelpers::waitForQuietClipboard();
			TestResults tried;
			foreign.clear();
			(this->*attemptOnce)(tried, foreign);
			if (foreign.empty())
			{
				for (const TestResult& result : tried.results)
					results.results.push_back(result);
				if (!tried.getSuccess())
					results.setSuccess(false);
				return;
			}
			TEST_MESSAGE("attempt " + std::to_string(attempt) + " void: " + foreign);
		}
		TEST_MESSAGE("SKIPPED: " + foreign + ", in each of " + std::to_string(kAttempts) +
					 " attempts (a clipboard history or sync tool?); the clipboard was not tested");
	}

	TEST_FUNCTION(copyPasteThroughClipboard)
	{
		TEST_START;
		withClipboardRetries(results, &TST_clipboard::copyPasteAttempt);
	}

	// One attempt of copyPasteThroughClipboard; `foreign` says why it is void.
	void copyPasteAttempt(TestResults& results, std::string& foreign)
	{
		using namespace ClipboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// the real mouse and activation stay out
		QClipboard& clipboard = *QGuiApplication::clipboard();

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		ActionHub& hub = window.actionHub();
		ForeignClipboardWatch watch;
		waitForQuietClipboard();	// each write of the test or the app waits for a quiet clipboard
		clipboard.clear();
		// Paste follows the clipboard's change notice, which the platform may deliver later.
		UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			return !hub.action(QStringLiteral("edit.paste"))->isEnabled() || clipboardHasFragment();
		});
		if (clipboardHasFragment())	// after our clear: another program put it there
		{
			foreign = watch.interference();
			if (foreign.empty())
				foreign = "another program put a fragment on the cleared clipboard";
			return;
		}
		watch.restart();	// the cleared clipboard may have no owner window
		TEST_ASSERT(!hub.action(QStringLiteral("edit.paste"))->isEnabled());
		TEST_ASSERT(!hub.action(QStringLiteral("edit.copy"))->isEnabled());	// nothing selected
		for (const char* id : { "edit.paste", "edit.cut", "edit.copy", "edit.duplicate", "edit.copyImage", "edit.delete" })
			TEST_ASSERT_M(window.findChild<QWidget*>(QStringLiteral("ribbon.") + QString::fromLatin1(id)) != nullptr, std::string(id) + " in the ribbon");

		// Ctrl+C on the selected coil puts the fragment on the system clipboard; Paste becomes enabled.
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.viewportPosition(QStringLiteral("K1")).value_or(QPointF()).toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kCoil });
		waitForQuietClipboard();
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_C)));
		Project fragment;
		Diagnostic problem;
		const QMimeData* copied = clipboard.mimeData();
		const bool read = copied && readFragment(copied->data(QString::fromLatin1(kFragmentMimeType)), fragment, problem);
		foreign = watch.interference();
		if (!foreign.empty())
			return;
		TEST_ASSERT(clipboardHasFragment());
		TEST_ASSERT(hub.action(QStringLiteral("edit.paste"))->isEnabled());
		TEST_ASSERT(read);
		TEST_COMPARE(int(fragmentSheet(fragment)->instances().size()), 1);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// Ctrl+V floats the copy at the mouse (grid-snapped); nothing is added until a click. Esc leaves nothing.
		const QByteArray before = writeProject(window.session().context().project);
		moveMouse(view, QPointF(40.2, 9.8));
		TEST_COMPARE(window.session().context().cursor, QPoint(40, 10));
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_V)));
		foreign = watch.interference();	// the paste may have taken another program's fragment
		if (!foreign.empty())
			return;
		TEST_ASSERT(floating(window));
		TEST_ASSERT(writeProject(window.session().context().project) == before);
		TEST_COMPARE(window.session().undoStack().count(), 0);
		TEST_ASSERT(!pressKey(window, view, QKeySequence(Qt::Key_Escape)));
		TEST_ASSERT(!floating(window));
		TEST_ASSERT(writeProject(window.session().context().project) == before);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// Ctrl+V again, the mouse moves 2 grid right and down, a click places it: K2, selected, one undo step.
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_V)));
		foreign = watch.interference();
		if (!foreign.empty())
			return;
		TEST_ASSERT(floating(window));
		clickGridAt(view, QPointF(42.1, 12.2));
		TEST_ASSERT(!floating(window));
		const std::vector<Id> pasted = window.session().context().selection;
		TEST_ASSERT(pasted.size() == 1 && pasted.front() != kCoil);
		if (pasted.size() != 1)
			return;
		TEST_COMPARE(root(window).instance(pasted.front())->position, QPoint(42, 12));
		TEST_COMPARE(tagOf(window, pasted.front()), QString("K2"));
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_COMPARE(window.session().undoStack().text(0), QString("edit.paste"));

		// Ctrl+X cuts it again: gone, on the clipboard, one more step.
		waitForQuietClipboard();
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_X)));
		TEST_ASSERT(root(window).instance(pasted.front()) == nullptr);
		const bool cutOnClipboard = clipboardHasFragment();
		foreign = watch.interference();
		if (!foreign.empty())
			return;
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

	// One attempt of pasteFromAnotherInstance; `foreign` says why it is void.
	void pasteFromAnotherInstanceAttempt(TestResults& results, std::string& foreign)
	{
		using namespace ClipboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// the real mouse and activation stay out
		QClipboard& clipboard = *QGuiApplication::clipboard();
		const ForeignClipboardWatch watch;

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
		waitForQuietClipboard();
		clipboard.setMimeData(mime);

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		window.session().setThreaded(false);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_COMPARE(int(window.session().context().project.definitions().size()), 1);
		const bool pasteEnabled = window.actionHub().action(QStringLiteral("edit.paste"))->isEnabled();
		foreign = watch.interference();
		if (!foreign.empty())
			return;
		TEST_ASSERT(pasteEnabled);
		moveMouse(window.sheetView(), QPointF(4, 4));
		TEST_ASSERT(pressKey(window, window.sheetView(), QKeySequence(Qt::CTRL | Qt::Key_V)));
		foreign = watch.interference();	// the paste may have taken another program's fragment
		if (!foreign.empty())
			return;
		clickGridAt(window.sheetView(), QPointF(4, 4));	// places the floating copy
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_COMPARE(int(window.session().context().selection.size()), 3);
		TEST_COMPARE(int(window.session().context().project.definitions().size()), 3);	// root, coil, aux contact
		TEST_COMPARE(int(root(window).devices().size()), 1);
		TEST_COMPARE(root(window).devices().front().tag, QString("K1"));
	}

	TEST_FUNCTION(duplicateKey)
	{
		TEST_START;
		using namespace ClipboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("edit.duplicate"))->isEnabled());
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.viewportPosition(QStringLiteral("K1")).value_or(QPointF()).toPoint()));
		// Ctrl+D floats the copy 2 grid right and down (the mouse is not over the view); a click where the view's
		// cursor is places it there, one undo step.
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_D)));
		TEST_ASSERT(floating(window));
		TEST_COMPARE(window.session().undoStack().count(), 0);
		clickGridAt(view, QPointF(view.cursorGrid()));
		TEST_ASSERT(!floating(window));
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

	// One attempt of copyAsImage; `foreign` says why it is void.
	void copyAsImageAttempt(TestResults& results, std::string& foreign)
	{
		using namespace ClipboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// the real mouse and activation stay out
		QClipboard& clipboard = *QGuiApplication::clipboard();

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const ForeignClipboardWatch watch;
		QAction* action = window.actionHub().action(QStringLiteral("edit.copyImage"));
		TEST_ASSERT(action && action->isEnabled());
		if (!action)
			return;
		TEST_COMPARE(action->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));

		// Nothing selected: the whole sheet, PNG-able image and SVG.
		waitForQuietClipboard();
		TEST_ASSERT(UnitTest::Gui::triggerAction(action));
		const QMimeData* mime = clipboard.mimeData();
		const bool both = mime && mime->hasImage() && mime->hasFormat(QStringLiteral("image/svg+xml"));
		const QImage sheet = mime ? qvariant_cast<QImage>(mime->imageData()) : QImage();
		const QByteArray svg = mime ? mime->data(QStringLiteral("image/svg+xml")) : QByteArray();
		foreign = watch.interference();
		if (!foreign.empty())
			return;
		TEST_ASSERT(both);
		TEST_ASSERT(!sheet.isNull());
		TEST_ASSERT(svg.contains("<svg"));
		if (sheet.isNull())
			return;
		// The print theme: white paper in the corner.
		TEST_COMPARE(qRgb(qRed(sheet.pixel(1, 1)), qGreen(sheet.pixel(1, 1)), qBlue(sheet.pixel(1, 1))), qRgb(255, 255, 255));

		// The selected coil only: a smaller image.
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.viewportPosition(QStringLiteral("K1")).value_or(QPointF()).toPoint()));
		waitForQuietClipboard();
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C)));
		const QMimeData* selected = clipboard.mimeData();
		const QImage coil = selected ? qvariant_cast<QImage>(selected->imageData()) : QImage();
		foreign = watch.interference();
		if (!foreign.empty())
			return;
		TEST_ASSERT(!coil.isNull() && coil.width() < sheet.width() && coil.height() < sheet.height());
	}
};

TEST_INSTANTIATE(TST_clipboard);

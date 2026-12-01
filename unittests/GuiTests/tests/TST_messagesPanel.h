// @file TST_messagesPanel.h
// @brief The Messages panel and the status bar (T-047): ERC rows that jump to their element, the short-circuit
// state, the counts, the source filter, failed commands and the status-bar fields; every code core/src emits has a
// message text (T-086). Unthreaded simulation; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QDockWidget>
#include <QFile>
#include <QTemporaryDir>
#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QLabel>
#include <QStatusBar>
#include <QStatusTipEvent>
#include <QTableWidget>
#include <QToolButton>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>

namespace MessagesPanelTestHelpers
{
	using namespace CircuitSimulator;

	inline QTableWidget* table()
	{
		return UnitTest::Gui::find<QTableWidget>("messages.table");
	}

	// The first row with `code` (and `element` as jump target when not 0); -1 when there is none.
	inline int rowOf(const QString& code, Id element = 0)
	{
		QTableWidget* rows = table();
		for (int row = 0; rows && row < rows->rowCount(); ++row)
		{
			const QTableWidgetItem* item = rows->item(row, 0);
			if (item && item->data(Qt::UserRole).toString() == code
				&& (element == 0 || item->data(MessagesPanel::kElementRole).toULongLong() == element))
				return row;
		}
		return -1;
	}

	// Opens the latch example unthreaded.
	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.openProject(QStringLiteral(":/examples/latch.csim"));
	}
}

class TST_messagesPanel : public UnitTest::Test
{
	TEST_CLASS(TST_messagesPanel)
public:
	TST_messagesPanel()
		: Test("TST_messagesPanel")
	{
		ADD_TEST(TST_messagesPanel::statusBarFields);
		ADD_TEST(TST_messagesPanel::temporaryMessageHidesHint);
		ADD_TEST(TST_messagesPanel::unboundContactJumps);
		ADD_TEST(TST_messagesPanel::danglingWireNamesNetAndPulses);
		ADD_TEST(TST_messagesPanel::shortCircuitShowsErrorState);
		ADD_TEST(TST_messagesPanel::countsUpdate);
		ADD_TEST(TST_messagesPanel::filterBySource);
		ADD_TEST(TST_messagesPanel::copyRows);
		ADD_TEST(TST_messagesPanel::compileErrorBlocksStart);
		ADD_TEST(TST_messagesPanel::everyEmittedCodeHasText);
	}

private:
	TEST_FUNCTION(statusBarFields)
	{
		TEST_START;
		using namespace MessagesPanelTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		for (const char* name : { "statusBar.hint", "statusBar.position", "statusBar.zoom", "statusBar.mode", "statusBar.time", "statusBar.short" })
			TEST_ASSERT_M(UnitTest::Gui::find<QLabel>(name) != nullptr, std::string("status-bar field ") + name);
		TEST_ASSERT(UnitTest::Gui::find<QToolButton>("statusBar.counts") != nullptr);
		TEST_ASSERT(UnitTest::Gui::find<MessagesPanel>("messages") == &window.messages());
		TEST_ASSERT(openLatch(window));

		// Zoom follows the view; the time shows only while simulating.
		QLabel* zoom = UnitTest::Gui::find<QLabel>("statusBar.zoom");
		window.sheetView().setZoom(1.5, QPointF(10, 10));
		TEST_COMPARE(zoom->text(), QStringLiteral("150 %"));
		QLabel* time = UnitTest::Gui::find<QLabel>("statusBar.time");
		TEST_ASSERT(!time->isVisible());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(time->isVisible());
		TEST_ASSERT(window.session().run(QStringLiteral("sim.advance"), { { "seconds", 0.25 } }).ok);
		TEST_ASSERT(UnitTest::Gui::waitFor([time]() { return time->text().contains(QStringLiteral("0.250")); }));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(!time->isVisible());

		// The tool hint follows the view's tool.
		QLabel* hint = UnitTest::Gui::find<QLabel>("statusBar.hint");
		window.status().setToolHint(QStringLiteral("hint text"));
		TEST_COMPARE(hint->text(), QStringLiteral("hint text"));
	}

	// I-027: a temporary message and the tool hint never show together: the hint hides while a message shows (also
	// one shown before the window, as the start message is, and a hovered button's status tip) and comes back when the
	// message is cleared.
	TEST_FUNCTION(temporaryMessageHidesHint)
	{
		TEST_START;
		using namespace MessagesPanelTestHelpers;

		MainWindow window;
		QStatusBar* bar = window.statusBar();
		bar->showMessage(QStringLiteral("before the window shows"));	// the window is not visible yet
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		QLabel* hint = UnitTest::Gui::find<QLabel>("statusBar.hint");
		TEST_ASSERT(hint != nullptr);
		if (!hint)
			return;
		window.status().setToolHint(QStringLiteral("hint text"));
		TEST_ASSERT(!bar->currentMessage().isEmpty());
		TEST_ASSERT(!hint->isVisible());
		bar->clearMessage();
		TEST_ASSERT(hint->isVisible());
		TEST_COMPARE(hint->text(), QStringLiteral("hint text"));

		// While shown: showMessage hides it, and so does a status tip (QMainWindow shows it as a temporary message).
		bar->showMessage(QStringLiteral("message"));
		TEST_ASSERT(!hint->isVisible());
		bar->clearMessage();
		TEST_ASSERT(hint->isVisible());
		QStatusTipEvent tip(QStringLiteral("status tip of a button"));
		QApplication::sendEvent(&window, &tip);
		TEST_COMPARE(bar->currentMessage(), QStringLiteral("status tip of a button"));
		TEST_ASSERT(!hint->isVisible());
		QStatusTipEvent leave{ QString() };
		QApplication::sendEvent(&window, &leave);
		TEST_ASSERT(bar->currentMessage().isEmpty());
		TEST_ASSERT(hint->isVisible());
	}

	// An unbound contact gives an ERC row; activating it selects the contact and brings it into view (T-135).
	TEST_FUNCTION(unboundContactJumps)
	{
		TEST_START;
		using namespace MessagesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		const CommandResult placed = window.session().run(QStringLiteral("edit.place"), { { "definition", "Aux contact NO" }, { "x", 60 }, { "y", 30 } });
		TEST_ASSERT(placed.ok);
		const Id contact = Id(placed.data.toULongLong());
		TEST_ASSERT(contact != 0);

		// Simulation > Check fills the table and shows the panel.
		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>("dock.messages");
		TEST_ASSERT(dock && dock->isHidden());
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("erc.run"))));
		TEST_ASSERT(UnitTest::Gui::waitFor([dock]() { return dock->isVisible(); }));
		const int row = rowOf(QStringLiteral("erc.requiredActionWithoutSource"), contact);
		TEST_ASSERT_M(row >= 0, "an ERC row for the unbound contact");
		if (row < 0)
			return;
		TEST_ASSERT(table()->item(row, 3)->text() == QStringLiteral("ERC"));

		window.session().setSelection({});
		TEST_ASSERT(UnitTest::Gui::doubleClickCell(table(), row, 1));
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, contact]() { return window.session().context().selection == std::vector<Id>{ contact }; }));
		// T-135: the contact is inside the view (it moves only when the contact was not fully visible).
		const SheetView& view = window.sheetView();
		const QRectF shown(view.origin(), QSizeF(view.width(), view.height()) / view.pixelsPerGrid());
		const QRectF area = view.elementArea({ contact });
		TEST_ASSERT_M(!area.isNull() && shown.adjusted(-1e-6, -1e-6, 1e-6, 1e-6).contains(area), "the contact is inside the view");
	}

	// I-009: the star-delta example's N rail ends unconnected (as in the web app). The message names its net, not the
	// grid point; a click on the row makes the view pulse the wire in the highlight colour.
	TEST_FUNCTION(danglingWireNamesNetAndPulses)
	{
		TEST_START;
		using namespace MessagesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		window.session().setThreaded(false);
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/stardelta.csim")));
		constexpr Id kNRail = 31;
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("erc.run"))));
		const int row = rowOf(QStringLiteral("erc.danglingWireEnd"), kNRail);
		TEST_ASSERT_M(row >= 0, "an ERC row for the N rail");
		if (row < 0)
			return;
		TEST_COMPARE(table()->item(row, 1)->text(), QStringLiteral("A wire end of net X1:N is not connected."));

		SheetView& view = window.sheetView();
		TEST_COMPARE(view.attention(), Id(0));
		TEST_ASSERT(UnitTest::Gui::clickCell(table(), row, 1));
		TEST_COMPARE(view.attention(), kNRail);
		const double intensity = view.attentionIntensity();
		TEST_ASSERT_M(intensity >= 0 && intensity <= 1, std::to_string(intensity));
		TEST_ASSERT(!view.attend(9999));	// not on the sheet: the pulse goes on
		TEST_COMPARE(view.attention(), kNRail);
	}

	// A wire across the supply G1 trips it: a runtime error row and the red status bar until the simulation stops.
	TEST_FUNCTION(shortCircuitShowsErrorState)
	{
		TEST_START;
		using namespace MessagesPanelTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(window.session().run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 2, 8 }, QVariantList{ 2, 12 } } } }).ok);
		QLabel* indicator = UnitTest::Gui::find<QLabel>("statusBar.short");
		TEST_ASSERT(!window.status().shortCircuit() && !indicator->isVisible());

		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(window.session().run(QStringLiteral("sim.advance"), { { "seconds", 0.05 } }).ok);
		TEST_ASSERT(UnitTest::Gui::waitFor([&window]() { return window.status().shortCircuit(); }));
		TEST_ASSERT(indicator->isVisible());
		TEST_ASSERT(window.status().property("shortCircuit").toBool());
		TEST_ASSERT(rowOf(QStringLiteral("runtime.shortCircuit")) >= 0);
		TEST_ASSERT(window.status().errors() >= 1);

		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(!window.status().shortCircuit() && !indicator->isVisible());
		TEST_ASSERT(rowOf(QStringLiteral("runtime.shortCircuit")) >= 0);	// the log stays until the next start
	}

	TEST_FUNCTION(countsUpdate)
	{
		TEST_START;
		using namespace MessagesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		QToolButton* counts = UnitTest::Gui::find<QToolButton>("statusBar.counts");
		TEST_ASSERT(window.status().warnings() == 0 && window.status().errors() == 0);

		// The unbound contact: one error (no source) and two warnings (open pins).
		TEST_ASSERT(window.session().run(QStringLiteral("edit.place"), { { "definition", "Aux contact NO" }, { "x", 60 }, { "y", 30 } }).ok);
		const QString before = counts->text();
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("erc.run"))));
		MessagesPanel& messages = window.messages();
		TEST_ASSERT(messages.count(Diagnostic::Severity::Error) >= 1 && messages.count(Diagnostic::Severity::Warning) >= 2);
		TEST_COMPARE(window.status().errors(), messages.count(Diagnostic::Severity::Error));
		TEST_COMPARE(window.status().warnings(), messages.count(Diagnostic::Severity::Warning));
		TEST_ASSERT(counts->text() != before);
		TEST_ASSERT(counts->text().contains(QString::number(messages.count(Diagnostic::Severity::Warning))));

		// A refused command adds an error row.
		const int errors = window.status().errors();
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("view.fit"), { { "bogus", 1 } }).ok);
		TEST_COMPARE(window.status().errors(), errors + 1);

		// Clear empties the table; a click on the counts opens the panel.
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QToolButton>("messages.clear")));
		TEST_COMPARE(messages.rowCount(), 0);
		TEST_ASSERT(window.status().warnings() == 0 && window.status().errors() == 0);
		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>("dock.messages");
		dock->hide();
		TEST_ASSERT(UnitTest::Gui::click(counts));
		TEST_ASSERT(UnitTest::Gui::waitFor([dock]() { return dock->isVisible(); }));
	}

	TEST_FUNCTION(filterBySource)
	{
		TEST_START;
		using namespace MessagesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(window.session().run(QStringLiteral("edit.place"), { { "definition", "Aux contact NO" }, { "x", 60 }, { "y", 30 } }).ok);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("erc.run"))));
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("view.fit"), { { "bogus", 1 } }).ok);	// a command row
		MessagesPanel& messages = window.messages();
		const int all = messages.rowCount();
		const int command = rowOf(QStringLiteral("command.unknownArgument"));
		TEST_ASSERT(command >= 0);
		TEST_ASSERT(all >= 4);
		TEST_COMPARE(messages.shownRowCount(), all);

		// ERC off: only the command row stays.
		QToolButton* erc = UnitTest::Gui::find<QToolButton>("messages.filter.erc");
		TEST_ASSERT(erc && erc->isChecked());
		TEST_ASSERT(UnitTest::Gui::click(erc));
		TEST_ASSERT(!messages.categoryShown(MessagesPanel::Category::Erc));
		TEST_COMPARE(messages.shownRowCount(), 1);
		TEST_ASSERT(!table()->isRowHidden(command));
		// Command off too: nothing; the counts still cover every row.
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QToolButton>("messages.filter.command")));
		TEST_COMPARE(messages.shownRowCount(), 0);
		TEST_ASSERT(window.status().errors() >= 2);
		// Both on again.
		messages.setCategoryShown(MessagesPanel::Category::Erc, true);
		messages.setCategoryShown(MessagesPanel::Category::Command, true);
		TEST_COMPARE(messages.shownRowCount(), all);
	}

	// A compile error keeps the project in edit mode and shows the error in the panel (D1).
	// T-228: several rows can be selected; Copy, Ctrl+C and Copy all put them on the clipboard, one line per row with
	// the columns separated by tabs; Copy all takes the rows the filter lets through; the message cell's tooltip
	// carries the message text.
	TEST_FUNCTION(copyRows)
	{
		TEST_START;
		using namespace MessagesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(window.session().run(QStringLiteral("edit.place"), { { "definition", "Aux contact NO" }, { "x", 60 }, { "y", 30 } }).ok);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("erc.run"))));
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("view.fit"), { { "bogus", 1 } }).ok);	// a command row
		MessagesPanel& messages = window.messages();
		QTableWidget* rows = table();
		TEST_ASSERT(rows != nullptr);
		if (!rows)
			return;
		const int count = rows->rowCount();
		TEST_ASSERT(count >= 3);
		if (count < 3)
			return;
		TEST_COMPARE(int(rows->selectionMode()), int(QAbstractItemView::ExtendedSelection));
		const auto line = [rows](int row) {
			QStringList cells;
			for (int column = 0; column < rows->columnCount(); ++column)
				cells.append(rows->item(row, column)->text());
			return cells.join(QLatin1Char('\t'));
		};
		for (int row = 0; row < count; ++row)
			TEST_ASSERT(rows->item(row, 1)->toolTip().startsWith(rows->item(row, 1)->text()));

		QAction* copy = rows->findChild<QAction*>(QStringLiteral("messages.copy"));
		QAction* copyAll = rows->findChild<QAction*>(QStringLiteral("messages.copyAll"));
		TEST_ASSERT(copy && copyAll && rows->actions().contains(copy) && rows->actions().contains(copyAll));
		TEST_COMPARE(int(rows->contextMenuPolicy()), int(Qt::ActionsContextMenu));
		if (!copy || !copyAll)
			return;
		QClipboard& clipboard = *QGuiApplication::clipboard();

		// Rows 0 and 2 selected: Copy takes both, in table order.
		rows->clearSelection();
		rows->selectionModel()->select(rows->model()->index(2, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
		rows->selectionModel()->select(rows->model()->index(0, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
		const QString selected = line(0) + QLatin1Char('\n') + line(2);
		TEST_COMPARE(messages.rowsText(false), selected);
		clipboard.clear();
		copy->trigger();
		TEST_COMPARE(clipboard.text(), selected);

		// Ctrl+C on the table: the table takes the shortcut (not the window's edit.copy) and copies the selection.
		clipboard.clear();
		QKeyEvent override(QEvent::ShortcutOverride, Qt::Key_C, Qt::ControlModifier);
		override.ignore();
		QApplication::sendEvent(rows, &override);
		TEST_ASSERT(override.isAccepted());
		TEST_ASSERT(UnitTest::Gui::keyClick(rows, Qt::Key_C, Qt::ControlModifier));
		TEST_COMPARE(clipboard.text(), selected);

		// Copy all: every row the filter lets through.
		QStringList all;
		for (int row = 0; row < count; ++row)
			all.append(line(row));
		clipboard.clear();
		copyAll->trigger();
		TEST_COMPARE(clipboard.text(), all.join(QLatin1Char('\n')));
		const int command = rowOf(QStringLiteral("command.unknownArgument"));
		TEST_ASSERT(command >= 0);
		messages.setCategoryShown(MessagesPanel::Category::Command, false);
		all.removeAt(command);
		TEST_COMPARE(messages.rowsText(true), all.join(QLatin1Char('\n')));
		messages.setCategoryShown(MessagesPanel::Category::Command, true);

		// Nothing selected: Copy leaves the clipboard alone.
		rows->clearSelection();
		clipboard.setText(QStringLiteral("kept"));
		TEST_ASSERT(!messages.copyRows(false));
		TEST_COMPARE(clipboard.text(), QStringLiteral("kept"));
		clipboard.clear();
	}

	TEST_FUNCTION(compileErrorBlocksStart)
	{
		TEST_START;
		using namespace MessagesPanelTestHelpers;

		// The latch with an unknown behaviour for its lamp and motor (Load).
		QFile example(QStringLiteral(":/examples/latch.csim"));
		TEST_ASSERT(example.open(QIODevice::ReadOnly));
		QByteArray content = example.readAll();
		TEST_ASSERT(content.contains("\"behaviour\": \"Load\""));
		content.replace("\"behaviour\": \"Load\"", "\"behaviour\": \"NoSuchBehaviour\"");
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("broken.csim"));
		QFile broken(path);
		TEST_ASSERT(broken.open(QIODevice::WriteOnly) && broken.write(content) == content.size());
		broken.close();

		MainWindow window;
		window.session().setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(path));
		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>("dock.messages");
		TEST_ASSERT(dock->isHidden());
		QLabel* mode = UnitTest::Gui::find<QLabel>("statusBar.mode");
		const QString editText = mode->text();

		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("sim.start"))));
		TEST_ASSERT(!window.session().context().simulating());
		TEST_COMPARE(mode->text(), editText);
		TEST_ASSERT(UnitTest::Gui::waitFor([dock]() { return dock->isVisible(); }));
		const int row = rowOf(QStringLiteral("compile.unknownBehaviour"));
		TEST_ASSERT(row >= 0);
		if (row >= 0)
			TEST_COMPARE(table()->item(row, 3)->text(), QStringLiteral("Compile"));
		TEST_ASSERT(window.status().errors() >= 1);
	}

	// T-086: every diagnostic code in core/src has a message text of its own (MessagesPanel::hasMessage). A code is a
	// string literal "<area>.<name>" of a diagnostic area; the window's command ids and the few other ids and object
	// names below are not codes.
	TEST_FUNCTION(everyEmittedCodeHasText)
	{
		TEST_START;
		using namespace CircuitSimulator;

		MainWindow window;
		std::set<std::string> notCodes = {
			"edit.copyImage",									// the clipboard image's id (Clipboard.cpp)
			"file.openExample", "file.openRecent",				// ribbon entries
			"library.menu",										// the component browser's context menu
		};
		for (const CommandInfo& info : window.session().registry().all())
			notCodes.insert(info.id.toStdString());

		const std::filesystem::path src = std::filesystem::path(CS_CORE_DIR) / "src";
		const std::regex literal("\"((?:compile|erc|edit|library|sim|file|runtime|command|query)\\.[A-Za-z]+)\"");
		std::set<std::string> codes;
		std::size_t files = 0;
		std::error_code error;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(src, error))
		{
			const std::string extension = entry.path().extension().string();
			if (!entry.is_regular_file() || (extension != ".cpp" && extension != ".h"))
				continue;
			++files;
			std::ifstream in(entry.path(), std::ios::binary);
			std::stringstream content;
			content << in.rdbuf();
			const std::string text = content.str();
			for (std::sregex_iterator it(text.begin(), text.end(), literal), end; it != end; ++it)
				if (!notCodes.count((*it)[1].str()))
					codes.insert((*it)[1].str());
		}
		TEST_ASSERT_M(!error && files > 50, "core/src not found at " + src.string());
		std::string missing;
		for (const std::string& code : codes)
			if (!MessagesPanel::hasMessage(QString::fromStdString(code)))
				missing += "\n  " + code;
		TEST_ASSERT_M(missing.empty(), "codes without a message text in MessagesPanel:" + missing);
		TEST_ASSERT(codes.count("compile.formulaError") && codes.count("erc.unconnectedPin"));	// the scan finds codes
		TEST_ASSERT(!MessagesPanel::hasMessage(QStringLiteral("edit.noSuchCode")));
	}
};

TEST_INSTANTIATE(TST_messagesPanel);

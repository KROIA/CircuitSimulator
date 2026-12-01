// @file MessagesPanel.h
// @brief The Messages panel (06-ui-layout, section 3; A13): one table of diagnostics from the check, the compile at
// start, the runtime log and failed commands, with a filter by source and a jump to the location.
#pragma once

#include "commands/ProjectSession.h"
#include <QPointer>
#include <QWidget>
#include <functional>
#include <map>
#include <optional>
#include <vector>

class QAction;
class QTableWidget;
class QToolButton;

namespace CircuitSimulator
{
	class SheetView;

	// Columns: severity, message (localized from the code and arguments), location (locationText: tags and element
	// ids, below the root with the instance path and the definition's name, "A1/K2 (Light)"), source. Rows come in three groups, shown in this order:
	//   check:   compile errors and ERC findings; replaced by setCheckResults (Simulation > Check), by the findings of a
	//            successful sim.start (ERC warnings do not block, D1) and by the compile and ERC part of a failure;
	//   runtime: the runtime log of the current simulation (events and raised conditions, not the clearing), read from
	//            the session's frames (and the latest frame after every command); reset when a simulation starts; with it
	//            the results of a replay (sim.replay, T-204) as they are checked: info test.passed or error test.failed
	//            (source Test, so the Command filter shows them), at the part the signal names;
	//   command: failed commands and file diagnostics (addFailure); the newest kMaxCommandRows are kept.
	// file.open, file.new and file.close clear all of them. The filter hides rows by category; the counts are over all rows, filtered or not.
	// Activating a row (double-click, Enter) goes to the deepest of its locations that is an element of a block, the
	// first among equals (T-075, T-086): the sheet that holds it, in the block at the location's instance path (a
	// runtime or compile location inside a nested block, counted from the row's compiled root; the view's path when it
	// shows that block already; else the root, or any instance through the view's instance chooser), through the locator (setLocator: the tab that shows it, else a new one). There it selects the
	// element (ProjectSession::setSelection; a device selects its first instance) and brings it and the message's other elements there into view
	// (SheetView::bringIntoView, T-135: nothing moves when they are fully visible). A click
	// on a row brings the location into view and pulses it when the current view shows it, and so does the activation
	// (SheetView::attend, I-009).
	// Rows are copyable (T-228): the table selects several rows; Ctrl+C and the context menu's Copy put the selected rows
	// on the clipboard, Copy all every row the filter lets through, one line per row with the four columns separated by
	// tabs (rowsText). The message cell's tooltip shows the whole message text and the diagnostic line below it.
	// Object names: "messages", the table "messages.table", the filter buttons "messages.filter.<compile|erc|runtime|
	// command>" (checked = shown), "messages.clear" and the table's context-menu actions "messages.copy" and
	// "messages.copyAll". Each row's first cell carries the code (Qt::UserRole) and the
	// element it jumps to (kElementRole, 0 = none), an id in the block of the jump.
	class CIRCUIT_SIMULATOR_API MessagesPanel : public QWidget
	{
		Q_OBJECT
	public:
		enum class Category
		{
			Compile,
			Erc,
			Runtime,
			Command		// Command, File, Edit and Test sources
		};
		static constexpr int kElementRole = Qt::UserRole + 1;
		static constexpr int kMaxCommandRows = 200;
		static constexpr int kMaxRuntimeRows = 1000;

		explicit MessagesPanel(ProjectSession& session, QWidget* parent = nullptr);
		~MessagesPanel() override;

		// The view a jump brings the location into; without one a jump only selects.
		void setView(SheetView* view);
		// Shows a location (block, sheet, instance path; an empty path below the root: any instance) in a view and
		// makes that view current (MainWindow::showLocation). Without it a jump stays on the shown sheet.
		using Locator = std::function<SheetView*(const QUuid& block, Id sheet, const InstancePath& path)>;
		void setLocator(Locator locator) { m_locator = std::move(locator); }

		// Replaces the check group; `root` is the block the diagnostics were compiled from (erc.run: the current block),
		// null = the project's root. Their instance paths count from it.
		void setCheckResults(const std::vector<Diagnostic>& diagnostics, const QUuid& root = {});
		// A failed command: its compile and ERC diagnostics replace the check group (sim.start), the others are added
		// to the command group; a failure without diagnostics adds one row "<command> failed".
		void addFailure(const QString& command, const CommandResult& result);
		// Empties every group.
		void clear();

		int rowCount() const;
		int count(Diagnostic::Severity severity) const;
		void setCategoryShown(Category category, bool shown);
		bool categoryShown(Category category) const;
		// Rows the filter lets through.
		int shownRowCount() const;
		// Goes to, selects and brings into view the location of `row`; false when it has none.
		bool activate(int row);
		// Brings the location of `row` into view and pulses it (a click on the row); false when the view does not show it.
		bool attend(int row);
		// Goes to the location of `diagnostic` as activate() does for a row (T-206: a result of the Tests panel); `root`
		// is the block it was compiled from (null = the project's root). False when it has no location to go to.
		bool jumpTo(const Diagnostic& diagnostic, const QUuid& root = {});
		// The text Copy (`all` false: the selected rows) or Copy all (`all` true) puts on the clipboard: the rows the
		// filter lets through, in table order, one line per row, the columns separated by tabs (T-228). Empty without rows.
		QString rowsText(bool all) const;
		// Puts rowsText(all) on the clipboard; false (and the clipboard unchanged) when it is empty.
		bool copyRows(bool all);

		static Category categoryOf(Diagnostic::Source source);
		// The localized text of a diagnostic: its message with the arguments filled in (code and arguments for an
		// unknown code), and with `withTime` the time for a runtime one.
		static QString messageText(const Diagnostic& diagnostic, bool withTime = true);
		// The tags or element ids of the diagnostic's locations in the blocks of `project`, comma separated (the
		// location column; the status bar names a runtime warning with it). Below the root a location shows its
		// instance path from `root` (the compiled block, null = the project's root) and the definition's name:
		// "A1/K2 (Light)", "K2 (Light)" without a path (a finding per definition).
		static QString locationText(const Project& project, const Diagnostic& diagnostic, const QUuid& root = {});
		// Whether `code` has a message text of its own (else messageText shows the code and its arguments).
		static bool hasMessage(const QString& code);

	signals:
		void countsChanged(int warnings, int errors);

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		struct Row
		{
			Diagnostic diagnostic;
			QString command;	// the failed command, command group only
			QUuid root;			// the block the diagnostic was compiled from (its paths count from it); null = the project's root
		};

		// Where a row jumps to: an element on a sheet of a block, at an instance path (`exact`: from the diagnostic).
		struct Jump
		{
			QUuid block;
			Id sheet = 0;
			Id element = 0;
			InstancePath path;
			bool exact = false;
			std::size_t depth = 0;	// the length of the location's own path (the deepest location wins)
			std::vector<Id> elements;	// every location at the same block and path (both ends of a clash), framed (T-135)
		};

		void readFrame(const std::shared_ptr<const Frame>& frame);
		void rebuild();
		void applyFilter();
		std::optional<Jump> jumpOf(const Row& row) const;
		bool go(const Row& row);
		// `view` shows the location of `jump`.
		static bool shows(const SheetView* view, const Jump& jump);

		ProjectSession& m_session;
		QPointer<SheetView> m_view;
		Locator m_locator;
		QTableWidget* m_table = nullptr;
		QAction* m_copy = nullptr;
		QAction* m_copyAll = nullptr;
		std::map<Category, QToolButton*> m_filters;
		std::vector<Row> m_check;
		std::vector<Row> m_runtime;
		std::vector<Row> m_command;
		std::vector<const Row*> m_shown;	// table row -> row (rebuild)
		std::size_t m_logRead = 0;			// runtime log entries read so far
		std::weak_ptr<ReplayState> m_replay;	// the replay whose results were read (T-204)
		std::size_t m_replayRead = 0;			// its results read so far
	};
}

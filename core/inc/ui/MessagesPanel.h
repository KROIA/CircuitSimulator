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

class QTableWidget;
class QToolButton;

namespace CircuitSimulator
{
	class SheetView;

	// Columns: severity, message (localized from the code and arguments), location (tags and element ids of the
	// shown block), source. Rows come in three groups, shown in this order:
	//   check:   compile errors and ERC findings; replaced by setCheckResults (Simulation > Check), by the findings of a
	//            successful sim.start (ERC warnings do not block, D1) and by the compile and ERC part of a failure;
	//   runtime: the runtime log of the current simulation (events and raised conditions, not the clearing), read from
	//            the session's frames (and the latest frame after every command); reset when a simulation starts;
	//   command: failed commands and file diagnostics (addFailure); the newest kMaxCommandRows are kept.
	// file.open, file.new and file.close clear all of them. The filter hides rows by category; the counts are over all rows, filtered or not.
	// Activating a row (double-click, Enter) goes to the first of its locations that is an element of a block (T-075):
	// the sheet that holds it, in the block at the location's instance path (a runtime location inside a nested
	// block; the view's path when it shows that block already; else the root, or any instance through the view's
	// instance chooser), through the locator (setLocator: the tab that shows it, else a new one). There it selects the
	// element (ProjectSession::setSelection; a device selects its first instance) and centres the view on it. A click
	// on a row pulses the location when the current view shows it, and so does the activation (SheetView::attend, I-009).
	// Object names: "messages", the table "messages.table", the filter buttons "messages.filter.<compile|erc|runtime|
	// command>" (checked = shown) and "messages.clear". Each row's first cell carries the code (Qt::UserRole) and the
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

		// The view a jump centres; without one a jump only selects.
		void setView(SheetView* view);
		// Shows a location (block, sheet, instance path; an empty path below the root: any instance) in a view and
		// makes that view current (MainWindow::showLocation). Without it a jump stays on the shown sheet.
		using Locator = std::function<SheetView*(const QUuid& block, Id sheet, const InstancePath& path)>;
		void setLocator(Locator locator) { m_locator = std::move(locator); }

		// Replaces the check group.
		void setCheckResults(const std::vector<Diagnostic>& diagnostics);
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
		// Goes to, selects and centres on the location of `row`; false when it has none.
		bool activate(int row);
		// Pulses the location of `row` in the view (a click on the row); false when the view does not show it.
		bool attend(int row);

		static Category categoryOf(Diagnostic::Source source);
		// The localized text of a diagnostic: its message with the arguments filled in (code and arguments for an
		// unknown code), and with `withTime` the time for a runtime one.
		static QString messageText(const Diagnostic& diagnostic, bool withTime = true);
		// The tags or element ids of the diagnostic's locations in the blocks of `project`, comma separated (the
		// location column; the status bar names a runtime warning with it).
		static QString locationText(const Project& project, const Diagnostic& diagnostic);

	signals:
		void countsChanged(int warnings, int errors);

	private:
		struct Row
		{
			Diagnostic diagnostic;
			QString command;	// the failed command, command group only
		};

		// Where a row jumps to: an element on a sheet of a block, at an instance path (`exact`: from the diagnostic).
		struct Jump
		{
			QUuid block;
			Id sheet = 0;
			Id element = 0;
			InstancePath path;
			bool exact = false;
		};

		void readFrame(const std::shared_ptr<const Frame>& frame);
		void rebuild();
		void applyFilter();
		std::optional<Jump> jumpOf(const Diagnostic& diagnostic) const;
		// `view` shows the location of `jump`.
		static bool shows(const SheetView* view, const Jump& jump);

		ProjectSession& m_session;
		QPointer<SheetView> m_view;
		Locator m_locator;
		QTableWidget* m_table = nullptr;
		std::map<Category, QToolButton*> m_filters;
		std::vector<Row> m_check;
		std::vector<Row> m_runtime;
		std::vector<Row> m_command;
		std::vector<const Row*> m_shown;	// table row -> row (rebuild)
		std::size_t m_logRead = 0;			// runtime log entries read so far
	};
}

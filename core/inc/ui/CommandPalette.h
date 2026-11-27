// @file CommandPalette.h
// @brief The command palette (T-207; 05-editor-architecture section 10, D-065 Q14): a frameless popup over the centre
// area that finds and runs the enabled commands, jumps to a device tag (prefix @) or arms the place tool with a
// library part (prefix +), all from the keyboard (I9).
#pragma once

#include "commands/ProjectSession.h"
#include <QFrame>
#include <QUuid>
#include <functional>
#include <vector>

class QLineEdit;
class QTreeWidget;

namespace CircuitSimulator
{
	class ActionHub;
	class SheetView;

	// view.commandPalette (Ctrl+Shift+P, a registry default shortcut, so it is rebindable) opens it at the top of the
	// centre area, over the sheet tabs; Esc, running a row, or the focus moving to another widget of the window closes
	// it. The text field keeps the focus: Up, Down, Page Up and Page Down move the current row, Enter runs it.
	// What the text finds:
	// - no prefix: the commands of the hub that are enabled now (ActionHub::isEnabled); queries, the palette's own
	//   command and commands with a required argument that no hub handler supplies are left out. A command matches
	//   when its title in the interface language (ActionHub::titleOf) holds the text's letters in order (fuzzy,
	//   case-insensitive, spaces ignored), or its id or description contains the text. Order: title starts with the
	//   text, a title word starts with it or the title contains it, a fuzzy title match, an id or description match;
	//   inside each class the recently used commands first (ActionHub::recentCommands, newest first), then the better
	//   fuzzy score, the shorter and the alphabetically first title. Without text: the recently used ones, then all
	//   others by title. The second column is the action's shortcut. Enter triggers the command's QAction (the hub's
	//   handler or a run without arguments, acting on the selection) after the palette has closed and the current
	//   view has the focus again.
	// - "@text": the device tags that contain the text (query.find, kind tag; one row per instance path, labelled as
	//   in the FindBar, "A1/K1 (Light)"); an exact tag first, then tags that start with the text. The second column is
	//   the sheet's name. Enter jumps there through the locator (MainWindow::showLocation: the tab that shows it, else a
	//   new one, also on another sheet), selects the device's parts on that sheet, brings them into view and pulses the
	//   first (SheetView::attend). A row in a locked block emits lockRefused instead.
	// - "+text": while tool.place is enabled, the parts of the session's libraries (PlaceTool::sortedParts, each part
	//   once) whose name in the interface language or in English fuzzy-matches the text, ordered as commands are. The
	//   second column is the part's shortcut. Enter runs tool.place {definition}.
	// Object names: "dialog.commandPalette", the text field "dialog.commandPalette.text", the list
	// "dialog.commandPalette.results". Each row carries kKindRole (Kind) and kKeyRole (command id, or definition id
	// without braces; empty for a device row).
	class CIRCUIT_SIMULATOR_API CommandPalette : public QFrame
	{
		Q_OBJECT
	public:
		enum class Kind
		{
			Command,
			Device,
			Part
		};
		static constexpr int kKindRole = Qt::UserRole + 1;
		static constexpr int kKeyRole = Qt::UserRole + 2;
		static constexpr int kMaxWidth = 640;	// px
		static constexpr int kVisibleRows = 12;

		using Locator = std::function<SheetView*(const QUuid& block, Id sheet, const InstancePath& path)>;

		// `parent` is the area the palette floats over.
		CommandPalette(ActionHub& hub, QWidget* parent);

		void setLocator(Locator locator) { m_locator = std::move(locator); }
		// Shows the palette with `text` (selected) and lists what it finds.
		void open(const QString& text = QString());
		// Hides it; emits closed.
		void dismiss();
		// Runs row `row` (see above); false when there is no such row or it could not act.
		bool activate(int row);

		QLineEdit& textField() { return *m_text; }
		QTreeWidget& results() { return *m_results; }

		// The fuzzy score of `pattern` in `candidate`: its letters in order, case-insensitive, spaces in the pattern
		// ignored; consecutive letters and letters at a word start score more. -1 when they are not all found; 0 for an
		// empty pattern.
		static int fuzzyScore(const QString& pattern, const QString& candidate);

	signals:
		void closed();
		// A jump into a locked block was refused (as FindBar::lockRefused).
		void lockRefused(const Diagnostic& diagnostic);

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		struct Row
		{
			Kind kind = Kind::Command;
			QString key;				// command id or definition id
			QString title;
			QString detail;				// second column
			QUuid block;				// a device row's location
			Id sheet = 0;
			Id element = 0;
			std::vector<Id> elements;
			InstancePath path;
			bool locked = false;
		};

		void refresh();
		void listCommands(const QString& text, std::vector<Row>& rows) const;
		void listDevices(const QString& text, std::vector<Row>& rows) const;
		void listParts(const QString& text, std::vector<Row>& rows) const;
		void place();
		void moveCurrent(int steps);

		ActionHub& m_hub;
		ProjectSession& m_session;
		Locator m_locator;
		QLineEdit* m_text = nullptr;
		QTreeWidget* m_results = nullptr;
		std::vector<Row> m_rows;
	};
}

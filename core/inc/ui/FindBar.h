// @file FindBar.h
// @brief The find bar (T-087; B9, 06 section 2): a text field and the hits of query.find across all blocks, each
// jumping to its place.
#pragma once

#include "commands/ProjectSession.h"
#include <QWidget>
#include <functional>
#include <vector>

class QLineEdit;
class QListWidget;
class QToolButton;

namespace CircuitSimulator
{
	class SheetView;

	// Sits above the sheet tabs, hidden until opened (view.find, Ctrl+F); Esc in it closes it. Typing runs query.find
	// on the session; the list shows one row per hit and instance path of its block, in the query's order. A row's
	// text is the place: the instance path, then the tag (else "#<id>") of the element, then the holder block's name
	// ("A1/K1 (Light)"; at the root "K1 (Main)"); a definition-name hit appends the name ("A1/H1 (Light): Lamp"), a sheet
	// hit is "A1: Sheet 1 (Light)". The rows follow edits while the bar is open.
	// Enter (in the text field: the current row, else the first) or a double click jumps (activate): the location
	// through the locator (MainWindow::showLocation: the tab that shows it, else a new one), then the hit's elements
	// are selected (a device: its parts on that sheet) and the first is centred and pulsed (SheetView::attend). A row in a locked block (T-085) carries the lock icon and
	// kLockedRole; it does not open: lockRefused with edit.locked naming the block (as view.open, only the shown block's
	// lock counts).
	// Object names (06 section 7): "findBar", the text field "findBar.text", the list "findBar.results", the close
	// button "findBar.close".
	class CIRCUIT_SIMULATOR_API FindBar : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr int kLockedRole = Qt::UserRole + 1;	// bool, on each row

		using Locator = std::function<SheetView*(const QUuid& block, Id sheet, const InstancePath& path)>;

		explicit FindBar(ProjectSession& session, QWidget* parent = nullptr);

		void setLocator(Locator locator) { m_locator = std::move(locator); }
		// Shows the bar, focuses the text field with its text selected, and finds again.
		void open();
		// Hides the bar; emits closed.
		void dismiss();
		// Jumps to row `row` (see above); false when there is no such row, it is locked or the place is gone.
		bool activate(int row);

		QLineEdit& textField() { return *m_text; }
		QListWidget& results() { return *m_results; }

	signals:
		void closed();
		// A jump into a locked block was refused (edit.locked, source Edit; definition id, English name).
		void lockRefused(const Diagnostic& diagnostic);

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override;	// Esc

	private:
		struct Row
		{
			QUuid block;
			Id sheet = 0;
			Id element = 0;
			std::vector<Id> elements;	// selected by the jump; `element` first
			InstancePath path;
			bool locked = false;	// the block is locked: the row does not open
		};

		void refresh();

		ProjectSession& m_session;
		Locator m_locator;
		QLineEdit* m_text = nullptr;
		QListWidget* m_results = nullptr;
		QToolButton* m_close = nullptr;
		std::vector<Row> m_rows;
	};
}

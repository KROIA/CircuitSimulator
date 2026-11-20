// @file FindBar.h
// @brief The find bar (T-087; B9, 06 section 2): a text field and the hits of query.find across all blocks, each
// jumping to its place; the Replace row (T-117) runs edit.replace.
#pragma once

#include "commands/ProjectSession.h"
#include <QWidget>
#include <functional>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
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
	// are selected (a device: its parts on that sheet) and brought into view (SheetView::bringIntoView, T-135), the first is pulsed (SheetView::attend). A row in a locked block (T-085) carries the lock icon and
	// kLockedRole; it does not open: lockRefused with edit.locked naming the block (as view.open, only the shown block's
	// lock counts).
	// Replace row (T-117): the new text "findBar.replaceText" and the scopes "findBar.scope.tags", ".labels", ".texts"
	// (all checked at first). Replace All ("findBar.replaceAll") runs edit.replace {find: the find text trimmed, replace,
	// scopes} in all editable blocks, one undo step. Replace ("findBar.replace") runs it on the current row only
	// (`element`, `definition`): a tag, label or text hit outside a locked block whose scope is checked; the rows then
	// follow the edit and the current row stays at its index, so the next hit is current. Both are enabled in edit mode
	// with a find text and a checked scope. The note line "findBar.note" shows the outcome of the last replace: its
	// Info notes (edit.unusualTag; as properties.note, T-116), "Nothing to replace." when nothing matched, or the
	// refusal; the next action (typing, a jump, another replace, opening the bar) clears it.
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
		// Replace (the current row) and Replace All (see above); false when the button is disabled or the command
		// was refused.
		bool replaceCurrent();
		bool replaceAll();

		QLineEdit& textField() { return *m_text; }
		QListWidget& results() { return *m_results; }
		QLineEdit& replaceField() { return *m_replaceText; }
		// The note line's text; empty while it is hidden.
		QString note() const;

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
			QString kind;			// query.find's kind: tag, notation, definition, sheet, label, text
		};

		void refresh();
		// edit.replace's scopes from the check boxes, comma-separated; empty when none is checked.
		QString scopes() const;
		// Whether Replace can act on row `row` (see above).
		bool replaceable(int row) const;
		bool runReplace(QVariantMap arguments);
		void updateReplace();
		void setNote(const QString& text);

		ProjectSession& m_session;
		Locator m_locator;
		QLineEdit* m_text = nullptr;
		QListWidget* m_results = nullptr;
		QToolButton* m_close = nullptr;
		QLineEdit* m_replaceText = nullptr;
		QCheckBox* m_scopeTags = nullptr;
		QCheckBox* m_scopeLabels = nullptr;
		QCheckBox* m_scopeTexts = nullptr;
		QPushButton* m_replace = nullptr;
		QPushButton* m_replaceAll = nullptr;
		QLabel* m_note = nullptr;
		std::vector<Row> m_rows;
	};
}

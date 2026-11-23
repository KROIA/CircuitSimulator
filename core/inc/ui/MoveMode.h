// @file MoveMode.h
// @brief Move mode (T-137, T-138): elements that float with the mouse until a click places them, for M on the
// selection and for an interactive paste or duplicate. Headless: the select tool feeds it offsets and turns, draws its
// ghost and asks it to commit.
#pragma once

#include "edit/Transaction.h"
#include "model/Project.h"
#include <QByteArray>
#include <QPoint>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	class ProjectSession;

	// What floats:
	//   - elements of a sheet (M, edit.moveSelection): they stay where they are until the commit; the commit runs, as one
	//     undo step "edit.move", edit.mirror (when mirrored), edit.rotate {steps} (when turned) and edit.move {dx, dy}
	//     (when moved): the commands of the keys and of a drag-move, so wires stay attached exactly as there (in page mode,
	//     when a turn step alone would leave the frame, edit.move runs first; T-136);
	//   - a fragment (interactive paste or duplicate): nothing is pasted until the commit, which runs one edit.paste
	//     {fragment, at, sheet} with the fragment turned and mirrored beforehand (turnFragment), as one undo step with
	//     the label given (edit.paste, edit.duplicate). Its top-left corner starts at `at`.
	// Turns and mirror: in the order the keys came; mirroring after turns gives the opposite turns (both act about the
	// same pivot point, Operations.h), so the state is "mirror, then turn by turns() quarter turns, then move by offset()".
	// The preview runs exactly the commit's edits on a copy of the project; ghost() is that copy with only the elements
	// of the shown sheet the edits changed or added (the elements that stay are left out, so the ghost can be drawn over
	// the sheet).
	class CIRCUIT_SIMULATOR_API MoveMode
	{
	public:
		// Elements of `sheet` of `block` in `project`; nullptr when none of them is on that sheet.
		static std::unique_ptr<MoveMode> forElements(const Project& project, const QUuid& block, Id sheet, const std::vector<Id>& elements);
		// A fragment (JSON text, file/Fragment.h) to paste into `sheet` of `block` with its top-left corner at `at`;
		// nullptr when it cannot be read or is empty.
		static std::unique_ptr<MoveMode> forFragment(const Project& project, const QUuid& block, Id sheet, const QByteArray& fragment, const QPoint& at,
													 const QString& label);
		~MoveMode();

		const QUuid& block() const { return m_block; }
		Id sheet() const { return m_sheet; }
		bool pasting() const { return m_pasting; }
		// The offset in effect: the one asked for, kept inside the frame (below).
		QPoint offset() const { return m_offset; }
		int turns() const { return m_turns; }	// quarter turns clockwise, 0 to 3
		bool mirrored() const { return m_mirrored; }

		// Each change runs the preview again. On a sheet with paper (T-136) the offset is clamped so that the floating
		// elements' framePoints stay inside the drawing area (clampOffset; elements already outside may stay or move
		// inwards); clamped() tells that it was. A preview the frame rule still refuses (Transaction::outsideFrame, e.g.
		// a turn at the edge) is not valid.
		void setOffset(const QPoint& offset);
		void rotate();	// a quarter turn clockwise
		void mirror();
		bool clamped() const { return m_offset != m_wanted; }
		// The preview edit succeeded: a commit places the elements (a refused one would not).
		bool valid() const { return m_valid; }
		// What the preview changed, to draw (nullptr while not valid): the copy of the project and its block.
		const Project* ghost() const { return m_valid ? m_ghost.get() : nullptr; }
		const Definition* ghostBlock() const;

		// Runs the commit's commands through `run` (the action hub, so failures are reported) inside one undo group of
		// `session`. True when every command succeeded; nothing is run when nothing would change (M, then a click in place).
		bool commit(ProjectSession& session, const std::function<bool(const QString&, const QVariantMap&)>& run) const;

		// The fragment JSON text turned by `turns` quarter turns after mirroring when `mirrored`; its anchor
		// (fragmentAnchor) is in `anchor`. Empty when it cannot be read or turned.
		static QByteArray turnFragment(const QByteArray& fragment, int turns, bool mirrored, QPoint* anchor = nullptr);

	private:
		MoveMode() = default;
		void update();
		// Mirror and turn `elements` on the preview copy, each step within the frame rule (Transaction::outsideFrame).
		bool turnInside(const std::vector<Id>& elements);
		// The ids of m_elements the block in `project` still has (an edit before may have merged a wire away).
		std::vector<Id> existing(const Project& project) const;

		QUuid m_block;
		Id m_sheet = 0;
		bool m_pasting = false;
		QString m_label;
		std::vector<Id> m_elements;
		QByteArray m_fragment;	// as given
		QPoint m_shift;			// the paste's offset from the fragment's coordinates to the sheet at offset() 0
		Definition m_original{ Definition::Kind::Block };	// the block before, to tell changed elements
		std::unique_ptr<Project> m_scratch;
		std::unique_ptr<Transaction> m_edit;	// on m_scratch
		std::unique_ptr<Project> m_ghost;
		QPoint m_offset;	// in effect
		QPoint m_wanted;	// as asked for
		int m_turns = 0;
		bool m_mirrored = false;
		bool m_valid = false;
		bool m_pushInside = false;	// clampOffset pushes the elements inside (they were inside, or are pasted)
		bool m_moveFirst = false;	// the commit moves before it turns (a turn alone would leave the frame, T-136)
	};
}

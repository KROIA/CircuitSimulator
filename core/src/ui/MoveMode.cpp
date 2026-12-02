// @file MoveMode.cpp
// @brief MoveMode: the floating elements of M and of an interactive paste, previewed on a copy of the project and
// committed as one undo step.
#include "ui/MoveMode.h"
#include "commands/ProjectSession.h"
#include "edit/Operations.h"
#include "file/Fragment.h"
#include "model/SheetFormat.h"

namespace CircuitSimulator
{
	namespace
	{
		// Every instance, wire, label and graphic of `sheet`.
		std::vector<Id> contentOf(const Sheet& sheet)
		{
			std::vector<Id> ids;
			for (const Instance& instance : sheet.instances())
				ids.push_back(instance.id());
			for (const Wire& wire : sheet.wires())
				ids.push_back(wire.id());
			for (const Label& label : sheet.labels())
				ids.push_back(label.id());
			for (const Graphic& graphic : sheet.graphics())
				ids.push_back(graphic.id());
			return ids;
		}

		// Mirror (when `mirrored`), then `turns` quarter turns, of `elements` of `block` in the transaction's project.
		bool turn(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, int turns, bool mirrored)
		{
			if (mirrored && !mirrorElements(transaction, block, elements))
				return false;
			return turns == 0 || rotateElements(transaction, block, elements, turns);
		}

		// The elements of `sheet` in `ghost` that are the same in `original` are left out.
		void keepChanged(Definition& ghost, const Definition& original, Id sheet)
		{
			const Sheet* shown = ghost.sheet(sheet);
			if (!shown)
				return;
			std::vector<Id> same;
			for (const Instance& instance : shown->instances())
				if (const Instance* before = original.instance(instance.id()); before && *before == instance)
					same.push_back(instance.id());
			for (const Wire& wire : shown->wires())
				if (const Wire* before = original.wire(wire.id()); before && *before == wire)
					same.push_back(wire.id());
			for (const Label& label : shown->labels())
				if (const Label* before = original.label(label.id()); before && *before == label)
					same.push_back(label.id());
			for (const Graphic& graphic : shown->graphics())
				if (const Graphic* before = original.graphic(graphic.id()); before && *before == graphic)
					same.push_back(graphic.id());
			for (Id id : same)
				ghost.remove(id);
		}
	}

	MoveMode::~MoveMode()
	{
		m_edit.reset();	// rolls back on the copy before the copy goes
	}

	std::unique_ptr<MoveMode> MoveMode::forElements(const Project& project, const QUuid& block, Id sheet, const std::vector<Id>& elements)
	{
		const Definition* definition = project.definition(block);
		if (!definition)
			return nullptr;
		std::unique_ptr<MoveMode> mode(new MoveMode);
		for (Id id : elements)
			if (const Sheet* on = definition->sheetOf(id); on && on->id() == sheet)
				mode->m_elements.push_back(id);
		if (mode->m_elements.empty())
			return nullptr;
		mode->m_block = block;
		mode->m_sheet = sheet;
		mode->m_label = QStringLiteral("edit.move");
		// Elements inside the frame stay inside even when a turn would push them out; older ones outside may stay.
		const std::optional<QRectF> area = drawingArea(project, block, sheet);
		const std::optional<QRectF> bounds = framePointBounds(project, *definition->sheet(sheet), mode->m_elements);
		mode->m_pushInside = area && bounds && area->contains(bounds->topLeft()) && area->contains(bounds->bottomRight());
		mode->m_original = *definition;
		mode->m_scratch = std::make_unique<Project>(project);
		mode->m_ghost = std::make_unique<Project>(project);
		mode->m_edit = std::make_unique<Transaction>(*mode->m_scratch, QStringLiteral("preview"));
		mode->update();
		return mode;
	}

	std::unique_ptr<MoveMode> MoveMode::forFragment(const Project& project, const QUuid& block, Id sheet, const QByteArray& fragment, const QPoint& at,
													const QString& label)
	{
		const Definition* definition = project.definition(block);
		Project read;
		Diagnostic problem;
		if (!definition || !definition->sheet(sheet) || !readFragment(fragment, read, problem))
			return nullptr;
		const std::optional<QPoint> anchor = fragmentAnchor(read);
		if (!anchor)
			return nullptr;
		std::unique_ptr<MoveMode> mode(new MoveMode);
		mode->m_block = block;
		mode->m_sheet = sheet;
		mode->m_pasting = true;
		mode->m_pushInside = true;	// pasted elements are new: they land inside
		mode->m_label = label;
		mode->m_fragment = fragment;
		mode->m_shift = at - *anchor;
		mode->m_original = *definition;
		mode->m_scratch = std::make_unique<Project>(project);
		mode->m_ghost = std::make_unique<Project>(project);
		mode->m_edit = std::make_unique<Transaction>(*mode->m_scratch, QStringLiteral("preview"));
		mode->update();
		return mode;
	}

	const Definition* MoveMode::ghostBlock() const
	{
		return m_valid ? m_ghost->definition(m_block) : nullptr;
	}

	void MoveMode::setOffset(const QPoint& offset)
	{
		if (offset == m_wanted)
			return;
		m_wanted = offset;
		update();
	}

	void MoveMode::rotate()
	{
		m_turns = (m_turns + 1) % 4;
		update();
	}

	void MoveMode::mirror()
	{
		// Mirror after "mirror, turn by t" = "mirror again, turn by -t" (both about the same pivot).
		m_mirrored = !m_mirrored;
		m_turns = (4 - m_turns) % 4;
		update();
	}

	std::vector<Id> MoveMode::existing(const Project& project) const
	{
		std::vector<Id> ids;
		if (const Definition* definition = project.definition(m_block))
			for (Id id : m_elements)
				if (definition->instance(id) || definition->wire(id) || definition->label(id) || definition->graphic(id))
					ids.push_back(id);
		return ids;
	}

	QByteArray MoveMode::turnFragment(const QByteArray& fragment, int turns, bool mirrored, QPoint* anchor)
	{
		Project read;
		Diagnostic problem;
		if (!readFragment(fragment, read, problem))
			return {};
		QByteArray json = fragment;
		if (turns != 0 || mirrored)
		{
			const std::vector<Id> ids = contentOf(*fragmentSheet(read));
			Transaction transaction(read, QStringLiteral("turn"));
			if (!turn(transaction, read.root, ids, turns, mirrored) || !transaction.commit().errors.empty())
				return {};
			json = writeFragment(read, read.root, contentOf(*fragmentSheet(read)));
		}
		if (anchor)
			*anchor = fragmentAnchor(read).value_or(QPoint());
		return json;
	}

	void MoveMode::update()
	{
		m_edit->rollBack();
		// Page mode (T-136): the offset keeps the floating elements' points inside the drawing area.
		const std::optional<QRectF> area = drawingArea(*m_scratch, m_block, m_sheet);
		const auto keep = [&](const std::optional<QRectF>& bounds) {
			return area && bounds ? clampOffset(*area, *bounds, m_wanted, m_pushInside) : m_wanted;
		};
		if (m_pasting)
		{
			QPoint anchor;
			const QByteArray json = turnFragment(m_fragment, m_turns, m_mirrored, &anchor);
			Project fragment;
			Diagnostic problem;
			m_valid = !json.isEmpty() && readFragment(json, fragment, problem);
			m_offset = m_wanted;
			if (m_valid)
			{
				const Sheet* pasted = fragmentSheet(fragment);
				const std::optional<QRectF> bounds = pasted ? framePointBounds(fragment, *pasted, contentOf(*pasted)) : std::nullopt;
				m_offset = keep(bounds ? std::optional<QRectF>(bounds->translated(QPointF(m_shift))) : std::nullopt);
				m_valid = !pasteFragment(*m_edit, m_block, m_sheet, fragment, m_shift + m_offset).empty();
			}
		}
		else
		{
			// The offset is clamped for the elements as turned.
			m_moveFirst = false;
			m_valid = turn(*m_edit, m_block, m_elements, m_turns, m_mirrored);
			const Definition* turned = m_scratch->definition(m_block);
			const Sheet* sheet = turned ? turned->sheet(m_sheet) : nullptr;
			m_offset = keep(sheet ? framePointBounds(*m_scratch, *sheet, existing(*m_scratch)) : std::nullopt);
			if (m_valid && area && (m_turns != 0 || m_mirrored))
			{
				// The commit runs one command per step and each must keep the frame rule (T-136): turn, then move;
				// when a turn step alone would leave the frame, move first (the pivot moves along: the same result).
				m_edit->rollBack();
				m_valid = turnInside(m_elements) && (m_offset.isNull() || moveElements(*m_edit, m_block, existing(*m_scratch), m_offset));
				if (!m_valid && !m_offset.isNull())
				{
					m_edit->rollBack();
					m_moveFirst = true;
					m_valid = moveElements(*m_edit, m_block, existing(*m_scratch), m_offset) && !m_edit->outsideFrame()
						&& turnInside(existing(*m_scratch));
				}
			}
			else if (m_valid && !m_offset.isNull())
				m_valid = moveElements(*m_edit, m_block, existing(*m_scratch), m_offset);
		}
		m_valid = m_valid && !m_edit->outsideFrame() && !m_edit->logicTypeMismatch();	// as the commit will check it (T-136, T-233)
		if (!m_valid)
			return;
		// The ghost: the block as edited, without the elements that stay as they were; definitions a paste embeds too.
		for (const auto& [id, definition] : m_scratch->definitions())
			if (id != m_block && !m_ghost->definition(id))
				m_ghost->addDefinition(definition);
		Definition* ghost = m_ghost->definition(m_block);
		*ghost = *m_scratch->definition(m_block);
		keepChanged(*ghost, m_original, m_sheet);
	}

	bool MoveMode::turnInside(const std::vector<Id>& elements)
	{
		if (m_mirrored && (!mirrorElements(*m_edit, m_block, elements) || m_edit->outsideFrame()))
			return false;
		return m_turns == 0 || (rotateElements(*m_edit, m_block, elements, m_turns) && !m_edit->outsideFrame());
	}

	bool MoveMode::commit(ProjectSession& session, const std::function<bool(const QString&, const QVariantMap&)>& run) const
	{
		session.beginUndoGroup(m_label);
		bool ok = true;
		if (m_pasting)
		{
			QPoint anchor;
			const QByteArray json = turnFragment(m_fragment, m_turns, m_mirrored, &anchor);
			const QPoint at = anchor + m_shift + m_offset;
			ok = !json.isEmpty()
				&& run(QStringLiteral("edit.paste"), { { QStringLiteral("fragment"), QString::fromUtf8(json) }, { QStringLiteral("at"), at },
													  { QStringLiteral("sheet"), qulonglong(m_sheet) } });
		}
		else
		{
			const auto list = [](const std::vector<Id>& ids) {
				QVariantList elements;
				for (Id id : ids)
					elements.append(qulonglong(id));
				return elements;
			};
			const auto move = [&]() {
				return run(QStringLiteral("edit.move"), { { QStringLiteral("elements"), list(existing(session.context().project)) },
														  { QStringLiteral("dx"), m_offset.x() },
														  { QStringLiteral("dy"), m_offset.y() } });
			};
			if (m_moveFirst)
				ok = move();
			const std::vector<Id> turned = m_moveFirst ? existing(session.context().project) : m_elements;
			if (ok && m_mirrored)
				ok = run(QStringLiteral("edit.mirror"), { { QStringLiteral("elements"), list(turned) } });
			if (ok && m_turns != 0)
				ok = run(QStringLiteral("edit.rotate"), { { QStringLiteral("elements"), list(turned) }, { QStringLiteral("steps"), m_turns } });
			if (ok && !m_moveFirst && !m_offset.isNull())
				ok = move();
		}
		session.endUndoGroup();
		return ok;
	}
}

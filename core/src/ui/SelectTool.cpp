// @file SelectTool.cpp
// @brief SelectTool: click, Ctrl+click and rubber-band selection, drag to move (one edit.move, Alt: detached) with a
// preview of the result, wire grips and dragging a wire point (one edit.moveWireVertex), double click or U for
// edit.selectConnection, pan on empty space, the context menu (with Lock or Unlock on a block instance, T-096) and the
// edit keys; right-button drag selects an area (T-154), frames on movable texts (T-155), Ctrl+click on a page reference
// goes to its counterpart (T-156); a band dragged to the right is a window, to the left a crossing (T-170).
#include "ui/SelectTool.h"
#include "edit/Operations.h"
#include "edit/Transaction.h"
#include "file/ProjectFile.h"
#include "model/CrossReferences.h"
#include "model/SheetFormat.h"
#include "render/HitTest.h"
#include "render/SheetRenderer.h"
#include "render/Theme.h"
#include "ui/CrossReferenceNavigation.h"
#include "ui/LabelTool.h"
#include "ui/ScopePanel.h"
#include "ui/SheetView.h"
#include "ui/Translations.h"
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kBandAlpha = 0x2a;			// rubber band fill, as the selection backdrop
		constexpr int kCrossingHueShift = 74;		// a crossing band's tint: `sel` (blue, hue 214) turned to green (T-170)
		constexpr double kOverlayPenPixels = 1.5;	// preview and rubber band outline
		constexpr double kVertexHitPixels = 6;		// a wire vertex is hit this near (at least 0.3 grid)
		constexpr double kVertexMarkPixels = 7;		// side of the square marking a wire vertex
		constexpr double kGhostOpacity = 0.6;		// move mode's ghost, as the place and shape tools' ghosts
		constexpr double kLabelStep = 0.25;			// a dragged part text moves in steps of this many grid (T-134)
		constexpr double kLabelFrameGapPixels = 2;	// the frame of a movable text lies this far outside it (T-155)

		bool contains(const std::vector<Id>& ids, Id id)
		{
			return std::find(ids.begin(), ids.end(), id) != ids.end();
		}

		QPoint rounded(const QPointF& p)
		{
			return QPoint(int(std::lround(p.x())), int(std::lround(p.y())));
		}

		// The direction from `from` to `to`, of length 1 (null for the same point).
		QPointF unit(const QPointF& from, const QPointF& to)
		{
			const QPointF d = to - from;
			const double length = std::hypot(d.x(), d.y());
			return length > 1e-9 ? d / length : QPointF();
		}

		const Sheet* shownSheet(const SheetView& view, const Definition** block = nullptr)
		{
			const Definition* definition = view.project() ? view.project()->definition(view.block()) : nullptr;
			if (block)
				*block = definition;
			return definition ? definition->sheet(view.sheet()) : nullptr;
		}

		// `offset` for moving `elements` (or the single point `vertex`) of the shown sheet, clamped so that they stay
		// inside the frame's drawing area in page mode (T-136); unchanged on a `none` sheet.
		QPoint keptInFrame(const SheetView& view, const std::vector<Id>& elements, const std::optional<QPoint>& vertex, const QPoint& offset)
		{
			const Sheet* sheet = shownSheet(view);
			const std::optional<QRectF> area = sheet ? drawingArea(*view.project(), view.block(), view.sheet()) : std::nullopt;
			if (!area)
				return offset;
			const std::optional<QRectF> bounds = vertex ? std::optional<QRectF>(QRectF(QPointF(*vertex), QPointF(*vertex)))
														: framePointBounds(*view.project(), *sheet, elements);
			return bounds ? clampOffset(*area, *bounds, offset) : offset;
		}
	}

	// Ids not registered are left out by ActionHub::createMenu. Duplicate, copy and paste are the clipboard's (T-055);
	// paste is enabled with a fragment on the clipboard. tool.bind is enabled for a coil or contact, edit.unbind for a
	// bound contact (MainWindow). block.fromSelection is enabled with a selection, block.dissolve for one selected block
	// instance (T-076). edit.moveSelection (T-137) starts move mode. tool.linkContacts and edit.unlinkContacts (T-162)
	// are shown only while enabled (one pushbutton or switch; unlink with a linked contact), see contextMenu().
	const QStringList SelectTool::kPartMenu = { QStringLiteral("tool.bind"), QStringLiteral("edit.unbind"), QStringLiteral("tool.linkContacts"),
												QStringLiteral("edit.unlinkContacts"), QStringLiteral("-"),
												QStringLiteral("edit.moveSelection"), QStringLiteral("edit.rotate"), QStringLiteral("edit.mirror"), QStringLiteral("edit.duplicate"),
												QStringLiteral("edit.copy"), QStringLiteral("-"), QStringLiteral("block.fromSelection"),
												QStringLiteral("block.dissolve"), QStringLiteral("-"), QStringLiteral("edit.delete") };
	const QStringList SelectTool::kWireMenu = { QStringLiteral("edit.selectConnection"), QStringLiteral("view.highlightNet"), QStringLiteral("-"), QStringLiteral("edit.delete") };
	const QStringList SelectTool::kEmptyMenu = { QStringLiteral("edit.paste"), QStringLiteral("tool.wire"), QStringLiteral("view.fit") };

	SelectTool::SelectTool(ActionHub& hub)
		: m_hub(hub)
	{
		hub.setEnabledCondition(QStringLiteral("block.fromSelection"), [&hub]() { return !hub.session().context().selection.empty(); });
		hub.setEnabledCondition(QStringLiteral("block.dissolve"), [&hub]() {
			const CommandContext& context = hub.session().context();
			const Definition* block = context.project.definition(context.block);
			const Instance* instance = block && context.selection.size() == 1 ? block->instance(context.selection.front()) : nullptr;
			const Definition* placed = instance ? context.project.definitionOf(*instance) : nullptr;
			return placed && placed->kind() == Definition::Kind::Block;
		});
		// A wire edit may merge a selected segment away (normalizeWires, T-129).
		// A change from elsewhere (undo, another command) ends move mode: its preview no longer fits.
		m_documentChanged = QObject::connect(&hub.session(), &ProjectSession::documentChanged, &hub, [this]() {
			if (m_float && !m_committing)
				cancelFloat();
			m_hoverLabel.reset();	// its box may have moved; the next mouse move finds it again
			m_pageReference = 0;
			pruneSelection();
		});
	}

	SelectTool::~SelectTool()
	{
		QObject::disconnect(m_documentChanged);
		dropPreview();
	}

	void SelectTool::pruneSelection()
	{
		ProjectSession& session = m_hub.session();
		const CommandContext& context = session.context();
		const Definition* block = context.project.definition(context.block);
		if (!block)
			return;
		std::vector<Id> ids = context.selection;
		ids.erase(std::remove_if(ids.begin(), ids.end(),
								 [block](Id id) { return !block->instance(id) && !block->wire(id) && !block->label(id) && !block->graphic(id); }),
				  ids.end());
		if (ids.size() != context.selection.size())
			session.setSelection(ids);
	}

	std::vector<Id> SelectTool::selection() const
	{
		return m_hub.session().context().selection;
	}

	void SelectTool::select(std::vector<Id> ids)
	{
		if (ids != selection())
			m_hub.session().setSelection(ids);
	}

	void SelectTool::setState(SheetView& view, State state)
	{
		m_state = state;
		view.toolStateChanged();
		view.update();
	}

	void SelectTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		m_float.reset();
		m_floatView = nullptr;
		m_state = State::Idle;
		m_turns = 0;
		m_mirrored = false;
		m_hover.reset();
		m_vertex.reset();
		m_label.reset();
		m_hoverLabel.reset();
		m_selectedMirror.reset();
		m_pageReference = 0;
		m_rightPress = false;
		dropPreview();
	}

	std::optional<InstanceLabel> SelectTool::selectedMirror(const SheetView& view) const
	{
		const Definition* block = nullptr;
		if (!m_selectedMirror || !shownSheet(view, &block) || m_hub.session().context().simulating()
			|| selection() != std::vector<Id>{ m_selectedMirror->instance })
			return std::nullopt;
		// Where it is drawn now; gone when it was hidden or its contacts went (undo, another edit).
		for (const InstanceLabel& text : instanceLabels(*view.project(), *block, view.sheet(), view.project()->settings.symbolStandard, m_selectedMirror->instance))
			if (text.kind == InstanceLabel::Kind::ContactMirror)
				return text;
		return std::nullopt;
	}

	bool SelectTool::hideSelectedMirror(SheetView& view)
	{
		const std::optional<InstanceLabel> mirror = selectedMirror(view);
		if (!mirror)
			return false;
		m_selectedMirror.reset();
		m_hub.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(mirror->instance) }, { "key", mirror->key }, { "shown", false } });
		view.toolStateChanged();
		view.update();
		return true;
	}

	std::optional<InstanceLabel> SelectTool::labelAt(const SheetView& view, const QPointF& viewport) const
	{
		const Definition* block = nullptr;
		if (!shownSheet(view, &block) || m_hub.session().context().simulating() || view.zoom() < SheetView::kTextMinZoom)
			return std::nullopt;	// the texts are not drawn, or not movable
		if (const Id hit = view.elementAt(viewport); hit != 0 && block->label(hit))
			return std::nullopt;	// a net label drawn over it
		return instanceLabelAt(*view.project(), *block, view.sheet(), view.toGrid(viewport));
	}

	bool SelectTool::startMove(SheetView& view)
	{
		if (m_hub.session().context().simulating() || m_state != State::Idle || !view.project())
			return false;
		return beginFloat(view, MoveMode::forElements(*view.project(), view.block(), view.sheet(), selection()));
	}

	bool SelectTool::startPaste(SheetView& view, const QByteArray& fragment, const QPoint& at, const QString& label)
	{
		if (m_hub.session().context().simulating() || m_state != State::Idle || !view.project())
			return false;
		return beginFloat(view, MoveMode::forFragment(*view.project(), view.block(), view.sheet(), fragment, at, label));
	}

	bool SelectTool::beginFloat(SheetView& view, std::unique_ptr<MoveMode> mode)
	{
		if (!mode)
			return false;
		dropPreview();
		m_hover.reset();
		m_vertex.reset();
		m_float = std::move(mode);
		m_floatView = &view;
		m_floatStart = QPointF(view.cursorGrid());
		view.setFocus(Qt::OtherFocusReason);	// R and Esc reach the view, not the ribbon
		setState(view, State::Float);
		return true;
	}

	void SelectTool::cancelFloat()
	{
		SheetView* view = m_floatView;
		m_float.reset();
		m_floatView = nullptr;
		if (m_state == State::Float && view)
			setState(*view, State::Idle);
		else if (m_state == State::Float)
			m_state = State::Idle;
	}

	bool SelectTool::isCommandKey(const QKeyEvent* event, const char* id) const
	{
		Qt::KeyboardModifiers modifiers = event->modifiers();
		modifiers.setFlag(Qt::KeypadModifier, false);
		const QKeySequence pressed(QKeyCombination(modifiers, Qt::Key(event->key())));
		const QAction* action = m_hub.action(QString::fromLatin1(id));
		return action && !action->shortcut().isEmpty() && action->shortcut() == pressed;
	}

	bool SelectTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		// Delete with only a contact mirror selected hides the mirror, not the part (T-220).
		if (m_state == State::Idle && isCommandKey(event, "edit.delete") && selectedMirror(view))
			return true;
		// In move mode Esc, R and Shift+M act on the floating elements, not through the window's shortcuts; during a
		// press or drag R and Shift+M turn the dragged selection (I-050).
		if (isDragTurnKey(event))
			return true;
		return floating()
			&& ((event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) || isCommandKey(event, "edit.rotate") || isCommandKey(event, "edit.mirror"));
	}

	bool SelectTool::isDragTurnKey(const QKeyEvent* event) const
	{
		const bool pressed = !m_rightPress
			&& (m_state == State::Pressed || m_state == State::Drag || m_state == State::VertexPressed || m_state == State::VertexDrag
				|| m_state == State::LabelPressed || m_state == State::LabelDrag);
		return pressed && (isCommandKey(event, "edit.rotate") || isCommandKey(event, "edit.mirror"));
	}

	void SelectTool::turnDrag(SheetView& view, bool mirror)
	{
		if (m_state == State::Pressed)
		{
			m_moved = true;	// a turn starts the drag where the mouse is (the release places it, turned)
			m_collapse = false;
			setState(view, State::Drag);
		}
		if (m_state != State::Drag)
			return;	// a wire vertex or a part's text: nothing to turn
		if (mirror)
		{
			// Mirror after "mirror, turn by t" = "mirror again, turn by -t" (both about the same pivot), as MoveMode.
			m_mirrored = !m_mirrored;
			m_turns = (4 - m_turns) % 4;
		}
		else
			m_turns = (m_turns + 1) % 4;

		// The frame points of the selection as turned, in place: what the frame clamps the turned drag by (as
		// MoveMode::update). Computed once per turn on the scratch copy, which the forced update below then puts back to
		// the preview; a mouse move must not touch the scratch copy, which the view draws (I-052).
		m_turnedBounds.reset();
		if ((m_turns != 0 || m_mirrored) && shownSheet(view) && drawingArea(*view.project(), view.block(), view.sheet()))
		{
			ensureScratch(view);
			m_scratchEdit->rollBack();
			const Definition* turned = turnScratch(view, selection()) ? m_scratch->definition(view.block()) : nullptr;
			const Sheet* sheet = turned ? turned->sheet(view.sheet()) : nullptr;
			std::vector<Id> ids;
			for (Id id : selection())
				if (turned && (turned->instance(id) || turned->wire(id) || turned->label(id) || turned->graphic(id)))
					ids.push_back(id);
			m_turnedBounds = sheet ? framePointBounds(*m_scratch, *sheet, ids) : std::nullopt;
		}
		updateDrag(view, true);
	}

	void SelectTool::updateDrag(SheetView& view, bool force)
	{
		const QPoint wanted = rounded(m_currentGrid - m_pressGrid);
		const std::optional<QPoint> vertex = m_state == State::VertexDrag && m_vertex ? std::optional<QPoint>(m_vertex->position) : std::nullopt;
		QPoint offset = keptInFrame(view, selection(), vertex, wanted);
		if (m_state == State::Drag && (m_turns != 0 || m_mirrored))
		{
			// Clamped for the elements as turned (as MoveMode::update), with the bounds turnDrag() took.
			offset = wanted;
			if (const std::optional<QRectF> area = m_turnedBounds && shownSheet(view) ? drawingArea(*view.project(), view.block(), view.sheet()) : std::nullopt)
				offset = clampOffset(*area, *m_turnedBounds, wanted);
		}
		if (force || offset != m_offset || (offset != wanted) != m_clamped)
		{
			m_offset = offset;
			m_clamped = offset != wanted;
			updatePreview(view);
			view.toolStateChanged();	// the hint shows the offset
			view.update();
		}
	}

	void SelectTool::ensureScratch(const SheetView& view)
	{
		if (!m_scratch)
		{
			m_scratch = std::make_unique<Project>(*view.project());
			m_scratchEdit = std::make_unique<Transaction>(*m_scratch, QStringLiteral("preview"));
		}
	}

	bool SelectTool::turnScratch(const SheetView& view, const std::vector<Id>& ids)
	{
		if (m_mirrored && (!mirrorElements(*m_scratchEdit, view.block(), ids) || m_scratchEdit->outsideFrame()))
			return false;
		return m_turns == 0 || (rotateElements(*m_scratchEdit, view.block(), ids, m_turns) && !m_scratchEdit->outsideFrame());
	}

	void SelectTool::commitTurnedDrag(const SheetView& view)
	{
		ProjectSession& session = m_hub.session();
		const QUuid blockId = view.block();
		const std::vector<Id> selected = selection();
		// The ids the block still has (a step before may have merged a wire away), as a command argument.
		const auto existing = [&session, &blockId, &selected]() {
			QVariantList elements;
			if (const Definition* block = session.context().project.definition(blockId))
				for (Id id : selected)
					if (block->instance(id) || block->wire(id) || block->label(id) || block->graphic(id))
						elements.append(qulonglong(id));
			return elements;
		};
		const auto move = [&]() {
			QVariantMap args{ { "elements", existing() }, { "dx", m_offset.x() }, { "dy", m_offset.y() } };
			if (m_detach)
				args.insert(QStringLiteral("detach"), true);
			return m_hub.run(QStringLiteral("edit.move"), args).ok;
		};
		session.beginUndoGroup(QStringLiteral("edit.move"));
		bool ok = true;
		if (m_moveFirst && !m_offset.isNull())
			ok = move();
		if (ok && m_mirrored)
			ok = m_hub.run(QStringLiteral("edit.mirror"), { { "elements", existing() } }).ok;
		if (ok && m_turns != 0)
			ok = m_hub.run(QStringLiteral("edit.rotate"), { { "elements", existing() }, { "steps", m_turns } }).ok;
		if (ok && !m_moveFirst && !m_offset.isNull())
			move();
		session.endUndoGroup();
	}

	std::optional<WireVertexHit> SelectTool::selectedVertex() const
	{
		if (m_vertex && selection() == std::vector<Id>{ m_vertex->wire })
			return m_vertex;
		return std::nullopt;
	}

	std::optional<WireVertexHit> SelectTool::vertexAt(const SheetView& view, const QPointF& viewport) const
	{
		const Definition* block = nullptr;
		if (!shownSheet(view, &block) || m_hub.session().context().simulating())
			return std::nullopt;
		if (const Id hit = view.elementAt(viewport); hit != 0 && block->instance(hit))
			return std::nullopt;	// a part's box: the part
		const double tolerance = std::max(0.3, kVertexHitPixels / view.pixelsPerGrid());
		const QPointF grid = view.toGrid(viewport);
		const std::optional<WireVertexHit> nearest = wireVertexAt(*block, view.sheet(), grid, tolerance);
		if (!nearest)
			return std::nullopt;

		// Every wire point at that place; the tie rule picks one: selected, then the approach direction, then the id.
		const std::vector<Id> selected = selection();
		const QPointF approach = unit(QPointF(nearest->position), grid);
		std::optional<WireVertexHit> best;
		std::tuple<int, double, Id> bestKey;
		for (const Wire& wire : block->sheet(view.sheet())->wires())
			for (std::size_t k = 0; k < wire.points.size(); ++k)
			{
				if (wire.points[k] != nearest->position)
					continue;
				double along = 0;	// how well the wire leaves the point towards the mouse: 0 (not within 90 degrees) to 1
				for (const std::size_t next : { k - 1, k + 1 })
					if (next < wire.points.size())	// k - 1 wraps around for k = 0
						along = std::max(along, QPointF::dotProduct(unit(QPointF(nearest->position), QPointF(wire.points[next])), approach));
				const std::tuple<int, double, Id> key{ contains(selected, wire.id()) ? 0 : 1, -along, wire.id() };
				if (!best || key < bestKey)
				{
					best = WireVertexHit{ wire.id(), int(k), wire.points[k] };
					bestKey = key;
				}
			}
		return best;
	}

	std::vector<WireVertexHit> SelectTool::grips(const SheetView& view) const
	{
		std::vector<WireVertexHit> list;
		const Definition* block = nullptr;
		const Sheet* sheet = shownSheet(view, &block);
		if (!sheet || m_hub.session().context().simulating() || (m_state != State::Idle && m_state != State::Pressed && m_state != State::VertexPressed))
			return list;
		const std::vector<Id> ids = selection();
		for (Id id : ids)
			for (const Wire& wire : sheet->wires())
				if (wire.id() == id)
					for (std::size_t k = 0; k < wire.points.size(); ++k)
						list.push_back(WireVertexHit{ id, int(k), wire.points[k] });
		return list;
	}

	void SelectTool::updatePreview(const SheetView& view)
	{
		const bool label = m_state == State::LabelDrag && m_label;
		const bool turned = m_state == State::Drag && (m_turns != 0 || m_mirrored);
		if (!view.project() || (label ? m_labelOffset == m_label->offset : m_offset.isNull() && !turned))
		{
			if (m_scratchEdit)
				m_scratchEdit->rollBack();
			m_preview = nullptr;
			return;
		}
		ensureScratch(view);
		m_scratchEdit->rollBack();
		if (label)
		{
			// The text at its new place, as edit.setInstanceText will put it (T-134).
			Definition* block = m_scratchEdit->edit(view.block());
			Instance* instance = block ? block->instance(m_label->instance) : nullptr;
			if (instance)
				instance->texts[m_label->key].offset = m_labelOffset;
			m_preview = instance ? m_scratch->definition(view.block()) : nullptr;
			return;
		}
		bool edited = false;
		if (m_state == State::VertexDrag && m_vertex)
			edited = moveWireVertex(*m_scratchEdit, view.block(), m_vertex->wire, m_vertex->index, m_vertex->position + m_offset);
		else if (!turned)
			edited = moveElements(*m_scratchEdit, view.block(), selection(), m_offset, m_detach);
		else
		{
			// Turned (I-050): the commit's steps, mirror and turn, then the move; when a turn step alone would leave the
			// frame, the move first (the pivot moves along: the same result), as MoveMode.
			const std::vector<Id> ids = selection();
			const auto existing = [this, &view, &ids]() {
				std::vector<Id> kept;
				if (const Definition* block = m_scratch->definition(view.block()))
					for (Id id : ids)
						if (block->instance(id) || block->wire(id) || block->label(id) || block->graphic(id))
							kept.push_back(id);
				return kept;
			};
			m_moveFirst = false;
			edited = turnScratch(view, ids) && (m_offset.isNull() || moveElements(*m_scratchEdit, view.block(), existing(), m_offset, m_detach));
			if ((!edited || m_scratchEdit->outsideFrame()) && !m_offset.isNull())
			{
				m_scratchEdit->rollBack();
				m_moveFirst = true;
				edited = moveElements(*m_scratchEdit, view.block(), ids, m_offset, m_detach) && !m_scratchEdit->outsideFrame() && turnScratch(view, existing());
			}
		}
		const bool previewed = edited && !m_scratchEdit->outsideFrame() && !m_scratchEdit->logicTypeMismatch();	// as the commit will check it (T-136, T-233)
		m_preview = previewed ? m_scratch->definition(view.block()) : nullptr;
	}

	void SelectTool::dropPreview()
	{
		m_preview = nullptr;
		m_scratchEdit.reset();	// rolls back on the copy, before the copy goes
		m_scratch.reset();
	}

	bool SelectTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (floating())
		{
			if (event->button() == Qt::LeftButton && &view == m_floatView)
				m_float->setOffset(rounded(view.toGrid(event->position()) - m_floatStart));	// where the click is
			if (event->button() == Qt::LeftButton && m_float->valid())
			{
				// Place: one undo step. The rest of the press (its release) is ignored.
				const std::unique_ptr<MoveMode> mode = std::move(m_float);
				m_floatView = nullptr;
				setState(view, State::Cancelled);
				m_committing = true;
				mode->commit(m_hub.session(), [this](const QString& id, const QVariantMap& args) { return m_hub.run(id, args).ok; });
				m_committing = false;
			}
			event->accept();	// a right click cancels on its release
			return true;
		}
		if (m_hub.session().context().simulating() || m_state != State::Idle)
			return false;
		if (event->button() != Qt::LeftButton && event->button() != Qt::RightButton)
			return false;

		m_pressViewport = event->position();
		m_pressGrid = view.toGrid(event->position());
		m_currentGrid = m_pressGrid;
		m_offset = QPoint();
		m_clamped = false;
		m_turns = 0;
		m_mirrored = false;
		m_moveFirst = false;
		m_moved = false;
		m_collapse = false;
		m_additive = event->modifiers().testFlag(Qt::ControlModifier);
		m_detach = event->modifiers().testFlag(Qt::AltModifier);
		m_rightPress = event->button() == Qt::RightButton;
		if (m_rightPress)
		{
			// A drag selects an area (T-154); without moving the menu opens on release.
			m_hit = 0;
			setState(view, State::RightPressed);
			event->accept();
			return true;
		}
		m_beforePress = selection();
		m_hit = view.elementAt(event->position());
		m_selectedMirror.reset();	// a press elsewhere ends it; a click on a mirror selects it again (T-220)

		// Ctrl+click on a page reference (T-156): its counterpart; the selection is not toggled.
		if (event->modifiers() == Qt::ControlModifier)
			if (const Id reference = pageReferenceAt(view, event->position()); reference != 0 && followPageReference(view, reference))
			{
				setState(view, State::Cancelled);	// the release does nothing
				event->accept();
				return true;
			}

		// A part's text (T-134): the press selects the part; without modifiers a drag moves only the text.
		m_label.reset();
		if (const std::optional<InstanceLabel> label = labelAt(view, event->position()))
		{
			m_hit = label->instance;
			if (event->modifiers() == Qt::NoModifier)
			{
				m_label = label;
				m_labelOffset = label->offset;
				m_vertex.reset();
				select({ label->instance });
				setState(view, State::LabelPressed);
				event->accept();
				return true;
			}
		}

		// A wire corner or end: select the wire and the vertex; a drag moves the vertex (T-093).
		if (event->modifiers() == Qt::NoModifier)
			if (const std::optional<WireVertexHit> vertex = vertexAt(view, event->position()))
			{
				m_vertex = vertex;
				select({ vertex->wire });
				setState(view, State::VertexPressed);
				event->accept();
				return true;
			}
		m_vertex.reset();

		State next = State::Pan;
		if (event->modifiers().testFlag(Qt::ShiftModifier))
			next = State::Band;
		else if (m_hit != 0)
		{
			std::vector<Id> ids = selection();
			if (m_additive && contains(ids, m_hit))
			{
				ids.erase(std::find(ids.begin(), ids.end(), m_hit));
				next = State::Cancelled;	// nothing to drag; wait for the release
			}
			else
			{
				m_collapse = !m_additive && contains(ids, m_hit) && ids.size() > 1;
				if (m_additive)
					ids.push_back(m_hit);
				else if (!contains(ids, m_hit))
					ids = { m_hit };
				next = State::Pressed;
			}
			select(std::move(ids));
		}
		else
			m_panFrom = event->position();
		setState(view, next);
		event->accept();
		return true;
	}

	void SelectTool::mouseLeave(SheetView& view)
	{
		if (!m_hover && !m_hoverLabel && m_pageReference == 0)
			return;
		m_hover.reset();
		m_hoverLabel.reset();
		m_pageReference = 0;
		view.toolStateChanged();	// the cursor
		view.update();
	}

	Id SelectTool::pageReferenceAt(const SheetView& view, const QPointF& viewport) const
	{
		return m_hub.session().context().simulating() ? 0 : pageReferenceUnder(view, viewport);
	}

	bool SelectTool::followPageReference(SheetView& view, Id label)
	{
		if (!m_jumps.follow(view, label, &m_hub.session()))
			return false;
		m_pageReference = 0;	// the mouse is somewhere else on the sheet now; the next move finds what is there
		m_hoverLabel.reset();
		m_hover.reset();
		view.toolStateChanged();
		view.update();
		return true;
	}

	bool SelectTool::updateHover(const SheetView& view, const QPointF& viewport, Qt::KeyboardModifiers modifiers)
	{
		const std::optional<WireVertexHit> hover = vertexAt(view, viewport);
		const std::optional<InstanceLabel> text = labelAt(view, viewport);
		const Id reference = pageReferenceAt(view, viewport);
		const bool ctrl = modifiers.testFlag(Qt::ControlModifier);
		const bool sameVertex = hover.has_value() == m_hover.has_value()
			&& (!hover || (hover->wire == m_hover->wire && hover->index == m_hover->index && hover->position == m_hover->position));
		const bool sameText = text.has_value() == m_hoverLabel.has_value()
			&& (!text || (text->instance == m_hoverLabel->instance && text->key == m_hoverLabel->key && text->box == m_hoverLabel->box));
		if (sameVertex && sameText && reference == m_pageReference && ctrl == m_ctrl)
			return false;
		m_hover = hover;
		m_hoverLabel = text;
		m_pageReference = reference;
		m_ctrl = ctrl;
		return true;
	}

	bool SelectTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (floating())
		{
			if (&view != m_floatView || view.block() != m_float->block() || view.sheet() != m_float->sheet())
			{
				cancelFloat();	// the view shows another sheet now
				return false;
			}
			const QPoint offset = rounded(view.toGrid(event->position()) - m_floatStart);
			if (offset != m_float->offset())
			{
				m_float->setOffset(offset);
				view.toolStateChanged();	// the hint shows the offset
				view.update();
			}
			event->accept();
			return true;
		}
		if (m_state == State::Idle)
		{
			// The vertex under the mouse gets a mark, the text a frame (T-155), a page reference with Ctrl the hand
			// cursor (T-156); the event goes on to the view.
			if (updateHover(view, event->position(), event->modifiers()))
			{
				view.toolStateChanged();	// the cursor and the hint
				view.update();
			}
			return false;
		}
		m_moved = m_moved || (event->position() - m_pressViewport).manhattanLength() >= QApplication::startDragDistance();
		m_currentGrid = view.toGrid(event->position());
		switch (m_state)
		{
		case State::RightPressed:
			if (m_moved)
				setState(view, State::Band);	// a right-button drag: the rubber band (T-154)
			break;
		case State::Pan:
			view.setOrigin(view.origin() - (event->position() - m_panFrom) / view.pixelsPerGrid());
			m_panFrom = event->position();
			break;
		case State::LabelPressed:
			if (m_moved)
				setState(view, State::LabelDrag);
			[[fallthrough]];
		case State::LabelDrag:
			if (m_state == State::LabelDrag && m_label)
				if (const Definition* block = view.project()->definition(view.block()))
					if (const Instance* instance = block->instance(m_label->instance))
					{
						const QPointF moved = m_currentGrid - m_pressGrid;
						const QPointF step(std::round(moved.x() / kLabelStep) * kLabelStep, std::round(moved.y() / kLabelStep) * kLabelStep);
						const QPointF offset = m_label->offset + labelOffsetFromSheet(*instance, step);
						if (offset != m_labelOffset)
						{
							m_labelOffset = offset;
							updatePreview(view);
							view.toolStateChanged();	// the hint shows the offset
							view.update();
						}
					}
			break;
		case State::Pressed:
		case State::VertexPressed:
			if (m_moved)
				setState(view, m_state == State::Pressed ? State::Drag : State::VertexDrag);
			[[fallthrough]];
		case State::Drag:
		case State::VertexDrag:
			if (m_state == State::Drag || m_state == State::VertexDrag)
				updateDrag(view, false);
			break;
		case State::Band:
			if (m_moved)
				view.update();
			break;
		default:
			break;
		}
		event->accept();
		return true;
	}

	bool SelectTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		if (floating())
		{
			if (event->button() == Qt::RightButton)
				cancelFloat();
			event->accept();
			return true;
		}
		if (event->button() == Qt::RightButton)
		{
			if (m_hub.session().context().simulating())
				return false;
			if (m_rightPress && m_state != State::Idle)
			{
				// After a drag the band selects and no menu opens (T-154); after Esc nothing happens.
				const State state = m_state;
				m_rightPress = false;
				if (state == State::Band)
					finishBand(view);
				setState(view, State::Idle);
				event->accept();
				if (state == State::RightPressed)
					openMenu(view, event->position());
				return true;
			}
			if (m_state != State::Idle)
				return false;
			event->accept();
			openMenu(view, event->position());
			return true;
		}
		if (event->button() != Qt::LeftButton || m_state == State::Idle || m_rightPress)
			return false;

		const State state = m_state;
		m_state = State::Idle;	// a failing command must not leave the tool mid-drag
		const bool previewed = m_preview != nullptr;
		dropPreview();
		switch (state)
		{
		case State::LabelDrag:
			if (m_label && m_labelOffset != m_label->offset)
				m_hub.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(m_label->instance) },
																	{ "key", m_label->key },
																	{ "x", m_labelOffset.x() },
																	{ "y", m_labelOffset.y() } });
			if (m_label && m_label->kind == InstanceLabel::Kind::ContactMirror)
				m_selectedMirror = m_label;	// the moved mirror stays selected (T-220)
			m_label.reset();
			break;
		case State::LabelPressed:
			if (m_label && m_label->kind == InstanceLabel::Kind::ContactMirror)
				m_selectedMirror = m_label;	// a click on a contact mirror selects it: Delete hides it (T-220)
			m_label.reset();	// a click: the part is selected
			break;
		case State::VertexDrag:
			if (!m_offset.isNull() && m_vertex)
			{
				const QPoint to = m_vertex->position + m_offset;
				const CommandResult result = m_hub.run(QStringLiteral("edit.moveWireVertex"),
													   { { "wire", qulonglong(m_vertex->wire) }, { "vertex", m_vertex->index }, { "to", to } });
				const Definition* block = nullptr;
				shownSheet(view, &block);
				if (result.ok && result.data.toInt() >= 0 && block && block->wire(m_vertex->wire))
					m_vertex = WireVertexHit{ m_vertex->wire, result.data.toInt(), to };
				else if (result.ok)
					m_vertex.reset();	// the point merged away (the wire runs straight through it now), or the wire did
			}
			break;
		case State::Drag:
			if (m_turns != 0 || m_mirrored)
			{
				if (previewed)	// a refused turned move changes nothing (its outlines showed it)
					commitTurnedDrag(view);
			}
			else if (!m_offset.isNull())
			{
				QVariantList elements;
				for (Id id : selection())
					elements.append(qulonglong(id));
				QVariantMap args{ { "elements", elements }, { "dx", m_offset.x() }, { "dy", m_offset.y() } };
				if (m_detach)
					args.insert(QStringLiteral("detach"), true);
				m_hub.run(QStringLiteral("edit.move"), args);
			}
			break;
		case State::Pressed:
			if (m_collapse)
				select({ m_hit });
			break;
		case State::Band:
			if (m_moved)
				finishBand(view);
			else
				select(m_hit != 0 ? std::vector<Id>{ m_hit } : std::vector<Id>{});
			break;
		case State::Pan:
			if (!m_moved && !m_additive)
				select({});
			break;
		default:
			break;
		}
		m_offset = QPoint();
		m_clamped = false;
		m_turns = 0;
		m_mirrored = false;
		setState(view, State::Idle);
		event->accept();
		return true;
	}

	void SelectTool::finishBand(SheetView& view)
	{
		const Definition* block = nullptr;
		std::vector<Id> ids;
		if (shownSheet(view, &block))
			ids = elementsIn(*view.project(), *block, view.sheet(), QRectF(m_pressGrid, m_currentGrid).normalized(), bandMode());
		if (m_additive)
		{
			std::vector<Id> merged = selection();
			for (Id id : ids)
				if (!contains(merged, id))
					merged.push_back(id);
			ids = std::move(merged);
		}
		select(std::move(ids));
	}

	bool SelectTool::mouseDoubleClick(SheetView& view, QMouseEvent* event)
	{
		if (m_hub.session().context().simulating() || event->button() != Qt::LeftButton || event->modifiers() != Qt::NoModifier)
			return false;
		// A cross-reference text (T-116; drawn over the parts): shows the place it names.
		if (const std::optional<CrossReferenceHit> reference = crossReferenceUnder(view, event->position());
			reference && followCrossReference(view, *reference, &m_hub.session()))
		{
			setState(view, State::Idle);	// the release that follows does nothing
			event->accept();
			return true;
		}
		const Definition* block = nullptr;
		const Sheet* sheet = shownSheet(view, &block);
		Id hit = view.elementAt(event->position());
		if (const std::optional<InstanceLabel> label = labelAt(view, event->position()))
			hit = label->instance;	// a part's text (T-134) counts as its part
		if (sheet && hit != 0 && editText(view, hit))
		{
			setState(view, State::Idle);	// the release that follows does nothing
			event->accept();
			return true;
		}
		// A wire (T-129): its connection; on the connection the last call selected, the whole net on the sheet. U takes
		// the whole net at once (I-037).
		const std::optional<WireVertexHit> vertex = sheet ? vertexAt(view, event->position()) : std::nullopt;
		const Id wire = vertex ? vertex->wire : sheet && hit != 0 && block->wire(hit) ? hit : 0;
		if (wire != 0)
		{
			setState(view, State::Idle);	// the release that follows does nothing
			std::vector<Id> before = m_beforePress;
			std::sort(before.begin(), before.end());
			const CommandContext& context = m_hub.session().context();
			if (context.connectionRun.block == context.block && context.connectionRun.wires == before && contains(before, wire))
				select(m_beforePress);	// the first click of this double click shrank it to one segment
			m_vertex.reset();
			m_hub.run(QStringLiteral("edit.selectConnection"), { { "wire", qulonglong(wire) }, { "connection", true } });
			event->accept();
			return true;
		}
		if (!sheet || hit == 0 || !block->instance(hit))
			return false;	// empty space: a plain press
		setState(view, State::Idle);	// the release that follows does nothing
		// A block instance: push into it (T-075), or show the tab that shows its block already (T-145); edits there
		// change the shared definition.
		const Definition* placed = view.project()->definition(block->instance(hit)->definition);
		if (placed && placed->kind() == Definition::Kind::Block && view.enterInstance(hit))
		{
			event->accept();
			return true;
		}
		select({ hit });
		view.activateElement(hit);
		event->accept();
		return true;
	}

	bool SelectTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (floating())
		{
			if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier)
				cancelFloat();
			else if (isCommandKey(event, "edit.rotate"))
				m_float->rotate();
			else if (isCommandKey(event, "edit.mirror"))
				m_float->mirror();
			else
				return false;
			view.toolStateChanged();
			view.update();
			event->accept();
			return true;
		}
		if (m_hub.session().context().simulating())
			return false;
		if (event->key() == Qt::Key_Control && !m_ctrl)
		{
			m_ctrl = true;	// over a page reference: the hand cursor (T-156); the key goes on
			if (m_pageReference != 0)
				view.toolStateChanged();
			return false;
		}
		if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier)
		{
			if (m_state == State::Pressed || m_state == State::Drag || m_state == State::Band || m_state == State::VertexPressed
				|| m_state == State::VertexDrag || m_state == State::LabelPressed || m_state == State::LabelDrag || m_state == State::RightPressed)
			{
				dropPreview();
				m_label.reset();
				m_turns = 0;	// the drag's turns go with it (I-050)
				m_mirrored = false;
				setState(view, State::Cancelled);
			}
			else if (m_state == State::Idle && !selection().empty())
			{
				m_vertex.reset();
				m_selectedMirror.reset();
				select({});
			}
			else
				return false;
			event->accept();
			return true;
		}
		if (isDragTurnKey(event))
		{
			turnDrag(view, isCommandKey(event, "edit.mirror"));
			event->accept();
			return true;
		}
		if (m_state != State::Idle)
			return false;
		if (event->key() == Qt::Key_F2 && event->modifiers() == Qt::NoModifier && selection().size() == 1 && editText(view, selection().front()))
		{
			event->accept();
			return true;
		}
		if (event->key() == Qt::Key_Menu)
		{
			const QPointF mouse = view.mapFromGlobal(QCursor::pos());
			openMenu(view, view.rect().contains(mouse.toPoint()) ? mouse : QPointF(view.width(), view.height()) / 2);
			event->accept();
			return true;
		}
		if (isCommandKey(event, "edit.delete") && hideSelectedMirror(view))
		{
			event->accept();
			return true;
		}
		for (const char* id : { "edit.rotate", "edit.mirror", "edit.delete", "edit.selectConnection", "edit.moveSelection" })
			if (isCommandKey(event, id))
			{
				QAction* action = m_hub.action(QString::fromLatin1(id));
				if (action->isEnabled())
					action->trigger();
				event->accept();
				return true;
			}
		return false;
	}

	bool SelectTool::keyRelease(SheetView& view, QKeyEvent* event)
	{
		if (event->key() == Qt::Key_Control && m_ctrl)
		{
			m_ctrl = false;
			if (m_pageReference != 0)
				view.toolStateChanged();
		}
		return false;
	}

	std::vector<QRectF> SelectTool::labelFrames(const SheetView& view) const
	{
		std::vector<QRectF> frames;
		const Definition* block = nullptr;
		if (!shownSheet(view, &block) || m_hub.session().context().simulating() || view.zoom() < SheetView::kTextMinZoom)
			return frames;
		if (m_state == State::LabelDrag && m_label)
		{
			// The dragged text at its new place, as the preview draws it.
			const Definition* drawn = m_preview ? m_preview : block;
			const Project& project = m_preview && m_scratch ? *m_scratch : *view.project();
			for (const InstanceLabel& text : instanceLabels(project, *drawn, view.sheet(), QStringLiteral("IEC"), m_label->instance))
				if (text.key == m_label->key && text.kind == m_label->kind)
					frames.push_back(text.box);
			return frames;
		}
		// While the selection is dragged its texts are framed where the preview draws them; none for a refused move.
		const bool moving = m_state == State::Drag || m_state == State::VertexDrag;
		if (moving && (!m_preview || !m_scratch))
			return frames;
		if (!moving && m_state != State::Idle && m_state != State::Pressed && m_state != State::LabelPressed && m_state != State::Cancelled)
			return frames;	// an area is drawn, or move mode runs
		const Project& project = moving ? *m_scratch : *view.project();
		const Definition& drawn = moving ? *m_preview : *block;
		const std::vector<Id> ids = selection();
		for (Id id : ids)
			if (drawn.instance(id))
				for (const InstanceLabel& text : instanceLabels(project, drawn, view.sheet(), QStringLiteral("IEC"), id))
					frames.push_back(text.box);
		if (m_hoverLabel && m_state == State::Idle && !contains(ids, m_hoverLabel->instance))
			frames.push_back(m_hoverLabel->box);
		return frames;
	}

	void SelectTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		if (floating())
		{
			// The ghost: what the commit changes, in the selection colour, over the sheet (not in its static layers).
			const Project* ghost = m_float->ghost();
			const Definition* block = m_float->ghostBlock();
			if (&view != m_floatView || !ghost || !block || view.block() != m_float->block() || view.sheet() != m_float->sheet())
				return;
			Theme theme = Theme::get(view.theme());
			theme.bg = Qt::transparent;
			theme.showGrid = false;
			theme.ink = theme.sel;
			theme.label = theme.sel;
			painter.save();
			painter.setOpacity(kGhostOpacity);
			SheetRenderer renderer(*ghost, *block, m_float->sheet(), theme);
			renderer.setGridVisible(false);
			renderer.setPageMode(false);
			renderer.setTextsVisible(view.zoom() >= SheetView::kTextMinZoom);
			renderer.setLanguage(uiLanguage());
			renderer.paint(painter, QRectF(view.toGrid(QPointF(0, 0)), view.toGrid(QPointF(view.width(), view.height()))).normalized());
			painter.restore();
			return;
		}
		const Theme& theme = Theme::get(view.theme());
		// Wire vertices: the hovered one hollow, the selected one filled (at its dragged place while dragging).
		const Definition* block = nullptr;
		const Sheet* sheet = shownSheet(view, &block);
		const auto mark = [&](const WireVertexHit& vertex, bool filled, const QPoint& offset) {
			const Wire* wire = block ? block->wire(vertex.wire) : nullptr;
			if (!wire || vertex.index >= int(wire->points.size()) || wire->points[std::size_t(vertex.index)] != vertex.position)
				return;	// changed since (undo, another edit)
			const double side = kVertexMarkPixels / view.pixelsPerGrid();
			painter.save();
			painter.setRenderHint(QPainter::Antialiasing);
			painter.setPen(QPen(theme.sel, kOverlayPenPixels / view.pixelsPerGrid()));
			painter.setBrush(filled ? QBrush(theme.sel) : QBrush(Qt::NoBrush));
			painter.drawRect(QRectF(QPointF(vertex.position + offset) - QPointF(side, side) / 2, QSizeF(side, side)));
			painter.restore();
		};
		if (sheet && !m_hub.session().context().simulating())
		{
			for (const WireVertexHit& grip : grips(view))
				mark(grip, false, QPoint());
			if (m_hover && m_state == State::Idle)
				mark(*m_hover, false, QPoint());
			if (const std::optional<WireVertexHit> selected = selectedVertex())
				mark(*selected, true, m_state == State::VertexDrag && m_preview ? m_offset : QPoint());

			// Movable texts (T-155): a thin frame a little outside the text, one device pixel wide.
			const std::vector<QRectF> frames = labelFrames(view);
			if (!frames.empty())
			{
				const double gap = kLabelFrameGapPixels / view.pixelsPerGrid();
				QPen pen(theme.sel, 1);
				pen.setCosmetic(true);
				painter.save();
				painter.setRenderHint(QPainter::Antialiasing, false);
				painter.setPen(pen);
				painter.setBrush(Qt::NoBrush);
				for (const QRectF& box : frames)
					painter.drawRect(box.adjusted(-gap, -gap, gap, gap));
				painter.restore();
			}
			// The selected contact mirror (T-220): a wider frame and a tint, so Delete's target is plain.
			if (const std::optional<InstanceLabel> mirror = m_state == State::Idle ? selectedMirror(view) : std::nullopt)
			{
				const double gap = kLabelFrameGapPixels / view.pixelsPerGrid();
				QColor tint = theme.sel;
				tint.setAlphaF(0.15f);
				QPen pen(theme.sel, 2);
				pen.setCosmetic(true);
				painter.save();
				painter.setPen(pen);
				painter.setBrush(tint);
				painter.drawRect(mirror->box.adjusted(-gap, -gap, gap, gap));
				painter.restore();
			}
		}

		// The move preview is the view's (previewBlock()); outlines only when the move is refused.
		const bool preview = m_state == State::Drag && !m_offset.isNull() && !m_preview;
		if (!preview && !banding())
			return;
		QPen pen(theme.sel, kOverlayPenPixels / view.pixelsPerGrid(), Qt::DashLine);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(pen);
		painter.setBrush(Qt::NoBrush);
		if (preview)
		{
			// Outlines of the selected instances, labels, graphics and wires at their new place.
			if (sheet)
			{
				const std::vector<Id> ids = selection();
				const QPointF offset(m_offset);
				for (const Instance& instance : sheet->instances())
					if (contains(ids, instance.id()))
						painter.drawRect(instanceBounds(*view.project(), instance).translated(offset));
				for (const Label& label : sheet->labels())
					if (contains(ids, label.id()))
						painter.drawRect(labelBounds(label).translated(offset));
				for (const Graphic& graphic : sheet->graphics())
					if (contains(ids, graphic.id()))
						if (const QRectF box = graphicBounds(graphic); !box.isNull())
							painter.drawRect(box.translated(offset));
				for (const Wire& wire : sheet->wires())
					if (contains(ids, wire.id()))
					{
						QPolygonF line;
						for (const QPoint& p : wire.points)
							line << QPointF(p) + offset;
						painter.drawPolyline(line);
					}
			}
		}
		else
			paintArea(painter, theme, m_pressGrid, m_currentGrid, 1 / view.pixelsPerGrid());
		painter.restore();
	}

	QColor SelectTool::areaFill(const Theme& theme, AreaSelection mode)
	{
		QColor fill = theme.sel;
		if (mode == AreaSelection::Crossing)	// the selection blue turned to green (KiCad's crossing tint)
			fill = QColor::fromHsv((fill.hsvHue() + 360 - kCrossingHueShift) % 360, fill.hsvSaturation(), fill.value());
		fill.setAlpha(kBandAlpha);
		return fill;
	}

	void SelectTool::paintArea(QPainter& painter, const Theme& theme, const QPointF& from, const QPointF& to, double pixel)
	{
		const AreaSelection mode = areaSelectionOf(from, to);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(QPen(theme.sel, kOverlayPenPixels * pixel, mode == AreaSelection::Crossing ? Qt::DashLine : Qt::SolidLine));
		painter.setBrush(areaFill(theme, mode));
		painter.drawRect(QRectF(from, to).normalized());
		painter.restore();
	}

	QCursor SelectTool::cursor() const
	{
		switch (m_state)
		{
		case State::Drag:
		case State::VertexDrag:
		case State::LabelDrag:
		case State::Float:
			return QCursor(Qt::SizeAllCursor);
		case State::Pan:
			return QCursor(Qt::ClosedHandCursor);
		case State::Band:
			return QCursor(Qt::CrossCursor);
		case State::Idle:
			if (m_ctrl && m_pageReference != 0)
				return QCursor(Qt::PointingHandCursor);	// Ctrl+click goes to the counterpart (T-156)
			return QCursor(m_hover ? Qt::SizeAllCursor : Qt::ArrowCursor);
		default:
			return QCursor(m_hover ? Qt::SizeAllCursor : Qt::ArrowCursor);
		}
	}

	QString SelectTool::statusHint() const
	{
		// A move the frame stopped says so first (T-136).
		const auto atFrame = [](bool clamped, const QString& text) {
			return clamped ? QCoreApplication::translate("CircuitSimulator::SelectTool", "Stopped at the frame: nothing goes outside it. %1").arg(text) : text;
		};
		switch (m_state)
		{
		case State::Float:
			if (!m_float)
				break;
			if (!m_float->valid())
				return QCoreApplication::translate("CircuitSimulator::SelectTool", "Cannot place here; move on, or Esc cancels");
			{
				const auto key = [this](const char* id) {
					const QAction* action = m_hub.action(QString::fromLatin1(id));
					return action ? action->shortcut().toString(QKeySequence::NativeText) : QString();
				};
				const QString text = m_float->pasting()
					? QCoreApplication::translate("CircuitSimulator::SelectTool", "Placing the copy, moved by %1, %2 grid: click to place, %3 rotates, %4 mirrors, Esc or right-click cancels")
					: QCoreApplication::translate("CircuitSimulator::SelectTool", "Moving by %1, %2 grid: click to place, %3 rotates, %4 mirrors, Esc or right-click cancels");
				return atFrame(m_float->clamped(), text.arg(m_float->offset().x()).arg(m_float->offset().y()).arg(key("edit.rotate"), key("edit.mirror")));
			}
		case State::Drag:
		{
			const auto key = [this](const char* id) {
				const QAction* action = m_hub.action(QString::fromLatin1(id));
				return action ? action->shortcut().toString(QKeySequence::NativeText) : QString();
			};
			if (m_detach)
				return atFrame(m_clamped, QCoreApplication::translate("CircuitSimulator::SelectTool",
																	  "Moving detached by %1, %2 grid (the wires stay); release to place, %3 rotates, %4 mirrors, Esc cancels")
											  .arg(m_offset.x())
											  .arg(m_offset.y())
											  .arg(key("edit.rotate"), key("edit.mirror")));
			return atFrame(m_clamped, QCoreApplication::translate("CircuitSimulator::SelectTool", "Moving by %1, %2 grid; release to place, %3 rotates, %4 mirrors, Esc cancels")
										  .arg(m_offset.x())
										  .arg(m_offset.y())
										  .arg(key("edit.rotate"), key("edit.mirror")));
		}
		case State::VertexDrag:
			return atFrame(m_clamped, QCoreApplication::translate("CircuitSimulator::SelectTool", "Moving the wire corner by %1, %2 grid; release to place, Esc cancels").arg(m_offset.x()).arg(m_offset.y()));
		case State::LabelDrag:
			if (m_label)
				return QCoreApplication::translate("CircuitSimulator::SelectTool", "Moving the text by %1, %2 grid; release to place, Esc cancels")
					.arg(m_currentGrid.x() - m_pressGrid.x(), 0, 'f', 2)
					.arg(m_currentGrid.y() - m_pressGrid.y(), 0, 'f', 2);
			break;
		case State::Band:
			if (bandMode() == AreaSelection::Crossing)
				return QCoreApplication::translate("CircuitSimulator::SelectTool", "Crossing (dragged to the left): release to select everything the frame touches; Esc cancels");
			return QCoreApplication::translate("CircuitSimulator::SelectTool", "Window (dragged to the right): release to select what lies wholly inside the frame; Esc cancels");
		default:
			break;
		}
		const CommandContext& context = m_hub.session().context();
		const Definition* block = context.project.definition(context.block);
		if (const QString hint = m_state == State::Idle ? pageReferenceHint(block, m_pageReference) : QString(); !hint.isEmpty())
			return hint;
		if (m_state == State::Idle && m_selectedMirror && context.selection == std::vector<Id>{ m_selectedMirror->instance })
			return QCoreApplication::translate("CircuitSimulator::SelectTool", "Contact mirror: drag to move it, Del hides it (Properties: Show contact mirror brings it back)");
		if (block && std::any_of(context.selection.begin(), context.selection.end(), [block](Id id) { return block->wire(id) != nullptr; }))
			return QCoreApplication::translate("CircuitSimulator::SelectTool", "Wire: drag an end to move it, drag the wire to move it with its connections, Alt+drag to move it alone; double-click selects the connection, U the whole net");
		return QCoreApplication::translate("CircuitSimulator::SelectTool", "Click: select, Ctrl+click: add or remove, Shift+drag or right-drag: select an area, drag empty space: pan, right-click: menu");
	}

	QMenu* SelectTool::contextMenu(SheetView& view, const QPointF& viewport)
	{
		// A part's text (T-134) counts as its part, and offers to go back to its default place.
		const std::optional<InstanceLabel> label = labelAt(view, viewport);
		const Id hit = label ? label->instance : view.elementAt(viewport);
		m_hub.session().setCursor(rounded(view.toGrid(viewport)));
		if (hit == 0)
			select({});
		else if (!contains(selection(), hit))
			select({ hit });

		const Definition* block = nullptr;
		shownSheet(view, &block);
		const QStringList& ids = hit == 0 ? kEmptyMenu : block && block->wire(hit) ? kWireMenu : kPartMenu;
		QMenu* menu = m_hub.createMenu(ids, &view);
		menu->setObjectName(QString::fromLatin1(kMenuName));
		// Link and unlink contacts belong to pushbuttons and switches only (T-162): left out where they do nothing.
		for (const char* id : { "tool.linkContacts", "edit.unlinkContacts" })
			if (QAction* action = m_hub.action(QString::fromLatin1(id)); action && !m_hub.isEnabled(QString::fromLatin1(id)))
				menu->removeAction(action);
		// A block instance: Open in New Tab first (T-145).
		if (view.instancePlace(hit))
			if (QAction* newTab = m_hub.action(QString::fromLatin1(kOpenInNewTab)))
			{
				const QList<QAction*> actions = menu->actions();
				menu->insertAction(actions.isEmpty() ? nullptr : actions.front(), newTab);
				if (!actions.isEmpty())
					menu->insertSeparator(actions.front());
			}
		addLockAction(*menu, block, hit);
		// T-232: a wire or label of a logic net goes to the Scope by its net.
		if (const QString net = block && !label && (block->wire(hit) || block->label(hit))
									? ScopePanel::netNotation(m_hub.session().context(), view.block(), view.instancePath(), hit)
									: QString();
			!net.isEmpty())
		{
			QAction* add = new QAction(ActionHub::iconFor(QStringLiteral(":/icons/commands/scope.add.svg")),
									   QCoreApplication::translate("CircuitSimulator::SelectTool", "Add %1 to Scope").arg(net), menu);
			add->setObjectName(QStringLiteral("sheet.menu.scope.net"));
			ActionHub& hub = m_hub;
			QObject::connect(add, &QAction::triggered, menu, [&hub, net]() { hub.run(QStringLiteral("scope.add"), { { QStringLiteral("signal"), net } }); });
			if (!menu->actions().isEmpty())
				menu->addSeparator();
			menu->addAction(add);
		}
		if (label)
		{
			QAction* reset = new QAction(QCoreApplication::translate("CircuitSimulator::SelectTool", "Reset Label Position"), menu);
			reset->setObjectName(QStringLiteral("sheet.menu.resetLabel"));
			reset->setEnabled(!label->offset.isNull() && m_hub.session().isEnabled(QStringLiteral("edit.setInstanceText")));
			const qulonglong instance = qulonglong(label->instance);
			const QString key = label->key;
			QObject::connect(reset, &QAction::triggered, menu, [this, instance, key]() {
				m_hub.run(QStringLiteral("edit.setInstanceText"), { { "instance", instance }, { "key", key }, { "x", 0.0 }, { "y", 0.0 } });
			});
			const QList<QAction*> actions = menu->actions();
			menu->insertAction(actions.isEmpty() ? nullptr : actions.front(), reset);
			if (!actions.isEmpty())
				menu->insertSeparator(actions.front());
		}
		return menu;
	}

	// Lock or Unlock (T-096), whichever changes the block the clicked instance places; after block.dissolve. Disabled for
	// a library (read-only) block and while the command is disabled. The action keeps the id, not the instance.
	void SelectTool::addLockAction(QMenu& menu, const Definition* block, Id hit)
	{
		ProjectSession& session = m_hub.session();
		const Instance* instance = block ? block->instance(hit) : nullptr;
		const Definition* placed = instance ? session.context().project.definitionOf(*instance) : nullptr;
		if (!placed || placed->kind() != Definition::Kind::Block)
			return;
		const bool unlock = placed->locked;
		const QString command = unlock ? QStringLiteral("block.unlock") : QStringLiteral("block.lock");
		const QString text = unlock ? QCoreApplication::translate("CircuitSimulator::SelectTool", "Unlock")
									: QCoreApplication::translate("CircuitSimulator::SelectTool", "Lock");
		QAction* lock = new QAction(ActionHub::iconFor(QStringLiteral(":/icons/commands/block.lock.svg")), text, &menu);
		lock->setObjectName(unlock ? QStringLiteral("sheet.menu.unlock") : QStringLiteral("sheet.menu.lock"));
		lock->setEnabled(!placed->readOnly() && session.isEnabled(command));
		const QString definition = placed->id().toString(QUuid::WithoutBraces);
		QObject::connect(lock, &QAction::triggered, &menu, [this, command, definition]() { m_hub.run(command, { { QStringLiteral("definition"), definition } }); });

		// After block.dissolve (before the separator that follows it), else at the end.
		const QList<QAction*> actions = menu.actions();
		const qsizetype dissolve = actions.indexOf(m_hub.action(QStringLiteral("block.dissolve")));
		if (dissolve >= 0 && dissolve + 1 < actions.size())
			menu.insertAction(actions[dissolve + 1], lock);
		else
		{
			if (!actions.isEmpty() && !actions.back()->isSeparator())
				menu.addSeparator();
			menu.addAction(lock);
		}
	}

	bool SelectTool::editText(SheetView& view, Id element)
	{
		const Definition* block = nullptr;
		if (!shownSheet(view, &block) || m_hub.session().context().simulating())
			return false;
		ActionHub& hub = m_hub;
		if (const Label* label = block->label(element); label && label->kind != Label::Kind::Unknown)
		{
			const QString name = label->name;
			view.editText(QPointF(label->position), name, LabelTool::nameSuggestions(*view.project()), [&hub, element, name](const QString& text) {
				if (!text.trimmed().isEmpty() && text.trimmed() != name)
					hub.run(QStringLiteral("edit.renameLabel"), { { "label", qulonglong(element) }, { "name", text } });
			});
			return true;
		}
		const Graphic* graphic = block->graphic(element);
		if (!graphic || graphic->shape.type != SymbolShape::Type::Text)
			return false;
		const QRectF box = graphicBounds(*graphic);
		const SymbolShape shape = graphic->shape;
		view.editText(QPointF(box.left(), box.center().y()), shape.text, {}, [&hub, element, shape](const QString& text) {
			if (text.trimmed().isEmpty() || text == shape.text)
				return;
			SymbolShape changed = shape;
			changed.text = text;
			hub.run(QStringLiteral("edit.setGraphic"), { { "graphic", qulonglong(element) }, { "shape", writeShapeJson(changed).toVariantMap() } });
		});
		return true;
	}

	void SelectTool::openMenu(SheetView& view, const QPointF& viewport)
	{
		QMenu* menu = contextMenu(view, viewport);
		menu->setAttribute(Qt::WA_DeleteOnClose);
		menu->popup(view.mapToGlobal(viewport.toPoint()));
	}
}

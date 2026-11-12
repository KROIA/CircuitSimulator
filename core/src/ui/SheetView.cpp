// @file SheetView.cpp
// @brief SheetView: pan, zoom and fit, painting through the renderer, tool forwarding and the test hooks.
#include "ui/SheetView.h"
#include "render/HitTest.h"
#include "render/Overlays.h"
#include "render/SheetRenderer.h"
#include "ui/Translations.h"
#include <QDropEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QTimer>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kFitMargin = 2;			// grid units around the content when fitting
		constexpr double kHitTolerancePixels = 4;	// wires are hit within this many pixels (at least 0.3 grid)
		constexpr double kCursorArmPixels = 7;		// half the keyboard cursor's cross
		constexpr double kCursorPenPixels = 1.5;
		constexpr int kAttentionFrameMs = 30;			// repaint interval while attend() pulses
		constexpr double kAttentionWirePixels = 6;		// pen of a pulsing wire
		constexpr double kAttentionBoxPixels = 3;		// pen of a pulsing part's box
		constexpr double kAttentionMargin = 0.3;		// grid units around a pulsing part's box
		const double kTwoPi = 2 * std::acos(-1.0);
		constexpr int kBreadcrumbMargin = 6;			// px from the view's top-left corner

		QPoint nearestGrid(const QPointF& grid)
		{
			return QPoint(int(std::lround(grid.x())), int(std::lround(grid.y())));
		}

		bool isEnter(int key)
		{
			return key == Qt::Key_Return || key == Qt::Key_Enter;
		}

		// The arrows (plain or with Shift) and Enter (plain, Shift or Ctrl, as a click) of the keyboard cursor.
		bool isCursorKey(const QKeyEvent* event)
		{
			const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
			switch (event->key())
			{
			case Qt::Key_Left:
			case Qt::Key_Right:
			case Qt::Key_Up:
			case Qt::Key_Down:
				return modifiers == Qt::NoModifier || modifiers == Qt::ShiftModifier;
			case Qt::Key_Return:
			case Qt::Key_Enter:
				return (modifiers & ~(Qt::ShiftModifier | Qt::ControlModifier)) == Qt::NoModifier;
			default:
				return false;
			}
		}

		const Instance* instanceOn(const Sheet& sheet, Id id)
		{
			for (const Instance& instance : sheet.instances())
				if (instance.id() == id)
					return &instance;
			return nullptr;
		}

		const Wire* wireOn(const Sheet& sheet, Id id)
		{
			for (const Wire& wire : sheet.wires())
				if (wire.id() == id)
					return &wire;
			return nullptr;
		}

		// The grid point of the pin of `instance` whose terminal designation or name is `pin` (case-insensitive).
		std::optional<QPointF> pinOf(const Project& project, const Definition& block, const Instance& instance, const QString& pin)
		{
			const Definition* definition = project.definition(instance.definition);
			if (!definition)
				return std::nullopt;
			for (const PinDecl& decl : pinsOf(project, *definition))
				if (block.terminal(project, PinRef{ instance.id(), decl.id() }).compare(pin, Qt::CaseInsensitive) == 0
					|| decl.name.compare(pin, Qt::CaseInsensitive) == 0)
					return QPointF(instance.pinPosition(decl));
			return std::nullopt;
		}
	}

	SheetView::SheetView(int number, QWidget* parent)
		: QWidget(parent)
	{
		setObjectName(QStringLiteral("sheetView.%1").arg(number));
		setAttribute(Qt::WA_OpaquePaintEvent);	// the renderer fills every repainted pixel
		setFocusPolicy(Qt::StrongFocus);
		setMouseTracking(true);
		setContextMenuPolicy(Qt::PreventContextMenu);	// right clicks belong to the tool (its context menu)
		setCursor(m_tool->cursor());
		setAcceptDrops(true);	// parts from the library panel
	}

	SheetView::~SheetView()
	{
		attachSession(nullptr);
	}

	void SheetView::setDocument(const Project* project, const QUuid& block, Id sheet)
	{
		attachSession(nullptr);
		m_project = project;
		m_block = block;
		m_sheet = sheet;
		m_instancePath.clear();
		m_frame.reset();
		m_animation.clear();
		m_animatedBlock = QUuid();
		requestFit();
	}

	void SheetView::setSession(ProjectSession* session, const QUuid& block, Id sheet)
	{
		attachSession(session);
		m_project = session ? &session->context().project : nullptr;
		m_block = block;
		m_sheet = sheet;
		m_instancePath.clear();
		m_selection.clear();
		m_frame.reset();
		m_animation.clear();
		m_animatedBlock = QUuid();
		updateBreadcrumb();
		requestFit();
	}

	void SheetView::setLocation(const QUuid& block, Id sheet, bool fit, const InstancePath& path)
	{
		m_selection.clear();
		const bool moved = block != m_block || sheet != m_sheet || path != m_instancePath;
		m_block = block;
		m_sheet = sheet;
		m_instancePath = path;
		if (moved)
		{
			m_frame.reset();
			m_animation.clear();
			m_animatedBlock = QUuid();
			refreshFrame();
			updateBreadcrumb();
		}
		if (fit)
			requestFit();
		update();
		if (moved)
			emit locationMoved();
	}

	InstancePath SheetView::instancePath() const
	{
		return m_block.isNull() && m_session ? m_session->context().instancePath : m_instancePath;
	}

	void SheetView::moveTo(const QUuid& block, Id sheet, const InstancePath& path)
	{
		setLocation(block, sheet, true, path);
		if (m_current && m_session)
		{
			m_session->setLocation(block, sheet, path);
			m_session->setSelection({});
		}
	}

	bool SheetView::openInstance(Id instance)
	{
		const Definition* definition = blockDefinition();
		const Sheet* shown = definition ? definition->sheet(sheet()) : nullptr;
		const Instance* placed = shown ? instanceOn(*shown, instance) : nullptr;
		const Definition* inner = placed ? m_project->definition(placed->definition) : nullptr;
		if (!inner || inner->kind() != Definition::Kind::Block || inner->sheets().empty())
			return false;
		InstancePath path = instancePath();
		path.push_back(instance);
		moveTo(inner->id(), inner->sheets().front().id(), path);
		return true;
	}

	bool SheetView::openParent()
	{
		InstancePath path = instancePath();
		if (path.empty() || !m_project)
			return false;
		const Id instance = path.back();
		path.pop_back();
		const Definition* parent = m_project->definition(blockAtPath(*m_project, m_project->root, path));
		if (!parent || parent->sheets().empty())
			return false;
		Id holder = parent->sheets().front().id();	// the sheet that holds the instance
		for (const Sheet& candidate : parent->sheets())
			if (instanceOn(candidate, instance))
				holder = candidate.id();
		moveTo(parent->id(), holder, path);
		return true;
	}

	void SheetView::refreshFrame()
	{
		const SimulationRunner* runner = m_session ? m_session->context().runner.get() : nullptr;
		showFrame(runner ? runner->frame() : nullptr);
	}

	void SheetView::showFrame(std::shared_ptr<const Frame> frame)
	{
		const std::optional<InstancePath> path = frame && m_session ? livePath(m_session->context(), block(), instancePath()) : std::nullopt;
		if (path)
			setFrame(std::move(frame), *path);
		else
			setFrame(nullptr, m_blockPath);
	}

	void SheetView::updateBreadcrumb()
	{
		const InstancePath path = instancePath();
		if (path.empty() || !m_project)
		{
			if (m_breadcrumb)
				m_breadcrumb->hide();
			return;
		}
		if (!m_breadcrumb)
		{
			m_breadcrumb = new QLabel(this);
			m_breadcrumb->setObjectName(objectName() + QStringLiteral(".breadcrumb"));
			m_breadcrumb->setAutoFillBackground(true);
			m_breadcrumb->setAttribute(Qt::WA_TransparentForMouseEvents);	// clicks belong to the tool
			m_breadcrumb->setMargin(3);
			m_breadcrumb->move(kBreadcrumbMargin, kBreadcrumbMargin);
		}
		const QString language = uiLanguage();
		const Definition* root = m_project->definition(m_project->root);
		const QString rootName = root ? localized(root->name, language) : QString();
		QStringList levels{ rootName.isEmpty() ? tr("Root") : rootName };
		QUuid at = m_project->root;
		for (Id id : path)
		{
			const Definition* block = m_project->definition(at);
			const Instance* instance = block ? block->instance(id) : nullptr;
			const Definition* inner = instance ? m_project->definition(instance->definition) : nullptr;
			if (!inner)
				break;
			const Device* device = block->device(instance->device());
			const QString tag = device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(id);
			levels.append(tag + QLatin1Char(' ') + localized(inner->name, language));
			at = inner->id();
		}
		m_breadcrumb->setText(levels.join(QStringLiteral(" ") + QChar(0x203A) + QStringLiteral(" ")));
		m_breadcrumb->adjustSize();
		m_breadcrumb->show();
		m_breadcrumb->raise();
	}

	void SheetView::setCurrent(bool current)
	{
		if (current == m_current)
			return;
		if (!current && sharesSelection())
			m_selection = m_session->context().selection;
		m_current = current;
		if (current && m_session)
		{
			const Definition* definition = blockDefinition();	// an undo may have removed some of its selection
			m_selection.erase(std::remove_if(m_selection.begin(), m_selection.end(),
											 [definition](Id id) { return !definition || (!definition->instance(id) && !definition->wire(id)); }),
							  m_selection.end());
			if (!m_block.isNull())
				m_session->setLocation(m_block, m_sheet, m_instancePath);
			m_session->setCursor(m_cursorGrid);
			m_session->setSelection(m_selection);
		}
		update();
	}

	bool SheetView::sharesSelection() const
	{
		if (!m_current || !m_session)
			return false;
		const CommandContext& context = m_session->context();
		return m_block.isNull() || (context.block == m_block && context.sheet == m_sheet);
	}

	const std::vector<Id>& SheetView::selection() const
	{
		return sharesSelection() ? m_session->context().selection : m_selection;
	}

	void SheetView::attachSession(ProjectSession* session)
	{
		for (const QMetaObject::Connection& connection : m_connections)
			disconnect(connection);
		m_connections.clear();
		m_session = session;
		if (!session)
			return;
		m_connections.push_back(connect(session, &ProjectSession::documentChanged, this, [this]() { update(); }));
		m_connections.push_back(connect(session, &ProjectSession::selectionChanged, this, [this]()
										{
											if (sharesSelection())
											{
												m_selection = m_session->context().selection;
												update();
											}
										}));
		m_connections.push_back(connect(session, &ProjectSession::framePublished, this,
										[this](const std::shared_ptr<const Frame>& frame) { showFrame(frame); }));
		m_connections.push_back(connect(session, &ProjectSession::modeChanged, this, [this](bool simulating)
										{
											if (!simulating)
												setFrame(nullptr, m_blockPath);
										}));
		m_connections.push_back(connect(session, &QObject::destroyed, this, [this]() { setDocument(nullptr, {}, 0); }));
	}

	void SheetView::setFrame(std::shared_ptr<const Frame> frame, const InstancePath& blockPath)
	{
		CS_UI_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		const Definition* definition = frame ? blockDefinition() : nullptr;
		if (!definition || definition->id() != m_animatedBlock || blockPath != m_blockPath)
		{
			m_animation.clear();
			m_animatedBlock = definition ? definition->id() : QUuid();
		}
		m_frame = std::move(frame);
		m_blockPath = blockPath;
		if (definition)
			m_animation.update(*m_project, *definition, m_blockPath, *m_frame);
		update();
	}

	void SheetView::setTheme(Theme::Kind theme)
	{
		m_theme = theme;
		update();
	}

	void SheetView::setFlowVisible(bool visible)
	{
		m_flowVisible = visible;
		update();
	}

	void SheetView::setLegendEnabled(bool enabled)
	{
		m_legendEnabled = enabled;
		update();
	}

	const Project* SheetView::project() const
	{
		return m_project;
	}

	QUuid SheetView::block() const
	{
		return m_block.isNull() && m_session ? m_session->context().block : m_block;
	}

	Id SheetView::sheet() const
	{
		return m_block.isNull() && m_session ? m_session->context().sheet : m_sheet;
	}

	const Definition* SheetView::blockDefinition() const
	{
		return m_project ? m_project->definition(block()) : nullptr;
	}

	void SheetView::setTool(SheetTool* tool)
	{
		SheetTool* next = tool ? tool : &m_defaultTool;
		if (next == m_tool)
			return;
		m_tool->deactivate(*this);
		m_tool = next;
		m_tool->activate(*this);
		if (next != &m_defaultTool && !underMouse())
			sendCursorMouse(QEvent::MouseMove, m_cursorGrid, Qt::NoModifier);	// a ghost or preview at the keyboard cursor
		toolStateChanged();
		update();
	}

	void SheetView::toolStateChanged()
	{
		setCursor(m_tool->cursor());
		emit statusHintChanged(m_tool->statusHint());
	}

	void SheetView::activateElement(Id element)
	{
		emit elementActivated(element);
	}

	void SheetView::setZoom(double zoom, const QPointF& anchor)
	{
		const QPointF fixed = toGrid(anchor);
		m_zoom = std::clamp(zoom, std::min(kMinZoom, m_zoom), kMaxZoom);	// below 20 % only after a fit
		m_origin = fixed - anchor / pixelsPerGrid();
		update();
		emit zoomChanged(m_zoom);
	}

	void SheetView::setOrigin(const QPointF& origin)
	{
		m_origin = origin;
		update();
	}

	void SheetView::requestFit()
	{
		m_fitPending = true;
		if (!size().isEmpty())
			fit();
		update();
	}

	void SheetView::fit()
	{
		m_fitPending = false;
		const Definition* definition = blockDefinition();
		QRectF bounds = definition ? contentBounds(*m_project, *definition, sheet()) : QRectF();
		if (bounds.isNull() || size().isEmpty())
		{
			m_zoom = 1;
			m_origin = bounds.isNull() ? QPointF() : bounds.center() - QPointF(width(), height()) / (2 * pixelsPerGrid());
		}
		else
		{
			bounds.adjust(-kFitMargin, -kFitMargin, kFitMargin, kFitMargin);
			m_zoom = std::clamp(std::min(width() / bounds.width(), height() / bounds.height()) / kPixelsPerGrid, kMinFitZoom, kMaxZoom);
			m_origin = bounds.center() - QPointF(width(), height()) / (2 * pixelsPerGrid());
		}
		update();
		emit zoomChanged(m_zoom);
		if (!underMouse())
			setSessionCursor(QPointF(width(), height()) / 2);
	}

	void SheetView::setSessionCursor(const QPointF& viewport)
	{
		const QPoint nearest = nearestGrid(toGrid(viewport));
		if (m_session && m_current)
			m_session->setCursor(nearest);
		if (nearest != m_cursorGrid)
		{
			m_cursorGrid = nearest;
			emit cursorGridPositionChanged(nearest);
			if (hasFocus())
				update();	// the keyboard cursor
		}
	}

	void SheetView::setCursorGrid(const QPoint& grid)
	{
		// Pan so that the cursor keeps one grid step from the edges (when the view is that large).
		const double margin = pixelsPerGrid();
		const QPointF at = toViewport(QPointF(grid));
		QPointF shift;
		if (width() > 2 * margin)
		{
			if (at.x() < margin)
				shift.setX(at.x() - margin);
			else if (at.x() > width() - margin)
				shift.setX(at.x() - (width() - margin));
		}
		if (height() > 2 * margin)
		{
			if (at.y() < margin)
				shift.setY(at.y() - margin);
			else if (at.y() > height() - margin)
				shift.setY(at.y() - (height() - margin));
		}
		if (!shift.isNull())
			setOrigin(m_origin + shift / pixelsPerGrid());
		sendCursorMouse(QEvent::MouseMove, grid, Qt::NoModifier);
	}

	void SheetView::sendCursorMouse(QEvent::Type type, const QPoint& grid, Qt::KeyboardModifiers modifiers)
	{
		const QPointF at = toViewport(QPointF(grid));
		const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
		const Qt::MouseButtons buttons = type == QEvent::MouseButtonPress || (type == QEvent::MouseMove && m_cursorKeyDown) ? Qt::LeftButton : Qt::NoButton;
		QMouseEvent event(type, at, mapToGlobal(at), button, buttons, modifiers);
		switch (type)
		{
		case QEvent::MouseButtonPress:
			mousePressEvent(&event);
			break;
		case QEvent::MouseButtonRelease:
			mouseReleaseEvent(&event);
			break;
		default:
			mouseMoveEvent(&event);
			break;
		}
	}

	void SheetView::releaseCursorKey()
	{
		if (!m_cursorKeyDown)
			return;
		m_cursorKeyDown = false;
		sendCursorMouse(QEvent::MouseButtonRelease, m_cursorGrid, Qt::NoModifier);
	}

	bool SheetView::cursorKeyPress(QKeyEvent* event)
	{
		if (!isCursorKey(event) || m_panning)
			return false;
		event->accept();
		const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
		if (isEnter(event->key()))
		{
			if (event->isAutoRepeat())
				return true;
			releaseCursorKey();	// a press whose release never came (the key went up elsewhere)
			sendCursorMouse(QEvent::MouseMove, m_cursorGrid, Qt::NoModifier);	// the tool's mouse is at the cursor
			m_cursorKeyDown = true;
			sendCursorMouse(QEvent::MouseButtonPress, m_cursorGrid, modifiers);
			return true;
		}
		if (m_cursorKeyDown)
			return true;	// no drag with the keys: Ctrl+arrow moves the selection (edit.nudge*)
		const int step = modifiers.testFlag(Qt::ShiftModifier) ? kCursorBigStep : 1;
		QPoint delta;
		switch (event->key())
		{
		case Qt::Key_Left:
			delta.setX(-step);
			break;
		case Qt::Key_Right:
			delta.setX(step);
			break;
		case Qt::Key_Up:
			delta.setY(-step);
			break;
		default:
			delta.setY(step);
			break;
		}
		setCursorGrid(m_cursorGrid + delta);
		return true;
	}

	bool SheetView::attend(Id element)
	{
		const Definition* definition = blockDefinition();
		const Sheet* shown = definition ? definition->sheet(sheet()) : nullptr;
		if (!shown || (!instanceOn(*shown, element) && !wireOn(*shown, element)))
			return false;
		if (!m_attentionTimer)
		{
			m_attentionTimer = new QTimer(this);
			m_attentionTimer->setInterval(kAttentionFrameMs);
			connect(m_attentionTimer, &QTimer::timeout, this, [this]() {
				if (m_attentionClock.elapsed() >= qint64(kAttentionSeconds * 1000))
				{
					m_attention = 0;
					m_attentionTimer->stop();
				}
				update();
			});
		}
		m_attention = element;
		m_attentionClock.start();
		m_attentionTimer->start();
		update();
		return true;
	}

	double SheetView::attentionIntensity() const
	{
		if (m_attention == 0)
			return 0;
		const double seconds = double(m_attentionClock.elapsed()) / 1000;
		return 0.5 - 0.5 * std::cos(kTwoPi * seconds / kAttentionPeriod + kTwoPi / 2);	// starts at full intensity
	}

	void SheetView::paintAttention(QPainter& painter, const Theme& theme) const
	{
		const Definition* definition = blockDefinition();
		const Sheet* shown = definition ? definition->sheet(sheet()) : nullptr;
		if (m_attention == 0 || !shown)
			return;
		QColor colour = theme.hl;
		colour.setAlphaF(float(0.15 + 0.85 * attentionIntensity()));
		const double pixel = 1 / pixelsPerGrid();
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setBrush(Qt::NoBrush);
		if (const Wire* wire = wireOn(*shown, m_attention))
		{
			painter.setPen(QPen(colour, kAttentionWirePixels * pixel, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			QPolygonF line;
			for (const QPoint& point : wire->points)
				line.append(QPointF(point));
			painter.drawPolyline(line);
		}
		else if (const Instance* instance = instanceOn(*shown, m_attention))
		{
			painter.setPen(QPen(colour, kAttentionBoxPixels * pixel));
			QColor fill = colour;
			fill.setAlphaF(colour.alphaF() * 0.25f);
			painter.setBrush(fill);
			const QRectF box = instanceBounds(*m_project, *instance).adjusted(-kAttentionMargin, -kAttentionMargin, kAttentionMargin, kAttentionMargin);
			painter.drawRect(box);
		}
		painter.restore();
	}

	bool SheetView::centreOn(Id element)
	{
		const std::optional<QPointF> at = viewportPosition(element);
		if (!at)
			return false;
		setOrigin(m_origin + (*at - QPointF(width(), height()) / 2) / pixelsPerGrid());
		return true;
	}

	QPointF SheetView::toGrid(const QPointF& viewport) const
	{
		return m_origin + viewport / pixelsPerGrid();
	}

	QPointF SheetView::toViewport(const QPointF& grid) const
	{
		return (grid - m_origin) * pixelsPerGrid();
	}

	std::optional<QPointF> SheetView::viewportPosition(Id element, const QString& pin) const
	{
		const Definition* definition = blockDefinition();
		const Sheet* shown = definition ? definition->sheet(sheet()) : nullptr;
		if (!shown || element == 0)
			return std::nullopt;

		std::vector<const Instance*> candidates;
		const Wire* wire = wireOn(*shown, element);
		if (wire)
		{
			if (!pin.isEmpty() || wire->points.size() < 2)
				return std::nullopt;
			return toViewport((QPointF(wire->points[0]) + QPointF(wire->points[1])) / 2);
		}
		if (const Instance* single = instanceOn(*shown, element))
			candidates.push_back(single);
		else
			for (const Instance& instance : shown->instances())
				if (instance.device() == element)
					candidates.push_back(&instance);

		for (const Instance* instance : candidates)
		{
			if (pin.isEmpty())
				return toViewport(standInBox(*m_project, *instance).center());
			if (const std::optional<QPointF> position = pinOf(*m_project, *definition, *instance, pin))
				return toViewport(*position);
		}
		return std::nullopt;
	}

	std::optional<QPointF> SheetView::viewportPosition(const QString& notation, const QString& pin) const
	{
		const Definition* definition = blockDefinition();
		if (!definition)
			return std::nullopt;
		QString text = notation.startsWith(QLatin1Char('-')) ? notation.mid(1) : notation;
		QString pinText = pin;
		const qsizetype dot = text.indexOf(QLatin1Char('.'));
		if (dot >= 0)
		{
			if (pinText.isEmpty())
				pinText = text.mid(dot + 1);
			text.truncate(dot);
		}
		if (text.startsWith(QLatin1Char('#')))
		{
			bool ok = false;
			const Id id = text.mid(1).toUInt(&ok);
			return ok ? viewportPosition(id, pinText) : std::nullopt;
		}
		for (const Device& device : definition->devices())
			if (device.tag.compare(text, Qt::CaseInsensitive) == 0)
				return viewportPosition(device.id(), pinText);
		return std::nullopt;
	}

	Id SheetView::elementAt(const QPointF& viewport) const
	{
		const Definition* definition = blockDefinition();
		if (!definition)
			return 0;
		const double tolerance = std::max(0.3, kHitTolerancePixels / pixelsPerGrid());
		return CircuitSimulator::elementAt(*m_project, *definition, sheet(), toGrid(viewport), tolerance);
	}

	bool SheetView::event(QEvent* event)
	{
		if (event->type() == QEvent::ShortcutOverride
			&& (m_tool->shortcutOverride(*this, static_cast<QKeyEvent*>(event)) || isCursorKey(static_cast<QKeyEvent*>(event))))
		{
			event->accept();
			return true;
		}
		if (event->type() == QEvent::ToolTip)
		{
			const QHelpEvent* help = static_cast<QHelpEvent*>(event);
			const QString text = m_tool->toolTip(*this, help->pos());
			if (text.isEmpty())
				QToolTip::hideText();
			else
				QToolTip::showText(help->globalPos(), text, this);
			return true;
		}
		return QWidget::event(event);
	}

	void SheetView::paintEvent(QPaintEvent* event)
	{
		CS_UI_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Theme& theme = Theme::get(m_theme);
		const double scale = pixelsPerGrid();
		const QRectF dirty(event->rect());
		const QRectF visible(toGrid(dirty.topLeft()), dirty.size() / scale);

		// The renderer's convention (CircuitSimCli --bench-render): the caller maps grid units to pixels.
		QPainter painter(this);
		painter.scale(scale, scale);
		painter.translate(-m_origin);
		if (const Definition* definition = blockDefinition())
		{
			SheetRenderer renderer(*m_project, *definition, sheet(), theme);
			renderer.setFrame(m_frame.get(), m_blockPath);
			if (m_frame && definition->id() == m_animatedBlock)
				renderer.setAnimation(&m_animation);
			renderer.setGridVisible(m_zoom >= kGridMinZoom);
			renderer.setTextsVisible(m_zoom >= kTextMinZoom);
			renderer.setSelection(selection());
			renderer.setFlowVisible(m_flowVisible);
			renderer.setLanguage(uiLanguage());
			renderer.paint(painter, visible);
		}
		else
			painter.fillRect(visible, theme.bg);
		CS_UI_PROFILING_BLOCK("view overlays", CS_COLOR_STAGE_2);	// attention, tool overlay, keyboard cursor, legend
		paintAttention(painter, theme);
		m_tool->paintOverlay(*this, painter);
		if (hasFocus())
		{
			// The keyboard cursor: a cross with a small square at the grid point.
			const double pixel = 1 / scale;
			const QPointF at(m_cursorGrid);
			const double arm = kCursorArmPixels * pixel;
			painter.save();
			painter.setRenderHint(QPainter::Antialiasing);
			painter.setPen(QPen(theme.sel, kCursorPenPixels * pixel));
			painter.setBrush(Qt::NoBrush);
			painter.drawLine(at - QPointF(arm, 0), at + QPointF(arm, 0));
			painter.drawLine(at - QPointF(0, arm), at + QPointF(0, arm));
			painter.drawRect(QRectF(at - QPointF(arm, arm) / 2, at + QPointF(arm, arm) / 2));
			painter.restore();
		}
		if (legendVisible())
		{
			painter.resetTransform();
			drawLegend(painter, QRectF(rect()), theme);
		}
	}

	void SheetView::resizeEvent(QResizeEvent* event)
	{
		QWidget::resizeEvent(event);
		if (m_fitPending && !size().isEmpty())
			fit();
	}

	void SheetView::mousePressEvent(QMouseEvent* event)
	{
		if (event->button() == Qt::MiddleButton)
		{
			m_panning = true;
			m_panFrom = event->position();
			setCursor(Qt::ClosedHandCursor);
			event->accept();
			return;
		}
		if (!m_tool->mousePress(*this, event))
			QWidget::mousePressEvent(event);
	}

	void SheetView::mouseMoveEvent(QMouseEvent* event)
	{
		setSessionCursor(event->position());	// edit.paste, edit.place and the keyboard cursor go to the mouse
		if (m_panning)
		{
			setOrigin(m_origin - (event->position() - m_panFrom) / pixelsPerGrid());
			m_panFrom = event->position();
			event->accept();
			return;
		}
		if (!m_tool->mouseMove(*this, event))
			QWidget::mouseMoveEvent(event);
	}

	void SheetView::mouseReleaseEvent(QMouseEvent* event)
	{
		if (event->button() == Qt::MiddleButton && m_panning)
		{
			m_panning = false;
			setCursor(m_tool->cursor());
			event->accept();
			return;
		}
		if (!m_tool->mouseRelease(*this, event))
			QWidget::mouseReleaseEvent(event);
	}

	void SheetView::mouseDoubleClickEvent(QMouseEvent* event)
	{
		if (event->button() == Qt::MiddleButton || !m_tool->mouseDoubleClick(*this, event))
			mousePressEvent(event);	// as QWidget does: a press
	}

	void SheetView::leaveEvent(QEvent* event)
	{
		setSessionCursor(QPointF(width(), height()) / 2);	// without the mouse, paste goes to the middle of the view
		QWidget::leaveEvent(event);
	}

	void SheetView::wheelEvent(QWheelEvent* event)
	{
		if (m_tool->wheel(*this, event))
			return;
		const double notches = event->angleDelta().y() / 120.0;
		if (notches == 0)
		{
			QWidget::wheelEvent(event);
			return;
		}
		setZoom(m_zoom * std::pow(kWheelFactor, notches), event->position());
		event->accept();
	}

	void SheetView::keyPressEvent(QKeyEvent* event)
	{
		if (m_tool->keyPress(*this, event) || cursorKeyPress(event))
			return;
		// Esc while simulating pops out of a block instance (T-070; T-075 brings the full Esc chain and Alt+Up).
		if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier && m_session && m_session->context().simulating()
			&& openParent())
		{
			event->accept();
			return;
		}
		if (event->key() == Qt::Key_F && event->modifiers() == Qt::NoModifier)
		{
			fit();
			event->accept();
			return;
		}
		QWidget::keyPressEvent(event);
	}

	void SheetView::keyReleaseEvent(QKeyEvent* event)
	{
		if (m_tool->keyRelease(*this, event))
			return;
		if (isEnter(event->key()) && m_cursorKeyDown)
		{
			event->accept();
			if (!event->isAutoRepeat())
				releaseCursorKey();
			return;
		}
		QWidget::keyReleaseEvent(event);
	}

	void SheetView::focusInEvent(QFocusEvent* event)
	{
		QWidget::focusInEvent(event);
		update();	// the keyboard cursor
	}

	void SheetView::focusOutEvent(QFocusEvent* event)
	{
		releaseCursorKey();
		QWidget::focusOutEvent(event);
		update();
	}

	void addSheetViewCommands(CommandRegistry& registry, std::function<SheetView*()> view)
	{
		const auto enabled = [view](const CommandContext&) { return view() != nullptr; };
		const auto toggle = [view](void (SheetView::*set)(bool), bool (SheetView::*get)() const)
		{
			return [view, set, get](CommandContext&, const QVariantMap& arguments)
			{
				SheetView* shown = view();
				const bool on = arguments.contains(QStringLiteral("on")) ? arguments.value(QStringLiteral("on")).toBool() : !(shown->*get)();
				(shown->*set)(on);
				CommandResult result;
				result.data = on;
				return result;
			};
		};
		const unsigned flags = CommandFlag::EditMode | CommandFlag::SimulationMode;
		const ArgumentInfo on{ QStringLiteral("on"), ArgumentInfo::Type::Bool, false, QStringLiteral("Show (true) or hide (false); default: flip") };

		CommandInfo flow;
		flow.id = QStringLiteral("view.toggleFlow");
		flow.description = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Shows or hides the current-flow dots while simulating"));
		flow.arguments = { on };
		flow.flags = flags;
		flow.title = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Current flow"));
		flow.defaultShortcut = QKeySequence(Qt::Key_C);
		flow.icon = QStringLiteral(":/icons/commands/view.toggleFlow.svg");
		registry.add(flow, enabled, toggle(&SheetView::setFlowVisible, &SheetView::flowVisible));

		CommandInfo legend;
		legend.id = QStringLiteral("view.toggleLegend");
		legend.description = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Shows or hides the net colour legend while simulating"));
		legend.arguments = { on };
		legend.flags = flags;
		legend.title = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Legend"));
		legend.icon = QStringLiteral(":/icons/commands/view.toggleLegend.svg");
		registry.add(legend, enabled, toggle(&SheetView::setLegendEnabled, &SheetView::legendEnabled));
	}

	bool SheetView::acceptsDrop(const QDropEvent* event) const
	{
		return event->mimeData() && event->mimeData()->hasFormat(QLatin1String(kDefinitionMimeType)) && project()
			   && !(m_session && m_session->context().simulating());
	}

	void SheetView::dragEnterEvent(QDragEnterEvent* event)
	{
		if (acceptsDrop(event))
			event->acceptProposedAction();
	}

	void SheetView::dragMoveEvent(QDragMoveEvent* event)
	{
		if (acceptsDrop(event))
			event->acceptProposedAction();
		else
			event->ignore();
	}

	void SheetView::dropEvent(QDropEvent* event)
	{
		if (!acceptsDrop(event))
			return;
		event->acceptProposedAction();
		const QPointF grid = toGrid(event->position());
		const QString definition = QString::fromUtf8(event->mimeData()->data(QLatin1String(kDefinitionMimeType)));
		setFocus(Qt::OtherFocusReason);
		emit definitionDropped(definition, QPoint(int(std::lround(grid.x())), int(std::lround(grid.y()))));
	}
}

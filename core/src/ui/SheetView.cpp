// @file SheetView.cpp
// @brief SheetView: pan, zoom and fit, painting through the renderer, tool forwarding and the test hooks.
#include "ui/SheetView.h"
#include "render/HitTest.h"
#include "render/Overlays.h"
#include "render/SheetRenderer.h"
#include "model/SheetFormat.h"
#include "ui/Translations.h"
#include <QComboBox>
#include <QCompleter>
#include <QDropEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QTimer>
#include <QToolButton>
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
		constexpr std::size_t kHistoryLimit = 100;		// places kept per direction
		const QString kCrumbSeparator = QStringLiteral(" ") + QChar(0x203A) + QStringLiteral(" ");	// " › "
		constexpr int kCrumbHoverAlpha = 48;			// the link's background under the mouse
		constexpr int kTextEditMinWidth = 140;			// px of the in-place editor
		constexpr int kTextEditPadding = 24;			// px beyond the text's width

		// A level of the breadcrumb (T-094): a link to its level, underlined under the mouse with a pointing hand, or
		// the shown level in bold.
		class CrumbButton : public QToolButton
		{
		public:
			using QToolButton::QToolButton;

			void setLink(bool link)
			{
				m_link = link;
				setCursor(link ? Qt::PointingHandCursor : Qt::ArrowCursor);
				QFont shown = font();
				shown.setBold(!link);
				shown.setUnderline(link && underMouse());
				setFont(shown);
			}

		protected:
			void enterEvent(QEnterEvent* event) override
			{
				QToolButton::enterEvent(event);
				underline(m_link);
			}
			void leaveEvent(QEvent* event) override
			{
				QToolButton::leaveEvent(event);
				underline(false);
			}

		private:
			void underline(bool on)
			{
				QFont shown = font();
				shown.setUnderline(on);
				setFont(shown);
			}
			bool m_link = false;
		};

		QString cssColour(const QColor& colour, int alpha = 255)
		{
			return QStringLiteral("rgba(%1, %2, %3, %4)").arg(colour.red()).arg(colour.green()).arg(colour.blue()).arg(alpha);
		}

		// The style of a level: a link in the selection colour, or the shown level in the ink colour.
		QString crumbStyle(const Theme& theme, bool link)
		{
			return QStringLiteral("QToolButton { border: none; border-radius: 2px; padding: 1px 3px; background: transparent; color: %1; }"
								  "QToolButton:hover { background: %2; }")
				.arg(cssColour(link ? theme.sel : theme.ink), link ? cssColour(theme.sel, kCrumbHoverAlpha) : QStringLiteral("transparent"));
		}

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

		const Label* labelOn(const Sheet& sheet, Id id)
		{
			for (const Label& label : sheet.labels())
				if (label.id() == id)
					return &label;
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

		// The tag of the device of `instance` in `block`, else "#<id>".
		QString instanceTag(const Definition& block, const Instance& instance)
		{
			const Device* device = block.device(instance.device());
			return device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(instance.id());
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
		m_prebuildIdle = new QTimer(this);	// I-039
		m_prebuildIdle->setSingleShot(true);
		m_prebuildIdle->setInterval(kPrebuildIdleMs);
		connect(m_prebuildIdle, &QTimer::timeout, this, &SheetView::startPrebuild);
		m_prebuildSlice = new QTimer(this);
		m_prebuildSlice->setSingleShot(true);
		m_prebuildSlice->setInterval(0);
		connect(m_prebuildSlice, &QTimer::timeout, this, &SheetView::prebuildSlice);
	}

	SheetView::~SheetView()
	{
		// An open in-place editor goes without calling back: its focus leaving finishes nothing.
		QLineEdit* edit = m_textEdit;
		m_textEdit = nullptr;
		m_textDone = nullptr;
		delete edit;
		attachSession(nullptr);
	}

	void SheetView::setDocument(const Project* project, const QUuid& block, Id sheet)
	{
		attachSession(nullptr);
		clearNetHighlight();
		m_project = project;
		m_block = block;
		m_sheet = sheet;
		m_instancePath.clear();
		m_chooser = false;
		clearHistory();
		m_frame.reset();
		m_animation.clear();
		m_animatedBlock = QUuid();
		updateBreadcrumb();
		requestFit();
	}

	void SheetView::setSession(ProjectSession* session, const QUuid& block, Id sheet)
	{
		attachSession(session);
		clearNetHighlight();
		m_project = session ? &session->context().project : nullptr;
		m_block = block;
		m_sheet = sheet;
		m_instancePath.clear();
		m_chooser = false;
		clearHistory();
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
		InstancePath at = path;
		bool chooser = m_chooser && block == m_block;	// kept while the block stays
		if (path.empty() && m_project && !block.isNull() && block != m_project->root)
		{
			// Opened without an instance: the one the view shows of this block, else the first in walk order.
			chooser = true;
			if (block == m_block && !m_instancePath.empty() && blockAtPath(*m_project, m_project->root, m_instancePath) == block)
				at = m_instancePath;
			else
			{
				const std::vector<InstancePath> choices = instancePathsOf(*m_project, block);
				if (!choices.empty())
					at = choices.front();
			}
		}
		const bool moved = block != m_block || sheet != m_sheet || at != m_instancePath;
		if (moved && !this->block().isNull() && !m_fitPending && !m_viewportPending && !size().isEmpty())
			m_viewports[{ this->block(), this->sheet(), instancePath() }] = { toGrid(QPointF(width(), height()) / 2), m_zoom };	// T-139
		if (moved && !m_navigating && !m_block.isNull())
		{
			m_back.push_back({ m_block, m_sheet, m_instancePath });
			if (m_back.size() > kHistoryLimit)
				m_back.erase(m_back.begin());
			m_forward.clear();
		}
		m_block = block;
		m_sheet = sheet;
		m_instancePath = at;
		m_chooser = chooser;
		if (moved)
		{
			m_framePending.clear();
			closeTextEdit();
			clearNetHighlight();
			m_frame.reset();
			m_animation.clear();
			m_animatedBlock = QUuid();
			m_hoveredBlock = 0;	// of the sheet before; the next mouse move finds it again
			refreshFrame();
		}
		updateBreadcrumb();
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
		const std::tuple<QUuid, Id, InstancePath> before{ this->block(), this->sheet(), instancePath() };
		setLocation(block, sheet, true, path);
		// A place visited before shows its remembered viewport instead of the fit (T-139).
		const std::tuple<QUuid, Id, InstancePath> after{ this->block(), this->sheet(), instancePath() };
		const auto stored = after != before ? m_viewports.find(after) : m_viewports.end();
		if (stored != m_viewports.end())
			applyViewport(stored->second);
		if (m_current && m_session)
		{
			m_session->setLocation(m_block, m_sheet, m_instancePath);
			m_session->setSelection({});
		}
	}

	bool SheetView::lockedAway(const QUuid& block, bool report)
	{
		const Definition* definition = m_project ? m_project->definition(block) : nullptr;
		if (!definition || !definition->locked || block == this->block())
			return false;
		if (report)
			emit openRefused(lockedRefusal(*definition));
		return true;
	}

	Diagnostic SheetView::lockedRefusal(const Definition& block)
	{
		Diagnostic diagnostic;
		diagnostic.source = Diagnostic::Source::Edit;
		diagnostic.code = QStringLiteral("edit.locked");
		diagnostic.arguments = { block.id().toString(QUuid::WithoutBraces), localized(block.name, QStringLiteral("en")) };
		return diagnostic;
	}

	std::optional<SheetView::Place> SheetView::instancePlace(Id instance) const
	{
		const Definition* definition = blockDefinition();
		const Sheet* shown = definition ? definition->sheet(sheet()) : nullptr;
		const Instance* placed = shown && instance != 0 ? instanceOn(*shown, instance) : nullptr;
		const Definition* inner = placed ? m_project->definition(placed->definition) : nullptr;
		if (!inner || inner->kind() != Definition::Kind::Block || inner->sheets().empty())
			return std::nullopt;
		InstancePath path = instancePath();
		path.push_back(instance);
		if (blockAtPath(*m_project, m_project->root, path) != inner->id())
			path.clear();	// a block without an instance: the inner block's first instance (instance chooser)
		return Place{ inner->id(), inner->sheets().front().id(), path };
	}

	bool SheetView::openInstance(Id instance)
	{
		const std::optional<Place> place = instancePlace(instance);
		if (!place)
			return false;
		if (lockedAway(place->block, true))
			return true;	// handled: the message instead of the move
		moveTo(place->block, place->sheet, place->path);
		return true;
	}

	bool SheetView::enterInstance(Id instance)
	{
		const std::optional<Place> place = instancePlace(instance);
		if (place && m_redirect && !lockedAway(place->block, false) && m_redirect(*this, place->block, place->sheet, place->path, true))
			return true;
		return openInstance(instance);
	}

	bool SheetView::enterLevel(std::size_t level)
	{
		const std::optional<Place> place = levelPlace(level);
		if (place && m_redirect && !lockedAway(place->block, false) && m_redirect(*this, place->block, place->sheet, place->path, false))
			return true;
		return openLevel(level);
	}

	bool SheetView::openParent()
	{
		const std::size_t levels = instancePath().size();
		return openLevel(levels == 0 ? 0 : levels - 1);
	}

	bool SheetView::canOpenParent() const
	{
		return m_project && !block().isNull() && (!instancePath().empty() || block() != m_project->root);
	}

	std::optional<SheetView::Place> SheetView::levelPlace(std::size_t level) const
	{
		if (!m_project || block().isNull())
			return std::nullopt;
		InstancePath path = instancePath();
		if (level >= path.size())
		{
			// A definition without an instance: its only level above is the root.
			const Definition* root = m_project->definition(m_project->root);
			if (level != 0 || block() == m_project->root || !root || root->sheets().empty())
				return std::nullopt;
			return Place{ root->id(), root->sheets().front().id(), {} };
		}
		const Id instance = path[level];
		path.resize(level);
		const Definition* parent = m_project->definition(blockAtPath(*m_project, m_project->root, path));
		if (!parent || parent->sheets().empty())
			return std::nullopt;
		Id holder = parent->sheets().front().id();	// the sheet that holds the instance
		for (const Sheet& candidate : parent->sheets())
			if (instanceOn(candidate, instance))
				holder = candidate.id();
		return Place{ parent->id(), holder, path };
	}

	bool SheetView::openLevel(std::size_t level)
	{
		const std::optional<Place> place = levelPlace(level);
		if (!place || lockedAway(place->block, true))
			return false;
		// The place left, for openChild; a deeper one stays while the view goes up along its path.
		const Place left{ block(), sheet(), instancePath() };
		const bool onItsPath = m_leftChild && m_leftChild->path.size() > left.path.size()
							   && std::equal(left.path.begin(), left.path.end(), m_leftChild->path.begin());
		if (!onItsPath)
			m_leftChild = left;
		moveTo(place->block, place->sheet, place->path);
		return true;
	}

	Id SheetView::blockInstance(Id instance) const
	{
		const Definition* definition = blockDefinition();
		const Sheet* shown = definition ? definition->sheet(sheet()) : nullptr;
		const Instance* placed = shown && instance != 0 ? instanceOn(*shown, instance) : nullptr;
		const Definition* inner = placed ? m_project->definition(placed->definition) : nullptr;
		return inner && inner->kind() == Definition::Kind::Block && !inner->sheets().empty() ? placed->id() : 0;
	}

	Id SheetView::selectedBlockInstance() const
	{
		return selection().size() == 1 ? blockInstance(selection().front()) : 0;
	}

	void SheetView::setHoveredBlock(Id instance)
	{
		if (instance == m_hoveredBlock)
			return;
		m_hoveredBlock = instance;
		emit hoveredBlockChanged();
	}

	std::optional<SheetView::Place> SheetView::placeTowardsLeftChild() const
	{
		if (!m_leftChild || !m_project || block().isNull())
			return std::nullopt;
		const Place& left = *m_leftChild;
		const InstancePath path = instancePath();
		const Definition* leftBlock = m_project->definition(left.block);
		if (!leftBlock || !leftBlock->sheet(left.sheet))
			return std::nullopt;
		if (left.path.empty())
		{
			// Left a definition without an instance for the root: back to it.
			if (path.empty() && block() == m_project->root && left.block != m_project->root)
				return left;
			return std::nullopt;
		}
		if (left.path.size() <= path.size() || !std::equal(path.begin(), path.end(), left.path.begin())
			|| blockAtPath(*m_project, m_project->root, path) != block() || blockAtPath(*m_project, m_project->root, left.path) != left.block)
			return std::nullopt;	// not on its path, or changed since
		if (left.path.size() == path.size() + 1)
			return left;
		// A level in between: its block's sheet that holds the next instance down.
		InstancePath next(left.path.begin(), left.path.begin() + std::ptrdiff_t(path.size() + 1));
		const Definition* between = m_project->definition(blockAtPath(*m_project, m_project->root, next));
		if (!between || between->sheets().empty())
			return std::nullopt;
		Id holder = between->sheets().front().id();
		for (const Sheet& candidate : between->sheets())
			if (instanceOn(candidate, left.path[next.size()]))
				holder = candidate.id();
		return Place{ between->id(), holder, next };
	}

	bool SheetView::canOpenChild() const
	{
		return selectedBlockInstance() != 0 || blockInstance(m_hoveredBlock) != 0 || placeTowardsLeftChild().has_value();
	}

	bool SheetView::openChild()
	{
		// The selected block instance, else the one under the mouse (I-013), else back towards the level last left.
		if (const Id instance = selectedBlockInstance())
			return enterInstance(instance);
		if (const Id instance = blockInstance(m_hoveredBlock))
			return enterInstance(instance);
		const std::optional<Place> target = placeTowardsLeftChild();
		if (!target)
			return false;
		if (lockedAway(target->block, true))
			return true;	// handled: the message instead of the move
		moveTo(target->block, target->sheet, target->path);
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

	bool SheetView::back()
	{
		return stepHistory(m_back, m_forward);
	}

	bool SheetView::forward()
	{
		return stepHistory(m_forward, m_back);
	}

	bool SheetView::stepHistory(std::vector<Place>& from, std::vector<Place>& to)
	{
		while (!from.empty() && m_project)
		{
			const Place place = from.back();
			from.pop_back();
			const Definition* definition = m_project->definition(place.block);
			if (!definition || !definition->sheet(place.sheet)
				|| (!place.path.empty() && blockAtPath(*m_project, m_project->root, place.path) != place.block) || lockedAway(place.block, false))
				continue;	// removed or locked since
			if (!block().isNull())
				to.push_back({ block(), sheet(), instancePath() });
			m_navigating = true;
			moveTo(place.block, place.sheet, place.path);
			m_navigating = false;
			return true;
		}
		return false;
	}

	void SheetView::clearHistory()
	{
		m_back.clear();
		m_forward.clear();
		m_leftChild.reset();
		m_viewports.clear();
		m_viewportPending.reset();
	}

	bool SheetView::chooseInstance(int index)
	{
		if (!m_project || index < 0)
			return false;
		const std::vector<InstancePath> choices = instancePathsOf(*m_project, block());
		if (std::size_t(index) >= choices.size())
			return false;
		moveTo(block(), sheet(), choices[std::size_t(index)]);
		return true;
	}

	void SheetView::updateBreadcrumb()
	{
		const QUuid shown = block();
		const InstancePath path = instancePath();
		if (!m_project || shown.isNull() || (shown == m_project->root && path.empty()))
		{
			if (m_breadcrumb)
				m_breadcrumb->hide();
			return;
		}
		if (!m_breadcrumb)
		{
			m_breadcrumb = new QWidget(this);
			m_breadcrumb->setObjectName(objectName() + QStringLiteral(".breadcrumb"));
			m_breadcrumb->setAttribute(Qt::WA_StyledBackground);	// the panel of the style sheet below
			m_breadcrumb->setProperty("crumbPanel", true);
			m_breadcrumb->setCursor(Qt::ArrowCursor);
			QHBoxLayout* layout = new QHBoxLayout(m_breadcrumb);
			layout->setContentsMargins(3, 1, 3, 1);
			layout->setSpacing(0);
			m_instances = new QComboBox(m_breadcrumb);
			m_instances->setObjectName(objectName() + QStringLiteral(".breadcrumb.instances"));
			m_instances->setToolTip(tr("The instance shown, with its live values while simulating"));
			m_instances->setFocusPolicy(Qt::NoFocus);
			layout->addWidget(m_instances);
			connect(m_instances, &QComboBox::currentIndexChanged, this, [this](int index) { chooseInstance(index); });
			m_readOnly = new QLabel(tr("read-only"), m_breadcrumb);
			m_readOnly->setObjectName(objectName() + QStringLiteral(".breadcrumb.readOnly"));
			m_readOnly->setContentsMargins(6, 0, 3, 0);
			m_readOnly->setForegroundRole(QPalette::PlaceholderText);	// greyed, but its tooltip shows
			layout->insertWidget(0, m_readOnly);
			m_breadcrumb->move(kBreadcrumbMargin, kBreadcrumbMargin);
		}

		// The levels: the root, then per instance its tag and definition; a definition without an instance by name.
		const QString language = uiLanguage();
		const Definition* root = m_project->definition(m_project->root);
		const QString rootName = root ? localized(root->name, language) : QString();
		QStringList levels{ rootName.isEmpty() ? tr("Root") : rootName };
		QUuid at = m_project->root;
		for (Id id : path)
		{
			const Definition* holder = m_project->definition(at);
			const Instance* instance = holder ? holder->instance(id) : nullptr;
			const Definition* inner = instance ? m_project->definition(instance->definition) : nullptr;
			if (!inner)
				break;
			levels.append(QStringLiteral("%1 (%2)").arg(instanceTag(*holder, *instance), localized(inner->name, language)));
			at = inner->id();
		}
		if (path.empty())
			if (const Definition* definition = m_project->definition(shown))
				levels.append(localized(definition->name, language));

		QHBoxLayout* layout = static_cast<QHBoxLayout*>(m_breadcrumb->layout());
		while (m_crumbs.size() < std::size_t(levels.size()))
		{
			const std::size_t level = m_crumbs.size();
			if (level > 0)
			{
				QLabel* separator = new QLabel(kCrumbSeparator.trimmed(), m_breadcrumb);
				separator->setContentsMargins(3, 0, 3, 0);
				layout->insertWidget(layout->indexOf(m_readOnly), separator);
				m_crumbSeparators.push_back(separator);
			}
			CrumbButton* crumb = new CrumbButton(m_breadcrumb);
			crumb->setObjectName(objectName() + QStringLiteral(".breadcrumb.%1").arg(level));
			crumb->setFocusPolicy(Qt::NoFocus);
			connect(crumb, &QToolButton::clicked, this, [this, level]() { enterLevel(level); });
			layout->insertWidget(layout->indexOf(m_readOnly), crumb);
			m_crumbs.push_back(crumb);
		}
		// The theme: a panel like the legend's, links in the selection colour (T-094).
		const Theme& theme = Theme::get(m_theme);
		const QString panelStyle = QStringLiteral("QWidget[crumbPanel=\"true\"] { background: %1; border: 1px solid %2; border-radius: 3px; }"
												  "QLabel { color: %3; background: transparent; }")
									   .arg(cssColour(theme.panel), cssColour(theme.border), cssColour(theme.label));
		if (m_breadcrumb->styleSheet() != panelStyle)
			m_breadcrumb->setStyleSheet(panelStyle);
		for (std::size_t level = 0; level < m_crumbs.size(); ++level)
		{
			const bool used = level < std::size_t(levels.size());
			CrumbButton* crumb = static_cast<CrumbButton*>(m_crumbs[level]);
			crumb->setVisible(used);
			if (level > 0)
				m_crumbSeparators[level - 1]->setVisible(used);
			if (!used)
				continue;
			const QString text = levels[qsizetype(level)];
			const bool link = level + 1 < std::size_t(levels.size());	// the shown level is no link
			crumb->setText(mnemonicSafe(text));	// a block name may hold '&' (I-026)
			crumb->setLink(link);
			const QString style = crumbStyle(theme, link);
			if (crumb->styleSheet() != style)
				crumb->setStyleSheet(style);
			crumb->setToolTip(link ? tr("Go to %1").arg(text) : QString());
		}

		// The instance chooser.
		if (m_chooser)
		{
			const QSignalBlocker blocker(m_instances);
			const std::vector<InstancePath> choices = instancePathsOf(*m_project, shown);
			QStringList items;
			for (const InstancePath& choice : choices)
				items.append(instancePathText(*m_project, choice));
			if (choices.empty())
				items.append(tr("No instance"));
			QStringList shownItems;
			for (int index = 0; index < m_instances->count(); ++index)
				shownItems.append(m_instances->itemText(index));
			if (items != shownItems)	// unchanged items stay: this may run from the combo box's own signal
			{
				m_instances->clear();
				m_instances->addItems(items);
			}
			const auto current = std::find(choices.begin(), choices.end(), path);
			m_instances->setCurrentIndex(current == choices.end() ? 0 : int(current - choices.begin()));
			m_instances->setEnabled(!choices.empty());
		}
		m_instances->setVisible(m_chooser);
		const Definition* shownDefinition = m_project->definition(shown);
		m_readOnly->setVisible(shownDefinition && shownDefinition->readOnly());
		m_readOnly->setToolTip(shownDefinition ? tr("From the library %1: it cannot be changed here.").arg(shownDefinition->origin.name) : QString());
		m_breadcrumb->adjustSize();
		m_breadcrumb->show();
		m_breadcrumb->raise();
	}

	QString SheetView::breadcrumbText() const
	{
		QStringList levels;
		if (m_breadcrumb && !m_breadcrumb->isHidden())
			for (const QToolButton* crumb : m_crumbs)
				if (!crumb->isHidden())
					levels.append(plainText(crumb->text()));
		return levels.join(kCrumbSeparator);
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
		m_connections.push_back(connect(session, &ProjectSession::documentChanged, this, [this]()
										{
											updateBreadcrumb();	// renamed blocks and tags
											clearNetHighlight();	// the net may have changed (T-132)
											update();
										}));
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
											clearNetHighlight();	// T-132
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
		if (!m_frame && frame)
			m_cursorByKeys = false;	// the simulation starts: no keyboard cursor until a cursor key (T-214)
		m_frame = std::move(frame);
		m_blockPath = blockPath;
		if (definition)
			m_animation.update(*m_project, *definition, m_blockPath, *m_frame);
		update();
	}

	void SheetView::setTheme(Theme::Kind theme)
	{
		m_theme = theme;
		updateBreadcrumb();	// its colours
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
		closeTextEdit();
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

	void SheetView::editText(const QPointF& at, const QString& text, const QStringList& completions, std::function<void(const QString&)> done)
	{
		closeTextEdit();
		m_textAt = at;
		m_textDone = std::move(done);
		m_textEdit = new QLineEdit(text, this);
		m_textEdit->setObjectName(objectName() + QStringLiteral(".textEdit"));
		if (!completions.isEmpty())
		{
			QCompleter* completer = new QCompleter(completions, m_textEdit);
			completer->setCaseSensitivity(Qt::CaseInsensitive);
			m_textEdit->setCompleter(completer);
		}
		m_textEdit->installEventFilter(this);
		QLineEdit* edit = m_textEdit;
		connect(edit, &QLineEdit::editingFinished, this, [this, edit]() {
			if (edit == m_textEdit)
				finishTextEdit(true);
		});
		placeTextEdit();
		m_textEdit->show();
		m_textEdit->setFocus(Qt::OtherFocusReason);
		m_textEdit->selectAll();
	}

	void SheetView::closeTextEdit()
	{
		finishTextEdit(false);
	}

	void SheetView::finishTextEdit(bool commit)
	{
		QLineEdit* edit = m_textEdit;
		if (!edit)
			return;
		const std::function<void(const QString&)> done = std::move(m_textDone);
		m_textDone = nullptr;
		m_textEdit = nullptr;	// before hiding: the focus leaving it finishes nothing more
		const QString text = edit->text();
		const bool focused = edit->hasFocus();
		edit->hide();
		edit->deleteLater();
		if (focused)
			setFocus(Qt::OtherFocusReason);
		if (commit && done)
			done(text);
	}

	void SheetView::placeTextEdit()
	{
		if (!m_textEdit)
			return;
		const QPointF at = toViewport(m_textAt);
		const int height = m_textEdit->sizeHint().height();
		const int width = std::max(kTextEditMinWidth, m_textEdit->fontMetrics().horizontalAdvance(m_textEdit->text()) + kTextEditPadding);
		m_textEdit->setGeometry(int(std::lround(at.x())), int(std::lround(at.y())) - height / 2, width, height);
	}

	bool SheetView::eventFilter(QObject* watched, QEvent* event)
	{
		// Esc cancels; Enter commits here, because the line edit lets it on to the view (a click at the keyboard cursor).
		if (watched == m_textEdit && m_textEdit && event->type() == QEvent::KeyPress)
		{
			const int key = static_cast<QKeyEvent*>(event)->key();
			if (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter)
			{
				finishTextEdit(key != Qt::Key_Escape);
				return true;
			}
		}
		return QWidget::eventFilter(watched, event);
	}

	void SheetView::setZoom(double zoom, const QPointF& anchor)
	{
		const QPointF fixed = toGrid(anchor);
		m_fitUnpainted = false;
		m_zoom = std::clamp(zoom, std::min(kMinZoom, m_zoom), kMaxZoom);	// below 20 % only after a fit
		m_origin = clampedOrigin(fixed - anchor / pixelsPerGrid());
		placeTextEdit();
		update();
		emit zoomChanged(m_zoom);
	}

	void SheetView::setOrigin(const QPointF& origin)
	{
		m_fitUnpainted = false;
		m_origin = clampedOrigin(origin);
		placeTextEdit();
		update();
	}

	QPointF SheetView::clampedOrigin(const QPointF& origin, std::optional<double> zoom) const
	{
		if (!m_project || size().isEmpty())
			return origin;
		const SheetLayout layout = sheetLayout(*m_project, block(), sheet());
		if (!layout.hasPaper())
			return origin;
		const QPointF half = QPointF(width(), height()) / (2 * (zoom ? kPixelsPerGrid * *zoom : pixelsPerGrid()));
		const QPointF centre = origin + half;
		const QPointF kept(std::clamp(centre.x(), layout.paper.left(), layout.paper.right()), std::clamp(centre.y(), layout.paper.top(), layout.paper.bottom()));
		return kept - half;
	}

	void SheetView::startPrebuild()
	{
		cancelPrebuild();
		const Definition* definition = blockDefinition();
		if (!definition || !isVisible() || size().isEmpty() || m_tool->previewBlock() || QGuiApplication::mouseButtons() != Qt::NoButton)
			return;
		// The zooms and origins setZoom gives for one wheel notch in and out at the mouse, computed the same way (an
		// image fits only bit for bit).
		const QPointF anchor = m_wheelAnchor;
		const QPointF fixed = toGrid(anchor);
		for (const double notches : { 1.0, -1.0 })
		{
			const double zoom = std::clamp(m_zoom * std::pow(kWheelFactor, notches), std::min(kMinZoom, m_zoom), kMaxZoom);
			if (zoom != m_zoom)
				m_prebuildTargets.push_back({ zoom, clampedOrigin(fixed - anchor / (kPixelsPerGrid * zoom), zoom) });
		}
		m_prebuildStep = 0;
		m_prebuildZoom = m_zoom;
		m_prebuildOrigin = m_origin;
		m_prebuildSize = size();
		if (!m_prebuildTargets.empty())
			m_prebuildSlice->start();
	}

	void SheetView::prebuildSlice()
	{
		CS_UI_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Definition* definition = blockDefinition();
		if (m_prebuildTargets.empty() || !definition || m_zoom != m_prebuildZoom || m_origin != m_prebuildOrigin || size() != m_prebuildSize
			|| m_tool->previewBlock())
		{
			cancelPrebuild();	// the view changed since the start: the targets are wrong
			return;
		}
		// Per target kPrebuildBands warm-up slices, then the image.
		const int perTarget = kPrebuildBands + 1;
		const std::size_t index = std::size_t(m_prebuildStep / perTarget);
		const int step = m_prebuildStep % perTarget;
		const PrebuildTarget target = m_prebuildTargets[index];
		const qreal ratio = devicePixelRatioF();
		const QSize pixels(int(std::lround(width() * ratio)), int(std::lround(height() * ratio)));
		const double scale = kPixelsPerGrid * target.zoom;
		QTransform transform;
		transform.scale(scale, scale);
		transform.translate(-target.origin.x(), -target.origin.y());
		SheetRenderer renderer(*m_project, *definition, sheet(), Theme::get(m_theme));
		configureRenderer(renderer, *definition, target.zoom);
		if (step < kPrebuildBands)
			warmGlyphs(renderer, transform, pixels, ratio, step, kPrebuildBands);
		else
			m_prepared[index].prepare(renderer, transform, pixels, ratio);
		if (++m_prebuildStep < int(m_prebuildTargets.size()) * perTarget)
			m_prebuildSlice->start();
		else
			m_prebuildTargets.clear();	// done
	}

	void SheetView::cancelPrebuild()
	{
		m_prebuildIdle->stop();
		m_prebuildSlice->stop();
		m_prebuildTargets.clear();
		m_prebuildStep = 0;
	}

	void SheetView::prebuildNow()
	{
		startPrebuild();
		while (!m_prebuildTargets.empty())
			prebuildSlice();
		m_prebuildSlice->stop();
	}

	int SheetView::preparedImages() const
	{
		return int(m_prepared[0].hasImage()) + int(m_prepared[1].hasImage());
	}

	void SheetView::configureRenderer(SheetRenderer& renderer, const Definition& definition, double zoom) const
	{
		renderer.setFrame(m_frame.get(), m_blockPath);
		if (m_frame && definition.id() == m_animatedBlock)
			renderer.setAnimation(&m_animation);
		renderer.setGridVisible(zoom >= kGridMinZoom);
		renderer.setTextsVisible(zoom >= kTextMinZoom);
		renderer.setSelection(selection());
		renderer.setFlowVisible(m_flowVisible);
		renderer.setLanguage(uiLanguage());
		renderer.setDocumentPage(m_pageNumber, m_pageCount);
	}

	void SheetView::requestFit()
	{
		m_viewportPending.reset();
		m_fitPending = true;
		if (!size().isEmpty())
			fit();
		update();
	}

	void SheetView::fit()
	{
		const Definition* definition = blockDefinition();
		fitRect(definition ? contentBounds(*m_project, *definition, sheet()) : QRectF());
	}

	void SheetView::fitRect(const QRectF& content)
	{
		m_fitPending = false;
		m_viewportPending.reset();
		QRectF bounds = content;
		if (bounds.isNull() || size().isEmpty())
		{
			m_zoom = 1;
			m_origin = clampedOrigin(bounds.isNull() ? QPointF() : bounds.center() - QPointF(width(), height()) / (2 * pixelsPerGrid()));
		}
		else
		{
			bounds.adjust(-kFitMargin, -kFitMargin, kFitMargin, kFitMargin);
			m_zoom = std::clamp(std::min(width() / bounds.width(), height() / bounds.height()) / kPixelsPerGrid, kMinFitZoom, kMaxZoom);
			m_origin = clampedOrigin(bounds.center() - QPointF(width(), height()) / (2 * pixelsPerGrid()));
		}
		m_fitUnpainted = true;
		placeTextEdit();
		update();
		emit zoomChanged(m_zoom);
		if (!underMouse())
		{
			setSessionCursor(QPointF(width(), height()) / 2);
			// A hover mark from before (the keyboard cursor's move when the tool was set, at the zoom of a view not yet
			// laid out) would stay at a vertex the mouse is not at (I-029).
			m_tool->mouseLeave(*this);
		}
	}

	void SheetView::applyViewport(const Viewport& viewport)
	{
		m_fitPending = false;
		m_fitUnpainted = false;
		if (size().isEmpty())
		{
			m_viewportPending = viewport;
			return;
		}
		m_viewportPending.reset();
		m_zoom = std::clamp(viewport.zoom, kMinFitZoom, kMaxZoom);
		m_origin = clampedOrigin(viewport.centre - QPointF(width(), height()) / (2 * pixelsPerGrid()));
		placeTextEdit();
		update();
		emit zoomChanged(m_zoom);
		if (!underMouse())
		{
			setSessionCursor(QPointF(width(), height()) / 2);
			m_tool->mouseLeave(*this);	// no stale hover mark (I-029), as fitRect()
		}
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
		const bool wasCursorMouse = m_cursorMouse;
		m_cursorMouse = true;	// not the mouse: pointer() stays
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
		m_cursorMouse = wasCursorMouse;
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
		if (!m_cursorByKeys)
		{
			m_cursorByKeys = true;	// shows the cursor while simulating (T-214)
			update();
		}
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
		if (!shown || (!instanceOn(*shown, element) && !wireOn(*shown, element) && !labelOn(*shown, element)))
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
		else if (const Label* label = labelOn(*shown, m_attention))
		{
			// A page reference reached in simulation mode, where it is not selected (T-158).
			painter.setPen(QPen(colour, kAttentionBoxPixels * pixel));
			QColor fill = colour;
			fill.setAlphaF(colour.alphaF() * 0.25f);
			painter.setBrush(fill);
			painter.drawRect(labelBounds(*label).adjusted(-kAttentionMargin, -kAttentionMargin, kAttentionMargin, kAttentionMargin));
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

	QRectF SheetView::elementArea(const std::vector<Id>& elements) const
	{
		const Definition* definition = blockDefinition();
		const Sheet* shown = definition ? definition->sheet(sheet()) : nullptr;
		QRectF area;
		if (!shown)
			return area;
		const auto add = [&area](const QRectF& box) { area = area.isNull() ? box : area.united(box); };
		const auto addInstance = [this, &add](const Instance& instance) {
			add(instanceBounds(*m_project, instance).adjusted(-kAttentionMargin, -kAttentionMargin, kAttentionMargin, kAttentionMargin));
		};
		for (const Id element : elements)
		{
			if (element == 0)
				continue;
			if (const Wire* wire = wireOn(*shown, element))
			{
				for (const QPoint& point : wire->points)
					add(QRectF(QPointF(point) - QPointF(kAttentionMargin, kAttentionMargin), QSizeF(2 * kAttentionMargin, 2 * kAttentionMargin)));
			}
			else if (const Instance* instance = instanceOn(*shown, element))
				addInstance(*instance);
			else if (const Label* label = labelOn(*shown, element))
				add(labelBounds(*label));
			else
				for (const Instance& part : shown->instances())
					if (part.device() == element)
						addInstance(part);
		}
		return area;
	}

	bool SheetView::bringIntoView(const std::vector<Id>& elements)
	{
		const QRectF area = elementArea(elements);
		if (area.isNull())
			return false;
		if (size().isEmpty())
		{
			m_framePending = elements;	// resizeEvent, after the pending fit or viewport
			return true;
		}
		m_framePending.clear();
		const QSizeF view(width(), height());
		if (QRectF(m_origin, view / pixelsPerGrid()).contains(area))
			return true;	// fully visible: the view stays
		const QRectF framed = area.adjusted(-kFrameMargin, -kFrameMargin, kFrameMargin, kFrameMargin);
		const double fits = std::min(view.width() / framed.width(), view.height() / framed.height()) / kPixelsPerGrid;
		const double zoom = std::clamp(std::min(m_zoom, fits), kMinFitZoom, kMaxZoom);
		const bool zoomed = zoom != m_zoom;
		m_zoom = zoom;
		setOrigin(area.center() - QPointF(view.width(), view.height()) / (2 * pixelsPerGrid()));
		if (zoomed)
			emit zoomChanged(m_zoom);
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
		if (event->type() == QEvent::Hide)
		{
			m_staticLayers.clear();	// a view in a background tab keeps no image (T-122)
			m_prepared[0].clear();	// nor prepared ones (I-039)
			m_prepared[1].clear();
		}
		switch (event->type())
		{
		case QEvent::Hide:
		case QEvent::Resize:
		case QEvent::KeyPress:
		case QEvent::MouseButtonPress:
		case QEvent::MouseButtonDblClick:
			cancelPrebuild();	// input goes first (I-039)
			break;
		default:
			break;
		}
		if (event->type() == QEvent::ShortcutOverride && (m_netPicking || netHighlight())
			&& static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && static_cast<QKeyEvent*>(event)->modifiers() == Qt::NoModifier)
		{
			event->accept();	// Esc clears the net highlight (T-132)
			return true;
		}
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

	void SheetView::setDocumentPage(int number, int count)
	{
		if (count <= 0)
			number = count = 0;
		if (number == m_pageNumber && count == m_pageCount)
			return;
		m_pageNumber = number;
		m_pageCount = count;
		update();
	}

	void SheetView::paintEvent(QPaintEvent* event)
	{
		CS_UI_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		m_fitUnpainted = false;	// the fit is seen now; later resizes keep the view (I-035)
		const Theme& theme = Theme::get(m_theme);
		const double scale = pixelsPerGrid();
		const QRectF dirty(event->rect());
		const QRectF visible(toGrid(dirty.topLeft()), dirty.size() / scale);

		// The renderer's convention (CircuitSimCli --bench-render, which draws through a StaticLayerCache too): the caller
		// maps grid units to pixels.
		QPainter painter(this);
		painter.scale(scale, scale);
		painter.translate(-m_origin);
		if (const Definition* definition = blockDefinition())
		{
			if (const Definition* preview = m_tool->previewBlock())	// a drag shown as it will end (T-093)
				definition = preview;
			SheetRenderer renderer(*m_project, *definition, sheet(), theme);
			configureRenderer(renderer, *definition, m_zoom);
			if (m_zoom != m_paintedZoom)
			{
				// A new zoom: an image the prebuild prepared for it, when it fits exactly (I-039); the others are of no use
				// any more.
				qreal ratio = 1;
				const QSize pixels = StaticLayerCache::devicePixels(painter, &ratio);
				for (StaticLayerCache& prepared : m_prepared)
					if (prepared.matches(renderer, painter.worldTransform(), pixels, ratio))
					{
						m_staticLayers.adopt(prepared);
						++m_adopted;
						break;
					}
				m_prepared[0].clear();
				m_prepared[1].clear();
				m_paintedZoom = m_zoom;
			}
			m_staticLayers.paint(painter, renderer, visible);	// layers 1-3 from the image while they are unchanged (T-122)
		}
		else
			painter.fillRect(visible, theme.bg);
		CS_UI_PROFILING_BLOCK("view overlays", CS_COLOR_STAGE_2);	// attention, tool overlay, keyboard cursor, legend
		paintAttention(painter, theme);
		paintNetHighlight(painter, theme);
		m_tool->paintOverlay(*this, painter);
		if (keyboardCursorShown())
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
			drawLegend(painter, QRectF(rect()), theme, m_frame->model && !m_frame->model->logicNets.empty());	// Logic row: T-201
		}
	}

	void SheetView::resizeEvent(QResizeEvent* event)
	{
		QWidget::resizeEvent(event);
		if (m_viewportPending && !size().isEmpty())
		{
			const Viewport pending = *m_viewportPending;	// applyViewport resets it
			applyViewport(pending);
		}
		else if ((m_fitPending || m_fitUnpainted) && !size().isEmpty())
			fit();	// also a fit made at the size before the view was laid out (a new tab, I-035)
		else
			m_origin = clampedOrigin(m_origin);	// the centre moved with the size (T-136)
		if (!m_framePending.empty() && !size().isEmpty())
		{
			const std::vector<Id> pending = m_framePending;	// bringIntoView clears it
			bringIntoView(pending);
		}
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
		if (!m_cursorMouse)
			m_pointer = event->position();
		// Net highlight (T-132): picking takes the click; a highlight goes with the next click, which then goes on.
		if (m_netPicking)
		{
			endNetPicking();
			if (event->button() == Qt::LeftButton)
				highlightNetAt(event->position());
			m_swallowRelease = true;
			event->accept();
			return;
		}
		clearNetHighlight();
		if (!m_tool->mousePress(*this, event))
			QWidget::mousePressEvent(event);
	}

	void SheetView::mouseMoveEvent(QMouseEvent* event)
	{
		if (m_prebuildIdle->isActive() || prebuilding())
		{
			cancelPrebuild();	// the next wheel zoom will be about the new mouse position (I-039)
			m_wheelAnchor = event->position();
			m_prebuildIdle->start();
		}
		if (!m_cursorMouse)
		{
			// While simulating, the mouse hides the keyboard cursor again (T-214); a move event in place (sent
			// after a repaint or a pan) does not.
			if (m_cursorByKeys && (!m_pointer || *m_pointer != event->position()))
			{
				m_cursorByKeys = false;
				update();
			}
			m_pointer = event->position();
		}
		setSessionCursor(event->position());	// edit.paste, edit.place and the keyboard cursor go to the mouse
		setHoveredBlock(blockInstance(elementAt(event->position())));	// view.down's target without a selection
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
		if (m_swallowRelease && event->button() != Qt::MiddleButton)
		{
			m_swallowRelease = false;	// the press ended net picking
			event->accept();
			return;
		}
		if (!m_tool->mouseRelease(*this, event))
			QWidget::mouseReleaseEvent(event);
	}

	void SheetView::mouseDoubleClickEvent(QMouseEvent* event)
	{
		if (event->button() != Qt::MiddleButton)
			clearNetHighlight();
		if (event->button() == Qt::MiddleButton || !m_tool->mouseDoubleClick(*this, event))
			mousePressEvent(event);	// as QWidget does: a press
	}

	void SheetView::leaveEvent(QEvent* event)
	{
		m_pointer.reset();
		setSessionCursor(QPointF(width(), height()) / 2);	// without the mouse, paste goes to the middle of the view
		setHoveredBlock(0);
		m_tool->mouseLeave(*this);	// no hover mark where the mouse was (I-029)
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
		cancelPrebuild();
		m_wheelAnchor = event->position();	// the next notch zooms about the same point while the mouse stays (I-039)
		m_prebuildIdle->start();
	}

	void SheetView::keyPressEvent(QKeyEvent* event)
	{
		if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier && (m_netPicking || netHighlight()))
		{
			clearNetHighlight();	// T-132: before the tool and the rest of the Esc chain
			event->accept();
			return;
		}
		if (m_tool->keyPress(*this, event) || cursorKeyPress(event))
			return;
		// The rest of the Esc chain (the tool had nothing to cancel): the selection goes, then the view pops out of a
		// block instance.
		if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier)
		{
			if (!selection().empty())
			{
				m_selection.clear();
				if (sharesSelection())
					m_session->setSelection({});
				update();
				event->accept();
				return;
			}
			if (openParent())
			{
				event->accept();
				return;
			}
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

		// Navigation (T-075): pop out, back and forward in the focused view's history.
		const auto navigation = [&registry, view, flags](const char* id, const char* description, const char* title, const QKeySequence& key,
														  bool (SheetView::*can)() const, bool (SheetView::*go)())
		{
			CommandInfo info;
			info.id = QString::fromLatin1(id);
			info.description = QString::fromLatin1(description);	// English source text, marked for translation by the caller
			info.flags = flags;
			info.title = QString::fromLatin1(title);
			info.defaultShortcut = key;
			registry.add(info, [view, can](const CommandContext&) { return view() && (view()->*can)(); },
						 [view, go](CommandContext&, const QVariantMap&) {
							 (view()->*go)();
							 return CommandResult();
						 });
		};
		navigation("view.up", QT_TRANSLATE_NOOP("Commands", "Pops the view out of the block instance it shows, one level up."),
				   QT_TRANSLATE_NOOP("Commands", "Up One Level"), QKeySequence(Qt::ALT | Qt::Key_Up), &SheetView::canOpenParent, &SheetView::openParent);
		addViewDownCommand(registry, view);
		addViewFitPageCommand(registry, view);
		addViewHighlightNetCommand(registry, view);
		navigation("view.back", QT_TRANSLATE_NOOP("Commands", "Goes back to the view's previous location."), QT_TRANSLATE_NOOP("Commands", "Back"),
				   QKeySequence(Qt::ALT | Qt::Key_Left), &SheetView::canGoBack, &SheetView::back);
		navigation("view.forward", QT_TRANSLATE_NOOP("Commands", "Goes forward to the location the view went back from."), QT_TRANSLATE_NOOP("Commands", "Forward"),
				   QKeySequence(Qt::ALT | Qt::Key_Right), &SheetView::canGoForward, &SheetView::forward);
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

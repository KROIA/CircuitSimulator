// @file FocusNavigator.cpp
// @brief FocusNavigator: F6 pane cycling, Tab in pane order and the focus frame of the main window.
#include "ui/FocusNavigator.h"
#include "RibbonWidget.h"
#include <QEvent>
#include <QMainWindow>
#include <QPainter>
#include <QTabBar>
#include <algorithm>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kFocusFrameWidth = 2;	// pixels

		QString iconPath(const char* id)
		{
			return QStringLiteral(":/icons/commands/") + QString::fromLatin1(id) + QStringLiteral(".svg");
		}

		// The widgets of `pane` that Tab stops at, in the window's focus chain order.
		QList<QWidget*> focusables(QWidget* pane)
		{
			QList<QWidget*> found;
			QWidget* widget = pane;
			do
			{
				if ((widget == pane || pane->isAncestorOf(widget)) && widget->isVisible() && widget->isEnabled()
					&& (widget->focusPolicy() & Qt::TabFocus) == Qt::TabFocus && !widget->focusProxy())
					found.append(widget);
				widget = widget->nextInFocusChain();
			} while (widget && widget != pane);
			return found;
		}
	}

	// The focus indicator: a frame over the pane that holds the focus, following its geometry.
	class FocusFrame : public QWidget
	{
	public:
		explicit FocusFrame(QWidget* parent)
			: QWidget(parent)
		{
			setObjectName(QStringLiteral("focusFrame"));
			setAttribute(Qt::WA_TransparentForMouseEvents);
			setFocusPolicy(Qt::NoFocus);
			hide();
		}

		QWidget* target() const { return m_target; }

		void setTarget(QWidget* target)
		{
			if (target != m_target)
			{
				if (m_target)
					m_target->removeEventFilter(this);
				m_target = target;
				if (target)
					target->installEventFilter(this);
			}
			follow();
		}

		void setColour(const QColor& colour)
		{
			m_colour = colour;
			update();
		}

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override
		{
			if (watched == m_target)
				switch (event->type())
				{
				case QEvent::Move:
				case QEvent::Resize:
				case QEvent::Show:
				case QEvent::Hide:
				case QEvent::ParentChange:
					follow();
					break;
				default:
					break;
				}
			return QWidget::eventFilter(watched, event);
		}

		void paintEvent(QPaintEvent* event) override
		{
			CS_UNUSED(event);
			QPainter painter(this);
			painter.setPen(QPen(m_colour, kFocusFrameWidth, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
			painter.setBrush(Qt::NoBrush);
			const double inset = kFocusFrameWidth / 2.0;
			painter.drawRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset));
		}

	private:
		void follow()
		{
			QWidget* host = parentWidget();
			if (!m_target || !host || !m_target->isVisible() || m_target->window() != host->window())
			{
				hide();
				return;
			}
			setGeometry(QRect(m_target->mapTo(host, QPoint(0, 0)), m_target->size()));
			raise();
			show();
		}

		QPointer<QWidget> m_target;
		QColor m_colour = Qt::blue;
	};

	FocusNavigator::FocusNavigator(QMainWindow& window, std::function<std::vector<QWidget*>()> panes, std::function<QWidget*()> currentView)
		: m_window(window)
		, m_panes(std::move(panes))
		, m_currentView(std::move(currentView))
		, m_frame(new FocusFrame(&window))
	{
	}

	FocusNavigator::~FocusNavigator()
	{
		delete m_frame;
	}

	void FocusNavigator::addCommands(CommandRegistry& registry, std::function<FocusNavigator*()> navigator)
	{
		const unsigned anyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;
		// Keyboard-only operation (T-056): the focus from pane to pane.
		registry.add({ QStringLiteral("view.nextPanel"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Moves the focus to the next pane: ribbon, Component Browser, sheet, Properties, Messages.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Next Pane")), QKeySequence(Qt::Key_F6), iconPath("view.nextPanel") },
					 {}, [navigator](CommandContext&, const QVariantMap&) {
						 if (FocusNavigator* focus = navigator())
							 focus->step(1);
						 return CommandResult();
					 });
		registry.add({ QStringLiteral("view.previousPanel"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Moves the focus to the previous pane.")), {}, anyMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Previous Pane")),
					   QKeySequence(Qt::SHIFT | Qt::Key_F6), iconPath("view.previousPanel") },
					 {}, [navigator](CommandContext&, const QVariantMap&) {
						 if (FocusNavigator* focus = navigator())
							 focus->step(-1);
						 return CommandResult();
					 });
	}

	void FocusNavigator::setRibbon(QWidget* bar, RibbonWidget::Ribbon* ribbon)
	{
		m_ribbonBar = bar;
		m_ribbon = ribbon;
	}

	QWidget* FocusNavigator::paneOf(const QWidget* widget) const
	{
		if (!widget || !m_currentView() || !m_ribbonBar)
			return nullptr;
		for (QWidget* pane : m_panes())
			if (pane == widget || pane->isAncestorOf(widget))
				return pane;
		return nullptr;
	}

	QWidget* FocusNavigator::focusTarget(QWidget* pane) const
	{
		if (!pane->isVisible())
			return nullptr;
		if (QWidget* view = m_currentView(); pane == view)
			return view;
		const auto last = m_lastFocus.find(pane);
		if (last != m_lastFocus.end() && last->second && last->second->isVisible() && last->second->isEnabled() && pane->isAncestorOf(last->second)
			&& last->second->focusPolicy() != Qt::NoFocus)
			return last->second;
		if (pane == m_ribbonBar && m_ribbon)
			if (QTabBar* tabs = m_ribbon->getTabWidget()->findChild<QTabBar*>(); tabs && tabs->isVisible())
				return tabs;
		const QList<QWidget*> widgets = focusables(pane);
		return widgets.isEmpty() ? nullptr : widgets.front();
	}

	void FocusNavigator::step(int step)
	{
		const std::vector<QWidget*> all = m_panes();
		const int count = int(all.size());
		const auto current = std::find(all.begin(), all.end(), paneOf(m_window.focusWidget()));
		int index = current == all.end() ? (step > 0 ? count - 1 : 0) : int(current - all.begin());
		for (int tried = 0; tried < count; ++tried)
		{
			index = (index + step + count) % count;
			if (QWidget* target = focusTarget(all[std::size_t(index)]))
			{
				if (target->window() != &m_window)
					target->window()->activateWindow();	// a floating panel
				giveFocus(target, Qt::ShortcutFocusReason);
				return;
			}
		}
	}

	bool FocusNavigator::moveInOrder(bool next)
	{
		// Tab walks the panes in their order, not in the order the widgets were made.
		QList<QWidget*> order;
		for (QWidget* pane : m_panes())
			if (pane->isVisible() && pane->window() == &m_window)
				order += focusables(pane);
		const qsizetype at = order.indexOf(m_window.focusWidget());
		if (at < 0)
			return false;
		const qsizetype count = order.size();
		giveFocus(order[(at + (next ? 1 : count - 1)) % count], next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
		return true;
	}

	void FocusNavigator::noteFocus(QWidget* now)
	{
		if (QWidget* pane = paneOf(now))
			m_lastFocus[pane] = now;
	}

	void FocusNavigator::giveFocus(QWidget* widget, Qt::FocusReason reason)
	{
		widget->setFocus(reason);
		if (QWidget* pane = paneOf(widget))
			m_lastFocus[pane] = widget;
		update();
	}

	void FocusNavigator::update()
	{
		m_frame->setTarget(paneOf(m_window.focusWidget()));
	}

	QWidget* FocusNavigator::focusedPane() const
	{
		return m_frame->target();
	}

	void FocusNavigator::setColour(const QColor& colour)
	{
		m_frame->setColour(colour);
	}
}

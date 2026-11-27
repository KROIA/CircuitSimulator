// @file StatusBar.cpp
// @brief StatusBar: the fields, their updates from the view and the session, the counts button and the short state.
#include "ui/StatusBar.h"
#include "commands/StimulusFile.h"
#include "ui/MessagesPanel.h"
#include "ui/SheetView.h"
#include "ui/SimulationControls.h"
#include <QLabel>
#include <QToolButton>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		const QChar kWarningSign(0x26A0);
		const QChar kErrorSign(0x2716);
		const QChar kTimes(0x00D7);
	}

	StatusBar::StatusBar(ProjectSession& session, SheetView& view, QWidget* parent)
		: QStatusBar(parent)
		, m_session(session)
	{
		setObjectName("statusBar");

		m_hint = new QLabel(this);
		m_hint->setObjectName("statusBar.hint");
		addWidget(m_hint, 1);
		// One text at a time (I-027): QStatusBar hides its normal widgets for a temporary message only when they are
		// visible at that moment, so a message shown before the window is (the start message) left the hint under it.
		// The hint follows the message explicitly: hidden while one shows, back when it is cleared.
		connect(this, &QStatusBar::messageChanged, this, [this](const QString& message) { m_hint->setVisible(message.isEmpty()); });

		m_position = addField("statusBar.position", tr("Cursor position in grid units"));
		m_zoom = addField("statusBar.zoom", tr("Zoom"));
		m_mode = addField("statusBar.mode", tr("Mode"));
		m_time = addField("statusBar.time", tr("Simulation time and the speed reached (real-time factor)"));
		m_time->hide();
		m_replay = addField("statusBar.replay", tr("Progress of the replayed stimulus file: stimuli applied and expectations checked"));
		m_replay->hide();
		m_short = addField("statusBar.short", tr("A source tripped because of a short circuit"));
		m_short->setText(tr("Short circuit"));
		m_short->setStyleSheet(QStringLiteral("font-weight: bold;"));
		m_short->hide();
		m_warning = addField("statusBar.warning", QString());
		m_warning->hide();

		m_counts = new QToolButton(this);
		m_counts->setObjectName("statusBar.counts");
		m_counts->setAutoRaise(true);
		addPermanentWidget(m_counts);
		connect(m_counts, &QToolButton::clicked, this, &StatusBar::messagesRequested);
		setCounts(0, 0);

		setView(view);
		connect(&m_session, &ProjectSession::modeChanged, this, [this](bool simulating) {
			updateMode();
			if (!simulating)
			{
				setShortCircuit(false);
				showWarnings(nullptr);
			}
		});
		connect(&m_session, &ProjectSession::commandFinished, this, [this]() { updateMode(); });	// pause
		connect(&m_session, &ProjectSession::framePublished, this, [this](const std::shared_ptr<const Frame>& frame) { showFrame(frame); });

		m_position->setText(tr("%1, %2").arg(0).arg(0));
		updateMode();
	}

	void StatusBar::setView(SheetView& view)
	{
		for (const QMetaObject::Connection& connection : m_viewConnections)
			disconnect(connection);
		m_viewConnections = {
			connect(&view, &SheetView::statusHintChanged, this, &StatusBar::setToolHint),
			connect(&view, &SheetView::cursorGridPositionChanged, this,
					[this](const QPoint& grid) { m_position->setText(tr("%1, %2").arg(grid.x()).arg(grid.y())); }),
			connect(&view, &SheetView::zoomChanged, this, [this](double zoom) { m_zoom->setText(tr("%1 %").arg(std::lround(zoom * 100))); }),
		};
		setToolHint(view.tool().statusHint());
		m_position->setText(tr("%1, %2").arg(view.cursorGrid().x()).arg(view.cursorGrid().y()));
		m_zoom->setText(tr("%1 %").arg(std::lround(view.zoom() * 100)));
	}

	StatusBar::~StatusBar() = default;

	QLabel* StatusBar::addField(const char* name, const QString& toolTip)
	{
		QLabel* field = new QLabel(this);
		field->setObjectName(QString::fromLatin1(name));
		field->setToolTip(toolTip);
		addPermanentWidget(field);
		return field;
	}

	void StatusBar::showValue(const QWidget* widget, const QString& text)
	{
		const QWidget* window = widget ? widget->window() : nullptr;
		if (StatusBar* bar = window ? window->findChild<StatusBar*>() : nullptr)
			bar->showMessage(text, kValueMessageMs);
	}

	void StatusBar::setCounts(int warnings, int errors)
	{
		m_warnings = warnings;
		m_errors = errors;
		m_counts->setText(QString(kWarningSign) + QStringLiteral(" %1   ").arg(warnings) + QString(kErrorSign) + QStringLiteral(" %1").arg(errors));
		m_counts->setToolTip(tr("%n warning(s)", nullptr, warnings) + QStringLiteral(", ") + tr("%n error(s)", nullptr, errors)
							 + QStringLiteral(". ") + tr("Click to open the Messages panel."));
	}

	void StatusBar::setToolHint(const QString& hint)
	{
		m_hint->setText(hint);
	}

	void StatusBar::updateMode()
	{
		const CommandContext& context = m_session.context();
		const bool simulating = context.simulating();
		updateModeText();
		m_time->setVisible(simulating);
		if (simulating)
			showFrame(context.runner->frame());
		else
			showReplay(nullptr);
	}

	void StatusBar::showReplay(const Frame* frame)
	{
		const ReplayState* replay = frame ? m_session.context().replay.get() : nullptr;
		const int done = replay ? replay->done(frame->time) : 0;
		if (!replay || done >= replay->total())
		{
			m_replay->hide();
			return;
		}
		const QString text = tr("replaying (%1 of %2)").arg(done).arg(replay->total());
		if (m_replay->text() != text)
			m_replay->setText(text);
		m_replay->show();
	}

	void StatusBar::updateModeText()
	{
		const CommandContext& context = m_session.context();
		const bool simulating = context.simulating();
		const bool stopped = simulating && !context.runner->running();
		const QString condition = stopped ? SimulationControls::pauseHitText(context) : QString();
		QString text = tr("Simulation");
		if (!simulating)
			text = tr("Edit");
		else if (!condition.isEmpty())
			text = tr("Simulation (paused at condition: %1)").arg(condition);	// T-182, also unthreaded
		else if (stopped && context.runner->threaded())
			text = tr("Simulation (paused)");
		if (m_mode->text() != text)
			m_mode->setText(text);
	}

	void StatusBar::showFrame(const std::shared_ptr<const Frame>& frame)
	{
		const SimulationRunner* runner = m_session.context().runner.get();
		if (!frame || !runner)
			return;
		QString text = tr("t = %1 s").arg(frame->time, 0, 'f', 3);
		if (runner->running())
		{
			const double reached = runner->speedReached();
			text += QStringLiteral("   ") + tr("speed %1").arg(QString::number(reached, 'f', reached < 10 ? 2 : 0) + kTimes);
		}
		m_time->setText(text);
		updateModeText();	// a run that paused by itself (time reached, a pause condition)
		setShortCircuit(!frame->overCurrentSegments.empty());
		showWarnings(frame.get());
		showReplay(frame.get());
	}

	void StatusBar::showWarnings(const Frame* frame)
	{
		QStringList warnings;
		if (frame)
			for (const Diagnostic& diagnostic : frame->active)
			{
				if (diagnostic.severity != Diagnostic::Severity::Warning)
					continue;
				const QString where = MessagesPanel::locationText(m_session.context().project, diagnostic, m_session.context().simulationRoot);
				const QString message = MessagesPanel::messageText(diagnostic, false);
				warnings.append(where.isEmpty() ? message : tr("%1: %2").arg(where, message));
			}
		if (warnings.isEmpty())
		{
			m_warning->hide();
			m_warning->clear();
			m_warning->setToolTip(QString());
			return;
		}
		const QString text = QString(kWarningSign) + QLatin1Char(' ') + warnings.front();
		const QString shown = m_warning->fontMetrics().elidedText(text, Qt::ElideRight, m_warning->fontMetrics().averageCharWidth() * kWarningChars);
		if (m_warning->text() != shown)
			m_warning->setText(shown);
		const QString tip = warnings.join(QLatin1Char('\n'));
		if (m_warning->toolTip() != tip)
			m_warning->setToolTip(tip);
		m_warning->show();
	}

	void StatusBar::setShortCircuit(bool active)
	{
		if (active == m_shortCircuit)
			return;
		m_shortCircuit = active;
		setProperty("shortCircuit", active);
		m_short->setVisible(active);
		updateStyle();
	}

	void StatusBar::setBindMode(bool on)
	{
		if (on == m_bindMode)
			return;
		m_bindMode = on;
		setProperty("bindMode", on);
		updateStyle();
	}

	void StatusBar::updateStyle()
	{
		// Red for a short circuit, the web app's orange in bind mode.
		const QString colour = m_shortCircuit ? QStringLiteral("#c62828") : m_bindMode ? QStringLiteral("#e8590c") : QString();
		setStyleSheet(colour.isEmpty() ? QString()
									   : QStringLiteral("QStatusBar { background-color: %1; } QStatusBar QLabel, QStatusBar QToolButton { color: white; }").arg(colour));
	}
}

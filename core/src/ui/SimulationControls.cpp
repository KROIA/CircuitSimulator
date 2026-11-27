// @file SimulationControls.cpp
// @brief SimulationControls: the speed menu, Run Until, the Pause When menu and the Save Recording dialog on the action hub.
#include "ui/SimulationControls.h"
#include "ui/MessagesPanel.h"
#include <QAction>
#include <QActionGroup>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kMaxTime = 1e6;		// s; the Run Until time field's limit
		constexpr double kMaxTolerance = 1e6;
		constexpr int kTimeDecimals = 3;
		constexpr int kToleranceDecimals = 6;

		QString factorText(double factor)
		{
			return QLocale().toString(factor, 'g', 3) + QChar(0x00D7);
		}

		// A typed value: true or false, a number (also with the UI's decimal comma), else a choice text.
		QVariant parsedValue(const QString& text)
		{
			const QString value = text.trimmed();
			if (value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)
				return true;
			if (value.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0)
				return false;
			bool ok = false;
			double number = value.toDouble(&ok);
			if (!ok)
				number = QLocale().toDouble(value, &ok);
			if (ok)
				return number;
			return value;
		}

		// The diagnostics of a refused command as one text.
		QString refusalText(const CommandResult& result)
		{
			QStringList lines;
			for (const Diagnostic& diagnostic : result.diagnostics)
				lines.append(MessagesPanel::messageText(diagnostic, false));
			return lines.join(QLatin1Char('\n'));
		}

		// Signal, value and tolerance rows of a condition dialog; object names "<prefix>.signal", ".value", ".tolerance".
		struct ConditionFields
		{
			QLineEdit* signal = nullptr;
			QLineEdit* value = nullptr;
			QDoubleSpinBox* tolerance = nullptr;

			ConditionFields(QDialog* dialog, QFormLayout* form, const QString& prefix)
			{
				signal = new QLineEdit(dialog);
				signal->setObjectName(prefix + QStringLiteral(".signal"));
				signal->setPlaceholderText(SimulationControls::tr("e.g. Q1.output"));
				form->addRow(SimulationControls::tr("Signal:"), signal);
				value = new QLineEdit(QStringLiteral("true"), dialog);
				value->setObjectName(prefix + QStringLiteral(".value"));
				value->setToolTip(SimulationControls::tr("true, false, a number or a choice text"));
				form->addRow(SimulationControls::tr("Value:"), value);
				tolerance = new QDoubleSpinBox(dialog);
				tolerance->setObjectName(prefix + QStringLiteral(".tolerance"));
				tolerance->setRange(0, kMaxTolerance);
				tolerance->setDecimals(kToleranceDecimals);
				tolerance->setToolTip(SimulationControls::tr("For numbers: how far the value may be from the given one"));
				form->addRow(SimulationControls::tr("Tolerance:"), tolerance);
			}

			void addTo(QVariantMap& arguments) const
			{
				arguments.insert(QStringLiteral("signal"), signal->text().trimmed());
				arguments.insert(QStringLiteral("value"), parsedValue(value->text()));
				arguments.insert(QStringLiteral("tolerance"), tolerance->value());
			}

			void setEnabled(bool on) const
			{
				signal->setEnabled(on);
				value->setEnabled(on);
				tolerance->setEnabled(on);
			}
		};

		// A window-modal dialog `name` (an open one closed first) with a form, a message line and OK / Cancel.
		QDialog* conditionDialog(QWidget* window, const QString& name, const QString& title, QFormLayout*& form, QLabel*& message,
								 QDialogButtonBox*& buttons)
		{
			if (window)
				if (QDialog* open = window->findChild<QDialog*>(name, Qt::FindDirectChildrenOnly))
				{
					open->setObjectName(QString());	// until it is deleted, nothing finds it by name
					open->close();
				}
			QDialog* dialog = new QDialog(window);
			dialog->setObjectName(name);
			dialog->setWindowTitle(title);
			dialog->setAttribute(Qt::WA_DeleteOnClose);
			QVBoxLayout* layout = new QVBoxLayout(dialog);
			form = new QFormLayout();
			layout->addLayout(form);
			message = new QLabel(dialog);
			message->setObjectName(name + QStringLiteral(".message"));
			message->setWordWrap(true);
			message->hide();
			layout->addWidget(message);
			buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
			buttons->button(QDialogButtonBox::Ok)->setObjectName(name + QStringLiteral(".ok"));
			buttons->button(QDialogButtonBox::Cancel)->setObjectName(name + QStringLiteral(".cancel"));
			layout->addWidget(buttons);
			QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
			return dialog;
		}
	}

	const std::vector<double>& SimulationControls::speeds()
	{
		static const std::vector<double> list = { 0.01, 0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, SimulationRunner::asFastAsPossible };
		return list;
	}

	SimulationControls::SimulationControls(ActionHub& hub, QWidget* window)
		: QObject(window)
		, m_hub(hub)
		, m_window(window)
	{
		m_speedMenu = new QMenu(window);
		m_speedMenu->setObjectName("menu.sim.speed");
		QActionGroup* group = new QActionGroup(this);
		for (double factor : speeds())
		{
			const bool unpaced = factor == SimulationRunner::asFastAsPossible;
			QAction* choice = new QAction(unpaced ? tr("As fast as possible") : factorText(factor), this);
			choice->setObjectName(QStringLiteral("sim.speed.") + QString::number(factor));
			choice->setCheckable(true);
			choice->setChecked(factor == m_speed);
			group->addAction(choice);
			if (unpaced)
				m_speedMenu->addSeparator();
			m_speedMenu->addAction(choice);
			connect(choice, &QAction::triggered, this, [this, factor]() { chooseSpeed(factor); });
			m_choices.push_back(choice);
		}
		if (QAction* speed = m_hub.action(QStringLiteral("sim.speed")))
			speed->setMenu(m_speedMenu);
		m_hub.setHandler(QStringLiteral("sim.speed"), [this](bool) { m_speedMenu->popup(QCursor::pos()); });
		m_hub.setHandler(QStringLiteral("sim.start"), [this](bool) { m_hub.run(QStringLiteral("sim.start"), { { "speed", m_speed } }); });
		m_hub.setHandler(QStringLiteral("sim.saveRecording"), [this](bool) { saveRecording(); });
		// T-204: Replay... asks for a stimulus file; Save as Test Script... for a .test.js.
		m_hub.setHandler(QStringLiteral("sim.replay"), [this](bool) {
			const QString path = QFileDialog::getOpenFileName(m_window, tr("Replay"), QString(), tr("Stimulus files (*.stim.json);;JSON files (*.json)"));
			if (!path.isEmpty())
				replay(path);
		});
		m_hub.session().registry().add(
			{ QStringLiteral("dialog.saveTestScript"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Saves the recording as a scenario test script (.test.js) with checks of the Scope lanes at the current time.")), {},
			  CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Save as Test Script")), {},
			  QStringLiteral(":/icons/commands/dialog.saveTestScript.svg") },
			{}, [this](CommandContext&, const QVariantMap&) {
				const QString path = QFileDialog::getSaveFileName(m_window, tr("Save as Test Script"), QString(), tr("Test scripts (*.test.js);;JavaScript files (*.js)"));
				if (!path.isEmpty())
					saveTestScript(path);
				return CommandResult();
			});
		updateSpeedText();

		// Run Until (T-182): a dialog in front of sim.runUntil.
		m_hub.session().registry().add(
			{ QStringLiteral("dialog.runUntil"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Runs at the set speed until a time or until a signal matches a value, then pauses.")), {},
			  CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Run Until")), {},
			  QStringLiteral(":/icons/commands/dialog.runUntil.svg") },
			{}, [this](CommandContext&, const QVariantMap&) {
				openRunUntil();
				return CommandResult();
			});

		// Pause When (T-182): the menu of the session's list.
		m_pauseWhenMenu = new QMenu(window);
		m_pauseWhenMenu->setObjectName("menu.sim.pauseWhen");
		if (QAction* pauseWhen = m_hub.action(QStringLiteral("sim.pauseWhen")))
			pauseWhen->setMenu(m_pauseWhenMenu);
		m_hub.setHandler(QStringLiteral("sim.pauseWhen"), [this](bool) { m_pauseWhenMenu->popup(QCursor::pos()); });
		connect(&m_hub.session(), &ProjectSession::commandFinished, this, [this]() { rebuildPauseWhenMenu(); });
		rebuildPauseWhenMenu();

		// A run that stops by itself: Pause (checked) and Single Step (enabled) follow.
		connect(&m_hub.session(), &ProjectSession::framePublished, this, [this]() {
			const SimulationRunner* runner = m_hub.session().context().runner.get();
			const bool running = runner && runner->running();
			if (running == m_running)
				return;
			m_running = running;
			m_hub.refresh();
		});
		connect(&m_hub.session(), &ProjectSession::modeChanged, this, [this]() {
			const SimulationRunner* runner = m_hub.session().context().runner.get();
			m_running = runner && runner->running();
		});
	}

	QAction* SimulationControls::speedChoice(double factor) const
	{
		const std::vector<double>& list = speeds();
		for (std::size_t k = 0; k < list.size(); ++k)
			if (list[k] == factor)
				return m_choices[k];
		return nullptr;
	}

	bool SimulationControls::chooseSpeed(double factor)
	{
		QAction* choice = speedChoice(factor);
		if (!choice)
			return false;
		m_speed = factor;
		choice->setChecked(true);
		updateSpeedText();
		if (m_hub.session().context().simulating())
			m_hub.run(QStringLiteral("sim.speed"), { { "factor", factor } });
		return true;
	}

	void SimulationControls::updateSpeedText()
	{
		if (QAction* speed = m_hub.action(QStringLiteral("sim.speed")))
		{
			const QString text = m_speed == SimulationRunner::asFastAsPossible ? tr("as fast as possible") : factorText(m_speed);
			speed->setText(tr("Speed %1").arg(text));
			speed->setToolTip(tr("Simulation speed (real-time factor): %1").arg(text));
		}
	}

	QDialog* SimulationControls::openRunUntil()
	{
		QFormLayout* form = nullptr;
		QLabel* message = nullptr;
		QDialogButtonBox* buttons = nullptr;
		QDialog* dialog = conditionDialog(m_window, QStringLiteral("dialog.runUntil"), tr("Run Until"), form, message, buttons);
		buttons->button(QDialogButtonBox::Ok)->setText(tr("Run"));
		const SimulationRunner* runner = m_hub.session().context().runner.get();
		const double now = runner ? runner->frame()->time : 0.0;

		QRadioButton* byTime = new QRadioButton(tr("Until the time"), dialog);
		byTime->setObjectName(QStringLiteral("dialog.runUntil.byTime"));
		byTime->setChecked(true);
		form->addRow(byTime);
		QDoubleSpinBox* time = new QDoubleSpinBox(dialog);
		time->setObjectName(QStringLiteral("dialog.runUntil.time"));
		time->setDecimals(kTimeDecimals);
		time->setRange(0, kMaxTime);
		time->setSuffix(QStringLiteral(" s"));
		time->setValue(std::floor(now) + 1.0);
		form->addRow(tr("Time:"), time);
		QRadioButton* bySignal = new QRadioButton(tr("Until a signal has a value"), dialog);
		bySignal->setObjectName(QStringLiteral("dialog.runUntil.bySignal"));
		form->addRow(bySignal);
		const ConditionFields fields(dialog, form, QStringLiteral("dialog.runUntil"));
		const auto follow = [time, bySignal, fields]() {
			time->setEnabled(!bySignal->isChecked());
			fields.setEnabled(bySignal->isChecked());
		};
		connect(bySignal, &QRadioButton::toggled, dialog, follow);
		follow();

		connect(buttons, &QDialogButtonBox::accepted, dialog, [this, dialog, time, bySignal, fields, message]() {
			QVariantMap arguments;
			if (bySignal->isChecked())
				fields.addTo(arguments);
			else
				arguments.insert(QStringLiteral("to"), time->value());
			const CommandResult result = m_hub.run(QStringLiteral("sim.runUntil"), arguments);
			if (!result.ok)
			{
				message->setText(refusalText(result));
				message->show();
				return;
			}
			dialog->accept();
		});
		dialog->open();
		return dialog;
	}

	QDialog* SimulationControls::openAddPauseWhen()
	{
		QFormLayout* form = nullptr;
		QLabel* message = nullptr;
		QDialogButtonBox* buttons = nullptr;
		QDialog* dialog = conditionDialog(m_window, QStringLiteral("dialog.pauseWhen"), tr("Pause When"), form, message, buttons);
		form->addRow(new QLabel(tr("Pause the run on the step where the signal comes to have the value."), dialog));
		const ConditionFields fields(dialog, form, QStringLiteral("dialog.pauseWhen"));
		connect(buttons, &QDialogButtonBox::accepted, dialog, [this, dialog, fields, message]() {
			QVariantMap arguments;
			fields.addTo(arguments);
			const CommandResult result = m_hub.run(QStringLiteral("sim.pauseWhen"), arguments);
			if (!result.ok)
			{
				message->setText(refusalText(result));
				message->show();
				return;
			}
			dialog->accept();
		});
		dialog->open();
		return dialog;
	}

	QString SimulationControls::conditionText(const PauseWhen& entry)
	{
		if (entry.protectionTrip)
			return tr("Any protection trip");
		QString text = tr("%1 = %2").arg(entry.signal, valueText(entry.value));
		if (entry.tolerance > 0)
			text = tr("%1 (%2 %3)").arg(text, QString(QChar(0x00B1)), QLocale().toString(entry.tolerance, 'g', 6));
		return text;
	}

	QString SimulationControls::pauseHitText(const CommandContext& context)
	{
		const std::optional<SimulationRunner::PauseHit> hit = context.runner ? context.runner->pauseHit() : std::nullopt;
		if (!hit || hit->condition < 0 || std::size_t(hit->condition) >= context.pauseWhen.size())
			return QString();
		const PauseWhen& entry = context.pauseWhen[std::size_t(hit->condition)];
		if (!entry.protectionTrip)
			return conditionText(entry);
		QString part = signalToText(context.project, context.simulationRoot, hit->signal);
		const QString suffix = QLatin1Char('.') + hit->signal.name;
		if (part.endsWith(suffix))
			part.chop(suffix.size());
		return part.isEmpty() ? conditionText(entry) : tr("%1 tripped").arg(part);
	}

	void SimulationControls::rebuildPauseWhenMenu()
	{
		// Removed with deleteLater: the rebuild may run inside the slot of one of these actions.
		for (QAction* old : m_pauseWhenMenu->actions())
		{
			m_pauseWhenMenu->removeAction(old);
			old->deleteLater();
		}
		const std::vector<PauseWhen>& list = m_hub.session().context().pauseWhen;
		const auto trip = std::find_if(list.begin(), list.end(), [](const PauseWhen& entry) { return entry.protectionTrip; });
		QAction* protection = new QAction(tr("On a protection trip"), m_pauseWhenMenu);
		protection->setObjectName(QStringLiteral("sim.pauseWhen.protectionTrip"));
		protection->setToolTip(tr("Pauses on the step where a protection device or a source's breaker trips"));
		protection->setCheckable(true);
		protection->setChecked(trip != list.end());
		const int tripIndex = trip != list.end() ? int(trip - list.begin()) : -1;
		connect(protection, &QAction::triggered, this, [this, tripIndex](bool on) {
			if (on)
				m_hub.run(QStringLiteral("sim.pauseWhen"), { { "protectionTrip", true } });
			else if (tripIndex >= 0)
				m_hub.run(QStringLiteral("sim.clearPauseWhen"), { { "index", tripIndex } });
		});
		m_pauseWhenMenu->addAction(protection);
		bool separated = false;
		for (std::size_t k = 0; k < list.size(); ++k)
		{
			if (list[k].protectionTrip)
				continue;
			if (!separated)
				m_pauseWhenMenu->addSeparator();
			separated = true;
			QAction* entry = new QAction(conditionText(list[k]), m_pauseWhenMenu);
			entry->setObjectName(QStringLiteral("sim.pauseWhen.condition.%1").arg(k));
			entry->setToolTip(tr("Uncheck to remove the condition"));
			entry->setCheckable(true);
			entry->setChecked(true);
			connect(entry, &QAction::triggered, this, [this, k](bool on) {
				if (!on)
					m_hub.run(QStringLiteral("sim.clearPauseWhen"), { { "index", int(k) } });
			});
			m_pauseWhenMenu->addAction(entry);
		}
		m_pauseWhenMenu->addSeparator();
		QAction* add = new QAction(tr("Add Condition..."), m_pauseWhenMenu);
		add->setObjectName(QStringLiteral("sim.pauseWhen.add"));
		add->setEnabled(!m_hub.session().context().project.root.isNull());
		connect(add, &QAction::triggered, this, [this]() { openAddPauseWhen(); });
		m_pauseWhenMenu->addAction(add);
		QAction* clear = new QAction(tr("Clear All"), m_pauseWhenMenu);
		clear->setObjectName(QStringLiteral("sim.pauseWhen.clear"));
		clear->setEnabled(!list.empty());
		connect(clear, &QAction::triggered, this, [this]() { m_hub.run(QStringLiteral("sim.clearPauseWhen")); });
		m_pauseWhenMenu->addAction(clear);
	}

	CommandResult SimulationControls::replay(const QString& path)
	{
		QVariantMap arguments{ { "path", path }, { "speed", m_speed } };
		if (m_hub.session().context().simulating())
			arguments.insert(QStringLiteral("restart"), true);
		return m_hub.run(QStringLiteral("sim.replay"), arguments);
	}

	CommandResult SimulationControls::saveTestScript(const QString& path)
	{
		return m_hub.run(QStringLiteral("sim.saveRecording"), { { "path", path }, { "format", QStringLiteral("script") } });
	}

	void SimulationControls::saveRecording()
	{
		const QString path = QFileDialog::getSaveFileName(m_window, tr("Save Recording"), QString(), tr("Stimulus files (*.stim.json);;JSON files (*.json)"));
		if (!path.isEmpty())
			m_hub.run(QStringLiteral("sim.saveRecording"), { { "path", path } });
	}
}

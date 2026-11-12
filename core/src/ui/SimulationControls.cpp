// @file SimulationControls.cpp
// @brief SimulationControls: the speed menu and the Save Recording dialog on the action hub.
#include "ui/SimulationControls.h"
#include <QAction>
#include <QActionGroup>
#include <QCursor>
#include <QFileDialog>
#include <QLocale>
#include <QMenu>
#include <QWidget>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		QString factorText(double factor)
		{
			return QLocale().toString(factor, 'g', 3) + QChar(0x00D7);
		}
	}

	const std::vector<double>& SimulationControls::speeds()
	{
		static const std::vector<double> list = { 0.1, 0.25, 0.5, 1, 2, 5, 10 };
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
			QAction* choice = new QAction(factorText(factor), this);
			choice->setObjectName(QStringLiteral("sim.speed.") + QString::number(factor));
			choice->setCheckable(true);
			choice->setChecked(factor == m_speed);
			group->addAction(choice);
			m_speedMenu->addAction(choice);
			connect(choice, &QAction::triggered, this, [this, factor]() { chooseSpeed(factor); });
			m_choices.push_back(choice);
		}
		if (QAction* speed = m_hub.action(QStringLiteral("sim.speed")))
			speed->setMenu(m_speedMenu);
		m_hub.setHandler(QStringLiteral("sim.speed"), [this](bool) { m_speedMenu->popup(QCursor::pos()); });
		m_hub.setHandler(QStringLiteral("sim.start"), [this](bool) { m_hub.run(QStringLiteral("sim.start"), { { "speed", m_speed } }); });
		m_hub.setHandler(QStringLiteral("sim.saveRecording"), [this](bool) { saveRecording(); });
		updateSpeedText();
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
			speed->setText(tr("Speed %1").arg(factorText(m_speed)));
			speed->setToolTip(tr("Simulation speed (real-time factor): %1").arg(factorText(m_speed)));
		}
	}

	void SimulationControls::saveRecording()
	{
		const QString path = QFileDialog::getSaveFileName(m_window, tr("Save Recording"), QString(), tr("Stimulus files (*.stim.json);;JSON files (*.json)"));
		if (!path.isEmpty())
			m_hub.run(QStringLiteral("sim.saveRecording"), { { "path", path } });
	}
}

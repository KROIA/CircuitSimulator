// @file SettingsDialogs.cpp
// @brief SettingsDialog (the AppSettings editor in a dialog) and ProjectSettingsDialog.
#include "ui/SettingsDialogs.h"
#include "ui/AppSettingsStore.h"
#include "AppSettings.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QVBoxLayout>
#include <set>

namespace CircuitSimulator
{
	SettingsDialog::SettingsDialog(QWidget* parent)
		: QDialog(parent)
	{
		setObjectName("settingsDialog");
		setWindowTitle(tr("Settings"));
		AppSettingsStore::instance();	// its groups are what the editor shows
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		m_editor = new AppSettings::UI::UI_AppSettingsEditor(this);
		m_editor->setObjectName("settingsDialog.editor");
		layout->addWidget(m_editor);
		m_editor->installEventFilter(this);
		resize(760, 520);
	}

	bool SettingsDialog::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == m_editor && event->type() == QEvent::Hide && isVisible())
			done(QDialog::Accepted);	// the editor applied (Save) or discarded (Cancel) the values itself
		return QDialog::eventFilter(watched, event);
	}

	ProjectSettingsDialog::ProjectSettingsDialog(const Project& project, QWidget* parent)
		: QDialog(parent)
		, m_settings(project.settings)
	{
		setObjectName("projectSettingsDialog");
		setWindowTitle(tr("Project Settings"));
		QFormLayout* form = new QFormLayout;

		std::set<QString> standards{ m_settings.symbolStandard };
		for (const auto& entry : project.definitions())
			for (const auto& symbol : entry.second.symbols)
				standards.insert(symbol.first);
		m_standard = new QComboBox(this);
		m_standard->setObjectName("projectSettings.symbolStandard");
		for (const QString& standard : standards)
			m_standard->addItem(standard);
		m_standard->setCurrentText(m_settings.symbolStandard);
		form->addRow(tr("Symbol standard"), m_standard);

		m_grid = new QDoubleSpinBox(this);
		m_grid->setObjectName("projectSettings.gridMm");
		m_grid->setDecimals(2);
		m_grid->setRange(0.1, ProjectSettings::maxGridMm);
		m_grid->setSingleStep(0.5);
		m_grid->setSuffix(tr(" mm"));
		m_grid->setValue(m_settings.gridMm);
		m_shownGrid = m_grid->value();
		form->addRow(tr("Grid"), m_grid);

		m_step = new QDoubleSpinBox(this);
		m_step->setObjectName("projectSettings.simulationStepMs");
		m_step->setDecimals(3);
		m_step->setRange(0.001, ProjectSettings::maxSimulationStepMs);
		m_step->setSingleStep(0.5);
		m_step->setSuffix(tr(" ms"));
		m_step->setValue(m_settings.simulationStepMs);
		m_shownStep = m_step->value();
		form->addRow(tr("Simulation step"), m_step);

		m_prefix = new QCheckBox(tr("Show tags with the prefix sign (-Q1)"), this);
		m_prefix->setObjectName("projectSettings.tagPrefixSign");
		m_prefix->setChecked(m_settings.tagPrefixSign);
		form->addRow(QString(), m_prefix);

		QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		buttons->setObjectName("projectSettings.buttons");
		connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->addLayout(form);
		layout->addWidget(buttons);
	}

	QVariantMap ProjectSettingsDialog::changes() const
	{
		QVariantMap changed;
		if (m_standard->currentText() != m_settings.symbolStandard)
			changed.insert(QStringLiteral("symbolStandard"), m_standard->currentText());
		// Compared with the values as shown at the start (the spin boxes round to their decimals).
		if (m_grid->value() != m_shownGrid)
			changed.insert(QStringLiteral("gridMm"), m_grid->value());
		if (m_step->value() != m_shownStep)
			changed.insert(QStringLiteral("simulationStepMs"), m_step->value());
		if (m_prefix->isChecked() != m_settings.tagPrefixSign)
			changed.insert(QStringLiteral("tagPrefixSign"), m_prefix->isChecked());
		return changed;
	}
}

// @file SettingsDialogs.cpp
// @brief SettingsDialog (the AppSettings editor in a dialog) and ProjectSettingsDialog.
#include "ui/SettingsDialogs.h"
#include "ui/AppSettingsStore.h"
#include "AppSettings.h"
#include "ui/DynamicInputWidget.h"
#include "ui/SettingsWidget.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QScrollArea>
#include <QVBoxLayout>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		// On a mouse-button row's input widget and its capture field: the navigation command (T-094).
		const char* const kMouseCommandProperty = "mouseButtonCommand";
	}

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
		// The editor makes the rows of a group when it shows it (T-094: mouse-button capture fields).
		if (QScrollArea* area = m_editor->findChild<QScrollArea*>())
			m_rows = area->widget();
		if (m_rows)
			m_rows->installEventFilter(this);
		resize(760, 520);
	}

	bool SettingsDialog::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == m_editor && event->type() == QEvent::Hide && isVisible())
			done(QDialog::Accepted);	// the editor applied (Save) or discarded (Cancel) the values itself
		if (watched == m_rows && event->type() == QEvent::ChildAdded)
			watchRow(static_cast<QChildEvent*>(event)->child());
		if (watched->property(kMouseCommandProperty).isValid())
		{
			if (event->type() == QEvent::ChildPolished)	// the field of a row reset (a new line edit)
				makeCaptureField(static_cast<QChildEvent*>(event)->child(), watched->property(kMouseCommandProperty).toString());
			else if (captureEvent(watched, event))
				return true;
		}
		return QDialog::eventFilter(watched, event);
	}

	void SettingsDialog::watchRow(QObject* row)
	{
		AppSettings::UI::SettingsWidget* setting = qobject_cast<AppSettings::UI::SettingsWidget*>(row);
		const QString command = setting ? AppSettingsStore::instance().mouseButtonCommand(setting->getSetting()) : QString();
		AppSettings::UI::DynamicInputWidget* input = command.isEmpty() ? nullptr : setting->findChild<AppSettings::UI::DynamicInputWidget*>();
		if (!input)
			return;
		input->setProperty(kMouseCommandProperty, command);
		input->installEventFilter(this);
		makeCaptureField(input->findChild<QLineEdit*>(), command);
	}

	void SettingsDialog::makeCaptureField(QObject* object, const QString& command)
	{
		QLineEdit* field = qobject_cast<QLineEdit*>(object);
		if (!field || field->property(kMouseCommandProperty).isValid())
			return;
		field->setProperty(kMouseCommandProperty, command);
		field->setObjectName(QStringLiteral("settings.mouseButton.") + command);
		field->setPlaceholderText(tr("Click here, then press a mouse button"));
		field->setToolTip(tr("Click into the field and press the mouse button, for example a side button of the mouse. "
							 "The clear button or Delete removes it."));
		field->setClearButtonEnabled(true);
		field->setContextMenuPolicy(Qt::NoContextMenu);
		field->setAcceptDrops(false);
		field->setAttribute(Qt::WA_InputMethodEnabled, false);
		field->installEventFilter(this);
	}

	bool SettingsDialog::captureEvent(QObject* object, QEvent* event)
	{
		QLineEdit* field = qobject_cast<QLineEdit*>(object);
		if (!field)
			return false;
		switch (event->type())
		{
		case QEvent::MouseButtonPress:
		case QEvent::MouseButtonDblClick:
		case QEvent::MouseButtonRelease:
		{
			// The left button focuses the field (and works its clear button); a bindable button is captured.
			const QString name = AppSettingsStore::mouseButtonName(static_cast<QMouseEvent*>(event)->button());
			if (name.isEmpty())
				return false;
			if (event->type() != QEvent::MouseButtonRelease)
			{
				field->setFocus(Qt::MouseFocusReason);
				field->setText(name);
			}
			return true;
		}
		case QEvent::KeyPress:
			switch (static_cast<QKeyEvent*>(event)->key())
			{
			case Qt::Key_Delete:
			case Qt::Key_Backspace:
				field->clear();
				return true;
			case Qt::Key_Tab:
			case Qt::Key_Backtab:
			case Qt::Key_Escape:
			case Qt::Key_Return:
			case Qt::Key_Enter:
				return false;	// focus moves and the dialog's keys
			default:
				return true;	// no typing or pasting
			}
		default:
			return false;
		}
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
		m_prefix->setChecked(m_settings.tags.prefixSign);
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
		if (m_prefix->isChecked() != m_settings.tags.prefixSign)
			changed.insert(QStringLiteral("tagPrefixSign"), m_prefix->isChecked());
		return changed;
	}
}

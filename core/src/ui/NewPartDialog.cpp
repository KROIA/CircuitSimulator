// @file NewPartDialog.cpp
// @brief NewPartDialog: name, behaviour, category and standard of a new part.
#include "ui/NewPartDialog.h"
#include "edit/PartOperations.h"
#include "ui/MessagesPanel.h"
#include "ui/Translations.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	NewPartDialog::NewPartDialog(const QStringList& categories, Apply apply, QWidget* parent)
		: QDialog(parent)
		, m_apply(std::move(apply))
	{
		setObjectName(QStringLiteral("dialog.newPart"));
		setWindowTitle(tr("New Part"));
		QVBoxLayout* layout = new QVBoxLayout(this);
		QFormLayout* form = new QFormLayout;

		m_name = new QLineEdit(this);
		m_name->setObjectName(QStringLiteral("newPart.name"));
		m_name->setPlaceholderText(tr("English name, e.g. Buzzer"));
		form->addRow(tr("Name"), m_name);

		m_behaviour = new QComboBox(this);
		m_behaviour->setObjectName(QStringLiteral("newPart.behaviour"));
		for (const BehaviourInfo& info : behaviourInfos())
		{
			if (!info.authorable)
				continue;
			m_behaviour->addItem(localized(info.name, uiLanguage()), info.key);
			Definition probe(Definition::Kind::Part);
			probe.behaviour = info.key;
			probe.parameters = info.parameters;
			const std::optional<PinRule> rule = behaviourPinRule(probe);
			m_behaviour->setItemData(m_behaviour->count() - 1, tr("Pins: %1").arg(rule ? rule->text() : tr("any")), Qt::ToolTipRole);
		}
		m_behaviour->setToolTip(tr("The built-in behaviour the part simulates with; parameters, actions and pins start from it."));
		form->addRow(tr("Based on"), m_behaviour);

		m_category = new QComboBox(this);
		m_category->setObjectName(QStringLiteral("newPart.category"));
		m_category->setEditable(true);
		m_category->setInsertPolicy(QComboBox::NoInsert);
		m_category->addItem(QStringLiteral("custom"));
		for (const QString& category : categories)
			if (!category.isEmpty() && m_category->findText(category) < 0)
				m_category->addItem(category);
		m_category->setCurrentIndex(0);
		m_category->setToolTip(tr("The library category key; custom lists the part under This project."));
		form->addRow(tr("Category"), m_category);

		m_standard = new QComboBox(this);
		m_standard->setObjectName(QStringLiteral("newPart.standard"));
		m_standard->addItem(tr("IEC"), QStringLiteral("IEC"));
		m_standard->addItem(tr("ANSI"), QStringLiteral("ANSI"));
		m_standard->setToolTip(tr("The symbol standard the symbol editor opens with."));
		form->addRow(tr("Standard"), m_standard);
		layout->addLayout(form);

		m_error = new QLabel(this);
		m_error->setObjectName(QStringLiteral("newPart.error"));
		m_error->setWordWrap(true);
		m_error->hide();
		layout->addWidget(m_error);

		QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		buttons->setObjectName(QStringLiteral("newPart.buttons"));
		connect(buttons, &QDialogButtonBox::accepted, this, &NewPartDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, this, &NewPartDialog::reject);
		layout->addWidget(buttons);
		m_name->setFocus();
	}

	bool NewPartDialog::setBehaviour(const QString& key)
	{
		const int index = m_behaviour->findData(key);
		if (index < 0)
			return false;
		m_behaviour->setCurrentIndex(index);
		return true;
	}

	bool NewPartDialog::setStandard(const QString& standard)
	{
		const int index = m_standard->findData(standard);
		if (index < 0)
			return false;
		m_standard->setCurrentIndex(index);
		return true;
	}

	void NewPartDialog::accept()
	{
		const QString name = m_name->text().trimmed();
		QString error;
		if (name.isEmpty())
			error = tr("Enter a name for the part.");
		else if (m_category->currentText().trimmed().isEmpty())
			error = tr("Enter a category, e.g. custom.");
		else
		{
			const CommandResult result = m_apply ? m_apply(name, m_behaviour->currentData().toString(), m_category->currentText().trimmed(),
														   m_standard->currentData().toString())
												 : CommandResult();
			if (result.ok)
			{
				QDialog::accept();
				return;
			}
			error = result.diagnostics.empty() ? tr("The part was not created.") : MessagesPanel::messageText(result.diagnostics.front(), false);
		}
		m_error->setText(error);
		m_error->show();
	}
}

// @file BlockNameDialog.cpp
// @brief BlockNameDialog: the name field with OK and Cancel.
#include "ui/BlockNameDialog.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	BlockNameDialog::BlockNameDialog(const QString& title, const QString& suggestion, QWidget* parent)
		: QDialog(parent)
	{
		setObjectName(QStringLiteral("dialog.blockName"));
		setWindowTitle(title);

		m_name = new QLineEdit(suggestion, this);
		m_name->setObjectName(QStringLiteral("dialog.blockName.name"));
		m_name->selectAll();
		QFormLayout* form = new QFormLayout;
		form->addRow(tr("Block name"), m_name);

		QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		m_ok = buttons->button(QDialogButtonBox::Ok);
		m_ok->setObjectName(QStringLiteral("dialog.blockName.ok"));
		buttons->button(QDialogButtonBox::Cancel)->setObjectName(QStringLiteral("dialog.blockName.cancel"));
		connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
		const auto check = [this]() { m_ok->setEnabled(!name().isEmpty() && !name().contains(QLatin1Char('\n'))); };
		connect(m_name, &QLineEdit::textChanged, this, check);
		check();

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->addLayout(form);
		layout->addWidget(buttons);
		m_name->setFocus(Qt::OtherFocusReason);
	}

	QString BlockNameDialog::name() const
	{
		return m_name->text().trimmed();
	}

	QString BlockNameDialog::ask(QWidget* parent, const QString& title, const QString& suggestion)
	{
		BlockNameDialog dialog(title, suggestion, parent);
		return dialog.exec() == QDialog::Accepted ? dialog.name() : QString();
	}
}

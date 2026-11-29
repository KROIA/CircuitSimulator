// @file BusTypeDialog.cpp
// @brief BusTypeDialog: name and member table of a bus type, applied through a callback.
#include "ui/BusTypeDialog.h"
#include "model/Bus.h"
#include "ui/AppTheme.h"
#include "ui/MessagesPanel.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <set>

namespace CircuitSimulator
{
	BusTypeDialog::BusTypeDialog(const BusType* bus, Apply apply, QWidget* parent)
		: QDialog(parent)
		, m_apply(std::move(apply))
	{
		setObjectName(QStringLiteral("dialog.busType"));
		setWindowTitle(bus ? tr("Edit Bus Type") : tr("New Bus Type"));
		QVBoxLayout* layout = new QVBoxLayout(this);

		QFormLayout* form = new QFormLayout;
		m_name = new QLineEdit(this);
		m_name->setObjectName(QStringLiteral("busType.name"));
		form->addRow(tr("Name:"), m_name);
		layout->addLayout(form);

		m_members = new QTableWidget(0, 2, this);
		m_members->setObjectName(QStringLiteral("busType.members"));
		m_members->setHorizontalHeaderLabels({ tr("Member"), tr("Domain") });
		m_members->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
		m_members->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
		m_members->verticalHeader()->setVisible(false);
		m_members->setSelectionBehavior(QAbstractItemView::SelectRows);
		layout->addWidget(m_members);

		QHBoxLayout* rows = new QHBoxLayout;
		QPushButton* add = new QPushButton(tr("Add Member"), this);
		add->setObjectName(QStringLiteral("busType.add"));
		QPushButton* remove = new QPushButton(tr("Remove Member"), this);
		remove->setObjectName(QStringLiteral("busType.remove"));
		rows->addWidget(add);
		rows->addWidget(remove);
		rows->addStretch();
		layout->addLayout(rows);
		connect(add, &QPushButton::clicked, this, [this]() {
			addMember();
			m_members->setCurrentCell(m_members->rowCount() - 1, 0);
			m_members->editItem(m_members->item(m_members->rowCount() - 1, 0));
		});
		connect(remove, &QPushButton::clicked, this, [this]() {
			std::set<int, std::greater<int>> selected;
			for (const QModelIndex& index : m_members->selectionModel()->selectedIndexes())
				selected.insert(index.row());
			if (selected.empty() && m_members->currentRow() >= 0)
				selected.insert(m_members->currentRow());
			for (const int row : selected)
				m_members->removeRow(row);
		});

		m_error = new QLabel(this);
		m_error->setObjectName(QStringLiteral("busType.error"));
		m_error->setWordWrap(true);
		setMessageStyle(m_error, MessageTone::Error);
		m_error->hide();
		layout->addWidget(m_error);

		QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		buttons->setObjectName(QStringLiteral("busType.buttons"));
		connect(buttons, &QDialogButtonBox::accepted, this, &BusTypeDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, this, &BusTypeDialog::reject);
		layout->addWidget(buttons);

		if (bus)
		{
			m_name->setText(bus->name);
			for (const BusMember& member : bus->members)
				addMember(member.name, member.domain);
		}
		else
			addMember();
		resize(420, 360);
	}

	QString BusTypeDialog::domainText(const QString& domain)
	{
		static const std::pair<const char*, const char*> kDomains[] = {
			{ "electrical", QT_TR_NOOP("Electrical") }, { "logic", QT_TR_NOOP("Logic") },		   { "pneumatic", QT_TR_NOOP("Pneumatic") },
			{ "hydraulic", QT_TR_NOOP("Hydraulic") },	{ "mechanical", QT_TR_NOOP("Mechanical") }, { "electronics", QT_TR_NOOP("Electronics") }
		};
		for (const auto& [key, text] : kDomains)
			if (domain == QLatin1String(key))
				return tr(text);
		return domain;
	}

	void BusTypeDialog::addMember(const QString& name, const QString& domain)
	{
		const int row = m_members->rowCount();
		m_members->insertRow(row);
		m_members->setItem(row, 0, new QTableWidgetItem(name));
		QComboBox* domains = new QComboBox(m_members);
		domains->setObjectName(QStringLiteral("busType.domain"));
		for (const QString& key : knownDomains())
			domains->addItem(domainText(key), key);
		const int index = domains->findData(domain);
		domains->setCurrentIndex(index >= 0 ? index : 0);
		m_members->setCellWidget(row, 1, domains);
	}

	QString BusTypeDialog::name() const
	{
		return m_name->text().trimmed();
	}

	QVariantList BusTypeDialog::members() const
	{
		QVariantList members;
		for (int row = 0; row < m_members->rowCount(); ++row)
		{
			const QTableWidgetItem* item = m_members->item(row, 0);
			const QString name = item ? item->text().trimmed() : QString();
			if (name.isEmpty())
				continue;
			const QComboBox* domains = qobject_cast<QComboBox*>(m_members->cellWidget(row, 1));
			members.append(QVariantMap{ { QStringLiteral("name"), name },
										{ QStringLiteral("domain"), domains ? domains->currentData().toString() : QStringLiteral("electrical") } });
		}
		return members;
	}

	void BusTypeDialog::accept()
	{
		m_members->setCurrentItem(nullptr);	// commits an open cell editor first
		const CommandResult result = m_apply ? m_apply(name(), members()) : CommandResult();
		if (result.ok)
		{
			QDialog::accept();
			return;
		}
		m_error->setText(result.diagnostics.empty() ? tr("The bus type was not saved.") : MessagesPanel::messageText(result.diagnostics.front(), false));
		m_error->show();
	}
}

// @file RecoveryDialog.cpp
// @brief RecoveryDialog: the list of leftover autosaves with Restore, Discard and Later.
#include "ui/RecoveryDialog.h"
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace CircuitSimulator
{
	RecoveryDialog::RecoveryDialog(std::vector<AutosaveEntry> entries, QWidget* parent)
		: QDialog(parent)
		, m_entries(std::move(entries))
	{
		setObjectName("recoveryDialog");
		setWindowTitle(tr("Recover Projects"));
		setModal(true);

		QLabel* text = new QLabel(tr("Circuit Simulator was not closed properly. These projects have changes that were "
									 "not saved; their autosaves can be restored."),
								  this);
		text->setWordWrap(true);

		m_list = new QTreeWidget(this);
		m_list->setObjectName("recoveryDialog.list");
		m_list->setRootIsDecorated(false);
		m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
		m_list->setHeaderLabels({ tr("Project"), tr("File"), tr("Saved") });
		m_list->header()->setSectionResizeMode(QHeaderView::ResizeToContents);

		QDialogButtonBox* buttons = new QDialogButtonBox(this);
		m_restore = buttons->addButton(tr("Restore"), QDialogButtonBox::AcceptRole);
		m_restore->setObjectName("recoveryDialog.restore");
		m_restore->setToolTip(tr("Open the selected project from its autosave; save it to keep the changes"));
		m_discard = buttons->addButton(tr("Discard"), QDialogButtonBox::DestructiveRole);
		m_discard->setObjectName("recoveryDialog.discard");
		m_discard->setToolTip(tr("Delete the autosaves of the selected projects"));
		QPushButton* later = buttons->addButton(tr("Later"), QDialogButtonBox::RejectRole);
		later->setObjectName("recoveryDialog.later");
		later->setToolTip(tr("Keep the autosaves; they are offered again at the next start"));
		// The buttons are handled here, not through the box's roles: Discard keeps the dialog open.
		connect(m_restore, &QPushButton::clicked, this, &RecoveryDialog::restoreSelected);
		connect(m_discard, &QPushButton::clicked, this, &RecoveryDialog::discardSelected);
		connect(later, &QPushButton::clicked, this, &QDialog::reject);
		connect(m_list, &QTreeWidget::itemSelectionChanged, this, &RecoveryDialog::updateButtons);
		connect(m_list, &QTreeWidget::itemDoubleClicked, this, &RecoveryDialog::restoreSelected);

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->addWidget(text);
		layout->addWidget(m_list);
		layout->addWidget(buttons);
		resize(640, 320);

		fill();
	}

	void RecoveryDialog::fill()
	{
		m_list->clear();
		for (const AutosaveEntry& entry : m_entries)
		{
			const QString name = !entry.title.isEmpty()			  ? entry.title
								 : !entry.originalPath.isEmpty() ? QFileInfo(entry.originalPath).completeBaseName()
																 : tr("Untitled");
			const QString file = entry.originalPath.isEmpty() ? tr("(not saved yet)") : QDir::toNativeSeparators(entry.originalPath);
			QTreeWidgetItem* item = new QTreeWidgetItem(m_list, { name, file, QLocale().toString(entry.saved.toLocalTime(), QLocale::ShortFormat) });
			item->setToolTip(1, file);
		}
		if (m_list->topLevelItemCount() > 0)
			m_list->topLevelItem(0)->setSelected(true);
		updateButtons();
	}

	void RecoveryDialog::updateButtons()
	{
		const std::size_t selected = selectedRows().size();
		m_restore->setEnabled(selected == 1);
		m_discard->setEnabled(selected > 0);
		m_restore->setDefault(selected == 1);
	}

	std::vector<int> RecoveryDialog::selectedRows() const
	{
		std::vector<int> rows;
		for (int row = 0; row < m_list->topLevelItemCount(); ++row)
			if (m_list->topLevelItem(row)->isSelected())
				rows.push_back(row);
		return rows;
	}

	void RecoveryDialog::restoreSelected()
	{
		const std::vector<int> rows = selectedRows();
		if (rows.size() != 1)
			return;
		m_chosen = m_entries.at(static_cast<std::size_t>(rows.front()));
		accept();
	}

	void RecoveryDialog::discardSelected()
	{
		const std::vector<int> rows = selectedRows();
		for (auto row = rows.rbegin(); row != rows.rend(); ++row)
		{
			const auto at = m_entries.begin() + *row;
			Autosave::remove(at->projectId);
			m_entries.erase(at);
		}
		if (m_entries.empty())
		{
			reject();
			return;
		}
		fill();
	}
}

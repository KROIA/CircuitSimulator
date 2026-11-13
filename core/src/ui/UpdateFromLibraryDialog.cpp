// @file UpdateFromLibraryDialog.cpp
// @brief UpdateFromLibraryDialog (T-084).
#include "ui/UpdateFromLibraryDialog.h"
#include "ui/AppSettingsStore.h"
#include "ui/MessagesPanel.h"
#include "ui/Translations.h"
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	namespace
	{
		QString stayFile()
		{
			return QDir(AppSettingsStore::directory()).filePath(QStringLiteral("libraryStay.json"));
		}

		QJsonObject readStays()
		{
			QFile file(stayFile());
			if (!file.open(QIODevice::ReadOnly))
				return {};
			return QJsonDocument::fromJson(file.readAll()).object();
		}

		// The text of a {language: text} map in the UI language, else English.
		QString textIn(const QVariantMap& text)
		{
			const QString shown = text.value(uiLanguage()).toString();
			return shown.isEmpty() ? text.value(QStringLiteral("en")).toString() : shown;
		}
	}

	UpdateFromLibraryDialog::UpdateFromLibraryDialog(const Project& project, const QVariantList& outdated, Apply apply, QWidget* parent)
		: QDialog(parent)
		, m_apply(std::move(apply))
	{
		setObjectName(QStringLiteral("dialog.updateFromLibrary"));
		setWindowTitle(tr("Update from Library"));
		QVBoxLayout* layout = new QVBoxLayout(this);

		QLabel* intro = new QLabel(outdated.isEmpty() ? tr("Every library definition of the project is up to date.")
													  : tr("The libraries have newer revisions of these definitions. Update the checked ones, or stay with "
														   "the current revision."),
								   this);
		intro->setObjectName(QStringLiteral("updateFromLibrary.intro"));
		intro->setWordWrap(true);
		layout->addWidget(intro);

		m_list = new QTreeWidget(this);
		m_list->setObjectName(QStringLiteral("updateFromLibrary.list"));
		m_list->setHeaderLabels({ tr("Definition"), tr("Library"), tr("Revision") });
		m_list->setRootIsDecorated(true);
		const QString language = uiLanguage();
		for (const QVariant& value : outdated)
		{
			const QVariantMap entry = value.toMap();
			const QString id = entry.value(QStringLiteral("id")).toString();
			const Definition* definition = project.definition(QUuid::fromString(id));
			const QString name = definition ? localized(definition->name, language) : QString();
			QTreeWidgetItem* item = new QTreeWidgetItem(m_list);
			item->setText(0, name.isEmpty() ? entry.value(QStringLiteral("name")).toString() : name);
			item->setText(1, entry.value(QStringLiteral("libraryName")).toString());
			item->setText(2, tr("%1 → %2").arg(entry.value(QStringLiteral("revision")).toInt()).arg(entry.value(QStringLiteral("offered")).toInt()));
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(0, Qt::Checked);
			item->setData(0, kDefinitionRole, id);
			item->setData(0, kOfferedRole, entry.value(QStringLiteral("offered")).toInt());
			for (const QVariant& noteValue : entry.value(QStringLiteral("notes")).toList())
			{
				const QVariantMap note = noteValue.toMap();
				QTreeWidgetItem* child = new QTreeWidgetItem(item);
				child->setText(0, tr("Revision %1: %2").arg(note.value(QStringLiteral("revision")).toInt()).arg(textIn(note.value(QStringLiteral("text")).toMap())));
				child->setFirstColumnSpanned(true);
				child->setFlags(Qt::ItemIsEnabled);
			}
			item->setExpanded(true);
		}
		m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
		layout->addWidget(m_list);

		m_error = new QLabel(this);
		m_error->setObjectName(QStringLiteral("updateFromLibrary.error"));
		m_error->setWordWrap(true);
		m_error->hide();
		layout->addWidget(m_error);

		QDialogButtonBox* box = new QDialogButtonBox(this);
		m_update = box->addButton(tr("Update"), QDialogButtonBox::AcceptRole);
		m_update->setObjectName(QStringLiteral("updateFromLibrary.update"));
		m_stay = box->addButton(tr("Stay"), QDialogButtonBox::ActionRole);
		m_stay->setObjectName(QStringLiteral("updateFromLibrary.stay"));
		QPushButton* close = box->addButton(QDialogButtonBox::Close);
		close->setObjectName(QStringLiteral("updateFromLibrary.close"));
		m_update->setEnabled(!outdated.isEmpty());
		m_stay->setEnabled(!outdated.isEmpty());
		connect(m_update, &QPushButton::clicked, this, &UpdateFromLibraryDialog::update);
		connect(m_stay, &QPushButton::clicked, this, &UpdateFromLibraryDialog::stayChecked);
		connect(close, &QPushButton::clicked, this, &QDialog::reject);
		layout->addWidget(box);
		resize(560, 320);
	}

	QStringList UpdateFromLibraryDialog::checkedDefinitions() const
	{
		QStringList ids;
		for (int k = 0; k < m_list->topLevelItemCount(); ++k)
			if (m_list->topLevelItem(k)->checkState(0) == Qt::Checked)
				ids.append(m_list->topLevelItem(k)->data(0, kDefinitionRole).toString());
		return ids;
	}

	void UpdateFromLibraryDialog::update()
	{
		const QStringList ids = checkedDefinitions();
		if (ids.isEmpty())
			return;
		const CommandResult result = m_apply(ids);
		if (!result.ok)
		{
			m_error->setText(result.diagnostics.empty() ? tr("The update was refused.") : MessagesPanel::messageText(result.diagnostics.front(), false));
			m_error->show();
			return;
		}
		accept();
	}

	void UpdateFromLibraryDialog::stayChecked()
	{
		for (int k = 0; k < m_list->topLevelItemCount(); ++k)
		{
			const QTreeWidgetItem* item = m_list->topLevelItem(k);
			if (item->checkState(0) == Qt::Checked)
				stay(QUuid::fromString(item->data(0, kDefinitionRole).toString()), item->data(0, kOfferedRole).toInt());
		}
		accept();
	}

	bool UpdateFromLibraryDialog::stayed(const QUuid& definition, int revision)
	{
		const QJsonValue remembered = readStays().value(definition.toString(QUuid::WithoutBraces));
		return remembered.isDouble() && revision <= remembered.toInt();
	}

	void UpdateFromLibraryDialog::stay(const QUuid& definition, int revision)
	{
		QJsonObject stays = readStays();
		const QString key = definition.toString(QUuid::WithoutBraces);
		if (stays.value(key).toInt() >= revision)
			return;
		stays.insert(key, revision);
		QDir().mkpath(AppSettingsStore::directory());
		QSaveFile file(stayFile());
		if (file.open(QIODevice::WriteOnly))
		{
			file.write(QJsonDocument(stays).toJson());
			file.commit();
		}
	}
}

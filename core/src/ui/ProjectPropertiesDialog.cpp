// @file ProjectPropertiesDialog.cpp
// @brief ProjectPropertiesDialog (declared in SettingsDialogs.h): the title-block properties and custom fields of the
// project (T-114).
#include "ui/SettingsDialogs.h"
#include "ui/AppTheme.h"
#include "ui/MessagesPanel.h"
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <map>
#include <set>

namespace CircuitSimulator
{
	ProjectPropertiesDialog::ProjectPropertiesDialog(const ProjectProperties& properties, Apply apply, QWidget* parent)
		: QDialog(parent)
		, m_properties(properties)
		, m_apply(std::move(apply))
	{
		setObjectName("dialog.projectProperties");
		setWindowTitle(tr("Project Properties"));
		QFormLayout* form = new QFormLayout;
		for (const auto& [key, source] : titleBlockProperties())
		{
			const QString argument = QString::fromLatin1(key);
			QLineEdit* line = new QLineEdit(propertyText(properties, argument), this);
			line->setObjectName(QStringLiteral("projectProperties.") + argument);
			form->addRow(caption(source), line);
			m_lines.emplace_back(argument, line);
		}
		QLabel* date = new QLabel(properties.modified.isValid() ? properties.modified.toLocalTime().date().toString(Qt::ISODate) : tr("not saved yet"), this);
		date->setObjectName("projectProperties.date");
		form->addRow(caption(QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Date")), date);

		m_fields = new QTableWidget(0, 2, this);
		m_fields->setObjectName("projectProperties.fields");
		m_fields->setHorizontalHeaderLabels({ tr("Field"), tr("Text") });
		m_fields->horizontalHeader()->setStretchLastSection(true);
		m_fields->verticalHeader()->hide();
		for (const auto& [key, text] : properties.fields)
			addField(key, text);
		QPushButton* add = new QPushButton(tr("Add Field"), this);
		add->setObjectName("projectProperties.fields.add");
		connect(add, &QPushButton::clicked, this, [this]() {
			addField(QString(), QString());
			m_fields->setCurrentCell(m_fields->rowCount() - 1, 0);
			m_fields->editItem(m_fields->item(m_fields->rowCount() - 1, 0));
		});
		QPushButton* remove = new QPushButton(tr("Remove Field"), this);
		remove->setObjectName("projectProperties.fields.remove");
		connect(remove, &QPushButton::clicked, this, [this]() {
			std::set<int, std::greater<int>> rows;
			for (const QTableWidgetItem* item : m_fields->selectedItems())
				rows.insert(item->row());
			if (rows.empty() && m_fields->currentRow() >= 0)
				rows.insert(m_fields->currentRow());
			for (int row : rows)
				m_fields->removeRow(row);
		});
		QHBoxLayout* fieldButtons = new QHBoxLayout;
		fieldButtons->addWidget(add);
		fieldButtons->addWidget(remove);
		fieldButtons->addStretch(1);

		m_error = new QLabel(this);
		m_error->setObjectName("projectProperties.error");
		m_error->setWordWrap(true);
		setMessageStyle(m_error, MessageTone::Error);
		m_error->hide();

		QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		buttons->setObjectName("projectProperties.buttons");
		connect(buttons, &QDialogButtonBox::accepted, this, &ProjectPropertiesDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->addLayout(form);
		layout->addWidget(new QLabel(tr("Custom title-block fields"), this));
		layout->addWidget(m_fields, 1);
		layout->addLayout(fieldButtons);
		layout->addWidget(m_error);
		layout->addWidget(buttons);
		resize(480, 560);
	}

	void ProjectPropertiesDialog::addField(const QString& key, const QString& text)
	{
		const int row = m_fields->rowCount();
		m_fields->insertRow(row);
		m_fields->setItem(row, 0, new QTableWidgetItem(key));
		m_fields->setItem(row, 1, new QTableWidgetItem(text));
	}

	QVariantMap ProjectPropertiesDialog::changes(QString* error) const
	{
		QVariantMap changed;
		for (const auto& [key, line] : m_lines)
			if (line->text() != propertyText(m_properties, key))
				changed.insert(key, line->text());
		std::map<QString, QString> fields;
		for (int row = 0; row < m_fields->rowCount(); ++row)
		{
			const QString key = m_fields->item(row, 0) ? m_fields->item(row, 0)->text().trimmed() : QString();
			const QString text = m_fields->item(row, 1) ? m_fields->item(row, 1)->text() : QString();
			if (key.isEmpty() && text.isEmpty())
				continue;
			if (key.isEmpty() || fields.count(key))
			{
				if (error)
					*error = key.isEmpty() ? tr("A custom field with text needs a name.") : tr("The custom field \"%1\" is there twice.").arg(key);
				return {};
			}
			fields[key] = text;
		}
		if (fields != m_properties.fields)
		{
			QVariantList records;
			for (const auto& [key, text] : fields)
				records.append(QVariantMap{ { QStringLiteral("key"), key }, { QStringLiteral("text"), text } });
			changed.insert(QStringLiteral("fields"), records);
		}
		return changed;
	}

	const std::vector<std::pair<const char*, const char*>>& ProjectPropertiesDialog::titleBlockProperties()
	{
		static const std::vector<std::pair<const char*, const char*>> properties = {
			{ "title", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Title") },
			{ "drawingNumber", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Drawing number") },
			{ "documentRevision", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Revision") },
			{ "company", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Company") },
			{ "customer", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Customer") },
			{ "plant", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Plant") },
			{ "location", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Location") },
			{ "author", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Author") },
			{ "checkedBy", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Checked by") },
		};
		return properties;
	}

	QString ProjectPropertiesDialog::propertyText(const ProjectProperties& properties, const QString& key)
	{
		const std::pair<const char*, QString ProjectProperties::*> members[] = {
			{ "title", &ProjectProperties::title }, { "author", &ProjectProperties::author }, { "company", &ProjectProperties::company },
			{ "customer", &ProjectProperties::customer }, { "drawingNumber", &ProjectProperties::drawingNumber },
			{ "documentRevision", &ProjectProperties::documentRevision }, { "plant", &ProjectProperties::plant },
			{ "location", &ProjectProperties::location }, { "checkedBy", &ProjectProperties::checkedBy } };
		for (const auto& [name, member] : members)
			if (key == QLatin1String(name))
				return properties.*member;
		return QString();
	}

	QString ProjectPropertiesDialog::caption(const char* source)
	{
		return QCoreApplication::translate("CircuitSimulator::SheetRenderer", source);
	}

	void ProjectPropertiesDialog::accept()
	{
		m_fields->setCurrentItem(nullptr);	// commits an open cell editor first
		QString error;
		const QVariantMap arguments = changes(&error);
		if (!error.isEmpty())
		{
			m_error->setText(error);
			m_error->show();
			return;
		}
		if (arguments.isEmpty())
		{
			QDialog::accept();
			return;
		}
		const CommandResult result = m_apply ? m_apply(arguments) : CommandResult();
		if (result.ok)
		{
			QDialog::accept();
			return;
		}
		m_error->setText(result.diagnostics.empty() ? tr("The change was refused.") : MessagesPanel::messageText(result.diagnostics.front()));
		m_error->show();
	}

	void ProjectPropertiesDialog::addCommand(ProjectSession& session, QWidget* window)
	{
		const QPointer<QWidget> parent(window);
		session.registry().add(
			{ QStringLiteral("dialog.projectProperties"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the project properties: title, drawing number, company, customer, plant, location, author, checked by, revision and custom title-block fields; OK runs project.setProperties (one undo step).")),
			  {}, CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Project Properties")), {}, QStringLiteral(":/icons/commands/project.setProperties.svg") },
			[](const CommandContext& context) { return !context.project.root.isNull(); },
			[target = &session, parent](CommandContext& context, const QVariantMap&) {
				if (parent)
					if (ProjectPropertiesDialog* open = parent->findChild<ProjectPropertiesDialog*>(QStringLiteral("dialog.projectProperties"), Qt::FindDirectChildrenOnly))
					{
						open->setObjectName(QString());	// until it is deleted, nothing finds it by name
						open->close();
					}
				ProjectPropertiesDialog* dialog = new ProjectPropertiesDialog(context.project.properties, [target](const QVariantMap& arguments) {
					return target->run(QStringLiteral("project.setProperties"), arguments);
				}, parent);
				dialog->setAttribute(Qt::WA_DeleteOnClose);
				dialog->open();
				return CommandResult();
			});
	}
}

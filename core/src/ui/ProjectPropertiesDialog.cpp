// @file ProjectPropertiesDialog.cpp
// @brief ProjectPropertiesDialog (declared in SettingsDialogs.h): the title-block properties and custom fields of the
// project (T-114); the title block layout, header strip, revision table and logo (T-218).
#include "ui/SettingsDialogs.h"
#include "ui/AppTheme.h"
#include "ui/MessagesPanel.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QImage>
#include <QPixmap>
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

		// The title block layout of the sheets (T-218); a sheet can override it in Properties.
		m_titleBlock = new QComboBox(this);
		m_titleBlock->setObjectName("projectProperties.titleBlock");
		fillTitleBlockStyles(m_titleBlock, properties.titleBlock);
		form->addRow(tr("Title block"), m_titleBlock);
		m_headerStrip = new QCheckBox(tr("Header strip (logo, topic, subject, page)"), this);
		m_headerStrip->setObjectName("projectProperties.headerStrip");
		m_headerStrip->setChecked(properties.headerStrip);
		form->addRow(QString(), m_headerStrip);
		const auto compactOnly = [this]() { m_headerStrip->setEnabled(m_titleBlock->currentData().toString() == QLatin1String("compact")); };
		connect(m_titleBlock, &QComboBox::currentIndexChanged, this, compactOnly);
		compactOnly();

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

		// The logo of the header strip: a preview, Choose and Remove; taken on OK.
		m_logo = new QLabel(this);
		m_logo->setObjectName("projectProperties.logo");
		m_logo->setMinimumHeight(40);
		QPushButton* chooseLogo = new QPushButton(tr("Choose..."), this);
		chooseLogo->setObjectName("projectProperties.logo.choose");
		connect(chooseLogo, &QPushButton::clicked, this, [this]() {
			const QString file = QFileDialog::getOpenFileName(this, tr("Choose Logo"), QString(), tr("Images (*.png *.jpg *.jpeg *.gif *.bmp *.svg)"));
			if (!file.isEmpty())
				setLogoFile(file);
		});
		QPushButton* removeLogo = new QPushButton(tr("Remove"), this);
		removeLogo->setObjectName("projectProperties.logo.remove");
		connect(removeLogo, &QPushButton::clicked, this, [this]() { setLogoFile(QString()); });
		QHBoxLayout* logoRow = new QHBoxLayout;
		logoRow->addWidget(m_logo, 1);
		logoRow->addWidget(chooseLogo);
		logoRow->addWidget(removeLogo);
		form->addRow(tr("Logo"), logoRow);
		showLogo();

		// The revision table of the compact layout: 3 rows of index, date and name.
		m_revisions = new QTableWidget(ProjectProperties::kRevisionRows, 3, this);
		m_revisions->setObjectName("projectProperties.revisions");
		m_revisions->setHorizontalHeaderLabels({ caption(QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Index")),
												  caption(QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Date")),
												  caption(QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Name")) });
		m_revisions->horizontalHeader()->setStretchLastSection(true);
		m_revisions->verticalHeader()->hide();
		for (int row = 0; row < ProjectProperties::kRevisionRows; ++row)
		{
			const ProjectProperties::Revision& revision = properties.revisions[std::size_t(row)];
			m_revisions->setItem(row, 0, new QTableWidgetItem(revision.index));
			m_revisions->setItem(row, 1, new QTableWidgetItem(revision.date));
			m_revisions->setItem(row, 2, new QTableWidgetItem(revision.name));
		}
		m_revisions->setFixedHeight(m_revisions->horizontalHeader()->sizeHint().height() + ProjectProperties::kRevisionRows * m_revisions->verticalHeader()->defaultSectionSize()
									+ 2 * m_revisions->frameWidth());
		form->addRow(tr("Revisions"), m_revisions);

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
		resize(520, 760);
	}

	void ProjectPropertiesDialog::setLogoFile(const QString& file)
	{
		m_logoFile = file;
		showLogo();
	}

	void ProjectPropertiesDialog::showLogo()
	{
		const QImage image = m_logoFile ? QImage(*m_logoFile) : QImage::fromData(m_properties.logo.data);
		if (image.isNull())
		{
			m_logo->setPixmap(QPixmap());
			m_logo->setText(m_logoFile && !m_logoFile->isEmpty() ? *m_logoFile : tr("No logo"));
			return;
		}
		m_logo->setText(QString());
		m_logo->setPixmap(QPixmap::fromImage(image.scaled(160, 40, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
	}

	void ProjectPropertiesDialog::fillTitleBlockStyles(QComboBox* combo, TitleBlockStyle current)
	{
		const QSignalBlocker blocker(combo);
		combo->clear();
		for (const TitleBlockStyle style : { TitleBlockStyle::Compact, TitleBlockStyle::Iso, TitleBlockStyle::None })
		{
			combo->addItem(titleBlockStyleCaption(style), titleBlockStyleName(style));
			if (style == current)
				combo->setCurrentIndex(combo->count() - 1);
		}
	}

	QString ProjectPropertiesDialog::titleBlockStyleCaption(TitleBlockStyle style)
	{
		switch (style)
		{
		case TitleBlockStyle::None:
			return tr("None (frame only)");
		case TitleBlockStyle::Compact:
			return tr("Compact (strips across the page)");
		case TitleBlockStyle::Iso:
			break;
		}
		return tr("ISO 7200 (block bottom right)");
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
		const QString style = m_titleBlock->currentData().toString();
		if (style != titleBlockStyleName(m_properties.titleBlock))
			changed.insert(QStringLiteral("titleBlock"), style);
		if (m_headerStrip->isChecked() != m_properties.headerStrip)
			changed.insert(QStringLiteral("headerStrip"), m_headerStrip->isChecked());
		QVariantList revisions;
		bool revised = false;
		for (int row = 0; row < ProjectProperties::kRevisionRows; ++row)
		{
			const auto cell = [this, row](int column) { return m_revisions->item(row, column) ? m_revisions->item(row, column)->text() : QString(); };
			const ProjectProperties::Revision& before = m_properties.revisions[std::size_t(row)];
			ProjectProperties::Revision now{ cell(0), cell(1), cell(2) };
			revised = revised || !(now == before);
			revisions.append(QVariantMap{ { QStringLiteral("index"), now.index }, { QStringLiteral("date"), now.date }, { QStringLiteral("name"), now.name } });
		}
		if (revised)
			changed.insert(QStringLiteral("revisions"), revisions);
		if (m_logoFile && !(m_logoFile->isEmpty() && m_properties.logo.data.isEmpty()))
			changed.insert(QStringLiteral("logo"), *m_logoFile);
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
			// T-218: the compact layout's fields.
			{ "address", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Address") },
			{ "plantSection", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Plant section") },
			{ "project", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Project") },
			{ "topic", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Topic") },
			{ "subject", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Subject") },
		};
		return properties;
	}

	QString ProjectPropertiesDialog::propertyText(const ProjectProperties& properties, const QString& key)
	{
		const std::pair<const char*, QString ProjectProperties::*> members[] = {
			{ "title", &ProjectProperties::title }, { "author", &ProjectProperties::author }, { "company", &ProjectProperties::company },
			{ "customer", &ProjectProperties::customer }, { "drawingNumber", &ProjectProperties::drawingNumber },
			{ "documentRevision", &ProjectProperties::documentRevision }, { "plant", &ProjectProperties::plant },
			{ "location", &ProjectProperties::location }, { "checkedBy", &ProjectProperties::checkedBy },
			{ "address", &ProjectProperties::address }, { "plantSection", &ProjectProperties::plantSection }, { "project", &ProjectProperties::project },
			{ "topic", &ProjectProperties::topic }, { "subject", &ProjectProperties::subject } };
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
		m_revisions->setCurrentItem(nullptr);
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
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the project properties: title block layout, title, drawing number, company, customer, plant, location, author, checked by, revision, the compact layout's fields, logo and custom title-block fields; OK runs project.setProperties (one undo step).")),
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

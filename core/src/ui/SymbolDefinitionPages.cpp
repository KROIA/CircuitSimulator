// @file SymbolDefinitionPages.cpp
// @brief The symbol editor's Parameters, Actions and Info pages, and addSymbolPages.
#include "ui/SymbolDefinitionPages.h"
#include "edit/PartOperations.h"
#include "simulation/Compile.h"
#include "ui/ActionHub.h"
#include "ui/BlockParametersDialog.h"
#include "ui/SymbolEditor.h"
#include "ui/SymbolRulesPage.h"
#include "ui/Translations.h"
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		const QString kEn = QStringLiteral("en");
		const QString kDe = QStringLiteral("de");

		QString idOf(const SymbolEditor& editor)
		{
			return editor.definition().toString(QUuid::WithoutBraces);
		}

		QString exposureKey(Exposure exposure)
		{
			switch (exposure)
			{
			case Exposure::Editable:
				break;
			case Exposure::ReadOnly:
				return QStringLiteral("readOnly");
			case Exposure::Hidden:
				return QStringLiteral("hidden");
			}
			return QStringLiteral("editable");
		}

		QString exposureName(Exposure exposure)
		{
			switch (exposure)
			{
			case Exposure::Editable:
				break;
			case Exposure::ReadOnly:
				return SymbolActionsPage::tr("Read-only");
			case Exposure::Hidden:
				return SymbolActionsPage::tr("Hidden");
			}
			return SymbolActionsPage::tr("Editable");
		}

		QString parameterValueText(const ParameterValue& value)
		{
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QLatin1Char('=') + formula->text;
			if (const double* number = std::get_if<double>(&value))
				return QString::number(*number, 'g', 12);
			if (const bool* on = std::get_if<bool>(&value))
				return *on ? QStringLiteral("true") : QStringLiteral("false");
			if (const QString* text = std::get_if<QString>(&value))
				return *text;
			return QString();
		}

		// `text` with `language` set to `value` (removed when empty).
		LocalizedText withLanguage(LocalizedText text, const QString& language, const QString& value)
		{
			if (value.trimmed().isEmpty())
				text.erase(language);
			else
				text[language] = value.trimmed();
			return text;
		}

		QVariantMap localizedVariant(const LocalizedText& text)
		{
			QVariantMap map;
			for (const auto& [language, value] : text)
				map.insert(language, value);
			return map;
		}

		QTableWidgetItem* fixedItem(const QString& text)
		{
			QTableWidgetItem* item = new QTableWidgetItem(text);
			item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
			return item;
		}

		QTableWidget* newTable(QWidget* parent, const QString& name, const QStringList& headers)
		{
			QTableWidget* table = new QTableWidget(0, int(headers.size()), parent);
			table->setObjectName(name);
			table->setHorizontalHeaderLabels(headers);
			table->verticalHeader()->setVisible(false);
			table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
			table->horizontalHeader()->setStretchLastSection(true);
			table->setSelectionBehavior(QAbstractItemView::SelectRows);
			table->setSelectionMode(QAbstractItemView::SingleSelection);
			return table;
		}
	}

	void addSymbolPages(SymbolEditor& editor)
	{
		editor.addPage(new SymbolRulesPage(editor), SymbolEditor::tr("Rules"));
		if (editor.part())
		{
			editor.addPage(new SymbolParametersPage(editor), SymbolEditor::tr("Parameters"));
			editor.addPage(new SymbolActionsPage(editor), SymbolEditor::tr("Actions"));
		}
		editor.addPage(new SymbolInfoPage(editor), SymbolEditor::tr("Info"));
	}

	// ---- SymbolParametersPage ----

	SymbolParametersPage::SymbolParametersPage(SymbolEditor& editor, QWidget* parent)
		: QWidget(parent)
		, m_editor(editor)
	{
		const QString name = editor.objectName() + QStringLiteral(".parameters");
		setObjectName(editor.objectName() + QStringLiteral(".page.parameters"));
		QVBoxLayout* layout = new QVBoxLayout(this);
		m_table = newTable(this, name + QStringLiteral(".table"), { tr("Key"), tr("Label"), tr("Default"), tr("Unit"), tr("Exposure") });
		m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		layout->addWidget(m_table, 1);
		m_behaviour = new QLabel(this);
		m_behaviour->setObjectName(name + QStringLiteral(".behaviour"));
		m_behaviour->setWordWrap(true);
		layout->addWidget(m_behaviour);
		m_edit = new QPushButton(tr("Edit Parameters..."), this);
		m_edit->setObjectName(name + QStringLiteral(".edit"));
		m_edit->setToolTip(tr("Opens the parameter table: defaults, labels, units, ranges, choices and exposure; OK is one undo step."));
		connect(m_edit, &QPushButton::clicked, this, [this]() { openDialog(); });
		layout->addWidget(m_edit, 0, Qt::AlignLeft);
		connect(&editor, &SymbolEditor::stateChanged, this, &SymbolParametersPage::refresh);
		refresh();
	}

	BlockParametersDialog* SymbolParametersPage::dialog() const
	{
		return m_dialog;
	}

	BlockParametersDialog* SymbolParametersPage::openDialog()
	{
		const Definition* part = m_editor.part();
		if (!part || !m_editor.editable())
			return nullptr;
		if (m_dialog)
		{
			m_dialog->raise();
			return m_dialog;
		}
		ActionHub* hub = &m_editor.hub();
		const QString id = idOf(m_editor);
		m_dialog = new BlockParametersDialog(*part, [hub, id](const QVariantList& parameters) {
			return hub->run(QStringLiteral("definition.setParameters"), { { QStringLiteral("definition"), id }, { QStringLiteral("parameters"), parameters } });
		}, this);
		m_dialog->setWindowTitle(tr("Parameters: %1").arg(localized(part->name, uiLanguage())));
		m_dialog->setAttribute(Qt::WA_DeleteOnClose);
		m_dialog->open();
		return m_dialog;
	}

	void SymbolParametersPage::refresh()
	{
		const Definition* part = m_editor.part();
		const std::vector<ParameterDecl> parameters = part ? part->parameters : std::vector<ParameterDecl>();
		m_table->setRowCount(int(parameters.size()));
		for (int row = 0; row < int(parameters.size()); ++row)
		{
			const ParameterDecl& decl = parameters[std::size_t(row)];
			const QString cells[] = { decl.key, localized(decl.label, uiLanguage()), parameterValueText(decl.defaultValue), decl.unit, exposureName(decl.exposure) };
			for (int column = 0; column < 5; ++column)
				m_table->setItem(row, column, fixedItem(cells[column]));
		}
		QStringList keys;
		if (const BehaviourInfo* info = part ? behaviourInfo(part->behaviour) : nullptr)
			for (const ParameterDecl& decl : info->parameters)
				keys.append(decl.key);
		m_behaviour->setText(keys.isEmpty() ? tr("The behaviour reads no parameters.") : tr("Keys the behaviour reads: %1").arg(keys.join(QStringLiteral(", "))));
		m_edit->setEnabled(m_editor.editable() && part != nullptr);
	}

	// ---- SymbolActionsPage ----

	SymbolActionsPage::SymbolActionsPage(SymbolEditor& editor, QWidget* parent)
		: QWidget(parent)
		, m_editor(editor)
	{
		const QString name = editor.objectName() + QStringLiteral(".actions");
		setObjectName(editor.objectName() + QStringLiteral(".page.actions"));
		QVBoxLayout* layout = new QVBoxLayout(this);
		m_table = newTable(this, name + QStringLiteral(".table"), { tr("Key"), tr("Label (English)"), tr("Label (German)"), tr("Required"), tr("Exposure"),
																	tr("Default binding") });
		m_table->setToolTip(tr("Default binding: sources separated by commas, e.g. \"mouse\", \"mouse toggle\", \"key F5\", \"device\"."));
		connect(m_table, &QTableWidget::itemChanged, this, [this]() {
			if (!m_loading)
				commitTable();
		});
		layout->addWidget(m_table, 1);
		m_addKey = new QComboBox(this);
		m_addKey->setObjectName(name + QStringLiteral(".addKey"));
		m_add = new QPushButton(tr("Add Action"), this);
		m_add->setObjectName(name + QStringLiteral(".add"));
		connect(m_add, &QPushButton::clicked, this, [this]() { addAction(m_addKey->currentData().toString()); });
		m_remove = new QPushButton(tr("Remove Action"), this);
		m_remove->setObjectName(name + QStringLiteral(".remove"));
		connect(m_remove, &QPushButton::clicked, this, [this]() { removeAction(m_table->currentRow()); });
		QHBoxLayout* buttons = new QHBoxLayout;
		buttons->addWidget(m_addKey, 1);
		buttons->addWidget(m_add);
		buttons->addWidget(m_remove);
		layout->addLayout(buttons);
		connect(&editor, &SymbolEditor::stateChanged, this, &SymbolActionsPage::refresh);
		refresh();
	}

	QString SymbolActionsPage::bindingText(const ActionBinding& binding)
	{
		QStringList sources;
		for (const ActionSource& source : binding)
		{
			const QString mode = source.mode == ActionSource::Mode::Toggle ? QStringLiteral(" toggle") : QString();
			switch (source.kind)
			{
			case ActionSource::Kind::Mouse:
				sources.append(QStringLiteral("mouse") + mode);
				break;
			case ActionSource::Kind::Key:
				sources.append(QStringLiteral("key ") + source.key + mode);
				break;
			case ActionSource::Kind::Device:
				sources.append(QStringLiteral("device"));
				break;
			}
		}
		return sources.join(QStringLiteral(", "));
	}

	std::optional<ActionBinding> SymbolActionsPage::parseBinding(const QString& text)
	{
		static const QRegularExpression kSpaces(QStringLiteral("\\s+"));
		ActionBinding binding;
		for (const QString& part : text.split(QLatin1Char(',')))
		{
			QStringList words = part.trimmed().split(kSpaces, Qt::SkipEmptyParts);
			if (words.isEmpty())
				continue;
			ActionSource source;
			const QString kind = words.takeFirst().toLower();
			if (kind == QLatin1String("device"))
				source.kind = ActionSource::Kind::Device;
			else if (kind == QLatin1String("mouse"))
				source.kind = ActionSource::Kind::Mouse;
			else if (kind == QLatin1String("key") && !words.isEmpty())
			{
				source.kind = ActionSource::Kind::Key;
				source.key = words.takeFirst();
			}
			else
				return std::nullopt;
			if (!words.isEmpty() && source.kind != ActionSource::Kind::Device)
			{
				const QString mode = words.takeFirst().toLower();
				if (mode == QLatin1String("toggle"))
					source.mode = ActionSource::Mode::Toggle;
				else if (mode != QLatin1String("hold"))
					return std::nullopt;
			}
			if (!words.isEmpty())
				return std::nullopt;
			binding.push_back(source);
		}
		return binding;
	}

	bool SymbolActionsPage::setActions(const std::vector<ActionDecl>& actions)
	{
		const Definition* part = m_editor.part();
		if (!part || !m_editor.editable())
			return false;
		QVariantList records;
		for (const ActionDecl& decl : actions)
		{
			QVariantList sources;
			for (const ActionSource& source : decl.defaultBinding)
			{
				QVariantMap record{ { QStringLiteral("kind"), source.kind == ActionSource::Kind::Mouse ? QStringLiteral("mouse")
															  : source.kind == ActionSource::Kind::Key	   ? QStringLiteral("key")
																										   : QStringLiteral("device") } };
				if (source.kind != ActionSource::Kind::Device)
					record.insert(QStringLiteral("mode"), source.mode == ActionSource::Mode::Toggle ? QStringLiteral("toggle") : QStringLiteral("hold"));
				if (source.kind == ActionSource::Kind::Key)
					record.insert(QStringLiteral("key"), source.key);
				sources.append(record);
			}
			records.append(QVariantMap{ { QStringLiteral("key"), decl.key },
										{ QStringLiteral("label"), localizedVariant(decl.label) },
										{ QStringLiteral("required"), decl.required },
										{ QStringLiteral("exposure"), exposureKey(decl.exposure) },
										{ QStringLiteral("default"), sources } });
		}
		const bool same = actions.size() == part->actions.size()
			&& std::equal(actions.begin(), actions.end(), part->actions.begin(), [](const ActionDecl& a, const ActionDecl& b) {
				   return a.key == b.key && a.label == b.label && a.required == b.required && a.exposure == b.exposure
					   && bindingText(a.defaultBinding) == bindingText(b.defaultBinding);
			   });
		if (same)
			return false;
		const bool ok = m_editor.hub().run(QStringLiteral("definition.setActions"), { { QStringLiteral("definition"), idOf(m_editor) }, { QStringLiteral("actions"), records } }).ok;
		refresh();	// also after a refusal: the stored actions again
		return ok;
	}

	bool SymbolActionsPage::addAction(const QString& key)
	{
		const Definition* part = m_editor.part();
		const BehaviourInfo* info = part ? behaviourInfo(part->behaviour) : nullptr;
		if (!info || key.isEmpty()
			|| std::any_of(part->actions.begin(), part->actions.end(), [&key](const ActionDecl& decl) { return decl.key == key; }))
			return false;
		std::vector<ActionDecl> actions = part->actions;
		for (const ActionDecl& own : info->actions)
			if (own.key == key)
				actions.push_back(own);
		return actions.size() > part->actions.size() && setActions(actions);
	}

	bool SymbolActionsPage::removeAction(int row)
	{
		const Definition* part = m_editor.part();
		if (!part || row < 0 || row >= int(part->actions.size()))
			return false;
		std::vector<ActionDecl> actions = part->actions;
		actions.erase(actions.begin() + row);
		return setActions(actions);
	}

	std::optional<std::vector<ActionDecl>> SymbolActionsPage::tableActions() const
	{
		const Definition* part = m_editor.part();
		if (!part || std::size_t(m_table->rowCount()) != part->actions.size())
			return std::nullopt;
		std::vector<ActionDecl> actions = part->actions;
		for (int row = 0; row < m_table->rowCount(); ++row)
		{
			ActionDecl& decl = actions[std::size_t(row)];
			decl.label = withLanguage(decl.label, kEn, m_table->item(row, LabelEnColumn)->text());
			decl.label = withLanguage(decl.label, kDe, m_table->item(row, LabelDeColumn)->text());
			decl.required = m_table->item(row, RequiredColumn)->checkState() == Qt::Checked;
			if (const QComboBox* exposure = qobject_cast<QComboBox*>(m_table->cellWidget(row, ExposureColumn)))
				decl.exposure = Exposure(exposure->currentData().toInt());
			const std::optional<ActionBinding> binding = parseBinding(m_table->item(row, BindingColumn)->text());
			if (!binding)
				return std::nullopt;
			decl.defaultBinding = *binding;
		}
		return actions;
	}

	void SymbolActionsPage::commitTable()
	{
		const std::optional<std::vector<ActionDecl>> actions = tableActions();
		if (!actions || !setActions(*actions))
			refresh();
	}

	void SymbolActionsPage::refresh()
	{
		m_loading = true;
		const Definition* part = m_editor.part();
		const bool editing = part && m_editor.editable();
		const std::vector<ActionDecl> actions = part ? part->actions : std::vector<ActionDecl>();
		// Same rows (keys): the cells are updated in place, so no cell or editor goes while its own signal runs.
		bool same = std::size_t(m_table->rowCount()) == actions.size();
		for (int row = 0; same && row < m_table->rowCount(); ++row)
			same = m_table->item(row, KeyColumn) && m_table->item(row, KeyColumn)->text() == actions[std::size_t(row)].key;
		if (!same)
			m_table->setRowCount(int(actions.size()));
		const QString name = m_editor.objectName() + QStringLiteral(".actions");
		for (int row = 0; row < int(actions.size()); ++row)
		{
			const ActionDecl& decl = actions[std::size_t(row)];
			const auto text = [this, row, same](int column, const QString& value, bool editable) {
				QTableWidgetItem* item = same ? m_table->item(row, column) : nullptr;
				if (!item)
				{
					item = new QTableWidgetItem;
					m_table->setItem(row, column, item);
				}
				item->setText(value);
				item->setFlags(editable ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable : Qt::ItemIsEnabled | Qt::ItemIsSelectable);
				return item;
			};
			text(KeyColumn, decl.key, false);
			text(LabelEnColumn, localized(decl.label, kEn), editing);
			const auto german = decl.label.find(kDe);
			text(LabelDeColumn, german != decl.label.end() ? german->second : QString(), editing);
			QTableWidgetItem* required = text(RequiredColumn, QString(), false);
			required->setFlags(editing ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable : Qt::ItemIsSelectable);
			required->setCheckState(decl.required ? Qt::Checked : Qt::Unchecked);
			text(BindingColumn, bindingText(decl.defaultBinding), editing);
			QComboBox* exposure = same ? qobject_cast<QComboBox*>(m_table->cellWidget(row, ExposureColumn)) : nullptr;
			if (!exposure)
			{
				exposure = new QComboBox;
				exposure->setObjectName(name + QStringLiteral(".exposure.%1").arg(row));
				for (Exposure kind : { Exposure::Editable, Exposure::ReadOnly, Exposure::Hidden })
					exposure->addItem(exposureName(kind), int(kind));
				connect(exposure, &QComboBox::activated, this, [this]() {
					if (!m_loading)
						commitTable();
				});
				m_table->setCellWidget(row, ExposureColumn, exposure);
			}
			exposure->setCurrentIndex(exposure->findData(int(decl.exposure)));
			exposure->setEnabled(editing);
		}
		m_addKey->clear();
		if (const BehaviourInfo* info = part ? behaviourInfo(part->behaviour) : nullptr)
			for (const ActionDecl& own : info->actions)
				if (std::none_of(actions.begin(), actions.end(), [&own](const ActionDecl& decl) { return decl.key == own.key; }))
					m_addKey->addItem(own.key, own.key);
		m_addKey->setEnabled(editing && m_addKey->count() > 0);
		m_add->setEnabled(editing && m_addKey->count() > 0);
		m_remove->setEnabled(editing && !actions.empty());
		m_loading = false;
	}

	// ---- SymbolInfoPage ----

	SymbolInfoPage::SymbolInfoPage(SymbolEditor& editor, QWidget* parent)
		: QWidget(parent)
		, m_editor(editor)
	{
		setObjectName(editor.objectName() + QStringLiteral(".page.info"));
		QVBoxLayout* layout = new QVBoxLayout(this);
		QFormLayout* form = new QFormLayout;
		form->addRow(tr("Name (English)"), addField(QStringLiteral("name.en")));
		form->addRow(tr("Name (German)"), addField(QStringLiteral("name.de")));
		form->addRow(tr("Description (English)"), addField(QStringLiteral("description.en")));
		form->addRow(tr("Description (German)"), addField(QStringLiteral("description.de")));
		form->addRow(tr("Category"), addField(QStringLiteral("category")));
		form->addRow(tr("Category name (English)"), addField(QStringLiteral("categoryName.en")));
		form->addRow(tr("Category name (German)"), addField(QStringLiteral("categoryName.de")));
		form->addRow(tr("Tag letter"), addField(QStringLiteral("tagLetter")));
		m_fields.at(QStringLiteral("category"))->setToolTip(tr("The key of the library category, e.g. custom."));
		m_fields.at(QStringLiteral("tagLetter"))->setToolTip(tr("Letters of the tag a placed part gets (e.g. P for a lamp); empty: it starts unbound."));
		m_drives = new QComboBox(this);
		m_drives->setObjectName(editor.objectName() + QStringLiteral(".info.drives"));
		m_drives->setToolTip(tr("The signal or action that drives the part's device (a coil's output, a pushbutton's press)."));
		connect(m_drives, &QComboBox::activated, this, [this](int index) {
			if (!m_loading && !setInfo({ { QStringLiteral("drives"), m_drives->itemData(index).toString() } }))
				refresh();
		});
		form->addRow(tr("Drives"), m_drives);
		layout->addLayout(form);
		m_export = new QPushButton(tr("Export to Library..."), this);
		m_export->setObjectName(editor.objectName() + QStringLiteral(".info.export"));
		m_export->setToolTip(tr("Adds or replaces this definition in a library file (Export to Library)."));
		connect(m_export, &QPushButton::clicked, this, [this]() { exportToLibrary(); });
		layout->addWidget(m_export, 0, Qt::AlignLeft);
		layout->addStretch();
		connect(&editor, &SymbolEditor::stateChanged, this, &SymbolInfoPage::refresh);
		refresh();
	}

	QLineEdit* SymbolInfoPage::addField(const QString& key)
	{
		QLineEdit* field = new QLineEdit(this);
		field->setObjectName(m_editor.objectName() + QStringLiteral(".info.") + key);
		m_fields[key] = field;
		const qsizetype dot = key.indexOf(QLatin1Char('.'));
		const QString name = dot < 0 ? key : key.left(dot);
		const QString language = dot < 0 ? QString() : key.mid(dot + 1);
		connect(field, &QLineEdit::editingFinished, this, [this, name, language]() {
			if (!m_loading)
				commitText(name, language);
		});
		return field;
	}

	void SymbolInfoPage::commitText(const QString& field, const QString& language)
	{
		const Definition* definition = m_editor.target();
		if (!definition)
			return;
		const QString key = language.isEmpty() ? field : field + QLatin1Char('.') + language;
		const QString value = m_fields.at(key)->text().trimmed();
		QVariantMap arguments;
		if (language.isEmpty())
		{
			const QString stored = field == QLatin1String("category") ? definition->category : definition->tagLetter;
			if (value == stored)
				return;
			arguments.insert(field, value);
		}
		else
		{
			const LocalizedText& stored = field == QLatin1String("name")		  ? definition->name
										  : field == QLatin1String("description") ? definition->description
																				  : definition->categoryName;
			const LocalizedText changed = withLanguage(stored, language, value);
			if (changed == stored)
				return;
			arguments.insert(field, localizedVariant(changed));
		}
		if (!setInfo(arguments))
			refresh();
	}

	bool SymbolInfoPage::setInfo(const QVariantMap& arguments)
	{
		if (!m_editor.target() || !m_editor.editable())
			return false;
		QVariantMap all = arguments;
		all.insert(QStringLiteral("definition"), idOf(m_editor));
		return m_editor.hub().run(QStringLiteral("definition.setInfo"), all).ok;
	}

	bool SymbolInfoPage::exportToLibrary()
	{
		if (!m_editor.target())
			return false;
		const QString file = m_prompt ? m_prompt()
									  : QFileDialog::getSaveFileName(this, tr("Export to Library"), QString(), tr("Circuit libraries (*.csim)"));
		if (file.isEmpty())
			return false;
		return m_editor.hub().run(QStringLiteral("library.export"), { { QStringLiteral("definition"), idOf(m_editor) }, { QStringLiteral("file"), file } }).ok;
	}

	void SymbolInfoPage::refresh()
	{
		m_loading = true;
		const Definition* definition = m_editor.target();
		const bool editing = definition && m_editor.editable();
		const auto language = [](const LocalizedText& text, const QString& key) {
			const auto found = text.find(key);
			return found != text.end() ? found->second : QString();
		};
		std::map<QString, QString> values;
		if (definition)
			values = { { QStringLiteral("name.en"), language(definition->name, kEn) },
					   { QStringLiteral("name.de"), language(definition->name, kDe) },
					   { QStringLiteral("description.en"), language(definition->description, kEn) },
					   { QStringLiteral("description.de"), language(definition->description, kDe) },
					   { QStringLiteral("category"), definition->category },
					   { QStringLiteral("categoryName.en"), language(definition->categoryName, kEn) },
					   { QStringLiteral("categoryName.de"), language(definition->categoryName, kDe) },
					   { QStringLiteral("tagLetter"), definition->tagLetter } };
		for (const auto& [key, field] : m_fields)
		{
			if (!field->hasFocus() || !field->isEnabled())
				field->setText(values[key]);
			field->setEnabled(editing);
		}
		m_drives->clear();
		m_drives->addItem(tr("Nothing"), QString());
		const bool part = definition && definition->kind() == Definition::Kind::Part;
		if (part)
		{
			if (const QStringList* signalNames = behaviourSignals(definition->behaviour))
				for (const QString& signal : *signalNames)
					m_drives->addItem(signal, signal);
			for (const ActionDecl& action : definition->actions)
				if (m_drives->findData(action.key) < 0)
					m_drives->addItem(action.key, action.key);
			if (m_drives->findData(definition->drives) < 0)
				m_drives->addItem(definition->drives, definition->drives);
			m_drives->setCurrentIndex(m_drives->findData(definition->drives));
		}
		m_drives->setEnabled(editing && part);
		m_export->setEnabled(definition != nullptr);
		m_loading = false;
	}
}

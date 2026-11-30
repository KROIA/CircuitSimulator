// @file BlockParametersDialog.cpp
// @brief BlockParametersDialog: the parameter table of a block, applied through block.setParameters.
#include "ui/BlockParametersDialog.h"
#include "model/Quantity.h"
#include "ui/AppTheme.h"
#include "ui/MessagesPanel.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPointer>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		const int kOriginalKeyRole = Qt::UserRole;	// on the key item: the key the row was loaded with; empty for a new row
		// On the key item: the row's choices, a QVariantList of {value: text as shown, label: {language: text}} (T-097).
		const int kChoicesRole = Qt::UserRole + 1;
		// On a choice's value item: its label in every language (the ones not shown stay).
		const int kChoiceLabelRole = Qt::UserRole;

		const BlockParametersDialog::Column kTextColumns[] = { BlockParametersDialog::KeyColumn,	 BlockParametersDialog::LabelEnColumn,
															   BlockParametersDialog::LabelDeColumn, BlockParametersDialog::UnitColumn,
															   BlockParametersDialog::DefaultColumn, BlockParametersDialog::MinimumColumn,
															   BlockParametersDialog::MaximumColumn };

		// A number in the UI locale without group separators (parseQuantity reads it back).
		QString numberText(double value)
		{
			QLocale locale;
			locale.setNumberOptions(QLocale::OmitGroupSeparator);
			return locale.toString(value, 'g', 12);
		}

		QString defaultText(const ParameterValue& value)
		{
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QLatin1Char('=') + formula->text;
			if (const double* number = std::get_if<double>(&value))
				return numberText(*number);
			if (const bool* on = std::get_if<bool>(&value))
				return *on ? QStringLiteral("true") : QStringLiteral("false");
			if (const QString* text = std::get_if<QString>(&value))
				return *text;
			return QString();
		}

		QString typeKey(ParameterType type)
		{
			switch (type)
			{
			case ParameterType::Number:
				return QStringLiteral("number");
			case ParameterType::Integer:
				return QStringLiteral("integer");
			case ParameterType::Boolean:
				return QStringLiteral("boolean");
			case ParameterType::Choice:
				return QStringLiteral("choice");
			case ParameterType::Text:
				break;
			}
			return QStringLiteral("text");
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

		// The state of one row, to move it (cell widgets do not move with their items).
		struct RowState
		{
			QStringList texts;	// kTextColumns
			QString originalKey;
			QVariant choices;
			QString type;
			QString exposure;
			bool tunable = false;
		};

		CommandResult refused(const QString& code, const QString& argument)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back({ Diagnostic::Severity::Error, code, { argument }, {}, Diagnostic::Source::Command });
			return result;
		}
	}

	BlockParametersDialog::BlockParametersDialog(const Definition& block, Apply apply, QWidget* parent)
		: QDialog(parent)
		, m_apply(std::move(apply))
	{
		setObjectName(QStringLiteral("dialog.blockParameters"));
		setWindowTitle(tr("Block Parameters: %1").arg(localized(block.name, QStringLiteral("en"))));
		QVBoxLayout* layout = new QVBoxLayout(this);

		m_table = new QTableWidget(0, ColumnCount, this);
		m_table->setObjectName(QStringLiteral("blockParameters.table"));
		m_table->setHorizontalHeaderLabels(
			{ tr("Key"), tr("Label (EN)"), tr("Label (DE)"), tr("Type"), tr("Unit"), tr("Default"), tr("Min"), tr("Max"), tr("Exposure"), tr("Tunable") });
		m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
		m_table->horizontalHeader()->setSectionResizeMode(LabelEnColumn, QHeaderView::Stretch);
		m_table->horizontalHeader()->setSectionResizeMode(LabelDeColumn, QHeaderView::Stretch);
		m_table->verticalHeader()->setVisible(false);
		m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
		layout->addWidget(m_table);

		QHBoxLayout* rows = new QHBoxLayout;
		const std::pair<const char*, QString> buttons[] = {
			{ "add", tr("Add Parameter") }, { "remove", tr("Remove Parameter") }, { "up", tr("Move Up") }, { "down", tr("Move Down") }
		};
		std::map<QString, QPushButton*> made;
		for (const auto& [name, text] : buttons)
		{
			QPushButton* button = new QPushButton(text, this);
			button->setObjectName(QStringLiteral("blockParameters.") + QLatin1String(name));
			button->setAutoDefault(false);
			rows->addWidget(button);
			made[QLatin1String(name)] = button;
		}
		rows->addStretch();
		layout->addLayout(rows);
		connect(made.at(QStringLiteral("add")), &QPushButton::clicked, this, [this]() {
			addParameter();
			const int row = m_table->rowCount() - 1;
			m_table->setCurrentCell(row, KeyColumn);
			m_table->editItem(m_table->item(row, KeyColumn));
		});
		connect(made.at(QStringLiteral("remove")), &QPushButton::clicked, this, [this]() {
			std::set<int, std::greater<int>> selected;
			for (const QModelIndex& index : m_table->selectionModel()->selectedIndexes())
				selected.insert(index.row());
			if (selected.empty() && m_table->currentRow() >= 0)
				selected.insert(m_table->currentRow());
			for (const int row : selected)
				m_table->removeRow(row);
			loadChoices(m_table->currentRow());
		});
		connect(made.at(QStringLiteral("up")), &QPushButton::clicked, this, [this]() { moveRow(-1); });
		connect(made.at(QStringLiteral("down")), &QPushButton::clicked, this, [this]() { moveRow(1); });

		// The choices of the current row (T-097): value, label EN, label DE.
		m_choicesTitle = new QLabel(this);
		m_choicesTitle->setObjectName(QStringLiteral("blockParameters.choices.title"));
		layout->addWidget(m_choicesTitle);
		m_choices = new QTableWidget(0, ChoiceColumnCount, this);
		m_choices->setObjectName(QStringLiteral("blockParameters.choices"));
		m_choices->setHorizontalHeaderLabels({ tr("Value"), tr("Label (EN)"), tr("Label (DE)") });
		m_choices->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
		m_choices->verticalHeader()->setVisible(false);
		m_choices->setSelectionBehavior(QAbstractItemView::SelectRows);
		m_choices->setMaximumHeight(140);
		layout->addWidget(m_choices);
		QHBoxLayout* choiceRows = new QHBoxLayout;
		const std::pair<const char*, QString> choiceButtons[] = { { "add", tr("Add Choice") }, { "remove", tr("Remove Choice") } };
		for (const auto& [name, text] : choiceButtons)
		{
			QPushButton* button = new QPushButton(text, this);
			button->setObjectName(QStringLiteral("blockParameters.choices.") + QLatin1String(name));
			button->setAutoDefault(false);
			choiceRows->addWidget(button);
			made[QStringLiteral("choices.") + QLatin1String(name)] = button;
		}
		choiceRows->addStretch();
		layout->addLayout(choiceRows);
		m_addChoice = made.at(QStringLiteral("choices.add"));
		m_removeChoice = made.at(QStringLiteral("choices.remove"));
		connect(m_addChoice, &QPushButton::clicked, this, [this]() {
			addChoice();
			const int row = m_choices->rowCount() - 1;
			m_choices->setCurrentCell(row, ChoiceValueColumn);
			m_choices->editItem(m_choices->item(row, ChoiceValueColumn));
		});
		connect(m_removeChoice, &QPushButton::clicked, this, [this]() {
			std::set<int, std::greater<int>> selected;
			for (const QModelIndex& index : m_choices->selectionModel()->selectedIndexes())
				selected.insert(index.row());
			if (selected.empty() && m_choices->currentRow() >= 0)
				selected.insert(m_choices->currentRow());
			for (const int row : selected)
				m_choices->removeRow(row);
			saveChoices();
		});
		connect(m_choices, &QTableWidget::itemChanged, this, [this]() { saveChoices(); });
		connect(m_table, &QTableWidget::currentCellChanged, this, [this](int row) { loadChoices(row); });
		connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
			if (item->row() == m_choicesRow && item->column() == KeyColumn)
				updateChoicesTitle();
		});

		m_error = new QLabel(this);
		m_error->setObjectName(QStringLiteral("blockParameters.error"));
		m_error->setWordWrap(true);
		setMessageStyle(m_error, MessageTone::Error);
		m_error->hide();
		layout->addWidget(m_error);

		QDialogButtonBox* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		box->setObjectName(QStringLiteral("blockParameters.buttons"));
		connect(box, &QDialogButtonBox::accepted, this, &BlockParametersDialog::accept);
		connect(box, &QDialogButtonBox::rejected, this, &BlockParametersDialog::reject);
		layout->addWidget(box);

		for (const ParameterDecl& decl : block.parameters)
		{
			m_declared[decl.key] = decl;
			addRow(decl, true);
		}
		loadChoices(m_table->currentRow());
		resize(900, 520);
	}

	void BlockParametersDialog::loadChoices(int row)
	{
		m_choicesRow = row >= 0 && row < m_table->rowCount() && m_table->item(row, KeyColumn) ? row : -1;
		m_loadingChoices = true;
		m_choices->setRowCount(0);
		if (m_choicesRow >= 0)
			for (const QVariant& entry : m_table->item(m_choicesRow, KeyColumn)->data(kChoicesRole).toList())
			{
				const QVariantMap choice = entry.toMap();
				const QVariantMap label = choice.value(QStringLiteral("label")).toMap();
				const int at = m_choices->rowCount();
				m_choices->insertRow(at);
				QTableWidgetItem* value = new QTableWidgetItem(choice.value(QStringLiteral("value")).toString());
				value->setData(kChoiceLabelRole, label);
				m_choices->setItem(at, ChoiceValueColumn, value);
				m_choices->setItem(at, ChoiceLabelEnColumn, new QTableWidgetItem(label.value(QStringLiteral("en")).toString()));
				m_choices->setItem(at, ChoiceLabelDeColumn, new QTableWidgetItem(label.value(QStringLiteral("de")).toString()));
			}
		m_loadingChoices = false;
		const bool enabled = m_choicesRow >= 0;
		m_choices->setEnabled(enabled);
		m_addChoice->setEnabled(enabled);
		m_removeChoice->setEnabled(enabled);
		updateChoicesTitle();
	}

	void BlockParametersDialog::saveChoices()
	{
		if (m_loadingChoices || m_choicesRow < 0 || m_choicesRow >= m_table->rowCount() || !m_table->item(m_choicesRow, KeyColumn))
			return;
		QVariantList choices;
		for (int row = 0; row < m_choices->rowCount(); ++row)
		{
			const auto cell = [this, row](int column) { return m_choices->item(row, column) ? m_choices->item(row, column)->text() : QString(); };
			QVariantMap label = m_choices->item(row, ChoiceValueColumn) ? m_choices->item(row, ChoiceValueColumn)->data(kChoiceLabelRole).toMap() : QVariantMap();
			for (const auto& [language, column] : { std::pair{ "en", int(ChoiceLabelEnColumn) }, std::pair{ "de", int(ChoiceLabelDeColumn) } })
			{
				if (cell(column).trimmed().isEmpty())
					label.remove(QLatin1String(language));
				else
					label.insert(QLatin1String(language), cell(column).trimmed());
			}
			choices.append(QVariantMap{ { QStringLiteral("value"), cell(ChoiceValueColumn) }, { QStringLiteral("label"), label } });
		}
		m_table->item(m_choicesRow, KeyColumn)->setData(kChoicesRole, choices);
	}

	void BlockParametersDialog::updateChoicesTitle()
	{
		const QTableWidgetItem* key = m_choicesRow >= 0 ? m_table->item(m_choicesRow, KeyColumn) : nullptr;
		m_choicesTitle->setText(key ? tr("Choices of %1 (suggested values):").arg(key->text().trimmed()) : tr("Choices: select a parameter."));
	}

	void BlockParametersDialog::addChoice()
	{
		if (m_choicesRow < 0)
			return;
		m_loadingChoices = true;
		const int row = m_choices->rowCount();
		m_choices->insertRow(row);
		for (int column = 0; column < ChoiceColumnCount; ++column)
			m_choices->setItem(row, column, new QTableWidgetItem());
		m_loadingChoices = false;
		saveChoices();
	}

	void BlockParametersDialog::addParameter()
	{
		ParameterDecl decl;
		decl.defaultValue = 0.0;
		decl.type = ParameterType::Number;
		addRow(decl, false);
	}

	void BlockParametersDialog::addRow(const ParameterDecl& decl, bool declared)
	{
		const int row = m_table->rowCount();
		m_table->insertRow(row);
		const auto text = [](const std::optional<double>& bound) { return bound ? numberText(*bound) : QString(); };
		// The labels as they are, not with the English fallback of localized().
		const auto label = [&decl](const char* language) {
			const auto found = decl.label.find(QLatin1String(language));
			return found == decl.label.end() ? QString() : found->second;
		};
		const QString texts[] = { decl.key, label("en"), label("de"), decl.unit, defaultText(decl.defaultValue), text(decl.minimum), text(decl.maximum) };
		for (int k = 0; k < int(std::size(kTextColumns)); ++k)
			m_table->setItem(row, kTextColumns[k], new QTableWidgetItem(texts[k]));
		m_table->item(row, KeyColumn)->setData(kOriginalKeyRole, declared ? decl.key : QString());
		QVariantList choices;
		for (const ParameterChoice& choice : decl.choices)
		{
			QVariantMap labels;
			for (const auto& [language, shown] : choice.label)
				labels.insert(language, shown);
			choices.append(QVariantMap{ { QStringLiteral("value"), defaultText(choice.value) }, { QStringLiteral("label"), labels } });
		}
		m_table->item(row, KeyColumn)->setData(kChoicesRole, choices);

		QComboBox* type = new QComboBox(m_table);
		type->setObjectName(QStringLiteral("blockParameters.type"));
		const std::pair<const char*, QString> types[] = {
			{ "number", tr("Number") }, { "integer", tr("Integer") }, { "boolean", tr("Boolean") }, { "choice", tr("Choice") }, { "text", tr("Text") }
		};
		for (const auto& [key, title] : types)
			type->addItem(title, QString::fromLatin1(key));
		type->setCurrentIndex(std::max(0, type->findData(typeKey(parameterType(decl)))));
		m_table->setCellWidget(row, TypeColumn, type);

		QComboBox* exposure = new QComboBox(m_table);
		exposure->setObjectName(QStringLiteral("blockParameters.exposure"));
		const std::pair<const char*, QString> exposures[] = { { "editable", tr("Editable") }, { "readOnly", tr("Read-only") }, { "hidden", tr("Hidden") } };
		for (const auto& [key, title] : exposures)
			exposure->addItem(title, QString::fromLatin1(key));
		exposure->setCurrentIndex(std::max(0, exposure->findData(exposureKey(decl.exposure))));
		m_table->setCellWidget(row, ExposureColumn, exposure);

		QTableWidgetItem* tunable = new QTableWidgetItem();
		tunable->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
		tunable->setCheckState(decl.tunable ? Qt::Checked : Qt::Unchecked);
		m_table->setItem(row, TunableColumn, tunable);
	}

	bool BlockParametersDialog::setChoice(int row, Column column, const QString& data)
	{
		QComboBox* combo = qobject_cast<QComboBox*>(m_table->cellWidget(row, column));
		const int index = combo ? combo->findData(data) : -1;
		if (index < 0)
			return false;
		combo->setCurrentIndex(index);
		return true;
	}

	void BlockParametersDialog::moveRow(int step)
	{
		const int from = m_table->currentRow();
		const int to = from + step;
		if (from < 0 || to < 0 || to >= m_table->rowCount())
			return;
		const auto read = [this](int row) {
			RowState state;
			for (const Column column : kTextColumns)
				state.texts.append(m_table->item(row, column) ? m_table->item(row, column)->text() : QString());
			state.originalKey = m_table->item(row, KeyColumn) ? m_table->item(row, KeyColumn)->data(kOriginalKeyRole).toString() : QString();
			state.choices = m_table->item(row, KeyColumn) ? m_table->item(row, KeyColumn)->data(kChoicesRole) : QVariant();
			state.type = qobject_cast<QComboBox*>(m_table->cellWidget(row, TypeColumn))->currentData().toString();
			state.exposure = qobject_cast<QComboBox*>(m_table->cellWidget(row, ExposureColumn))->currentData().toString();
			state.tunable = m_table->item(row, TunableColumn) && m_table->item(row, TunableColumn)->checkState() == Qt::Checked;
			return state;
		};
		const auto write = [this](int row, const RowState& state) {
			for (int k = 0; k < int(std::size(kTextColumns)); ++k)
				m_table->item(row, kTextColumns[k])->setText(state.texts.value(k));
			m_table->item(row, KeyColumn)->setData(kOriginalKeyRole, state.originalKey);
			m_table->item(row, KeyColumn)->setData(kChoicesRole, state.choices);
			setChoice(row, TypeColumn, state.type);
			setChoice(row, ExposureColumn, state.exposure);
			m_table->item(row, TunableColumn)->setCheckState(state.tunable ? Qt::Checked : Qt::Unchecked);
		};
		m_table->setCurrentItem(nullptr);	// commits an open cell editor first
		const RowState a = read(from);
		const RowState b = read(to);
		write(from, b);
		write(to, a);
		m_table->setCurrentCell(to, KeyColumn);
	}

	QVariantList BlockParametersDialog::parameters(QString* error) const
	{
		QVariantList records;
		const auto fail = [error](const QString& message) {
			if (error)
				*error = message;
			return QVariantList();
		};
		for (int row = 0; row < m_table->rowCount(); ++row)
		{
			const auto cell = [this, row](Column column) { return m_table->item(row, column) ? m_table->item(row, column)->text().trimmed() : QString(); };
			const QString key = cell(KeyColumn);
			if (key.isEmpty())
				continue;
			const QString type = qobject_cast<QComboBox*>(m_table->cellWidget(row, TypeColumn))->currentData().toString();
			const QString unit = cell(UnitColumn);
			QVariantMap record{ { QStringLiteral("key"), key },
								{ QStringLiteral("type"), type },
								{ QStringLiteral("unit"), unit },
								{ QStringLiteral("exposure"), qobject_cast<QComboBox*>(m_table->cellWidget(row, ExposureColumn))->currentData() },
								{ QStringLiteral("tunable"), m_table->item(row, TunableColumn)->checkState() == Qt::Checked } };

			// Labels: other languages of the loaded declaration stay.
			QVariantMap label;
			const auto declared = m_declared.find(m_table->item(row, KeyColumn)->data(kOriginalKeyRole).toString());
			if (declared != m_declared.end())
				for (const auto& [language, text] : declared->second.label)
					label.insert(language, text);
			for (const auto& [language, column] : { std::pair{ "en", LabelEnColumn }, std::pair{ "de", LabelDeColumn } })
			{
				if (cell(column).isEmpty())
					label.remove(QLatin1String(language));
				else
					label.insert(QLatin1String(language), cell(column));
			}
			record.insert(QStringLiteral("label"), label);

			const QString value = cell(DefaultColumn);
			if (type == QLatin1String("number") || type == QLatin1String("integer"))
			{
				if (value.startsWith(QLatin1Char('=')))
					record.insert(QStringLiteral("default"), value);
				else if (value.isEmpty())
					record.insert(QStringLiteral("default"), 0.0);
				else if (const std::optional<double> number = parseQuantity(value, unit))
					record.insert(QStringLiteral("default"), *number);
				else
					return fail(tr("%1: the default \"%2\" is not a number.").arg(key, value));
			}
			else if (type == QLatin1String("boolean"))
			{
				const QString lower = value.toLower();
				if (lower.isEmpty() || lower == QLatin1String("false") || lower == QLatin1String("0"))
					record.insert(QStringLiteral("default"), false);
				else if (lower == QLatin1String("true") || lower == QLatin1String("1"))
					record.insert(QStringLiteral("default"), true);
				else
					return fail(tr("%1: the default of a boolean is true or false.").arg(key));
			}
			else
				record.insert(QStringLiteral("default"), cell(DefaultColumn));

			for (const auto& [field, column] : { std::pair{ "min", MinimumColumn }, std::pair{ "max", MaximumColumn } })
			{
				const QString bound = cell(column);
				if (bound.isEmpty())
				{
					record.insert(QLatin1String(field), QVariant::fromValue(nullptr));
					continue;
				}
				const std::optional<double> number = parseQuantity(bound, unit);
				if (!number)
					return fail(tr("%1: the bound \"%2\" is not a number.").arg(key, bound));
				record.insert(QLatin1String(field), *number);
			}

			// Choices (T-097): read like the default; rows without a value are left out.
			QVariantList choices;
			for (const QVariant& entry : m_table->item(row, KeyColumn)->data(kChoicesRole).toList())
			{
				const QVariantMap choice = entry.toMap();
				const QString text = choice.value(QStringLiteral("value")).toString().trimmed();
				if (text.isEmpty())
					continue;
				QVariant choiceValue;
				if (type == QLatin1String("number") || type == QLatin1String("integer"))
				{
					const std::optional<double> number = parseQuantity(text, unit);
					if (!number)
						return fail(tr("%1: the choice \"%2\" is not a number.").arg(key, text));
					choiceValue = *number;
				}
				else if (type == QLatin1String("boolean"))
				{
					const QString lower = text.toLower();
					if (lower != QLatin1String("true") && lower != QLatin1String("false") && lower != QLatin1String("1") && lower != QLatin1String("0"))
						return fail(tr("%1: a choice of a boolean is true or false.").arg(key));
					choiceValue = lower == QLatin1String("true") || lower == QLatin1String("1");
				}
				else if (text.startsWith(QLatin1Char('=')))
					return fail(tr("%1: the choice \"%2\" is a formula; a choice is a value.").arg(key, text));
				else
					choiceValue = text;
				choices.append(QVariantMap{ { QStringLiteral("value"), choiceValue }, { QStringLiteral("label"), choice.value(QStringLiteral("label")).toMap() } });
			}
			record.insert(QStringLiteral("choices"), choices);
			records.append(record);
		}
		if (error)
			error->clear();
		return records;
	}

	void BlockParametersDialog::accept()
	{
		const int current = m_table->currentRow();
		m_choices->setCurrentItem(nullptr);	// commits open cell editors first
		m_table->setCurrentItem(nullptr);
		QString error;
		const QVariantList records = parameters(&error);
		CommandResult result;
		if (error.isEmpty())
			result = m_apply ? m_apply(records) : CommandResult();
		if (error.isEmpty() && result.ok)
		{
			QDialog::accept();
			return;
		}
		if (error.isEmpty())
			error = result.diagnostics.empty() ? tr("The parameters were not saved.") : MessagesPanel::messageText(result.diagnostics.front(), false);
		m_error->setText(error);
		m_error->show();
		if (current >= 0 && current < m_table->rowCount())
			m_table->setCurrentCell(current, KeyColumn);	// its choices again
	}

	void BlockParametersDialog::addCommand(ProjectSession& session, QWidget* window)
	{
		const QPointer<QWidget> parent(window);
		session.registry().add(
			{ QStringLiteral("dialog.blockParameters"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the parameter table of a block (default: the current one); OK runs block.setParameters (one undo step).")),
			  { { QStringLiteral("definition"), ArgumentInfo::Type::Text, false, QStringLiteral("block definition id or English name; default: the current block") } },
			  CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Parameters")), {}, QStringLiteral(":/icons/commands/dialog.blockParameters.svg") },
			[](const CommandContext& context) { return !context.project.root.isNull(); },
			[target = &session, parent](CommandContext& context, const QVariantMap& args) {
				const QString text = args.value(QStringLiteral("definition")).toString();
				const Definition* definition = args.contains(QStringLiteral("definition")) ? context.project.definition(QUuid::fromString(text))
																						   : context.project.definition(context.block);
				if (!definition)
					for (const auto& entry : context.project.definitions())
						if (localized(entry.second.name, QStringLiteral("en")) == text)
							definition = &entry.second;
				const QString shown = definition ? definition->id().toString(QUuid::WithoutBraces) : text;
				if (!definition)
					return refused(QStringLiteral("edit.unknownDefinition"), shown);
				if (definition->kind() != Definition::Kind::Block)
					return refused(QStringLiteral("edit.notBlock"), shown);
				if (definition->id() == context.project.root)
					return refused(QStringLiteral("edit.rootDefinition"), shown);
				if (parent)
					if (BlockParametersDialog* open = parent->findChild<BlockParametersDialog*>(QStringLiteral("dialog.blockParameters"), Qt::FindDirectChildrenOnly))
					{
						open->setObjectName(QString());	// until it is deleted, nothing finds it by name
						open->close();
					}
				BlockParametersDialog* dialog = new BlockParametersDialog(*definition, [target, shown](const QVariantList& parameters) {
					return target->run(QStringLiteral("block.setParameters"), { { "definition", shown }, { "parameters", parameters } });
				}, parent);
				dialog->setAttribute(Qt::WA_DeleteOnClose);
				dialog->open();
				return CommandResult();
			});
	}
}

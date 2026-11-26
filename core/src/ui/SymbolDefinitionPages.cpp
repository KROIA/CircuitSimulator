// @file SymbolDefinitionPages.cpp
// @brief The symbol editor's Parameters, Actions and Info pages, and addSymbolPages.
#include "ui/SymbolDefinitionPages.h"
#include "edit/PartOperations.h"
#include "model/Quantity.h"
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
#include <QKeySequence>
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
		m_table = newTable(this, name + QStringLiteral(".table"), { tr("Key"), tr("Label"), tr("Default"), tr("Unit"), tr("Exposure"), tr("Tunable") });
		m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		m_table->horizontalHeaderItem(TunableColumn)->setToolTip(tr("A tunable parameter can be changed in Properties while the simulation runs."));
		connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
			if (m_loading || !item || item->column() != TunableColumn || !m_table->item(item->row(), KeyColumn))
				return;
			if (!setTunable(m_table->item(item->row(), KeyColumn)->text(), item->checkState() == Qt::Checked))
				refresh();
		});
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

	bool SymbolParametersPage::setTunable(const QString& key, bool tunable)
	{
		const Definition* part = m_editor.part();
		const ParameterDecl* decl = part ? part->parameter(key) : nullptr;
		if (!decl || !m_editor.editable() || decl->tunable == tunable)
			return false;
		// Declared keys keep the fields not given (definition.setParameters).
		QVariantList records;
		for (const ParameterDecl& each : part->parameters)
		{
			QVariantMap record{ { QStringLiteral("key"), each.key } };
			if (each.key == key)
				record.insert(QStringLiteral("tunable"), tunable);
			records.append(record);
		}
		const bool ok =
			m_editor.hub().run(QStringLiteral("definition.setParameters"), { { QStringLiteral("definition"), idOf(m_editor) }, { QStringLiteral("parameters"), records } }).ok;
		refresh();
		return ok;
	}

	void SymbolParametersPage::refresh()
	{
		m_loading = true;
		const Definition* part = m_editor.part();
		const std::vector<ParameterDecl> parameters = part ? part->parameters : std::vector<ParameterDecl>();
		const bool editing = part && m_editor.editable();
		m_table->setRowCount(int(parameters.size()));
		for (int row = 0; row < int(parameters.size()); ++row)
		{
			const ParameterDecl& decl = parameters[std::size_t(row)];
			const QString cells[] = { decl.key, localized(decl.label, uiLanguage()), parameterValueText(decl.defaultValue), decl.unit, exposureName(decl.exposure) };
			// Cells are updated in place, so no item goes while its own itemChanged runs (the tunable check box).
			for (int column = 0; column < TunableColumn; ++column)
				if (QTableWidgetItem* item = m_table->item(row, column))
					item->setText(cells[column]);
				else
					m_table->setItem(row, column, fixedItem(cells[column]));
			QTableWidgetItem* tunable = m_table->item(row, TunableColumn);
			if (!tunable)
			{
				tunable = new QTableWidgetItem;
				m_table->setItem(row, TunableColumn, tunable);
			}
			tunable->setFlags(editing ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable : Qt::ItemIsSelectable);
			tunable->setCheckState(decl.tunable ? Qt::Checked : Qt::Unchecked);
		}
		m_loading = false;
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
		m_table->setToolTip(tr("Default binding: sources separated by commas, e.g. \"mouse\", \"mouse toggle\", \"key F5\", \"device\". "
							   "For an analog action \"mouse\" is the mouse wheel and \"key Up Down\" a key pair."));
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

		// The analog range and key pair of the current action (T-192).
		m_analog = new QWidget(this);
		m_analog->setObjectName(name + QStringLiteral(".analog"));
		QVBoxLayout* analogLayout = new QVBoxLayout(m_analog);
		analogLayout->setContentsMargins(0, 0, 0, 0);
		m_analogTitle = new QLabel(m_analog);
		m_analogTitle->setObjectName(name + QStringLiteral(".analog.title"));
		m_analogTitle->setWordWrap(true);
		analogLayout->addWidget(m_analogTitle);
		QFormLayout* analogForm = new QFormLayout;
		const auto field = [this, &name, analogForm](const QString& suffix, const QString& label, const QString& tip) {
			QLineEdit* edit = new QLineEdit(m_analog);
			edit->setObjectName(name + QLatin1Char('.') + suffix);
			edit->setToolTip(tip);
			connect(edit, &QLineEdit::editingFinished, this, [this]() {
				if (!m_loading)
					commitAnalog();
			});
			analogForm->addRow(label, edit);
			return edit;
		};
		m_minimum = field(QStringLiteral("min"), tr("Minimum"), tr("The lowest value; SI prefixes such as 4.7k are accepted. Empty: 0."));
		m_maximum = field(QStringLiteral("max"), tr("Maximum"), tr("The highest value; it must be above the minimum. Empty: 1 (or the minimum)."));
		m_step = field(QStringLiteral("step"), tr("Step"), tr("The change of one wheel notch or key press, above 0 and at most the range. Empty: a hundredth of the range."));
		m_unit = field(QStringLiteral("unit"), tr("Unit"), tr("The unit shown with the value, e.g. % or V."));
		m_keyUp = field(QStringLiteral("keyUp"), tr("Key up"), tr("The key that raises the value by one step, e.g. Up or PgUp; saved once both keys are set."));
		m_keyDown = field(QStringLiteral("keyDown"), tr("Key down"), tr("The key that lowers the value by one step, e.g. Down or PgDown; clear both keys to remove the pair."));
		analogLayout->addLayout(analogForm);
		layout->addWidget(m_analog);
		connect(m_table, &QTableWidget::currentCellChanged, this, [this]() {
			if (!m_loading)
				refreshAnalog();
		});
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
				sources.append(QStringLiteral("key ") + source.key + (source.keyDown.isEmpty() ? QString() : QLatin1Char(' ') + source.keyDown) + mode);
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
			// "key Up Down": the second key of a pair (analog actions).
			const auto isMode = [](const QString& word) { return word.compare(QLatin1String("toggle"), Qt::CaseInsensitive) == 0 || word.compare(QLatin1String("hold"), Qt::CaseInsensitive) == 0; };
			if (source.kind == ActionSource::Kind::Key && !words.isEmpty() && !isMode(words.front()))
				source.keyDown = words.takeFirst();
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
				if (source.kind == ActionSource::Kind::Key && !source.keyDown.isEmpty())
					record.insert(QStringLiteral("keyDown"), source.keyDown);
				sources.append(record);
			}
			QVariantMap record{ { QStringLiteral("key"), decl.key },
								{ QStringLiteral("label"), localizedVariant(decl.label) },
								{ QStringLiteral("required"), decl.required },
								{ QStringLiteral("exposure"), exposureKey(decl.exposure) },
								{ QStringLiteral("default"), sources } };
			// Only a changed range is sent, so it is checked only when this edit touches it.
			const auto stored = std::find_if(part->actions.begin(), part->actions.end(), [&decl](const ActionDecl& a) { return a.key == decl.key; });
			const auto number = [](const std::optional<double>& value) { return value ? QVariant(*value) : QVariant::fromValue(nullptr); };
			if (stored == part->actions.end() || stored->minimum != decl.minimum || stored->maximum != decl.maximum || stored->step != decl.step)
			{
				record.insert(QStringLiteral("min"), number(decl.minimum));
				record.insert(QStringLiteral("max"), number(decl.maximum));
				record.insert(QStringLiteral("step"), number(decl.step));
			}
			if (stored == part->actions.end() || stored->unit != decl.unit)
				record.insert(QStringLiteral("unit"), decl.unit);
			records.append(record);
		}
		const auto sameSources = [](const ActionBinding& a, const ActionBinding& b) {
			return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const ActionSource& x, const ActionSource& y) {
					   return x.kind == y.kind && x.key == y.key && x.keyDown == y.keyDown && (x.kind == ActionSource::Kind::Device || x.mode == y.mode);
				   });
		};
		const bool same = actions.size() == part->actions.size()
			&& std::equal(actions.begin(), actions.end(), part->actions.begin(), [&sameSources](const ActionDecl& a, const ActionDecl& b) {
				   return a.key == b.key && a.label == b.label && a.required == b.required && a.exposure == b.exposure && sameSources(a.defaultBinding, b.defaultBinding)
					   && a.minimum == b.minimum && a.maximum == b.maximum && a.step == b.step && a.unit == b.unit;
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
		refreshAnalog();
	}

	int SymbolActionsPage::analogRow() const
	{
		const Definition* part = m_editor.part();
		if (!part || part->actions.empty())
			return -1;
		const int current = m_table->currentRow();
		if (current >= 0 && current < int(part->actions.size()))
			return current;
		const auto analog = std::find_if(part->actions.begin(), part->actions.end(), [](const ActionDecl& decl) { return decl.type == ActionType::Analog; });
		return analog != part->actions.end() ? int(analog - part->actions.begin()) : 0;
	}

	void SymbolActionsPage::refreshAnalog()
	{
		m_loading = true;
		const Definition* part = m_editor.part();
		const int row = analogRow();
		const ActionDecl* decl = row >= 0 ? &part->actions[std::size_t(row)] : nullptr;
		const bool analog = decl && decl->type == ActionType::Analog;
		const auto number = [](const std::optional<double>& value) { return value ? QString::number(*value, 'g', 12) : QString(); };
		const auto pair = decl ? std::find_if(decl->defaultBinding.begin(), decl->defaultBinding.end(), [](const ActionSource& s) { return s.kind == ActionSource::Kind::Key; })
							   : ActionBinding::const_iterator();
		const bool paired = decl && pair != decl->defaultBinding.end();
		if (!decl)
			m_analogTitle->setText(tr("Analog range: the part has no actions."));
		else if (analog)
			m_analogTitle->setText(tr("Analog range of %1: the mouse wheel or the key pair changes it by one step.").arg(decl->key));
		else
			m_analogTitle->setText(tr("%1 is an on/off action; range, step, unit and key pair apply to analog actions.").arg(decl->key));
		m_minimum->setText(analog ? number(decl->minimum) : QString());
		m_maximum->setText(analog ? number(decl->maximum) : QString());
		m_step->setText(analog ? number(decl->step) : QString());
		m_unit->setText(analog ? decl->unit : QString());
		m_keyUp->setText(analog && paired ? pair->key : QString());
		m_keyDown->setText(analog && paired ? pair->keyDown : QString());
		const bool enabled = analog && m_editor.editable();
		for (QLineEdit* edit : { m_minimum, m_maximum, m_step, m_unit, m_keyUp, m_keyDown })
			edit->setEnabled(enabled);
		m_loading = false;
	}

	void SymbolActionsPage::commitAnalog()
	{
		const Definition* part = m_editor.part();
		const int row = analogRow();
		if (!part || row < 0 || part->actions[std::size_t(row)].type != ActionType::Analog)
			return;
		std::vector<ActionDecl> actions = part->actions;
		ActionDecl& decl = actions[std::size_t(row)];
		bool readable = true;
		const auto read = [&readable](const QLineEdit* edit, std::optional<double>& target) {
			const QString text = edit->text().trimmed();
			if (text.isEmpty())
				target.reset();
			else if (const std::optional<double> value = parseQuantity(text))
				target = *value;
			else
				readable = false;
		};
		read(m_minimum, decl.minimum);
		read(m_maximum, decl.maximum);
		read(m_step, decl.step);
		decl.unit = m_unit->text().trimmed();
		// The key pair: set once both keys are given, removed when both are cleared; one key alone waits for the other.
		// Key texts in the portable form the Properties panel stores ("pgup" -> "PgUp"); one that does not read is refused.
		const auto keyText = [](const QLineEdit* edit) {
			const QString text = edit->text().trimmed();
			return text.isEmpty() ? QString() : QKeySequence::fromString(text, QKeySequence::PortableText).toString(QKeySequence::PortableText);
		};
		const QString up = keyText(m_keyUp);
		const QString down = keyText(m_keyDown);
		readable = readable && up.isEmpty() == m_keyUp->text().trimmed().isEmpty() && down.isEmpty() == m_keyDown->text().trimmed().isEmpty();
		const auto pair = std::find_if(decl.defaultBinding.begin(), decl.defaultBinding.end(), [](const ActionSource& s) { return s.kind == ActionSource::Kind::Key; });
		if (up.isEmpty() && down.isEmpty())
		{
			if (pair != decl.defaultBinding.end())
				decl.defaultBinding.erase(pair);
		}
		else if (!up.isEmpty() && !down.isEmpty())
		{
			if (pair != decl.defaultBinding.end())
			{
				pair->key = up;
				pair->keyDown = down;
			}
			else
			{
				ActionSource source;
				source.kind = ActionSource::Kind::Key;
				source.key = up;
				source.keyDown = down;
				decl.defaultBinding.push_back(source);
			}
		}
		if (!readable)
		{
			refreshAnalog();	// the stored values again
			return;
		}
		setActions(actions);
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

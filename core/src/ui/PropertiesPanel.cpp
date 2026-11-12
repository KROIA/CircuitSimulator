// @file PropertiesPanel.cpp
// @brief PropertiesPanel: the form of the selected element, its edits through commands and the live values.
#include "ui/PropertiesPanel.h"
#include "ui/MessagesPanel.h"
#include "model/Quantity.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kChipColumns = 4;

		QString language()
		{
			return QLocale().name().section(QLatin1Char('_'), 0, 0);
		}

		// A number in the UI locale without group separators (parseQuantity reads it back), with the unit.
		QString quantityText(double value, const QString& unit)
		{
			QLocale locale;
			locale.setNumberOptions(QLocale::OmitGroupSeparator);
			const QString number = locale.toString(value, 'g', 6);
			return unit.isEmpty() ? number : number + QLatin1Char(' ') + unit;
		}

		QString valueLabel(const ParameterValue& value, const QString& unit)
		{
			if (const double* number = std::get_if<double>(&value))
				return quantityText(*number, unit);
			return valueText(value);
		}

		QVariant toVariant(const ParameterValue& value)
		{
			return std::visit([](const auto& v) { return QVariant::fromValue(v); }, value);
		}

		ParameterValue valueOf(const Instance& instance, const ParameterDecl& parameter)
		{
			const auto it = instance.parameters.find(parameter.key);
			return parameter.exposure == Exposure::Editable && it != instance.parameters.end() ? it->second : parameter.defaultValue;
		}

		// A part without a tag letter that drives nothing and has an action following its device (02 section 5).
		bool isFollower(const Definition& definition)
		{
			if (definition.kind() != Definition::Kind::Part || !definition.tagLetter.isEmpty() || !definition.drives.isEmpty())
				return false;
			return std::any_of(definition.actions.begin(), definition.actions.end(), [](const ActionDecl& action) {
				return std::any_of(action.defaultBinding.begin(), action.defaultBinding.end(),
								   [](const ActionSource& source) { return source.kind == ActionSource::Kind::Device; });
			});
		}

		std::vector<const Instance*> instancesOf(const Definition& block, Id device)
		{
			std::vector<const Instance*> found;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.device() == device)
						found.push_back(&instance);
			return found;
		}

		QLabel* sectionLabel(const QString& text, QWidget* parent)
		{
			QLabel* label = new QLabel(text, parent);
			QFont font = label->font();
			font.setBold(true);
			label->setFont(font);
			return label;
		}
	}

	struct PropertiesPanel::Live
	{
		struct Entry
		{
			SignalRef ref;
			QPointer<QLabel> label;
			bool potential = false;
		};

		std::shared_ptr<const RuntimeModel> model;
		std::vector<Entry> entries;
	};

	PropertiesPanel::PropertiesPanel(ProjectSession& session, QWidget* parent)
		: QWidget(parent)
		, m_session(session)
	{
		setObjectName("properties");
		QVBoxLayout* layout = new QVBoxLayout(this);
		m_title = sectionLabel(QString(), this);
		m_title->setObjectName("properties.title");
		m_title->setWordWrap(true);
		m_message = new QLabel(this);
		m_message->setObjectName("properties.message");
		m_message->setWordWrap(true);
		m_message->setStyleSheet(QStringLiteral("color: #d04040;"));
		m_message->hide();
		m_scroll = new QScrollArea(this);
		m_scroll->setWidgetResizable(true);
		m_scroll->setFrameShape(QFrame::NoFrame);
		layout->addWidget(m_title);
		layout->addWidget(m_message);
		layout->addWidget(m_scroll, 1);

		connect(&m_session, &ProjectSession::selectionChanged, this, [this]() {
			refuse(QString());
			scheduleRebuild();
		});
		connect(&m_session, &ProjectSession::documentChanged, this, [this]() { scheduleRebuild(); });
		connect(&m_session, &ProjectSession::modeChanged, this, [this](bool simulating) {
			if (!simulating)
				m_frame.reset();
			scheduleRebuild();
		});
		connect(&m_session, &ProjectSession::framePublished, this, [this](const std::shared_ptr<const Frame>& frame) { setFrame(frame); });
		rebuild();
	}

	PropertiesPanel::~PropertiesPanel() = default;

	void PropertiesPanel::scheduleRebuild()
	{
		if (m_rebuildPending)
			return;
		m_rebuildPending = true;
		QMetaObject::invokeMethod(this, [this]() {
			if (m_rebuildPending)
				rebuild();
		}, Qt::QueuedConnection);
	}

	void PropertiesPanel::rebuild()
	{
		m_rebuildPending = false;
		// The old form goes later: a rebuild may run from one of its signals. Its signals are blocked, so losing
		// the focus does not commit again.
		QString focused;
		if (QWidget* old = m_scroll->widget())
		{
			// The focused field (an editable combo's line edit has no name: its combo) gets the focus back.
			QWidget* focus = QApplication::focusWidget();
			if (focus && old->isAncestorOf(focus))
				focused = focus->objectName().isEmpty() && focus->parentWidget() ? focus->parentWidget()->objectName() : focus->objectName();
			// Until it is deleted, nothing finds the old form by name.
			for (QWidget* child : old->findChildren<QWidget*>())
			{
				child->blockSignals(true);
				child->setObjectName(QString());
			}
			m_scroll->takeWidget();
			old->setParent(this);	// hidden; goes with the panel at the latest
			old->hide();
			old->deleteLater();
		}
		m_editors.clear();
		m_tagField.clear();
		m_live.reset();
		m_liveWaitsForFrame = false;

		QWidget* content = new QWidget();
		QFormLayout* form = new QFormLayout(content);
		form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
		build(form);
		m_scroll->setWidget(content);

		const bool simulating = m_session.context().simulating();
		for (const QPointer<QWidget>& editor : m_editors)
			if (editor)
				editor->setEnabled(!simulating);
		if (!focused.isEmpty())
			if (QWidget* again = content->findChild<QWidget*>(focused); again && again->isEnabled())
				again->setFocus(Qt::OtherFocusReason);
		updateLive();
	}

	bool PropertiesPanel::focusTag()
	{
		if (m_rebuildPending)
			rebuild();
		if (!m_tagField || !m_tagField->isEnabled())
			return false;
		m_tagField->setFocus(Qt::OtherFocusReason);
		if (QLineEdit* line = qobject_cast<QLineEdit*>(m_tagField.data()))
			line->selectAll();
		return true;
	}

	void PropertiesPanel::build(QFormLayout* form)
	{
		const CommandContext& context = m_session.context();
		const Definition* block = context.project.definition(context.block);
		if (!block)
		{
			m_title->setText(tr("No project open"));
			return;
		}
		const std::vector<Id>& selection = context.selection;
		if (selection.empty())
		{
			buildNothingSelected(form);
			return;
		}
		if (selection.size() > 1)
		{
			m_title->setText(tr("%n element(s) selected", nullptr, int(selection.size())));
			return;
		}
		if (const Instance* instance = block->instance(selection.front()))
			buildInstance(form, *block, *instance);
		else if (block->wire(selection.front()))
			m_title->setText(tr("Wire"));
		else
			buildNothingSelected(form);
	}

	void PropertiesPanel::buildNothingSelected(QFormLayout* form)
	{
		const CommandContext& context = m_session.context();
		m_title->setText(tr("Sheet"));
		QWidget* parent = form->parentWidget();

		const Definition* block = context.project.definition(context.block);
		const Sheet* sheet = block ? block->sheet(context.sheet) : nullptr;
		QLineEdit* name = new QLineEdit(sheet ? sheet->name : QString(), parent);
		name->setObjectName("properties.sheet.name");
		name->setReadOnly(true);
		form->addRow(tr("Name"), name);

		form->addRow(sectionLabel(tr("Project"), parent));
		const std::pair<const char*, QString> fields[] = { { "title", tr("Title") }, { "author", tr("Author") } };
		for (const auto& [key, label] : fields)
		{
			const QString argument = QString::fromLatin1(key);
			const ProjectProperties& properties = context.project.properties;
			QLineEdit* field = new QLineEdit(argument == QLatin1String("title") ? properties.title : properties.author, parent);
			field->setObjectName(QStringLiteral("properties.project.") + argument);
			connect(field, &QLineEdit::editingFinished, this, [this, field, argument]() {
				const ProjectProperties& now = m_session.context().project.properties;
				if (field->text() != (argument == QLatin1String("title") ? now.title : now.author))
					edit(QStringLiteral("project.setProperties"), { { argument, field->text() } });
			});
			form->addRow(label, field);
			addEditor(field);
		}
	}

	void PropertiesPanel::buildInstance(QFormLayout* form, const Definition& block, const Instance& instance)
	{
		const Project& project = m_session.context().project;
		const Definition* definition = project.definition(instance.definition);
		const QString lang = language();
		const Device* device = block.device(instance.device());
		QString heading = definition ? localized(definition->name, lang) : tr("Missing part");
		if (device)
			heading = device->tag + QStringLiteral(" - ") + heading;
		m_title->setText(heading);
		if (!definition)
			return;
		QWidget* parent = form->parentWidget();
		const Id id = instance.id();
		const bool follower = isFollower(*definition);

		if (follower)
		{
			// Devices that something drives (a coil, a pushbutton), sorted by tag; the current one in any case.
			std::vector<const Device*> devices;
			for (const Device& candidate : block.devices())
			{
				const std::vector<const Instance*> bound = instancesOf(block, candidate.id());
				const bool driven = std::any_of(bound.begin(), bound.end(), [&project](const Instance* other) {
					const Definition* part = project.definition(other->definition);
					return part && !part->drives.isEmpty();
				});
				if (driven || candidate.id() == instance.device())
					devices.push_back(&candidate);
			}
			std::sort(devices.begin(), devices.end(), [](const Device* a, const Device* b) { return a->tag.compare(b->tag, Qt::CaseInsensitive) < 0; });
			QComboBox* combo = new QComboBox(parent);
			combo->setObjectName("properties.boundTo");
			combo->addItem(tr("(unbound)"), qulonglong(0));
			for (const Device* candidate : devices)
				combo->addItem(candidate->tag, qulonglong(candidate->id()));
			combo->setCurrentIndex(std::max(0, combo->findData(qulonglong(instance.device()))));
			connect(combo, &QComboBox::currentIndexChanged, this, [this, combo, id]() {
				edit(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(id) }, { "device", combo->currentData() } });
			});
			form->addRow(tr("Bound to"), combo);
			addEditor(combo);
			m_tagField = combo;
		}
		else if (device)
		{
			QLineEdit* tag = new QLineEdit(device->tag, parent);
			tag->setObjectName("properties.tag");
			const Id deviceId = device->id();
			connect(tag, &QLineEdit::editingFinished, this, [this, tag, deviceId]() {
				const Definition* now = m_session.context().project.definition(m_session.context().block);
				const Device* current = now ? now->device(deviceId) : nullptr;
				if (current && tag->text() != current->tag)
					edit(QStringLiteral("edit.setTag"), { { "device", qulonglong(deviceId) }, { "tag", tag->text() } });
			});
			form->addRow(tr("Tag"), tag);
			addEditor(tag);
			m_tagField = tag;
		}

		bool header = false;
		for (const ParameterDecl& parameter : definition->parameters)
		{
			if (parameter.exposure == Exposure::Hidden)
				continue;
			if (!header)
				form->addRow(sectionLabel(tr("Parameters"), parent));
			header = true;
			addParameterRow(form, instance, parameter, lang);
		}

		if (!definition->pins().empty())
		{
			form->addRow(sectionLabel(tr("Terminals"), parent));
			for (const PinDecl& pin : definition->pins())
			{
				const PinRef ref{ id, pin.id() };
				QLineEdit* terminal = new QLineEdit(block.terminal(project, ref), parent);
				terminal->setObjectName(QStringLiteral("properties.terminal.") + pin.name);
				terminal->setPlaceholderText(tr("none"));
				terminal->setToolTip(instance.terminalOverrides().count(pin.id()) ? tr("Set by hand; clear the field for the automatic designation")
																				  : tr("Automatic designation"));
				connect(terminal, &QLineEdit::editingFinished, this, [this, terminal, ref]() {
					const Definition* now = m_session.context().project.definition(m_session.context().block);
					const QString text = terminal->text().trimmed();
					if (now && text != now->terminal(m_session.context().project, ref))
						edit(QStringLiteral("edit.setTerminal"),
											  { { "instance", qulonglong(ref.instance) }, { "pin", qulonglong(ref.pin) }, { "designation", text } });
				});
				form->addRow(pin.name, terminal);
				addEditor(terminal);
			}
		}

		if (!follower && device)
		{
			std::vector<const Instance*> linked = instancesOf(block, device->id());
			linked.erase(std::remove(linked.begin(), linked.end(), &instance), linked.end());
			QWidget* chips = new QWidget(parent);
			QGridLayout* grid = new QGridLayout(chips);
			grid->setContentsMargins(0, 0, 0, 0);
			int index = 0;
			for (const Instance* other : linked)
			{
				QStringList terminals;
				if (const Definition* part = project.definition(other->definition))
					for (const PinDecl& pin : part->pins())
						if (const QString text = block.terminal(project, { other->id(), pin.id() }); !text.isEmpty())
							terminals.append(text);
				QPushButton* chip = new QPushButton(terminals.isEmpty() ? QStringLiteral("#%1").arg(other->id()) : terminals.join(QLatin1Char('-')), chips);
				chip->setObjectName(QStringLiteral("properties.linked.%1").arg(other->id()));
				if (const Definition* part = project.definition(other->definition))
					chip->setToolTip(localized(part->name, lang));
				const Id otherId = other->id();
				connect(chip, &QPushButton::clicked, this, [this, otherId]() { m_session.setSelection({ otherId }); });
				grid->addWidget(chip, index / kChipColumns, index % kChipColumns);
				++index;
			}
			if (linked.empty())
				grid->addWidget(new QLabel(tr("none yet"), chips), 0, 0);
			form->addRow(tr("Linked (%1)").arg(int(linked.size())), chips);
		}

		if (m_session.context().simulating())
			buildLive(form, block, instance);
	}

	void PropertiesPanel::addParameterRow(QFormLayout* form, const Instance& instance, const ParameterDecl& parameter, const QString& lang)
	{
		QWidget* parent = form->parentWidget();
		const QString name = QStringLiteral("properties.parameter.") + parameter.key;
		const ParameterValue value = valueOf(instance, parameter);
		const Id id = instance.id();
		const QString key = parameter.key;
		QWidget* editor = nullptr;

		if (const bool* on = std::get_if<bool>(&value))
		{
			QCheckBox* box = new QCheckBox(parent);
			box->setChecked(*on);
			connect(box, &QCheckBox::toggled, this, [this, id, key](bool checked) { commitParameter(id, key, checked); });
			editor = box;
		}
		else if (!parameter.choices.empty())
		{
			const bool number = std::holds_alternative<double>(value);
			QComboBox* combo = new QComboBox(parent);
			for (const ParameterChoice& choice : parameter.choices)
			{
				const QString label = localized(choice.label, lang);
				combo->addItem(label.isEmpty() ? valueLabel(choice.value, parameter.unit) : label, toVariant(choice.value));
			}
			int current = -1;
			for (int i = 0; i < int(parameter.choices.size()); ++i)
				if (parameter.choices[size_t(i)].value == value)
					current = i;
			if (number)
			{
				// Suggested values; any other number may be typed.
				combo->setEditable(true);
				combo->setInsertPolicy(QComboBox::NoInsert);
				combo->setCompleter(nullptr);
				combo->setCurrentIndex(current);
				combo->setEditText(valueLabel(value, parameter.unit));
				const ParameterDecl decl = parameter;
				connect(combo->lineEdit(), &QLineEdit::editingFinished, this, [this, combo, id, decl]() { commitNumber(id, decl, combo->currentText()); });
			}
			else
			{
				if (current < 0)
				{
					combo->addItem(valueLabel(value, parameter.unit), toVariant(value));
					current = combo->count() - 1;
				}
				combo->setCurrentIndex(current);
			}
			connect(combo, &QComboBox::currentIndexChanged, this, [this, combo, id, key](int index) {
				if (index >= 0)
					commitParameter(id, key, combo->itemData(index));
			});
			editor = combo;
		}
		else
		{
			QLineEdit* line = new QLineEdit(valueLabel(value, parameter.unit), parent);
			const ParameterDecl decl = parameter;
			connect(line, &QLineEdit::editingFinished, this, [this, line, id, decl]() {
				if (std::holds_alternative<double>(decl.defaultValue))
					commitNumber(id, decl, line->text());
				else
					commitParameter(id, decl.key, line->text());
			});
			editor = line;
		}

		editor->setObjectName(name);
		if (parameter.exposure == Exposure::Editable)
			addEditor(editor);
		else
		{
			editor->setEnabled(false);
			editor->setToolTip(tr("Fixed by the part"));
		}
		const QString label = localized(parameter.label, lang);
		form->addRow(label.isEmpty() ? parameter.key : label, editor);
	}

	void PropertiesPanel::buildLive(QFormLayout* form, const Definition& block, const Instance& instance)
	{
		const Project& project = m_session.context().project;
		const Definition* definition = project.definition(instance.definition);
		std::shared_ptr<const Frame> frame = m_frame;
		if (!frame && m_session.context().runner)
			frame = m_session.context().runner->frame();
		// The view shows the root block; deeper blocks come with M3.
		if (!definition || m_session.context().block != project.root)
			return;
		if (!frame || !frame->model)
		{
			m_liveWaitsForFrame = true;
			return;
		}
		QWidget* parent = form->parentWidget();
		m_live = std::make_unique<Live>();
		m_live->model = frame->model;
		form->addRow(sectionLabel(tr("Live values"), parent));
		const auto addEntry = [&](const SignalRef& ref, const QString& name, const QString& label, bool potential) {
			QLabel* value = new QLabel(parent);
			value->setObjectName(name);
			form->addRow(label, value);
			m_live->entries.push_back({ ref, value, potential });
		};
		if (const QStringList* signalNames = behaviourSignals(definition->behaviour))
			for (const QString& signal : *signalNames)
			{
				SignalRef ref;
				ref.kind = SignalRef::Kind::Signal;
				ref.instance = instance.id();
				ref.name = signal;
				addEntry(ref, QStringLiteral("properties.live.") + signal, signal, false);
			}
		for (const PinDecl& pin : definition->pins())
		{
			SignalRef ref;
			ref.kind = SignalRef::Kind::Potential;
			ref.instance = instance.id();
			ref.pin = pin.id();
			const QString terminal = block.terminal(project, { instance.id(), pin.id() });
			addEntry(ref, QStringLiteral("properties.live.pin.") + pin.name, tr("U %1").arg(terminal.isEmpty() ? pin.name : terminal), true);
		}
	}

	void PropertiesPanel::updateLive()
	{
		if (!m_live || !m_frame || m_frame->model != m_live->model)
			return;
		for (const Live::Entry& entry : m_live->entries)
		{
			if (!entry.label)
				continue;
			const std::optional<SignalValue> value = m_frame->value(entry.ref);
			const QString text = !value ? QStringLiteral("-") : entry.potential ? valueText(*value) + QStringLiteral(" V") : valueText(*value);
			if (entry.label->text() != text)
				entry.label->setText(text);
		}
	}

	void PropertiesPanel::setFrame(const std::shared_ptr<const Frame>& frame)
	{
		m_frame = frame;
		if (!frame)
			return;
		if (m_live && frame->model == m_live->model)
			updateLive();
		else if (m_live || m_liveWaitsForFrame)
			scheduleRebuild();	// a new run, or the live section was built before the first frame
	}

	bool PropertiesPanel::edit(const QString& id, const QVariantMap& arguments)
	{
		const CommandResult result = m_session.run(id, arguments);
		if (result.ok)
		{
			refuse(QString());
			return true;
		}
		refuse(messageOf(result));
		scheduleRebuild();	// the fields return to the model's values
		return false;
	}

	void PropertiesPanel::refuse(const QString& message)
	{
		m_message->setText(message);
		m_message->setVisible(!message.isEmpty());
	}

	QString PropertiesPanel::messageOf(const CommandResult& result) const
	{
		if (result.diagnostics.empty())
			return tr("The change was refused.");
		const Diagnostic& diagnostic = result.diagnostics.front();
		if (diagnostic.code == QLatin1String("command.disabled"))
			return tr("This change is not possible now (stop the simulation first).");
		return MessagesPanel::messageText(diagnostic);	// the shared code -> message table
	}

	void PropertiesPanel::commitNumber(Id instance, const ParameterDecl& parameter, const QString& text)
	{
		const std::optional<double> number = parseQuantity(text, parameter.unit);
		if (!number)
		{
			refuse(parameter.unit.isEmpty() ? tr("\"%1\" is not a number.").arg(text) : tr("\"%1\" is not a value in %2.").arg(text, parameter.unit));
			scheduleRebuild();
			return;
		}
		if ((parameter.minimum && *number < *parameter.minimum) || (parameter.maximum && *number > *parameter.maximum))
		{
			const QString low = parameter.minimum ? quantityText(*parameter.minimum, parameter.unit) : QString();
			const QString high = parameter.maximum ? quantityText(*parameter.maximum, parameter.unit) : QString();
			refuse(!parameter.maximum ? tr("The value must be at least %1.").arg(low)
				   : !parameter.minimum ? tr("The value must be at most %1.").arg(high)
										: tr("The value must be between %1 and %2.").arg(low, high));
			scheduleRebuild();
			return;
		}
		commitParameter(instance, parameter.key, *number);
	}

	void PropertiesPanel::commitParameter(Id instance, const QString& key, const QVariant& value)
	{
		const CommandContext& context = m_session.context();
		const Definition* block = context.project.definition(context.block);
		const Instance* current = block ? block->instance(instance) : nullptr;
		const Definition* definition = current ? context.project.definition(current->definition) : nullptr;
		const ParameterDecl* parameter = definition ? definition->parameter(key) : nullptr;
		const std::optional<SignalValue> wanted = toSignalValue(value);
		if (!parameter || !wanted)
			return;
		// Unchanged: no command. No rebuild either: an editable combo's line edit also finishes when its popup opens.
		if (valueOf(*current, *parameter) == *wanted)
			return;
		edit(QStringLiteral("edit.setParameter"), { { "instance", qulonglong(instance) }, { "key", key }, { "value", value } });
	}

	void PropertiesPanel::addEditor(QWidget* editor)
	{
		m_editors.emplace_back(editor);
	}
}

// @file PropertiesPanel.cpp
// @brief PropertiesPanel: the form of the selected element (or the shared fields of several), its edits through
// commands and the live values.
#include "ui/PropertiesPanel.h"
#include "ui/AppSettingsStore.h"
#include "ui/AppTheme.h"
#include "ui/MessagesPanel.h"
#include "ui/ProjectNavigator.h"
#include "ui/ScopePanel.h"
#include "ui/SettingsDialogs.h"
#include "edit/Operations.h"
#include "file/ProjectFile.h"
#include "model/Binding.h"
#include "model/CrossReferences.h"
#include "model/Designation.h"
#include "model/Formula.h"
#include "model/Keys.h"
#include "model/Quantity.h"
#include "render/HitTest.h"
#include "render/LogicPreview.h"
#include "render/Probe.h"
#include "simulation/Behaviour.h"
#include "simulation/Compile.h"
#include "simulation/Measurements.h"
#include "simulation/SimulationRunner.h"
#include "ui/Translations.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kMaxWindowShare = 0.4;	// the size hint's width: at most this part of the window (T-140)

		constexpr int kChipColumns = 4;
		constexpr double kMaxTextOffset = 1000;	// grid units, as edit.setInstanceText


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
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QLatin1Char('=') + formula->text;
			return valueText(*literalOf(value));
		}

		QVariant toVariant(const ParameterValue& value)
		{
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QString(QLatin1Char('=') + formula->text);
			return std::visit([](const auto& v) { return QVariant::fromValue(v); }, *literalOf(value));
		}

		ParameterValue valueOf(const Instance& instance, const ParameterDecl& parameter)
		{
			const auto it = instance.parameters.find(parameter.key);
			return parameter.exposure == Exposure::Editable && it != instance.parameters.end() ? it->second : parameter.defaultValue;
		}

		const ActionDecl* actionOf(const Definition& definition, const QString& key)
		{
			const auto found = std::find_if(definition.actions.begin(), definition.actions.end(), [&key](const ActionDecl& action) { return action.key == key; });
			return found == definition.actions.end() ? nullptr : &*found;
		}

		// The binding in effect: the instance's own for an editable action, else the definition's default.
		const ActionBinding& bindingOf(const Instance& instance, const ActionDecl& action)
		{
			const auto it = instance.actions.find(action.key);
			return action.exposure == Exposure::Editable && it != instance.actions.end() ? it->second : action.defaultBinding;
		}

		// The binding argument of edit.setActionBinding.
		QVariantList bindingArgument(const ActionBinding& binding)
		{
			QVariantList list;
			for (const ActionSource& source : binding)
			{
				QVariantMap map;
				map.insert(QStringLiteral("kind"), source.kind == ActionSource::Kind::Mouse ? QStringLiteral("mouse")
												   : source.kind == ActionSource::Kind::Key	? QStringLiteral("key")
																							: QStringLiteral("device"));
				if (source.kind == ActionSource::Kind::Key)
					map.insert(QStringLiteral("key"), source.key);
				if (source.kind == ActionSource::Kind::Key && !source.keyDown.isEmpty())
					map.insert(QStringLiteral("keyDown"), source.keyDown);	// an analog key pair (T-180)
				if (source.kind != ActionSource::Kind::Device)
					map.insert(QStringLiteral("mode"), source.mode == ActionSource::Mode::Toggle ? QStringLiteral("toggle") : QStringLiteral("hold"));
				list.append(map);
			}
			return list;
		}

		// The sim.* target of the part at `path` in the running model (the path ends with the instance): "#3/#17" (T-181).
		QString partTarget(const InstancePath& path)
		{
			QStringList levels;
			for (Id level : path)
				levels.append(QStringLiteral("#%1").arg(level));
			return levels.join(QLatin1Char('/'));
		}

		// A spin box step of about a hundredth of `span`: 1, 2 or 5 times a power of ten (T-181).
		double niceStep(double span)
		{
			if (!(span > 0) || !std::isfinite(span))
				return 1.0;
			const double raw = span / 100;
			const double power = std::pow(10.0, std::floor(std::log10(raw)));
			const double mantissa = raw / power;
			return (mantissa < 2 ? 1 : mantissa < 5 ? 2 : 5) * power;
		}

		// The decimals that show `value` exactly, at most 12.
		int decimalsOf(double value)
		{
			for (int decimals = 0; decimals < 12; ++decimals)
			{
				const double scaled = value * std::pow(10.0, decimals);
				if (std::abs(scaled - std::round(scaled)) < 1e-6)
					return decimals;
			}
			return 12;
		}

		// A spin box for a number from `minimum` to `maximum` in steps of `step`, showing `value` and the unit.
		QDoubleSpinBox* numberBox(QWidget* parent, double minimum, double maximum, double step, double value, const QString& unit)
		{
			QDoubleSpinBox* box = new QDoubleSpinBox(parent);
			box->setDecimals(std::max({ decimalsOf(step), decimalsOf(minimum), decimalsOf(value) }));
			box->setRange(minimum, maximum);
			box->setSingleStep(step);
			box->setValue(value);
			if (!unit.isEmpty())
				box->setSuffix(QLatin1Char(' ') + unit);
			box->setKeyboardTracking(false);	// a typed value counts on Return or when the focus leaves
			return box;
		}

		QVariantList idList(const std::vector<Id>& ids)
		{
			QVariantList list;
			for (Id id : ids)
				list.append(qulonglong(id));
			return list;
		}

		QKeySequence keyOf(const ActionSource& source)
		{
			return QKeySequence(source.key, QKeySequence::PortableText);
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

		// A contact part's normallyOpen: the instance's value, else the default; true when not a boolean (as compile's
		// erc.tooManyContacts counts it).
		bool normallyOpen(const Definition& part, const Instance& instance)
		{
			const auto own = instance.parameters.find(Keys::kNormallyOpen);
			const ParameterDecl* decl = part.parameter(Keys::kNormallyOpen);
			const ParameterValue* value = own != instance.parameters.end() ? &own->second : decl ? &decl->defaultValue : nullptr;
			return !value || !std::holds_alternative<bool>(*value) || std::get<bool>(*value);
		}

		// The contacts placed for a device, counted as erc.tooManyContacts does (T-108): a Contact part with more than 2
		// pins gives one main contact per pole, else one NO or NC by normallyOpen.
		struct ContactUse
		{
			int no = 0;
			int nc = 0;
			int main = 0;
		};

		ContactUse contactsUsed(const Project& project, const Definition& block, Id device)
		{
			ContactUse used;
			for (const Instance* instance : instancesOf(block, device))
			{
				const Definition* part = project.definitionOf(*instance);
				if (!part || part->kind() != Definition::Kind::Part || part->behaviour != Keys::kContact)
					continue;
				const std::size_t pins = pinsOf(project, *part).size();
				if (pins > 2)
					used.main += int(pins / 2);
				else if (normallyOpen(*part, *instance))
					++used.no;
				else
					++used.nc;
			}
			return used;
		}

		// Whether a device has contacts (T-141): one of its parts drives it (a coil, a timer) or follows it (an aux or main
		// contact). A device of a source, lamp, motor or transformer alone has none, nor has one of a pushbutton or switch
		// (T-162: its count is the part's contact count).
		bool takesContacts(const Project& project, const Definition& block, Id device)
		{
			const std::vector<const Instance*> bound = instancesOf(block, device);
			const auto partOf = [&project](const Instance* instance) { return project.definitionOf(*instance); };
			// A pushbutton's or switch's device has none (T-162): its contacts are the part's count and the linked ones.
			if (std::any_of(bound.begin(), bound.end(), [&partOf](const Instance* instance) { return partOf(instance) && isManualDriver(*partOf(instance)); }))
				return false;
			return std::any_of(bound.begin(), bound.end(), [&partOf](const Instance* instance) {
				const Definition* part = partOf(instance);
				return part && (isDriver(*part) || isFollower(*part));
			});
		}

		// Whether a part's pins are physical terminals (T-141): not those of a block port or a bus fan-out, which are
		// connection points named by the port or the bus member (the wire list shows that name, not a terminal).
		bool hasTerminals(const Definition& definition)
		{
			return definition.kind() != Definition::Kind::Part || (definition.behaviour != Keys::kPort && definition.behaviour != Keys::kFanOut);
		}

		// The sheet of `block` that holds `instance`; 0 when none.
		Id sheetOf(const Definition& block, Id instance)
		{
			for (const Sheet& sheet : block.sheets())
				for (const Instance& placed : sheet.instances())
					if (placed.id() == instance)
						return sheet.id();
			return 0;
		}

		QLabel* sectionLabel(const QString& text, QWidget* parent)
		{
			QLabel* label = new QLabel(text, parent);
			QFont font = label->font();
			font.setBold(true);
			label->setFont(font);
			return label;
		}

		// An entry starting with '=' is a formula (T-078).
		bool isFormulaEntry(const QString& text)
		{
			return text.trimmed().startsWith(QLatin1Char('='));
		}

		bool isNumeric(const ParameterDecl& parameter)
		{
			const ParameterType type = parameterType(parameter);
			return type == ParameterType::Number || type == ParameterType::Integer;
		}

		// Why a formula failed, in words; positions are 1-based in the entry (with its '=').
		QString formulaErrorText(const FormulaError& error)
		{
			switch (error.kind)
			{
			case FormulaError::Kind::None:
				break;
			case FormulaError::Kind::Syntax:
				return error.text.isEmpty() ? PropertiesPanel::tr("The formula is incomplete.")
											: PropertiesPanel::tr("Syntax error at character %1: \"%2\".").arg(error.position + 2).arg(error.text);
			case FormulaError::Kind::UnknownName:
				return PropertiesPanel::tr("Unknown name \"%1\".").arg(error.text);
			case FormulaError::Kind::DivisionByZero:
				return PropertiesPanel::tr("Division by zero at character %1.").arg(error.position + 2);
			case FormulaError::Kind::NotFinite:
				return PropertiesPanel::tr("The result is too large.");
			}
			return QString();
		}

		// The syntax error of a formula entry ("=..."); empty when it parses.
		QString syntaxError(const QString& entry)
		{
			FormulaError error;
			if (FormulaExpression::parse(entry.trimmed().mid(1), &error))
				return QString();
			return formulaErrorText(error);
		}

		// A typed entry as a parameter value: a formula entry becomes a Formula, the rest a literal.
		std::optional<ParameterValue> enteredValue(const QVariant& value)
		{
			if (value.typeId() == QMetaType::QString && isFormulaEntry(value.toString()))
				return ParameterValue(Formula{ value.toString().trimmed().mid(1) });
			const std::optional<SignalValue> literal = toSignalValue(value);
			if (!literal)
				return std::nullopt;
			return parameterValueOf(*literal);
		}
	}

	// The resolved parameters of the one shown instance (T-078).
	struct PropertiesPanel::Preview
	{
		const Project* project = nullptr;
		QUuid root;
		InstancePath path;	// ends with the instance
		std::map<QString, LiteralValue> values;
		std::vector<Diagnostic> diagnostics;

		// Where `instance` of the current block resolves: along the context's instance path from the project root
		// when it leads to the current block (or is empty on the root), else the current block standalone (its
		// defaults), as query.parameters does.
		Preview(const CommandContext& context, Id instance)
			: project(&context.project)
		{
			const bool leads = blockAtPath(context.project, context.project.root, context.instancePath) == context.block;
			path = leads ? context.instancePath : InstancePath{};
			path.push_back(instance);
			root = leads ? context.project.root : context.block;
			values = resolvedParameters(context.project, root, path, &diagnostics);
		}

		// Why `key` (value `value`) did not resolve: a formula evaluated over the enclosing block's resolved
		// parameters gives its error; else compile's finding for it; else a general text.
		QString errorOf(const QString& key, const ParameterValue& value) const
		{
			if (const Formula* formula = std::get_if<Formula>(&value))
			{
				const std::map<QString, LiteralValue> names = resolvedParameters(*project, root, InstancePath(path.begin(), path.end() - 1));
				FormulaError error;
				const std::optional<double> result = evaluateFormula(formula->text, [&names](const QString& name) -> std::optional<double> {
					const auto found = names.find(name);
					if (found == names.end())
						return std::nullopt;
					if (const double* number = std::get_if<double>(&found->second))
						return *number;
					if (const bool* on = std::get_if<bool>(&found->second))
						return *on ? 1.0 : 0.0;
					return std::nullopt;
				}, &error);
				if (!result)
					return formulaErrorText(error);
			}
			for (const Diagnostic& diagnostic : diagnostics)
				if (!diagnostic.locations.empty() && diagnostic.locations.front().instancePath == path && diagnostic.arguments.value(1) == key)
					return MessagesPanel::messageText(diagnostic, false);
			return PropertiesPanel::tr("The value cannot be resolved.");
		}
	};

	struct PropertiesPanel::Live
	{
		struct Entry
		{
			SignalRef ref;
			QPointer<QLabel> label;
			bool potential = false;
			bool logic = false;		// a logic pin (T-201): its net's value
		};

		// An analog action's spin box (T-181): set from the frame unless a value sent from it is not applied yet.
		struct Analog
		{
			SignalRef ref;
			QPointer<QDoubleSpinBox> box;
			double sentAt = -1;		// frame time when the box sent its value; frames after it show the applied value
			double shown = std::numeric_limits<double>::quiet_NaN();	// the frame value last shown
		};

		std::shared_ptr<const RuntimeModel> model;
		std::vector<Entry> entries;
		std::vector<Analog> analog;

		// The texts in words (updateLiveTexts).
		InstancePath path;	// of the block holding the instance, in the frame's model
		Id instance = 0;
		int component = -1;				// in model->components
		QPointer<QFormLayout> form;
		QPointer<QLabel> state;
		QPointer<QLabel> voltage;
		QPointer<QLabel> timer;
		QPointer<QLabel> warning;
		// The Power group (T-176): P, Q, S and cos phi of a part that takes or delivers power; null when not shown.
		std::array<QPointer<QLabel>, 4> power;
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
		setMessageStyle(m_message, MessageTone::Error);
		m_message->hide();
		m_note = new QLabel(this);
		m_note->setObjectName("properties.note");
		m_note->setWordWrap(true);
		m_note->hide();
		m_scroll = new QScrollArea(this);
		m_scroll->setWidgetResizable(true);
		m_scroll->setFrameShape(QFrame::NoFrame);
		layout->addWidget(m_title);
		layout->addWidget(m_message);
		layout->addWidget(m_note);
		layout->addWidget(m_scroll, 1);

		connect(&m_session, &ProjectSession::selectionChanged, this, [this]() {
			refuse(QString());
			note(QString());
			m_pending.reset();
			scheduleRebuild();
		});
		connect(&m_session, &ProjectSession::documentChanged, this, [this]() { scheduleRebuild(); });
		connect(&m_session, &ProjectSession::modeChanged, this, [this](bool simulating) {
			if (!simulating)
			{
				m_frame.reset();
				m_tuned.clear();
			}
			scheduleRebuild();
		});
		connect(&m_session, &ProjectSession::framePublished, this, [this](const std::shared_ptr<const Frame>& frame) { setFrame(frame); });
		rebuild();
	}

	PropertiesPanel::~PropertiesPanel() = default;

	void PropertiesPanel::setActionHub(ActionHub* hub)
	{
		m_hub = hub;
		// The hub's actions follow the shortcut settings; the clash check is built into the form, so rebuild it.
		connect(&AppSettingsStore::instance(), &AppSettingsStore::shortcutChanged, this, &PropertiesPanel::scheduleRebuild, Qt::UniqueConnection);
		scheduleRebuild();
	}

	QSize PropertiesPanel::sizeHint() const
	{
		const QSize hint = QWidget::sizeHint();
		const QWidget* content = m_scroll->widget();
		measurePartForms();
		// The widest form on one line per row; at most kMaxWindowShare of the window, but never below the width at
		// which the widest form fits with its long rows wrapped.
		int form = std::max(m_partFormWidth, content ? content->sizeHint().width() : 0);
		if (const QWidget* top = window(); top != this)
			form = std::min(form, std::max({ m_partFormMinimum, content ? content->minimumSizeHint().width() : 0, int(top->width() * kMaxWindowShare) }));
		const QMargins margins = layout()->contentsMargins();
		const int scrollBar = style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, m_scroll->verticalScrollBar());
		return QSize(std::max(hint.width(), form + scrollBar + 2 * m_scroll->frameWidth() + margins.left() + margins.right()), hint.height());
	}

	int PropertiesPanel::partFormWidth() const
	{
		measurePartForms();
		return m_partFormWidth;
	}

	void PropertiesPanel::measurePartForms() const
	{
		if (m_partFormWidth >= 0)
			return;
		m_partFormWidth = 0;	// also while measuring: the scratch panel asks for its own size hint
		m_partFormMinimum = 0;
		const std::vector<Project>& libraries = m_session.context().libraries;
		if (libraries.empty())
			return;
		// A scratch project with one instance of each part in a row (on a sheet without a frame, which would refuse most
		// of them, T-136); the scratch panel builds the form of each, as shown here.
		ProjectSession scratch;
		scratch.addLibrary(libraries.front());
		if (!scratch.run(QStringLiteral("file.new")).ok
			|| !scratch.run(QStringLiteral("sheet.setFormat"), { { QStringLiteral("sheet"), qulonglong(scratch.context().sheet) }, { QStringLiteral("format"), QStringLiteral("none") } }).ok)
			return;
		PropertiesPanel panel(scratch);
		panel.m_partFormWidth = 0;
		panel.setFont(font());
		int widest = 0;
		int minimum = 0;
		int x = 0;
		for (const auto& [id, definition] : libraries.front().definitions())
		{
			if (definition.kind() != Definition::Kind::Part)
				continue;
			const CommandResult placed = scratch.run(QStringLiteral("edit.place"), { { QStringLiteral("definition"), id.toString(QUuid::WithoutBraces) },
																					 { QStringLiteral("x"), x }, { QStringLiteral("y"), 0 } });
			x += 40;
			if (!placed.ok)
				continue;
			scratch.setSelection({ Id(placed.data.toULongLong()) });
			panel.rebuild();
			if (const QWidget* content = panel.m_scroll->widget())
			{
				widest = std::max(widest, content->sizeHint().width());
				minimum = std::max(minimum, content->minimumSizeHint().width());
			}
		}
		m_partFormWidth = widest;
		m_partFormMinimum = minimum;
	}

	void PropertiesPanel::changeEvent(QEvent* event)
	{
		QWidget::changeEvent(event);
		if (event->type() == QEvent::LanguageChange || event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
		{
			m_partFormWidth = -1;
			updateGeometry();
		}
		if (event->type() == QEvent::PaletteChange)
			scheduleRebuild();	// the signal preview in the new theme (T-235)
	}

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
		form->setRowWrapPolicy(QFormLayout::WrapLongRows);	// a narrow panel puts a long row's field under its label
		build(form);
		m_scroll->setWidget(content);

		const bool simulating = m_session.context().simulating();
		for (const QPointer<QWidget>& editor : m_editors)
			if (editor && simulating)
				editor->setEnabled(false);	// a new form: editors start enabled unless the form disabled them
		if (!m_focusAfterRebuild.isEmpty())
			focused = m_focusAfterRebuild;
		m_focusAfterRebuild.clear();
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
			std::vector<const Instance*> instances;
			for (Id id : selection)
			{
				const Instance* instance = block->instance(id);
				if (!instance || !context.project.definitionOf(*instance))
					return;	// a wire or a missing part: nothing is shared
				instances.push_back(instance);
			}
			buildShared(form, *block, instances);
			return;
		}
		if (const Instance* instance = block->instance(selection.front()))
			buildInstance(form, *block, *instance);
		else if (block->wire(selection.front()))
			m_title->setText(tr("Wire"));
		else if (const Label* label = block->label(selection.front()))
			buildLabel(form, *label);
		else if (const Graphic* graphic = block->graphic(selection.front()))
			buildGraphic(form, *graphic);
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
		const bool editable = sheet && sheet->kind == Sheet::Kind::Schematic;
		const qulonglong sheetId = qulonglong(context.sheet);
		QLineEdit* name = new QLineEdit(sheet ? sheet->name : QString(), parent);
		name->setObjectName("properties.sheet.name");
		name->setReadOnly(!editable);
		connect(name, &QLineEdit::editingFinished, this, [this, name, sheetId]() {
			const Definition* now = m_session.context().project.definition(m_session.context().block);
			const Sheet* shown = now ? now->sheet(Id(sheetId)) : nullptr;
			if (shown && name->text().trimmed() != shown->name)
				edit(QStringLiteral("sheet.rename"), { { QStringLiteral("sheet"), sheetId }, { QStringLiteral("name"), name->text() } });
		});
		form->addRow(tr("Name"), name);
		addEditor(name);
		if (!sheet)
			return;

		// Paper and frame (D-045 Q3): one built-in frame; `none` has none.
		QComboBox* format = new QComboBox(parent);
		format->setObjectName("properties.sheet.format");
		ProjectSettingsDialog::fillSheetFormats(format, sheet->format);
		format->setEnabled(editable);
		connect(format, &QComboBox::currentIndexChanged, this, [this, format, sheetId]() {
			edit(QStringLiteral("sheet.setFormat"), { { QStringLiteral("sheet"), sheetId }, { QStringLiteral("format"), format->currentData() } });
		});
		form->addRow(tr("Sheet format"), format);
		addEditor(format);
		QLabel* frame = new QLabel(sheet->format == QLatin1String("none") ? tr("None") : tr("Frame with zones"), parent);
		frame->setObjectName("properties.sheet.frame");
		frame->setWordWrap(true);
		form->addRow(tr("Frame"), frame);

		// The sheet's title-block fields: its aspects and its custom fields.
		const std::pair<const char*, const char*> aspects[] = {
			{ "function", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Function (=)") },
			{ "location", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Mounting location (+)") } };
		for (const auto& [key, caption] : aspects)
		{
			const QString argument = QString::fromLatin1(key);
			const bool function = argument == QLatin1String("function");
			QLineEdit* field = new QLineEdit(function ? sheet->function : sheet->location, parent);
			field->setObjectName(QStringLiteral("properties.sheet.") + argument);
			field->setReadOnly(!editable);
			connect(field, &QLineEdit::editingFinished, this, [this, field, argument, function, sheetId]() {
				const Definition* now = m_session.context().project.definition(m_session.context().block);
				const Sheet* shown = now ? now->sheet(Id(sheetId)) : nullptr;
				if (shown && field->text() != (function ? shown->function : shown->location))
					edit(QStringLiteral("sheet.setFields"), { { QStringLiteral("sheet"), sheetId }, { argument, field->text() } });
			});
			form->addRow(ProjectPropertiesDialog::caption(caption), field);
			addEditor(field);
		}
		// T-218: the circuit (compact title block) and the sheet's title block layout: the project's, or its own.
		QLineEdit* circuit = new QLineEdit(sheet->circuit, parent);
		circuit->setObjectName("properties.sheet.circuit");
		circuit->setReadOnly(!editable);
		connect(circuit, &QLineEdit::editingFinished, this, [this, circuit, sheetId]() {
			const Definition* now = m_session.context().project.definition(m_session.context().block);
			const Sheet* shown = now ? now->sheet(Id(sheetId)) : nullptr;
			if (shown && circuit->text() != shown->circuit)
				edit(QStringLiteral("sheet.setFields"), { { QStringLiteral("sheet"), sheetId }, { QStringLiteral("circuit"), circuit->text() } });
		});
		form->addRow(ProjectPropertiesDialog::caption(QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Circuit")), circuit);
		addEditor(circuit);
		QComboBox* titleBlock = new QComboBox(parent);
		titleBlock->setObjectName("properties.sheet.titleBlock");
		ProjectPropertiesDialog::fillTitleBlockStyles(titleBlock, sheet->titleBlock.value_or(context.project.properties.titleBlock));
		{
			const QSignalBlocker blocker(titleBlock);
			titleBlock->insertItem(0, tr("As the project: %1").arg(ProjectPropertiesDialog::titleBlockStyleCaption(context.project.properties.titleBlock)),
								   QStringLiteral("project"));
			if (!sheet->titleBlock)
				titleBlock->setCurrentIndex(0);
		}
		titleBlock->setEnabled(editable && sheet->format != QLatin1String("none"));
		connect(titleBlock, &QComboBox::currentIndexChanged, this, [this, titleBlock, sheetId]() {
			edit(QStringLiteral("sheet.setFields"), { { QStringLiteral("sheet"), sheetId }, { QStringLiteral("titleBlock"), titleBlock->currentData() } });
		});
		form->addRow(tr("Title block"), titleBlock);
		addEditor(titleBlock);
		if (editable)
			addFieldRows(form, sheet->fields, QStringLiteral("properties.sheet.field"), [this, sheetId](const QVariantList& fields) {
				edit(QStringLiteral("sheet.setFields"), { { QStringLiteral("sheet"), sheetId }, { QStringLiteral("fields"), fields } });
			});

		// The project's title-block properties (H2), one command per change: the layout and header strip (T-218), then
		// the texts.
		form->addRow(sectionLabel(tr("Project"), parent));
		const ProjectProperties& properties = context.project.properties;
		QComboBox* projectTitleBlock = new QComboBox(parent);
		projectTitleBlock->setObjectName("properties.project.titleBlock");
		ProjectPropertiesDialog::fillTitleBlockStyles(projectTitleBlock, properties.titleBlock);
		connect(projectTitleBlock, &QComboBox::currentIndexChanged, this, [this, projectTitleBlock]() {
			edit(QStringLiteral("project.setProperties"), { { QStringLiteral("titleBlock"), projectTitleBlock->currentData() } });
		});
		form->addRow(tr("Title block"), projectTitleBlock);
		addEditor(projectTitleBlock);
		QCheckBox* headerStrip = new QCheckBox(tr("Header strip (logo, topic, subject, page)"), parent);
		headerStrip->setObjectName("properties.project.headerStrip");
		headerStrip->setChecked(properties.headerStrip);
		headerStrip->setEnabled(properties.titleBlock == TitleBlockStyle::Compact);
		connect(headerStrip, &QCheckBox::toggled, this, [this](bool on) {
			edit(QStringLiteral("project.setProperties"), { { QStringLiteral("headerStrip"), on } });
		});
		form->addRow(QString(), headerStrip);
		addEditor(headerStrip);
		for (const auto& [key, caption] : ProjectPropertiesDialog::titleBlockProperties())
		{
			const QString argument = QString::fromLatin1(key);
			QLineEdit* field = new QLineEdit(ProjectPropertiesDialog::propertyText(properties, argument), parent);
			field->setObjectName(QStringLiteral("properties.project.") + argument);
			connect(field, &QLineEdit::editingFinished, this, [this, field, argument]() {
				if (field->text() != ProjectPropertiesDialog::propertyText(m_session.context().project.properties, argument))
					edit(QStringLiteral("project.setProperties"), { { argument, field->text() } });
			});
			form->addRow(ProjectPropertiesDialog::caption(caption), field);
			addEditor(field);
		}
		QLabel* date = new QLabel(properties.modified.isValid() ? properties.modified.toLocalTime().date().toString(Qt::ISODate) : tr("not saved yet"), parent);
		date->setObjectName("properties.project.date");
		form->addRow(ProjectPropertiesDialog::caption(QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Date")), date);
		addFieldRows(form, properties.fields, QStringLiteral("properties.project.field"), [this](const QVariantList& fields) {
			edit(QStringLiteral("project.setProperties"), { { QStringLiteral("fields"), fields } });
		});

		// The dialogs, when the window registered them.
		QHBoxLayout* dialogs = new QHBoxLayout;
		const std::pair<const char*, QString> buttons[] = { { "dialog.projectProperties", tr("Project Properties...") },
															 { "dialog.projectSettings", tr("Project Settings...") } };
		for (const auto& [command, text] : buttons)
		{
			const QString id = QString::fromLatin1(command);
			if (!m_session.registry().info(id))
				continue;
			QPushButton* button = new QPushButton(text, parent);
			button->setObjectName(QStringLiteral("properties.") + id);
			connect(button, &QPushButton::clicked, this, [this, id]() {
				if (m_hub)
					m_hub->run(id);
				else
					m_session.run(id);
			});
			dialogs->addWidget(button);
			addEditor(button);
		}
		dialogs->addStretch(1);
		form->addRow(dialogs);
	}

	void PropertiesPanel::addFieldRows(QFormLayout* form, const std::map<QString, QString>& fields, const QString& prefix,
									   const std::function<void(const QVariantList&)>& commit)
	{
		QWidget* parent = form->parentWidget();
		// The records of sheet.setFields / project.setProperties `fields` (replace all).
		const auto records = [](const std::map<QString, QString>& map) {
			QVariantList list;
			for (const auto& [key, text] : map)
				list.append(QVariantMap{ { QStringLiteral("key"), key }, { QStringLiteral("text"), text } });
			return list;
		};
		for (const auto& [key, text] : fields)
		{
			QWidget* row = new QWidget(parent);
			QHBoxLayout* layout = new QHBoxLayout(row);
			layout->setContentsMargins(0, 0, 0, 0);
			QLineEdit* field = new QLineEdit(text, row);
			field->setObjectName(prefix + QLatin1Char('.') + key);
			connect(field, &QLineEdit::editingFinished, this, [field, fields, key = key, commit, records]() {
				if (field->text() == fields.at(key))
					return;
				std::map<QString, QString> changed = fields;
				changed[key] = field->text();
				commit(records(changed));
			});
			QPushButton* remove = new QPushButton(tr("Remove"), row);
			remove->setObjectName(prefix + QLatin1Char('.') + key + QStringLiteral(".remove"));
			connect(remove, &QPushButton::clicked, this, [fields, key = key, commit, records]() {
				std::map<QString, QString> changed = fields;
				changed.erase(key);
				commit(records(changed));
			});
			layout->addWidget(field, 1);
			layout->addWidget(remove);
			form->addRow(mnemonicSafe(key), row);
			addEditor(field);
			addEditor(remove);
		}
		// A new field: its name, then its text in the field that appears.
		QLineEdit* added = new QLineEdit(parent);
		added->setObjectName(prefix + QStringLiteral(".new"));
		added->setPlaceholderText(tr("Name of a new field"));
		connect(added, &QLineEdit::editingFinished, this, [this, added, fields, prefix, commit, records]() {
			const QString key = added->text().trimmed();
			if (key.isEmpty())
				return;
			if (fields.count(key))
			{
				refuse(tr("There is a field \"%1\" already.").arg(key));
				return;
			}
			std::map<QString, QString> changed = fields;
			changed[key] = QString();
			m_focusAfterRebuild = prefix + QLatin1Char('.') + key;
			commit(records(changed));
		});
		form->addRow(tr("Custom field"), added);
		addEditor(added);
	}

	void PropertiesPanel::buildLabel(QFormLayout* form, const Label& label)
	{
		QWidget* parent = form->parentWidget();
		const QString kind = label.kind == Label::Kind::Net			  ? tr("Net label")
							 : label.kind == Label::Kind::PageReference ? tr("Page reference")
							 : label.kind == Label::Kind::Potential	  ? tr("Potential")
																	  : tr("Unsupported label");
		m_title->setText(kind + QStringLiteral(" ") + label.name);
		const qulonglong id = qulonglong(label.id());
		QLineEdit* name = new QLineEdit(label.name, parent);
		name->setObjectName("properties.label.name");
		name->setReadOnly(label.kind == Label::Kind::Unknown);
		connect(name, &QLineEdit::editingFinished, this, [this, name, id]() {
			const Definition* block = m_session.context().project.definition(m_session.context().block);
			const Label* now = block ? block->label(Id(id)) : nullptr;
			if (now && name->text() != now->name)
				edit(QStringLiteral("edit.renameLabel"), { { QStringLiteral("label"), id }, { QStringLiteral("name"), name->text() } });
		});
		form->addRow(tr("Name"), name);
		addEditor(name);
		// Kind and rotation (T-116), one edit.setLabel each; an unsupported label keeps its kind.
		QComboBox* kindCombo = new QComboBox(parent);
		kindCombo->setObjectName("properties.label.kind");
		kindCombo->addItem(tr("Net label"), QStringLiteral("net"));
		kindCombo->addItem(tr("Page reference"), QStringLiteral("pageReference"));
		kindCombo->addItem(tr("Potential"), QStringLiteral("potential"));
		if (label.kind == Label::Kind::Unknown)
		{
			kindCombo->addItem(kind, QString());
			kindCombo->setCurrentIndex(kindCombo->count() - 1);
			kindCombo->setEnabled(false);
		}
		else
			kindCombo->setCurrentIndex(label.kind == Label::Kind::Net ? 0 : label.kind == Label::Kind::PageReference ? 1 : 2);
		connect(kindCombo, &QComboBox::currentIndexChanged, this, [this, kindCombo, id]() {
			edit(QStringLiteral("edit.setLabel"), { { QStringLiteral("label"), id }, { QStringLiteral("kind"), kindCombo->currentData() } });
		});
		form->addRow(tr("Kind"), kindCombo);
		if (label.kind != Label::Kind::Unknown)
			addEditor(kindCombo);
		QComboBox* rotation = new QComboBox(parent);
		rotation->setObjectName("properties.label.rotation");
		for (const int degrees : { 0, 90, 180, 270 })
			rotation->addItem(QStringLiteral("%1°").arg(degrees), degrees);
		rotation->setCurrentIndex(std::max(0, rotation->findData(label.rotation)));
		rotation->setEnabled(label.kind != Label::Kind::Unknown);
		connect(rotation, &QComboBox::currentIndexChanged, this, [this, rotation, id]() {
			edit(QStringLiteral("edit.setLabel"), { { QStringLiteral("label"), id }, { QStringLiteral("rotation"), rotation->currentData() } });
		});
		form->addRow(tr("Rotation"), rotation);
		if (label.kind != Label::Kind::Unknown)
			addEditor(rotation);
		QLabel* position = new QLabel(QStringLiteral("%1, %2").arg(label.position.x()).arg(label.position.y()), parent);
		position->setObjectName("properties.label.position");
		form->addRow(tr("Position"), position);
	}

	void PropertiesPanel::buildGraphic(QFormLayout* form, const Graphic& graphic)
	{
		QWidget* parent = form->parentWidget();
		const SymbolShape& shape = graphic.shape;
		using Type = SymbolShape::Type;
		const std::pair<Type, QString> names[] = { { Type::Line, tr("Line") },	   { Type::Polyline, tr("Polyline") }, { Type::Rect, tr("Rectangle") },
												   { Type::Circle, tr("Circle") }, { Type::Arc, tr("Arc") },			{ Type::Text, tr("Text") },
												   { Type::Group, tr("Group") },	   { Type::Image, tr("Image") } };
		QString title = tr("Unsupported graphic");
		for (const auto& [type, name] : names)
			if (type == shape.type)
				title = name;
		m_title->setText(title);
		if (shape.type == Type::Group || shape.type == Type::Unknown)
			return;
		const qulonglong id = qulonglong(graphic.id());
		// One edit.setGraphic per change: the shape as now with `change` applied.
		const auto commit = [this, id](const std::function<void(SymbolShape&)>& change) {
			const Definition* block = m_session.context().project.definition(m_session.context().block);
			const Graphic* now = block ? block->graphic(Id(id)) : nullptr;
			if (!now)
				return;
			SymbolShape changed = now->shape;
			change(changed);
			edit(QStringLiteral("edit.setGraphic"), { { QStringLiteral("graphic"), id }, { QStringLiteral("shape"), writeShapeJson(changed).toVariantMap() } });
		};
		if (shape.type == Type::Image)
		{
			QLabel* image = new QLabel(shape.resource, parent);
			image->setObjectName("properties.graphic.image");
			form->addRow(tr("Image"), image);
			return;
		}
		if (shape.type == Type::Text)
		{
			QLineEdit* text = new QLineEdit(shape.text, parent);
			text->setObjectName("properties.graphic.text");
			connect(text, &QLineEdit::editingFinished, this, [text, commit, before = shape.text]() {
				if (text->text() != before)
					commit([&text](SymbolShape& changed) { changed.text = text->text(); });
			});
			form->addRow(tr("Text"), text);
			addEditor(text);
			QDoubleSpinBox* size = new QDoubleSpinBox(parent);
			size->setObjectName("properties.graphic.size");
			size->setRange(0, 50);
			size->setDecimals(2);
			size->setSingleStep(0.5);
			size->setSpecialValueText(tr("Default"));
			size->setValue(shape.size);
			connect(size, &QDoubleSpinBox::editingFinished, this, [size, commit, before = size->value()]() {
				if (size->value() != before)
					commit([&size](SymbolShape& changed) { changed.size = size->value(); });
			});
			form->addRow(tr("Text height"), size);
			addEditor(size);
			QCheckBox* bold = new QCheckBox(tr("Bold"), parent);
			bold->setObjectName("properties.graphic.bold");
			bold->setChecked(shape.bold);
			connect(bold, &QCheckBox::toggled, this, [commit](bool on) { commit([on](SymbolShape& changed) { changed.bold = on; }); });
			form->addRow(QString(), bold);
			addEditor(bold);
		}

		// Colours are theme tokens (05 section 7), so the drawing follows the theme.
		const auto tokenCombo = [&](const char* name, const QString& current, const std::vector<std::pair<QString, QString>>& tokens, QString SymbolShape::*member) {
			QComboBox* combo = new QComboBox(parent);
			combo->setObjectName(QStringLiteral("properties.graphic.") + QString::fromLatin1(name));
			for (const auto& [token, text] : tokens)
				combo->addItem(text, token);
			if (combo->findData(current) < 0)
				combo->addItem(current, current);
			combo->setCurrentIndex(combo->findData(current));
			connect(combo, &QComboBox::currentIndexChanged, this, [combo, commit, member]() {
				const QString token = combo->currentData().toString();
				commit([&token, member](SymbolShape& changed) { changed.*member = token; });
			});
			addEditor(combo);
			return combo;
		};
		form->addRow(shape.type == Type::Text ? tr("Colour") : tr("Line"),
					 tokenCombo("stroke", shape.stroke,
								{ { QString(), tr("None") }, { QStringLiteral("ink"), tr("Ink") }, { QStringLiteral("label"), tr("Text colour") },
								  { QStringLiteral("warn"), tr("Warning colour") }, { QStringLiteral("hl"), tr("Highlight colour") } },
								&SymbolShape::stroke));
		if (shape.type == Type::Polyline || shape.type == Type::Rect || shape.type == Type::Circle)
			form->addRow(tr("Fill"), tokenCombo("fill", shape.fill,
												{ { QString(), tr("None") }, { QStringLiteral("fill"), tr("Body colour") }, { QStringLiteral("bg"), tr("Paper colour") },
												  { QStringLiteral("ink"), tr("Ink") }, { QStringLiteral("warn"), tr("Warning colour") } },
												&SymbolShape::fill));
		if (shape.type != Type::Text)
		{
			QDoubleSpinBox* width = new QDoubleSpinBox(parent);
			width->setObjectName("properties.graphic.width");
			width->setRange(0, 5);
			width->setDecimals(2);
			width->setSingleStep(0.05);
			width->setSpecialValueText(tr("Default"));
			width->setValue(shape.width);
			connect(width, &QDoubleSpinBox::editingFinished, this, [width, commit, before = width->value()]() {
				if (width->value() != before)
					commit([&width](SymbolShape& changed) { changed.width = width->value(); });
			});
			form->addRow(tr("Line width"), width);
			addEditor(width);
		}
	}

	void PropertiesPanel::buildInstance(QFormLayout* form, const Definition& block, const Instance& instance)
	{
		const Project& project = m_session.context().project;
		const Definition* definition = project.definitionOf(instance);
		const QString lang = uiLanguage();
		const Device* device = block.device(instance.device());
		// An unknown kind (T-061) is named from its raw JSON, else "Unsupported (<kind>)", and has nothing to edit.
		QString heading = definition ? ProjectNavigator::definitionName(*definition, lang) : tr("Missing part");
		if (device)
			heading = device->tag + QStringLiteral(" - ") + heading;
		m_title->setText(heading);
		if (!definition || definition->kind() == Definition::Kind::Unknown)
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
					const Definition* part = project.definitionOf(*other);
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
		else if (device && isStripTerminal(project, *definition))
		{
			// A terminal (T-164): its device is the strip; another tag moves this terminal to that strip (edit.setStrip).
			QLineEdit* strip = new QLineEdit(device->tag, parent);
			strip->setObjectName("properties.strip");
			strip->setToolTip(tr("Tag of the terminal strip; another tag moves the terminal to that strip"));
			connect(strip, &QLineEdit::editingFinished, this, [this, strip, id]() {
				const Definition* now = m_session.context().project.definition(m_session.context().block);
				const Instance* current = now ? now->instance(id) : nullptr;
				const Device* on = current ? now->device(current->device()) : nullptr;
				if (on && strip->text().trimmed() != on->tag)
					edit(QStringLiteral("edit.setStrip"), { { "instance", QVariantList{ qulonglong(id) } }, { "strip", strip->text() } });
			});
			form->addRow(tr("Strip"), strip);
			addEditor(strip);
			m_tagField = strip;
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
		if (device)
			addDeviceRows(form, block, instance, *device);
		addCrossReferenceRows(form, block, instance);

		bool header = false;
		// Contacts (T-221, Review 3 item 12): a pushbutton, switch or position switch lists its contacts in its one
		// symbol. The count (1 to 8) runs edit.setContactTypes, new contacts copying the last one's type; a type row per
		// contact (NO or NC) runs it too. Each change is one undo step.
		const Definition* own = project.definition(instance.definition);
		if (own && takesContactList(*own))
		{
			form->addRow(sectionLabel(tr("Parameters"), parent));
			header = true;
			const std::vector<bool> contacts = contactsOf(*own, instance);
			// The list of the instance as it is now, with `change` applied; nullopt when the instance is gone.
			const auto apply = [this, id](const std::function<void(std::vector<bool>&)>& change) {
				const Project& now = m_session.context().project;
				const Definition* block = now.definition(m_session.context().block);
				const Instance* current = block ? block->instance(id) : nullptr;
				const Definition* part = current ? now.definition(current->definition) : nullptr;
				if (!part)
					return;
				const std::vector<bool> before = contactsOf(*part, *current);
				std::vector<bool> after = before;
				change(after);
				if (after == before || after.empty())
					return;
				QStringList types;
				for (const bool normallyOpen : after)
					types.append(contactTypeName(normallyOpen));
				edit(QStringLiteral("edit.setContactTypes"), { { "instance", QVariantList{ qulonglong(id) } }, { "contacts", types.join(QLatin1Char(',')) } });
			};
			QSpinBox* count = new QSpinBox(parent);
			count->setObjectName(QStringLiteral("properties.contacts"));
			count->setRange(1, kMaxContacts);
			count->setValue(int(contacts.size()));
			count->setKeyboardTracking(false);
			count->setToolTip(tr("Contacts of this switch, side by side in its symbol; they switch together. + and - add or remove one on the sheet."));
			connect(count, &QSpinBox::valueChanged, this, [apply](int value) {
				apply([value](std::vector<bool>& list) {
					while (int(list.size()) < value)
					{
						const bool last = list.back();	// a copy of the last contact's type
						list.push_back(last);
					}
					list.resize(std::size_t(value));
				});
			});
			form->addRow(tr("Contacts"), count);
			addEditor(count);
			for (std::size_t k = 0; k < contacts.size(); ++k)
			{
				QComboBox* type = new QComboBox(parent);
				type->setObjectName(QStringLiteral("properties.contactType.%1").arg(k + 1));
				type->addItem(tr("NO (normally open)"), true);
				type->addItem(tr("NC (normally closed)"), false);
				type->setCurrentIndex(contacts[k] ? 0 : 1);
				connect(type, &QComboBox::currentIndexChanged, this, [apply, type, k](int index) {
					const bool normallyOpen = type->itemData(index).toBool();
					apply([k, normallyOpen](std::vector<bool>& list) {
						if (k < list.size())
							list[k] = normallyOpen;
					});
				});
				form->addRow(tr("Contact %1").arg(k + 1), type);
				addEditor(type);
			}
		}
		// Contacts (T-162, D-058): a part with contact variants (a pushbutton or switch) shows its pole count; a change
		// runs edit.setContacts, which swaps the instance to the variant with that many contacts.
		else if (const std::vector<ContactVariant> variants = contactVariants(project, m_session.context().libraries, *definition); !variants.empty())
		{
			form->addRow(sectionLabel(tr("Parameters"), parent));
			header = true;
			QSpinBox* contacts = new QSpinBox(parent);
			contacts->setObjectName(QStringLiteral("properties.contacts"));
			contacts->setRange(variants.front().contacts, variants.back().contacts);
			contacts->setValue(contactCount(project, *definition));
			contacts->setKeyboardTracking(false);
			contacts->setToolTip(tr("Contacts of this part, side by side in one symbol; they switch together"));
			connect(contacts, &QSpinBox::valueChanged, this, [this, id](int count) {
				const Definition* now = m_session.context().project.definition(m_session.context().block);
				const Instance* current = now ? now->instance(id) : nullptr;
				const Definition* part = current ? m_session.context().project.definitionOf(*current) : nullptr;
				if (part && count != contactCount(m_session.context().project, *part))
					edit(QStringLiteral("edit.setContacts"), { { "instance", QVariantList{ qulonglong(id) } }, { "contacts", count } });
			});
			form->addRow(tr("Contacts"), contacts);
			addEditor(contacts);
		}
		// Inputs (T-234, D-073): an AND, OR, NAND or NOR gate shows its input count (2 to 8); a change runs edit.setInputs,
		// which adds or removes inputs at the bottom of its symbol. Each change is one undo step.
		if (own && takesInputCount(*own))
		{
			if (!header)
				form->addRow(sectionLabel(tr("Parameters"), parent));
			header = true;
			QSpinBox* inputs = new QSpinBox(parent);
			inputs->setObjectName(QStringLiteral("properties.inputs"));
			inputs->setRange(kMinInputs, kMaxInputs);
			inputs->setValue(inputsOf(*own, instance));
			inputs->setKeyboardTracking(false);
			inputs->setToolTip(tr("Inputs of this gate, down the left side of its symbol. + and - add or remove one on the sheet."));
			connect(inputs, &QSpinBox::valueChanged, this, [this, id](int count) {
				const Project& now = m_session.context().project;
				const Definition* block = now.definition(m_session.context().block);
				const Instance* current = block ? block->instance(id) : nullptr;
				const Definition* part = current ? now.definition(current->definition) : nullptr;
				if (part && count != inputsOf(*part, *current))
					edit(QStringLiteral("edit.setInputs"), { { "instance", QVariantList{ qulonglong(id) } }, { "inputs", count } });
			});
			form->addRow(tr("Inputs"), inputs);
			addEditor(inputs);
		}
		// Setting range (I-040, I-049): a part with setting-range variants (motor protection switch, thermal overload
		// relay) shows the range of its current setting Ir; a change runs edit.setSettingRange, which swaps the instance to that variant.
		if (const std::vector<SettingRangeVariant> ranges = settingRangeVariants(project, m_session.context().libraries, *definition); !ranges.empty())
		{
			if (!header)
				form->addRow(sectionLabel(tr("Parameters"), parent));
			header = true;
			QComboBox* range = new QComboBox(parent);
			range->setObjectName(QStringLiteral("properties.settingRange"));
			const QLocale locale;
			for (const SettingRangeVariant& member : ranges)
			{
				range->addItem(tr("%1 to %2 A").arg(locale.toString(member.minimum), locale.toString(member.maximum)), member.maximum);
				if (member.definition->id() == definition->id())
					range->setCurrentIndex(range->count() - 1);
			}
			range->setToolTip(tr("Setting range of the current setting Ir; each range is a device of its own"));
			connect(range, &QComboBox::activated, this, [this, id, range](int index) {
				const Definition* now = m_session.context().project.definition(m_session.context().block);
				const Instance* current = now ? now->instance(id) : nullptr;
				const Definition* part = current ? m_session.context().project.definitionOf(*current) : nullptr;
				const ParameterDecl* setting = part ? part->parameter(Keys::kCurrentSetting) : nullptr;
				const double maximum = range->itemData(index).toDouble();
				if (setting && setting->maximum && *setting->maximum != maximum)
					edit(QStringLiteral("edit.setSettingRange"), { { "instance", QVariantList{ qulonglong(id) } }, { "maximum", maximum } });
			});
			form->addRow(tr("Setting range"), range);
			addEditor(range);
		}
		std::optional<Preview> preview;
		for (const ParameterDecl& parameter : definition->parameters)
		{
			if (parameter.exposure == Exposure::Hidden)
				continue;
			if (!header)
				form->addRow(sectionLabel(tr("Parameters"), parent));
			header = true;
			if (!preview)
				preview.emplace(m_session.context(), id);
			addParameterRow(form, { &instance }, parameter, lang, &*preview);
		}
		addOrphanRows(form, *definition, instance);
		addActionRows(form, block, { &instance }, lang);

		// Signal preview (T-235): a logic block's timing diagram from its behaviour under a fixed stimulus (LogicPreview.h),
		// in the panel's theme; of the part as defined (a gate with its own inputs).
		if (own && hasLogicPreview(*own))
		{
			const Theme::Kind theme = palette().color(QPalette::Window).lightness() < 128 ? Theme::Kind::Dark : Theme::Kind::Light;
			const QImage image = logicPreviewImage(*own, theme, devicePixelRatioF());
			if (!image.isNull())
			{
				form->addRow(sectionLabel(tr("Signal preview"), parent));
				QLabel* signalPreview = new QLabel(parent);
				signalPreview->setObjectName(QStringLiteral("properties.signalPreview"));
				signalPreview->setPixmap(QPixmap::fromImage(image));
				signalPreview->setToolTip(tr("What the block does with a sample input: inputs above, outputs below, time in seconds."));
				form->addRow(signalPreview);
			}
		}

		// Terminals of a port or fan-out only when one is set by hand, so it can be cleared.
		if (const std::vector<PinDecl> pins = pinsOf(project, *definition); !pins.empty() && (hasTerminals(*definition) || !instance.terminalOverrides().empty()))
		{
			form->addRow(sectionLabel(tr("Terminals"), parent));
			for (const PinDecl& pin : pins)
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
				form->addRow(mnemonicSafe(pin.name), terminal);
				addEditor(terminal);
			}
		}

		std::vector<const Instance*> linked = device ? instancesOf(block, device->id()) : std::vector<const Instance*>();
		linked.erase(std::remove(linked.begin(), linked.end(), &instance), linked.end());
		// Linked parts of a driver (its contacts); of another part only when something shares its device (T-141).
		if (!follower && device && (isDriver(*definition) || !linked.empty()))
		{
			QWidget* chips = new QWidget(parent);
			QGridLayout* grid = new QGridLayout(chips);
			grid->setContentsMargins(0, 0, 0, 0);
			int index = 0;
			for (const Instance* other : linked)
			{
				QStringList terminals;
				if (const Definition* part = project.definitionOf(*other))
					for (const PinDecl& pin : pinsOf(project, *part))
						if (const QString text = block.terminal(project, { other->id(), pin.id() }); !text.isEmpty())
							terminals.append(text);
				QPushButton* chip = new QPushButton(mnemonicSafe(terminals.isEmpty() ? QStringLiteral("#%1").arg(other->id()) : terminals.join(QLatin1Char('-'))), chips);
				chip->setObjectName(QStringLiteral("properties.linked.%1").arg(other->id()));
				if (const Definition* part = project.definitionOf(*other))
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

	void PropertiesPanel::addDeviceRows(QFormLayout* form, const Definition& block, const Instance& instance, const Device& device)
	{
		const Project& project = m_session.context().project;
		QWidget* parent = form->parentWidget();
		const Id deviceId = device.id();
		form->addRow(sectionLabel(tr("Device"), parent));
		const Id sheetId = sheetOf(block, instance.id());
		const Sheet* sheet = block.sheet(sheetId);
		QLabel* designation = new QLabel(deviceDesignation(project, block.id(), sheetId, deviceId), parent);
		designation->setObjectName("properties.device.designation");
		designation->setTextInteractionFlags(Qt::TextSelectableByMouse);
		form->addRow(tr("Designation"), designation);

		// The device now (a rebuild may be pending while a field commits).
		const auto current = [this, deviceId]() -> const Device* {
			const Definition* now = m_session.context().project.definition(m_session.context().block);
			return now ? now->device(deviceId) : nullptr;
		};

		// Aspects (D-045 Q1): empty takes the sheet's, shown as the placeholder.
		const std::pair<const char*, const char*> aspects[] = {
			{ "function", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Function (=)") },
			{ "location", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Mounting location (+)") } };
		for (const auto& [key, caption] : aspects)
		{
			const QString argument = QString::fromLatin1(key);
			const bool function = argument == QLatin1String("function");
			QLineEdit* field = new QLineEdit(function ? device.function : device.location, parent);
			field->setObjectName(QStringLiteral("properties.device.") + argument);
			const QString inherited = sheet ? (function ? sheet->function : sheet->location) : QString();
			field->setPlaceholderText(inherited.isEmpty() ? tr("as the sheet (none)") : tr("as the sheet (%1)").arg(inherited));
			connect(field, &QLineEdit::editingFinished, this, [this, field, argument, function, deviceId, current]() {
				const Device* now = current();
				if (now && field->text() != (function ? now->function : now->location))
					edit(QStringLiteral("device.setAspects"), { { QStringLiteral("device"), qulonglong(deviceId) }, { argument, field->text() } });
			});
			form->addRow(ProjectPropertiesDialog::caption(caption), field);
			addEditor(field);
		}

		// Article data (C1, H1), one device.setArticle per change.
		const std::pair<const char*, QString> texts[] = { { "manufacturer", tr("Manufacturer") },
														   { "orderNumber", tr("Order number") },
														   { "description", tr("Description") } };
		const auto articleText = [](const DeviceArticle& article, const QString& key) {
			return key == QLatin1String("manufacturer") ? article.manufacturer : key == QLatin1String("orderNumber") ? article.orderNumber : article.description;
		};
		for (const auto& [key, caption] : texts)
		{
			const QString argument = QString::fromLatin1(key);
			QLineEdit* field = new QLineEdit(articleText(device.article, argument), parent);
			field->setObjectName(QStringLiteral("properties.device.") + argument);
			connect(field, &QLineEdit::editingFinished, this, [this, field, argument, deviceId, current, articleText]() {
				const Device* now = current();
				if (now && field->text() != articleText(now->article, argument))
					edit(QStringLiteral("device.setArticle"), { { QStringLiteral("device"), qulonglong(deviceId) }, { argument, field->text() } });
			});
			form->addRow(caption, field);
			addEditor(field);
		}

		// Contacts: those the article offers (0 = not stated) and those placed, per kind as erc.tooManyContacts counts.
		// Only for a device with contacts (T-141); a stored count of another device stays, unshown.
		if (!takesContacts(project, block, deviceId))
			return;
		const ContactUse used = contactsUsed(project, block, deviceId);
		struct ContactKind
		{
			const char* key;		// object names and the erc.tooManyContacts kind
			const char* argument;	// of device.setArticle
			QString name;
			int used;
			int offered;
		};
		const ContactKind kinds[] = { { "no", "contactsNo", tr("NO"), used.no, device.article.contacts.no },
									  { "nc", "contactsNc", tr("NC"), used.nc, device.article.contacts.nc },
									  { "main", "contactsMain", tr("main"), used.main, device.article.contacts.main } };
		QWidget* offeredRow = new QWidget(parent);
		QHBoxLayout* offeredLayout = new QHBoxLayout(offeredRow);
		offeredLayout->setContentsMargins(0, 0, 0, 0);
		QWidget* usedRow = new QWidget(parent);
		QHBoxLayout* usedLayout = new QHBoxLayout(usedRow);
		usedLayout->setContentsMargins(0, 0, 0, 0);
		bool anyUsed = false;
		for (const ContactKind& kind : kinds)
		{
			const QString key = QString::fromLatin1(kind.key);
			const QString argument = QString::fromLatin1(kind.argument);
			QSpinBox* offered = new QSpinBox(offeredRow);
			offered->setObjectName(QStringLiteral("properties.device.offered.") + key);
			offered->setRange(0, DeviceContacts::maxCount);
			offered->setPrefix(kind.name + QStringLiteral(": "));
			offered->setSpecialValueText(kind.name + QStringLiteral(": -"));
			offered->setToolTip(tr("Contacts of this kind the article offers; - = not stated"));
			offered->setValue(kind.offered);
			connect(offered, &QSpinBox::editingFinished, this, [this, offered, argument, deviceId, before = kind.offered]() {
				if (offered->value() != before)
					edit(QStringLiteral("device.setArticle"), { { QStringLiteral("device"), qulonglong(deviceId) }, { argument, offered->value() } });
			});
			offeredLayout->addWidget(offered);
			addEditor(offered);

			if (kind.used == 0 && kind.offered == 0)
				continue;
			anyUsed = true;
			QLabel* usage = new QLabel(kind.offered > 0 ? tr("%1 %2 of %3").arg(kind.used).arg(kind.name).arg(kind.offered)
													   : tr("%1 %2").arg(kind.used).arg(kind.name),
									   usedRow);
			usage->setObjectName(QStringLiteral("properties.device.used.") + key);
			const bool over = kind.offered > 0 && kind.used > kind.offered;
			usage->setProperty("over", over);
			if (over)
			{
				setMessageStyle(usage, MessageTone::Warning, QStringLiteral("font-weight: bold;"));	// contacts over the article's count
				Diagnostic finding;
				finding.severity = Diagnostic::Severity::Warning;
				finding.source = Diagnostic::Source::Erc;
				finding.code = QStringLiteral("erc.tooManyContacts");
				finding.arguments = QStringList{ device.tag, key, QString::number(kind.used), QString::number(kind.offered) };
				usage->setToolTip(MessagesPanel::messageText(finding, false));
			}
			usedLayout->addWidget(usage);
		}
		if (!anyUsed)
			usedLayout->addWidget(new QLabel(tr("none"), usedRow));
		usedLayout->addStretch(1);
		form->addRow(tr("Contacts offered"), offeredRow);
		form->addRow(tr("Contacts used"), usedRow);
	}

	void PropertiesPanel::addCrossReferenceRows(QFormLayout* form, const Definition& block, const Instance& instance)
	{
		// Only where a text is drawn (T-111): a driver's mirror needs contacts, a follower's "/1.3" a driver.
		const std::shared_ptr<const CrossReferences> references = crossReferences(m_session.context().project, block);
		const DeviceCrossReference* device = references ? references->deviceOfInstance(instance.id()) : nullptr;
		if (!device)
			return;
		const Id id = instance.id();
		const bool driver = std::any_of(device->drivers.begin(), device->drivers.end(), [id](const CrossReferenceDriver& d) { return d.instance == id; });
		if (driver ? device->contacts.empty() : device->drivers.empty())
			return;
		QWidget* parent = form->parentWidget();
		const QString key = QStringLiteral("xref");
		const auto found = instance.texts.find(key);
		const InstanceText text = found != instance.texts.end() ? found->second : InstanceText();
		form->addRow(sectionLabel(driver ? tr("Contact mirror") : tr("Cross-reference"), parent));

		// T-220: shown or not, over the symbol's default for a driver's mirror (Delete on the selected mirror hides it).
		QCheckBox* shown = new QCheckBox(driver ? tr("Show contact mirror") : tr("Show cross-reference"), parent);
		shown->setObjectName("properties.xref.shown");
		const Project& project = m_session.context().project;
		shown->setChecked(driver ? contactMirrorShown(project, instance, project.settings.symbolStandard) : !text.hidden);
		shown->setToolTip(driver ? tr("Draws the contact mirror under the part. Select the mirror on the sheet and press Delete to hide it.")
								 : tr("Draws the reference to the coil (/sheet.column) beside the contact."));
		connect(shown, &QCheckBox::toggled, this, [this, id, key](bool on) {
			edit(QStringLiteral("edit.setInstanceText"), { { QStringLiteral("instance"), qulonglong(id) }, { QStringLiteral("key"), key }, { QStringLiteral("shown"), on } });
		});
		form->addRow(QString(), shown);
		addEditor(shown);

		QWidget* offsetRow = new QWidget(parent);
		QHBoxLayout* offsetLayout = new QHBoxLayout(offsetRow);
		offsetLayout->setContentsMargins(0, 0, 0, 0);
		const std::pair<const char*, double> axes[] = { { "x", text.offset.x() }, { "y", text.offset.y() } };
		for (const auto& [axis, value] : axes)
		{
			const QString argument = QString::fromLatin1(axis);
			QDoubleSpinBox* offset = new QDoubleSpinBox(offsetRow);
			offset->setObjectName(QStringLiteral("properties.xref.") + argument);
			offset->setRange(-kMaxTextOffset, kMaxTextOffset);
			offset->setDecimals(2);
			offset->setSingleStep(0.5);
			offset->setPrefix(argument + QStringLiteral(": "));
			offset->setValue(value);
			connect(offset, &QDoubleSpinBox::editingFinished, this, [this, offset, id, key, argument, before = value]() {
				if (offset->value() != before)
					edit(QStringLiteral("edit.setInstanceText"),
						 { { QStringLiteral("instance"), qulonglong(id) }, { QStringLiteral("key"), key }, { argument, offset->value() } });
			});
			offsetLayout->addWidget(offset);
			addEditor(offset);
		}
		form->addRow(tr("Offset (grid)"), offsetRow);
	}

	void PropertiesPanel::buildShared(QFormLayout* form, const Definition& block, const std::vector<const Instance*>& instances)
	{
		const Project& project = m_session.context().project;
		const QString lang = uiLanguage();
		const Definition* first = project.definition(instances.front()->definition);
		bool header = false;
		for (const ParameterDecl& parameter : first->parameters)
		{
			// Shown when every part has it with the same type and unit; editable only when it is editable on all.
			std::optional<ParameterDecl> shared = parameter;
			for (const Instance* instance : instances)
			{
				const ParameterDecl* other = project.definitionOf(*instance)->parameter(parameter.key);
				if (!other || other->exposure == Exposure::Hidden || other->defaultValue.index() != parameter.defaultValue.index() || other->unit != parameter.unit)
				{
					shared.reset();
					break;
				}
				if (other->exposure != Exposure::Editable)
					shared->exposure = Exposure::ReadOnly;
				if (!(other->choices == shared->choices))
					shared->choices.clear();
				if (other->minimum)
					shared->minimum = shared->minimum ? std::max(*shared->minimum, *other->minimum) : *other->minimum;
				if (other->maximum)
					shared->maximum = shared->maximum ? std::min(*shared->maximum, *other->maximum) : *other->maximum;
			}
			if (!shared)
				continue;
			if (!header)
				form->addRow(sectionLabel(tr("Parameters"), form->parentWidget()));
			header = true;
			addParameterRow(form, instances, *shared, lang, nullptr);
		}
		addActionRows(form, block, instances, lang);
	}

	void PropertiesPanel::addParameterRow(QFormLayout* form, const std::vector<const Instance*>& instances, const ParameterDecl& parameter, const QString& lang,
										  const Preview* preview)
	{
		const Project& project = m_session.context().project;
		QWidget* parent = form->parentWidget();
		const QString name = QStringLiteral("properties.parameter.") + parameter.key;
		std::vector<Id> ids;
		std::optional<ParameterValue> shown;
		bool mixed = false;
		for (const Instance* instance : instances)
		{
			ids.push_back(instance->id());
			const ParameterValue own = valueOf(*instance, *project.definitionOf(*instance)->parameter(parameter.key));
			if (!shown)
				shown = own;
			else if (!(*shown == own))
				mixed = true;
		}
		const ParameterValue value = *shown;
		const QString key = parameter.key;
		const bool simulating = m_session.context().simulating();
		// While simulating, a tunable parameter of the one shown part changes the running simulation (T-181).
		if (simulating && preview)
			if (QWidget* tunable = tunableEditor(parent, *instances.front(), parameter, lang))
			{
				tunable->setObjectName(name);
				const QString label = localized(parameter.label, lang);
				form->addRow(mnemonicSafe(label.isEmpty() ? parameter.key : label), tunable);
				return;
			}
		QWidget* editor = nullptr;
		QLabel* resolved = nullptr;	// formulas (T-078): the resolved value, grey, beside the field
		QLabel* problem = nullptr;	// under the field: a syntax error while typing, or why the value does not resolve

		if (const bool* on = std::get_if<bool>(&value))
		{
			QCheckBox* box = new QCheckBox(parent);
			box->setCheckState(mixed ? Qt::PartiallyChecked : *on ? Qt::Checked : Qt::Unchecked);	// a click from mixed checks it
			connect(box, &QCheckBox::checkStateChanged, this, [this, ids, key](Qt::CheckState state) {
				if (state != Qt::PartiallyChecked)
					commitParameter(ids, key, state == Qt::Checked);
			});
			editor = box;
		}
		else if (parameter.format == kColourFormat)
		{
			// A colour (T-163): the presets with a swatch, the value when it is none of them, and "Other colour..." that
			// opens a colour dialog. Each choice is one edit.setParameter.
			QComboBox* combo = new QComboBox(parent);
			const auto swatch = [](const QString& colour) {
				QPixmap pixmap(16, 16);
				pixmap.fill(QColor(colour));
				QPainter painter(&pixmap);
				painter.setPen(QColor(0, 0, 0, 110));
				painter.drawRect(0, 0, 15, 15);
				return QIcon(pixmap);
			};
			const QString* text = std::get_if<QString>(&value);
			const QString current = text ? text->trimmed().toLower() : QString();
			int index = -1;
			for (const ParameterChoice& choice : parameter.choices)
			{
				const QString* preset = std::get_if<QString>(&choice.value);
				if (!preset || !isColourValue(*preset))
					continue;
				const QString label = localized(choice.label, lang);
				combo->addItem(swatch(*preset), label.isEmpty() ? *preset : label, *preset);
				if (!mixed && preset->toLower() == current)
					index = combo->count() - 1;
			}
			if (!mixed && index < 0 && isColourValue(current))
			{
				combo->addItem(swatch(current), current, current);
				index = combo->count() - 1;
			}
			combo->addItem(tr("Other colour..."));	// no data: opens the dialog
			if (mixed)
				combo->setPlaceholderText(tr("mixed"));
			combo->setCurrentIndex(index);
			connect(combo, &QComboBox::currentIndexChanged, this, [this, combo, ids, key, index, current](int chosen) {
				if (chosen < 0)
					return;
				const QVariant data = combo->itemData(chosen);
				if (data.isValid())
				{
					commitParameter(ids, key, data);
					return;
				}
				const QPointer<QComboBox> guard = combo;
				QColorDialog dialog(isColourValue(current) ? QColor(current) : QColor(Qt::white), this);
				dialog.setObjectName(QStringLiteral("properties.colourDialog"));
				const bool accepted = dialog.exec() == QDialog::Accepted;
				if (guard)
				{
					const QSignalBlocker quiet(guard.data());
					guard->setCurrentIndex(index);
				}
				if (accepted)
					commitParameter(ids, key, dialog.selectedColor().name());
			});
			editor = combo;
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
			if (!mixed)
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
				combo->setEditText(mixed ? QString() : valueLabel(value, parameter.unit));
				if (mixed)
					combo->lineEdit()->setPlaceholderText(tr("mixed"));
				const ParameterDecl decl = parameter;
				connect(combo->lineEdit(), &QLineEdit::editingFinished, this, [this, combo, ids, decl, mixed]() {
					if (!mixed || !combo->currentText().trimmed().isEmpty())
						commitNumber(ids, decl, combo->currentText());
				});
			}
			else
			{
				if (mixed)
					combo->setPlaceholderText(tr("mixed"));
				else if (current < 0)
				{
					combo->addItem(valueLabel(value, parameter.unit), toVariant(value));
					current = combo->count() - 1;
				}
				combo->setCurrentIndex(current);
			}
			connect(combo, &QComboBox::currentIndexChanged, this, [this, combo, ids, key](int index) {
				if (index >= 0)
					commitParameter(ids, key, combo->itemData(index));
			});
			editor = combo;
		}
		else
		{
			QLineEdit* line = new QLineEdit(mixed ? QString() : valueLabel(value, parameter.unit), parent);
			if (mixed)
				line->setPlaceholderText(tr("mixed"));
			const ParameterDecl decl = parameter;
			connect(line, &QLineEdit::editingFinished, this, [this, line, ids, decl, mixed]() {
				if (mixed && line->text().isEmpty())
					return;
				if (isNumeric(decl))
					commitNumber(ids, decl, line->text());
				else
					commitParameter(ids, decl.key, line->text());
			});
			editor = line;
			if (isNumeric(parameter))
			{
				problem = new QLabel(parent);
				problem->setObjectName(name + QStringLiteral(".error"));
				problem->setWordWrap(true);
				setMessageStyle(problem, MessageTone::Error);
				problem->hide();
				if (preview && std::holds_alternative<Formula>(value))
				{
					resolved = new QLabel(parent);
					resolved->setObjectName(name + QStringLiteral(".resolved"));
					resolved->setEnabled(false);	// the palette's disabled text: grey in every theme
					resolved->hide();
				}
				// Syntax check while typing; the resolved value is stale then.
				const QPointer<QLabel> error = problem;
				const QPointer<QLabel> stale = resolved;
				connect(line, &QLineEdit::textEdited, this, [error, stale](const QString& text) {
					if (stale)
						stale->hide();
					const QString message = isFormulaEntry(text) ? syntaxError(text) : QString();
					if (error)
					{
						error->setText(message);
						error->setVisible(!message.isEmpty());
					}
				});
			}
		}

		editor->setObjectName(name);
		if (parameter.exposure == Exposure::Editable)
		{
			addEditor(editor);
			if (simulating)
				editor->setToolTip(parameter.tunable ? tr("Tunable: select only this part, in a view of the running circuit, to change it while the simulation runs.")
													 : tr("Not tunable: this value cannot change while the simulation runs. Stop the simulation to edit it."));
		}
		else
		{
			editor->setEnabled(false);
			editor->setToolTip(tr("Fixed by the part"));
		}
		// The resolved value of the one shown instance: grey for a formula; why not, when it does not resolve.
		if (preview && !mixed && problem)
		{
			const auto found = preview->values.find(key);
			if (found == preview->values.end())
			{
				problem->setText(preview->errorOf(key, value));
				problem->show();
			}
			else if (resolved)
			{
				const double* number = std::get_if<double>(&found->second);
				resolved->setText(QStringLiteral("= ") + (number ? quantityText(*number, parameter.unit) : valueText(found->second)));
				resolved->show();
			}
		}
		const QString label = localized(parameter.label, lang);
		if (!problem)
		{
			form->addRow(mnemonicSafe(label.isEmpty() ? parameter.key : label), editor);
			return;
		}
		QWidget* field = new QWidget(parent);
		QVBoxLayout* rows = new QVBoxLayout(field);
		rows->setContentsMargins(0, 0, 0, 0);
		rows->setSpacing(2);
		QHBoxLayout* top = new QHBoxLayout;
		top->addWidget(editor, 1);
		if (resolved)
			top->addWidget(resolved);
		rows->addLayout(top);
		rows->addWidget(problem);
		form->addRow(mnemonicSafe(label.isEmpty() ? parameter.key : label), field);
	}

	void PropertiesPanel::addOrphanRows(QFormLayout* form, const Definition& definition, const Instance& instance)
	{
		QWidget* parent = form->parentWidget();
		bool header = false;
		for (const auto& [key, value] : instance.parameters)
		{
			if (definition.parameter(key))
				continue;
			if (!header)
				form->addRow(sectionLabel(tr("Orphaned values"), parent));
			header = true;
			QWidget* row = new QWidget(parent);
			QHBoxLayout* layout = new QHBoxLayout(row);
			layout->setContentsMargins(0, 0, 0, 0);
			QLabel* shown = new QLabel(valueLabel(value, QString()), row);
			shown->setObjectName(QStringLiteral("properties.orphan.") + key);
			shown->setToolTip(tr("The part no longer declares this parameter; the value is kept until it is removed."));
			QPushButton* remove = new QPushButton(tr("Remove"), row);
			remove->setObjectName(QStringLiteral("properties.orphan.") + key + QStringLiteral(".remove"));
			const Id id = instance.id();
			const QString removed = key;
			connect(remove, &QPushButton::clicked, this, [this, id, removed]() {
				edit(QStringLiteral("block.removeParameterValue"), { { "instance", qulonglong(id) }, { "key", removed } });
			});
			layout->addWidget(shown, 1);
			layout->addWidget(remove);
			form->addRow(mnemonicSafe(key), row);
			addEditor(remove);
		}
	}

	void PropertiesPanel::addActionRows(QFormLayout* form, const Definition& block, const std::vector<const Instance*>& instances, const QString& lang)
	{
		const Project& project = m_session.context().project;
		QWidget* parent = form->parentWidget();
		std::vector<Id> ids;
		for (const Instance* instance : instances)
			ids.push_back(instance->id());
		bool header = false;
		for (const ActionDecl& action : project.definition(instances.front()->definition)->actions)
		{
			// Editable actions only (02 section 4): read-only and hidden bindings are fixed by the part.
			if (action.exposure != Exposure::Editable)
				continue;
			bool shared = true;
			bool overridden = false;
			bool mixed = false;
			std::optional<ActionBinding> binding;
			for (const Instance* instance : instances)
			{
				const ActionDecl* own = actionOf(*project.definitionOf(*instance), action.key);
				if (!own || own->exposure != Exposure::Editable)
				{
					shared = false;
					break;
				}
				overridden = overridden || instance->actions.count(action.key) > 0;
				const ActionBinding& current = bindingOf(*instance, *own);
				if (!binding)
					binding = current;
				else if (!(*binding == current))
					mixed = true;
			}
			if (!shared)
				continue;
			if (!header)
				form->addRow(sectionLabel(tr("Actions"), parent));
			header = true;
			const QString label = localized(action.label, lang);
			form->addRow(mnemonicSafe(label.isEmpty() ? action.key : label),
						 actionEditor(parent, block, ids, action.key, mixed ? ActionBinding() : *binding, mixed, overridden, action.type == ActionType::Analog));
			if (action.type == ActionType::Analog)
				addAnalogStartRow(form, instances, action, label.isEmpty() ? action.key : label);
		}
	}

	void PropertiesPanel::addAnalogStartRow(QFormLayout* form, const std::vector<const Instance*>& instances, const ActionDecl& action, const QString& label)
	{
		// The value the simulation starts with (T-193): the instance's, else the minimum, clamped as compile does. With
		// several instances the first one's; the tooltip says when they differ. Disabled while simulating (addEditor).
		const AnalogRange range = analogRange(action);
		const auto startOf = [&](const Instance& instance) {
			const auto found = instance.analogValues.find(action.key);
			return range.clamped(found != instance.analogValues.end() ? found->second : range.minimum);
		};
		const double value = startOf(*instances.front());
		const bool differ = std::any_of(instances.begin(), instances.end(), [&](const Instance* instance) { return startOf(*instance) != value; });
		QDoubleSpinBox* box = numberBox(form->parentWidget(), range.minimum, range.maximum, range.step, value, action.unit);
		box->setObjectName(QStringLiteral("properties.analogStart.") + action.key);
		box->setToolTip(differ ? tr("The value the simulation starts with. The selected parts start with different values; a change sets all of them.")
							   : tr("The value the simulation starts with."));
		std::vector<Id> ids;
		for (const Instance* instance : instances)
			ids.push_back(instance->id());
		const QString key = action.key;
		connect(box, &QDoubleSpinBox::valueChanged, this, [this, ids, key](double chosen) {
			edit(QStringLiteral("edit.setAnalogValue"), { { "instance", idList(ids) }, { "key", key }, { "value", chosen } });
		});
		form->addRow(mnemonicSafe(tr("%1 at start").arg(label)), box);
		addEditor(box);
	}

	QWidget* PropertiesPanel::tunableEditor(QWidget* parent, const Instance& instance, const ParameterDecl& parameter, const QString& lang)
	{
		const CommandContext& context = m_session.context();
		if (!parameter.tunable || parameterType(parameter) != ParameterType::Number || !context.runner)
			return nullptr;
		const std::optional<InstancePath> path = livePath(context, context.block, context.instancePath);
		if (!path)
			return nullptr;
		InstancePath component = *path;
		component.push_back(instance.id());
		const QString target = partTarget(component);
		const QString key = parameter.key;
		const QString name = target + QLatin1Char('.') + key;

		// The value: set here, else the last applied SetParameter, else the compiled one.
		std::optional<double> value;
		if (const auto own = m_tuned.find(name); own != m_tuned.end())
			value = own->second;
		if (!value)
		{
			const std::vector<Stimulus> log = context.runner->stimulusLog();
			for (auto it = log.rbegin(); it != log.rend() && !value; ++it)
				if (it->kind == Stimulus::Kind::SetParameter && it->target == component && it->action == key)
					value = it->amount;
		}
		if (!value)
		{
			const std::shared_ptr<const Frame> frame = m_frame ? m_frame : context.runner->frame();
			const int index = frame && frame->model ? frame->model->component(component) : -1;
			if (index >= 0)
			{
				const std::map<QString, LiteralValue>& parameters = frame->model->components[std::size_t(index)].parameters;
				const auto found = parameters.find(key);
				if (const double* number = found == parameters.end() ? nullptr : std::get_if<double>(&found->second))
					value = *number;
			}
		}
		if (!value)
			return nullptr;

		const auto commit = [this, target, key, name](double chosen) {
			if (edit(QStringLiteral("sim.setParameter"), { { "target", target }, { "key", key }, { "value", chosen } }))
				m_tuned[name] = chosen;
		};
		QWidget* editor = nullptr;
		if (std::any_of(parameter.choices.begin(), parameter.choices.end(), [](const ParameterChoice& choice) { return std::holds_alternative<double>(choice.value); }))
		{
			// The suggested values, and the current one when it is none of them.
			QComboBox* combo = new QComboBox(parent);
			int current = -1;
			for (const ParameterChoice& choice : parameter.choices)
			{
				const double* number = std::get_if<double>(&choice.value);
				if (!number)
					continue;
				const QString label = localized(choice.label, lang);
				combo->addItem(label.isEmpty() ? quantityText(*number, parameter.unit) : label, *number);
				if (*number == *value)
					current = combo->count() - 1;
			}
			if (current < 0)
			{
				combo->addItem(quantityText(*value, parameter.unit), *value);
				current = combo->count() - 1;
			}
			combo->setCurrentIndex(current);
			connect(combo, &QComboBox::activated, this, [combo, commit](int index) { commit(combo->itemData(index).toDouble()); });
			editor = combo;
		}
		else
		{
			const double high = parameter.maximum.value_or(std::max(1e6, std::abs(*value) * 100));
			const double low = parameter.minimum.value_or(-high);
			const double span = parameter.minimum && parameter.maximum ? high - low : std::abs(*value);
			QDoubleSpinBox* box = numberBox(parent, low, high, niceStep(span > 0 ? span : 100.0), *value, parameter.unit);
			connect(box, &QDoubleSpinBox::valueChanged, this, commit);
			editor = box;
		}
		editor->setToolTip(tr("Tunable: a change applies to the running simulation at once; the document does not change."));
		return editor;
	}

	void PropertiesPanel::addAnalogRows(QFormLayout* form, const Definition& definition, const Instance& instance, const QString& lang)
	{
		QWidget* parent = form->parentWidget();
		for (const ActionDecl& action : definition.actions)
		{
			if (action.type != ActionType::Analog)
				continue;
			const AnalogRange range = analogRange(action);
			Live::Analog entry;
			entry.ref.kind = SignalRef::Kind::Signal;
			entry.ref.path = m_live->path;
			entry.ref.instance = instance.id();
			entry.ref.name = action.key;
			const std::shared_ptr<const Frame> frame = m_frame || !m_session.context().runner ? m_frame : m_session.context().runner->frame();
			const std::optional<SignalValue> current = frame ? frame->value(entry.ref) : std::nullopt;
			const double* number = current ? std::get_if<double>(&*current) : nullptr;
			QDoubleSpinBox* box = numberBox(parent, range.minimum, range.maximum, range.step, number ? *number : range.minimum, action.unit);
			box->setObjectName(QStringLiteral("properties.analog.") + action.key);
			box->setToolTip(tr("Sets the value in the running simulation. The mouse wheel over the symbol, or a bound key pair, changes it by one step."));
			if (number)
				entry.shown = *number;
			entry.box = box;
			InstancePath component = m_live->path;
			component.push_back(instance.id());
			const QString target = partTarget(component) + QLatin1Char('.') + action.key;
			const std::size_t index = m_live->analog.size();
			connect(box, &QDoubleSpinBox::valueChanged, this, [this, target, index](double chosen) {
				if (edit(QStringLiteral("sim.input"), { { "target", target }, { "kind", QStringLiteral("analog") }, { "value", chosen } }) && m_live
					&& index < m_live->analog.size())
					m_live->analog[index].sentAt = m_frame ? m_frame->time : 0.0;
			});
			m_live->analog.push_back(entry);
			const QString label = localized(action.label, lang);
			form->addRow(mnemonicSafe(label.isEmpty() ? action.key : label), box);
		}
	}

	QWidget* PropertiesPanel::actionEditor(QWidget* parent, const Definition& block, const std::vector<Id>& ids, const QString& key, const ActionBinding& binding,
										   bool mixed, bool overridden, bool analog)
	{
		const QString name = QStringLiteral("properties.action.") + key;
		QWidget* box = new QWidget(parent);
		box->setObjectName(name);
		QVBoxLayout* layout = new QVBoxLayout(box);
		layout->setContentsMargins(0, 0, 0, 0);

		// The Device source (T-215): the action follows the drive of the device the part is linked to (Runtime step 2:
		// the OR of the device's drivers). Named with the linked device's tag; not offered on a driver, whose action
		// would follow its own drive and latch, nor on an analog action, which a device gives no value to.
		bool drivesItself = false;
		bool unlinked = false;
		QStringList linkedTags;
		for (Id id : ids)
		{
			const Instance* instance = block.instance(id);
			const Definition* part = instance ? m_session.context().project.definitionOf(*instance) : nullptr;
			drivesItself = drivesItself || (part && isDriver(*part));
			const Device* device = instance ? block.device(instance->device()) : nullptr;
			if (!device)
				unlinked = true;
			else if (!linkedTags.contains(device->tag))
				linkedTags.append(device->tag);
		}
		const bool deviceOffered = !drivesItself && !analog;
		const bool oneLinked = linkedTags.size() == 1 && !unlinked;
		const QString deviceText = oneLinked ? tr("Linked device (%1)").arg(linkedTags.front()) : linkedTags.isEmpty() ? tr("Device (not linked)") : tr("Linked device");
		QString deviceHelp;
		if (drivesItself)
			deviceHelp = tr("Linked device: not available, because this part drives its own device; the action would follow itself and latch.");
		else if (analog)
			deviceHelp = tr("Linked device: not available for a value, because a device has no value to follow.");
		else if (oneLinked)
			deviceHelp = tr("Linked device: follows the coil or drive of %1. The action is on while %1 is switched on; for example, a contact "
							"switches when the coil of %1 picks up.")
							 .arg(linkedTags.front());
		else
			deviceHelp = tr("Linked device: follows the coil or drive of the device the part is linked to; for example, a contact switches when "
							"the coil of K1 picks up. Link the part to a device under \"Bound to\" or by giving it the device's tag.");

		const bool pending = m_pending && m_pending->action == key;
		ActionBinding rows = binding;
		if (pending)
			rows.push_back(m_pending->source);
		for (size_t index = 0; index < rows.size(); ++index)
		{
			const ActionSource source = rows[index];
			const bool unsaved = index == binding.size();
			const QString prefix = name + QStringLiteral(".%1.").arg(index);
			// The binding with this row changed; the unsaved row waits until its source is complete.
			const auto change = [this, ids, key, binding, index, unsaved, analog](const ActionSource& changed) {
				// An added key row waits for its key; an analog one for both keys of the pair (T-181).
				if (unsaved && changed.kind == ActionSource::Kind::Key && (changed.key.isEmpty() || (analog && changed.keyDown.isEmpty())))
				{
					if (m_pending)
						m_pending->source = changed;
					scheduleRebuild();
					return;
				}
				ActionBinding next = binding;
				if (unsaved)
					next.push_back(changed);
				else
					next[index] = changed;
				if (!(next == binding))
					commitBinding(ids, key, next);
			};

			QWidget* row = new QWidget(box);
			QHBoxLayout* rowLayout = new QHBoxLayout(row);
			rowLayout->setContentsMargins(0, 0, 0, 0);
			QComboBox* kind = new QComboBox(row);
			kind->setObjectName(prefix + QStringLiteral("kind"));
			kind->addItem(analog ? tr("Mouse wheel") : tr("Mouse"), QStringLiteral("mouse"));
			kind->addItem(analog ? tr("Key pair") : tr("Key"), QStringLiteral("key"));
			kind->addItem(deviceText, QStringLiteral("device"));
			kind->setItemData(2, deviceHelp, Qt::ToolTipRole);
			if (QStandardItemModel* items = qobject_cast<QStandardItemModel*>(kind->model()))
				if (QStandardItem* item = items->item(2))
					item->setEnabled(deviceOffered);
			kind->setCurrentIndex(source.kind == ActionSource::Kind::Mouse ? 0 : source.kind == ActionSource::Kind::Key ? 1 : 2);
			kind->setToolTip((analog ? tr("Mouse wheel: over the symbol, one step per notch. Key pair: one key raises the value by a step, the other lowers it.")
									 : tr("Mouse: left button on the symbol. Key: a keyboard key."))
							 + QLatin1Char('\n') + deviceHelp);
			connect(kind, &QComboBox::currentIndexChanged, this, [change, source](int chosen) {
				ActionSource changed = source;
				changed.kind = chosen == 0 ? ActionSource::Kind::Mouse : chosen == 1 ? ActionSource::Kind::Key : ActionSource::Kind::Device;
				if (changed.kind != ActionSource::Kind::Key)
				{
					changed.key.clear();
					changed.keyDown.clear();
				}
				if (changed.kind == ActionSource::Kind::Device)
					changed.mode = ActionSource::Mode::Hold;
				change(changed);
			});
			rowLayout->addWidget(kind);
			addEditor(kind);

			if (source.kind == ActionSource::Kind::Key)
			{
				// One key edit; an analog action's key pair has two, up and down (T-181).
				const auto addKeyEdit = [&](bool down) {
					QKeySequenceEdit* keyEdit = new QKeySequenceEdit(QKeySequence(down ? source.keyDown : source.key, QKeySequence::PortableText), row);
					keyEdit->setObjectName(prefix + (down ? QStringLiteral("keyDown") : QStringLiteral("key")));
					keyEdit->setMaximumSequenceLength(1);
					keyEdit->setToolTip(!analog ? tr("Press the key") : down ? tr("Press the key that lowers the value") : tr("Press the key that raises the value"));
					connect(keyEdit, &QKeySequenceEdit::editingFinished, this, [keyEdit, change, source, down]() {
						if (keyEdit->keySequence().isEmpty())
							return;
						ActionSource changed = source;
						(down ? changed.keyDown : changed.key) = keyEdit->keySequence().toString(QKeySequence::PortableText);
						change(changed);
					});
					if (analog)
						rowLayout->addWidget(new QLabel(down ? tr("Down") : tr("Up"), row));
					rowLayout->addWidget(keyEdit, 1);
					addEditor(keyEdit);
				};
				addKeyEdit(false);
				if (analog)
					addKeyEdit(true);
			}
			if (source.kind != ActionSource::Kind::Device && !analog)
			{
				QComboBox* mode = new QComboBox(row);
				mode->setObjectName(prefix + QStringLiteral("mode"));
				mode->addItem(tr("Hold"), QStringLiteral("hold"));
				mode->addItem(tr("Toggle"), QStringLiteral("toggle"));
				mode->setCurrentIndex(source.mode == ActionSource::Mode::Toggle ? 1 : 0);
				mode->setToolTip(tr("Hold: on while pressed. Toggle: every press switches it."));
				connect(mode, &QComboBox::currentIndexChanged, this, [change, source](int chosen) {
					ActionSource changed = source;
					changed.mode = chosen == 1 ? ActionSource::Mode::Toggle : ActionSource::Mode::Hold;
					change(changed);
				});
				rowLayout->addWidget(mode);
				addEditor(mode);
			}
			else
				rowLayout->addStretch(1);
			QPushButton* remove = new QPushButton(tr("Remove"), row);
			remove->setObjectName(prefix + QStringLiteral("remove"));
			connect(remove, &QPushButton::clicked, this, [this, ids, key, binding, index, unsaved]() {
				if (unsaved)
				{
					m_pending.reset();
					scheduleRebuild();
					return;
				}
				ActionBinding next = binding;
				next.erase(next.begin() + std::ptrdiff_t(index));
				commitBinding(ids, key, next);
			});
			rowLayout->addWidget(remove);
			addEditor(remove);
			layout->addWidget(row);
		}
		// A help line under the rows while one of them follows the device.
		if (std::any_of(rows.begin(), rows.end(), [](const ActionSource& row) { return row.kind == ActionSource::Kind::Device; }))
		{
			QLabel* help = new QLabel(deviceHelp, box);
			help->setObjectName(name + QStringLiteral(".deviceHelp"));
			help->setWordWrap(true);
			layout->addWidget(help);
		}
		if (mixed)
		{
			QLabel* label = new QLabel(tr("mixed"), box);
			label->setObjectName(name + QStringLiteral(".mixed"));
			label->setToolTip(tr("The selected parts have different bindings; a change sets the same binding on all of them."));
			layout->addWidget(label);
		}
		else if (rows.empty())
			layout->addWidget(new QLabel(tr("none"), box));

		QWidget* buttons = new QWidget(box);
		QHBoxLayout* buttonLayout = new QHBoxLayout(buttons);
		buttonLayout->setContentsMargins(0, 0, 0, 0);
		QPushButton* add = new QPushButton(analog ? tr("Add key pair") : tr("Add key"), buttons);
		add->setObjectName(name + QStringLiteral(".add"));
		const QString focusName = name + QStringLiteral(".%1.key").arg(binding.size());
		connect(add, &QPushButton::clicked, this, [this, key, focusName]() {
			ActionSource source;
			source.kind = ActionSource::Kind::Key;
			m_pending = PendingSource{ key, source };
			m_focusAfterRebuild = focusName;
			scheduleRebuild();
		});
		QPushButton* reset = new QPushButton(tr("Reset to default"), buttons);
		reset->setObjectName(name + QStringLiteral(".reset"));
		connect(reset, &QPushButton::clicked, this, [this, ids, key]() { commitBinding(ids, key, std::nullopt); });
		buttonLayout->addWidget(add);
		buttonLayout->addWidget(reset);
		buttonLayout->addStretch(1);
		layout->addWidget(buttons);
		addEditor(add);
		addEditor(reset);
		add->setEnabled(!pending);
		reset->setEnabled(overridden);

		// Keys: a command shortcut (warning) and other instances with the same key (info).
		const Project& project = m_session.context().project;
		QStringList warnings;
		QStringList infos;
		std::vector<QKeySequence> keys;
		for (const ActionSource& source : binding)
			if (source.kind == ActionSource::Kind::Key)
				for (const QString& text : { source.key, source.keyDown })
					if (const QKeySequence sequence(text, QKeySequence::PortableText); !sequence.isEmpty())
						keys.push_back(sequence);
		for (const QKeySequence& sequence : keys)
		{
			const QString text = sequence.toString(QKeySequence::NativeText);
			if (const QString command = commandWithShortcut(sequence); !command.isEmpty())
				warnings.append(tr("%1 is also the shortcut of \"%2\"; while simulating, the action wins.").arg(text, command));
			QStringList others;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& other : sheet.instances())
				{
					const Definition* part = project.definitionOf(other);
					if (!part || std::find(ids.begin(), ids.end(), other.id()) != ids.end())
						continue;
					const bool uses = std::any_of(part->actions.begin(), part->actions.end(), [&other, &sequence](const ActionDecl& action) {
						const ActionBinding& sources = bindingOf(other, action);
						return std::any_of(sources.begin(), sources.end(), [&sequence](const ActionSource& candidate) {
							return candidate.kind == ActionSource::Kind::Key
								&& (keyOf(candidate) == sequence || (!candidate.keyDown.isEmpty() && QKeySequence(candidate.keyDown, QKeySequence::PortableText) == sequence));
						});
					});
					const Device* device = block.device(other.device());
					const QString otherName = device ? device->tag : QStringLiteral("#%1").arg(other.id());
					if (uses && !others.contains(otherName))
						others.append(otherName);
				}
			if (!others.isEmpty())
				infos.append(tr("%1 also operates %2.").arg(text, others.join(QStringLiteral(", "))));
		}
		if (!warnings.isEmpty())
		{
			QLabel* clash = new QLabel(warnings.join(QLatin1Char('\n')), box);
			clash->setObjectName(name + QStringLiteral(".clash"));
			clash->setWordWrap(true);
			setMessageStyle(clash, MessageTone::Warning);
			layout->addWidget(clash);
		}
		if (!infos.isEmpty())
		{
			QLabel* info = new QLabel(infos.join(QLatin1Char('\n')), box);
			info->setObjectName(name + QStringLiteral(".shared"));
			info->setWordWrap(true);
			layout->addWidget(info);
		}
		return box;
	}

	QString PropertiesPanel::commandWithShortcut(const QKeySequence& key) const
	{
		QStringList titles;
		if (m_hub)
		{
			for (QAction* action : m_hub->actions())
				if (action->shortcuts().contains(key) && !titles.contains(action->text()))
					titles.append(action->text());
		}
		else
		{
			for (const CommandInfo& info : m_session.registry().all())
				if (!info.defaultShortcut.isEmpty() && info.defaultShortcut == key)
					titles.append(ActionHub::titleOf(info));
		}
		return titles.join(QStringLiteral(", "));
	}

	void PropertiesPanel::buildLive(QFormLayout* form, const Definition& block, const Instance& instance)
	{
		const Project& project = m_session.context().project;
		const Definition* definition = project.definitionOf(instance);
		std::shared_ptr<const Frame> frame = m_frame;
		if (!frame && m_session.context().runner)
			frame = m_session.context().runner->frame();
		// The current view's instance of its block (T-070); none for a definition opened without an instance.
		const std::optional<InstancePath> path = livePath(m_session.context(), m_session.context().block, m_session.context().instancePath);
		if (!definition || !path)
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
		m_live->path = *path;
		m_live->instance = instance.id();
		InstancePath component = *path;
		component.push_back(instance.id());
		m_live->component = frame->model->component(component);
		m_live->form = form;
		addAnalogRows(form, *definition, instance, uiLanguage());
		const auto addText = [&](const char* name, const QString& label) {
			QLabel* text = new QLabel(parent);
			text->setObjectName(QStringLiteral("properties.live.text.") + QLatin1String(name));
			text->setWordWrap(true);
			form->addRow(label, text);
			return text;
		};
		const QString& behaviour = definition->behaviour;
		if (behaviour == Keys::kContact || behaviour == Keys::kCoil || behaviour == Keys::kLoad || behaviour == Keys::kMotor3
			|| behaviour == Keys::kSelector)
			m_live->state = addText("state", tr("State"));
		if (behaviour == Keys::kCoil || behaviour == Keys::kLoad || behaviour == Keys::kMotor3)
			m_live->voltage = addText("voltage", tr("Voltage"));
		if (behaviour == Keys::kCoil && m_live->component >= 0)
		{
			const auto& parameters = frame->model->components[std::size_t(m_live->component)].parameters;
			const auto timing = parameters.find(Keys::kTiming);
			const QString* kind = timing == parameters.end() ? nullptr : std::get_if<QString>(&timing->second);
			if (kind && (*kind == Keys::kOnDelay || *kind == Keys::kOffDelay))
				m_live->timer = addText("timer", tr("Timer"));
		}
		m_live->warning = addText("warning", tr("Warning"));
		const auto addEntry = [&](SignalRef ref, const QString& name, const QString& label, bool potential, bool logic = false) {
			QLabel* value = new QLabel(parent);
			value->setObjectName(name);
			form->addRow(mnemonicSafe(label), value);	// a signal or pin name (I-026)
			ref.path = m_live->path;
			m_live->entries.push_back({ ref, value, potential, logic });
			// T-173: the row's context menu adds the signal to the Scope panel; dragging it carries the notation there. Only
			// a signal the Scope can show (T-231, scopeable(): not an electrical potential or an analog signal).
			const QString notation = signalToText(project, m_session.context().simulationRoot, ref);
			ScopePanel::makeSignalSource(value, m_session, notation);
			if (QWidget* rowLabel = form->labelForField(value))
				ScopePanel::makeSignalSource(rowLabel, m_session, notation);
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
		for (const PinDecl& pin : pinsOf(project, *definition))
		{
			SignalRef ref;
			ref.kind = SignalRef::Kind::Potential;
			ref.instance = instance.id();
			ref.pin = pin.id();
			if (pin.domain == Keys::kLogic)
			{
				// T-201: a logic pin shows its net's value, with the signal type ("OUT (bit)").
				addEntry(ref, QStringLiteral("properties.live.pin.") + pin.name, tr("%1 (%2)").arg(pin.name, signalTypeOf(pin)), false, true);
				continue;
			}
			const QString terminal = block.terminal(project, { instance.id(), pin.id() });
			addEntry(ref, QStringLiteral("properties.live.pin.") + pin.name, tr("U %1").arg(terminal.isEmpty() ? pin.name : terminal), true);
		}

		// T-176: the Power group of a part that can take or deliver power (not a contact, terminal, earth, protective
		// device or selector, which are ideal connections). Not a Scope source: makeSignalSource takes only what the Scope
		// can show (T-231), and a measurement is analog.
		const std::vector<PinDecl> declared = pinsOf(project, *definition);
		const bool logicOnly = !declared.empty()
							   && std::all_of(declared.begin(), declared.end(), [](const PinDecl& pin) { return pin.domain == Keys::kLogic; });	// T-201
		const bool connection = behaviour == Keys::kContact || behaviour == Keys::kTerminal || behaviour == Keys::kEarth
								|| behaviour == Keys::kProtection || behaviour == Keys::kSelector || logicOnly;
		if (!connection && m_live->component >= 0 && !frame->model->components[std::size_t(m_live->component)].pins.empty())
		{
			form->addRow(sectionLabel(tr("Power"), parent));
			const std::pair<const QString*, QString> rows[] = { { &MeasureNames::kP, tr("Active power P") },
																 { &MeasureNames::kQ, tr("Reactive power Q") },
																 { &MeasureNames::kS, tr("Apparent power S") },
																 { &MeasureNames::kPf, tr("Power factor cos φ") } };
			for (std::size_t k = 0; k < m_live->power.size(); ++k)
			{
				QLabel* value = new QLabel(parent);
				value->setObjectName(QStringLiteral("properties.live.power.") + *rows[k].first);
				form->addRow(rows[k].second, value);
				m_live->power[k] = value;
			}
		}
	}

	void PropertiesPanel::updateLive()
	{
		if (!m_live || !m_frame || m_frame->model != m_live->model)
			return;
		for (Live::Analog& analog : m_live->analog)
		{
			const std::optional<SignalValue> value = m_frame->value(analog.ref);
			const double* number = value ? std::get_if<double>(&*value) : nullptr;
			// A change from elsewhere (the wheel, a key pair, a script) shows; a value typed here is not overwritten
			// until the frame shows it applied.
			if (!analog.box || !number || *number == analog.shown || m_frame->time <= analog.sentAt)
				continue;
			analog.shown = *number;
			const QSignalBlocker quiet(analog.box.data());
			analog.box->setValue(*number);
		}
		for (const Live::Entry& entry : m_live->entries)
		{
			if (!entry.label)
				continue;
			QString text;
			if (entry.logic)
			{
				const int net = m_frame->logicNet(entry.ref);
				text = net >= 0 && std::size_t(net) < m_frame->logicValues.size() ? logicValueText(m_frame->logicValues[std::size_t(net)])
																				   : QStringLiteral("-");
			}
			else
			{
				const std::optional<SignalValue> value = m_frame->value(entry.ref);
				text = !value ? QStringLiteral("-") : entry.potential ? valueText(*value) + QStringLiteral(" V") : valueText(*value);
			}
			if (entry.label->text() != text)
				entry.label->setText(text);
		}
		updateLiveTexts();
	}

	void PropertiesPanel::updateLiveTexts()
	{
		const Live& live = *m_live;
		const RuntimeModel& model = *m_frame->model;
		const RuntimeModel::Component* component = live.component >= 0 ? &model.components[std::size_t(live.component)] : nullptr;
		const auto setText = [](QLabel* label, const QString& text) {
			if (label && label->text() != text)
				label->setText(text);
		};
		const auto signal = [&](const QString& name) {
			SignalRef ref;
			ref.kind = SignalRef::Kind::Signal;
			ref.path = live.path;
			ref.instance = live.instance;
			ref.name = name;
			return m_frame->value(ref).value_or(SignalValue());
		};
		const auto flag = [&](const QString& name) {
			const SignalValue value = signal(name);
			const bool* on = std::get_if<bool>(&value);
			return on && *on;
		};
		const auto number = [&](const QString& name) {
			const SignalValue value = signal(name);
			const double* found = std::get_if<double>(&value);
			return found ? *found : 0.0;
		};
		// RMS voltage between pins a and b of the component (as the behaviours measure it).
		const auto across = [&](std::size_t a, std::size_t b) {
			if (!component || !m_frame->electrical || a >= component->nodes.size() || b >= component->nodes.size())
				return 0.0;
			const std::vector<NetworkSolver::Value>& nodes = m_frame->electrical->nodes;
			const std::size_t na = std::size_t(component->nodes[a]);
			const std::size_t nb = std::size_t(component->nodes[b]);
			if (na >= nodes.size() || nb >= nodes.size())
				return 0.0;
			NetworkSolver::Value value = nodes[na];
			value.dc -= nodes[nb].dc;
			value.ac -= nodes[nb].ac;
			return effective(value);
		};
		const QLocale locale;
		const QString behaviour = component ? component->behaviour : QString();

		if (behaviour == Keys::kContact)
			setText(live.state, flag(Keys::kClosed) ? tr("closed") : tr("open"));
		else if (behaviour == Keys::kSelector)
		{
			// T-164: position 0, I, II, ...
			const long long position = std::llround(number(Keys::kPosition));
			const QString roman[] = { QStringLiteral("0"), QStringLiteral("I"), QStringLiteral("II"), QStringLiteral("III"), QStringLiteral("IV") };
			setText(live.state, tr("position %1").arg(position >= 0 && position < 5 ? roman[position] : QString::number(position)));
		}
		else if (behaviour == Keys::kCoil || behaviour == Keys::kLoad)
		{
			const bool on = flag(Keys::kOn);
			setText(live.state, behaviour == Keys::kCoil ? (on ? tr("energised") : tr("off")) : (on ? tr("on") : tr("off")));
			setText(live.voltage, tr("%1 V across").arg(locale.toString(qlonglong(std::llround(across(0, 1))))));
		}
		else if (behaviour == Keys::kMotor3)
		{
			if (flag(Keys::kOn))
			{
				const QString direction = number(Keys::kSpeed) < 0 ? tr("counter-clockwise") : tr("clockwise");
				const SignalValue mode = signal(Keys::kMode);
				const QString* modeText = std::get_if<QString>(&mode);
				setText(live.state, modeText && *modeText == Keys::kStar	   ? tr("running in star (Y), %1").arg(direction)
									: modeText && *modeText == Keys::kDelta ? tr("running in delta (Δ), %1").arg(direction)
																			: tr("running, %1").arg(direction));
			}
			else
				setText(live.state, tr("stopped"));
			// Mean of the three windings: U1-U2 V1-V2 W1-W2 with six terminals, else U-V V-W W-U.
			const bool sixTerminals = component && component->pins.size() >= 7;
			const std::size_t windings[3][2] = { { 0, sixTerminals ? 3u : 1u }, { 1, sixTerminals ? 4u : 2u }, { 2, sixTerminals ? 5u : 0u } };
			double sum = 0;
			for (const auto& winding : windings)
				sum += across(winding[0], winding[1]);
			setText(live.voltage, tr("%1 V per winding").arg(locale.toString(qlonglong(std::llround(sum / 3)))));
		}
		if (live.timer && component)
		{
			const auto preset = component->parameters.find(Keys::kPreset);
			const double* seconds = preset == component->parameters.end() ? nullptr : std::get_if<double>(&preset->second);
			const double total = seconds ? *seconds : 0.0;
			const QString elapsed = locale.toString(number(Keys::kProgress) * total, 'f', 1);
			const QString presetText = quantityText(total, QString());
			setText(live.timer, flag(Keys::kOutput) ? tr("%1 / %2 s · output ON").arg(elapsed, presetText)
													: tr("%1 / %2 s · output off").arg(elapsed, presetText));
		}
		if (live.power[0] && live.component >= 0 && m_frame->electrical)
		{
			// T-176: consumer sign (a source reads negative P); cos phi "–" while the part takes no power.
			const std::optional<PartPower> power = partPower(model, *m_frame->electrical, live.component);
			const PartPower shown = power.value_or(PartPower());
			setText(live.power[0], measurementText(shown.p, QStringLiteral("W"), locale));
			setText(live.power[1], measurementText(shown.q, QStringLiteral("var"), locale));
			setText(live.power[2], measurementText(shown.s, QStringLiteral("VA"), locale));
			setText(live.power[3], shown.s >= 1e-6 ? measurementText(shown.pf, QString(), locale) : QString(QChar(0x2013)));
		}
		if (live.warning)
		{
			QStringList warnings;
			for (const Diagnostic& diagnostic : m_frame->active)
				for (const Diagnostic::Location& location : diagnostic.locations)
					if (location.element == live.instance && location.instancePath == live.path)
					{
						warnings.append(QString(QChar(0x26A0)) + QLatin1Char(' ') + MessagesPanel::messageText(diagnostic, false));
						break;
					}
			setText(live.warning, warnings.join(QLatin1Char('\n')));
			if (live.form)
				live.form->setRowVisible(live.warning.data(), !warnings.isEmpty());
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
			// An info note of a successful edit (edit.unusualTag, T-102).
			QStringList notes;
			for (const Diagnostic& diagnostic : result.diagnostics)
				if (diagnostic.severity == Diagnostic::Severity::Info)
					notes.append(MessagesPanel::messageText(diagnostic, false));
			note(notes.join(QLatin1Char('\n')));
			return true;
		}
		note(QString());
		refuse(messageOf(result));
		scheduleRebuild();	// the fields return to the model's values
		return false;
	}

	void PropertiesPanel::refuse(const QString& message)
	{
		m_message->setText(message);
		m_message->setVisible(!message.isEmpty());
	}

	void PropertiesPanel::note(const QString& message)
	{
		m_note->setText(message);
		m_note->setVisible(!message.isEmpty());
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

	void PropertiesPanel::commitNumber(const std::vector<Id>& instances, const ParameterDecl& parameter, const QString& text)
	{
		if (isFormulaEntry(text))
		{
			commitFormula(instances, parameter.key, text);
			return;
		}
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
		commitParameter(instances, parameter.key, *number);
	}

	bool PropertiesPanel::commitFormula(const std::vector<Id>& instances, const QString& key, const QString& text)
	{
		const QString entry = text.trimmed();
		if (const QString error = syntaxError(entry); !error.isEmpty())
		{
			// Refused here: no command runs, and the entry stays so it can be corrected.
			refuse(tr("The formula %1 is not valid: %2").arg(entry, error));
			QWidget* content = m_scroll->widget();
			if (QLabel* shown = content ? content->findChild<QLabel*>(QStringLiteral("properties.parameter.") + key + QStringLiteral(".error")) : nullptr)
			{
				shown->setText(error);
				shown->show();
			}
			return false;
		}
		commitParameter(instances, key, entry);
		return true;
	}

	void PropertiesPanel::commitParameter(const std::vector<Id>& instances, const QString& key, const QVariant& value)
	{
		const CommandContext& context = m_session.context();
		const Definition* block = context.project.definition(context.block);
		const std::optional<ParameterValue> wanted = enteredValue(value);
		if (!block || !wanted)
			return;
		// Unchanged on all: no command. No rebuild either: an editable combo's line edit also finishes when its popup
		// opens.
		bool changed = false;
		for (Id id : instances)
		{
			const Instance* current = block->instance(id);
			const Definition* definition = current ? context.project.definitionOf(*current) : nullptr;
			const ParameterDecl* parameter = definition ? definition->parameter(key) : nullptr;
			if (!parameter)
				return;
			changed = changed || !(valueOf(*current, *parameter) == *wanted);
		}
		if (changed)
			edit(QStringLiteral("edit.setParameter"), { { "instance", idList(instances) }, { "key", key }, { "value", value } });
	}

	void PropertiesPanel::commitBinding(const std::vector<Id>& instances, const QString& key, const std::optional<ActionBinding>& binding)
	{
		m_pending.reset();
		QVariantMap arguments{ { "instance", idList(instances) }, { "key", key } };
		if (binding)
			arguments.insert(QStringLiteral("binding"), bindingArgument(*binding));
		if (edit(QStringLiteral("edit.setActionBinding"), arguments))
			scheduleRebuild();	// also when the document did not change: the unsaved row goes
	}

	void PropertiesPanel::addEditor(QWidget* editor)
	{
		m_editors.emplace_back(editor);
	}
}

// @file OperateTool.cpp
// @brief OperateTool: mouse and key sources of the action bindings to sim.input, lock-press, reset of a tripped
// source, selection for inspection, pan on empty space, the hover probe, Ctrl+click on a page reference (T-158) and the
// part's menu with Add to Scope (T-173); the wheel and key pairs of analog actions (T-181).
#include "ui/OperateTool.h"
#include "model/Keys.h"
#include "simulation/Compile.h"
#include "simulation/SignalNotation.h"
#include "ui/CrossReferenceNavigation.h"
#include "ui/ScopePanel.h"
#include "ui/SheetView.h"
#include "ui/StatusBar.h"
#include "ui/Translations.h"
#include <QCoreApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <complex>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kPi = 3.14159265358979323846;
		constexpr double kZero = 1e-9;	// values below this read as 0

		// A wire or a label of a known kind of `block` (T-232: selectable while simulating, a net for the Scope).
		bool isNetElement(const Definition& block, Id element)
		{
			const Label* label = block.label(element);
			return block.wire(element) != nullptr || (label && label->kind != Label::Kind::Unknown);
		}
		constexpr int kWheelNotch = 120;	// QWheelEvent::angleDelta of one notch (eighths of a degree)
		constexpr double kMenuPress = 0.2;	// s of simulated time a momentary action stays on when pressed from the menu

		QString number(double value)
		{
			return QLocale().toString(std::abs(value) < kZero ? 0.0 : value, 'g', 4);
		}

		// "24 V", "230 V ∠ -120°", "230 V ∠ 0° + 12 V DC" (the AC phasors are RMS).
		QString quantityText(const NetworkSolver::Value& value, const QString& unit)
		{
			const double ac = std::abs(value.ac);
			if (ac < kZero)
				return number(value.dc) + QLatin1Char(' ') + unit;
			QString text = number(ac) + QLatin1Char(' ') + unit + QStringLiteral(" ∠ ") + number(std::round(std::arg(value.ac) * 180 / kPi))
						   + QChar(0x00B0);
			if (std::abs(value.dc) >= kZero)
				text += QStringLiteral(" + ") + number(value.dc) + QLatin1Char(' ') + unit + QStringLiteral(" DC");
			return text;
		}

		// "K1" (the device tag), else "#17".
		QString nameOf(const Definition& block, const Instance& instance)
		{
			const Device* device = block.device(instance.device());
			return device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(instance.id());
		}

		bool isKeyOnly(int key)
		{
			return key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Alt || key == Qt::Key_Meta || key == Qt::Key_unknown;
		}

		// The notation prefix of a part at `path` in the running model: "#3/#7/" (block levels by number), then "#17.".
		QString partPrefix(const InstancePath& path, Id instance)
		{
			QString prefix;
			for (Id level : path)
				prefix += QStringLiteral("#%1/").arg(level);
			return prefix + QStringLiteral("#%1.").arg(instance);
		}
	}

	OperateTool::OperateTool(ProjectSession& session)
		: m_session(session)
	{}

	void OperateTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		releaseHeld();
		release(m_locked);
		for (auto& [key, targets] : m_keysHeld)
			release(targets);
		m_keysHeld.clear();
		m_panning = false;
		m_menuPress = false;
		m_pageReference = 0;
		m_wheelRemainder = 0;
		m_expected.clear();
	}

	std::optional<InstancePath> OperateTool::livePathOf(const SheetView& view) const
	{
		return livePath(m_session.context(), view.block(), view.instancePath());
	}

	bool OperateTool::simulatingOn(const SheetView& view) const
	{
		return livePathOf(view).has_value();
	}

	bool OperateTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		const CommandContext& context = m_session.context();
		const std::optional<InstancePath> path = livePathOf(view);
		if (event->button() == Qt::RightButton && path)
		{
			m_menuPress = true;	// the release opens the menu (T-173)
			event->accept();
			return true;
		}
		if (event->button() != Qt::LeftButton || !path)
			return false;
		releaseHeld();	// a second button while one is held
		event->accept();

		// Ctrl+click on a page reference (T-158): its partner; nothing is operated.
		if (event->modifiers() == Qt::ControlModifier)
			if (const Id reference = pageReferenceUnder(view, event->position()); reference != 0 && m_jumps.follow(view, reference, &m_session))
			{
				m_pageReference = 0;	// the mouse is somewhere else on the sheet now; the next move finds what is there
				view.toolStateChanged();
				return true;
			}

		const Definition* block = context.project.definition(view.block());
		const Instance* instance = block ? block->instance(view.elementAt(event->position())) : nullptr;
		const Definition* part = instance ? context.project.definitionOf(*instance) : nullptr;

		// The next press after a lock-press releases it; on a locked part that is all it does.
		const QString prefix = instance ? partPrefix(*path, instance->id()) : QString();
		const bool onLocked = instance && std::any_of(m_locked.begin(), m_locked.end(), [&prefix](const QString& target) { return target.startsWith(prefix); });
		release(m_locked);
		if (onLocked)
			return true;

		const bool lock = event->modifiers().testFlag(Qt::ShiftModifier);
		bool operated = false;
		if (part)
		{
			// A tripped source: the press resets it.
			const std::shared_ptr<const Frame> frame = context.runner->frame();
			SignalRef tripped;
			tripped.path = *path;
			tripped.instance = instance->id();
			tripped.name = Keys::kTripped;
			const std::optional<SignalValue> trippedValue = frame ? frame->value(tripped) : std::nullopt;
			const bool hasReset = std::any_of(part->actions.begin(), part->actions.end(), [](const ActionDecl& action) { return action.key == Keys::kReset; });
			if (hasReset && trippedValue && std::holds_alternative<bool>(*trippedValue) && std::get<bool>(*trippedValue))
			{
				const QString target = prefix + Keys::kReset;
				if (m_session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true } }).ok)
					m_held.append(target);
				return true;
			}

			for (const ActionDecl& action : part->actions)
			{
				const auto custom = instance->actions.find(action.key);
				const ActionBinding& binding = custom != instance->actions.end() ? custom->second : action.defaultBinding;
				if (action.type == ActionType::Analog)
					continue;	// its mouse source is the wheel (T-181)
				for (const ActionSource& source : binding)
				{
					if (source.kind != ActionSource::Kind::Mouse)
						continue;
					const QString target = prefix + action.key;
					if (source.mode == ActionSource::Mode::Hold)
					{
						if (m_session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true } }).ok)
							(lock ? m_locked : m_held).append(target);
					}
					else
						m_session.run(QStringLiteral("sim.input"), { { "target", target }, { "kind", QStringLiteral("toggle") } });
					operated = true;
					break;	// one mouse source per action is enough
				}
			}
			if (!operated)
			{
				// Nothing to operate: select it for inspection (Properties panel, live values).
				m_session.setSelection({ instance->id() });
				return true;
			}
		}
		else if (const Id element = view.elementAt(event->position()); block && isNetElement(*block, element))
			m_session.setSelection({ element });	// T-232: a wire or label is selected (nothing to edit); the Scope highlights its net's lane
		if (!operated)
		{
			m_panning = true;
			m_panFrom = event->position();
		}
		return true;
	}

	bool OperateTool::mouseDoubleClick(SheetView& view, QMouseEvent* event)
	{
		if (event->button() != Qt::LeftButton || event->modifiers() != Qt::NoModifier || !simulatingOn(view))
			return false;
		// A cross-reference text (T-116): shows the place it names.
		if (const std::optional<CrossReferenceHit> reference = crossReferenceUnder(view, event->position());
			reference && followCrossReference(view, *reference, &m_session))
		{
			releaseHeld();
			m_panning = false;
			event->accept();
			return true;
		}
		if (!view.enterInstance(view.elementAt(event->position())))	// in place: no redirect while simulating (T-145)
			return false;	// not a block instance: a plain press
		releaseHeld();
		m_panning = false;
		event->accept();
		return true;
	}

	bool OperateTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (!m_panning)
		{
			// The page reference under the mouse names itself in the status hint (T-158); the event goes on to the view.
			const Id reference = simulatingOn(view) ? pageReferenceUnder(view, event->position()) : 0;
			if (reference != m_pageReference)
			{
				m_pageReference = reference;
				view.toolStateChanged();
			}
			return false;
		}
		view.setOrigin(view.origin() - (event->position() - m_panFrom) / view.pixelsPerGrid());
		m_panFrom = event->position();
		event->accept();
		return true;
	}

	bool OperateTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		if (event->button() == Qt::RightButton && m_menuPress)
		{
			m_menuPress = false;
			event->accept();
			if (QMenu* menu = contextMenu(view, event->position()))
			{
				menu->setAttribute(Qt::WA_DeleteOnClose);
				menu->popup(view.mapToGlobal(event->position().toPoint()));
			}
			return true;
		}
		if (event->button() != Qt::LeftButton || !simulatingOn(view))
			return false;
		releaseHeld();
		m_panning = false;
		event->accept();
		return true;
	}

	std::vector<OperateTool::KeyAction> OperateTool::keyActions(const QKeyEvent* event) const
	{
		std::vector<KeyAction> found;
		const CommandContext& context = m_session.context();
		const std::shared_ptr<const Frame> frame = context.simulating() ? context.runner->frame() : nullptr;
		if (!frame || !frame->model || isKeyOnly(event->key()))
			return found;
		const QKeyCombination pressed(event->modifiers() & ~Qt::KeypadModifier, Qt::Key(event->key()));
		const auto matches = [&pressed](const QString& key) {
			const QKeySequence sequence = QKeySequence::fromString(key, QKeySequence::PortableText);
			return sequence.count() == 1 && sequence[0] == pressed;
		};
		for (std::size_t c = 0; c < frame->model->components.size(); ++c)
		{
			const RuntimeModel::Component& component = frame->model->components[c];
			for (const auto& [action, binding] : component.actions)
			{
				const bool analog = component.analog.count(action) != 0;
				for (const ActionSource& source : binding)
				{
					if (source.kind != ActionSource::Kind::Key)
						continue;
					// An analog action's key pair (T-181): `key` steps up, `keyDown` down.
					const int steps = !analog ? 0 : matches(source.key) ? 1 : !source.keyDown.isEmpty() && matches(source.keyDown) ? -1 : 0;
					if (analog ? steps == 0 : !matches(source.key))
						continue;
					SignalRef ref;
					ref.path.assign(component.path.begin(), component.path.end() - 1);
					ref.instance = component.path.back();
					ref.name = action;
					const QString target = signalToText(context.project, context.simulationRoot, ref);
					if (!target.isEmpty())
						found.push_back({ target, source.mode == ActionSource::Mode::Toggle, steps, int(c), action });
					break;	// one matching source per action
				}
			}
		}
		return found;
	}

	bool OperateTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		return simulatingOn(view) && !keyActions(event).empty();
	}

	bool OperateTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (!simulatingOn(view))
			return false;
		const std::vector<KeyAction> actions = keyActions(event);
		if (actions.empty())
			return false;
		event->accept();
		// Analog key pairs adjust on every press, auto-repeat included (T-181).
		bool booleans = false;
		for (const KeyAction& action : actions)
		{
			if (action.steps != 0)
				adjust(view, action.component, action.action, action.target, action.steps);
			booleans = booleans || action.steps == 0;
		}
		if (!booleans || event->isAutoRepeat() || m_keysHeld.count(event->key()))
			return true;
		QStringList& held = m_keysHeld[event->key()];
		for (const KeyAction& action : actions)
		{
			if (action.steps != 0)
				continue;
			if (action.toggle)
				m_session.run(QStringLiteral("sim.input"), { { "target", action.target }, { "kind", QStringLiteral("toggle") } });
			else if (m_session.run(QStringLiteral("sim.input"), { { "target", action.target }, { "value", true } }).ok)
				held.append(action.target);
		}
		return true;
	}

	bool OperateTool::keyRelease(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		const auto held = m_keysHeld.find(event->key());
		if (held == m_keysHeld.end())
			return false;
		event->accept();
		if (event->isAutoRepeat())
			return true;
		release(held->second);
		m_keysHeld.erase(held);
		return true;
	}

	bool OperateTool::wheel(SheetView& view, QWheelEvent* event)
	{
		const CommandContext& context = m_session.context();
		const std::optional<InstancePath> path = livePathOf(view);
		if (!path || event->modifiers() != Qt::NoModifier)
			return false;
		const Definition* block = context.project.definition(view.block());
		const Instance* instance = block ? block->instance(view.elementAt(event->position())) : nullptr;
		const std::shared_ptr<const Frame> frame = instance ? context.runner->frame() : nullptr;
		if (!frame || !frame->model)
			return false;
		InstancePath componentPath = *path;
		componentPath.push_back(instance->id());
		const int component = frame->model->component(componentPath);
		if (component < 0)
			return false;
		// The analog actions with a mouse source in the running model's binding.
		const RuntimeModel::Component& running = frame->model->components[std::size_t(component)];
		QStringList actions;
		for (const auto& [key, analog] : running.analog)
		{
			CS_UNUSED(analog);
			const auto binding = running.actions.find(key);
			if (binding != running.actions.end()
				&& std::any_of(binding->second.begin(), binding->second.end(), [](const ActionSource& source) { return source.kind == ActionSource::Kind::Mouse; }))
				actions.append(key);
		}
		if (actions.isEmpty())
			return false;
		event->accept();
		m_wheelRemainder += event->angleDelta().y();
		const int steps = m_wheelRemainder / kWheelNotch;
		m_wheelRemainder -= steps * kWheelNotch;
		if (steps == 0)
			return true;
		for (const QString& action : actions)
		{
			SignalRef ref;
			ref.path = *path;
			ref.instance = instance->id();
			ref.name = action;
			const QString notation = signalToText(context.project, context.simulationRoot, ref);
			adjust(view, component, action, notation.isEmpty() ? partPrefix(*path, instance->id()) + action : notation, steps);
		}
		return true;
	}

	void OperateTool::adjust(const SheetView& view, int component, const QString& action, const QString& target, int steps)
	{
		const CommandContext& context = m_session.context();
		if (!m_session.run(QStringLiteral("sim.input"), { { "target", target }, { "kind", QStringLiteral("adjust") }, { "steps", steps } }).ok)
			return;
		const std::shared_ptr<const Frame> frame = context.runner ? context.runner->frame() : nullptr;
		if (!frame || !frame->model || component < 0 || std::size_t(component) >= frame->model->components.size())
			return;
		const RuntimeModel::Component& running = frame->model->components[std::size_t(component)];
		const auto analog = running.analog.find(action);
		if (analog == running.analog.end())
			return;
		// The value expected once a step applies the stimuli: the frame's, plus what was sent since the last step.
		SignalRef ref;
		ref.path.assign(running.path.begin(), running.path.end() - 1);
		ref.instance = running.path.back();
		ref.name = action;
		const std::optional<SignalValue> shown = frame->value(ref);
		const double* number = shown ? std::get_if<double>(&*shown) : nullptr;
		double value = number ? *number : analog->second.initial;
		if (const auto expected = m_expected.find(target); expected != m_expected.end() && expected->second.frameTime == frame->time)
			value = expected->second.value;
		value = analog->second.range.clamped(value + steps * analog->second.range.step);
		m_expected[target] = { value, frame->time };

		// "R1 Wiper position: 45 %"
		const Definition* part = context.project.definition(running.definition);
		QString label;
		QString unit;
		if (part)
			for (const ActionDecl& decl : part->actions)
				if (decl.key == action)
				{
					label = localized(decl.label, uiLanguage());
					unit = decl.unit;
				}
		const qsizetype dot = target.lastIndexOf(QLatin1Char('.'));
		const QString name = dot > 0 ? target.left(dot) : target;
		QString text = QLocale().toString(std::abs(value) < kZero ? 0.0 : value, 'g', 6);
		if (!unit.isEmpty())
			text += QLatin1Char(' ') + unit;
		StatusBar::showValue(&view, tr("%1 %2: %3").arg(name, label.isEmpty() ? action : label, text));
	}

	void OperateTool::mouseLeave(SheetView& view)
	{
		if (m_pageReference == 0)
			return;
		m_pageReference = 0;
		view.toolStateChanged();
	}

	void OperateTool::release(QStringList& targets)
	{
		if (m_session.context().simulating())
			for (const QString& target : targets)
				m_session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", false } });
		targets.clear();
	}

	void OperateTool::releaseHeld()
	{
		release(m_held);
	}

	QCursor OperateTool::cursor() const
	{
		return QCursor(Qt::PointingHandCursor);
	}

	QString OperateTool::statusHint() const
	{
		if (const QString hint = pageReferenceHint(m_session.context().project.definition(m_session.context().block), m_pageReference); !hint.isEmpty())
			return hint;
		return tr("Click a part to operate it (Shift+click holds it), or to inspect it; drag empty space to pan");
	}

	QString OperateTool::toolTip(const SheetView& view, const QPointF& position) const
	{
		const CommandContext& context = m_session.context();
		const Definition* block = context.project.definition(view.block());
		const std::optional<InstancePath> path = livePathOf(view);
		if (!path || !block)
			return QString();
		const std::shared_ptr<const Frame> frame = context.runner->frame();
		if (!frame)
			return QString();
		const double tolerance = std::max(0.3, 4 / view.pixelsPerGrid());
		return probeText(probe(*frame, context.project, *block, view.sheet(), *path, view.toGrid(position), tolerance, std::max(0.4, 6 / view.pixelsPerGrid())),
						 context.project, *block);
	}

	QString OperateTool::probeText(const ProbeResult& probe, const Project& project, const Definition& block)
	{
		QStringList lines;
		const Instance* instance = probe.instance ? block.instance(probe.instance) : nullptr;
		switch (probe.kind)
		{
		case ProbeResult::Kind::None:
			return QString();
		case ProbeResult::Kind::Pin:
		{
			QString terminal = instance ? block.terminal(project, PinRef{ probe.instance, probe.pin }) : QString();
			if (terminal.isEmpty())
				if (const Definition* part = instance ? project.definitionOf(*instance) : nullptr)
					for (const PinDecl& pin : pinsOf(project, *part))
						if (pin.id() == probe.pin)
							terminal = pin.name;
			lines.append(tr("Pin %1").arg((instance ? nameOf(block, *instance) : QString()) + QLatin1Char('.') + terminal));
			break;
		}
		case ProbeResult::Kind::Wire:
			lines.append(probe.member.isEmpty() ? tr("Wire") : tr("Bus wire, member %1").arg(probe.member));
			break;
		case ProbeResult::Kind::Part:
		{
			const Definition* part = instance ? project.definitionOf(*instance) : nullptr;
			QString title = instance ? nameOf(block, *instance) : QString();
			if (part)
				title += QStringLiteral(" (") + localized(part->name, uiLanguage()) + QLatin1Char(')');
			lines.append(title);
			break;
		}
		}
		// T-201: a logic pin or wire shows its net's type and value.
		if (probe.logic)
			lines.append(tr("Logic (%1): %2").arg(probe.logicType, logicValueText(*probe.logic)));
		if (probe.potential)
			lines.append(tr("Potential: %1").arg(quantityText(*probe.potential, QStringLiteral("V")))
						 + (probe.label.isEmpty() ? QString() : QStringLiteral(" (") + probe.label + QLatin1Char(')')));
		if (probe.current)
			lines.append(tr("Current into the pin: %1").arg(quantityText(*probe.current, QStringLiteral("A"))));
		for (const auto& [name, value] : probe.values)
			lines.append(name + QStringLiteral(": ") + valueText(value));
		// T-176: the power of a part that takes or delivers some; P, Q, S and cos phi when it carries AC.
		if (probe.power && probe.power->s >= 1e-6)
		{
			const PartPower& power = *probe.power;
			if (power.ac)
				lines.append(tr("Power: P %1, Q %2, S %3, cos φ %4")
								 .arg(measurementText(power.p, QStringLiteral("W")), measurementText(power.q, QStringLiteral("var")),
									  measurementText(power.s, QStringLiteral("VA")), measurementText(power.pf, QString())));
			else
				lines.append(tr("Power: P %1").arg(measurementText(power.p, QStringLiteral("W"))));
		}
		return lines.join(QLatin1Char('\n'));
	}

	QMenu* OperateTool::contextMenu(SheetView& view, const QPointF& viewport)
	{
		const CommandContext& context = m_session.context();
		const std::optional<InstancePath> path = livePathOf(view);
		const Definition* block = path ? context.project.definition(view.block()) : nullptr;
		const Id hit = block ? view.elementAt(viewport) : 0;
		const Instance* instance = block ? block->instance(hit) : nullptr;
		const Definition* part = instance ? context.project.definitionOf(*instance) : nullptr;
		if (!part && block && isNetElement(*block, hit))
		{
			// T-232: a wire or label of a logic net: Add to Scope with the net's notation.
			const QString net = ScopePanel::netNotation(context, view.block(), view.instancePath(), hit);
			if (net.isEmpty())
				return nullptr;
			m_session.setSelection({ hit });
			QMenu* menu = new QMenu(&view);
			menu->setObjectName(QStringLiteral("operate.contextMenu"));
			QAction* add = menu->addAction(tr("Add %1 to Scope").arg(net));
			add->setObjectName(QStringLiteral("operate.menu.scope.net"));
			ProjectSession& session = m_session;
			QObject::connect(add, &QAction::triggered, menu, [&session, net]() { session.run(QStringLiteral("scope.add"), { { QStringLiteral("signal"), net } }); });
			return menu;
		}
		if (!part)
			return nullptr;
		// The part's signals the Scope can show (T-231: booleans and enumerations, not the analog ones).
		QStringList signalList;
		if (const QStringList* signalNames = behaviourSignals(part->behaviour))
			for (const QString& name : *signalNames)
			{
				SignalRef ref;
				ref.path = *path;
				ref.instance = instance->id();
				ref.name = name;
				if (scopeable(context.project, context.simulationRoot, ref))
					signalList.append(name);
			}

		// The notation of a signal or action of the part ("Q1.output"; "#17.output" for a part without a tag).
		const auto notationOf = [&](const QString& name) {
			SignalRef ref;
			ref.path = *path;
			ref.instance = instance->id();
			ref.name = name;
			const QString text = signalToText(context.project, context.simulationRoot, ref);
			return text.isEmpty() ? partPrefix(*path, instance->id()) + name : text;
		};

		// The on/off actions a hand operates (I-048), bound or not: not hidden and not driven by the device. Toggle when
		// a mouse or key source of the binding toggles, else momentary; a bound key shows as the entry's shortcut text.
		struct Operable
		{
			QString key;
			QString text;
			QString shortcut;
			bool toggle = false;
		};
		std::vector<Operable> operable;
		for (const ActionDecl& action : part->actions)
		{
			if (action.type != ActionType::Boolean || action.exposure == Exposure::Hidden)
				continue;
			const auto custom = action.exposure == Exposure::Editable ? instance->actions.find(action.key) : instance->actions.end();
			const ActionBinding& binding = custom != instance->actions.end() ? custom->second : action.defaultBinding;
			if (std::any_of(binding.begin(), binding.end(), [](const ActionSource& source) { return source.kind == ActionSource::Kind::Device; }))
				continue;
			Operable entry;
			entry.key = action.key;
			entry.text = localized(action.label, uiLanguage());
			if (entry.text.isEmpty())
				entry.text = action.key;
			for (const ActionSource& source : binding)
			{
				entry.toggle = entry.toggle || source.mode == ActionSource::Mode::Toggle;
				if (source.kind == ActionSource::Kind::Key && entry.shortcut.isEmpty())
					entry.shortcut = QKeySequence(source.key, QKeySequence::PortableText).toString(QKeySequence::NativeText);
			}
			operable.push_back(entry);
		}
		// T-201: the logic pins of the part, as Scope lanes ("K1.OUT": the pin's net).
		QStringList logicNotations;
		QStringList logicNames;
		for (const PinDecl& pin : pinsOf(context.project, *part))
		{
			if (pin.domain != Keys::kLogic)
				continue;
			SignalRef ref;
			ref.path = *path;
			ref.kind = SignalRef::Kind::Potential;
			ref.instance = instance->id();
			ref.pin = pin.id();
			const QString text = signalToText(context.project, context.simulationRoot, ref);
			if (text.isEmpty() || !scopeable(context.project, context.simulationRoot, ref))
				continue;
			logicNotations.append(text);
			logicNames.append(pin.name);
		}
		if (operable.empty() && signalList.isEmpty() && logicNotations.isEmpty())
			return nullptr;
		m_session.setSelection({ instance->id() });	// the Properties panel shows its live values

		QMenu* menu = new QMenu(&view);
		menu->setObjectName(QStringLiteral("operate.contextMenu"));
		ProjectSession& session = m_session;
		for (const Operable& entry : operable)
		{
			QAction* item = menu->addAction(entry.shortcut.isEmpty() ? entry.text : entry.text + QLatin1Char('\t') + entry.shortcut);
			item->setObjectName(QStringLiteral("operate.menu.action.") + entry.key);
			const QString target = notationOf(entry.key);
			if (entry.toggle)
				QObject::connect(item, &QAction::triggered, menu, [&session, target]() {
					session.run(QStringLiteral("sim.input"), { { "target", target }, { "kind", QStringLiteral("toggle") } });
				});
			else
				QObject::connect(item, &QAction::triggered, menu, [&session, target]() {
					// A short press: on at the next step, off kMenuPress simulated seconds after the time shown.
					if (!session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true } }).ok)
						return;
					const std::shared_ptr<const Frame> frame = session.context().runner ? session.context().runner->frame() : nullptr;
					session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", false }, { "time", (frame ? frame->time : 0.0) + kMenuPress } });
				});
		}
		if (signalList.isEmpty() && logicNotations.isEmpty())
			return menu;
		if (!operable.empty())
			menu->addSeparator();

		// The notations, as the Scope panel shows them: the signals, then the logic pins (T-201).
		QStringList notations;
		QStringList entryNames;
		for (const QString& signal : signalList)
		{
			notations.append(notationOf(signal));
			entryNames.append(signal);
		}
		notations.append(logicNotations);
		for (const QString& name : logicNames)
			entryNames.append(QStringLiteral("pin.") + name);
		QMenu* scope = menu->addMenu(tr("Add to Scope"));
		scope->setObjectName(QStringLiteral("operate.menu.scope"));
		scope->menuAction()->setObjectName(QStringLiteral("operate.menu.scope"));
		const auto add = [&session](const QStringList& names) {
			for (const QString& name : names)
				session.run(QStringLiteral("scope.add"), { { QStringLiteral("signal"), name } });
		};
		if (notations.size() > 1)
		{
			QAction* all = scope->addAction(tr("All Signals"));
			all->setObjectName(QStringLiteral("operate.menu.scope.all"));
			QObject::connect(all, &QAction::triggered, menu, [add, notations]() { add(notations); });
			scope->addSeparator();
		}
		for (qsizetype k = 0; k < notations.size(); ++k)
		{
			QAction* entry = scope->addAction(notations[k]);
			entry->setObjectName(QStringLiteral("operate.menu.scope.") + entryNames.at(k));
			const QString notation = notations[k];
			QObject::connect(entry, &QAction::triggered, menu, [add, notation]() { add({ notation }); });
		}
		return menu;
	}
}

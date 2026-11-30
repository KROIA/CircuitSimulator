// @file PartCommands.cpp
// @brief part.new, definition.setSymbol, part.setPins, definition.setParameters, definition.setActions,
// definition.setInfo and query.behaviours (T-106).
#include "PartCommands.h"
#include "BlockParameterCommands.h"
#include "edit/PartOperations.h"
#include "file/ProjectFile.h"
#include "model/Keys.h"
#include "simulation/Compile.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QKeySequence>
#include <QRegularExpression>
#include <QStringList>
#include <cmath>
#include <optional>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;
		constexpr unsigned kQuery = CommandFlag::EditMode | CommandFlag::SimulationMode | CommandFlag::Query;

		const QStringList kDomains = { Keys::kElectrical,		  QStringLiteral("logic"),		QStringLiteral("pneumatic"),
									   QStringLiteral("hydraulic"), QStringLiteral("mechanical"), QStringLiteral("electronics") };

		CommandResult failure(Diagnostic::Source source, const QString& code, const QStringList& arguments)
		{
			Diagnostic diagnostic;
			diagnostic.source = source;
			diagnostic.code = code;
			diagnostic.arguments = arguments;
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		CommandResult badArgument(const QString& command, const QString& argument)
		{
			return failure(Diagnostic::Source::Command, QStringLiteral("command.badArgument"), { command, argument });
		}

		CommandResult editFailure(const QString& code, const QStringList& arguments)
		{
			return failure(Diagnostic::Source::Edit, code, arguments);
		}

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
		}

		QString idText(const QUuid& id)
		{
			return id.toString(QUuid::WithoutBraces);
		}

		// A definition by id text, else by English name.
		const Definition* findDefinition(const Project& project, const QString& text)
		{
			if (const Definition* byId = project.definition(QUuid::fromString(text)))
				return byId;
			for (const auto& entry : project.definitions())
				if (localized(entry.second.name, QStringLiteral("en")) == text)
					return &entry.second;
			return nullptr;
		}

		// Runs `change` in one transaction labelled with the command id; nullopt from `change` means it refused.
		template<typename Change>
		CommandResult commitEdit(CommandContext& context, const QString& id, Change change)
		{
			Transaction transaction(context.project, id);
			const std::optional<QVariant> data = change(transaction);
			if (!data)
			{
				if (transaction.refusal())
				{
					CommandResult result;
					result.ok = false;
					result.diagnostics.push_back(*transaction.refusal());
					return result;
				}
				return editFailure(QStringLiteral("edit.refused"), { id });
			}
			CommitResult commit = transaction.commit();
			CommandResult result;
			if (!commit.errors.empty())
			{
				result.ok = false;
				result.diagnostics = std::move(commit.errors);
				return result;
			}
			result.data = *data;
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}

		std::optional<QVariant> done(bool ok)
		{
			return ok ? std::optional<QVariant>(QVariant()) : std::nullopt;
		}

		// The `definition` argument; nullptr with `refused` set (edit.unknownDefinition) when it names nothing.
		const Definition* definitionArgument(const CommandContext& context, const Args& args, CommandResult& refused)
		{
			const QString text = args.value(QStringLiteral("definition")).toString();
			const Definition* found = findDefinition(context.project, text);
			if (!found)
				refused = editFailure(QStringLiteral("edit.unknownDefinition"), { text });
			return found;
		}

		bool isWhole(const QVariant& value)
		{
			bool ok = false;
			const double number = value.toDouble(&ok);
			return ok && value.typeId() != QMetaType::QString && value.typeId() != QMetaType::Bool && std::isfinite(number) && number == std::floor(number)
				&& std::abs(number) < 1e9;
		}

		QVariant variantOf(const ParameterValue& value)
		{
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QVariant(QLatin1Char('=') + formula->text);
			return std::visit([](const auto& literal) { return QVariant::fromValue(literal); }, *literalOf(value));
		}

		QString exposureText(Exposure exposure)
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

		std::optional<Exposure> exposureOf(const QVariant& value)
		{
			const QString text = value.typeId() == QMetaType::QString ? value.toString() : QString();
			if (text == QLatin1String("editable"))
				return Exposure::Editable;
			if (text == QLatin1String("readOnly"))
				return Exposure::ReadOnly;
			if (text == QLatin1String("hidden"))
				return Exposure::Hidden;
			return std::nullopt;
		}

		QString typeText(ParameterType type)
		{
			switch (type)
			{
			case ParameterType::Number:
				break;
			case ParameterType::Integer:
				return QStringLiteral("integer");
			case ParameterType::Boolean:
				return QStringLiteral("boolean");
			case ParameterType::Choice:
				return QStringLiteral("choice");
			case ParameterType::Text:
				return QStringLiteral("text");
			}
			return QStringLiteral("number");
		}

		// A list of action sources {kind: mouse|key|device, mode?: hold|toggle, key?, keyDown?}; nullopt for anything else.
		// keyDown (T-192) belongs to a key source only: the key that lowers an analog action.
		std::optional<ActionBinding> bindingArgument(const QVariant& value)
		{
			if (value.typeId() != QMetaType::QVariantList)
				return std::nullopt;
			ActionBinding binding;
			for (const QVariant& item : value.toList())
			{
				if (item.typeId() != QMetaType::QVariantMap)
					return std::nullopt;
				const QVariantMap map = item.toMap();
				for (auto it = map.begin(); it != map.end(); ++it)
					if (it.key() != QLatin1String("kind") && it.key() != QLatin1String("mode") && it.key() != QLatin1String("key")
						&& it.key() != QLatin1String("keyDown"))
						return std::nullopt;
				ActionSource source;
				const QString kind = map.value(QStringLiteral("kind")).toString();
				if (kind == QLatin1String("mouse"))
					source.kind = ActionSource::Kind::Mouse;
				else if (kind == QLatin1String("key"))
					source.kind = ActionSource::Kind::Key;
				else if (kind == QLatin1String("device"))
					source.kind = ActionSource::Kind::Device;
				else
					return std::nullopt;
				const QString mode = map.value(QStringLiteral("mode"), QStringLiteral("hold")).toString();
				if (mode != QLatin1String("hold") && mode != QLatin1String("toggle"))
					return std::nullopt;
				source.mode = mode == QLatin1String("toggle") ? ActionSource::Mode::Toggle : ActionSource::Mode::Hold;
				source.key = map.value(QStringLiteral("key")).toString().trimmed();
				if ((source.kind == ActionSource::Kind::Key) == source.key.isEmpty())
					return std::nullopt;	// a key source needs its key, the others have none
				if (map.contains(QStringLiteral("keyDown")))
				{
					if (map.value(QStringLiteral("keyDown")).typeId() != QMetaType::QString || source.kind != ActionSource::Kind::Key)
						return std::nullopt;
					source.keyDown = map.value(QStringLiteral("keyDown")).toString().trimmed();
				}
				binding.push_back(source);
			}
			return binding;
		}

		// The first rule of `shapes` (groups included) that reads a signal not in `signalNames`: its JSON pointer below
		// `path`; empty when there is none.
		QString unknownSignal(const std::vector<SymbolShape>& shapes, const QString& path, const QStringList& signalNames)
		{
			for (std::size_t s = 0; s < shapes.size(); ++s)
			{
				const QString at = path + QStringLiteral("/%1").arg(s);
				const SymbolShape& shape = shapes[s];
				for (std::size_t r = 0; r < shape.rules.size(); ++r)
				{
					const SymbolRule& rule = shape.rules[r];
					const QString rulePath = at + QStringLiteral("/rules/%1").arg(r);
					if (rule.kind == SymbolRule::Kind::State)
					{
						for (std::size_t k = 0; k < rule.states.size(); ++k)
							if (!signalNames.contains(rule.states[k].when.signal))
								return rulePath + QStringLiteral("/states/%1/when/signal").arg(k);
					}
					else if (rule.kind != SymbolRule::Kind::Unknown && !signalNames.contains(rule.signal))
						return rulePath + QStringLiteral("/signal");
				}
				const QString inner = unknownSignal(shape.shapes, at + QStringLiteral("/shapes"), signalNames);
				if (!inner.isEmpty())
					return inner;
			}
			return QString();
		}

		QString numberText(double value)
		{
			return QString::number(value, 'g', 12);
		}

		// The optional number `field` of `record` into `target`: a finite number sets it, null clears it, absent keeps
		// it. False for anything else.
		bool optionalNumberField(const QVariantMap& record, const char* field, std::optional<double>& target)
		{
			if (!record.contains(QLatin1String(field)))
				return true;
			const QVariant value = record.value(QLatin1String(field));
			if (value.isNull())
			{
				target.reset();
				return true;
			}
			bool ok = false;
			const double number = value.toDouble(&ok);
			if (!ok || value.typeId() == QMetaType::QString || value.typeId() == QMetaType::Bool || !std::isfinite(number))
				return false;
			target = number;
			return true;
		}

		// The analog fields of an action record (T-192): type (boolean|analog; it must be the behaviour's), min, max,
		// step (number, null clears), unit (text, empty clears) and keyDown on the sources. `own` is the behaviour's
		// declaration (null when it has none). The refusal, else nullopt.
		std::optional<CommandResult> analogFields(const QString& id, const QVariantMap& record, const ActionDecl* own, const QString& behaviour,
												  ActionDecl& decl)
		{
			if (record.contains(QStringLiteral("type")))
			{
				const QVariant value = record.value(QStringLiteral("type"));
				const QString type = value.typeId() == QMetaType::QString ? value.toString() : QString();
				if (type != QLatin1String("boolean") && type != QLatin1String("analog"))
					return badArgument(id, QStringLiteral("actions"));
				const ActionType wanted = type == QLatin1String("analog") ? ActionType::Analog : ActionType::Boolean;
				if (own && own->type != wanted)
					return editFailure(QStringLiteral("edit.actionType"), { decl.key, behaviour, type });
				decl.type = wanted;
			}
			if (!optionalNumberField(record, "min", decl.minimum) || !optionalNumberField(record, "max", decl.maximum)
				|| !optionalNumberField(record, "step", decl.step))
				return badArgument(id, QStringLiteral("actions"));
			if (record.contains(QStringLiteral("unit")))
			{
				if (record.value(QStringLiteral("unit")).typeId() != QMetaType::QString)
					return badArgument(id, QStringLiteral("actions"));
				decl.unit = record.value(QStringLiteral("unit")).toString().trimmed();
			}
			const bool keyPairs =
				std::any_of(decl.defaultBinding.begin(), decl.defaultBinding.end(), [](const ActionSource& source) { return !source.keyDown.isEmpty(); });
			if (decl.type != ActionType::Analog)
			{
				if (decl.minimum || decl.maximum || decl.step || !decl.unit.isEmpty() || keyPairs)
					return editFailure(QStringLiteral("edit.notAnalogAction"), { decl.key });
				return std::nullopt;
			}
			for (const ActionSource& source : decl.defaultBinding)
				if (!source.keyDown.isEmpty() && QKeySequence(source.keyDown) == QKeySequence(source.key))
					return editFailure(QStringLiteral("edit.badKeyPair"), { decl.key, source.key });
			// The range is checked when the record touches it, so an action stored before keeps its fields as they are.
			if (!record.contains(QStringLiteral("min")) && !record.contains(QStringLiteral("max")) && !record.contains(QStringLiteral("step"))
				&& !record.contains(QStringLiteral("type")))
				return std::nullopt;
			const double minimum = decl.minimum.value_or(0.0);
			const double maximum = decl.maximum ? *decl.maximum : std::max(minimum, 1.0);
			if (!(minimum < maximum))
				return editFailure(QStringLiteral("edit.badAnalogRange"), { decl.key, numberText(minimum), numberText(maximum) });
			if (decl.step && !(*decl.step > 0 && *decl.step <= maximum - minimum))
				return editFailure(QStringLiteral("edit.badAnalogStep"), { decl.key, numberText(*decl.step), numberText(maximum - minimum) });
			return std::nullopt;
		}

		// ---- the commands ----

		// The `standard` (IEC (default) or ANSI) and `symbol` arguments of definition.setSymbol and part.setPins: the
		// symbol read as the file stores it (nullopt without `symbol`). The refusal, else nullopt.
		std::optional<CommandResult> symbolArguments(const QString& id, const Definition& definition, const Args& args, QString& standard,
													 std::optional<Symbol>& symbol)
		{
			standard = args.value(QStringLiteral("standard"), QStringLiteral("IEC")).toString();
			if (standard != QLatin1String("IEC") && standard != QLatin1String("ANSI"))
				return badArgument(id, QStringLiteral("standard"));
			if (!args.contains(QStringLiteral("symbol")))
				return std::nullopt;
			QJsonObject json = QJsonObject::fromVariantMap(args.value(QStringLiteral("symbol")).toMap());
			for (const char* list : { "shapes", "texts" })
				if (!json.contains(QLatin1String(list)))
					json.insert(QLatin1String(list), QJsonArray());
			Symbol read;
			Diagnostic error;
			if (!readSymbolJson(json, read, error))
				return editFailure(QStringLiteral("edit.badSymbol"), { error.arguments.value(0) });
			if (definition.kind() == Definition::Kind::Part)
				if (const QStringList* signalNames = behaviourSignals(definition.behaviour))
					if (const QString at = unknownSignal(read.shapes, QStringLiteral("/shapes"), *signalNames); !at.isEmpty())
						return editFailure(QStringLiteral("edit.badSymbol"), { at });
			symbol = std::move(read);
			return std::nullopt;
		}

		CommandResult newPartCommand(CommandContext& context, const Args& args)
		{
			const QString id = QStringLiteral("part.new");
			const QString name = args.value(QStringLiteral("name")).toString().trimmed();
			if (name.isEmpty())
				return badArgument(id, QStringLiteral("name"));
			const QString behaviour = args.value(QStringLiteral("behaviour")).toString().trimmed();
			const Definition* from = nullptr;
			if (args.contains(QStringLiteral("from")))
			{
				const QString text = args.value(QStringLiteral("from")).toString();
				from = findDefinition(context.project, text);
				for (std::size_t k = 0; !from && k < context.libraries.size(); ++k)
					from = findDefinition(context.libraries[k], text);
				if (!from)
					return editFailure(QStringLiteral("edit.unknownDefinition"), { text });
				if (!behaviour.isEmpty() && from->kind() == Definition::Kind::Part && behaviour != from->behaviour)
					return badArgument(id, QStringLiteral("behaviour"));
			}
			else if (behaviour.isEmpty())
				return failure(Diagnostic::Source::Command, QStringLiteral("command.missingArgument"), { id, QStringLiteral("behaviour") });
			// T-119: `category` (dialog.newPart) is set in the same step.
			std::optional<QString> category;
			if (args.contains(QStringLiteral("category")))
			{
				category = args.value(QStringLiteral("category")).toString().trimmed();
				if (category->isEmpty())
					return badArgument(id, QStringLiteral("category"));
			}
			const Definition copied = from ? *from : Definition(Definition::Kind::Part);	// a library's may go with a reload
			return commitEdit(context, id, [&](Transaction& transaction) -> std::optional<QVariant> {
				const QUuid made = newPart(transaction, name, behaviour, from ? &copied : nullptr);
				if (made.isNull())
					return std::nullopt;
				if (category && *category != QLatin1String("custom"))
				{
					DefinitionInfo info;
					info.category = *category;
					info.categoryName = LocalizedText();	// the key is shown until the category gets a name
					if (!setDefinitionInfo(transaction, made, info))
						return std::nullopt;
				}
				return std::optional<QVariant>(idText(made));
			});
		}

		CommandResult setSymbolCommand(CommandContext& context, const Args& args)
		{
			const QString id = QStringLiteral("definition.setSymbol");
			CommandResult refused;
			const Definition* definition = definitionArgument(context, args, refused);
			if (!definition)
				return refused;
			QString standard;
			std::optional<Symbol> symbol;
			if (const std::optional<CommandResult> bad = symbolArguments(id, *definition, args, standard, symbol))
				return *bad;
			const QUuid target = definition->id();
			return commitEdit(context, id, [&](Transaction& transaction) { return done(setSymbol(transaction, target, standard, symbol)); });
		}

		CommandResult setPinsCommand(CommandContext& context, const Args& args)
		{
			const QString id = QStringLiteral("part.setPins");
			CommandResult refused;
			const Definition* part = definitionArgument(context, args, refused);
			if (!part)
				return refused;
			static const QStringList kFields = { QStringLiteral("id"),			QStringLiteral("name"),	  QStringLiteral("x"),		 QStringLiteral("y"),
												 QStringLiteral("designation"), QStringLiteral("domain"), QStringLiteral("busType"), QStringLiteral("signalType") };
			static const QStringList kSignalTypes = { Keys::kBit, Keys::kInt, Keys::kReal };
			std::vector<std::pair<Id, PinDecl>> pins;
			const QVariantList records = args.value(QStringLiteral("pins")).toList();
			for (qsizetype k = 0; k < records.size(); ++k)
			{
				const QVariantMap record = records[k].toMap();
				for (auto it = record.begin(); it != record.end(); ++it)
					if (!kFields.contains(it.key()) || (it.key() != QLatin1String("id") && it.key() != QLatin1String("x") && it.key() != QLatin1String("y")
														&& it.value().typeId() != QMetaType::QString))
						return badArgument(id, QStringLiteral("pins"));
				for (const char* field : { "id", "x", "y" })
					if (record.contains(QLatin1String(field)) && !isWhole(record.value(QLatin1String(field))))
						return badArgument(id, QStringLiteral("pins"));
				const qlonglong pinId = record.value(QStringLiteral("id"), 0).toLongLong();
				if (pinId < 0)
					return badArgument(id, QStringLiteral("pins"));
				const PinDecl* existing = pinId != 0 ? part->pin(Id(pinId)) : nullptr;
				if (pinId != 0 && !existing)
					return editFailure(QStringLiteral("edit.unknownElement"), { QString::number(pinId) });
				if (!existing && (!record.contains(QStringLiteral("x")) || !record.contains(QStringLiteral("y"))))
					return badArgument(id, QStringLiteral("pins"));
				PinDecl p = existing ? *existing : PinDecl();
				if (record.contains(QStringLiteral("x")))
					p.position.setX(int(record.value(QStringLiteral("x")).toLongLong()));
				if (record.contains(QStringLiteral("y")))
					p.position.setY(int(record.value(QStringLiteral("y")).toLongLong()));
				if (record.contains(QStringLiteral("designation")))
					p.designation = record.value(QStringLiteral("designation")).toString().trimmed();
				if (record.contains(QStringLiteral("domain")))
				{
					p.domain = record.value(QStringLiteral("domain")).toString();
					if (!kDomains.contains(p.domain))
						return badArgument(id, QStringLiteral("pins"));
				}
				if (record.contains(QStringLiteral("busType")))
					p.busType = record.value(QStringLiteral("busType")).toString().trimmed();
				if (record.contains(QStringLiteral("signalType")))
				{
					p.signalType = record.value(QStringLiteral("signalType")).toString();
					if (!kSignalTypes.contains(p.signalType))
						return badArgument(id, QStringLiteral("pins"));
				}
				if (record.contains(QStringLiteral("name")))
					p.name = record.value(QStringLiteral("name")).toString().trimmed();
				if (p.name.isEmpty())
					p.name = !p.designation.isEmpty() ? p.designation : QString::number(k + 1);
				pins.emplace_back(Id(pinId), p);
			}
			// With `symbol`, the symbol of `standard` changes in the same step (the symbol editor moves pins and shapes together).
			QString standard;
			std::optional<Symbol> symbol;
			if (const std::optional<CommandResult> bad = symbolArguments(id, *part, args, standard, symbol))
				return *bad;
			const QUuid target = part->id();
			return commitEdit(context, id, [&](Transaction& transaction) {
				return done(setPins(transaction, target, pins) && (!symbol || setSymbol(transaction, target, standard, symbol)));
			});
		}

		CommandResult setParametersCommand(CommandContext& context, const Args& args)
		{
			const QString id = QStringLiteral("definition.setParameters");
			CommandResult refused;
			const Definition* definition = definitionArgument(context, args, refused);
			if (!definition)
				return refused;
			const BehaviourInfo* info = definition->kind() == Definition::Kind::Part ? behaviourInfo(definition->behaviour) : nullptr;
			std::vector<ParameterDecl> parameters;
			for (const QVariant& item : args.value(QStringLiteral("parameters")).toList())
			{
				const QVariantMap record = item.toMap();
				if (record.value(QStringLiteral("key")).typeId() != QMetaType::QString)
					return badArgument(id, QStringLiteral("parameters"));
				const QString key = record.value(QStringLiteral("key")).toString();
				// A declared key starts from its declaration, a new key of a part from its behaviour's, else empty.
				const ParameterDecl* current = definition->parameter(key);
				const ParameterDecl* own = nullptr;
				if (!current && info)
					for (const ParameterDecl& decl : info->parameters)
						if (decl.key == key)
							own = &decl;
				ParameterDecl start = current ? *current : own ? *own : ParameterDecl();
				start.key = key;
				std::optional<ParameterDecl> decl = parameterDeclarationOf(id, record, start, !current && !own, refused);
				if (!decl)
					return refused;
				parameters.push_back(std::move(*decl));
			}
			const QUuid target = definition->id();
			return commitEdit(context, id, [&](Transaction& transaction) { return done(setDefinitionParameters(transaction, target, parameters)); });
		}

		CommandResult setActionsCommand(CommandContext& context, const Args& args)
		{
			const QString id = QStringLiteral("definition.setActions");
			CommandResult refused;
			const Definition* part = definitionArgument(context, args, refused);
			if (!part)
				return refused;
			const BehaviourInfo* info = part->kind() == Definition::Kind::Part ? behaviourInfo(part->behaviour) : nullptr;
			static const QStringList kFields = { QStringLiteral("key"),	 QStringLiteral("label"), QStringLiteral("required"), QStringLiteral("exposure"),
												 QStringLiteral("default"), QStringLiteral("type"),	 QStringLiteral("min"),		 QStringLiteral("max"),
												 QStringLiteral("step"),	 QStringLiteral("unit") };
			std::vector<ActionDecl> actions;
			for (const QVariant& item : args.value(QStringLiteral("actions")).toList())
			{
				const QVariantMap record = item.toMap();
				for (auto it = record.begin(); it != record.end(); ++it)
					if (!kFields.contains(it.key()))
						return badArgument(id, QStringLiteral("actions"));
				if (record.value(QStringLiteral("key")).typeId() != QMetaType::QString)
					return badArgument(id, QStringLiteral("actions"));
				const QString key = record.value(QStringLiteral("key")).toString();
				ActionDecl decl;
				const ActionDecl* own = nullptr;
				if (info)
					for (const ActionDecl& candidate : info->actions)
						if (candidate.key == key)
							own = &candidate;
				const auto declared = std::find_if(part->actions.begin(), part->actions.end(), [&key](const ActionDecl& a) { return a.key == key; });
				if (declared != part->actions.end())
					decl = *declared;
				else if (own)
					decl = *own;
				decl.key = key;
				if (record.contains(QStringLiteral("label")))
				{
					const std::optional<LocalizedText> label = localizedTextArgument(record.value(QStringLiteral("label")));
					if (!label)
						return badArgument(id, QStringLiteral("actions"));
					decl.label = *label;
				}
				if (record.contains(QStringLiteral("required")))
				{
					if (record.value(QStringLiteral("required")).typeId() != QMetaType::Bool)
						return badArgument(id, QStringLiteral("actions"));
					decl.required = record.value(QStringLiteral("required")).toBool();
				}
				if (record.contains(QStringLiteral("exposure")))
				{
					const std::optional<Exposure> exposure = exposureOf(record.value(QStringLiteral("exposure")));
					if (!exposure)
						return badArgument(id, QStringLiteral("actions"));
					decl.exposure = *exposure;
				}
				if (record.contains(QStringLiteral("default")))
				{
					const std::optional<ActionBinding> binding = bindingArgument(record.value(QStringLiteral("default")));
					if (!binding)
						return badArgument(id, QStringLiteral("actions"));
					decl.defaultBinding = *binding;
				}
				if (const std::optional<CommandResult> bad = analogFields(id, record, own, part->behaviour, decl))
					return *bad;
				actions.push_back(std::move(decl));
			}
			const QUuid target = part->id();
			return commitEdit(context, id, [&](Transaction& transaction) { return done(setDefinitionActions(transaction, target, actions)); });
		}

		CommandResult setInfoCommand(CommandContext& context, const Args& args)
		{
			const QString id = QStringLiteral("definition.setInfo");
			CommandResult refused;
			const Definition* definition = definitionArgument(context, args, refused);
			if (!definition)
				return refused;
			DefinitionInfo info;
			for (const char* field : { "name", "description", "categoryName" })
			{
				if (!args.contains(QLatin1String(field)))
					continue;
				const std::optional<LocalizedText> text = localizedTextArgument(args.value(QLatin1String(field)));
				if (!text || (QLatin1String(field) == QLatin1String("name") && localized(*text, QStringLiteral("en")).isEmpty()))
					return badArgument(id, QLatin1String(field));
				(QLatin1String(field) == QLatin1String("name") ? info.name : QLatin1String(field) == QLatin1String("description") ? info.description : info.categoryName) = *text;
			}
			if (args.contains(QStringLiteral("category")))
			{
				const QString category = args.value(QStringLiteral("category")).toString().trimmed();
				if (category.isEmpty())
					return badArgument(id, QStringLiteral("category"));
				info.category = category;
			}
			if (args.contains(QStringLiteral("tagLetter")))
			{
				const QString letter = args.value(QStringLiteral("tagLetter")).toString().trimmed().toUpper();
				static const QRegularExpression kLetters(QStringLiteral("^[A-Z]{0,3}$"));
				if (!kLetters.match(letter).hasMatch())
					return badArgument(id, QStringLiteral("tagLetter"));
				info.tagLetter = letter;
			}
			if (args.contains(QStringLiteral("drives")))
			{
				const QString drives = args.value(QStringLiteral("drives")).toString().trimmed();
				const QStringList* signalNames = definition->kind() == Definition::Kind::Part ? behaviourSignals(definition->behaviour) : nullptr;
				const bool known = drives.isEmpty() || (signalNames && signalNames->contains(drives))
								   || std::any_of(definition->actions.begin(), definition->actions.end(), [&drives](const ActionDecl& a) { return a.key == drives; });
				if (definition->kind() == Definition::Kind::Part && !known)
					return editFailure(QStringLiteral("edit.badDrives"), { drives });
				info.drives = drives;
			}
			const QUuid target = definition->id();
			return commitEdit(context, id, [&](Transaction& transaction) { return done(setDefinitionInfo(transaction, target, info)); });
		}

		CommandResult behavioursQuery(CommandContext&, const Args&)
		{
			QVariantList entries;
			for (const BehaviourInfo& info : behaviourInfos())
			{
				// The pin rule of a new part (Source: of its default kind) and the rule in general.
				Definition probe(Definition::Kind::Part);
				probe.behaviour = info.key;
				probe.parameters = info.parameters;
				const std::optional<PinRule> rule = behaviourPinRule(probe);
				QString pins = rule ? rule->text(false) : QStringLiteral("any");	// English like all query output (I-023)
				if (info.key == Keys::kSource)
					pins = QStringLiteral("dc 2, ac1 3, ac3 5, point 1");
				QVariantList pinCounts;
				if (rule && rule->evenFrom > 0)
					pinCounts.append(rule->evenFrom);
				else if (rule)
					for (const int count : rule->counts)
						pinCounts.append(count);
				QVariantList parameters;
				for (const ParameterDecl& decl : info.parameters)
					parameters.append(QVariantMap{ { QStringLiteral("key"), decl.key },
												   { QStringLiteral("type"), typeText(parameterType(decl)) },
												   { QStringLiteral("default"), variantOf(decl.defaultValue) },
												   { QStringLiteral("unit"), decl.unit },
												   { QStringLiteral("exposure"), exposureText(decl.exposure) } });
				QVariantList actions;
				for (const ActionDecl& decl : info.actions)
					actions.append(QVariantMap{ { QStringLiteral("key"), decl.key }, { QStringLiteral("required"), decl.required } });
				const QStringList* signalNames = behaviourSignals(info.key);
				entries.append(QVariantMap{ { QStringLiteral("key"), info.key },
											{ QStringLiteral("name"), localized(info.name, QStringLiteral("en")) },
											{ QStringLiteral("authorable"), info.authorable },
											{ QStringLiteral("pins"), pins },
											{ QStringLiteral("pinCounts"), pinCounts },
											{ QStringLiteral("tagLetter"), info.tagLetter },
											{ QStringLiteral("drives"), info.drives },
											{ QStringLiteral("signals"), signalNames ? *signalNames : QStringList() },
											{ QStringLiteral("parameters"), parameters },
											{ QStringLiteral("actions"), actions } });
			}
			CommandResult result;
			result.data = entries;
			return result;
		}
	}

	void addPartCommands(CommandRegistry& registry)
	{
		const ArgumentInfo definition{ QStringLiteral("definition"), Type::Text, true, QStringLiteral("definition id or English name") };
		registry.add({ QStringLiteral("part.new"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Creates a new part from a behaviour or as a copy of a part; it is listed under This project.")),
					   { { QStringLiteral("name"), Type::Text, true, QStringLiteral("English name, not empty") },
						 { QStringLiteral("behaviour"), Type::Text, false, QStringLiteral("behaviour key (query.behaviours); needed without from") },
						 { QStringLiteral("from"), Type::Text, false, QStringLiteral("part to copy: id or English name, in the project or a library") },
						 { QStringLiteral("category"), Type::Text, false, QStringLiteral("category key; default custom") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "New Part")), {}, {} },
					 projectOpen, newPartCommand);
		registry.add({ QStringLiteral("definition.setSymbol"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces the symbol of a part or block for one standard; without a symbol it removes it.")),
					   { definition,
						 { QStringLiteral("symbol"), Type::Record, false, QStringLiteral("{bounds, shapes, texts} as the file stores a symbol; absent removes it") },
						 { QStringLiteral("standard"), Type::Text, false, QStringLiteral("IEC (default) or ANSI") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Symbol")), {}, {} },
					 projectOpen, setSymbolCommand);
		registry.add({ QStringLiteral("part.setPins"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces the pins of a part; pins keep their ids and wires on moved pins follow.")),
					   { definition,
						 { QStringLiteral("pins"), Type::Records, true,
						   QStringLiteral("the new list in order: [{id?, name?, x?, y?, designation?, domain?, busType?, signalType?}] (signalType bit, int or real: "
										  "the type of a logic pin); a listed id keeps the fields not given, a new pin needs x and y") },
						 { QStringLiteral("symbol"), Type::Record, false, QStringLiteral("{bounds, shapes, texts}: also replaces the symbol of `standard` in the same step") },
						 { QStringLiteral("standard"), Type::Text, false, QStringLiteral("IEC (default) or ANSI; with symbol") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Pins")), {}, {} },
					 projectOpen, setPinsCommand);
		registry.add({ QStringLiteral("definition.setParameters"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Declares, edits, reorders and removes the parameters of a part or block in one step.")),
					   { definition,
						 { QStringLiteral("parameters"), Type::Records, true,
						   QStringLiteral("the new list in order, records as block.setParameters; a part's keys are those its behaviour reads") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Definition Parameters")), {}, {} },
					 projectOpen, setParametersCommand);
		registry.add({ QStringLiteral("definition.setActions"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces the actions of a part: labels, default bindings, required flags and exposure.")),
					   { definition,
						 { QStringLiteral("actions"), Type::Records, true,
						   QStringLiteral("the new list in order: [{key, label?, required?, exposure?, type?: boolean|analog, min?, max?, step?, unit?, "
										  "default?: [{kind: mouse|key|device, mode?, key?, keyDown?}]}]; analog: min < max, 0 < step <= max - min") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Part Actions")), {}, {} },
					 projectOpen, setActionsCommand);
		registry.add({ QStringLiteral("definition.setInfo"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Changes the name, description, category, tag letter or drive of a definition.")),
					   { definition,
						 { QStringLiteral("name"), Type::Record, false, QStringLiteral("{language: text}, with en") },
						 { QStringLiteral("description"), Type::Record, false, QStringLiteral("{language: text}") },
						 { QStringLiteral("category"), Type::Text, false, QStringLiteral("category key, e.g. custom") },
						 { QStringLiteral("categoryName"), Type::Record, false, QStringLiteral("{language: text}") },
						 { QStringLiteral("tagLetter"), Type::Text, false, QStringLiteral("letters, empty: the part starts unbound") },
						 { QStringLiteral("drives"), Type::Text, false, QStringLiteral("part: signal or action that drives the device; empty: none") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Definition Info")), {}, {} },
					 projectOpen, setInfoCommand);
		registry.add({ QStringLiteral("query.behaviours"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Lists the behaviours a part can be built on: pin rule, parameters, actions and signals.")), {}, kQuery,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Behaviours")), {}, {} },
					 {}, behavioursQuery);
	}
}

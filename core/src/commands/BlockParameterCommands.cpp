// @file BlockParameterCommands.cpp
// @brief block.setParameters and query.parameters (T-073).
#include "BlockParameterCommands.h"
#include "edit/Operations.h"
#include <QStringList>
#include <algorithm>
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

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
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

		// An instance of `block` named by an id, `#17`, or the tag (a leading `-` ignored, any case) of the device bound
		// to exactly one instance; nullptr when it names nothing or more than one.
		const Instance* instanceOf(const Definition& block, const QVariant& value)
		{
			if (value.typeId() != QMetaType::QString)
				return block.instance(Id(value.toULongLong()));
			QString text = value.toString().trimmed();
			if (text.startsWith(QLatin1Char('#')))
			{
				bool ok = false;
				const Id number = text.mid(1).toUInt(&ok);
				return ok ? block.instance(number) : nullptr;
			}
			if (text.startsWith(QLatin1Char('-')))
				text = text.mid(1);
			const Instance* found = nullptr;
			int count = 0;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					if (const Device* device = block.device(instance.device()); device && device->tag.compare(text, Qt::CaseInsensitive) == 0)
					{
						found = &instance;
						++count;
					}
			return count == 1 ? found : nullptr;
		}

		const std::pair<const char*, ParameterType> kTypes[] = {
			{ "number", ParameterType::Number },   { "integer", ParameterType::Integer }, { "boolean", ParameterType::Boolean },
			{ "choice", ParameterType::Choice },   { "text", ParameterType::Text },
		};
		const std::pair<const char*, Exposure> kExposures[] = {
			{ "editable", Exposure::Editable },
			{ "readOnly", Exposure::ReadOnly },
			{ "hidden", Exposure::Hidden },
		};

		template<typename Enum, std::size_t N>
		std::optional<Enum> fromText(const std::pair<const char*, Enum> (&table)[N], const QString& text)
		{
			for (const auto& entry : table)
				if (text == QLatin1String(entry.first))
					return entry.second;
			return std::nullopt;
		}

		template<typename Enum, std::size_t N>
		QString toText(const std::pair<const char*, Enum> (&table)[N], Enum value)
		{
			for (const auto& entry : table)
				if (entry.second == value)
					return QString::fromLatin1(entry.first);
			return QString();
		}

		// A parameter value as the commands take it: a bool, number or text; text starting with '=' is a formula.
		std::optional<ParameterValue> parameterArgument(const QVariant& value)
		{
			const std::optional<SignalValue> literal = toSignalValue(value);
			if (!literal)
				return std::nullopt;
			if (const QString* text = std::get_if<QString>(&*literal); text && text->startsWith(QLatin1Char('=')))
				return Formula{ text->mid(1) };
			return parameterValueOf(*literal);
		}

		// A parameter value as the queries give it: the literal, or "=" and the formula text.
		QVariant parameterVariant(const ParameterValue& value)
		{
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QVariant(QLatin1Char('=') + formula->text);
			return std::visit([](const auto& literal) { return QVariant::fromValue(literal); }, *literalOf(value));
		}

		bool isNull(const QVariant& value)
		{
			return !value.isValid() || value.typeId() == QMetaType::Nullptr;
		}

		// The default a new declaration of `type` starts with.
		ParameterValue defaultOf(ParameterType type)
		{
			switch (type)
			{
			case ParameterType::Number:
			case ParameterType::Integer:
				return 0.0;
			case ParameterType::Boolean:
				return false;
			case ParameterType::Choice:
			case ParameterType::Text:
				break;
			}
			return QString();
		}

		// A label as the commands take it: English text, or an object {language: text}; empty texts are left out.
		// nullopt for anything else.
		std::optional<LocalizedText> labelArgument(const QVariant& label)
		{
			LocalizedText text;
			if (label.typeId() == QMetaType::QString)
			{
				if (!label.toString().trimmed().isEmpty())
					text[QStringLiteral("en")] = label.toString().trimmed();
				return text;
			}
			if (label.typeId() != QMetaType::QVariantMap)
				return std::nullopt;
			const QVariantMap languages = label.toMap();
			for (auto it = languages.begin(); it != languages.end(); ++it)
			{
				if (it.value().typeId() != QMetaType::QString || it.key().isEmpty())
					return std::nullopt;
				if (!it.value().toString().trimmed().isEmpty())
					text[it.key()] = it.value().toString().trimmed();
			}
			return text;
		}

		// One record of the command `id` (block.setParameters, definition.setParameters) on top of the declaration `decl`
		// (the definition's one of that key, or a new one). nullopt when it was refused; `error` holds why.
		std::optional<ParameterDecl> declarationOf(const QString& id, const QVariantMap& record, ParameterDecl decl, bool isNew, CommandResult& error)
		{
			static const QStringList kFields = { QStringLiteral("key"),	   QStringLiteral("type"),	QStringLiteral("default"),
												 QStringLiteral("tunable"), QStringLiteral("exposure"), QStringLiteral("label"),
												 QStringLiteral("unit"),	QStringLiteral("min"),		QStringLiteral("max"),
												 QStringLiteral("choices") };
			for (auto it = record.begin(); it != record.end(); ++it)
				if (!kFields.contains(it.key()))
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
			const auto isText = [&record](const char* field) { return record.value(QLatin1String(field)).typeId() == QMetaType::QString; };
			const auto has = [&record](const char* field) { return record.contains(QLatin1String(field)); };

			if (has("type"))
			{
				if (!isText("type"))
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
				const QString text = record.value(QStringLiteral("type")).toString();
				const std::optional<ParameterType> type = fromText(kTypes, text);
				if (!type)
				{
					error = failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownParameterType"), { decl.key, text });
					return std::nullopt;
				}
				decl.type = *type;
			}
			if (has("default"))
			{
				const std::optional<ParameterValue> value = parameterArgument(record.value(QStringLiteral("default")));
				if (!value)
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
				decl.defaultValue = *value;
			}
			else if (isNew)
				decl.defaultValue = defaultOf(decl.type.value_or(ParameterType::Number));
			if (has("tunable"))
			{
				if (record.value(QStringLiteral("tunable")).typeId() != QMetaType::Bool)
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
				decl.tunable = record.value(QStringLiteral("tunable")).toBool();
			}
			if (has("exposure"))
			{
				const std::optional<Exposure> exposure = isText("exposure") ? fromText(kExposures, record.value(QStringLiteral("exposure")).toString())
																			 : std::nullopt;
				if (!exposure)
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
				decl.exposure = *exposure;
			}
			if (has("label"))
			{
				const std::optional<LocalizedText> text = labelArgument(record.value(QStringLiteral("label")));
				if (!text)
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
				decl.label = *text;
			}
			if (has("choices"))
			{
				// The new list in its order; a choice with the value of one declared before keeps its unknown keys.
				const QVariant list = record.value(QStringLiteral("choices"));
				if (list.typeId() != QMetaType::QVariantList)
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
				std::vector<ParameterChoice> choices;
				for (const QVariant& item : list.toList())
				{
					const QVariantMap entry = item.toMap();
					const std::optional<SignalValue> literal = item.typeId() == QMetaType::QVariantMap ? toSignalValue(entry.value(QStringLiteral("value")))
																									   : std::nullopt;
					const std::optional<LocalizedText> label = entry.contains(QStringLiteral("label")) ? labelArgument(entry.value(QStringLiteral("label")))
																									   : std::optional<LocalizedText>(LocalizedText());
					const bool known = std::all_of(entry.keyBegin(), entry.keyEnd(), [](const QString& key) { return key == QLatin1String("value") || key == QLatin1String("label"); });
					const QString* text = literal ? std::get_if<QString>(&*literal) : nullptr;
					if (!literal || !label || !known || (text && text->startsWith(QLatin1Char('='))))	// a formula is no choice
					{
						error = badArgument(id, QStringLiteral("parameters"));
						return std::nullopt;
					}
					ParameterChoice choice;
					choice.value = parameterValueOf(*literal);
					choice.label = *label;
					const auto before = std::find_if(decl.choices.begin(), decl.choices.end(), [&choice](const ParameterChoice& old) { return old.value == choice.value; });
					if (before != decl.choices.end())
						choice.extra = before->extra;
					choices.push_back(std::move(choice));
				}
				decl.choices = std::move(choices);
			}
			if (has("unit"))
			{
				if (!isText("unit"))
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
				decl.unit = record.value(QStringLiteral("unit")).toString().trimmed();
			}
			for (const char* field : { "min", "max" })
			{
				if (!has(field))
					continue;
				const QVariant value = record.value(QLatin1String(field));
				std::optional<double>& bound = QLatin1String(field) == QLatin1String("min") ? decl.minimum : decl.maximum;
				const std::optional<SignalValue> number = toSignalValue(value);
				if (isNull(value))
					bound.reset();
				else if (number && std::holds_alternative<double>(*number))
					bound = std::get<double>(*number);
				else
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
			}
			return decl;
		}

		// ---- Resolved preview (T-073; through every level since T-080) ----

		// Where query.parameters resolves `instance` of the current block: (root, path to the instance). The context's
		// instance path when it leads from the project root to an instance of the current block (or is empty on the
		// root), else the current block compiled standalone (its defaults).
		std::pair<QUuid, InstancePath> previewPath(const CommandContext& context, Id instance)
		{
			const Project& project = context.project;
			const Definition* current = project.definition(project.root);
			for (const Id step : context.instancePath)
			{
				const Instance* placed = current ? current->instance(step) : nullptr;
				current = placed ? project.definition(placed->definition) : nullptr;
			}
			const bool leads = current && current->id() == context.block;
			InstancePath path = leads ? context.instancePath : InstancePath{};
			path.push_back(instance);
			return { leads ? project.root : context.block, path };
		}

		// Why the parameter `key` of the instance at `path` did not resolve, "<kind> at <1-based position in the entry>:
		// <token or name>": from compile's finding where it has one, else by evaluating the formula over the resolved
		// parameters of the enclosing block (`names`; an unknown name, or a variable that failed itself).
		QString errorOf(const std::vector<Diagnostic>& diagnostics, const InstancePath& path, const QString& key, const ParameterValue& value,
						const std::map<QString, LiteralValue>& names)
		{
			for (const Diagnostic& diagnostic : diagnostics)
			{
				if (diagnostic.locations.empty() || diagnostic.locations.front().instancePath != path || diagnostic.arguments.value(1) != key)
					continue;
				if (diagnostic.code == QLatin1String("compile.formulaError"))	// where, key, entry, position, reason, token
				{
					QString text = QStringLiteral("%1 at %2").arg(diagnostic.arguments.value(4), diagnostic.arguments.value(3));
					if (!diagnostic.arguments.value(5).isEmpty())
						text += QStringLiteral(": ") + diagnostic.arguments.value(5);
					return text;
				}
				if (diagnostic.code == QLatin1String("compile.notInteger"))	// where, key, value
					return QStringLiteral("notInteger: ") + diagnostic.arguments.value(2);
			}
			const Formula* formula = std::get_if<Formula>(&value);
			if (!formula)
				return QStringLiteral("unresolved");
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
			if (result)
				return QStringLiteral("unresolved");
			static const char* const kinds[] = { "none", "syntax", "unknownName", "divisionByZero", "notFinite" };
			QString text = QStringLiteral("%1 at %2").arg(QLatin1String(kinds[int(error.kind)])).arg(error.position + 2);
			if (!error.text.isEmpty())
				text += QStringLiteral(": ") + error.text;
			return text;
		}
	}

	std::optional<ParameterDecl> parameterDeclarationOf(const QString& command, const QVariantMap& record, const ParameterDecl& decl, bool isNew,
														CommandResult& error)
	{
		return declarationOf(command, record, decl, isNew, error);
	}

	std::optional<LocalizedText> localizedTextArgument(const QVariant& value)
	{
		return labelArgument(value);
	}

	void addBlockParameterCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("block.setParameters"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Declares, edits, reorders and removes the parameters of a block in one step; instance values of removed keys stay as orphans.")),
					   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("block definition id or English name") },
						 { QStringLiteral("parameters"), Type::Records, true,
						   QStringLiteral("the new list in order: [{key, type?, default?, tunable?, exposure?, label?, unit?, min?, max?, choices?}]; a declared key keeps "
										  "the fields not given; type number|integer|boolean|choice|text; default starting with '=' is a formula; exposure "
										  "editable|readOnly|hidden; min/max null removes the bound; choices [{value, label?}] replaces the suggested values") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Block Parameters")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("block.setParameters");
						 const QString text = args.value(QStringLiteral("definition")).toString();
						 const Definition* block = findDefinition(context.project, text);
						 if (!block)
							 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownDefinition"), { text });
						 std::vector<ParameterDecl> parameters;
						 for (const QVariant& item : args.value(QStringLiteral("parameters")).toList())
						 {
							 const QVariantMap record = item.toMap();
							 if (record.value(QStringLiteral("key")).typeId() != QMetaType::QString)
								 return badArgument(id, QStringLiteral("parameters"));
							 const QString key = record.value(QStringLiteral("key")).toString();
							 const ParameterDecl* current = block->parameter(key);
							 ParameterDecl start;
							 if (current)
								 start = *current;
							 start.key = key;
							 CommandResult refused;
							 std::optional<ParameterDecl> decl = declarationOf(id, record, start, !current, refused);
							 if (!decl)
								 return refused;
							 parameters.push_back(std::move(*decl));
						 }
						 const QUuid definition = block->id();
						 Transaction transaction(context.project, id);
						 if (!setBlockParameters(transaction, definition, parameters))
						 {
							 if (!transaction.refusal())
								 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.refused"), { id });
							 CommandResult result;
							 result.ok = false;
							 result.diagnostics.push_back(*transaction.refusal());
							 return result;
						 }
						 CommitResult commit = transaction.commit();
						 CommandResult result;
						 if (!commit.errors.empty())
						 {
							 result.ok = false;
							 result.diagnostics = std::move(commit.errors);
							 return result;
						 }
						 result.changes = std::move(commit.changes);
						 result.project = std::move(commit.project);
						 return result;
					 });

		registry.add({ QStringLiteral("query.parameters"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Parameters of an instance: value or formula, where it comes from, the resolved value and the exposure; orphaned values are flagged.")),
					   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("instance id or notation (K1, #17) of the current block; default: the selected instance") } },
					   kQuery, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Parameters")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("query.parameters");
						 const Project& project = context.project;
						 const Definition* block = project.definition(context.block);
						 const Instance* instance = nullptr;
						 if (block && args.contains(QStringLiteral("instance")))
							 instance = instanceOf(*block, args.value(QStringLiteral("instance")));
						 else if (block && context.selection.size() == 1)
							 instance = block->instance(context.selection.front());
						 if (!instance)
							 return badArgument(id, QStringLiteral("instance"));
						 const Definition* definition = project.definition(instance->definition);
						 if (!definition)
							 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownDefinition"), { instance->definition.toString(QUuid::WithoutBraces) });

						 const auto [root, path] = previewPath(context, instance->id());
						 std::vector<Diagnostic> diagnostics;
						 const std::map<QString, LiteralValue> resolved = resolvedParameters(project, root, path, &diagnostics);
						 std::optional<std::map<QString, LiteralValue>> enclosing;	// read only when a parameter failed
						 QVariantList entries;
						 for (const ParameterDecl& decl : definition->parameters)
						 {
							 const auto own = instance->parameters.find(decl.key);
							 const bool fromInstance = own != instance->parameters.end() && decl.exposure == Exposure::Editable;
							 const ParameterValue& value = fromInstance ? own->second : decl.defaultValue;
							 const auto literal = resolved.find(decl.key);
							 QVariantMap entry{ { QStringLiteral("key"), decl.key },
												{ QStringLiteral("type"), toText(kTypes, parameterType(decl)) },
												{ QStringLiteral("tunable"), decl.tunable },
												{ QStringLiteral("exposure"), toText(kExposures, decl.exposure) },
												{ QStringLiteral("value"), parameterVariant(value) },
												{ QStringLiteral("source"), fromInstance ? QStringLiteral("instance") : QStringLiteral("default") },
												{ QStringLiteral("resolved"), QVariant() },
												{ QStringLiteral("orphan"), false } };
							 if (literal != resolved.end())
								 entry.insert(QStringLiteral("resolved"), std::visit([](const auto& known) { return QVariant::fromValue(known); }, literal->second));
							 else
							 {
								 if (!enclosing)
									 enclosing = resolvedParameters(project, root, InstancePath(path.begin(), path.end() - 1));
								 entry.insert(QStringLiteral("error"), errorOf(diagnostics, path, decl.key, value, *enclosing));
							 }
							 entries.append(entry);
						 }
						 for (const auto& [key, value] : instance->parameters)
							 if (!definition->parameter(key))
								 entries.append(QVariantMap{ { QStringLiteral("key"), key },
															 { QStringLiteral("value"), parameterVariant(value) },
															 { QStringLiteral("source"), QStringLiteral("instance") },
															 { QStringLiteral("orphan"), true } });
						 CommandResult result;
						 result.data = entries;
						 return result;
					 });
	}
}

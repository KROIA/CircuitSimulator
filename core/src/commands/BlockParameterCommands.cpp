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

		// One record of block.setParameters on top of the declaration `decl` (the block's one of that key, or a new one).
		// nullopt when it was refused; `error` holds why.
		std::optional<ParameterDecl> declarationOf(const QVariantMap& record, ParameterDecl decl, bool isNew, CommandResult& error)
		{
			const QString id = QStringLiteral("block.setParameters");
			static const QStringList kFields = { QStringLiteral("key"),	   QStringLiteral("type"),	QStringLiteral("default"),
												 QStringLiteral("tunable"), QStringLiteral("exposure"), QStringLiteral("label"),
												 QStringLiteral("unit"),	QStringLiteral("min"),		QStringLiteral("max") };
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
				const QVariant label = record.value(QStringLiteral("label"));
				LocalizedText text;
				if (label.typeId() == QMetaType::QString)
				{
					if (!label.toString().trimmed().isEmpty())
						text[QStringLiteral("en")] = label.toString().trimmed();
				}
				else if (label.typeId() == QMetaType::QVariantMap)
				{
					const QVariantMap languages = label.toMap();
					for (auto it = languages.begin(); it != languages.end(); ++it)
					{
						if (it.value().typeId() != QMetaType::QString || it.key().isEmpty())
						{
							error = badArgument(id, QStringLiteral("parameters"));
							return std::nullopt;
						}
						if (!it.value().toString().trimmed().isEmpty())
							text[it.key()] = it.value().toString().trimmed();
					}
				}
				else
				{
					error = badArgument(id, QStringLiteral("parameters"));
					return std::nullopt;
				}
				decl.label = text;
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

		// ---- Resolved preview (T-073) ----
		// Kept apart on purpose: T-072 brings the compile-side per-instance resolution; this preview then switches to
		// its helper. Until then a formula reads only literal values of the enclosing block instance.

		struct Preview
		{
			QVariant value;	// null when it cannot be resolved
			QString error;	// why not: "<kind> at <1-based position in the entry>: <token or name>"
		};

		// The block instance `path` (from the root) ends at, when it is an instance of `block`; else nullptr.
		const Instance* enclosingInstance(const Project& project, const QUuid& block, const InstancePath& path)
		{
			const Definition* current = project.definition(project.root);
			const Instance* instance = nullptr;
			for (Id step : path)
			{
				instance = current ? current->instance(step) : nullptr;
				if (!instance)
					return nullptr;
				current = project.definition(instance->definition);
			}
			return instance && instance->definition == block ? instance : nullptr;
		}

		// The number names a formula inside `block` may read, for the block instance at `path`: per declared parameter
		// the instance's own value (editable ones only, as compile takes it), else the default; literal numbers only.
		std::map<QString, double> enclosingValues(const Project& project, const QUuid& block, const InstancePath& path)
		{
			std::map<QString, double> values;
			const Definition* definition = project.definition(block);
			if (!definition)
				return values;
			const Instance* instance = enclosingInstance(project, block, path);
			for (const ParameterDecl& decl : definition->parameters)
			{
				const ParameterValue* value = &decl.defaultValue;
				if (instance && decl.exposure == Exposure::Editable)
					if (const auto own = instance->parameters.find(decl.key); own != instance->parameters.end())
						value = &own->second;
				if (const double* number = std::get_if<double>(value))
					values[decl.key] = *number;
			}
			return values;
		}

		Preview previewOf(const std::map<QString, double>& names, const ParameterValue& value)
		{
			const Formula* formula = std::get_if<Formula>(&value);
			if (!formula)
				return { parameterVariant(value), {} };
			FormulaError error;
			const std::optional<double> result = evaluateFormula(formula->text, [&names](const QString& name) -> std::optional<double> {
				const auto found = names.find(name);
				return found == names.end() ? std::nullopt : std::optional<double>(found->second);
			}, &error);
			if (result)
				return { QVariant(*result), {} };
			static const char* const kinds[] = { "none", "syntax", "unknownName", "divisionByZero", "notFinite" };
			QString text = QStringLiteral("%1 at %2").arg(QLatin1String(kinds[int(error.kind)])).arg(error.position + 2);
			if (!error.text.isEmpty())
				text += QStringLiteral(": ") + error.text;
			return { QVariant(), text };
		}
	}

	void addBlockParameterCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("block.setParameters"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Declares, edits, reorders and removes the parameters of a block in one step; instance values of removed keys stay as orphans.")),
					   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("block definition id or English name") },
						 { QStringLiteral("parameters"), Type::Records, true,
						   QStringLiteral("the new list in order: [{key, type?, default?, tunable?, exposure?, label?, unit?, min?, max?}]; a declared key keeps "
										  "the fields not given; type number|integer|boolean|choice|text; default starting with '=' is a formula; exposure "
										  "editable|readOnly|hidden; min/max null removes the bound") } },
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
							 std::optional<ParameterDecl> decl = declarationOf(record, start, !current, refused);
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

						 const std::map<QString, double> names = enclosingValues(project, context.block, context.instancePath);
						 QVariantList entries;
						 for (const ParameterDecl& decl : definition->parameters)
						 {
							 const auto own = instance->parameters.find(decl.key);
							 const bool fromInstance = own != instance->parameters.end() && decl.exposure == Exposure::Editable;
							 const ParameterValue& value = fromInstance ? own->second : decl.defaultValue;
							 const Preview preview = previewOf(names, value);
							 QVariantMap entry{ { QStringLiteral("key"), decl.key },
												{ QStringLiteral("type"), toText(kTypes, parameterType(decl)) },
												{ QStringLiteral("tunable"), decl.tunable },
												{ QStringLiteral("exposure"), toText(kExposures, decl.exposure) },
												{ QStringLiteral("value"), parameterVariant(value) },
												{ QStringLiteral("source"), fromInstance ? QStringLiteral("instance") : QStringLiteral("default") },
												{ QStringLiteral("resolved"), preview.value },
												{ QStringLiteral("orphan"), false } };
							 if (!preview.error.isEmpty())
								 entry.insert(QStringLiteral("error"), preview.error);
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

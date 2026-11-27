// @file ScriptFrontEnd.cpp
// @brief The ScriptHost front end of the registry: method per command, JSON schema, result conversion, groups.
#include "commands/ScriptFrontEnd.h"
#include "ScriptEngine.h"
#include "ScriptMethod.h"
#include <QJsonArray>
#include <QPoint>
#include <QPointF>
#include <QUuid>

// The engine's API this front end uses (fromSchema, groups, RunOptions limits, the run thread) is that of ScriptHost
// 2.3. QtLLM fetches ScriptHost from its main branch, so the version is checked here (T-202).
static_assert(ScriptHost_VERSION_MAJOR > 2 || (ScriptHost_VERSION_MAJOR == 2 && ScriptHost_VERSION_MINOR >= 3),
			  "CircuitSimulator needs ScriptHost 2.3 or later");

namespace CircuitSimulator
{
	namespace
	{
		QJsonValue jsonTypes(std::initializer_list<const char*> types)
		{
			if (types.size() == 1)
				return QString::fromLatin1(*types.begin());
			QJsonArray list;
			for (const char* type : types)
				list.append(QString::fromLatin1(type));
			return list;
		}

		QJsonValue jsonTypeOf(ArgumentInfo::Type type)
		{
			switch (type)
			{
				case ArgumentInfo::Type::Bool:
					return jsonTypes({ "boolean" });
				case ArgumentInfo::Type::Number:
					return jsonTypes({ "number" });
				case ArgumentInfo::Type::Text:
					return jsonTypes({ "string" });
				case ArgumentInfo::Type::Id:
					return jsonTypes({ "integer" });
				case ArgumentInfo::Type::Element:
					return jsonTypes({ "integer", "string" });
				case ArgumentInfo::Type::Value:
					return jsonTypes({ "boolean", "number", "string" });
				case ArgumentInfo::Type::Elements:
					return jsonTypes({ "array", "integer", "string" });
				case ArgumentInfo::Type::Points:
				case ArgumentInfo::Type::Point:
				case ArgumentInfo::Type::Binding:
				case ArgumentInfo::Type::Records:
					return jsonTypes({ "array" });
				case ArgumentInfo::Type::Record:
					return jsonTypes({ "object" });
			}
			return QJsonValue();
		}
	}

	QString scriptGroupOf(const CommandInfo& info)
	{
		const QString name = info.id.section(QLatin1Char('.'), 1);
		if (name.startsWith(QLatin1String("save")) || name.startsWith(QLatin1String("export")))
			return ScriptGroup::files;
		if (info.flags & CommandFlag::Query)
			return ScriptGroup::read;
		if (info.id.startsWith(QLatin1String("sim.")) || info.id.startsWith(QLatin1String("trace.")))
			return ScriptGroup::sim;
		return ScriptGroup::edit;
	}

	QJsonObject scriptSchemaOf(const CommandInfo& info)
	{
		QJsonObject properties;
		QJsonArray required;
		for (const ArgumentInfo& argument : info.arguments)
		{
			QJsonObject property{ { QStringLiteral("type"), jsonTypeOf(argument.type) } };
			if (!argument.description.isEmpty())
				property.insert(QStringLiteral("description"), argument.description);
			properties.insert(argument.name, property);
			if (argument.required)
				required.append(argument.name);
		}
		QJsonObject schema{ { QStringLiteral("type"), QStringLiteral("object") }, { QStringLiteral("properties"), properties } };
		if (!required.isEmpty())
			schema.insert(QStringLiteral("required"), required);
		return schema;
	}

	QJsonValue toScriptValue(const QVariant& value)
	{
		switch (value.typeId())
		{
			case QMetaType::UnknownType:
				return QJsonValue();
			case QMetaType::Bool:
				return value.toBool();
			case QMetaType::Int:
			case QMetaType::UInt:
			case QMetaType::LongLong:
			case QMetaType::ULongLong:
			case QMetaType::Double:
			case QMetaType::Float:
				return value.toDouble();
			case QMetaType::QString:
				return value.toString();
			case QMetaType::QStringList:
				return QJsonArray::fromStringList(value.toStringList());
			case QMetaType::QVariantList:
			{
				QJsonArray list;
				for (const QVariant& item : value.toList())
					list.append(toScriptValue(item));
				return list;
			}
			case QMetaType::QVariantMap:
			{
				QJsonObject object;
				const QVariantMap map = value.toMap();
				for (auto it = map.begin(); it != map.end(); ++it)
					object.insert(it.key(), toScriptValue(it.value()));
				return object;
			}
			case QMetaType::QVariantHash:
			{
				QJsonObject object;
				const QVariantHash hash = value.toHash();
				for (auto it = hash.begin(); it != hash.end(); ++it)
					object.insert(it.key(), toScriptValue(it.value()));
				return object;
			}
			case QMetaType::QPoint:
				return QJsonArray{ value.toPoint().x(), value.toPoint().y() };
			case QMetaType::QPointF:
				return QJsonArray{ value.toPointF().x(), value.toPointF().y() };
			case QMetaType::QUuid:
				return value.toUuid().toString();
			default:
				return value.canConvert<QString>() ? QJsonValue(value.toString()) : QJsonValue();
		}
	}

	QString scriptErrorText(const CommandResult& result)
	{
		QStringList lines;
		for (const Diagnostic& diagnostic : result.diagnostics)
			lines.append(diagnosticLine(diagnostic));
		return lines.isEmpty() ? QStringLiteral("the command failed") : lines.join(QStringLiteral("; "));
	}

	QStringList installScriptMethods(ScriptHost::ScriptEngine& engine, const std::vector<CommandInfo>& commands, ScriptCommandRunner run)
	{
		QStringList skipped;
		for (const CommandInfo& info : commands)
		{
			if (!ScriptHost::ScriptMethod::isValidName(info.id))
			{
				skipped.append(info.id);
				continue;
			}
			ScriptHost::ScriptMethod method = ScriptHost::ScriptMethod::fromSchema(info.id, scriptSchemaOf(info));
			method.setDescription(info.description).setGroup(scriptGroupOf(info)).setReadOnly((info.flags & CommandFlag::Query) != 0);
			const QString id = info.id;
			engine.registerMethod(method, [run, id](const QJsonObject& arguments) -> QJsonValue {
				const CommandResult result = run(id, arguments.toVariantMap());
				if (!result.ok)
					throw ScriptHost::ScriptError(scriptErrorText(result));
				return toScriptValue(result.data);
			});
		}
		return skipped;
	}
}

// @file CommandRegistry.cpp
// @brief CommandRegistry: enabled check, argument check, run; the text forms of diagnostics and values.
#include "commands/CommandRegistry.h"
#include <QPoint>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		CommandResult failure(const QString& code, const QStringList& arguments)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Command;
			diagnostic.code = code;
			diagnostic.arguments = arguments;
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		bool isNumber(const QVariant& value)
		{
			switch (value.typeId())
			{
				case QMetaType::Int:
				case QMetaType::UInt:
				case QMetaType::LongLong:
				case QMetaType::ULongLong:
				case QMetaType::Double:
				case QMetaType::Float:
					return true;
				default:
					return false;
			}
		}

		bool isPoint(const QVariant& value)
		{
			if (value.typeId() == QMetaType::QPoint)
				return true;
			const QVariantList pair = value.toList();
			return value.typeId() == QMetaType::QVariantList && pair.size() == 2 && isNumber(pair[0]) && isNumber(pair[1]);
		}

		bool hasType(const QVariant& value, ArgumentInfo::Type type)
		{
			switch (type)
			{
				case ArgumentInfo::Type::Bool:
					return value.typeId() == QMetaType::Bool;
				case ArgumentInfo::Type::Number:
					return isNumber(value);
				case ArgumentInfo::Type::Text:
					return value.typeId() == QMetaType::QString;
				case ArgumentInfo::Type::Id:
					return isNumber(value) && value.toDouble() >= 0 && value.toDouble() == std::floor(value.toDouble());
				case ArgumentInfo::Type::Element:
					return hasType(value, ArgumentInfo::Type::Id) || value.typeId() == QMetaType::QString;
				case ArgumentInfo::Type::Value:
					return toSignalValue(value).has_value();
				case ArgumentInfo::Type::Point:
					return isPoint(value);
				case ArgumentInfo::Type::Points:
				{
					if (value.typeId() != QMetaType::QVariantList)
						return false;
					const QVariantList points = value.toList();
					return std::all_of(points.begin(), points.end(), isPoint);
				}
				case ArgumentInfo::Type::Binding:
				case ArgumentInfo::Type::Records:
				{
					if (value.typeId() != QMetaType::QVariantList)
						return false;
					const QVariantList sources = value.toList();
					return std::all_of(sources.begin(), sources.end(), [](const QVariant& source) { return source.typeId() == QMetaType::QVariantMap; });
				}
				case ArgumentInfo::Type::Record:
					return value.typeId() == QMetaType::QVariantMap;
				case ArgumentInfo::Type::Elements:
				{
					if (value.typeId() != QMetaType::QVariantList)
						return hasType(value, ArgumentInfo::Type::Element);
					const QVariantList elements = value.toList();
					return std::all_of(elements.begin(), elements.end(), [](const QVariant& element) { return hasType(element, ArgumentInfo::Type::Element); });
				}
			}
			return false;
		}

		bool modeAllows(unsigned flags, const CommandContext& context)
		{
			return (flags & (context.simulating() ? CommandFlag::SimulationMode : CommandFlag::EditMode)) != 0;
		}
	}

	bool CommandRegistry::add(CommandInfo info, EnabledFn enabled, RunFn run)
	{
		const QString id = info.id;
		return m_commands.emplace(id, Entry{ std::move(info), std::move(enabled), std::move(run) }).second;
	}

	bool CommandRegistry::isEnabled(const QString& id, const CommandContext& context) const
	{
		const auto it = m_commands.find(id);
		return it != m_commands.end() && modeAllows(it->second.info.flags, context) && (!it->second.enabled || it->second.enabled(context));
	}

	CommandResult CommandRegistry::run(const QString& id, CommandContext& context, const QVariantMap& arguments) const
	{
		CS_COMMAND_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const auto it = m_commands.find(id);
		if (it == m_commands.end())
			return failure(QStringLiteral("command.unknown"), { id });
		if (!isEnabled(id, context))
			return failure(QStringLiteral("command.disabled"), { id });
		const std::vector<ArgumentInfo>& declared = it->second.info.arguments;
		for (auto given = arguments.begin(); given != arguments.end(); ++given)
		{
			const auto decl = std::find_if(declared.begin(), declared.end(), [&given](const ArgumentInfo& a) { return a.name == given.key(); });
			if (decl == declared.end())
				return failure(QStringLiteral("command.unknownArgument"), { id, given.key() });
			if (!hasType(given.value(), decl->type))
				return failure(QStringLiteral("command.badArgument"), { id, given.key() });
		}
		for (const ArgumentInfo& decl : declared)
			if (decl.required && !arguments.contains(decl.name))
				return failure(QStringLiteral("command.missingArgument"), { id, decl.name });
		return it->second.run(context, arguments);
	}

	std::vector<CommandInfo> CommandRegistry::all() const
	{
		std::vector<CommandInfo> infos;
		for (const auto& entry : m_commands)
			infos.push_back(entry.second.info);
		return infos;
	}

	const CommandInfo* CommandRegistry::info(const QString& id) const
	{
		const auto it = m_commands.find(id);
		return it == m_commands.end() ? nullptr : &it->second.info;
	}

	QString diagnosticLine(const Diagnostic& diagnostic)
	{
		static const char* const severities[] = { "info", "warning", "error" };
		QString line = QString::fromLatin1(severities[int(diagnostic.severity)]) + ' ' + diagnostic.code;
		if (!diagnostic.arguments.isEmpty())
			line += QStringLiteral(" (") + diagnostic.arguments.join(QStringLiteral(", ")) + ')';
		if (!diagnostic.locations.empty())
		{
			line += QStringLiteral(" at");
			for (const Diagnostic::Location& location : diagnostic.locations)
			{
				// The path of the block instance holding the element, then the element: a compile or ERC path ends with
				// the element itself (Diagnostic::Location), which is not repeated ("4/7/#9", not "4/7/9/#9").
				std::vector<Id> path = location.instancePath;
				if (diagnostic.source != Diagnostic::Source::Runtime && !path.empty() && path.back() == location.element)
					path.pop_back();
				QStringList steps;
				for (Id instance : path)
					steps.append(QString::number(instance));
				if (location.element != 0 || steps.isEmpty())
					steps.append('#' + QString::number(location.element));
				line += ' ' + steps.join('/');
			}
		}
		if (diagnostic.source == Diagnostic::Source::Runtime)
			line += QStringLiteral(" t=") + QString::number(diagnostic.time, 'f', 3);
		return line;
	}

	QString valueText(const SignalValue& value)
	{
		if (const bool* on = std::get_if<bool>(&value))
			return *on ? QStringLiteral("true") : QStringLiteral("false");
		if (const double* number = std::get_if<double>(&value))
			return QString::number(std::abs(*number) < 1e-6 ? 0.0 : *number, 'g', 6);	// no GMIN noise (1e-9 V, -0)
		return std::get<QString>(value);
	}

	std::optional<SignalValue> toSignalValue(const QVariant& value)
	{
		if (value.typeId() == QMetaType::Bool)
			return SignalValue(value.toBool());
		if (isNumber(value))
			return SignalValue(value.toDouble());
		if (value.typeId() == QMetaType::QString)
			return SignalValue(value.toString());
		return std::nullopt;
	}
}

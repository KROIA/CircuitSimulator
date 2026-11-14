// @file DeviceCommands.cpp
// @brief device.setArticle and device.setAspects (T-095).
#include "DeviceCommands.h"
#include <algorithm>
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

		CommandResult badArgument(const QString& command, const QString& argument)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Command;
			diagnostic.code = QStringLiteral("command.badArgument");
			diagnostic.arguments = QStringList{ command, argument };
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		bool isPlainLine(const QString& text)
		{
			return std::none_of(text.begin(), text.end(), [](QChar c) { return c.category() == QChar::Other_Control; });
		}

		// The device of the current block named by `device`: an id, or a tag (case-insensitive, leading `-` ignored).
		std::optional<Id> deviceOf(const CommandContext& context, const QVariant& device)
		{
			const Definition* block = context.project.definition(context.block);
			if (!block)
				return std::nullopt;
			if (device.typeId() != QMetaType::QString)
			{
				const Id id = Id(device.toULongLong());
				return block->device(id) ? std::optional<Id>(id) : std::nullopt;
			}
			const QString text = device.toString().startsWith(QLatin1Char('-')) ? device.toString().mid(1) : device.toString();
			std::optional<Id> found;
			for (const Device& candidate : block->devices())
				if (!text.isEmpty() && candidate.tag.compare(text, Qt::CaseInsensitive) == 0)
				{
					if (found)
						return std::nullopt;
					found = candidate.id();
				}
			return found;
		}

		// Runs `change` on the device in one transaction labelled `command`; a refusal of `change` is its argument name.
		template <typename Change>
		CommandResult changeDevice(CommandContext& context, const QString& command, const Args& args, Change change)
		{
			const std::optional<Id> id = deviceOf(context, args.value(QStringLiteral("device")));
			if (!id)
				return badArgument(command, QStringLiteral("device"));
			Device device = *std::as_const(context.project).definition(context.block)->device(*id);
			if (const QString bad = change(device); !bad.isEmpty())
				return badArgument(command, bad);
			Transaction transaction(context.project, command);
			*transaction.edit(context.block)->device(*id) = device;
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
		}
	}

	void addDeviceCommands(CommandRegistry& registry)
	{
		const ArgumentInfo device{ QStringLiteral("device"), Type::Element, true, QStringLiteral("device id or tag") };

		registry.add({ QStringLiteral("device.setArticle"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the article data of a device (manufacturer, order number, description, contact counts); arguments not given stay.")),
					   { device,
						 { QStringLiteral("manufacturer"), Type::Text, false, QStringLiteral("one line") },
						 { QStringLiteral("orderNumber"), Type::Text, false, QStringLiteral("one line") },
						 { QStringLiteral("description"), Type::Text, false, QStringLiteral("one line") },
						 { QStringLiteral("contactsNo"), Type::Number, false, QStringLiteral("normally open auxiliary contacts, 0..999") },
						 { QStringLiteral("contactsNc"), Type::Number, false, QStringLiteral("normally closed auxiliary contacts, 0..999") },
						 { QStringLiteral("contactsMain"), Type::Number, false, QStringLiteral("main contacts, 0..999") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Article Data")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 return changeDevice(context, QStringLiteral("device.setArticle"), args, [&args](Device& changed) {
							 DeviceArticle& article = changed.article;
							 const std::pair<const char*, QString*> texts[] = {
								 { "manufacturer", &article.manufacturer }, { "orderNumber", &article.orderNumber }, { "description", &article.description } };
							 for (const auto& [name, text] : texts)
							 {
								 const QString key = QString::fromLatin1(name);
								 if (!args.contains(key))
									 continue;
								 if (!isPlainLine(args.value(key).toString()))
									 return key;
								 *text = args.value(key).toString();
							 }
							 const std::pair<const char*, int*> counts[] = {
								 { "contactsNo", &article.contacts.no }, { "contactsNc", &article.contacts.nc }, { "contactsMain", &article.contacts.main } };
							 for (const auto& [name, count] : counts)
							 {
								 const QString key = QString::fromLatin1(name);
								 if (!args.contains(key))
									 continue;
								 const double value = args.value(key).toDouble();
								 if (!(value >= 0 && value <= DeviceContacts::maxCount) || value != std::floor(value))
									 return key;
								 *count = int(value);
							 }
							 return QString();
						 });
					 });

		registry.add({ QStringLiteral("device.setAspects"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the function (=) and location (+) aspects of a device; empty takes the sheet's; arguments not given stay.")),
					   { device,
						 { QStringLiteral("function"), Type::Text, false, QStringLiteral("function aspect without '=', e.g. A1; empty = the sheet's") },
						 { QStringLiteral("location"), Type::Text, false, QStringLiteral("location aspect without '+', e.g. S2; empty = the sheet's") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Device Aspects")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 return changeDevice(context, QStringLiteral("device.setAspects"), args, [&args](Device& changed) {
							 const std::pair<const char*, QString*> aspects[] = { { "function", &changed.function }, { "location", &changed.location } };
							 for (const auto& [name, aspect] : aspects)
							 {
								 const QString key = QString::fromLatin1(name);
								 if (!args.contains(key))
									 continue;
								 const QString text = args.value(key).toString();
								 if (!isPlainLine(text) || text.contains(QLatin1Char('=')) || text.contains(QLatin1Char('+')) || text.contains(QLatin1Char('-')))
									 return key;
								 *aspect = text;
							 }
							 return QString();
						 });
					 });
	}
}

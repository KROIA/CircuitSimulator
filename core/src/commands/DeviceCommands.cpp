// @file DeviceCommands.cpp
// @brief device.setArticle and device.setAspects (T-095), device.renumber (T-102).
#include "DeviceCommands.h"
#include "model/Designation.h"
#include "model/SheetFormat.h"
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;
		constexpr double kMaxRenumberStart = 999999;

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

		// Where an instance comes in reading order: sheet (list position), zone column, zone row, x, then y and id.
		using ReadingKey = std::tuple<std::size_t, int, int, int, int, Id>;

		// A tag device.renumber can number: letters, then digits or nothing ("Q12", "Q"). Letters and number (-1: none,
		// or too long to be a number) through the out parameters.
		bool numberable(const QString& tag, QString& letters, qint64& number)
		{
			letters = tagLetters(tag);
			const QString digits = tag.mid(letters.size());
			if (letters.isEmpty() || std::any_of(digits.begin(), digits.end(), [](QChar c) { return c < QLatin1Char('0') || c > QLatin1Char('9'); }))
				return false;
			bool ok = false;
			number = digits.toLongLong(&ok);
			if (!ok)
				number = -1;
			return true;
		}

		CommandResult renumber(CommandContext& context, const Args& args)
		{
			const QString command = QStringLiteral("device.renumber");
			const QString scope = args.value(QStringLiteral("scope")).toString();
			if (scope != QLatin1String("sheet") && scope != QLatin1String("block"))
				return badArgument(command, QStringLiteral("scope"));
			const Definition* block = std::as_const(context.project).definition(context.block);
			if (!block || block->kind() != Definition::Kind::Block)
				return badArgument(command, QStringLiteral("scope"));
			const Id onlySheet = scope == QLatin1String("block") ? 0 : args.contains(QStringLiteral("sheet")) ? Id(args.value(QStringLiteral("sheet")).toULongLong()) : context.sheet;
			if (scope == QLatin1String("sheet") && (!block->sheet(onlySheet) || block->sheet(onlySheet)->kind != Sheet::Kind::Schematic))
				return badArgument(command, QStringLiteral("sheet"));
			std::set<QString> letterFilter;
			for (const QString& letters : args.value(QStringLiteral("letters")).toString().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts))
			{
				if (letters.size() > 3 || tagLetters(letters) != letters)
					return badArgument(command, QStringLiteral("letters"));
				letterFilter.insert(letters.toUpper());
			}
			const double start = args.value(QStringLiteral("start"), 1).toDouble();
			if (!(start >= 0 && start <= kMaxRenumberStart) || start != std::floor(start))
				return badArgument(command, QStringLiteral("start"));

			// The reading position of each device: its first part in reading order (on the sheet, for scope sheet).
			std::map<Id, ReadingKey> positions;
			const std::vector<Sheet>& sheets = block->sheets();
			for (std::size_t index = 0; index < sheets.size(); ++index)
			{
				const Sheet& sheet = sheets[index];
				if (onlySheet != 0 && sheet.id() != onlySheet)
					continue;
				const SheetLayout layout = sheetLayout(context.project, block->id(), sheet.id());
				for (const Instance& instance : sheet.instances())
				{
					if (instance.device() == 0)
						continue;
					const Zone zone = zoneOf(layout, QPointF(instance.position));
					const ReadingKey key{ index, zone.column, zone.row, instance.position.x(), instance.position.y(), instance.id() };
					const auto [at, added] = positions.emplace(instance.device(), key);
					if (!added && key < at->second)
						at->second = key;
				}
			}

			// Devices to number, by upper-case letters; the numbers the other devices of the block hold stay taken.
			std::map<QString, std::vector<std::pair<ReadingKey, const Device*>>> groups;
			std::map<QString, std::set<qint64>> taken;
			for (const Device& device : block->devices())
			{
				QString letters;
				qint64 number = -1;
				if (!numberable(device.tag, letters, number))
					continue;
				const QString key = letters.toUpper();
				const auto position = positions.find(device.id());
				if (position != positions.end() && (letterFilter.empty() || letterFilter.count(key)))
					groups[key].emplace_back(position->second, &device);
				else if (number >= 0)
					taken[key].insert(number);
			}

			std::map<Id, QString> tags;	// device -> new tag, changed ones only
			QVariantList renumbered;
			for (auto& [key, devices] : groups)
			{
				std::sort(devices.begin(), devices.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
				const std::set<qint64>& used = taken[key];
				qint64 next = qint64(start);
				for (const auto& [position, device] : devices)
				{
					while (used.count(next))
						++next;
					const QString tag = tagLetters(device->tag) + QString::number(next++);
					if (tag == device->tag)
						continue;
					tags.emplace(device->id(), tag);
					renumbered.append(QVariantMap{ { QStringLiteral("device"), qulonglong(device->id()) },
												   { QStringLiteral("from"), device->tag },
												   { QStringLiteral("to"), tag } });
				}
			}

			CommandResult result;
			if (tags.empty())
			{
				result.data = renumbered;
				return result;
			}
			Transaction transaction(context.project, command);
			Definition* edited = transaction.edit(context.block);
			for (const auto& [id, tag] : tags)
				edited->device(id)->tag = tag;
			CommitResult commit = transaction.commit();
			if (!commit.errors.empty())
			{
				result.ok = false;
				result.diagnostics = std::move(commit.errors);
				return result;
			}
			result.data = renumbered;
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}
	}

	std::optional<Diagnostic> unusualTag(const QUuid& block, Id device, const QString& tag)
	{
		if (tag.isEmpty() || isSchemeTag(tag))
			return std::nullopt;
		Diagnostic note;
		note.severity = Diagnostic::Severity::Info;
		note.source = Diagnostic::Source::Edit;
		note.code = QStringLiteral("edit.unusualTag");
		note.arguments = QStringList{ tag };
		note.locations.push_back({ block, device, {} });
		return note;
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

		registry.add({ QStringLiteral("device.renumber"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Renumbers the device tags of a sheet or of the whole block in reading order (sheet, column, row), per letter code, in one step.")),
					   { { QStringLiteral("scope"), Type::Text, true, QStringLiteral("sheet or block") },
						 { QStringLiteral("letters"), Type::Text, false, QStringLiteral("letter codes to renumber, e.g. \"Q, K\"; default: all") },
						 { QStringLiteral("start"), Type::Number, false, QStringLiteral("first number, default 1") },
						 { QStringLiteral("sheet"), Type::Id, false, QStringLiteral("scope sheet: the sheet, default the current one") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Renumber Devices")), {}, {} },
					 {}, renumber);
	}
}

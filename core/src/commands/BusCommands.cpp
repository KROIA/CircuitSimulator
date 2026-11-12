// @file BusCommands.cpp
// @brief bus.define, bus.edit and bus.delete (T-079).
#include "BusCommands.h"
#include "model/Bus.h"
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <optional>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;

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

		QString idText(const QUuid& id)
		{
			return id.toString(QUuid::WithoutBraces);
		}

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
		}

		// Runs `change` in one transaction labelled with the command id; `change` returns the result data, or nullopt
		// when it refused (edit.refused, argument the command id).
		template<typename Change>
		CommandResult commitEdit(CommandContext& context, const QString& id, Change change)
		{
			Transaction transaction(context.project, id);
			const std::optional<QVariant> data = change(transaction);
			if (!data)
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.refused"), { id });
			CommitResult commit = transaction.commit();
			if (!commit.errors.empty())
			{
				CommandResult result;
				result.ok = false;
				result.diagnostics = std::move(commit.errors);
				return result;
			}
			CommandResult result;
			result.data = *data;
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}

		// A bus type or member name: trimmed, not empty, one line; nullopt otherwise.
		std::optional<QString> nameOf(const QVariant& value)
		{
			if (value.typeId() != QMetaType::QString)
				return std::nullopt;
			const QString name = value.toString().trimmed();
			if (name.isEmpty() || name.contains(QLatin1Char('\n')) || name.contains(QLatin1Char('\r')))
				return std::nullopt;
			return name;
		}

		// The `members` argument: [{name, domain?}], not empty, names unique (any case), domains known.
		std::optional<std::vector<BusMember>> membersOf(const QVariant& value)
		{
			std::vector<BusMember> members;
			QSet<QString> names;
			for (const QVariant& item : value.toList())
			{
				const QVariantMap record = item.toMap();
				for (auto it = record.begin(); it != record.end(); ++it)
					if (it.key() != QLatin1String("name") && it.key() != QLatin1String("domain"))
						return std::nullopt;
				const std::optional<QString> name = nameOf(record.value(QStringLiteral("name")));
				if (!name || names.contains(name->toCaseFolded()))
					return std::nullopt;
				names.insert(name->toCaseFolded());
				BusMember member;
				member.name = *name;
				if (record.contains(QStringLiteral("domain")))
				{
					const QVariant domain = record.value(QStringLiteral("domain"));
					if (domain.typeId() != QMetaType::QString || !knownDomains().contains(domain.toString()))
						return std::nullopt;
					member.domain = domain.toString();
				}
				members.push_back(member);
			}
			if (members.empty())
				return std::nullopt;
			return members;
		}

		// Another bus type than `self` has `name` (any case).
		bool nameTaken(const Project& project, const QString& name, const QUuid& self)
		{
			for (const BusType& bus : project.busTypes)
				if (bus.id != self && bus.name.compare(name, Qt::CaseInsensitive) == 0)
					return true;
			return false;
		}

		// Adds the fan-out part of `bus`, or regenerates the one there is (its instances keep their id).
		bool putFanOut(Transaction& transaction, const BusType& bus)
		{
			const QUuid id = fanOutId(bus.id);
			if (Definition* part = transaction.edit(id))
			{
				Definition regenerated = fanOutDefinition(bus, part);
				*part = std::move(regenerated);
				return true;
			}
			return transaction.addDefinition(fanOutDefinition(bus));
		}
	}

	void addBusCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("bus.define"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Defines a bus type with its members and adds its fan-out part; returns both ids.")),
					   { { QStringLiteral("name"), Type::Text, true, QStringLiteral("name, unique in the project") },
						 { QStringLiteral("members"), Type::Records, true, QStringLiteral("members in order: [{name, domain?}]; domain default electrical") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Define Bus Type")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("bus.define");
						 const std::optional<QString> name = nameOf(args.value(QStringLiteral("name")));
						 if (!name)
							 return badArgument(id, QStringLiteral("name"));
						 const std::optional<std::vector<BusMember>> members = membersOf(args.value(QStringLiteral("members")));
						 if (!members)
							 return badArgument(id, QStringLiteral("members"));
						 if (nameTaken(context.project, *name, {}))
							 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.busTypeNameTaken"), { *name });
						 BusType bus;
						 bus.id = QUuid::createUuid();
						 bus.name = *name;
						 bus.members = *members;
						 return commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
							 t.editBusTypes().push_back(bus);
							 if (!putFanOut(t, bus))
								 return std::nullopt;
							 return QVariant(QVariantMap{ { QStringLiteral("id"), idText(bus.id) }, { QStringLiteral("fanOut"), idText(fanOutId(bus.id)) } });
						 });
					 });

		registry.add({ QStringLiteral("bus.edit"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Renames a bus type or replaces its members; its fan-out part follows.")),
					   { { QStringLiteral("id"), Type::Text, true, QStringLiteral("bus type id or name") },
						 { QStringLiteral("name"), Type::Text, false, QStringLiteral("new name, unique in the project") },
						 { QStringLiteral("members"), Type::Records, false, QStringLiteral("new members in order: [{name, domain?}]") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Edit Bus Type")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("bus.edit");
						 const QString text = args.value(QStringLiteral("id")).toString();
						 const BusType* found = findBusType(context.project, text);
						 if (!found)
							 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownBusType"), { text });
						 BusType bus = *found;
						 if (args.contains(QStringLiteral("name")))
						 {
							 const std::optional<QString> name = nameOf(args.value(QStringLiteral("name")));
							 if (!name)
								 return badArgument(id, QStringLiteral("name"));
							 if (nameTaken(context.project, *name, bus.id))
								 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.busTypeNameTaken"), { *name });
							 bus.name = *name;
						 }
						 if (args.contains(QStringLiteral("members")))
						 {
							 std::optional<std::vector<BusMember>> members = membersOf(args.value(QStringLiteral("members")));
							 if (!members)
								 return badArgument(id, QStringLiteral("members"));
							 // A kept member keeps its unknown keys.
							 for (BusMember& member : *members)
								 for (const BusMember& old : found->members)
									 if (old.name == member.name)
										 member.extra = old.extra;
							 bus.members = *members;
						 }
						 return commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
							 for (BusType& stored : t.editBusTypes())
								 if (stored.id == bus.id)
									 stored = bus;
							 if (!putFanOut(t, bus))
								 return std::nullopt;
							 return QVariant();
						 });
					 });

		registry.add({ QStringLiteral("bus.delete"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Removes a bus type and its fan-out part; refused while a port or a placed fan-out uses it.")),
					   { { QStringLiteral("id"), Type::Text, true, QStringLiteral("bus type id or name") } }, kEdit | CommandFlag::Destructive,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Delete Bus Type")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const QString text = args.value(QStringLiteral("id")).toString();
						 const BusType* found = findBusType(context.project, text);
						 if (!found)
							 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownBusType"), { text });
						 const QUuid bus = found->id;
						 if (const int uses = busTypeUses(context.project, bus); uses > 0)
							 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.busTypeInUse"), { idText(bus), QString::number(uses) });
						 return commitEdit(context, QStringLiteral("bus.delete"), [&](Transaction& t) -> std::optional<QVariant> {
							 std::vector<BusType>& busTypes = t.editBusTypes();
							 busTypes.erase(std::remove_if(busTypes.begin(), busTypes.end(), [&bus](const BusType& candidate) { return candidate.id == bus; }),
											busTypes.end());
							 if (t.project().definition(fanOutId(bus)) && !t.removeDefinition(fanOutId(bus)))
								 return std::nullopt;
							 return QVariant();
						 });
					 });
	}
}

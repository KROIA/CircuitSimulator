// @file CrossReferenceCommands.cpp
// @brief query.crossReferences (T-107).
#include "CrossReferenceCommands.h"
#include "model/CrossReferences.h"
#include "model/Designation.h"

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kQuery = CommandFlag::EditMode | CommandFlag::SimulationMode | CommandFlag::Query;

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

		// A block definition by id text, else by English name; nullptr when there is none.
		const Definition* findBlock(const Project& project, const QString& text)
		{
			const Definition* found = project.definition(QUuid::fromString(text));
			for (auto it = project.definitions().begin(); !found && it != project.definitions().end(); ++it)
				if (localized(it->second.name, QStringLiteral("en")) == text)
					found = &it->second;
			return found && found->kind() == Definition::Kind::Block ? found : nullptr;
		}

		QVariantMap placeMap(const CrossReferencePlace& place)
		{
			return { { QStringLiteral("sheet"), qulonglong(place.sheet) }, { QStringLiteral("location"), place.location } };
		}

		QVariantMap deviceMap(const Project& project, const Definition& block, const DeviceCrossReference& entry)
		{
			QVariantList drivers;
			for (const CrossReferenceDriver& driver : entry.drivers)
			{
				QVariantMap row = placeMap(driver.place);
				row.insert(QStringLiteral("instance"), qulonglong(driver.instance));
				row.insert(QStringLiteral("terminals"), driver.terminals);
				drivers.append(row);
			}
			QVariantList contacts;
			for (const CrossReferenceContact& contact : entry.contacts)
			{
				QVariantMap row = placeMap(contact.place);
				row.insert(QStringLiteral("instance"), qulonglong(contact.instance));
				row.insert(QStringLiteral("pole"), contact.pole);
				row.insert(QStringLiteral("kind"), contactKindText(contact.kind));
				row.insert(QStringLiteral("terminals"), contact.terminals);
				row.insert(QStringLiteral("text"), contact.mirrorText());
				contacts.append(row);
			}
			const Device* device = block.device(entry.device);
			const Id sheet = !entry.drivers.empty() ? entry.drivers.front().place.sheet : entry.contacts.front().place.sheet;
			return { { QStringLiteral("device"), qulonglong(entry.device) },
					 { QStringLiteral("tag"), device ? device->tag : QString() },
					 { QStringLiteral("designation"), deviceDesignation(project, block.id(), sheet, entry.device) },
					 { QStringLiteral("driverLocation"), entry.driverLocation() },
					 { QStringLiteral("mirror"), entry.mirror() },
					 { QStringLiteral("drivers"), drivers },
					 { QStringLiteral("contacts"), contacts } };
		}

		QVariantList pageReferenceList(const CrossReferences& references)
		{
			QVariantList list;
			for (const PageReferenceCrossReference& reference : references.pageReferences)
			{
				QVariantList partners;
				for (Id partner : reference.partners)
				{
					QVariantMap row = placeMap(references.pageReference(partner)->place);
					row.insert(QStringLiteral("label"), qulonglong(partner));
					partners.append(row);
				}
				QVariantMap row = placeMap(reference.place);
				row.insert(QStringLiteral("label"), qulonglong(reference.label));
				row.insert(QStringLiteral("name"), reference.name);
				row.insert(QStringLiteral("partners"), partners);
				list.append(row);
			}
			return list;
		}
	}

	void addCrossReferenceCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("query.crossReferences"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Cross-references of a block (default: the current one): per device its coils and its contact mirror (sheet.column and terminals), and the partners of every page reference.")),
					   { { QStringLiteral("definition"), Type::Text, false, QStringLiteral("block definition id or English name; default: the current block") } }, kQuery,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Cross-References")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const bool named = args.contains(QStringLiteral("definition"));
						 const Definition* block = named ? findBlock(context.project, args.value(QStringLiteral("definition")).toString())
														 : context.project.definition(context.block);
						 if (named && !block)
							 return badArgument(QStringLiteral("query.crossReferences"), QStringLiteral("definition"));
						 QVariantMap data{ { QStringLiteral("devices"), QVariantList() }, { QStringLiteral("pageReferences"), QVariantList() } };
						 if (block && block->kind() == Definition::Kind::Block)
						 {
							 const std::shared_ptr<const CrossReferences> references = crossReferences(context.project, *block);
							 QVariantList devices;
							 for (const DeviceCrossReference& entry : references->devices)
								 devices.append(deviceMap(context.project, *block, entry));
							 data.insert(QStringLiteral("block"), block->id().toString(QUuid::WithoutBraces));
							 data.insert(QStringLiteral("devices"), devices);
							 data.insert(QStringLiteral("pageReferences"), pageReferenceList(*references));
						 }
						 CommandResult result;
						 result.data = data;
						 return result;
					 });
	}
}

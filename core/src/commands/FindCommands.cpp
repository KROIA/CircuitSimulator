// @file FindCommands.cpp
// @brief query.find (T-087; labels and text graphics T-102), edit.replace (T-102).
#include "FindCommands.h"
#include "DeviceCommands.h"
#include "commands/InstancePaths.h"
#include <QRegularExpression>
#include <QVariantList>
#include <algorithm>
#include <map>
#include <optional>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		using Args = QVariantMap;

		struct Place
		{
			InstancePath path;
			QString text;
		};

		bool matches(const QString& candidate, const QString& text)
		{
			return candidate.contains(text, Qt::CaseInsensitive);
		}

		// Adds `block` and, depth-first, the blocks its instances (in id order) reach that `seen` lacks.
		void collectBlocks(const Project& project, const Definition& block, std::set<QUuid>& seen, std::vector<const Definition*>& blocks)
		{
			seen.insert(block.id());
			blocks.push_back(&block);
			std::vector<const Instance*> instances;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					instances.push_back(&instance);
			std::sort(instances.begin(), instances.end(), [](const Instance* a, const Instance* b) { return a->id() < b->id(); });
			for (const Instance* instance : instances)
			{
				const Definition* inner = project.definition(instance->definition);
				if (inner && inner->kind() == Definition::Kind::Block && !seen.count(inner->id()))
					collectBlocks(project, *inner, seen, blocks);
			}
		}

		// The blocks of the project: the root, the blocks it reaches in walk order, then the others.
		std::vector<const Definition*> blocksOf(const Project& project)
		{
			std::vector<const Definition*> blocks;
			std::set<QUuid> seen;
			if (const Definition* root = project.definition(project.root))
				collectBlocks(project, *root, seen, blocks);
			for (const auto& [id, definition] : project.definitions())
				if (definition.kind() == Definition::Kind::Block && !seen.count(id))
					blocks.push_back(&definition);
			return blocks;
		}

		// Where `block` is shown: the root's one empty path, else its instance paths.
		std::vector<Place> placesOf(const Project& project, const Definition& block)
		{
			if (block.id() == project.root)
				return { Place{ {}, QString() } };
			std::vector<Place> places;
			for (const InstancePath& path : instancePathsOf(project, block.id()))
				places.push_back(Place{ path, instancePathText(project, path) });
			return places;
		}

		QVariantList placeList(const std::vector<Place>& places)
		{
			QVariantList list;
			for (const Place& place : places)
			{
				QVariantList ids;
				for (Id step : place.path)
					ids.append(qulonglong(step));
				list.append(QVariantMap{ { QStringLiteral("path"), ids }, { QStringLiteral("text"), place.text } });
			}
			return list;
		}

		QVariantMap hit(const QString& kind, const QString& text, const Definition& block, Id sheet, Id element, const std::vector<Place>& places)
		{
			return QVariantMap{ { QStringLiteral("kind"), kind },
								{ QStringLiteral("text"), text },
								{ QStringLiteral("definition"), block.id().toString(QUuid::WithoutBraces) },
								{ QStringLiteral("sheet"), qulonglong(sheet) },
								{ QStringLiteral("element"), qulonglong(element) },
								{ QStringLiteral("elements"), element != 0 ? QVariantList{ qulonglong(element) } : QVariantList() },
								{ QStringLiteral("locked"), block.locked },
								{ QStringLiteral("paths"), placeList(places) } };
		}

		// The name of `definition` that contains `text`: the English one first, then the other languages; empty for none.
		QString matchedName(const Definition& definition, const QString& text)
		{
			const QString english = localized(definition.name, QStringLiteral("en"));
			if (!english.isEmpty() && matches(english, text))
				return english;
			for (const auto& [language, name] : definition.name)
				if (matches(name, text))
					return name;
			return QString();
		}

		// The hit of `instance` in `block`, if any (see FindCommands.h for the order of the kinds).
		std::optional<QVariantMap> instanceHit(const Project& project, const Definition& block, Id sheet, const Instance& instance,
											   const std::vector<Place>& places, const QString& text)
		{
			const Device* device = block.device(instance.device());
			const QString tag = device ? device->tag : QString();
			if (!tag.isEmpty())
			{
				if (matches(tag, text))
					return hit(QStringLiteral("tag"), tag, block, sheet, instance.id(), places);
				std::vector<Place> named;
				QString first;
				for (const Place& place : places)
				{
					const QString notation = place.text.isEmpty() ? tag : place.text + QLatin1Char('/') + tag;
					if (!matches(notation, text))
						continue;
					if (named.empty())
						first = notation;
					named.push_back(place);
				}
				if (!named.empty())
					return hit(QStringLiteral("notation"), first, block, sheet, instance.id(), named);
			}
			const Definition* definition = project.definition(instance.definition);
			const QString name = definition ? matchedName(*definition, text) : QString();
			if (!name.isEmpty())
				return hit(QStringLiteral("definition"), name, block, sheet, instance.id(), places);
			return std::nullopt;
		}

		// The first text of a text shape in `shape` (itself or inside a group) that contains `text`; empty for none.
		QString matchedText(const SymbolShape& shape, const QString& text)
		{
			if (shape.type == SymbolShape::Type::Text && !shape.text.isEmpty() && matches(shape.text, text))
				return shape.text;
			if (shape.type == SymbolShape::Type::Group)
				for (const SymbolShape& inner : shape.shapes)
					if (const QString found = matchedText(inner, text); !found.isEmpty())
						return found;
			return QString();
		}

		CommandResult find(CommandContext& context, const Args& args)
		{
			const Project& project = context.project;
			const QString text = args.value(QStringLiteral("text")).toString().trimmed();
			QVariantList hits;
			if (text.isEmpty())
			{
				CommandResult result;
				result.data = hits;
				return result;
			}
			for (const Definition* block : blocksOf(project))
			{
				const std::vector<Place> places = placesOf(project, *block);
				std::map<Id, qsizetype> deviceHits;	// device -> index in `hits` of its tag or notation hit (I-012)
				for (const Sheet& sheet : block->sheets())
				{
					if (matches(sheet.name, text))
						hits.append(hit(QStringLiteral("sheet"), sheet.name, *block, sheet.id(), 0, places));
					for (const Instance& instance : sheet.instances())
					{
						const std::optional<QVariantMap> found = instanceHit(project, *block, sheet.id(), instance, places, text);
						if (!found)
							continue;
						const QString kind = found->value(QStringLiteral("kind")).toString();
						const bool deviceHit = kind == QLatin1String("tag") || kind == QLatin1String("notation");
						const auto seen = deviceHit ? deviceHits.find(instance.device()) : deviceHits.end();
						if (seen == deviceHits.end())
						{
							if (deviceHit)
								deviceHits.emplace(instance.device(), hits.size());
							hits.append(*found);
							continue;
						}
						// A further part of a device already hit: listed with that hit if on its sheet, else dropped.
						QVariantMap first = hits[seen->second].toMap();
						if (Id(first.value(QStringLiteral("sheet")).toULongLong()) != sheet.id())
							continue;
						QVariantList parts = first.value(QStringLiteral("elements")).toList();
						parts.append(qulonglong(instance.id()));
						first.insert(QStringLiteral("elements"), parts);
						hits[seen->second] = first;
					}
					for (const Label& label : sheet.labels())
						if (label.kind != Label::Kind::Unknown && matches(label.name, text))
							hits.append(hit(QStringLiteral("label"), label.name, *block, sheet.id(), label.id(), places));
					for (const Graphic& graphic : sheet.graphics())
						if (const QString found = matchedText(graphic.shape, text); !found.isEmpty())
							hits.append(hit(QStringLiteral("text"), found, *block, sheet.id(), graphic.id(), places));
				}
			}
			CommandResult result;
			result.data = hits;
			return result;
		}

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

		CommandResult badArgument(const QString& argument)
		{
			return failure(Diagnostic::Source::Command, QStringLiteral("command.badArgument"), { QStringLiteral("edit.replace"), argument });
		}

		bool isWordCharacter(QChar c)
		{
			return c.isLetterOrNumber() || c == QLatin1Char('_');
		}

		// How edit.replace matches and what it puts in.
		struct Replacement
		{
			QString find;
			QString with;
			Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive;
			bool wholeWord = false;

			// `text` with every match replaced, left to right, without overlaps; a whole-word match has no letter,
			// digit or underscore right before or after it.
			QString applied(const QString& text) const
			{
				QString out;
				qsizetype from = 0;
				for (qsizetype at = text.indexOf(find, 0, sensitivity); at >= 0; at = text.indexOf(find, from, sensitivity))
				{
					const qsizetype end = at + find.size();
					if (wholeWord && ((at > 0 && isWordCharacter(text[at - 1])) || (end < text.size() && isWordCharacter(text[end]))))
					{
						out += text.mid(from, at + 1 - from);
						from = at + 1;
						continue;
					}
					out += text.mid(from, at - from) + with;
					from = end;
				}
				return out + text.mid(from);
			}

			// Replaces in the text shapes of `shape` (itself and inside groups); true when one changed.
			bool applyTo(SymbolShape& shape) const
			{
				bool changed = false;
				if (shape.type == SymbolShape::Type::Text)
				{
					const QString text = applied(shape.text);
					changed = text != shape.text;
					shape.text = text;
				}
				else if (shape.type == SymbolShape::Type::Group)
					for (SymbolShape& inner : shape.shapes)
						changed = applyTo(inner) || changed;
				return changed;
			}
		};

		// The first text of a text shape in `shape` (itself or inside a group); empty for none.
		QString firstText(const SymbolShape& shape)
		{
			if (shape.type == SymbolShape::Type::Text)
				return shape.text;
			if (shape.type == SymbolShape::Type::Group)
				for (const SymbolShape& inner : shape.shapes)
					if (const QString found = firstText(inner); !found.isEmpty())
						return found;
			return QString();
		}

		QVariantMap replacedHit(const QString& kind, const QString& text, const QUuid& block, Id sheet, Id element)
		{
			return QVariantMap{ { QStringLiteral("kind"), kind },
								{ QStringLiteral("text"), text },
								{ QStringLiteral("definition"), block.toString(QUuid::WithoutBraces) },
								{ QStringLiteral("sheet"), qulonglong(sheet) },
								{ QStringLiteral("element"), qulonglong(element) } };
		}

		// The sheet of the first part (in sheet order) bound to `device`; 0 when it has none.
		Id sheetOfDevice(const Definition& block, Id device)
		{
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.device() == device)
						return sheet.id();
			return 0;
		}

		CommandResult replace(CommandContext& context, const Args& args)
		{
			Replacement replacement;
			replacement.find = args.value(QStringLiteral("find")).toString();
			replacement.with = args.value(QStringLiteral("replace")).toString();
			replacement.sensitivity = args.value(QStringLiteral("caseSensitive")).toBool() ? Qt::CaseSensitive : Qt::CaseInsensitive;
			replacement.wholeWord = args.value(QStringLiteral("wholeWord")).toBool();
			if (replacement.find.isEmpty())
				return badArgument(QStringLiteral("find"));
			if (std::any_of(replacement.with.begin(), replacement.with.end(), [](QChar c) { return c.category() == QChar::Other_Control; }))
				return badArgument(QStringLiteral("replace"));
			std::set<QString> scopes;
			const QString scopeText = args.value(QStringLiteral("scopes"), QStringLiteral("tags, labels, texts")).toString();
			for (const QString& scope : scopeText.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts))
			{
				if (scope != QLatin1String("tags") && scope != QLatin1String("labels") && scope != QLatin1String("texts"))
					return badArgument(QStringLiteral("scopes"));
				scopes.insert(scope);
			}
			if (scopes.empty())
				return badArgument(QStringLiteral("scopes"));
			// One element only (T-117, the find bar's Replace): an instance (its device's tag), a label or a graphic.
			const Id target = Id(args.value(QStringLiteral("element")).toULongLong());
			QUuid targetBlock;
			if (args.contains(QStringLiteral("element")))
			{
				targetBlock = args.contains(QStringLiteral("definition")) ? QUuid::fromString(args.value(QStringLiteral("definition")).toString()) : context.block;
				const Definition* block = std::as_const(context.project).definition(targetBlock);
				if (!block || block->kind() != Definition::Kind::Block || block->readOnly())
					return badArgument(QStringLiteral("definition"));
				if (target == 0 || (!block->instance(target) && !block->label(target) && !block->graphic(target)))
					return badArgument(QStringLiteral("element"));
				if (block->locked)
					return failure(Diagnostic::Source::Edit, QStringLiteral("edit.locked"),
								   { targetBlock.toString(QUuid::WithoutBraces), localized(block->name, QStringLiteral("en")) });
			}

			Transaction transaction(context.project, QStringLiteral("edit.replace"));
			QVariantList replaced;
			std::vector<Diagnostic> notes;
			for (const Definition* block : blocksOf(context.project))
			{
				if (block->readOnly() || block->locked)
					continue;	// a library block cannot change; a locked one cannot be opened (T-085)
				const QUuid id = block->id();
				if (!targetBlock.isNull() && id != targetBlock)
					continue;
				const Instance* targetInstance = targetBlock.isNull() ? nullptr : block->instance(target);
				if (scopes.count(QStringLiteral("tags")) && (targetBlock.isNull() || targetInstance))
				{
					std::map<Id, QString> tags;	// device -> new tag
					for (const Device& device : block->devices())
						if (targetInstance && device.id() != targetInstance->device())
							continue;
						else if (const QString tag = replacement.applied(device.tag); tag != device.tag)
						{
							if (tag.isEmpty())
								return badArgument(QStringLiteral("replace"));
							tags.emplace(device.id(), tag);
						}
					for (const auto& [device, tag] : tags)
						for (const Device& other : block->devices())
						{
							const auto renamed = tags.find(other.id());
							const QString otherTag = renamed != tags.end() ? renamed->second : other.tag;
							if (other.id() != device && otherTag.compare(tag, Qt::CaseInsensitive) == 0)
								return failure(Diagnostic::Source::Edit, QStringLiteral("edit.duplicateTag"), { tag });
						}
					for (const auto& [device, tag] : tags)
					{
						transaction.edit(id)->device(device)->tag = tag;
						replaced.append(replacedHit(QStringLiteral("tag"), tag, id, sheetOfDevice(*block, device), device));
						if (const std::optional<Diagnostic> note = unusualTag(id, device, tag))
							notes.push_back(*note);
					}
				}
				for (const Sheet& sheet : block->sheets())
				{
					if (scopes.count(QStringLiteral("labels")))
						for (const Label& label : sheet.labels())
						{
							if (label.kind == Label::Kind::Unknown || (!targetBlock.isNull() && label.id() != target))
								continue;
							const QString name = replacement.applied(label.name).trimmed();
							if (name == label.name)
								continue;
							if (name.isEmpty())
								return failure(Diagnostic::Source::Edit, QStringLiteral("edit.badLabelName"), { name });
							transaction.edit(id)->label(label.id())->name = name;
							replaced.append(replacedHit(QStringLiteral("label"), name, id, sheet.id(), label.id()));
						}
					if (scopes.count(QStringLiteral("texts")))
						for (const Graphic& graphic : sheet.graphics())
						{
							if (!targetBlock.isNull() && graphic.id() != target)
								continue;
							SymbolShape shape = graphic.shape;
							if (!replacement.applyTo(shape))
								continue;
							transaction.edit(id)->graphic(graphic.id())->shape = shape;
							replaced.append(replacedHit(QStringLiteral("text"), firstText(shape), id, sheet.id(), graphic.id()));
						}
				}
			}
			CommitResult commit = transaction.commit();
			CommandResult result;
			if (!commit.errors.empty())
			{
				result.ok = false;
				result.diagnostics = std::move(commit.errors);
				return result;
			}
			result.data = replaced;
			result.diagnostics = std::move(notes);
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}
	}

	void addFindCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("query.find"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Finds text in tags, notations, definition names, sheet names, labels and text graphics of all blocks, ignoring case.")),
					   { { QStringLiteral("text"), ArgumentInfo::Type::Text, true, QStringLiteral("the text to find, a case-insensitive substring") } },
					   CommandFlag::EditMode | CommandFlag::SimulationMode | CommandFlag::Query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Find Text")), {}, {} },
					 {}, find);

		registry.add({ QStringLiteral("edit.replace"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces text in device tags, labels and text graphics of all editable blocks in one step.")),
					   { { QStringLiteral("find"), ArgumentInfo::Type::Text, true, QStringLiteral("the text to replace, not empty") },
						 { QStringLiteral("replace"), ArgumentInfo::Type::Text, true, QStringLiteral("the new text, may be empty") },
						 { QStringLiteral("scopes"), ArgumentInfo::Type::Text, false, QStringLiteral("tags, labels, texts (comma-separated); default all") },
						 { QStringLiteral("caseSensitive"), ArgumentInfo::Type::Bool, false, QStringLiteral("default false") },
						 { QStringLiteral("wholeWord"), ArgumentInfo::Type::Bool, false, QStringLiteral("default false") },
						 { QStringLiteral("element"), ArgumentInfo::Type::Id, false, QStringLiteral("id of the only instance (its device's tag), label or graphic to change, in `definition`; default all") },
						 { QStringLiteral("definition"), ArgumentInfo::Type::Text, false, QStringLiteral("block id of `element`; default the current block") } },
					   CommandFlag::EditMode | CommandFlag::ChangesDocument, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replace Text")), {}, {} },
					 {}, replace);
	}
}

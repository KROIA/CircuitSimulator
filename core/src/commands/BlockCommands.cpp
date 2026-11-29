// @file BlockCommands.cpp
// @brief Navigation and structure commands (T-064): view.open, sheets, block definitions, where-used.
#include "BlockCommands.h"
#include "edit/Operations.h"
#include "file/ProjectFile.h"
#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;
		constexpr unsigned kAnyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;
		constexpr unsigned kQuery = kAnyMode | CommandFlag::Query;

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

		CommandResult success(const QVariant& data = {})
		{
			CommandResult result;
			result.data = data;
			return result;
		}

		QString idText(const QUuid& id)
		{
			return id.toString(QUuid::WithoutBraces);
		}

		QString nameOf(const Definition& definition)
		{
			return localized(definition.name, QStringLiteral("en"));
		}

		QVariantList pathList(const InstancePath& path)
		{
			QVariantList list;
			for (Id step : path)
				list.append(qulonglong(step));
			return list;
		}

		QVariantMap locationOf(const CommandContext& context)
		{
			return { { QStringLiteral("block"), idText(context.block) },
					 { QStringLiteral("sheet"), qulonglong(context.sheet) },
					 { QStringLiteral("path"), pathList(context.instancePath) } };
		}

		// A definition by id text, else by English name.
		const Definition* findDefinition(const Project& project, const QString& text)
		{
			if (const Definition* byId = project.definition(QUuid::fromString(text)))
				return byId;
			for (const auto& entry : project.definitions())
				if (nameOf(entry.second) == text)
					return &entry.second;
			return nullptr;
		}

		// The instances of a block in id order, with the sheet that holds each (the compile walk order).
		std::vector<std::pair<Id, const Instance*>> instancesById(const Definition& block)
		{
			std::vector<std::pair<Id, const Instance*>> instances;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					instances.emplace_back(sheet.id(), &instance);
			std::sort(instances.begin(), instances.end(), [](const auto& a, const auto& b) { return a.second->id() < b.second->id(); });
			return instances;
		}

		// Every instance in the tree under `block`, depth-first, instances in id order: visit(path to the instance,
		// holder block, sheet id, instance). A block already open on the walk is not entered again (recursion).
		template<typename Visit>
		void walk(const Project& project, const Definition& block, InstancePath& path, std::vector<QUuid>& open, Visit& visit)
		{
			open.push_back(block.id());
			for (const auto& [sheet, instance] : instancesById(block))
			{
				path.push_back(instance->id());
				visit(path, block, sheet, *instance);
				const Definition* inner = project.definition(instance->definition);
				if (inner && inner->kind() == Definition::Kind::Block && std::find(open.begin(), open.end(), inner->id()) == open.end())
					walk(project, *inner, path, open, visit);
				path.pop_back();
			}
			open.pop_back();
		}

		template<typename Visit>
		void walkFromRoot(const Project& project, Visit visit)
		{
			const Definition* root = project.definition(project.root);
			if (!root)
				return;
			InstancePath path;
			std::vector<QUuid> open;
			walk(project, *root, path, open, visit);
		}

		// The first instance of `definition` in walk order; empty for the root and for one the root does not reach.
		InstancePath firstPathOf(const Project& project, const QUuid& definition)
		{
			InstancePath first;
			walkFromRoot(project, [&](const InstancePath& path, const Definition&, Id, const Instance& instance) {
				if (first.empty() && instance.definition == definition)
					first = path;
			});
			return first;
		}

		// How often the project's blocks place `definition` directly.
		int placementsOf(const Project& project, const QUuid& definition)
		{
			int count = 0;
			for (const auto& entry : project.definitions())
				for (const Sheet& sheet : entry.second.sheets())
					count += int(std::count_if(sheet.instances().begin(), sheet.instances().end(),
											   [&definition](const Instance& instance) { return instance.definition == definition; }));
			return count;
		}

		// One step of a path inside `block`: an instance id, `#17`, or the tag (a leading `-` ignored, any case) of the
		// device bound to exactly one instance. nullptr when it names nothing or more than one.
		const Instance* stepOf(const Definition& block, const QVariant& step)
		{
			if (step.typeId() != QMetaType::QString)
				return block.instance(Id(step.toULongLong()));
			QString text = step.toString().trimmed();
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
				{
					const Device* device = block.device(instance.device());
					if (device && device->tag.compare(text, Qt::CaseInsensitive) == 0)
					{
						found = &instance;
						++count;
					}
				}
			return count == 1 ? found : nullptr;
		}

		// The `path` argument as instance ids and the block it leads to; nullopt when a step names nothing or no block.
		std::optional<std::pair<InstancePath, QUuid>> resolvePath(const Project& project, const QVariant& value)
		{
			QVariantList steps;
			if (value.typeId() == QMetaType::QVariantList)
				steps = value.toList();
			else if (value.typeId() == QMetaType::QString)
			{
				for (const QString& part : value.toString().split(QLatin1Char('/'), Qt::SkipEmptyParts))
					steps.append(part);
			}
			else
				steps.append(value);
			QUuid current = project.root;
			InstancePath path;
			for (const QVariant& step : steps)
			{
				const Definition* block = project.definition(current);
				const Instance* instance = block ? stepOf(*block, step) : nullptr;
				const Definition* inner = instance ? project.definition(instance->definition) : nullptr;
				if (!inner || inner->kind() != Definition::Kind::Block)
					return std::nullopt;
				path.push_back(instance->id());
				current = inner->id();
			}
			if (!project.definition(current))
				return std::nullopt;
			return std::make_pair(path, current);
		}

		// Runs `change` in one transaction labelled with the command id. `change` returns the result data, or
		// nullopt when it refused: its reason, else edit.refused (argument the command id).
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
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.refused"), { id });
			}
			CommitResult commit = transaction.commit();
			if (!commit.errors.empty())
			{
				CommandResult result;
				result.ok = false;
				result.diagnostics = std::move(commit.errors);
				return result;
			}
			CommandResult result = success(*data);
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}

		// The block definition to change; refuses edit.unknownDefinition or edit.notBlock (the id).
		Definition* editBlock(Transaction& transaction, const QUuid& id)
		{
			Definition* block = transaction.edit(id);
			if (!block)
				transaction.refuse(QStringLiteral("edit.unknownDefinition"), { idText(id) });
			else if (block->kind() != Definition::Kind::Block)
			{
				transaction.refuse(QStringLiteral("edit.notBlock"), { idText(id) });
				return nullptr;
			}
			return block;
		}

		// After a structure edit: the location moves to an existing block and sheet, the selection keeps the ids the
		// block still has.
		void keepLocationValid(CommandContext& context)
		{
			const Definition* block = context.project.definition(context.block);
			if (!block)
			{
				context.block = context.project.root;
				context.instancePath.clear();
				block = context.project.definition(context.block);
			}
			if (block && !block->sheet(context.sheet))
				context.sheet = block->sheets().empty() ? 0 : block->sheets().front().id();
			std::vector<Id>& selection = context.selection;
			selection.erase(std::remove_if(selection.begin(), selection.end(),
										   [block](Id id) { return !block || (!block->instance(id) && !block->wire(id)); }),
							selection.end());
		}

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
		}

		bool currentIsBlock(const CommandContext& context)
		{
			const Definition* block = context.project.definition(context.block);
			return block && block->kind() == Definition::Kind::Block;
		}

		void addViewCommands(CommandRegistry& registry)
		{
			registry.add({ QStringLiteral("view.open"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens a block, by definition or by instance path, at a sheet; it becomes the current location.")),
						   { { QStringLiteral("definition"), Type::Text, false, QStringLiteral("block definition id or English name; with `path` it must be the path's block") },
							 { QStringLiteral("path"), Type::Elements, false,
							   QStringLiteral("block instances from the root: a list of ids, `#17` or tags, or text `A1/A2`; empty: the root") },
							 { QStringLiteral("sheet"), Type::Id, false, QStringLiteral("sheet id; default: the current sheet when the block stays, else the first") } },
						   kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Open Block")), {}, {} },
						 projectOpen, [](CommandContext& context, const Args& args) {
							 const QString id = QStringLiteral("view.open");
							 const Project& project = context.project;
							 QUuid block = context.block;
							 InstancePath path = context.instancePath;
							 if (args.contains(QStringLiteral("path")))
							 {
								 const auto resolved = resolvePath(project, args.value(QStringLiteral("path")));
								 if (!resolved)
									 return badArgument(id, QStringLiteral("path"));
								 path = resolved->first;
								 block = resolved->second;
							 }
							 if (args.contains(QStringLiteral("definition")))
							 {
								 const Definition* definition = findDefinition(project, args.value(QStringLiteral("definition")).toString());
								 if (!definition || definition->kind() != Definition::Kind::Block)
									 return badArgument(id, QStringLiteral("definition"));
								 if (args.contains(QStringLiteral("path")) && definition->id() != block)
									 return badArgument(id, QStringLiteral("definition"));
								 if (!args.contains(QStringLiteral("path")) && definition->id() != context.block)
								 {
									 block = definition->id();
									 path = firstPathOf(project, block);
								 }
							 }
							 const Definition* target = project.definition(block);
							 if (!target)
								 return badArgument(id, QStringLiteral("definition"));
							 if (target->locked && block != context.block)	// T-085: a locked block's sheets stay closed
								 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.locked"),
												{ idText(block), localized(target->name, QStringLiteral("en")) });
							 Id sheet = context.sheet;
							 if (args.contains(QStringLiteral("sheet")))
							 {
								 sheet = Id(args.value(QStringLiteral("sheet")).toULongLong());
								 if (!target->sheet(sheet))
									 return badArgument(id, QStringLiteral("sheet"));
							 }
							 else if (block != context.block || !target->sheet(sheet))
								 sheet = target->sheets().empty() ? 0 : target->sheets().front().id();
							 if (block != context.block)
								 context.selection.clear();
							 context.block = block;
							 context.sheet = sheet;
							 context.instancePath = path;
							 return success(locationOf(context));
						 });
		}

		void addSheetCommands(CommandRegistry& registry)
		{
			registry.add({ QStringLiteral("sheet.add"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Adds an empty sheet to the current block; returns its id.")),
						   { { QStringLiteral("name"), Type::Text, false, QStringLiteral("sheet name; default \"Sheet <n>\"") } }, kEdit,
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "New Sheet")), {}, QStringLiteral(":/icons/commands/sheet.add.svg") },
						 currentIsBlock, [](CommandContext& context, const Args& args) {
							 const QString id = QStringLiteral("sheet.add");
							 QString name = args.value(QStringLiteral("name")).toString().trimmed();
							 if (args.contains(QStringLiteral("name")) && name.isEmpty())
								 return badArgument(id, QStringLiteral("name"));
							 return commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
								 Definition* block = editBlock(t, context.block);
								 if (!block)
									 return std::nullopt;
								 for (int n = int(block->sheets().size()) + 1; name.isEmpty(); ++n)
								 {
									 const QString candidate = QStringLiteral("Sheet %1").arg(n);
									 const auto& sheets = block->sheets();
									 if (std::none_of(sheets.begin(), sheets.end(), [&candidate](const Sheet& s) { return s.name == candidate; }))
										 name = candidate;
								 }
								 const Id sheet = block->addSheet(name);
								 if (sheet != 0)
									 block->sheet(sheet)->format = context.project.settings.defaultSheetFormat;	// D-046
								 return sheet != 0 ? std::optional<QVariant>(qulonglong(sheet)) : std::nullopt;
							 });
						 });

			registry.add({ QStringLiteral("sheet.rename"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Renames a sheet of the current block.")),
						   { { QStringLiteral("sheet"), Type::Id, true, QStringLiteral("sheet id") }, { QStringLiteral("name"), Type::Text, true, QStringLiteral("new name, not empty") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Rename Sheet")), {}, {} },
						 currentIsBlock, [](CommandContext& context, const Args& args) {
							 const QString id = QStringLiteral("sheet.rename");
							 const QString name = args.value(QStringLiteral("name")).toString().trimmed();
							 if (name.isEmpty())
								 return badArgument(id, QStringLiteral("name"));
							 const Id sheetId = Id(args.value(QStringLiteral("sheet")).toULongLong());
							 return commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
								 Definition* block = editBlock(t, context.block);
								 if (!block)
									 return std::nullopt;
								 Sheet* sheet = block->sheet(sheetId);
								 if (!sheet)
								 {
									 t.refuse(QStringLiteral("edit.unknownElement"), { QString::number(sheetId) });
									 return std::nullopt;
								 }
								 sheet->name = name;
								 return QVariant();
							 });
						 });

			registry.add({ QStringLiteral("sheet.delete"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Deletes a sheet of the current block with its content; the last sheet stays.")),
						   { { QStringLiteral("sheet"), Type::Id, true, QStringLiteral("sheet id") } }, kEdit | CommandFlag::Destructive,
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Delete Sheet")), {}, {} },
						 currentIsBlock, [](CommandContext& context, const Args& args) {
							 const Id sheetId = Id(args.value(QStringLiteral("sheet")).toULongLong());
							 CommandResult result = commitEdit(context, QStringLiteral("sheet.delete"), [&](Transaction& t) -> std::optional<QVariant> {
								 Definition* block = editBlock(t, context.block);
								 if (!block)
									 return std::nullopt;
								 const Definition& current = *block;
								 if (!current.sheet(sheetId))
								 {
									 t.refuse(QStringLiteral("edit.unknownElement"), { QString::number(sheetId) });
									 return std::nullopt;
								 }
								 if (current.sheets().size() == 1)
								 {
									 t.refuse(QStringLiteral("edit.lastSheet"), { QString::number(sheetId) });
									 return std::nullopt;
								 }
								 return block->remove(sheetId) ? std::optional<QVariant>(QVariant()) : std::nullopt;
							 });
							 if (result.ok)
								 keepLocationValid(context);
							 return result;
						 });
		}

		void addDefinitionCommands(CommandRegistry& registry)
		{
			registry.add({ QStringLiteral("block.new"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Creates a block definition with one sheet and tag letter A; returns its id.")),
						   { { QStringLiteral("name"), Type::Text, true, QStringLiteral("English name, not empty") } }, kEdit,
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "New Block")), {}, QStringLiteral(":/icons/commands/block.new.svg") },
						 projectOpen, [](CommandContext& context, const Args& args) {
							 const QString id = QStringLiteral("block.new");
							 const QString name = args.value(QStringLiteral("name")).toString().trimmed();
							 if (name.isEmpty())
								 return badArgument(id, QStringLiteral("name"));
							 return commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
								 Definition block(Definition::Kind::Block);
								 block.name = { { QStringLiteral("en"), name } };
								 block.tagLetter = QStringLiteral("A");
								 block.sheet(block.addSheet(QStringLiteral("Main")))->format = context.project.settings.defaultSheetFormat;	// D-046
								 if (!t.addDefinition(block))
									 return std::nullopt;
								 return QVariant(idText(block.id()));
							 });
						 });

			registry.add({ QStringLiteral("block.rename"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Renames a block definition; the name becomes its English name.")),
						   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("block definition id or English name") },
							 { QStringLiteral("name"), Type::Text, true, QStringLiteral("new English name, not empty") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Rename Block")), {}, {} },
						 projectOpen, [](CommandContext& context, const Args& args) {
							 const QString id = QStringLiteral("block.rename");
							 const QString name = args.value(QStringLiteral("name")).toString().trimmed();
							 if (name.isEmpty())
								 return badArgument(id, QStringLiteral("name"));
							 const QString text = args.value(QStringLiteral("definition")).toString();
							 const Definition* found = findDefinition(context.project, text);
							 if (!found)
								 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownDefinition"), { text });
							 const QUuid definition = found->id();
							 return commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
								 Definition* block = editBlock(t, definition);
								 if (!block)
									 return std::nullopt;
								 block->name = { { QStringLiteral("en"), name } };
								 return QVariant();
							 });
						 });

			registry.add({ QStringLiteral("definition.delete"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Removes a part or block definition from the project; refused while it is placed anywhere.")),
						   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("definition id or English name") } }, kEdit | CommandFlag::Destructive,
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Delete Definition")), {}, {} },
						 projectOpen, [](CommandContext& context, const Args& args) {
							 const QString text = args.value(QStringLiteral("definition")).toString();
							 const Definition* found = findDefinition(context.project, text);
							 if (!found)
								 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownDefinition"), { text });
							 const QUuid definition = found->id();
							 if (definition == context.project.root)
								 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.rootDefinition"), { idText(definition) });
							 if (const int placements = placementsOf(context.project, definition); placements > 0)
								 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.definitionInUse"), { idText(definition), QString::number(placements) });
							 CommandResult result = commitEdit(context, QStringLiteral("definition.delete"), [&](Transaction& t) -> std::optional<QVariant> {
								 return t.removeDefinition(definition) ? std::optional<QVariant>(QVariant()) : std::nullopt;
							 });
							 if (result.ok)
								 keepLocationValid(context);
							 return result;
						 });
		}

		// Grid units of the file format's appearance (sizes and offsets): 0 to 10000.
		constexpr double kMaxAppearanceUnits = 10000;

		// A whole number (not text) in minimum..maximum; nullopt otherwise.
		std::optional<double> wholeNumber(const QVariant& value, double minimum, double maximum)
		{
			bool ok = false;
			const double number = value.toDouble(&ok);
			if (!ok || value.typeId() == QMetaType::QString || value.typeId() == QMetaType::Bool || number < minimum || number > maximum
				|| number != std::floor(number))
				return std::nullopt;
			return number;
		}

		std::optional<int> appearanceUnits(const QVariant& value)
		{
			const std::optional<double> number = wholeNumber(value, 0, kMaxAppearanceUnits);
			return number ? std::optional<int>(int(*number)) : std::nullopt;
		}

		std::optional<PinSide> sideOf(const QString& text)
		{
			const std::pair<const char*, PinSide> sides[] = {
				{ "left", PinSide::Left }, { "right", PinSide::Right }, { "top", PinSide::Top }, { "bottom", PinSide::Bottom } };
			for (const auto& [name, side] : sides)
				if (text == QLatin1String(name))
					return side;
			return std::nullopt;
		}

		// The `definition` argument, else the current block; edit.unknownDefinition (the text) when it names nothing.
		std::optional<QUuid> definitionArgument(const CommandContext& context, const Args& args, CommandResult& refused)
		{
			if (!args.contains(QStringLiteral("definition")))
				return context.block;
			const QString text = args.value(QStringLiteral("definition")).toString();
			const Definition* found = findDefinition(context.project, text);
			if (!found)
			{
				refused = failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownDefinition"), { text });
				return std::nullopt;
			}
			return found->id();
		}

		// An English text, other languages dropped; empty: none.
		LocalizedText englishText(const QString& text)
		{
			return text.isEmpty() ? LocalizedText() : LocalizedText{ { QStringLiteral("en"), text } };
		}

		void addAppearanceCommands(CommandRegistry& registry)
		{
			registry.add({ QStringLiteral("block.setAppearance"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Changes how a block looks where it is placed: size, title, description, image and pin positions; arguments not given stay.")),
						   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("block definition id or English name") },
							 { QStringLiteral("size"), Type::Point, false, QStringLiteral("body [width, height] in grid units, 0 to 10000; a side of 0 is sized from the ports") },
							 { QStringLiteral("title"), Type::Text, false, QStringLiteral("English title shown on the body; other languages are dropped; empty: the block's name") },
							 { QStringLiteral("description"), Type::Text, false, QStringLiteral("English description; other languages are dropped; empty: none") },
							 { QStringLiteral("image"), Type::Text, false, QStringLiteral("id of a resource of the block; empty removes the image and its resource") },
							 { QStringLiteral("pins"), Type::Records, false,
							   QStringLiteral("outer pin positions [{port, side, offset}]: port instance id, left|right|top|bottom, grid units along the side; "
											  "ports not listed stay") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Block Appearance")), {}, {} },
						 projectOpen, [](CommandContext& context, const Args& args) {
							 const QString id = QStringLiteral("block.setAppearance");
							 CommandResult refused;
							 const std::optional<QUuid> definition = definitionArgument(context, args, refused);
							 if (!definition)
								 return refused;
							 AppearanceChange change;
							 if (args.contains(QStringLiteral("size")))
							 {
								 const QVariant value = args.value(QStringLiteral("size"));
								 const QVariantList pair = value.toList();
								 const std::optional<int> width = value.typeId() == QMetaType::QPoint ? appearanceUnits(value.toPoint().x()) : appearanceUnits(pair.value(0));
								 const std::optional<int> height = value.typeId() == QMetaType::QPoint ? appearanceUnits(value.toPoint().y()) : appearanceUnits(pair.value(1));
								 if (!width || !height)
									 return badArgument(id, QStringLiteral("size"));
								 change.size = QSize(*width, *height);
							 }
							 if (args.contains(QStringLiteral("title")))
								 change.title = englishText(args.value(QStringLiteral("title")).toString().trimmed());
							 if (args.contains(QStringLiteral("description")))
								 change.description = englishText(args.value(QStringLiteral("description")).toString().trimmed());
							 if (args.contains(QStringLiteral("image")))
								 change.image = args.value(QStringLiteral("image")).toString().trimmed();
							 for (const QVariant& item : args.value(QStringLiteral("pins")).toList())
							 {
								 const QVariantMap pin = item.toMap();
								 const std::optional<double> port = wholeNumber(pin.value(QStringLiteral("port")), 1, double((std::numeric_limits<Id>::max)()));
								 const std::optional<PinSide> side = sideOf(pin.value(QStringLiteral("side")).toString());
								 const std::optional<int> offset = appearanceUnits(pin.value(QStringLiteral("offset")));
								 if (!port || !side || !offset || pin.size() != 3 || change.pins.count(Id(*port)))
									 return badArgument(id, QStringLiteral("pins"));
								 change.pins[Id(*port)] = PinPlacement{ *side, *offset, {} };
							 }
							 return commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
								 return setAppearance(t, *definition, change) ? std::optional<QVariant>(QVariant()) : std::nullopt;
							 });
						 });

			registry.add({ QStringLiteral("block.setImage"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Embeds an image file in a block and shows it on the body; the image it replaces is removed. Returns the resource id.")),
						   { { QStringLiteral("definition"), Type::Text, false, QStringLiteral("block definition id or English name; default: the current block") },
							 { QStringLiteral("file"), Type::Text, true, QStringLiteral("path of a PNG, JPEG, GIF, ... image; at most 4 MiB and 4096 x 4096 pixels") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Block Image")), {}, {} },
						 projectOpen, [](CommandContext& context, const Args& args) {
							 const QString id = QStringLiteral("block.setImage");
							 CommandResult refused;
							 const std::optional<QUuid> definition = definitionArgument(context, args, refused);
							 if (!definition)
								 return refused;
							 const QString path = args.value(QStringLiteral("file")).toString();
							 if (path.isEmpty())
								 return badArgument(id, QStringLiteral("file"));
							 QFile file(path);
							 if (!file.open(QIODevice::ReadOnly))
								 return failure(Diagnostic::Source::File, QStringLiteral("file.readFailed"), { path, file.errorString() });
							 if (file.size() > kMaxResourceBytes)	// refused before reading
								 return failure(Diagnostic::Source::File, QStringLiteral("file.tooLarge"), { path, QString::number(kMaxResourceBytes) });
							 Resource image;
							 image.data = file.readAll();
							 if (image.data.size() > kMaxResourceBytes)
								 return failure(Diagnostic::Source::File, QStringLiteral("file.tooLarge"), { path, QString::number(kMaxResourceBytes) });
							 QBuffer buffer(&image.data);
							 QImageReader reader(&buffer);
							 const QByteArray format = reader.format();
							 const QSize pixels = reader.size();
							 if (format.isEmpty() || !pixels.isValid())
								 return failure(Diagnostic::Source::File, QStringLiteral("file.notImage"), { path });
							 if (pixels.width() > kMaxImagePixels || pixels.height() > kMaxImagePixels)
								 return failure(Diagnostic::Source::File, QStringLiteral("file.tooLarge"), { path, QString::number(kMaxImagePixels) });
							 image.type = QStringLiteral("image/") + QString::fromLatin1(format);
							 return commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
								 const QString resource = setImage(t, *definition, image);
								 return resource.isEmpty() ? std::nullopt : std::optional<QVariant>(resource);
							 });
						 });
		}

		void addStructureQueries(CommandRegistry& registry)
		{
			registry.add({ QStringLiteral("query.sheets"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sheets of a block (default: the current one): id, name, format, function, location, circuit, titleBlock (project when it follows the project), fields.")),
						   { { QStringLiteral("definition"), Type::Text, false, QStringLiteral("block definition id or English name; default: the current block") } }, kQuery,
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Sheets")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 const Definition* block = args.contains(QStringLiteral("definition"))
														   ? findDefinition(context.project, args.value(QStringLiteral("definition")).toString())
														   : context.project.definition(context.block);
							 if (args.contains(QStringLiteral("definition")) && !block)
								 return badArgument(QStringLiteral("query.sheets"), QStringLiteral("definition"));
							 QVariantList sheets;
							 for (const Sheet& sheet : block ? block->sheets() : std::vector<Sheet>())
							 {
								 QVariantMap fields;
								 for (const auto& [key, text] : sheet.fields)
									 fields.insert(key, text);
								 sheets.append(QVariantMap{ { QStringLiteral("id"), qulonglong(sheet.id()) },
															{ QStringLiteral("name"), sheet.name },
															{ QStringLiteral("format"), sheet.format },
															{ QStringLiteral("function"), sheet.function },
															{ QStringLiteral("location"), sheet.location },
															{ QStringLiteral("circuit"), sheet.circuit },
															{ QStringLiteral("titleBlock"), sheet.titleBlock ? titleBlockStyleName(*sheet.titleBlock) : QStringLiteral("project") },
															{ QStringLiteral("fields"), fields } });
							 }
							 return success(sheets);
						 });

			registry.add({ QStringLiteral("query.definitions"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Definitions of the project: id, kind, name, whether it is the root, and how often blocks place it.")), {}, kQuery,
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Definitions")), {}, {} },
						 {}, [](CommandContext& context, const Args&) {
							 const Project& project = context.project;
							 QVariantList definitions;
							 for (const auto& [id, definition] : project.definitions())
							 {
								 const QString kind = definition.kind() == Definition::Kind::Part	 ? QStringLiteral("part")
													  : definition.kind() == Definition::Kind::Block ? QStringLiteral("block")
																									 : definition.unknownKind();
								 definitions.append(QVariantMap{ { QStringLiteral("id"), idText(id) },
																 { QStringLiteral("kind"), kind },
																 { QStringLiteral("name"), nameOf(definition) },
																 { QStringLiteral("root"), id == project.root },
																 { QStringLiteral("instances"), placementsOf(project, id) } });
							 }
							 return success(definitions);
						 });

			registry.add({ QStringLiteral("query.whereUsed"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Where a definition is placed: holder block, sheet, instance, tag and instance path, once per path from the root.")),
						   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("definition id or English name") } }, kQuery,
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Where Used")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 const Project& project = context.project;
							 const Definition* found = findDefinition(project, args.value(QStringLiteral("definition")).toString());
							 if (!found)
								 return badArgument(QStringLiteral("query.whereUsed"), QStringLiteral("definition"));
							 const QUuid target = found->id();
							 auto entryOf = [](const Definition& holder, Id sheet, const Instance& instance) {
								 const Device* device = holder.device(instance.device());
								 return QVariantMap{ { QStringLiteral("definition"), idText(holder.id()) },
													 { QStringLiteral("sheet"), qulonglong(sheet) },
													 { QStringLiteral("instance"), qulonglong(instance.id()) },
													 { QStringLiteral("tag"), device ? device->tag : QString() } };
							 };
							 QVariantList uses;
							 std::set<QUuid> reached{ project.root };
							 walkFromRoot(project, [&](const InstancePath& path, const Definition& holder, Id sheet, const Instance& instance) {
								 reached.insert(instance.definition);
								 if (instance.definition != target)
									 return;
								 QVariantMap entry = entryOf(holder, sheet, instance);
								 entry.insert(QStringLiteral("path"), pathList(path));
								 uses.append(entry);
							 });
							 for (const auto& [id, holder] : project.definitions())
							 {
								 if (reached.count(id))
									 continue;
								 for (const auto& [sheet, instance] : instancesById(holder))
									 if (instance->definition == target)
										 uses.append(entryOf(holder, sheet, *instance));
							 }
							 return success(uses);
						 });
		}
	}

	void addBlockCommands(CommandRegistry& registry)
	{
		addViewCommands(registry);
		addSheetCommands(registry);
		addDefinitionCommands(registry);
		addAppearanceCommands(registry);
		addStructureQueries(registry);
	}
}

// @file StandardCommands.cpp
// @brief The M1 commands and queries (05-editor-architecture sections 2 and 11): file, edit, clipboard, ERC, simulation, queries.
#include "BlockCommands.h"
#include "BlockEditCommands.h"
#include "BlockLockCommands.h"
#include "BlockParameterCommands.h"
#include "BusCommands.h"
#include "CrossReferenceCommands.h"
#include "DeviceCommands.h"
#include "DocumentCommands.h"
#include "ExportCommands.h"
#include "FindCommands.h"
#include "InstanceTextCommands.h"
#include "LabelCommands.h"
#include "LibraryCommands.h"
#include "ParameterValueCommands.h"
#include "ReportCommands.h"
#include "PartCommands.h"
#include "SheetContentCommands.h"
#include "TestCommands.h"
#include "TraceCommands.h"
#include "WireCommands.h"
#include "commands/CommandRegistry.h"
#include "commands/StimulusFile.h"
#include "edit/Operations.h"
#include "file/Fragment.h"
#include "file/ProjectFile.h"
#include "model/Binding.h"
#include "model/Keys.h"
#include "simulation/Compile.h"
#include "simulation/Measurements.h"
#include "simulation/ParameterCheck.h"
#include "simulation/SignalNotation.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonObject>
#include <QPoint>
#include <QSaveFile>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;
		constexpr unsigned kAnyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;
		constexpr double kAdvanceTimeout = 3600.0;	// s of wall time; only a hung worker reaches it

		Diagnostic error(Diagnostic::Source source, const QString& code, const QStringList& arguments)
		{
			Diagnostic diagnostic;
			diagnostic.source = source;
			diagnostic.code = code;
			diagnostic.arguments = arguments;
			return diagnostic;
		}

		CommandResult failure(std::vector<Diagnostic> diagnostics)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics = std::move(diagnostics);
			return result;
		}

		CommandResult failure(const QString& code, const QStringList& arguments)
		{
			return failure({ error(Diagnostic::Source::Command, code, arguments) });
		}

		// The resource path of a command's icon (ribbon, menus): core/resources/icons/commands/<id>.svg (T-040).
		QString iconOf(const char* id)
		{
			return QStringLiteral(":/icons/commands/") + QString::fromLatin1(id) + QStringLiteral(".svg");
		}

		CommandResult success(const QVariant& data = {})
		{
			CommandResult result;
			result.data = data;
			return result;
		}

		Id idOf(const Args& args, const char* name)
		{
			return Id(args.value(QString::fromLatin1(name)).toULongLong());
		}

		QPoint pointOf(const QVariant& value)
		{
			if (value.typeId() == QMetaType::QPoint)
				return value.toPoint();
			const QVariantList pair = value.toList();
			return QPoint(int(std::lround(pair[0].toDouble())), int(std::lround(pair[1].toDouble())));
		}

		// The definition of the part or block `instance` inside the block reached through `path` from the root.
		const Definition* definitionOf(const Project& project, const std::vector<Id>& path, Id instance)
		{
			const Definition* block = project.definition(project.root);
			for (Id step : path)
			{
				const Instance* inside = block ? block->instance(step) : nullptr;
				block = inside ? project.definitionOf(*inside) : nullptr;
			}
			const Instance* part = block ? block->instance(instance) : nullptr;
			return part ? project.definitionOf(*part) : nullptr;
		}

		// A definition by id text, else by English name.
		const Definition* findDefinition(const Project& project, const QString& text)
		{
			if (const Definition* byId = project.definition(QUuid::fromString(text)))
				return byId;
			for (const auto& entry : project.definitions())
				if (entry.second.name.count(QStringLiteral("en")) && entry.second.name.at(QStringLiteral("en")) == text)
					return &entry.second;
			return nullptr;
		}

		// The device (or instance) of the current block that notation names (D-037): a tag, case-insensitive, a leading
		// `-` ignored; as an instance the only instance bound to that device, or `#17`. nullopt for none or several.
		std::optional<Id> elementOf(const CommandContext& context, const QString& notation, bool device)
		{
			const Definition* block = context.project.definition(context.block);
			const QString text = notation.startsWith(QLatin1Char('-')) ? notation.mid(1) : notation;
			if (!block)
				return std::nullopt;
			if (!device && text.startsWith(QLatin1Char('#')))
			{
				bool ok = false;
				const Id number = text.mid(1).toUInt(&ok);
				return ok && block->instance(number) ? std::optional<Id>(number) : std::nullopt;
			}
			std::vector<Id> found;
			for (const Device& candidate : block->devices())
				if (candidate.tag.compare(text, Qt::CaseInsensitive) == 0)
					found.push_back(candidate.id());
			if (found.size() != 1 || device)
				return found.size() == 1 ? std::optional<Id>(found.front()) : std::nullopt;
			std::vector<Id> bound;
			for (const Sheet& sheet : block->sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.device() == found.front())
						bound.push_back(instance.id());
			return bound.size() == 1 ? std::optional<Id>(bound.front()) : std::nullopt;
		}

		// Wraps a run function: the Element arguments `instance` and `device` given as notation become ids first; one
		// that names nothing or more than one thing fails with command.badArgument (command id, argument name).
		template<typename Run>
		CommandRegistry::RunFn resolvingElements(const QString& id, Run run)
		{
			return [id, run](CommandContext& context, const Args& given) {
				Args args = given;
				for (const QString& name : { QStringLiteral("instance"), QStringLiteral("device") })
				{
					if (args.value(name).typeId() != QMetaType::QString)
						continue;
					const std::optional<Id> element = elementOf(context, args.value(name).toString(), name == QLatin1String("device"));
					if (!element)
						return failure(QStringLiteral("command.badArgument"), { id, name });
					args[name] = qulonglong(*element);
				}
				return run(context, args);
			};
		}

		// An Elements argument as ids: numbers as they are, text as instance notation; absent, the selection.
		// nullopt when notation names no instance or more than one.
		std::optional<std::vector<Id>> elementsOf(const CommandContext& context, const Args& args, const QString& name)
		{
			if (!args.contains(name))
				return context.selection;
			const QVariant value = args.value(name);
			const QVariantList items = value.typeId() == QMetaType::QVariantList ? value.toList() : QVariantList{ value };
			std::vector<Id> ids;
			for (const QVariant& item : items)
			{
				if (item.typeId() != QMetaType::QString)
				{
					ids.push_back(Id(item.toULongLong()));
					continue;
				}
				const std::optional<Id> element = elementOf(context, item.toString(), false);
				if (!element)
					return std::nullopt;
				ids.push_back(*element);
			}
			return ids;
		}

		// A definition the project has, else one of a library (to embed), by id text or English name.
		std::pair<const Definition*, const Project*> findPlaceable(const CommandContext& context, const QString& text)
		{
			if (const Definition* own = findDefinition(context.project, text))
				return { own, nullptr };
			for (const Project& library : context.libraries)
				if (const Definition* found = findDefinition(library, text))
					return { found, &library };
			return { nullptr, nullptr };
		}

		std::optional<ActionBinding> bindingOf(const QVariant& value)
		{
			static const std::map<QString, ActionSource::Kind> kinds = {
				{ QStringLiteral("mouse"), ActionSource::Kind::Mouse }, { QStringLiteral("key"), ActionSource::Kind::Key }, { QStringLiteral("device"), ActionSource::Kind::Device } };
			ActionBinding binding;
			for (const QVariant& item : value.toList())
			{
				const QVariantMap map = item.toMap();
				const auto kind = kinds.find(map.value(QStringLiteral("kind")).toString());
				if (kind == kinds.end())
					return std::nullopt;
				ActionSource source;
				source.kind = kind->second;
				source.key = map.value(QStringLiteral("key")).toString();
				source.keyDown = source.kind == ActionSource::Kind::Key ? map.value(QStringLiteral("keyDown")).toString() : QString();	// analog key pair (T-180)
				source.mode = map.value(QStringLiteral("mode")).toString() == QLatin1String("toggle") ? ActionSource::Mode::Toggle : ActionSource::Mode::Hold;
				binding.push_back(source);
			}
			return binding;
		}

		// Runs `change` in one transaction labelled with the command id. `change` returns the result data, or
		// nullopt when the operation refused: its reason, else edit.refused (argument the command id).
		template<typename Change>
		CommandResult commitEdit(CommandContext& context, const QString& id, Change change)
		{
			Transaction transaction(context.project, id);
			const std::optional<QVariant> data = change(transaction);
			if (!data)
				return failure({ transaction.refusal() ? *transaction.refusal() : error(Diagnostic::Source::Edit, QStringLiteral("edit.refused"), { id }) });
			CommitResult commit = transaction.commit();
			if (!commit.errors.empty())
				return failure(std::move(commit.errors));
			CommandResult result = success(*data);
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}

		std::optional<QVariant> done(bool ok)
		{
			return ok ? std::optional<QVariant>(QVariant()) : std::nullopt;
		}

		std::optional<QVariant> newId(Id id)
		{
			return id != 0 ? std::optional<QVariant>(QVariant(qulonglong(id))) : std::nullopt;
		}

		// compile() and the ERC checks kept outside it (T-073: orphaned parameter values; I-040: values outside the
		// declared range), findings appended.
		CompileResult compileChecked(const Project& project, const QUuid& root)
		{
			CompileResult result = compile(project, root);
			for (Diagnostic& finding : parameterValueFindings(project, root))
				result.diagnostics.push_back(std::move(finding));
			applyErcSettings(project.settings, result.diagnostics);	// compile() has applied them to its own findings
			return result;
		}

		QVariant toVariant(const SignalValue& value)
		{
			return std::visit([](const auto& v) { return QVariant::fromValue(v); }, value);
		}

		// A parameter value as given to edit.setParameter: text starting with '=' is a formula (T-071), the rest a
		// literal. The argument type check has already accepted it.
		std::optional<ParameterValue> parameterArgument(const QVariant& value)
		{
			const std::optional<SignalValue> literal = toSignalValue(value);
			if (!literal)
				return std::nullopt;
			if (const QString* text = std::get_if<QString>(&*literal); text && text->startsWith(QLatin1Char('=')))
				return Formula{ text->mid(1) };
			return CircuitSimulator::parameterValueOf(*literal);
		}

		// T-069: every definition of the project as it is now counts as saved.
		void recordSaved(CommandContext& context)
		{
			context.saved.clear();
			for (const auto& [id, definition] : context.project.definitions())
				context.saved[id] = SavedDefinition{ definition.stamp(), definition.revision };
		}

		// file.open, file.new, file.close: the project and its file replace the old ones; the runner, findings and
		// selection go; the root block and its first sheet become current.
		void replaceProject(CommandContext& context, Project project, const QString& path)
		{
			context.runner.reset();
			context.simulationRoot = QUuid();
			context.simulationStep = 0;
			context.replay.reset();
			context.findings.clear();
			context.pauseWhen.clear();
			context.selection.clear();
			context.project = std::move(project);
			context.path = path;
			context.olderFormat = 0;
			context.block = context.project.root;
			context.instancePath.clear();
			const Definition* root = context.project.definition(context.block);
			context.sheet = root && !root->sheets().empty() ? root->sheets().front().id() : 0;
			recordSaved(context);
		}

		// file.save, file.saveAs. Over the project's file of an older format (file.open loadOnly) only with `confirmOlder`.
		CommandResult saveTo(CommandContext& context, const QString& path, bool confirmOlder)
		{
			if (path.isEmpty())
				return failure(QStringLiteral("file.noPath"), {});
			if (context.olderFormat != 0 && !confirmOlder
				&& QFileInfo(path).absoluteFilePath().compare(QFileInfo(context.path).absoluteFilePath(), Qt::CaseInsensitive) == 0)
				return failure({ error(Diagnostic::Source::File, QStringLiteral("file.olderFormatOverwrite"), { path, QString::number(context.olderFormat) }) });
			// The save stamps the modified date (UTC, whole seconds) and gives a project without an id one;
			// a failed save keeps both as they were.
			Project& project = context.project;
			const QUuid oldId = project.id;
			const QDateTime oldModified = project.properties.modified;
			QDateTime now = QDateTime::currentDateTimeUtc();
			now.setTime(QTime(now.time().hour(), now.time().minute(), now.time().second()));
			if (project.id.isNull())
				project.id = QUuid::createUuid();
			project.properties.modified = now;
			// T-069 (04 section 6): one revision step for each definition changed since the last load or save. A library
			// definition (with an origin) keeps the library's revision; an unknown kind keeps its raw data.
			std::vector<std::pair<Definition*, int>> bumped;	// with the revision before
			for (const auto& [id, saved] : context.saved)
			{
				Definition* definition = project.definition(id);
				if (!definition || definition->stamp() == saved.stamp || !definition->origin.empty()
					|| definition->kind() == Definition::Kind::Unknown)
					continue;
				bumped.emplace_back(definition, definition->revision);
				definition->revision = std::max(definition->revision, saved.revision) + 1;
			}
			Diagnostic problem;
			if (!saveProject(path, project, problem))
			{
				project.id = oldId;
				project.properties.modified = oldModified;
				for (const auto& [definition, revision] : bumped)
					definition->revision = revision;
				return failure({ problem });
			}
			context.path = path;
			context.olderFormat = 0;
			recordSaved(context);
			return success(path);
		}

		void addFileCommands(CommandRegistry& registry)
		{
			registry.add({ QStringLiteral("file.open"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens a project file or resource; the root block becomes current. With `untitled` the project gets no file (Save asks for one); with `file` that file is the project's (recovery of an autosave). A file of an older format is converted in memory; `older` decides whether it is saved at once.")),
						   { { QStringLiteral("path"), Type::Text, true, QStringLiteral("file or resource path") },
							 { QStringLiteral("untitled"), Type::Bool, false, QStringLiteral("open as an untitled copy; default false") },
							 { QStringLiteral("file"), Type::Text, false, QStringLiteral("the project's file instead of `path`; ignored with `untitled`") },
							 { QStringLiteral("older"), Type::Text, false, QStringLiteral("file of an older format: migrateAndSave (save it converted at once, with .bak) or loadOnly (leave the file); default loadOnly") } },
						   CommandFlag::EditMode | CommandFlag::ChangesDocument | CommandFlag::Destructive, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Open")), QKeySequence(Qt::CTRL | Qt::Key_O), iconOf("file.open") },
						 {}, [](CommandContext& context, const Args& args) {
							 const QString older = args.value(QStringLiteral("older"), QStringLiteral("loadOnly")).toString();
							 if (older != QLatin1String("loadOnly") && older != QLatin1String("migrateAndSave"))
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("file.open"), QStringLiteral("older") });
							 Project project;
							 Diagnostic problem;
							 const QString path = args.value(QStringLiteral("path")).toString();
							 int migratedFrom = 0;
							 if (!loadProject(path, project, problem, &migratedFrom))
								 return failure({ problem });
							 const bool untitled = args.value(QStringLiteral("untitled"), false).toBool();
							 const QString file = args.value(QStringLiteral("file"), path).toString();
							 replaceProject(context, std::move(project), untitled ? QString() : file);
							 if (!untitled && file == path)
								 context.olderFormat = migratedFrom;
							 // A recovered autosave (T-069): what differs from the project's file counts as changed since the last save.
							 Project onDisk;
							 int onDiskMigratedFrom = 0;
							 if (!untitled && file != path && loadProject(file, onDisk, problem, &onDiskMigratedFrom))
							 {
								 context.olderFormat = onDiskMigratedFrom;	// recovered work is never saved by migrateAndSave
								 for (const auto& [id, definition] : context.project.definitions())
								 {
									 const Definition* saved = onDisk.definition(id);
									 if (!saved)
										 context.saved.erase(id);
									 else if (!(*saved == definition))
										 context.saved[id] = SavedDefinition{ 0, saved->revision };
								 }
							 }
							 // T-095 (04 section 4): migrateAndSave writes the converted file at once; a failed save leaves it
							 // open as loadOnly and reports why.
							 CommandResult result = success(path);
							 if (context.olderFormat != 0 && file == path && older == QLatin1String("migrateAndSave"))
								 result.diagnostics = saveTo(context, file, true).diagnostics;
							 return result;
						 });

			registry.add({ QStringLiteral("file.new"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Starts a new, untitled project: a root block with one empty sheet.")), {},
						   CommandFlag::EditMode | CommandFlag::ChangesDocument | CommandFlag::Destructive, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "New")), QKeySequence(Qt::CTRL | Qt::Key_N), iconOf("file.new") },
						 {}, [](CommandContext& context, const Args&) {
							 Project project;
							 project.id = QUuid::createUuid();
							 project.properties.titleBlock = TitleBlockStyle::Compact;	// T-218; files without the key stay ISO
							 Definition root(Definition::Kind::Block);
							 const Id sheet = root.addSheet(QStringLiteral("Main"));
							 root.sheet(sheet)->format = project.settings.defaultSheetFormat;	// D-046
							 project.root = root.id();
							 project.addDefinition(root);
							 replaceProject(context, std::move(project), QString());
							 context.sheet = sheet;
							 return success();
						 });

			registry.add({ QStringLiteral("file.close"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Closes the project; no project is open afterwards.")), {},
						   CommandFlag::EditMode | CommandFlag::ChangesDocument | CommandFlag::Destructive, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Close")), QKeySequence(Qt::CTRL | Qt::Key_W), iconOf("file.close") },
						 [](const CommandContext& context) { return !context.project.root.isNull(); },
						 [](CommandContext& context, const Args&) {
							 replaceProject(context, Project(), QString());
							 return success();
						 });

			const ArgumentInfo confirmOlder{ QStringLiteral("confirmOlder"), Type::Bool, false, QStringLiteral("overwrite the project's file of an older format (opened with loadOnly); default false") };
			registry.add({ QStringLiteral("file.save"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Saves the project, to `path` when given (it becomes the project's file).")),
						   { { QStringLiteral("path"), Type::Text, false, QStringLiteral("file path; default: the project's file") }, confirmOlder }, kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Save")), QKeySequence(Qt::CTRL | Qt::Key_S), iconOf("file.save") },
						 {}, [](CommandContext& context, const Args& args) {
							 return saveTo(context, args.value(QStringLiteral("path"), context.path).toString(), args.value(QStringLiteral("confirmOlder"), false).toBool());
						 });

			registry.add({ QStringLiteral("file.saveAs"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Saves the project to `path`; it becomes the project's file.")),
						   { { QStringLiteral("path"), Type::Text, true, QStringLiteral("file path") }, confirmOlder }, kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Save As")),
						   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), iconOf("file.saveAs") },
						 {}, [](CommandContext& context, const Args& args) {
							 return saveTo(context, args.value(QStringLiteral("path")).toString(), args.value(QStringLiteral("confirmOlder"), false).toBool());
						 });

			// Dev command (T-034), seed of M3's "update from library": whole definitions are replaced, ids kept.
			registry.add({ QStringLiteral("file.updateDefinitions"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces every definition of the project that the library project has (same id) by the library's; returns the replaced ids.")),
						   { { QStringLiteral("library"), Type::Text, true, QStringLiteral("library project: file or resource path") } },
						   kEdit | CommandFlag::Destructive, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Update Definitions from Library")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 Project library;
							 Diagnostic problem;
							 if (!loadProject(args.value(QStringLiteral("library")).toString(), library, problem))
								 return failure({ problem });
							 return commitEdit(context, QStringLiteral("file.updateDefinitions"), [&](Transaction& t) {
								 QStringList replaced;
								 for (const auto& [id, definition] : library.definitions())
									 if (Definition* own = t.edit(id); own && !(*own == definition))
									 {
										 *own = definition;
										 replaced.append(id.toString(QUuid::WithoutBraces));
									 }
								 return std::optional<QVariant>(replaced);
							 });
						 });
		}

		void addEditCommands(CommandRegistry& registry)
		{
			const ArgumentInfo sheet{ QStringLiteral("sheet"), Type::Id, false, QStringLiteral("sheet id; default: the current sheet") };
			const ArgumentInfo instance{ QStringLiteral("instance"), Type::Element, true, QStringLiteral("instance id or notation (K1, #17)") };
			const ArgumentInfo key{ QStringLiteral("key"), Type::Text, true, QStringLiteral("parameter or action key") };
			const auto sheetOf = [](const CommandContext& context, const Args& args) {
				return args.contains(QStringLiteral("sheet")) ? idOf(args, "sheet") : context.sheet;
			};

			registry.add({ QStringLiteral("edit.place"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Places an instance of a definition (id or English name) at a grid point.")),
						   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("definition id or English name") },
							 { QStringLiteral("x"), Type::Number, false, QStringLiteral("default: the cursor") },
							 { QStringLiteral("y"), Type::Number, false, QStringLiteral("default: the cursor") },
							 { QStringLiteral("rotation"), Type::Number, false, QStringLiteral("0, 90, 180 or 270") },
							 { QStringLiteral("mirrored"), Type::Bool, false, {} }, sheet },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Place Part")), {}, iconOf("edit.place") },
						 {}, [sheetOf](CommandContext& context, const Args& args) {
							 const auto [definition, library] = findPlaceable(context, args.value(QStringLiteral("definition")).toString());
							 if (!definition)
								 return failure(QStringLiteral("edit.unknownDefinition"), { args.value(QStringLiteral("definition")).toString() });
							 Instance placed;
							 placed.definition = definition->id();
							 placed.position = QPoint(int(std::lround(args.value(QStringLiteral("x"), context.cursor.x()).toDouble())),
													  int(std::lround(args.value(QStringLiteral("y"), context.cursor.y()).toDouble())));
							 placed.rotation = args.value(QStringLiteral("rotation"), 0).toInt();
							 placed.mirrored = args.value(QStringLiteral("mirrored"), false).toBool();
							 const Project* source = library;
							 return commitEdit(context, QStringLiteral("edit.place"), [&](Transaction& t) {
								 if (source && !embedDefinition(t, *source, placed.definition))
									 return std::optional<QVariant>();
								 return newId(placeInstance(t, context.block, sheetOf(context, args), placed));
							 });
						 });

			const ArgumentInfo elements{ QStringLiteral("elements"), Type::Elements, false, QStringLiteral("instances, wires, labels and graphics (ids or notation); default: the selection") };
			registry.add({ QStringLiteral("edit.move"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Moves instances, wires, labels and graphics by a grid offset; attached wire ends follow.")),
						   { elements, { QStringLiteral("dx"), Type::Number, true, {} }, { QStringLiteral("dy"), Type::Number, true, {} },
							 { QStringLiteral("detach"), Type::Bool, false, QStringLiteral("move only the elements, wires stay where they are; default false") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Move")), {}, iconOf("edit.move") },
						 {}, [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("elements"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.move"), QStringLiteral("elements") });
							 const QPoint offset(int(std::lround(args.value(QStringLiteral("dx")).toDouble())), int(std::lround(args.value(QStringLiteral("dy")).toDouble())));
							 const bool detach = args.value(QStringLiteral("detach"), false).toBool();
							 return commitEdit(context, QStringLiteral("edit.move"), [&](Transaction& t) {
								 return done(moveElements(t, context.block, *ids, offset, detach));
							 });
						 });

			registry.add({ QStringLiteral("edit.rotate"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Rotates instances, wires, labels and graphics clockwise by quarter turns; attached wire ends follow.")),
						   { elements, { QStringLiteral("steps"), Type::Number, false, QStringLiteral("quarter turns, default 1; negative: counter-clockwise") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Rotate")), QKeySequence(Qt::Key_R), iconOf("edit.rotate") },
						 {}, [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("elements"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.rotate"), QStringLiteral("elements") });
							 const int steps = int(std::lround(args.value(QStringLiteral("steps"), 1).toDouble()));
							 return commitEdit(context, QStringLiteral("edit.rotate"), [&](Transaction& t) {
								 return done(rotateElements(t, context.block, *ids, steps));
							 });
						 });

			registry.add({ QStringLiteral("edit.mirror"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Mirrors instances, wires, labels and graphics left to right; attached wire ends follow.")),
						   { elements }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Mirror")), QKeySequence(Qt::SHIFT | Qt::Key_M), iconOf("edit.mirror") },
						 {}, [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("elements"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.mirror"), QStringLiteral("elements") });
							 return commitEdit(context, QStringLiteral("edit.mirror"), [&](Transaction& t) {
								 return done(mirrorElements(t, context.block, *ids));
							 });
						 });

			// T-194: Ctrl+A selects the whole current sheet (not the other sheets of the block); edit mode only. Ctrl+A is
			// QKeySequence::SelectAll on every platform (Qt::CTRL is Cmd on macOS); the standard key itself would need the
			// platform theme of a QGuiApplication, which CircuitSimCli has not.
			registry.add({ QStringLiteral("edit.selectAll"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Selects every instance, wire, label and graphic of the current sheet.")),
						   { { QStringLiteral("sheet"), Type::Id, false, QStringLiteral("sheet id in the current block; default: the current sheet") } },
						   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Select All")), QKeySequence(Qt::CTRL | Qt::Key_A),
						   iconOf("edit.selectAll") },
						 [](const CommandContext& context) { return !context.project.root.isNull(); },
						 [sheetOf](CommandContext& context, const Args& args) {
							 const Definition* block = context.project.definition(context.block);
							 const Id sheetId = sheetOf(context, args);
							 const Sheet* sheet = block ? block->sheet(sheetId) : nullptr;
							 if (!sheet)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.selectAll"), QStringLiteral("sheet") });
							 std::vector<Id> ids;
							 for (const Instance& instance : sheet->instances())
								 ids.push_back(instance.id());
							 for (const Wire& wire : sheet->wires())
								 ids.push_back(wire.id());
							 for (const Label& label : sheet->labels())
								 ids.push_back(label.id());
							 for (const Graphic& graphic : sheet->graphics())
								 ids.push_back(graphic.id());
							 context.selection = ids;
							 QVariantList data;
							 for (Id id : ids)
								 data.append(qulonglong(id));
							 return success(data);
						 });

			registry.add({ QStringLiteral("edit.addWire"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Draws a wire through grid points.")),
						   { { QStringLiteral("points"), Type::Points, true, QStringLiteral("[[x, y], ...]") }, sheet }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Add Wire")), {}, iconOf("edit.addWire") },
						 {}, [sheetOf](CommandContext& context, const Args& args) {
							 Wire wire;
							 for (const QVariant& point : args.value(QStringLiteral("points")).toList())
								 wire.points.push_back(pointOf(point));
							 return commitEdit(context, QStringLiteral("edit.addWire"), [&](Transaction& t) {
								 return newId(addWire(t, context.block, sheetOf(context, args), wire));
							 });
						 });

			registry.add({ QStringLiteral("edit.delete"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Deletes sheets, instances, wires, labels, graphics or devices.")),
						   { { QStringLiteral("element"), Type::Elements, false, QStringLiteral("one or a list (ids or notation); default: the selection") } },
						   kEdit | CommandFlag::Destructive, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Delete")), QKeySequence(Qt::Key_Delete), iconOf("edit.delete") },
						 {}, [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("element"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.delete"), QStringLiteral("element") });
							 CommandResult result = commitEdit(context, QStringLiteral("edit.delete"), [&](Transaction& t) {
								 return done(deleteElements(t, context.block, *ids));
							 });
							 if (result.ok)
							 {
								 std::vector<Id>& selection = context.selection;
								 selection.erase(std::remove_if(selection.begin(), selection.end(), [&ids](Id id) { return std::find(ids->begin(), ids->end(), id) != ids->end(); }),
												 selection.end());
							 }
							 return result;
						 });

			registry.add({ QStringLiteral("edit.bindDevice"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Binds an instance to a device; device 0 unbinds.")),
						   { instance, { QStringLiteral("device"), Type::Element, true, QStringLiteral("device id or tag") } }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Bind to Device")), {}, iconOf("edit.bindDevice") },
						 {}, resolvingElements(QStringLiteral("edit.bindDevice"), [](CommandContext& context, const Args& args) {
							 return commitEdit(context, QStringLiteral("edit.bindDevice"), [&](Transaction& t) {
								 return done(bindToDevice(t, context.block, idOf(args, "instance"), idOf(args, "device")));
							 });
						 }));

			registry.add({ QStringLiteral("edit.unbind"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Unbinds contacts from their device; other elements are left as they are.")),
						   { elements }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Unbind")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("elements"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.unbind"), QStringLiteral("elements") });
							 const Definition* block = context.project.definition(context.block);
							 std::vector<Id> bound;
							 for (Id id : *ids)
							 {
								 const Instance* instance = block ? block->instance(id) : nullptr;
								 if (instance && instance->device() != 0 && bindRole(context.project, *instance) == BindRole::Follower)
									 bound.push_back(id);
							 }
							 if (bound.empty())
								 return failure({ error(Diagnostic::Source::Edit, QStringLiteral("edit.notBound"), {}) });
							 return commitEdit(context, QStringLiteral("edit.unbind"), [&](Transaction& t) {
								 for (Id id : bound)
									 if (!bindToDevice(t, context.block, id, 0))
										 return std::optional<QVariant>();
								 return std::optional<QVariant>(QVariant());
							 });
						 });

			// Unlink Contacts (T-162): the separate contacts linked to a pushbutton or switch (followers bound to its device in
			// the current block) are unbound, in one step. Linking is the bind tool (tool.bind, tool.linkContacts).
			registry.add({ QStringLiteral("edit.unlinkContacts"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Unlinks the separate contacts linked to a pushbutton or switch.")),
						   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("instance id or notation S1; default: the only selected instance") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Unlink Contacts")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.unlinkContacts"), [](CommandContext& context, const Args& args) {
							 Id id = args.contains(QStringLiteral("instance")) ? idOf(args, "instance") : 0;
							 if (!args.contains(QStringLiteral("instance")) && context.selection.size() == 1)
								 id = context.selection.front();
							 const Definition* block = context.project.definition(context.block);
							 const Instance* source = block ? block->instance(id) : nullptr;
							 const Definition* part = source ? context.project.definitionOf(*source) : nullptr;
							 std::vector<Id> linked;
							 if (part && isManualDriver(*part) && source->device() != 0)
								 linked = linkedInstances(context.project, *block, id);
							 if (linked.empty())
								 return failure({ error(Diagnostic::Source::Edit, QStringLiteral("edit.noLinkedContacts"), {}) });
							 return commitEdit(context, QStringLiteral("edit.unlinkContacts"), [&](Transaction& t) {
								 for (Id contact : linked)
									 if (!bindToDevice(t, context.block, contact, 0))
										 return std::optional<QVariant>();
								 return std::optional<QVariant>(QVariant());
							 });
						 }));

			registry.add({ QStringLiteral("edit.setTag"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Renames a device.")),
						   { { QStringLiteral("device"), Type::Element, true, QStringLiteral("device id or tag") }, { QStringLiteral("tag"), Type::Text, true, {} } }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Rename Device")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setTag"), [](CommandContext& context, const Args& args) {
							 CommandResult result = commitEdit(context, QStringLiteral("edit.setTag"), [&](Transaction& t) {
								 return done(setTag(t, context.block, idOf(args, "device"), args.value(QStringLiteral("tag")).toString()));
							 });
							 if (const std::optional<Diagnostic> note = unusualTag(context.block, idOf(args, "device"), args.value(QStringLiteral("tag")).toString()); result.ok && note)
								 result.diagnostics.push_back(*note);	// T-102
							 return result;
						 }));

			// Terminal strip (T-164): the terminals move to the strip of that tag and keep or get a number on it.
			registry.add({ QStringLiteral("edit.setStrip"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Moves terminals to the terminal strip of a tag in one step; each gets the next number of that strip.")),
						   { { QStringLiteral("instance"), Type::Elements, false, QStringLiteral("one or a list (id or notation X1, #17); default: the selection") },
							 { QStringLiteral("strip"), Type::Text, true, QStringLiteral("tag of the strip, e.g. X2") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Terminal Strip")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setStrip"), [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("instance"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setStrip"), QStringLiteral("instance") });
							 return commitEdit(context, QStringLiteral("edit.setStrip"), [&](Transaction& t) {
								 return done(setStrip(t, context.block, *ids, args.value(QStringLiteral("strip")).toString()));
							 });
						 }));

			registry.add({ QStringLiteral("edit.setParameter"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets an editable parameter of instances in one step; without value it returns to the default.")),
						   { { QStringLiteral("instance"), Type::Elements, false, QStringLiteral("one or a list (id or notation K1, #17); default: the selection") },
							 key, { QStringLiteral("value"), Type::Value, false, {} } }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Parameter")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setParameter"), [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("instance"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setParameter"), QStringLiteral("instance") });
							 const std::optional<ParameterValue> value = args.contains(QStringLiteral("value")) ? parameterArgument(args.value(QStringLiteral("value"))) : std::nullopt;
							 return commitEdit(context, QStringLiteral("edit.setParameter"), [&](Transaction& t) {
								 return done(setParameter(t, context.block, *ids, args.value(QStringLiteral("key")).toString(), value));
							 });
						 }));

			// Contact count (T-162, D-058): the instances place the member of their contact family with that many poles.
			registry.add({ QStringLiteral("edit.setContacts"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the number of contacts of pushbuttons and switches in one step; a wired contact that would go refuses it.")),
						   { { QStringLiteral("instance"), Type::Elements, false, QStringLiteral("one or a list (id or notation S1, #17); default: the selection") },
							 { QStringLiteral("contacts"), Type::Number, true, QStringLiteral("1 to the largest variant, e.g. 4") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Contacts")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setContacts"), [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("instance"));
							 const double requested = args.value(QStringLiteral("contacts")).toDouble();
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setContacts"), QStringLiteral("instance") });
							 if (requested < 1 || requested != std::floor(requested))
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setContacts"), QStringLiteral("contacts") });
							 return commitEdit(context, QStringLiteral("edit.setContacts"), [&](Transaction& t) {
								 return done(setContactCount(t, context.block, *ids, int(requested), context.libraries));
							 });
						 }));

			// Contact lists (T-221, Review 3 item 12): contacts added, removed and typed in the one symbol of a pushbutton,
			// switch or position switch. Without `instance` they act on the selected parts that take a contact list, so the
			// + and - keys work on a mixed selection. The keys also step the input count of a gate (T-234).
			const auto contactInstances = [](CommandContext& context, const Args& args, bool gates = false) -> std::optional<std::vector<Id>> {
				std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("instance"));
				if (!ids || args.contains(QStringLiteral("instance")))
					return ids;
				const Definition* block = context.project.definition(context.block);
				std::vector<Id> listed;
				for (const Id id : *ids)
				{
					const Instance* instance = block ? block->instance(id) : nullptr;
					const Definition* part = instance ? context.project.definition(instance->definition) : nullptr;
					if (part && (takesContactList(*part) || (gates && takesInputCount(*part))))
						listed.push_back(id);
				}
				return listed;
			};
			const ArgumentInfo contactInstance{ QStringLiteral("instance"), Type::Elements, false,
												QStringLiteral("one or a list (id or notation S1, #17); default: the selected pushbuttons and switches") };
			const ArgumentInfo stepInstance{ QStringLiteral("instance"), Type::Elements, false,
											 QStringLiteral("one or a list (id or notation S1, #17); default: the selected pushbuttons, switches and gates") };
			registry.add({ QStringLiteral("edit.addContact"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Adds a contact to pushbuttons and switches, of the type of their last one, and an input to logic gates, in one step (at most 8).")),
						   { stepInstance }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Add Contact or Input")), QKeySequence(Qt::Key_Plus), {} },
						 {}, resolvingElements(QStringLiteral("edit.addContact"), [contactInstances](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = contactInstances(context, args, true);
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.addContact"), QStringLiteral("instance") });
							 return commitEdit(context, QStringLiteral("edit.addContact"), [&](Transaction& t) {
								 return done(addContact(t, context.block, *ids));
							 });
						 }));
			registry.add({ QStringLiteral("edit.removeContact"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Removes the last contact of pushbuttons and switches and the last input of logic gates in one step; one contact and two inputs stay, and a wired one refuses it.")),
						   { stepInstance }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Remove Contact or Input")), QKeySequence(Qt::Key_Minus), {} },
						 {}, resolvingElements(QStringLiteral("edit.removeContact"), [contactInstances](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = contactInstances(context, args, true);
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.removeContact"), QStringLiteral("instance") });
							 return commitEdit(context, QStringLiteral("edit.removeContact"), [&](Transaction& t) {
								 return done(removeContact(t, context.block, *ids));
							 });
						 }));
			registry.add({ QStringLiteral("edit.setContactTypes"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the contacts of pushbuttons and switches in one step: NO or NC each, 1 to 8; a wired contact that would go refuses it.")),
						   { contactInstance, { QStringLiteral("contacts"), Type::Text, true, QStringLiteral("no or nc per contact, left to right, e.g. \"no,nc,nc\"") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Contact Types")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setContactTypes"), [contactInstances](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = contactInstances(context, args);
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setContactTypes"), QStringLiteral("instance") });
							 std::vector<bool> contacts;
							 for (const QString& text : args.value(QStringLiteral("contacts")).toString().split(QLatin1Char(',')))
							 {
								 const std::optional<bool> type = contactTypeOf(text.trimmed().toLower());
								 if (!type)
									 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setContactTypes"), QStringLiteral("contacts") });
								 contacts.push_back(*type);
							 }
							 return commitEdit(context, QStringLiteral("edit.setContactTypes"), [&](Transaction& t) {
								 return done(setContactTypes(t, context.block, *ids, contacts));
							 });
						 }));

			// Gate inputs (T-234, D-073): AND, OR, NAND and NOR gates get that many inputs in their one symbol.
			registry.add({ QStringLiteral("edit.setInputs"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the number of inputs of logic gates in one step (2 to 8); a wired input that would go refuses it.")),
						   { { QStringLiteral("instance"), Type::Elements, false, QStringLiteral("one or a list (id or notation K1, #17); default: the selection") },
							 { QStringLiteral("inputs"), Type::Number, true, QStringLiteral("2 to 8, e.g. 3") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Inputs")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setInputs"), [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("instance"));
							 const double requested = args.value(QStringLiteral("inputs")).toDouble();
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setInputs"), QStringLiteral("instance") });
							 if (requested < 1 || requested != std::floor(requested))
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setInputs"), QStringLiteral("inputs") });
							 return commitEdit(context, QStringLiteral("edit.setInputs"), [&](Transaction& t) {
								 return done(setInputCount(t, context.block, *ids, int(requested)));
							 });
						 }));

			// Setting range (I-040, I-049): the instances place the member of their setting-range family (motor
			// protection switch, thermal overload relay) whose current setting Ir ends at `maximum`.
			registry.add({ QStringLiteral("edit.setSettingRange"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the setting range of motor protection switches and overload relays in one step; a current setting outside the new range is limited to it.")),
						   { { QStringLiteral("instance"), Type::Elements, false, QStringLiteral("one or a list (id or notation Q1, #17); default: the selection") },
							 { QStringLiteral("maximum"), Type::Number, true, QStringLiteral("upper end of the range in A, e.g. 22 for 17-22 A") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Setting Range")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setSettingRange"), [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("instance"));
							 const double maximum = args.value(QStringLiteral("maximum")).toDouble();
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setSettingRange"), QStringLiteral("instance") });
							 if (!std::isfinite(maximum) || maximum <= 0)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setSettingRange"), QStringLiteral("maximum") });
							 return commitEdit(context, QStringLiteral("edit.setSettingRange"), [&](Transaction& t) {
								 return done(setSettingRange(t, context.block, *ids, maximum, context.libraries));
							 });
						 }));

			registry.add({ QStringLiteral("edit.setActionBinding"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces an action's binding of instances in one step; without binding it returns to the default.")),
						   { { QStringLiteral("instance"), Type::Elements, false, QStringLiteral("one or a list (id or notation S1, #17); default: the selection") },
							 key, { QStringLiteral("binding"), Type::Binding, false, {} } }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Action Binding")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setActionBinding"), [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("instance"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setActionBinding"), QStringLiteral("instance") });
							 std::optional<ActionBinding> binding;
							 if (args.contains(QStringLiteral("binding")))
							 {
								 binding = bindingOf(args.value(QStringLiteral("binding")));
								 if (!binding)
									 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setActionBinding"), QStringLiteral("binding") });
							 }
							 return commitEdit(context, QStringLiteral("edit.setActionBinding"), [&](Transaction& t) {
								 return done(setActionBinding(t, context.block, *ids, args.value(QStringLiteral("key")).toString(), binding));
							 });
						 }));

			// T-193: the starting value of an analog action (C3), e.g. a potentiometer's position when the simulation starts.
			registry.add({ QStringLiteral("edit.setAnalogValue"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the value an analog action of instances starts the simulation with, in one step; without value it starts at its minimum.")),
						   { { QStringLiteral("instance"), Type::Elements, false, QStringLiteral("one or a list (id or notation R1, #17); default: the selection") },
							 { QStringLiteral("key"), Type::Text, true, QStringLiteral("analog action key, e.g. position") },
							 { QStringLiteral("value"), Type::Number, false, QStringLiteral("within the action's range; default: none (the minimum)") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Start Value")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setAnalogValue"), [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("instance"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.setAnalogValue"), QStringLiteral("instance") });
							 std::optional<double> value;
							 if (args.contains(QStringLiteral("value")))
								 value = args.value(QStringLiteral("value")).toDouble();
							 return commitEdit(context, QStringLiteral("edit.setAnalogValue"), [&](Transaction& t) {
								 return done(setAnalogValue(t, context.block, *ids, args.value(QStringLiteral("key")).toString(), value));
							 });
						 }));

			registry.add({ QStringLiteral("edit.setTerminal"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Overrides a pin's terminal designation; empty removes the override.")),
						   { instance, { QStringLiteral("pin"), Type::Id, true, {} }, { QStringLiteral("designation"), Type::Text, true, {} } }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Terminal Designation")), {}, {} },
						 {}, resolvingElements(QStringLiteral("edit.setTerminal"), [](CommandContext& context, const Args& args) {
							 return commitEdit(context, QStringLiteral("edit.setTerminal"), [&](Transaction& t) {
								 return done(setTerminalOverride(t, context.block, { idOf(args, "instance"), idOf(args, "pin") }, args.value(QStringLiteral("designation")).toString()));
							 });
						 }));
		}

		// The elements of `args` (default: the selection) as a fragment in context.clipboard, their ids in `ids`; a
		// failure when they name nothing to copy.
		std::optional<CommandResult> copyElements(CommandContext& context, const Args& args, const QString& id, std::vector<Id>& ids)
		{
			const std::optional<std::vector<Id>> given = elementsOf(context, args, QStringLiteral("elements"));
			if (!given)
				return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("elements") });
			const QByteArray fragment = writeFragment(context.project, context.block, *given);
			if (fragment.isEmpty())
				return failure({ error(Diagnostic::Source::Edit, QStringLiteral("edit.noElements"), {}) });
			context.clipboard = fragment;
			ids = *given;
			return std::nullopt;
		}

		// Pastes `fragment` into `sheet` of the current block with its anchor at `at`; the new elements become the selection.
		CommandResult pasteAt(CommandContext& context, const QString& id, const Project& fragment, const QPoint& at, Id sheet)
		{
			const QPoint offset = at - fragmentAnchor(fragment).value_or(at);
			CommandResult result = commitEdit(context, id, [&](Transaction& t) {
				const std::vector<Id> ids = pasteFragment(t, context.block, sheet, fragment, offset);
				QVariantList list;
				for (Id pasted : ids)
					list.append(qulonglong(pasted));
				return ids.empty() ? std::optional<QVariant>() : std::optional<QVariant>(list);
			});
			if (result.ok)
			{
				context.selection.clear();
				for (const QVariant& pasted : result.data.toList())
					context.selection.push_back(Id(pasted.toULongLong()));
			}
			return result;
		}

		// The clipboard commands (B8): they work on the fragment's JSON text; the GUI moves it to and from the system
		// clipboard (MIME type kFragmentMimeType).
		void addClipboardCommands(CommandRegistry& registry)
		{
			const ArgumentInfo elements{ QStringLiteral("elements"), Type::Elements, false, QStringLiteral("instances, wires, labels and graphics (ids or notation); default: the selection") };

			registry.add({ QStringLiteral("edit.copy"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Copies instances, wires, labels and graphics with their devices, definitions and images; returns the fragment (JSON text).")),
						   { elements }, kAnyMode | CommandFlag::Query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Copy")), QKeySequence(Qt::CTRL | Qt::Key_C), iconOf("edit.copy") },
						 {}, [](CommandContext& context, const Args& args) {
							 std::vector<Id> ids;
							 if (std::optional<CommandResult> failed = copyElements(context, args, QStringLiteral("edit.copy"), ids))
								 return *failed;
							 return success(QString::fromUtf8(context.clipboard));
						 });

			registry.add({ QStringLiteral("edit.cut"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Copies instances, wires, labels and graphics, then deletes them; returns the fragment (JSON text).")),
						   { elements }, kEdit | CommandFlag::Destructive, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Cut")), QKeySequence(Qt::CTRL | Qt::Key_X), iconOf("edit.cut") },
						 {}, [](CommandContext& context, const Args& args) {
							 std::vector<Id> ids;
							 if (std::optional<CommandResult> failed = copyElements(context, args, QStringLiteral("edit.cut"), ids))
								 return *failed;
							 CommandResult result = commitEdit(context, QStringLiteral("edit.cut"), [&](Transaction& t) {
								 return done(deleteElements(t, context.block, ids));
							 });
							 if (!result.ok)
								 return result;
							 result.data = QString::fromUtf8(context.clipboard);
							 std::vector<Id>& selection = context.selection;
							 selection.erase(std::remove_if(selection.begin(), selection.end(), [&ids](Id id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }),
											 selection.end());
							 return result;
						 });

			registry.add({ QStringLiteral("edit.paste"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Pastes a fragment with new ids; a used tag gets the next free number, missing definitions are added. The pasted elements become the selection.")),
						   { { QStringLiteral("fragment"), Type::Text, false, QStringLiteral("fragment JSON text; default: the last one copied") },
							 { QStringLiteral("at"), Type::Point, false, QStringLiteral("grid point of the fragment's top-left corner; default: the cursor") },
							 { QStringLiteral("sheet"), Type::Id, false, QStringLiteral("sheet id; default: the current sheet") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Paste")), QKeySequence(Qt::CTRL | Qt::Key_V), iconOf("edit.paste") },
						 {}, [](CommandContext& context, const Args& args) {
							 const QByteArray json = args.contains(QStringLiteral("fragment")) ? args.value(QStringLiteral("fragment")).toString().toUtf8() : context.clipboard;
							 if (json.isEmpty())
								 return failure({ error(Diagnostic::Source::Edit, QStringLiteral("edit.emptyClipboard"), {}) });
							 Project fragment;
							 Diagnostic problem;
							 if (!readFragment(json, fragment, problem))
								 return failure({ problem });
							 const QPoint at = args.contains(QStringLiteral("at")) ? pointOf(args.value(QStringLiteral("at"))) : context.cursor;
							 return pasteAt(context, QStringLiteral("edit.paste"), fragment, at, args.contains(QStringLiteral("sheet")) ? idOf(args, "sheet") : context.sheet);
						 });

			registry.add({ QStringLiteral("edit.duplicate"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Duplicates instances, wires, labels and graphics 2 grid right and down; the copies become the selection.")),
						   { elements }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Duplicate")), QKeySequence(Qt::CTRL | Qt::Key_D), iconOf("edit.duplicate") },
						 {}, [](CommandContext& context, const Args& args) {
							 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("elements"));
							 if (!ids)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("edit.duplicate"), QStringLiteral("elements") });
							 const Project fragment = makeFragment(context.project, context.block, *ids);
							 const std::optional<QPoint> anchor = fragmentAnchor(fragment);
							 if (!anchor)
								 return failure({ error(Diagnostic::Source::Edit, QStringLiteral("edit.noElements"), {}) });
							 return pasteAt(context, QStringLiteral("edit.duplicate"), fragment, *anchor + QPoint(2, 2), context.sheet);
						 });
		}

		// One line of text without control characters (title block fields, settings).
		bool isPlainLine(const QString& text)
		{
			return std::none_of(text.begin(), text.end(), [](QChar c) { return c.category() == QChar::Other_Control; });
		}

		// The title-block properties project.setProperties takes besides title and author (T-095).
		const std::pair<const char*, QString ProjectProperties::*> kPropertyTexts[] = {
			{ "title", &ProjectProperties::title }, { "author", &ProjectProperties::author }, { "company", &ProjectProperties::company },
			{ "customer", &ProjectProperties::customer }, { "drawingNumber", &ProjectProperties::drawingNumber },
			{ "documentRevision", &ProjectProperties::documentRevision }, { "plant", &ProjectProperties::plant },
			{ "location", &ProjectProperties::location }, { "checkedBy", &ProjectProperties::checkedBy },
			{ "address", &ProjectProperties::address }, { "plantSection", &ProjectProperties::plantSection }, { "project", &ProjectProperties::project },
			{ "topic", &ProjectProperties::topic }, { "subject", &ProjectProperties::subject } };

		const std::pair<const char*, TagAspects> kTagAspectNames[] = {
			{ "auto", TagAspects::Auto }, { "always", TagAspects::Always }, { "never", TagAspects::Never } };
		const std::pair<const char*, ErcSeverity> kSeverityNames[] = {
			{ "off", ErcSeverity::Off }, { "info", ErcSeverity::Info }, { "warning", ErcSeverity::Warning }, { "error", ErcSeverity::Error } };

		template <typename E, std::size_t N>
		std::optional<E> enumOf(const std::pair<const char*, E> (&names)[N], const QString& text)
		{
			for (const auto& [name, item] : names)
				if (text == QLatin1String(name))
					return item;
			return std::nullopt;
		}

		template <typename E, std::size_t N>
		QString enumName(const std::pair<const char*, E> (&names)[N], E item)
		{
			for (const auto& [name, candidate] : names)
				if (candidate == item)
					return QString::fromLatin1(name);
			return {};
		}

		void addProjectCommands(CommandRegistry& registry)
		{
			std::vector<ArgumentInfo> propertyArguments;
			for (const auto& property : kPropertyTexts)
				propertyArguments.push_back({ QString::fromLatin1(property.first), Type::Text, false, QStringLiteral("one line") });
			propertyArguments.push_back({ QStringLiteral("fields"), Type::Records, false, QStringLiteral("custom title-block fields {key, text}; replace all; key not empty, both one line") });
			propertyArguments.push_back({ QStringLiteral("titleBlock"), Type::Text, false, QStringLiteral("title block layout of the sheets: none, compact or iso") });
			propertyArguments.push_back({ QStringLiteral("headerStrip"), Type::Bool, false, QStringLiteral("compact layout: the header strip at the top (logo, topic, subject, page)") });
			propertyArguments.push_back({ QStringLiteral("revisions"), Type::Records, false, QStringLiteral("revision table of the compact layout {index, date, name}, top row first; replace all; at most 3, one line each") });
			propertyArguments.push_back({ QStringLiteral("logo"), Type::Text, false, QStringLiteral("path of a PNG, JPEG, GIF, ... image: the logo of the header strip; empty removes it") });
			registry.add({ QStringLiteral("project.setProperties"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the project's title, author, title-block fields and title block layout; arguments not given stay.")),
						   propertyArguments, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Project Properties")), {}, iconOf("project.setProperties") },
						 {}, [](CommandContext& context, const Args& args) {
							 const QString id = QStringLiteral("project.setProperties");
							 ProjectProperties properties = context.project.properties;
							 for (const auto& [name, member] : kPropertyTexts)
							 {
								 const QString key = QString::fromLatin1(name);
								 if (!isPlainLine(args.value(key).toString()))
									 return failure(QStringLiteral("command.badArgument"), { id, key });
								 properties.*member = args.value(key, properties.*member).toString();
							 }
							 if (args.contains(QStringLiteral("fields")))
							 {
								 properties.fields.clear();
								 for (const QVariant& record : args.value(QStringLiteral("fields")).toList())
								 {
									 const QVariantMap field = record.toMap();
									 const QString key = field.value(QStringLiteral("key")).toString();
									 const QString text = field.value(QStringLiteral("text")).toString();
									 if (key.isEmpty() || !isPlainLine(key) || !isPlainLine(text) || properties.fields.count(key))
										 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("fields") });
									 properties.fields[key] = text;
								 }
							 }
							 if (args.contains(QStringLiteral("titleBlock")))
							 {
								 const std::optional<TitleBlockStyle> style = titleBlockStyleOf(args.value(QStringLiteral("titleBlock")).toString());
								 if (!style)
									 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("titleBlock") });
								 properties.titleBlock = *style;
							 }
							 properties.headerStrip = args.value(QStringLiteral("headerStrip"), properties.headerStrip).toBool();
							 if (args.contains(QStringLiteral("revisions")))
							 {
								 const QVariantList records = args.value(QStringLiteral("revisions")).toList();
								 if (records.size() > ProjectProperties::kRevisionRows)
									 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("revisions") });
								 properties.revisions = {};
								 for (qsizetype row = 0; row < records.size(); ++row)
								 {
									 const QVariantMap record = records.at(row).toMap();
									 ProjectProperties::Revision& revision = properties.revisions[std::size_t(row)];
									 revision.index = record.value(QStringLiteral("index")).toString();
									 revision.date = record.value(QStringLiteral("date")).toString();
									 revision.name = record.value(QStringLiteral("name")).toString();
									 if (!isPlainLine(revision.index) || !isPlainLine(revision.date) || !isPlainLine(revision.name))
										 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("revisions") });
								 }
							 }
							 if (args.contains(QStringLiteral("logo")))
							 {
								 const QString path = args.value(QStringLiteral("logo")).toString();
								 Resource logo;
								 CommandResult refused;
								 if (!path.isEmpty() && !readImageFile(path, logo, refused))
									 return refused;
								 properties.logo = logo;
							 }
							 return commitEdit(context, id, [&](Transaction& t) {
								 t.editProperties() = properties;
								 return std::optional<QVariant>(QVariant());
							 });
						 });

			registry.add({ QStringLiteral("project.setSettings"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets project settings (A16); arguments not given stay.")),
						   { { QStringLiteral("symbolStandard"), Type::Text, false, QStringLiteral("symbol standard, e.g. IEC; not empty") },
							 { QStringLiteral("gridMm"), Type::Number, false, QStringLiteral("grid pitch in mm, above 0 and at most 100") },
							 { QStringLiteral("simulationStepMs"), Type::Number, false, QStringLiteral("simulation step in ms, above 0 and at most 1000") },
							 { QStringLiteral("tagPrefixSign"), Type::Bool, false, QStringLiteral("tags shown with the prefix sign: -Q1") },
							 { QStringLiteral("tagAspects"), Type::Text, false, QStringLiteral("aspects in device designations: auto, always or never") },
							 { QStringLiteral("defaultSheetFormat"), Type::Text, false, QStringLiteral("format of new sheets: none, or A0 to A4 with -portrait or -landscape") },
							 { QStringLiteral("erc"), Type::Records, false, QStringLiteral("ERC severity overrides {code, severity: off|info|warning|error}; replace all") } },
						   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Project Settings")), {}, iconOf("project.setSettings") },
						 {}, [](CommandContext& context, const Args& args) {
							 const QString id = QStringLiteral("project.setSettings");
							 ProjectSettings settings = context.project.settings;
							 settings.symbolStandard = args.value(QStringLiteral("symbolStandard"), settings.symbolStandard).toString();
							 settings.gridMm = args.value(QStringLiteral("gridMm"), settings.gridMm).toDouble();
							 settings.simulationStepMs = args.value(QStringLiteral("simulationStepMs"), settings.simulationStepMs).toDouble();
							 settings.tags.prefixSign = args.value(QStringLiteral("tagPrefixSign"), settings.tags.prefixSign).toBool();
							 settings.defaultSheetFormat = args.value(QStringLiteral("defaultSheetFormat"), settings.defaultSheetFormat).toString();
							 if (settings.symbolStandard.isEmpty() || !isPlainLine(settings.symbolStandard))
								 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("symbolStandard") });
							 if (!ProjectSettings::validGridMm(settings.gridMm))
								 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("gridMm") });
							 if (!ProjectSettings::validSimulationStepMs(settings.simulationStepMs))
								 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("simulationStepMs") });
							 if (args.contains(QStringLiteral("tagAspects")))
							 {
								 const std::optional<TagAspects> aspects = enumOf(kTagAspectNames, args.value(QStringLiteral("tagAspects")).toString());
								 if (!aspects)
									 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("tagAspects") });
								 settings.tags.aspects = *aspects;
							 }
							 if (!isSheetFormat(settings.defaultSheetFormat))
								 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("defaultSheetFormat") });
							 if (args.contains(QStringLiteral("erc")))
							 {
								 settings.erc.clear();
								 for (const QVariant& record : args.value(QStringLiteral("erc")).toList())
								 {
									 const QVariantMap entry = record.toMap();
									 const QString code = entry.value(QStringLiteral("code")).toString();
									 const std::optional<ErcSeverity> severity = enumOf(kSeverityNames, entry.value(QStringLiteral("severity")).toString());
									 if (code.isEmpty() || !isPlainLine(code) || !severity || settings.erc.count(code))
										 return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("erc") });
									 settings.erc[code] = *severity;
								 }
							 }
							 return commitEdit(context, id, [&](Transaction& t) {
								 t.editSettings() = settings;
								 return std::optional<QVariant>(QVariant());
							 });
						 });
		}

		// The Pause When list (T-182) as runner conditions: a signal that names nothing in the simulated block never holds.
		void applyPauseWhen(CommandContext& context)
		{
			if (!context.runner)
				return;
			std::vector<SimulationRunner::PauseCondition> conditions;
			for (const PauseWhen& entry : context.pauseWhen)
			{
				SimulationRunner::PauseCondition condition;
				condition.protectionTrip = entry.protectionTrip;
				if (!entry.protectionTrip)
				{
					condition.condition = signalCondition(context.project, context.simulationRoot, entry.signal, entry.value, entry.tolerance);
					if (!condition.condition)
						condition.condition = [](const Frame&) { return false; };
				}
				conditions.push_back(std::move(condition));
			}
			context.runner->setPauseConditions(std::move(conditions));
		}

		// "Q1.output = true", "M1.speed = 0.5 +- 0.01" (with the plus-minus sign), "protection trip".
		QString pauseWhenText(const PauseWhen& entry)
		{
			if (entry.protectionTrip)
				return QStringLiteral("protection trip");
			QString text = entry.signal + QStringLiteral(" = ") + valueText(entry.value);
			if (entry.tolerance > 0)
				text += QStringLiteral(" ") + QChar(0x00B1) + QStringLiteral(" ") + QString::number(entry.tolerance);
			return text;
		}

		// The part that `target` names inside the block `root` (`M1`, `A1/M1`, `-m1`, `#17`; tags as in the signal notation,
		// case-insensitive) among the parts that declare the parameter `key`, so `K1` names the coil when the key is the
		// coil's. Its instance path; on failure notation.unknownName or notation.ambiguousName (target, the failing name).
		struct ParameterTarget
		{
			InstancePath path;
			const ParameterDecl* parameter = nullptr;
			std::vector<Diagnostic> diagnostics;
		};

		ParameterTarget parameterTarget(const Project& project, const QUuid& root, const QString& target, const QString& key)
		{
			ParameterTarget result;
			const auto same = [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) == 0; };
			const auto fail = [&](const QString& name) {
				result.diagnostics.push_back(error(Diagnostic::Source::Compile, QStringLiteral("notation.unknownName"), { target, name }));
				return result;
			};
			// Instances inside `scope` that `name` (a tag without its '-', or #id) names.
			const auto named = [&](const Definition& scope, QString name) {
				std::vector<const Instance*> found;
				if (name.startsWith(QLatin1Char('-')))
					name = name.mid(1);
				for (const Sheet& sheet : scope.sheets())
					for (const Instance& instance : sheet.instances())
					{
						const Device* device = scope.device(instance.device());
						if (name.startsWith(QLatin1Char('#')) ? name.mid(1) == QString::number(instance.id()) : device && same(device->tag, name))
							found.push_back(&instance);
					}
				return found;
			};
			const Definition* scope = project.definition(root);
			QStringList levels = target.split(QLatin1Char('/'));
			const QString owner = levels.takeLast();
			for (const QString& level : levels)
			{
				std::vector<const Instance*> blocks;
				for (const Instance* instance : scope ? named(*scope, level) : std::vector<const Instance*>())
				{
					const Definition* definition = project.definitionOf(*instance);
					if (definition && definition->kind() == Definition::Kind::Block)
						blocks.push_back(instance);
				}
				if (blocks.size() != 1)
					return fail(level);
				result.path.push_back(blocks.front()->id());
				scope = project.definition(blocks.front()->definition);
			}
			std::vector<std::pair<const Instance*, const ParameterDecl*>> parts;
			for (const Instance* instance : scope ? named(*scope, owner) : std::vector<const Instance*>())
				if (const Definition* definition = project.definitionOf(*instance); definition && definition->kind() == Definition::Kind::Part)
					for (const ParameterDecl& decl : definition->parameters)
						if (decl.key == key)
							parts.emplace_back(instance, &decl);
			if (parts.empty())
				return fail(target + QLatin1Char('.') + key);
			if (parts.size() > 1)
			{
				result.diagnostics.push_back(error(Diagnostic::Source::Compile, QStringLiteral("notation.ambiguousName"), { target, owner }));
				return result;
			}
			result.path.push_back(parts.front().first->id());
			result.parameter = parts.front().second;
			return result;
		}

		// The notation parameterTarget() reads back as the part at `path` for `key`: the tags along the path, the part's
		// own number (#id) when its tag names another part with that parameter too; empty when there is none.
		QString parameterTargetText(const Project& project, const QUuid& root, const InstancePath& path, const QString& key)
		{
			if (path.empty())
				return {};
			QStringList steps;
			QUuid at = root;
			for (Id id : path)
			{
				const Definition* block = project.definition(at);
				const Instance* instance = block ? block->instance(id) : nullptr;
				const Device* device = instance ? block->device(instance->device()) : nullptr;
				steps.append(device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(id));
				at = instance ? instance->definition : QUuid();
			}
			for (int attempt = 0; attempt < 2; ++attempt)
			{
				if (attempt == 1)
					steps.last() = QStringLiteral("#%1").arg(path.back());
				const QString text = steps.join(QLatin1Char('/'));
				const ParameterTarget back = parameterTarget(project, root, text, key);
				if (back.diagnostics.empty() && back.path == path)
					return text;
			}
			return {};
		}

		// ---- the run, its stimuli and the replay (T-204) ----

		// The stimulus sim.input {target, kind, value, steps, time} posts, resolved in the block `root`; on failure the
		// result to return (nothing is posted).
		CommandResult inputStimulus(const Project& project, const QUuid& root, const Args& args, Stimulus& stimulus)
		{
			const QString id = QStringLiteral("sim.input");
			const QString target = args.value(QStringLiteral("target")).toString();
			const QString kind = args.value(QStringLiteral("kind"), QStringLiteral("set")).toString();
			const std::pair<const char*, Stimulus::Kind> kinds[] = { { "set", Stimulus::Kind::SetInput },
																	  { "toggle", Stimulus::Kind::ToggleInput },
																	  { "analog", Stimulus::Kind::SetAnalog },
																	  { "adjust", Stimulus::Kind::Adjust } };
			const std::optional<Stimulus::Kind> stimulusKind = enumOf(kinds, kind);
			if (!stimulusKind)
				return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("kind") });
			const QString amountKey = *stimulusKind == Stimulus::Kind::Adjust ? QStringLiteral("steps") : QStringLiteral("value");
			if (*stimulusKind != Stimulus::Kind::ToggleInput && !args.contains(amountKey))
				return failure(QStringLiteral("command.missingArgument"), { id, amountKey });
			const QVariant amount = args.value(amountKey);
			const bool isBool = amount.typeId() == QMetaType::Bool;
			const bool isNumber = !isBool && amount.typeId() != QMetaType::QString && amount.canConvert<double>();
			if ((*stimulusKind == Stimulus::Kind::SetInput && !isBool) || (*stimulusKind == Stimulus::Kind::SetAnalog && !isNumber))
				return failure(QStringLiteral("command.badArgument"), { id, amountKey });
			const SignalLookup lookup = signalFromText(project, root, target);
			if (!lookup.ok())
				return failure(lookup.diagnostics);
			const Definition* part = lookup.ref.kind == SignalRef::Kind::Signal ? definitionOf(project, lookup.ref.path, lookup.ref.instance) : nullptr;
			const ActionDecl* action = nullptr;
			if (part)
				for (const ActionDecl& decl : part->actions)
					if (decl.key == lookup.ref.name)
						action = &decl;
			if (!action)
				return failure(QStringLiteral("sim.notAnAction"), { target });
			const bool analogKind = *stimulusKind == Stimulus::Kind::SetAnalog || *stimulusKind == Stimulus::Kind::Adjust;
			if (analogKind != (action->type == ActionType::Analog))
				return failure(QStringLiteral("command.badArgument"), { id, QStringLiteral("kind") });
			stimulus = Stimulus();
			stimulus.time = args.value(QStringLiteral("time"), 0.0).toDouble();
			stimulus.target = lookup.ref.path;
			stimulus.target.push_back(lookup.ref.instance);
			stimulus.action = lookup.ref.name;
			stimulus.kind = *stimulusKind;
			stimulus.value = *stimulusKind == Stimulus::Kind::SetInput && args.value(QStringLiteral("value")).toBool();
			stimulus.amount = analogKind ? args.value(amountKey).toDouble() : 0.0;
			return success();
		}

		// The stimulus sim.setParameter {target, key, value, time} posts, resolved in the block `root`.
		CommandResult parameterStimulus(const Project& project, const QUuid& root, const Args& args, Stimulus& stimulus)
		{
			const QString target = args.value(QStringLiteral("target")).toString();
			const QString key = args.value(QStringLiteral("key")).toString();
			const double value = args.value(QStringLiteral("value")).toDouble();
			const ParameterTarget part = parameterTarget(project, root, target, key);
			if (!part.diagnostics.empty())
				return failure(part.diagnostics);
			if (!part.parameter->tunable)
				return failure(QStringLiteral("sim.notTunable"), { target + QLatin1Char('.') + key });
			if (parameterType(*part.parameter) != ParameterType::Number || !std::isfinite(value)
				|| (part.parameter->minimum && value < *part.parameter->minimum) || (part.parameter->maximum && value > *part.parameter->maximum))
				return failure(QStringLiteral("command.badArgument"), { QStringLiteral("sim.setParameter"), QStringLiteral("value") });
			stimulus = Stimulus();
			stimulus.time = args.value(QStringLiteral("time"), 0.0).toDouble();
			stimulus.target = part.path;
			stimulus.action = key;
			stimulus.kind = Stimulus::Kind::SetParameter;
			stimulus.amount = value;
			return success();
		}

		// The block sim.start {root} simulates: the project's root, or the block definition `root` names.
		CommandResult simulationRootOf(const CommandContext& context, const Args& args, QUuid& root)
		{
			root = context.project.root;
			if (!args.contains(QStringLiteral("root")))
				return success();
			const QString text = args.value(QStringLiteral("root")).toString();
			root = QUuid(text);
			const Definition* block = root.isNull() ? nullptr : context.project.definition(root);
			if (!block)
				return failure(QStringLiteral("edit.unknownDefinition"), { text });
			if (block->kind() != Definition::Kind::Block)
				return failure(QStringLiteral("edit.notBlock"), { text });
			return success();
		}

		// Called with a new runner before a threaded one starts (sim.replay posts its stimuli there).
		using PrepareRun = std::function<void(SimulationRunner&)>;

		// sim.start's work: compiles `root` and enters simulation mode with a new runner (threaded, speed, stepMs of
		// `args`); `prepare` runs on the runner before a threaded run starts.
		CommandResult startRun(CommandContext& context, const Args& args, const QUuid& root, const PrepareRun& prepare)
		{
			const double stepMs = args.value(QStringLiteral("stepMs"), context.project.settings.simulationStepMs).toDouble();
			if (!ProjectSettings::validSimulationStepMs(stepMs))
				return failure(QStringLiteral("command.badArgument"), { QStringLiteral("sim.start"), QStringLiteral("stepMs") });
			CompileResult compiled = compileChecked(context.project, root);
			if (!compiled.model)
				return failure(std::move(compiled.diagnostics));
			const bool threaded = args.value(QStringLiteral("threaded"), false).toBool();
			context.runner = std::make_unique<SimulationRunner>(compiled.model, threaded, stepMs / 1000.0);
			++context.runId;
			context.simulationRoot = root;
			context.simulationStep = stepMs / 1000.0;
			context.findings = std::move(compiled.diagnostics);
			context.replay.reset();
			applyPauseWhen(context);
			if (prepare)
				prepare(*context.runner);
			if (threaded)
			{
				context.runner->setSpeed(args.value(QStringLiteral("speed"), 1.0).toDouble());
				context.runner->start();
			}
			return success();
		}

		// sim.replay's restart: a new runner of the same model, step and threading from time 0 (snapshots and the
		// recording of the old run go); a threaded one runs at `speed` after `prepare`.
		void restartRun(CommandContext& context, double speed, const PrepareRun& prepare)
		{
			const std::shared_ptr<const RuntimeModel> model = context.runner->frame()->model;
			const bool threaded = context.runner->threaded();
			context.runner.reset();	// joins the worker first
			context.runner = std::make_unique<SimulationRunner>(model, threaded, context.simulationStep);
			++context.runId;
			context.replay.reset();
			applyPauseWhen(context);
			prepare(*context.runner);
			if (threaded)
			{
				context.runner->setSpeed(speed);
				context.runner->start();
			}
		}

		// A number for a generated script: up to 12 significant digits, so k x step reads as written ("0.05").
		QString scriptNumber(double value)
		{
			return QString::number(std::abs(value) < 1e-12 ? 0.0 : value, 'g', 12);
		}

		// A JavaScript string literal in single quotes.
		QString scriptText(const QString& text)
		{
			QString escaped = text;
			escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
			escaped.replace(QLatin1Char('\''), QStringLiteral("\\'"));
			escaped.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
			return QLatin1Char('\'') + escaped + QLatin1Char('\'');
		}

		// The recording as a scenario test (D-065 Q10): `stimuli` are the stimulus file's entries (notation targets), in
		// the order applied. The first line names the test after the file; wait(d) moves to the next stimulus; a set
		// true directly followed by the set false of the same action later becomes press(target, held); the others are
		// set (boolean and analog), sim.input (toggle, adjust) and sim.setParameter. The script then waits to the end
		// time and expects the value of every Scope lane there (numbers within 1e-6 relative).
		QString testScript(const CommandContext& context, const QJsonArray& stimuli, const QString& path)
		{
			const std::shared_ptr<const Frame> frame = context.runner->frame();
			QString script = QStringLiteral("// Scenario test saved from a recording (sim.saveRecording, format script).\n");
			script += QStringLiteral("test.name(%1);\n").arg(scriptText(QFileInfo(path).baseName()));
			if (context.simulationRoot != context.project.root)
				script += QStringLiteral("sim.start({root: %1});\n").arg(scriptText(context.simulationRoot.toString(QUuid::WithoutBraces)));
			double now = 0.0;
			const auto waitTo = [&script, &now](double time) {
				if (time > now + 1e-9)
					script += QStringLiteral("wait(%1);\n").arg(scriptNumber(time - now));
				now = std::max(now, time);
			};
			for (qsizetype k = 0; k < stimuli.size(); ++k)
			{
				const QJsonObject entry = stimuli[k].toObject();
				const double time = entry.value(QStringLiteral("time")).toDouble();
				const QString kind = entry.value(QStringLiteral("kind")).toString();
				const QString target = scriptText(entry.value(QStringLiteral("target")).toString());
				waitTo(time);
				if (kind == QLatin1String("set"))
				{
					const bool value = entry.value(QStringLiteral("value")).toBool();
					const QJsonObject next = k + 1 < stimuli.size() ? stimuli[k + 1].toObject() : QJsonObject();
					const double released = next.value(QStringLiteral("time")).toDouble();
					if (value && next.value(QStringLiteral("kind")).toString() == QLatin1String("set") && !next.value(QStringLiteral("value")).toBool()
						&& next.value(QStringLiteral("target")) == entry.value(QStringLiteral("target")) && released > time + 1e-9)
					{
						script += QStringLiteral("press(%1, %2);\n").arg(target, scriptNumber(released - time));
						now = released;
						++k;
						continue;
					}
					script += QStringLiteral("set(%1, %2);\n").arg(target, value ? QStringLiteral("true") : QStringLiteral("false"));
				}
				else if (kind == QLatin1String("analog"))
					script += QStringLiteral("set(%1, %2);\n").arg(target, scriptNumber(entry.value(QStringLiteral("value")).toDouble()));
				else if (kind == QLatin1String("toggle"))
					script += QStringLiteral("sim.input({target: %1, kind: 'toggle'});\n").arg(target);
				else if (kind == QLatin1String("adjust"))
					script += QStringLiteral("sim.input({target: %1, kind: 'adjust', steps: %2});\n").arg(target, scriptNumber(entry.value(QStringLiteral("steps")).toDouble()));
				else if (kind == QLatin1String("parameter"))
					script += QStringLiteral("sim.setParameter({target: %1, key: %2, value: %3});\n")
								  .arg(target, scriptText(entry.value(QStringLiteral("key")).toString()), scriptNumber(entry.value(QStringLiteral("value")).toDouble()));
			}
			waitTo(frame->time);
			const std::pair<ScopeTrace::Kind, SignalRef::Kind> kinds[] = { { ScopeTrace::Kind::Signal, SignalRef::Kind::Signal },
																			{ ScopeTrace::Kind::Command, SignalRef::Kind::Command },
																			{ ScopeTrace::Kind::Potential, SignalRef::Kind::Potential },
																			{ ScopeTrace::Kind::Current, SignalRef::Kind::Current },
																			{ ScopeTrace::Kind::Measure, SignalRef::Kind::Measure },
																			{ ScopeTrace::Kind::Net, SignalRef::Kind::Net } };
			int expected = 0;
			for (const ScopeTrace& lane : context.project.scope.traces)
			{
				SignalRef ref;
				ref.path = lane.path;
				for (const auto& [laneKind, refKind] : kinds)
					if (laneKind == lane.kind)
						ref.kind = refKind;
				ref.device = lane.device;
				ref.instance = lane.instance;
				ref.pin = lane.pin;
				ref.name = lane.name;
				const QString notation = signalToText(context.project, context.simulationRoot, ref);
				const std::optional<SignalValue> value = frame->value(ref);
				if (notation.isEmpty() || !value)
					continue;
				QString line;
				if (const bool* flag = std::get_if<bool>(&*value))
					line = QStringLiteral("test.expect(%1, %2);\n").arg(scriptText(notation), *flag ? QStringLiteral("true") : QStringLiteral("false"));
				else if (const double* number = std::get_if<double>(&*value))
					line = QStringLiteral("test.expect(%1, %2, {tolerance: %3});\n")
							   .arg(scriptText(notation), scriptNumber(*number), QString::number(std::max(std::abs(*number) * 1e-6, 1e-9), 'g', 3));
				else
					line = QStringLiteral("test.expect(%1, %2);\n").arg(scriptText(notation), scriptText(std::get<QString>(*value)));
				script += line;
				++expected;
			}
			if (expected == 0)
				script += QStringLiteral("// No Scope lanes: add test.expect lines for the signals to check here.\n");
			return script;
		}

		void addSimulationCommands(CommandRegistry& registry)
		{
			registry.add({ QStringLiteral("erc.run"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Checks the current block, or the whole project: ERC findings and compile errors, one line each.")),
						   { { QStringLiteral("scope"), Type::Text, false, QStringLiteral("block (the current block and what it places; default) or project (from the project root; a finding in a nested block once)") } },
						   kAnyMode | CommandFlag::Query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Check Circuit")), {}, iconOf("erc.run") },
						 {}, [](CommandContext& context, const Args& args) {
							 const QString scope = args.value(QStringLiteral("scope"), QStringLiteral("block")).toString();
							 if (scope != QLatin1String("block") && scope != QLatin1String("project"))
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("erc.run"), QStringLiteral("scope") });
							 CommandResult result;
							 result.diagnostics = compileChecked(context.project, scope == QLatin1String("project") ? context.project.root : context.block).diagnostics;
							 QStringList lines;
							 for (const Diagnostic& diagnostic : result.diagnostics)
								 lines.append(diagnosticLine(diagnostic));
							 result.data = lines;
							 return result;
						 });

			registry.add({ QStringLiteral("sim.start"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Compiles the project and enters simulation mode. Threaded, it runs at `speed`; unthreaded, sim.advance drives it.")),
						   { { QStringLiteral("threaded"), Type::Bool, false, QStringLiteral("default false") },
							 { QStringLiteral("speed"), Type::Number, false, QStringLiteral("real-time factor when threaded, default 1") },
							 { QStringLiteral("stepMs"), Type::Number, false, QStringLiteral("fixed step in ms; default: the project's simulationStepMs") },
							 { QStringLiteral("root"), Type::Text, false, QStringLiteral("block definition id to simulate standalone; default: the project root") } },
						   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Start Simulation")), QKeySequence(Qt::Key_Space), iconOf("sim.start") },
						 {}, [](CommandContext& context, const Args& args) {
							 QUuid root;
							 const CommandResult rooted = simulationRootOf(context, args, root);
							 if (!rooted.ok)
								 return rooted;
							 return startRun(context, args, root, {});
						 });

			registry.add({ QStringLiteral("sim.stop"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Leaves simulation mode.")), {}, CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Stop Simulation")), QKeySequence(Qt::Key_Space), iconOf("sim.stop") },
						 {}, [](CommandContext& context, const Args&) {
							 context.runner.reset();
							 context.simulationRoot = QUuid();
							 context.simulationStep = 0;
							 context.findings.clear();
							 context.replay.reset();
							 return success();
						 });

			// T-204 (D-065 Q10/Q11): a stimulus file replayed in the user's run, its expectations checked at their times.
			registry.add({ QStringLiteral("sim.replay"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replays a stimulus file from time 0 and checks its expectations at their times (Messages, query.replay). Starts the simulation when editing; while simulating only at t = 0 unless `restart`.")),
						   { { QStringLiteral("path"), Type::Text, true, QStringLiteral("a stimulus file (*.stim.json)") },
							 { QStringLiteral("restart"), Type::Bool, false, QStringLiteral("while simulating: start the run again from 0 (default false: refused after t > 0)") },
							 { QStringLiteral("threaded"), Type::Bool, false, QStringLiteral("when editing: as sim.start") },
							 { QStringLiteral("speed"), Type::Number, false, QStringLiteral("real-time factor of a threaded run") },
							 { QStringLiteral("stepMs"), Type::Number, false, QStringLiteral("when editing: as sim.start") },
							 { QStringLiteral("root"), Type::Text, false, QStringLiteral("when editing: as sim.start") } },
						   kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replay")), {}, iconOf("sim.replay") },
						 {}, [](CommandContext& context, const Args& args) {
							 const QString path = args.value(QStringLiteral("path")).toString();
							 StimulusFile file;
							 bool unreadable = false;
							 const QString problem = readStimulusFile(path, file, &unreadable);
							 if (!problem.isEmpty())
								 return unreadable ? failure({ error(Diagnostic::Source::File, QStringLiteral("file.readFailed"), { path, problem }) })
												   : failure(QStringLiteral("sim.badStimulusFile"), { path, problem });
							 const bool simulating = context.simulating();
							 const bool restart = simulating && args.value(QStringLiteral("restart"), false).toBool();
							 QUuid root = context.simulationRoot;
							 if (!simulating)
							 {
								 const CommandResult rooted = simulationRootOf(context, args, root);
								 if (!rooted.ok)
									 return rooted;
							 }
							 else if (const double now = context.runner->frame()->time; now > 1e-9 && !restart)
								 return failure(QStringLiteral("sim.replayAfterStart"), { QString::number(now, 'f', 3) });

							 // Every stimulus resolves before anything is posted.
							 std::vector<Stimulus> stimuli;
							 for (const QVariantMap& entry : file.stimuli)
							 {
								 Args arguments = entry;
								 const bool parameter = arguments.value(QStringLiteral("kind")).toString() == QLatin1String("parameter");
								 if (parameter)
									 arguments.remove(QStringLiteral("kind"));
								 Stimulus stimulus;
								 const CommandResult made = parameter ? parameterStimulus(context.project, root, arguments, stimulus)
																	  : inputStimulus(context.project, root, arguments, stimulus);
								 if (!made.ok)
									 return made;
								 stimuli.push_back(stimulus);
							 }
							 auto replay = std::make_shared<ReplayState>();
							 replay->path = path;
							 for (const Stimulus& stimulus : stimuli)
								 replay->stimulusTimes.push_back(stimulus.time);
							 std::sort(replay->stimulusTimes.begin(), replay->stimulusTimes.end());
							 for (const StimulusExpectation& expectation : file.expectations)
							 {
								 ReplayState::Expectation entry;
								 entry.expected = expectation;
								 const SignalLookup lookup = signalFromText(context.project, root, expectation.signal);
								 entry.found = lookup.ok();
								 entry.ref = lookup.ref;
								 replay->expectations.push_back(entry);
							 }
							 // A sampled signal (potential, pin current, measurement) is recorded only as an added trace: from 0 on.
							 const PrepareRun prepare = [&replay, &stimuli](SimulationRunner& runner) {
								 for (const ReplayState::Expectation& entry : replay->expectations)
									 if (entry.found && entry.ref.sampled() && !runner.frame()->trace(entry.ref))
										 runner.addTrace(entry.ref);
								 for (const Stimulus& stimulus : stimuli)
									 runner.post(stimulus);
							 };
							 if (!simulating)
							 {
								 const CommandResult started = startRun(context, args, root, prepare);
								 if (!started.ok)
									 return started;
							 }
							 else if (restart)
								 restartRun(context, args.value(QStringLiteral("speed"), context.runner->speed()).toDouble(), prepare);
							 else
							 {
								 prepare(*context.runner);
								 if (args.contains(QStringLiteral("speed")))
									 context.runner->setSpeed(args.value(QStringLiteral("speed")).toDouble());
							 }
							 // The time the CLI reads an expectation at: sim.advance {to} ends on the nearest step.
							 const double step = context.simulationStep;
							 for (ReplayState::Expectation& entry : replay->expectations)
								 entry.checkTime = step > 0 ? std::round(entry.expected.time / step) * step : entry.expected.time;
							 context.replay = replay;
							 checkReplay(context);
							 return success(QVariantMap{ { QStringLiteral("stimuli"), int(stimuli.size()) }, { QStringLiteral("expectations"), int(file.expectations.size()) } });
						 });

			registry.add({ QStringLiteral("query.replay"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The progress and the expectation results of the replay in the current run (sim.replay).")),
						   {},
						   kAnyMode | CommandFlag::Query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replay Results")), {}, {} },
						 {}, [](CommandContext& context, const Args&) {
							 checkReplay(context);
							 if (!context.replay || !context.runner)
								 return success(QVariantMap{ { QStringLiteral("active"), false } });
							 const ReplayState& replay = *context.replay;
							 const double now = context.runner->frame()->time;
							 CommandResult result;
							 QVariantList results;
							 for (const TestResult& entry : replay.results)
							 {
								 results.append(QVariantMap{ { QStringLiteral("time"), entry.time }, { QStringLiteral("signal"), entry.signal },
															 { QStringLiteral("expected"), entry.expected }, { QStringLiteral("actual"), entry.actual },
															 { QStringLiteral("pass"), entry.pass }, { QStringLiteral("line"), entry.line() } });
								 if (!entry.pass)
									 result.diagnostics.push_back(entry.diagnostic());
							 }
							 const int done = replay.done(now);
							 result.data = QVariantMap{ { QStringLiteral("path"), replay.path },
														{ QStringLiteral("active"), done < replay.total() },
														{ QStringLiteral("total"), replay.total() },
														{ QStringLiteral("done"), done },
														{ QStringLiteral("stimuli"), int(replay.stimulusTimes.size()) },
														{ QStringLiteral("applied"), done - int(replay.results.size()) },
														{ QStringLiteral("expectations"), int(replay.expectations.size()) },
														{ QStringLiteral("checked"), int(replay.results.size()) },
														{ QStringLiteral("passed"), replay.passed() },
														{ QStringLiteral("failed"), int(replay.results.size()) - replay.passed() },
														{ QStringLiteral("results"), results } };
							 return result;
						 });

			registry.add({ QStringLiteral("sim.advance"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Runs as fast as possible by `seconds` or to time `to`, or until `signal` matches `value`; returns the time.")),
						   { { QStringLiteral("seconds"), Type::Number, false, {} }, { QStringLiteral("to"), Type::Number, false, QStringLiteral("absolute time") },
							 { QStringLiteral("signal"), Type::Text, false, QStringLiteral("notation: stop when it matches `value`") },
							 { QStringLiteral("value"), Type::Value, false, {} }, { QStringLiteral("tolerance"), Type::Number, false, QStringLiteral("default 0") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Advance Simulation")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 SimulationRunner& runner = *context.runner;
							 const double now = runner.frame()->time;
							 double target = 0;
							 if (args.contains(QStringLiteral("to")))
								 target = args.value(QStringLiteral("to")).toDouble();
							 else if (args.contains(QStringLiteral("seconds")))
								 target = now + args.value(QStringLiteral("seconds")).toDouble();
							 else
								 return failure(QStringLiteral("command.missingArgument"), { QStringLiteral("sim.advance"), QStringLiteral("seconds") });
							 SimulationRunner::Condition condition;
							 if (args.contains(QStringLiteral("signal")))
							 {
								 if (!args.contains(QStringLiteral("value")))
									 return failure(QStringLiteral("command.missingArgument"), { QStringLiteral("sim.advance"), QStringLiteral("value") });
								 std::vector<Diagnostic> problems;
								 condition = signalCondition(context.project, context.simulationRoot, args.value(QStringLiteral("signal")).toString(),
															 *toSignalValue(args.value(QStringLiteral("value"))), args.value(QStringLiteral("tolerance"), 0.0).toDouble(), &problems);
								 if (!condition)
									 return failure(std::move(problems));
							 }
							 // Runs unpaced, then restores the speed and a run that was going on.
							 const double speed = runner.speed();
							 const bool wasRunning = runner.running();
							 runner.setSpeed(SimulationRunner::asFastAsPossible);
							 runner.runUntil(target, condition);
							 const bool stopped = runner.wait(kAdvanceTimeout);
							 const double reached = runner.frame()->time;
							 runner.setSpeed(speed);
							 if (wasRunning)
								 runner.start();
							 if (!stopped)
								 return failure(QStringLiteral("sim.timeout"), { QStringLiteral("sim.advance") });
							 return success(reached);
						 });

			registry.add({ QStringLiteral("sim.pause"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Pauses the simulation (default), or with `paused` false runs it on at its speed; returns the time.")),
						   { { QStringLiteral("paused"), Type::Bool, false, QStringLiteral("default true; false runs on (threaded only)") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Pause")), QKeySequence(Qt::CTRL | Qt::Key_Space), iconOf("sim.pause") },
						 {}, [](CommandContext& context, const Args& args) {
							 SimulationRunner& runner = *context.runner;
							 if (args.value(QStringLiteral("paused"), true).toBool())
							 {
								 runner.pause();
								 if (!runner.wait(kAdvanceTimeout))
									 return failure(QStringLiteral("sim.timeout"), { QStringLiteral("sim.pause") });
							 }
							 else if (!runner.threaded())
								 return failure(QStringLiteral("sim.notThreaded"), { QStringLiteral("sim.pause") });	// would never return
							 else
								 runner.start();
							 return success(runner.frame()->time);
						 });

			registry.add({ QStringLiteral("sim.step"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "While paused: `count` single steps, each publishing a frame; returns the time.")),
						   { { QStringLiteral("count"), Type::Number, false, QStringLiteral("whole steps, default 1") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Single Step")), QKeySequence(Qt::Key_F10), iconOf("sim.step") },
						 {}, [](CommandContext& context, const Args& args) {
							 SimulationRunner& runner = *context.runner;
							 const double count = args.value(QStringLiteral("count"), 1.0).toDouble();
							 if (count < 1 || count != std::floor(count) || count > 1e9)
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("sim.step"), QStringLiteral("count") });
							 if (runner.running())
								 return failure(QStringLiteral("sim.running"), { QStringLiteral("sim.step") });
							 for (int k = 0; k < int(count); ++k)
								 runner.singleStep();
							 if (!runner.wait(kAdvanceTimeout))
								 return failure(QStringLiteral("sim.timeout"), { QStringLiteral("sim.step") });
							 return success(runner.frame()->time);
						 });

			registry.add({ QStringLiteral("sim.speed"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the real-time factor of the run; 0 runs as fast as possible.")),
						   { { QStringLiteral("factor"), Type::Number, true, QStringLiteral("1 = real time, 0 = as fast as possible") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Simulation Speed")), {}, iconOf("sim.speed") },
						 {}, [](CommandContext& context, const Args& args) {
							 const double factor = args.value(QStringLiteral("factor")).toDouble();
							 if (!(factor >= 0) || !std::isfinite(factor))
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("sim.speed"), QStringLiteral("factor") });
							 context.runner->setSpeed(factor);
							 return success();
						 });

			registry.add({ QStringLiteral("sim.saveRecording"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Saves the applied stimuli as a stimulus file (CliOptions) that replays the run, or as a scenario test script; returns their number.")),
						   { { QStringLiteral("path"), Type::Text, true, {} },
							 { QStringLiteral("format"), Type::Text, false, QStringLiteral("stim (default): a stimulus file; script: a .test.js scenario test with test.expect lines for the Scope lanes") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Save Recording")), {}, iconOf("sim.saveRecording") },
						 {}, [](CommandContext& context, const Args& args) {
							 const QString path = args.value(QStringLiteral("path")).toString();
							 const QString format = args.value(QStringLiteral("format"), QStringLiteral("stim")).toString();
							 if (format != QLatin1String("stim") && format != QLatin1String("script"))
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("sim.saveRecording"), QStringLiteral("format") });
							 QJsonArray stimuli;
							 for (const Stimulus& stimulus : context.runner->stimulusLog())
							 {
								 if (stimulus.target.empty())
									 return failure(QStringLiteral("sim.unnamedTarget"), { stimulus.action });
								 SignalRef ref;
								 ref.path.assign(stimulus.target.begin(), stimulus.target.end() - 1);
								 ref.instance = stimulus.target.back();
								 if (stimulus.kind == Stimulus::Kind::SetParameter)
								 {
									 const QString text = parameterTargetText(context.project, context.simulationRoot, stimulus.target, stimulus.action);
									 if (text.isEmpty())
										 return failure(QStringLiteral("sim.unnamedTarget"), { stimulus.action });
									 stimuli.append(QJsonObject{ { QStringLiteral("time"), stimulus.time }, { QStringLiteral("kind"), QStringLiteral("parameter") },
																 { QStringLiteral("target"), text }, { QStringLiteral("key"), stimulus.action },
																 { QStringLiteral("value"), stimulus.amount } });
									 continue;
								 }
								 ref.name = stimulus.action;
								 const QString target = signalToText(context.project, context.simulationRoot, ref);
								 if (target.isEmpty())
									 return failure(QStringLiteral("sim.unnamedTarget"), { stimulus.action });
								 QJsonObject entry{ { QStringLiteral("time"), stimulus.time }, { QStringLiteral("target"), target } };
								 switch (stimulus.kind)
								 {
									 case Stimulus::Kind::SetInput:
										 entry.insert(QStringLiteral("kind"), QStringLiteral("set"));
										 entry.insert(QStringLiteral("value"), stimulus.value);
										 break;
									 case Stimulus::Kind::ToggleInput:
										 entry.insert(QStringLiteral("kind"), QStringLiteral("toggle"));
										 break;
									 case Stimulus::Kind::SetAnalog:
										 entry.insert(QStringLiteral("kind"), QStringLiteral("analog"));
										 entry.insert(QStringLiteral("value"), stimulus.amount);
										 break;
									 case Stimulus::Kind::Adjust:
										 entry.insert(QStringLiteral("kind"), QStringLiteral("adjust"));
										 entry.insert(QStringLiteral("steps"), stimulus.amount);
										 break;
									 case Stimulus::Kind::SetParameter:
										 break;	// handled above
								 }
								 stimuli.append(entry);
							 }
							 const QByteArray content = format == QLatin1String("script") ? testScript(context, stimuli, path).toUtf8()
																						  : QJsonDocument(QJsonObject{ { QStringLiteral("stimuli"), stimuli } }).toJson();
							 QSaveFile file(path);
							 if (!file.open(QIODevice::WriteOnly) || file.write(content) < 0 || !file.commit())
								 return failure({ error(Diagnostic::Source::File, QStringLiteral("file.writeFailed"), { path, file.errorString() }) });
							 return success(int(stimuli.size()));
						 });

			// T-180: analog actions take `analog` (a value) and `adjust` (steps), boolean ones `set` and `toggle`.
			registry.add({ QStringLiteral("sim.input"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Operates an action of a part (`S1.switchManual`) at the next step, or at `time`: set or toggle a boolean action, set an analog one to a value or adjust it by steps.")),
						   { { QStringLiteral("target"), Type::Text, true, QStringLiteral("notation of a part's action, e.g. S1.switchManual") },
							 { QStringLiteral("kind"), Type::Text, false, QStringLiteral("set (default) or toggle for a boolean action; analog or adjust for an analog action") },
							 { QStringLiteral("value"), Type::Value, false, QStringLiteral("set: pressed or released (bool); analog: the value (number, clamped to the range)") },
							 { QStringLiteral("steps"), Type::Number, false, QStringLiteral("adjust: steps up (negative: down), clamped to the range") },
							 { QStringLiteral("time"), Type::Number, false, QStringLiteral("default: the next step") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Operate Action")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 Stimulus stimulus;
							 const CommandResult made = inputStimulus(context.project, context.simulationRoot, args, stimulus);
							 if (!made.ok)
								 return made;
							 context.runner->post(stimulus);
							 return success();
						 });

			// T-180 (D8): a tunable parameter of a running part, applied at the start of the next step (or at `time`).
			registry.add({ QStringLiteral("sim.setParameter"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Changes a tunable parameter of a part (`M1`, key `load`) while the simulation runs, at the next step or at `time`.")),
						   { { QStringLiteral("target"), Type::Text, true, QStringLiteral("notation of the part, e.g. M1 or A1/M1") },
							 { QStringLiteral("key"), Type::Text, true, QStringLiteral("the parameter, e.g. load") },
							 { QStringLiteral("value"), Type::Number, true, QStringLiteral("the new value in the base unit, within the parameter's range") },
							 { QStringLiteral("time"), Type::Number, false, QStringLiteral("default: the next step") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Change Parameter While Running")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 Stimulus stimulus;
							 const CommandResult made = parameterStimulus(context.project, context.simulationRoot, args, stimulus);
							 if (!made.ok)
								 return made;
							 context.runner->post(stimulus);
							 return success();
						 });

			// T-182: run until a time or a signal condition at the set speed (Run Until), and the Pause When list.
			registry.add({ QStringLiteral("sim.runUntil"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Runs at the set speed to time `to`, or until `signal` matches `value`, then pauses. Threaded it returns at once; returns the time.")),
						   { { QStringLiteral("to"), Type::Number, false, QStringLiteral("absolute time in s") },
							 { QStringLiteral("signal"), Type::Text, false, QStringLiteral("notation: stop when it matches `value`") },
							 { QStringLiteral("value"), Type::Value, false, {} }, { QStringLiteral("tolerance"), Type::Number, false, QStringLiteral("default 0") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Run Until")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 if (!args.contains(QStringLiteral("to")) && !args.contains(QStringLiteral("signal")))
								 return failure(QStringLiteral("command.missingArgument"), { QStringLiteral("sim.runUntil"), QStringLiteral("to") });
							 const double target = args.value(QStringLiteral("to"), std::numeric_limits<double>::infinity()).toDouble();
							 if (std::isnan(target))
								 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("sim.runUntil"), QStringLiteral("to") });
							 SimulationRunner::Condition condition;
							 if (args.contains(QStringLiteral("signal")))
							 {
								 if (!args.contains(QStringLiteral("value")))
									 return failure(QStringLiteral("command.missingArgument"), { QStringLiteral("sim.runUntil"), QStringLiteral("value") });
								 std::vector<Diagnostic> problems;
								 condition = signalCondition(context.project, context.simulationRoot, args.value(QStringLiteral("signal")).toString().trimmed(),
															 *toSignalValue(args.value(QStringLiteral("value"))), args.value(QStringLiteral("tolerance"), 0.0).toDouble(), &problems);
								 if (!condition)
									 return failure(std::move(problems));
							 }
							 context.runner->runUntil(target, condition);
							 return success(context.runner->frame()->time);
						 });

			registry.add({ QStringLiteral("sim.pauseWhen"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Adds a Pause When condition: a run pauses on the step where `signal` comes to match `value`, or with `protectionTrip` where any protection trips. Kept across runs; returns its index.")),
						   { { QStringLiteral("signal"), Type::Text, false, QStringLiteral("notation, e.g. Q1.output") },
							 { QStringLiteral("value"), Type::Value, false, {} }, { QStringLiteral("tolerance"), Type::Number, false, QStringLiteral("default 0") },
							 { QStringLiteral("protectionTrip"), Type::Bool, false, QStringLiteral("true: any `tripped` signal turning true, instead of a signal") } },
						   kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Pause When")), {}, iconOf("sim.pauseWhen") },
						 [](const CommandContext& context) { return !context.project.root.isNull(); },
						 [](CommandContext& context, const Args& args) {
							 PauseWhen entry;
							 entry.protectionTrip = args.value(QStringLiteral("protectionTrip"), false).toBool();
							 if (!entry.protectionTrip)
							 {
								 if (!args.contains(QStringLiteral("signal")))
									 return failure(QStringLiteral("command.missingArgument"), { QStringLiteral("sim.pauseWhen"), QStringLiteral("signal") });
								 if (!args.contains(QStringLiteral("value")))
									 return failure(QStringLiteral("command.missingArgument"), { QStringLiteral("sim.pauseWhen"), QStringLiteral("value") });
								 entry.signal = args.value(QStringLiteral("signal")).toString().trimmed();
								 entry.value = *toSignalValue(args.value(QStringLiteral("value")));
								 entry.tolerance = args.value(QStringLiteral("tolerance"), 0.0).toDouble();
								 if (!(entry.tolerance >= 0) || !std::isfinite(entry.tolerance))
									 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("sim.pauseWhen"), QStringLiteral("tolerance") });
								 const SignalLookup lookup = signalFromText(context.project, context.simulating() ? context.simulationRoot : context.project.root, entry.signal);
								 if (!lookup.ok())
									 return failure(lookup.diagnostics);
							 }
							 const auto known = std::find(context.pauseWhen.begin(), context.pauseWhen.end(), entry);
							 if (known != context.pauseWhen.end())
								 return success(int(known - context.pauseWhen.begin()));
							 context.pauseWhen.push_back(entry);
							 applyPauseWhen(context);
							 return success(int(context.pauseWhen.size()) - 1);
						 });

			registry.add({ QStringLiteral("sim.clearPauseWhen"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Removes the Pause When condition `index`, or all of them.")),
						   { { QStringLiteral("index"), Type::Number, false, QStringLiteral("as listed by query.pauseWhen; default: all") } },
						   kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Clear Pause When")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 if (args.contains(QStringLiteral("index")))
							 {
								 const double index = args.value(QStringLiteral("index")).toDouble();
								 if (index < 0 || index != std::floor(index) || index >= double(context.pauseWhen.size()))
									 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("sim.clearPauseWhen"), QStringLiteral("index") });
								 context.pauseWhen.erase(context.pauseWhen.begin() + std::ptrdiff_t(index));
							 }
							 else
								 context.pauseWhen.clear();
							 applyPauseWhen(context);
							 return success();
						 });

			// Snapshots (Q12, T-183): in the runner, so a stop or another file drops them.
			registry.add({ QStringLiteral("sim.snapshot"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "While paused: keeps a copy of the simulation state under `name` (default \"t = 3.200 s\", the time), up to 20 per run; returns the name.")),
						   { { QStringLiteral("name"), Type::Text, false, QStringLiteral("default: the time, e.g. \"t = 3.200 s\"; replaces a snapshot of that name") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Take Snapshot")), {}, iconOf("sim.snapshot") },
						 {}, [](CommandContext& context, const Args& args) {
							 SimulationRunner& runner = *context.runner;
							 QString name = args.value(QStringLiteral("name")).toString().trimmed();
							 if (name.isEmpty())
								 name = QCoreApplication::translate("Commands", "t = %1 s").arg(runner.frame()->time, 0, 'f', 3);
							 if (runner.running() || !runner.takeSnapshot(name))
								 return failure(QStringLiteral("sim.running"), { QStringLiteral("sim.snapshot") });
							 return success(name);
						 });

			registry.add({ QStringLiteral("sim.restore"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "While paused: goes back to the snapshot `name`; the recording and the logs are cut to its time. Returns the time.")),
						   { { QStringLiteral("name"), Type::Text, true, QStringLiteral("as listed by query.snapshots") } },
						   CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Restore Snapshot")), {}, iconOf("sim.restore") },
						 [](const CommandContext& context) { return context.runner && !context.runner->snapshots().empty(); },
						 [](CommandContext& context, const Args& args) {
							 SimulationRunner& runner = *context.runner;
							 const QString name = args.value(QStringLiteral("name")).toString();
							 if (runner.running())
								 return failure(QStringLiteral("sim.running"), { QStringLiteral("sim.restore") });
							 const std::vector<SimulationRunner::SnapshotInfo> list = runner.snapshots();
							 if (std::none_of(list.begin(), list.end(), [&name](const SimulationRunner::SnapshotInfo& info) { return info.name == name; }))
								 return failure(QStringLiteral("sim.unknownSnapshot"), { name });
							 if (!runner.restoreSnapshot(name))
								 return failure(QStringLiteral("sim.running"), { QStringLiteral("sim.restore") });
							 context.replay.reset();	// its stimuli not yet applied were dropped (T-204)
							 return success(runner.frame()->time);
						 });
		}

		void addQueries(CommandRegistry& registry)
		{
			const unsigned query = kAnyMode | CommandFlag::Query;

			registry.add({ QStringLiteral("query.parts"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Instances of the current block: id, sheet, definition, name, tag, x, y, rotation.")), {}, query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Parts")), {}, {} },
						 {}, [](CommandContext& context, const Args&) {
							 const Definition* block = context.project.definition(context.block);
							 QVariantList parts;
							 for (const Sheet& sheet : block ? block->sheets() : std::vector<Sheet>())
								 for (const Instance& instance : sheet.instances())
								 {
									 const Definition* definition = context.project.definitionOf(instance);
									 const Device* device = block->device(instance.device());
									 parts.append(QVariantMap{ { QStringLiteral("id"), qulonglong(instance.id()) },
															   { QStringLiteral("sheet"), qulonglong(sheet.id()) },
															   { QStringLiteral("definition"), instance.definition.toString(QUuid::WithoutBraces) },
															   { QStringLiteral("name"), definition && definition->name.count(QStringLiteral("en")) ? definition->name.at(QStringLiteral("en")) : QString() },
															   { QStringLiteral("tag"), device ? device->tag : QString() },
															   { QStringLiteral("x"), instance.position.x() },
															   { QStringLiteral("y"), instance.position.y() },
															   { QStringLiteral("rotation"), instance.rotation } });
								 }
							 return success(parts);
						 });

			registry.add({ QStringLiteral("query.project"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The project's id, the older format it was opened from (0 = current), properties and settings.")), {}, query,
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Project Information")), {}, {} },
						 {}, [](CommandContext& context, const Args&) {
							 const Project& project = context.project;
							 const ProjectSettings& settings = project.settings;
							 const QString modified = project.properties.modified.isValid() ? project.properties.modified.toUTC().toString(Qt::ISODate) : QString();
							 QVariantMap properties{ { QStringLiteral("modified"), modified } };
							 for (const auto& [name, member] : kPropertyTexts)
								 properties.insert(QString::fromLatin1(name), project.properties.*member);
							 QVariantMap fields;
							 for (const auto& [key, text] : project.properties.fields)
								 fields.insert(key, text);
							 properties.insert(QStringLiteral("fields"), fields);
							 QVariantMap erc;
							 for (const auto& [code, severity] : settings.erc)
								 erc.insert(code, enumName(kSeverityNames, severity));
							 return success(QVariantMap{
								 { QStringLiteral("id"), project.id.isNull() ? QString() : project.id.toString(QUuid::WithoutBraces) },
								 { QStringLiteral("olderFormat"), context.olderFormat },
								 { QStringLiteral("properties"), properties },
								 { QStringLiteral("settings"), QVariantMap{ { QStringLiteral("symbolStandard"), settings.symbolStandard },
																			 { QStringLiteral("gridMm"), settings.gridMm },
																			 { QStringLiteral("simulationStepMs"), settings.simulationStepMs },
																			 { QStringLiteral("tagPrefixSign"), settings.tags.prefixSign },
																			 { QStringLiteral("tagAspects"), enumName(kTagAspectNames, settings.tags.aspects) },
																			 { QStringLiteral("defaultSheetFormat"), settings.defaultSheetFormat },
																			 { QStringLiteral("erc"), erc } } } });
						 });

			registry.add({ QStringLiteral("query.devices"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Devices of the current block: id, tag, instance ids.")), {}, query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Devices")), {}, {} },
						 {}, [](CommandContext& context, const Args&) {
							 const Definition* block = context.project.definition(context.block);
							 QVariantList devices;
							 for (const Device& device : block ? block->devices() : std::vector<Device>())
							 {
								 QVariantList bound;
								 for (const Sheet& sheet : block->sheets())
									 for (const Instance& instance : sheet.instances())
										 if (instance.device() == device.id())
											 bound.append(qulonglong(instance.id()));
								 devices.append(QVariantMap{ { QStringLiteral("id"), qulonglong(device.id()) }, { QStringLiteral("tag"), device.tag },
															 { QStringLiteral("instances"), bound } });
							 }
							 return success(devices);
						 });

			registry.add({ QStringLiteral("query.diagnostics"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "ERC findings, and while simulating the runtime log (event, raised, cleared), one line each.")), {}, query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Diagnostics")), {}, {} },
						 {}, [](CommandContext& context, const Args&) {
							 CommandResult result;
							 QStringList lines;
							 result.diagnostics = context.simulating() ? context.findings : compileChecked(context.project, context.block).diagnostics;
							 for (const Diagnostic& diagnostic : result.diagnostics)
								 lines.append(diagnosticLine(diagnostic));
							 if (context.simulating())
							 {
								 static const char* const kinds[] = { "event ", "raised ", "cleared " };
								 for (const LogEntry& entry : context.runner->frame()->log)
								 {
									 result.diagnostics.push_back(entry.diagnostic);
									 lines.append(QString::fromLatin1(kinds[int(entry.kind)]) + diagnosticLine(entry.diagnostic));
								 }
							 }
							 result.data = lines;
							 return result;
						 });

			registry.add({ QStringLiteral("query.speed"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The set speed (0 = as fast as possible), the speed reached (0 when not running) and whether it runs.")), {},
						   CommandFlag::SimulationMode | CommandFlag::Query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Speed Status")), {}, {} },
						 {}, [](CommandContext& context, const Args&) {
							 const SimulationRunner& runner = *context.runner;
							 return success(QVariantMap{ { QStringLiteral("speed"), runner.speed() },
														 { QStringLiteral("reached"), runner.speedReached() },
														 { QStringLiteral("running"), runner.running() } });
						 });

			registry.add({ QStringLiteral("query.snapshots"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The snapshots of the run, oldest first: name and time; empty while editing.")), {},
						   query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Snapshots")), {}, {} },
						 {}, [](CommandContext& context, const Args&) {
							 QVariantList list;
							 if (context.runner)
								 for (const SimulationRunner::SnapshotInfo& info : context.runner->snapshots())
									 list.append(QVariantMap{ { QStringLiteral("name"), info.name }, { QStringLiteral("time"), info.time } });
							 return success(list);
						 });

			registry.add({ QStringLiteral("query.pauseWhen"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The Pause When conditions (index, text, signal, value, tolerance or protectionTrip) and, while simulating, the one the last run paused at (hit: index, time, signal).")), {},
						   query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Pause When")), {}, {} },
						 {}, [](CommandContext& context, const Args&) {
							 QVariantList conditions;
							 for (std::size_t k = 0; k < context.pauseWhen.size(); ++k)
							 {
								 const PauseWhen& entry = context.pauseWhen[k];
								 QVariantMap item{ { QStringLiteral("index"), int(k) }, { QStringLiteral("text"), pauseWhenText(entry) },
												   { QStringLiteral("protectionTrip"), entry.protectionTrip } };
								 if (!entry.protectionTrip)
								 {
									 item.insert(QStringLiteral("signal"), entry.signal);
									 item.insert(QStringLiteral("value"), toVariant(entry.value));
									 item.insert(QStringLiteral("tolerance"), entry.tolerance);
								 }
								 conditions.append(item);
							 }
							 QVariantMap result{ { QStringLiteral("conditions"), conditions } };
							 const std::optional<SimulationRunner::PauseHit> hit = context.runner ? context.runner->pauseHit() : std::nullopt;
							 if (hit)
							 {
								 QVariantMap at{ { QStringLiteral("index"), hit->condition }, { QStringLiteral("time"), hit->time } };
								 if (!hit->signal.name.isEmpty())
									 at.insert(QStringLiteral("signal"), signalToText(context.project, context.simulationRoot, hit->signal));
								 result.insert(QStringLiteral("hit"), at);
							 }
							 return success(result);
						 });

			registry.add({ QStringLiteral("query.signal"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The value of a signal in the latest frame.")),
						   { { QStringLiteral("signal"), Type::Text, true, QStringLiteral("notation, e.g. K1.output or Q1.13.i") } },
						   CommandFlag::SimulationMode | CommandFlag::Query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Signal Value")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 const QString notation = args.value(QStringLiteral("signal")).toString();
							 const std::optional<SignalValue> value = context.runner->frame()->value(context.project, context.simulationRoot, notation);
							 if (value)
								 return success(toVariant(*value));
							 const SignalLookup lookup = signalFromText(context.project, context.simulationRoot, notation);
							 return lookup.ok() ? failure(QStringLiteral("query.noValue"), { notation }) : failure(lookup.diagnostics);
						 });

			// T-176 (D-060 Q8): the power table, consumer sign (a source reads negative P).
			registry.add({ QStringLiteral("query.power"),
						   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "P, Q, S and cos φ of a part, or of every part that takes or delivers power with the total of the sources; a source reads negative.")),
						   { { QStringLiteral("instance"), Type::Text, false, QStringLiteral("notation of a part, e.g. M1, A1/M1 or #17; default every part") } },
						   CommandFlag::SimulationMode | CommandFlag::Query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Power Table")), {}, {} },
						 {}, [](CommandContext& context, const Args& args) {
							 const std::shared_ptr<const Frame> frame = context.runner->frame();
							 const auto powerMap = [](const PartPower& power) {
								 return QVariantMap{ { QStringLiteral("p"), power.p }, { QStringLiteral("q"), power.q }, { QStringLiteral("s"), power.s },
													 { QStringLiteral("pf"), power.pf } };
							 };
							 // One row: the part's notation, p, q, s, pf, i, and u for a two-pin part.
							 const auto row = [&](SignalRef ref, int component) {
								 ref.kind = SignalRef::Kind::Measure;
								 ref.name = MeasureNames::kP;
								 QString name = signalToText(context.project, context.simulationRoot, ref);
								 name.chop(MeasureNames::kP.size() + 1);
								 QVariantMap map = powerMap(partPower(*frame->model, *frame->electrical, component).value_or(PartPower()));
								 map.insert(QStringLiteral("part"), name);
								 map.insert(QStringLiteral("i"), measurement(*frame->model, *frame->electrical, component, MeasureNames::kI).value_or(0.0));
								 if (const std::optional<double> u = measurement(*frame->model, *frame->electrical, component, MeasureNames::kU))
									 map.insert(QStringLiteral("u"), *u);
								 return map;
							 };
							 if (!frame->model || !frame->electrical)
								 return failure(QStringLiteral("query.noValue"), { QStringLiteral("power") });
							 if (args.contains(QStringLiteral("instance")))
							 {
								 const QString instance = args.value(QStringLiteral("instance")).toString().trimmed();
								 const SignalLookup lookup = signalFromText(context.project, context.simulationRoot, instance + QLatin1Char('.') + MeasureNames::kP);
								 if (!lookup.ok())
									 return failure(lookup.diagnostics);
								 InstancePath path = lookup.ref.path;
								 path.push_back(lookup.ref.instance);
								 const int component = frame->model->component(path);
								 if (lookup.ref.kind != SignalRef::Kind::Measure || component < 0)
									 return failure(QStringLiteral("query.noValue"), { instance });
								 return success(row(lookup.ref, component));
							 }
							 QVariantList parts;
							 for (std::size_t c = 0; c < frame->model->components.size(); ++c)
							 {
								 const std::optional<PartPower> power = partPower(*frame->model, *frame->electrical, int(c));
								 if (!power || power->s < 1e-6)
									 continue;
								 const InstancePath& path = frame->model->components[c].path;
								 SignalRef ref;
								 ref.path.assign(path.begin(), path.end() - 1);
								 ref.instance = path.back();
								 parts.append(row(ref, int(c)));
							 }
							 return success(QVariantMap{ { QStringLiteral("parts"), parts }, { QStringLiteral("sources"), powerMap(sourceTotal(*frame)) } });
						 });
		}
	}

	void addStandardCommands(CommandRegistry& registry)
	{
		addFileCommands(registry);
		addEditCommands(registry);
		addClipboardCommands(registry);
		addProjectCommands(registry);
		addSimulationCommands(registry);
		addQueries(registry);
		addBlockCommands(registry);
		addBlockEditCommands(registry);
		addBlockLockCommands(registry);
		addBlockParameterCommands(registry);
		addParameterValueCommands(registry);
		addBusCommands(registry);
		addLibraryCommands(registry);
		addWireCommands(registry);
		addFindCommands(registry);
		addDeviceCommands(registry);
		addDocumentCommands(registry);
		addSheetContentCommands(registry);
		addInstanceTextCommands(registry);
		addLabelCommands(registry);
		addReportCommands(registry);
		addPartCommands(registry);
		addCrossReferenceCommands(registry);
		addExportCommands(registry);
		addTraceCommands(registry);
		addTestCommands(registry);
	}
}

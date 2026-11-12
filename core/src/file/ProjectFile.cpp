// @file ProjectFile.cpp
// @brief JSON layout of 04-file-format section 2 for everything the model holds today.
//
// Placeholders (04 section 5): a behaviour is kept as its key and an instance keeps the id of a missing
// definition, so both survive load and save unchanged. Keys the model does not hold are not kept.
// The UI metadata of T-034 (label, unit, min, max, choices, category, categoryName, description) is optional when
// read, so files written before it still load; the writer always writes it (min and max only when set).
#include "file/ProjectFile.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <cmath>
#include <limits>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		const QString kFormatName = QStringLiteral("CircuitSimulator");

		const std::pair<const char*, Definition::Kind> kKinds[] = {
			{ "part", Definition::Kind::Part },
			{ "block", Definition::Kind::Block } };
		const std::pair<const char*, Exposure> kExposures[] = {
			{ "editable", Exposure::Editable },
			{ "readOnly", Exposure::ReadOnly },
			{ "hidden", Exposure::Hidden } };
		const std::pair<const char*, ActionSource::Kind> kSourceKinds[] = {
			{ "mouse", ActionSource::Kind::Mouse },
			{ "key", ActionSource::Kind::Key },
			{ "device", ActionSource::Kind::Device } };
		const std::pair<const char*, ActionSource::Mode> kModes[] = {
			{ "hold", ActionSource::Mode::Hold },
			{ "toggle", ActionSource::Mode::Toggle } };

		Diagnostic fileError(const QString& code, const QStringList& arguments)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::File;
			diagnostic.code = code;
			diagnostic.arguments = arguments;
			return diagnostic;
		}

		// Thrown by the reader; readProject turns it into its Diagnostic.
		struct Refused
		{
			Diagnostic diagnostic;
		};

		[[noreturn]] void refuse(const QString& code, const QString& position, const QStringList& more = {})
		{
			throw Refused{ fileError(code, QStringList{ position } + more) };
		}

		// A JSON value with its JSON pointer, so every refusal names its position.
		struct Node
		{
			QJsonValue value;
			QString path;

			Node operator[](const QString& key) const { return { value.toObject().value(key), path + '/' + key }; }
			Node operator[](qsizetype index) const { return { value.toArray().at(index), path + '/' + QString::number(index) }; }

			bool present() const { return !value.isUndefined(); }

			QJsonObject object() const
			{
				if (!value.isObject())
					refuse("file.invalid", path);
				return value.toObject();
			}
			qsizetype size() const
			{
				if (!value.isArray())
					refuse("file.invalid", path);
				return value.toArray().size();
			}
			QString string() const
			{
				if (!value.isString())
					refuse("file.invalid", path);
				return value.toString();
			}
			bool boolean() const
			{
				if (!value.isBool())
					refuse("file.invalid", path);
				return value.toBool();
			}
			double number() const
			{
				if (!value.isDouble())
					refuse("file.invalid", path);
				return value.toDouble();
			}
			qint64 integer(qint64 min, qint64 max) const
			{
				const double number = value.toDouble(std::nan(""));
				if (!value.isDouble() || number != std::floor(number) || number < double(min) || number > double(max))
					refuse("file.invalid", path);
				return qint64(number);
			}
			int coordinate() const { return int(integer(std::numeric_limits<int>::min(), std::numeric_limits<int>::max())); }
			Id id(qint64 min = 1) const { return Id(integer(min, std::numeric_limits<Id>::max())); }
			// Canonical text only (lowercase, no braces), so a load-save round trip keeps the bytes.
			QUuid uuid() const
			{
				const QString text = string();
				const QUuid parsed(text);
				if (parsed.toString(QUuid::WithoutBraces) != text)
					refuse("file.invalid", path);
				return parsed;
			}
			template <typename E, std::size_t N>
			E oneOf(const std::pair<const char*, E> (&names)[N]) const
			{
				const QString text = string();
				for (const auto& [name, item] : names)
					if (text == QLatin1String(name))
						return item;
				refuse("file.unsupported", path);
			}
		};

		template <typename E, std::size_t N>
		QString nameOf(const std::pair<const char*, E> (&names)[N], E item)
		{
			for (const auto& [name, candidate] : names)
				if (candidate == item)
					return QString::fromLatin1(name);
			return {};
		}

		QString uuidText(const QUuid& id) { return id.toString(QUuid::WithoutBraces); }

		// ---- read ----

		LocalizedText readText(const Node& node)
		{
			LocalizedText text;
			for (const QString& language : node.object().keys())
				text[language] = node[language].string();
			return text;
		}

		// T-034 metadata: absent reads as empty.
		LocalizedText readOptionalText(const Node& node) { return node.present() ? readText(node) : LocalizedText(); }
		QString readOptionalString(const Node& node) { return node.present() ? node.string() : QString(); }
		std::optional<double> readOptionalNumber(const Node& node) { return node.present() ? std::optional<double>(node.number()) : std::nullopt; }

		ParameterValue readValue(const Node& node)
		{
			if (node.value.isBool())
				return node.value.toBool();
			if (node.value.isDouble())
				return node.value.toDouble();
			if (node.value.isString())
				return node.value.toString();
			if (node.value.isObject() && node.value.toObject().contains("formula"))
				refuse("file.unsupported", node.path);	// formulas come with M3
			refuse("file.invalid", node.path);
		}

		ActionBinding readBinding(const Node& node)
		{
			ActionBinding binding;
			for (qsizetype k = 0; k < node.size(); ++k)
			{
				const Node item = node[k];
				ActionSource source;
				source.kind = item["kind"].oneOf(kSourceKinds);
				if (source.kind == ActionSource::Kind::Key)
					source.key = item["key"].string();
				if (source.kind != ActionSource::Kind::Device)
					source.mode = item["mode"].oneOf(kModes);
				binding.push_back(source);
			}
			return binding;
		}

		std::vector<QPoint> readPoints(const Node& node)
		{
			std::vector<QPoint> points;
			for (const QString& pair : node.string().split(' ', Qt::SkipEmptyParts))
			{
				const QStringList xy = pair.split(',');
				bool okX = false;
				bool okY = false;
				if (xy.size() == 2)
					points.emplace_back(xy[0].toInt(&okX), xy[1].toInt(&okY));
				if (!okX || !okY)
					refuse("file.invalid", node.path);
			}
			return points;
		}

		Instance readInstance(const Node& node)
		{
			Instance instance;
			instance.definition = node["definition"].uuid();
			instance.position = QPoint(node["x"].coordinate(), node["y"].coordinate());
			instance.rotation = node["rotation"].coordinate();
			instance.mirrored = node["mirrored"].boolean();
			const Node parameters = node["parameters"];
			for (const QString& key : parameters.object().keys())
				instance.parameters[key] = readValue(parameters[key]);
			const Node actions = node["actions"];
			for (const QString& key : actions.object().keys())
				instance.actions[key] = readBinding(actions[key]);
			const Node terminals = node["terminals"];
			std::map<Id, QString> overrides;
			for (const QString& pin : terminals.object().keys())
			{
				bool ok = false;
				const uint pinId = pin.toUInt(&ok);
				if (!ok || pinId == 0)
					refuse("file.invalid", terminals.path + '/' + pin);
				overrides[pinId] = terminals[pin].string();
			}
			instance.restoreTerminalOverrides(overrides);
			return instance;
		}

		Definition readDefinition(const Node& node)
		{
			const Definition::Kind kind = node["kind"].oneOf(kKinds);
			Definition definition(kind, node["id"].uuid());
			definition.name = readText(node["name"]);
			definition.tagLetter = node["tagLetter"].string();
			definition.category = readOptionalString(node["category"]);
			definition.categoryName = readOptionalText(node["categoryName"]);
			definition.description = readOptionalText(node["description"]);

			const Node parameters = node["parameters"];
			for (qsizetype k = 0; k < parameters.size(); ++k)
			{
				const Node item = parameters[k];
				ParameterDecl decl{ item["key"].string(), readValue(item["default"]), item["exposure"].oneOf(kExposures) };
				decl.label = readOptionalText(item["label"]);
				decl.unit = readOptionalString(item["unit"]);
				decl.minimum = readOptionalNumber(item["min"]);
				decl.maximum = readOptionalNumber(item["max"]);
				const Node choices = item["choices"];
				for (qsizetype c = 0; choices.present() && c < choices.size(); ++c)
					decl.choices.push_back({ readValue(choices[c]["value"]), readOptionalText(choices[c]["label"]) });
				definition.parameters.push_back(decl);
			}
			const Node actions = node["actions"];
			for (qsizetype k = 0; k < actions.size(); ++k)
			{
				const Node item = actions[k];
				definition.actions.push_back({ item["key"].string(), readBinding(item["default"]), item["required"].boolean(),
											   item["exposure"].oneOf(kExposures), readOptionalText(item["label"]) });
			}

			// The add functions refuse a used id (rule 9); that is a damaged file.
			auto require = [](Id added, const Node& at)
			{
				if (added == 0)
					refuse("file.invalid", at.path);
			};
			if (definition.kind() == Definition::Kind::Part)
			{
				definition.behaviour = node["behaviour"].string();
				definition.drives = node["drives"].string();
				const Node pins = node["pins"];
				for (qsizetype k = 0; k < pins.size(); ++k)
				{
					const Node item = pins[k];
					PinDecl pin;
					pin.name = item["name"].string();
					pin.position = QPoint(item["x"].coordinate(), item["y"].coordinate());
					pin.designation = item["designation"].string();
					require(definition.addPin(pin, item["id"].id()), item["id"]);
				}
			}
			else
			{
				// Devices first: an instance may only be bound to a device of its block.
				const Node devices = node["devices"];
				for (qsizetype k = 0; k < devices.size(); ++k)
					require(definition.addDevice(devices[k]["tag"].string(), devices[k]["id"].id()), devices[k]["id"]);
				const Node sheets = node["sheets"];
				for (qsizetype s = 0; s < sheets.size(); ++s)
				{
					const Node sheet = sheets[s];
					const Id sheetId = sheet["id"].id();
					require(definition.addSheet(sheet["name"].string(), sheetId), sheet["id"]);
					const Node instances = sheet["instances"];
					for (qsizetype k = 0; k < instances.size(); ++k)
					{
						const Node item = instances[k];
						const Id instanceId = item["id"].id();
						require(definition.addInstance(sheetId, readInstance(item), instanceId), item["id"]);
						const Id device = item["device"].id(0);
						if (device != 0 && !definition.setDevice(instanceId, device))
							refuse("file.invalid", item["device"].path);
					}
					const Node wires = sheet["wires"];
					for (qsizetype k = 0; k < wires.size(); ++k)
					{
						Wire wire;
						wire.points = readPoints(wires[k]["points"]);
						require(definition.addWire(sheetId, wire, wires[k]["id"].id()), wires[k]["id"]);
					}
				}
			}
			definition.setNextId(node["nextId"].id());
			return definition;
		}

		// ---- write ----

		template <typename Items>
		std::vector<const typename Items::value_type*> sortedById(const Items& items)
		{
			std::vector<const typename Items::value_type*> sorted;
			for (const auto& item : items)
				sorted.push_back(&item);
			std::sort(sorted.begin(), sorted.end(), [](const auto* a, const auto* b) { return a->id() < b->id(); });
			return sorted;
		}

		QJsonObject writeText(const LocalizedText& text)
		{
			QJsonObject object;
			for (const auto& [language, value] : text)
				object[language] = value;
			return object;
		}

		QJsonValue writeValue(const ParameterValue& value)
		{
			return std::visit([](const auto& literal) { return QJsonValue(literal); }, value);
		}

		QJsonArray writeBinding(const ActionBinding& binding)
		{
			QJsonArray array;
			for (const ActionSource& source : binding)
			{
				QJsonObject object;
				object["kind"] = nameOf(kSourceKinds, source.kind);
				if (source.kind == ActionSource::Kind::Key)
					object["key"] = source.key;
				if (source.kind != ActionSource::Kind::Device)
					object["mode"] = nameOf(kModes, source.mode);
				array.append(object);
			}
			return array;
		}

		QString writePoints(const std::vector<QPoint>& points)
		{
			QStringList pairs;
			for (const QPoint& point : points)
				pairs.append(QString::number(point.x()) + ',' + QString::number(point.y()));
			return pairs.join(' ');
		}

		QJsonObject writeInstance(const Instance& instance)
		{
			QJsonObject object;
			object["id"] = qint64(instance.id());
			object["definition"] = uuidText(instance.definition);
			object["x"] = instance.position.x();
			object["y"] = instance.position.y();
			object["rotation"] = instance.rotation;
			object["mirrored"] = instance.mirrored;
			object["device"] = qint64(instance.device());
			QJsonObject parameters;
			for (const auto& [key, value] : instance.parameters)
				parameters[key] = writeValue(value);
			object["parameters"] = parameters;
			QJsonObject actions;
			for (const auto& [key, binding] : instance.actions)
				actions[key] = writeBinding(binding);
			object["actions"] = actions;
			QJsonObject terminals;
			for (const auto& [pin, designation] : instance.terminalOverrides())
				terminals[QString::number(pin)] = designation;
			object["terminals"] = terminals;
			return object;
		}

		QJsonObject writeDefinition(const Definition& definition)
		{
			QJsonObject object;
			object["id"] = uuidText(definition.id());
			object["kind"] = nameOf(kKinds, definition.kind());
			object["name"] = writeText(definition.name);
			object["nextId"] = qint64(definition.nextId());
			object["tagLetter"] = definition.tagLetter;
			object["category"] = definition.category;
			object["categoryName"] = writeText(definition.categoryName);
			object["description"] = writeText(definition.description);

			QJsonArray parameters;
			for (const ParameterDecl& decl : definition.parameters)
			{
				QJsonObject parameter{ { "key", decl.key }, { "default", writeValue(decl.defaultValue) },
									   { "exposure", nameOf(kExposures, decl.exposure) }, { "label", writeText(decl.label) },
									   { "unit", decl.unit } };
				if (decl.minimum)
					parameter["min"] = *decl.minimum;
				if (decl.maximum)
					parameter["max"] = *decl.maximum;
				QJsonArray choices;
				for (const ParameterChoice& choice : decl.choices)
					choices.append(QJsonObject{ { "value", writeValue(choice.value) }, { "label", writeText(choice.label) } });
				parameter["choices"] = choices;
				parameters.append(parameter);
			}
			object["parameters"] = parameters;
			QJsonArray actions;
			for (const ActionDecl& decl : definition.actions)
				actions.append(QJsonObject{ { "key", decl.key }, { "default", writeBinding(decl.defaultBinding) },
											{ "required", decl.required }, { "exposure", nameOf(kExposures, decl.exposure) },
											{ "label", writeText(decl.label) } });
			object["actions"] = actions;

			if (definition.kind() == Definition::Kind::Part)
			{
				object["behaviour"] = definition.behaviour;
				object["drives"] = definition.drives;
				QJsonArray pins;
				for (const PinDecl* pin : sortedById(definition.pins()))
					pins.append(QJsonObject{ { "id", qint64(pin->id()) }, { "name", pin->name }, { "x", pin->position.x() },
											 { "y", pin->position.y() }, { "designation", pin->designation } });
				object["pins"] = pins;
			}
			else
			{
				QJsonArray devices;
				for (const Device* device : sortedById(definition.devices()))
					devices.append(QJsonObject{ { "id", qint64(device->id()) }, { "tag", device->tag } });
				object["devices"] = devices;
				QJsonArray sheets;
				for (const Sheet* sheet : sortedById(definition.sheets()))
				{
					QJsonArray instances;
					for (const Instance* instance : sortedById(sheet->instances()))
						instances.append(writeInstance(*instance));
					QJsonArray wires;
					for (const Wire* wire : sortedById(sheet->wires()))
						wires.append(QJsonObject{ { "id", qint64(wire->id()) }, { "points", writePoints(wire->points) } });
					sheets.append(QJsonObject{ { "id", qint64(sheet->id()) }, { "name", sheet->name },
											   { "instances", instances }, { "wires", wires } });
				}
				object["sheets"] = sheets;
			}
			return object;
		}
	}

	bool readProject(const QByteArray& json, Project& project, Diagnostic& error)
	{
		CS_FILE_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
		if (parseError.error != QJsonParseError::NoError)
		{
			const QByteArray before = json.left(parseError.offset);
			const qsizetype line = before.count('\n') + 1;
			const qsizetype column = before.size() - before.lastIndexOf('\n');
			error = fileError("file.notJson", { QString::number(line) + ':' + QString::number(column), parseError.errorString() });
			return false;
		}

		try
		{
			const Node root{ document.object(), QString() };
			const Node format = root["format"];
			if (format.value.toString() != kFormatName)
				refuse("file.wrongFormat", format.path, { format.value.toString() });
			const Node version = root["formatVersion"];
			if (version.integer(1, std::numeric_limits<int>::max()) > kFormatVersion)
				refuse("file.newerVersion", version.path, { QString::number(version.value.toInteger()), root["writtenBy"].value.toString() });
			// Older versions get their migration step (1->2, ...) here when version 2 arrives (04 section 4).

			Project loaded;
			loaded.root = root["root"].uuid();
			const Node definitions = root["definitions"];
			for (qsizetype k = 0; k < definitions.size(); ++k)
				if (!loaded.addDefinition(readDefinition(definitions[k])))
					refuse("file.invalid", definitions[k]["id"].path);
			project = std::move(loaded);
			return true;
		}
		catch (const Refused& refused)
		{
			error = refused.diagnostic;
			return false;
		}
	}

	QByteArray writeProject(const Project& project)
	{
		CS_FILE_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		const LibraryInfo::Version& version = LibraryInfo::version;
		QJsonObject root;
		root["format"] = kFormatName;
		root["formatVersion"] = kFormatVersion;
		root["writtenBy"] = QStringLiteral("%1.%2.%3").arg(version.major).arg(version.minor).arg(version.patch);
		root["root"] = uuidText(project.root);
		QJsonArray definitions;
		for (const auto& entry : project.definitions())	// std::map: sorted by id
			definitions.append(writeDefinition(entry.second));
		root["definitions"] = definitions;
		return QJsonDocument(root).toJson(QJsonDocument::Indented);
	}

	bool loadProject(const QString& path, Project& project, Diagnostic& error)
	{
		CS_FILE_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
		{
			error = fileError("file.readFailed", { path, file.errorString() });
			return false;
		}
		return readProject(file.readAll(), project, error);
	}

	bool saveProject(const QString& path, const Project& project, Diagnostic& error)
	{
		CS_FILE_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		QSaveFile file(path);
		if (file.open(QIODevice::WriteOnly))
		{
			file.write(writeProject(project));
			// One backup generation, taken before the rename. On failure the old file stays untouched.
			const QString backup = path + QStringLiteral(".bak");
			if (QFile::exists(path) && ((QFile::exists(backup) && !QFile::remove(backup)) || !QFile::copy(path, backup)))
			{
				error = fileError("file.backupFailed", { backup });
				return false;
			}
			if (file.commit())
				return true;
		}
		error = fileError("file.writeFailed", { path, file.errorString() });
		return false;
	}
}

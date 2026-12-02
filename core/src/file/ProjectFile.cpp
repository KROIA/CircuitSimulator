// @file ProjectFile.cpp
// @brief JSON layout of 04-file-format section 2 for everything the model holds today.
//
// Placeholders (04 section 5): a behaviour is kept as its key and an instance keeps the id of a missing
// definition, so both survive load and save unchanged. A definition of an unknown kind (T-061) is kept as its raw JSON
// object; only its id is read, and the writer writes the object back as it was.
// Unknown content (T-022): the reader notes every key it looks at; the other keys of each object it reads into a model
// item are kept in that item's `extra` and merged back by the writer (known keys win), so a file of a newer version or
// with plug-in data survives load and save, symbol bounds, rule states, conditions and transitions included (T-061).
// Objects that are maps (names, parameter values, actions, terminals, symbols by standard) have no
// unknown keys.
// The UI metadata of T-034 (label, unit, min, max, choices, category, categoryName, description) is optional when
// read, so files written before it still load; the writer always writes it (min and max only when set).
// Symbols and instance text placements (T-035) are optional when read and written only when present, so files
// without them keep their bytes. Unknown shape and rule types are kept as raw JSON.
// Project id, properties and settings (T-039) are optional when read. The id is written when set; a property only when
// not empty and a setting only when not at its default, and the `properties` and `settings` objects only when they
// have a key, so files without them keep their bytes. The reader keeps a missing id null; loadProject assigns one.
// Block interface (T-063): a pin's `domain` (written only when not electrical) and `busType` (only when set), a block's
// `appearance` (only when not empty; each key only when set) and a definition's `resources` (only when there are any,
// sorted by id, data as base64) are optional when read, so files without them keep their bytes. A resource above the I6
// caps refuses the file with file.tooLarge.
// Logic signal types (T-196, D-065 Q2/Q15, still version 2): a pin's `signalType` is optional when read (bit by default;
// an empty text is file.invalid) and written only on a logic pin whose type is not bit, so files without logic pins keep
// their bytes; a locked block's readable `ports` list carries it the same way. A Port's signal type is its parameter.
// Definition identity (T-069): `revision` (written only when not 1), `changeNotes` (only when there are any, sorted by
// revision) and `origin` (only when not empty; each key only when set) are optional when read, and so is a sheet's
// `kind` (written only for a kind other than schematic). A sheet of an unknown kind is kept as its raw JSON object (id
// and name read) and written back unchanged.
// Parameters (T-071): an instance value or a parameter default may be a formula, written { "formula": "<text>" } (the
// text without '='; kept as written, not parsed on read). A declaration's `type` is written only when set and
// `tunable` only when true. Choice values and symbol conditions stay literals; a formula there is file.unsupported.
// Bus types (T-079): the top-level `busTypes` (only when there are any, sorted by id; members in order, a member's
// `domain` only when not electrical) is optional when read, so files without it keep their bytes. A duplicate id, an
// empty name or member name, or a member name twice in one bus type refuses the file with file.invalid.
// Locked blocks (T-085, 04 section 8): `locked` is written only when true. A locked block's body (`nextId`, `devices`,
// `sheets`) is written as `protected`: the compact JSON of that object, qCompress'd (level 9) and base64-encoded, so the
// same block gives the same bytes. Next to it a readable `ports` list (id, name, domain and bus type as pinsOf() derives
// them; not read back). Interface keys (id, kind, name, texts, category, symbols, resources, identity, parameters,
// actions, appearance) stay in clear, and so do unknown keys (those of the body join the definition's). A `protected`
// on a part, beside a body key, or that does not decode to an object is file.invalid; one that declares more than
// kMaxProtectedBytes is file.tooLarge.
// Format version 2 (T-095, D-045 Q10): an older file is migrated step by step on its JSON before it is parsed (1->2
// moves settings.tagPrefixSign to settings.tags.prefixSign); readProject reports the version it migrated from. The
// documentation keys of version 2 are optional when read and written only when not at their default: a sheet's
// `format` (not `none`), `function`, `location`, `fields`; a device's `function`, `location` and `article`
// (manufacturer, orderNumber, description, contacts {no, nc, main}); the title-block properties and `fields`; the
// settings `tags` {prefixSign, aspects}, `defaultSheetFormat` (not A3-landscape) and `erc` {code: severity}. A wrong
// JSON type is file.invalid, an unknown sheet format, aspects mode or severity file.unsupported.
// Sheet content (T-099, additive in version 2): a sheet's `labels` (sorted by id; {id, kind net|pageReference|potential,
// name, x, y, rotation only when not 0}) and `graphics` (in drawing order; each a symbol shape object with its `id`) are
// optional when read and written only when not empty. A label of an unknown kind and a graphic of an unknown shape type
// are kept as raw JSON. The shape type `image` {points (2 corners), resource} takes no style keys; its resource is not
// looked up on read (a dangling one is kept). An empty label name or a rotation other than 0/90/180/270 is file.invalid.
// Wire segments (T-129, no format change): wires are written as segments; a reader accepts polylines. After the
// definitions are read, every schematic sheet of every definition (library, read-only and locked ones included) is
// brought into segment form (normalizeWires, model/Wires.h), so the file reads as it will be written and a project
// loads unmodified.
// Contact variants (T-162, D-058, additive in version 2): a part's `variantOf` (the base part's id) is optional when read
// and written only when set; a value that is no UUID is file.invalid.
// Analog actions (T-180, D-060 Q11, additive in version 2): an action's `type` (written only when `analog`), `min`, `max`,
// `step` (each only when set) and `unit` (only when not empty); a key source's `keyDown` (only when set: the key that
// lowers an analog action, `key` raises it); an instance's `analog` {action: starting value} (only when there is one).
// An analog action's sources keep the kinds mouse (the wheel) and key (a key pair), so a reader before T-180 loads the
// file and keeps the new keys as unknown keys.
// Saved Scope (T-174, additive in version 2): the top-level `scope` {traces: [{kind (only when not signal), path (only
// when not empty), device, instance, pin (each only when not 0), name (only when not empty)}], window (s, only when not
// 10; 0 = all)} is optional when read and written only when not at its default, so files without it keep their bytes.
// A trace without the ids its kind needs, or a negative window, is file.invalid; an unknown kind file.unsupported.
// The kind `measure` (I-043: a measured quantity, instance and name like a signal) came after T-174 without a version
// step: no released version reads `scope` (0.4.0 keeps it as an unknown top-level key).
// A trace's `alias` (T-229, D-071: additive, no version step; only when not empty) is the lane's name in the Scope panel
// and its exports; a reader before it keeps it as an unknown key of the trace.
// The kind `net` (T-232, D-071: additive, no version step) is the net of a wire or label: `instance` holds its id, no
// pin, no name. A reader before it refuses the kind (file.unsupported).
// Contact lists (T-221, additive in version 2): an instance's `contacts` ["no", "nc", ...] (1 to kMaxContacts entries)
// lists the contacts of a pushbutton, switch or position switch in its one symbol; written only when the instance has a
// list of its own (the edit commands drop a list equal to the part's own contacts), so files without it keep their
// bytes. Another count is file.invalid, another text file.unsupported. A part that takes no list keeps it unused.
// Older readers keep it as an unknown key and show the part's own contacts.
// Gate inputs (T-234, D-073, additive in version 2): an instance's `inputs` (a whole number, kMinInputs to kMaxInputs)
// is the input count of an AND, OR, NAND or NOR gate; written only when not 0 (the edit commands store a count equal to
// the gate's own as 0), so files without it keep their bytes. Another value is file.invalid. A part that takes no input
// count keeps it unused. Older readers keep it as an unknown key and show the part's own inputs.
#include "file/ProjectFile.h"
#include "model/Keys.h"
#include "model/Wires.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <cmath>
#include <iterator>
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
		const std::pair<const char*, ParameterType> kParameterTypes[] = {
			{ "number", ParameterType::Number },
			{ "integer", ParameterType::Integer },
			{ "boolean", ParameterType::Boolean },
			{ "choice", ParameterType::Choice },
			{ "text", ParameterType::Text } };
		const std::pair<const char*, ActionSource::Kind> kSourceKinds[] = {
			{ "mouse", ActionSource::Kind::Mouse },
			{ "key", ActionSource::Kind::Key },
			{ "device", ActionSource::Kind::Device } };
		const std::pair<const char*, ActionType> kActionTypes[] = {
			{ "boolean", ActionType::Boolean },
			{ "analog", ActionType::Analog } };
		const std::pair<const char*, ActionSource::Mode> kModes[] = {
			{ "hold", ActionSource::Mode::Hold },
			{ "toggle", ActionSource::Mode::Toggle } };
		const std::pair<const char*, SymbolShape::Type> kShapeTypes[] = {
			{ "line", SymbolShape::Type::Line },
			{ "polyline", SymbolShape::Type::Polyline },
			{ "rect", SymbolShape::Type::Rect },
			{ "circle", SymbolShape::Type::Circle },
			{ "arc", SymbolShape::Type::Arc },
			{ "text", SymbolShape::Type::Text },
			{ "group", SymbolShape::Type::Group },
			{ "image", SymbolShape::Type::Image } };
		const std::pair<const char*, TextAnchor> kAnchors[] = {
			{ "center", TextAnchor::Center },
			{ "left", TextAnchor::Left },
			{ "right", TextAnchor::Right },
			{ "top", TextAnchor::Top },
			{ "bottom", TextAnchor::Bottom },
			{ "topLeft", TextAnchor::TopLeft },
			{ "topRight", TextAnchor::TopRight },
			{ "bottomLeft", TextAnchor::BottomLeft },
			{ "bottomRight", TextAnchor::BottomRight } };
		const std::pair<const char*, SymbolRule::Kind> kRuleKinds[] = {
			{ "state", SymbolRule::Kind::State },
			{ "proportional", SymbolRule::Kind::Proportional },
			{ "rate", SymbolRule::Kind::Rate } };
		const std::pair<const char*, SymbolRule::Target> kTargets[] = {
			{ "visible", SymbolRule::Target::Visible },
			{ "opacity", SymbolRule::Target::Opacity },
			{ "stroke", SymbolRule::Target::Stroke },
			{ "fill", SymbolRule::Target::Fill },
			{ "offset", SymbolRule::Target::Offset },
			{ "rotation", SymbolRule::Target::Rotation },
			{ "scale", SymbolRule::Target::Scale },
			{ "dashOffset", SymbolRule::Target::DashOffset },
			{ "glow", SymbolRule::Target::Glow },
			{ "text", SymbolRule::Target::Text } };
		const std::pair<const char*, SymbolCondition::Test> kTests[] = {
			{ "on", SymbolCondition::Test::On },
			{ "off", SymbolCondition::Test::Off },
			{ "==", SymbolCondition::Test::Equal },
			{ ">", SymbolCondition::Test::Greater },
			{ "<", SymbolCondition::Test::Less } };
		const std::pair<const char*, SymbolTransition::Easing> kEasings[] = {
			{ "linear", SymbolTransition::Easing::Linear },
			{ "easeInOut", SymbolTransition::Easing::EaseInOut } };
		const std::pair<const char*, PinSide> kSides[] = {
			{ "left", PinSide::Left },
			{ "right", PinSide::Right },
			{ "top", PinSide::Top },
			{ "bottom", PinSide::Bottom } };

		const std::pair<const char*, Label::Kind> kLabelKinds[] = {
			{ "net", Label::Kind::Net },
			{ "pageReference", Label::Kind::PageReference },
			{ "potential", Label::Kind::Potential } };

		const std::pair<const char*, TagAspects> kTagAspects[] = {
			{ "auto", TagAspects::Auto },
			{ "always", TagAspects::Always },
			{ "never", TagAspects::Never } };
		const std::pair<const char*, ErcSeverity> kSeverities[] = {
			{ "off", ErcSeverity::Off },
			{ "info", ErcSeverity::Info },
			{ "warning", ErcSeverity::Warning },
			{ "error", ErcSeverity::Error } };

		const std::pair<const char*, ScopeTrace::Kind> kTraceKinds[] = {
			{ "signal", ScopeTrace::Kind::Signal },
			{ "command", ScopeTrace::Kind::Command },
			{ "potential", ScopeTrace::Kind::Potential },
			{ "current", ScopeTrace::Kind::Current },
			{ "measure", ScopeTrace::Kind::Measure },
			{ "net", ScopeTrace::Kind::Net } };

		const QString kSchematic = QStringLiteral("schematic");

		// Largest body side and pin offset of a block appearance, in grid units.
		constexpr qint64 kMaxBlockSide = 10000;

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
		// `seen` collects the pointer of every key looked at, so the keys left over are the unknown ones (T-022).
		struct Node
		{
			QJsonValue value;
			QString path;
			QSet<QString>* seen = nullptr;

			Node operator[](const QString& key) const
			{
				Node child{ value.toObject().value(key), path + '/' + key, seen };
				seen->insert(child.path);
				return child;
			}
			Node operator[](qsizetype index) const { return { value.toArray().at(index), path + '/' + QString::number(index), seen }; }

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

		// The keys of an object node that no reader looked at (T-022). Call it after the node's known keys are read.
		QJsonObject extrasOf(const Node& node)
		{
			QJsonObject extra;
			const QJsonObject object = node.value.toObject();
			for (auto it = object.begin(); it != object.end(); ++it)
				if (!node.seen->contains(node.path + '/' + it.key()))
					extra.insert(it.key(), it.value());
			return extra;
		}

		// The item named `text`, nullopt when the name is unknown.
		template <typename E, std::size_t N>
		std::optional<E> find(const std::pair<const char*, E> (&names)[N], const QString& text)
		{
			for (const auto& [name, item] : names)
				if (text == QLatin1String(name))
					return item;
			return std::nullopt;
		}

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

		QString readOptionalString(const Node& node) { return node.present() ? node.string() : QString(); }

		// An object of texts (custom title-block fields): keys not empty, values strings.
		std::map<QString, QString> readTextMap(const Node& node)
		{
			std::map<QString, QString> map;
			if (!node.present())
				return map;
			const QJsonObject object = node.object();
			for (auto it = object.begin(); it != object.end(); ++it)
			{
				const Node item = node[it.key()];
				if (it.key().isEmpty())
					refuse("file.invalid", item.path);
				map[it.key()] = item.string();
			}
			return map;
		}

		// A sheet format name (D-045 Q3); a name the app does not know is file.unsupported.
		QString readSheetFormat(const Node& node)
		{
			const QString format = node.string();
			if (!isSheetFormat(format))
				refuse("file.unsupported", node.path);
			return format;
		}

		void readResourceData(const Node& item, Resource& resource);

		// A title block layout name (T-218); a name the app does not know is file.unsupported.
		TitleBlockStyle readTitleBlockStyle(const Node& node)
		{
			const std::optional<TitleBlockStyle> style = titleBlockStyleOf(node.string());
			if (!style)
				refuse("file.unsupported", node.path);
			return *style;
		}

		ProjectProperties readProperties(const Node& node)
		{
			ProjectProperties properties;
			if (!node.present())
				return properties;
			node.object();
			if (node["title"].present())
				properties.title = node["title"].string();
			if (node["author"].present())
				properties.author = node["author"].string();
			if (node["modified"].present())
			{
				// Any ISO 8601 date; kept as UTC in whole seconds, the form the writer uses.
				const QDateTime modified = QDateTime::fromString(node["modified"].string(), Qt::ISODate);
				if (!modified.isValid())
					refuse("file.invalid", node["modified"].path);
				properties.modified = modified.toUTC();
				properties.modified.setTime(QTime(properties.modified.time().hour(), properties.modified.time().minute(), properties.modified.time().second()));
			}
			properties.company = readOptionalString(node["company"]);
			properties.customer = readOptionalString(node["customer"]);
			properties.drawingNumber = readOptionalString(node["drawingNumber"]);
			properties.documentRevision = readOptionalString(node["documentRevision"]);
			properties.plant = readOptionalString(node["plant"]);
			properties.location = readOptionalString(node["location"]);
			properties.checkedBy = readOptionalString(node["checkedBy"]);
			properties.fields = readTextMap(node["fields"]);
			// T-218: the title block layout and the compact layout's fields.
			if (node["titleBlock"].present())
				properties.titleBlock = readTitleBlockStyle(node["titleBlock"]);
			if (node["headerStrip"].present())
				properties.headerStrip = node["headerStrip"].boolean();
			properties.address = readOptionalString(node["address"]);
			properties.plantSection = readOptionalString(node["plantSection"]);
			properties.project = readOptionalString(node["project"]);
			properties.topic = readOptionalString(node["topic"]);
			properties.subject = readOptionalString(node["subject"]);
			if (const Node revisions = node["revisions"]; revisions.present())
			{
				if (revisions.size() > ProjectProperties::kRevisionRows)
					refuse("file.invalid", revisions.path);
				for (qsizetype k = 0; k < revisions.size(); ++k)
				{
					const Node row = revisions[k];
					row.object();
					ProjectProperties::Revision& revision = properties.revisions[std::size_t(k)];
					revision.index = readOptionalString(row["index"]);
					revision.date = readOptionalString(row["date"]);
					revision.name = readOptionalString(row["name"]);
				}
			}
			if (const Node logo = node["logo"]; logo.present())
			{
				logo.object();
				readResourceData(logo, properties.logo);
				properties.logo.extra = extrasOf(logo);
			}
			properties.extra = extrasOf(node);
			return properties;
		}

		ProjectSettings readSettings(const Node& node)
		{
			ProjectSettings settings;
			if (!node.present())
				return settings;
			node.object();
			if (node["symbolStandard"].present())
			{
				settings.symbolStandard = node["symbolStandard"].string();
				if (settings.symbolStandard.isEmpty())
					refuse("file.invalid", node["symbolStandard"].path);
			}
			if (node["gridMm"].present())
			{
				settings.gridMm = node["gridMm"].number();
				if (!ProjectSettings::validGridMm(settings.gridMm))
					refuse("file.invalid", node["gridMm"].path);
			}
			if (node["simulationStepMs"].present())
			{
				settings.simulationStepMs = node["simulationStepMs"].number();
				if (!ProjectSettings::validSimulationStepMs(settings.simulationStepMs))
					refuse("file.invalid", node["simulationStepMs"].path);
			}
			if (const Node tags = node["tags"]; tags.present())
			{
				tags.object();
				if (tags["prefixSign"].present())
					settings.tags.prefixSign = tags["prefixSign"].boolean();
				if (tags["aspects"].present())
					settings.tags.aspects = tags["aspects"].oneOf(kTagAspects);
				settings.tags.extra = extrasOf(tags);
			}
			if (node["defaultSheetFormat"].present())
				settings.defaultSheetFormat = readSheetFormat(node["defaultSheetFormat"]);
			if (const Node erc = node["erc"]; erc.present())
			{
				const QJsonObject codes = erc.object();
				for (auto it = codes.begin(); it != codes.end(); ++it)
				{
					const Node item = erc[it.key()];
					if (it.key().isEmpty())
						refuse("file.invalid", item.path);
					settings.erc[it.key()] = item.oneOf(kSeverities);
				}
			}
			settings.extra = extrasOf(node);
			return settings;
		}

		// Bus types (T-079): ids unique, names and member names not empty, member names unique per bus type
		// (case-insensitive).
		std::vector<BusType> readBusTypes(const Node& node)
		{
			std::vector<BusType> busTypes;
			if (!node.present())
				return busTypes;
			QSet<QUuid> ids;
			for (qsizetype k = 0; k < node.size(); ++k)
			{
				const Node item = node[k];
				item.object();
				BusType bus;
				bus.id = item["id"].uuid();
				if (bus.id.isNull() || ids.contains(bus.id))
					refuse("file.invalid", item["id"].path);
				ids.insert(bus.id);
				bus.name = item["name"].string();
				if (bus.name.trimmed().isEmpty())
					refuse("file.invalid", item["name"].path);
				const Node members = item["members"];
				QSet<QString> names;
				for (qsizetype m = 0; m < members.size(); ++m)
				{
					const Node entry = members[m];
					entry.object();
					BusMember member;
					member.name = entry["name"].string();
					if (member.name.trimmed().isEmpty() || names.contains(member.name.toCaseFolded()))
						refuse("file.invalid", entry["name"].path);
					names.insert(member.name.toCaseFolded());
					if (entry["domain"].present())
					{
						member.domain = entry["domain"].string();
						if (member.domain.isEmpty())
							refuse("file.invalid", entry["domain"].path);
					}
					member.extra = extrasOf(entry);
					bus.members.push_back(member);
				}
				bus.extra = extrasOf(item);
				busTypes.push_back(bus);
			}
			return busTypes;
		}

		// The embedded scenario tests (T-203, optional key `tests`): objects with a non-empty `name` (unique,
		// case-insensitive) and the `code` text; unknown keys kept. Any other shape is file.invalid.
		std::vector<ProjectTest> readTests(const Node& node)
		{
			std::vector<ProjectTest> tests;
			if (!node.present())
				return tests;
			QSet<QString> names;
			for (qsizetype k = 0; k < node.size(); ++k)
			{
				const Node item = node[k];
				item.object();
				ProjectTest test;
				test.name = item["name"].string();
				if (test.name.trimmed().isEmpty() || names.contains(test.name.toCaseFolded()))
					refuse("file.invalid", item["name"].path);
				names.insert(test.name.toCaseFolded());
				test.code = item["code"].string();
				test.extra = extrasOf(item);
				tests.push_back(test);
			}
			return tests;
		}

		// The saved Scope (T-174): `traces` (lanes by ids: kind signal (default) and measure need instance and name,
		// command device and name, potential and current instance and pin, net (T-232) instance (a wire or label id) only;
		// `path` the block instances) and `window` (s,
		// >= 0, 0 = all).
		// The ids are not looked up: a lane whose part is gone is kept and skipped by the Scope panel.
		ProjectScope readScope(const Node& node)
		{
			ProjectScope scope;
			if (!node.present())
				return scope;
			node.object();
			if (const Node traces = node["traces"]; traces.present())
			{
				for (qsizetype k = 0; k < traces.size(); ++k)
				{
					const Node item = traces[k];
					item.object();
					ScopeTrace trace;
					if (item["kind"].present())
						trace.kind = item["kind"].oneOf(kTraceKinds);
					if (const Node path = item["path"]; path.present())
						for (qsizetype p = 0; p < path.size(); ++p)
							trace.path.push_back(path[p].id());
					if (item["device"].present())
						trace.device = item["device"].id();
					if (item["instance"].present())
						trace.instance = item["instance"].id();
					if (item["pin"].present())
						trace.pin = item["pin"].id();
					trace.name = readOptionalString(item["name"]);
					trace.alias = readOptionalString(item["alias"]);
					const bool command = trace.kind == ScopeTrace::Kind::Command;
					const bool pin = trace.kind == ScopeTrace::Kind::Potential || trace.kind == ScopeTrace::Kind::Current;
					if (command ? trace.device == 0 : trace.instance == 0)
						refuse("file.invalid", item[command ? "device" : "instance"].path);
					if (trace.kind != ScopeTrace::Kind::Net && (pin ? trace.pin == 0 : trace.name.isEmpty()))
						refuse("file.invalid", item[pin ? "pin" : "name"].path);
					trace.extra = extrasOf(item);
					scope.traces.push_back(trace);
				}
			}
			if (node["window"].present())
			{
				scope.window = node["window"].number();
				if (!(scope.window >= 0) || !std::isfinite(scope.window))
					refuse("file.invalid", node["window"].path);
			}
			scope.extra = extrasOf(node);
			return scope;
		}

		LocalizedText readText(const Node& node)
		{
			LocalizedText text;
			for (const QString& language : node.object().keys())
				text[language] = node[language].string();
			return text;
		}

		// T-034 metadata: absent reads as empty.
		LocalizedText readOptionalText(const Node& node) { return node.present() ? readText(node) : LocalizedText(); }
		std::optional<double> readOptionalNumber(const Node& node) { return node.present() ? std::optional<double>(node.number()) : std::nullopt; }

		// A literal: choice values and symbol conditions take no formula.
		LiteralValue readLiteral(const Node& node)
		{
			if (node.value.isBool())
				return node.value.toBool();
			if (node.value.isDouble())
				return node.value.toDouble();
			if (node.value.isString())
				return node.value.toString();
			if (node.value.isObject() && node.value.toObject().contains("formula"))
				refuse("file.unsupported", node.path);
			refuse("file.invalid", node.path);
		}

		// A literal or { "formula": "<text>" } (T-071).
		ParameterValue readValue(const Node& node)
		{
			if (node.value.isObject())
				return Formula{ node["formula"].string() };
			return parameterValueOf(readLiteral(node));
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
				{
					source.key = item["key"].string();
					source.keyDown = readOptionalString(item["keyDown"]);
				}
				if (source.kind != ActionSource::Kind::Device)
					source.mode = item["mode"].oneOf(kModes);
				source.extra = extrasOf(item);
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

		// ---- read: symbols (T-035) ----

		// "x,y x,y ..." with decimals; refused unless the count is in [minCount, maxCount].
		std::vector<QPointF> readPointsF(const Node& node, std::size_t minCount, std::size_t maxCount)
		{
			std::vector<QPointF> points;
			for (const QString& pair : node.string().split(' ', Qt::SkipEmptyParts))
			{
				const QStringList xy = pair.split(',');
				bool okX = false;
				bool okY = false;
				const double x = xy.size() == 2 ? xy[0].toDouble(&okX) : 0.0;
				const double y = xy.size() == 2 ? xy[1].toDouble(&okY) : 0.0;
				if (!okX || !okY || !std::isfinite(x) || !std::isfinite(y))
					refuse("file.invalid", node.path);
				points.emplace_back(x, y);
			}
			if (points.size() < minCount || points.size() > maxCount)
				refuse("file.invalid", node.path);
			return points;
		}
		QPointF readPointF(const Node& node) { return readPointsF(node, 1, 1).front(); }

		// Optional number that must not be negative.
		double readSize(const Node& node, double fallback = 0.0)
		{
			const double value = node.present() ? node.number() : fallback;
			if (value < 0.0)
				refuse("file.invalid", node.path);
			return value;
		}

		// A theme token ("ink", "on"; empty = none); literal colours are refused.
		QString readToken(const Node& node)
		{
			static const QRegularExpression token(QStringLiteral("^([A-Za-z][A-Za-z0-9]*)?$"));
			const QString text = node.string();
			if (!token.match(text).hasMatch())
				refuse("file.invalid", node.path);
			return text;
		}

		bool isPointTarget(SymbolRule::Target target) { return target == SymbolRule::Target::Offset || target == SymbolRule::Target::Scale; }
		bool isNumberTarget(SymbolRule::Target target)
		{
			return target == SymbolRule::Target::Opacity || target == SymbolRule::Target::Rotation || target == SymbolRule::Target::DashOffset
				|| target == SymbolRule::Target::Glow;
		}

		// The value type follows the target: bool, number, theme token or "x,y".
		SymbolValue readSymbolValue(const Node& node, SymbolRule::Target target)
		{
			if (target == SymbolRule::Target::Visible)
				return node.boolean();
			if (isNumberTarget(target))
				return node.number();
			if (isPointTarget(target))
				return readPointF(node);
			return readToken(node);
		}

		std::optional<SymbolTransition> readTransition(const Node& node)
		{
			if (!node.present())
				return std::nullopt;
			SymbolTransition transition;
			transition.duration = readSize(node["duration"], -1.0);	// required
			if (node["leave"].present())
				transition.leave = readSize(node["leave"]);
			if (node["easing"].present())
				transition.easing = node["easing"].oneOf(kEasings);
			transition.extra = extrasOf(node);
			return transition;
		}

		SymbolCondition readCondition(const Node& node)
		{
			SymbolCondition condition;
			condition.signal = node["signal"].string();
			if (node["test"].present())
				condition.test = node["test"].oneOf(kTests);
			if (condition.test == SymbolCondition::Test::Equal)
				condition.value = readLiteral(node["value"]);
			else if (condition.test != SymbolCondition::Test::On && condition.test != SymbolCondition::Test::Off)
				condition.value = node["value"].number();
			condition.extra = extrasOf(node);
			return condition;
		}

		// A rule of an unknown kind or target is kept as raw JSON (04 section 5).
		SymbolRule readRule(const Node& node)
		{
			SymbolRule rule;
			const std::optional<SymbolRule::Kind> kind = find(kRuleKinds, node["kind"].string());
			const std::optional<SymbolRule::Target> target = kind ? find(kTargets, node["target"].string()) : std::nullopt;
			if (!kind || !target)
			{
				rule.kind = SymbolRule::Kind::Unknown;
				rule.raw = node.object();
				return rule;
			}
			rule.kind = *kind;
			rule.target = *target;
			// A value text (T-178) is proportional only; another kind on it is kept raw, as an older reader keeps the
			// whole rule.
			if (rule.target == SymbolRule::Target::Text && rule.kind != SymbolRule::Kind::Proportional)
			{
				rule.kind = SymbolRule::Kind::Unknown;
				rule.raw = node.object();
				return rule;
			}
			if (rule.target == SymbolRule::Target::Text)
			{
				rule.signal = node["signal"].string();
				rule.base = node["base"].present() ? node["base"].number() : 0.0;
				rule.factor = node["factor"].present() ? node["factor"].number() : 1.0;
				rule.format = node["format"].present() ? node["format"].string() : QStringLiteral("{value}");
			}
			else if (rule.kind == SymbolRule::Kind::State)
			{
				const Node states = node["states"];
				for (qsizetype k = 0; k < states.size(); ++k)
				{
					SymbolState state{ readCondition(states[k]["when"]), readSymbolValue(states[k]["value"], rule.target),
									   readTransition(states[k]["transition"]) };
					state.extra = extrasOf(states[k]);
					rule.states.push_back(state);
				}
			}
			else
			{
				// Only numbers and points can follow a signal.
				if (!isNumberTarget(rule.target) && !isPointTarget(rule.target))
					refuse("file.invalid", node["target"].path);
				rule.signal = node["signal"].string();
				if (rule.kind == SymbolRule::Kind::Proportional)
					rule.base = readSymbolValue(node["base"], rule.target);
				rule.factor = readSymbolValue(node["factor"], rule.target);
			}
			rule.transition = readTransition(node["transition"]);
			rule.extra = extrasOf(node);
			return rule;
		}

		// A shape of an unknown type is kept as raw JSON (04 section 5).
		SymbolShape readShape(const Node& node)
		{
			SymbolShape shape;
			const std::optional<SymbolShape::Type> type = find(kShapeTypes, node["type"].string());
			if (!type)
			{
				shape.type = SymbolShape::Type::Unknown;
				shape.raw = node.object();
				return shape;
			}
			shape.type = *type;
			switch (shape.type)
			{
			case SymbolShape::Type::Line:
				shape.points = readPointsF(node["points"], 2, 2);
				break;
			case SymbolShape::Type::Polyline:
				shape.points = readPointsF(node["points"], 2, std::numeric_limits<std::size_t>::max());
				shape.closed = node["closed"].present() && node["closed"].boolean();
				break;
			case SymbolShape::Type::Rect:
				shape.points = readPointsF(node["points"], 2, 2);
				shape.radius = readSize(node["radius"]);
				break;
			case SymbolShape::Type::Circle:
				shape.position = readPointF(node["center"]);
				shape.radius = readSize(node["radius"], -1.0);	// required
				break;
			case SymbolShape::Type::Arc:
				shape.position = readPointF(node["center"]);
				shape.radius = readSize(node["radius"], -1.0);
				shape.startAngle = node["start"].number();
				shape.sweepAngle = node["sweep"].number();
				break;
			case SymbolShape::Type::Text:
				shape.position = readPointF(node["at"]);
				shape.text = node["text"].string();
				if (node["anchor"].present())
					shape.anchor = node["anchor"].oneOf(kAnchors);
				shape.size = readSize(node["size"]);
				shape.bold = node["bold"].present() && node["bold"].boolean();
				shape.angle = node["angle"].present() ? node["angle"].number() : 0.0;
				break;
			case SymbolShape::Type::Group:
			{
				shape.pivot = readPointF(node["pivot"]);
				const Node shapes = node["shapes"];
				for (qsizetype k = 0; k < shapes.size(); ++k)
					shape.shapes.push_back(readShape(shapes[k]));
				break;
			}
			case SymbolShape::Type::Image:
				// T-099: the resource is not looked up here; a missing one is a dangling reference (04 section 5), kept.
				shape.points = readPointsF(node["points"], 2, 2);
				shape.resource = node["resource"].string();
				if (shape.resource.isEmpty())
					refuse("file.invalid", node["resource"].path);
				break;
			case SymbolShape::Type::Unknown:
				break;
			}
			if (shape.type != SymbolShape::Type::Group && shape.type != SymbolShape::Type::Image)
			{
				if (node["stroke"].present())
					shape.stroke = readToken(node["stroke"]);
				if (node["fill"].present())
					shape.fill = readToken(node["fill"]);
				shape.width = readSize(node["width"]);
				const Node dash = node["dash"];
				for (qsizetype k = 0; dash.present() && k < dash.size(); ++k)
					shape.dash.push_back(readSize(dash[k], -1.0));
			}
			const Node rules = node["rules"];
			for (qsizetype k = 0; rules.present() && k < rules.size(); ++k)
				shape.rules.push_back(readRule(rules[k]));
			shape.extra = extrasOf(node);
			return shape;
		}

		Symbol readSymbol(const Node& node)
		{
			Symbol symbol;
			const Node bounds = node["bounds"];
			symbol.bounds = QRectF(bounds["x"].number(), bounds["y"].number(), readSize(bounds["width"], -1.0), readSize(bounds["height"], -1.0));
			symbol.boundsExtra = extrasOf(bounds);
			const Node shapes = node["shapes"];
			for (qsizetype k = 0; k < shapes.size(); ++k)
				symbol.shapes.push_back(readShape(shapes[k]));
			const Node texts = node["texts"];
			for (qsizetype k = 0; k < texts.size(); ++k)
			{
				const Node item = texts[k];
				SymbolText text;
				text.key = item["key"].string();
				text.text = item["text"].string();
				text.position = readPointF(item["at"]);
				if (item["anchor"].present())
					text.anchor = item["anchor"].oneOf(kAnchors);
				text.size = readSize(item["size"]);
				text.extra = extrasOf(item);
				symbol.texts.push_back(text);
			}
			// T-220: where the contact mirror goes and whether it shows by default (optional; older files have none).
			if (const Node mirror = node["mirror"]; mirror.present())
			{
				SymbolMirror read;
				mirror.object();	// refuses anything but an object
				if (mirror["at"].present())
					read.at = readPointF(mirror["at"]);
				if (mirror["shown"].present())
					read.shown = mirror["shown"].boolean();
				read.extra = extrasOf(mirror);
				symbol.mirror = read;
			}
			symbol.extra = extrasOf(node);
			return symbol;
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
			const Node analog = node["analog"];
			for (const QString& key : analog.present() ? analog.object().keys() : QStringList())
				instance.analogValues[key] = analog[key].number();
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
			const Node texts = node["texts"];
			for (const QString& key : texts.present() ? texts.object().keys() : QStringList())
			{
				InstanceText& text = instance.texts[key];
				if (texts[key]["offset"].present())
					text.offset = readPointF(texts[key]["offset"]);
				text.hidden = texts[key]["hidden"].present() && texts[key]["hidden"].boolean();
				text.shown = texts[key]["shown"].present() && texts[key]["shown"].boolean();	// T-220
				text.extra = extrasOf(texts[key]);
			}
			// T-221: the contact list of a pushbutton or switch, "no" / "nc" per contact (optional).
			if (const Node contacts = node["contacts"]; contacts.present())
			{
				const qsizetype count = contacts.size();
				if (count < 1 || count > kMaxContacts)
					refuse("file.invalid", contacts.path);
				for (qsizetype k = 0; k < count; ++k)
				{
					const std::optional<bool> type = contactTypeOf(contacts[k].string());
					if (!type)
						refuse("file.unsupported", contacts[k].path);
					instance.contacts.push_back(*type);
				}
			}
			// T-234: the input count of a gate (optional).
			if (const Node inputs = node["inputs"]; inputs.present())
				instance.inputs = int(inputs.integer(kMinInputs, kMaxInputs));
			return instance;	// the caller reads id and device, then the extras
		}

		// ---- read: block interface (T-063) ----

		// Width and height in pixels from a PNG, GIF or JPEG header; nullopt for other data.
		std::optional<std::pair<qint64, qint64>> imagePixels(const QByteArray& data)
		{
			const auto byte = [&data](qsizetype at) { return at < data.size() ? qint64(uchar(data[at])) : qint64(0); };
			const auto big16 = [&byte](qsizetype at) { return (byte(at) << 8) | byte(at + 1); };
			const auto big32 = [&big16](qsizetype at) { return (big16(at) << 16) | big16(at + 2); };
			if (data.startsWith("\x89PNG\r\n\x1a\n") && data.size() >= 24)
				return std::make_pair(big32(16), big32(20));
			if ((data.startsWith("GIF87a") || data.startsWith("GIF89a")) && data.size() >= 10)
				return std::make_pair(byte(6) | (byte(7) << 8), byte(8) | (byte(9) << 8));
			if (data.startsWith("\xff\xd8"))
			{
				// Segments up to the first start-of-frame marker (C0 to CF without C4, C8 and CC).
				for (qsizetype at = 2; at + 9 < data.size() && byte(at) == 0xff;)
				{
					const qint64 marker = byte(at + 1);
					if (marker == 0xff)
					{
						++at;	// fill byte
						continue;
					}
					if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc)
						return std::make_pair(big16(at + 7), big16(at + 5));
					const qint64 length = big16(at + 2);
					if (length < 2)
						break;
					at += 2 + qsizetype(length);
				}
			}
			return std::nullopt;
		}

		// The `type` and base64 `data` of a resource (a definition's resources, the project's logo, T-218), within the
		// I6 caps.
		void readResourceData(const Node& item, Resource& resource)
		{
			resource.type = item["type"].string();
			const Node data = item["data"];
			const QByteArray encoded = data.string().toLatin1();
			if (encoded.size() / 4 * 3 > kMaxResourceBytes + 3)	// refused before decoding
				refuse("file.tooLarge", data.path, { QString::number(kMaxResourceBytes) });
			const QByteArray::FromBase64Result decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
			if (!decoded)
				refuse("file.invalid", data.path);
			resource.data = decoded.decoded;
			if (resource.data.size() > kMaxResourceBytes)
				refuse("file.tooLarge", data.path, { QString::number(kMaxResourceBytes) });
			const std::optional<std::pair<qint64, qint64>> pixels = imagePixels(resource.data);
			if (pixels && (pixels->first > kMaxImagePixels || pixels->second > kMaxImagePixels))
				refuse("file.tooLarge", data.path, { QString::number(kMaxImagePixels) });
		}

		std::vector<Resource> readResources(const Node& node)
		{
			std::vector<Resource> resources;
			for (qsizetype k = 0; node.present() && k < node.size(); ++k)
			{
				const Node item = node[k];
				Resource resource;
				resource.id = item["id"].string();
				if (resource.id.isEmpty()
					|| std::any_of(resources.begin(), resources.end(), [&resource](const Resource& other) { return other.id == resource.id; }))
					refuse("file.invalid", item["id"].path);
				readResourceData(item, resource);
				resource.extra = extrasOf(item);
				resources.push_back(resource);
			}
			return resources;
		}

		// A device (T-095): tag, aspects and article; every key but id and tag optional.
		Device readDevice(const Node& node)
		{
			Device device;
			device.tag = node["tag"].string();
			device.function = readOptionalString(node["function"]);
			device.location = readOptionalString(node["location"]);
			if (const Node article = node["article"]; article.present())
			{
				article.object();
				device.article.manufacturer = readOptionalString(article["manufacturer"]);
				device.article.orderNumber = readOptionalString(article["orderNumber"]);
				device.article.description = readOptionalString(article["description"]);
				if (const Node contacts = article["contacts"]; contacts.present())
				{
					contacts.object();
					DeviceContacts& counts = device.article.contacts;
					const std::pair<const char*, int*> keys[] = { { "no", &counts.no }, { "nc", &counts.nc }, { "main", &counts.main } };
					for (const auto& [key, count] : keys)
						if (contacts[QLatin1String(key)].present())
							*count = int(contacts[QLatin1String(key)].integer(0, DeviceContacts::maxCount));
					counts.extra = extrasOf(contacts);
				}
				device.article.extra = extrasOf(article);
			}
			device.extra = extrasOf(node);
			return device;
		}

		BlockAppearance readAppearance(const Node& node)
		{
			BlockAppearance appearance;
			if (!node.present())
				return appearance;
			node.object();
			appearance.size = QSize(node["width"].present() ? int(node["width"].integer(0, kMaxBlockSide)) : 0,
									node["height"].present() ? int(node["height"].integer(0, kMaxBlockSide)) : 0);
			appearance.title = readOptionalText(node["title"]);
			appearance.description = readOptionalText(node["description"]);
			appearance.image = readOptionalString(node["image"]);
			const Node pins = node["pins"];
			for (const QString& key : pins.present() ? pins.object().keys() : QStringList())
			{
				bool ok = false;
				const uint port = key.toUInt(&ok);
				if (!ok || port == 0 || QString::number(port) != key)
					refuse("file.invalid", pins.path + '/' + key);
				const Node item = pins[key];
				PinPlacement placement;
				placement.side = item["side"].oneOf(kSides);
				placement.offset = int(item["offset"].integer(0, kMaxBlockSide));
				placement.extra = extrasOf(item);
				appearance.pins[port] = placement;
			}
			appearance.extra = extrasOf(node);
			return appearance;
		}

		// ---- read: definition identity (T-069) ----

		int readRevision(const Node& node) { return int(node.integer(1, std::numeric_limits<int>::max())); }

		void readIdentity(const Node& node, Definition& definition)
		{
			if (node["revision"].present())
				definition.revision = readRevision(node["revision"]);
			const Node notes = node["changeNotes"];
			for (qsizetype k = 0; notes.present() && k < notes.size(); ++k)
			{
				const Node item = notes[k];
				ChangeNote note;
				note.revision = readRevision(item["revision"]);
				if (std::any_of(definition.changeNotes.begin(), definition.changeNotes.end(),
								[&note](const ChangeNote& other) { return other.revision == note.revision; }))
					refuse("file.invalid", item["revision"].path);
				note.text = readText(item["text"]);
				note.extra = extrasOf(item);
				definition.changeNotes.push_back(note);
			}
			const Node origin = node["origin"];
			if (origin.present())
			{
				origin.object();	// refuses anything but an object
				if (origin["library"].present())
					definition.origin.library = origin["library"].uuid();
				definition.origin.name = readOptionalString(origin["name"]);
				if (origin["revision"].present())
					definition.origin.revision = readRevision(origin["revision"]);
				definition.origin.extra = extrasOf(origin);
			}
		}

		// ---- read: protected body (T-085) ----

		// The body object of a protected block: base64 text of qCompress'd compact JSON. Refused when it is no such
		// text, declares more than kMaxProtectedBytes, or does not decode to a JSON object.
		QJsonObject readProtected(const Node& node)
		{
			const QByteArray encoded = node.string().toLatin1();
			const QByteArray::FromBase64Result decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
			if (!decoded || decoded.decoded.size() < 4)
				refuse("file.invalid", node.path);
			// qCompress puts the uncompressed size first (4 bytes, big-endian): refused before inflating.
			const QByteArray& data = decoded.decoded;
			const quint32 size = (quint32(quint8(data[0])) << 24) | (quint32(quint8(data[1])) << 16) | (quint32(quint8(data[2])) << 8)
								 | quint32(quint8(data[3]));
			if (size > quint32(kMaxProtectedBytes))
				refuse("file.tooLarge", node.path, { QString::number(kMaxProtectedBytes) });
			const QByteArray json = qUncompress(data);
			QJsonParseError error;
			const QJsonDocument document = QJsonDocument::fromJson(json, &error);
			if (json.isEmpty() || error.error != QJsonParseError::NoError || !document.isObject())
				refuse("file.invalid", node.path);
			return document.object();
		}

		// ---- read: sheet labels (T-099) ----

		// A label of an unknown kind is kept as raw JSON without its id (04 section 5); the caller reads the id.
		Label readLabel(const Node& node)
		{
			Label label;
			const std::optional<Label::Kind> kind = find(kLabelKinds, node["kind"].string());
			if (!kind)
			{
				label.kind = Label::Kind::Unknown;
				label.raw = node.object();
				label.raw.remove(QStringLiteral("id"));
				return label;
			}
			label.kind = *kind;
			label.name = node["name"].string();
			if (label.name.trimmed().isEmpty())
				refuse("file.invalid", node["name"].path);
			label.position = QPoint(node["x"].coordinate(), node["y"].coordinate());
			if (node["rotation"].present())
			{
				label.rotation = node["rotation"].coordinate();
				if (label.rotation % 90 != 0 || label.rotation < 0 || label.rotation > 270)
					refuse("file.invalid", node["rotation"].path);
			}
			label.extra = extrasOf(node);
			return label;
		}

		Definition readDefinition(const Node& node)
		{
			const std::optional<Definition::Kind> kind = find(kKinds, node["kind"].string());
			if (!kind)
			{
				Definition placeholder(Definition::Kind::Unknown, node["id"].uuid());
				placeholder.raw = node.object();
				return placeholder;
			}
			Definition definition(*kind, node["id"].uuid());
			definition.name = readText(node["name"]);
			definition.tagLetter = node["tagLetter"].string();
			definition.category = readOptionalString(node["category"]);
			definition.categoryName = readOptionalText(node["categoryName"]);
			definition.description = readOptionalText(node["description"]);
			const Node symbols = node["symbols"];
			for (const QString& standard : symbols.present() ? symbols.object().keys() : QStringList())
				definition.symbols[standard] = readSymbol(symbols[standard]);
			definition.resources = readResources(node["resources"]);
			readIdentity(node, definition);
			if (node["locked"].present())
				definition.locked = node["locked"].boolean();
			if (node["variantOf"].present())
				definition.variantOf = node["variantOf"].uuid();
			// A protected block (T-085): its body comes from the blob; the readable `ports` list is derived and not read.
			Node body = node;
			const Node blob = node["protected"];
			if (blob.present())
			{
				if (definition.kind() != Definition::Kind::Block)
					refuse("file.invalid", blob.path);
				for (const QString& key : { QStringLiteral("nextId"), QStringLiteral("devices"), QStringLiteral("sheets") })
					if (node[key].present())
						refuse("file.invalid", node[key].path);
				node["ports"];
				body = Node{ readProtected(blob), blob.path, node.seen };
			}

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
					decl.choices.push_back({ parameterValueOf(readLiteral(choices[c]["value"])), readOptionalText(choices[c]["label"]), extrasOf(choices[c]) });
				if (item["type"].present())
					decl.type = item["type"].oneOf(kParameterTypes);
				if (item["tunable"].present())
					decl.tunable = item["tunable"].boolean();
				decl.format = readOptionalString(item["format"]);
				decl.extra = extrasOf(item);
				definition.parameters.push_back(decl);
			}
			const Node actions = node["actions"];
			for (qsizetype k = 0; k < actions.size(); ++k)
			{
				const Node item = actions[k];
				ActionDecl decl{ item["key"].string(), readBinding(item["default"]), item["required"].boolean(),
								 item["exposure"].oneOf(kExposures), readOptionalText(item["label"]) };
				if (item["type"].present())
					decl.type = item["type"].oneOf(kActionTypes);
				decl.minimum = readOptionalNumber(item["min"]);
				decl.maximum = readOptionalNumber(item["max"]);
				decl.step = readOptionalNumber(item["step"]);
				decl.unit = readOptionalString(item["unit"]);
				decl.extra = extrasOf(item);
				definition.actions.push_back(decl);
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
					if (item["domain"].present())
					{
						pin.domain = item["domain"].string();
						if (pin.domain.isEmpty())
							refuse("file.invalid", item["domain"].path);
					}
					pin.busType = readOptionalString(item["busType"]);
					if (item["signalType"].present())
					{
						pin.signalType = item["signalType"].string();
						if (pin.signalType.isEmpty())
							refuse("file.invalid", item["signalType"].path);
					}
					const Id pinId = item["id"].id();
					pin.extra = extrasOf(item);
					require(definition.addPin(pin, pinId), item["id"]);
				}
			}
			else
			{
				definition.appearance = readAppearance(node["appearance"]);
				// Devices first: an instance may only be bound to a device of its block.
				const Node devices = body["devices"];
				for (qsizetype k = 0; k < devices.size(); ++k)
				{
					const Id deviceId = devices[k]["id"].id();
					require(definition.addDevice(readDevice(devices[k]), deviceId), devices[k]["id"]);
				}
				const Node sheets = body["sheets"];
				for (qsizetype s = 0; s < sheets.size(); ++s)
				{
					const Node sheet = sheets[s];
					const Id sheetId = sheet["id"].id();
					if (sheet["kind"].present() && sheet["kind"].string() != kSchematic)
					{
						// Unknown kind (A14): kept raw, only id and name read; it has no content.
						const QJsonValue name = sheet.value.toObject().value(QStringLiteral("name"));
						require(definition.addSheet(name.toString(), sheetId), sheet["id"]);
						Sheet* unknown = definition.sheet(sheetId);
						unknown->kind = Sheet::Kind::Unknown;
						unknown->raw = sheet.object();
						continue;
					}
					require(definition.addSheet(sheet["name"].string(), sheetId), sheet["id"]);
					Sheet* added = definition.sheet(sheetId);
					if (sheet["format"].present())
						added->format = readSheetFormat(sheet["format"]);
					added->function = readOptionalString(sheet["function"]);
					added->location = readOptionalString(sheet["location"]);
					added->fields = readTextMap(sheet["fields"]);
					if (sheet["titleBlock"].present())
						added->titleBlock = readTitleBlockStyle(sheet["titleBlock"]);
					added->circuit = readOptionalString(sheet["circuit"]);
					const Node instances = sheet["instances"];
					for (qsizetype k = 0; k < instances.size(); ++k)
					{
						const Node item = instances[k];
						const Id instanceId = item["id"].id();
						require(definition.addInstance(sheetId, readInstance(item), instanceId), item["id"]);
						const Id device = item["device"].id(0);
						if (device != 0 && !definition.setDevice(instanceId, device))
							refuse("file.invalid", item["device"].path);
						definition.instance(instanceId)->extra = extrasOf(item);
					}
					const Node wires = sheet["wires"];
					for (qsizetype k = 0; k < wires.size(); ++k)
					{
						Wire wire;
						wire.points = readPoints(wires[k]["points"]);
						const Id wireId = wires[k]["id"].id();
						wire.extra = extrasOf(wires[k]);
						require(definition.addWire(sheetId, wire, wireId), wires[k]["id"]);
					}
					const Node labels = sheet["labels"];
					for (qsizetype k = 0; labels.present() && k < labels.size(); ++k)
					{
						const Id labelId = labels[k]["id"].id();
						require(definition.addLabel(sheetId, readLabel(labels[k]), labelId), labels[k]["id"]);
					}
					const Node graphics = sheet["graphics"];
					for (qsizetype k = 0; graphics.present() && k < graphics.size(); ++k)
					{
						Graphic graphic;
						const Id graphicId = graphics[k]["id"].id();
						graphic.shape = readShape(graphics[k]);
						graphic.shape.raw.remove(QStringLiteral("id"));	// the id belongs to the graphic
						require(definition.addGraphic(sheetId, graphic, graphicId), graphics[k]["id"]);
					}
					definition.sheet(sheetId)->extra = extrasOf(sheet);
				}
			}
			definition.setNextId(body["nextId"].id());
			definition.extra = extrasOf(node);
			if (blob.present())	// unknown keys of the body join the definition's (and are written in clear)
			{
				const QJsonObject inner = extrasOf(body);
				for (auto it = inner.begin(); it != inner.end(); ++it)
					if (!definition.extra.contains(it.key()))
						definition.extra.insert(it.key(), it.value());
			}
			return definition;
		}

		// ---- migration (04 section 4) ----

		// 1 -> 2 (T-095, D-045 Q10): settings.tagPrefixSign becomes settings.tags.prefixSign; everything else of version 2
		// is new optional keys. A `tags` that is not an object is left alone (the reader refuses it).
		void migrate1to2(QJsonObject& root)
		{
			if (!root.value(QStringLiteral("settings")).isObject())
				return;
			QJsonObject settings = root.value(QStringLiteral("settings")).toObject();
			const QJsonValue tagsValue = settings.value(QStringLiteral("tags"));
			if (!settings.contains(QStringLiteral("tagPrefixSign")) || !(tagsValue.isUndefined() || tagsValue.isObject()))
				return;
			QJsonObject tags = tagsValue.toObject();
			const QJsonValue prefixSign = settings.take(QStringLiteral("tagPrefixSign"));
			if (!tags.contains(QStringLiteral("prefixSign")))
				tags.insert(QStringLiteral("prefixSign"), prefixSign);
			settings.insert(QStringLiteral("tags"), tags);
			root.insert(QStringLiteral("settings"), settings);
		}

		// Converts the JSON of format version `from` step by step to kFormatVersion, before it is parsed.
		void migrate(QJsonObject& root, int from)
		{
			using Step = void (*)(QJsonObject&);
			static constexpr Step steps[] = { migrate1to2 };	// steps[k] converts version k + 1 to k + 2
			static_assert(std::size(steps) == kFormatVersion - 1, "one migration step per format version");
			for (int version = from; version < kFormatVersion; ++version)
				steps[version - 1](root);
			root.insert(QStringLiteral("formatVersion"), kFormatVersion);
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

		// Adds the unknown keys of a model item (T-022); a key the writer wrote already wins.
		QJsonObject withExtras(QJsonObject object, const QJsonObject& extra)
		{
			for (auto it = extra.begin(); it != extra.end(); ++it)
				if (!object.contains(it.key()))
					object.insert(it.key(), it.value());
			return object;
		}

		QJsonObject writeText(const LocalizedText& text)
		{
			QJsonObject object;
			for (const auto& [language, value] : text)
				object[language] = value;
			return object;
		}

		QJsonValue writeValue(const LiteralValue& value)
		{
			return std::visit([](const auto& literal) { return QJsonValue(literal); }, value);
		}

		QJsonValue writeValue(const ParameterValue& value)
		{
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QJsonObject{ { "formula", formula->text } };
			return writeValue(*literalOf(value));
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
				if (source.kind == ActionSource::Kind::Key && !source.keyDown.isEmpty())
					object["keyDown"] = source.keyDown;
				if (source.kind != ActionSource::Kind::Device)
					object["mode"] = nameOf(kModes, source.mode);
				array.append(withExtras(object, source.extra));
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

		// ---- write: symbols (T-035). Optional attributes are written only when they differ from their default. ----

		// Shortest text that reads back to the same double, like Qt's JSON writer.
		QString numberText(double value) { return QString::number(value, 'g', QLocale::FloatingPointShortest); }

		QString writePointsF(const std::vector<QPointF>& points)
		{
			QStringList pairs;
			for (const QPointF& point : points)
				pairs.append(numberText(point.x()) + ',' + numberText(point.y()));
			return pairs.join(' ');
		}
		QString writePointF(const QPointF& point) { return writePointsF({ point }); }

		QJsonValue writeSymbolValue(const SymbolValue& value)
		{
			if (const QPointF* point = std::get_if<QPointF>(&value))
				return writePointF(*point);
			if (const QString* token = std::get_if<QString>(&value))
				return *token;
			if (const bool* flag = std::get_if<bool>(&value))
				return *flag;
			return std::get<double>(value);
		}

		QJsonObject writeTransition(const SymbolTransition& transition)
		{
			QJsonObject object{ { "duration", transition.duration } };
			if (transition.leave)
				object["leave"] = *transition.leave;
			if (transition.easing != SymbolTransition::Easing::Linear)
				object["easing"] = nameOf(kEasings, transition.easing);
			return withExtras(object, transition.extra);
		}

		QJsonObject writeRule(const SymbolRule& rule)
		{
			if (rule.kind == SymbolRule::Kind::Unknown)
				return rule.raw;
			QJsonObject object{ { "kind", nameOf(kRuleKinds, rule.kind) }, { "target", nameOf(kTargets, rule.target) } };
			if (rule.kind == SymbolRule::Kind::State)
			{
				QJsonArray states;
				for (const SymbolState& state : rule.states)
				{
					QJsonObject when{ { "signal", state.when.signal } };
					if (state.when.test != SymbolCondition::Test::On)
						when["test"] = nameOf(kTests, state.when.test);
					if (state.when.test != SymbolCondition::Test::On && state.when.test != SymbolCondition::Test::Off)
						when["value"] = writeValue(state.when.value);
					QJsonObject item{ { "when", withExtras(when, state.when.extra) }, { "value", writeSymbolValue(state.value) } };
					if (state.transition)
						item["transition"] = writeTransition(*state.transition);
					states.append(withExtras(item, state.extra));
				}
				object["states"] = states;
			}
			else
			{
				object["signal"] = rule.signal;
				if (rule.kind == SymbolRule::Kind::Proportional)
					object["base"] = writeSymbolValue(rule.base);
				object["factor"] = writeSymbolValue(rule.factor);
				if (rule.target == SymbolRule::Target::Text)
					object["format"] = rule.format;
			}
			if (rule.transition)
				object["transition"] = writeTransition(*rule.transition);
			return withExtras(object, rule.extra);
		}

		QJsonObject writeShape(const SymbolShape& shape)
		{
			if (shape.type == SymbolShape::Type::Unknown)
				return shape.raw;
			QJsonObject object{ { "type", nameOf(kShapeTypes, shape.type) } };
			switch (shape.type)
			{
			case SymbolShape::Type::Line:
				object["points"] = writePointsF(shape.points);
				break;
			case SymbolShape::Type::Polyline:
				object["points"] = writePointsF(shape.points);
				if (shape.closed)
					object["closed"] = true;
				break;
			case SymbolShape::Type::Rect:
				object["points"] = writePointsF(shape.points);
				if (shape.radius != 0.0)
					object["radius"] = shape.radius;
				break;
			case SymbolShape::Type::Circle:
				object["center"] = writePointF(shape.position);
				object["radius"] = shape.radius;
				break;
			case SymbolShape::Type::Arc:
				object["center"] = writePointF(shape.position);
				object["radius"] = shape.radius;
				object["start"] = shape.startAngle;
				object["sweep"] = shape.sweepAngle;
				break;
			case SymbolShape::Type::Text:
				object["at"] = writePointF(shape.position);
				object["text"] = shape.text;
				if (shape.anchor != TextAnchor::Center)
					object["anchor"] = nameOf(kAnchors, shape.anchor);
				if (shape.size != 0.0)
					object["size"] = shape.size;
				if (shape.bold)
					object["bold"] = true;
				if (shape.angle != 0.0)
					object["angle"] = shape.angle;
				break;
			case SymbolShape::Type::Group:
			{
				object["pivot"] = writePointF(shape.pivot);
				QJsonArray shapes;
				for (const SymbolShape& child : shape.shapes)
					shapes.append(writeShape(child));
				object["shapes"] = shapes;
				break;
			}
			case SymbolShape::Type::Image:
				object["points"] = writePointsF(shape.points);
				object["resource"] = shape.resource;
				break;
			case SymbolShape::Type::Unknown:
				break;
			}
			if (shape.type != SymbolShape::Type::Group && shape.type != SymbolShape::Type::Image)
			{
				if (shape.stroke != QLatin1String("ink"))
					object["stroke"] = shape.stroke;
				if (!shape.fill.isEmpty())
					object["fill"] = shape.fill;
				if (shape.width != 0.0)
					object["width"] = shape.width;
				if (!shape.dash.empty())
				{
					QJsonArray dash;
					for (double length : shape.dash)
						dash.append(length);
					object["dash"] = dash;
				}
			}
			if (!shape.rules.empty())
			{
				QJsonArray rules;
				for (const SymbolRule& rule : shape.rules)
					rules.append(writeRule(rule));
				object["rules"] = rules;
			}
			return withExtras(object, shape.extra);
		}

		QJsonObject writeSymbol(const Symbol& symbol)
		{
			QJsonArray shapes;
			for (const SymbolShape& shape : symbol.shapes)
				shapes.append(writeShape(shape));
			QJsonArray texts;
			for (const SymbolText& text : symbol.texts)
			{
				QJsonObject item{ { "key", text.key }, { "text", text.text }, { "at", writePointF(text.position) } };
				if (text.anchor != TextAnchor::Center)
					item["anchor"] = nameOf(kAnchors, text.anchor);
				if (text.size != 0.0)
					item["size"] = text.size;
				texts.append(withExtras(item, text.extra));
			}
			const QRectF& b = symbol.bounds;
			QJsonObject object = withExtras({ { "bounds", withExtras({ { "x", b.x() }, { "y", b.y() }, { "width", b.width() }, { "height", b.height() } }, symbol.boundsExtra) },
											  { "shapes", shapes },
											  { "texts", texts } },
											symbol.extra);
			if (symbol.mirror)	// T-220: only when set, so older files keep their bytes
			{
				QJsonObject mirror{ { "shown", symbol.mirror->shown } };
				if (symbol.mirror->at)
					mirror["at"] = writePointF(*symbol.mirror->at);
				object["mirror"] = withExtras(mirror, symbol.mirror->extra);
			}
			return object;
		}

		QJsonObject writeSymbols(const Symbols& symbols)
		{
			QJsonObject object;
			for (const auto& [standard, symbol] : symbols)
				object[standard] = writeSymbol(symbol);
			return object;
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
			if (!instance.analogValues.empty())	// absent in files without analog starting values (T-180)
			{
				QJsonObject analog;
				for (const auto& [key, value] : instance.analogValues)
					analog[key] = value;
				object["analog"] = analog;
			}
			QJsonObject terminals;
			for (const auto& [pin, designation] : instance.terminalOverrides())
				terminals[QString::number(pin)] = designation;
			object["terminals"] = terminals;
			if (!instance.texts.empty())	// absent in files without moved or hidden texts
			{
				QJsonObject texts;
				for (const auto& [key, text] : instance.texts)
				{
					QJsonObject item{ { "offset", writePointF(text.offset) }, { "hidden", text.hidden } };
					if (text.shown)	// T-220: only when set, so older files keep their bytes
						item["shown"] = true;
					texts[key] = withExtras(item, text.extra);
				}
				object["texts"] = texts;
			}
			if (!instance.contacts.empty())	// T-221: only an instance with its own contact list, so older files keep their bytes
			{
				QJsonArray contacts;
				for (const bool normallyOpen : instance.contacts)
					contacts.append(contactTypeName(normallyOpen));
				object["contacts"] = contacts;
			}
			if (instance.inputs != 0)	// T-234: only an instance with its own input count, so older files keep their bytes
				object["inputs"] = instance.inputs;
			return withExtras(object, instance.extra);
		}

		QJsonObject writeTextMap(const std::map<QString, QString>& map)
		{
			QJsonObject object;
			for (const auto& [key, text] : map)
				object[key] = text;
			return object;
		}

		// T-099: rotation only when not 0; an unknown kind as read, with its id.
		QJsonObject writeLabel(const Label& label)
		{
			if (label.kind == Label::Kind::Unknown)
			{
				QJsonObject object = label.raw;
				object["id"] = qint64(label.id());
				return object;
			}
			QJsonObject object{ { "id", qint64(label.id()) }, { "kind", nameOf(kLabelKinds, label.kind) }, { "name", label.name },
								{ "x", label.position.x() }, { "y", label.position.y() } };
			if (label.rotation != 0)
				object["rotation"] = label.rotation;
			return withExtras(object, label.extra);
		}

		// Every key but id and tag only when set (T-095).
		QJsonObject writeDevice(const Device& device)
		{
			QJsonObject object{ { "id", qint64(device.id()) }, { "tag", device.tag } };
			if (!device.function.isEmpty())
				object["function"] = device.function;
			if (!device.location.isEmpty())
				object["location"] = device.location;
			const DeviceArticle& article = device.article;
			if (!article.empty())
			{
				QJsonObject item;
				if (!article.manufacturer.isEmpty())
					item["manufacturer"] = article.manufacturer;
				if (!article.orderNumber.isEmpty())
					item["orderNumber"] = article.orderNumber;
				if (!article.description.isEmpty())
					item["description"] = article.description;
				if (!article.contacts.empty())
				{
					QJsonObject contacts;
					const std::pair<const char*, int> counts[] = { { "no", article.contacts.no }, { "nc", article.contacts.nc }, { "main", article.contacts.main } };
					for (const auto& [key, count] : counts)
						if (count != 0)
							contacts[QLatin1String(key)] = count;
					item["contacts"] = withExtras(contacts, article.contacts.extra);
				}
				object["article"] = withExtras(item, article.extra);
			}
			return withExtras(object, device.extra);
		}

		QJsonObject writeAppearance(const BlockAppearance& appearance)
		{
			QJsonObject object;
			if (appearance.size.width() > 0)
				object["width"] = appearance.size.width();
			if (appearance.size.height() > 0)
				object["height"] = appearance.size.height();
			if (!appearance.title.empty())
				object["title"] = writeText(appearance.title);
			if (!appearance.description.empty())
				object["description"] = writeText(appearance.description);
			if (!appearance.image.isEmpty())
				object["image"] = appearance.image;
			if (!appearance.pins.empty())
			{
				QJsonObject pins;
				for (const auto& [port, placement] : appearance.pins)
					pins[QString::number(port)] = withExtras({ { "side", nameOf(kSides, placement.side) }, { "offset", placement.offset } }, placement.extra);
				object["pins"] = pins;
			}
			return withExtras(object, appearance.extra);
		}

		// Sorted by id, so the bytes do not depend on the order they were added in.
		QJsonArray writeResources(const std::vector<Resource>& resources)
		{
			std::vector<const Resource*> sorted;
			for (const Resource& resource : resources)
				sorted.push_back(&resource);
			std::sort(sorted.begin(), sorted.end(), [](const Resource* a, const Resource* b) { return a->id < b->id; });
			QJsonArray array;
			for (const Resource* resource : sorted)
				array.append(withExtras({ { "id", resource->id }, { "type", resource->type }, { "data", QString::fromLatin1(resource->data.toBase64()) } },
										resource->extra));
			return array;
		}

		// T-069: each key only when not at its default, so files without them keep their bytes.
		void writeIdentity(const Definition& definition, QJsonObject& object)
		{
			if (definition.revision != 1)
				object["revision"] = definition.revision;
			if (!definition.changeNotes.empty())
			{
				std::vector<const ChangeNote*> sorted;
				for (const ChangeNote& note : definition.changeNotes)
					sorted.push_back(&note);
				std::sort(sorted.begin(), sorted.end(), [](const ChangeNote* a, const ChangeNote* b) { return a->revision < b->revision; });
				QJsonArray notes;
				for (const ChangeNote* note : sorted)
					notes.append(withExtras({ { "revision", note->revision }, { "text", writeText(note->text) } }, note->extra));
				object["changeNotes"] = notes;
			}
			const DefinitionOrigin& origin = definition.origin;
			if (!origin.empty())
			{
				QJsonObject item;
				if (!origin.library.isNull())
					item["library"] = uuidText(origin.library);
				if (!origin.name.isEmpty())
					item["name"] = origin.name;
				if (origin.revision > 0)
					item["revision"] = origin.revision;
				object["origin"] = withExtras(item, origin.extra);
			}
		}

		QJsonObject writeDefinition(const Project& project, const Definition& definition)
		{
			if (definition.kind() == Definition::Kind::Unknown)
				return definition.raw;
			QJsonObject object;
			object["id"] = uuidText(definition.id());
			object["kind"] = nameOf(kKinds, definition.kind());
			object["name"] = writeText(definition.name);
			object["nextId"] = qint64(definition.nextId());
			object["tagLetter"] = definition.tagLetter;
			object["category"] = definition.category;
			object["categoryName"] = writeText(definition.categoryName);
			object["description"] = writeText(definition.description);
			if (!definition.symbols.empty())	// absent in files without symbols
				object["symbols"] = writeSymbols(definition.symbols);
			if (!definition.resources.empty())	// absent in files without resources
				object["resources"] = writeResources(definition.resources);
			writeIdentity(definition, object);
			if (definition.locked)
				object["locked"] = true;
			if (!definition.variantOf.isNull())
				object["variantOf"] = uuidText(definition.variantOf);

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
					choices.append(withExtras({ { "value", writeValue(choice.value) }, { "label", writeText(choice.label) } }, choice.extra));
				parameter["choices"] = choices;
				if (decl.type)
					parameter["type"] = nameOf(kParameterTypes, *decl.type);
				if (decl.tunable)
					parameter["tunable"] = true;
				if (!decl.format.isEmpty())
					parameter["format"] = decl.format;
				parameters.append(withExtras(parameter, decl.extra));
			}
			object["parameters"] = parameters;
			QJsonArray actions;
			for (const ActionDecl& decl : definition.actions)
			{
				QJsonObject action{ { "key", decl.key }, { "default", writeBinding(decl.defaultBinding) },
									{ "required", decl.required }, { "exposure", nameOf(kExposures, decl.exposure) },
									{ "label", writeText(decl.label) } };
				if (decl.type != ActionType::Boolean)
					action["type"] = nameOf(kActionTypes, decl.type);
				if (decl.minimum)
					action["min"] = *decl.minimum;
				if (decl.maximum)
					action["max"] = *decl.maximum;
				if (decl.step)
					action["step"] = *decl.step;
				if (!decl.unit.isEmpty())
					action["unit"] = decl.unit;
				actions.append(withExtras(action, decl.extra));
			}
			object["actions"] = actions;

			if (definition.kind() == Definition::Kind::Part)
			{
				object["behaviour"] = definition.behaviour;
				object["drives"] = definition.drives;
				QJsonArray pins;
				for (const PinDecl* pin : sortedById(definition.pins()))
				{
					QJsonObject item{ { "id", qint64(pin->id()) }, { "name", pin->name }, { "x", pin->position.x() }, { "y", pin->position.y() },
									  { "designation", pin->designation } };
					if (pin->domain != Keys::kElectrical)
						item["domain"] = pin->domain;
					if (!pin->busType.isEmpty())
						item["busType"] = pin->busType;
					if (!signalTypeOf(*pin).isEmpty() && signalTypeOf(*pin) != Keys::kBit)
						item["signalType"] = pin->signalType;
					pins.append(withExtras(item, pin->extra));
				}
				object["pins"] = pins;
			}
			else
			{
				if (!definition.appearance.empty())	// absent in files without one
					object["appearance"] = writeAppearance(definition.appearance);
				QJsonArray devices;
				for (const Device* device : sortedById(definition.devices()))
					devices.append(writeDevice(*device));
				object["devices"] = devices;
				QJsonArray sheets;
				for (const Sheet* sheet : sortedById(definition.sheets()))
				{
					if (sheet->kind == Sheet::Kind::Unknown)
					{
						sheets.append(sheet->raw);
						continue;
					}
					QJsonArray instances;
					for (const Instance* instance : sortedById(sheet->instances()))
						instances.append(writeInstance(*instance));
					QJsonArray wires;
					for (const Wire* wire : sortedById(sheet->wires()))
						wires.append(withExtras({ { "id", qint64(wire->id()) }, { "points", writePoints(wire->points) } }, wire->extra));
					QJsonObject item{ { "id", qint64(sheet->id()) }, { "name", sheet->name }, { "instances", instances }, { "wires", wires } };
					if (!sheet->labels().empty())	// T-099: absent in files without labels
					{
						QJsonArray labels;
						for (const Label* label : sortedById(sheet->labels()))
							labels.append(writeLabel(*label));
						item["labels"] = labels;
					}
					if (!sheet->graphics().empty())	// in drawing order, not by id
					{
						QJsonArray graphics;
						for (const Graphic& graphic : sheet->graphics())
						{
							QJsonObject shape = writeShape(graphic.shape);
							shape["id"] = qint64(graphic.id());
							graphics.append(shape);
						}
						item["graphics"] = graphics;
					}
					if (sheet->format != Sheet().format)
						item["format"] = sheet->format;
					if (!sheet->function.isEmpty())
						item["function"] = sheet->function;
					if (!sheet->location.isEmpty())
						item["location"] = sheet->location;
					if (!sheet->fields.empty())
						item["fields"] = writeTextMap(sheet->fields);
					if (sheet->titleBlock)
						item["titleBlock"] = titleBlockStyleName(*sheet->titleBlock);
					if (!sheet->circuit.isEmpty())
						item["circuit"] = sheet->circuit;
					sheets.append(withExtras(item, sheet->extra));
				}
				object["sheets"] = sheets;
				if (definition.locked)
				{
					// T-085: the body as one blob; the ports stay readable (derived, not read back).
					QJsonObject body;
					for (const char* key : { "nextId", "devices", "sheets" })
						body.insert(QLatin1String(key), object.take(QLatin1String(key)));
					const QByteArray json = QJsonDocument(body).toJson(QJsonDocument::Compact);
					object["protected"] = QString::fromLatin1(qCompress(json, 9).toBase64());
					QJsonArray ports;
					for (const PinDecl& pin : pinsOf(project, definition))
					{
						QJsonObject item{ { "id", qint64(pin.id()) }, { "name", pin.name } };
						if (pin.domain != Keys::kElectrical)
							item["domain"] = pin.domain;
						if (!pin.busType.isEmpty())
							item["busType"] = pin.busType;
						if (!signalTypeOf(pin).isEmpty() && signalTypeOf(pin) != Keys::kBit)
							item["signalType"] = pin.signalType;
						ports.append(item);
					}
					object["ports"] = ports;
				}
			}
			return withExtras(object, definition.extra);
		}
	}

	bool readShapeJson(const QJsonObject& json, SymbolShape& shape, Diagnostic& error)
	{
		try
		{
			QSet<QString> seen;
			shape = readShape(Node{ json, QString(), &seen });
			return true;
		}
		catch (const Refused& refused)
		{
			error = refused.diagnostic;
			return false;
		}
	}

	QJsonObject writeShapeJson(const SymbolShape& shape)
	{
		return writeShape(shape);
	}

	bool readSymbolJson(const QJsonObject& json, Symbol& symbol, Diagnostic& error)
	{
		try
		{
			QSet<QString> seen;
			symbol = readSymbol(Node{ json, QString(), &seen });
			return true;
		}
		catch (const Refused& refused)
		{
			error = refused.diagnostic;
			return false;
		}
	}

	QJsonObject writeSymbolJson(const Symbol& symbol)
	{
		return writeSymbol(symbol);
	}

	bool readProject(const QByteArray& json, Project& project, Diagnostic& error, int* migratedFrom)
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
			QSet<QString> seen;
			QJsonObject object = document.object();
			Node root{ object, QString(), &seen };
			const Node format = root["format"];
			if (format.value.toString() != kFormatName)
				refuse("file.wrongFormat", format.path, { format.value.toString() });
			const Node version = root["formatVersion"];
			root["writtenBy"];	// information only; the writer writes its own
			const int found = int(version.integer(1, std::numeric_limits<int>::max()));
			if (found > kFormatVersion)
				refuse("file.newerVersion", version.path, { QString::number(version.value.toInteger()), root["writtenBy"].value.toString() });
			if (found < kFormatVersion)	// 04 section 4: step by step on the JSON, before it is parsed
			{
				migrate(object, found);
				root.value = object;
			}

			Project loaded;
			if (root["id"].present())
				loaded.id = root["id"].uuid();
			loaded.root = root["root"].uuid();
			loaded.properties = readProperties(root["properties"]);
			loaded.settings = readSettings(root["settings"]);
			loaded.busTypes = readBusTypes(root["busTypes"]);
			loaded.scope = readScope(root["scope"]);
			loaded.tests = readTests(root["tests"]);
			const Node definitions = root["definitions"];
			for (qsizetype k = 0; k < definitions.size(); ++k)
				if (!loaded.addDefinition(readDefinition(definitions[k])))
					refuse("file.invalid", definitions[k]["id"].path);
			std::vector<QUuid> ids;
			for (const auto& entry : loaded.definitions())
				ids.push_back(entry.first);
			for (const QUuid& id : ids)
				normalizeWires(loaded, *loaded.definition(id));
			loaded.extra = extrasOf(root);
			project = std::move(loaded);
			if (migratedFrom)
				*migratedFrom = found < kFormatVersion ? found : 0;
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
		if (!project.id.isNull())
			root["id"] = uuidText(project.id);
		root["root"] = uuidText(project.root);

		QJsonObject properties;
		if (!project.properties.title.isEmpty())
			properties["title"] = project.properties.title;
		if (!project.properties.author.isEmpty())
			properties["author"] = project.properties.author;
		if (project.properties.modified.isValid())
			properties["modified"] = project.properties.modified.toUTC().toString(Qt::ISODate);
		const std::pair<const char*, const QString*> texts[] = {
			{ "company", &project.properties.company }, { "customer", &project.properties.customer },
			{ "drawingNumber", &project.properties.drawingNumber }, { "documentRevision", &project.properties.documentRevision },
			{ "plant", &project.properties.plant }, { "location", &project.properties.location }, { "checkedBy", &project.properties.checkedBy } };
		for (const auto& [key, text] : texts)
			if (!text->isEmpty())
				properties[QLatin1String(key)] = *text;
		if (!project.properties.fields.empty())
			properties["fields"] = writeTextMap(project.properties.fields);
		// T-218: each key only when not at its default, so files without them keep their bytes.
		if (project.properties.titleBlock != ProjectProperties().titleBlock)
			properties["titleBlock"] = titleBlockStyleName(project.properties.titleBlock);
		if (project.properties.headerStrip)
			properties["headerStrip"] = true;
		const std::pair<const char*, const QString*> compactTexts[] = {
			{ "address", &project.properties.address }, { "plantSection", &project.properties.plantSection }, { "project", &project.properties.project },
			{ "topic", &project.properties.topic }, { "subject", &project.properties.subject } };
		for (const auto& [key, text] : compactTexts)
			if (!text->isEmpty())
				properties[QLatin1String(key)] = *text;
		int revisionRows = ProjectProperties::kRevisionRows;
		while (revisionRows > 0 && project.properties.revisions[std::size_t(revisionRows - 1)].empty())
			--revisionRows;
		if (revisionRows > 0)
		{
			QJsonArray revisions;
			for (int k = 0; k < revisionRows; ++k)
			{
				const ProjectProperties::Revision& revision = project.properties.revisions[std::size_t(k)];
				QJsonObject row;
				if (!revision.index.isEmpty())
					row["index"] = revision.index;
				if (!revision.date.isEmpty())
					row["date"] = revision.date;
				if (!revision.name.isEmpty())
					row["name"] = revision.name;
				revisions.append(row);
			}
			properties["revisions"] = revisions;
		}
		if (!project.properties.logo.data.isEmpty())
			properties["logo"] = withExtras({ { "type", project.properties.logo.type }, { "data", QString::fromLatin1(project.properties.logo.data.toBase64()) } },
											project.properties.logo.extra);
		properties = withExtras(properties, project.properties.extra);
		if (!properties.isEmpty())
			root["properties"] = properties;

		const ProjectSettings defaults;
		const ProjectSettings& set = project.settings;
		QJsonObject settings;
		if (set.symbolStandard != defaults.symbolStandard)
			settings["symbolStandard"] = set.symbolStandard;
		if (set.gridMm != defaults.gridMm)
			settings["gridMm"] = set.gridMm;
		if (set.simulationStepMs != defaults.simulationStepMs)
			settings["simulationStepMs"] = set.simulationStepMs;
		QJsonObject tags;
		if (set.tags.prefixSign != defaults.tags.prefixSign)
			tags["prefixSign"] = set.tags.prefixSign;
		if (set.tags.aspects != defaults.tags.aspects)
			tags["aspects"] = nameOf(kTagAspects, set.tags.aspects);
		tags = withExtras(tags, set.tags.extra);
		if (!tags.isEmpty())
			settings["tags"] = tags;
		if (set.defaultSheetFormat != defaults.defaultSheetFormat)
			settings["defaultSheetFormat"] = set.defaultSheetFormat;
		QJsonObject erc;
		for (const auto& [code, severity] : set.erc)
			erc[code] = nameOf(kSeverities, severity);
		if (!erc.isEmpty())
			settings["erc"] = erc;
		settings = withExtras(settings, set.extra);
		if (!settings.isEmpty())
			root["settings"] = settings;

		std::vector<const BusType*> buses;
		for (const BusType& bus : project.busTypes)
			buses.push_back(&bus);
		std::sort(buses.begin(), buses.end(), [](const BusType* a, const BusType* b) { return uuidText(a->id) < uuidText(b->id); });
		QJsonArray busTypes;
		for (const BusType* bus : buses)
		{
			QJsonArray members;
			for (const BusMember& member : bus->members)
			{
				QJsonObject item;
				item["name"] = member.name;
				if (member.domain != Keys::kElectrical)
					item["domain"] = member.domain;
				members.append(withExtras(item, member.extra));
			}
			QJsonObject item;
			item["id"] = uuidText(bus->id);
			item["name"] = bus->name;
			item["members"] = members;
			busTypes.append(withExtras(item, bus->extra));
		}
		if (!busTypes.isEmpty())
			root["busTypes"] = busTypes;

		QJsonObject scope;
		QJsonArray traces;
		for (const ScopeTrace& trace : project.scope.traces)
		{
			QJsonObject item;
			if (trace.kind != ScopeTrace::Kind::Signal)
				item["kind"] = nameOf(kTraceKinds, trace.kind);
			if (!trace.path.empty())
			{
				QJsonArray path;
				for (const Id id : trace.path)
					path.append(qint64(id));
				item["path"] = path;
			}
			if (trace.device != 0)
				item["device"] = qint64(trace.device);
			if (trace.instance != 0)
				item["instance"] = qint64(trace.instance);
			if (trace.pin != 0)
				item["pin"] = qint64(trace.pin);
			if (!trace.name.isEmpty())
				item["name"] = trace.name;
			if (!trace.alias.isEmpty())
				item["alias"] = trace.alias;
			traces.append(withExtras(item, trace.extra));
		}
		if (!traces.isEmpty())
			scope["traces"] = traces;
		if (project.scope.window != ProjectScope::defaultWindow)
			scope["window"] = project.scope.window;
		scope = withExtras(scope, project.scope.extra);
		if (!scope.isEmpty())
			root["scope"] = scope;

		std::vector<const ProjectTest*> sortedTests;
		for (const ProjectTest& test : project.tests)
			sortedTests.push_back(&test);
		std::sort(sortedTests.begin(), sortedTests.end(), [](const ProjectTest* a, const ProjectTest* b) { return a->name < b->name; });
		QJsonArray tests;
		for (const ProjectTest* test : sortedTests)
		{
			QJsonObject item;
			item["name"] = test->name;
			item["code"] = test->code;
			tests.append(withExtras(item, test->extra));
		}
		if (!tests.isEmpty())
			root["tests"] = tests;

		QJsonArray definitions;
		for (const auto& entry : project.definitions())	// std::map: sorted by id
			definitions.append(writeDefinition(project, entry.second));
		root["definitions"] = definitions;
		root = withExtras(root, project.extra);
		if (busTypes.isEmpty())	// a known key omitted at its default wins over an extra of that name
			root.remove(QStringLiteral("busTypes"));
		if (tests.isEmpty())
			root.remove(QStringLiteral("tests"));
		return QJsonDocument(root).toJson(QJsonDocument::Indented);
	}

	bool loadProject(const QString& path, Project& project, Diagnostic& error, int* migratedFrom)
	{
		CS_FILE_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
		{
			error = fileError("file.readFailed", { path, file.errorString() });
			return false;
		}
		if (!readProject(file.readAll(), project, error, migratedFrom))
			return false;
		if (project.id.isNull())	// a file without an id gets one; it stays once the project is saved
			project.id = QUuid::createUuid();
		return true;
	}

	QUuid libraryIdOf(const QString& path)
	{
		static const QUuid space(QStringLiteral("5d8e3b6a-2c41-4f7e-9a0d-6b1c4e8f2a73"));
		return QUuid::createUuidV5(space, QFileInfo(path).completeBaseName().toCaseFolded());
	}

	bool loadLibrary(const QString& path, Project& library, Diagnostic& error)
	{
		CS_FILE_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
		{
			error = fileError("file.readFailed", { path, file.errorString() });
			return false;
		}
		if (!readProject(file.readAll(), library, error))
			return false;
		if (library.id.isNull())
			library.id = libraryIdOf(path);
		if (library.properties.title.isEmpty())
			library.properties.title = QFileInfo(path).completeBaseName();
		return true;
	}

	QStringList standardLibraryPaths()
	{
		return { QStringLiteral(":/library/electrical-basics.csim"), QStringLiteral(":/library/logic-basics.csim") };
	}

	std::vector<Project> loadStandardLibraries()
	{
		std::vector<Project> libraries;
		for (const QString& path : standardLibraryPaths())
		{
			Project library;
			Diagnostic problem;
			if (loadLibrary(path, library, problem))
				libraries.push_back(std::move(library));
		}
		return libraries;
	}

	namespace
	{
		bool saveOnce(const QString& path, const QByteArray& bytes, Diagnostic& error, bool backup)
		{
			QSaveFile file(path);
			if (file.open(QIODevice::WriteOnly))
			{
				file.write(bytes);
				// One backup generation, taken before the rename. On failure the old file stays untouched.
				const QString backupPath = path + QStringLiteral(".bak");
				if (backup && QFile::exists(path) && ((QFile::exists(backupPath) && !QFile::remove(backupPath)) || !QFile::copy(path, backupPath)))
				{
					error = fileError("file.backupFailed", { backupPath });
					return false;
				}
				if (file.commit())
					return true;
			}
			error = fileError("file.writeFailed", { path, file.errorString() });
			return false;
		}
	}

	bool saveProject(const QString& path, const Project& project, Diagnostic& error, bool backup)
	{
		CS_FILE_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		// A virus scanner or the search indexer may hold the file or its backup open for a moment right after it was
		// written, so a save shortly after the last one can be refused (I-010). Such a save is tried again a few times;
		// a folder that does not exist fails at once.
		constexpr int kAttempts = 5;
		constexpr unsigned long kRetryStepMs = 40;
		const QByteArray bytes = writeProject(project);
		for (int attempt = 1;; ++attempt)
		{
			if (saveOnce(path, bytes, error, backup))
				return true;
			if (attempt == kAttempts || !QFileInfo(path).absoluteDir().exists())
				return false;
			QThread::msleep(kRetryStepMs * attempt);
		}
	}
}

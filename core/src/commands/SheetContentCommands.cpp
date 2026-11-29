// @file SheetContentCommands.cpp
// @brief edit.placeLabel, edit.renameLabel, edit.addGraphic, edit.setGraphic and edit.setGraphicOrder (T-099).
#include "SheetContentCommands.h"
#include "edit/SheetContentOperations.h"
#include "file/ProjectFile.h"
#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QJsonObject>
#include <QStringList>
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

		// Runs `change` in one transaction labelled with the command id; nullopt from `change` means it refused.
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
			CommandResult result;
			result.data = *data;
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}

		std::optional<QVariant> newId(Id id)
		{
			return id != 0 ? std::optional<QVariant>(qulonglong(id)) : std::nullopt;
		}

		std::optional<QVariant> done(bool ok)
		{
			return ok ? std::optional<QVariant>(QVariant()) : std::nullopt;
		}

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
		}

		Id sheetArgument(const CommandContext& context, const Args& args)
		{
			return args.contains(QStringLiteral("sheet")) ? Id(args.value(QStringLiteral("sheet")).toULongLong()) : context.sheet;
		}

		// The `shape` argument read as the file reads a shape; nullopt with `refused` set (edit.badShape) when it does not.
		// With the `image` argument an image shape may leave out its resource (it shows the embedded image, T-113); the file
		// wants one, so a stand-in is read and dropped again.
		std::optional<SymbolShape> shapeArgument(const Args& args, CommandResult& refused)
		{
			SymbolShape shape;
			Diagnostic error;
			QJsonObject json = QJsonObject::fromVariantMap(args.value(QStringLiteral("shape")).toMap());
			const bool embedded = args.contains(QStringLiteral("image")) && json.value(QStringLiteral("type")).toString() == QLatin1String("image")
				&& json.value(QStringLiteral("resource")).toString().isEmpty();
			if (embedded)
				json.insert(QStringLiteral("resource"), QStringLiteral("embedded"));
			if (!readShapeJson(json, shape, error))
			{
				refused = failure(Diagnostic::Source::Edit, QStringLiteral("edit.badShape"), { error.arguments.value(0) });
				return std::nullopt;
			}
			if (embedded)
				shape.resource.clear();
			return shape;
		}

		// The image file of the `image` argument as a resource without an id; nullopt with `refused` set when it cannot be
		// read, is too large or is no image (as block.setImage). No argument: an empty optional in `image`.
		bool imageArgument(const QString& command, const Args& args, std::optional<Resource>& image, CommandResult& refused)
		{
			if (!args.contains(QStringLiteral("image")))
				return true;
			const QString path = args.value(QStringLiteral("image")).toString();
			if (path.isEmpty())
			{
				refused = badArgument(command, QStringLiteral("image"));
				return false;
			}
			Resource resource;
			if (!readImageFile(path, resource, refused))
				return false;
			image = std::move(resource);
			return true;
		}
	}

	bool readImageFile(const QString& path, Resource& image, CommandResult& refused)
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
		{
			refused = failure(Diagnostic::Source::File, QStringLiteral("file.readFailed"), { path, file.errorString() });
			return false;
		}
		Resource resource;
		if (file.size() <= kMaxResourceBytes)	// refused before reading
			resource.data = file.readAll();
		if (file.size() > kMaxResourceBytes || resource.data.size() > kMaxResourceBytes)
		{
			refused = failure(Diagnostic::Source::File, QStringLiteral("file.tooLarge"), { path, QString::number(kMaxResourceBytes) });
			return false;
		}
		QBuffer buffer(&resource.data);
		QImageReader reader(&buffer);
		const QByteArray format = reader.format();
		const QSize pixels = reader.size();
		if (format.isEmpty() || !pixels.isValid())
		{
			refused = failure(Diagnostic::Source::File, QStringLiteral("file.notImage"), { path });
			return false;
		}
		if (pixels.width() > kMaxImagePixels || pixels.height() > kMaxImagePixels)
		{
			refused = failure(Diagnostic::Source::File, QStringLiteral("file.tooLarge"), { path, QString::number(kMaxImagePixels) });
			return false;
		}
		resource.type = QStringLiteral("image/") + QString::fromLatin1(format);
		image = std::move(resource);
		return true;
	}

	namespace
	{
		std::optional<Label::Kind> labelKind(const QString& text)
		{
			if (text == QLatin1String("net"))
				return Label::Kind::Net;
			if (text == QLatin1String("pageReference"))
				return Label::Kind::PageReference;
			if (text == QLatin1String("potential"))
				return Label::Kind::Potential;
			return std::nullopt;
		}

		std::optional<GraphicOrder> orderOf(const QString& text)
		{
			if (text == QLatin1String("front"))
				return GraphicOrder::Front;
			if (text == QLatin1String("back"))
				return GraphicOrder::Back;
			if (text == QLatin1String("forward"))
				return GraphicOrder::Forward;
			if (text == QLatin1String("backward"))
				return GraphicOrder::Backward;
			return std::nullopt;
		}

		// Ids of the `name` argument (numbers or `#17`), the selection when it is absent; nullopt for anything else.
		std::optional<std::vector<Id>> idsOf(const CommandContext& context, const Args& args, const QString& name)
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
				const QString text = item.toString().trimmed();
				bool ok = false;
				const Id number = text.startsWith(QLatin1Char('#')) ? Id(text.mid(1).toUInt(&ok)) : 0;
				if (!ok)
					return std::nullopt;
				ids.push_back(number);
			}
			return ids;
		}
	}

	void addSheetContentCommands(CommandRegistry& registry)
	{
		const ArgumentInfo sheet{ QStringLiteral("sheet"), Type::Id, false, QStringLiteral("sheet id; default: the current sheet") };
		const ArgumentInfo shape{ QStringLiteral("shape"), Type::Record, true,
								  QStringLiteral("one shape as in a symbol, in sheet grid units: {type: line|polyline|rect|circle|arc|text|group|image, ...}") };
		const ArgumentInfo image{ QStringLiteral("image"), Type::Text, false,
								  QStringLiteral("path of a PNG, JPEG, GIF, ... image to embed; image shapes without a resource show it") };

		registry.add({ QStringLiteral("edit.placeLabel"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Places a net label, page reference or potential; labels of the same name connect their nets across the block's sheets.")),
					   { { QStringLiteral("name"), Type::Text, true, QStringLiteral("net name, not empty") },
						 { QStringLiteral("kind"), Type::Text, false, QStringLiteral("net (default), pageReference or potential") },
						 { QStringLiteral("x"), Type::Number, false, QStringLiteral("default: the cursor") },
						 { QStringLiteral("y"), Type::Number, false, QStringLiteral("default: the cursor") },
						 { QStringLiteral("rotation"), Type::Number, false, QStringLiteral("0, 90, 180 or 270: where the text goes") }, sheet },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Place Label")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("edit.placeLabel");
						 const std::optional<Label::Kind> kind = labelKind(args.value(QStringLiteral("kind"), QStringLiteral("net")).toString());
						 if (!kind)
							 return badArgument(id, QStringLiteral("kind"));
						 Label label;
						 label.name = args.value(QStringLiteral("name")).toString();
						 label.kind = *kind;
						 label.position = QPoint(int(std::lround(args.value(QStringLiteral("x"), context.cursor.x()).toDouble())),
												 int(std::lround(args.value(QStringLiteral("y"), context.cursor.y()).toDouble())));
						 label.rotation = int(std::lround(args.value(QStringLiteral("rotation"), 0).toDouble()));
						 return commitEdit(context, id, [&](Transaction& t) {
							 return newId(placeLabel(t, context.block, sheetArgument(context, args), label));
						 });
					 });

		registry.add({ QStringLiteral("edit.renameLabel"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Renames a label: it leaves the nets of its old name and joins those of the new one.")),
					   { { QStringLiteral("label"), Type::Id, true, QStringLiteral("label id in the current block") },
						 { QStringLiteral("name"), Type::Text, true, QStringLiteral("new name, not empty") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Rename Label")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const Id label = Id(args.value(QStringLiteral("label")).toULongLong());
						 const QString name = args.value(QStringLiteral("name")).toString();
						 return commitEdit(context, QStringLiteral("edit.renameLabel"), [&](Transaction& t) {
							 return done(renameLabel(t, context.block, label, name));
						 });
					 });

		registry.add({ QStringLiteral("edit.addGraphic"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Draws a line, rectangle, circle, arc, text or image on the sheet; it has no electrical meaning.")),
					   { shape, image, sheet }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Add Graphic")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("edit.addGraphic");
						 CommandResult refused;
						 Graphic graphic;
						 std::optional<Resource> embedded;
						 const std::optional<SymbolShape> read = shapeArgument(args, refused);
						 if (!read || !imageArgument(id, args, embedded, refused))
							 return refused;
						 graphic.shape = *read;
						 return commitEdit(context, id, [&](Transaction& t) {
							 return newId(addGraphic(t, context.block, sheetArgument(context, args), graphic, embedded));
						 });
					 });

		registry.add({ QStringLiteral("edit.setGraphic"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces the drawing of a sheet graphic; an image nothing shows any more is removed.")),
					   { { QStringLiteral("graphic"), Type::Id, true, QStringLiteral("graphic id in the current block") }, shape, image },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Change Graphic")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("edit.setGraphic");
						 CommandResult refused;
						 std::optional<Resource> embedded;
						 const std::optional<SymbolShape> read = shapeArgument(args, refused);
						 if (!read || !imageArgument(id, args, embedded, refused))
							 return refused;
						 const Id graphic = Id(args.value(QStringLiteral("graphic")).toULongLong());
						 return commitEdit(context, id, [&](Transaction& t) {
							 return done(setGraphic(t, context.block, graphic, *read, embedded));
						 });
					 });

		registry.add({ QStringLiteral("edit.setGraphicOrder"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Brings sheet graphics to the front or sends them to the back, or one step forward or backward.")),
					   { { QStringLiteral("graphics"), Type::Elements, false, QStringLiteral("graphic ids of one sheet (17 or #17); default: the selection") },
						 { QStringLiteral("to"), Type::Text, true, QStringLiteral("front, back, forward or backward") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Graphic Order")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("edit.setGraphicOrder");
						 const std::optional<std::vector<Id>> graphics = idsOf(context, args, QStringLiteral("graphics"));
						 if (!graphics)
							 return badArgument(id, QStringLiteral("graphics"));
						 const std::optional<GraphicOrder> to = orderOf(args.value(QStringLiteral("to")).toString());
						 if (!to)
							 return badArgument(id, QStringLiteral("to"));
						 return commitEdit(context, id, [&](Transaction& t) {
							 return done(setGraphicOrder(t, context.block, *graphics, *to));
						 });
					 });
	}
}

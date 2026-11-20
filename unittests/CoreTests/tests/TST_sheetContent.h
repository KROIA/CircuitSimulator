// @file TST_sheetContent.h
// @brief Tests of labels and sheet graphics (T-099): same-name labels join nets across sheets, a rename splits them,
// a label point inside a wire is a T junction; the file keys round-trip; images name a resource that goes with the
// last graphic showing it; paste gives new ids and remaps resources; every edit undoes to the same bytes.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <QTemporaryDir>

namespace SheetContentTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	const QUuid kBlock("5c0e0000-0000-4000-8000-000000000099");

	inline Label label(const QString& name, const QPoint& position, Label::Kind kind = Label::Kind::Net)
	{
		Label made;
		made.name = name;
		made.kind = kind;
		made.position = position;
		return made;
	}

	inline Wire wire(const std::vector<QPoint>& points)
	{
		Wire made;
		made.points = points;
		return made;
	}

	inline SymbolShape rect(const QPointF& a, const QPointF& b)
	{
		SymbolShape shape;
		shape.type = SymbolShape::Type::Rect;
		shape.points = { a, b };
		return shape;
	}

	inline SymbolShape image(const QPointF& a, const QPointF& b, const QString& resource)
	{
		SymbolShape shape;
		shape.type = SymbolShape::Type::Image;
		shape.points = { a, b };
		shape.resource = resource;
		return shape;
	}

	inline Graphic graphicOf(const SymbolShape& shape)
	{
		Graphic made;
		made.shape = shape;
		return made;
	}

	inline QByteArray bytesOf(const ProjectSession& session)
	{
		return writeProject(session.context().project);
	}

	inline Resource png(const QByteArray& data, const QString& id = QString())
	{
		Resource resource;
		resource.id = id;
		resource.type = QStringLiteral("image/png");
		resource.data = data;
		return resource;
	}

	// A project whose root block has the sheets `sheets` (ids 1, 2, ...), nothing else.
	inline Project blockProject(int sheets)
	{
		Project project;
		project.root = kBlock;
		Definition block(Definition::Kind::Block, kBlock);
		block.name = { { "en", "Main" } };
		for (int k = 1; k <= sheets; ++k)
			block.addSheet(QStringLiteral("Sheet %1").arg(k));
		project.addDefinition(block);
		return project;
	}

	// The index of the net of `block` that holds wire `wire`; -1 when none does.
	inline int netOfWire(const Project& project, const Definition& block, Id wire)
	{
		const std::vector<Net> nets = block.nets(project);
		for (std::size_t k = 0; k < nets.size(); ++k)
			if (std::count(nets[k].wires.begin(), nets[k].wires.end(), wire))
				return int(k);
		return -1;
	}

	inline int netOfLabel(const Project& project, const Definition& block, Id label)
	{
		const std::vector<Net> nets = block.nets(project);
		for (std::size_t k = 0; k < nets.size(); ++k)
			if (std::count(nets[k].labels.begin(), nets[k].labels.end(), label))
				return int(k);
		return -1;
	}

	inline const Definition& currentBlock(const ProjectSession& session)
	{
		return *session.context().project.definition(session.context().block);
	}

	inline Id runForId(ProjectSession& session, const QString& command, const QVariantMap& args)
	{
		const CommandResult result = session.run(command, args);
		return result.ok ? Id(result.data.toULongLong()) : 0;
	}

	inline QVariantList pointList(const std::vector<QPoint>& points)
	{
		QVariantList list;
		for (const QPoint& p : points)
			list.append(QVariant(QVariantList{ p.x(), p.y() }));
		return list;
	}

	inline QVariantMap rectArgument(int x1, int y1, int x2, int y2)
	{
		return QVariantMap{ { "type", "rect" }, { "points", QStringLiteral("%1,%2 %3,%4").arg(x1).arg(y1).arg(x2).arg(y2) } };
	}
}

class TST_sheetContent : public UnitTest::Test
{
	TEST_CLASS(TST_sheetContent)
public:
	TST_sheetContent()
		: Test("TST_sheetContent")
	{
		ADD_TEST(TST_sheetContent::labelsJoinSheets);
		ADD_TEST(TST_sheetContent::wireToLabelTJunction);
		ADD_TEST(TST_sheetContent::renameSplitsNet);
		ADD_TEST(TST_sheetContent::undoIsByteIdentical);
		ADD_TEST(TST_sheetContent::goldenRoundTrip);
		ADD_TEST(TST_sheetContent::refusedFiles);
		ADD_TEST(TST_sheetContent::imageRefersToResource);
		ADD_TEST(TST_sheetContent::pasteRemapsIds);
		ADD_TEST(TST_sheetContent::moveCarriesLabelsAndGraphics);
		ADD_TEST(TST_sheetContent::graphicOrder);
		ADD_TEST(TST_sheetContent::commandRefusals);
		ADD_TEST(TST_sheetContent::commandEmbedsImage);
	}

private:
	// Two sheets, a wire on each with a net label "A" at its end: one net. A page reference and a potential of the same
	// name join too; another name and a label of an unknown kind do not.
	TEST_FUNCTION(labelsJoinSheets)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		Project project = blockProject(2);
		Definition& block = *project.definition(kBlock);
		const Id first = block.sheets()[0].id();
		const Id second = block.sheets()[1].id();
		const Id w1 = block.addWire(first, wire({ { 0, 0 }, { 10, 0 } }));
		const Id w2 = block.addWire(second, wire({ { 0, 0 }, { 0, 10 } }));
		const Id w3 = block.addWire(second, wire({ { 20, 0 }, { 30, 0 } }));
		const Id w4 = block.addWire(second, wire({ { 40, 0 }, { 50, 0 } }));
		const Id w5 = block.addWire(first, wire({ { 60, 0 }, { 70, 0 } }));
		const Id a1 = block.addLabel(first, label("A", { 10, 0 }));
		const Id a2 = block.addLabel(second, label(" A ", { 0, 10 }, Label::Kind::PageReference));	// trimmed
		const Id a3 = block.addLabel(second, label("A", { 20, 0 }, Label::Kind::Potential));
		const Id b = block.addLabel(second, label("a", { 40, 0 }));	// case-sensitive: another name
		Label unknown = label("A", { 60, 0 }, Label::Kind::Unknown);
		unknown.raw = QJsonObject{ { "kind", "busEntry" }, { "name", "A" }, { "x", 60 }, { "y", 0 } };
		const Id u = block.addLabel(first, unknown);
		TEST_ASSERT(w1 && w2 && w3 && w4 && w5 && a1 && a2 && a3 && b && u);

		const int net = netOfWire(project, block, w1);
		TEST_ASSERT(net >= 0);
		TEST_COMPARE(netOfWire(project, block, w2), net);
		TEST_COMPARE(netOfWire(project, block, w3), net);
		TEST_COMPARE(netOfLabel(project, block, a1), net);
		TEST_COMPARE(netOfLabel(project, block, a2), net);
		TEST_COMPARE(netOfLabel(project, block, a3), net);
		TEST_ASSERT(netOfWire(project, block, w4) != net);
		TEST_COMPARE(netOfLabel(project, block, b), netOfWire(project, block, w4));
		TEST_ASSERT(netOfWire(project, block, w5) != net);
		TEST_ASSERT(netOfLabel(project, block, u) != netOfWire(project, block, w5));	// connects nothing

		// The same point on two sheets is no connection without a label.
		Project plain = blockProject(2);
		Definition& two = *plain.definition(kBlock);
		const Id p1 = two.addWire(two.sheets()[0].id(), wire({ { 0, 0 }, { 10, 0 } }));
		const Id p2 = two.addWire(two.sheets()[1].id(), wire({ { 0, 0 }, { 10, 0 } }));
		TEST_ASSERT(netOfWire(plain, two, p1) != netOfWire(plain, two, p2));
	}

	// A label point inside a wire segment, on a corner and at a wire end connects there (rule 1, like a pin).
	TEST_FUNCTION(wireToLabelTJunction)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		Project project = blockProject(2);
		Definition& block = *project.definition(kBlock);
		const Id first = block.sheets()[0].id();
		const Id second = block.sheets()[1].id();
		const Id through = block.addWire(first, wire({ { 0, 0 }, { 10, 0 }, { 10, 10 } }));
		const Id tee = block.addLabel(first, label("N", { 5, 0 }));		// inside the first segment
		const Id corner = block.addLabel(first, label("M", { 10, 0 }));	// on the corner
		const Id end = block.addWire(second, wire({ { 0, 0 }, { 0, 4 } }));
		const Id there = block.addLabel(second, label("N", { 0, 4 }));
		const Id off = block.addWire(second, wire({ { 20, 0 }, { 20, 4 } }));
		const Id beside = block.addLabel(second, label("M", { 21, 2 }));	// beside the wire: not on it
		TEST_ASSERT(through && tee && corner && end && there && off && beside);

		const int net = netOfWire(project, block, through);
		TEST_COMPARE(netOfLabel(project, block, tee), net);
		TEST_COMPARE(netOfLabel(project, block, corner), net);
		TEST_COMPARE(netOfWire(project, block, end), net);
		TEST_COMPARE(netOfLabel(project, block, there), net);
		TEST_COMPARE(netOfLabel(project, block, beside), net);	// joined by the name M
		TEST_ASSERT(netOfWire(project, block, off) != net);
		// Placing a label splits no wire.
		TEST_COMPARE(block.wire(through)->points.size(), std::size_t(3));
	}

	// edit.placeLabel on two sheets joins their wires; edit.renameLabel splits them again; undo joins them back.
	TEST_FUNCTION(renameSplitsNet)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id sheet = session.context().sheet;
		const Id other = runForId(session, QStringLiteral("sheet.add"), {});
		TEST_ASSERT(other != 0);
		const Id w1 = runForId(session, QStringLiteral("edit.addWire"), { { "points", pointList({ { 80, 0 }, { 84, 0 } }) }, { "sheet", qulonglong(sheet) } });
		const Id w2 = runForId(session, QStringLiteral("edit.addWire"), { { "points", pointList({ { 10, 10 }, { 14, 10 } }) }, { "sheet", qulonglong(other) } });
		const Id l1 = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "X1" }, { "x", 84 }, { "y", 0 }, { "sheet", qulonglong(sheet) } });
		const Id l2 = runForId(session, QStringLiteral("edit.placeLabel"),
							   { { "name", "X1" }, { "kind", "pageReference" }, { "x", 14 }, { "y", 10 }, { "rotation", 180 }, { "sheet", qulonglong(other) } });
		TEST_ASSERT(w1 && w2 && l1 && l2);
		const Project& project = session.context().project;
		TEST_COMPARE(netOfWire(project, currentBlock(session), w1), netOfWire(project, currentBlock(session), w2));
		TEST_COMPARE(currentBlock(session).label(l2)->kind, Label::Kind::PageReference);
		TEST_COMPARE(currentBlock(session).label(l2)->rotation, 180);

		const QByteArray joined = bytesOf(session);
		TEST_ASSERT(session.run(QStringLiteral("edit.renameLabel"), { { "label", qulonglong(l2) }, { "name", "  X2 " } }).ok);
		TEST_COMPARE(currentBlock(session).label(l2)->name, QString("X2"));
		TEST_ASSERT(netOfWire(session.context().project, currentBlock(session), w1) != netOfWire(session.context().project, currentBlock(session), w2));
		TEST_COMPARE(session.undoStack().text(session.undoStack().count() - 1), QString("edit.renameLabel"));

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == joined);
		TEST_COMPARE(netOfWire(session.context().project, currentBlock(session), w1), netOfWire(session.context().project, currentBlock(session), w2));

		// An empty name is refused and changes nothing.
		const CommandResult empty = session.run(QStringLiteral("edit.renameLabel"), { { "label", qulonglong(l2) }, { "name", "   " } });
		TEST_ASSERT(!empty.ok);
		TEST_COMPARE(firstCode(empty), QString("edit.badLabelName"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.placeLabel"), { { "name", "" }, { "x", 1 }, { "y", 1 } })), QString("edit.badLabelName"));
		TEST_ASSERT(bytesOf(session) == joined);
	}

	// Every label and graphic edit is one undo step; undoing all of them gives the file bytes of each state back.
	TEST_FUNCTION(undoIsByteIdentical)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		std::vector<QByteArray> states{ bytesOf(session) };
		const auto step = [&](const QString& command, const QVariantMap& args) {
			const CommandResult result = session.run(command, args);
			states.push_back(bytesOf(session));
			return result;
		};
		const Id label = Id(step(QStringLiteral("edit.placeLabel"), { { "name", "L+" }, { "x", 90 }, { "y", 2 } }).data.toULongLong());
		const Id box = Id(step(QStringLiteral("edit.addGraphic"), { { "shape", rectArgument(90, 10, 100, 16) } }).data.toULongLong());
		const Id text = Id(step(QStringLiteral("edit.addGraphic"), { { "shape", QVariantMap{ { "type", "text" }, { "at", "95,13" }, { "text", "Panel" } } } })
							   .data.toULongLong());
		TEST_ASSERT(label && box && text);
		TEST_ASSERT(step(QStringLiteral("edit.setGraphic"), { { "graphic", qulonglong(box) }, { "shape", rectArgument(90, 10, 104, 18) } }).ok);
		TEST_ASSERT(step(QStringLiteral("edit.setGraphicOrder"), { { "graphics", QVariantList{ qulonglong(text) } }, { "to", "back" } }).ok);
		TEST_ASSERT(step(QStringLiteral("edit.renameLabel"), { { "label", qulonglong(label) }, { "name", "L-" } }).ok);
		TEST_ASSERT(step(QStringLiteral("edit.move"), { { "elements", QVariantList{ qulonglong(label), qulonglong(box), qulonglong(text) } }, { "dx", 2 }, { "dy", 4 } }).ok);
		TEST_ASSERT(step(QStringLiteral("edit.rotate"), { { "elements", QVariantList{ qulonglong(label), qulonglong(text) } } }).ok);
		TEST_ASSERT(step(QStringLiteral("edit.mirror"), { { "elements", QVariantList{ qulonglong(box) } } }).ok);
		TEST_ASSERT(step(QStringLiteral("edit.delete"), { { "element", QVariantList{ qulonglong(label), qulonglong(box) } } }).ok);
		for (std::size_t k = 1; k < states.size(); ++k)
			TEST_ASSERT_M(states[k] != states[k - 1], "every step changes the file");

		for (std::size_t k = states.size() - 1; k > 0; --k)
		{
			TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
			TEST_ASSERT_M(bytesOf(session) == states[k - 1], "undo of step " + std::to_string(k));
		}
		for (std::size_t k = 1; k < states.size(); ++k)
		{
			TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
			TEST_ASSERT_M(bytesOf(session) == states[k], "redo of step " + std::to_string(k));
		}
	}

	// The keys labels and graphics as 04 section 2i shows them; read and written again gives the same bytes. A label
	// of an unknown kind and a graphic of an unknown type stay as they were; unknown keys travel along.
	TEST_FUNCTION(goldenRoundTrip)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		Project project = blockProject(1);
		Definition& block = *project.definition(kBlock);
		const Id sheet = block.sheets()[0].id();
		block.resources.push_back(png("PNGDATA", "logo"));
		Label potential = label("PE", { 4, 2 }, Label::Kind::Potential);
		potential.rotation = 90;
		potential.extra = QJsonObject{ { "colour", "green" } };
		block.addLabel(sheet, label("K1:13", { 2, 2 }), 7);
		block.addLabel(sheet, label("X", { 0, 6 }, Label::Kind::PageReference), 3);
		block.addLabel(sheet, potential, 5);
		Label unknown;
		unknown.kind = Label::Kind::Unknown;
		unknown.raw = QJsonObject{ { "kind", "busEntry" }, { "bus", "B1" }, { "x", 1 }, { "y", 1 } };
		block.addLabel(sheet, unknown, 9);
		SymbolShape text;
		text.type = SymbolShape::Type::Text;
		text.position = QPointF(2.5, 1);
		text.text = QStringLiteral("Panel A");
		Graphic top;
		top.shape = image({ 10, 0 }, { 14, 3 }, QStringLiteral("logo"));
		Graphic middle;
		middle.shape = text;
		Graphic bottom;
		bottom.shape = rect({ 0, 0 }, { 20, 10 });
		Graphic future;
		future.shape.type = SymbolShape::Type::Unknown;
		future.shape.raw = QJsonObject{ { "type", "spline" }, { "knots", QJsonArray{ 1, 2, 3 } } };
		block.addGraphic(sheet, bottom, 12);	// drawing order 12, 4, 8, 11: not by id
		block.addGraphic(sheet, middle, 4);
		block.addGraphic(sheet, future, 8);
		block.addGraphic(sheet, top, 11);
		block.setNextId(20);

		const QByteArray written = writeProject(project);
		const QJsonObject file = QJsonDocument::fromJson(written).object();
		const QJsonObject sheetJson = file["definitions"].toArray()[0].toObject()["sheets"].toArray()[0].toObject();
		const QJsonArray expectedLabels = QJsonDocument::fromJson(R"([
			{ "id": 3, "kind": "pageReference", "name": "X", "x": 0, "y": 6 },
			{ "colour": "green", "id": 5, "kind": "potential", "name": "PE", "rotation": 90, "x": 4, "y": 2 },
			{ "id": 7, "kind": "net", "name": "K1:13", "x": 2, "y": 2 },
			{ "bus": "B1", "id": 9, "kind": "busEntry", "x": 1, "y": 1 }
		])").array();
		const QJsonArray expectedGraphics = QJsonDocument::fromJson(R"([
			{ "id": 12, "type": "rect", "points": "0,0 20,10" },
			{ "id": 4, "type": "text", "at": "2.5,1", "text": "Panel A" },
			{ "id": 8, "type": "spline", "knots": [1, 2, 3] },
			{ "id": 11, "type": "image", "points": "10,0 14,3", "resource": "logo" }
		])").array();
		TEST_ASSERT_M(sheetJson["labels"].toArray() == expectedLabels, QJsonDocument(sheetJson["labels"].toArray()).toJson().toStdString());
		TEST_ASSERT_M(sheetJson["graphics"].toArray() == expectedGraphics, QJsonDocument(sheetJson["graphics"].toArray()).toJson().toStdString());

		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, read, error), error.code.toStdString() + " " + error.arguments.join(' ').toStdString());
		TEST_ASSERT(writeProject(read) == written);
		const Definition& again = *read.definition(kBlock);
		// Labels come back sorted by id (the file's order), graphics in drawing order.
		for (const Label& original : block.sheets()[0].labels())
			TEST_ASSERT_M(again.label(original.id()) && *again.label(original.id()) == original, "label " + std::to_string(original.id()));
		TEST_ASSERT(again.sheets()[0].graphics() == block.sheets()[0].graphics());
		TEST_COMPARE(again.label(9)->kind, Label::Kind::Unknown);
		TEST_COMPARE(again.graphic(8)->shape.type, SymbolShape::Type::Unknown);
		TEST_COMPARE(again.sheets()[0].graphics()[3].shape.resource, QString("logo"));

		// A sheet without labels and graphics writes neither key (files of T-095 stay byte-identical).
		const QJsonObject empty = QJsonDocument::fromJson(writeProject(blockProject(1))).object();
		const QJsonObject emptySheet = empty["definitions"].toArray()[0].toObject()["sheets"].toArray()[0].toObject();
		TEST_ASSERT(!emptySheet.contains("labels") && !emptySheet.contains("graphics"));
	}

	// An empty label name, a rotation off the quarter turns, an image without a resource and a duplicate id are refused
	// with file.invalid at their JSON pointer. A resource the block lacks is kept (04 section 5).
	TEST_FUNCTION(refusedFiles)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		Project project = blockProject(1);
		Definition& block = *project.definition(kBlock);
		block.addLabel(block.sheets()[0].id(), label("A", { 0, 0 }));
		block.addGraphic(block.sheets()[0].id(), graphicOf(image({ 0, 0 }, { 2, 2 }, QStringLiteral("missing"))));
		const QByteArray valid = writeProject(project);
		Project read;
		Diagnostic error;
		TEST_ASSERT(readProject(valid, read, error));
		TEST_COMPARE(read.definition(kBlock)->sheets()[0].graphics()[0].shape.resource, QString("missing"));

		// The file with one key of the first label or graphic set to `value`: refused with file.invalid at `pointer`.
		const auto refused = [&](const char* list, const char* key, const QJsonValue& value, const QString& pointer) {
			QJsonObject file = QJsonDocument::fromJson(valid).object();
			QJsonArray definitions = file["definitions"].toArray();
			QJsonObject definition = definitions[0].toObject();
			QJsonArray sheets = definition["sheets"].toArray();
			QJsonObject sheetJson = sheets[0].toObject();
			QJsonArray items = sheetJson[list].toArray();
			QJsonObject item = items[0].toObject();
			item[key] = value;
			items[0] = item;
			sheetJson[list] = items;
			sheets[0] = sheetJson;
			definition["sheets"] = sheets;
			definitions[0] = definition;
			file["definitions"] = definitions;
			Project ignored;
			Diagnostic why;
			const bool ok = readProject(QJsonDocument(file).toJson(), ignored, why);
			return !ok && why.code == QLatin1String("file.invalid") && why.arguments.value(0) == pointer;
		};
		const QString sheet0 = QStringLiteral("/definitions/0/sheets/0");
		TEST_ASSERT(refused("labels", "name", QStringLiteral("  "), sheet0 + "/labels/0/name"));
		TEST_ASSERT(refused("labels", "rotation", 45, sheet0 + "/labels/0/rotation"));
		TEST_ASSERT(refused("labels", "id", 1, sheet0 + "/labels/0/id"));	// the sheet's id
		TEST_ASSERT(refused("graphics", "resource", QString(), sheet0 + "/graphics/0/resource"));
	}

	// An image graphic shows a resource of the block: embedded with the graphic (image<n>), shared by a second one,
	// and gone with the last graphic that shows it. A resource the block lacks is refused.
	TEST_FUNCTION(imageRefersToResource)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		Project project = blockProject(1);
		const Id sheet = project.definition(kBlock)->sheets()[0].id();
		Id first = 0;
		Id second = 0;
		{
			Transaction t(project, QStringLiteral("test"));
			first = addGraphic(t, kBlock, sheet, graphicOf(image({ 0, 0 }, { 4, 4 }, QString())), png("ONE"));
			TEST_ASSERT(first != 0);
			second = addGraphic(t, kBlock, sheet, graphicOf(image({ 6, 0 }, { 8, 2 }, QStringLiteral("image1"))));
			TEST_ASSERT(second != 0);
			TEST_COMPARE(addGraphic(t, kBlock, sheet, graphicOf(image({ 0, 0 }, { 1, 1 }, QStringLiteral("nope")))), Id(0));
			TEST_COMPARE(t.refusal()->code, QString("edit.unknownResource"));
			TEST_COMPARE(addGraphic(t, kBlock, sheet, graphicOf(image({ 0, 0 }, { 1, 1 }, QString())), png("TWO", "image1")), Id(0));
			TEST_COMPARE(t.refusal()->code, QString("edit.resourceIdTaken"));
			TEST_ASSERT(t.commit().errors.empty());
		}
		const Definition& block = *project.definition(kBlock);
		TEST_COMPARE(block.resources.size(), std::size_t(1));
		TEST_COMPARE(block.resources[0].id, QString("image1"));
		TEST_COMPARE(block.graphic(first)->shape.resource, QString("image1"));
		TEST_ASSERT(usesResource(block, QStringLiteral("image1")));

		{
			Transaction t(project, QStringLiteral("test"));
			TEST_ASSERT(deleteElement(t, kBlock, first));
			TEST_ASSERT(t.commit().errors.empty());
		}
		TEST_COMPARE(project.definition(kBlock)->resources.size(), std::size_t(1));	// the second still shows it
		{
			Transaction t(project, QStringLiteral("test"));
			TEST_ASSERT(setGraphic(t, kBlock, second, rect({ 0, 0 }, { 2, 2 })));
			TEST_ASSERT(t.commit().errors.empty());
		}
		TEST_ASSERT(project.definition(kBlock)->resources.empty());	// nothing shows it any more
	}

	// Copy and paste of labels and graphics: new ids, shifted by the offset, the same names (so the copy joins the
	// original's net); an image resource of another content gets the next free id, the same one is shared.
	TEST_FUNCTION(pasteRemapsIds)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		Project project = blockProject(1);
		Definition& block = *project.definition(kBlock);
		const Id sheet = block.sheets()[0].id();
		block.resources.push_back(png("LOGO", "image1"));
		const Id w = block.addWire(sheet, wire({ { 0, 0 }, { 4, 0 } }));
		const Id l = block.addLabel(sheet, label("Q", { 4, 0 }));
		const Id g = block.addGraphic(sheet, graphicOf(image({ 0, 2 }, { 3, 4 }, QStringLiteral("image1"))));
		const Id r = block.addGraphic(sheet, graphicOf(rect({ -0.5, 1 }, { 6, 6 })));
		const Project fragment = makeFragment(project, kBlock, { l, g, r });
		TEST_ASSERT(!fragment.root.isNull());
		TEST_COMPARE(fragment.definition(fragment.root)->resources.size(), std::size_t(1));
		TEST_ASSERT(fragmentAnchor(fragment) == QPoint(-1, 0));	// x -0.5 rounds down, y 0 from the label

		// Through the file text, as the clipboard does.
		Project parsed;
		Diagnostic error;
		TEST_ASSERT(readFragment(writeFragment(project, kBlock, { l, g, r }), parsed, error));

		std::vector<Id> pasted;
		{
			Transaction t(project, QStringLiteral("test"));
			pasted = pasteFragment(t, kBlock, sheet, parsed, QPoint(10, 0));
			TEST_ASSERT(t.commit().errors.empty());
		}
		TEST_COMPARE(pasted.size(), std::size_t(3));
		const Definition& after = *project.definition(kBlock);
		for (Id id : pasted)
			TEST_ASSERT(id != l && id != g && id != r && id != w);
		const Label* copy = after.label(pasted[0]);
		TEST_ASSERT(copy && copy->name == QString("Q") && copy->position == QPoint(14, 0));
		TEST_COMPARE(netOfLabel(project, after, pasted[0]), netOfWire(project, after, w));
		TEST_ASSERT(after.graphic(pasted[1])->shape.points == (std::vector<QPointF>{ { 10, 2 }, { 13, 4 } }));
		TEST_COMPARE(after.graphic(pasted[1])->shape.resource, QString("image1"));	// same bytes: shared
		TEST_COMPARE(after.resources.size(), std::size_t(1));
		TEST_ASSERT(after.sheets()[0].graphics().back().id() == pasted[2]);	// on top, in the copied order

		// Into a block whose image1 is another picture: the copy is image2.
		Project otherProject = blockProject(1);
		otherProject.definition(kBlock)->resources.push_back(png("OTHER", "image1"));
		{
			Transaction t(otherProject, QStringLiteral("test"));
			pasted = pasteFragment(t, kBlock, otherProject.definition(kBlock)->sheets()[0].id(), parsed, QPoint(0, 0));
			TEST_ASSERT(t.commit().errors.empty());
		}
		const Definition& other = *otherProject.definition(kBlock);
		TEST_COMPARE(other.resources.size(), std::size_t(2));
		TEST_COMPARE(other.graphic(pasted[1])->shape.resource, QString("image2"));
		TEST_ASSERT(other.resources[1].id == QString("image2") && other.resources[1].data == QByteArray("LOGO"));
	}

	// Move, rotate and mirror take labels and graphics along: a wire end on a moved label follows it, the label's
	// text side turns, a graphic's points turn about the pivot.
	TEST_FUNCTION(moveCarriesLabelsAndGraphics)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		Project project = blockProject(1);
		Definition& block = *project.definition(kBlock);
		const Id sheet = block.sheets()[0].id();
		const Id w = block.addWire(sheet, wire({ { 0, 0 }, { 4, 0 } }));
		const Id l = block.addLabel(sheet, label("Q", { 4, 0 }));
		const Id g = block.addGraphic(sheet, graphicOf(rect({ 4, 0 }, { 6, 2 })));
		{
			Transaction t(project, QStringLiteral("test"));
			TEST_ASSERT(moveElements(t, kBlock, { l, g }, QPoint(0, 2)));
			TEST_ASSERT(t.commit().errors.empty());
		}
		const Definition& moved = *project.definition(kBlock);
		TEST_ASSERT(moved.label(l)->position == QPoint(4, 2));
		// The wire end followed: the wire gets a bend, so a new segment ends there (T-129).
		const std::vector<Wire>& wires = moved.sheet(sheet)->wires();
		TEST_ASSERT(std::any_of(wires.begin(), wires.end(), [](const Wire& x) { return x.points.back() == QPoint(4, 2) || x.points.front() == QPoint(4, 2); }));
		TEST_COMPARE(netOfLabel(project, moved, l), netOfWire(project, moved, w));
		TEST_ASSERT(moved.graphic(g)->shape.points == (std::vector<QPointF>{ { 4, 2 }, { 6, 4 } }));
		{
			Transaction t(project, QStringLiteral("test"));
			TEST_ASSERT(rotateElements(t, kBlock, { l, g }, 1));	// about the label point (4, 2)
			TEST_ASSERT(t.commit().errors.empty());
		}
		const Definition& turned = *project.definition(kBlock);
		TEST_COMPARE(turned.label(l)->rotation, 90);
		TEST_ASSERT(turned.graphic(g)->shape.points == (std::vector<QPointF>{ { 4, 2 }, { 2, 4 } }));
		{
			Transaction t(project, QStringLiteral("test"));
			TEST_ASSERT(mirrorElements(t, kBlock, { l }));
			TEST_ASSERT(t.commit().errors.empty());
		}
		TEST_COMPARE(project.definition(kBlock)->label(l)->rotation, 90);	// up/down stays when x flips
	}

	// setGraphicOrder: front, back, one step forward and backward, in the order of the others.
	TEST_FUNCTION(graphicOrder)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		Project project = blockProject(2);
		Definition& block = *project.definition(kBlock);
		const Id sheet = block.sheets()[0].id();
		std::vector<Id> ids;
		for (int k = 0; k < 5; ++k)
			ids.push_back(block.addGraphic(sheet, graphicOf(rect({ double(k), 0 }, { double(k) + 1, 1 }))));
		const Id elsewhere = block.addGraphic(block.sheets()[1].id(), graphicOf(rect({ 0, 0 }, { 1, 1 })));
		const auto order = [&]() {
			std::vector<Id> now;
			for (const Graphic& graphic : project.definition(kBlock)->sheet(sheet)->graphics())
				now.push_back(graphic.id());
			return now;
		};
		const auto apply = [&](const std::vector<Id>& graphics, GraphicOrder to) {
			Transaction t(project, QStringLiteral("test"));
			const bool ok = setGraphicOrder(t, kBlock, graphics, to);
			return ok && t.commit().errors.empty();
		};
		const Id a = ids[0], b = ids[1], c = ids[2], d = ids[3], e = ids[4];
		TEST_ASSERT(apply({ b, a }, GraphicOrder::Front));
		TEST_ASSERT(order() == (std::vector<Id>{ c, d, e, a, b }));
		TEST_ASSERT(apply({ b, e }, GraphicOrder::Back));
		TEST_ASSERT(order() == (std::vector<Id>{ e, b, c, d, a }));
		TEST_ASSERT(apply({ e, b }, GraphicOrder::Forward));
		TEST_ASSERT(order() == (std::vector<Id>{ c, e, b, d, a }));
		TEST_ASSERT(apply({ a }, GraphicOrder::Forward));	// on top already
		TEST_ASSERT(order() == (std::vector<Id>{ c, e, b, d, a }));
		TEST_ASSERT(apply({ d, b }, GraphicOrder::Backward));
		TEST_ASSERT(order() == (std::vector<Id>{ c, b, d, e, a }));

		Transaction t(project, QStringLiteral("test"));
		TEST_ASSERT(!setGraphicOrder(t, kBlock, { a, elsewhere }, GraphicOrder::Front));
		TEST_COMPARE(t.refusal()->code, QString("edit.notMovable"));
		TEST_ASSERT(!setGraphicOrder(t, kBlock, {}, GraphicOrder::Front));
		TEST_COMPARE(t.refusal()->code, QString("edit.noElements"));
	}

	// Refusals of the commands: a kind or order they do not know, a shape that does not read or has an unknown type,
	// an id that is no label or graphic, a label of an unknown kind.
	TEST_FUNCTION(commandRefusals)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QByteArray before = bytesOf(session);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.placeLabel"), { { "name", "A" }, { "kind", "bus" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.placeLabel"), { { "name", "A" }, { "rotation", 45 } })), QString("edit.badRotation"));
		const CommandResult noPoints = session.run(QStringLiteral("edit.addGraphic"), { { "shape", QVariantMap{ { "type", "rect" } } } });
		TEST_COMPARE(firstCode(noPoints), QString("edit.badShape"));
		TEST_COMPARE(noPoints.diagnostics.front().arguments.value(0), QString("/points"));
		const CommandResult spline = session.run(QStringLiteral("edit.addGraphic"), { { "shape", QVariantMap{ { "type", "spline" } } } });
		TEST_COMPARE(firstCode(spline), QString("edit.badShape"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.addGraphic"), { { "shape", "rect" } })), QString("command.badArgument"));
		const Id box = runForId(session, QStringLiteral("edit.addGraphic"), { { "shape", rectArgument(0, 0, 2, 2) } });
		TEST_ASSERT(box != 0);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.renameLabel"), { { "label", qulonglong(box) }, { "name", "A" } })), QString("edit.unknownElement"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setGraphicOrder"), { { "graphics", QVariantList{ qulonglong(box) } }, { "to", "up" } })),
					 QString("command.badArgument"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);

		// A label of an unknown kind is kept but neither renamed nor moved.
		Project project = blockProject(1);
		Label unknown;
		unknown.kind = Label::Kind::Unknown;
		unknown.raw = QJsonObject{ { "kind", "busEntry" }, { "x", 0 }, { "y", 0 } };
		const Id u = project.definition(kBlock)->addLabel(project.definition(kBlock)->sheets()[0].id(), unknown);
		Transaction t(project, QStringLiteral("test"));
		TEST_ASSERT(!renameLabel(t, kBlock, u, QStringLiteral("A")));
		TEST_COMPARE(t.refusal()->code, QString("edit.unsupportedLabel"));
		TEST_ASSERT(!moveElements(t, kBlock, { u }, QPoint(1, 0)));
		TEST_COMPARE(t.refusal()->code, QString("edit.notMovable"));
	}

	// edit.addGraphic with an `image` file: an image shape may leave out its resource and shows the embedded file
	// (T-113, the image tool); without the file it must name one.
	TEST_FUNCTION(commandEmbedsImage)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		const QString png = folder.filePath(QStringLiteral("logo.png"));
		QImage image(8, 4, QImage::Format_ARGB32);
		image.fill(Qt::blue);
		TEST_ASSERT(image.save(png));
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QVariantMap shape{ { "type", "image" }, { "points", "0,0 4,2" } };
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.addGraphic"), { { "shape", shape } })), QString("edit.badShape"));
		const Id id = runForId(session, QStringLiteral("edit.addGraphic"), { { "shape", shape }, { "image", png } });
		TEST_ASSERT(id != 0);
		const CommandContext& context = session.context();
		const Definition* block = context.project.definition(context.block);
		const Graphic* graphic = block ? block->graphic(id) : nullptr;
		TEST_ASSERT(graphic != nullptr);
		if (!graphic)
			return;
		TEST_COMPARE(graphic->shape.resource, QString("image1"));
		TEST_ASSERT(std::any_of(block->resources.begin(), block->resources.end(),
								[](const Resource& resource) { return resource.id == QStringLiteral("image1") && resource.type == QStringLiteral("image/png"); }));
	}
};

TEST_INSTANTIATE(TST_sheetContent);

// @file TST_portEdit.h
// @brief Tests of the port and appearance edits (T-068): commit writes a free placement for a new port and keeps the
// others, a deleted port leaves the outer wire for ERC, one undo restores port and placement, overlapping pins are
// refused, block.setImage keeps the file caps and the image resource round-trips through save and load.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockCommands.h"
#include "tests/TST_blockInterface.h"
#include <QBuffer>
#include <QImage>
#include <QTemporaryDir>

namespace PortEditTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	// A session with the library, a block "Light" (open) and the root placing it at (10, 10).
	struct Session
	{
		ProjectSession session;
		QString block;
		QString root;
		qulonglong placed = 0;	// the block instance on the root
	};

	inline bool open(Session& s)
	{
		s.session.addLibrary(LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath));
		if (!s.session.run(QStringLiteral("file.new")).ok)
			return false;
		s.root = s.session.context().project.root.toString(QUuid::WithoutBraces);
		s.block = s.session.run(QStringLiteral("block.new"), { { "name", "Light" } }).data.toString();
		if (s.block.isEmpty() || !s.session.run(QStringLiteral("view.open"), { { "definition", s.root } }).ok)
			return false;
		s.placed = s.session.run(QStringLiteral("edit.place"), { { "definition", s.block }, { "x", 10 }, { "y", 10 } }).data.toULongLong();
		return s.placed != 0 && s.session.run(QStringLiteral("view.open"), { { "definition", s.block } }).ok;
	}

	// Places a library port (type port_in, port_out or port_bidir) in the current block; its instance id.
	inline Id placePort(Session& s, const char* type, int x, int y)
	{
		const QString definition = LibraryTestHelpers::stableId(type).toString(QUuid::WithoutBraces);
		return Id(s.session.run(QStringLiteral("edit.place"), { { "definition", definition }, { "x", x }, { "y", y } }).data.toULongLong());
	}

	inline const Definition& blockOf(const Session& s)
	{
		return *s.session.context().project.definition(QUuid::fromString(s.block));
	}

	inline std::optional<PinPlacement> placementOf(const Session& s, Id port)
	{
		const auto& pins = blockOf(s).appearance.pins;
		const auto found = pins.find(port);
		return found == pins.end() ? std::nullopt : std::optional<PinPlacement>(found->second);
	}

	// Grid point of a block pin on the root.
	inline QPoint outerPin(const Session& s, Id port)
	{
		const Project& project = s.session.context().project;
		const Instance* instance = project.definition(project.root)->instance(Id(s.placed));
		const std::optional<PinDecl> pin = pinOf(project, blockOf(s), port);
		return instance && pin ? instance->pinPosition(*pin) : QPoint(-1000, -1000);
	}

	inline QVariantList point(const QPoint& p)
	{
		return { p.x(), p.y() };
	}

	// The erc.danglingWireEnd findings of erc.run at `at`.
	inline int danglingAt(Session& s, const QPoint& at)
	{
		const CommandResult result = s.session.run(QStringLiteral("erc.run"));
		int count = 0;
		for (const Diagnostic& diagnostic : result.diagnostics)
			if (diagnostic.code == QLatin1String("erc.danglingWireEnd") && diagnostic.arguments.size() >= 2
				&& diagnostic.arguments[0] == QString::number(at.x()) && diagnostic.arguments[1] == QString::number(at.y()))
				++count;
		return count;
	}

	inline QByteArray pngOf(int width, int height)
	{
		QImage image(width, height, QImage::Format_ARGB32);
		image.fill(Qt::red);
		QByteArray bytes;
		QBuffer buffer(&bytes);
		buffer.open(QIODevice::WriteOnly);
		image.save(&buffer, "PNG");
		return bytes;
	}

	inline bool writeFile(const QString& path, const QByteArray& bytes)
	{
		QFile file(path);
		return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
	}
}

class TST_portEdit : public UnitTest::Test
{
	TEST_CLASS(TST_portEdit)
public:
	TST_portEdit()
		: Test("TST_portEdit")
	{
		ADD_TEST(TST_portEdit::newPortTakesFreeSlot);
		ADD_TEST(TST_portEdit::secondPortKeepsFirst);
		ADD_TEST(TST_portEdit::deletedPortLeavesDanglingWire);
		ADD_TEST(TST_portEdit::undoRestoresPortAndPlacement);
		ADD_TEST(TST_portEdit::overlappingPinsRefused);
		ADD_TEST(TST_portEdit::setAppearancePartialUpdate);
		ADD_TEST(TST_portEdit::tooLargeImageRefused);
		ADD_TEST(TST_portEdit::imageRoundTrips);
	}

private:
	// A port placed in a block with placed pins gets a placement on a free offset of its side; the others stay.
	TEST_FUNCTION(newPortTakesFreeSlot)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;

		BlockFixture f = blockFixture();	// 6 x 4, START left at 2, LAMP right at 2
		const Id sheet = f.project.definition(f.block)->sheets().front().id();
		Transaction t(f.project, "place port");
		const Id added = placeInstance(t, f.block, sheet, port("port_in", 2, 10));
		TEST_ASSERT(added != 0);
		TEST_ASSERT(t.commit().errors.empty());
		const BlockAppearance& appearance = f.project.definition(f.block)->appearance;
		TEST_COMPARE(appearance.pins.size(), std::size_t(3));
		TEST_ASSERT(appearance.pins.count(added));
		if (!appearance.pins.count(added))
			return;
		const PinPlacement& placement = appearance.pins.at(added);
		TEST_ASSERT(placement.side == PinSide::Left);
		TEST_ASSERT_M(placement.offset != 2 && placement.offset > 0, std::to_string(placement.offset));
		TEST_ASSERT((appearance.pins.at(f.portIn) == PinPlacement{ PinSide::Left, 2, {} }));
		TEST_ASSERT((appearance.pins.at(f.portOut) == PinPlacement{ PinSide::Right, 2, {} }));
	}

	// Through the commands: the first input is written down at its automatic place and a second input does not move it.
	TEST_FUNCTION(secondPortKeepsFirst)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PortEditTestHelpers;

		Session s;
		TEST_ASSERT(open(s));
		const Id first = placePort(s, "port_in", 12, 14);
		TEST_ASSERT(first != 0);
		const std::optional<PinPlacement> placed = placementOf(s, first);
		TEST_ASSERT(placed && placed->side == PinSide::Left);
		const QPoint at = outerPin(s, first);

		const Id second = placePort(s, "port_in", 12, 18);
		TEST_ASSERT(second != 0);
		TEST_ASSERT(placementOf(s, first) == placed);
		TEST_ASSERT(outerPin(s, first) == at);
		const std::optional<PinPlacement> next = placementOf(s, second);
		TEST_ASSERT(next && next->side == PinSide::Left && placed && next->offset != placed->offset);

		// An output goes right, a bidirectional port to the bottom; neither moves the inputs.
		const Id out = placePort(s, "port_out", 22, 14);
		const Id io = placePort(s, "port_bidir", 22, 18);
		TEST_ASSERT(placementOf(s, out) && placementOf(s, out)->side == PinSide::Right);
		TEST_ASSERT(placementOf(s, io) && placementOf(s, io)->side == PinSide::Bottom);
		TEST_ASSERT(placementOf(s, first) == placed && outerPin(s, first) == at);
	}

	// Deleting a port drops its placement; the outer wire stays and erc.run reports its end.
	TEST_FUNCTION(deletedPortLeavesDanglingWire)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PortEditTestHelpers;

		Session s;
		TEST_ASSERT(open(s));
		const Id in = placePort(s, "port_in", 12, 14);
		const Id out = placePort(s, "port_out", 22, 14);
		TEST_ASSERT(in != 0 && out != 0);
		const QPoint pin = outerPin(s, out);
		TEST_ASSERT(s.session.run(QStringLiteral("view.open"), { { "definition", s.root } }).ok);
		const qulonglong wire =
			s.session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ point(pin), point(pin + QPoint(4, 0)) } } }).data.toULongLong();
		TEST_ASSERT(wire != 0);
		TEST_COMPARE(danglingAt(s, pin), 0);
		const Wire before = *s.session.context().project.definition(s.session.context().project.root)->wire(Id(wire));

		TEST_ASSERT(s.session.run(QStringLiteral("view.open"), { { "definition", s.block } }).ok);
		TEST_ASSERT(s.session.run(QStringLiteral("edit.delete"), { { "element", qulonglong(out) } }).ok);
		TEST_ASSERT(!placementOf(s, out));
		TEST_ASSERT(placementOf(s, in));
		TEST_ASSERT(s.session.run(QStringLiteral("view.open"), { { "definition", s.root } }).ok);
		const Wire* after = s.session.context().project.definition(s.session.context().project.root)->wire(Id(wire));
		TEST_ASSERT(after && *after == before);
		TEST_COMPARE(danglingAt(s, pin), 1);
	}

	// One undo of placing a port takes back the port and its placement; one undo of deleting it puts both back.
	TEST_FUNCTION(undoRestoresPortAndPlacement)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PortEditTestHelpers;
		using namespace BlockCommandsTestHelpers;

		Session s;
		TEST_ASSERT(open(s));
		const QByteArray empty = bytesOf(s.session);
		const Id port = placePort(s, "port_out", 22, 14);
		TEST_ASSERT(port != 0 && placementOf(s, port));
		const QByteArray placed = bytesOf(s.session);
		TEST_ASSERT(s.session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(s.session) == empty);
		TEST_ASSERT(!placementOf(s, port));
		TEST_ASSERT(s.session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(s.session) == placed);

		const int steps = s.session.undoStack().index();
		TEST_ASSERT(s.session.run(QStringLiteral("edit.delete"), { { "element", qulonglong(port) } }).ok);
		TEST_COMPARE(s.session.undoStack().index(), steps + 1);
		TEST_ASSERT(!blockOf(s).instance(port) && !placementOf(s, port));
		TEST_ASSERT(s.session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(blockOf(s).instance(port) && placementOf(s, port));
		TEST_ASSERT(bytesOf(s.session) == placed);
	}

	// A pin moved onto another pin's side and offset is refused and changes nothing; a free spot is taken.
	TEST_FUNCTION(overlappingPinsRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PortEditTestHelpers;
		using namespace BlockCommandsTestHelpers;

		Session s;
		TEST_ASSERT(open(s));
		const Id a = placePort(s, "port_in", 12, 14);
		const Id b = placePort(s, "port_out", 22, 14);
		TEST_ASSERT(a != 0 && b != 0 && placementOf(s, a));
		const int offset = placementOf(s, a) ? placementOf(s, a)->offset : 0;
		const QByteArray before = bytesOf(s.session);

		const CommandResult taken = s.session.run(QStringLiteral("block.setAppearance"),
												  { { "definition", s.block }, { "pins", QVariantList{ QVariantMap{ { "port", qulonglong(b) }, { "side", "left" }, { "offset", offset } } } } });
		TEST_COMPARE(firstCode(taken), QString("edit.pinPositionTaken"));
		TEST_ASSERT(taken.diagnostics.size() == 1 && taken.diagnostics.front().arguments == QStringList({ "left", QString::number(offset) }));
		TEST_ASSERT(bytesOf(s.session) == before);

		// Swapping both in one call is fine; so is the top side.
		TEST_ASSERT(s.session.run(QStringLiteral("block.setAppearance"),
								  { { "definition", s.block },
									{ "pins", QVariantList{ QVariantMap{ { "port", qulonglong(b) }, { "side", "left" }, { "offset", offset } },
															QVariantMap{ { "port", qulonglong(a) }, { "side", "top" }, { "offset", 2 } } } } })
						.ok);
		TEST_ASSERT((placementOf(s, b) == PinPlacement{ PinSide::Left, offset, {} }));
		TEST_ASSERT((placementOf(s, a) == PinPlacement{ PinSide::Top, 2, {} }));
		TEST_ASSERT(s.session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(s.session) == before);

		// Not a port of the block, a bad side.
		TEST_COMPARE(firstCode(s.session.run(QStringLiteral("block.setAppearance"),
											 { { "definition", s.block }, { "pins", QVariantList{ QVariantMap{ { "port", 999 }, { "side", "left" }, { "offset", 6 } } } } })),
					 QString("edit.unknownElement"));
		TEST_COMPARE(firstCode(s.session.run(QStringLiteral("block.setAppearance"),
											 { { "definition", s.block }, { "pins", QVariantList{ QVariantMap{ { "port", qulonglong(a) }, { "side", "up" }, { "offset", 6 } } } } })),
					 QString("command.badArgument"));
	}

	// Size, title and description change; arguments not given stay; a part is not a block.
	TEST_FUNCTION(setAppearancePartialUpdate)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PortEditTestHelpers;

		Session s;
		TEST_ASSERT(open(s));
		TEST_ASSERT(s.session.run(QStringLiteral("block.setAppearance"), { { "definition", s.block }, { "size", QVariantList{ 8, 6 } }, { "title", "Light" } }).ok);
		TEST_ASSERT(blockOf(s).appearance.size == QSize(8, 6));
		TEST_ASSERT(localized(blockOf(s).appearance.title, "en") == QLatin1String("Light"));
		TEST_ASSERT(s.session.run(QStringLiteral("block.setAppearance"), { { "definition", "Light" }, { "description", "A lamp." } }).ok);
		TEST_ASSERT(blockOf(s).appearance.size == QSize(8, 6) && localized(blockOf(s).appearance.title, "en") == QLatin1String("Light"));
		TEST_ASSERT(localized(blockOf(s).appearance.description, "en") == QLatin1String("A lamp."));
		TEST_COMPARE(firstCode(s.session.run(QStringLiteral("block.setAppearance"), { { "definition", s.block }, { "size", QVariantList{ -1, 6 } } })),
					 QString("command.badArgument"));
		TEST_COMPARE(firstCode(s.session.run(QStringLiteral("block.setAppearance"), { { "definition", s.block }, { "image", "nothing" } })),
					 QString("edit.unknownResource"));
		const QString part = LibraryTestHelpers::stableId("port_in").toString(QUuid::WithoutBraces);	// embedded by placing it
		TEST_ASSERT(placePort(s, "port_in", 12, 14) != 0);
		TEST_COMPARE(firstCode(s.session.run(QStringLiteral("block.setAppearance"), { { "definition", part }, { "title", "x" } })), QString("edit.notBlock"));
	}

	// More bytes or pixels than the file caps, and a file that is no image, are refused; the block stays.
	TEST_FUNCTION(tooLargeImageRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PortEditTestHelpers;
		using namespace BlockCommandsTestHelpers;

		Session s;
		TEST_ASSERT(open(s));
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QByteArray before = bytesOf(s.session);

		const QString big = dir.filePath("big.png");
		TEST_ASSERT(writeFile(big, pngOf(2, 2) + QByteArray(kMaxResourceBytes, '\0')));
		const CommandResult bytes = s.session.run(QStringLiteral("block.setImage"), { { "file", big } });
		TEST_COMPARE(firstCode(bytes), QString("file.tooLarge"));
		TEST_ASSERT(!bytes.diagnostics.empty() && bytes.diagnostics.front().arguments == QStringList({ big, QString::number(kMaxResourceBytes) }));

		const QString wide = dir.filePath("wide.png");
		TEST_ASSERT(writeFile(wide, pngOf(kMaxImagePixels + 1, 1)));
		const CommandResult pixels = s.session.run(QStringLiteral("block.setImage"), { { "file", wide } });
		TEST_COMPARE(firstCode(pixels), QString("file.tooLarge"));
		TEST_ASSERT(!pixels.diagnostics.empty() && pixels.diagnostics.front().source == Diagnostic::Source::File
					&& pixels.diagnostics.front().arguments == QStringList({ wide, QString::number(kMaxImagePixels) }));

		const QString text = dir.filePath("notes.txt");
		TEST_ASSERT(writeFile(text, "no image"));
		TEST_COMPARE(firstCode(s.session.run(QStringLiteral("block.setImage"), { { "file", text } })), QString("file.notImage"));
		TEST_COMPARE(firstCode(s.session.run(QStringLiteral("block.setImage"), { { "file", dir.filePath("missing.png") } })), QString("file.readFailed"));
		TEST_ASSERT(bytesOf(s.session) == before);
	}

	// The image is embedded as a resource, survives save and load, and a replacement removes the old resource.
	TEST_FUNCTION(imageRoundTrips)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PortEditTestHelpers;

		Session s;
		TEST_ASSERT(open(s));
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QByteArray png = pngOf(3, 2);
		const QString file = dir.filePath("icon.png");
		TEST_ASSERT(writeFile(file, png));
		const CommandResult set = s.session.run(QStringLiteral("block.setImage"), { { "file", file } });
		TEST_ASSERT(set.ok && set.data.toString() == QLatin1String("image1"));
		TEST_ASSERT(blockOf(s).appearance.image == QLatin1String("image1"));
		TEST_ASSERT(blockOf(s).resources.size() == 1 && blockOf(s).resources.front().data == png
					&& blockOf(s).resources.front().type == QLatin1String("image/png"));

		const QString path = dir.filePath("project.csim");
		TEST_ASSERT(s.session.run(QStringLiteral("file.saveAs"), { { "path", path } }).ok);
		Project loaded;
		Diagnostic error;
		TEST_ASSERT_M(loadProject(path, loaded, error), error.code.toStdString());
		const Definition* block = loaded.definition(QUuid::fromString(s.block));
		TEST_ASSERT(block && block->appearance.image == QLatin1String("image1") && block->resources == blockOf(s).resources);

		// A second image replaces the first; its resource goes. Undo brings it back.
		const QString other = dir.filePath("other.png");
		TEST_ASSERT(writeFile(other, pngOf(4, 4)));
		const CommandResult replaced = s.session.run(QStringLiteral("block.setImage"), { { "definition", "Light" }, { "file", other } });
		TEST_ASSERT(replaced.ok && blockOf(s).appearance.image == replaced.data.toString());
		TEST_ASSERT(blockOf(s).resources.size() == 1 && blockOf(s).resources.front().id == replaced.data.toString());
		TEST_ASSERT(s.session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(blockOf(s).appearance.image == QLatin1String("image1") && blockOf(s).resources.size() == 1
					&& blockOf(s).resources.front().data == png);

		// Removing the image removes its resource.
		TEST_ASSERT(s.session.run(QStringLiteral("block.setAppearance"), { { "definition", s.block }, { "image", "" } }).ok);
		TEST_ASSERT(blockOf(s).appearance.image.isEmpty() && blockOf(s).resources.empty());
	}
};

TEST_INSTANTIATE(TST_portEdit);

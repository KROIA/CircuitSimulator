// @file TST_labelOffsets.h
// @brief Tests of the movable texts of placed parts (T-134, T-133, D-055): the offset in Instance::texts is in the
// part's own frame and survives save and load, undo, move, rotate, mirror, copy and paste and duplicate; an old file
// loads with the default places; every library part's tag sits close to its drawing without covering it or a pin, in
// all eight orientations; a contact has its tag left and its terminal designations right, mirrored the other way
// round (T-216); a selected coil links its contact mirror and its moved texts.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_library.h"
#include "tests/TST_sheetContent.h"

namespace LabelOffsetsTestHelpers
{
	using namespace CircuitSimulator;

	// The text `key` of `instance` drawn on the current sheet (instanceLabels()), nullopt when it is not drawn.
	inline std::optional<InstanceLabel> labelOf(const ProjectSession& session, Id instance, const QString& key)
	{
		const CommandContext& context = session.context();
		const Definition* block = context.project.definition(context.block);
		if (!block)
			return std::nullopt;
		for (const InstanceLabel& label : instanceLabels(context.project, *block, context.sheet, QStringLiteral("IEC"), instance))
			if (label.key == key)
				return label;
		return std::nullopt;
	}

	inline QPointF offsetOf(const ProjectSession& session, Id instance, const QString& key)
	{
		const Instance* placed = SheetContentTestHelpers::currentBlock(session).instance(instance);
		const auto found = placed ? placed->texts.find(key) : std::map<QString, InstanceText>::const_iterator();
		return placed && found != placed->texts.end() ? found->second.offset : QPointF();
	}

	// The first instance of the current sheet whose definition has `behaviour`.
	inline Id firstWithBehaviour(const ProjectSession& session, const QString& behaviour)
	{
		const CommandContext& context = session.context();
		for (const Instance& instance : SheetContentTestHelpers::currentBlock(session).sheet(context.sheet)->instances())
			if (const Definition* definition = context.project.definition(instance.definition); definition && definition->behaviour == behaviour)
				return instance.id();
		return 0;
	}

	inline bool samePoint(const QPointF& a, const QPointF& b)
	{
		return std::abs(a.x() - b.x()) < 1e-9 && std::abs(a.y() - b.y()) < 1e-9;
	}
}

class TST_labelOffsets : public UnitTest::Test
{
	TEST_CLASS(TST_labelOffsets)
public:
	TST_labelOffsets()
		: Test("TST_labelOffsets")
	{
		ADD_TEST(TST_labelOffsets::partFrame);
		ADD_TEST(TST_labelOffsets::saveLoadAndOldFile);
		ADD_TEST(TST_labelOffsets::mirrorSaveLoad);
		ADD_TEST(TST_labelOffsets::undoAndTransforms);
		ADD_TEST(TST_labelOffsets::copyPasteDuplicate);
		ADD_TEST(TST_labelOffsets::libraryTagsClear);
		ADD_TEST(TST_labelOffsets::contactLabelSides);
		ADD_TEST(TST_labelOffsets::links);
	}

private:
	// labelOffsetToSheet turns and mirrors with the part; labelOffsetFromSheet is its inverse in all eight orientations.
	TEST_FUNCTION(partFrame)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelOffsetsTestHelpers;

		Instance instance;
		const QPointF offset(1.5, -0.5);
		TEST_ASSERT(samePoint(labelOffsetToSheet(instance, offset), offset));
		instance.rotation = 90;	// clockwise, y down: right becomes down
		TEST_ASSERT(samePoint(labelOffsetToSheet(instance, offset), QPointF(0.5, 1.5)));
		instance.rotation = 0;
		instance.mirrored = true;
		TEST_ASSERT(samePoint(labelOffsetToSheet(instance, offset), QPointF(-1.5, -0.5)));
		for (const bool mirrored : { false, true })
			for (const int rotation : { 0, 90, 180, 270 })
			{
				instance.mirrored = mirrored;
				instance.rotation = rotation;
				TEST_ASSERT_M(samePoint(labelOffsetFromSheet(instance, labelOffsetToSheet(instance, offset)), offset),
							  "rotation " + std::to_string(rotation) + (mirrored ? " mirrored" : ""));
			}
	}

	// A moved text is written as "texts" and read back; the example without one loads with the default places and
	// saves to the same bytes.
	TEST_FUNCTION(saveLoadAndOldFile)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelOffsetsTestHelpers;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id coil = firstWithBehaviour(session, QStringLiteral("Coil"));
		TEST_ASSERT(coil != 0);
		const Instance* placed = currentBlock(session).instance(coil);
		TEST_ASSERT(placed && !placed->texts.count(QStringLiteral("tag")));	// the example moves only the coil's mirror (T-224)
		const QByteArray unmoved = writeProject(session.context().project);
		TEST_ASSERT(!unmoved.contains("\"tag\": {"));	// the default place needs nothing in the file

		const std::optional<InstanceLabel> before = labelOf(session, coil, QStringLiteral("tag"));
		TEST_ASSERT(before && before->offset.isNull() && before->kind == InstanceLabel::Kind::Tag);
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(coil) }, { "key", "tag" }, { "x", 0.75 }, { "y", -1.25 } }).ok);
		const QByteArray moved = writeProject(session.context().project);
		TEST_ASSERT(moved.contains("\"offset\": \"0.75,-1.25\""));
		Project loaded;
		Diagnostic error;
		TEST_ASSERT_M(readProject(moved, loaded, error), LibraryTestHelpers::describe(error));
		const Instance* reloaded = loaded.definition(loaded.root) ? loaded.definition(loaded.root)->instance(coil) : nullptr;
		TEST_ASSERT(reloaded && reloaded->texts.count(QStringLiteral("tag")) == 1 && reloaded->texts.at(QStringLiteral("tag")).offset == QPointF(0.75, -1.25));
		TEST_ASSERT(writeProject(loaded) == moved);

		// Drawn at the default place plus the offset (unturned part: the same vector on the sheet).
		const std::optional<InstanceLabel> after = labelOf(session, coil, QStringLiteral("tag"));
		TEST_ASSERT(after && samePoint(after->box.topLeft() - before->box.topLeft(), QPointF(0.75, -1.25)));

		// Back to the default: the entry goes, the bytes are the old file's.
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(coil) }, { "key", "tag" }, { "x", 0 }, { "y", 0 } }).ok);
		TEST_ASSERT(writeProject(session.context().project) == unmoved);
	}

	// T-152: the coil's contact mirror ("xref") moved below the bottom rail is written as "texts" and read back, drawn
	// moved by the offset, one undo step; the reset (Reset Label Position runs the same command) gives the old bytes.
	TEST_FUNCTION(mirrorSaveLoad)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelOffsetsTestHelpers;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id coil = firstWithBehaviour(session, QStringLiteral("Coil"));
		TEST_ASSERT(coil != 0);
		// The example moves this mirror below the rail (T-224); start from the symbol's place.
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(coil) }, { "key", "xref" }, { "x", 0 }, { "y", 0 } }).ok);
		const QByteArray unmoved = writeProject(session.context().project);
		const std::optional<InstanceLabel> before = labelOf(session, coil, QStringLiteral("xref"));
		TEST_ASSERT(before && before->kind == InstanceLabel::Kind::ContactMirror && before->offset.isNull());
		if (!before)
			return;
		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(coil) }, { "key", "xref" }, { "x", 0 }, { "y", 3.5 } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const QByteArray moved = writeProject(session.context().project);
		TEST_ASSERT(moved.contains("\"xref\": {") && moved.contains("\"offset\": \"0,3.5\""));
		Project loaded;
		Diagnostic error;
		TEST_ASSERT_M(readProject(moved, loaded, error), LibraryTestHelpers::describe(error));
		const Instance* reloaded = loaded.definition(loaded.root) ? loaded.definition(loaded.root)->instance(coil) : nullptr;
		TEST_ASSERT(reloaded && reloaded->texts.count(QStringLiteral("xref")) == 1 && reloaded->texts.at(QStringLiteral("xref")).offset == QPointF(0, 3.5));
		TEST_ASSERT(writeProject(loaded) == moved);
		const std::optional<InstanceLabel> after = labelOf(session, coil, QStringLiteral("xref"));
		TEST_ASSERT(after && samePoint(after->box.topLeft() - before->box.topLeft(), QPointF(0, 3.5)));

		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(coil) }, { "key", "xref" }, { "x", 0 }, { "y", 0 } }).ok);
		TEST_ASSERT(writeProject(session.context().project) == unmoved);
	}

	// One undo step per change; move, rotate and mirror keep the offset, which turns and mirrors with the part.
	TEST_FUNCTION(undoAndTransforms)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelOffsetsTestHelpers;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id coil = firstWithBehaviour(session, QStringLiteral("Coil"));
		TEST_ASSERT(coil != 0);
		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(coil) }, { "key", "tag" }, { "x", 1 }, { "y", -0.5 } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(offsetOf(session, coil, QStringLiteral("tag")).isNull());
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(offsetOf(session, coil, QStringLiteral("tag")) == QPointF(1, -0.5));

		const auto tagAnchor = [&]() {
			const std::optional<InstanceLabel> label = labelOf(session, coil, QStringLiteral("tag"));
			return label ? label->box.center() : QPointF();
		};
		const QPointF origin(currentBlock(session).instance(coil)->position);
		const QPointF centre = tagAnchor();

		// Move: the text moves with the part, the offset stays.
		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "elements", QVariantList{ qulonglong(coil) } }, { "dx", 0 }, { "dy", 4 } }).ok);
		TEST_ASSERT(offsetOf(session, coil, QStringLiteral("tag")) == QPointF(1, -0.5));
		TEST_ASSERT(samePoint(tagAnchor(), centre + QPointF(0, 4)));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);

		// Rotate and mirror: the offset stays in the part's frame; the text keeps its side of the part.
		TEST_ASSERT(session.run(QStringLiteral("edit.rotate"), { { "elements", QVariantList{ qulonglong(coil) } } }).ok);
		TEST_ASSERT(offsetOf(session, coil, QStringLiteral("tag")) == QPointF(1, -0.5));
		const Instance* turned = currentBlock(session).instance(coil);
		TEST_ASSERT(turned && turned->rotation == 90);
		TEST_ASSERT(tagAnchor().y() > QPointF(turned->position).y());	// right of the part turns to below it
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.mirror"), { { "elements", QVariantList{ qulonglong(coil) } } }).ok);
		TEST_ASSERT(offsetOf(session, coil, QStringLiteral("tag")) == QPointF(1, -0.5));
		TEST_ASSERT(tagAnchor().x() < origin.x());	// right of the part mirrors to its left
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(samePoint(tagAnchor(), centre));
	}

	// Copy and paste and duplicate keep the offsets of the copied parts.
	TEST_FUNCTION(copyPasteDuplicate)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelOffsetsTestHelpers;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id coil = firstWithBehaviour(session, QStringLiteral("Coil"));
		TEST_ASSERT(coil != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(coil) }, { "key", "tag" }, { "x", 0.5 }, { "y", 1 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(coil) }, { "key", "xref" }, { "y", 1.5 } }).ok);
		const auto added = [&](const std::vector<Id>& before) {
			std::vector<Id> ids;
			for (const Instance& instance : currentBlock(session).sheet(session.context().sheet)->instances())
				if (std::find(before.begin(), before.end(), instance.id()) == before.end())
					ids.push_back(instance.id());
			return ids;
		};
		const auto all = [&]() { return added({}); };

		std::vector<Id> before = all();
		TEST_ASSERT(session.run(QStringLiteral("edit.copy"), { { "elements", QVariantList{ qulonglong(coil) } } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.paste"), { { "at", QVariantList{ 60, 60 } } }).ok);
		std::vector<Id> pasted = added(before);
		TEST_COMPARE(pasted.size(), std::size_t(1));
		if (pasted.size() == 1)
		{
			TEST_ASSERT(offsetOf(session, pasted.front(), QStringLiteral("tag")) == QPointF(0.5, 1));
			TEST_ASSERT(offsetOf(session, pasted.front(), QStringLiteral("xref")) == QPointF(3, 1.5));	// x from the example (T-224)
		}

		before = all();
		TEST_ASSERT(session.run(QStringLiteral("edit.duplicate"), { { "elements", QVariantList{ qulonglong(coil) } } }).ok);
		const std::vector<Id> duplicated = added(before);
		TEST_COMPARE(duplicated.size(), std::size_t(1));
		if (duplicated.size() == 1)
			TEST_ASSERT(offsetOf(session, duplicated.front(), QStringLiteral("tag")) == QPointF(0.5, 1));
	}

	// Every library part placed in all eight orientations: its tag lies outside its drawing, clear of its pins, and
	// no more than 1.2 grid from the drawing.
	TEST_FUNCTION(libraryTagsClear)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelOffsetsTestHelpers;
		using namespace SheetContentTestHelpers;

		const Project library = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath);
		TEST_ASSERT(!library.definitions().empty());
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		session.setLibraries({ library });
		std::size_t checked = 0;
		QStringList problems;	// all at once: an assertion ends the test function
		const auto text = [](const QRectF& r) { return QStringLiteral(" (%1, %2 to %3, %4)").arg(r.left()).arg(r.top()).arg(r.right()).arg(r.bottom()); };
		for (const auto& [id, definition] : library.definitions())
		{
			if (definition.kind() != Definition::Kind::Part)
				continue;
			for (const bool mirrored : { false, true })
				for (const int rotation : { 0, 90, 180, 270 })
				{
					const QString where = QStringLiteral("%1 rotation %2%3").arg(definition.name.count(QStringLiteral("en")) ? definition.name.at(QStringLiteral("en")) : id.toString(),
																				  QString::number(rotation), mirrored ? QStringLiteral(" mirrored") : QString());
					const Id placed = runForId(session, QStringLiteral("edit.place"), { { "definition", id.toString(QUuid::WithoutBraces) }, { "x", 40 }, { "y", 40 },
																						{ "rotation", rotation }, { "mirrored", mirrored } });
					TEST_ASSERT_M(placed != 0, where.toStdString());
					const Instance* instance = currentBlock(session).instance(placed);
					const std::optional<InstanceLabel> tag = labelOf(session, placed, QStringLiteral("tag"));
					// A port has no tag; an unbound contact shows its placeholder where the tag goes.
					TEST_ASSERT_M(instance && (tag || definition.tagLetter.isEmpty()), where.toStdString());
					if (!instance || !tag)
					{
						session.run(QStringLiteral("edit.delete"), { { "elements", QVariantList{ qulonglong(placed) } } });
						continue;
					}
					const QRectF drawing = drawingBounds(session.context().project, *instance);
					if (tag->box.intersects(drawing))
						problems.append(where + QStringLiteral(": tag") + text(tag->box) + QStringLiteral(" on the drawing") + text(drawing));
					const double gap = std::max({ drawing.left() - tag->box.right(), tag->box.left() - drawing.right(), drawing.top() - tag->box.bottom(),
												  tag->box.top() - drawing.bottom() });
					if (gap > 1.2)
						problems.append(where + QStringLiteral(": tag %1 grid from the drawing").arg(gap));
					for (const PinDecl& pin : pinsOf(session.context().project, *session.context().project.definition(instance->definition)))
					{
						const QPointF point = QPointF(instance->position) + labelOffsetToSheet(*instance, QPointF(pin.position));
						if (tag->box.adjusted(-0.2, -0.2, 0.2, 0.2).contains(point))
							problems.append(where + QStringLiteral(": tag on pin ") + pin.name);
					}
					session.run(QStringLiteral("edit.delete"), { { "elements", QVariantList{ qulonglong(placed) } } });
					++checked;
				}
		}
		TEST_ASSERT_M(problems.isEmpty(), problems.join(QStringLiteral("; ")).toStdString());
		TEST_ASSERT(checked >= 8 * 10);
	}

	// T-216 (Review 3 item 5): a contact or switch has its tag, and a follower's "/1.3" under it, left of the symbol and
	// its terminal designations right of it. The sides are in the part's frame: a mirrored one has them the other way
	// round. A moved tag keeps its offset; a follower whose tag was moved has its "/1.3" beside the drawing again.
	TEST_FUNCTION(contactLabelSides)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelOffsetsTestHelpers;
		using namespace SheetContentTestHelpers;

		const Project library = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath);
		TEST_ASSERT(!library.definitions().empty());
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		session.setLibraries({ library });
		const QString pushbutton = QStringLiteral("bcdeff93-a58a-5773-b4ca-d4e99aea198d");	// Pushbutton NO
		const QString auxContact = QStringLiteral("0851a98f-c79d-5ff2-881b-035d11a1f750");	// Aux contact NO
		const auto place = [&](const QString& definition, int x, bool mirrored) {
			return runForId(session, QStringLiteral("edit.place"),
							{ { "definition", definition }, { "x", x }, { "y", 20 }, { "rotation", 0 }, { "mirrored", mirrored } });
		};
		const Id button = place(pushbutton, 20, false);
		const Id mirroredButton = place(pushbutton, 40, true);
		const Id follower = place(auxContact, 60, false);
		TEST_ASSERT(button != 0 && mirroredButton != 0 && follower != 0);
		if (button == 0 || mirroredButton == 0 || follower == 0)
			return;
		const Id device = currentBlock(session).instance(button)->device();
		TEST_ASSERT(device != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(follower) }, { "device", qulonglong(device) } }).ok);
		const auto originOf = [&](Id instance) { return QPointF(currentBlock(session).instance(instance)->position); };

		// The ink of the terminal designations left and right of the leads (the part's x): the texts drawn minus the
		// same without texts, with the tag and the "/1.3" hidden.
		const auto terminalInk = [&](Id instance) {
			for (const char* key : { "tag", "xref" })
				session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(instance) }, { "key", key }, { "hidden", true } });
			const QPointF origin = originOf(instance);
			const QRectF area(origin.x() - 4, origin.y() - 4, 8, 8);
			const double scale = 20;
			QImage image(int(area.width() * scale), int(area.height() * scale), QImage::Format_ARGB32_Premultiplied);
			const auto paint = [&](bool texts) {
				image.fill(Qt::white);
				QPainter painter(&image);
				painter.scale(scale, scale);
				painter.translate(-area.topLeft());
				SheetRenderer renderer(session.context().project, currentBlock(session), session.context().sheet, Theme::get(Theme::Kind::Print));
				renderer.setGridVisible(false);
				renderer.setTextsVisible(texts);
				renderer.paint(painter, area);
				painter.end();
				return image.copy();
			};
			const QImage with = paint(true);
			const QImage without = paint(false);
			std::pair<int, int> ink{ 0, 0 };
			const double lead = (origin.x() - area.left()) * scale;
			for (int y = 0; y < with.height(); ++y)
				for (int x = 0; x < with.width(); ++x)
					if (with.pixel(x, y) != without.pixel(x, y))
						++(x + 0.5 < lead ? ink.first : ink.second);
			for (const char* key : { "tag", "xref" })
				session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(instance) }, { "key", key }, { "hidden", false } });
			return ink;
		};

		// Unmirrored: tag left, terminals right.
		const std::optional<InstanceLabel> buttonTag = labelOf(session, button, QStringLiteral("tag"));
		TEST_ASSERT(buttonTag && buttonTag->box.right() < originOf(button).x());
		const std::pair<int, int> buttonInk = terminalInk(button);
		TEST_ASSERT_M(buttonInk.second > 20 && buttonInk.first * 10 < buttonInk.second,
					  QStringLiteral("left %1 right %2").arg(buttonInk.first).arg(buttonInk.second).toStdString());

		// Mirrored: tag right, terminals left.
		const std::optional<InstanceLabel> mirroredTag = labelOf(session, mirroredButton, QStringLiteral("tag"));
		TEST_ASSERT(mirroredTag && mirroredTag->box.left() > originOf(mirroredButton).x());
		const std::pair<int, int> mirroredInk = terminalInk(mirroredButton);
		TEST_ASSERT_M(mirroredInk.first > 20 && mirroredInk.second * 10 < mirroredInk.first,
					  QStringLiteral("left %1 right %2").arg(mirroredInk.first).arg(mirroredInk.second).toStdString());

		// The follower: tag left, its "/1.3" right-aligned under the tag, terminals right.
		const std::optional<InstanceLabel> followerTag = labelOf(session, follower, QStringLiteral("tag"));
		const std::optional<InstanceLabel> reference = labelOf(session, follower, QStringLiteral("xref"));
		TEST_ASSERT(followerTag && reference && reference->kind == InstanceLabel::Kind::CrossReference);
		if (!followerTag || !reference)
			return;
		TEST_ASSERT(followerTag->box.right() < originOf(follower).x());
		TEST_ASSERT(reference->box.top() >= followerTag->box.bottom() - 1e-9);
		TEST_COMPARE_F(reference->box.right(), followerTag->box.right(), 1e-6);
		const std::pair<int, int> followerInk = terminalInk(follower);
		TEST_ASSERT_M(followerInk.second > 20 && followerInk.first * 10 < followerInk.second,
					  QStringLiteral("left %1 right %2").arg(followerInk.first).arg(followerInk.second).toStdString());

		// A moved tag keeps its offset (part frame): drawn at the default place plus the offset, turned to the sheet.
		for (const Id instance : { button, mirroredButton })
		{
			const std::optional<InstanceLabel> before = labelOf(session, instance, QStringLiteral("tag"));
			TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(instance) }, { "key", "tag" }, { "x", -0.5 }, { "y", -1 } }).ok);
			TEST_ASSERT(offsetOf(session, instance, QStringLiteral("tag")) == QPointF(-0.5, -1));
			const std::optional<InstanceLabel> after = labelOf(session, instance, QStringLiteral("tag"));
			TEST_ASSERT(before && after);
			if (before && after)
				TEST_ASSERT(samePoint(after->box.topLeft() - before->box.topLeft(),
									  labelOffsetToSheet(*currentBlock(session).instance(instance), QPointF(-0.5, -1))));
		}

		// The follower's tag moved: its "/1.3" goes back beside the drawing, at the drawing's height.
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(follower) }, { "key", "tag" }, { "y", -3 } }).ok);
		const std::optional<InstanceLabel> beside = labelOf(session, follower, QStringLiteral("xref"));
		const QRectF drawing = drawingBounds(session.context().project, *currentBlock(session).instance(follower));
		TEST_ASSERT(beside && beside->box.right() <= drawing.left() + 0.01);
		if (beside)
			TEST_COMPARE_F(beside->box.center().y(), drawing.center().y(), 0.01);
	}

	// A selected coil links its contact mirror always and its tag once moved; a contact links its "/1.3" text; more
	// than one selected element links nothing.
	TEST_FUNCTION(links)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelOffsetsTestHelpers;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const CommandContext& context = session.context();
		const Id coil = firstWithBehaviour(session, QStringLiteral("Coil"));
		TEST_ASSERT(coil != 0);
		std::vector<LabelLink> links = labelLinks(context.project, currentBlock(session), context.sheet, { coil });
		TEST_COMPARE(links.size(), std::size_t(1));
		if (!links.empty())
		{
			TEST_COMPARE(links.front().key, QString("xref"));
			TEST_ASSERT(links.front().line.p1() == QPointF(currentBlock(session).instance(coil)->position));
			TEST_ASSERT(links.front().box.contains(links.front().line.p2()) || links.front().box.adjusted(-1e-9, -1e-9, 1e-9, 1e-9).contains(links.front().line.p2()));
		}
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(coil) }, { "key", "tag" }, { "x", 1 } }).ok);
		links = labelLinks(context.project, currentBlock(session), context.sheet, { coil });
		TEST_COMPARE(links.size(), std::size_t(2));

		// The xref label of the coil is its contact mirror; a press on it finds it.
		const std::optional<InstanceLabel> mirror = labelOf(session, coil, QStringLiteral("xref"));
		TEST_ASSERT(mirror && mirror->kind == InstanceLabel::Kind::ContactMirror);
		if (mirror)
		{
			const std::optional<InstanceLabel> hit = instanceLabelAt(context.project, currentBlock(session), context.sheet, mirror->box.center());
			TEST_ASSERT(hit && hit->instance == coil && hit->key == QStringLiteral("xref"));
		}

		// A contact bound to the coil: its "/1.3".
		Id contact = 0;
		for (const Instance& instance : currentBlock(session).sheet(context.sheet)->instances())
			if (instance.id() != coil && instance.device() == currentBlock(session).instance(coil)->device())
				contact = instance.id();
		TEST_ASSERT(contact != 0);
		const std::vector<LabelLink> contactLinks = labelLinks(context.project, currentBlock(session), context.sheet, { contact });
		TEST_ASSERT(contactLinks.size() == 1 && contactLinks.front().key == QStringLiteral("xref"));
		TEST_ASSERT(labelLinks(context.project, currentBlock(session), context.sheet, { coil, contact }).empty());
	}
};

TEST_INSTANTIATE(TST_labelOffsets);

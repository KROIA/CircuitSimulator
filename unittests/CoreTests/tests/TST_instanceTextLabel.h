// @file TST_instanceTextLabel.h
// @brief Tests of edit.setInstanceText and edit.setLabel (T-116): the cross-reference text `xref` of a part hidden and
// moved, back where the symbol puts it when reset; a label's kind and rotation; one undo step each, none when nothing
// changes; refusals.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_sheetContent.h"

class TST_instanceTextLabel : public UnitTest::Test
{
	TEST_CLASS(TST_instanceTextLabel)
public:
	TST_instanceTextLabel()
		: Test("TST_instanceTextLabel")
	{
		ADD_TEST(TST_instanceTextLabel::setInstanceText);
		ADD_TEST(TST_instanceTextLabel::setLabel);
	}

private:
	TEST_FUNCTION(setInstanceText)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(!currentBlock(session).sheets().front().instances().empty());
		if (currentBlock(session).sheets().front().instances().empty())
			return;
		const Id part = currentBlock(session).sheets().front().instances().front().id();
		const QString key = QStringLiteral("xref");
		const auto textOf = [&]() -> const InstanceText* {
			const Instance* instance = currentBlock(session).instance(part);
			const auto found = instance ? instance->texts.find(key) : std::map<QString, InstanceText>::const_iterator();
			return instance && found != instance->texts.end() ? &found->second : nullptr;
		};
		const int steps = session.undoStack().count();

		// Hidden: one step; the same again changes nothing and adds none.
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(part) }, { "key", key }, { "hidden", true } }).ok);
		TEST_ASSERT(textOf() && textOf()->hidden);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("edit.setInstanceText"));
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(part) }, { "key", key }, { "hidden", true } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);

		// Moved: the offset given changes, the rest stays.
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(part) }, { "key", key }, { "y", 2.5 } }).ok);
		TEST_ASSERT(textOf() && textOf()->hidden && textOf()->offset == QPointF(0, 2.5));
		TEST_COMPARE(session.undoStack().count(), steps + 2);

		// Reset: the entry is removed. Undo walks back.
		TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(part) }, { "key", key }, { "y", 0 }, { "hidden", false } }).ok);
		TEST_ASSERT(textOf() == nullptr);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(textOf() && textOf()->offset == QPointF(0, 2.5));

		// Refused: unknown instance, empty key, an offset out of range.
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", 99999 }, { "key", key }, { "hidden", true } })),
					 QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(part) }, { "key", " " }, { "hidden", true } })),
					 QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(part) }, { "key", key }, { "x", 5000 } })),
					 QString("command.badArgument"));
	}

	TEST_FUNCTION(setLabel)
	{
		TEST_START;
		using namespace SheetContentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id label = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "X1" }, { "x", 84 }, { "y", 0 } });
		TEST_ASSERT(label != 0);
		const int steps = session.undoStack().count();

		TEST_ASSERT(session.run(QStringLiteral("edit.setLabel"), { { "label", qulonglong(label) }, { "kind", "pageReference" } }).ok);
		TEST_COMPARE(currentBlock(session).label(label)->kind, Label::Kind::PageReference);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("edit.setLabel"));
		TEST_ASSERT(session.run(QStringLiteral("edit.setLabel"), { { "label", qulonglong(label) }, { "rotation", 90 } }).ok);
		TEST_COMPARE(currentBlock(session).label(label)->rotation, 90);
		TEST_COMPARE(currentBlock(session).label(label)->kind, Label::Kind::PageReference);
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		// Unchanged: no step.
		TEST_ASSERT(session.run(QStringLiteral("edit.setLabel"), { { "label", qulonglong(label) }, { "rotation", 90 } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(currentBlock(session).label(label)->rotation, 0);

		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setLabel"), { { "label", qulonglong(label) }, { "kind", "flag" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setLabel"), { { "label", qulonglong(label) }, { "rotation", 45 } })), QString("edit.badRotation"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setLabel"), { { "label", 99999 }, { "rotation", 90 } })), QString("edit.unknownElement"));
	}
};

TEST_INSTANTIATE(TST_instanceTextLabel);

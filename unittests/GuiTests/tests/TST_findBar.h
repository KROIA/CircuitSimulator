// @file TST_findBar.h
// @brief The find bar (T-087) on the nested example with a coil Q1 added to the root and to "Delayed light" (A1, A2):
// Ctrl+F (view.find) opens it, "Q1" lists the root hit and both nested ones, the second row opens Delayed light at A1
// and selects and pulses its Q1, Enter in the text field jumps to the current row, Esc closes the bar; a hit in a
// locked block (T-085) carries the lock marker and its jump shows edit.locked in the Messages panel. Unthreaded, no
// sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "TST_messagesPanel.h"
#include "TST_navigation.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QLineEdit>
#include <QListWidget>

namespace FindBarTestHelpers
{
	using namespace CircuitSimulator;

	inline Id taggedInstance(const Definition& block, const QString& tag)
	{
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
				if (const Device* device = block.device(instance.device()); device && device->tag == tag)
					return instance.id();
		return 0;
	}

	inline QStringList rowTexts(const QListWidget& list)
	{
		QStringList texts;
		for (int row = 0; row < list.count(); ++row)
			texts.append(list.item(row)->text());
		return texts;
	}
}

class TST_findBar : public UnitTest::Test
{
	TEST_CLASS(TST_findBar)
public:
	TST_findBar()
		: Test("TST_findBar")
	{
		ADD_TEST(TST_findBar::findAndJump);
	}

private:
	TEST_FUNCTION(findAndJump)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace FindBarTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/nested.csim")));
		const Project& project = session.context().project;
		const QUuid root = project.root;
		const QVariantMap coil{ { "definition", "Contactor / relay coil" }, { "x", 40 }, { "y", 40 } };
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), coil).ok);
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A1" } }).ok);
		const CommandResult placed = session.run(QStringLiteral("edit.place"), coil);
		TEST_ASSERT(placed.ok);
		const Id lightQ1 = Id(placed.data.toULongLong());
		const Definition* rootBlock = project.definition(root);
		TEST_ASSERT(rootBlock != nullptr);
		if (!rootBlock)
			return;
		const Id a1 = taggedInstance(*rootBlock, QStringLiteral("A1"));
		const Id a2 = taggedInstance(*rootBlock, QStringLiteral("A2"));
		const QUuid light = rootBlock->instance(a1) ? rootBlock->instance(a1)->definition : QUuid();
		TEST_ASSERT(project.definition(light) != nullptr);
		if (!project.definition(light))
			return;
		TEST_ASSERT(window.showLocation(root, rootBlock->sheets().front().id()) != nullptr);
		TEST_ASSERT(at(window.sheetView(), root, {}));

		// Ctrl+F opens the bar.
		QAction* findAction = window.actionHub().action(QStringLiteral("view.find"));
		TEST_ASSERT(findAction != nullptr);
		if (!findAction)
			return;
		TEST_COMPARE(findAction->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_F));
		QWidget* bar = window.findChild<QWidget*>(QStringLiteral("findBar"));
		QLineEdit* text = window.findChild<QLineEdit*>(QStringLiteral("findBar.text"));
		QListWidget* list = window.findChild<QListWidget*>(QStringLiteral("findBar.results"));
		TEST_ASSERT(bar && text && list);
		if (!bar || !text || !list)
			return;
		TEST_ASSERT(!bar->isVisible());
		TEST_ASSERT(UnitTest::Gui::triggerAction(findAction));
		TEST_ASSERT(UnitTest::Gui::waitFor([bar]() { return bar->isVisible(); }));

		// The root hit, then Delayed light's Q1 at A1 and at A2.
		TEST_ASSERT(UnitTest::Gui::clearAndType(text, QStringLiteral("Q1")));
		const QString rootName = localized(rootBlock->name, uiLanguage());
		const QString lightName = localized(project.definition(light)->name, uiLanguage());
		TEST_COMPARE(rowTexts(*list), QStringList({ QStringLiteral("Q1 (%1)").arg(rootName), QStringLiteral("A1/Q1 (%1)").arg(lightName),
													   QStringLiteral("A2/Q1 (%1)").arg(lightName) }));
		if (list->count() != 3)
			return;
		TEST_ASSERT(!list->item(1)->data(FindBar::kLockedRole).toBool());

		// A double click on the second row opens A1 -> Q1, selected and pulsed.
		list->scrollToItem(list->item(1));
		TEST_ASSERT(UnitTest::Gui::doubleClickCell(list, 1));
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, &light, a1]() { return at(window.sheetView(), light, { a1 }); }));
		TEST_ASSERT(session.context().block == light && session.context().instancePath == InstancePath{ a1 });
		TEST_ASSERT(session.context().selection == std::vector<Id>{ lightQ1 });
		TEST_COMPARE(window.sheetView().attention(), lightQ1);

		// Enter in the text field jumps to the current row: A2.
		list->setCurrentRow(2);
		TEST_ASSERT(UnitTest::Gui::keyClick(text, Qt::Key_Return));
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, &light, a2]() { return at(window.sheetView(), light, { a2 }); }));
		TEST_COMPARE(window.sheetView().attention(), lightQ1);

		// Esc closes the bar.
		TEST_ASSERT(UnitTest::Gui::keyClick(text, Qt::Key_Escape));
		TEST_ASSERT(UnitTest::Gui::waitFor([bar]() { return !bar->isVisible(); }));

		// A locked block: its rows carry the lock marker, and a jump shows edit.locked instead of opening it.
		TEST_ASSERT(window.showLocation(root, rootBlock->sheets().front().id()) != nullptr);
		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", "Delayed light" } }).ok);
		TEST_ASSERT(UnitTest::Gui::triggerAction(findAction));
		TEST_ASSERT(UnitTest::Gui::waitFor([bar]() { return bar->isVisible(); }));
		TEST_COMPARE(text->text(), QStringLiteral("Q1"));
		TEST_COMPARE(list->count(), 3);
		if (list->count() != 3)
			return;
		TEST_ASSERT(!list->item(0)->data(FindBar::kLockedRole).toBool());
		TEST_ASSERT(list->item(1)->data(FindBar::kLockedRole).toBool());
		TEST_ASSERT(!list->item(1)->icon().isNull());
		TEST_ASSERT(!window.findBar().activate(1));
		TEST_ASSERT(at(window.sheetView(), root, {}));
		TEST_ASSERT(MessagesPanelTestHelpers::rowOf(QStringLiteral("edit.locked")) >= 0);
		// The root hit still opens.
		TEST_ASSERT(window.findBar().activate(0));
		TEST_ASSERT(at(window.sheetView(), root, {}));
	}
};

TEST_INSTANTIATE(TST_findBar);

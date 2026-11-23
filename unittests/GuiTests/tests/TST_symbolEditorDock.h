// @file TST_symbolEditorDock.h
// @brief The symbol editor's pages in the Properties dock (T-143): the dock follows the active centre tab. A sheet tab
// shows the part form, a symbol editor tab its own pages (Symbol, Rules, Parameters, Actions, Info), two editors each
// their own definition's; a page keeps its current page across tab switches; an edit on a page is still one undo
// step; closing the symbol tabs gives the dock back to the sheet form. The dock shows by itself the first time an
// editor opens while it is hidden, not again once the user hid it. MainWindow, unthreaded; synthetic input in a
// ForeignInputGuard, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_propertiesPanel.h"
#include "tests/TST_symbolEditorPages.h"
#include <QApplication>
#include <QDockWidget>
#include <QLineEdit>
#include <QPointer>
#include <QTabWidget>
#include <iterator>
#include <string>

namespace SymbolEditorDockTestHelpers
{
	using namespace CircuitSimulator;

	// Makes `page` the current tab of its group, as a click on its tab does.
	inline bool showTab(MainWindow& window, QWidget* page)
	{
		QTabWidget* group = page ? window.centreArea().groupOf(page) : nullptr;
		if (!group)
			return false;
		group->setCurrentIndex(group->indexOf(page));
		QApplication::processEvents();
		return group->currentWidget() == page;
	}

	// The editor's pages are in the Properties dock, shown, in the order Symbol, Rules, Parameters, Actions, Info.
	inline bool pagesInDock(MainWindow& window, SymbolEditor& editor)
	{
		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>(QStringLiteral("dock.properties"));
		QTabWidget* tabs = UnitTest::Gui::find<QTabWidget>(editor.objectName() + QStringLiteral(".pages"));
		if (!dock || !tabs || !dock->isAncestorOf(tabs) || window.propertiesContent() != editor.panel() || !tabs->isVisible())
			return false;
		const char* const pages[] = { ".page.symbol", ".page.rules", ".page.parameters", ".page.actions", ".page.info" };
		if (tabs->count() != int(std::size(pages)))
			return false;
		for (int k = 0; k < tabs->count(); ++k)
		{
			QWidget* page = UnitTest::Gui::find<QWidget>(editor.objectName() + QString::fromLatin1(pages[k]));
			if (!page || !(tabs->widget(k) == page || tabs->widget(k)->isAncestorOf(page)))
				return false;
		}
		return true;
	}

	// The sheet's part form shows the tag `tag`.
	inline bool partFormShows(MainWindow& window, const QString& tag)
	{
		if (window.propertiesContent() != &window.propertiesPanel())
			return false;
		QLineEdit* field = PropertiesPanelTestHelpers::waitFind<QLineEdit>(QStringLiteral("properties.tag"));
		return field && field->isVisible() && field->text() == tag;
	}

	inline QString englishName(MainWindow& window, const QUuid& definition)
	{
		const Definition* stored = window.session().context().project.definition(definition);
		return stored ? localized(stored->name, "en") : QString();
	}
}

class TST_symbolEditorDock : public UnitTest::Test
{
	TEST_CLASS(TST_symbolEditorDock)
public:
	TST_symbolEditorDock()
		: Test("TST_symbolEditorDock")
	{
		ADD_TEST(TST_symbolEditorDock::dockFollowsTheTab);
		ADD_TEST(TST_symbolEditorDock::dockShowsOnce);
	}

private:
	// The latch with K1 selected and two Load parts in symbol editors: switching tabs switches the dock between the
	// part form and each editor's own pages; renaming on the Info page is one step and undoes; closing the editors
	// returns the dock to the part form.
	TEST_FUNCTION(dockFollowsTheTab)
	{
		TEST_START;
		using namespace SymbolEditorDockTestHelpers;
		using namespace SymbolEditorPagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(PropertiesPanelTestHelpers::openLatch(window));
		SheetView* sheet = &window.sheetView();
		const Instance* k1 = PropertiesPanelTestHelpers::instanceOf(window, QStringLiteral("K1"), true);
		TEST_ASSERT(k1 != nullptr);
		if (!k1)
			return;
		window.session().setSelection({ k1->id() });
		TEST_ASSERT(partFormShows(window, QStringLiteral("K1")));

		const QUuid first = newPart(window, QStringLiteral("Dock lamp A"), QStringLiteral("Load"));
		const QUuid second = newPart(window, QStringLiteral("Dock lamp B"), QStringLiteral("Load"));
		TEST_ASSERT(!first.isNull() && !second.isNull());
		QPointer<SymbolEditor> a = openEditor(window, first);
		TEST_ASSERT(a != nullptr);
		if (!a)
			return;
		TEST_ASSERT(window.activePage() == a);
		TEST_ASSERT(pagesInDock(window, *a));
		TEST_ASSERT_M(a->canvas().width() == a->width(), "the canvas takes the tab's full width");

		// Sheet tab: the part form; symbol tab: the pages again.
		TEST_ASSERT(showTab(window, sheet));
		TEST_ASSERT(partFormShows(window, QStringLiteral("K1")));
		TEST_ASSERT(!a->panel()->isVisible());
		TEST_ASSERT(showTab(window, a));
		TEST_ASSERT(pagesInDock(window, *a));

		// The current page stays across tab switches.
		TEST_ASSERT(showEditorPage(*a, QStringLiteral(".page.info")));
		QTabWidget* aTabs = UnitTest::Gui::find<QTabWidget>(a->objectName() + QStringLiteral(".pages"));
		const int infoIndex = aTabs ? aTabs->currentIndex() : -1;
		TEST_ASSERT(showTab(window, sheet));
		TEST_ASSERT(showTab(window, a));
		TEST_ASSERT(aTabs && aTabs->currentIndex() == infoIndex);

		// Renaming on the Info page: one step, undone by one undo.
		QLineEdit* aName = UnitTest::Gui::find<QLineEdit>(a->objectName() + QStringLiteral(".info.name.en"));
		TEST_ASSERT(aName != nullptr && aName->isVisible());
		if (aName)
		{
			const int base = steps(window);
			TEST_ASSERT(UnitTest::Gui::clearAndType(aName, QStringLiteral("Dock lamp A2")));
			TEST_ASSERT(UnitTest::Gui::keyClick(aName, Qt::Key_Return));
			QApplication::processEvents();
			TEST_COMPARE(steps(window), base + 1);
			TEST_COMPARE(englishName(window, first), QStringLiteral("Dock lamp A2"));
			// Undo from the canvas: a focused field keeps its text through a refresh (SymbolInfoPage).
			a->canvas().setFocus(Qt::OtherFocusReason);
			QApplication::processEvents();
			TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
			QApplication::processEvents();
			TEST_COMPARE(steps(window), base);
			TEST_COMPARE(englishName(window, first), QStringLiteral("Dock lamp A"));
			TEST_COMPARE(aName->text(), QStringLiteral("Dock lamp A"));
		}

		// A second editor shows its own definition's pages; the first one's again on its tab.
		QPointer<SymbolEditor> b = openEditor(window, second);
		TEST_ASSERT(b != nullptr && b != a);
		if (!b)
			return;
		TEST_ASSERT(pagesInDock(window, *b));
		TEST_ASSERT(!a->panel()->isVisible());
		TEST_ASSERT(showEditorPage(*b, QStringLiteral(".page.info")));
		QLineEdit* bName = UnitTest::Gui::find<QLineEdit>(b->objectName() + QStringLiteral(".info.name.en"));
		TEST_ASSERT(bName && bName->isVisible() && bName->text() == QStringLiteral("Dock lamp B"));
		TEST_ASSERT(showTab(window, a));
		TEST_ASSERT(pagesInDock(window, *a));
		TEST_ASSERT(aName && aName->isVisible() && aName->text() == QStringLiteral("Dock lamp A"));
		TEST_ASSERT(showTab(window, sheet));
		TEST_ASSERT(partFormShows(window, QStringLiteral("K1")));

		// Closing the symbol tabs (unchanged: no prompt) gives the dock back to the part form.
		TEST_ASSERT(showTab(window, b));
		emit window.centreArea().closeRequested(b);
		QApplication::processEvents();
		TEST_ASSERT(window.symbolEditors().editor(second) == nullptr);
		TEST_ASSERT(showTab(window, a));
		TEST_ASSERT(pagesInDock(window, *a));
		emit window.centreArea().closeRequested(a);
		QApplication::processEvents();
		TEST_ASSERT(window.symbolEditors().editor(first) == nullptr);
		TEST_ASSERT(window.symbolEditors().editors().empty());
		TEST_ASSERT(partFormShows(window, QStringLiteral("K1")));
		window.session().setSelection({});
	}

	// A new window has the dock hidden: the first symbol editor shows it; once the user hid it, the next editor leaves
	// it hidden (its pages are still the dock's content).
	TEST_FUNCTION(dockShowsOnce)
	{
		TEST_START;
		using namespace SymbolEditorDockTestHelpers;
		using namespace SymbolEditorPagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SymbolEditorTestHelpers::newProject(window));
		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>(QStringLiteral("dock.properties"));
		TEST_ASSERT(dock && dock->isHidden());
		if (!dock)
			return;
		const QUuid first = newPart(window, QStringLiteral("Shown lamp"), QStringLiteral("Load"));
		SymbolEditor* a = openEditor(window, first);
		TEST_ASSERT(a != nullptr);
		if (!a)
			return;
		TEST_ASSERT(dock->isVisible());
		TEST_ASSERT(pagesInDock(window, *a));

		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.properties"), { { "visible", false } }).ok);
		QApplication::processEvents();
		const QUuid second = newPart(window, QStringLiteral("Hidden lamp"), QStringLiteral("Load"));
		SymbolEditor* b = openEditor(window, second);
		TEST_ASSERT(b != nullptr);
		if (!b)
			return;
		TEST_ASSERT(dock->isHidden());
		TEST_ASSERT(window.propertiesContent() == b->panel());
	}
};

TEST_INSTANTIATE(TST_symbolEditorDock);

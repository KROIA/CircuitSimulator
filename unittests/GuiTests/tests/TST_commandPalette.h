// @file TST_commandPalette.h
// @brief The command palette (T-207) on the latch example: Ctrl+Shift+P (view.commandPalette, a registry default
// shortcut) opens it; "rot" lists Rotate first and Enter rotates the selection; while simulating only enabled commands
// are listed; "@K1" jumps from another sheet to K1 and pulses it; "+lamp" arms the place tool with the lamp; Esc closes
// it and gives the focus back to the view; the German titles match German input. The keys go to the text field only
// (keyboard-operable). Unthreaded, no sleeps; the palette is closed at the end of every test.
#pragma once

#include "CircuitSimulator.h"
#include "TST_translations.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include <QAction>
#include <QLineEdit>
#include <QTreeWidget>

namespace CommandPaletteTestHelpers
{
	using namespace CircuitSimulator;

	// Opens the latch example, unthreaded, and selects K1's coil; its id, 0 on failure.
	inline Id openLatchAndSelectK1(MainWindow& window)
	{
		window.session().setThreaded(false);
		if (!window.openProject(QStringLiteral(":/examples/latch.csim")))
			return 0;
		const std::optional<QPointF> k1 = window.sheetView().viewportPosition(QStringLiteral("K1"));
		const Id element = k1 ? window.sheetView().elementAt(*k1) : 0;
		if (element != 0)
			window.session().setSelection({ element });
		return element;
	}

	inline int rotationOf(MainWindow& window, Id element)
	{
		const Definition* block = window.session().context().project.definition(window.session().context().block);
		const Instance* instance = block ? block->instance(element) : nullptr;
		return instance ? instance->rotation : -1;
	}

	// Opens the palette with its shortcut, as Qt routes the key from the current view.
	inline bool openPalette(MainWindow& window)
	{
		CommandPalette& palette = window.commandPalette();
		KeyRoutingTestHelpers::pressKey(window, window.sheetView(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));
		return UnitTest::Gui::waitFor([&palette]() { return palette.isVisible() && palette.textField().hasFocus(); });
	}

	// The command ids (or keys) of the listed rows, in order.
	inline QStringList keys(CommandPalette& palette)
	{
		QStringList list;
		for (int row = 0; row < palette.results().topLevelItemCount(); ++row)
			list.append(palette.results().topLevelItem(row)->data(0, CommandPalette::kKeyRole).toString());
		return list;
	}

	inline QString firstTitle(CommandPalette& palette)
	{
		return palette.results().topLevelItemCount() > 0 ? palette.results().topLevelItem(0)->text(0) : QString();
	}

	// Closes the palette if a failed assertion left it open.
	struct ClosePalette
	{
		CommandPalette& palette;
		~ClosePalette() { palette.dismiss(); }
	};
}

class TST_commandPalette : public UnitTest::Test
{
	TEST_CLASS(TST_commandPalette)
public:
	TST_commandPalette()
		: Test("TST_commandPalette")
	{
		ADD_TEST(TST_commandPalette::rotateBySearch);
		ADD_TEST(TST_commandPalette::disabledHiddenWhileSimulating);
		ADD_TEST(TST_commandPalette::jumpToDevice);
		ADD_TEST(TST_commandPalette::placePart);
		ADD_TEST(TST_commandPalette::escapeCloses);
		ADD_TEST(TST_commandPalette::germanTitles);
		ADD_TEST(TST_commandPalette::fuzzyScore);
	}

private:
	TEST_FUNCTION(rotateBySearch)
	{
		TEST_START;
		using namespace CommandPaletteTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		CommandPalette& palette = window.commandPalette();
		const ClosePalette closer{ palette };
		QAction* action = window.actionHub().action(QStringLiteral("view.commandPalette"));
		TEST_ASSERT(action != nullptr);
		if (!action)
			return;
		TEST_COMPARE(action->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));
		{
			// A setting like every command shortcut: rebinding it applies at once.
			const QString id = QStringLiteral("view.commandPalette");
			const struct Reset
			{
				QString id;
				~Reset() { AppSettingsStore::instance().resetShortcut(id); }
			} reset{ id };
			const QKeySequence other(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_P);
			TEST_ASSERT(AppSettingsStore::instance().setShortcut(id, other));
			TEST_COMPARE(action->shortcut(), other);
		}
		TEST_COMPARE(action->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));
		TEST_ASSERT(window.findChild<QWidget*>(QStringLiteral("ribbon.view.commandPalette")) != nullptr);	// the menu entry
		const Id k1 = openLatchAndSelectK1(window);
		TEST_ASSERT(k1 != 0);
		const int before = rotationOf(window, k1);
		TEST_ASSERT(openPalette(window));
		TEST_COMPARE(palette.objectName(), QStringLiteral("dialog.commandPalette"));

		TEST_ASSERT(UnitTest::Gui::type(&palette.textField(), QStringLiteral("rot")));
		const QStringList found = keys(palette);
		TEST_ASSERT(!found.isEmpty());
		TEST_COMPARE(found.value(0), QStringLiteral("edit.rotate"));
		TEST_COMPARE(firstTitle(palette), QStringLiteral("Rotate"));
		TEST_COMPARE(palette.results().topLevelItem(0)->text(1), window.actionHub().action(QStringLiteral("edit.rotate"))->shortcut().toString(QKeySequence::NativeText));

		// Enter runs it on the selection; the palette closes and the view has the focus again.
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Return));
		TEST_ASSERT(UnitTest::Gui::waitFor([&palette]() { return !palette.isVisible(); }));
		TEST_COMPARE(rotationOf(window, k1), (before + 90) % 360);
		TEST_ASSERT(ForeignInputGuardTestHelpers::waitForFocus(&window.sheetView()));
		// It is the most recently used command now: first in the empty list.
		TEST_COMPARE(window.actionHub().recentCommands().value(0), QStringLiteral("edit.rotate"));
		TEST_ASSERT(openPalette(window));
		TEST_COMPARE(keys(palette).value(0), QStringLiteral("edit.rotate"));
		// Down and Up move the current row from the text field.
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Down));
		TEST_COMPARE(palette.results().currentIndex().row(), 1);
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Up));
		TEST_COMPARE(palette.results().currentIndex().row(), 0);
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Escape));
		TEST_ASSERT(!palette.isVisible());
	}

	TEST_FUNCTION(disabledHiddenWhileSimulating)
	{
		TEST_START;
		using namespace CommandPaletteTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		CommandPalette& palette = window.commandPalette();
		const ClosePalette closer{ palette };
		TEST_ASSERT(openLatchAndSelectK1(window) != 0);
		TEST_ASSERT(openPalette(window));
		TEST_ASSERT(keys(palette).contains(QStringLiteral("edit.rotate")));
		TEST_ASSERT(!keys(palette).contains(QStringLiteral("sim.stop")));
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Escape));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(window.session().context().simulating());
		TEST_ASSERT(openPalette(window));
		const QStringList listed = keys(palette);
		TEST_ASSERT(listed.contains(QStringLiteral("sim.stop")));
		for (const char* hidden : { "edit.rotate", "edit.mirror", "edit.delete", "sim.start" })
			TEST_ASSERT_M(!listed.contains(QString::fromLatin1(hidden)), std::string(hidden) + " is hidden while simulating");
		for (const QString& id : listed)
			TEST_ASSERT_M(window.actionHub().isEnabled(id), id.toStdString() + " is enabled");
		TEST_ASSERT(UnitTest::Gui::type(&palette.textField(), QStringLiteral("rot")));
		TEST_ASSERT(!keys(palette).contains(QStringLiteral("edit.rotate")));
		// No parts while the place tool is disabled.
		TEST_ASSERT(UnitTest::Gui::clearAndType(&palette.textField(), QStringLiteral("+lamp")));
		TEST_COMPARE(palette.results().topLevelItemCount(), 0);
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Escape));
		TEST_ASSERT(!palette.isVisible());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
	}

	TEST_FUNCTION(jumpToDevice)
	{
		TEST_START;
		using namespace CommandPaletteTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		CommandPalette& palette = window.commandPalette();
		const ClosePalette closer{ palette };
		TEST_ASSERT(openLatchAndSelectK1(window) != 0);
		const QUuid root = session.context().project.root;
		const Id first = window.sheetView().sheet();
		// A second sheet, shown in the view: K1 is on the other one.
		const CommandResult added = session.run(QStringLiteral("sheet.add"));
		TEST_ASSERT(added.ok);
		const Id second = Id(added.data.toULongLong());
		TEST_ASSERT(window.showLocation(root, second) != nullptr);
		TEST_COMPARE(window.sheetView().sheet(), second);
		session.setSelection({});

		TEST_ASSERT(openPalette(window));
		TEST_ASSERT(UnitTest::Gui::type(&palette.textField(), QStringLiteral("@K1")));
		TEST_ASSERT(palette.results().topLevelItemCount() >= 1);
		if (palette.results().topLevelItemCount() < 1)
			return;
		TEST_COMPARE(palette.results().topLevelItem(0)->data(0, CommandPalette::kKindRole).toInt(), int(CommandPalette::Kind::Device));
		TEST_ASSERT(palette.results().topLevelItem(0)->text(0).startsWith(QStringLiteral("K1 ")));
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Return));
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, first]() { return window.sheetView().sheet() == first; }));
		TEST_ASSERT(!palette.isVisible());
		TEST_ASSERT(!session.context().selection.empty());
		const Id pulsed = window.sheetView().attention();
		TEST_ASSERT(pulsed != 0);
		const Definition* block = session.context().project.definition(root);
		const Instance* instance = block ? block->instance(pulsed) : nullptr;
		const Device* device = instance ? block->device(instance->device()) : nullptr;
		TEST_ASSERT(device != nullptr && device->tag == QStringLiteral("K1"));
	}

	TEST_FUNCTION(placePart)
	{
		TEST_START;
		using namespace CommandPaletteTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		CommandPalette& palette = window.commandPalette();
		const ClosePalette closer{ palette };
		TEST_ASSERT(openLatchAndSelectK1(window) != 0);
		TEST_ASSERT(openPalette(window));
		TEST_ASSERT(UnitTest::Gui::type(&palette.textField(), QStringLiteral("+lamp")));
		TEST_ASSERT(palette.results().topLevelItemCount() >= 1);
		if (palette.results().topLevelItemCount() < 1)
			return;
		TEST_COMPARE(palette.results().topLevelItem(0)->data(0, CommandPalette::kKindRole).toInt(), int(CommandPalette::Kind::Part));
		// Library names show in uiLanguage() (the locale's without translators); the English name matches as well.
		TEST_ASSERT(firstTitle(palette) == QStringLiteral("Lamp") || firstTitle(palette) == QStringLiteral("Meldeleuchte"));
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Return));
		TEST_ASSERT(!palette.isVisible());
		PlaceTool* place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr);
		if (!place)
			return;
		const Definition* lamp = nullptr;
		for (const Project& library : window.session().context().libraries)
			if (const Definition* found = library.definition(place->definition()))
				lamp = found;
		TEST_ASSERT(lamp != nullptr && localized(lamp->name, QStringLiteral("en")) == QStringLiteral("Lamp"));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);
	}

	TEST_FUNCTION(escapeCloses)
	{
		TEST_START;
		using namespace CommandPaletteTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		CommandPalette& palette = window.commandPalette();
		const ClosePalette closer{ palette };
		TEST_ASSERT(!palette.isVisible());
		TEST_ASSERT(openPalette(window));
		TEST_ASSERT(palette.geometry().top() >= 0 && palette.width() <= CommandPalette::kMaxWidth);
		TEST_ASSERT(UnitTest::Gui::type(&palette.textField(), QStringLiteral("zoom")));
		TEST_ASSERT(palette.results().topLevelItemCount() > 0);
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Escape));
		TEST_ASSERT(UnitTest::Gui::waitFor([&palette]() { return !palette.isVisible(); }));
		TEST_ASSERT(ForeignInputGuardTestHelpers::waitForFocus(&window.sheetView()));
		// Esc with the focus in the list closes it too; the focus moving elsewhere in the window as well.
		TEST_ASSERT(openPalette(window));
		palette.results().setFocus();
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.results(), Qt::Key_Escape));
		TEST_ASSERT(!palette.isVisible());
		TEST_ASSERT(openPalette(window));
		window.sheetView().setFocus(Qt::OtherFocusReason);
		TEST_ASSERT(UnitTest::Gui::waitFor([&palette]() { return !palette.isVisible(); }));
	}

	TEST_FUNCTION(germanTitles)
	{
		TEST_START;
		using namespace CommandPaletteTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		const TranslationsGuiTestHelpers::TranslatorGuard translators;

		TEST_ASSERT(installTranslators(QStringLiteral("de")));
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		CommandPalette& palette = window.commandPalette();
		const ClosePalette closer{ palette };
		const Id k1 = openLatchAndSelectK1(window);
		TEST_ASSERT(k1 != 0);
		const int before = rotationOf(window, k1);
		TEST_ASSERT(openPalette(window));
		TEST_COMPARE(palette.textField().placeholderText(), QStringLiteral("Befehl; @ BMK; + Bibliotheksbauteil"));
		TEST_ASSERT(UnitTest::Gui::type(&palette.textField(), QStringLiteral("dreh")));
		TEST_COMPARE(keys(palette).value(0), QStringLiteral("edit.rotate"));
		TEST_COMPARE(firstTitle(palette), QStringLiteral("Drehen"));
		TEST_ASSERT(UnitTest::Gui::clearAndType(&palette.textField(), QStringLiteral("befehlspalette")));
		TEST_ASSERT(keys(palette).isEmpty());	// the palette does not list itself
		TEST_ASSERT(UnitTest::Gui::clearAndType(&palette.textField(), QStringLiteral("+meldel")));
		TEST_COMPARE(firstTitle(palette), QStringLiteral("Meldeleuchte"));
		TEST_ASSERT(UnitTest::Gui::clearAndType(&palette.textField(), QStringLiteral("dreh")));
		TEST_ASSERT(UnitTest::Gui::keyClick(&palette.textField(), Qt::Key_Return));
		TEST_ASSERT(!palette.isVisible());
		TEST_COMPARE(rotationOf(window, k1), (before + 90) % 360);
		TEST_COMPARE(window.actionHub().action(QStringLiteral("view.commandPalette"))->text(), QStringLiteral("Befehlspalette"));
	}

	TEST_FUNCTION(fuzzyScore)
	{
		TEST_START;
		using CircuitSimulator::CommandPalette;
		TEST_COMPARE(CommandPalette::fuzzyScore(QString(), QStringLiteral("Rotate")), 0);
		TEST_COMPARE(CommandPalette::fuzzyScore(QStringLiteral("xyz"), QStringLiteral("Rotate")), -1);
		TEST_ASSERT(CommandPalette::fuzzyScore(QStringLiteral("zi"), QStringLiteral("Zoom In")) > CommandPalette::fuzzyScore(QStringLiteral("zi"), QStringLiteral("Fit Size")));
		TEST_ASSERT(CommandPalette::fuzzyScore(QStringLiteral("zoom in"), QStringLiteral("Zoom In")) > 0);
		TEST_ASSERT(CommandPalette::fuzzyScore(QStringLiteral("ROT"), QStringLiteral("Rotate")) > CommandPalette::fuzzyScore(QStringLiteral("rot"), QStringLiteral("Protection")));
	}
};

TEST_INSTANTIATE(TST_commandPalette);

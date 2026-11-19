// @file TST_libraryUpdateUi.h
// @brief Update from library (T-084) on the fixture unittests/fixtures/nestedSlice.csim: "Light" exported to a library
// in a temp library folder, placed into a saved project; a newer revision of it in the library prompts when the
// project is opened, Update replaces it in one undo step, Stay is not asked again until the next revision, and
// Tools -> Update from library lists it regardless. Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "TST_libraryUi.h"
#include "TST_navigation.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QPushButton>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeWidget>

namespace LibraryUpdateUiTestHelpers
{
	using namespace CircuitSimulator;

	// The shown update dialog of `window`; null when none is open. Closed ones are deleted first.
	inline UpdateFromLibraryDialog* shownDialog(MainWindow& window)
	{
		QApplication::processEvents();
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		for (UpdateFromLibraryDialog* dialog : window.findChildren<UpdateFromLibraryDialog*>(QStringLiteral("dialog.updateFromLibrary")))
			if (dialog->isVisible())
				return dialog;
		return nullptr;
	}

	// Writes revision `revision` of `definition` into the library file: a new title, locked, a change note.
	inline bool bump(const QString& file, const QUuid& definition, int revision)
	{
		Project library;
		Diagnostic problem;
		if (!loadLibrary(file, library, problem))
			return false;
		Definition* block = library.definition(definition);
		if (!block)
			return false;
		block->revision = revision;
		block->locked = true;
		block->appearance.title = { { QStringLiteral("en"), QStringLiteral("Light %1").arg(revision) } };
		block->changeNotes.push_back(ChangeNote{ revision, { { QStringLiteral("en"), QStringLiteral("Note %1").arg(revision) } }, {} });
		return saveProject(file, library, problem, false);
	}

	// Opens `project` through the session; the check runs from the event loop.
	inline bool open(MainWindow& window, const QString& project)
	{
		return window.session().run(QStringLiteral("file.open"), { { "path", project } }).ok;
	}

	inline bool click(UpdateFromLibraryDialog& dialog, const char* name)
	{
		QPushButton* button = dialog.findChild<QPushButton*>(QString::fromLatin1(name));
		if (!button || !button->isEnabled())
			return false;
		button->click();
		return true;
	}
}

class TST_libraryUpdateUi : public UnitTest::Test
{
	TEST_CLASS(TST_libraryUpdateUi)
public:
	TST_libraryUpdateUi()
		: Test("TST_libraryUpdateUi")
	{
		ADD_TEST(TST_libraryUpdateUi::newerRevisionPromptsUpdateAndStay);
	}

private:
	TEST_FUNCTION(newerRevisionPromptsUpdateAndStay)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryUiTestHelpers;
		using namespace LibraryUpdateUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		QFile::remove(QDir(AppSettingsStore::directory()).filePath(QStringLiteral("libraryStay.json")));
		LibraryFolders folders(QStringList{});
		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		QString file;
		TEST_ASSERT(prepare(window, ids, folder.path(), file));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.place"), { { "definition", idText(ids.light) }, { "x", 20 }, { "y", 10 } }).ok);
		const Id placed = rootInstanceOf(window, ids.light);
		TEST_ASSERT(placed != 0);
		const QString project = QDir(folder.path()).filePath(QStringLiteral("consumer.csim"));
		TEST_ASSERT(window.session().run(QStringLiteral("file.save"), { { "path", project } }).ok);

		// Opened while the library has the same revision: no prompt.
		TEST_ASSERT(open(window, project));
		TEST_ASSERT(shownDialog(window) == nullptr);

		// Revision 2 in the library: opening prompts with the definition and its change note.
		TEST_ASSERT(bump(file, ids.light, 2));
		TEST_ASSERT(open(window, project));
		UpdateFromLibraryDialog* dialog = shownDialog(window);
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_COMPARE(dialog->list().topLevelItemCount(), 1);
		QTreeWidgetItem* item = dialog->list().topLevelItem(0);
		TEST_COMPARE(item->data(0, UpdateFromLibraryDialog::kDefinitionRole).toString(), idText(ids.light));
		TEST_COMPARE(item->data(0, UpdateFromLibraryDialog::kOfferedRole).toInt(), 2);
		TEST_COMPARE(item->text(1), QStringLiteral("Lights"));
		TEST_ASSERT(item->childCount() == 1 && item->child(0)->text(0).contains(QStringLiteral("Note 2")));

		// Update: the library's revision in one undo step; the instance stays.
		const int steps = window.session().undoStack().count();
		TEST_ASSERT(click(*dialog, "updateFromLibrary.update"));
		TEST_ASSERT(shownDialog(window) == nullptr);
		const Definition* light = window.session().context().project.definition(ids.light);
		TEST_ASSERT(light && light->revision == 2 && light->origin.revision == 2 && light->locked);
		TEST_ASSERT(light && localized(light->appearance.title, QStringLiteral("en")) == QStringLiteral("Light 2"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_COMPARE(rootInstanceOf(window, ids.light), placed);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		light = window.session().context().project.definition(ids.light);
		TEST_ASSERT(light && light->revision == 1 && !light->locked);

		// Stay: the saved project (revision 1) prompts again; after Stay it does not, until revision 3.
		TEST_ASSERT(open(window, project));
		dialog = shownDialog(window);
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(click(*dialog, "updateFromLibrary.stay"));
		TEST_ASSERT(shownDialog(window) == nullptr);
		TEST_ASSERT(UpdateFromLibraryDialog::stayed(ids.light, 2) && !UpdateFromLibraryDialog::stayed(ids.light, 3));
		TEST_ASSERT(open(window, project));
		TEST_ASSERT(shownDialog(window) == nullptr);
		TEST_ASSERT(window.session().context().project.definition(ids.light)->revision == 1);

		// Tools -> Update from library lists it all the same; Close changes nothing.
		QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.library.update"));
		TEST_ASSERT(button && button->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("library.update"))));
		dialog = shownDialog(window);
		TEST_ASSERT(dialog != nullptr && dialog->list().topLevelItemCount() == 1);
		if (!dialog)
			return;
		TEST_ASSERT(click(*dialog, "updateFromLibrary.close"));
		TEST_ASSERT(shownDialog(window) == nullptr);
		TEST_ASSERT(window.session().context().project.definition(ids.light)->revision == 1);

		// Revision 3: asked again, with the notes of revisions 2 and 3.
		TEST_ASSERT(bump(file, ids.light, 3));
		TEST_ASSERT(open(window, project));
		dialog = shownDialog(window);
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_COMPARE(dialog->list().topLevelItem(0)->data(0, UpdateFromLibraryDialog::kOfferedRole).toInt(), 3);
		TEST_COMPARE(dialog->list().topLevelItem(0)->childCount(), 2);
		TEST_ASSERT(click(*dialog, "updateFromLibrary.close"));
		TEST_ASSERT(shownDialog(window) == nullptr);
	}
};

TEST_INSTANTIATE(TST_libraryUpdateUi);

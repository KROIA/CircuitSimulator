// @file TST_replaceRenumberUi.h
// @brief Find and replace, renumber dialog (T-117; B9, C6): the find bar's Replace All with only the Labels scope
// changes both labels and not the text graphic in one undo step; Replace changes the current row only; a tag replaced
// off the IEC 81346-2 scheme shows the edit.unusualTag note in findBar.note until the next action. Tools > Renumber
// opens dialog.renumber, whose preview lists the tags that change without changing anything; OK renumbers in one undo
// step and undo restores the tags. MainWindow with a new project, unthreaded; no synthetic input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QAbstractButton>
#include <QAction>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>

namespace ReplaceRenumberUiTestHelpers
{
	using namespace CircuitSimulator;

	inline const Definition& rootBlock(MainWindow& window)
	{
		const Project& project = window.session().context().project;
		return *project.definition(project.root);
	}

	inline bool newProject(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.session().run(QStringLiteral("file.new")).ok;
	}

	inline Id runForId(ProjectSession& session, const QString& command, const QVariantMap& args)
	{
		const CommandResult result = session.run(command, args);
		return result.ok ? Id(result.data.toULongLong()) : 0;
	}

	inline Id place(ProjectSession& session, const QString& part, int x, int y)
	{
		return runForId(session, QStringLiteral("edit.place"), { { "definition", part }, { "x", x }, { "y", y } });
	}

	inline QString tagOf(MainWindow& window, Id instance)
	{
		const Definition& block = rootBlock(window);
		const Instance* placed = block.instance(instance);
		const Device* device = placed ? block.device(placed->device()) : nullptr;
		return device ? device->tag : QString();
	}

	// Opens the find bar through view.find and sets the find text, replace text and the checked scopes.
	inline bool prepareFindBar(MainWindow& window, const QString& find, const QString& replace, const QStringList& scopes)
	{
		QAction* action = window.actionHub().action(QStringLiteral("view.find"));
		if (!action || !UnitTest::Gui::triggerAction(action) || !UnitTest::Gui::waitFor([&window]() { return window.findBar().isVisible(); }))
			return false;
		for (const char* scope : { "tags", "labels", "texts" })
		{
			QCheckBox* box = window.findChild<QCheckBox*>(QStringLiteral("findBar.scope.") + QLatin1String(scope));
			if (!box)
				return false;
			box->setChecked(scopes.contains(QLatin1String(scope)));
		}
		window.findBar().textField().setText(find);
		window.findBar().replaceField().setText(replace);
		return true;
	}
}

class TST_replaceRenumberUi : public UnitTest::Test
{
	TEST_CLASS(TST_replaceRenumberUi)
public:
	TST_replaceRenumberUi()
		: Test("TST_replaceRenumberUi")
	{
		ADD_TEST(TST_replaceRenumberUi::replaceAllInLabels);
		ADD_TEST(TST_replaceRenumberUi::unusualTagNote);
		ADD_TEST(TST_replaceRenumberUi::renumberAndUndo);
	}

private:
	TEST_FUNCTION(replaceAllInLabels)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReplaceRenumberUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		const Id l1 = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "L+" }, { "x", 10 }, { "y", 10 } });
		const Id l2 = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "L+" }, { "x", 30 }, { "y", 10 } });
		const Id text = runForId(session, QStringLiteral("edit.addGraphic"), { { "shape", QVariantMap{ { "type", "text" }, { "at", "40,4" }, { "text", "Supply L+" } } } });
		TEST_ASSERT(l1 && l2 && text);
		TEST_ASSERT(prepareFindBar(window, QStringLiteral("l+"), QStringLiteral("24V"), { QStringLiteral("labels") }));
		QPushButton* replaceAll = window.findChild<QPushButton*>(QStringLiteral("findBar.replaceAll"));
		QPushButton* replace = window.findChild<QPushButton*>(QStringLiteral("findBar.replace"));
		TEST_ASSERT(replaceAll && replace);
		if (!replaceAll || !replace)
			return;
		QListWidget& hits = window.findBar().results();
		TEST_COMPARE(hits.count(), 3);	// both labels and the text graphic
		TEST_ASSERT(replaceAll->isEnabled());

		// Replace All: both labels, not the text (scope), one undo step.
		const QByteArray before = writeProject(session.context().project);
		const int steps = session.undoStack().count();
		replaceAll->click();
		TEST_COMPARE(rootBlock(window).label(l1)->name, QStringLiteral("24V"));
		TEST_COMPARE(rootBlock(window).label(l2)->name, QStringLiteral("24V"));
		TEST_COMPARE(rootBlock(window).graphic(text)->shape.text, QStringLiteral("Supply L+"));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(window.findBar().note(), QString());
		TEST_ASSERT(UnitTest::Gui::waitFor([&hits]() { return hits.count() == 1; }));	// the rows follow the edit
		TEST_ASSERT(!replace->isEnabled());	// the text row is out of scope
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(writeProject(session.context().project) == before);

		// Replace: the current row only (the first label); the next one becomes current.
		TEST_ASSERT(UnitTest::Gui::waitFor([&hits]() { return hits.count() == 3; }));
		hits.setCurrentRow(0);
		TEST_ASSERT(replace->isEnabled());
		replace->click();
		TEST_COMPARE(rootBlock(window).label(l1)->name, QStringLiteral("24V"));
		TEST_COMPARE(rootBlock(window).label(l2)->name, QStringLiteral("L+"));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(UnitTest::Gui::waitFor([&hits]() { return hits.count() == 2; }));

		// Nothing left in scope: a note says so, and typing clears it.
		window.findBar().textField().setText(QStringLiteral("nothing like this"));
		replaceAll->click();
		TEST_COMPARE(window.findBar().note(), QCoreApplication::translate("CircuitSimulator::FindBar", "Nothing to replace."));
		window.findBar().textField().setText(QStringLiteral("L+"));
		TEST_COMPARE(window.findBar().note(), QString());
	}

	// A tag off the scheme: the edit.unusualTag note under the replace row, cleared by the next action.
	TEST_FUNCTION(unusualTagNote)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReplaceRenumberUiTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		const Id coil = place(session, QStringLiteral("Contactor / relay coil"), 20, 20);
		TEST_ASSERT(coil != 0);
		const QString tag = tagOf(window, coil);
		TEST_ASSERT(!tag.isEmpty());
		TEST_ASSERT(prepareFindBar(window, tag, QStringLiteral("relay1"), { QStringLiteral("tags") }));
		QLabel* note = window.findChild<QLabel*>(QStringLiteral("findBar.note"));
		TEST_ASSERT(note && !note->isVisible());
		TEST_ASSERT(window.findBar().replaceAll());
		TEST_COMPARE(tagOf(window, coil), QStringLiteral("relay1"));
		TEST_ASSERT(note && note->isVisible() && note->text().contains(QStringLiteral("relay1")));
		TEST_ASSERT(window.findBar().note().contains(QStringLiteral("relay1")));
		window.findBar().textField().setText(QStringLiteral("relay1"));
		TEST_ASSERT(note && !note->isVisible());
	}

	// Tools > Renumber: three coils placed right to left get Q1..Q3; renumbering the sheet in reading order swaps Q1
	// and Q3. The preview lists both changes before OK; undo restores the tags.
	TEST_FUNCTION(renumberAndUndo)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReplaceRenumberUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		const Id right = place(session, QStringLiteral("Contactor / relay coil"), 60, 20);
		const Id middle = place(session, QStringLiteral("Contactor / relay coil"), 40, 20);
		const Id left = place(session, QStringLiteral("Contactor / relay coil"), 20, 20);
		TEST_ASSERT(right && middle && left);
		TEST_COMPARE(tagOf(window, right), QStringLiteral("Q1"));
		TEST_COMPARE(tagOf(window, middle), QStringLiteral("Q2"));
		TEST_COMPARE(tagOf(window, left), QStringLiteral("Q3"));

		TEST_ASSERT(window.findChild<QAbstractButton*>(QStringLiteral("ribbon.dialog.renumber")) != nullptr);
		QAction* action = window.actionHub().action(QStringLiteral("dialog.renumber"));
		TEST_ASSERT(action && action->isEnabled());
		if (!action)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(action));
		RenumberDialog* dialog = nullptr;
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, &dialog]() {
			dialog = window.findChild<RenumberDialog*>(QStringLiteral("dialog.renumber"));
			return dialog && dialog->isVisible();
		}));
		if (!dialog)
			return;

		// The preview: Q3 -> Q1 and Q1 -> Q3 (in the command's order); nothing changed yet.
		const int steps = session.undoStack().count();
		QStringList rows;
		for (int row = 0; row < dialog->preview().count(); ++row)
			rows << dialog->preview().item(row)->text();
		TEST_COMPARE(rows.size(), qsizetype(2));
		TEST_ASSERT(rows.join(QLatin1Char('|')).contains(QStringLiteral("Q3")) && rows.join(QLatin1Char('|')).contains(QStringLiteral("Q1")));
		TEST_COMPARE(tagOf(window, left), QStringLiteral("Q3"));
		TEST_COMPARE(session.undoStack().count(), steps);
		// A start number of 5: three changes; a bad letter code: a message, OK disabled.
		QSpinBox* start = dialog->findChild<QSpinBox*>(QStringLiteral("dialog.renumber.start"));
		QLineEdit* letters = dialog->findChild<QLineEdit*>(QStringLiteral("dialog.renumber.letters"));
		QPushButton* ok = dialog->findChild<QPushButton*>(QStringLiteral("dialog.renumber.ok"));
		QLabel* message = dialog->findChild<QLabel*>(QStringLiteral("dialog.renumber.message"));
		TEST_ASSERT(start && letters && ok && message);
		if (!start || !letters || !ok || !message)
			return;
		start->setValue(5);
		TEST_COMPARE(dialog->preview().count(), 3);
		letters->setText(QStringLiteral("Q1"));
		TEST_ASSERT(!ok->isEnabled() && message->isVisible());
		letters->setText(QStringLiteral("q"));
		start->setValue(1);
		TEST_ASSERT(ok->isEnabled());

		// OK: one undo step, the dialog closes.
		const QPointer<RenumberDialog> shown(dialog);
		ok->click();
		TEST_COMPARE(tagOf(window, left), QStringLiteral("Q1"));
		TEST_COMPARE(tagOf(window, middle), QStringLiteral("Q2"));
		TEST_COMPARE(tagOf(window, right), QStringLiteral("Q3"));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QStringLiteral("device.renumber"));
		TEST_ASSERT(UnitTest::Gui::waitFor([&shown]() { return !shown || !shown->isVisible(); }));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(tagOf(window, left), QStringLiteral("Q3"));
		TEST_COMPARE(tagOf(window, right), QStringLiteral("Q1"));
	}
};

TEST_INSTANTIATE(TST_replaceRenumberUi);

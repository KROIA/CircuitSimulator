// @file TST_blockParameters.h
// @brief The block parameters editor and the Properties of block instances (T-078), on the nested example (two
// instances A1 and A2 of the block "Delayed light", whose timer stage A3 reads `delay`): the Block tab's Parameters
// button opens dialog.blockParameters for the shown block; a bad key keeps it open with the reason; OK replaces
// `delay` by `onDelay` in one undo step, leaving the instance values of `delay` as orphans. In the Properties panel
// A1 = 2 and A2 = =3+2 (resolved value in grey); a bad formula (=3+) is refused inline without a command; the orphan
// is removed with its button and undo brings it back; the run shows the lamps at 2 s and 5 s. Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QApplication>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTableWidget>
#include <QToolButton>

namespace BlockParametersUiTestHelpers
{
	using namespace CircuitSimulator;

	// The instance tagged `tag` in `block`; 0 when none.
	inline Id taggedId(const Definition& block, const QString& tag)
	{
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
				if (const Device* device = block.device(instance.device()); device && device->tag == tag)
					return instance.id();
		return 0;
	}

	// The Properties panel's widget `name` once the queued rebuild has run; null when there is none.
	template<typename T>
	T* field(MainWindow& window, const QString& name)
	{
		QApplication::processEvents();
		window.propertiesPanel().rebuild();
		return window.propertiesPanel().findChild<T*>(name);
	}

	// Types `text` into a line edit and presses Return.
	inline bool enter(QLineEdit* line, const QString& text)
	{
		return line && UnitTest::Gui::clearAndType(line, text) && UnitTest::Gui::keyClick(line, Qt::Key_Return);
	}

	inline bool flag(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok && result.data.toBool();
	}

	inline void setCell(QTableWidget& table, int row, int column, const QString& text)
	{
		if (!table.item(row, column))
			table.setItem(row, column, new QTableWidgetItem());
		table.item(row, column)->setText(text);
	}

	inline bool pressOk(QDialog& dialog)
	{
		QDialogButtonBox* buttons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("blockParameters.buttons"));
		QPushButton* ok = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
		return ok && UnitTest::Gui::click(ok);
	}
}

class TST_blockParametersUi : public UnitTest::Test
{
	TEST_CLASS(TST_blockParametersUi)
public:
	TST_blockParametersUi()
		: Test("TST_blockParametersUi")
	{
		ADD_TEST(TST_blockParametersUi::defineSetRunAndOrphans);
		ADD_TEST(TST_blockParametersUi::refusedTargets);
	}

private:
	TEST_FUNCTION(defineSetRunAndOrphans)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockParametersUiTestHelpers;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/nested.csim")));
		TEST_ASSERT(session.run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		const Project& project = session.context().project;
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root != nullptr);
		if (!root)
			return;
		const Id a1 = taggedId(*root, QStringLiteral("A1"));
		const Id a2 = taggedId(*root, QStringLiteral("A2"));
		TEST_ASSERT(a1 != 0 && a2 != 0);
		const QUuid light = root->instance(a1) ? root->instance(a1)->definition : QUuid();
		TEST_ASSERT(!light.isNull());

		// The Parameters button of the Block tab opens the dialog for the shown block.
		TEST_ASSERT(window.sheetView().openInstance(a1));
		TEST_ASSERT(session.context().block == light);
		QAction* action = window.actionHub().action(QStringLiteral("dialog.blockParameters"));
		QToolButton* button = UnitTest::Gui::find<QToolButton>("ribbon.dialog.blockParameters");
		TEST_ASSERT(action && button && button->defaultAction() == action && action->isEnabled());
		if (!action)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(action));
		QApplication::processEvents();
		const QPointer<BlockParametersDialog> dialog = window.findChild<BlockParametersDialog*>(QStringLiteral("dialog.blockParameters"));
		TEST_ASSERT(dialog != nullptr && dialog->isVisible());
		if (!dialog)
			return;
		QTableWidget& table = dialog->table();
		TEST_COMPARE(table.rowCount(), 1);
		TEST_COMPARE(table.item(0, BlockParametersDialog::KeyColumn)->text(), QStringLiteral("delay"));
		TEST_COMPARE(table.item(0, BlockParametersDialog::UnitColumn)->text(), QStringLiteral("s"));

		// Remove `delay`, add `onDelay`; a bad key first: refused, the dialog stays with the reason.
		const int steps = session.undoStack().count();
		table.setCurrentCell(0, BlockParametersDialog::KeyColumn);
		TEST_ASSERT(UnitTest::Gui::click(dialog->findChild<QPushButton*>(QStringLiteral("blockParameters.remove"))));
		TEST_COMPARE(table.rowCount(), 0);
		dialog->addParameter();
		TEST_COMPARE(table.rowCount(), 1);
		setCell(table, 0, BlockParametersDialog::KeyColumn, QStringLiteral("1st"));
		TEST_ASSERT(pressOk(*dialog));
		QLabel* error = dialog->findChild<QLabel*>(QStringLiteral("blockParameters.error"));
		TEST_ASSERT(error && !error->isHidden() && error->text().contains(QStringLiteral("1st")));
		TEST_ASSERT(dialog->isVisible());
		TEST_COMPARE(session.undoStack().count(), steps);

		setCell(table, 0, BlockParametersDialog::KeyColumn, QStringLiteral("onDelay"));
		setCell(table, 0, BlockParametersDialog::LabelEnColumn, QStringLiteral("On-delay time"));
		setCell(table, 0, BlockParametersDialog::LabelDeColumn, QString::fromUtf8("Einschaltverz\xc3\xb6gerung"));
		setCell(table, 0, BlockParametersDialog::UnitColumn, QStringLiteral("s"));
		setCell(table, 0, BlockParametersDialog::DefaultColumn, QStringLiteral("1"));
		setCell(table, 0, BlockParametersDialog::MinimumColumn, QStringLiteral("0"));
		TEST_ASSERT(dialog->setChoice(0, BlockParametersDialog::TypeColumn, QStringLiteral("number")));
		TEST_ASSERT(pressOk(*dialog));
		TEST_ASSERT(!dialog || !dialog->isVisible());
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const Definition* block = project.definition(light);
		TEST_ASSERT(block && block->parameters.size() == 1);
		if (!block || block->parameters.size() != 1)
			return;
		const ParameterDecl& onDelay = block->parameters.front();
		TEST_COMPARE(onDelay.key, QStringLiteral("onDelay"));
		TEST_ASSERT(onDelay.defaultValue == ParameterValue(1.0) && onDelay.unit == QStringLiteral("s") && onDelay.minimum == 0.0 && !onDelay.maximum);
		TEST_COMPARE(localized(onDelay.label, QStringLiteral("de")), QString::fromUtf8("Einschaltverz\xc3\xb6gerung"));

		// The timer stage reads the new parameter.
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A3" }, { "key", "delay" }, { "value", "=onDelay" } }).ok);
		TEST_ASSERT(window.sheetView().openParent());
		TEST_ASSERT(session.context().block == project.root);

		// A1 = 2: a number; its old `delay` is listed as an orphan.
		session.setSelection({ a1 });
		TEST_ASSERT(field<QLabel>(window, QStringLiteral("properties.orphan.delay")) != nullptr);
		QLineEdit* value = field<QLineEdit>(window, QStringLiteral("properties.parameter.onDelay"));
		TEST_ASSERT(value != nullptr && value->isEnabled());
		TEST_ASSERT(enter(value, QStringLiteral("2")));
		TEST_ASSERT(project.definition(project.root)->instance(a1)->parameters.at(QStringLiteral("onDelay")) == ParameterValue(2.0));
		const int afterA1 = session.undoStack().count();

		// A2 = =3+2: a formula, resolved in grey.
		session.setSelection({ a2 });
		value = field<QLineEdit>(window, QStringLiteral("properties.parameter.onDelay"));
		TEST_ASSERT(enter(value, QStringLiteral("=3+2")));
		TEST_ASSERT(project.definition(project.root)->instance(a2)->parameters.at(QStringLiteral("onDelay")) == ParameterValue(Formula{ QStringLiteral("3+2") }));
		TEST_COMPARE(session.undoStack().count(), afterA1 + 1);
		QLabel* resolved = field<QLabel>(window, QStringLiteral("properties.parameter.onDelay.resolved"));
		TEST_ASSERT(resolved && !resolved->isHidden() && resolved->text().contains(QStringLiteral("5")));
		QLabel* inlineError = window.propertiesPanel().findChild<QLabel*>(QStringLiteral("properties.parameter.onDelay.error"));
		TEST_ASSERT(inlineError && inlineError->isHidden());

		// =3+ is refused here: the syntax error shows while typing and in the message, no command runs.
		value = field<QLineEdit>(window, QStringLiteral("properties.parameter.onDelay"));
		inlineError = window.propertiesPanel().findChild<QLabel*>(QStringLiteral("properties.parameter.onDelay.error"));
		TEST_ASSERT(value && UnitTest::Gui::clearAndType(value, QStringLiteral("=3+")));
		TEST_ASSERT(inlineError && !inlineError->isHidden() && !inlineError->text().isEmpty());
		TEST_ASSERT(UnitTest::Gui::keyClick(value, Qt::Key_Return));
		QLabel* message = window.propertiesPanel().findChild<QLabel*>(QStringLiteral("properties.message"));
		TEST_ASSERT(message && !message->isHidden() && message->text().contains(QStringLiteral("=3+")));
		TEST_COMPARE(session.undoStack().count(), afterA1 + 1);
		TEST_ASSERT(project.definition(project.root)->instance(a2)->parameters.at(QStringLiteral("onDelay")) == ParameterValue(Formula{ QStringLiteral("3+2") }));

		// The orphan goes with its button (one step) and comes back with undo.
		QPushButton* remove = field<QPushButton>(window, QStringLiteral("properties.orphan.delay.remove"));
		TEST_ASSERT(remove != nullptr && UnitTest::Gui::click(remove));
		TEST_COMPARE(session.undoStack().count(), afterA1 + 2);
		TEST_ASSERT(!project.definition(project.root)->instance(a2)->parameters.count(QStringLiteral("delay")));
		TEST_ASSERT(field<QLabel>(window, QStringLiteral("properties.orphan.delay")) == nullptr);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(project.definition(project.root)->instance(a2)->parameters.count(QStringLiteral("delay")) == 1);
		TEST_ASSERT(field<QLabel>(window, QStringLiteral("properties.orphan.delay")) != nullptr);

		// The run: both switches closed at once; A1's lamp lights after 2 s, A2's after 5 s (the default would be 1 s).
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S2.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 1.5 } }).ok);
		TEST_ASSERT(!flag(session, QStringLiteral("A1/H1.on")) && !flag(session, QStringLiteral("A2/H1.on")));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 1.0 } }).ok);	// 2.5 s
		TEST_ASSERT(flag(session, QStringLiteral("A1/H1.on")) && !flag(session, QStringLiteral("A2/H1.on")));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 3.0 } }).ok);	// 5.5 s
		TEST_ASSERT(flag(session, QStringLiteral("A1/H1.on")) && flag(session, QStringLiteral("A2/H1.on")));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// The root, a part and an unknown name are refused with the existing codes; no dialog opens.
	TEST_FUNCTION(refusedTargets)
	{
		TEST_START;
		using namespace CircuitSimulator;

		MainWindow window;
		window.session().setThreaded(false);
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/nested.csim")));
		ProjectSession& session = window.session();
		const auto code = [&session](const QVariantMap& arguments) {
			const CommandResult result = session.run(QStringLiteral("dialog.blockParameters"), arguments);
			return result.ok || result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
		};
		TEST_COMPARE(code({}), QStringLiteral("edit.rootDefinition"));
		TEST_COMPARE(code({ { "definition", "Lamp" } }), QStringLiteral("edit.notBlock"));
		TEST_COMPARE(code({ { "definition", "No such block" } }), QStringLiteral("edit.unknownDefinition"));
		TEST_ASSERT(window.findChild<BlockParametersDialog*>(QStringLiteral("dialog.blockParameters")) == nullptr);
		// By English name: opens.
		TEST_ASSERT(session.run(QStringLiteral("dialog.blockParameters"), { { "definition", "Delayed light" } }).ok);
		BlockParametersDialog* dialog = window.findChild<BlockParametersDialog*>(QStringLiteral("dialog.blockParameters"));
		TEST_ASSERT(dialog != nullptr && dialog->table().rowCount() == 1);
		if (dialog)
			dialog->reject();
	}
};

TEST_INSTANTIATE(TST_blockParametersUi);

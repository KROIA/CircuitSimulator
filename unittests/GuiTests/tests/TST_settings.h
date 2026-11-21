// @file TST_settings.h
// @brief Application and project settings (T-052): rebinding edit.rotate to Ctrl+R in the settings dialog works at
// once, a clashing shortcut is refused, reset, and the project settings dialog changes simulationStepMs as one undo
// step. The shortcut rows are a grid of equal, narrow key fields (T-153). Dialogs answered with onNextWindow; the
// settings folder is the temporary one of GuiTests/main.cpp.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "TST_selectTool.h"
#include "ForeignInputGuard.h"
#include <QDialog>
#include <QDir>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <set>

namespace SettingsTestHelpers
{
	using namespace CircuitSimulator;

	// Shows a group of the settings editor by its name in the tree.
	inline bool showGroup(QWidget* dialog, const QString& name)
	{
		QTreeWidget* tree = dialog->findChild<QTreeWidget*>("group_treeWidget");
		return tree && UnitTest::Gui::clickTreeItem(tree, { name });
	}

	// The key sequence field of the row whose label is `label` ("Rotate (edit.rotate)").
	inline QKeySequenceEdit* keyEditOf(QWidget* dialog, const QString& label)
	{
		for (QLabel* text : dialog->findChildren<QLabel*>())
			if (text->text() == label && text->isVisible() && text->parentWidget())
				return text->parentWidget()->findChild<QKeySequenceEdit*>();
		return nullptr;
	}

	// T-153: the shown key fields of the dialog are a grid: at least `minimum` of them, all keyFieldWidth() wide, within
	// six to ten characters of a key combination plus the frame, all starting at the same x, and their labels too.
	// Empty when so, else what is wrong.
	inline QString keyGridProblem(QWidget* dialog, int minimum)
	{
		std::set<int> widths;
		std::set<int> lefts;
		std::set<int> labelLefts;
		int shown = 0;
		for (QKeySequenceEdit* edit : dialog->findChildren<QKeySequenceEdit*>())
		{
			if (!edit->isVisible())
				continue;
			++shown;
			widths.insert(edit->width());
			lefts.insert(edit->mapTo(dialog, QPoint(0, 0)).x());
			const QFontMetrics metrics = edit->fontMetrics();
			if (edit->width() != SettingsDialog::keyFieldWidth(*edit) || edit->width() < metrics.horizontalAdvance(QStringLiteral("Ctrl+F"))
				|| edit->width() > metrics.horizontalAdvance(QStringLiteral("Ctrl+Shift")) + 40)
				return QStringLiteral("field width %1").arg(edit->width());
			QWidget* row = edit->parentWidget();
			while (row && !row->findChild<QLabel*>(QString(), Qt::FindDirectChildrenOnly))
				row = row->parentWidget();
			if (QLabel* label = row ? row->findChild<QLabel*>(QString(), Qt::FindDirectChildrenOnly) : nullptr)
				labelLefts.insert(label->mapTo(dialog, QPoint(0, 0)).x());
		}
		if (shown < minimum)
			return QStringLiteral("%1 key fields shown").arg(shown);
		if (widths.size() != 1 || lefts.size() != 1 || labelLefts.size() != 1)
			return QStringLiteral("%1 widths, %2 field columns, %3 label columns").arg(widths.size()).arg(lefts.size()).arg(labelLefts.size());
		return QString();
	}

	inline QPushButton* button(QWidget* dialog, const char* name)
	{
		return dialog->findChild<QPushButton*>(QString::fromLatin1(name));
	}

	// Makes sure a dialog handler never leaves the modal dialog open.
	inline void closeIfOpen(QWidget* dialog)
	{
		if (QDialog* modal = qobject_cast<QDialog*>(dialog); modal && modal->isVisible())
			modal->reject();
	}

	inline QJsonObject settingsFile()
	{
		QFile file(QDir(AppSettingsStore::directory()).filePath(QStringLiteral("settings.json")));
		if (!file.open(QIODevice::ReadOnly))
			return {};
		return QJsonDocument::fromJson(file.readAll()).object();
	}

	inline double stepOf(MainWindow& window)
	{
		const CommandResult project = window.session().run(QStringLiteral("query.project"));
		return project.data.toMap().value(QStringLiteral("settings")).toMap().value(QStringLiteral("simulationStepMs")).toDouble();
	}
}

class TST_settings : public UnitTest::Test
{
	TEST_CLASS(TST_settings)
public:
	TST_settings()
		: Test("TST_settings")
	{
		ADD_TEST(TST_settings::rebindRotateAppliesAtOnce);
		ADD_TEST(TST_settings::clashingShortcutRefused);
		ADD_TEST(TST_settings::projectSettingsUndoable);
		ADD_TEST(TST_settings::keyFieldsShareWidth);
	}

private:
	// The dialog sets edit.rotate to Ctrl+R: the action, the select tool's keys and the file follow at once; R no longer
	// rotates. Reset brings R back.
	TEST_FUNCTION(rebindRotateAppliesAtOnce)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace SettingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		QAction* rotate = window.actionHub().action(QStringLiteral("edit.rotate"));
		TEST_COMPARE(rotate->shortcut(), QKeySequence(Qt::Key_R));
		TEST_ASSERT(AppSettingsStore::instance().findClash().isEmpty());	// Space of sim.start and sim.stop: other modes

		bool saved = false;
		UnitTest::Gui::onNextWindow("settingsDialog", [&saved](QWidget* dialog) {
			QKeySequenceEdit* edit = showGroup(dialog, QStringLiteral("Shortcuts")) ? keyEditOf(dialog, QStringLiteral("Rotate (edit.rotate)")) : nullptr;
			if (edit)
			{
				edit->setKeySequence(QKeySequence(Qt::CTRL | Qt::Key_R));
				saved = UnitTest::Gui::click(button(dialog, "save_pushButton"));
			}
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.settings"))));
		TEST_ASSERT_M(saved, "the dialog shows the Rotate row and saves");
		TEST_COMPARE(rotate->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_R));
		TEST_COMPARE(settingsFile().value("shortcuts").toObject().value("edit.rotate").toString(), QStringLiteral("Ctrl+R"));

		SheetView& view = window.sheetView();
		const Id s1 = elementOf(window, QStringLiteral("S1"));
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, QStringLiteral("S1")).toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ s1 });
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));
		TEST_COMPARE(root(window)->instance(s1)->rotation, 0);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R, Qt::ControlModifier));
		TEST_COMPARE(root(window)->instance(s1)->rotation, 90);

		AppSettingsStore::instance().resetShortcut(QStringLiteral("edit.rotate"));
		TEST_COMPARE(rotate->shortcut(), QKeySequence(Qt::Key_R));
		TEST_COMPARE(settingsFile().value("shortcuts").toObject().value("edit.rotate").toString(), QStringLiteral("R"));
	}

	// Rotate set to Shift+M (edit.mirror's): Save shows a message box and changes nothing. The store refuses clashes
	// with commands and part shortcuts of the same mode, and resets all.
	TEST_FUNCTION(clashingShortcutRefused)
	{
		TEST_START;
		using namespace SettingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		QAction* rotate = window.actionHub().action(QStringLiteral("edit.rotate"));

		bool edited = false;
		bool warned = false;
		bool stillOpen = false;
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			QKeySequenceEdit* edit = showGroup(dialog, QStringLiteral("Shortcuts")) ? keyEditOf(dialog, QStringLiteral("Rotate (edit.rotate)")) : nullptr;
			if (edit)
			{
				edited = true;
				edit->setKeySequence(QKeySequence(Qt::SHIFT | Qt::Key_M));
				UnitTest::Gui::onNextWindowOfClass("QMessageBox", [&warned](QWidget* box) {
					QMessageBox* message = qobject_cast<QMessageBox*>(box);
					warned = message && message->text().contains(QStringLiteral("edit.mirror"));
					if (message)
						message->accept();
				});
				UnitTest::Gui::click(button(dialog, "save_pushButton"));
				stillOpen = dialog->isVisible();
				UnitTest::Gui::click(button(dialog, "cancel_pushButton"));
			}
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.settings"))));
		TEST_ASSERT(edited);
		TEST_ASSERT_M(warned, "a message box names the clash");
		TEST_ASSERT_M(stillOpen, "the dialog stays open after a refused save");
		TEST_COMPARE(rotate->shortcut(), QKeySequence(Qt::Key_R));

		AppSettingsStore& settings = AppSettingsStore::instance();
		QString clash;
		TEST_ASSERT(!settings.setShortcut(QStringLiteral("edit.rotate"), QKeySequence(Qt::Key_W), &clash));	// tool.wire
		TEST_ASSERT(clash.contains(QStringLiteral("tool.wire")));
		TEST_ASSERT(!settings.setShortcut(QStringLiteral("edit.rotate"), QKeySequence(Qt::Key_M)));	// edit.moveSelection (T-137)
		TEST_COMPARE(rotate->shortcut(), QKeySequence(Qt::Key_R));
		// Another mode: sim.stop may share a key with an edit command.
		TEST_ASSERT(settings.setShortcut(QStringLiteral("sim.stop"), QKeySequence(Qt::Key_R)));
		TEST_ASSERT(settings.setShortcut(QStringLiteral("edit.rotate"), QKeySequence(Qt::Key_F2)));
		TEST_COMPARE(rotate->shortcut(), QKeySequence(Qt::Key_F2));
		settings.resetAllShortcuts();
		TEST_COMPARE(rotate->shortcut(), QKeySequence(Qt::Key_R));
		TEST_COMPARE(window.actionHub().action(QStringLiteral("sim.stop"))->shortcut(), QKeySequence(Qt::Key_Space));
	}

	// The project settings dialog sets the simulation step through project.setSettings: one undo step, undone again.
	TEST_FUNCTION(projectSettingsUndoable)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace SettingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		QAction* open = window.actionHub().action(QStringLiteral("dialog.projectSettings"));
		TEST_ASSERT(open && !open->isEnabled());	// no project
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(open->isEnabled());
		const double before = stepOf(window);
		const int steps = window.session().undoStack().count();

		bool accepted = false;
		UnitTest::Gui::onNextWindow("projectSettingsDialog", [&accepted, before](QWidget* dialog) {
			QDoubleSpinBox* step = dialog->findChild<QDoubleSpinBox*>("projectSettings.simulationStepMs");
			QDialogButtonBox* buttons = dialog->findChild<QDialogButtonBox*>("projectSettings.buttons");
			if (step && buttons && step->value() == before)
			{
				step->setValue(2.5);
				accepted = UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok));
			}
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(open));
		TEST_ASSERT(accepted);
		TEST_COMPARE(stepOf(window), 2.5);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_ASSERT(!window.session().isClean());

		// Cancel changes nothing.
		UnitTest::Gui::onNextWindow("projectSettingsDialog", [](QWidget* dialog) {
			if (QDoubleSpinBox* step = dialog->findChild<QDoubleSpinBox*>("projectSettings.simulationStepMs"))
				step->setValue(5);
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(open));
		TEST_COMPARE(stepOf(window), 2.5);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);

		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(stepOf(window), before);
		TEST_ASSERT(window.session().isClean());
	}

	// T-153: on the Shortcuts and the Part shortcuts page the key fields share one narrow width (about seven characters
	// of a key combination) and one column; a wider dialog and a reset of the group keep the grid.
	TEST_FUNCTION(keyFieldsShareWidth)
	{
		TEST_START;
		using namespace SettingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		QStringList problems;
		bool checked = false;
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			for (const QString group : { QStringLiteral("Shortcuts"), QStringLiteral("Part shortcuts") })
			{
				if (!showGroup(dialog, group))
				{
					problems << group + QStringLiteral(": not shown");
					continue;
				}
				QApplication::processEvents();
				const QString shown = keyGridProblem(dialog, 5);
				dialog->resize(dialog->width() + 240, dialog->height());
				QApplication::processEvents();
				const QString wider = keyGridProblem(dialog, 5);
				UnitTest::Gui::click(button(dialog, "resetGroup_pushButton"));	// shows the defaults; nothing saved
				QApplication::processEvents();
				const QString reset = keyGridProblem(dialog, 5);
				for (const QString& problem : { shown, wider, reset })
					if (!problem.isEmpty())
						problems << group + QStringLiteral(": ") + problem;
			}
			checked = true;
			UnitTest::Gui::click(button(dialog, "cancel_pushButton"));
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.settings"))));
		TEST_ASSERT(checked);
		TEST_ASSERT_M(problems.isEmpty(), problems.join(QStringLiteral("; ")).toStdString());
	}
};

TEST_INSTANTIATE(TST_settings);

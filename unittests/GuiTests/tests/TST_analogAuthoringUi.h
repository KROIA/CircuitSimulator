// @file TST_analogAuthoringUi.h
// @brief Part authoring for analog actions in the symbol editor (T-192): on a new part "Dimmer" (behaviour Passive) the
// Actions page removes and adds the analog action `position`, its analog group sets minimum, maximum, step, unit and the
// key pair (each field one undo step, the pair once both keys are set; a step wider than the range is refused and the
// field shows the stored value again); the Parameters page's tunable check box marks `resistance` tunable in one step.
// Placed in series with a lamp and simulated, PgUp/PgDown step the position and the resistance is editable in
// Properties while running. MainWindow unthreaded; ForeignInputGuard, no sleeps, no dialog.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_symbolEditorPages.h"
#include "tests/TST_tunableUi.h"
#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>

class TST_analogAuthoringUi : public UnitTest::Test
{
	TEST_CLASS(TST_analogAuthoringUi)
public:
	TST_analogAuthoringUi()
		: Test("TST_analogAuthoringUi")
	{
		ADD_TEST(TST_analogAuthoringUi::authorAndOperate);
	}

private:
	TEST_FUNCTION(authorAndOperate)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SymbolEditorPagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SymbolEditorTestHelpers::newProject(window));
		const QUuid part = newPart(window, QStringLiteral("Dimmer"), QStringLiteral("Passive"));
		TEST_ASSERT(!part.isNull());
		SymbolEditor* editor = openEditor(window, part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const QString name = editor->objectName();
		const auto stored = [&]() { return window.session().context().project.definition(part); };
		const auto position = [&]() -> const ActionDecl* {
			const Definition* definition = stored();
			if (!definition)
				return nullptr;
			for (const ActionDecl& decl : definition->actions)
				if (decl.key == QLatin1String("position"))
					return &decl;
			return nullptr;
		};

		// Actions: remove `position`, then add it again from the behaviour's list (one step each).
		TEST_ASSERT(showEditorPage(*editor, QStringLiteral(".page.actions")));
		SymbolActionsPage* actions = editor->panel()->findChild<SymbolActionsPage*>();
		TEST_ASSERT(actions != nullptr && position() != nullptr);
		if (!actions || !position())
			return;
		int base = steps(window);
		actions->table().setCurrentCell(0, SymbolActionsPage::KeyColumn);
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>(name + QStringLiteral(".actions.remove"))));
		TEST_COMPARE(steps(window), base + 1);
		TEST_ASSERT(position() == nullptr);
		QLineEdit* minimum = UnitTest::Gui::find<QLineEdit>(name + QStringLiteral(".actions.min"));
		TEST_ASSERT(minimum != nullptr && !minimum->isEnabled());	// no action: nothing to set
		QComboBox* addKey = UnitTest::Gui::find<QComboBox>(name + QStringLiteral(".actions.addKey"));
		TEST_ASSERT(addKey && addKey->findData(QStringLiteral("position")) >= 0);
		if (addKey)
			addKey->setCurrentIndex(addKey->findData(QStringLiteral("position")));
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>(name + QStringLiteral(".actions.add"))));
		TEST_COMPARE(steps(window), base + 2);
		TEST_ASSERT(position() && position()->type == ActionType::Analog);
		actions->table().setCurrentCell(0, SymbolActionsPage::KeyColumn);
		QApplication::processEvents();
		QLabel* title = UnitTest::Gui::find<QLabel>(name + QStringLiteral(".actions.analog.title"));
		TEST_ASSERT(title && title->text().contains(QStringLiteral("position")));

		// The analog group: each field one step.
		base = steps(window);
		const auto enterField = [&](const char* field, const QString& text) {
			QLineEdit* edit = UnitTest::Gui::find<QLineEdit>(name + QStringLiteral(".actions.") + QLatin1String(field));
			return edit && edit->isEnabled() && PropertiesPanelTestHelpers::enter(edit, text);
		};
		TEST_ASSERT(enterField("min", QStringLiteral("10")));
		TEST_COMPARE(steps(window), base + 1);
		TEST_ASSERT(enterField("max", QStringLiteral("60")));
		TEST_COMPARE(steps(window), base + 2);
		TEST_ASSERT(enterField("step", QStringLiteral("2,5")));
		TEST_COMPARE(steps(window), base + 3);
		TEST_ASSERT(enterField("unit", QStringLiteral("V")));
		TEST_COMPARE(steps(window), base + 4);
		TEST_ASSERT(enterField("keyUp", QStringLiteral("pgup")));
		TEST_COMPARE(steps(window), base + 4);	// waits for the down key
		TEST_ASSERT(enterField("keyDown", QStringLiteral("PgDown")));
		TEST_COMPARE(steps(window), base + 5);
		const ActionDecl* authored = position();
		TEST_ASSERT(authored != nullptr);
		if (!authored)
			return;
		TEST_ASSERT(authored->minimum && *authored->minimum == 10.0 && authored->maximum && *authored->maximum == 60.0);
		TEST_ASSERT(authored->step && *authored->step == 2.5);
		TEST_COMPARE(authored->unit, QString("V"));
		const auto pair = std::find_if(authored->defaultBinding.begin(), authored->defaultBinding.end(),
									   [](const ActionSource& source) { return source.kind == ActionSource::Kind::Key; });
		TEST_ASSERT(pair != authored->defaultBinding.end() && pair->key == QLatin1String("PgUp") && pair->keyDown == QLatin1String("PgDown"));
		QTableWidgetItem* binding = actions->table().item(0, SymbolActionsPage::BindingColumn);
		TEST_ASSERT(binding && binding->text().contains(QStringLiteral("key PgUp PgDown")));

		// A step wider than the range: refused (edit.badAnalogStep), no step, the stored value shown again.
		TEST_ASSERT(enterField("step", QStringLiteral("80")));
		TEST_COMPARE(steps(window), base + 5);
		QLineEdit* step = UnitTest::Gui::find<QLineEdit>(name + QStringLiteral(".actions.step"));
		TEST_ASSERT(step && step->text() == QStringLiteral("2.5"));

		// Parameters: the tunable check box of `resistance`, one step.
		TEST_ASSERT(showEditorPage(*editor, QStringLiteral(".page.parameters")));
		SymbolParametersPage* parameters = editor->panel()->findChild<SymbolParametersPage*>();
		TEST_ASSERT(parameters != nullptr);
		if (!parameters)
			return;
		int row = -1;
		for (int k = 0; k < parameters->table().rowCount(); ++k)
			if (parameters->table().item(k, SymbolParametersPage::KeyColumn)->text() == QLatin1String("resistance"))
				row = k;
		TEST_ASSERT(row >= 0);
		if (row < 0)
			return;
		QTableWidgetItem* tunable = parameters->table().item(row, SymbolParametersPage::TunableColumn);
		TEST_ASSERT(tunable && (tunable->flags() & Qt::ItemIsUserCheckable) && tunable->checkState() == Qt::Unchecked);
		base = steps(window);
		tunable->setCheckState(Qt::Checked);
		QApplication::processEvents();
		TEST_COMPARE(steps(window), base + 1);
		TEST_ASSERT(stored()->parameter(QStringLiteral("resistance")) && stored()->parameter(QStringLiteral("resistance"))->tunable);
		TEST_ASSERT(parameters->table().item(row, SymbolParametersPage::TunableColumn)->checkState() == Qt::Checked);

		// Placed between a supply and a lamp and simulated: PgUp twice and PgDown once, one step each; the resistance
		// stays editable in Properties while running.
		using namespace TunableUiTestHelpers;
		ProjectSession& session = window.session();
		window.activateView(window.sheetView());
		QApplication::processEvents();
		const Id supply = place(session, TunableUiTestHelpers::kSupply, 10, 10);	// L+ (10,8), M (10,12)
		const Id dimmer = place(session, idText(part), 20, 10);	// 1 (20,8), 2 (20,12)
		const Id lamp = place(session, kLamp, 30, 10);	// X1 (30,8), X2 (30,12)
		TEST_ASSERT(supply && dimmer && lamp);
		for (const QVariantList& wire : { points({ QPoint(10, 8), QPoint(20, 8) }), points({ QPoint(20, 12), QPoint(25, 12), QPoint(25, 8), QPoint(30, 8) }),
										  points({ QPoint(30, 12), QPoint(30, 16), QPoint(10, 16), QPoint(10, 12) }) })
			TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", wire } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		const QString value = tagOf(window, dimmer) + QStringLiteral(".position");
		session.setSelection({});
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(advance(session, 0.1));
		TEST_COMPARE_F(read(session, value).toDouble(), 10.0, 1e-9);
		SheetView& view = window.sheetView();
		view.setFocus();
		SimulationUiTestHelpers::keyPress(window, view, Qt::Key_PageUp);
		SimulationUiTestHelpers::keyRelease(view, Qt::Key_PageUp);
		SimulationUiTestHelpers::keyPress(window, view, Qt::Key_PageUp);
		SimulationUiTestHelpers::keyRelease(view, Qt::Key_PageUp);
		SimulationUiTestHelpers::keyPress(window, view, Qt::Key_PageDown);
		SimulationUiTestHelpers::keyRelease(view, Qt::Key_PageDown);
		TEST_ASSERT(advance(session, 0.1));
		TEST_COMPARE_F(read(session, value).toDouble(), 12.5, 1e-9);
		QWidget* resistance = PropertiesPanelTestHelpers::selectAndFind<QWidget>(window, dimmer, QStringLiteral("properties.parameter.resistance"));
		TEST_ASSERT(resistance != nullptr && resistance->isEnabled());
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_analogAuthoringUi);

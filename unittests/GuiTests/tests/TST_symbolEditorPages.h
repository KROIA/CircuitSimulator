// @file TST_symbolEditorPages.h
// @brief The symbol editor's pages (T-119): the New Part dialog, the Rules page with its preview, the Parameters,
// Actions and Info pages, and a block's own symbol with Use Appearance. Done when: a part "Buzzer" made from Load
// through dialog.newPart, a circle with the fill rule "on -> lamp" and its two pins, placed and wired to a supply over a
// pushbutton; pressing the pushbutton in the running simulation fills the circle. Every edit is one undo step.
// MainWindow with a new project, unthreaded; synthetic input in a ForeignInputGuard, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m3Helpers.h"
#include "tests/TST_latchSlice.h"
#include "tests/TST_symbolEditor.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QToolButton>

namespace SymbolEditorPagesTestHelpers
{
	using namespace CircuitSimulator;

	const QString kSupply = QStringLiteral("4b09b051-b238-513a-9539-39ffd9d43662");
	const QString kPushbuttonNo = QStringLiteral("bcdeff93-a58a-5773-b4ca-d4e99aea198d");

	inline QString idText(const QUuid& id)
	{
		return id.toString(QUuid::WithoutBraces);
	}

	// Opens the symbol editor of `definition`; null when refused.
	inline SymbolEditor* openEditor(MainWindow& window, const QUuid& definition)
	{
		if (!window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", idText(definition) } }).ok)
			return nullptr;
		QApplication::processEvents();
		return window.symbolEditors().editor(definition);
	}

	inline QUuid newPart(MainWindow& window, const QString& name, const QString& behaviour)
	{
		const CommandResult made = window.actionHub().run(QStringLiteral("part.new"), { { "name", name }, { "behaviour", behaviour } });
		return made.ok ? QUuid::fromString(made.data.toString()) : QUuid();
	}

	// Draws a circle of radius 1 around `centre` with the circle tool; its shape index, or -1.
	inline int drawCircle(MainWindow& window, SymbolEditor& editor, const QPointF& centre)
	{
		const std::size_t before = editor.draft().symbol.shapes.size();
		if (!UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("symbol.circle"))))
			return -1;
		SymbolEditorTestHelpers::dragGrid(editor.canvas(), centre, centre + QPointF(1.02, 0.01));
		if (editor.draft().symbol.shapes.size() != before + 1)
			return -1;
		return int(before);
	}

	inline void selectShape(SymbolEditor& editor, std::size_t shape)
	{
		editor.setSelection({ SymbolItem{ SymbolItem::Kind::Shape, shape } });
		QApplication::processEvents();
	}

	inline const Symbol* storedSymbol(MainWindow& window, const QUuid& definition, const QString& standard = QStringLiteral("IEC"))
	{
		const Definition* stored = window.session().context().project.definition(definition);
		if (!stored)
			return nullptr;
		const auto found = stored->symbols.find(standard);
		return found == stored->symbols.end() ? nullptr : &found->second;
	}

	inline int steps(MainWindow& window)
	{
		return window.session().undoStack().index();
	}

	inline bool undo(MainWindow& window)
	{
		const bool ok = window.session().run(QStringLiteral("edit.undo")).ok;
		QApplication::processEvents();
		return ok;
	}

	// Emits `activated` for item `index` as a user's pick does (selectComboIndex only sets the index).
	inline bool pick(QComboBox* box, int index)
	{
		if (!box || index < 0 || index >= box->count())
			return false;
		box->setCurrentIndex(index);
		emit box->activated(index);
		QApplication::processEvents();
		return true;
	}

	inline bool pickData(QComboBox* box, const QVariant& data)
	{
		return box && pick(box, box->findData(data));
	}

	// The centre page holding `widget` (a sheet view sits in the page the centre area knows).
	inline QWidget* pageOf(MainWindow& window, QWidget* widget)
	{
		while (widget && !window.centreArea().groupOf(widget))
			widget = widget->parentWidget();
		return widget;
	}

	// Makes the side panel tab holding the page "<editor><page>" current, as a click on its tab does.
	inline bool showEditorPage(SymbolEditor& editor, const QString& page)
	{
		QTabWidget* tabs = UnitTest::Gui::find<QTabWidget>(editor.objectName() + QStringLiteral(".pages"));
		QWidget* widget = UnitTest::Gui::find<QWidget>(editor.objectName() + page);
		if (!tabs || !widget)
			return false;
		for (int k = 0; k < tabs->count(); ++k)
			if (tabs->widget(k) == widget || tabs->widget(k)->isAncestorOf(widget))
			{
				tabs->setCurrentIndex(k);
				QApplication::processEvents();
				return widget->isVisible();
			}
		return false;
	}

	// The fill state rule "on -> lamp" on the selected shape through the Rules page: Add Rule (fill, first signal),
	// then the state's signal set to "on". False when a step did not take.
	inline bool addLampRule(SymbolRulesPage& rules)
	{
		if (!rules.addRule())
			return false;
		return rules.changeRule([](SymbolRule& rule) { rule.states.at(0).when.signal = QStringLiteral("on"); }) || rules.currentRule() >= 0;
	}
}

class TST_symbolEditorPages : public UnitTest::Test
{
	TEST_CLASS(TST_symbolEditorPages)
public:
	TST_symbolEditorPages()
		: Test("TST_symbolEditorPages")
	{
		ADD_TEST(TST_symbolEditorPages::buzzerDoneWhen);
		ADD_TEST(TST_symbolEditorPages::rulesOneStepEach);
		ADD_TEST(TST_symbolEditorPages::groupRuleAndPreview);
		ADD_TEST(TST_symbolEditorPages::definitionPages);
		ADD_TEST(TST_symbolEditorPages::newPartDialog);
		ADD_TEST(TST_symbolEditorPages::blockSymbol);
	}

private:
	// The done-when scenario.
	TEST_FUNCTION(buzzerDoneWhen)
	{
		TEST_START;
		using namespace SymbolEditorPagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(SymbolEditorTestHelpers::newProject(window));
		TEST_ASSERT(window.session().run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(window.session().context().sheet) }, { "format", "none" } }).ok);	// no frame (T-136)
		SheetView* rootView = &window.sheetView();
		const int start = steps(window);

		// The New Part dialog: Load, name Buzzer; OK is one step and opens the editor.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("dialog.newPart")).ok);
		NewPartDialog* dialog = UnitTest::Gui::find<NewPartDialog>(QStringLiteral("dialog.newPart"));
		TEST_ASSERT(dialog != nullptr && dialog->isVisible());
		if (!dialog)
			return;
		TEST_ASSERT(dialog->setBehaviour(QStringLiteral("Load")));
		TEST_ASSERT(UnitTest::Gui::clearAndType(&dialog->nameField(), QStringLiteral("Buzzer")));
		QDialogButtonBox* buttons = UnitTest::Gui::find<QDialogButtonBox>(QStringLiteral("newPart.buttons"));
		TEST_ASSERT(buttons && UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
		QApplication::processEvents();
		TEST_COMPARE(steps(window), start + 1);
		QUuid part;
		for (const auto& [id, definition] : window.session().context().project.definitions())
			if (definition.kind() == Definition::Kind::Part && localized(definition.name, "en") == QStringLiteral("Buzzer"))
				part = id;
		TEST_ASSERT(!part.isNull());
		SymbolEditor* editor = window.symbolEditors().editor(part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const Definition* buzzer = window.session().context().project.definition(part);
		TEST_ASSERT(buzzer && buzzer->behaviour == QStringLiteral("Load") && buzzer->category == QStringLiteral("custom"));
		TEST_COMPARE(int(editor->draft().pins.size()), 2);	// Load's pair

		// A circle and its rule: three steps (circle, rule, signal).
		const int circle = drawCircle(window, *editor, QPointF(0, 0));
		TEST_ASSERT(circle >= 0);
		if (circle < 0)
			return;
		TEST_COMPARE(steps(window), start + 2);
		SymbolRulesPage* rules = editor->panel()->findChild<SymbolRulesPage*>();
		TEST_ASSERT(showEditorPage(*editor, QStringLiteral(".page.rules")));
		TEST_ASSERT(rules != nullptr);
		if (!rules)
			return;
		selectShape(*editor, std::size_t(circle));
		TEST_ASSERT(rules->shape() == std::optional<std::size_t>(std::size_t(circle)));
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>(editor->objectName() + QStringLiteral(".rules.add"))));
		TEST_COMPARE(steps(window), start + 3);
		TEST_ASSERT(rules->signalNames().contains(QStringLiteral("on")));
		QComboBox* signal = UnitTest::Gui::find<QComboBox>(editor->objectName() + QStringLiteral(".rules.state.0.signal"));
		TEST_ASSERT(signal != nullptr);
		if (signal && signal->currentText() != QStringLiteral("on"))
		{
			TEST_ASSERT(pick(signal, signal->findText(QStringLiteral("on"))));
			TEST_COMPARE(steps(window), start + 4);
		}
		const int ruleSteps = steps(window);
		const Symbol* symbol = storedSymbol(window, part);
		TEST_ASSERT(symbol && symbol->shapes.size() > std::size_t(circle) && symbol->shapes[circle].rules.size() == 1);
		if (!symbol || symbol->shapes.size() <= std::size_t(circle) || symbol->shapes[circle].rules.size() != 1)
			return;
		const SymbolRule& rule = symbol->shapes[circle].rules.front();
		TEST_ASSERT(rule.kind == SymbolRule::Kind::State && rule.target == SymbolRule::Target::Fill);
		TEST_ASSERT(rule.states.size() == 1 && rule.states[0].when.signal == QStringLiteral("on") && rule.states[0].when.test == SymbolCondition::Test::On);
		TEST_ASSERT(rule.states.size() == 1 && rule.states[0].value == SymbolValue(QStringLiteral("lamp")));
		TEST_COMPARE(SymbolRulesPage::describe(rule), QStringLiteral("Fill: on ") + QChar(0x2192) + QStringLiteral(" lamp"));
		const std::size_t number = SymbolRulesPage::ruleNumber(*symbol, std::size_t(circle), 0);

		// The preview tries the rule without a simulation.
		TEST_ASSERT(!window.session().context().simulating());
		QCheckBox* on = UnitTest::Gui::find<QCheckBox>(editor->objectName() + QStringLiteral(".rules.signal.on"));
		TEST_ASSERT(on != nullptr);
		if (on)
		{
			TEST_ASSERT(UnitTest::Gui::setChecked(on, true));
			const AnimatedValue* lit = rules->preview().value(number);
			TEST_ASSERT(lit && lit->value == SymbolValue(QStringLiteral("lamp")));
			TEST_ASSERT(UnitTest::Gui::setChecked(on, false));
			const AnimatedValue* dark = rules->preview().value(number);
			TEST_ASSERT(!dark || !(dark->value == SymbolValue(QStringLiteral("lamp"))));
		}
		TEST_COMPARE(steps(window), ruleSteps);	// the preview is no edit

		// Back to the sheet: supply, pushbutton and the buzzer, wired.
		QWidget* rootPage = pageOf(window, rootView);
		TEST_ASSERT(rootPage != nullptr);
		if (!rootPage)
			return;
		window.centreArea().showPage(rootPage);
		QApplication::processEvents();
		ProjectSession& session = window.session();
		const auto place = [&session](const QString& definition, int x, int y) {
			return Id(session.run(QStringLiteral("edit.place"), { { "definition", definition }, { "x", x }, { "y", y } }).data.toULongLong());
		};
		const auto wire = [&session](const std::vector<QPoint>& points) {
			QVariantList list;
			for (const QPoint& p : points)
				list.append(QVariant(QVariantList{ p.x(), p.y() }));
			return session.run(QStringLiteral("edit.addWire"), { { "points", list } }).ok;
		};
		const Id supply = place(kSupply, 0, 10);
		const Id button = place(kPushbuttonNo, 10, 10);
		const Id instance = place(idText(part), 20, 10);
		TEST_ASSERT(supply && button && instance);
		TEST_ASSERT(wire({ { 0, 8 }, { 10, 8 } }));
		TEST_ASSERT(wire({ { 10, 12 }, { 15, 12 }, { 15, 8 }, { 20, 8 } }));
		TEST_ASSERT(wire({ { 20, 12 }, { 20, 16 }, { 0, 16 }, { 0, 12 } }));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.fit")).ok);
		QApplication::processEvents();

		// Run; pressing the pushbutton fills the circle with the lamp colour, releasing clears it.
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.05));
		SheetView& view = window.sheetView();
		TEST_ASSERT(&view == rootView);
		const Definition* root = session.context().project.definition(session.context().project.root);
		TEST_ASSERT(root && root->instance(instance));
		if (!root || !root->instance(instance))
			return;
		const QRectF box = instanceBounds(session.context().project, *root->instance(instance));
		const QColor lamp = ParityTestHelpers::themeOf(view).lamp;
		const AnimatedValue* before = view.animation().value({}, instance, number);
		TEST_ASSERT(!before || !(before->value == SymbolValue(QStringLiteral("lamp"))));
		const int darkPixels = M3TestHelpers::colourInBox(view, box, lamp);
		const std::optional<QPointF> at = view.viewportPosition(button);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		LatchSliceTestHelpers::press(view, *at);
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.1));
		const AnimatedValue* pressed = view.animation().value({}, instance, number);
		TEST_ASSERT(pressed && pressed->value == SymbolValue(QStringLiteral("lamp")));
		const int litPixels = M3TestHelpers::colourInBox(view, box, lamp);
		TEST_ASSERT_M(litPixels > darkPixels + 20, QStringLiteral("lamp pixels %1 -> %2").arg(darkPixels).arg(litPixels).toStdString());
		LatchSliceTestHelpers::release(view, *at);
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.1));
		const AnimatedValue* released = view.animation().value({}, instance, number);
		TEST_ASSERT(!released || !(released->value == SymbolValue(QStringLiteral("lamp"))));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Add, kind, target, a state added and removed, a transition and the rule removed: one step each, undone step by step.
	TEST_FUNCTION(rulesOneStepEach)
	{
		TEST_START;
		using namespace SymbolEditorPagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(SymbolEditorTestHelpers::newProject(window));
		const QUuid part = newPart(window, QStringLiteral("Indicator"), QStringLiteral("Load"));
		SymbolEditor* editor = openEditor(window, part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		SymbolRulesPage* rules = editor->panel()->findChild<SymbolRulesPage*>();
		TEST_ASSERT(showEditorPage(*editor, QStringLiteral(".page.rules")));
		TEST_ASSERT(rules != nullptr);
		const int circle = drawCircle(window, *editor, QPointF(0, 0));
		TEST_ASSERT(circle >= 0);
		if (!rules || circle < 0)
			return;
		const QString name = editor->objectName() + QStringLiteral(".rules.");
		const int base = steps(window);
		const auto ruleOf = [&]() -> const SymbolRule* {
			const Symbol* symbol = storedSymbol(window, part);
			return symbol && symbol->shapes.size() > std::size_t(circle) && !symbol->shapes[circle].rules.empty() ? &symbol->shapes[circle].rules.front() : nullptr;
		};

		// Nothing selected: no rule can be added.
		editor->setSelection({});
		QApplication::processEvents();
		TEST_ASSERT(!rules->shape().has_value());
		TEST_ASSERT(!rules->addRule());
		TEST_COMPARE(steps(window), base);

		selectShape(*editor, std::size_t(circle));
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>(name + QStringLiteral("add"))));
		TEST_COMPARE(steps(window), base + 1);
		TEST_ASSERT(ruleOf() && ruleOf()->target == SymbolRule::Target::Fill);
		TEST_COMPARE(rules->currentRule(), 0);

		// The target: stroke; the state's value follows the target's default.
		TEST_ASSERT(pickData(UnitTest::Gui::find<QComboBox>(name + QStringLiteral("target")), int(SymbolRule::Target::Stroke)));
		TEST_COMPARE(steps(window), base + 2);
		TEST_ASSERT(ruleOf() && ruleOf()->target == SymbolRule::Target::Stroke);
		TEST_ASSERT(ruleOf() && ruleOf()->states.size() == 1 && ruleOf()->states[0].value == SymbolRulesPage::defaultValue(SymbolRule::Target::Stroke));

		// A second state, then removed.
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>(name + QStringLiteral("addState"))));
		TEST_COMPARE(steps(window), base + 3);
		TEST_ASSERT(ruleOf() && ruleOf()->states.size() == 2);
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>(name + QStringLiteral("removeState"))));
		TEST_COMPARE(steps(window), base + 4);
		TEST_ASSERT(ruleOf() && ruleOf()->states.size() == 1);

		// A transition of 0.25 s.
		QDoubleSpinBox* duration = UnitTest::Gui::find<QDoubleSpinBox>(name + QStringLiteral("duration"));
		TEST_ASSERT(duration && ForeignInputGuardTestHelpers::commitSpinValue(duration, 0.25));
		TEST_COMPARE(steps(window), base + 5);
		TEST_ASSERT(ruleOf() && ruleOf()->transition && qAbs(ruleOf()->transition->duration - 0.25) < 1e-9);

		// The kind: rotation proportional to a signal.
		TEST_ASSERT(pickData(UnitTest::Gui::find<QComboBox>(name + QStringLiteral("target")), int(SymbolRule::Target::Rotation)));
		TEST_COMPARE(steps(window), base + 6);
		TEST_ASSERT(pickData(UnitTest::Gui::find<QComboBox>(name + QStringLiteral("kind")), int(SymbolRule::Kind::Proportional)));
		TEST_COMPARE(steps(window), base + 7);
		TEST_ASSERT(ruleOf() && ruleOf()->kind == SymbolRule::Kind::Proportional && !ruleOf()->signal.isEmpty());

		// Removed.
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>(name + QStringLiteral("remove"))));
		TEST_COMPARE(steps(window), base + 8);
		TEST_ASSERT(ruleOf() == nullptr);

		// Undo step by step.
		TEST_ASSERT(undo(window));
		TEST_ASSERT(ruleOf() && ruleOf()->kind == SymbolRule::Kind::Proportional);
		TEST_ASSERT(undo(window));
		TEST_ASSERT(ruleOf() && ruleOf()->kind == SymbolRule::Kind::State && ruleOf()->target == SymbolRule::Target::Rotation);
		TEST_ASSERT(undo(window));
		TEST_ASSERT(ruleOf() && ruleOf()->target == SymbolRule::Target::Stroke && ruleOf()->transition.has_value());
		TEST_ASSERT(undo(window));
		TEST_ASSERT(ruleOf() && !ruleOf()->transition.has_value());
		TEST_ASSERT(undo(window));
		TEST_ASSERT(ruleOf() && ruleOf()->states.size() == 2);
		TEST_ASSERT(undo(window));
		TEST_ASSERT(ruleOf() && ruleOf()->states.size() == 1);
		TEST_ASSERT(undo(window));
		TEST_ASSERT(ruleOf() && ruleOf()->target == SymbolRule::Target::Fill);
		TEST_ASSERT(undo(window));
		TEST_ASSERT(ruleOf() == nullptr);
		TEST_COMPARE(steps(window), base);
	}

	// A group carries a rule (it drives the group as a whole and keeps the group from being ungrouped); the preview
	// runs the rule's transition on its own clock.
	TEST_FUNCTION(groupRuleAndPreview)
	{
		TEST_START;
		using namespace SymbolEditorPagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(SymbolEditorTestHelpers::newProject(window));
		const QUuid part = newPart(window, QStringLiteral("Beacon"), QStringLiteral("Load"));
		SymbolEditor* editor = openEditor(window, part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		SymbolRulesPage* rules = editor->panel()->findChild<SymbolRulesPage*>();
		TEST_ASSERT(showEditorPage(*editor, QStringLiteral(".page.rules")));
		const int first = drawCircle(window, *editor, QPointF(-1, 0));
		const int second = drawCircle(window, *editor, QPointF(1, 0));
		TEST_ASSERT(rules && first >= 0 && second >= 0);
		if (!rules || first < 0 || second < 0)
			return;
		editor->setSelection({ SymbolItem{ SymbolItem::Kind::Shape, std::size_t(first) }, SymbolItem{ SymbolItem::Kind::Shape, std::size_t(second) } });
		TEST_ASSERT(!rules->shape().has_value());	// two shapes: no rules
		TEST_ASSERT(editor->groupSelection());
		const Symbol* symbol = storedSymbol(window, part);
		TEST_ASSERT(symbol && symbol->shapes.back().type == SymbolShape::Type::Group);
		if (!symbol)
			return;
		const std::size_t group = symbol->shapes.size() - 1;
		selectShape(*editor, group);
		TEST_ASSERT(rules->shape() == std::optional<std::size_t>(group));
		const int base = steps(window);
		TEST_ASSERT(addLampRule(*rules));
		TEST_ASSERT(rules->changeRule([](SymbolRule& rule) {
			rule.target = SymbolRule::Target::Opacity;
			rule.states.at(0).value = 0.2;
			SymbolTransition transition;
			transition.duration = 0.4;
			rule.transition = transition;
		}));
		symbol = storedSymbol(window, part);
		TEST_ASSERT(symbol && symbol->shapes[group].rules.size() == 1);
		TEST_ASSERT(steps(window) <= base + 3);
		// A group with rules is not ungrouped.
		const int withRule = steps(window);
		TEST_ASSERT(!editor->ungroupSelection());
		TEST_COMPARE(steps(window), withRule);

		// The preview: on eases the opacity from 1 to 0.2 over 0.4 s on the preview's own clock.
		const std::size_t number = SymbolRulesPage::ruleNumber(*symbol, group, 0);
		SymbolAnimationPreview& preview = rules->preview();
		preview.restart();
		preview.setSignal(QStringLiteral("on"), true);
		preview.advance(0.2);
		const AnimatedValue* half = preview.value(number);
		const double* halfOpacity = half ? std::get_if<double>(&half->value) : nullptr;
		TEST_ASSERT_M(halfOpacity && *halfOpacity < 0.95 && *halfOpacity > 0.25, halfOpacity ? std::to_string(*halfOpacity) : std::string("none"));
		preview.advance(0.3);
		const AnimatedValue* done = preview.value(number);
		const double* doneOpacity = done ? std::get_if<double>(&done->value) : nullptr;
		TEST_ASSERT(doneOpacity && qAbs(*doneOpacity - 0.2) < 1e-6);
		TEST_ASSERT(!preview.image(QSize(120, 120)).isNull());
		TEST_ASSERT(!window.session().context().simulating());
		TEST_COMPARE(steps(window), withRule);

		// Undo takes the rule off the group.
		while (steps(window) > base)
			TEST_ASSERT(undo(window));
		symbol = storedSymbol(window, part);
		TEST_ASSERT(symbol && symbol->shapes[group].rules.empty());
	}

	// Parameters (dialog OK), actions (binding text, exposure), info (German name) and export: one step each.
	TEST_FUNCTION(definitionPages)
	{
		TEST_START;
		using namespace SymbolEditorPagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(SymbolEditorTestHelpers::newProject(window));
		const QUuid part = SymbolEditorTestHelpers::newContact(window, QStringLiteral("Key switch"));
		SymbolEditor* editor = openEditor(window, part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const QString name = editor->objectName();
		for (const char* page : { ".page.rules", ".page.parameters", ".page.actions", ".page.info" })
			TEST_ASSERT_M(UnitTest::Gui::find<QWidget>(name + QString::fromLatin1(page)) != nullptr, page);
		const auto stored = [&]() { return window.session().context().project.definition(part); };

		// Parameters: the dialog's OK runs definition.setParameters once.
		SymbolParametersPage* parameters = editor->panel()->findChild<SymbolParametersPage*>();
		TEST_ASSERT(parameters != nullptr);
		if (parameters && stored() && !stored()->parameters.empty())
		{
			int base = steps(window);
			BlockParametersDialog* dialog = parameters->openDialog();
			TEST_ASSERT(dialog != nullptr);
			if (dialog)
			{
				QTableWidgetItem* label = dialog->table().item(0, BlockParametersDialog::LabelEnColumn);
				TEST_ASSERT(label != nullptr);
				if (label)
					label->setText(QStringLiteral("Renamed parameter"));
				QDialogButtonBox* buttons = dialog->findChild<QDialogButtonBox*>();
				TEST_ASSERT(buttons && UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
				QApplication::processEvents();
				TEST_COMPARE(steps(window), base + 1);
				TEST_ASSERT(stored() && localized(stored()->parameters.front().label, "en") == QStringLiteral("Renamed parameter"));
				TEST_ASSERT(parameters->table().item(0, 1) && parameters->table().item(0, 1)->text() == localized(stored()->parameters.front().label, uiLanguage()));
			}
		}

		// Actions: the binding text and the exposure, one step each.
		SymbolActionsPage* actions = editor->panel()->findChild<SymbolActionsPage*>();
		TEST_ASSERT(actions != nullptr);
		if (actions && stored())
		{
			if (stored()->actions.empty())
			{
				QComboBox* addKey = UnitTest::Gui::find<QComboBox>(name + QStringLiteral(".actions.addKey"));
				TEST_ASSERT(addKey && addKey->count() > 0);
				if (addKey && addKey->count() > 0)
				{
					const int base = steps(window);
					TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>(name + QStringLiteral(".actions.add"))));
					TEST_COMPARE(steps(window), base + 1);
				}
			}
			TEST_ASSERT(!stored()->actions.empty());
			if (!stored()->actions.empty())
			{
				int base = steps(window);
				QTableWidgetItem* binding = actions->table().item(0, SymbolActionsPage::BindingColumn);
				TEST_ASSERT(binding != nullptr);
				if (binding)
					binding->setText(QStringLiteral("key F5 toggle, device"));
				QApplication::processEvents();
				TEST_COMPARE(steps(window), base + 1);
				const ActionBinding& stand = stored()->actions.front().defaultBinding;
				TEST_ASSERT(stand.size() == 2 && stand[0].kind == ActionSource::Kind::Key && stand[0].key == QStringLiteral("F5") &&
							stand[0].mode == ActionSource::Mode::Toggle && stand[1].kind == ActionSource::Kind::Device);
				// A text that does not read is refused on the page: no step, the stored text shown again.
				binding = actions->table().item(0, SymbolActionsPage::BindingColumn);
				if (binding)
					binding->setText(QStringLiteral("joystick"));
				QApplication::processEvents();
				TEST_COMPARE(steps(window), base + 1);
				binding = actions->table().item(0, SymbolActionsPage::BindingColumn);
				TEST_ASSERT(binding && binding->text() == QStringLiteral("key F5 toggle, device"));

				QComboBox* exposure = UnitTest::Gui::find<QComboBox>(name + QStringLiteral(".actions.exposure.0"));
				TEST_ASSERT(exposure != nullptr);
				if (exposure)
				{
					const int other = exposure->currentIndex() == 0 ? 1 : 0;
					TEST_ASSERT(pick(exposure, other));
					TEST_COMPARE(steps(window), base + 2);
				}
				TEST_COMPARE(SymbolActionsPage::bindingText(*SymbolActionsPage::parseBinding(QStringLiteral("mouse toggle,key F2"))), QStringLiteral("mouse toggle, key F2"));
				TEST_ASSERT(!SymbolActionsPage::parseBinding(QStringLiteral("mouse sideways")).has_value());
			}
		}

		// Info: the German name keeps the English one; one step.
		TEST_ASSERT(showEditorPage(*editor, QStringLiteral(".page.info")));
		QLineEdit* german = UnitTest::Gui::find<QLineEdit>(name + QStringLiteral(".info.name.de"));
		TEST_ASSERT(german != nullptr);
		if (german)
		{
			const int base = steps(window);
			TEST_ASSERT(UnitTest::Gui::clearAndType(german, QStringLiteral("Schluesselschalter")));
			TEST_ASSERT(UnitTest::Gui::keyClick(german, Qt::Key_Return));
			QApplication::processEvents();
			TEST_COMPARE(steps(window), base + 1);
			TEST_ASSERT(stored() && localized(stored()->name, "de") == QStringLiteral("Schluesselschalter"));
			TEST_ASSERT(stored() && localized(stored()->name, "en") == QStringLiteral("Key switch"));
			// Finishing again without a change is no step.
			TEST_ASSERT(UnitTest::Gui::keyClick(german, Qt::Key_Return));
			TEST_COMPARE(steps(window), base + 1);
		}

		// Export through library.export to the file the prompt gives.
		SymbolInfoPage* info = editor->panel()->findChild<SymbolInfoPage*>();
		QTemporaryDir directory;
		TEST_ASSERT(info && directory.isValid());
		if (info && directory.isValid())
		{
			const QString file = QDir(directory.path()).filePath(QStringLiteral("parts.cslib"));
			info->setFilePrompt([file]() { return file; });
			TEST_ASSERT(info->exportToLibrary());
			TEST_ASSERT(QFile::exists(file));
			info->setFilePrompt([]() { return QString(); });
			TEST_ASSERT(!info->exportToLibrary());	// cancelled
		}
	}

	// dialog.newPart: an empty name shows the error and creates nothing; ANSI opens the editor on the ANSI symbol;
	// arguments fill the dialog in; an unknown behaviour is refused.
	TEST_FUNCTION(newPartDialog)
	{
		TEST_START;
		using namespace SymbolEditorPagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(SymbolEditorTestHelpers::newProject(window));
		const int base = steps(window);
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("dialog.newPart"), { { "behaviour", "NoSuchBehaviour" } }).ok);
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("dialog.newPart"), { { "standard", "DIN" } }).ok);

		TEST_ASSERT(window.actionHub().run(QStringLiteral("dialog.newPart"), { { "behaviour", "Load" }, { "standard", "ANSI" } }).ok);
		NewPartDialog* dialog = UnitTest::Gui::find<NewPartDialog>(QStringLiteral("dialog.newPart"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_COMPARE(dialog->behaviourBox().currentData().toString(), QStringLiteral("Load"));
		TEST_COMPARE(dialog->standardBox().currentData().toString(), QStringLiteral("ANSI"));
		TEST_COMPARE(dialog->categoryBox().currentText(), QStringLiteral("custom"));
		QLabel* error = UnitTest::Gui::find<QLabel>(QStringLiteral("newPart.error"));
		QDialogButtonBox* buttons = UnitTest::Gui::find<QDialogButtonBox>(QStringLiteral("newPart.buttons"));
		TEST_ASSERT(error && buttons);
		if (!error || !buttons)
			return;
		TEST_ASSERT(UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
		TEST_ASSERT(error->isVisible() && !error->text().isEmpty());
		TEST_ASSERT(dialog->isVisible());
		TEST_COMPARE(steps(window), base);

		TEST_ASSERT(UnitTest::Gui::clearAndType(&dialog->nameField(), QStringLiteral("Horn")));
		dialog->categoryBox().setEditText(QStringLiteral("signalling"));
		TEST_ASSERT(UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
		QApplication::processEvents();
		TEST_COMPARE(steps(window), base + 1);	// part.new with the category: one step
		SymbolEditor* editor = nullptr;
		QUuid part;
		for (const auto& [id, definition] : window.session().context().project.definitions())
			if (localized(definition.name, "en") == QStringLiteral("Horn"))
				part = id;
		TEST_ASSERT(!part.isNull());
		editor = window.symbolEditors().editor(part);
		TEST_ASSERT(editor != nullptr);
		if (editor)
			TEST_COMPARE(editor->standard(), QStringLiteral("ANSI"));
		const Definition* horn = window.session().context().project.definition(part);
		TEST_ASSERT(horn && horn->category == QStringLiteral("signalling") && horn->behaviour == QStringLiteral("Load"));
		TEST_ASSERT(undo(window));
		TEST_ASSERT(window.session().context().project.definition(part) == nullptr);
	}

	// A block below the root: the editor starts from the generated appearance; a circle makes it the block's own
	// symbol (one step); Use Appearance removes it again (one step); undo brings it back. Pins are the ports.
	TEST_FUNCTION(blockSymbol)
	{
		TEST_START;
		using namespace SymbolEditorPagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(SymbolEditorTestHelpers::newProject(window));
		const CommandResult made = window.actionHub().run(QStringLiteral("block.new"), { { "name", "Pump unit" } });
		TEST_ASSERT(made.ok);
		const QUuid block = QUuid::fromString(made.data.toString());
		const QUuid root = window.session().context().project.root;

		// The root has no symbol.
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", idText(root) } }).ok);

		SymbolEditor* editor = openEditor(window, block);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const QString name = editor->objectName();
		TEST_ASSERT(editor->isBlock() && editor->usesAppearance() && !editor->hasSymbol());
		TEST_ASSERT(UnitTest::Gui::find<QWidget>(name + QStringLiteral(".page.rules")) != nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>(name + QStringLiteral(".page.info")) != nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>(name + QStringLiteral(".page.parameters")) == nullptr);
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("symbol.pin"))->isEnabled());
		QPushButton* use = UnitTest::Gui::find<QPushButton>(name + QStringLiteral(".useAppearance"));
		TEST_ASSERT(use && !use->isEnabled());
		const Symbol appearance = editor->draft().symbol;
		TEST_ASSERT(!appearance.shapes.empty());	// the generated rectangle
		const int base = steps(window);

		const int circle = drawCircle(window, *editor, QPointF(0, 0));
		TEST_ASSERT(circle >= 0);
		TEST_COMPARE(steps(window), base + 1);
		TEST_ASSERT(editor->hasSymbol() && !editor->usesAppearance());
		const Symbol* own = storedSymbol(window, block);
		TEST_ASSERT(own && own->shapes.size() == appearance.shapes.size() + 1);
		TEST_ASSERT(use && use->isEnabled());

		TEST_ASSERT(use && UnitTest::Gui::click(use));
		QApplication::processEvents();
		TEST_COMPARE(steps(window), base + 2);
		TEST_ASSERT(storedSymbol(window, block) == nullptr);
		TEST_ASSERT(editor->usesAppearance());
		TEST_ASSERT(editor->draft().symbol == appearance);

		TEST_ASSERT(undo(window));
		TEST_ASSERT(storedSymbol(window, block) != nullptr && editor->hasSymbol());
		TEST_ASSERT(undo(window));
		TEST_ASSERT(storedSymbol(window, block) == nullptr && editor->usesAppearance());
		TEST_COMPARE(steps(window), base);
	}
};

TEST_INSTANTIATE(TST_symbolEditorPages);

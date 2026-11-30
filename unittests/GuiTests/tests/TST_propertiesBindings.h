// @file TST_propertiesBindings.h
// @brief The Properties panel (T-046): the action binding editor (a key bound to S1, a clash with a command
// shortcut that follows the shortcut settings, the same key on another instance, reset) and several selected parts
// (shared fields, mixed values, one edit and one undo step for all), and the Device source's label, help line and
// disabled state (T-215). Unthreaded; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/TST_propertiesPanel.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardItemModel>

namespace PropertiesBindingsTestHelpers
{
	using namespace CircuitSimulator;
	using namespace PropertiesPanelTestHelpers;

	// The id of the first part with the tag `tag` (query.parts).
	inline Id partTagged(MainWindow& window, const QString& tag)
	{
		for (const QVariant& part : window.session().run(QStringLiteral("query.parts")).data.toList())
			if (part.toMap().value(QStringLiteral("tag")).toString() == tag)
				return Id(part.toMap().value(QStringLiteral("id")).toULongLong());
		return 0;
	}

	// The instance's own binding of `action`; nullopt when it uses the definition's default.
	inline std::optional<ActionBinding> ownBinding(MainWindow& window, Id instance, const QString& action)
	{
		const Definition* block = rootBlock(window);
		const Instance* found = block ? block->instance(instance) : nullptr;
		if (!found || !found->actions.count(action))
			return std::nullopt;
		return found->actions.at(action);
	}

	// Waits until no field named `field` is shown.
	inline bool waitGone(const QString& field)
	{
		return UnitTest::Gui::waitFor([&field]() {
			QApplication::processEvents();
			QWidget* found = UnitTest::Gui::find<QWidget>(field);
			return found == nullptr || !found->isVisible();
		});
	}

	// Clicks "Add key" of switchManual, presses `key` in the new key row and waits for the rebuilt form.
	inline bool addKey(Qt::Key key, int row)
	{
		QPushButton* add = waitFind<QPushButton>(QStringLiteral("properties.action.switchManual.add"));
		if (!add || !UnitTest::Gui::click(add))
			return false;
		QKeySequenceEdit* edit = waitFind<QKeySequenceEdit>(QStringLiteral("properties.action.switchManual.%1.key").arg(row));
		if (!edit || !UnitTest::Gui::keyClick(edit, key))
			return false;
		return UnitTest::Gui::waitFor([]() {
			QApplication::processEvents();
			QPushButton* again = UnitTest::Gui::find<QPushButton>("properties.action.switchManual.add");
			return again && again->isVisible() && again->isEnabled();	// the unsaved row is gone
		});
	}
}

class TST_propertiesBindings : public UnitTest::Test
{
	TEST_CLASS(TST_propertiesBindings)
public:
	TST_propertiesBindings()
		: Test("TST_propertiesBindings")
	{
		ADD_TEST(TST_propertiesBindings::bindF5ToS1);
		ADD_TEST(TST_propertiesBindings::shortcutClashAndSharedKey);
		ADD_TEST(TST_propertiesBindings::ratedVoltageOfThreeLamps);
		ADD_TEST(TST_propertiesBindings::mixedBindings);
		ADD_TEST(TST_propertiesBindings::deviceSourceLabels);
	}

private:
	// D5 two-hand control: F5 is added to S1 next to its mouse source, in one step; undo removes it.
	TEST_FUNCTION(bindF5ToS1)
	{
		TEST_START;
		using namespace PropertiesBindingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		const Id s1 = partTagged(window, QStringLiteral("S1"));
		TEST_ASSERT(s1 != 0);
		QComboBox* kind = selectAndFind<QComboBox>(window, s1, QStringLiteral("properties.action.switchManual.0.kind"));
		TEST_ASSERT(kind != nullptr);
		if (!kind)
			return;
		TEST_COMPARE(kind->currentData().toString(), QStringLiteral("mouse"));
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("properties.action.switch") == nullptr);	// read-only: not shown
		QPushButton* reset = UnitTest::Gui::find<QPushButton>("properties.action.switchManual.reset");
		TEST_ASSERT(reset && !reset->isEnabled());

		const int steps = window.session().undoStack().count();
		TEST_ASSERT(addKey(Qt::Key_F5, 1));
		const std::optional<ActionBinding> bound = ownBinding(window, s1, QStringLiteral("switchManual"));
		TEST_ASSERT(bound && bound->size() == 2);
		if (bound && bound->size() == 2)
		{
			TEST_ASSERT(bound->at(0).kind == ActionSource::Kind::Mouse && bound->at(0).mode == ActionSource::Mode::Hold);
			TEST_ASSERT(bound->at(1).kind == ActionSource::Kind::Key && bound->at(1).key == QStringLiteral("F5")
						&& bound->at(1).mode == ActionSource::Mode::Hold);
		}
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		QKeySequenceEdit* key = waitFind<QKeySequenceEdit>(QStringLiteral("properties.action.switchManual.1.key"));
		TEST_ASSERT(key && key->keySequence() == QKeySequence(Qt::Key_F5));
		TEST_ASSERT(UnitTest::Gui::find<QLabel>("properties.action.switchManual.clash") == nullptr);	// F5 is no command shortcut

		// Toggle mode on the key row: one more step.
		QComboBox* mode = UnitTest::Gui::find<QComboBox>("properties.action.switchManual.1.mode");
		TEST_ASSERT(mode && UnitTest::Gui::selectComboIndex(mode, mode->findData(QStringLiteral("toggle"))));
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			const std::optional<ActionBinding> now = ownBinding(window, s1, QStringLiteral("switchManual"));
			return now && now->size() == 2 && now->at(1).mode == ActionSource::Mode::Toggle;
		}));
		TEST_COMPARE(window.session().undoStack().count(), steps + 2);

		// Undo twice: back to the part's default binding.
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(!ownBinding(window, s1, QStringLiteral("switchManual")));
		TEST_ASSERT(waitGone(QStringLiteral("properties.action.switchManual.1.key")));
	}

	// R is the Rotate shortcut: a warning. F6 also on S2: an info on S1. Remove and reset go back.
	TEST_FUNCTION(shortcutClashAndSharedKey)
	{
		TEST_START;
		using namespace PropertiesBindingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		const Id s1 = partTagged(window, QStringLiteral("S1"));
		const Id s2 = partTagged(window, QStringLiteral("S2"));
		TEST_ASSERT(s1 != 0 && s2 != 0);
		TEST_ASSERT(selectAndFind<QComboBox>(window, s1, QStringLiteral("properties.action.switchManual.0.kind")) != nullptr);

		TEST_ASSERT(addKey(Qt::Key_R, 1));
		QLabel* clash = waitFind<QLabel>(QStringLiteral("properties.action.switchManual.clash"));
		TEST_ASSERT(clash != nullptr);
		QAction* rotate = window.actionHub().action(QStringLiteral("edit.rotate"));
		TEST_ASSERT(rotate != nullptr);
		if (clash && rotate)
			TEST_ASSERT_M(clash->text().contains(rotate->text()), clash->text().toStdString());

		// Rotate moved to F2 in the settings: the warning goes at once; back to R, it returns.
		AppSettingsStore& settings = AppSettingsStore::instance();
		TEST_ASSERT(settings.setShortcut(QStringLiteral("edit.rotate"), QKeySequence(Qt::Key_F2)));
		TEST_ASSERT(waitGone(QStringLiteral("properties.action.switchManual.clash")));
		settings.resetShortcut(QStringLiteral("edit.rotate"));
		TEST_ASSERT(waitFind<QLabel>(QStringLiteral("properties.action.switchManual.clash")) != nullptr);

		// The same key on another instance: an info naming it.
		TEST_ASSERT(window.session().run(QStringLiteral("edit.setActionBinding"),
										 { { "instance", qulonglong(s2) }, { "key", "switchManual" },
										   { "binding", QVariantList{ QVariantMap{ { "kind", "key" }, { "key", "R" } } } } }).ok);
		QLabel* shared = waitFind<QLabel>(QStringLiteral("properties.action.switchManual.shared"));
		TEST_ASSERT(shared && shared->text().contains(QStringLiteral("S2")));

		// Remove the key row: the clash goes; reset returns to the default.
		QPushButton* remove = UnitTest::Gui::find<QPushButton>("properties.action.switchManual.1.remove");
		TEST_ASSERT(remove && UnitTest::Gui::click(remove));
		TEST_ASSERT(waitGone(QStringLiteral("properties.action.switchManual.clash")));
		const std::optional<ActionBinding> left = ownBinding(window, s1, QStringLiteral("switchManual"));
		TEST_ASSERT(left && left->size() == 1 && left->front().kind == ActionSource::Kind::Mouse);
		QPushButton* reset = waitFind<QPushButton>(QStringLiteral("properties.action.switchManual.reset"));
		TEST_ASSERT(reset && reset->isEnabled() && UnitTest::Gui::click(reset));
		TEST_ASSERT(!ownBinding(window, s1, QStringLiteral("switchManual")));
	}

	// B4: three lamps selected, the rated voltage differs (mixed); one entry sets all three in one step, one undo
	// reverts all three.
	TEST_FUNCTION(ratedVoltageOfThreeLamps)
	{
		TEST_START;
		using namespace PropertiesBindingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		ProjectSession& session = window.session();
		const Id h1 = partTagged(window, QStringLiteral("H1"));
		TEST_ASSERT(h1 != 0);
		std::vector<Id> lamps{ h1 };
		for (int x : { 60, 66 })
		{
			const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", x }, { "y", 10 } });
			TEST_ASSERT(placed.ok);
			lamps.push_back(Id(placed.data.toULongLong()));
		}
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", qulonglong(h1) }, { "key", "ratedVoltage" }, { "value", 230.0 } }).ok);

		session.setSelection(lamps);
		QComboBox* voltage = waitFind<QComboBox>(QStringLiteral("properties.parameter.ratedVoltage"));
		TEST_ASSERT(voltage && voltage->isEditable() && voltage->isEnabled());
		if (!voltage)
			return;
		TEST_ASSERT(voltage->currentText().isEmpty() && !voltage->lineEdit()->placeholderText().isEmpty());	// mixed
		TEST_ASSERT(UnitTest::Gui::find<QLineEdit>("properties.tag") == nullptr);	// not shared
		QWidget* power = UnitTest::Gui::find<QWidget>("properties.parameter.power");
		TEST_ASSERT(power && !power->isEnabled());	// read-only on all

		const int steps = session.undoStack().count();
		TEST_ASSERT(enter(voltage->lineEdit(), QStringLiteral("48")));
		for (Id lamp : lamps)
		{
			const std::optional<ParameterValue> value = parameterOf(window, lamp, QStringLiteral("ratedVoltage"));
			TEST_ASSERT(value && std::holds_alternative<double>(*value) && std::get<double>(*value) == 48.0);
		}
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			QComboBox* field = UnitTest::Gui::find<QComboBox>("properties.parameter.ratedVoltage");
			const std::optional<double> shown = field ? parseQuantity(field->currentText(), QStringLiteral("V")) : std::nullopt;
			return shown && *shown == 48.0;
		}));

		// One undo reverts all three.
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(std::get<double>(*parameterOf(window, h1, QStringLiteral("ratedVoltage"))), 230.0);
		TEST_ASSERT(!parameterOf(window, lamps[1], QStringLiteral("ratedVoltage")) && !parameterOf(window, lamps[2], QStringLiteral("ratedVoltage")));
		TEST_ASSERT(session.context().selection == lamps);
	}

	// Two pushbuttons with different bindings show "mixed"; a reset applies to both in one step.
	TEST_FUNCTION(mixedBindings)
	{
		TEST_START;
		using namespace PropertiesBindingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		ProjectSession& session = window.session();
		const Id s1 = partTagged(window, QStringLiteral("S1"));
		const Id s2 = partTagged(window, QStringLiteral("S2"));
		TEST_ASSERT(session.run(QStringLiteral("edit.setActionBinding"),
								{ { "instance", qulonglong(s1) }, { "key", "switchManual" },
								  { "binding", QVariantList{ QVariantMap{ { "kind", "key" }, { "key", "F5" } } } } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setActionBinding"),
								{ { "instance", qulonglong(s2) }, { "key", "switchManual" },
								  { "binding", QVariantList{ QVariantMap{ { "kind", "key" }, { "key", "F6" } } } } }).ok);
		session.setSelection({ s1, s2 });
		TEST_ASSERT(waitFind<QLabel>(QStringLiteral("properties.action.switchManual.mixed")) != nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("properties.action.switchManual.0.kind") == nullptr);

		const int steps = session.undoStack().count();
		QPushButton* reset = UnitTest::Gui::find<QPushButton>("properties.action.switchManual.reset");
		TEST_ASSERT(reset && reset->isEnabled() && UnitTest::Gui::click(reset));
		TEST_ASSERT(!ownBinding(window, s1, QStringLiteral("switchManual")) && !ownBinding(window, s2, QStringLiteral("switchManual")));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(waitGone(QStringLiteral("properties.action.switchManual.mixed")));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(ownBinding(window, s1, QStringLiteral("switchManual")) && ownBinding(window, s2, QStringLiteral("switchManual")));
	}

	// T-215: the Device source is named after the linked device ("Linked device (K1)", "Device (not linked)") with a
	// help line, and is disabled on a pushbutton, whose own action would follow its own drive and latch.
	TEST_FUNCTION(deviceSourceLabels)
	{
		TEST_START;
		using namespace PropertiesBindingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		ProjectSession& session = window.session();
		const auto deviceItem = [](QComboBox* kind) -> QStandardItem* {
			QStandardItemModel* items = kind ? qobject_cast<QStandardItemModel*>(kind->model()) : nullptr;
			return items && kind->count() == 3 ? items->item(2) : nullptr;
		};

		// The pushbutton S1 drives its device: Device is shown but disabled, the tooltip says why.
		const Id s1 = partTagged(window, QStringLiteral("S1"));
		TEST_ASSERT(s1 != 0);
		QComboBox* kind = selectAndFind<QComboBox>(window, s1, QStringLiteral("properties.action.switchManual.0.kind"));
		QStandardItem* item = deviceItem(kind);
		TEST_ASSERT(item != nullptr);
		if (!item)
			return;
		TEST_ASSERT(!item->isEnabled());
		TEST_ASSERT(!item->toolTip().isEmpty());

		// A contact bound to a device: its operate action set to Device names the device and shows the help line.
		const Definition* block = rootBlock(window);
		Id contact = 0;
		QString tag;
		for (const Sheet& sheet : block->sheets())
			for (const Instance& instance : sheet.instances())
			{
				const Definition* part = session.context().project.definition(instance.definition);
				const Device* device = block->device(instance.device());
				if (contact == 0 && part && isFollower(*part) && device)
				{
					contact = instance.id();
					tag = device->tag;
				}
			}
		TEST_ASSERT(contact != 0 && !tag.isEmpty());
		if (contact == 0)
			return;
		TEST_ASSERT(session.run(QStringLiteral("edit.setActionBinding"),
								{ { "instance", qulonglong(contact) }, { "key", "switchManual" },
								  { "binding", QVariantList{ QVariantMap{ { "kind", "device" } } } } }).ok);
		kind = selectAndFind<QComboBox>(window, contact, QStringLiteral("properties.action.switchManual.0.kind"));
		item = deviceItem(kind);
		TEST_ASSERT(item != nullptr);
		if (!item)
			return;
		TEST_COMPARE(kind->currentData().toString(), QStringLiteral("device"));
		TEST_COMPARE(item->text(), PropertiesPanel::tr("Linked device (%1)").arg(tag));
		TEST_ASSERT(item->isEnabled());
		QLabel* help = waitFind<QLabel>(QStringLiteral("properties.action.switchManual.deviceHelp"));
		TEST_ASSERT(help && help->text().contains(tag));
		const QString linkedHelp = help ? help->text() : QString();

		// Unbound, the same source is "not linked"; the help line tells how to link it.
		TEST_ASSERT(session.run(QStringLiteral("edit.unbind"), { { "elements", QVariantList{ qulonglong(contact) } } }).ok);
		const QString notLinked = PropertiesPanel::tr("Device (not linked)");
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			QComboBox* now = UnitTest::Gui::find<QComboBox>("properties.action.switchManual.0.kind");
			return now && now->isVisible() && now->count() == 3 && now->itemText(2) == notLinked;
		}));
		help = waitFind<QLabel>(QStringLiteral("properties.action.switchManual.deviceHelp"));
		TEST_ASSERT(help && !help->text().isEmpty() && help->text() != linkedHelp);
	}
};

TEST_INSTANTIATE(TST_propertiesBindings);

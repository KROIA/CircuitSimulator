// @file TST_propertiesPanel.h
// @brief The Properties panel (T-045): parameters with decimal comma and undo, terminal collision, tag rename shown
// on the sheet, exposure, bound-to and linked chips, sheet properties, live values, focusTag. Unthreaded; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace PropertiesPanelTestHelpers
{
	using namespace CircuitSimulator;

	// Counts the paint events of a widget.
	class PaintCounter : public QObject
	{
	public:
		int count = 0;

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override
		{
			if (event->type() == QEvent::Paint)
				++count;
			return QObject::eventFilter(watched, event);
		}
	};

	inline const Definition* rootBlock(MainWindow& window)
	{
		const Project& project = window.session().context().project;
		return project.definition(project.root);
	}

	inline const Device* deviceTagged(MainWindow& window, const QString& tag)
	{
		const Definition* block = rootBlock(window);
		if (block)
			for (const Device& device : block->devices())
				if (device.tag == tag)
					return &device;
		return nullptr;
	}

	// The first instance bound to device `tag` whose part drives it (`driver`) or does not.
	inline const Instance* instanceOf(MainWindow& window, const QString& tag, bool driver)
	{
		const Definition* block = rootBlock(window);
		const Device* device = deviceTagged(window, tag);
		if (!block || !device)
			return nullptr;
		for (const Sheet& sheet : block->sheets())
			for (const Instance& instance : sheet.instances())
			{
				const Definition* part = window.session().context().project.definition(instance.definition);
				if (instance.device() == device->id() && part && part->drives.isEmpty() != driver)
					return &instance;
			}
		return nullptr;
	}

	// Opens the latch example unthreaded and shows the Properties panel.
	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.openProject(QStringLiteral(":/examples/latch.csim"))
			&& window.session().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok;
	}

	// Waits for the field `field` of the rebuilt form.
	template<typename T>
	T* waitFind(const QString& field)
	{
		T* found = nullptr;
		UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			found = UnitTest::Gui::find<T>(field);
			return found != nullptr && found->isVisible();
		});
		return found;
	}

	// Selects an instance and waits for the field `field` of the rebuilt form.
	template<typename T>
	T* selectAndFind(MainWindow& window, Id instance, const QString& field)
	{
		window.session().setSelection({ instance });
		return waitFind<T>(field);
	}

	// Types `text` into a line edit and presses Return.
	inline bool enter(QLineEdit* line, const QString& text)
	{
		return line && UnitTest::Gui::clearAndType(line, text) && UnitTest::Gui::keyClick(line, Qt::Key_Return);
	}

	inline std::optional<ParameterValue> parameterOf(MainWindow& window, Id instance, const QString& key)
	{
		const Definition* block = rootBlock(window);
		const Instance* found = block ? block->instance(instance) : nullptr;
		if (!found || !found->parameters.count(key))
			return std::nullopt;
		return found->parameters.at(key);
	}
}

class TST_propertiesPanel : public UnitTest::Test
{
	TEST_CLASS(TST_propertiesPanel)
public:
	TST_propertiesPanel()
		: Test("TST_propertiesPanel")
	{
		ADD_TEST(TST_propertiesPanel::decimalCommaAndUndo);
		ADD_TEST(TST_propertiesPanel::terminalCollisionRefused);
		ADD_TEST(TST_propertiesPanel::renamedTagShowsOnSheet);
		ADD_TEST(TST_propertiesPanel::exposureAndFocusTag);
		ADD_TEST(TST_propertiesPanel::linkedChipsAndBoundTo);
		ADD_TEST(TST_propertiesPanel::sheetProperties);
		ADD_TEST(TST_propertiesPanel::liveValues);
		ADD_TEST(TST_propertiesPanel::doubleClickOpensProperties);
	}

private:
	TEST_FUNCTION(decimalCommaAndUndo)
	{
		TEST_START;
		using namespace PropertiesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// T-098: the real mouse and activation stay out

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		const Instance* lamp = instanceOf(window, QStringLiteral("H1"), false);
		TEST_ASSERT(lamp != nullptr);
		const Id id = lamp->id();
		QComboBox* voltage = selectAndFind<QComboBox>(window, id, QStringLiteral("properties.parameter.ratedVoltage"));
		TEST_ASSERT(voltage != nullptr && voltage->isEditable() && voltage->isEnabled());

		const int steps = window.session().undoStack().count();
		TEST_ASSERT(enter(voltage->lineEdit(), QStringLiteral("24,5")));
		const std::optional<ParameterValue> value = parameterOf(window, id, QStringLiteral("ratedVoltage"));
		TEST_ASSERT(value && std::holds_alternative<double>(*value));
		TEST_COMPARE(std::get<double>(*value), 24.5);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);	// one edit, one step

		// A unit other than the parameter's is refused with a message, the model is unchanged.
		voltage = waitFind<QComboBox>(QStringLiteral("properties.parameter.ratedVoltage"));
		TEST_ASSERT(voltage != nullptr);
		TEST_ASSERT(enter(voltage->lineEdit(), QStringLiteral("12 A")));
		QLabel* message = UnitTest::Gui::find<QLabel>("properties.message");
		TEST_ASSERT(message && !message->text().isEmpty());
		TEST_COMPARE(std::get<double>(*parameterOf(window, id, QStringLiteral("ratedVoltage"))), 24.5);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);

		// Undo reverts the edit and the field shows the default again.
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(!parameterOf(window, id, QStringLiteral("ratedVoltage")));
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			QComboBox* field = UnitTest::Gui::find<QComboBox>("properties.parameter.ratedVoltage");
			const std::optional<double> shown = field ? parseQuantity(field->currentText(), QStringLiteral("V")) : std::nullopt;
			return shown && *shown == 24.0;
		}));
	}

	TEST_FUNCTION(terminalCollisionRefused)
	{
		TEST_START;
		using namespace PropertiesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		const Instance* contact = instanceOf(window, QStringLiteral("K1"), false);
		TEST_ASSERT(contact != nullptr);
		const Id id = contact->id();
		QLineEdit* terminal = selectAndFind<QLineEdit>(window, id, QStringLiteral("properties.terminal.1"));
		TEST_ASSERT(terminal != nullptr);
		const QString automatic = terminal->text();
		TEST_ASSERT(!automatic.isEmpty());

		// A1 is the coil's terminal on the same device.
		const int steps = window.session().undoStack().count();
		TEST_ASSERT(enter(terminal, QStringLiteral("A1")));
		QLabel* message = UnitTest::Gui::find<QLabel>("properties.message");
		TEST_ASSERT(message && message->isVisible() && message->text().contains(QStringLiteral("A1")));
		TEST_ASSERT(rootBlock(window)->instance(id)->terminalOverrides().empty());
		TEST_COMPARE(window.session().undoStack().count(), steps);
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			QLineEdit* field = UnitTest::Gui::find<QLineEdit>("properties.terminal.1");
			return field && field->text() == automatic;
		}));

		// A free designation is taken and clears the message.
		terminal = UnitTest::Gui::find<QLineEdit>("properties.terminal.1");
		TEST_ASSERT(enter(terminal, QStringLiteral("95")));
		TEST_COMPARE(rootBlock(window)->terminal(window.session().context().project, { id, 1 }), QStringLiteral("95"));
		TEST_ASSERT(!message->isVisible());
	}

	TEST_FUNCTION(renamedTagShowsOnSheet)
	{
		TEST_START;
		using namespace PropertiesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		const Instance* coil = instanceOf(window, QStringLiteral("K1"), true);
		TEST_ASSERT(coil != nullptr);
		const Id device = coil->device();
		QLineEdit* tag = selectAndFind<QLineEdit>(window, coil->id(), QStringLiteral("properties.tag"));
		TEST_ASSERT(tag != nullptr && tag->text() == QStringLiteral("K1"));

		PaintCounter paints;
		window.sheetView().installEventFilter(&paints);
		TEST_ASSERT(enter(tag, QStringLiteral("K7")));
		TEST_COMPARE(rootBlock(window)->device(device)->tag, QStringLiteral("K7"));
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() { return paints.count > 0; }));
		window.sheetView().removeEventFilter(&paints);
		TEST_ASSERT(window.sheetView().viewportPosition(QStringLiteral("K7")).has_value());
		TEST_ASSERT(!window.sheetView().viewportPosition(QStringLiteral("K1")).has_value());
	}

	TEST_FUNCTION(exposureAndFocusTag)
	{
		TEST_START;
		using namespace PropertiesPanelTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		const Instance* coil = instanceOf(window, QStringLiteral("K1"), true);
		TEST_ASSERT(coil != nullptr);
		QLineEdit* tag = selectAndFind<QLineEdit>(window, coil->id(), QStringLiteral("properties.tag"));
		TEST_ASSERT(tag != nullptr);

		// Editable enabled, read-only disabled, hidden (preset of a plain relay) not shown; choices are combos.
		QComboBox* voltage = UnitTest::Gui::find<QComboBox>("properties.parameter.ratedVoltage");
		QWidget* power = UnitTest::Gui::find<QWidget>("properties.parameter.power");
		QComboBox* timing = UnitTest::Gui::find<QComboBox>("properties.parameter.timing");
		TEST_ASSERT(voltage && voltage->isEnabled());
		TEST_ASSERT(power && !power->isEnabled());
		TEST_ASSERT(timing && !timing->isEnabled() && !timing->isEditable());
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("properties.parameter.preset") == nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QLineEdit>("properties.terminal.A1") != nullptr);

		TEST_ASSERT(window.propertiesPanel().focusTag());
		TEST_COMPARE(window.focusWidget(), static_cast<QWidget*>(tag));
		TEST_COMPARE(tag->selectedText(), QStringLiteral("K1"));
	}

	TEST_FUNCTION(linkedChipsAndBoundTo)
	{
		TEST_START;
		using namespace PropertiesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		const Instance* coil = instanceOf(window, QStringLiteral("K1"), true);
		const Instance* contact = instanceOf(window, QStringLiteral("K1"), false);
		TEST_ASSERT(coil && contact);
		const Id contactId = contact->id();
		QPushButton* chip = selectAndFind<QPushButton>(window, coil->id(), QStringLiteral("properties.linked.%1").arg(contactId));
		TEST_ASSERT(chip != nullptr);
		TEST_ASSERT(UnitTest::Gui::click(chip));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ contactId });

		QComboBox* bound = nullptr;
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			bound = UnitTest::Gui::find<QComboBox>("properties.boundTo");
			return bound && bound->isVisible();
		}));
		TEST_COMPARE(bound->currentText(), QStringLiteral("K1"));
		TEST_ASSERT(UnitTest::Gui::find<QLineEdit>("properties.tag") == nullptr);
		TEST_ASSERT(window.propertiesPanel().focusTag());

		// Unbind through the combo: one step, undo binds again.
		const Id device = contact->device();
		TEST_ASSERT(UnitTest::Gui::selectComboIndex(bound, bound->findData(qulonglong(0))));
		TEST_COMPARE(rootBlock(window)->instance(contactId)->device(), Id(0));
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(rootBlock(window)->instance(contactId)->device(), device);
	}

	TEST_FUNCTION(sheetProperties)
	{
		TEST_START;
		using namespace PropertiesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		window.session().setSelection({});
		QLineEdit* title = nullptr;
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			title = UnitTest::Gui::find<QLineEdit>("properties.project.title");
			return title && title->isVisible();
		}));
		QLineEdit* sheetName = UnitTest::Gui::find<QLineEdit>("properties.sheet.name");
		TEST_ASSERT(sheetName && !sheetName->isReadOnly());	// T-114: sheet.rename
		TEST_ASSERT(enter(title, QStringLiteral("Latch exercise")));
		TEST_COMPARE(window.session().context().project.properties.title, QStringLiteral("Latch exercise"));
		sheetName = waitFind<QLineEdit>(QStringLiteral("properties.sheet.name"));
		TEST_ASSERT(enter(sheetName, QStringLiteral("Control")));
		const Definition* block = rootBlock(window);
		TEST_ASSERT(block && block->sheet(window.session().context().sheet)->name == QStringLiteral("Control"));
	}

	TEST_FUNCTION(liveValues)
	{
		TEST_START;
		using namespace PropertiesPanelTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		const Instance* coil = instanceOf(window, QStringLiteral("K1"), true);
		TEST_ASSERT(coil != nullptr);
		TEST_ASSERT(selectAndFind<QLineEdit>(window, coil->id(), QStringLiteral("properties.tag")) != nullptr);
		TEST_ASSERT(window.session().run(QStringLiteral("sim.start")).ok);

		QLabel* on = nullptr;
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			on = UnitTest::Gui::find<QLabel>("properties.live.on");
			return on && on->text() == QStringLiteral("false");
		}));
		QLabel* a1 = UnitTest::Gui::find<QLabel>("properties.live.pin.A1");
		TEST_ASSERT(a1 && a1->text().endsWith(QStringLiteral(" V")));
		QLineEdit* tag = UnitTest::Gui::find<QLineEdit>("properties.tag");
		TEST_ASSERT(tag && !tag->isEnabled());	// no edits while simulating

		// Hold S2 (start): K1 pulls in; the label follows the frames without a rebuild.
		TEST_ASSERT(window.session().run(QStringLiteral("sim.input"), { { "target", "S2.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(window.session().run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			on = UnitTest::Gui::find<QLabel>("properties.live.on");
			return on && on->text() == QStringLiteral("true");
		}));
		TEST_ASSERT(window.session().run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			return UnitTest::Gui::find<QLabel>("properties.live.on") == nullptr;
		}));
	}

	// A double click on a part with the select tool selects it, shows the hidden Properties panel and focuses the
	// tag field (SheetView::elementActivated -> MainWindow).
	TEST_FUNCTION(doubleClickOpensProperties)
	{
		TEST_START;
		using namespace PropertiesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		window.session().setThreaded(false);
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>("dock.properties");
		TEST_ASSERT(dock && dock->isHidden());
		const Instance* coil = instanceOf(window, QStringLiteral("K1"), true);
		TEST_ASSERT(coil != nullptr);
		if (!dock || !coil)
			return;
		const Id coilId = coil->id();
		SheetView& view = window.sheetView();
		const std::optional<QPointF> at = view.viewportPosition(coilId);
		TEST_ASSERT(at.has_value() && view.rect().contains(at->toPoint()));
		if (!at)
			return;

		TEST_ASSERT(UnitTest::Gui::doubleClickAt(&view, at->toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ coilId });
		TEST_ASSERT(UnitTest::Gui::waitFor([dock]() { return dock->isVisible(); }));
		QLineEdit* tag = waitFind<QLineEdit>(QStringLiteral("properties.tag"));
		TEST_ASSERT(tag != nullptr);
		TEST_COMPARE(window.focusWidget(), static_cast<QWidget*>(tag));
		if (tag)
			TEST_COMPARE(tag->selectedText(), QStringLiteral("K1"));
		TEST_COMPARE(window.session().undoStack().count(), 0);	// nothing moved
	}
};

TEST_INSTANTIATE(TST_propertiesPanel);

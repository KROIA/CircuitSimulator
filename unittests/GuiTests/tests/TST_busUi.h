// @file TST_busUi.h
// @brief Bus rendering and the bus type UI (T-081): a wire on a fan-out's bus pin draws with the theme's busWidth
// (SheetRenderer::wireWidth), a member wire and a lone wire do not; the fan-out gets its generated symbol bounds; a
// single-conductor pin on the bus net gets a mismatch marker; a new bus type made through the Project panel's dialog
// lists its fan-out in the component browser and itself under "Bus types"; a refused name keeps the dialog open with the
// reason; editing renames the browser tile; deleting a bus type in use is refused (edit.busTypeInUse) until its
// fan-out is gone; Insert > Bus Types shows the section and, without bus types, the dialog (T-097). Unthreaded, no
// sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/ParityHelpers.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
#include <QTreeWidget>
#include <QToolButton>
#include <memory>

namespace BusUiTestHelpers
{
	using namespace CircuitSimulator;

	const QString kLamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");

	inline QVariantList members(const QStringList& names)
	{
		QVariantList list;
		for (const QString& name : names)
			list.append(QVariantMap{ { QStringLiteral("name"), name } });
		return list;
	}

	inline QVariantList points(std::initializer_list<QPoint> at)
	{
		QVariantList list;
		for (const QPoint& p : at)
			list.append(QVariant(QVariantList{ p.x(), p.y() }));
		return list;
	}

	inline ProjectNavigator* showNavigator(MainWindow& window)
	{
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.project"));
		ProjectNavigator* navigator = dock ? qobject_cast<ProjectNavigator*>(dock->widget()) : nullptr;
		if (!navigator)
			return nullptr;
		dock->show();
		dock->raise();
		QApplication::processEvents();
		navigator->refresh();
		return navigator;
	}

	inline QAction* menuAction(QMenu& menu, const QString& name)
	{
		for (QAction* action : menu.actions())
			if (action->objectName() == QStringLiteral("project.menu.") + name)
				return action;
		return nullptr;
	}

	// The component browser tile of `definition` (id text without braces); null when there is none.
	inline QToolButton* libraryItem(MainWindow& window, const QString& definition)
	{
		return window.componentBrowser().tile(definition);
	}

	inline QString idText(const QUuid& id)
	{
		return id.toString(QUuid::WithoutBraces);
	}

	// Fills the open dialog and presses OK.
	inline bool fillAndOk(BusTypeDialog& dialog, const QString& name, const QStringList& memberNames)
	{
		QLineEdit* nameField = dialog.findChild<QLineEdit*>(QStringLiteral("busType.name"));
		QTableWidget* table = dialog.findChild<QTableWidget*>(QStringLiteral("busType.members"));
		QDialogButtonBox* buttons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("busType.buttons"));
		if (!nameField || !table || !buttons)
			return false;
		nameField->setText(name);
		while (table->rowCount() > 0)
			table->removeRow(0);
		for (const QString& member : memberNames)
			dialog.addMember(member);
		QPushButton* ok = buttons->button(QDialogButtonBox::Ok);
		return ok && UnitTest::Gui::click(ok);
	}
}

class TST_busUi : public UnitTest::Test
{
	TEST_CLASS(TST_busUi)
public:
	TST_busUi()
		: Test("TST_busUi")
	{
		ADD_TEST(TST_busUi::wireOnBusPinDrawsThick);
		ADD_TEST(TST_busUi::newBusTypeListsFanOut);
		ADD_TEST(TST_busUi::deleteWhileUsedRefused);
		ADD_TEST(TST_busUi::ribbonBusTypes);
	}

private:
	// A fan-out W at (10, 10): bus pin (8, 10), members L1..L3 at (12, 10 + 2k). The wire on the bus pin is drawn with
	// busWidth in every theme, a member wire and a lone wire with the wire width; the fan-out's box is its generated
	// symbol (x 9..11); a lamp pin wired onto the bus net gives one compile.busMismatch marker there.
	TEST_FUNCTION(wireOnBusPinDrawsThick)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusUiTestHelpers;

		MainWindow window;
		window.session().setThreaded(false);
		ProjectSession& session = window.session();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "none" } }).ok);	// no frame (T-136)
		const CommandResult defined = session.run(QStringLiteral("bus.define"), { { "name", "3P" }, { "members", members({ "L1", "L2", "L3" }) } });
		TEST_ASSERT(defined.ok);
		const QString fanOut = defined.data.toMap().value(QStringLiteral("fanOut")).toString();
		const Id w = session.run(QStringLiteral("edit.place"), { { "definition", fanOut }, { "x", 10 }, { "y", 10 } }).data.toULongLong();
		TEST_ASSERT(w != 0);
		const Id busWire = session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(8, 10), QPoint(4, 10), QPoint(4, 20) }) } }).data.toULongLong();
		const Id memberWire = session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(12, 12), QPoint(18, 12) }) } }).data.toULongLong();
		const Id lone = session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(30, 30), QPoint(34, 30) }) } }).data.toULongLong();
		TEST_ASSERT(busWire != 0 && memberWire != 0 && lone != 0);

		const CommandContext& context = session.context();
		const Definition* root = context.project.definition(context.project.root);
		TEST_ASSERT(root != nullptr);
		if (!root)
			return;
		for (const Theme::Kind kind : { Theme::Kind::Light, Theme::Kind::Dark, Theme::Kind::Print })
		{
			const Theme& theme = Theme::get(kind);
			TEST_ASSERT(theme.busWidth > 2.0 / 20);
			const SheetRenderer renderer(context.project, *root, context.sheet, theme);
			TEST_COMPARE(renderer.wireWidth(busWire), theme.busWidth);
			TEST_COMPARE(renderer.wireWidth(memberWire), 2.0 / 20);
			TEST_COMPARE(renderer.wireWidth(lone), 2.0 / 20);
		}
		const QRectF box = instanceBounds(context.project, *root->instance(w));
		TEST_COMPARE(box.left(), 9.0);
		TEST_COMPARE(box.right(), 11.0);
		TEST_ASSERT(busNets(context.project, *root)->markers.empty());
		TEST_ASSERT(!renderSheetImage(context.project, *root, context.sheet, QRectF(0, 0, 40, 40), 10).isNull());

		// A lamp's pin on the bus net: one mismatch marker on the bus wire's first segment.
		const Id lamp = session.run(QStringLiteral("edit.place"), { { "definition", kLamp }, { "x", 4 }, { "y", 24 } }).data.toULongLong();
		TEST_ASSERT(lamp != 0);
		const Definition* now = context.project.definition(context.project.root);
		const Instance* placed = now ? now->instance(lamp) : nullptr;
		TEST_ASSERT(placed != nullptr);
		if (!placed)
			return;
		const std::vector<PinDecl> pins = pinsOf(context.project, *context.project.definition(placed->definition));
		TEST_ASSERT(!pins.empty());
		if (pins.empty())
			return;
		const QPoint pin = placed->pinPosition(pins.front());
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(4, 20), pin }) } }).ok);
		const std::shared_ptr<const BusNets> buses = busNets(context.project, *context.project.definition(context.project.root));
		TEST_COMPARE(int(buses->markers.size()), 1);
		if (buses->markers.size() == 1)
		{
			TEST_COMPARE(buses->markers.front().code, QStringLiteral("compile.busMismatch"));
			TEST_COMPARE(buses->markers.front().position, QPointF(6, 10));
		}
	}

	// New Bus Type on the "Bus types" section opens the dialog; a taken name keeps it open with the reason; a new name
	// adds the bus type (one undo step), lists it in the section with its members as tooltip, and its fan-out in the
	// component browser. Edit renames it, and the browser tile follows.
	TEST_FUNCTION(newBusTypeListsFanOut)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		window.session().setThreaded(false);
		ProjectSession& session = window.session();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(session.run(QStringLiteral("bus.define"), { { "name", "DATA2" }, { "members", members({ "D0", "D1" }) } }).ok);
		ProjectNavigator* navigator = showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		QTreeWidgetItem* section = navigator->section(ProjectNavigator::Section::BusTypes);
		TEST_ASSERT(section != nullptr);
		if (!section)
			return;
		TEST_COMPARE(section->childCount(), 1);

		std::unique_ptr<QMenu> menu(navigator->contextMenu(section));
		QAction* create = menuAction(*menu, QStringLiteral("newBusType"));
		TEST_ASSERT(create && create->isEnabled());
		TEST_ASSERT(menuAction(*menu, QStringLiteral("editBusType")) && !menuAction(*menu, QStringLiteral("editBusType"))->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(create));
		BusTypeDialog* dialog = navigator->findChild<BusTypeDialog*>(QStringLiteral("dialog.busType"));
		TEST_ASSERT(dialog && dialog->isVisible());
		if (!dialog)
			return;
		const int steps = session.undoStack().count();

		// A taken name (any case): refused, the dialog stays open and says why.
		TEST_ASSERT(fillAndOk(*dialog, QStringLiteral("data2"), { QStringLiteral("A") }));
		TEST_ASSERT(dialog->isVisible());
		QLabel* error = dialog->findChild<QLabel*>(QStringLiteral("busType.error"));
		TEST_ASSERT(error && error->isVisible() && !error->text().isEmpty());
		TEST_COMPARE(session.undoStack().count(), steps);

		TEST_ASSERT(fillAndOk(*dialog, QStringLiteral("3P+N"), { QStringLiteral("L1"), QStringLiteral("L2"), QStringLiteral("L3"), QStringLiteral("N") }));
		QApplication::processEvents();	// the dialog closes and deletes itself
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const Project& project = session.context().project;
		const BusType* bus = findBusType(project, QStringLiteral("3P+N"));
		TEST_ASSERT(bus != nullptr);
		if (!bus)
			return;
		TEST_COMPARE(int(bus->members.size()), 4);
		const QString id = idText(bus->id);
		navigator->refresh();
		section = navigator->section(ProjectNavigator::Section::BusTypes);
		TEST_COMPARE(section->childCount(), 2);
		TEST_COMPARE(section->child(0)->text(0), QStringLiteral("3P+N"));	// by name
		TEST_COMPARE(section->child(0)->data(0, ProjectNavigator::kIdRole).toString(), id);
		TEST_COMPARE(section->child(0)->toolTip(0), QStringLiteral("L1, L2, L3, N"));
		TEST_COMPARE(section->child(0)->text(1), QStringLiteral("0"));

		QApplication::processEvents();
		QToolButton* entry = libraryItem(window, idText(fanOutId(bus->id)));
		TEST_ASSERT(entry != nullptr);
		if (entry)
			TEST_ASSERT(entry->toolTip().contains(QStringLiteral("3P+N")));

		// Edit renames it; the browser tile follows (same fan-out id).
		menu.reset(navigator->contextMenu(section->child(0)));
		QAction* edit = menuAction(*menu, QStringLiteral("editBusType"));
		TEST_ASSERT(edit && edit->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(edit));
		dialog = navigator->findChild<BusTypeDialog*>(QStringLiteral("dialog.busType"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_COMPARE(dialog->name(), QStringLiteral("3P+N"));
		TEST_COMPARE(int(dialog->members().size()), 4);
		TEST_ASSERT(fillAndOk(*dialog, QStringLiteral("3P+N+PE"), { QStringLiteral("L1"), QStringLiteral("L2"), QStringLiteral("L3"), QStringLiteral("N"), QStringLiteral("PE") }));
		QApplication::processEvents();
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		bus = findBusType(session.context().project, id);
		TEST_ASSERT(bus && bus->name == QStringLiteral("3P+N+PE") && bus->members.size() == 5);
		entry = libraryItem(window, idText(fanOutId(QUuid::fromString(id))));
		TEST_ASSERT(entry && entry->toolTip().contains(QStringLiteral("3P+N+PE")));
	}

	// Delete on a bus type whose fan-out is placed is refused with edit.busTypeInUse (the hub reports it, so the
	// Messages panel shows it) and the bus type stays; once the fan-out is deleted, Delete removes the bus type, its
	// item and its browser tile.
	TEST_FUNCTION(deleteWhileUsedRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusUiTestHelpers;

		MainWindow window;
		window.session().setThreaded(false);
		ProjectSession& session = window.session();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		const CommandResult defined = session.run(QStringLiteral("bus.define"), { { "name", "1P" }, { "members", members({ "L", "N" }) } });
		TEST_ASSERT(defined.ok);
		const QString id = defined.data.toMap().value(QStringLiteral("id")).toString();
		const QString fanOut = defined.data.toMap().value(QStringLiteral("fanOut")).toString();
		const Id placed = session.run(QStringLiteral("edit.place"), { { "definition", fanOut }, { "x", 10 }, { "y", 10 } }).data.toULongLong();
		TEST_ASSERT(placed != 0);
		ProjectNavigator* navigator = showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		QTreeWidgetItem* section = navigator->section(ProjectNavigator::Section::BusTypes);
		TEST_ASSERT(section && section->childCount() == 1);
		if (!section || section->childCount() != 1)
			return;
		TEST_COMPARE(section->child(0)->text(1), QStringLiteral("1"));	// the placed fan-out

		QStringList failures;
		QObject::connect(&window.actionHub(), &ActionHub::commandFailed, &window, [&failures](const QString& command, const CommandResult& result) {
			failures.append(command + QLatin1Char(' ') + (result.diagnostics.empty() ? QString() : result.diagnostics.front().code));
		});
		std::unique_ptr<QMenu> menu(navigator->contextMenu(section->child(0)));
		QAction* remove = menuAction(*menu, QStringLiteral("delete"));
		TEST_ASSERT(remove && remove->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(remove));
		TEST_COMPARE(failures, QStringList{ QStringLiteral("bus.delete edit.busTypeInUse") });
		TEST_ASSERT(findBusType(session.context().project, id) != nullptr);

		TEST_ASSERT(session.run(QStringLiteral("edit.delete"), { { "element", QVariantList{ qulonglong(placed) } } }).ok);
		navigator->refresh();
		section = navigator->section(ProjectNavigator::Section::BusTypes);
		menu.reset(navigator->contextMenu(section->child(0)));
		remove = menuAction(*menu, QStringLiteral("delete"));
		TEST_ASSERT(remove && UnitTest::Gui::triggerAction(remove));
		TEST_COMPARE(failures.size(), 1);
		TEST_ASSERT(findBusType(session.context().project, id) == nullptr);
		navigator->refresh();
		TEST_COMPARE(navigator->section(ProjectNavigator::Section::BusTypes)->childCount(), 0);
		QApplication::processEvents();
		TEST_ASSERT(libraryItem(window, fanOut) == nullptr);
	}

	// Insert > Bus Types (T-097): on a project without bus types the button shows the Project panel with the Bus types
	// section current and opens the dialog for a new one; its OK defines the bus type. With one defined, the button
	// only shows the section (no dialog).
	TEST_FUNCTION(ribbonBusTypes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		window.session().setThreaded(false);
		ProjectSession& session = window.session();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.project"));
		TEST_ASSERT(dock && dock->isHidden());
		if (!dock)
			return;
		ProjectNavigator& navigator = window.projectNavigator();

		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.insert")));
		QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.bus.types"));
		TEST_ASSERT(button && button->isVisible() && button->isEnabled());
		if (!button)
			return;
		TEST_ASSERT(UnitTest::Gui::click(button));
		QApplication::processEvents();
		TEST_ASSERT(dock->isVisible());
		QTreeWidgetItem* section = navigator.section(ProjectNavigator::Section::BusTypes);
		TEST_ASSERT(section && navigator.tree().currentItem() == section);
		BusTypeDialog* dialog = navigator.findChild<BusTypeDialog*>(QStringLiteral("dialog.busType"));
		TEST_ASSERT(dialog && dialog->isVisible());
		if (!dialog)
			return;
		const int steps = session.undoStack().count();
		TEST_ASSERT(fillAndOk(*dialog, QStringLiteral("2W"), { QStringLiteral("A"), QStringLiteral("B") }));
		QApplication::processEvents();	// the dialog closes and deletes itself
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(findBusType(session.context().project, QStringLiteral("2W")) != nullptr);

		// With a bus type: the section again, no dialog.
		dock->hide();
		TEST_ASSERT(UnitTest::Gui::click(button));
		QApplication::processEvents();
		TEST_ASSERT(dock->isVisible());
		section = navigator.section(ProjectNavigator::Section::BusTypes);
		TEST_ASSERT(section && section->isExpanded() && section->childCount() == 1 && navigator.tree().currentItem() == section);
		TEST_ASSERT(navigator.findChild<BusTypeDialog*>(QStringLiteral("dialog.busType")) == nullptr);
	}
};

TEST_INSTANTIATE(TST_busUi);

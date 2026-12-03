// @file TST_devicesUi.h
// @brief The devices UI and cross-reference navigation (T-116): the Properties device section counts the contacts
// placed against those the article offers ("2 NO of 1" in the warning colour) and shows the edit.unusualTag note; the
// cross-reference text of a driver is hidden in one step; a double click on a contact mirror row or a page reference's
// partner text shows the target's sheet with the target selected, and Back returns; the Project panel's device part
// rows jump to their part. MainWindow with a new project, unthreaded; synthetic input in a ForeignInputGuard, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDockWidget>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QSpinBox>
#include <QTreeWidget>
#include <optional>

namespace DevicesUiTestHelpers
{
	using namespace CircuitSimulator;

	inline const Definition* rootBlock(MainWindow& window)
	{
		const Project& project = window.session().context().project;
		return project.definition(project.root);
	}

	// A new project, unthreaded, with the Properties panel shown.
	inline bool newProject(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.session().run(QStringLiteral("file.new")).ok && window.session().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok;
	}

	// Places the part `name` at (x, y) on `sheet`; 0 when refused.
	inline Id place(ProjectSession& session, const QString& name, int x, int y, Id sheet)
	{
		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", name }, { "x", x }, { "y", y }, { "sheet", qulonglong(sheet) } });
		return placed.ok ? Id(placed.data.toULongLong()) : 0;
	}

	inline bool bind(ProjectSession& session, Id instance, const QString& tag)
	{
		return session.run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(instance) }, { "device", tag } }).ok;
	}

	// The tag of the device `instance` is bound to.
	inline QString tagOf(MainWindow& window, Id instance)
	{
		const Definition* block = rootBlock(window);
		const Instance* placed = block ? block->instance(instance) : nullptr;
		const Device* device = placed && block ? block->device(placed->device()) : nullptr;
		return device ? device->tag : QString();
	}

	// Waits for the visible field `field` of the rebuilt form.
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

	inline QString panelText(const char* source)
	{
		return QCoreApplication::translate("CircuitSimulator::PropertiesPanel", source);
	}

	inline void mouse(QWidget& view, QEvent::Type type, const QPointF& position, Qt::MouseButton button, Qt::MouseButtons buttons)
	{
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, Qt::NoModifier);
		QApplication::sendEvent(&view, &event);
	}

	// A double click at the grid point `grid` of `view`, as the window system sends it.
	inline void doubleClickGrid(SheetView& view, const QPointF& grid)
	{
		const QPointF at = view.toViewport(grid);
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
	}

	// The first point of `area` (0.1 grid steps, row by row) where crossReferenceAt finds a text of `kind` pointing to
	// `target` on the view's sheet; the layout decides where the texts go, so the test does not assume offsets.
	inline std::optional<QPointF> findReference(MainWindow& window, Id sheet, const QRectF& area, CrossReferenceHit::Kind kind, Id target)
	{
		const Definition* block = rootBlock(window);
		if (!block)
			return std::nullopt;
		const Project& project = window.session().context().project;
		for (double y = area.top(); y <= area.bottom(); y += 0.1)
			for (double x = area.left(); x <= area.right(); x += 0.1)
				if (const std::optional<CrossReferenceHit> hit = crossReferenceAt(project, *block, sheet, QPointF(x, y)))
					if (hit->kind == kind && hit->target == target)
						return QPointF(x, y);
		return std::nullopt;
	}

	// Zoom 100 % with `grid` in the middle of the view.
	inline void showPoint(SheetView& view, const QPointF& grid)
	{
		view.setZoom(1, QPointF(view.width(), view.height()) / 2);
		view.setOrigin(grid - QPointF(view.width(), view.height()) / 2 / view.pixelsPerGrid());
		QApplication::processEvents();
	}

	// Two sheets: Q1's coil and an NO contact and the page reference X on sheet 1, an NC contact of Q1 and the page
	// reference X on sheet 2.
	struct Fixture
	{
		Id sheet1 = 0;
		Id sheet2 = 0;
		Id coil = 0;
		Id no = 0;
		Id nc = 0;
		Id x1 = 0;
		Id x2 = 0;
		QString tag;
	};

	inline bool twoSheets(MainWindow& window, Fixture& f)
	{
		ProjectSession& session = window.session();
		if (!newProject(window))
			return false;
		f.sheet1 = session.context().sheet;
		const CommandResult added = session.run(QStringLiteral("sheet.add"));
		f.sheet2 = added.ok ? Id(added.data.toULongLong()) : 0;
		f.coil = place(session, QStringLiteral("Contactor / relay coil"), 20, 20, f.sheet1);
		f.tag = tagOf(window, f.coil);
		f.no = place(session, QStringLiteral("Aux contact NO"), 40, 20, f.sheet1);
		f.nc = place(session, QStringLiteral("Aux contact NC"), 40, 30, f.sheet2);
		const CommandResult x1 = session.run(QStringLiteral("edit.placeLabel"),
											 { { "name", "X" }, { "kind", "pageReference" }, { "x", 60 }, { "y", 10 }, { "sheet", qulonglong(f.sheet1) } });
		const CommandResult x2 = session.run(QStringLiteral("edit.placeLabel"),
											 { { "name", "X" }, { "kind", "pageReference" }, { "x", 10 }, { "y", 10 }, { "sheet", qulonglong(f.sheet2) } });
		f.x1 = x1.ok ? Id(x1.data.toULongLong()) : 0;
		f.x2 = x2.ok ? Id(x2.data.toULongLong()) : 0;
		return f.sheet2 && f.coil && f.no && f.nc && f.x1 && f.x2 && !f.tag.isEmpty() && bind(session, f.no, f.tag) && bind(session, f.nc, f.tag)
			&& window.sheetView().sheet() == f.sheet1;
	}
}

class TST_devicesUi : public UnitTest::Test
{
	TEST_CLASS(TST_devicesUi)
public:
	TST_devicesUi()
		: Test("TST_devicesUi")
	{
		ADD_TEST(TST_devicesUi::contactCountWarning);
		ADD_TEST(TST_devicesUi::mirrorJump);
		ADD_TEST(TST_devicesUi::pageReferenceJump);
		ADD_TEST(TST_devicesUi::devicesNodeJump);
	}

private:
	// Two NO contacts of a coil's device: "2 NO"; the article offering 1 (typed in the spin box) gives "2 NO of 1" in
	// the warning colour, as erc.tooManyContacts. An unusual tag shows the edit.unusualTag note, a scheme tag hides it.
	// The coil's contact mirror is hidden in one undo step.
	TEST_FUNCTION(contactCountWarning)
	{
		TEST_START;
		using namespace DevicesUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		const Id sheet = session.context().sheet;
		const Id coil = place(session, QStringLiteral("Contactor / relay coil"), 20, 20, sheet);
		const QString tag = tagOf(window, coil);
		TEST_ASSERT(coil != 0 && !tag.isEmpty());
		for (const int x : { 40, 50 })
			TEST_ASSERT(bind(session, place(session, QStringLiteral("Aux contact NO"), x, 20, sheet), tag));
		session.setSelection({ coil });

		QLabel* used = waitFind<QLabel>(QStringLiteral("properties.device.used.no"));
		TEST_ASSERT(used != nullptr);
		if (!used)
			return;
		const QString no = panelText("NO");
		TEST_COMPARE(used->text(), panelText("%1 %2").arg(2).arg(no));
		TEST_ASSERT(!used->property("over").toBool());
		TEST_ASSERT(UnitTest::Gui::find<QLabel>(QStringLiteral("properties.device.designation")) != nullptr);

		// The article offers one NO contact: typed into the spin box, one device.setArticle.
		QSpinBox* offered = waitFind<QSpinBox>(QStringLiteral("properties.device.offered.no"));
		TEST_ASSERT(offered != nullptr);
		if (!offered)
			return;
		const int steps = session.undoStack().count();
		TEST_ASSERT(ForeignInputGuardTestHelpers::commitSpinValue(offered, 1));	// one editingFinished (I-056)
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			const Device* device = rootBlock(window)->device(rootBlock(window)->instance(coil)->device());
			return device && device->article.contacts.no == 1;
		}));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("device.setArticle"));
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			used = UnitTest::Gui::find<QLabel>(QStringLiteral("properties.device.used.no"));
			return used && used->isVisible() && used->text() == panelText("%1 %2 of %3").arg(2).arg(no).arg(1);
		}));
		TEST_ASSERT(used && used->property("over").toBool());
		TEST_ASSERT(used && used->styleSheet().contains(QStringLiteral("color")));
		TEST_ASSERT(used && !used->toolTip().isEmpty());

		// edit.unusualTag: shown under the title after a successful edit.setTag, hidden by a scheme tag.
		QLineEdit* tagField = waitFind<QLineEdit>(QStringLiteral("properties.tag"));
		TEST_ASSERT(tagField != nullptr);
		if (!tagField)
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(tagField, QStringLiteral("relay1")) && UnitTest::Gui::keyClick(tagField, Qt::Key_Return));
		TEST_COMPARE(tagOf(window, coil), QStringLiteral("relay1"));
		QLabel* note = UnitTest::Gui::find<QLabel>(QStringLiteral("properties.note"));
		TEST_ASSERT(note && note->isVisible() && note->text().contains(QStringLiteral("relay1")));
		tagField = waitFind<QLineEdit>(QStringLiteral("properties.tag"));
		TEST_ASSERT(tagField && UnitTest::Gui::clearAndType(tagField, QStringLiteral("Q7")) && UnitTest::Gui::keyClick(tagField, Qt::Key_Return));
		TEST_COMPARE(tagOf(window, coil), QStringLiteral("Q7"));
		TEST_ASSERT(note && !note->isVisible());

		// The coil's contact mirror hidden: Instance::texts["xref"], one edit.setInstanceText. T-220: the checkbox is
		// "Show contact mirror" (was "Hidden"), so it starts checked and unchecking it hides the mirror.
		QCheckBox* shown = waitFind<QCheckBox>(QStringLiteral("properties.xref.shown"));
		TEST_ASSERT(shown && shown->isChecked());
		if (!shown)
			return;
		TEST_COMPARE(shown->text(), panelText("Show contact mirror"));
		const int before = session.undoStack().count();
		TEST_ASSERT(UnitTest::Gui::setChecked(shown, false));
		QApplication::processEvents();
		const Instance* driver = rootBlock(window)->instance(coil);
		TEST_ASSERT(driver && driver->texts.count(QStringLiteral("xref")) == 1 && driver->texts.at(QStringLiteral("xref")).hidden);
		TEST_COMPARE(session.undoStack().count(), before + 1);
		TEST_COMPARE(session.undoStack().text(before), QString("edit.setInstanceText"));
	}

	// A double click on the mirror row of the NC contact (sheet 2) under the coil shows sheet 2 with the contact
	// selected and pulsing; Back returns to sheet 1.
	TEST_FUNCTION(mirrorJump)
	{
		TEST_START;
		using namespace DevicesUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		Fixture f;
		TEST_ASSERT(twoSheets(window, f));
		SheetView& view = window.sheetView();
		const Instance* coil = rootBlock(window)->instance(f.coil);
		TEST_ASSERT(coil != nullptr);
		if (!coil)
			return;
		const QRectF box = instanceBounds(window.session().context().project, *coil);
		const std::optional<QPointF> row = findReference(window, f.sheet1, box.adjusted(-6, 0, 6, 12), CrossReferenceHit::Kind::Contact, f.nc);
		TEST_ASSERT(row.has_value());
		if (!row)
			return;
		showPoint(view, *row);
		doubleClickGrid(view, *row);

		TEST_COMPARE(view.sheet(), f.sheet2);
		TEST_COMPARE(window.session().context().sheet, f.sheet2);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ f.nc });
		TEST_COMPARE(view.attention(), f.nc);
		TEST_ASSERT(view.canGoBack());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.back")).ok);
		TEST_COMPARE(view.sheet(), f.sheet1);
	}

	// A double click on the partner text of page reference X on sheet 1 shows sheet 2 with its X selected; Back returns.
	TEST_FUNCTION(pageReferenceJump)
	{
		TEST_START;
		using namespace DevicesUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		Fixture f;
		TEST_ASSERT(twoSheets(window, f));
		SheetView& view = window.sheetView();
		const Label* x1 = rootBlock(window)->label(f.x1);
		TEST_ASSERT(x1 != nullptr);
		if (!x1)
			return;
		const std::optional<QPointF> partner =
			findReference(window, f.sheet1, labelBounds(*x1).adjusted(-8, -8, 8, 8), CrossReferenceHit::Kind::PageReference, f.x2);
		TEST_ASSERT(partner.has_value());
		if (!partner)
			return;
		showPoint(view, *partner);
		doubleClickGrid(view, *partner);

		TEST_COMPARE(view.sheet(), f.sheet2);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ f.x2 });
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.back")).ok);
		TEST_COMPARE(view.sheet(), f.sheet1);
		TEST_COMPARE(window.session().context().sheet, f.sheet1);
	}

	// The Project panel lists the device with one row per bound part, located "sheet.column"; opening the NC's row
	// shows sheet 2 with the contact selected and pulsing.
	TEST_FUNCTION(devicesNodeJump)
	{
		TEST_START;
		using namespace DevicesUiTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		Fixture f;
		TEST_ASSERT(twoSheets(window, f));
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.project"));
		ProjectNavigator* navigator = dock ? qobject_cast<ProjectNavigator*>(dock->widget()) : nullptr;
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		dock->show();
		dock->raise();
		QApplication::processEvents();
		navigator->refresh();
		QTreeWidgetItem* devices = navigator->section(ProjectNavigator::Section::Devices);
		QTreeWidgetItem* device = nullptr;
		for (int k = 0; devices && k < devices->childCount(); ++k)
			if (devices->child(k)->text(0) == f.tag)
				device = devices->child(k);
		TEST_ASSERT(device != nullptr);
		if (!device)
			return;
		TEST_COMPARE(device->text(1), QStringLiteral("3"));
		TEST_COMPARE(device->childCount(), 3);
		QTreeWidgetItem* ncRow = nullptr;
		for (int k = 0; k < device->childCount(); ++k)
			if (device->child(k)->data(0, ProjectNavigator::kIdRole).toString() == QString::number(f.nc))
				ncRow = device->child(k);
		TEST_ASSERT(ncRow != nullptr);
		if (!ncRow)
			return;
		TEST_ASSERT(ncRow->text(1).startsWith(QStringLiteral("2.")));
		TEST_ASSERT(device->child(0)->text(1).startsWith(QStringLiteral("1.")));

		TEST_ASSERT(navigator->open(ncRow));
		QApplication::processEvents();
		SheetView& view = window.sheetView();
		TEST_COMPARE(view.sheet(), f.sheet2);
		TEST_COMPARE(view.attention(), f.nc);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ f.nc });
	}
};

TEST_INSTANTIATE(TST_devicesUi);

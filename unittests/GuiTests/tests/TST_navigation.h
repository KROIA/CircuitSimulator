// @file TST_navigation.h
// @brief Block navigation (T-075) on the fixture unittests/fixtures/nestedSlice.csim (A1 and A2 of "Light", each with
// A3 of "Stage" holding the coil K1 and the lamp H1): push in by double click in edit mode, the breadcrumb's level
// buttons pop out, Esc as the last step of the Esc chain and Alt+Up pop out, Alt+Left and Alt+Right walk the view's
// history, the breadcrumb and the tab title follow a rename, the Properties panel shows the live values of the
// viewed instance, a nested message jumps to the right tab and path, and the instance chooser of a definition opened
// without a path switches between A1 and A2. Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "KeyRouting.h"
#include "TST_nestedSlice.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QComboBox>
#include <QTabWidget>
#include <QLabel>
#include <QToolButton>

namespace NavigationTestHelpers
{
	using namespace CircuitSimulator;

	// The fixture's ids.
	struct Fixture
	{
		QUuid root;
		QUuid light;
		QUuid stage;
		Id a1 = 0;
		Id a2 = 0;
		Id a3 = 0;
		Id k1 = 0;
		Id h1 = 0;
	};

	// Opens the fixture unthreaded in `window` (shown) and reads its ids; false when something is missing.
	inline bool openFixture(MainWindow& window, Fixture& ids)
	{
		using namespace NestedSliceUiTestHelpers;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		if (!ForeignInputGuardTestHelpers::showExposed(window))
			return false;
		if (!session.run(QStringLiteral("file.open"), { { "path", fixturePath() }, { "untitled", true } }).ok)
			return false;
		const Project& project = session.context().project;
		const Definition* root = project.definition(project.root);
		if (!root)
			return false;
		ids.root = project.root;
		ids.a1 = taggedId(*root, QStringLiteral("A1"));
		ids.a2 = taggedId(*root, QStringLiteral("A2"));
		const Instance* a1 = root->instance(ids.a1);
		const Definition* light = a1 ? project.definition(a1->definition) : nullptr;
		if (!light)
			return false;
		ids.light = light->id();
		ids.a3 = taggedId(*light, QStringLiteral("A3"));
		const Instance* a3 = light->instance(ids.a3);
		const Definition* stage = a3 ? project.definition(a3->definition) : nullptr;
		if (!stage)
			return false;
		ids.stage = stage->id();
		ids.k1 = taggedId(*stage, QStringLiteral("K1"));
		ids.h1 = taggedId(*stage, QStringLiteral("H1"));
		return ids.a2 != 0 && ids.k1 != 0 && ids.h1 != 0;
	}

	inline QToolButton* crumb(const SheetView& view, int level)
	{
		return UnitTest::Gui::find<QToolButton>(view.objectName() + QStringLiteral(".breadcrumb.%1").arg(level));
	}

	inline QString tabTitle(const SheetView& view)
	{
		// T-126: the view is a page of a tab group (a QTabWidget, the page's parent is its stack).
		for (const QWidget* parent = view.parentWidget(); parent; parent = parent->parentWidget())
			if (const QTabWidget* group = qobject_cast<const QTabWidget*>(parent))
				return group->tabText(group->indexOf(const_cast<SheetView*>(&view)));
		return QString();
	}

	inline bool at(const SheetView& view, const QUuid& block, const InstancePath& path)
	{
		return view.block() == block && view.instancePath() == path;
	}

	// The Properties panel's live label `name` shows `text` (after the queued rebuild).
	inline bool liveShows(const QString& name, const QString& text)
	{
		QLabel* label = nullptr;
		UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			label = UnitTest::Gui::find<QLabel>(name);
			return label && label->text() == text;
		});
		return label && label->text() == text;
	}
}

class TST_navigation : public UnitTest::Test
{
	TEST_CLASS(TST_navigation)
public:
	TST_navigation()
		: Test("TST_navigation")
	{
		ADD_TEST(TST_navigation::editPushAndBreadcrumb);
		ADD_TEST(TST_navigation::escChainAndAltUp);
		ADD_TEST(TST_navigation::backAndForward);
		ADD_TEST(TST_navigation::liveValuesPerPath);
		ADD_TEST(TST_navigation::nestedMessageJumps);
		ADD_TEST(TST_navigation::instanceChooser);
	}

private:
	// Edit mode: a double click on A1, then on A3, pushes the view into the shared definitions; the breadcrumb shows
	// "Main › A1 (Light) › A3 (Stage)", its level buttons pop out; a rename shows in the breadcrumb and the tab title.
	TEST_FUNCTION(editPushAndBreadcrumb)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView* view = &window.sheetView();
		TEST_ASSERT(!session.context().simulating());
		TEST_ASSERT(view->breadcrumbText().isEmpty());

		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(session.context().block == ids.light && session.context().instancePath == InstancePath{ ids.a1 });
		TEST_ASSERT(session.context().selection.empty());
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
		const QString lightName = localized(project.definition(ids.light)->name, uiLanguage());
		const QString stageName = localized(project.definition(ids.stage)->name, uiLanguage());
		const QString rootName = localized(project.definition(ids.root)->name, uiLanguage());
		const QString separator = QStringLiteral(" ") + QChar(0x203A) + QStringLiteral(" ");
		TEST_COMPARE(view->breadcrumbText(), rootName + separator + QStringLiteral("A1 (") + lightName + QStringLiteral(")") + separator + QStringLiteral("A3 (") + stageName + QStringLiteral(")"));
		QWidget* breadcrumb = UnitTest::Gui::find<QWidget>("sheetView.1.breadcrumb");
		TEST_ASSERT(breadcrumb != nullptr && breadcrumb->isVisible());
		TEST_ASSERT_M(tabTitle(*view).contains(QStringLiteral("A1/A3")), tabTitle(*view).toStdString());
		// Not a chooser: the path came from pushing in.
		QComboBox* chooser = UnitTest::Gui::find<QComboBox>("sheetView.1.breadcrumb.instances");
		TEST_ASSERT(chooser == nullptr || !chooser->isVisible());

		// A rename shows at once.
		TEST_ASSERT(session.run(QStringLiteral("block.rename"), { { "definition", ids.stage.toString(QUuid::WithoutBraces) }, { "name", QStringLiteral("Lamp stage") } }).ok);
		QApplication::processEvents();
		TEST_ASSERT_M(view->breadcrumbText().endsWith(QStringLiteral("A3 (Lamp stage)")), view->breadcrumbText().toStdString());
		TEST_ASSERT_M(tabTitle(*view).contains(QStringLiteral("Lamp stage")), tabTitle(*view).toStdString());
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));

		// Level 1 pops to Light at A1, level 0 to the root.
		QToolButton* level1 = crumb(*view, 1);
		TEST_ASSERT(level1 != nullptr && level1->isVisible());
		if (!level1)
			return;
		TEST_ASSERT(UnitTest::Gui::click(level1));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(session.context().block == ids.light && session.context().instancePath == InstancePath{ ids.a1 });
		TEST_ASSERT(UnitTest::Gui::click(crumb(*view, 0)));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(session.context().instancePath.empty());
		TEST_ASSERT(breadcrumb == nullptr || !breadcrumb->isVisible());
		TEST_ASSERT(view->breadcrumbText().isEmpty());

		// A plain part still opens its properties: K1 is no block.
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A2")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("K1")));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ ids.k1 });
	}

	// Esc cancels the tool, then clears the selection, and only then pops out; Alt+Up pops out at once; both in edit
	// and in simulation mode.
	TEST_FUNCTION(escChainAndAltUp)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* view = &window.sheetView();
		view->setFocus();
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.up")));	// at the root

		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		// The wire tool: the first Esc cancels it (back to the select tool).
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.wire")).ok);
		const std::optional<QPointF> coil = view->viewportPosition(ids.k1);
		TEST_ASSERT(coil.has_value());
		if (!coil)
			return;
		session.setSelection({ ids.k1 });
		TEST_ASSERT(dynamic_cast<WireTool*>(&view->tool()) != nullptr);
		TEST_ASSERT(UnitTest::Gui::keyClick(view, Qt::Key_Escape));
		TEST_ASSERT(dynamic_cast<SelectTool*>(&view->tool()) != nullptr);
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		// The selection goes next, the view stays.
		if (!session.context().selection.empty())
		{
			TEST_ASSERT(UnitTest::Gui::keyClick(view, Qt::Key_Escape));
			TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		}
		TEST_ASSERT(session.context().selection.empty());
		// Then Esc pops out.
		TEST_ASSERT(UnitTest::Gui::keyClick(view, Qt::Key_Escape));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));

		// Alt+Up pops out even with a selection.
		session.setSelection({ ids.a3 });
		TEST_ASSERT(session.isEnabled(QStringLiteral("view.up")));
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(Qt::ALT | Qt::Key_Up)));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.up")));
		// At the root Esc changes nothing.
		TEST_ASSERT(UnitTest::Gui::keyClick(view, Qt::Key_Escape));
		TEST_ASSERT(at(*view, ids.root, {}));

		// Simulation mode: Alt+Up and Esc pop out as well.
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A2")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(Qt::ALT | Qt::Key_Up)));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		session.setSelection({ ids.a3 });
		TEST_ASSERT(UnitTest::Gui::keyClick(view, Qt::Key_Escape));	// the selection first
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		TEST_ASSERT(session.context().selection.empty());
		TEST_ASSERT(UnitTest::Gui::keyClick(view, Qt::Key_Escape));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(view->frame() != nullptr && view->framePath().empty());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Alt+Left and Alt+Right (view.back, view.forward) walk the view's locations; a new move drops the forward ones.
	TEST_FUNCTION(backAndForward)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* view = &window.sheetView();
		view->setFocus();
		TEST_ASSERT(!view->canGoBack() && !view->canGoForward());	// a new project starts a new history
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.back")) && !session.isEnabled(QStringLiteral("view.forward")));

		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		const auto key = [&](Qt::Key arrow) { return KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(Qt::ALT | arrow)); };
		TEST_ASSERT(key(Qt::Key_Left));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(key(Qt::Key_Left));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.back")));
		TEST_ASSERT(key(Qt::Key_Right));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(session.context().instancePath == InstancePath{ ids.a1 });
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.forward")).ok);
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.forward")));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.back")).ok);
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		// A pop out (a new move) drops the forward list.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.up")).ok);
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(!view->canGoForward());
		TEST_ASSERT(key(Qt::Key_Left));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
	}

	// While simulating, the Properties panel shows the live values of the instance at the view's path: S1 energises
	// A1's coil only, so K1 in A2/A3 is off and K1 in A1/A3 energised.
	TEST_FUNCTION(liveValuesPerPath)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* view = &window.sheetView();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		const std::optional<QPointF> s1 = view->viewportPosition(QStringLiteral("S1"));
		TEST_ASSERT(s1.has_value());
		if (!s1)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(view, s1->toPoint()));
		TEST_ASSERT(NestedSliceUiTestHelpers::advance(session, 0.1));
		TEST_ASSERT(NestedSliceUiTestHelpers::flag(session, "A1/A3/K1.on"));

		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A2")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		session.setSelection({ ids.k1 });
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.state"), QStringLiteral("off")));
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.on"), QStringLiteral("false")));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.up")).ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.up")).ok);
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		session.setSelection({ ids.k1 });
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.state"), QStringLiteral("energised")));
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.on"), QStringLiteral("true")));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// A message at A2/A3's K1 jumps to the tab that shows Stage (moving it to A2/A3) and selects K1 there; a message
	// in Light without a path opens a tab at Light's first instance (A1).
	TEST_FUNCTION(nestedMessageJumps)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* rootView = &window.sheetView();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.split")).ok);
		SheetView* stageView = &window.sheetView();
		TEST_ASSERT(stageView != rootView);
		TEST_ASSERT(stageView->openInstance(ids.a1) && stageView->openInstance(ids.a3));
		TEST_ASSERT(at(*stageView, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		window.activateView(*rootView);
		TEST_ASSERT(&window.sheetView() == rootView);

		Diagnostic nested;
		nested.severity = Diagnostic::Severity::Warning;
		nested.source = Diagnostic::Source::Runtime;
		nested.code = QStringLiteral("runtime.overvoltage");
		nested.arguments = { QStringLiteral("30"), QStringLiteral("24") };
		nested.locations.push_back({ ids.stage, ids.k1, { ids.a2, ids.a3 } });
		Diagnostic inLight;
		inLight.severity = Diagnostic::Severity::Warning;
		inLight.source = Diagnostic::Source::Erc;
		inLight.code = QStringLiteral("erc.unconnectedPin");
		inLight.arguments = { QStringLiteral("A3:1") };
		inLight.locations.push_back({ ids.light, ids.a3, {} });
		window.messages().setCheckResults({ nested, inLight });
		TEST_COMPARE(window.messages().rowCount(), 2);

		TEST_ASSERT(window.messages().activate(0));
		TEST_ASSERT(&window.sheetView() == stageView);
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
		TEST_ASSERT(at(*stageView, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(session.context().block == ids.stage && session.context().instancePath == (InstancePath{ ids.a2, ids.a3 }));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ ids.k1 });
		TEST_COMPARE(stageView->attention(), ids.k1);
		TEST_ASSERT(at(*rootView, ids.root, {}));

		TEST_ASSERT(window.messages().activate(1));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(3));
		SheetView* lightView = &window.sheetView();
		TEST_ASSERT(lightView != rootView && lightView != stageView);
		TEST_ASSERT(at(*lightView, ids.light, { ids.a1 }));
		TEST_ASSERT(lightView->choosesInstance());
		TEST_ASSERT(session.context().selection == std::vector<Id>{ ids.a3 });
		// Again: the tab that shows Light already, whatever its instance.
		TEST_ASSERT(window.messages().activate(1));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(3));
		TEST_ASSERT(&window.sheetView() == lightView);
	}

	// A definition opened without a path: the breadcrumb's chooser lists A1/A3 and A2/A3, the first is shown; choosing
	// A2/A3 shows A2's values. A block the root does not place has no instance and no live values.
	TEST_FUNCTION(instanceChooser)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using NestedSliceUiTestHelpers::viewFlag;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView* rootView = &window.sheetView();
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		const std::optional<QPointF> s1 = rootView->viewportPosition(QStringLiteral("S1"));
		TEST_ASSERT(s1.has_value());
		if (!s1)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(rootView, s1->toPoint()));
		TEST_ASSERT(NestedSliceUiTestHelpers::advance(session, 0.1));

		const Id stageSheet = project.definition(ids.stage)->sheets().front().id();
		SheetView* view = window.showLocation(ids.stage, stageSheet);
		TEST_ASSERT(view != nullptr && view != rootView);
		if (!view)
			return;
		TEST_ASSERT(view->choosesInstance());
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		TEST_ASSERT(session.context().instancePath == (InstancePath{ ids.a1, ids.a3 }));
		QComboBox* chooser = UnitTest::Gui::find<QComboBox>(view->objectName() + QStringLiteral(".breadcrumb.instances"));
		TEST_ASSERT(chooser != nullptr && chooser->isVisible());
		if (!chooser)
			return;
		TEST_COMPARE(chooser->count(), 2);
		TEST_COMPARE(chooser->itemText(0), QStringLiteral("A1/A3"));
		TEST_COMPARE(chooser->itemText(1), QStringLiteral("A2/A3"));
		TEST_COMPARE(chooser->currentIndex(), 0);
		TEST_ASSERT(viewFlag(*view, ids.k1, QStringLiteral("on")) == std::optional<bool>(true));

		TEST_ASSERT(UnitTest::Gui::selectComboIndex(chooser, 1));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(session.context().instancePath == (InstancePath{ ids.a2, ids.a3 }));
		TEST_ASSERT(view->choosesInstance() && chooser->isVisible() && chooser->currentIndex() == 1);
		TEST_ASSERT(view->frame() != nullptr && view->framePath() == (InstancePath{ ids.a2, ids.a3 }));
		TEST_ASSERT(viewFlag(*view, ids.k1, QStringLiteral("on")) == std::optional<bool>(false));
		TEST_ASSERT(viewFlag(*view, ids.h1, QStringLiteral("on")) == std::optional<bool>(false));
		TEST_ASSERT_M(tabTitle(*view).contains(QStringLiteral("A2/A3")), tabTitle(*view).toStdString());
		// Showing the definition again keeps the chosen instance.
		TEST_ASSERT(window.showLocation(ids.stage, stageSheet) == view);
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		// Pushing out ends the chooser.
		TEST_ASSERT(view->openParent());
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }) && !view->choosesInstance());
		TEST_ASSERT(!chooser->isVisible());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);

		// A block without an instance: "No instance", no frame while simulating.
		const CommandResult created = session.run(QStringLiteral("block.new"), { { "name", QStringLiteral("Spare") } });
		TEST_ASSERT(created.ok);
		const QUuid spare = QUuid::fromString(created.data.toString());
		const Definition* spareBlock = project.definition(spare);
		TEST_ASSERT(spareBlock != nullptr);
		if (!spareBlock)
			return;
		SheetView* spareView = window.showLocation(spare, spareBlock->sheets().front().id());
		TEST_ASSERT(spareView != nullptr && at(*spareView, spare, {}) && spareView->choosesInstance());
		if (!spareView)
			return;
		QComboBox* none = UnitTest::Gui::find<QComboBox>(spareView->objectName() + QStringLiteral(".breadcrumb.instances"));
		TEST_ASSERT(none != nullptr && none->isVisible() && !none->isEnabled() && none->count() == 1);
		TEST_ASSERT_M(spareView->breadcrumbText().endsWith(QStringLiteral("Spare")), spareView->breadcrumbText().toStdString());
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		TEST_ASSERT(spareView->frame() == nullptr);
		TEST_ASSERT(session.isEnabled(QStringLiteral("view.up")));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.up")).ok);	// to the root
		TEST_ASSERT(at(*spareView, ids.root, {}));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_navigation);

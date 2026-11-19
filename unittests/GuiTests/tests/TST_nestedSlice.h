// @file TST_nestedSlice.h
// @brief The M3 vertical slice (T-070) in the main window: the fixture unittests/fixtures/nestedSlice.csim (two
// instances A1 and A2 of the block "Light", each holding A3 of the block "Stage" with the lamp H1 and the coil K1).
// The component browser lists the project's blocks, a click arms the place tool with one; in simulation mode S1 lights
// A1's lamp only, a double click pushes the view into A1 and then into its Stage, which shows that instance's values
// (coil on), the breadcrumb shows the path and Esc pops out level by level. Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QImage>
#include <QToolButton>

namespace NestedSliceUiTestHelpers
{
	using namespace CircuitSimulator;

	inline QString fixturePath()
	{
		return QStringLiteral(CS_FIXTURES_DIR "/nestedSlice.csim");
	}

	inline bool flag(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok && result.data.toBool();
	}

	inline bool advance(ProjectSession& session, double seconds)
	{
		const bool ok = session.run(QStringLiteral("sim.advance"), { { "seconds", seconds } }).ok;
		QCoreApplication::processEvents();	// delivers the queued frame to the view
		return ok;
	}

	// The instance tagged `tag` in `block`; 0 when none.
	inline Id taggedId(const Definition& block, const QString& tag)
	{
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
				if (const Device* device = block.device(instance.device()); device && device->tag == tag)
					return instance.id();
		return 0;
	}

	// The component browser tile of the project's definition named `name` (UI language) under "This project"; null
	// when none.
	inline QToolButton* projectEntry(MainWindow& window, const QString& name)
	{
		for (const auto& [id, definition] : window.session().context().project.definitions())
			if (localized(definition.name, uiLanguage()) == name)
				if (QToolButton* tile = window.componentBrowser().tile(id.toString(QUuid::WithoutBraces), ComponentBrowser::kProjectSource))
					return tile;
		return nullptr;
	}

	// The boolean signal `name` of the part `instance` in the view's frame, at the view's frame path.
	inline std::optional<bool> viewFlag(const SheetView& view, Id instance, const QString& name)
	{
		if (!view.frame())
			return std::nullopt;
		SignalRef ref;
		ref.path = view.framePath();
		ref.instance = instance;
		ref.name = name;
		const std::optional<SignalValue> value = view.frame()->value(ref);
		const bool* on = value ? std::get_if<bool>(&*value) : nullptr;
		return on ? std::optional<bool>(*on) : std::nullopt;
	}

	inline bool doubleClickOn(SheetView& view, const QString& tag)
	{
		const std::optional<QPointF> at = view.viewportPosition(tag);
		return at && UnitTest::Gui::doubleClickAt(&view, at->toPoint());
	}
}

class TST_nestedSliceUi : public UnitTest::Test
{
	TEST_CLASS(TST_nestedSliceUi)
public:
	TST_nestedSliceUi()
		: Test("TST_nestedSliceUi")
	{
		ADD_TEST(TST_nestedSliceUi::libraryListsBlocks);
		ADD_TEST(TST_nestedSliceUi::perInstanceLiveView);
	}

private:
	// "This project" lists Light and Stage (not the root) with a drawn thumbnail; a click arms the place tool and a
	// click on the sheet places an instance of the block (one undo step).
	TEST_FUNCTION(libraryListsBlocks)
	{
		TEST_START;
		using namespace NestedSliceUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", fixturePath() }, { "untitled", true } }).ok);
		const Project& project = session.context().project;
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root != nullptr);
		if (!root)
			return;
		const Id a1 = taggedId(*root, QStringLiteral("A1"));
		const QUuid light = root->instance(a1) ? root->instance(a1)->definition : QUuid();
		TEST_ASSERT(!light.isNull());

		window.actionHub().run(QStringLiteral("view.panel.library"), { { "visible", true } });
		QApplication::processEvents();
		const Definition* lightBlock = project.definition(light);
		const Instance* a3 = lightBlock ? lightBlock->instance(taggedId(*lightBlock, QStringLiteral("A3"))) : nullptr;
		const Definition* stageBlock = a3 ? project.definition(a3->definition) : nullptr;
		TEST_ASSERT(lightBlock != nullptr && stageBlock != nullptr);
		if (!lightBlock || !stageBlock)
			return;
		QToolButton* lightItem = projectEntry(window, localized(lightBlock->name, uiLanguage()));
		TEST_ASSERT(lightItem != nullptr);
		TEST_ASSERT(projectEntry(window, localized(stageBlock->name, uiLanguage())) != nullptr);
		TEST_ASSERT(projectEntry(window, localized(root->name, uiLanguage())) == nullptr);	// not the root
		if (!lightItem)
			return;
		TEST_COMPARE(QUuid::fromString(lightItem->property("definition").toString()), light);
		TEST_ASSERT(!lightItem->isHidden());
		// The thumbnail is drawn (not empty).
		const QImage thumbnail = lightItem->icon().pixmap(ComponentBrowser::kThumbnailPixels).toImage();
		bool drawn = false;
		for (int y = 0; y < thumbnail.height() && !drawn; ++y)
			for (int x = 0; x < thumbnail.width() && !drawn; ++x)
				drawn = qAlpha(thumbnail.pixel(x, y)) > 0;
		TEST_ASSERT_M(drawn, "the block thumbnail is drawn");

		TEST_ASSERT(UnitTest::Gui::click(lightItem));
		PlaceTool* place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == light);
		// The root is not placeable.
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("tool.place"), { { "definition", project.root.toString(QUuid::WithoutBraces) } }).ok);

		const int steps = session.undoStack().count();
		SheetView& view = window.sheetView();
		std::size_t lights = 0;
		const auto countLights = [&]() {
			std::size_t count = 0;
			for (const Sheet& sheet : session.context().project.definition(session.context().project.root)->sheets())
				for (const Instance& instance : sheet.instances())
					count += instance.definition == light ? 1 : 0;
			return count;
		};
		lights = countLights();
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, QPoint(view.width() - 40, view.height() - 40)));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(countLights(), lights + 1);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(countLights(), lights);
	}

	// S1 lights A1's lamp, not A2's. Double clicks push the one view into A1, then into its Stage: the coil is on there,
	// also in the hover text; the breadcrumb follows; Esc pops out. A2's Stage shows its coil off.
	TEST_FUNCTION(perInstanceLiveView)
	{
		TEST_START;
		using namespace NestedSliceUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", fixturePath() }, { "untitled", true } }).ok);
		const Project& project = session.context().project;
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root != nullptr);
		if (!root)
			return;
		const Id a1 = taggedId(*root, QStringLiteral("A1"));
		const Id a2 = taggedId(*root, QStringLiteral("A2"));
		const Definition* light = root->instance(a1) ? project.definition(root->instance(a1)->definition) : nullptr;
		TEST_ASSERT(light != nullptr);
		if (!light)
			return;
		const Id a3 = taggedId(*light, QStringLiteral("A3"));
		const Definition* stage = light->instance(a3) ? project.definition(light->instance(a3)->definition) : nullptr;
		TEST_ASSERT(stage != nullptr);
		if (!stage)
			return;
		const Id k1 = taggedId(*stage, QStringLiteral("K1"));
		const Id h1 = taggedId(*stage, QStringLiteral("H1"));

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QCoreApplication::processEvents();
		SheetView* view = &window.sheetView();
		TEST_ASSERT(view->frame() != nullptr);
		QWidget* breadcrumb = UnitTest::Gui::find<QWidget>("sheetView.1.breadcrumb");
		TEST_ASSERT(breadcrumb == nullptr || !breadcrumb->isVisible());

		// S1 (a switch: one click toggles it on).
		const std::optional<QPointF> s1 = view->viewportPosition(QStringLiteral("S1"));
		TEST_ASSERT(s1.has_value());
		if (!s1)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(view, s1->toPoint()));
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(flag(session, "A1/A3/H1.on"));
		TEST_ASSERT(!flag(session, "A2/A3/H1.on"));

		// Into A1: the same view (no new tab) shows Light at A1 with A1's frame.
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
		TEST_ASSERT(&window.sheetView() == view);
		TEST_COMPARE(view->block(), light->id());
		TEST_ASSERT(view->instancePath() == InstancePath{ a1 });
		TEST_ASSERT(view->frame() != nullptr && view->framePath() == InstancePath{ a1 });
		TEST_COMPARE(session.context().block, light->id());
		TEST_ASSERT(session.context().instancePath == InstancePath{ a1 });
		breadcrumb = UnitTest::Gui::find<QWidget>("sheetView.1.breadcrumb");
		TEST_ASSERT(breadcrumb != nullptr && breadcrumb->isVisible());
		TEST_ASSERT_M(view->breadcrumbText().contains(QStringLiteral("A1 (") + localized(light->name, uiLanguage()) + QStringLiteral(")")), view->breadcrumbText().toStdString());

		// Into its Stage: the coil and the lamp of A1/A3 are on, in the frame and in the hover text.
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_COMPARE(view->block(), stage->id());
		TEST_ASSERT(view->instancePath() == (InstancePath{ a1, a3 }));
		TEST_ASSERT(viewFlag(*view, k1, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT(viewFlag(*view, h1, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT_M(view->breadcrumbText().contains(QStringLiteral("A3 (") + localized(stage->name, uiLanguage()) + QStringLiteral(")")), view->breadcrumbText().toStdString());
		const std::optional<QPointF> coil = view->viewportPosition(QStringLiteral("K1"));
		TEST_ASSERT(coil.has_value());
		if (coil)
		{
			const QString hover = view->tool().toolTip(*view, *coil);
			TEST_ASSERT_M(hover.contains(QStringLiteral("on: true")), hover.toStdString());
		}
		// The next frame reaches the pushed-in view at its path.
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(view->framePath() == (InstancePath{ a1, a3 }));
		TEST_ASSERT(viewFlag(*view, k1, QStringLiteral("on")) == std::optional<bool>(true));

		// Esc pops out to Light at A1, then to the root.
		TEST_ASSERT(UnitTest::Gui::keyClick(view, Qt::Key_Escape));
		TEST_COMPARE(view->block(), light->id());
		TEST_ASSERT(view->instancePath() == InstancePath{ a1 });
		TEST_ASSERT(UnitTest::Gui::keyClick(view, Qt::Key_Escape));
		TEST_COMPARE(view->block(), project.root);
		TEST_ASSERT(view->instancePath().empty());
		TEST_ASSERT(session.context().instancePath.empty());
		TEST_ASSERT(breadcrumb == nullptr || !breadcrumb->isVisible());
		TEST_ASSERT(view->frame() != nullptr && view->framePath().empty());

		// A2's Stage: the same definition, its own values (coil off).
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A2")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_ASSERT(view->instancePath() == (InstancePath{ a2, a3 }));
		TEST_ASSERT(viewFlag(*view, k1, QStringLiteral("on")) == std::optional<bool>(false));
		TEST_ASSERT(viewFlag(*view, h1, QStringLiteral("on")) == std::optional<bool>(false));
		TEST_ASSERT(flag(session, "A1/A3/K1.on"));	// still on in A1

		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(view->frame() == nullptr);
	}
};

TEST_INSTANTIATE(TST_nestedSliceUi);

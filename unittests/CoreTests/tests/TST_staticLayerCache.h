// @file TST_staticLayerCache.h
// @brief The static-layer cache of the sheet view (T-122, StaticLayerCache): drawing through it is pixel-identical to
// SheetRenderer::paint() for documentation sheets (the generated documented ladder with frame, title block, labels,
// cross-references and graphics, and the star-delta example) in every theme, at several zooms, scroll positions,
// device pixel ratios and image formats, while simulating with flow and a selection; a clipped paint event reuses the
// image and touches only its part; and the image is drawn again exactly when its key changes (any edit of the block
// through its content stamp, wire add, move and remove included; title-block properties, scroll, zoom, theme, grid
// switch), not for a new frame, animation or selection.
#pragma once

#include "../../../apps/CircuitSimCli/BenchGenerators.h"
#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QImage>
#include <QPainter>
#include <memory>

namespace StaticLayerCacheTestHelpers
{
	using namespace CircuitSimulator;

	constexpr int kWidth = 640;
	constexpr int kHeight = 400;

	// A view of the sheet: grid units per pixel as the sheet view (20 px per grid at zoom 1), the device's top-left
	// at `origin`.
	struct View
	{
		QPointF origin;
		double zoom = 1;
	};

	// The device: an image of kWidth x kHeight logical pixels at `ratio`, cleared to transparent.
	inline QImage device(double ratio, QImage::Format format)
	{
		QImage image(int(kWidth * ratio), int(kHeight * ratio), format);
		image.setDevicePixelRatio(ratio);
		image.fill(Qt::transparent);
		return image;
	}

	// Draws `renderer` into `image` as SheetView::paintEvent does; with `cache` through it. `clip` (logical pixels,
	// optional) limits the paint like an update() region.
	inline void draw(QImage& image, const SheetRenderer& renderer, const View& view, StaticLayerCache* cache, const QRect& clip = {})
	{
		const double scale = 20 * view.zoom;
		const QRectF area = clip.isNull() ? QRectF(0, 0, kWidth, kHeight) : QRectF(clip);
		QPainter painter(&image);
		if (!clip.isNull())
			painter.setClipRect(clip);
		painter.scale(scale, scale);
		painter.translate(-view.origin);
		const QRectF visible(view.origin + area.topLeft() / scale, area.size() / scale);
		if (cache)
			cache->paint(painter, renderer, visible);
		else
			renderer.paint(painter, visible);
	}

	struct Running
	{
		std::unique_ptr<Simulation> simulation;
		std::shared_ptr<const Frame> frame;
	};

	// The project's root compiled and run for 50 ms with `button` toggled (empty: none).
	inline Running run(const Project& project, const QString& button)
	{
		Running running;
		const CompileResult compiled = compile(project, project.root);
		if (!compiled.model)
			return running;
		running.simulation = std::make_unique<Simulation>(compiled.model);
		const SignalLookup lookup = signalFromText(project, project.root, button);
		if (!button.isEmpty() && lookup.ok())
		{
			Stimulus press;
			press.target = lookup.ref.path;
			press.target.push_back(lookup.ref.instance);
			press.action = lookup.ref.name;
			press.kind = Stimulus::Kind::ToggleInput;
			running.simulation->post(press);
		}
		running.simulation->advance(0.05);
		running.frame = running.simulation->frame();
		return running;
	}
}

class TST_staticLayerCache : public UnitTest::Test
{
	TEST_CLASS(TST_staticLayerCache)
public:
	TST_staticLayerCache()
		: Test("TST_staticLayerCache")
	{
		ADD_TEST(TST_staticLayerCache::pixelIdentical);
		ADD_TEST(TST_staticLayerCache::drawnAgainOnlyWhenKeyChanges);
	}

private:
	// Every combination: the cached frame (first paint fills the cache, the second hits it) equals the direct paint.
	TEST_FUNCTION(pixelIdentical)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StaticLayerCacheTestHelpers;

		Project ladder;
		Diagnostic error;
		Bench::Generated generated;
		TEST_ASSERT(Bench::generateDocLadder(20, ladder, error, &generated));
		Project starDelta;
		TEST_ASSERT_M(loadProject(QStringLiteral(":/examples/stardelta-doc.csim"), starDelta, error), diagnosticLine(error).toStdString());
		const Running ladderRun = run(ladder, QStringLiteral("S3.switchManual"));
		TEST_ASSERT(ladderRun.frame != nullptr);

		struct Case
		{
			const Project* project;
			const Frame* frame;
		};
		const Case cases[] = { { &ladder, nullptr }, { &ladder, ladderRun.frame.get() }, { &starDelta, nullptr } };
		// The whole page (grid off below 40 %), the title block corner, a closer look with the grid, a scrolled view
		// with fractional origin, and the text-zoom limit.
		const View views[] = { { QPointF(-4, -4), 0.18 }, { QPointF(80, 85), 0.6 }, { QPointF(10, 8), 1.0 }, { QPointF(37.3, 21.7), 2.3 },
							   { QPointF(-20, -20), 0.04 } };
		int compared = 0;
		for (const Case& test : cases)
		{
			const Definition& root = *test.project->definition(test.project->root);
			const Id sheet = root.sheets().front().id();
			TEST_ASSERT(root.sheets().front().format != QStringLiteral("none"));
			for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
			{
				SheetRenderer renderer(*test.project, root, sheet, Theme::get(kind));
				renderer.setFrame(test.frame);
				renderer.setFlowVisible(test.frame != nullptr);
				if (!root.sheets().front().instances().empty())
					renderer.setSelection({ root.sheets().front().instances().front().id() });
				for (const View& view : views)
				{
					renderer.setGridVisible(view.zoom >= SheetView::kGridMinZoom);
					renderer.setTextsVisible(view.zoom >= SheetView::kTextMinZoom);
					for (const double ratio : { 1.0, 1.5 })
						for (const QImage::Format format : { QImage::Format_ARGB32_Premultiplied, QImage::Format_RGB32 })
						{
							QImage direct = device(ratio, format);
							draw(direct, renderer, view, nullptr);
							StaticLayerCache cache;
							QImage filled = device(ratio, format);
							draw(filled, renderer, view, &cache);
							QImage hit = device(ratio, format);
							draw(hit, renderer, view, &cache);
							TEST_COMPARE(int(cache.renders()), 1);
							TEST_ASSERT_M(filled == direct, QStringLiteral("theme %1, zoom %2, ratio %3, format %4")
																.arg(int(kind)).arg(view.zoom).arg(ratio).arg(int(format)).toStdString());
							TEST_ASSERT(hit == direct);
							++compared;
						}
					// A paint event of a part of the view after a whole one: the image is reused and only the part is
					// painted. (Its pixels are not compared with a clipped direct paint: Qt's raster engine draws a
					// clipped antialiased or dashed stroke a few levels off the unclipped one, and the image holds the
					// static layers unclipped. The view repaints whole on update(), the case compared above.)
					const QRect clip(101, 57, 233, 171);
					StaticLayerCache cache;
					QImage whole = device(1.0, QImage::Format_ARGB32_Premultiplied);
					draw(whole, renderer, view, &cache);
					QImage part = device(1.0, QImage::Format_ARGB32_Premultiplied);
					draw(part, renderer, view, &cache, clip);
					TEST_COMPARE(int(cache.renders()), 1);
					bool outsideUntouched = true;
					for (int y = 0; y < part.height(); ++y)
						for (int x = 0; x < part.width(); ++x)
							if (!clip.contains(x, y))
								outsideUntouched = outsideUntouched && part.pixel(x, y) == 0;
					TEST_ASSERT(outsideUntouched);
				}
			}
		}
		TEST_COMPARE(compared, 3 * 3 * 5 * 4);
	}

	// One cache, painted again after each change: renders() counts the images drawn.
	TEST_FUNCTION(drawnAgainOnlyWhenKeyChanges)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StaticLayerCacheTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(Bench::generateDocLadder(20, project, error));
		const Running running = run(project, QStringLiteral("S1.switchManual"));
		TEST_ASSERT(running.frame != nullptr);
		Definition& root = *project.definition(project.root);
		const Id sheet = root.sheets().front().id();
		StaticLayerCache cache;
		QImage image = device(1.0, QImage::Format_ARGB32_Premultiplied);
		View view{ QPointF(0, 0), 1.0 };
		const auto paint = [&](const Theme::Kind kind, const Frame* frame, std::vector<Id> selection, bool grid = true)
		{
			SheetRenderer renderer(project, root, sheet, Theme::get(kind));
			renderer.setFrame(frame);
			renderer.setFlowVisible(frame != nullptr);
			renderer.setSelection(std::move(selection));
			renderer.setGridVisible(grid);
			draw(image, renderer, view, &cache);
			return int(cache.renders());
		};
		TEST_COMPARE(paint(Theme::Kind::Dark, nullptr, {}), 1);
		TEST_COMPARE(paint(Theme::Kind::Dark, nullptr, {}), 1);	// unchanged
		// Simulating: a new frame, more simulated time, a selection and the flow leave it as is.
		TEST_COMPARE(paint(Theme::Kind::Dark, running.frame.get(), {}), 1);
		running.simulation->advance(0.01);
		TEST_COMPARE(paint(Theme::Kind::Dark, running.simulation->frame().get(), { root.sheets().front().instances().front().id() }), 1);
		view.origin += QPointF(0.4, 0);	// scroll
		TEST_COMPARE(paint(Theme::Kind::Dark, nullptr, {}), 2);
		view.zoom = 1.25;	// zoom
		TEST_COMPARE(paint(Theme::Kind::Dark, nullptr, {}), 3);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 4);	// theme
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}, false), 5);	// grid switched off
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 6);
		// An edit of the block (a new graphic) and of the title-block properties.
		SymbolShape line;
		line.points = { QPointF(20, 90), QPointF(40, 90) };
		TEST_ASSERT(root.addGraphic(sheet, { {}, line }) != 0);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 7);
		project.properties.title = QStringLiteral("Another title");
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 8);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 8);
		// Wire edits (T-129 will split, merge and drag 2-point segments): no list of operations, only the block's
		// content stamp, so adding, moving and removing a wire each draw the image again, and the result is still the
		// direct paint.
		Wire wire;
		wire.points = { QPoint(30, 95), QPoint(36, 95) };
		const Id added = root.addWire(sheet, wire);
		TEST_ASSERT(added != 0);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 9);
		for (QPoint& point : root.wire(added)->points)
			point += QPoint(0, 2);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 10);
		{
			SheetRenderer renderer(project, root, sheet, Theme::get(Theme::Kind::Light));
			renderer.setGridVisible(true);	// as paint() above, so the cache is hit
			QImage direct = device(1.0, QImage::Format_ARGB32_Premultiplied);
			draw(direct, renderer, view, nullptr);
			QImage cached = device(1.0, QImage::Format_ARGB32_Premultiplied);
			draw(cached, renderer, view, &cache);
			TEST_COMPARE(int(cache.renders()), 10);
			TEST_ASSERT(cached == direct);
		}
		TEST_ASSERT(root.remove(added));
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 11);
		cache.clear();
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 12);
	}
};

TEST_INSTANTIATE(TST_staticLayerCache);

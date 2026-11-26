// @file TST_staticLayerCache.h
// @brief The static-layer cache of the sheet view (T-122, StaticLayerCache): drawing through it is pixel-identical to
// SheetRenderer::paint() for documentation sheets (the generated documented ladder with frame, title block, labels,
// cross-references and graphics, and the star-delta example) in every theme, at several zooms, scroll positions,
// device pixel ratios and image formats, while simulating with flow and a selection; a clipped paint event reuses the
// image and touches only its part; and the image is drawn again exactly when its key changes (any edit of the block
// through its content stamp, wire add, move and remove included; title-block properties, scroll, zoom, theme, grid
// switch, selection), not for a new frame or animation; the texts baked into it (I-018) follow an edit, a theme, zoom
// and language switch; flow dots from stamps look like stroked ones. A scroll by whole device pixels shifts the image
// and draws only the exposed strips (I-024), close to the direct paint; junction dots from stamps look like filled
// ellipses (I-024). The glow of lit lamps copied from its image has exactly the pixels of the gradient drawn directly
// (T-184, I-038). Grid dots written straight into the image and upright texts drawn from their kept layout (I-039)
// have exactly the pixels of fillRect() and drawText(), at any zoom, origin, ratio and format, directly and cached. An
// image prepared for the next wheel zoom and adopted is the direct paint there (I-039).
#pragma once

#include "../../../apps/CircuitSimCli/BenchGenerators.h"
#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QCoreApplication>
#include <QImage>
#include <QPainter>
#include <QTranslator>
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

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

	// How two images of one size differ: the pixels that do, the largest channel difference and where the first ones are.
	struct Difference
	{
		int pixels = 0;
		int large = 0;	// more than 2 levels off
		int worst = 0;
		QString where;

		QString text() const { return QStringLiteral("%1 pixels, worst %2, at%3").arg(pixels).arg(worst).arg(where); }
	};

	inline Difference difference(const QImage& a, const QImage& b)
	{
		Difference result;
		int& pixels = result.pixels;
		int& worst = result.worst;
		QString& where = result.where;
		for (int y = 0; y < a.height(); ++y)
			for (int x = 0; x < a.width(); ++x)
			{
				const QRgb p = a.pixel(x, y);
				const QRgb q = b.pixel(x, y);
				const int d = std::max({ std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)), std::abs(qBlue(p) - qBlue(q)),
										 std::abs(qAlpha(p) - qAlpha(q)) });
				if (d > 0 && pixels < 8)
					where += QStringLiteral(" (%1, %2)").arg(x).arg(y);
				pixels += d > 0 ? 1 : 0;
				result.large += d > 2 ? 1 : 0;
				worst = std::max(worst, d);
			}
		return result;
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
		ADD_TEST(TST_staticLayerCache::scrolledLikeDirectPaint);
		ADD_TEST(TST_staticLayerCache::drawnAgainOnlyWhenKeyChanges);
		ADD_TEST(TST_staticLayerCache::bakedTextsFollowChanges);
		ADD_TEST(TST_staticLayerCache::flowDotStamps);
		ADD_TEST(TST_staticLayerCache::junctionDotStamps);
		ADD_TEST(TST_staticLayerCache::glowStampsPixelIdentical);
		ADD_TEST(TST_staticLayerCache::directGridPixelIdentical);
		ADD_TEST(TST_staticLayerCache::textLayoutCachePixelIdentical);
		ADD_TEST(TST_staticLayerCache::prebuiltPixelIdentical);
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

	// Scrolls (I-024): by whole device pixels the image is shifted and only the strips it exposed are drawn (7 or 3
	// logical pixels at ratio 1.5 are not whole: drawn whole, then exactly the direct paint), holding the texts a whole
	// redraw holds. Qt's rasterizer is not exactly translation-invariant: the float transform rounds to 1/64 pixel, a
	// glyph to its sub-pixel position, and a thin dashed line starts its pattern where the device clips it (the direct
	// paint's dashes move along when the view scrolls, the shifted image's stay on the sheet). So a shifted frame may be
	// a few pixels off the direct paint at the new position: at exact binary device coordinates (8, 16, 32 px per grid)
	// only the dashed outlines (at most one in a hundred pixels more than 2 levels off), elsewhere at most one in a
	// thousand.
	TEST_FUNCTION(scrolledLikeDirectPaint)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StaticLayerCacheTestHelpers;

		Project ladder;
		Diagnostic error;
		TEST_ASSERT(Bench::generateDocLadder(20, ladder, error));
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
		struct Scrolled
		{
			View view;
			bool exact;
		};
		const Scrolled views[] = { { { QPointF(-4.5, -4.25), 0.4 }, true },	 { { QPointF(10.25, 8.5), 0.8 }, true },
								   { { QPointF(37.375, 21.75), 1.6 }, true }, { { QPointF(-4, -4), 0.18 }, false },
								   { { QPointF(80, 85), 0.6 }, false },		 { { QPointF(37.3, 21.7), 2.3 }, false } };
		const QPoint steps[] = { QPoint(8, 0), QPoint(-30, 14), QPoint(0, -6), QPoint(7, 3), QPoint(250, -120) };
		int compared = 0;
		int scrolls = 0;
		int worstOff = 0;	// pixels more than 2 levels off, the most in one frame
		for (const Case& test : cases)
		{
			const Definition& root = *test.project->definition(test.project->root);
			const Id sheet = root.sheets().front().id();
			for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Print })
			{
				SheetRenderer renderer(*test.project, root, sheet, Theme::get(kind));
				renderer.setFrame(test.frame);
				renderer.setFlowVisible(test.frame != nullptr);
				if (!root.sheets().front().instances().empty())
					renderer.setSelection({ root.sheets().front().instances().front().id() });
				for (const Scrolled& start : views)
				{
					renderer.setGridVisible(start.view.zoom >= SheetView::kGridMinZoom);
					renderer.setTextsVisible(start.view.zoom >= SheetView::kTextMinZoom);
					for (const double ratio : { 1.0, 1.5 })
					{
						StaticLayerCache cache;
						QImage first = device(ratio, QImage::Format_ARGB32_Premultiplied);
						draw(first, renderer, start.view, &cache);
						View view = start.view;
						for (const QPoint& step : steps)
						{
							view.origin += QPointF(step) / (20 * view.zoom);
							const std::size_t scrollsBefore = cache.scrolls();
							QImage expected = device(ratio, QImage::Format_ARGB32_Premultiplied);
							draw(expected, renderer, view, nullptr);
							QImage shifted = device(ratio, QImage::Format_ARGB32_Premultiplied);
							draw(shifted, renderer, view, &cache);
							const bool whole = std::floor(ratio * step.x()) == ratio * step.x() && std::floor(ratio * step.y()) == ratio * step.y();
							TEST_COMPARE(int(cache.scrolls() - scrollsBefore), whole ? 1 : 0);
							scrolls += whole ? 1 : 0;
							StaticLayerCache fresh;
							QImage redrawn = device(ratio, QImage::Format_ARGB32_Premultiplied);
							draw(redrawn, renderer, view, &fresh);
							TEST_COMPARE(int(cache.bakedTexts()), int(fresh.bakedTexts()));
							const Difference off = difference(shifted, expected);
							const std::string what = QStringLiteral("theme %1, zoom %2, ratio %3, scrolled by %4, %5: %6")
														 .arg(int(kind)).arg(view.zoom).arg(ratio).arg(step.x()).arg(step.y()).arg(off.text()).toStdString();
							if (!whole)
							{
								TEST_ASSERT_M(off.pixels == 0, what);
							}
							else
							{
								if (off.pixels > 0)
									TEST_MESSAGE(what);
								TEST_ASSERT_M(off.large <= shifted.width() * shifted.height() / (start.exact ? 100 : 1000), what);
								worstOff = std::max(worstOff, off.large);
							}
							++compared;
						}
					}
				}
			}
		}
		TEST_COMPARE(compared, 3 * 2 * 6 * 2 * 5);
		TEST_COMPARE(scrolls, 3 * 2 * 6 * (5 + 4));
		TEST_MESSAGE(QStringLiteral("scrolled frames: at most %1 pixels more than 2 levels off").arg(worstOff).toStdString());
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
		TEST_COMPARE(paint(Theme::Kind::Dark, running.simulation->frame().get(), {}), 1);
		// A selection draws it again: the baked texts (I-018) go under its backdrop.
		const Id first = root.sheets().front().instances().front().id();
		TEST_COMPARE(paint(Theme::Kind::Dark, running.simulation->frame().get(), { first }), 2);
		running.simulation->advance(0.01);
		TEST_COMPARE(paint(Theme::Kind::Dark, running.simulation->frame().get(), { first }), 2);
		view.origin += QPointF(0.4, 0);	// scroll
		TEST_COMPARE(paint(Theme::Kind::Dark, nullptr, {}), 3);
		view.zoom = 1.25;	// zoom
		TEST_COMPARE(paint(Theme::Kind::Dark, nullptr, {}), 4);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 5);	// theme
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}, false), 6);	// grid switched off
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 7);
		// An edit of the block (a new graphic) and of the title-block properties.
		SymbolShape line;
		line.points = { QPointF(20, 90), QPointF(40, 90) };
		TEST_ASSERT(root.addGraphic(sheet, { {}, line }) != 0);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 8);
		project.properties.title = QStringLiteral("Another title");
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 9);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 9);
		// Wire edits (T-129 will split, merge and drag 2-point segments): no list of operations, only the block's
		// content stamp, so adding, moving and removing a wire each draw the image again, and the result is still the
		// direct paint.
		Wire wire;
		wire.points = { QPoint(30, 95), QPoint(36, 95) };
		const Id added = root.addWire(sheet, wire);
		TEST_ASSERT(added != 0);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 10);
		for (QPoint& point : root.wire(added)->points)
			point += QPoint(0, 2);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 11);
		{
			SheetRenderer renderer(project, root, sheet, Theme::get(Theme::Kind::Light));
			renderer.setGridVisible(true);	// as paint() above, so the cache is hit
			QImage direct = device(1.0, QImage::Format_ARGB32_Premultiplied);
			draw(direct, renderer, view, nullptr);
			QImage cached = device(1.0, QImage::Format_ARGB32_Premultiplied);
			draw(cached, renderer, view, &cache);
			TEST_COMPARE(int(cache.renders()), 11);
			TEST_ASSERT(cached == direct);
		}
		TEST_ASSERT(root.remove(added));
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 12);
		cache.clear();
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 13);

		// A scroll alone (I-024): by whole pixels the image is shifted, not drawn again; by a part of a pixel, by half
		// the view or more, or with a zoom it is drawn again.
		TEST_COMPARE(int(cache.scrolls()), 0);
		view.origin += QPointF(0.4, -0.2);	// 10 and -5 pixels at 125 %
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 13);
		TEST_COMPARE(int(cache.scrolls()), 1);
		view.origin += QPointF(-0.4, 0);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 13);
		TEST_COMPARE(int(cache.scrolls()), 2);
		view.origin += QPointF(0.01, 0);	// a quarter pixel
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 14);
		view.origin += QPointF(13.6, 0);	// 340 pixels of 640
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 15);
		view.origin += QPointF(0.4, 0);
		view.zoom = 1.5;
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 16);
		TEST_COMPARE(int(cache.scrolls()), 2);

		// The document page of the title block (T-166) draws it again; the same page does not.
		const auto paintPage = [&](int number, int count)
		{
			SheetRenderer renderer(project, root, sheet, Theme::get(Theme::Kind::Light));
			renderer.setDocumentPage(number, count);
			draw(image, renderer, view, &cache);
			return int(cache.renders());
		};
		TEST_COMPARE(paintPage(2, 6), 17);
		TEST_COMPARE(paintPage(2, 6), 17);
		TEST_COMPARE(paintPage(3, 6), 18);
		TEST_COMPARE(paintPage(3, 7), 19);
		TEST_COMPARE(paint(Theme::Kind::Light, nullptr, {}), 20);
	}

	// The texts baked into the image (I-018) follow every change their key covers: after an edit (a contact unbound
	// shows "unbound"), a theme switch, a zoom change and a language switch the image is drawn again, holds texts, and
	// the cached frame is the direct paint, new content included; a new frame alone leaves it as is.
	TEST_FUNCTION(bakedTextsFollowChanges)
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
		// A bound contact, in the middle of the view.
		const Instance* contact = nullptr;
		for (const Instance& instance : root.sheets().front().instances())
			if (instance.device() != 0 && bindRole(project, instance) == BindRole::Follower)
			{
				contact = &instance;
				break;
			}
		TEST_ASSERT(contact != nullptr);
		const Id contactId = contact->id();
		StaticLayerCache cache;
		View view{ QPointF(contact->position) - QPointF(12, 8), 1.0 };
		Theme::Kind kind = Theme::Kind::Dark;
		QString language = defaultLanguage();
		QImage previous;
		// The cached and the direct frame of the current state; `drawn`: the image is drawn again for it.
		const auto check = [&](const char* what, bool drawn)
		{
			SheetRenderer renderer(project, root, sheet, Theme::get(kind));
			renderer.setFrame(running.simulation->frame().get());
			renderer.setFlowVisible(true);
			renderer.setGridVisible(true);
			renderer.setTextsVisible(true);
			renderer.setLanguage(language);
			QImage direct = device(1.0, QImage::Format_ARGB32_Premultiplied);
			draw(direct, renderer, view, nullptr);
			const std::size_t renders = cache.renders();
			QImage cached = device(1.0, QImage::Format_ARGB32_Premultiplied);
			draw(cached, renderer, view, &cache);
			const bool redrawn = cache.renders() == renders + 1;
			const bool changed = cached != previous;
			previous = cached;
			return cached == direct && cache.bakedTexts() > 0 && redrawn == drawn && (!drawn || changed)
				? std::string()
				: std::string(what) + (cached == direct ? "" : ": not the direct paint") + (cache.bakedTexts() > 0 ? "" : ": no texts baked")
					+ (redrawn == drawn ? "" : ": drawn again or not as expected") + (!drawn || changed ? "" : ": no new content");
		};
		std::string problem = check("first", true);
		TEST_ASSERT_M(problem.empty(), problem);
		running.simulation->advance(0.01);
		problem = check("new frame", false);
		TEST_ASSERT_M(problem.empty(), problem);

		// An edit: the contact without a device shows "unbound" where its tag was.
		TEST_ASSERT(root.setDevice(contactId, 0));
		problem = check("edit", true);
		TEST_ASSERT_M(problem.empty(), problem);
		kind = Theme::Kind::Light;
		problem = check("theme", true);
		TEST_ASSERT_M(problem.empty(), problem);
		view.zoom = 1.25;
		problem = check("zoom", true);
		TEST_ASSERT_M(problem.empty(), problem);

		// A language switch: the German translation ("unbound" too) and the block language.
		QTranslator german;
		TEST_ASSERT(german.load(QStringLiteral("CircuitSimulator_de"), QString::fromLatin1(kTranslationsPrefix)));
		TEST_ASSERT(QCoreApplication::installTranslator(&german));
		struct Uninstall
		{
			QTranslator* translator;
			~Uninstall() { QCoreApplication::removeTranslator(translator); }
		} uninstall{ &german };
		language = QStringLiteral("de");
		problem = check("language", true);
		TEST_ASSERT_M(problem.empty(), problem);
		running.simulation->advance(0.01);
		problem = check("new frame after the switches", false);
		TEST_ASSERT_M(problem.empty(), problem);
	}

	// Flow dots copied from stamps (I-018) look like the stroked ones, on a running ladder at fit and close zoom: close
	// up a channel at most an eighth off where the sub-pixel phase rounds; at fit zoom at most a pixel in a thousand off.
	TEST_FUNCTION(flowDotStamps)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StaticLayerCacheTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(Bench::generateDocLadder(20, project, error));
		const Running running = run(project, QStringLiteral("S1.switchManual"));
		TEST_ASSERT(running.frame != nullptr);
		const Definition& root = *project.definition(project.root);
		SheetRenderer renderer(project, root, root.sheets().front().id(), Theme::get(Theme::Kind::Dark));
		renderer.setFrame(running.frame.get());
		renderer.setFlowVisible(true);
		for (const View& view : { View{ QPointF(-4, -4), 0.18 }, View{ QPointF(37.3, 21.7), 2.3 } })
			for (const double ratio : { 1.0, 1.5 })
			{
				QImage stamped = device(ratio, QImage::Format_ARGB32_Premultiplied);
				draw(stamped, renderer, view, nullptr);
				setFlowDotStampsEnabled(false);
				QImage stroked = device(ratio, QImage::Format_ARGB32_Premultiplied);
				draw(stroked, renderer, view, nullptr);
				setFlowDotStampsEnabled(true);
				int worst = 0;
				int off = 0;	// pixels with a channel more than 8 levels off
				for (int y = 0; y < stamped.height(); ++y)
					for (int x = 0; x < stamped.width(); ++x)
					{
						const QRgb a = stamped.pixel(x, y);
						const QRgb b = stroked.pixel(x, y);
						const int difference = std::max({ std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b)),
														  std::abs(qAlpha(a) - qAlpha(b)) });
						worst = std::max(worst, difference);
						off += difference > 8 ? 1 : 0;
					}
				TEST_MESSAGE(QStringLiteral("zoom %1, ratio %2: worst %3, %4 pixels off").arg(view.zoom).arg(ratio).arg(worst).arg(off).toStdString());
				// A dot a pixel or two across comes out as whole pixels: where its centre lies within an eighth of a pixel
				// of a pixel edge the stamp may light the neighbour instead.
				TEST_ASSERT(view.zoom < 1 || worst <= 32);
				TEST_ASSERT(view.zoom >= 1 || off <= stamped.width() * stamped.height() / 1000);
			}
	}

	// Junction dots copied from stamps (I-024) look like the filled ellipses, in edit mode (ink) and on a running
	// ladder (net colours), at fit and close zoom, with the same bounds as the flow dots; the frame drawn through the
	// cache is still the direct paint.
	TEST_FUNCTION(junctionDotStamps)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StaticLayerCacheTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(Bench::generateDocLadder(20, project, error));
		const Running running = run(project, QStringLiteral("S1.switchManual"));
		TEST_ASSERT(running.frame != nullptr);
		const Definition& root = *project.definition(project.root);
		TEST_ASSERT(!junctionDots(project, root, root.sheets().front().id())->empty());
		for (const Frame* frame : { static_cast<const Frame*>(nullptr), running.frame.get() })
		{
			SheetRenderer renderer(project, root, root.sheets().front().id(), Theme::get(Theme::Kind::Light));
			renderer.setFrame(frame);
			for (const View& view : { View{ QPointF(-4, -4), 0.18 }, View{ QPointF(37.3, 21.7), 2.3 } })
				for (const double ratio : { 1.0, 1.5 })
				{
					QImage stamped = device(ratio, QImage::Format_ARGB32_Premultiplied);
					draw(stamped, renderer, view, nullptr);
					StaticLayerCache cache;
					QImage cached = device(ratio, QImage::Format_ARGB32_Premultiplied);
					draw(cached, renderer, view, &cache);
					TEST_ASSERT(cached == stamped);
					setJunctionDotStampsEnabled(false);
					QImage filled = device(ratio, QImage::Format_ARGB32_Premultiplied);
					draw(filled, renderer, view, nullptr);
					setJunctionDotStampsEnabled(true);
					TEST_ASSERT(filled != stamped || view.zoom < 1);	// the switch works
					int worst = 0;
					int off = 0;	// pixels with a channel more than 8 levels off
					for (int y = 0; y < stamped.height(); ++y)
						for (int x = 0; x < stamped.width(); ++x)
						{
							const QRgb a = stamped.pixel(x, y);
							const QRgb b = filled.pixel(x, y);
							const int difference = std::max({ std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)),
															  std::abs(qBlue(a) - qBlue(b)), std::abs(qAlpha(a) - qAlpha(b)) });
							worst = std::max(worst, difference);
							off += difference > 8 ? 1 : 0;
						}
					TEST_MESSAGE(QStringLiteral("%1, zoom %2, ratio %3: worst %4, %5 pixels off")
									 .arg(frame ? "simulating" : "edit mode").arg(view.zoom).arg(ratio).arg(worst).arg(off).toStdString());
					TEST_ASSERT(view.zoom < 1 || worst <= 32);
					TEST_ASSERT(view.zoom >= 1 || off <= stamped.width() * stamped.height() / 1000);
				}
		}
	}

	// Steady frames with lit lamps (T-184, I-038): every lamp of the documented ladder lit, a frame drawn again the same
	// takes the glows from their images, and it is pixel for pixel the frame with every glow drawn as a gradient, at
	// fractional origins, fit and close zooms, device pixel ratios 1 and 1.5, directly and through the cache, in a dark
	// and a print theme. Through the cache the texts beside a lamp are baked (the glow occupies its disc, not its box),
	// and the frame is still the direct paint.
	TEST_FUNCTION(glowStampsPixelIdentical)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StaticLayerCacheTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(Bench::generateDocLadder(6, project, error));
		const CompileResult compiled = compile(project, project.root);
		TEST_ASSERT(compiled.model != nullptr);
		Simulation simulation(compiled.model);
		for (int k = 1; k <= 6; ++k)
		{
			const SignalLookup button = signalFromText(project, project.root, QStringLiteral("S%1.switchManual").arg(k));
			TEST_ASSERT(button.ok());
			Stimulus press;
			press.target = button.ref.path;
			press.target.push_back(button.ref.instance);
			press.action = button.ref.name;
			press.kind = Stimulus::Kind::ToggleInput;
			simulation.post(press);
		}
		simulation.advance(0.05);	// the presses latch the coils; without animation state the frame is drawn settled
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const Definition& root = *project.definition(project.root);
		const Sheet& sheet = root.sheets().front();
		QPointF lamp;
		int lamps = 0;
		for (const Instance& instance : sheet.instances())
			if (instance.definition == Bench::stableId("lamp"))
			{
				lamp = QPointF(instance.position);
				++lamps;
			}
		TEST_COMPARE(lamps, 6);

		// Around the last lamp: the whole page at the bench's fit zoom and closer, origins off the pixel grid.
		const View views[] = { { lamp - QPointF(13.37, 9.91), 0.494954 }, { lamp - QPointF(7.13, 4.71), 1.0 }, { lamp - QPointF(3.29, 2.53), 2.3 },
							   { lamp - QPointF(20.6, 12.2), 0.37 } };
		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Print })
		{
			SheetRenderer renderer(project, root, sheet.id(), Theme::get(kind));
			renderer.setFrame(frame.get());
			renderer.setFlowVisible(true);
			for (const View& view : views)
			{
				renderer.setGridVisible(view.zoom >= SheetView::kGridMinZoom);
				renderer.setTextsVisible(view.zoom >= SheetView::kTextMinZoom);
				for (const double ratio : { 1.0, 1.5 })
				{
					const QString where = QStringLiteral("theme %1, zoom %2, ratio %3").arg(int(kind)).arg(view.zoom).arg(ratio);
					setGlowStampsEnabled(false);
					QImage gradient = device(ratio, QImage::Format_ARGB32_Premultiplied);
					draw(gradient, renderer, view, nullptr);
					setGlowStampsEnabled(true);
					const std::size_t before = glowStampsDrawn();
					QImage first = device(ratio, QImage::Format_ARGB32_Premultiplied);
					draw(first, renderer, view, nullptr);	// seen once: drawn directly
					QImage stamped = device(ratio, QImage::Format_ARGB32_Premultiplied);
					draw(stamped, renderer, view, nullptr);
					TEST_ASSERT_M(glowStampsDrawn() > before, where.toStdString());	// the lamp is in view and its glow came from an image
					StaticLayerCache cache;
					QImage cached = device(ratio, QImage::Format_ARGB32_Premultiplied);
					draw(cached, renderer, view, &cache);
					TEST_ASSERT_M(first == gradient, where.toStdString());
					TEST_ASSERT_M(stamped == gradient, (where + QStringLiteral(": ") + difference(stamped, gradient).text()).toStdString());
					TEST_ASSERT_M(cached == gradient, (where + QStringLiteral(": ") + difference(cached, gradient).text()).toStdString());
				}
			}
		}

	}

	// Grid dots written into the image (I-039) against fillRect() for every dot: pixel for pixel equal on the documented
	// ladder and the star-delta example, Dark and Light themes, the bench's wheel zooms and others with origins off the
	// pixel grid (dots cut by the image's edge go through fillRect()), ratios 1, 1.25, 1.5 and 2, premultiplied and
	// RGB32 images (the latter always filled), directly and through the cache.
	TEST_FUNCTION(directGridPixelIdentical)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StaticLayerCacheTestHelpers;

		Project ladder;
		Diagnostic error;
		TEST_ASSERT(Bench::generateDocLadder(20, ladder, error));
		Project starDelta;
		TEST_ASSERT_M(loadProject(QStringLiteral(":/examples/stardelta-doc.csim"), starDelta, error), diagnosticLine(error).toStdString());
		std::vector<View> views = { { QPointF(10, 8), 1.0 }, { QPointF(37.3, 21.7), 2.3 }, { QPointF(-3.71, -2.13), 0.41 },
									{ QPointF(5.017, 3.993), 0.777 }, { QPointF(61.9, 40.05), 4.0 } };
		for (int k = 0; k < 8; ++k)	// the bench's zoom wheel from its fit zoom
			views.push_back({ QPointF(-1.37 + k * 3.1, -0.83 + k * 1.7), 0.494954 * std::pow(SheetView::kWheelFactor, k) });
		int compared = 0;
		for (const Project* project : { &ladder, &starDelta })
		{
			const Definition& root = *project->definition(project->root);
			const Id sheet = root.sheets().front().id();
			for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light })
			{
				SheetRenderer renderer(*project, root, sheet, Theme::get(kind));
				renderer.setGridVisible(true);
				for (const View& view : views)
				{
					renderer.setTextsVisible(view.zoom >= SheetView::kTextMinZoom);
					for (const double ratio : { 1.0, 1.25, 1.5, 2.0 })
						for (const QImage::Format format : { QImage::Format_ARGB32_Premultiplied, QImage::Format_RGB32 })
							for (const bool cached : { false, true })
							{
								const QString where = QStringLiteral("theme %1, zoom %2, ratio %3, format %4, cached %5")
														  .arg(int(kind)).arg(view.zoom).arg(ratio).arg(int(format)).arg(cached);
								setDirectGridEnabled(false);
								QImage filled = device(ratio, format);
								StaticLayerCache fillCache;
								draw(filled, renderer, view, cached ? &fillCache : nullptr);
								setDirectGridEnabled(true);
								QImage written = device(ratio, format);
								StaticLayerCache writeCache;
								draw(written, renderer, view, cached ? &writeCache : nullptr);
								TEST_ASSERT_M(written == filled, (where + QStringLiteral(": ") + difference(written, filled).text()).toStdString());
								++compared;
							}
				}
			}
		}
		setDirectGridEnabled(true);
		TEST_COMPARE(compared, 2 * 2 * 13 * 4 * 2 * 2);
	}

	// Texts drawn from their kept layout (I-039) against drawText() for every text: pixel for pixel equal on the
	// documented ladder (title block, zone numbers, tags, contact mirrors, labels) and the star-delta example, in every
	// theme, at zooms and origins off the pixel grid, ratios 1 and 1.5, directly and through the cache, a zoom drawn again
	// after others (its layouts kept), and a paint clipped to a part of the view.
	TEST_FUNCTION(textLayoutCachePixelIdentical)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StaticLayerCacheTestHelpers;

		Project ladder;
		Diagnostic error;
		TEST_ASSERT(Bench::generateDocLadder(20, ladder, error));
		Project starDelta;
		TEST_ASSERT_M(loadProject(QStringLiteral(":/examples/stardelta-doc.csim"), starDelta, error), diagnosticLine(error).toStdString());
		const Running ladderRun = run(ladder, QStringLiteral("S3.switchManual"));
		TEST_ASSERT(ladderRun.frame != nullptr);
		const View views[] = { { QPointF(-4, -4), 0.494954 }, { QPointF(80.13, 85.37), 0.6 }, { QPointF(10, 8), 1.0 }, { QPointF(37.3, 21.7), 2.3 },
							   { QPointF(5.017, 3.993), 0.777 }, { QPointF(-4, -4), 0.494954 } };
		const QRect clip(101, 57, 233, 171);
		int compared = 0;
		for (const Project* project : { &ladder, &starDelta })
		{
			const Definition& root = *project->definition(project->root);
			const Id sheet = root.sheets().front().id();
			for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
			{
				SheetRenderer renderer(*project, root, sheet, Theme::get(kind));
				if (project == &ladder)
				{
					renderer.setFrame(ladderRun.frame.get());
					renderer.setFlowVisible(true);
				}
				for (const View& view : views)
				{
					renderer.setGridVisible(view.zoom >= SheetView::kGridMinZoom);
					renderer.setTextsVisible(view.zoom >= SheetView::kTextMinZoom);
					for (const double ratio : { 1.0, 1.5 })
						for (int way = 0; way < 3; ++way)	// direct, cached, clipped
						{
							const QString where = QStringLiteral("theme %1, zoom %2, ratio %3, way %4").arg(int(kind)).arg(view.zoom).arg(ratio).arg(way);
							const QImage::Format format = way == 1 ? QImage::Format_RGB32 : QImage::Format_ARGB32_Premultiplied;
							setTextLayoutCacheEnabled(false);
							QImage drawn = device(ratio, format);
							StaticLayerCache drawCache;
							draw(drawn, renderer, view, way == 1 ? &drawCache : nullptr, way == 2 ? clip : QRect());
							setTextLayoutCacheEnabled(true);
							QImage laidOut = device(ratio, format);
							StaticLayerCache layoutCache;
							draw(laidOut, renderer, view, way == 1 ? &layoutCache : nullptr, way == 2 ? clip : QRect());
							TEST_ASSERT_M(laidOut == drawn, (where + QStringLiteral(": ") + difference(laidOut, drawn).text()).toStdString());
							++compared;
						}
				}
			}
		}
		setTextLayoutCacheEnabled(true);
		TEST_COMPARE(compared, 2 * 3 * 6 * 2 * 3);
	}

	// Prebuild (I-039): an image prepared for the next zoom and adopted by the view's cache gives exactly the pixels of
	// a direct paint there, without drawing again; it fits only the transform, size and ratio it was prepared for; the
	// glyph warm-up changes no output.
	TEST_FUNCTION(prebuiltPixelIdentical)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StaticLayerCacheTestHelpers;

		Project ladder;
		Diagnostic error;
		TEST_ASSERT(Bench::generateDocLadder(20, ladder, error));
		Project starDelta;
		TEST_ASSERT_M(loadProject(QStringLiteral(":/examples/stardelta-doc.csim"), starDelta, error), diagnosticLine(error).toStdString());
		const auto transformOf = [](const View& view) {
			QTransform transform;
			transform.scale(20 * view.zoom, 20 * view.zoom);
			transform.translate(-view.origin.x(), -view.origin.y());
			return transform;
		};
		// From one zoom to the next wheel notch in and out (fractional origins as a zoom about the mouse gives them), and
		// to a zoom without grid.
		const View from{ QPointF(10.37, 7.91), 0.8 };
		const View next[] = { { QPointF(13.0412, 10.1987), 0.8 * 1.2 }, { QPointF(6.9233, 4.8817), 0.8 / 1.2 }, { QPointF(-4, -4), 0.35 } };
		int compared = 0;
		for (const Project* project : { &ladder, &starDelta })
		{
			const Definition& root = *project->definition(project->root);
			const Id sheet = root.sheets().front().id();
			for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light })
				for (const double ratio : { 1.0, 1.5 })
					for (const View& view : next)
					{
						const QString where = QStringLiteral("theme %1, zoom %2, ratio %3").arg(int(kind)).arg(view.zoom).arg(ratio);
						SheetRenderer renderer(*project, root, sheet, Theme::get(kind));
						renderer.setGridVisible(from.zoom >= SheetView::kGridMinZoom);
						renderer.setTextsVisible(from.zoom >= SheetView::kTextMinZoom);
						StaticLayerCache shown;
						QImage before = device(ratio, QImage::Format_ARGB32_Premultiplied);
						draw(before, renderer, from, &shown);
						TEST_COMPARE(int(shown.renders()), 1);

						renderer.setGridVisible(view.zoom >= SheetView::kGridMinZoom);
						renderer.setTextsVisible(view.zoom >= SheetView::kTextMinZoom);
						QImage direct = device(ratio, QImage::Format_ARGB32_Premultiplied);
						draw(direct, renderer, view, nullptr);
						const QSize pixels = direct.size();
						for (int band = 0; band < 6; ++band)
							warmGlyphs(renderer, transformOf(view), pixels, ratio, band, 6);
						QImage warmed = device(ratio, QImage::Format_ARGB32_Premultiplied);
						draw(warmed, renderer, view, nullptr);
						TEST_ASSERT_M(warmed == direct, (where + QStringLiteral(" warmed: ") + difference(warmed, direct).text()).toStdString());

						StaticLayerCache prepared;
						TEST_ASSERT(!prepared.hasImage());
						prepared.prepare(renderer, transformOf(view), pixels, ratio);
						TEST_ASSERT(prepared.hasImage());
						TEST_COMPARE(int(prepared.renders()), 1);
						TEST_ASSERT(prepared.matches(renderer, transformOf(view), pixels, ratio));
						TEST_ASSERT(!prepared.matches(renderer, transformOf({ view.origin + QPointF(0.013, 0), view.zoom }), pixels, ratio));
						TEST_ASSERT(!prepared.matches(renderer, transformOf(view), pixels, ratio == 1 ? 1.5 : 1));
						TEST_ASSERT(!prepared.matches(renderer, transformOf(view), pixels + QSize(1, 0), ratio));
						shown.adopt(prepared);
						TEST_ASSERT(!prepared.hasImage());
						QImage adopted = device(ratio, QImage::Format_ARGB32_Premultiplied);
						draw(adopted, renderer, view, &shown);
						TEST_COMPARE(int(shown.renders()), 1);	// taken, not drawn again
						TEST_ASSERT_M(adopted == direct, (where + QStringLiteral(" adopted: ") + difference(adopted, direct).text()).toStdString());
						// A selection draws the dynamic layers as over an image of its own.
						renderer.setSelection({ root.sheets().front().instances().front().id() });
						QImage selected = device(ratio, QImage::Format_ARGB32_Premultiplied);
						draw(selected, renderer, view, &shown);
						QImage selectedDirect = device(ratio, QImage::Format_ARGB32_Premultiplied);
						draw(selectedDirect, renderer, view, nullptr);
						TEST_ASSERT(selected == selectedDirect);
						++compared;
					}
		}
		TEST_COMPARE(compared, 2 * 2 * 2 * 3);
	}
};

TEST_INSTANTIATE(TST_staticLayerCache);

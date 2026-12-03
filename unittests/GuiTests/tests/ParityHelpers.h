// @file ParityHelpers.h
// @brief GuiTests helpers of the web-app parity suite (T-058): opening an example unthreaded, signals and time,
// synthetic mouse input on the sheet view, the ribbon, and pixel probes of the drawn sheet in grid units.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest_Gui.h"
#include "KeyRouting.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <QPointer>
#include <QTabWidget>
#include <QToolButton>
#include <QWindow>
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ParityTestHelpers
{
	using namespace CircuitSimulator;

	// Shows the window and opens `path` unthreaded (sim.advance drives the time).
	inline bool open(MainWindow& window, const QString& path)
	{
		window.session().setThreaded(false);
		return ForeignInputGuardTestHelpers::showExposed(window) && window.openProject(path);
	}

	// The value of `notation` in the latest frame (invalid when there is none).
	inline QVariant signal(ProjectSession& session, const QString& notation)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", notation } });
		return result.ok ? result.data : QVariant();
	}

	inline bool flag(ProjectSession& session, const QString& notation)
	{
		return signal(session, notation).toBool();
	}

	// Simulation time forward by `seconds`; the queued frame reaches the view and the panels.
	inline bool advance(ProjectSession& session, double seconds)
	{
		const bool ok = session.run(QStringLiteral("sim.advance"), { { "seconds", seconds } }).ok;
		QCoreApplication::processEvents();
		return ok;
	}

	// A key as Qt routes it to the sheet view (KeyRouting.h); true when a window action took it.
	inline bool key(MainWindow& window, const QKeySequence& sequence)
	{
		return KeyRoutingTestHelpers::pressKey(window, window.sheetView(), sequence);
	}

	inline void mouse(SheetView& view, QEvent::Type type, const QPointF& at, Qt::MouseButton button, Qt::MouseButtons buttons,
					  Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QMouseEvent event(type, at, view.mapToGlobal(at), button, buttons, modifiers);
		QApplication::sendEvent(&view, &event);
	}

	inline void press(SheetView& view, const QPointF& at)
	{
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		QApplication::processEvents();
	}

	inline void release(SheetView& view, const QPointF& at)
	{
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
	}

	inline void click(SheetView& view, const QPointF& at, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton, modifiers);
		mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, modifiers);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, modifiers);
		QApplication::processEvents();
	}

	inline void clickGrid(SheetView& view, const QPointF& grid, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		click(view, view.toViewport(grid), modifiers);
	}

	// A click on the first instance of the part named by `notation` (S1, K1 = the coil); false when it is not drawn.
	inline bool clickPart(SheetView& view, const QString& notation, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		const std::optional<QPointF> at = view.viewportPosition(notation);
		if (!at)
			return false;
		click(view, *at, modifiers);
		return true;
	}

	inline bool clickInstance(SheetView& view, Id instance, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		const std::optional<QPointF> at = view.viewportPosition(instance);
		if (!at)
			return false;
		click(view, *at, modifiers);
		return true;
	}

	// Makes the ribbon tab with object name `tab` current, through its tab bar.
	// I-056: waits up to `timeoutMs` for the tab to be shown and enabled (a contextual tab appears after a deferred
	// refresh, later under load) and for the click on it to make it current.
	inline bool selectRibbonTab(const QString& tab, int timeoutMs = 5000)
	{
		return UnitTest::Gui::waitFor([&tab]() {
			QApplication::processEvents();
			QWidget* page = UnitTest::Gui::find<QWidget>(tab);
			QWidget* parent = page ? page->parentWidget() : nullptr;
			while (parent && !qobject_cast<QTabWidget*>(parent))
				parent = parent->parentWidget();
			QTabWidget* tabs = qobject_cast<QTabWidget*>(parent);
			const int index = tabs ? tabs->indexOf(page) : -1;
			return index >= 0 && tabs->isTabVisible(index) && tabs->isTabEnabled(index)
				&& UnitTest::Gui::selectTab(tabs, tabs->tabText(index));
		}, timeoutMs);
	}

	// I-056: clicks the ribbon button with object name `objectName` once it is visible, enabled and its window exposed,
	// waiting up to `timeoutMs` (the enablement follows the session's signals, later under load). False when it never
	// becomes clickable: a button the user could not click is not clicked.
	inline bool clickRibbonButton(const QString& objectName, int timeoutMs = 5000)
	{
		QPointer<QToolButton> button;
		const bool ready = UnitTest::Gui::waitFor([&button, &objectName]() {
			QApplication::processEvents();
			button = UnitTest::Gui::find<QToolButton>(objectName);
			const QWindow* handle = button ? button->window()->windowHandle() : nullptr;
			return button && button->isVisible() && button->isEnabled() && handle && handle->isExposed();
		}, timeoutMs);
		return ready && button && UnitTest::Gui::click(button);
	}

	inline const Definition* rootBlock(MainWindow& window)
	{
		const Project& project = window.session().context().project;
		return project.definition(project.root);
	}

	// The instance at a grid point of the root block's sheets (0 = none).
	inline Id instanceAt(MainWindow& window, const QPoint& position)
	{
		if (const Definition* block = rootBlock(window))
			for (const Sheet& sheet : block->sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.position == position)
						return instance.id();
		return 0;
	}

	inline const Instance* partOf(MainWindow& window, Id id)
	{
		const Definition* block = rootBlock(window);
		return block ? block->instance(id) : nullptr;
	}

	// The tag of the instance's device; empty when it has none.
	inline QString tagOf(MainWindow& window, Id id)
	{
		const Definition* block = rootBlock(window);
		const Instance* found = block ? block->instance(id) : nullptr;
		const Device* device = found ? block->device(found->device()) : nullptr;
		return device ? device->tag : QString();
	}

	// The box of an instance on the sheet (grid units).
	inline QRectF boxOf(MainWindow& window, Id id)
	{
		const Instance* found = partOf(window, id);
		return found ? instanceBounds(window.session().context().project, *found) : QRectF();
	}

	// Pixel probes. The view is drawn without its keyboard cursor (no focus); grid units map to device pixels.

	// Shows `area` (grid units) in the whole view.
	inline void showArea(SheetView& view, const QRectF& area)
	{
		const double zoom = std::min(view.width() / (area.width() * SheetView::kPixelsPerGrid),
									 view.height() / (area.height() * SheetView::kPixelsPerGrid));
		view.setZoom(zoom, QPointF());
		view.setOrigin(area.topLeft());
		QApplication::processEvents();
	}

	inline QImage shot(SheetView& view)
	{
		view.clearFocus();
		QApplication::processEvents();
		return view.grab().toImage();
	}

	inline QPoint devicePixel(const SheetView& view, const QImage& image, const QPointF& grid)
	{
		const QPointF at = view.toViewport(grid) * image.devicePixelRatio();
		return QPoint(int(std::floor(at.x())), int(std::floor(at.y())));
	}

	inline QRect deviceRect(const SheetView& view, const QImage& image, const QRectF& grid)
	{
		return QRect(devicePixel(view, image, grid.topLeft()), devicePixel(view, image, grid.bottomRight())).normalized().intersected(image.rect());
	}

	// Sum of the channel differences.
	inline int distance(const QColor& a, const QColor& b)
	{
		return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue());
	}

	// `over` drawn with opacity `alpha` on `under` (source over).
	inline QColor blend(const QColor& under, const QColor& over, double alpha)
	{
		return QColor(int(std::lround(over.red() * alpha + under.red() * (1 - alpha))), int(std::lround(over.green() * alpha + under.green() * (1 - alpha))),
					  int(std::lround(over.blue() * alpha + under.blue() * (1 - alpha))));
	}

	// The smallest distance to `colour` of the pixels within `radius` of the grid point.
	inline int nearest(const SheetView& view, const QImage& image, const QPointF& grid, const QColor& colour, int radius = 1)
	{
		const QPoint centre = devicePixel(view, image, grid);
		int best = 3 * 255;
		for (int dy = -radius; dy <= radius; ++dy)
			for (int dx = -radius; dx <= radius; ++dx)
			{
				const QPoint p = centre + QPoint(dx, dy);
				if (image.rect().contains(p))
					best = std::min(best, distance(image.pixelColor(p), colour));
			}
		return best;
	}

	// Pixels within `tolerance` of `colour` inside `grid` (grid units).
	inline int count(const SheetView& view, const QImage& image, const QRectF& grid, const QColor& colour, int tolerance = 12)
	{
		const QRect area = deviceRect(view, image, grid);
		int found = 0;
		for (int y = area.top(); y <= area.bottom(); ++y)
			for (int x = area.left(); x <= area.right(); ++x)
				if (distance(image.pixelColor(x, y), colour) <= tolerance)
					++found;
		return found;
	}

	// The pixels within `tolerance` of `colour` inside `grid`, as a mask image (to compare two drawings of a glyph).
	inline QImage mask(const SheetView& view, const QImage& image, const QRectF& grid, const QColor& colour, int tolerance = 40)
	{
		const QRect area = deviceRect(view, image, grid);
		QImage out(area.size(), QImage::Format_Mono);
		out.fill(0);
		for (int y = area.top(); y <= area.bottom(); ++y)
			for (int x = area.left(); x <= area.right(); ++x)
				if (distance(image.pixelColor(x, y), colour) <= tolerance)
					out.setPixel(x - area.left(), y - area.top(), 1);
		return out;
	}

	inline const Theme& themeOf(const SheetView& view)
	{
		return Theme::get(view.theme());
	}
}

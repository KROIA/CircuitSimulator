// @file TST_docAnimations.h
// @brief The short looping videos of the documentation site (T-151; the docs repo's SHOTLIST.md lists them). Opt-in
// like TST_docScreenshots: only when the environment variable CS_DOC_SCREENSHOTS names an output folder; otherwise
// every test passes at once. Each test plays one scene in a fresh MainWindow (English UI, light theme, the temporary
// settings folder of GuiTests/main.cpp) with synthetic input inside a ForeignInputGuard and records it: a Recorder
// grabs the cropped part of the window (QWidget::grab(), popups painted on at their places, the device pixel ratio
// taken out) once per frame at a fixed 12 frames per second and writes <folder>/anim/<scene>/frame_NNNN.png, plus
// poster.png (the frame the page shows before the video plays). A mouse pointer, a ripple per click and a caption of
// the key pressed are painted onto the grabbed images, never onto the widgets. Mouse moves are spread over several
// frames; a simulation advances by one frame's time per frame on the simulation clock (sim.advance), never by the
// wall clock. Menus are popped up (non-blocking), grabbed and closed; no dialog is opened; nothing is left open.
// The docs repo's tools/make_videos.py turns the frame folders into the MP4/WebM files.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
// The helpers of TST_docScreenshots (tests.h includes it before this file) and of the suites it uses.
#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QImage>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QTabBar>
#include <QToolButton>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <set>

namespace DocAnimationTestHelpers
{
	using namespace CircuitSimulator;
	using namespace DocScreenshotTestHelpers;

	constexpr int kFps = 12;
	const QSize kAnimWindowSize(1180, 760);

	// Records one scene: frames of the crop `crop` (window coordinates) of `base` with the pointer, click ripples and a
	// key caption painted on.
	class Recorder
	{
	public:
		Recorder(QWidget& base, const QString& scene, const QRect& crop)
			: m_base(base)
			, m_folder(QDir(outputFolder()).filePath(QStringLiteral("anim/") + scene))
		{
			QDir(m_folder).removeRecursively();
			m_ok = QDir().mkpath(m_folder);
			setCrop(crop);
			m_pointer = QPointF(m_crop.center());
		}
		Recorder(const Recorder&) = delete;
		Recorder& operator=(const Recorder&) = delete;

		// The crop inside the window, with an even width and height (H.264 with 4:2:0 needs them).
		void setCrop(const QRect& crop)
		{
			QRect inside = crop.intersected(m_base.rect());
			inside.setWidth(inside.width() & ~1);
			inside.setHeight(inside.height() & ~1);
			m_crop = inside;
		}
		const QRect& crop() const { return m_crop; }

		// True while every frame so far was written.
		bool ok() const { return m_ok && m_written == m_count && !m_crop.isEmpty(); }
		int frameCount() const { return m_count; }
		QString folder() const { return m_folder; }

		QPoint pointer() const { return m_pointer.toPoint(); }
		void setPointer(const QPoint& at) { m_pointer = QPointF(at); }
		void setPointerVisible(bool visible) { m_pointerVisible = visible; }
		// A held mouse button: a ring around the pointer.
		void setPressed(bool pressed) { m_pressed = pressed; }
		// Top-level popups (a menu) painted at their places.
		void setPopups(const std::vector<QWidget*>& popups) { m_popups = popups; }
		// A ripple at the pointer over the next frames (a click).
		void ripple() { m_ripples.push_back({ m_pointer, 0 }); }
		// A caption (the key pressed) in the bottom-left corner for `frames` frames.
		void caption(const QString& text, int frames)
		{
			m_caption = text;
			m_captionLeft = frames;
		}

		// `count` frames of the current state: grabbed once, the overlay painted per frame.
		void frames(int count = 1)
		{
			settle(3);
			const QImage grabbed = grab();
			for (int k = 0; k < count; ++k)
				write(overlaid(grabbed));
		}

		// Moves the pointer to `to` over `count` frames (eased); `step` is called with each new position before its
		// frame is grabbed (to send the mouse move, advance the simulation, ...).
		void moveTo(const QPoint& to, int count, const std::function<void(const QPoint&)>& step = {})
		{
			const QPointF from = m_pointer;
			for (int k = 1; k <= count; ++k)
			{
				const double t = double(k) / double(count);
				const double eased = t * t * (3.0 - 2.0 * t);
				m_pointer = from + (QPointF(to) - from) * eased;
				if (step)
					step(m_pointer.toPoint());
				frames(1);
			}
		}

		// The last frame written is the poster (poster.png).
		bool markPoster() const
		{
			return !m_last.isNull() && m_last.save(QDir(m_folder).filePath(QStringLiteral("poster.png")), "PNG");
		}

	private:
		struct Ripple
		{
			QPointF at;
			int age = 0;
		};
		static constexpr int kRippleFrames = 7;

		QImage grab() const
		{
			QPixmap pixmap = m_base.grab(m_crop);
			{
				QPainter painter(&pixmap);
				for (QWidget* popup : m_popups)
					if (popup && popup->isVisible())
						painter.drawPixmap(m_base.mapFromGlobal(popup->mapToGlobal(QPoint(0, 0))) - m_crop.topLeft(), popup->grab());
			}
			QImage image = logicalImage(pixmap);
			if (image.size() != m_crop.size())	// a fractional device pixel ratio may round the size by one
				image = image.scaled(m_crop.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
			return image;
		}

		static void paintPointer(QPainter& painter, const QPointF& at, bool pressed)
		{
			painter.save();
			painter.translate(at);
			if (pressed)
			{
				painter.setPen(QPen(QColor(255, 143, 0, 230), 2.5));
				painter.setBrush(QColor(255, 179, 0, 70));
				painter.drawEllipse(QPointF(0, 0), 11, 11);
			}
			QPainterPath arrow;
			arrow.moveTo(0, 0);
			arrow.lineTo(0, 18);
			arrow.lineTo(4.6, 13.8);
			arrow.lineTo(7.6, 20.6);
			arrow.lineTo(10.6, 19.3);
			arrow.lineTo(7.6, 12.6);
			arrow.lineTo(13.2, 12.6);
			arrow.closeSubpath();
			painter.setPen(QPen(QColor(0, 0, 0, 60), 4.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));	// soft shadow
			painter.setBrush(Qt::NoBrush);
			painter.drawPath(arrow.translated(1.2, 1.2));
			painter.setPen(QPen(Qt::black, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			painter.setBrush(Qt::white);
			painter.drawPath(arrow);
			painter.restore();
		}

		QImage overlaid(const QImage& grabbed)
		{
			QImage image = grabbed.copy();
			QPainter painter(&image);
			painter.setRenderHint(QPainter::Antialiasing);
			const QPointF origin(m_crop.topLeft());
			for (Ripple& ripple : m_ripples)
			{
				const double phase = double(ripple.age) / double(kRippleFrames);
				const int alpha = int(std::lround(230.0 * (1.0 - phase)));
				painter.setPen(QPen(QColor(255, 143, 0, alpha), 3.0));
				painter.setBrush(QColor(255, 179, 0, alpha / 4));
				painter.drawEllipse(ripple.at - origin, 6.0 + 22.0 * phase, 6.0 + 22.0 * phase);
				++ripple.age;
			}
			m_ripples.erase(std::remove_if(m_ripples.begin(), m_ripples.end(), [](const Ripple& ripple) { return ripple.age >= kRippleFrames; }),
							m_ripples.end());
			if (m_pointerVisible)
				paintPointer(painter, m_pointer - origin, m_pressed);
			if (m_captionLeft > 0 && !m_caption.isEmpty())
			{
				QFont font = QApplication::font();
				font.setPixelSize(17);
				font.setBold(true);
				painter.setFont(font);
				const QRect text = painter.fontMetrics().boundingRect(m_caption);
				const QRectF box(12, image.height() - text.height() - 32, text.width() + 28, text.height() + 16);
				painter.setPen(Qt::NoPen);
				painter.setBrush(QColor(33, 33, 33, 215));
				painter.drawRoundedRect(box, 7, 7);
				painter.setPen(Qt::white);
				painter.drawText(box, Qt::AlignCenter, m_caption);
				--m_captionLeft;
			}
			painter.end();
			return image;
		}

		void write(const QImage& image)
		{
			m_last = image;
			const QString name = QStringLiteral("frame_%1.png").arg(m_count, 4, 10, QLatin1Char('0'));
			++m_count;
			if (image.save(QDir(m_folder).filePath(name), "PNG"))
				++m_written;
		}

		QWidget& m_base;
		QString m_folder;
		QRect m_crop;
		bool m_ok = false;
		int m_count = 0;
		int m_written = 0;
		QImage m_last;
		QPointF m_pointer;
		bool m_pointerVisible = true;
		bool m_pressed = false;
		std::vector<QWidget*> m_popups;
		std::vector<Ripple> m_ripples;
		QString m_caption;
		int m_captionLeft = 0;
	};

	// `widget`'s rectangle in `window` coordinates.
	inline QRect rectIn(QWidget& window, QWidget& widget)
	{
		return QRect(widget.mapTo(&window, QPoint(0, 0)), widget.size());
	}

	inline QPoint centreIn(QWidget& window, QWidget& widget)
	{
		return widget.mapTo(&window, widget.rect().center());
	}

	// A grid point of `view` in `window` coordinates.
	inline QPoint gridIn(QWidget& window, SheetView& view, const QPointF& grid)
	{
		return view.mapTo(&window, view.toViewport(grid).toPoint());
	}

	// The part of `view` that shows the grid area `area`, in window coordinates.
	inline QRect gridCrop(QWidget& window, SheetView& view, const QRectF& area)
	{
		const QRect inView = QRectF(view.toViewport(area.topLeft()), view.toViewport(area.bottomRight())).toAlignedRect().intersected(view.rect());
		return inView.translated(view.mapTo(&window, QPoint(0, 0)));
	}

	inline void sendMouse(QWidget& target, QEvent::Type type, const QPointF& at, Qt::MouseButton button, Qt::MouseButtons buttons,
						  Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QMouseEvent event(type, at, target.mapToGlobal(at), button, buttons, modifiers);
		QApplication::sendEvent(&target, &event);
	}

	// A step function for Recorder::moveTo: the pointer's move sent to `view` (with `buttons` and `modifiers` held)
	// while it is over it.
	inline std::function<void(const QPoint&)> movesOn(QWidget& window, QWidget& view, Qt::MouseButtons buttons = Qt::NoButton,
													  Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		return [&window, &view, buttons, modifiers](const QPoint& at) {
			const QPoint local = view.mapFrom(&window, at);
			if (view.rect().contains(local))
				sendMouse(view, QEvent::MouseMove, QPointF(local), Qt::NoButton, buttons, modifiers);
		};
	}

	// A left click at the pointer on `target` (in its own coordinates from the window point), with a ripple.
	inline void clickAt(Recorder& recorder, QWidget& window, QWidget& target, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		const QPointF local(target.mapFrom(&window, recorder.pointer()));
		sendMouse(target, QEvent::MouseMove, local, Qt::NoButton, Qt::NoButton, modifiers);
		sendMouse(target, QEvent::MouseButtonPress, local, Qt::LeftButton, Qt::LeftButton, modifiers);
		sendMouse(target, QEvent::MouseButtonRelease, local, Qt::LeftButton, Qt::NoButton, modifiers);
		QApplication::processEvents();
		recorder.ripple();
	}

	// Presses at the pointer, drags to `to` over `count` frames with `modifiers` held, releases (a ripple at the press).
	inline void dragTo(Recorder& recorder, QWidget& window, QWidget& view, const QPoint& to, int count, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		const QPointF from(view.mapFrom(&window, recorder.pointer()));
		sendMouse(view, QEvent::MouseMove, from, Qt::NoButton, Qt::NoButton, modifiers);
		sendMouse(view, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, modifiers);
		QApplication::processEvents();
		recorder.ripple();
		recorder.setPressed(true);
		recorder.frames(2);
		recorder.moveTo(to, count, movesOn(window, view, Qt::LeftButton, modifiers));
		sendMouse(view, QEvent::MouseButtonRelease, QPointF(view.mapFrom(&window, to)), Qt::LeftButton, Qt::NoButton, modifiers);
		QApplication::processEvents();
		recorder.setPressed(false);
	}

	// Pops `menu` up at the pointer (+4, +4), or with its top-right corner at `topRight` (window coordinates) when
	// given, moves to its action `name`, highlights it, closes the menu and triggers the action unless `trigger` is
	// false (the caller runs the command itself). False when the action is not in the menu or disabled.
	inline bool chooseFromMenu(Recorder& recorder, QWidget& window, QMenu& menu, const QString& name, bool trigger = true,
							   const std::optional<QPoint>& topRight = std::nullopt)
	{
		QAction* chosen = nullptr;
		for (QAction* action : menu.actions())
			if (action->objectName() == name)
				chosen = action;
		if (!chosen || !chosen->isEnabled())
			return false;
		const QPoint corner = topRight ? *topRight - QPoint(menu.sizeHint().width(), 0) : recorder.pointer() + QPoint(4, 4);
		menu.popup(window.mapToGlobal(corner));
		settle(10);
		recorder.setPopups({ &menu });
		recorder.frames(5);
		const QRect item = menu.actionGeometry(chosen);
		const QPoint target = window.mapFromGlobal(menu.mapToGlobal(QPoint(item.left() + 40, item.center().y())));
		recorder.moveTo(target, 9, [&menu, chosen](const QPoint&) { menu.setActiveAction(chosen); });
		recorder.ripple();
		recorder.frames(3);
		menu.close();
		settle();
		recorder.setPopups({});
		if (trigger)
			chosen->trigger();
		settle();
		return true;
	}

	// A frame per simulation step: `count` frames, each 1/kFps seconds of simulation time.
	inline bool simFrames(MainWindow& window, Recorder& recorder, int count)
	{
		bool ok = true;
		for (int k = 0; k < count; ++k)
		{
			ok = window.session().run(QStringLiteral("sim.advance"), { { "seconds", 1.0 / kFps } }).ok && ok;
			recorder.frames(1);
		}
		return ok;
	}

	// The simulation advanced by one frame's time (a step function for moves while simulating).
	inline std::function<void(const QPoint&)> simulating(MainWindow& window)
	{
		return [&window](const QPoint&) { window.session().run(QStringLiteral("sim.advance"), { { "seconds", 1.0 / kFps } }); };
	}

	// Holds the mouse button at the pointer on `view` for `count` simulation frames (a pushbutton), then releases it.
	inline bool holdOn(MainWindow& window, Recorder& recorder, SheetView& view, int count)
	{
		const QPointF local(view.mapFrom(&window, recorder.pointer()));
		sendMouse(view, QEvent::MouseMove, local, Qt::NoButton, Qt::NoButton);
		sendMouse(view, QEvent::MouseButtonPress, local, Qt::LeftButton, Qt::LeftButton);
		QApplication::processEvents();
		recorder.ripple();
		recorder.setPressed(true);
		const bool ok = simFrames(window, recorder, count);
		sendMouse(view, QEvent::MouseButtonRelease, local, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
		recorder.setPressed(false);
		return ok;
	}

	// The window tidied for recording (as for a still), the pointer kept out of the hover marks.
	inline void prepare(MainWindow& window)
	{
		tidyWindow(window);
	}

	// The largest y of a wire point on the first sheet of `block` (the bottom rail of a ladder).
	inline double lowestWire(const Definition& block)
	{
		double lowest = -1e9;
		for (const Wire& wire : block.sheets().front().wires())
			for (const QPoint& point : wire.points)
				lowest = std::max(lowest, double(point.y()));
		return lowest;
	}
}

class TST_docAnimations : public UnitTest::Test
{
	TEST_CLASS(TST_docAnimations)
public:
	TST_docAnimations()
		: Test("TST_docAnimations")
	{
		ADD_TEST(TST_docAnimations::place);
		ADD_TEST(TST_docAnimations::wire);
		ADD_TEST(TST_docAnimations::bind);
		ADD_TEST(TST_docAnimations::simulate);
		ADD_TEST(TST_docAnimations::stardelta);
		ADD_TEST(TST_docAnimations::scope);
		ADD_TEST(TST_docAnimations::blocks);
		ADD_TEST(TST_docAnimations::labels);
		ADD_TEST(TST_docAnimations::symbol);
		ADD_TEST(TST_docAnimations::logic);
	}

private:
// Every test starts with this: without the output folder it passes at once (the suite is opt-in).
#define DOC_ANIM_START                                                         \
	TEST_START;                                                                \
	if (DocScreenshotTestHelpers::outputFolder().isEmpty())                    \
	{                                                                          \
		TEST_MESSAGE("CS_DOC_SCREENSHOTS not set: no animation");              \
		TEST_ASSERT(true);                                                     \
		return;                                                                \
	}                                                                          \
	using namespace DocAnimationTestHelpers;                                   \
	ForeignInputGuardTestHelpers::ForeignInputGuard guard;                     \
	Scene scene

#define DOC_ANIM_END(recorder)                                                                                         \
	TEST_ASSERT(recorder.markPoster());                                                                                \
	TEST_ASSERT_M(recorder.ok(), "every frame written");                                                               \
	TEST_MESSAGE(QStringLiteral("%1 frames of %2 x %3").arg(recorder.frameCount()).arg(recorder.crop().width()).arg(recorder.crop().height()).toStdString())

	// place: two parts from the Component Browser: the filter typed, a tile clicked, the ghost moved onto the sheet,
	// turned with R, placed with a click; then the lamp; Esc.
	TEST_FUNCTION(place)
	{
		DOC_ANIM_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kAnimWindowSize));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView& view = window.sheetView();
		showArea(view, QRectF(24, 14, 22, 15));
		QLineEdit* filter = UnitTest::Gui::find<QLineEdit>(QStringLiteral("componentBrowser.filter"));
		QDockWidget* library = dock(window, QStringLiteral("library"));
		TEST_ASSERT(filter && library);
		if (!filter || !library)
			return;
		prepare(window);
		const QRect browser = rectIn(window, *library);
		const QRect sheet = rectIn(window, view);
		Recorder recorder(window, QStringLiteral("place"), QRect(browser.topLeft(), QPoint(std::min(sheet.right(), browser.right() + 640), sheet.bottom())));
		const QPoint rest = gridIn(window, view, QPointF(35, 26));
		recorder.setPointer(rest);
		recorder.frames(4);

		struct Step
		{
			QString search;
			QString definition;
			QPointF at;
			bool turn;
		};
		for (const Step& step : { Step{ QStringLiteral("push"), ComponentBrowserTestHelpers::kPushbuttonNo, QPointF(29, 20), true },
								  Step{ QStringLiteral("lamp"), ComponentBrowserTestHelpers::kLamp, QPointF(36, 20), false } })
		{
			// The filter: clicked, the search typed one letter per two frames.
			recorder.moveTo(centreIn(window, *filter), 9);
			clickAt(recorder, window, *filter);
			filter->clear();
			recorder.frames(2);
			for (const QChar letter : step.search)
			{
				UnitTest::Gui::type(filter, QString(letter));
				recorder.frames(2);
			}
			settle(5);
			QToolButton* tile = window.componentBrowser().tile(step.definition);
			TEST_ASSERT(tile != nullptr);
			if (!tile)
				return;
			recorder.frames(2);
			recorder.moveTo(centreIn(window, *tile), 8);
			clickAt(recorder, window, *tile);
			TEST_ASSERT(dynamic_cast<PlaceTool*>(&view.tool()) != nullptr);
			recorder.frames(3);
			// Onto the sheet: the ghost follows.
			recorder.moveTo(gridIn(window, view, step.at + QPointF(0.3, 0.2)), 12, movesOn(window, view));
			recorder.frames(2);
			if (step.turn)
			{
				TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));
				recorder.caption(QStringLiteral("R"), 14);
				recorder.frames(8);
			}
			clickAt(recorder, window, view);
			recorder.frames(6);
		}
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		recorder.caption(QStringLiteral("Esc"), 12);
		recorder.frames(4);
		filter->clear();
		window.session().setSelection({});
		recorder.moveTo(rest, 8, movesOn(window, view));
		recorder.frames(12);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		DOC_ANIM_END(recorder);
	}

	// wire: W, then pin to pin: L+ to S1 (the corner turned with /), S2 to Q1, the lamp contact to the lamp; Esc.
	TEST_FUNCTION(wire)
	{
		DOC_ANIM_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kAnimWindowSize));
		FirstCircuit c;
		TEST_ASSERT(firstCircuit(window, c, false, false));
		TEST_ASSERT(showPanels(window, {}));
		SheetView& view = window.sheetView();
		const Definition* root = rootBlock(window);
		TEST_ASSERT(root != nullptr);
		if (!root)
			return;
		const QRectF area = boundsOf(window, *root, { c.g1, c.s1, c.s2, c.q1, c.holding, c.lampContact, c.p1 }).adjusted(-4, -4, 5, 3);
		showArea(view, area);
		prepare(window);
		Recorder recorder(window, QStringLiteral("wire"), gridCrop(window, view, area));
		recorder.setPointer(gridIn(window, view, QPointF(40, 36)));
		recorder.frames(6);
		QAction* wireTool = window.actionHub().action(QStringLiteral("tool.wire"));
		TEST_ASSERT(wireTool && UnitTest::Gui::triggerAction(wireTool));
		recorder.caption(QStringLiteral("W"), 14);
		recorder.frames(6);

		const std::vector<std::vector<QPoint>> chains{
			{ pin(window, c.g1, QStringLiteral("L+")), pin(window, c.s1, QStringLiteral("1")) },
			{ pin(window, c.s2, QStringLiteral("2")), pin(window, c.q1, QStringLiteral("A1")) },
			{ pin(window, c.lampContact, QStringLiteral("2")), pin(window, c.p1, QStringLiteral("X1")) },
		};
		const int before = int(root->sheets().front().wires().size());
		for (std::size_t n = 0; n < chains.size(); ++n)
		{
			bool first = true;
			for (const QPoint& point : chains[n])
			{
				recorder.moveTo(gridIn(window, view, QPointF(point)), first ? 9 : 11, movesOn(window, view));
				if (!first && n == 0)
				{
					// L+ to S1: the corner put on the other side with / (up first, then across), as the tutorial says.
					recorder.frames(4);
					TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Slash));
					recorder.caption(QStringLiteral("/"), 14);
					recorder.frames(8);
				}
				clickAt(recorder, window, view);
				recorder.frames(first ? 3 : 6);
				first = false;
			}
		}
		const Definition* after = rootBlock(window);
		TEST_ASSERT(after && int(after->sheets().front().wires().size()) > before);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		recorder.caption(QStringLiteral("Esc"), 12);
		recorder.moveTo(gridIn(window, view, QPointF(40, 36)), 8, movesOn(window, view));
		recorder.frames(14);
		DOC_ANIM_END(recorder);
	}

	// bind: Q1 clicked, B, Shift+click on the holding contact, a click on the lamp contact; the mirror below Q1 lists
	// both and is dragged down below the bottom rail, linked to the coil by a dashed line (T-152).
	TEST_FUNCTION(bind)
	{
		DOC_ANIM_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kAnimWindowSize));
		FirstCircuit c;
		TEST_ASSERT(firstCircuit(window, c, true, false));
		TEST_ASSERT(showPanels(window, {}));
		SheetView& view = window.sheetView();
		const Definition* root = rootBlock(window);
		TEST_ASSERT(root != nullptr);
		if (!root)
			return;
		// Room below the bottom rail for the moved mirror.
		QRectF area = boundsOf(window, *root, { c.g1, c.s1, c.s2, c.q1, c.holding, c.lampContact, c.p1 }).adjusted(-2, -4, 3, 7);
		area.setBottom(std::max(area.bottom(), lowestWire(*root) + 4.5));
		showArea(view, area);
		prepare(window);
		Recorder recorder(window, QStringLiteral("bind"), gridCrop(window, view, area));
		recorder.setPointer(gridIn(window, view, QPointF(40, 36)));
		recorder.frames(6);

		const auto onInstance = [&](Id instance) { return view.mapTo(&window, view.viewportPosition(instance).value_or(QPointF()).toPoint()); };
		recorder.moveTo(onInstance(c.q1), 12, movesOn(window, view));
		clickAt(recorder, window, view);
		recorder.frames(6);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ c.q1 });
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::Key_B)));
		TEST_ASSERT(dynamic_cast<BindTool*>(&view.tool()) != nullptr);
		recorder.caption(QStringLiteral("B"), 14);
		recorder.frames(8);
		recorder.moveTo(onInstance(c.holding), 12, movesOn(window, view));
		recorder.caption(QStringLiteral("Shift + click"), 18);
		recorder.frames(3);
		clickAt(recorder, window, view, Qt::ShiftModifier);
		recorder.frames(10);
		recorder.moveTo(onInstance(c.lampContact), 12, movesOn(window, view));
		recorder.caption(QStringLiteral("Click"), 12);
		recorder.frames(3);
		clickAt(recorder, window, view);
		recorder.frames(8);
		TEST_ASSERT(dynamic_cast<SelectTool*>(&view.tool()) != nullptr);
		TEST_ASSERT_M(BindToolTestHelpers::deviceOf(window, c.holding) == BindToolTestHelpers::deviceOf(window, c.q1), "the holding contact is bound");
		TEST_ASSERT_M(BindToolTestHelpers::deviceOf(window, c.lampContact) == BindToolTestHelpers::deviceOf(window, c.q1), "the lamp contact is bound");
		// The mirror below Q1 lists both; it sits on the coil's lead to the bottom rail.
		recorder.moveTo(gridIn(window, view, QPointF(40, 36)), 8, movesOn(window, view));
		recorder.frames(8);

		// T-152: the mirror dragged down below the bottom rail (the lowest wire): a press on it selects Q1, the drag moves
		// only the mirror, a dashed line links it to the coil.
		const std::optional<InstanceLabel> mirror = LabelDragTestHelpers::labelOf(window, c.q1, QStringLiteral("xref"));
		TEST_ASSERT(mirror && mirror->kind == InstanceLabel::Kind::ContactMirror);
		if (!mirror)
			return;
		const Definition* bound = rootBlock(window);
		TEST_ASSERT(bound != nullptr);
		if (!bound)
			return;
		const double rail = lowestWire(*bound);
		const double down = std::ceil((rail + 0.75 - mirror->box.top()) * 4) / 4;	// the label snaps in 0.25 grid steps
		recorder.moveTo(gridIn(window, view, mirror->box.center()), 10, movesOn(window, view));
		recorder.caption(QStringLiteral("Drag"), 22);
		recorder.frames(3);
		dragTo(recorder, window, view, gridIn(window, view, mirror->box.center() + QPointF(0, down)), 14);
		recorder.frames(4);
		const std::optional<InstanceLabel> moved = LabelDragTestHelpers::labelOf(window, c.q1, QStringLiteral("xref"));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ c.q1 });
		TEST_ASSERT_M(moved && moved->box.top() > rail, "the mirror ends below the bottom rail");
		if (moved)
			TEST_MESSAGE(QStringLiteral("mirror top %1, rail %2").arg(moved->box.top()).arg(rail).toStdString());
		recorder.moveTo(recorder.pointer() + QPoint(70, -10), 8, movesOn(window, view));
		recorder.frames(18);
		window.session().setSelection({});
		recorder.frames(14);
		DOC_ANIM_END(recorder);
	}

	// simulate: the latch: Start, S2 held, K1 holds itself, the lamp lights after T1's delay, S1 stops it, Stop.
	TEST_FUNCTION(simulate)
	{
		DOC_ANIM_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kAnimWindowSize));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(showPanels(window, {}));
		SheetView& view = window.sheetView();
		fitView(view);
		prepare(window);
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.simulation")));
		QToolButton* start = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.sim.start"));
		QToolButton* stop = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.sim.stop"));
		const Id s1 = anyTagged(window, QStringLiteral("S1"));
		const Id s2 = anyTagged(window, QStringLiteral("S2"));
		TEST_ASSERT(start && stop && s1 && s2);
		if (!start || !stop || !s1 || !s2)
			return;
		Recorder recorder(window, QStringLiteral("simulate"), window.rect());
		recorder.setPointer(gridIn(window, view, QPointF(16, 22)));
		recorder.frames(6);
		recorder.moveTo(centreIn(window, *start), 12);
		recorder.ripple();
		TEST_ASSERT(UnitTest::Gui::click(start));
		TEST_ASSERT(M4TestHelpers::waitUntil([&window]() { return window.session().context().simulating(); }));
		view.setFlowVisible(true);
		recorder.frames(1);
		TEST_ASSERT(simFrames(window, recorder, 5));
		const auto onInstance = [&](Id instance) { return view.mapTo(&window, view.viewportPosition(instance).value_or(QPointF()).toPoint()); };
		recorder.moveTo(onInstance(s2), 12, simulating(window));
		TEST_ASSERT(holdOn(window, recorder, view, 5));
		TEST_ASSERT(simFrames(window, recorder, 6));
		TEST_ASSERT_M(flag(window, QStringLiteral("K1.on")), "K1 holds itself");
		recorder.moveTo(onInstance(s2) + QPoint(60, 50), 8, simulating(window));
		TEST_ASSERT(simFrames(window, recorder, 30));
		TEST_ASSERT_M(flag(window, QStringLiteral("H1.on")), "the lamp lights after the delay");
		TEST_ASSERT(simFrames(window, recorder, 10));
		recorder.moveTo(onInstance(s1), 10, simulating(window));
		TEST_ASSERT(holdOn(window, recorder, view, 4));
		TEST_ASSERT(simFrames(window, recorder, 8));
		TEST_ASSERT_M(!flag(window, QStringLiteral("K1.on")), "S1 stops it");
		recorder.moveTo(centreIn(window, *stop), 12, simulating(window));
		recorder.ripple();
		TEST_ASSERT(UnitTest::Gui::click(stop));
		TEST_ASSERT(M4TestHelpers::waitUntil([&window]() { return !window.session().context().simulating(); }));
		recorder.frames(1);
		recorder.moveTo(gridIn(window, view, QPointF(16, 22)), 8);
		recorder.frames(8);
		DOC_ANIM_END(recorder);
		if (window.session().context().simulating())
			window.session().run(QStringLiteral("sim.stop"));
	}

	// stardelta: running: S1 held, star (K2), T1 runs, delta (K3); S0 stops the motor.
	TEST_FUNCTION(stardelta)
	{
		DOC_ANIM_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, QSize(kAnimWindowSize.width(), 900)));	// taller: the drawing is nearly square
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("stardelta")));
		TEST_ASSERT(showPanels(window, {}));
		SheetView& view = window.sheetView();
		const Definition* root = rootBlock(window);
		const Sheet* sheet = root ? root->sheet(view.sheet()) : nullptr;
		TEST_ASSERT(sheet != nullptr);
		if (!sheet)
			return;
		// The drawing: every part and wire of the sheet; the view zoomed to it and the crop cut to it.
		QRectF drawing;
		for (const Instance& instance : sheet->instances())
			drawing = drawing.united(instanceBounds(window.session().context().project, instance));
		for (const Wire& wire : sheet->wires())
			for (const QPoint& point : wire.points)
				drawing = drawing.united(QRectF(QPointF(point), QSizeF(0.01, 0.01)));
		const QRectF area = drawing.adjusted(-2, -1, 3, 1);	// wider: the tags right of the parts reach past their bounds
		showArea(view, area);
		TEST_ASSERT(startSimulation(window));
		view.setFlowVisible(true);
		view.setLegendEnabled(false);	// the legend's corner is outside the crop
		TEST_ASSERT(ExampleTestHelpers::switchOnQ0(window.session()));	// before the recording: Q0 is on throughout
		TEST_ASSERT(advance(window, 0.1));
		prepare(window);
		const Id s0 = anyTagged(window, QStringLiteral("S0"));
		const Id s1 = anyTagged(window, QStringLiteral("S1"));
		TEST_ASSERT(s0 && s1);
		if (!s0 || !s1)
			return;
		const auto onInstance = [&](Id instance) { return view.mapTo(&window, view.viewportPosition(instance).value_or(QPointF()).toPoint()); };
		Recorder recorder(window, QStringLiteral("stardelta"), gridCrop(window, view, area));
		recorder.setPointer(onInstance(s1) + QPoint(90, 40));
		TEST_ASSERT(simFrames(window, recorder, 5));
		recorder.moveTo(onInstance(s1), 10, simulating(window));
		TEST_ASSERT(holdOn(window, recorder, view, 4));
		recorder.moveTo(onInstance(s1) + QPoint(90, 40), 8, simulating(window));
		TEST_ASSERT(simFrames(window, recorder, 8));
		TEST_ASSERT_M(flag(window, QStringLiteral("K2.on")), "star");
		TEST_ASSERT(simFrames(window, recorder, 36));
		TEST_ASSERT_M(flag(window, QStringLiteral("K3.on")) && !flag(window, QStringLiteral("K2.on")), "delta");
		TEST_ASSERT(simFrames(window, recorder, 14));
		recorder.moveTo(onInstance(s0), 10, simulating(window));
		TEST_ASSERT(holdOn(window, recorder, view, 4));
		recorder.moveTo(onInstance(s1) + QPoint(90, 40), 8, simulating(window));
		TEST_ASSERT(simFrames(window, recorder, 12));
		TEST_ASSERT_M(!flag(window, QStringLiteral("K1.on")), "S0 stops the motor");
		DOC_ANIM_END(recorder);
		window.session().run(QStringLiteral("sim.stop"));
	}

	// scope (T-185): the star-delta example with the Scope panel below the sheet (K1, K2, K3, T1 and M1.mode, window
	// 10 s, Follow on): S1 held, the lanes record star (K1, K2), T1's 3 s and delta (K3); S0 stops the motor. The panel is
	// refreshed every frame (its own timer runs on the wall clock).
	TEST_FUNCTION(scope)
	{
		DOC_ANIM_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kAnimWindowSize));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("stardelta")));
		TEST_ASSERT(showPanels(window, {}));
		SheetView& view = window.sheetView();
		TEST_ASSERT(startSimulation(window));
		for (const char* signal : { "K1.output", "K2.output", "K3.output", "T1.output", "M1.mode" })
			TEST_ASSERT(window.session().run(QStringLiteral("scope.add"), { { "signal", QString::fromLatin1(signal) } }).ok);
		QDockWidget* scopeDock = dock(window, QStringLiteral("scope"));
		TEST_ASSERT(scopeDock && scopeDock->isVisible());
		if (scopeDock)
			window.resizeDocks({ scopeDock }, { 250 }, Qt::Vertical);
		ScopePanel& panel = window.scopePanel();
		panel.setTimeWindow(10.0);
		panel.setFollow(true);
		fitView(view);
		view.setFlowVisible(true);
		view.setLegendEnabled(false);
		TEST_ASSERT(ExampleTestHelpers::switchOnQ0(window.session()));
		TEST_ASSERT(advance(window, 0.1));
		prepare(window);
		const Id s0 = anyTagged(window, QStringLiteral("S0"));
		const Id s1 = anyTagged(window, QStringLiteral("S1"));
		TEST_ASSERT(s0 && s1);
		if (!s0 || !s1)
			return;
		const auto onInstance = [&](Id instance) { return view.mapTo(&window, view.viewportPosition(instance).value_or(QPointF()).toPoint()); };
		Recorder recorder(window, QStringLiteral("scope"), window.rect());
		bool ok = true;
		// One frame's time on the simulation clock, then the Scope drawn from the new frame.
		const auto step = [&](const QPoint&) {
			ok = window.session().run(QStringLiteral("sim.advance"), { { "seconds", 1.0 / kFps } }).ok && ok;
			panel.refresh();
		};
		const auto run = [&](int count) {
			for (int k = 0; k < count; ++k)
			{
				step(QPoint());
				recorder.frames(1);
			}
		};
		const auto hold = [&](int count) {
			const QPointF local(view.mapFrom(&window, recorder.pointer()));
			sendMouse(view, QEvent::MouseMove, local, Qt::NoButton, Qt::NoButton);
			sendMouse(view, QEvent::MouseButtonPress, local, Qt::LeftButton, Qt::LeftButton);
			QApplication::processEvents();
			recorder.ripple();
			recorder.setPressed(true);
			run(count);
			sendMouse(view, QEvent::MouseButtonRelease, local, Qt::LeftButton, Qt::NoButton);
			QApplication::processEvents();
			recorder.setPressed(false);
		};
		panel.refresh();
		recorder.setPointer(onInstance(s1) + QPoint(90, 40));
		run(6);
		recorder.moveTo(onInstance(s1), 10, step);
		hold(4);
		recorder.moveTo(onInstance(s1) + QPoint(90, 40), 8, step);
		run(8);
		TEST_ASSERT_M(flag(window, QStringLiteral("K2.on")), "star");
		run(36);
		TEST_ASSERT_M(flag(window, QStringLiteral("K3.on")) && !flag(window, QStringLiteral("K2.on")), "delta");
		run(14);
		recorder.moveTo(onInstance(s0), 10, step);
		hold(4);
		recorder.moveTo(onInstance(s1) + QPoint(90, 40), 8, step);
		run(14);
		TEST_ASSERT_M(!flag(window, QStringLiteral("K1.on")), "S0 stops the motor");
		TEST_ASSERT(ok);
		DOC_ANIM_END(recorder);
		window.session().run(QStringLiteral("sim.stop"));
	}

	// blocks: the latch's pushbuttons S1 and S2 selected with a rubber band (a selection that splits no device: the
	// lamp branch would split T1, which the command refuses with edit.deviceSplit), Create Block from Selection from the
	// context menu (the block lands on a free place, clear of wires and parts, I-031), a double click into the new block
	// (breadcrumb): the whole sheet first, its content centred above the title block (I-033), then zoomed to it; back
	// through the breadcrumb, then Open in New Tab.
	TEST_FUNCTION(blocks)
	{
		DOC_ANIM_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kAnimWindowSize));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(showPanels(window, {}));
		SheetView& view = window.sheetView();
		fitView(view);
		const Definition* root = rootBlock(window);
		const Id s1 = anyTagged(window, QStringLiteral("S1"));
		const Id s2 = anyTagged(window, QStringLiteral("S2"));
		QWidget* centre = window.findChild<QWidget*>(QStringLiteral("centreArea"));
		TEST_ASSERT(root && s1 && s2 && centre);
		if (!root || !s1 || !s2 || !centre)
			return;
		const QRectF buttons = boundsOf(window, *root, { s1, s2 });
		prepare(window);
		Recorder recorder(window, QStringLiteral("blocks"), rectIn(window, *centre));
		const auto onInstance = [&window](SheetView& shown, Id instance) {
			return shown.mapTo(&window, shown.viewportPosition(instance).value_or(QPointF()).toPoint());
		};
		const QPoint rest = gridIn(window, view, buttons.bottomRight() + QPointF(5, 4));
		recorder.setPointer(rest);
		recorder.frames(4);

		// The rubber band around S1 and S2 (Shift + drag).
		const QRectF band = buttons.adjusted(-1.2, -0.8, 1.2, 0.8);
		recorder.moveTo(gridIn(window, view, band.topLeft()), 10, movesOn(window, view));
		recorder.caption(QStringLiteral("Shift + drag"), 22);
		dragTo(recorder, window, view, gridIn(window, view, band.bottomRight()), 11, Qt::ShiftModifier);
		recorder.frames(4);
		std::set<Id> instances;
		for (Id id : window.session().context().selection)
			if (root->instance(id))
				instances.insert(id);
		if (instances != std::set<Id>{ s1, s2 })
		{
			TEST_MESSAGE("the rubber band selected " + std::to_string(instances.size()) + " parts, not S1 and S2: set");
			window.session().setSelection({ s1, s2 });
		}

		// Right click on S2: Create Block from Selection (the name dialog is answered by the command: "Start/stop").
		recorder.moveTo(onInstance(view, s2), 7, movesOn(window, view));
		SelectTool* tool = dynamic_cast<SelectTool*>(&view.tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		recorder.ripple();
		{
			std::unique_ptr<QMenu> menu(tool->contextMenu(view, QPointF(view.mapFrom(&window, recorder.pointer()))));
			TEST_ASSERT(menu != nullptr);
			if (!menu)
				return;
			// The entry's handler would ask for the name in a dialog: the command runs with the name instead.
			TEST_ASSERT(chooseFromMenu(recorder, window, *menu, QStringLiteral("block.fromSelection"), false));
		}
		const CommandResult created = window.session().run(QStringLiteral("block.fromSelection"), { { "name", "Start/stop" } });
		for (const Diagnostic& problem : created.diagnostics)
			TEST_MESSAGE("block.fromSelection: " + problem.code.toStdString() + " " + problem.arguments.join(QStringLiteral(", ")).toStdString());
		TEST_ASSERT(created.ok);
		const Id block = Id(created.data.toMap().value(QStringLiteral("instance")).toULongLong());
		TEST_ASSERT(block != 0);
		recorder.frames(8);
		fitView(view);	// the block and its new wires all in view
		recorder.frames(14);

		// A double click into it: the breadcrumb.
		const std::optional<QPointF> onBlock = view.viewportPosition(block);
		TEST_ASSERT(onBlock.has_value());
		if (!onBlock)
			return;
		recorder.moveTo(view.mapTo(&window, onBlock->toPoint()), 9, movesOn(window, view));
		recorder.caption(QStringLiteral("Double-click"), 16);
		recorder.ripple();
		recorder.frames(1);
		sendMouse(view, QEvent::MouseButtonPress, *onBlock, Qt::LeftButton, Qt::LeftButton);
		sendMouse(view, QEvent::MouseButtonRelease, *onBlock, Qt::LeftButton, Qt::NoButton);
		sendMouse(view, QEvent::MouseButtonDblClick, *onBlock, Qt::LeftButton, Qt::LeftButton);
		sendMouse(view, QEvent::MouseButtonRelease, *onBlock, Qt::LeftButton, Qt::NoButton);
		settle(10);
		recorder.ripple();
		SheetView& inside = window.sheetView();
		TEST_MESSAGE("breadcrumb: " + inside.breadcrumbText().toStdString());
		TEST_ASSERT(!inside.breadcrumbText().isEmpty());
		const SheetLayout page = sheetLayout(*inside.project(), inside.block(), inside.sheet());
		TEST_ASSERT(page.hasPaper());
		showArea(inside, page.paper);
		recorder.frames(18);
		fitView(inside);	// the content with the port names beside the ports (I-030)
		recorder.frames(15);

		// Back through the breadcrumb's first level.
		QWidget* crumb = inside.findChild<QWidget*>(inside.objectName() + QStringLiteral(".breadcrumb.0"));
		TEST_ASSERT(crumb != nullptr);
		if (!crumb)
			return;
		recorder.moveTo(centreIn(window, *crumb), 10);
		recorder.ripple();
		TEST_ASSERT(UnitTest::Gui::click(qobject_cast<QAbstractButton*>(crumb)));
		settle(10);
		recorder.frames(8);

		// Open in New Tab from the block's context menu.
		SheetView& back = window.sheetView();
		const std::optional<QPointF> again = back.viewportPosition(block);
		SelectTool* select = dynamic_cast<SelectTool*>(&back.tool());
		TEST_ASSERT(again && select);
		if (!again || !select)
			return;
		recorder.moveTo(back.mapTo(&window, again->toPoint()), 8, movesOn(window, back));
		recorder.ripple();
		{
			std::unique_ptr<QMenu> menu(select->contextMenu(back, *again));
			TEST_ASSERT(menu && chooseFromMenu(recorder, window, *menu, QStringLiteral("view.openInNewTab")));
		}
		settle(10);
		int tabs = 0;
		for (QTabBar* bar : centre->findChildren<QTabBar*>())
			tabs += bar->isVisible() ? bar->count() : 0;
		TEST_MESSAGE("tabs: " + std::to_string(tabs));
		TEST_ASSERT(tabs >= 2);
		fitView(window.sheetView());
		recorder.moveTo(recorder.pointer() + QPoint(80, 60), 8);
		recorder.frames(14);
		DOC_ANIM_END(recorder);
	}

	// labels: S1's tag on the documentation example's Control sheet dragged away (dashed link to the part), then
	// Reset Label Position from its context menu.
	TEST_FUNCTION(labels)
	{
		DOC_ANIM_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kAnimWindowSize));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, {}));
		SheetView* view = M4TestHelpers::showSheet(window, QStringLiteral("Control"));
		const Id s1 = anyTagged(window, QStringLiteral("S1"));
		const Definition* root = rootBlock(window);
		TEST_ASSERT(view && s1 && root);
		if (!view || !s1 || !root)
			return;
		const QRectF area = boundsOf(window, *root, { s1 }).adjusted(-17, -6, 9, 6);
		showArea(*view, area);
		prepare(window);
		const std::optional<InstanceLabel> tag = LabelDragTestHelpers::labelOf(window, s1, QStringLiteral("tag"));
		TEST_ASSERT(tag.has_value());
		if (!tag)
			return;
		Recorder recorder(window, QStringLiteral("labels"), gridCrop(window, *view, area));
		const QPoint rest = gridIn(window, *view, tag->box.center() + QPointF(7, 3));
		recorder.setPointer(rest);
		recorder.frames(6);
		recorder.moveTo(view->mapTo(&window, view->viewportPosition(s1).value_or(QPointF()).toPoint()), 10, movesOn(window, *view));
		clickAt(recorder, window, *view);
		recorder.frames(6);
		recorder.moveTo(gridIn(window, *view, tag->box.center()), 8, movesOn(window, *view));
		dragTo(recorder, window, *view, gridIn(window, *view, tag->box.center() + QPointF(-5, -2)), 14);
		recorder.frames(14);
		TEST_ASSERT(LabelDragTestHelpers::offsetOf(window, s1, QStringLiteral("tag")) == QPointF(-5, -2));

		// Right click on the moved tag: Reset Label Position.
		const std::optional<InstanceLabel> moved = LabelDragTestHelpers::labelOf(window, s1, QStringLiteral("tag"));
		SelectTool* tool = dynamic_cast<SelectTool*>(&view->tool());
		TEST_ASSERT(moved && tool);
		if (!moved || !tool)
			return;
		recorder.moveTo(gridIn(window, *view, moved->box.center()), 6, movesOn(window, *view));
		recorder.ripple();
		{
			std::unique_ptr<QMenu> menu(tool->contextMenu(*view, view->toViewport(moved->box.center())));
			// The menu left of the moved tag, so that the part and the dashed link stay visible.
			const QPoint left = gridIn(window, *view, moved->box.topLeft()) - QPoint(6, 0);
			TEST_ASSERT(menu && chooseFromMenu(recorder, window, *menu, QStringLiteral("sheet.menu.resetLabel"), true, left));
		}
		TEST_ASSERT(LabelDragTestHelpers::offsetOf(window, s1, QStringLiteral("tag")).isNull());
		recorder.frames(10);
		// Nothing selected again, as at the start.
		recorder.moveTo(rest, 8, movesOn(window, *view));
		clickAt(recorder, window, *view);
		TEST_ASSERT(window.session().context().selection.empty());
		recorder.frames(10);
		DOC_ANIM_END(recorder);
	}

	// symbol: a new part's symbol editor: the circle tool, a circle dragged; the line tool, three sound lines; Select.
	TEST_FUNCTION(symbol)
	{
		DOC_ANIM_START;
		using namespace SymbolEditorPagesTestHelpers;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kAnimWindowSize));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, {}));
		const QUuid part = newPart(window, QStringLiteral("Buzzer"), QStringLiteral("Load"));
		TEST_ASSERT(!part.isNull());
		SymbolEditor* editor = openEditor(window, part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		settle();
		showPanels(window, {});
		window.setActivePage(editor);
		SheetView& canvas = editor->canvas();
		selectShape(*editor, 0);	// the rectangle body of the plain symbol
		TEST_ASSERT(editor->deleteSelection());
		editor->setSelection({});
		canvas.setFocus(Qt::OtherFocusReason);
		settle(10);
		// The symbol (with the sound lines left of it) in the middle of the crop's 800 pixels.
		canvas.setZoom(3, QPointF(canvas.width(), canvas.height()) / 2);
		const QPointF middle(400 - canvas.mapTo(&window, QPoint(0, 0)).x(), canvas.height() / 2.0);
		canvas.setOrigin(QPointF(-0.5, 0) - middle / canvas.pixelsPerGrid());
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.symbol")));
		QToolButton* circleButton = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.symbol.circle"));
		QToolButton* lineButton = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.symbol.line"));
		QToolButton* selectButton = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.symbol.select"));
		TEST_ASSERT(circleButton && lineButton && selectButton);
		if (!circleButton || !lineButton || !selectButton)
			return;
		for (QStatusBar* bar : window.findChildren<QStatusBar*>())
			bar->clearMessage();
		settle();
		// The ribbon's Tools group and the canvas down to below the lower pin.
		const int bottom = std::min(rectIn(window, canvas).bottom(), gridIn(window, canvas, QPointF(0, 2.9)).y());
		Recorder recorder(window, QStringLiteral("symbol"), QRect(QPoint(0, 0), QPoint(799, bottom)));
		const QPoint rest = gridIn(window, canvas, QPointF(-3.6, 1.8));
		recorder.setPointer(rest);
		recorder.frames(4);

		const std::size_t shapes = editor->draft().symbol.shapes.size();
		recorder.moveTo(centreIn(window, *circleButton), 10);
		recorder.ripple();
		TEST_ASSERT(UnitTest::Gui::click(circleButton));
		recorder.frames(4);
		recorder.moveTo(gridIn(window, canvas, QPointF(0, 0)), 10, movesOn(window, canvas));
		dragTo(recorder, window, canvas, gridIn(window, canvas, QPointF(1.02, 0.01)), 9);
		recorder.frames(5);
		TEST_COMPARE(editor->draft().symbol.shapes.size(), shapes + 1);

		// The sound lines on the free left side (the pin names and the {tag} field are on the right).
		recorder.moveTo(centreIn(window, *lineButton), 10);
		recorder.ripple();
		TEST_ASSERT(UnitTest::Gui::click(lineButton));
		recorder.frames(4);
		for (const std::pair<QPointF, QPointF>& line : { std::make_pair(QPointF(-1.4, -0.6), QPointF(-2.0, -1.2)), std::make_pair(QPointF(-1.5, 0), QPointF(-2.3, 0)),
														 std::make_pair(QPointF(-1.4, 0.6), QPointF(-2.0, 1.2)) })
		{
			recorder.moveTo(gridIn(window, canvas, line.first), 7, movesOn(window, canvas));
			dragTo(recorder, window, canvas, gridIn(window, canvas, line.second), 6);
			recorder.frames(2);
		}
		TEST_COMPARE(editor->draft().symbol.shapes.size(), shapes + 4);

		recorder.moveTo(centreIn(window, *selectButton), 10);
		recorder.ripple();
		TEST_ASSERT(UnitTest::Gui::click(selectButton));
		recorder.frames(3);
		editor->setSelection({});
		recorder.moveTo(rest, 9, movesOn(window, canvas));
		recorder.frames(16);
		DOC_ANIM_END(recorder);
	}
	// logic (T-210): the logic gates example running: S1 clicked on, then S2, then S1 off again; the wires and the
	// indicators follow (1 green, 0 blue).
	TEST_FUNCTION(logic)
	{
		DOC_ANIM_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kAnimWindowSize));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-gates")));
		TEST_ASSERT(showPanels(window, {}));
		SheetView& view = window.sheetView();
		fitView(view);
		TEST_ASSERT(startCommand(window));
		view.setLegendEnabled(true);
		TEST_ASSERT(advance(window, 0.1));
		prepare(window);
		const Id s1 = anyTagged(window, QStringLiteral("S1"));
		const Id s2 = anyTagged(window, QStringLiteral("S2"));
		TEST_ASSERT(s1 && s2);
		if (!s1 || !s2)
			return;
		const auto onInstance = [&](Id instance) { return view.mapTo(&window, view.viewportPosition(instance).value_or(QPointF()).toPoint()); };
		Recorder recorder(window, QStringLiteral("logic"), window.rect());
		recorder.setPointer(onInstance(s1) + QPoint(80, 40));
		TEST_ASSERT(simFrames(window, recorder, 6));
		recorder.moveTo(onInstance(s1), 10, simulating(window));
		clickAt(recorder, window, view);
		TEST_ASSERT(simFrames(window, recorder, 14));
		TEST_ASSERT_M(!flag(window, QStringLiteral("P6.on")), "S1 on: NOT A is 0");
		recorder.moveTo(onInstance(s2), 10, simulating(window));
		clickAt(recorder, window, view);
		TEST_ASSERT(simFrames(window, recorder, 14));
		TEST_ASSERT_M(flag(window, QStringLiteral("P1.on")), "S1 and S2 on: AND is 1");
		recorder.moveTo(onInstance(s1), 10, simulating(window));
		clickAt(recorder, window, view);
		TEST_ASSERT(simFrames(window, recorder, 14));
		TEST_ASSERT_M(flag(window, QStringLiteral("P5.on")), "only S2 on: XOR is 1");
		recorder.moveTo(onInstance(s1) + QPoint(80, 40), 8, simulating(window));
		TEST_ASSERT(simFrames(window, recorder, 6));
		DOC_ANIM_END(recorder);
		window.session().run(QStringLiteral("sim.stop"));
	}
#undef DOC_ANIM_END
#undef DOC_ANIM_START
};

TEST_INSTANTIATE(TST_docAnimations);

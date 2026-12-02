// @file TST_docScreenshots.h
// @brief The screenshots of the documentation site (T-150; the docs repo's SHOTLIST.md is the spec). Opt-in: only
// when the environment variable CS_DOC_SCREENSHOTS names an output folder; otherwise every test passes at once and
// nothing is shown, so the normal run is unaffected. Each test builds one scene in a fresh MainWindow (English UI,
// light theme, the temporary settings folder of GuiTests/main.cpp, a fixed client size, 1280 x 800 unless the shot
// list says otherwise), drives it through commands, actions and object names (synthetic input only inside a
// ForeignInputGuard), grabs the window, a dock, the ribbon or a dialog with QWidget::grab() and writes
// <folder>/<name>.png. The device pixel ratio is taken out: a grab at a ratio other than 1 is scaled (smooth) to its
// logical size, so the files have the listed size on every screen. Popups (menus, the probe tool tip) are not part of
// a window grab: they are shown, grabbed on their own and painted onto the window image at their place, then closed.
// Dialogs are open()ed (non-blocking) or answered with onNextWindow, grabbed and closed; nothing is left open.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "ui/PhasorPanel.h"
#include "ui/ScopePanel.h"
// The helpers of the other suites (tests.h includes this file last): ExampleHelpers, M3/M4 helpers, latch slice,
// label drag, devices UI, output UI, settings, symbol editor (pages), library (update) UI, component browser.
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFile>
#include <QHelpEvent>
#include <QImage>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QToolBar>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <cmath>
#include <functional>
#include <memory>

namespace DocScreenshotTestHelpers
{
	using namespace CircuitSimulator;

	const QSize kWindowSize(1280, 800);
	const QSize kWideWindowSize(1600, 900);

	// The output folder; empty when the suite is off.
	inline QString outputFolder()
	{
		return qEnvironmentVariable("CS_DOC_SCREENSHOTS");
	}

	// The scene of every shot: English UI (library texts too), light theme; both put back afterwards (the theme in
	// the temporary settings store, the translators to none, as GuiTests/main.cpp starts).
	class Scene
	{
	public:
		Scene()
		{
			installTranslators(QStringLiteral("en"));
			m_theme = AppSettingsStore::instance().theme();
			AppSettingsStore::instance().setTheme(QStringLiteral("light"));
		}
		~Scene()
		{
			AppSettingsStore::instance().setTheme(m_theme);
			removeTranslators();
		}
		Scene(const Scene&) = delete;
		Scene& operator=(const Scene&) = delete;

	private:
		QString m_theme;
	};

	inline void settle(int rounds = 5)
	{
		for (int k = 0; k < rounds; ++k)
		{
			QApplication::processEvents();
			QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		}
	}

	// A grab without its device pixel ratio: scaled to the logical size when the ratio is not 1; RGB, no alpha.
	inline QImage logicalImage(const QPixmap& pixmap)
	{
		QImage image = pixmap.toImage().convertToFormat(QImage::Format_RGB32);
		const qreal ratio = pixmap.devicePixelRatio();
		if (!qFuzzyCompare(ratio, qreal(1)))
		{
			const QSize logical = (QSizeF(image.size()) / ratio).toSize();
			image = image.scaled(logical, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		}
		image.setDevicePixelRatio(1);
		return image;
	}

	inline bool save(const QImage& image, const QString& name)
	{
		const QDir folder(outputFolder());
		if (!QDir().mkpath(folder.path()) || image.isNull())
			return false;
		return image.save(folder.filePath(name + QStringLiteral(".png")), "PNG");
	}

	inline bool saveWidget(QWidget* widget, const QString& name)
	{
		settle();
		return widget && save(logicalImage(widget->grab()), name);
	}

	// Before a window grab: no temporary status message (a status tip of the hovered ribbon button), no keyboard
	// cursor (the cross a focused sheet view draws), the ribbon on the tab of the mode (Simulation while simulating,
	// Home in edit mode; a symbol editor keeps its Symbol tab).
	inline void tidyWindow(MainWindow& window)
	{
		settle();
		bool editor = false;	// a symbol editor shows its Symbol tab only while it has the focus: left as it is
		for (SymbolEditor* shown : window.findChildren<SymbolEditor*>())
			editor = editor || shown->isVisible();
		if (window.session().context().simulating())
			ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.simulation"));
		else if (!editor)
			ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.home"));
		if (!editor)
		{
			// The focus on an invisible widget of the window: a focused sheet view draws its keyboard cursor (cross
			// and square).
			QWidget* sink = window.findChild<QWidget*>(QStringLiteral("docShots.focusSink"));
			if (!sink)
			{
				sink = new QWidget(&window);
				sink->setObjectName(QStringLiteral("docShots.focusSink"));
				sink->setFocusPolicy(Qt::StrongFocus);
				sink->setGeometry(0, 0, 0, 0);
				sink->show();
			}
			sink->setFocus(Qt::OtherFocusReason);
		}
		for (QStatusBar* bar : window.findChildren<QStatusBar*>())
			bar->clearMessage();
		// No hover mark of an earlier mouse move (a Leave as if the mouse went elsewhere; I-029). Through sendCrossing:
		// the guard drops every other Leave.
		for (SheetView* view : window.findChildren<SheetView*>())
		{
			QEvent leave(QEvent::Leave);
			ForeignInputGuardTestHelpers::ForeignInputGuard::sendCrossing(*view, leave);
		}
		settle();
	}

	inline bool saveWindow(MainWindow& window, const QString& name)
	{
		tidyWindow(window);
		return saveWidget(&window, name);
	}

	// `base` grabbed with the popups painted on it at their places (they are top-level windows of their own).
	inline QImage composed(QWidget& base, const std::vector<QWidget*>& popups)
	{
		settle();
		QPixmap pixmap = base.grab();
		{
			QPainter painter(&pixmap);
			for (QWidget* popup : popups)
				if (popup && popup->isVisible())
					painter.drawPixmap(base.mapFromGlobal(popup->mapToGlobal(QPoint(0, 0))), popup->grab());
		}
		return logicalImage(pixmap);
	}

	// Shows the window unthreaded at the client size `size`, light theme; false when it did not show at that size.
	inline bool showWindow(MainWindow& window, const QSize& size = kWindowSize)
	{
		window.session().setThreaded(false);
		window.resize(size);
		if (!ForeignInputGuardTestHelpers::showExposed(window))
			return false;
		window.actionHub().run(QStringLiteral("view.theme"), { { "mode", "light" } });
		window.resize(size);
		settle();
		return window.size() == size;
	}

	// The built-in examples (:/examples/*.csim, the files of core/resources/examples) copied into the data folder's
	// Examples folder (AppFolders::examplesDirectory(), in the temporary data folder of GuiTests/main.cpp) while it
	// lives, so File > Open Example lists them by their root block names, as an installed or portable app does. The
	// copies, and the folder when it made it, are removed again; files that were there before are left alone.
	class InstalledExamples
	{
	public:
		InstalledExamples()
		{
			const QDir folder(AppFolders::examplesDirectory());
			m_madeFolder = !folder.exists();
			if (!QDir().mkpath(folder.path()))
				return;
			for (const QString& name : QDir(QStringLiteral(":/examples")).entryList({ QStringLiteral("*.csim") }, QDir::Files))
			{
				const QString target = folder.filePath(name);
				if (QFile::exists(target) || !QFile::copy(QStringLiteral(":/examples/") + name, target))
					continue;
				QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner);	// a resource copy is read-only
				m_copied.append(target);
			}
		}
		~InstalledExamples()
		{
			for (const QString& file : m_copied)
				QFile::remove(file);
			if (m_madeFolder)
				QDir().rmdir(AppFolders::examplesDirectory());
		}
		InstalledExamples(const InstalledExamples&) = delete;
		InstalledExamples& operator=(const InstalledExamples&) = delete;
		int count() const { return int(m_copied.size()); }

	private:
		QStringList m_copied;
		bool m_madeFolder = false;
	};

	inline QDockWidget* dock(MainWindow& window, const QString& name)
	{
		return window.findChild<QDockWidget*>(QStringLiteral("dock.") + name);
	}

	// Shows the panels `names` ("library", "project", "pages", "properties", "messages"), hides the others; the
	// component browser in front of the Pages and Project panels tabbed with it (T-159) unless `projectInFront`.
	// Widths: the browser 300, the Properties panel 420; the Messages panel 150 high.
	inline bool showPanels(MainWindow& window, const QStringList& names, bool projectInFront = false)
	{
		bool ok = true;
		for (const QString& name : { QStringLiteral("library"), QStringLiteral("project"), QStringLiteral("pages"), QStringLiteral("properties"),
									 QStringLiteral("messages") })
			ok = window.actionHub().run(QStringLiteral("view.panel.") + name, { { "visible", names.contains(name) } }).ok && ok;
		settle();
		if (QDockWidget* front = dock(window, projectInFront ? QStringLiteral("project") : QStringLiteral("library")); front && front->isVisible())
			front->raise();
		QList<QDockWidget*> docks;
		QList<int> widths;
		for (const QString& name : { QStringLiteral("library"), QStringLiteral("properties") })
			if (QDockWidget* shown = dock(window, name); shown && shown->isVisible())
			{
				docks.append(shown);
				widths.append(name == QStringLiteral("library") ? 300 : 420);
			}
		if (!docks.isEmpty())
			window.resizeDocks(docks, widths, Qt::Horizontal);
		if (QDockWidget* messages = dock(window, QStringLiteral("messages")); messages && messages->isVisible())
			window.resizeDocks({ messages }, { 150 }, Qt::Vertical);
		settle();
		return ok;
	}

	inline const Definition* rootBlock(MainWindow& window)
	{
		const Project& project = window.session().context().project;
		return project.definition(project.root);
	}

	// The instance on the root (on `sheet` if given) whose device has `tag`: the driver (a coil) with `driver`, else
	// the first one that drives nothing.
	inline Id tagged(MainWindow& window, const QString& tag, bool driver = false, Id sheet = 0)
	{
		const Project& project = window.session().context().project;
		const Definition* block = rootBlock(window);
		if (!block)
			return 0;
		for (const Sheet& s : block->sheets())
		{
			if (sheet && s.id() != sheet)
				continue;
			for (const Instance& instance : s.instances())
			{
				const Device* device = block->device(instance.device());
				const Definition* part = project.definition(instance.definition);
				if (device && device->tag == tag && part && part->drives.isEmpty() != driver)
					return instance.id();
			}
		}
		return 0;
	}

	// Any instance on the root with device `tag`.
	inline Id anyTagged(MainWindow& window, const QString& tag)
	{
		const Id driver = tagged(window, tag, true);
		return driver ? driver : tagged(window, tag, false);
	}

	inline QRectF boundsOf(MainWindow& window, const Definition& block, const std::vector<Id>& instances)
	{
		QRectF area;
		for (Id id : instances)
			if (const Instance* instance = block.instance(id))
				area = area.united(instanceBounds(window.session().context().project, *instance));
		return area;
	}

	// Fit (F) once the layout has settled (docks shown or resized just before change the view's size late).
	inline void fitView(SheetView& view)
	{
		settle(10);
		view.fit();
		settle();
	}

	// The view zoomed so that `area` (grid units) fills it.
	inline void showArea(SheetView& view, const QRectF& area)
	{
		settle(10);
		view.fitRect(area);
		settle();
	}

	// Advances the simulation by `seconds`; a longer advance in two runs, the last 0.2 s apart, so the view gets a
	// second frame and a symbol transition (a lamp's lit fill and glow, T-163) that began in the first is finished.
	inline bool advance(MainWindow& window, double seconds)
	{
		const double tail = seconds > 0.4 ? 0.2 : 0.0;
		bool ok = window.session().run(QStringLiteral("sim.advance"), { { "seconds", seconds - tail } }).ok;
		settle();
		if (tail > 0.0)
		{
			ok = window.session().run(QStringLiteral("sim.advance"), { { "seconds", tail } }).ok && ok;
			settle();
		}
		return ok;
	}

	inline bool flag(MainWindow& window, const QString& signal)
	{
		return LatchSliceTestHelpers::flag(window.session(), signal);
	}

	// Starts the simulation through its ribbon button (the Simulation tab becomes current).
	inline bool startSimulation(MainWindow& window)
	{
		if (!M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")))
			return false;
		return M4TestHelpers::waitUntil([&window]() { return window.session().context().simulating(); });
	}

	// Holds the mouse button on `instance` in `view` for `seconds` of simulation time, then releases it.
	inline bool tap(MainWindow& window, SheetView& view, Id instance, double seconds = 0.2)
	{
		const std::optional<QPointF> at = view.viewportPosition(instance);
		if (!at)
			return false;
		LatchSliceTestHelpers::press(view, *at);
		const bool held = advance(window, seconds);
		LatchSliceTestHelpers::release(view, *at);
		return held && advance(window, 0.02);
	}

	// A click on `instance` in `view` (a switch toggles).
	inline bool clickOn(SheetView& view, Id instance)
	{
		const std::optional<QPointF> at = view.viewportPosition(instance);
		if (!at)
			return false;
		LatchSliceTestHelpers::press(view, *at);
		LatchSliceTestHelpers::release(view, *at);
		settle();
		return true;
	}

	// The pin of `instance` named `name` (grid); (-1000, -1000) when none.
	inline QPoint pin(MainWindow& window, Id instance, const QString& name)
	{
		const Definition* block = rootBlock(window);
		return block ? M3TestHelpers::pinAt(window.session().context().project, *block, instance, name) : QPoint(-1000, -1000);
	}

	// The first circuit of the tutorial (G1, S1, S2, Q1, the two aux contacts, P1) placed on the new project's sheet
	// at fixed places inside the A3 frame; wired and bound on request.
	struct FirstCircuit
	{
		Id g1 = 0;
		Id s1 = 0;
		Id s2 = 0;
		Id q1 = 0;
		Id holding = 0;
		Id lampContact = 0;
		Id p1 = 0;
	};

	inline bool placeFirstCircuit(MainWindow& window, FirstCircuit& c)
	{
		ProjectSession& session = window.session();
		c.g1 = M4TestHelpers::place(session, QStringLiteral("DC supply"), 20, 24);
		c.s1 = M4TestHelpers::place(session, QStringLiteral("Pushbutton NC"), 30, 19);
		c.s2 = M4TestHelpers::place(session, QStringLiteral("Pushbutton NO"), 30, 26);
		c.q1 = M4TestHelpers::place(session, QStringLiteral("Contactor / relay coil"), 30, 33);
		c.holding = M4TestHelpers::place(session, QStringLiteral("Aux contact NO"), 37, 26);
		c.lampContact = M4TestHelpers::place(session, QStringLiteral("Aux contact NO"), 46, 19);
		c.p1 = M4TestHelpers::place(session, QStringLiteral("Lamp"), 46, 28);
		return c.g1 && c.s1 && c.s2 && c.q1 && c.holding && c.lampContact && c.p1;
	}

	inline bool wireFirstCircuit(MainWindow& window, const FirstCircuit& c)
	{
		ProjectSession& session = window.session();
		const QPoint lPlus = pin(window, c.g1, QStringLiteral("L+"));	// (20, 22)
		const QPoint m = pin(window, c.g1, QStringLiteral("M"));		// (20, 26)
		const QPoint s1a = pin(window, c.s1, QStringLiteral("1"));		// (30, 17)
		const QPoint s1b = pin(window, c.s1, QStringLiteral("2"));		// (30, 21)
		const QPoint s2a = pin(window, c.s2, QStringLiteral("1"));		// (30, 24)
		const QPoint s2b = pin(window, c.s2, QStringLiteral("2"));		// (30, 28)
		const QPoint a1 = pin(window, c.q1, QStringLiteral("A1"));		// (30, 31)
		const QPoint a2 = pin(window, c.q1, QStringLiteral("A2"));		// (30, 35)
		const QPoint ha = pin(window, c.holding, QStringLiteral("1"));	// (37, 24)
		const QPoint hb = pin(window, c.holding, QStringLiteral("2"));	// (37, 28)
		const QPoint la = pin(window, c.lampContact, QStringLiteral("1"));	// (46, 17)
		const QPoint lb = pin(window, c.lampContact, QStringLiteral("2"));	// (46, 21)
		const QPoint x1 = pin(window, c.p1, QStringLiteral("X1"));		// (46, 26)
		const QPoint x2 = pin(window, c.p1, QStringLiteral("X2"));		// (46, 30)
		const int top = s1a.y() - 3;
		const int bottom = a2.y() + 3;
		return M4TestHelpers::addWire(session, { lPlus, QPoint(lPlus.x(), top), QPoint(s1a.x(), top), s1a })
			   && M4TestHelpers::addWire(session, { s1b, s2a })
			   && M4TestHelpers::addWire(session, { s2b, a1 })
			   && M4TestHelpers::addWire(session, { a2, QPoint(a2.x(), bottom), QPoint(m.x(), bottom), m })
			   && M4TestHelpers::addWire(session, { QPoint(s1b.x(), s1b.y() + 1), QPoint(ha.x(), s1b.y() + 1), ha })
			   && M4TestHelpers::addWire(session, { hb, QPoint(hb.x(), s2b.y() + 1), QPoint(s2b.x(), s2b.y() + 1) })
			   && M4TestHelpers::addWire(session, { QPoint(s1a.x(), top), QPoint(la.x(), top), la })
			   && M4TestHelpers::addWire(session, { lb, x1 })
			   && M4TestHelpers::addWire(session, { x2, QPoint(x2.x(), bottom), QPoint(a2.x(), bottom) });
	}

	inline bool bindContact(MainWindow& window, Id contact, const QString& tag)
	{
		return window.session().run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(contact) }, { "device", tag } }).ok;
	}

	// A new project (A3 sheet) with the first circuit: placed, then wired and bound when asked.
	inline bool firstCircuit(MainWindow& window, FirstCircuit& c, bool wired, bool bound)
	{
		if (!window.actionHub().run(QStringLiteral("file.new")).ok || !placeFirstCircuit(window, c))
			return false;
		if (wired && !wireFirstCircuit(window, c))
			return false;
		if (bound && !(bindContact(window, c.holding, QStringLiteral("Q1")) && bindContact(window, c.lampContact, QStringLiteral("Q1"))))
			return false;
		window.session().setSelection({});
		settle();
		return true;
	}

	// The visible tool tip label (QToolTip's top-level QTipLabel); null when none shows.
	inline QWidget* shownToolTip()
	{
		for (QWidget* widget : QApplication::topLevelWidgets())
			if (widget->inherits("QTipLabel") && widget->isVisible())
				return widget;
		return nullptr;
	}

	// Shows `menu` at the global point `at`, grabs `window` with it on top, closes it. The menu is never left open.
	inline QImage withMenu(MainWindow& window, QMenu& menu, const QPoint& at, const QString& tab = {})
	{
		tidyWindow(window);
		if (!tab.isEmpty())
			ParityTestHelpers::selectRibbonTab(tab);
		// Kept inside the window: a menu at the right or bottom edge opens to the left or upwards, as Qt does at the
		// screen edge.
		const QSize size = menu.sizeHint();
		const QRect frame(window.mapToGlobal(QPoint(0, 0)), window.size());
		QPoint place = at;
		if (place.x() + size.width() > frame.right())
			place.rx() = at.x() - size.width();
		if (place.y() + size.height() > frame.bottom())
			place.ry() = std::max(frame.top(), frame.bottom() - size.height());
		menu.popup(place);
		settle(10);
		const QImage image = composed(window, { &menu });
		menu.close();
		settle();
		return image;
	}

	// Writes revision `revision` of `definition` into the library file `file` with a change note.
	inline bool bumpRevision(const QString& file, const QUuid& definition, int revision, const QString& note)
	{
		Project library;
		Diagnostic problem;
		if (!loadLibrary(file, library, problem))
			return false;
		Definition* block = library.definition(definition);
		if (!block)
			return false;
		block->revision = revision;
		block->changeNotes.push_back(ChangeNote{ revision, { { QStringLiteral("en"), note } }, {} });
		return saveProject(file, library, problem, false);
	}

	// Rejects a dialog that is still open.
	inline void closeDialog(QDialog* dialog)
	{
		if (dialog && dialog->isVisible())
			dialog->reject();
		settle();
	}

	// T-210 (logic and automation shots). A wire from `from` to `to`: straight when they share a row or a column,
	// else with one vertical leg half-way.
	inline bool elbowWire(MainWindow& window, const QPoint& from, const QPoint& to)
	{
		if (from.y() == to.y() || from.x() == to.x())
			return M4TestHelpers::addWire(window.session(), { from, to });
		const int middle = (from.x() + to.x()) / 2;
		return M4TestHelpers::addWire(window.session(), { from, QPoint(middle, from.y()), QPoint(middle, to.y()), to });
	}

	// Wires pin `out` of `source` to pin `in` of `target`.
	inline bool wirePins(MainWindow& window, Id source, const QString& out, Id target, const QString& in)
	{
		return elbowWire(window, pin(window, source, out), pin(window, target, in));
	}

	inline bool setParameter(MainWindow& window, Id instance, const QString& key, const QVariant& value)
	{
		return window.session().run(QStringLiteral("edit.setParameter"), { { "instance", qulonglong(instance) }, { "key", key }, { "value", value } }).ok;
	}

	inline QVariant signalValue(MainWindow& window, const QString& signal)
	{
		return window.session().run(QStringLiteral("query.signal"), { { "signal", signal } }).data;
	}

	inline bool setInput(MainWindow& window, const QString& target, const QVariant& value)
	{
		return window.session().run(QStringLiteral("sim.input"), { { "target", target }, { "value", value } }).ok;
	}

	// Starts the simulation through the command (no ribbon click; warnings of the check do not stop it).
	inline bool startCommand(MainWindow& window)
	{
		if (!window.session().run(QStringLiteral("sim.start")).ok)
			return false;
		return M4TestHelpers::waitUntil([&window]() { return window.session().context().simulating(); });
	}

	// Scrolls the component browser so that `section` is at the top.
	inline void scrollTo(ComponentBrowser& browser, QWidget* section)
	{
		settle();
		QScrollArea* area = browser.findChild<QScrollArea*>(QStringLiteral("componentBrowser.scroll"));
		if (!area || !area->widget() || !section)
			return;
		area->verticalScrollBar()->setValue(section->mapTo(area->widget(), QPoint(0, 0)).y());
		settle();
	}

	// Shows the bottom dock `name` ("scripts", "tests", "scope") in front of its tab group, `height` px high.
	inline QDockWidget* showBottomDock(MainWindow& window, const QString& name, int height)
	{
		if (!window.actionHub().run(QStringLiteral("view.panel.") + name, { { "visible", true } }).ok)
			return nullptr;
		QDockWidget* shown = dock(window, name);
		if (!shown)
			return nullptr;
		shown->raise();
		settle();
		window.resizeDocks({ shown }, { height }, Qt::Vertical);
		settle();
		return shown;
	}

	// The test that the tests panel shot adds to the logic contactor: a wrong time (P1 lights 2 s after the start).
	inline QString failingTest()
	{
		return QStringLiteral("// A test with a mistake: P1 lights 2 s after the start, not 1 s.\n"
							  "test.name('P1 after 1 s');\n"
							  "press('Q0.switchManual', 0.01);\n"
							  "press('S1.switchManual', 0.1);\n"
							  "wait(1);\n"
							  "test.expect('P1.on', true, {label: 'P1 lights after 1 s'});\n"
							  "test.expect('Q1.output', true, {label: 'Q1 holds'});\n");
	}

	// The macro of the scripts tutorial: every indicator red.
	inline QString colourMacro()
	{
		return QStringLiteral("// Colours every indicator red.\n"
							  "let changed = 0;\n"
							  "for (const part of query.parts())\n"
							  "{\n"
							  "\tif (part.name === 'Indicator')\n"
							  "\t{\n"
							  "\t\tedit.setParameter({instance: part.id, key: 'colour', value: '#e03131'});\n"
							  "\t\tchanged++;\n"
							  "\t}\n"
							  "}\n"
							  "log(changed + ' indicators changed');\n");
	}
}

class TST_docScreenshots : public UnitTest::Test
{
	TEST_CLASS(TST_docScreenshots)
public:
	TST_docScreenshots()
		: Test("TST_docScreenshots")
	{
		ADD_TEST(TST_docScreenshots::mainWindow);
		ADD_TEST(TST_docScreenshots::ribbonHome);
		ADD_TEST(TST_docScreenshots::componentBrowser);
		ADD_TEST(TST_docScreenshots::propertiesPanel);
		ADD_TEST(TST_docScreenshots::fileOpenExample);
		ADD_TEST(TST_docScreenshots::firstCircuitPlaced);
		ADD_TEST(TST_docScreenshots::firstCircuitWired);
		ADD_TEST(TST_docScreenshots::bindTool);
		ADD_TEST(TST_docScreenshots::firstCircuitRunning);
		ADD_TEST(TST_docScreenshots::simulationRibbon);
		ADD_TEST(TST_docScreenshots::simulationFlow);
		ADD_TEST(TST_docScreenshots::simulationProbe);
		ADD_TEST(TST_docScreenshots::starDelta);
		ADD_TEST(TST_docScreenshots::simulationScope);
		ADD_TEST(TST_docScreenshots::starDeltaProtection);
		ADD_TEST(TST_docScreenshots::simulationTunable);
		ADD_TEST(TST_docScreenshots::phasors);
		ADD_TEST(TST_docScreenshots::protectionTrip);
		ADD_TEST(TST_docScreenshots::acMeasurement);
		ADD_TEST(TST_docScreenshots::docSheetFrame);
		ADD_TEST(TST_docScreenshots::docContactMirror);
		ADD_TEST(TST_docScreenshots::docSheetProperties);
		ADD_TEST(TST_docScreenshots::docDeviceProperties);
		ADD_TEST(TST_docScreenshots::docRenumber);
		ADD_TEST(TST_docScreenshots::docLabels);
		ADD_TEST(TST_docScreenshots::docMoveLabel);
		ADD_TEST(TST_docScreenshots::docNetHighlight);
		ADD_TEST(TST_docScreenshots::exportDialogs);
		ADD_TEST(TST_docScreenshots::pdfBomPage);
		ADD_TEST(TST_docScreenshots::blocksNestedExample);
		ADD_TEST(TST_docScreenshots::blocksBreadcrumb);
		ADD_TEST(TST_docScreenshots::blocksCreateFromSelection);
		ADD_TEST(TST_docScreenshots::blocksParameters);
		ADD_TEST(TST_docScreenshots::blocksSplitView);
		ADD_TEST(TST_docScreenshots::symbolEditor);
		ADD_TEST(TST_docScreenshots::libraries);
		ADD_TEST(TST_docScreenshots::keyboardSettings);
		ADD_TEST(TST_docScreenshots::partsPushbuttonContacts);
		ADD_TEST(TST_docScreenshots::partsLinkedContacts);
		ADD_TEST(TST_docScreenshots::partsLampColours);
		ADD_TEST(TST_docScreenshots::partsNewParts);
		ADD_TEST(TST_docScreenshots::partsProtection);
		ADD_TEST(TST_docScreenshots::logicComponentBrowser);
		ADD_TEST(TST_docScreenshots::logicAndGate);
		ADD_TEST(TST_docScreenshots::logicClockScope);
		ADD_TEST(TST_docScreenshots::logicNumericDisplays);
		ADD_TEST(TST_docScreenshots::logicUndefined);
		ADD_TEST(TST_docScreenshots::logicDarkLegend);
		ADD_TEST(TST_docScreenshots::logicTrafficScope);
		ADD_TEST(TST_docScreenshots::logicBridges);
		ADD_TEST(TST_docScreenshots::scriptsPanel);
		ADD_TEST(TST_docScreenshots::testsPanel);
		ADD_TEST(TST_docScreenshots::settingsScripts);
		ADD_TEST(TST_docScreenshots::ribbonAutomation);
		ADD_TEST(TST_docScreenshots::commandPalette);
	}

private:
// Every test starts with this: without the output folder it passes at once (the suite is opt-in).
#define DOC_SHOT_START                                                         \
	TEST_START;                                                                \
	if (DocScreenshotTestHelpers::outputFolder().isEmpty())                    \
	{                                                                          \
		TEST_MESSAGE("CS_DOC_SCREENSHOTS not set: no screenshot");             \
		TEST_ASSERT(true);                                                     \
		return;                                                                \
	}                                                                          \
	using namespace DocScreenshotTestHelpers;                                  \
	ForeignInputGuardTestHelpers::ForeignInputGuard guard;                     \
	Scene scene

	// main-window.png: the latch running after S2, K1 selected before the start, every panel shown.
	TEST_FUNCTION(mainWindow)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(showPanels(window, { "library", "project", "pages", "properties", "messages" }));
		SheetView& view = window.sheetView();
		fitView(view);
		const Id k1 = tagged(window, QStringLiteral("K1"), true);
		const Id s2 = anyTagged(window, QStringLiteral("S2"));
		TEST_ASSERT(k1 && s2);
		window.session().setSelection({ k1 });
		settle();
		TEST_ASSERT(startSimulation(window));
		view.setFlowVisible(true);
		view.setLegendEnabled(true);
		TEST_ASSERT(tap(window, view, s2));
		TEST_ASSERT(advance(window, 1.0));
		TEST_ASSERT(flag(window, QStringLiteral("K1.on")));
		TEST_ASSERT(saveWindow(window, QStringLiteral("main-window")));
		window.session().run(QStringLiteral("sim.stop"));
	}

	// ribbon-home.png: the ribbon, Home tab, edit mode, the latch open.
	TEST_FUNCTION(ribbonHome)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.home")));
		TEST_ASSERT(saveWidget(window.findChild<QToolBar*>(QStringLiteral("ribbon")), QStringLiteral("ribbon-home")));
	}

	// component-browser.png: the browser with the filter "push".
	TEST_FUNCTION(componentBrowser)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));
		QLineEdit* filter = UnitTest::Gui::find<QLineEdit>(QStringLiteral("componentBrowser.filter"));
		TEST_ASSERT(filter != nullptr);
		if (!filter)
			return;
		ComponentBrowserTestHelpers::setSearch(*filter, QStringLiteral("push"));
		TEST_ASSERT(window.componentBrowser().tile(ComponentBrowserTestHelpers::kPushbuttonNo) != nullptr);
		TEST_ASSERT(saveWidget(dock(window, QStringLiteral("library")), QStringLiteral("component-browser")));
	}

	// properties-panel.png: the Properties panel with the latch's coil K1 selected (edit mode).
	TEST_FUNCTION(propertiesPanel)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(showPanels(window, { "library", "properties" }));
		const Id k1 = tagged(window, QStringLiteral("K1"), true);
		TEST_ASSERT(k1 != 0);
		window.session().setSelection({ k1 });
		TEST_ASSERT(DevicesUiTestHelpers::waitFind<QLineEdit>(QStringLiteral("properties.tag")) != nullptr);
		TEST_ASSERT(saveWidget(dock(window, QStringLiteral("properties")), QStringLiteral("properties-panel")));
	}

	// file-open-example.png: the File tab with the Open Example menu dropped down over an empty new project. The
	// examples are installed into the data folder first, so the menu shows their root block names ("24 V DC
	// self-holding circuit", ...) as the installed app does, not the built-in fallback names.
	TEST_FUNCTION(fileOpenExample)
	{
		DOC_SHOT_START;
		const InstalledExamples installed;
		TEST_COMPARE(installed.count(), 12);
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.fitPage")).ok);
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.file")));
		QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.file.openExample"));
		QMenu* menu = ExampleTestHelpers::filledExampleMenu(window);
		TEST_ASSERT(button && menu && menu->actions().size() == 12);
		if (!button || !menu)
			return;
		QStringList names;
		for (QAction* action : menu->actions())
			names.append(plainText(action->text()));
		TEST_MESSAGE("examples: " + names.join(QStringLiteral(" | ")).toStdString());
		TEST_ASSERT_M(names.contains(QStringLiteral("24 V DC self-holding circuit")), names.join(QStringLiteral(" | ")).toStdString());
		const QImage image = withMenu(window, *menu, button->mapToGlobal(QPoint(0, button->height())), QStringLiteral("ribbon.tab.file"));
		TEST_ASSERT(!menu->isVisible());
		TEST_ASSERT(save(image, QStringLiteral("file-open-example")));
	}

	// first-circuit-placed.png: the parts of the first circuit placed, not wired; fitted to the parts.
	TEST_FUNCTION(firstCircuitPlaced)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		FirstCircuit c;
		TEST_ASSERT(firstCircuit(window, c, false, false));
		TEST_ASSERT(showPanels(window, { "library" }));
		// Zoomed to the parts (with room for their texts); Fit would include the whole drawing area.
		if (const Definition* root = rootBlock(window))
			showArea(window.sheetView(), boundsOf(window, *root, { c.g1, c.s1, c.s2, c.q1, c.holding, c.lampContact, c.p1 }).adjusted(-3, -2, 6, 2));
		TEST_ASSERT(saveWindow(window, QStringLiteral("first-circuit-placed")));
	}

	// first-circuit-wired.png: wired and bound, edit mode, nothing selected.
	TEST_FUNCTION(firstCircuitWired)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		FirstCircuit c;
		TEST_ASSERT(firstCircuit(window, c, true, true));
		TEST_ASSERT(showPanels(window, { "library" }));
		fitView(window.sheetView());
		TEST_ASSERT(window.session().context().selection.empty());
		TEST_ASSERT(saveWindow(window, QStringLiteral("first-circuit-wired")));
	}

	// bind-tool.png: Q1 selected, the bind tool armed; the holding contact bound, the lamp contact still unbound.
	TEST_FUNCTION(bindTool)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		FirstCircuit c;
		TEST_ASSERT(firstCircuit(window, c, true, false));
		TEST_ASSERT(bindContact(window, c.holding, QStringLiteral("Q1")));
		TEST_ASSERT(showPanels(window, { "library" }));
		fitView(window.sheetView());
		window.session().setSelection({ c.q1 });
		QAction* bind = window.actionHub().action(QStringLiteral("tool.bind"));
		TEST_ASSERT(bind && bind->isEnabled() && UnitTest::Gui::triggerAction(bind));
		TEST_ASSERT(dynamic_cast<BindTool*>(&window.sheetView().tool()) != nullptr);
		// The mouse over the unbound lamp contact: the tool's link line ends there.
		if (const std::optional<QPointF> over = window.sheetView().viewportPosition(c.lampContact))
			ParityTestHelpers::mouse(window.sheetView(), QEvent::MouseMove, *over, Qt::NoButton, Qt::NoButton);
		settle();
		TEST_ASSERT(saveWindow(window, QStringLiteral("bind-tool")));
		window.actionHub().run(QStringLiteral("tool.select"));
	}

	// first-circuit-running.png: simulating after S2 was released: Q1 holds, P1 lit, flow dots on.
	TEST_FUNCTION(firstCircuitRunning)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		FirstCircuit c;
		TEST_ASSERT(firstCircuit(window, c, true, true));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView& view = window.sheetView();
		fitView(view);
		TEST_ASSERT(startSimulation(window));
		view.setFlowVisible(true);
		TEST_ASSERT(tap(window, view, c.s2, 0.3));
		TEST_ASSERT(advance(window, 0.5));
		TEST_ASSERT_M(flag(window, QStringLiteral("Q1.on")), "Q1 holds after S2 was released");
		TEST_ASSERT_M(flag(window, QStringLiteral("P1.on")), "P1 lit");
		TEST_ASSERT(saveWindow(window, QStringLiteral("first-circuit-running")));
		window.session().run(QStringLiteral("sim.stop"));
	}

	// simulation-ribbon.png: the ribbon in simulation mode, Simulation tab.
	TEST_FUNCTION(simulationRibbon)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(startSimulation(window));
		TEST_ASSERT(advance(window, 0.1));
		TEST_ASSERT(saveWidget(window.findChild<QToolBar*>(QStringLiteral("ribbon")), QStringLiteral("simulation-ribbon")));
		window.session().run(QStringLiteral("sim.stop"));
	}

	// simulation-flow.png: the latch running with flow dots and the legend, zoomed in on the circuit.
	TEST_FUNCTION(simulationFlow)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(showPanels(window, {}));
		SheetView& view = window.sheetView();
		fitView(view);
		TEST_ASSERT(startSimulation(window));
		view.setFlowVisible(true);
		view.setLegendEnabled(true);
		TEST_ASSERT(tap(window, view, anyTagged(window, QStringLiteral("S2"))));
		TEST_ASSERT(advance(window, 4.0));
		TEST_ASSERT(view.legendVisible());
		TEST_ASSERT(saveWindow(window, QStringLiteral("simulation-flow")));
		window.session().run(QStringLiteral("sim.stop"));
	}

	// simulation-probe.png: the latch running, the probe tool tip of a pin (QToolTip, painted onto the window grab).
	TEST_FUNCTION(simulationProbe)
	{
		DOC_SHOT_START;
		const ForeignInputGuardTestHelpers::InstantToolTips instant;	// shown at once and whole, whatever the system's tool tip effect (I-036)
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView& view = window.sheetView();
		fitView(view);
		TEST_ASSERT(startSimulation(window));
		TEST_ASSERT(tap(window, view, anyTagged(window, QStringLiteral("S2"))));
		TEST_ASSERT(advance(window, 1.0));
		const Id k1 = tagged(window, QStringLiteral("K1"), true);
		const std::optional<QPointF> at = view.viewportPosition(k1, QStringLiteral("A1"));
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		const QPoint local = at->toPoint();
		ParityTestHelpers::mouse(view, QEvent::MouseMove, QPointF(local), Qt::NoButton, Qt::NoButton);
		QHelpEvent help(QEvent::ToolTip, local, view.mapToGlobal(local));
		QApplication::sendEvent(&view, &help);
		settle(10);
		QWidget* tip = shownToolTip();
		TEST_ASSERT_M(tip != nullptr, "the probe tool tip shows");
		TEST_ASSERT(save(composed(window, { tip }), QStringLiteral("simulation-probe")));
		QToolTip::hideText();
		settle();
		window.session().run(QStringLiteral("sim.stop"));
	}

	// stardelta-star.png and stardelta-delta.png: the star-delta example after S1, in star with T1 about half way, then
	// in delta.
	TEST_FUNCTION(starDelta)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("stardelta")));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView& view = window.sheetView();
		fitView(view);
		TEST_ASSERT(startSimulation(window));
		view.setFlowVisible(true);
		TEST_ASSERT(ExampleTestHelpers::switchOnQ0(window.session()));
		TEST_ASSERT(tap(window, view, anyTagged(window, QStringLiteral("S1"))));
		TEST_ASSERT(advance(window, 1.3));
		TEST_ASSERT(flag(window, QStringLiteral("K2.on")));
		fitView(view);
		TEST_ASSERT(saveWindow(window, QStringLiteral("stardelta-star")));
		TEST_ASSERT(advance(window, 3.0));
		TEST_ASSERT(flag(window, QStringLiteral("K3.on")) && !flag(window, QStringLiteral("K2.on")));
		fitView(view);
		TEST_ASSERT(saveWindow(window, QStringLiteral("stardelta-delta")));
		window.session().run(QStringLiteral("sim.stop"));
	}

	// simulation-scope.png (T-173): the star-delta example after S1 and the change to delta, the Scope panel below the
	// sheet with K1, K2, K3, T1 and M1.mode, cursor 1 on K1 pulling in and cursor 2 on K3 (Δt about 3 s).
	TEST_FUNCTION(simulationScope)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("stardelta")));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView& view = window.sheetView();
		TEST_ASSERT(startSimulation(window));
		for (const char* signal : { "K1.output", "K2.output", "K3.output", "T1.output", "M1.mode" })
			TEST_ASSERT(window.session().run(QStringLiteral("scope.add"), { { "signal", QString::fromLatin1(signal) } }).ok);
		QDockWidget* scopeDock = dock(window, QStringLiteral("scope"));
		TEST_ASSERT(scopeDock && scopeDock->isVisible());
		if (scopeDock)
			window.resizeDocks({ scopeDock }, { 260 }, Qt::Vertical);
		settle();
		fitView(view);
		TEST_ASSERT(ExampleTestHelpers::switchOnQ0(window.session()));
		TEST_ASSERT(tap(window, view, anyTagged(window, QStringLiteral("S1"))));
		TEST_ASSERT(advance(window, 4.0));
		ScopePanel& scope = window.scopePanel();
		scope.setTimeWindow(5.0);
		const std::shared_ptr<const Frame> frame = window.session().context().runner->frame();
		const Project& project = window.session().context().project;
		for (int cursor = 0; cursor < 2; ++cursor)
		{
			const Trace* trace = frame->trace(signalFromText(project, project.root, cursor == 0 ? QStringLiteral("K1.output") : QStringLiteral("K3.output")).ref);
			if (trace)
				for (const TracePoint& point : *trace)
					if (point.value == LiteralValue(true))
					{
						scope.setCursor(cursor, point.time);
						break;
					}
		}
		TEST_ASSERT(scope.delta().has_value());
		scope.refresh();
		settle();
		fitView(view);
		TEST_ASSERT(saveWindow(window, QStringLiteral("simulation-scope")));
		window.session().run(QStringLiteral("sim.stop"));
	}

	// stardelta-protection-scope.png (T-174): the documentation example's Power sheet after the overload trip of Q0;
	// the Scope panel below with the seven saved lanes (window All): star, delta and Q0.tripped about 200 s after
	// M1.load was raised to 1.5.
	TEST_FUNCTION(starDeltaProtection)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView* view = M4TestHelpers::showSheet(window, QStringLiteral("Power"));
		TEST_ASSERT(view != nullptr);
		if (!view)
			return;
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.scope"), { { "visible", true } }).ok);
		QDockWidget* scopeDock = dock(window, QStringLiteral("scope"));
		TEST_ASSERT(scopeDock && scopeDock->isVisible());
		if (scopeDock)
			window.resizeDocks({ scopeDock }, { 330 }, Qt::Vertical);
		TEST_ASSERT(startSimulation(window));
		ProjectSession& session = window.session();
		for (const char* target : { "F1.switchManual", "Q0.switchManual" })
		{
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true } }).ok);
			TEST_ASSERT(advance(window, 0.01));
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", false } }).ok);
		}
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(advance(window, 0.1));
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", false } }).ok);
		TEST_ASSERT(advance(window, 3.9));
		TEST_ASSERT(session.run(QStringLiteral("sim.setParameter"), { { "target", "M1" }, { "key", "load" }, { "value", 1.5 } }).ok);
		TEST_ASSERT(advance(window, 211.0));
		TEST_ASSERT(session.run(QStringLiteral("query.signal"), { { "signal", "Q0.tripped" } }).data.toBool());
		window.scopePanel().refresh();
		settle(10);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.fitPage")).ok);
		TEST_ASSERT(saveWindow(window, QStringLiteral("stardelta-protection-scope")));
		session.run(QStringLiteral("sim.stop"));
	}

	// simulation-tunable.png (T-181): the documentation example running in delta, Power sheet; M1 selected and its
	// Load raised to 1.5 in the Properties panel while the simulation runs (the spin box is editable, the other
	// parameters are greyed out).
	TEST_FUNCTION(simulationTunable)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library", "properties" }));
		TEST_ASSERT(M4TestHelpers::showSheet(window, QStringLiteral("Power")) != nullptr);
		TEST_ASSERT(startSimulation(window));
		ProjectSession& session = window.session();
		for (const char* target : { "F1.switchManual", "Q0.switchManual" })
		{
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true } }).ok);
			TEST_ASSERT(advance(window, 0.01));
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", false } }).ok);
		}
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(advance(window, 0.1));
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", false } }).ok);
		TEST_ASSERT(advance(window, 3.9));
		const Id motor = anyTagged(window, QStringLiteral("M1"));
		TEST_ASSERT(motor != 0);
		session.setSelection({ motor });
		QDoubleSpinBox* load = DevicesUiTestHelpers::waitFind<QDoubleSpinBox>(QStringLiteral("properties.parameter.load"));
		TEST_ASSERT(load != nullptr && load->isEnabled());
		if (load)
			load->setValue(1.5);
		TEST_ASSERT(advance(window, 1.0));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.fitPage")).ok);
		settle(10);
		TEST_ASSERT(saveWindow(window, QStringLiteral("simulation-tunable")));
		session.run(QStringLiteral("sim.stop"));
	}

	// phasors.png (T-177): the documentation example's Power sheet (Fit Page) running in delta after F1, Q0 and S1;
	// M1 selected, the Phasors panel on the right (tabbed with Properties) with M1's winding voltages against N and its
	// line currents.
	TEST_FUNCTION(phasors)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library" }));
		TEST_ASSERT(M4TestHelpers::showSheet(window, QStringLiteral("Power")) != nullptr);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.phasor"), { { "visible", true } }).ok);
		QApplication::processEvents();	// joins the Properties panel's place on its first show
		QDockWidget* phasorDock = dock(window, QStringLiteral("phasor"));
		TEST_ASSERT(phasorDock && phasorDock->isVisible());
		if (phasorDock)
			window.resizeDocks({ phasorDock }, { 460 }, Qt::Horizontal);
		TEST_ASSERT(startSimulation(window));
		ProjectSession& session = window.session();
		for (const char* target : { "F1.switchManual", "Q0.switchManual" })
		{
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true } }).ok);
			TEST_ASSERT(advance(window, 0.01));
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", false } }).ok);
		}
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(advance(window, 0.1));
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", false } }).ok);
		TEST_ASSERT(advance(window, 3.9));
		const Id motor = anyTagged(window, QStringLiteral("M1"));
		TEST_ASSERT(motor != 0);
		session.setSelection({ motor });
		TEST_ASSERT(advance(window, 0.1));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.fitPage")).ok);
		settle(10);
		window.phasorPanel().refresh();
		TEST_ASSERT(window.phasorPanel().shownCount(Phasor::Kind::Current) > 0);
		settle();
		TEST_ASSERT(saveWindow(window, QStringLiteral("phasors")));
		session.run(QStringLiteral("sim.stop"));
	}

	// protection-trip.png (T-185): the documentation example's Power sheet (zoomed to the feeder) with Pause When > On a protection
	// trip set; F1, Q0 and S1 on, M1.load raised to 1.5 in delta: the run pauses on the step Q0 trips thermally (status
	// bar "paused at condition"), the Messages panel below names the release and the current.
	TEST_FUNCTION(protectionTrip)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "messages" }));
		SheetView* power = M4TestHelpers::showSheet(window, QStringLiteral("Power"));
		TEST_ASSERT(power != nullptr);
		ProjectSession& session = window.session();
		TEST_ASSERT(session.run(QStringLiteral("sim.pauseWhen"), { { "protectionTrip", true } }).ok);
		TEST_ASSERT(startSimulation(window));
		for (const char* target : { "F1.switchManual", "Q0.switchManual" })
		{
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true } }).ok);
			TEST_ASSERT(advance(window, 0.01));
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", false } }).ok);
		}
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(advance(window, 0.1));
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", false } }).ok);
		TEST_ASSERT(advance(window, 3.9));
		TEST_ASSERT(session.run(QStringLiteral("sim.setParameter"), { { "target", "M1" }, { "key", "load" }, { "value", 1.5 } }).ok);
		// One advance: the condition stops it on the step of the trip (a second advance would run on past it).
		const CommandResult advanced = session.run(QStringLiteral("sim.advance"), { { "seconds", 300.0 } });
		TEST_ASSERT_M(advanced.ok && advanced.data.toDouble() < 250.0, std::to_string(advanced.data.toDouble()));
		settle(10);
		TEST_ASSERT(session.run(QStringLiteral("query.signal"), { { "signal", "Q0.tripped" } }).data.toBool());
		TEST_ASSERT(session.run(QStringLiteral("query.pauseWhen")).data.toMap().contains(QStringLiteral("hit")));
		// Zoomed to the tripped Q0 and the main contactor Q1 below it, with the mains above (T-187): Q0's trip indicator
		// and setting are readable. The motor sits three rows lower; a view down to it (or the whole feeder, or the page)
		// draws them too small, the Messages panel names it.
		const Definition* root = rootBlock(window);
		TEST_ASSERT(root != nullptr);
		if (!root || !power)
			return;
		const Id sheet = power->sheet();
		std::vector<Id> feeder;
		for (const QString tag : { QStringLiteral("Q0"), QStringLiteral("Q1") })
		{
			const Id driver = tagged(window, tag, true, sheet);
			if (const Id id = driver ? driver : tagged(window, tag, false, sheet))
				feeder.push_back(id);
		}
		TEST_COMPARE(feeder.size(), std::size_t(2));
		showArea(*power, boundsOf(window, *root, feeder).adjusted(-8, -5, 12, 3));
		tidyWindow(window);
		if (QWidget* frame = window.findChild<QWidget*>(QStringLiteral("focusFrame")))
			frame->hide();	// the sheet pane's focus frame stays on here after the jump to the Power sheet
		TEST_ASSERT(saveWidget(&window, QStringLiteral("protection-trip")));
		session.run(QStringLiteral("sim.stop"));
		session.run(QStringLiteral("sim.clearPauseWhen"));
	}

	// ac-measurement.png (T-185): a new project on mains 1~ 230 V: R1 (100 ohm) and the inductor R2 (0.1 H, 1 ohm; tag
	// letter R after IEC 81346-2) in series behind the ammeter P1 and the current path of the wattmeter P2; the
	// voltmeter P3 across R1, the multimeter P4 (V AC) across R2. Simulating, the symbols read 2.17 A, 478 W, 217 V and 68.3 V; R2 selected, the Properties panel shows
	// its Power group (scrolled down to cos phi).
	TEST_FUNCTION(acMeasurement)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "properties" }));
		ProjectSession& session = window.session();
		// X1 (20,24): L (22,22), N (22,24); P1 (28,24): + (28,22), - (28,26); P2 (28,32): I+ (28,30), I- (28,34),
		// U+ (26,31), U- (26,33); R1 (28,40): (28,38), (28,42); R2 (28,46): (28,44), (28,48); P3 (34,40): + (34,38),
		// - (34,42); P4 (40,46): V/Ohm (40,44), COM (40,48).
		const std::vector<Id> parts{
			M4TestHelpers::place(session, QStringLiteral("Mains 1/N/PE 230 V"), 20, 24),
			M4TestHelpers::place(session, QStringLiteral("Ammeter"), 28, 24),
			M4TestHelpers::place(session, QStringLiteral("Wattmeter 1~"), 28, 32),
			M4TestHelpers::place(session, QStringLiteral("Resistor"), 28, 40),
			M4TestHelpers::place(session, QStringLiteral("Inductor"), 28, 46),
			M4TestHelpers::place(session, QStringLiteral("Voltmeter"), 34, 40),
			M4TestHelpers::place(session, QStringLiteral("Multimeter"), 40, 46),
		};
		for (const Id id : parts)
			TEST_ASSERT(id != 0);
		const Definition* root = rootBlock(window);
		if (!root || std::find(parts.begin(), parts.end(), Id(0)) != parts.end())
			return;
		const std::vector<std::vector<QPoint>> wires{
			{ QPoint(22, 22), QPoint(28, 22) },
			{ QPoint(28, 26), QPoint(28, 30) },
			{ QPoint(26, 31), QPoint(26, 26), QPoint(28, 26) },
			{ QPoint(28, 34), QPoint(28, 38) },
			{ QPoint(26, 33), QPoint(26, 48), QPoint(28, 48) },
			{ QPoint(28, 38), QPoint(34, 38) },
			{ QPoint(28, 42), QPoint(28, 44) },
			{ QPoint(28, 42), QPoint(34, 42) },
			{ QPoint(28, 44), QPoint(40, 44) },
			{ QPoint(28, 48), QPoint(40, 48) },
			{ QPoint(28, 48), QPoint(28, 50), QPoint(24, 50), QPoint(24, 24), QPoint(22, 24) },
		};
		for (const std::vector<QPoint>& points : wires)
			TEST_ASSERT(M4TestHelpers::addWire(session, points));
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", qulonglong(parts[6]) }, { "key", "mode" }, { "value", 1.0 } }).ok);
		session.setSelection({});
		// Tight around the parts (T-187): the larger zoom makes the wattmeter's close pin names (U+ I+, U- I-) easier to read.
		showArea(window.sheetView(), boundsOf(window, *root, parts).adjusted(-2, -1, 5, 2));
		TEST_ASSERT(startSimulation(window));
		TEST_ASSERT(advance(window, 0.5));
		const double expected = 230.0 / std::hypot(101.0, 2 * std::acos(-1.0) * 50 * 0.1);	// 2.174 A
		const double current = session.run(QStringLiteral("query.signal"), { { "signal", "P1.value" } }).data.toDouble();
		TEST_ASSERT_M(std::abs(current - expected) < 1e-3, std::to_string(current));
		const double power = session.run(QStringLiteral("query.signal"), { { "signal", "P2.value" } }).data.toDouble();
		TEST_ASSERT_M(std::abs(power - expected * expected * 101.0) < 0.1, std::to_string(power));	// 477.6 W
		session.setSelection({ parts[4] });
		TEST_ASSERT(advance(window, 0.1));
		settle(10);
		// The Power group (P, Q, S, cos phi) is at the end of the panel: scrolled down so its last row shows (T-187).
		QScrollArea* scroll = window.propertiesPanel().findChild<QScrollArea*>();
		TEST_ASSERT(scroll != nullptr);
		if (scroll)
			scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
		settle();
		TEST_ASSERT(saveWindow(window, QStringLiteral("ac-measurement")));
		session.run(QStringLiteral("sim.stop"));
	}

	// doc-sheet-frame.png: the documentation example's Power sheet, Fit Page.
	TEST_FUNCTION(docSheetFrame)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library" }));
		// All three sheets opened once, so that their tabs show; the Power sheet in front.
		TEST_ASSERT(M4TestHelpers::showSheet(window, QStringLiteral("Control")) != nullptr);
		TEST_ASSERT(M4TestHelpers::showSheet(window, QStringLiteral("Lamps")) != nullptr);
		TEST_ASSERT(M4TestHelpers::showSheet(window, QStringLiteral("Power")) != nullptr);
		settle(10);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.fitPage")).ok);
		TEST_ASSERT(saveWindow(window, QStringLiteral("doc-sheet-frame")));
	}

	// doc-contact-mirror.png: the Control sheet zoomed to the coils and their mirrors; Q1 selected (mirror linked).
	TEST_FUNCTION(docContactMirror)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView* view = M4TestHelpers::showSheet(window, QStringLiteral("Control"));
		TEST_ASSERT(view != nullptr);
		const Definition* root = rootBlock(window);
		if (!view || !root)
			return;
		const Id sheet = view->sheet();
		std::vector<Id> coils;
		for (const QString tag : { QStringLiteral("Q1"), QStringLiteral("K1") })
			if (const Id coil = tagged(window, tag, true, sheet))
				coils.push_back(coil);
		TEST_COMPARE(coils.size(), std::size_t(2));
		if (coils.empty())
			return;
		QRectF area = boundsOf(window, *root, coils);
		for (Id coil : coils)
			if (const std::optional<InstanceLabel> mirror = LabelDragTestHelpers::labelOf(window, coil, QStringLiteral("xref")))
				area = area.united(mirror->box);
		showArea(*view, area.adjusted(-4, -3, 4, 2));
		window.session().setSelection({ coils.front() });
		TEST_ASSERT(saveWindow(window, QStringLiteral("doc-contact-mirror")));
	}

	// doc-sheet-properties.png: the Power sheet with nothing selected; the Properties panel shows the sheet and project.
	TEST_FUNCTION(docSheetProperties)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library", "properties" }));
		TEST_ASSERT(M4TestHelpers::showSheet(window, QStringLiteral("Power")) != nullptr);
		window.session().setSelection({});
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.fitPage")).ok);
		TEST_ASSERT(saveWindow(window, QStringLiteral("doc-sheet-properties")));
	}

	// doc-device-properties.png: the Properties panel with the documentation example's main contactor coil Q1.
	TEST_FUNCTION(docDeviceProperties)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library", "properties" }));
		SheetView* view = M4TestHelpers::showSheet(window, QStringLiteral("Control"));
		TEST_ASSERT(view != nullptr);
		const Id q1 = tagged(window, QStringLiteral("Q1"), true);
		TEST_ASSERT(q1 != 0);
		window.session().setSelection({ q1 });
		TEST_ASSERT(DevicesUiTestHelpers::waitFind<QLineEdit>(QStringLiteral("properties.tag")) != nullptr);
		TEST_ASSERT(saveWidget(dock(window, QStringLiteral("properties")), QStringLiteral("doc-device-properties")));
	}

	// doc-renumber.png: Tools > Devices > Renumber over the documentation example, whole block, "Q, K". Two tags are
	// changed first (Q2 -> Q5, Q3 -> Q2) so that the preview has something to show.
	TEST_FUNCTION(docRenumber)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library" }));
		TEST_ASSERT(M4TestHelpers::showSheet(window, QStringLiteral("Power")) != nullptr);
		const Definition* root = rootBlock(window);
		TEST_ASSERT(root != nullptr);
		if (!root)
			return;
		const auto deviceId = [&](const QString& tag) -> qulonglong {
			for (const Device& device : rootBlock(window)->devices())
				if (device.tag == tag)
					return qulonglong(device.id());
			return 0;
		};
		TEST_ASSERT(window.session().run(QStringLiteral("edit.setTag"), { { "device", deviceId(QStringLiteral("Q2")) }, { "tag", "Q5" } }).ok);
		TEST_ASSERT(window.session().run(QStringLiteral("edit.setTag"), { { "device", deviceId(QStringLiteral("Q3")) }, { "tag", "Q2" } }).ok);
		RenumberDialog* dialog = OutputUiTestHelpers::openDialog<RenumberDialog>(window, QStringLiteral("dialog.renumber"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(OutputUiTestHelpers::choose(*dialog, QStringLiteral("dialog.renumber.scope"), QStringLiteral("block")));
		QLineEdit* letters = dialog->findChild<QLineEdit*>(QStringLiteral("dialog.renumber.letters"));
		TEST_ASSERT(letters != nullptr);
		if (letters)
		{
			letters->setText(QStringLiteral("Q, K"));
			emit letters->textEdited(letters->text());
			emit letters->editingFinished();
		}
		settle();
		TEST_ASSERT(saveWidget(dialog, QStringLiteral("doc-renumber")));
		closeDialog(dialog);
	}

	// doc-labels.png: the Power sheet zoomed to the potentials and the page references L+ / M- with their partners.
	TEST_FUNCTION(docLabels)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView* view = M4TestHelpers::showSheet(window, QStringLiteral("Power"));
		const Definition* root = rootBlock(window);
		const Sheet* sheet = view && root ? root->sheet(view->sheet()) : nullptr;
		TEST_ASSERT(sheet != nullptr);
		if (!sheet)
			return;
		QRectF area;
		for (const Label& label : sheet->labels())
			if (label.position.x() >= 90 && label.position.y() < 60)	// the potentials top right and the page references below them
				area = area.united(QRectF(QPointF(label.position), QSizeF(0.01, 0.01)));
		TEST_ASSERT(!area.isEmpty());
		showArea(*view, area.adjusted(-6, -3, 12, 4));
		TEST_ASSERT(saveWindow(window, QStringLiteral("doc-labels")));
	}

	// doc-move-label.png: S1's tag dragged away on the Control sheet, S1 selected (dashed link), and the right-click
	// menu on the moved tag with Reset Label Position.
	TEST_FUNCTION(docMoveLabel)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView* view = M4TestHelpers::showSheet(window, QStringLiteral("Control"));
		TEST_ASSERT(view != nullptr);
		const Id s1 = anyTagged(window, QStringLiteral("S1"));
		const Definition* root = rootBlock(window);
		TEST_ASSERT(s1 != 0 && root != nullptr);
		if (!view || !s1 || !root)
			return;
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(s1) }, { "key", "tag" }, { "x", -5 }, { "y", -2 } }).ok);
		showArea(*view, boundsOf(window, *root, { s1 }).adjusted(-14, -8, 14, 8));
		window.session().setSelection({ s1 });
		settle();
		const std::optional<InstanceLabel> tag = LabelDragTestHelpers::labelOf(window, s1, QStringLiteral("tag"));
		SelectTool* tool = dynamic_cast<SelectTool*>(&view->tool());
		TEST_ASSERT(tag.has_value() && tool != nullptr);
		if (!tag || !tool)
			return;
		const QPointF at = view->toViewport(tag->box.center());
		std::unique_ptr<QMenu> menu(tool->contextMenu(*view, at));
		TEST_ASSERT(menu && !menu->actions().isEmpty() && menu->actions().front()->objectName() == QStringLiteral("sheet.menu.resetLabel"));
		if (!menu)
			return;
		settle();
		// The menu left of the moved tag, so that the part and the dashed link stay visible.
		const QPoint corner = view->toViewport(tag->box.topLeft()).toPoint();
		const QImage image = withMenu(window, *menu, view->mapToGlobal(corner - QPoint(menu->sizeHint().width() + 6, 0)));
		TEST_ASSERT(save(image, QStringLiteral("doc-move-label")));
	}

	// doc-net-highlight.png: the Control sheet with the L+ net highlighted.
	TEST_FUNCTION(docNetHighlight)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView* view = M4TestHelpers::showSheet(window, QStringLiteral("Control"));
		const Definition* root = rootBlock(window);
		const Sheet* sheet = view && root ? root->sheet(view->sheet()) : nullptr;
		TEST_ASSERT(sheet != nullptr);
		if (!sheet)
			return;
		// The net feeding K1's coil (after S1 and the holding contact): the wire ending on its pin A1.
		const Id k1 = tagged(window, QStringLiteral("K1"), true, sheet->id());
		const QPoint a1 = pin(window, k1, QStringLiteral("A1"));
		Id wire = 0;
		for (const Wire& candidate : sheet->wires())
			if (!candidate.points.empty() && (candidate.points.front() == a1 || candidate.points.back() == a1))
				wire = candidate.id();
		TEST_ASSERT(wire != 0);
		TEST_ASSERT(view->highlightNet(wire));
		const SheetNet* net = view->netHighlight();
		TEST_ASSERT(net != nullptr);
		if (!net)
			return;
		QRectF area;
		for (Id id : net->wires)
			for (const Wire& candidate : sheet->wires())
				if (candidate.id() == id)
					for (const QPoint& point : candidate.points)
						area = area.united(QRectF(QPointF(point), QSizeF(0.01, 0.01)));
		showArea(*view, area.adjusted(-8, -6, 8, 6));
		TEST_ASSERT(saveWindow(window, QStringLiteral("doc-net-highlight")));
		view->clearNetHighlight();
	}

	// export-dialog.png and export-reports-dialog.png: the two export dialogs over the documentation example.
	TEST_FUNCTION(exportDialogs)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		ExportDialog* dialog = OutputUiTestHelpers::openDialog<ExportDialog>(window, QStringLiteral("dialog.export"));
		TEST_ASSERT(dialog != nullptr);
		if (dialog)
		{
			TEST_ASSERT(OutputUiTestHelpers::choose(*dialog, QStringLiteral("dialog.export.format"), QStringLiteral("pdf")));
			TEST_ASSERT(OutputUiTestHelpers::choose(*dialog, QStringLiteral("dialog.export.scope"), QStringLiteral("all")));
			QCheckBox* reports = dialog->findChild<QCheckBox*>(QStringLiteral("dialog.export.reports"));
			TEST_ASSERT(reports != nullptr);
			if (reports)
				reports->setChecked(true);
			if (QLineEdit* file = dialog->findChild<QLineEdit*>(QStringLiteral("dialog.export.file")))
				file->setText(QStringLiteral("C:\\Projects\\Star-delta starter.pdf"));
			TEST_ASSERT(saveWidget(dialog, QStringLiteral("export-dialog")));
			closeDialog(dialog);
		}
		ReportExportDialog* reports = OutputUiTestHelpers::openDialog<ReportExportDialog>(window, QStringLiteral("dialog.exportReports"));
		TEST_ASSERT(reports != nullptr);
		if (reports)
		{
			TEST_ASSERT(OutputUiTestHelpers::choose(*reports, QStringLiteral("dialog.exportReports.kind"), QStringLiteral("all")));
			TEST_ASSERT(OutputUiTestHelpers::choose(*reports, QStringLiteral("dialog.exportReports.format"), QStringLiteral("xlsx")));
			TEST_ASSERT(OutputUiTestHelpers::choose(*reports, QStringLiteral("dialog.exportReports.grouping"), QStringLiteral("article")));
			if (QLineEdit* file = reports->findChild<QLineEdit*>(QStringLiteral("dialog.exportReports.file")))
				file->setText(QStringLiteral("C:\\Projects\\Star-delta starter.xlsx"));
			TEST_ASSERT(saveWidget(reports, QStringLiteral("export-reports-dialog")));
			closeDialog(reports);
		}
	}

	// pdf-bom-page.png: page 4 (the BOM) of the documentation example as file.exportPng writes it, about 1600 px wide
	// (97 dpi on A3 landscape).
	TEST_FUNCTION(pdfBomPage)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString file = dir.filePath(QStringLiteral("doc.png"));
		TEST_ASSERT(window.session().run(QStringLiteral("file.exportPng"), { { "file", file }, { "scope", "all" }, { "reports", true }, { "dpi", 97 }, { "language", "en" } }).ok);
		QImage page(dir.filePath(QStringLiteral("doc-4.png")));
		TEST_ASSERT(!page.isNull());
		TEST_MESSAGE(QStringLiteral("BOM page %1 x %2").arg(page.width()).arg(page.height()).toStdString());
		page.setDevicePixelRatio(1);
		TEST_ASSERT(save(page.convertToFormat(QImage::Format_RGB32), QStringLiteral("pdf-bom-page")));
	}

	// blocks-nested-example.png: the nested example's root in edit mode, fitted, the Project panel in front.
	TEST_FUNCTION(blocksNestedExample)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("nested")));
		TEST_ASSERT(showPanels(window, { "library", "project" }, true));
		fitView(window.sheetView());
		TEST_ASSERT(saveWindow(window, QStringLiteral("blocks-nested-example")));
	}

	// blocks-breadcrumb.png: inside A1 and then its Timer stage A3; the breadcrumb at the top left.
	TEST_FUNCTION(blocksBreadcrumb)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		M3TestHelpers::Nested ids;
		TEST_ASSERT(M3TestHelpers::openNested(window, ids));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView& view = window.sheetView();
		TEST_ASSERT(view.enterInstance(ids.a1));
		settle();
		TEST_ASSERT(window.sheetView().enterInstance(ids.a3));
		settle();
		fitView(window.sheetView());
		TEST_MESSAGE("breadcrumb: " + window.sheetView().breadcrumbText().toStdString());
		TEST_ASSERT(saveWindow(window, QStringLiteral("blocks-breadcrumb")));
	}

	// blocks-create-from-selection.png: the latch with the start and stop buttons (S1, S2 and the wire between them)
	// selected, as in the tutorial and the blocks video, and the context menu with Create Block from Selection on S2.
	TEST_FUNCTION(blocksCreateFromSelection)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView& view = window.sheetView();
		fitView(view);
		const Definition* root = rootBlock(window);
		const Id start = anyTagged(window, QStringLiteral("S1"));
		const Id stop = anyTagged(window, QStringLiteral("S2"));
		TEST_ASSERT(root && start && stop);
		if (!root || !start || !stop)
			return;
		// The two buttons and the wires between them (both ends on their pins or between them).
		const QRectF branch = boundsOf(window, *root, { start, stop });
		std::vector<Id> selection{ start, stop };
		for (const Sheet& sheet : root->sheets())
			for (const Wire& wire : sheet.wires())
			{
				bool inside = !wire.points.empty();
				for (const QPoint& point : wire.points)
					inside = inside && branch.adjusted(-0.5, -0.5, 0.5, 0.5).contains(QPointF(point));
				if (inside)
					selection.push_back(wire.id());
			}
		window.session().setSelection(selection);
		settle();
		SelectTool* tool = dynamic_cast<SelectTool*>(&view.tool());
		const std::optional<QPointF> at = view.viewportPosition(stop);
		TEST_ASSERT(tool && at);
		if (!tool || !at)
			return;
		std::unique_ptr<QMenu> menu(tool->contextMenu(view, *at));
		bool offered = false;
		for (QAction* action : menu ? menu->actions() : QList<QAction*>())
			offered = offered || action->objectName() == QStringLiteral("block.fromSelection");
		TEST_ASSERT_M(offered, "the menu offers Create Block from Selection");
		if (!menu)
			return;
		TEST_ASSERT(save(withMenu(window, *menu, view.mapToGlobal(at->toPoint() + QPoint(4, 4))), QStringLiteral("blocks-create-from-selection")));
	}

	// blocks-parameters.png: Block > Parameters of Delayed light (inside A1).
	TEST_FUNCTION(blocksParameters)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		M3TestHelpers::Nested ids;
		TEST_ASSERT(M3TestHelpers::openNested(window, ids));
		TEST_ASSERT(window.sheetView().enterInstance(ids.a1));
		settle();
		BlockParametersDialog* dialog = OutputUiTestHelpers::openDialog<BlockParametersDialog>(window, QStringLiteral("dialog.blockParameters"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(saveWidget(dialog, QStringLiteral("blocks-parameters")));
		closeDialog(dialog);
	}

	// blocks-split-view.png (1600 x 900): the nested example simulating, both switches on, split: A1 left, A2 right.
	TEST_FUNCTION(blocksSplitView)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, kWideWindowSize));
		M3TestHelpers::Nested ids;
		TEST_ASSERT(M3TestHelpers::openNested(window, ids));
		TEST_ASSERT(showPanels(window, { "library" }));
		SheetView* left = &window.sheetView();
		left->fit();
		TEST_ASSERT(startSimulation(window));
		TEST_ASSERT(clickOn(*left, ids.s1));
		TEST_ASSERT(clickOn(*left, ids.s2));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.split")).ok);
		settle();
		SheetView* right = &window.sheetView();
		TEST_ASSERT(right != left);
		TEST_ASSERT(left->enterInstance(ids.a1));
		TEST_ASSERT(right->enterInstance(ids.a2));
		settle();
		left->fit();
		right->fit();
		TEST_ASSERT(advance(window, 3.0));
		TEST_ASSERT(saveWindow(window, QStringLiteral("blocks-split-view")));
		window.session().run(QStringLiteral("sim.stop"));
	}

	// symbol-editor-new-part.png, symbol-editor.png and symbol-editor-rules.png: the New Part dialog filled in (then
	// cancelled), the Buzzer drawn (circle body, sound lines) in its editor, then the circle's fill rule with "on"
	// ticked in the preview.
	TEST_FUNCTION(symbolEditor)
	{
		DOC_SHOT_START;
		using namespace SymbolEditorPagesTestHelpers;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));

		// The dialog, filled in, grabbed and cancelled.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("dialog.newPart"), { { "behaviour", "Load" }, { "standard", "IEC" } }).ok);
		NewPartDialog* dialog = UnitTest::Gui::find<NewPartDialog>(QStringLiteral("dialog.newPart"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(&dialog->nameField(), QStringLiteral("Buzzer")));
		TEST_COMPARE(dialog->categoryBox().currentText(), QStringLiteral("custom"));
		TEST_ASSERT(saveWidget(dialog, QStringLiteral("symbol-editor-new-part")));
		closeDialog(dialog);

		// The part and its editor; the plain body replaced by a circle, three sound lines right of it.
		const QUuid part = newPart(window, QStringLiteral("Buzzer"), QStringLiteral("Load"));
		TEST_ASSERT(!part.isNull());
		SymbolEditor* editor = openEditor(window, part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		settle();
		SheetView& canvas = editor->canvas();
		M4TestHelpers::showPoint(canvas, QPointF(0, 0));
		selectShape(*editor, 0);	// the rectangle body of the plain symbol
		TEST_ASSERT(editor->deleteSelection());
		const int circle = drawCircle(window, *editor, QPointF(0, 0));
		TEST_ASSERT(circle >= 0);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("symbol.line"))));
		SymbolEditorTestHelpers::dragGrid(canvas, QPointF(1.4, -0.6), QPointF(2.0, -1.2));
		SymbolEditorTestHelpers::dragGrid(canvas, QPointF(1.5, 0), QPointF(2.3, 0));
		SymbolEditorTestHelpers::dragGrid(canvas, QPointF(1.4, 0.6), QPointF(2.0, 1.2));
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("symbol.select"))));
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("symbol.fitBounds"))));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		showPanels(window, { "library", "properties" });
		window.setActivePage(editor);
		canvas.setFocus(Qt::OtherFocusReason);
		M4TestHelpers::showPoint(canvas, QPointF(0.5, 0));
		canvas.setZoom(3, QPointF(canvas.width(), canvas.height()) / 2);
		canvas.setOrigin(QPointF(0.5, 0) - QPointF(canvas.width(), canvas.height()) / 2 / canvas.pixelsPerGrid());
		TEST_ASSERT(showEditorPage(*editor, QStringLiteral(".page.symbol")));
		editor->setSelection({});
		window.resize(kWindowSize);	// the Properties dock with the editor's pages may need more height (reported)
		settle();
		TEST_MESSAGE(QStringLiteral("symbol editor window %1 x %2").arg(window.width()).arg(window.height()).toStdString());
		TEST_ASSERT(saveWindow(window, QStringLiteral("symbol-editor")));

		// Rules: the circle selected, Add Rule (fill while "on"), "on" ticked in the preview.
		if (circle < 0)
			return;
		selectShape(*editor, std::size_t(circle));
		TEST_ASSERT(showEditorPage(*editor, QStringLiteral(".page.rules")));
		QPushButton* add = UnitTest::Gui::find<QPushButton>(editor->objectName() + QStringLiteral(".rules.add"));
		TEST_ASSERT(add && UnitTest::Gui::click(add));
		settle();
		QComboBox* signal = DevicesUiTestHelpers::waitFind<QComboBox>(editor->objectName() + QStringLiteral(".rules.state.0.signal"));
		if (signal && signal->currentText() != QStringLiteral("on"))
			TEST_ASSERT(pick(signal, signal->findText(QStringLiteral("on"))));
		QCheckBox* on = DevicesUiTestHelpers::waitFind<QCheckBox>(editor->objectName() + QStringLiteral(".rules.signal.on"));
		TEST_ASSERT_M(on != nullptr, "the preview's check box of the signal on");
		if (on)
			UnitTest::Gui::setChecked(on, true);
		window.resize(kWindowSize);
		settle(20);
		TEST_MESSAGE(QStringLiteral("rules window %1 x %2").arg(window.width()).arg(window.height()).toStdString());
		TEST_ASSERT(saveWindow(window, QStringLiteral("symbol-editor-rules")));
	}

	// libraries-component-browser.png and libraries-update.png: "Delayed light" of the nested example exported to
	// <temp>/my-blocks.csim, that folder a library folder; the browser shows the library group (the standard library
	// collapsed). Then a new project places the block (revision 2 by then), the library gets revision 3 with a change
	// note, and Tools > Library > Update from Library lists it.
	TEST_FUNCTION(libraries)
	{
		DOC_SHOT_START;
		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		QFile::remove(QDir(AppSettingsStore::directory()).filePath(QStringLiteral("libraryStay.json")));
		LibraryUiTestHelpers::LibraryFolders folders(QStringList{});
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		M3TestHelpers::Nested ids;
		TEST_ASSERT(M3TestHelpers::openNested(window, ids));
		const QString file = QDir(folder.path()).filePath(QStringLiteral("my-blocks.csim"));
		TEST_ASSERT(window.session().run(QStringLiteral("library.export"), { { "definition", M3TestHelpers::idText(ids.light) }, { "file", file } }).ok);
		TEST_ASSERT(bumpRevision(file, ids.light, 2, QStringLiteral("The lamp is an LED lamp now.")));
		AppSettingsStore::instance().setLibraryFolders({ folder.path() });
		TEST_ASSERT(showPanels(window, { "library" }));
		settle();
		window.componentBrowser().setSectionOpen(QStringLiteral("domain:electrical"), false);
		settle();
		QToolButton* tile = LibraryUiTestHelpers::libraryItem(window, ids.light);
		TEST_ASSERT(tile != nullptr);
		// The library holds the block and the parts it uses; only the block's category stays open.
		const QRegularExpression category(QStringLiteral("^componentBrowser\\.group\\.library\\.1\\.[^.]+$"));
		for (QWidget* section : window.componentBrowser().findChildren<QWidget*>(category))
			if (!tile || !section->isAncestorOf(tile))
				if (QToolButton* header = section->findChild<QToolButton*>(section->objectName() + QStringLiteral(".header")); header && header->isChecked())
					header->click();
		settle();
		TEST_ASSERT(saveWidget(dock(window, QStringLiteral("library")), QStringLiteral("libraries-component-browser")));

		// A project using revision 2, saved; the library at revision 3; opening the project offers the update.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.place"), { { "definition", M3TestHelpers::idText(ids.light) }, { "x", 40 }, { "y", 30 } }).ok);
		const QString project = QDir(folder.path()).filePath(QStringLiteral("consumer.csim"));
		TEST_ASSERT(window.session().run(QStringLiteral("file.save"), { { "path", project } }).ok);
		TEST_ASSERT(bumpRevision(file, ids.light, 3, QStringLiteral("Delay up to 10 s; a second lamp output.")));
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", project } }).ok);
		settle(10);
		UpdateFromLibraryDialog* dialog = LibraryUpdateUiTestHelpers::shownDialog(window);
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		dialog->list().expandAll();
		TEST_ASSERT(saveWidget(dialog, QStringLiteral("libraries-update")));
		closeDialog(dialog);
	}

	// keyboard-settings-shortcuts.png: File > Settings > Settings, group Shortcuts (answered with onNextWindow: the
	// dialog runs exec()).
	TEST_FUNCTION(keyboardSettings)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		bool shown = false;
		bool saved = false;
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			shown = SettingsTestHelpers::showGroup(dialog, QStringLiteral("Shortcuts"));
			settle();
			saved = saveWidget(dialog, QStringLiteral("keyboard-settings-shortcuts"));
			SettingsTestHelpers::closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.settings"))));
		TEST_ASSERT_M(shown, "the Shortcuts group");
		TEST_ASSERT(saved);
	}
	// parts-pushbutton-contacts.png: the latch with S1 set to three contacts NC, NO, NO in its one symbol
	// (edit.setContactTypes, T-221), zoomed to S1 and S2; the Properties panel shows S1 with its Contacts row at 3.
	TEST_FUNCTION(partsPushbuttonContacts)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));
		TEST_ASSERT(showPanels(window, { "library", "properties" }));
		TEST_ASSERT(window.session().run(QStringLiteral("edit.setContactTypes"), { { "instance", "S1" }, { "contacts", "nc,no,no" } }).ok);
		const Id s1 = anyTagged(window, QStringLiteral("S1"));
		const Id s2 = anyTagged(window, QStringLiteral("S2"));
		const Definition* root = rootBlock(window);
		TEST_ASSERT(s1 != 0 && s2 != 0 && root != nullptr);
		if (!s1 || !s2 || !root)
			return;
		showArea(window.sheetView(), boundsOf(window, *root, { s1, s2 }).adjusted(-6, -3, 6, 3));
		window.session().setSelection({ s1 });
		settle();
		QSpinBox* contacts = UnitTest::Gui::find<QSpinBox>(QStringLiteral("properties.contacts"));
		TEST_ASSERT(contacts != nullptr && contacts->value() == 3);
		TEST_ASSERT(saveWindow(window, QStringLiteral("parts-pushbutton-contacts")));
	}

	// parts-linked-contacts.png: a new project with Pushbutton NO S1 and an aux NO and an aux NC contact linked to it
	// (edit.bindDevice); S1 selected, so its contact mirror below it is highlighted.
	TEST_FUNCTION(partsLinkedContacts)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));
		ProjectSession& session = window.session();
		const Id s1 = M4TestHelpers::place(session, QStringLiteral("Pushbutton NO"), 26, 22);
		const Id no = M4TestHelpers::place(session, QStringLiteral("Aux contact NO"), 36, 22);
		const Id nc = M4TestHelpers::place(session, QStringLiteral("Aux contact NC"), 42, 22);
		TEST_ASSERT(s1 && no && nc);
		TEST_ASSERT(bindContact(window, no, QStringLiteral("S1")) && bindContact(window, nc, QStringLiteral("S1")));
		const Definition* root = rootBlock(window);
		if (!root)
			return;
		QRectF area = boundsOf(window, *root, { s1, no, nc });
		const std::optional<InstanceLabel> mirror = LabelDragTestHelpers::labelOf(window, s1, QStringLiteral("xref"));
		TEST_ASSERT_M(mirror.has_value(), "the contact mirror of S1");
		if (mirror)
			area = area.united(mirror->box);
		showArea(window.sheetView(), area.adjusted(-5, -3, 5, 3));
		session.setSelection({ s1 });
		TEST_ASSERT(saveWindow(window, QStringLiteral("parts-linked-contacts")));
	}

	// parts-lamp-colours.png: a new project, the DC supply G1 feeding six lamps in parallel, coloured red, green,
	// yellow, white, blue and orange (edit.setParameter colour), simulating: every lamp lit, with its glow.
	TEST_FUNCTION(partsLampColours)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, {}));
		ProjectSession& session = window.session();
		const Id g1 = M4TestHelpers::place(session, QStringLiteral("DC supply"), 20, 24);
		TEST_ASSERT(g1 != 0);
		const QPoint plus = pin(window, g1, QStringLiteral("L+"));
		const QPoint minus = pin(window, g1, QStringLiteral("M"));
		const int top = plus.y() - 3;
		const int bottom = minus.y() + 3;
		const QStringList colours{ "#e03131", "#2f9e44", "#fcc419", "#f8f9fa", "#1c7ed6", "#f76707" };
		std::vector<Id> lamps;
		QPoint lastTop(plus.x(), top);
		QPoint lastBottom(minus.x(), bottom);
		TEST_ASSERT(M4TestHelpers::addWire(session, { plus, lastTop }) && M4TestHelpers::addWire(session, { minus, lastBottom }));
		for (int k = 0; k < colours.size(); ++k)
		{
			const int x = 28 + 5 * k;
			const Id lamp = M4TestHelpers::place(session, QStringLiteral("Lamp"), x, 24);
			TEST_ASSERT(lamp != 0);
			if (!lamp)
				return;
			lamps.push_back(lamp);
			const QPoint a = pin(window, lamp, QStringLiteral("X1"));
			const QPoint c = pin(window, lamp, QStringLiteral("X2"));
			TEST_ASSERT(M4TestHelpers::addWire(session, { lastTop, QPoint(a.x(), top), a }));
			TEST_ASSERT(M4TestHelpers::addWire(session, { lastBottom, QPoint(c.x(), bottom), c }));
			lastTop = QPoint(a.x(), top);
			lastBottom = QPoint(c.x(), bottom);
			TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", qulonglong(lamp) }, { "key", "colour" }, { "value", colours[k] } }).ok);
		}
		session.setSelection({});
		const Definition* root = rootBlock(window);
		if (!root)
			return;
		std::vector<Id> all = lamps;
		all.push_back(g1);
		showArea(window.sheetView(), boundsOf(window, *root, all).adjusted(-3, -5, 3, 5));
		TEST_ASSERT(startSimulation(window));
		TEST_ASSERT(advance(window, 0.5));
		for (int k = 1; k <= int(lamps.size()); ++k)
			TEST_ASSERT_M(flag(window, QStringLiteral("P%1.on").arg(k)), "P" + std::to_string(k) + " lit");
		TEST_ASSERT(saveWindow(window, QStringLiteral("parts-lamp-colours")));
		session.run(QStringLiteral("sim.stop"));
	}

	// parts-new-parts.png: a new project with the parts of T-164 side by side: horn/buzzer, position switch NO and NC,
	// selector switch 0-I-II, three terminals of strip X1 (X1:1 to X1:3) and a socket outlet 1/N/PE.
	TEST_FUNCTION(partsNewParts)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));
		ProjectSession& session = window.session();
		std::vector<Id> parts{
			M4TestHelpers::place(session, QStringLiteral("Horn / buzzer"), 22, 24),
			M4TestHelpers::place(session, QStringLiteral("Position switch NO"), 29, 24),
			M4TestHelpers::place(session, QStringLiteral("Position switch NC"), 35, 24),
			M4TestHelpers::place(session, QStringLiteral("Selector switch 0-I-II"), 41, 24),
			M4TestHelpers::place(session, QStringLiteral("Terminal"), 51, 22),
			M4TestHelpers::place(session, QStringLiteral("Terminal"), 51, 24),
			M4TestHelpers::place(session, QStringLiteral("Terminal"), 51, 26),
			M4TestHelpers::place(session, QStringLiteral("Socket outlet 1/N/PE"), 59, 25),
		};
		for (const Id id : parts)
			TEST_ASSERT(id != 0);
		const Definition* root = rootBlock(window);
		if (!root || std::find(parts.begin(), parts.end(), Id(0)) != parts.end())
			return;
		TEST_COMPARE(root->terminal(session.context().project, { parts[6], 1 }), QString("3"));
		session.setSelection({});
		showArea(window.sheetView(), boundsOf(window, *root, parts).adjusted(-3, -3, 3, 3));
		TEST_ASSERT(saveWindow(window, QStringLiteral("parts-new-parts")));
	}

	// parts-protection.png: a new project with the protective devices side by side: MCB 1-pole, 1+N and 3-pole and the
	// motor protection switch 3-pole (T-165); below them the fuse 1-pole, the fuse switch-disconnector 3-pole, the RCDs
	// 1+N and 3+N and the thermal overload relay (T-171).
	TEST_FUNCTION(partsProtection)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));
		ProjectSession& session = window.session();
		std::vector<Id> parts{
			M4TestHelpers::place(session, QStringLiteral("MCB 1-pole"), 26, 24),
			M4TestHelpers::place(session, QStringLiteral("MCB 1+N"), 35, 24),
			M4TestHelpers::place(session, QStringLiteral("MCB 3-pole"), 46, 24),
			M4TestHelpers::place(session, QStringLiteral("Motor protection switch 3-pole"), 59, 24),
			M4TestHelpers::place(session, QStringLiteral("Fuse gG 1-pole"), 26, 34),
			M4TestHelpers::place(session, QStringLiteral("Fuse switch-disconnector 3-pole"), 33, 34),
			M4TestHelpers::place(session, QStringLiteral("RCD 2-pole (1+N)"), 47, 34),
			M4TestHelpers::place(session, QStringLiteral("RCD 4-pole (3+N)"), 61, 34),
			M4TestHelpers::place(session, QStringLiteral("Thermal overload relay"), 28, 44),
		};
		for (const Id id : parts)
			TEST_ASSERT(id != 0);
		const Definition* root = rootBlock(window);
		if (!root || std::find(parts.begin(), parts.end(), Id(0)) != parts.end())
			return;
		session.setSelection({});
		showArea(window.sheetView(), boundsOf(window, *root, parts).adjusted(-3, -3, 3, 3));
		TEST_ASSERT(saveWindow(window, QStringLiteral("parts-protection")));
	}

	// logic-component-browser.png, logic-function-blocks.png (T-210): the browser with the electrical parts collapsed
	// and the logic parts open (all four categories; then only Function blocks).
	TEST_FUNCTION(logicComponentBrowser)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, QSize(1280, 900)));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));
		ComponentBrowser& browser = window.componentBrowser();
		const QString logicKey = QStringLiteral("domain:logic");
		const QStringList categories{ QStringLiteral("logic.gates"), QStringLiteral("logic.operate"), QStringLiteral("logic.io"), QStringLiteral("logic.blocks") };
		browser.setSectionOpen(QStringLiteral("domain:electrical"), false);
		browser.setSectionOpen(logicKey, true);
		for (const QString& category : categories)
			browser.setSectionOpen(logicKey + QStringLiteral("/") + category, true);
		settle();
		QWidget* logic = browser.section(logicKey);
		TEST_ASSERT_M(logic != nullptr, "the logic section");
		TEST_ASSERT(browser.section(logicKey + QStringLiteral("/logic.blocks")) != nullptr);
		scrollTo(browser, logic);
		TEST_ASSERT(saveWidget(dock(window, QStringLiteral("library")), QStringLiteral("logic-component-browser")));
		for (const QString& category : categories)
			if (category != QStringLiteral("logic.blocks"))
				browser.setSectionOpen(logicKey + QStringLiteral("/") + category, false);
		settle();
		scrollTo(browser, logic);
		TEST_ASSERT(saveWidget(dock(window, QStringLiteral("library")), QStringLiteral("logic-function-blocks")));
		browser.setCollapsedSections({});
		settle();
	}

	// logic-and-gate.png (T-210): two logic switches on an AND gate with an indicator, simulating, both switches on:
	// the wires green, the indicator lit; K1 selected (the Properties panel shows its live pin values).
	TEST_FUNCTION(logicAndGate)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library", "properties" }));
		ProjectSession& session = window.session();
		const Id s1 = M4TestHelpers::place(session, QStringLiteral("Logic switch"), 20, 21);
		const Id s2 = M4TestHelpers::place(session, QStringLiteral("Logic switch"), 20, 27);
		const Id k1 = M4TestHelpers::place(session, QStringLiteral("AND (2 inputs)"), 32, 24);
		const Id p1 = M4TestHelpers::place(session, QStringLiteral("Indicator"), 42, 24);
		const Definition* root = rootBlock(window);
		TEST_ASSERT(s1 && s2 && k1 && p1 && root);
		if (!s1 || !s2 || !k1 || !p1 || !root)
			return;
		TEST_ASSERT(wirePins(window, s1, QStringLiteral("OUT"), k1, QStringLiteral("IN1")));
		TEST_ASSERT(wirePins(window, s2, QStringLiteral("OUT"), k1, QStringLiteral("IN2")));
		TEST_ASSERT(wirePins(window, k1, QStringLiteral("OUT"), p1, QStringLiteral("IN")));
		session.setSelection({});
		showArea(window.sheetView(), boundsOf(window, *root, { s1, s2, k1, p1 }).adjusted(-6, -5, 6, 5));
		TEST_ASSERT(startCommand(window));
		TEST_ASSERT(setInput(window, QStringLiteral("S1.switchManual"), true));
		TEST_ASSERT(setInput(window, QStringLiteral("S2.switchManual"), true));
		TEST_ASSERT(advance(window, 0.5));
		TEST_ASSERT_M(flag(window, QStringLiteral("P1.on")), "1 AND 1 lights P1");
		session.setSelection({ k1 });
		settle();
		TEST_ASSERT(saveWindow(window, QStringLiteral("logic-and-gate")));
		session.run(QStringLiteral("sim.stop"));
	}

	// logic-clock-scope.png (T-210): S1 enables the clock generator G1 (1 s) at 1 s; G1 drives the indicator P1. The
	// Scope shows G1.EN, G1.OUT and P1.on as bit lanes over the whole run (4.3 s).
	TEST_FUNCTION(logicClockScope)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));
		ProjectSession& session = window.session();
		const Id s1 = M4TestHelpers::place(session, QStringLiteral("Logic switch"), 20, 24);
		const Id g1 = M4TestHelpers::place(session, QStringLiteral("Clock generator with enable"), 30, 24);
		const Id p1 = M4TestHelpers::place(session, QStringLiteral("Indicator"), 40, 24);
		const Definition* root = rootBlock(window);
		TEST_ASSERT(s1 && g1 && p1 && root);
		if (!s1 || !g1 || !p1 || !root)
			return;
		TEST_ASSERT(wirePins(window, s1, QStringLiteral("OUT"), g1, QStringLiteral("EN")));
		TEST_ASSERT(wirePins(window, g1, QStringLiteral("OUT"), p1, QStringLiteral("IN")));
		session.setSelection({});
		TEST_ASSERT(startCommand(window));
		window.scopePanel().clear();
		for (const char* signal : { "G1.EN", "G1.OUT", "P1.on" })
			TEST_ASSERT_M(session.run(QStringLiteral("scope.add"), { { "signal", QString::fromLatin1(signal) } }).ok, signal);
		QDockWidget* scopeDock = dock(window, QStringLiteral("scope"));
		TEST_ASSERT(scopeDock && scopeDock->isVisible());
		if (scopeDock)
			window.resizeDocks({ scopeDock }, { 260 }, Qt::Vertical);
		TEST_ASSERT(advance(window, 1.0));
		TEST_ASSERT(setInput(window, QStringLiteral("S1.switchManual"), true));
		TEST_ASSERT(advance(window, 3.3));
		ScopePanel& scope = window.scopePanel();
		scope.setTimeWindow(0.0);
		scope.refresh();
		settle();
		showArea(window.sheetView(), boundsOf(window, *root, { s1, g1, p1 }).adjusted(-6, -4, 6, 4));
		TEST_ASSERT(saveWindow(window, QStringLiteral("logic-clock-scope")));
		session.run(QStringLiteral("sim.stop"));
	}

	// logic-numeric-displays.png, logic-value-badge.png (T-210): an integer constant 42 on a numeric display, a real
	// constant 3.14159 on a numeric display (real) with 2 decimals and the unit V ("3.14 V"); simulating. The second
	// shot is the sheet view zoomed in on the integer pair: the value badge 42 at the constant's output.
	TEST_FUNCTION(logicNumericDisplays)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library" }));
		ProjectSession& session = window.session();
		const Id c1 = M4TestHelpers::place(session, QStringLiteral("Constant (integer)"), 20, 22);
		const Id d1 = M4TestHelpers::place(session, QStringLiteral("Numeric display"), 32, 22);
		const Id c2 = M4TestHelpers::place(session, QStringLiteral("Constant (real)"), 20, 28);
		const Id d2 = M4TestHelpers::place(session, QStringLiteral("Numeric display (real)"), 32, 28);
		const Definition* root = rootBlock(window);
		TEST_ASSERT(c1 && d1 && c2 && d2 && root);
		if (!c1 || !d1 || !c2 || !d2 || !root)
			return;
		TEST_ASSERT(setParameter(window, c1, QStringLiteral("value"), 42));
		TEST_ASSERT(setParameter(window, c2, QStringLiteral("value"), 3.14159));
		TEST_ASSERT(setParameter(window, d2, QStringLiteral("unit"), QStringLiteral("V")));
		TEST_ASSERT(wirePins(window, c1, QStringLiteral("OUT"), d1, QStringLiteral("IN")));
		TEST_ASSERT(wirePins(window, c2, QStringLiteral("OUT"), d2, QStringLiteral("IN")));
		session.setSelection({});
		SheetView& view = window.sheetView();
		showArea(view, boundsOf(window, *root, { c1, d1, c2, d2 }).adjusted(-6, -4, 6, 4));
		TEST_ASSERT(startCommand(window));
		TEST_ASSERT(advance(window, 0.2));
		TEST_ASSERT(saveWindow(window, QStringLiteral("logic-numeric-displays")));
		TEST_COMPARE(signalValue(window, QStringLiteral("P1.value")).toString(), QStringLiteral("42"));
		TEST_COMPARE(signalValue(window, QStringLiteral("P2.value")).toString(), QStringLiteral("3.14 V"));
		showArea(view, boundsOf(window, *root, { c1, d1 }).adjusted(-2, -2, 2, 2));
		tidyWindow(window);
		TEST_ASSERT(saveWidget(&view, QStringLiteral("logic-value-badge")));
		session.run(QStringLiteral("sim.stop"));
	}

	// logic-x-z.png (T-210): X and Z. An integer DIV block divides 7 by 0: its output is X (warn colour), the display
	// shows X and Messages has the division warning. A NOT gate whose input wire has no driver (Z, dashed) reads 0, so
	// its indicator is lit.
	TEST_FUNCTION(logicUndefined)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(showPanels(window, { "library", "messages" }));
		ProjectSession& session = window.session();
		const Id c1 = M4TestHelpers::place(session, QStringLiteral("Constant (integer)"), 20, 20);
		const Id c2 = M4TestHelpers::place(session, QStringLiteral("Constant (integer)"), 20, 26);
		const Id k1 = M4TestHelpers::place(session, QStringLiteral("DIV division (integer)"), 32, 24);
		const Id d1 = M4TestHelpers::place(session, QStringLiteral("Numeric display"), 44, 23);
		const Id k2 = M4TestHelpers::place(session, QStringLiteral("NOT"), 32, 33);
		const Id p1 = M4TestHelpers::place(session, QStringLiteral("Indicator"), 42, 33);
		const Definition* root = rootBlock(window);
		TEST_ASSERT(c1 && c2 && k1 && d1 && k2 && p1 && root);
		if (!c1 || !c2 || !k1 || !d1 || !k2 || !p1 || !root)
			return;
		TEST_ASSERT(setParameter(window, c1, QStringLiteral("value"), 7));
		TEST_ASSERT(setParameter(window, c2, QStringLiteral("value"), 0));
		TEST_ASSERT(wirePins(window, c1, QStringLiteral("OUT"), k1, QStringLiteral("IN1")));
		TEST_ASSERT(wirePins(window, c2, QStringLiteral("OUT"), k1, QStringLiteral("IN2")));
		TEST_ASSERT(wirePins(window, k1, QStringLiteral("OUT"), d1, QStringLiteral("IN")));
		const QPoint notIn = pin(window, k2, QStringLiteral("IN"));
		TEST_ASSERT(elbowWire(window, QPoint(notIn.x() - 5, notIn.y()), notIn));	// open end: no driver
		TEST_ASSERT(wirePins(window, k2, QStringLiteral("OUT"), p1, QStringLiteral("IN")));
		session.setSelection({});
		SheetView& view = window.sheetView();
		showArea(view, boundsOf(window, *root, { c1, c2, k1, d1, k2, p1 }).adjusted(-6, -3, 6, 3));
		TEST_ASSERT(startCommand(window));
		TEST_ASSERT(advance(window, 0.5));
		TEST_ASSERT(showBottomDock(window, QStringLiteral("messages"), 210) != nullptr);	// all three messages
		showArea(view, boundsOf(window, *root, { c1, c2, k1, d1, k2, p1 }).adjusted(-6, -3, 6, 3));
		TEST_ASSERT(saveWindow(window, QStringLiteral("logic-x-z")));
		TEST_COMPARE(signalValue(window, QStringLiteral("P1.value")).toString(), QStringLiteral("X"));
		TEST_ASSERT_M(flag(window, QStringLiteral("P2.on")), "an open input reads 0: NOT gives 1");
		session.run(QStringLiteral("sim.stop"));
	}

	// logic-dark-legend.png (T-210): the logic gates example in the dark theme, simulating with S1 on and S2 off; the
	// legend with its Logic row.
	TEST_FUNCTION(logicDarkLegend)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-gates")));
		TEST_ASSERT(showPanels(window, {}));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.theme"), { { "mode", "dark" } }).ok);
		settle();
		SheetView& view = window.sheetView();
		fitView(view);
		TEST_ASSERT(startCommand(window));
		view.setLegendEnabled(true);
		TEST_ASSERT(setInput(window, QStringLiteral("S1.switchManual"), true));
		TEST_ASSERT(advance(window, 0.5));
		TEST_ASSERT_M(flag(window, QStringLiteral("P2.on")), "S1 OR S2");
		TEST_ASSERT(saveWindow(window, QStringLiteral("logic-dark-legend")));
		window.session().run(QStringLiteral("sim.stop"));
		window.actionHub().run(QStringLiteral("view.theme"), { { "mode", "light" } });
		settle();
	}

	// logic-traffic-scope.png (T-210): the traffic light example 21 s after S1 was switched on; the Scope below with
	// G1.OUT, the three lights and the elapsed times of K3, K4 and K5 (window All): bit lanes and step lines.
	TEST_FUNCTION(logicTrafficScope)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window, QSize(1280, 900)));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-traffic")));
		TEST_ASSERT(showPanels(window, {}));
		ProjectSession& session = window.session();
		TEST_ASSERT(startCommand(window));
		window.scopePanel().clear();
		for (const char* signal : { "G1.OUT", "P1.on", "P2.on", "P3.on", "K3.ET", "K4.ET", "K5.ET" })
			TEST_ASSERT_M(session.run(QStringLiteral("scope.add"), { { "signal", QString::fromLatin1(signal) } }).ok, signal);
		QDockWidget* scopeDock = dock(window, QStringLiteral("scope"));
		TEST_ASSERT(scopeDock && scopeDock->isVisible());
		if (scopeDock)
			window.resizeDocks({ scopeDock }, { 420 }, Qt::Vertical);
		TEST_ASSERT(advance(window, 0.5));
		TEST_ASSERT(setInput(window, QStringLiteral("S1.switchManual"), true));
		TEST_ASSERT(advance(window, 21.0));
		ScopePanel& scope = window.scopePanel();
		scope.setTimeWindow(0.0);
		scope.refresh();
		settle();
		fitView(window.sheetView());
		TEST_ASSERT(saveWindow(window, QStringLiteral("logic-traffic-scope")));
		session.run(QStringLiteral("sim.stop"));
	}

	// logic-bridges.png (T-210): the logic-controlled contactor, sheet Control, 2.5 s after S1 was pressed (Q0 on):
	// the digital inputs, the logic blocks and the digital outputs; Q1 holds and the lamp P1 is lit.
	TEST_FUNCTION(logicBridges)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-contactor")));
		TEST_ASSERT(showPanels(window, {}));
		SheetView* view = M4TestHelpers::showSheet(window, QStringLiteral("Control"));
		TEST_ASSERT(view != nullptr);
		if (!view)
			return;
		fitView(*view);
		TEST_ASSERT(startCommand(window));
		view->setFlowVisible(true);
		TEST_ASSERT(ExampleTestHelpers::switchOnQ0(window.session()));
		TEST_ASSERT(setInput(window, QStringLiteral("S1.switchManual"), true));
		TEST_ASSERT(advance(window, 0.1));
		TEST_ASSERT(setInput(window, QStringLiteral("S1.switchManual"), false));
		TEST_ASSERT(advance(window, 2.5));
		TEST_ASSERT_M(flag(window, QStringLiteral("Q1.output")), "Q1 holds itself");
		TEST_ASSERT_M(flag(window, QStringLiteral("P1.on")), "P1 lit after 2 s");
		TEST_ASSERT(saveWindow(window, QStringLiteral("logic-bridges")));
		window.session().run(QStringLiteral("sim.stop"));
	}

	// scripts-macro.png, scripts-api.png (T-210): the Scripts panel below the logic gates example after the colour
	// macro ran (every indicator red; the Output tab says so); then the panel alone with its API tab. The API text is
	// written to <folder>/script-api.d.ts for the reference page.
	TEST_FUNCTION(scriptsPanel)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-gates")));
		TEST_ASSERT(showPanels(window, {}));
		QDockWidget* scriptsDock = showBottomDock(window, QStringLiteral("scripts"), 460);
		TEST_ASSERT(scriptsDock != nullptr);
		if (!scriptsDock)
			return;
		ScriptsPanel& scripts = window.scriptsPanel();
		scripts.setCode(colourMacro());
		QJsonObject result;
		bool done = false;
		QObject::connect(&scripts, &ScriptsPanel::finished, &window, [&](const QJsonObject& finished) {
			result = finished;
			done = true;
		});
		TEST_ASSERT(scripts.run());
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return done; }, 30000));
		TEST_COMPARE(result.value("status").toString(), QStringLiteral("ok"));
		QPlainTextEdit* api = window.findChild<QPlainTextEdit*>(QStringLiteral("scripts.api"));
		QTabWidget* tabs = window.findChild<QTabWidget*>(QStringLiteral("scripthost_scriptEditorOutputTabs"));
		TEST_ASSERT(api != nullptr && tabs != nullptr);
		if (!api || !tabs)
			return;
		// The Output tab from its first line, where the macro's log line is.
		QString output;
		if (auto* plain = qobject_cast<QPlainTextEdit*>(tabs->widget(0)))
			output = plain->toPlainText();
		else if (auto* rich = qobject_cast<QTextEdit*>(tabs->widget(0)))
			output = rich->toPlainText();
		TEST_MESSAGE(output.left(200).toStdString());
		TEST_ASSERT(output.contains(QStringLiteral("6 indicators changed")));
		if (auto* area = qobject_cast<QAbstractScrollArea*>(tabs->widget(0)))
			area->verticalScrollBar()->setValue(0);
		fitView(window.sheetView());
		TEST_ASSERT(saveWindow(window, QStringLiteral("scripts-macro")));
		tabs->setCurrentWidget(api);
		settle(10);
		TEST_ASSERT(api->toPlainText().contains(QStringLiteral("declare namespace edit {")));
		TEST_ASSERT(saveWidget(scriptsDock, QStringLiteral("scripts-api")));
		QFile declarations(QDir(outputFolder()).filePath(QStringLiteral("script-api.d.ts")));
		TEST_ASSERT(declarations.open(QIODevice::WriteOnly | QIODevice::Truncate));
		if (declarations.isOpen())
			declarations.write(api->toPlainText().toUtf8());
	}

	// tests-panel.png (T-210): the logic contactor with a second, wrong test ("P1 after 1 s") added; Run All ran both:
	// the progress bar full, "Start and stop" passed, the wrong test FAILED and expanded to its results.
	TEST_FUNCTION(testsPanel)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-contactor")));
		TEST_ASSERT(showPanels(window, {}));
		TEST_ASSERT(window.session().run(QStringLiteral("test.add"), { { "name", "P1 after 1 s" }, { "code", failingTest() } }).ok);
		QDockWidget* testsDock = showBottomDock(window, QStringLiteral("tests"), 330);
		TEST_ASSERT(testsDock != nullptr);
		if (!testsDock)
			return;
		TestsPanel& tests = window.testsPanel();
		TEST_COMPARE(tests.testCount(), 2);
		TEST_ASSERT(tests.runAll());
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return !tests.isBusy(); }, 120000));
		QTreeWidget* tree = tests.resultTree();
		TEST_ASSERT(tree != nullptr);
		if (!tree)
			return;
		bool failed = false;
		for (int k = 0; k < tree->topLevelItemCount(); ++k)
		{
			QTreeWidgetItem* item = tree->topLevelItem(k);
			const bool isFailed = item->text(1) == QStringLiteral("FAILED");
			item->setExpanded(isFailed);
			failed = failed || isFailed;
		}
		TEST_ASSERT_M(failed, "the wrong test failed");
		settle();
		TEST_ASSERT(saveWidget(testsDock, QStringLiteral("tests-panel")));
	}

	// settings-scripts.png (T-210): File > Settings > Settings, group Scripts (ScriptHost's scripts page).
	TEST_FUNCTION(settingsScripts)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		bool shown = false;
		bool saved = false;
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			shown = SettingsTestHelpers::showGroup(dialog, AppSettingsStore::scriptsGroupName());
			settle(10);
			saved = saveWidget(dialog, QStringLiteral("settings-scripts"));
			SettingsTestHelpers::closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.settings"))));
		TEST_ASSERT_M(shown, "the Scripts group");
		TEST_ASSERT(saved);
	}

	// ribbon-tools-automation.png (T-210): the ribbon on the Tools tab (group Automation: Scripts, Tests, Run All
	// Tests), the logic contactor open (it has a test, so Run All Tests is enabled).
	TEST_FUNCTION(ribbonAutomation)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-contactor")));
		tidyWindow(window);
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.tools")));
		TEST_ASSERT(UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.test.runAll")) != nullptr);
		TEST_ASSERT(saveWidget(window.findChild<QToolBar*>(QStringLiteral("ribbon")), QStringLiteral("ribbon-tools-automation")));
	}

	// command-palette.png (T-210): the command palette (Ctrl+Shift+P) over the logic contactor with the text "test".
	TEST_FUNCTION(commandPalette)
	{
		DOC_SHOT_START;
		MainWindow window;
		TEST_ASSERT(showWindow(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("logic-contactor")));
		TEST_ASSERT(showPanels(window, { "library" }));
		fitView(window.sheetView());
		tidyWindow(window);	// before the palette opens: the focus sink would close it
		CommandPalette& palette = window.commandPalette();
		palette.open(QStringLiteral("test"));
		settle(10);
		TEST_ASSERT(palette.isVisible());
		TEST_ASSERT(palette.results().topLevelItemCount() > 0);
		TEST_ASSERT(saveWidget(&window, QStringLiteral("command-palette")));
		palette.dismiss();
		settle();
	}
#undef DOC_SHOT_START
};

TEST_INSTANTIATE(TST_docScreenshots);

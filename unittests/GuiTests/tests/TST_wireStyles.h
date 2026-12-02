// @file TST_wireStyles.h
// @brief Typed logic wires in the window (T-233, D-072): the renderer draws a bit, an int and a real net in the width,
// pattern and (edit mode) colour of their type, while simulating in the live colour with the same pattern and width;
// the wire styles round-trip through the settings file, and the settings dialog's colour field and button set them;
// the wire tool's preview takes its start pin's type and its connect ring shows the refusal on a pin of another type.
// Settings in the temporary folder of GuiTests/main.cpp; the styles are put back to the defaults after each test.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/ParityHelpers.h"
#include "tests/TST_m4Helpers.h"
#include "tests/TST_m5Acceptance.h"
#include "tests/TST_m6Acceptance.h"
#include "tests/TST_settings.h"
#include "tests/TST_wireEditor.h"
#include <QApplication>
#include <QLineEdit>
#include <QToolButton>
#include <cmath>

namespace WireStylesTestHelpers
{
	using namespace CircuitSimulator;

	constexpr double kPixels = 40;	// px per grid of the offline renderings

	// Rows of a bit, an int and a real net from x 11 to 28: a logic switch, an int and a real constant at (8, y) (OUT at
	// (11, y)) onto an indicator (IN (28, 10)) and two numeric displays (IN (28, y)), y 10, 20 and 30. False when a part
	// could not be placed or wired.
	inline bool typedRows(MainWindow& window)
	{
		using namespace M6AcceptanceTestHelpers;
		ProjectSession& session = window.session();
		const bool placed = M4TestHelpers::place(session, kLogicSwitch, 8, 10) && M4TestHelpers::place(session, kIndicator, 30, 10)
							&& M4TestHelpers::place(session, kConstInt, 8, 20) && M4TestHelpers::place(session, kDisplay, 31, 20)
							&& M4TestHelpers::place(session, kConstReal, 8, 30) && M4TestHelpers::place(session, kDisplayReal, 31, 30);
		if (!placed)
			return false;
		for (const int y : { 10, 20, 30 })
			if (!session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QPoint(11, y), QPoint(28, y) } } }).ok)
				return false;
		return true;
	}

	// The wire of the root sheet that starts or ends at `point`; 0 when none.
	inline Id wireAt(const Project& project, const QPoint& point)
	{
		const Definition& root = *project.definition(project.root);
		for (const Wire& wire : root.sheets().front().wires())
			if (!wire.points.empty() && (wire.points.front() == point || wire.points.back() == point))
				return wire.id();
		return 0;
	}

	// The grid rect `area` of the root sheet in `kind`, with `frame` (nullptr: edit mode), at kPixels.
	inline QImage render(const Project& project, const Frame* frame, const QRectF& area, Theme::Kind kind)
	{
		const Definition& block = *project.definition(project.root);
		const Theme& theme = Theme::get(kind);
		SheetRenderer renderer(project, block, block.sheets().front().id(), theme);
		renderer.setFrame(frame);
		QImage image((area.size() * kPixels).toSize(), QImage::Format_ARGB32_Premultiplied);
		image.fill(theme.bg);
		QPainter painter(&image);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.scale(kPixels, kPixels);
		painter.translate(-area.topLeft());
		renderer.paint(painter, area);
		return image;
	}

	// The lengths in pixels of the runs of `colour` (within `tolerance`) along the row y from x0 to x1 (grid), without
	// the runs cut by the ends; the number of pixels in `colour` in `*on`.
	inline std::vector<int> runs(const QImage& image, const QRectF& area, double y, double x0, double x1, const QColor& colour, int* on,
								 int tolerance = 90)
	{
		const int row = int(std::floor((y - area.top()) * kPixels));
		const int left = int(std::floor((x0 - area.left()) * kPixels));
		const int right = int(std::floor((x1 - area.left()) * kPixels));
		std::vector<int> lengths;
		int run = 0;
		bool first = true;
		*on = 0;
		for (int x = left; x <= right; ++x)
		{
			const bool lit = ParityTestHelpers::distance(image.pixelColor(x, row), colour) <= tolerance;
			*on += lit ? 1 : 0;
			if (lit)
				++run;
			else
			{
				if (run > 0 && !first)
					lengths.push_back(run);
				if (run > 0 || x > left)
					first = false;
				run = 0;
			}
		}
		return lengths;	// the last run (cut by the end) is left out
	}

	inline std::string text(const std::vector<int>& lengths)
	{
		std::string out;
		for (const int length : lengths)
			out += " " + std::to_string(length);
		return out;
	}

	// Puts the default wire styles back (the settings and the renderer).
	struct DefaultStyles
	{
		~DefaultStyles() { AppSettingsStore::instance().setWireStyles(defaultWireStyles()); }
	};
}

class TST_wireStyles : public UnitTest::Test
{
	TEST_CLASS(TST_wireStyles)
public:
	TST_wireStyles()
		: Test("TST_wireStyles")
	{
		ADD_TEST(TST_wireStyles::renderByType);
		ADD_TEST(TST_wireStyles::settingsRoundTrip);
		ADD_TEST(TST_wireStyles::settingsDialogColour);
		ADD_TEST(TST_wireStyles::wireToolRefusal);
	}

private:
	// Edit mode: the bit row solid in the theme's bit colour, 1.4 px; the int row dashed in the int colour, 1.8 px; the
	// real row dash-dotted (short dots between the dashes) in the real colour. Simulating: the live colours (the bit
	// switch off: logicLow; int and real: logicData), the patterns and widths unchanged. A changed style takes effect at
	// once.
	TEST_FUNCTION(renderByType)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace WireStylesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		DefaultStyles restore;
		AppSettingsStore::instance().setWireStyles(defaultWireStyles());

		MainWindow window;
		TEST_ASSERT(M5AcceptanceTestHelpers::blank(window));
		TEST_ASSERT(typedRows(window));
		const Project project = window.session().context().project;
		const Definition& root = *project.definition(project.root);
		const Id sheet = root.sheets().front().id();
		const Id bitWire = wireAt(project, QPoint(11, 10));
		const Id intWire = wireAt(project, QPoint(11, 20));
		const Id realWire = wireAt(project, QPoint(11, 30));
		TEST_ASSERT(bitWire && intWire && realWire);
		{
			const SheetRenderer renderer(project, root, sheet, Theme::get(Theme::Kind::Light));
			TEST_COMPARE_F(renderer.wireWidth(bitWire), 1.4 / 20, 1e-9);
			TEST_COMPARE_F(renderer.wireWidth(intWire), 1.8 / 20, 1e-9);
			TEST_COMPARE_F(renderer.wireWidth(realWire), 1.8 / 20, 1e-9);
		}

		const std::shared_ptr<const RuntimeModel> model = compile(project, project.root).model;
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		simulation.step();
		simulation.advance(0);
		const std::shared_ptr<const Frame> frame = simulation.frame();

		const QRectF area(10, 6, 20, 28);
		for (const Theme::Kind kind : { Theme::Kind::Light, Theme::Kind::Dark })
		{
			const Theme& theme = Theme::get(kind);
			const std::string name = kind == Theme::Kind::Light ? "light" : "dark";
			const QImage editing = render(project, nullptr, area, kind);
			const QImage running = render(project, frame.get(), area, kind);
			int on = 0;

			// Bit: solid, no gaps.
			const std::vector<int> bitEdit = runs(editing, area, 10, 14, 25, theme.bitWire, &on);
			TEST_ASSERT_M(bitEdit.empty() && on > 400, name + " bit edit:" + text(bitEdit) + ", on " + std::to_string(on));
			const std::vector<int> bitLive = runs(running, area, 10, 14, 25, theme.logicLow, &on);
			TEST_ASSERT_M(bitLive.empty() && on > 400, name + " bit live:" + text(bitLive) + ", on " + std::to_string(on));
			// Int: dashes of 4 widths (14.4 px), gaps of 2.
			for (const auto& [image, colour, label] : { std::tuple<const QImage*, QColor, const char*>{ &editing, theme.intWire, " int edit:" },
														 std::tuple<const QImage*, QColor, const char*>{ &running, theme.logicData, " int live:" } })
			{
				const std::vector<int> dashes = runs(*image, area, 20, 14, 25, colour, &on);
				const bool even = dashes.size() >= 3 && *std::min_element(dashes.begin(), dashes.end()) >= 10
								  && *std::max_element(dashes.begin(), dashes.end()) <= 19;
				TEST_ASSERT_M(even && on < 400, name + label + text(dashes) + ", on " + std::to_string(on));
			}
			// Real: dashes of 4 widths and dots of 1.
			for (const auto& [image, colour, label] : { std::tuple<const QImage*, QColor, const char*>{ &editing, theme.realWire, " real edit:" },
														 std::tuple<const QImage*, QColor, const char*>{ &running, theme.logicData, " real live:" } })
			{
				const std::vector<int> dashes = runs(*image, area, 30, 14, 25, colour, &on);
				const bool mixed = dashes.size() >= 3 && *std::min_element(dashes.begin(), dashes.end()) <= 7
								   && *std::max_element(dashes.begin(), dashes.end()) >= 10;
				TEST_ASSERT_M(mixed, name + label + text(dashes));
			}
			// The type colours are not the live ones.
			TEST_ASSERT(ParityTestHelpers::distance(theme.intWire, theme.logicData) > 60 && ParityTestHelpers::distance(theme.bitWire, theme.logicLow) > 60);
		}

		// A changed style at once: the int row dotted in #ff00ff, 3 px.
		WireStyles styles = defaultWireStyles();
		styles.integer = { QColor(QStringLiteral("#ff00ff")), 3.0, WirePattern::Dot };
		AppSettingsStore::instance().setWireStyles(styles);
		TEST_COMPARE_F(SheetRenderer(project, root, sheet, Theme::get(Theme::Kind::Light)).wireWidth(intWire), 3.0 / 20, 1e-9);
		int on = 0;
		const std::vector<int> dots = runs(render(project, nullptr, area, Theme::Kind::Light), area, 20, 14, 25, QColor(QStringLiteral("#ff00ff")), &on);
		TEST_ASSERT_M(dots.size() >= 5 && *std::max_element(dots.begin(), dots.end()) <= 9, "dotted:" + text(dots));
	}

	// setWireStyles saves at once: a second store on the same folder reads the same styles; empty colour = the theme's.
	TEST_FUNCTION(settingsRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace WireStylesTestHelpers;
		DefaultStyles restore;
		AppSettingsStore& settings = AppSettingsStore::instance();

		WireStyles styles = defaultWireStyles();
		styles.bit.colour = QColor(QStringLiteral("#123456"));
		styles.bit.width = 2.5;
		styles.integer.pattern = WirePattern::Dot;
		styles.real.width = 0.75;
		bool announced = false;
		const QMetaObject::Connection connection = QObject::connect(&settings, &AppSettingsStore::wireStylesChanged, [&announced]() { announced = true; });
		settings.setWireStyles(styles);
		QObject::disconnect(connection);
		TEST_ASSERT(announced);
		TEST_ASSERT(settings.wireStyles() == styles);
		TEST_ASSERT(currentWireStyles() == styles);
		const QJsonObject group = SettingsTestHelpers::settingsFile().value("wireStyles").toObject();
		TEST_COMPARE(group.value("bit.colour").toString(), QStringLiteral("#123456"));
		TEST_COMPARE(group.value("int.colour").toString(), QString());
		TEST_COMPARE_F(group.value("bit.width").toDouble(), 2.5, 1e-9);
		{
			AppSettingsStore reloaded(AppSettingsStore::directory());
			TEST_ASSERT(reloaded.wireStyles() == styles);
		}
		TEST_ASSERT(AppSettingsStore::isColourText(QStringLiteral("#A1b2C3")) && !AppSettingsStore::isColourText(QStringLiteral("red"))
					&& !AppSettingsStore::isColourText(QStringLiteral("#1234")));
		TEST_COMPARE(wireColour(styles, Theme::get(Theme::Kind::Dark), QStringLiteral("bit")), QColor(QStringLiteral("#123456")));
		TEST_COMPARE(wireColour(styles, Theme::get(Theme::Kind::Dark), QStringLiteral("int")), Theme::get(Theme::Kind::Dark).intWire);
		settings.setWireStyles(defaultWireStyles());
		TEST_ASSERT(settings.wireStyles() == defaultWireStyles() && currentWireStyles() == defaultWireStyles());
	}

	// The settings dialog's Wire styles group: the int colour field (placeholder: the theme's colour) and its colour
	// button; a colour typed into the field shows on the button and applies on Save.
	TEST_FUNCTION(settingsDialogColour)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingsTestHelpers;
		WireStylesTestHelpers::DefaultStyles restore;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		bool shown = false;
		bool saved = false;
		QString placeholder;
		QString swatch;
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			if (showGroup(dialog, QStringLiteral("Wire styles")))
			{
				QLineEdit* field = dialog->findChild<QLineEdit*>(QStringLiteral("settings.wireStyles.int.colour"));
				QToolButton* button = dialog->findChild<QToolButton*>(QStringLiteral("settings.wireStyles.int.colourButton"));
				shown = field && button && field->isVisible() && button->isVisible();
				if (field && button)
				{
					placeholder = field->placeholderText();
					field->setText(QStringLiteral("#00aa55"));
					swatch = button->property("shownColour").toString();
					saved = UnitTest::Gui::click(SettingsTestHelpers::button(dialog, "save_pushButton"));
				}
			}
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.settings"))));
		TEST_ASSERT_M(shown, "the Wire styles group shows the int colour field and its button");
		TEST_ASSERT_M(placeholder.contains(QLatin1Char('#')), placeholder.toStdString());
		TEST_COMPARE(swatch, QStringLiteral("#00aa55"));
		TEST_ASSERT(saved);
		TEST_COMPARE(AppSettingsStore::instance().wireStyles().integer.colour, QColor(QStringLiteral("#00aa55")));
		TEST_COMPARE(currentWireStyles().integer.colour, QColor(QStringLiteral("#00aa55")));
	}

	// From an int constant's OUT: the preview's start type is int; over a numeric display's IN (int) the ring connects;
	// over an indicator's IN (bit) it is refused and drawn in the warning colour; Escape drops the chain, nothing changed.
	TEST_FUNCTION(wireToolRefusal)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M6AcceptanceTestHelpers;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(M5AcceptanceTestHelpers::blank(window));
		ProjectSession& session = window.session();
		TEST_ASSERT(M4TestHelpers::place(session, kConstInt, 8, 10) != 0);	// OUT (11, 10)
		TEST_ASSERT(M4TestHelpers::place(session, kDisplay, 31, 10) != 0);		// IN (28, 10)
		TEST_ASSERT(M4TestHelpers::place(session, kIndicator, 20, 20) != 0);	// IN (18, 20)
		SheetView& view = window.sheetView();
		ParityTestHelpers::showArea(view, QRectF(4, 4, 32, 22));
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		WireTool* wire = dynamic_cast<WireTool*>(&view.tool());
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		view.setFocusPolicy(Qt::NoFocus);
		view.clearFocus();
		const int steps = session.undoStack().count();
		const QByteArray before = writeProject(session.context().project);

		TEST_COMPARE(WireTool::logicTypeAt(view, QPoint(11, 10)), QStringLiteral("int"));
		TEST_COMPARE(WireTool::logicTypeAt(view, QPoint(18, 20)), QStringLiteral("bit"));
		TEST_COMPARE(WireTool::logicTypeAt(view, QPoint(15, 15)), QString());
		ParityTestHelpers::clickGrid(view, QPointF(11, 10));
		TEST_ASSERT(wire->start() == QPoint(11, 10));
		TEST_COMPARE(wire->startType(), QStringLiteral("int"));

		moveGrid(view, QPointF(28, 10));
		TEST_ASSERT(wire->mouseConnects() && !wire->mouseRefused());
		const QImage fine = ParityTestHelpers::shot(view);
		moveGrid(view, QPointF(18, 20));
		TEST_ASSERT(wire->mouseConnects());
		TEST_ASSERT_M(wire->mouseRefused(), "an int chain onto a bit pin is refused");
		const QImage refused = ParityTestHelpers::shot(view);
		const Theme& theme = ParityTestHelpers::themeOf(view);
		const QRectF ring(17.5, 19.5, 1, 1);
		TEST_ASSERT_M(ParityTestHelpers::count(view, refused, ring, theme.warn, 30) > 4, "the refused ring in the warning colour");
		TEST_COMPARE(ParityTestHelpers::count(view, fine, QRectF(27.5, 9.5, 1, 1), theme.warn, 30), 0);

		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(!wire->start().has_value() && wire->startType().isEmpty());
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(writeProject(session.context().project) == before);
	}
};

TEST_INSTANTIATE(TST_wireStyles);

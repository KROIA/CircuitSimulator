// @file TST_themeMode.h
// @brief Tests of the app theme's pure parts (T-050): mode resolution against the system's colour scheme, mode
// names, and the print-theme sheet image for copy, print and export (A15).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_render.h"
#include <QImage>
#include <QPainter>

class TST_themeMode : public UnitTest::Test
{
	TEST_CLASS(TST_themeMode)
public:
	TST_themeMode()
		: Test("TST_themeMode")
	{
		ADD_TEST(TST_themeMode::resolution);
		ADD_TEST(TST_themeMode::names);
		ADD_TEST(TST_themeMode::sheetImageUsesPrintTheme);
	}

private:
	TEST_FUNCTION(resolution)
	{
		TEST_START;
		using namespace CircuitSimulator;

		// System follows the scheme; no preference counts as light.
		TEST_ASSERT(resolveTheme(ThemeMode::System, Qt::ColorScheme::Dark) == Theme::Kind::Dark);
		TEST_ASSERT(resolveTheme(ThemeMode::System, Qt::ColorScheme::Light) == Theme::Kind::Light);
		TEST_ASSERT(resolveTheme(ThemeMode::System, Qt::ColorScheme::Unknown) == Theme::Kind::Light);
		// A fixed mode ignores the system.
		for (const Qt::ColorScheme scheme : { Qt::ColorScheme::Dark, Qt::ColorScheme::Light, Qt::ColorScheme::Unknown })
		{
			TEST_ASSERT(resolveTheme(ThemeMode::Light, scheme) == Theme::Kind::Light);
			TEST_ASSERT(resolveTheme(ThemeMode::Dark, scheme) == Theme::Kind::Dark);
		}
	}

	TEST_FUNCTION(names)
	{
		TEST_START;
		using namespace CircuitSimulator;

		TEST_COMPARE(themeModeName(ThemeMode::System), QStringLiteral("system"));
		TEST_COMPARE(themeModeName(ThemeMode::Light), QStringLiteral("light"));
		TEST_COMPARE(themeModeName(ThemeMode::Dark), QStringLiteral("dark"));
		for (const ThemeMode mode : { ThemeMode::System, ThemeMode::Light, ThemeMode::Dark })
			TEST_ASSERT(themeModeFromName(themeModeName(mode)) == mode);
		TEST_ASSERT(themeModeFromName(QStringLiteral("Dark")) == ThemeMode::Dark);
		TEST_ASSERT(!themeModeFromName(QString()).has_value());
		TEST_ASSERT(!themeModeFromName(QStringLiteral("print")).has_value());
	}

	TEST_FUNCTION(sheetImageUsesPrintTheme)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace RenderTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		const Definition* block = project.definition(project.root);
		TEST_ASSERT(block && !block->sheets().empty());
		const Id sheet = block->sheets().front().id();
		const QRectF area(0, 0, 40, 25);

		const QImage image = renderSheetImage(project, *block, sheet, area, kPixelsPerGrid);
		TEST_COMPARE(image.size(), QSize(40 * kPixelsPerGrid, 25 * kPixelsPerGrid));
		// White paper without grid dots: the corner and the grid point (1, 1) are paper.
		const Theme& print = Theme::get(Theme::Kind::Print);
		TEST_ASSERT(pixelAt(image, 0, 0) == print.bg);
		TEST_ASSERT(pixelAt(image, 1, 1) == print.bg);

		// The same as the renderer in the print theme on white paper.
		QImage expected(image.size(), QImage::Format_ARGB32_Premultiplied);
		expected.fill(print.bg);
		{
			QPainter painter(&expected);
			painter.scale(kPixelsPerGrid, kPixelsPerGrid);
			SheetRenderer(project, *block, sheet, print).paint(painter, area);
		}
		TEST_ASSERT(image == expected);
		TEST_ASSERT(image != render(project, Theme::Kind::Dark));

		TEST_ASSERT(renderSheetImage(project, *block, sheet, QRectF(), kPixelsPerGrid).isNull());
	}
};

TEST_INSTANTIATE(TST_themeMode);

// @file TST_appIcon.h
// @brief The app icon (T-217): AppTheme::useAppIcon (called by main(), as in CircuitSim) gives the application a window
// icon with a 16 and a 32 px pixmap, and a shown dialog without an icon of its own shows it. Unthreaded; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "ForeignInputGuard.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QApplication>
#include <QDialog>
#include <QIcon>
#include <QPixmap>

class TST_appIcon : public UnitTest::Test
{
	TEST_CLASS(TST_appIcon)
public:
	TST_appIcon()
		: Test("TST_appIcon")
	{
		ADD_TEST(TST_appIcon::applicationIcon);
		ADD_TEST(TST_appIcon::dialogShowsIt);
	}

private:
	// The application's window icon is set and has the built-in 32 px (and 16 px) pixmap.
	TEST_FUNCTION(applicationIcon)
	{
		TEST_START;
		const QIcon icon = QApplication::windowIcon();
		TEST_ASSERT(!icon.isNull());
		TEST_ASSERT(icon.availableSizes().contains(QSize(32, 32)));
		TEST_ASSERT(icon.availableSizes().contains(QSize(16, 16)));
		const QPixmap pixmap = icon.pixmap(QSize(32, 32), 1.0);
		TEST_ASSERT(!pixmap.isNull());
		TEST_ASSERT(pixmap.size() == QSize(32, 32));
	}

	// A dialog without an icon of its own falls back to the application's.
	TEST_FUNCTION(dialogShowsIt)
	{
		TEST_START;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		QDialog dialog;
		dialog.setObjectName(QStringLiteral("test.appIcon.dialog"));
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(dialog));
		const QIcon icon = dialog.windowIcon();
		TEST_ASSERT(!icon.isNull());
		TEST_ASSERT(icon.cacheKey() == QApplication::windowIcon().cacheKey());
		TEST_ASSERT(!icon.pixmap(QSize(32, 32), 1.0).isNull());
		dialog.close();
	}
};

TEST_INSTANTIATE(TST_appIcon);

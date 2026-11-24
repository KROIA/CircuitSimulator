// @file TST_powerUi.h
// @brief P/Q/S in the GUI (T-176, D-060 Q8). stardelta-doc run to delta: hovering M1 on the Power sheet shows the
// power row (P, Q, S, cos phi, as query.power reads them); the Properties panel of M1 shows the Power group with the
// same values, formatted for the locale. Unthreaded; no sleeps; no dialog opens.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m4Helpers.h"
#include "tests/TST_propertiesPanel.h"
#include "tests/TST_tunableUi.h"
#include <QApplication>
#include <QLabel>

class TST_powerUi : public UnitTest::Test
{
	TEST_CLASS(TST_powerUi)
public:
	TST_powerUi()
		: Test("TST_powerUi")
	{
		ADD_TEST(TST_powerUi::hoverAndPropertiesShowPower);
	}

private:
	TEST_FUNCTION(hoverAndPropertiesShowPower)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TunableUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		TEST_ASSERT(runToDelta(session));
		const QVariantMap power = session.run(QStringLiteral("query.power"), { { "instance", "M1" } }).data.toMap();
		TEST_ASSERT_M(power.value("p").toDouble() > 100 && power.value("q").toDouble() > 0, QString::number(power.value("p").toDouble()).toStdString());
		const auto text = [&power](const char* key, const QString& unit) { return measurementText(power.value(key).toDouble(), unit); };

		// Hover over M1: the power row with P, Q, S and cos phi.
		SheetView* view = M4TestHelpers::showSheet(window, QStringLiteral("Power"));
		TEST_ASSERT(view != nullptr);
		const std::optional<QPointF> motor = view ? view->viewportPosition(QStringLiteral("M1")) : std::nullopt;
		TEST_ASSERT(motor.has_value());
		if (view && motor)
		{
			const QString hover = view->tool().toolTip(*view, *motor);
			const QString row = QStringLiteral("Power: P %1, Q %2, S %3, cos φ %4")
									.arg(text("p", QStringLiteral("W")), text("q", QStringLiteral("var")), text("s", QStringLiteral("VA")), text("pf", QString()));
			TEST_ASSERT_M(hover.contains(row), (hover + QStringLiteral(" | expected ") + row).toStdString());
		}

		// Properties of M1: the Power group, the same values.
		TEST_ASSERT(session.run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		QLabel* p = PropertiesPanelTestHelpers::selectAndFind<QLabel>(window, kMotor, QStringLiteral("properties.live.power.p"));
		TEST_ASSERT(p != nullptr);
		const std::pair<const char*, QString> rows[] = { { "p", QStringLiteral("W") }, { "q", QStringLiteral("var") }, { "s", QStringLiteral("VA") }, { "pf", QString() } };
		for (const auto& [key, unit] : rows)
		{
			const QString name = QStringLiteral("properties.live.power.") + QLatin1String(key);
			const QString expected = text(key, unit);
			TEST_ASSERT_M(M4TestHelpers::waitUntil([&]() {
							  QLabel* label = UnitTest::Gui::find<QLabel>(name);
							  return label && label->isVisible() && label->text() == expected;
						  }),
						  (name + QStringLiteral(" expected ") + expected).toStdString());
		}
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_powerUi);

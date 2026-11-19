// @file TST_nestedMessages.h
// @brief Diagnostics in the hierarchy (T-086) on the fixture unittests/fixtures/nestedSlice.csim (A1 and A2 of
// "Light", each with A3 of "Stage"): a short circuit inside A2/A3 is listed with that path, and a double click opens
// Stage at A2/A3 and pulses the shorting wire; an unconnected block pin is reported once per instance path, each row
// jumping to its own instance. Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "TST_messagesPanel.h"
#include "TST_navigation.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QDockWidget>
#include <QTableWidget>

namespace NestedMessagesTestHelpers
{
	using namespace CircuitSimulator;

	// The rows with `code` that jump to `element`, in table order.
	inline std::vector<int> rowsOf(const QString& code, Id element)
	{
		std::vector<int> rows;
		QTableWidget* table = MessagesPanelTestHelpers::table();
		for (int row = 0; table && row < table->rowCount(); ++row)
		{
			const QTableWidgetItem* item = table->item(row, 0);
			if (item && item->data(Qt::UserRole).toString() == code && item->data(MessagesPanel::kElementRole).toULongLong() == element)
				rows.push_back(row);
		}
		return rows;
	}

	inline QString locationOf(int row)
	{
		const QTableWidgetItem* item = MessagesPanelTestHelpers::table()->item(row, 2);
		return item ? item->text() : QString();
	}
}

class TST_nestedMessages : public UnitTest::Test
{
	TEST_CLASS(TST_nestedMessages)
public:
	TST_nestedMessages()
		: Test("TST_nestedMessages")
	{
		ADD_TEST(TST_nestedMessages::nestedShortCircuitJumps);
		ADD_TEST(TST_nestedMessages::unconnectedBlockPinPerInstance);
	}

private:
	// A wire across Stage's ports P and N shorts the supply once S2 feeds A2: the runtime row names the wire at
	// A2/A3 in Stage; a double click shows Stage at A2/A3, selects the wire and pulses it.
	TEST_FUNCTION(nestedShortCircuitJumps)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace NestedMessagesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		const Id rootSheet = project.definition(ids.root)->sheets().front().id();
		const Id stageSheet = project.definition(ids.stage)->sheets().front().id();
		TEST_ASSERT(window.showLocation(ids.stage, stageSheet, { ids.a1, ids.a3 }) != nullptr);
		TEST_ASSERT(session.context().block == ids.stage);
		const CommandResult added = session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 2, 8 }, QVariantList{ 2, 12 } } } });
		TEST_ASSERT(added.ok);
		const Id shortWire = Id(added.data.toULongLong());
		TEST_ASSERT(shortWire != 0);
		TEST_ASSERT(window.showLocation(ids.root, rootSheet) != nullptr);
		TEST_ASSERT(at(window.sheetView(), ids.root, {}));

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S2.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(NestedSliceUiTestHelpers::advance(session, 0.05));
		TEST_ASSERT(UnitTest::Gui::waitFor([]() { return MessagesPanelTestHelpers::rowOf(QStringLiteral("runtime.shortCircuit")) >= 0; }));
		const std::vector<int> rows = rowsOf(QStringLiteral("runtime.shortCircuit"), shortWire);
		TEST_COMPARE(rows.size(), std::size_t(1));
		if (rows.empty())
			return;
		const QString stageName = localized(project.definition(ids.stage)->name, uiLanguage());
		const QString location = locationOf(rows.front());
		TEST_ASSERT_M(location.contains(QStringLiteral("A2/A3/wire #%1 (%2)").arg(shortWire).arg(stageName)), location.toStdString());
		TEST_ASSERT_M(!location.contains(QStringLiteral("A1/")), location.toStdString());

		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>("dock.messages");
		TEST_ASSERT(dock != nullptr);
		if (!dock)
			return;
		dock->show();
		dock->raise();
		TEST_ASSERT(UnitTest::Gui::waitFor([dock]() { return dock->isVisible(); }));
		MessagesPanelTestHelpers::table()->scrollToItem(MessagesPanelTestHelpers::table()->item(rows.front(), 1));
		TEST_ASSERT(UnitTest::Gui::doubleClickCell(MessagesPanelTestHelpers::table(), rows.front(), 1));
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, &ids]() { return at(window.sheetView(), ids.stage, (InstancePath{ ids.a2, ids.a3 })); }));
		TEST_ASSERT(session.context().block == ids.stage && session.context().instancePath == (InstancePath{ ids.a2, ids.a3 }));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ shortWire });
		TEST_COMPARE(window.sheetView().attention(), shortWire);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Without Light's N wire, A3's pin N is open in A1 and in A2: Simulation > Check lists it once per instance path,
	// "A1/A3 (Light)" and "A2/A3 (Light)", and each row opens Light at its own instance.
	TEST_FUNCTION(unconnectedBlockPinPerInstance)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace NestedMessagesTestHelpers;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		const Id rootSheet = project.definition(ids.root)->sheets().front().id();
		const Id lightSheet = project.definition(ids.light)->sheets().front().id();
		// N port to A3's pin N: the segments (2,12)-(4,12), (4,12)-(4,14) and (4,14)-(9,14) (T-129).
		const QVariantList lightNWire = { 7, 10, 11 };
		for (const QVariant& id : lightNWire)
			TEST_ASSERT(project.definition(ids.light)->wire(Id(id.toULongLong())) != nullptr);
		TEST_ASSERT(window.showLocation(ids.light, lightSheet, { ids.a1 }) != nullptr);
		TEST_ASSERT(session.run(QStringLiteral("edit.delete"), { { "element", lightNWire } }).ok);
		TEST_ASSERT(window.showLocation(ids.root, rootSheet) != nullptr);

		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("erc.run"))));
		const std::vector<int> rows = rowsOf(QStringLiteral("erc.unconnectedPin"), ids.a3);
		TEST_COMPARE(rows.size(), std::size_t(2));
		if (rows.size() != 2)
			return;
		const QString lightName = localized(project.definition(ids.light)->name, uiLanguage());
		TEST_COMPARE(locationOf(rows[0]), QStringLiteral("A1/A3 (%1)").arg(lightName));
		TEST_COMPARE(locationOf(rows[1]), QStringLiteral("A2/A3 (%1)").arg(lightName));

		TEST_ASSERT(window.messages().activate(rows[1]));
		TEST_ASSERT(at(window.sheetView(), ids.light, { ids.a2 }));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ ids.a3 });
		TEST_COMPARE(window.sheetView().attention(), ids.a3);
		TEST_ASSERT(window.messages().activate(rows[0]));
		TEST_ASSERT(at(window.sheetView(), ids.light, { ids.a1 }));
	}
};

TEST_INSTANTIATE(TST_nestedMessages);

// @file TST_instrumentText.h
// @brief The value-text rule in the sheet view (T-178): a voltmeter placed on the supply of the latch example shows
// "24.0 V" on its symbol while simulating and the no-value dash when stopped. Unthreaded; sim.advance drives the
// time; no sleeps; no dialog opens.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>

namespace InstrumentTextTestHelpers
{
	using namespace CircuitSimulator;

	// The value-text shape of `symbol` and its rule number (AnimationState's depth-first numbering).
	inline const SymbolShape* valueText(const std::vector<SymbolShape>& shapes, std::size_t& index, std::size_t& found)
	{
		for (const SymbolShape& shape : shapes)
		{
			for (const SymbolRule& rule : shape.rules)
			{
				if (rule.kind == SymbolRule::Kind::Proportional && rule.target == SymbolRule::Target::Text)
				{
					found = index;
					return &shape;
				}
				++index;
			}
			if (const SymbolShape* inner = valueText(shape.shapes, index, found))
				return inner;
		}
		return nullptr;
	}

	inline QVariantList points(std::initializer_list<QPoint> list)
	{
		QVariantList result;
		for (const QPoint& p : list)
			result.push_back(QVariantList{ p.x(), p.y() });
		return result;
	}

	inline bool advance(ProjectSession& session, double seconds)
	{
		const bool ok = session.run(QStringLiteral("sim.advance"), { { "seconds", seconds } }).ok;
		QCoreApplication::processEvents();	// delivers the queued frame to the view
		return ok;
	}
}

class TST_instrumentText : public UnitTest::Test
{
	TEST_CLASS(TST_instrumentText)
public:
	TST_instrumentText()
		: Test("TST_instrumentText")
	{
		ADD_TEST(TST_instrumentText::voltmeterOnLatchSupply);
	}

private:
	TEST_FUNCTION(voltmeterOnLatchSupply)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace InstrumentTextTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		Project library;
		Diagnostic error;
		TEST_ASSERT(loadLibrary(QStringLiteral(":/library/electrical-basics.csim"), library, error));
		ProjectSession session;
		session.addLibrary(library);
		session.setThreaded(false);
		SheetView view(17);
		view.resize(900, 700);
		view.setSession(&session);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);

		// The voltmeter left of the supply G1 (2,10): + (-4,8) to L+ (2,8), - (-4,12) to M (2,12).
		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", "Voltmeter" }, { "x", -4 }, { "y", 10 } });
		TEST_ASSERT(placed.ok);
		const Id meter = placed.data.toULongLong();
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ { -4, 8 }, { 2, 8 } }) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ { -4, 12 }, { 2, 12 } }) } }).ok);
		view.fit();
		QCoreApplication::processEvents();

		const Definition* part = view.project() ? view.project()->definition(QUuid(QStringLiteral("{33b01959-ba3a-540c-a9b5-80f13ce0aed9}"))) : nullptr;	// stableId("voltmeter")
		const Symbol* symbol = part ? symbolOf(*part) : nullptr;
		TEST_ASSERT(symbol != nullptr);
		if (!symbol)
			return;
		std::size_t index = 0;
		std::size_t rule = 0;
		const SymbolShape* shape = valueText(symbol->shapes, index, rule);
		TEST_ASSERT(shape != nullptr);
		if (!shape)
			return;
		TEST_COMPARE(shownText(*shape, view.animation().value({}, meter, rule)), noValueText());

		// Simulating: the supply's 24 V.
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(advance(session, 0.2));
		view.repaint();
		QCoreApplication::processEvents();
		const AnimatedValue* value = view.animation().value({}, meter, rule);
		TEST_ASSERT(value != nullptr);
		TEST_COMPARE(shownText(*shape, value), QString("24.0 V"));

		// Stopped: no value, the dash.
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QCoreApplication::processEvents();
		view.repaint();
		QCoreApplication::processEvents();
		TEST_ASSERT(view.animation().value({}, meter, rule) == nullptr);
		TEST_COMPARE(shownText(*shape, view.animation().value({}, meter, rule)), noValueText());
	}
};

TEST_INSTANTIATE(TST_instrumentText);

// @file TST_symbolStyle.h
// @brief Library symbols to SN EN 60617 (T-189, D-061): the 31 revised parts keep every pin where develop had it
// (recorded list), carry the new revision with an English and German change note, coils and timers keep their outline
// empty, and the motor is split into Motor DC (A1-A2, the old id) and Motor 1~ (U1-U2, new).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"

namespace SymbolStyleTestHelpers
{
	struct RecordedPin
	{
		int id;
		int x;
		int y;
	};

	struct RecordedPart
	{
		const char* id;
		int revision;	// the revision T-189 gave the part
		std::vector<RecordedPin> pins;	// as in develop be4c4a7, before T-189
	};

	inline const std::vector<RecordedPart>& revisedParts()
	{
		static const std::vector<RecordedPart> parts = {
			{ "1410d0ad-08bc-54da-8118-09f866f5b249", 3, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Contactor / relay coil
			{ "1be89187-d939-5169-a9ab-1d018ad736dc", 2, { { 1, 0, -2 } } },	// Earth (PE)
			{ "2a000b75-15d1-56ee-8396-ded8e8cd261c", 4, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Pushbutton NC
			{ "42e64d71-cce3-576c-a720-0a6bfb926aab", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Position switch NC
			{ "4fda0d1d-ad60-550a-8378-2a17cf3b8dcd", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 } } },	// Position switch NO (2 contacts)
			{ "5347b0c2-2c5a-5c18-b8b9-d8dcfda667f7", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 }, { 7, 6, -2 }, { 8, 6, 2 } } },	// Pushbutton NO (4 contacts)
			{ "59b8945e-17c0-5504-be7e-dd1d3464339c", 2, { { 1, -1, -3 }, { 2, 1, -3 }, { 3, -1, 3 }, { 4, 1, 3 } } },	// Transformer 1~
			{ "5ed38dde-f479-5b60-be65-c9f347d32603", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 }, { 7, 6, -2 }, { 8, 6, 2 } } },	// Position switch NC (4 contacts)
			{ "61a28831-09cb-5aa9-8379-0c3233c71749", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 } } },	// Pushbutton NC (2 contacts)
			{ "64ef16b6-7f75-5bf7-b07d-1c78edd387d9", 2, { { 1, -2, -3 }, { 2, 0, -3 }, { 3, 2, -3 }, { 4, -3, 3 }, { 5, -1, 3 }, { 6, 1, 3 }, { 7, 3, 3 } } },	// Transformer 3~ (Yyn)
			{ "744f9c94-0195-500c-871c-a737d388f030", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Position switch NO
			{ "79490ac8-1fa4-581a-b85f-b0760a594e4c", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Position switch NO (3 contacts)
			{ "7e1600ed-9992-55f5-90c0-1c4b8afb030c", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Timer off-delay
			{ "9068cb49-d67f-5b07-b031-9973f8917c4c", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 } } },	// Pushbutton NO (2 contacts)
			{ "91842a6d-045d-5833-a59a-dd44c96e8b25", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 }, { 7, 6, -2 }, { 8, 6, 2 } } },	// Position switch NO (4 contacts)
			{ "91c0ba4d-c637-5a98-bcc5-fb1a9ce108f7", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Horn / buzzer
			{ "a9e78353-7332-5dea-b4b3-7f257a18a114", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Position switch NC (3 contacts)
			{ "a9fcfe6d-dac3-5dd1-ac04-30d1f1a0bf19", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 }, { 7, 6, -2 }, { 8, 6, 2 } } },	// Pushbutton NC (4 contacts)
			{ "ae0e0731-7898-5591-b183-29b10df35235", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Pushbutton NO (3 contacts)
			{ "b15eef73-2555-50d4-baba-d04c7acce62d", 3, { { 1, -2, -2 }, { 2, -2, 2 }, { 3, 0, -2 }, { 4, 0, 2 }, { 5, 2, -2 }, { 6, 2, 2 } } },	// Main contacts 3-pole
			{ "bcdeff93-a58a-5773-b4ca-d4e99aea198d", 4, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Pushbutton NO
			{ "bec06456-8384-5d27-a455-ed51c254350a", 3, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Motor DC (was Motor DC / 1~)
			{ "d2eeebb0-e8c9-5829-9200-14f389c7d00d", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 } } },	// Position switch NC (2 contacts)
			{ "e159b463-cd34-58fc-ac07-d37129870dc8", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Pushbutton NC (3 contacts)
			{ "f415e688-4179-578d-88d0-9e22a1376eae", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Timer on-delay
			{ "fc8faa10-c7b8-58e7-84ba-8a8474c8dec3", 4, { { 1, -2, -2 }, { 2, -2, 2 }, { 3, 0, -2 }, { 4, 0, 2 }, { 5, 2, -2 }, { 6, 2, 2 } } },	// Main switch 3-pole
			// The toroid moved up, clear of the larger terminal designations (G2).
			{ "95689011-75b9-5b04-a840-19fece5c72fc", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 }, { 7, 6, -2 }, { 8, 6, 2 } } },	// RCD 4-pole (3+N)
			{ "a5d3fe28-e2a8-535e-95bd-b7339b6a9f12", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 } } },	// RCD 2-pole (1+N)
			// Corner leads start straight, position marks further left: clear of the terminal designations (G2).
			{ "8ba13d3f-2dc3-567f-9c16-ef1b19343d2e", 6, { { 1, -2, -2 }, { 2, 0, -2 }, { 3, 2, -2 }, { 4, -2, 2 }, { 5, 0, 2 }, { 6, 2, 2 }, { 7, 3, 0 } } },	// Motor 3~ Y/Delta (6 terminals)
			{ "e5cfa0ec-cd41-5d40-a2e9-9b1d889a97eb", 6, { { 1, -2, -2 }, { 2, 0, -2 }, { 3, 2, -2 }, { 4, 3, 0 } } },	// Motor 3~ (U V W)
			{ "ff3631ee-30de-5134-9231-ba7f2c95f8e0", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 } } },	// Selector switch 0-I-II
		};
		return parts;
	}

	inline std::vector<std::string> designations(const CircuitSimulator::Definition& part)
	{
		std::vector<std::string> out;
		for (const CircuitSimulator::PinDecl& pin : part.pins())
			out.push_back(pin.designation.toStdString());
		return out;
	}
}

class TST_symbolStyle : public UnitTest::Test
{
	TEST_CLASS(TST_symbolStyle)
public:
	TST_symbolStyle()
		: Test("TST_symbolStyle")
	{
		ADD_TEST(TST_symbolStyle::pinsUnchanged);
		ADD_TEST(TST_symbolStyle::revisionsAndNotes);
		ADD_TEST(TST_symbolStyle::coilsStayEmpty);
		ADD_TEST(TST_symbolStyle::motorSplit);
	}

private:
	// Every revised part has exactly the pins it had before T-189: same ids, same positions, same order.
	TEST_FUNCTION(pinsUnchanged)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace SymbolStyleTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		TEST_COMPARE(revisedParts().size(), std::size_t(31));
		for (const RecordedPart& recorded : revisedParts())
		{
			const Definition* part = library.definition(QUuid::fromString(QLatin1String(recorded.id)));
			TEST_ASSERT_M(part != nullptr, recorded.id);
			if (!part)
				continue;
			TEST_ASSERT_M(part->pins().size() == recorded.pins.size(), recorded.id);
			for (std::size_t k = 0; k < std::min(part->pins().size(), recorded.pins.size()); ++k)
			{
				const PinDecl& pin = part->pins()[k];
				const RecordedPin& expected = recorded.pins[k];
				TEST_ASSERT_M(int(pin.id()) == expected.id && pin.position == QPoint(expected.x, expected.y),
							  std::string(recorded.id) + " pin " + std::to_string(expected.id));
			}
		}
	}

	// Each revised part is at its T-189 revision with a change note for it in English and German.
	TEST_FUNCTION(revisionsAndNotes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace SymbolStyleTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const RecordedPart& recorded : revisedParts())
		{
			const Definition* part = library.definition(QUuid::fromString(QLatin1String(recorded.id)));
			if (!part)
				continue;
			TEST_ASSERT_M(part->revision == recorded.revision, std::string(recorded.id) + " revision " + std::to_string(part->revision));
			bool noted = false;
			for (const ChangeNote& note : part->changeNotes)
				noted = noted || (note.revision == recorded.revision && note.text.count("en") && note.text.count("de") && !note.text.at("de").isEmpty());
			TEST_ASSERT_M(noted, std::string("change note of ") + recorded.id);
		}
	}

	// Coil and timers draw no text inside the coil outline (x -0.8..0.8): the rated voltage is written beside it.
	TEST_FUNCTION(coilsStayEmpty)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const char* type : { "coil", "ton", "tof" })
		{
			const Definition* part = library.definition(stableId(type));
			const Symbol* symbol = part ? symbolOf(*part) : nullptr;
			TEST_ASSERT_M(symbol != nullptr, type);
			if (!symbol)
				continue;
			for (const SymbolText& field : symbol->texts)
				TEST_ASSERT_M(field.position.x() >= 1.4 && field.anchor == TextAnchor::Left, std::string(type) + "." + field.key.toStdString());
		}
	}

	// The old "Motor DC / 1~" id is the DC motor with A1-A2; Motor 1~ is a new part with U1-U2 at 230 V. Both are
	// Loads with the same parameters, so an updated DC or AC motor simulates as before.
	TEST_FUNCTION(motorSplit)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace SymbolStyleTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Definition* dc = library.definition(stableId("motor"));
		const Definition* ac = library.definition(stableId("motor1"));
		TEST_ASSERT(dc && ac);
		if (!dc || !ac)
			return;
		TEST_COMPARE(localized(dc->name, "en"), QString("Motor DC"));
		TEST_COMPARE(localized(ac->name, "de"), QString("Motor 1~"));
		TEST_ASSERT(designations(*dc) == std::vector<std::string>({ "A1", "A2" }));
		TEST_ASSERT(designations(*ac) == std::vector<std::string>({ "U1", "U2" }));
		TEST_COMPARE(dc->behaviour, ac->behaviour);
		TEST_COMPARE(dc->tagLetter, ac->tagLetter);
		TEST_COMPARE(dc->parameters.size(), ac->parameters.size());
		const ParameterDecl* volts = ac->parameter(Keys::kRatedVoltage);
		TEST_ASSERT(volts && volts->defaultValue == ParameterValue(230.0));
		TEST_COMPARE(ac->revision, 1);
		TEST_ASSERT(ac->variantOf.isNull());
	}
};

TEST_INSTANTIATE(TST_symbolStyle);

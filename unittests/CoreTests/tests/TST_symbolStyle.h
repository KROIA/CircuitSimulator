// @file TST_symbolStyle.h
// @brief Library symbols to SN EN 60617 (T-189, D-061): the 31 revised parts keep every pin where develop had it
// (recorded list), carry the new revision with an English and German change note, coils and timers keep their outline
// empty, and the motor is split into Motor DC (A1-A2, the old id) and Motor 1~ (U1-U2, new). M5 bug batch A (I-047,
// I-044, I-049): the 41 parts it changed keep their pins too (second list); every data line sits 1.0 below its tag;
// the instruments draw no label that repeats a terminal designation and write their value under the tag; the fuse
// bodies of the fuse switch-disconnector stay clear of the lower terminal numbers. I-054: the horn is drawn as the IEC
// horn (a funnel opening to the right), not as the buzzer half circle. T-198: the logic library's symbols (08 section
// 3.8 draft) keep their pins on the grid inside the bounds, inputs left and outputs right (signal flow left to right),
// the gates as IEC 60617-12 boxes 4 wide with their qualifier and a negation circle at NOT, NAND and NOR.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"
#include <QtMath>
#include <cmath>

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

	// The parts M5 bug batch A changed (I-047, I-044, I-049): data lines 1.0 below the tag, instrument texts, the fuse
	// switch-disconnector's fuse bodies and the overload relay's setting range. Revision: the one the batch gave the
	// part; pins as in develop c784083, before the batch.
	inline const std::vector<RecordedPart>& layoutParts()
	{
		static const std::vector<RecordedPart> parts = {
			{ "19f5cec1-4f6f-55f1-971a-5a21f8978dfc", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (14-20 A) (rev 1)
			{ "20fd5288-c2c0-51ac-be48-8c6c37fb7d90", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 } } },	// MCB 1+N (rev 1)
			{ "27ca0de0-d930-5af3-a1b4-8a9003399078", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (1.1-1.6 A) (rev 1)
			{ "2adcbec1-cafe-50d1-a4ab-88a91c681935", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.35-0.5 A) (rev 1)
			{ "30336352-4a77-5c17-a913-b0b2915d0a02", 2, { { 1, 0, 2 }, { 2, 0, -2 }, { 3, -2, 0 } } },	// Multimeter (rev 1)
			{ "33b01959-ba3a-540c-a9b5-80f13ce0aed9", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Voltmeter (rev 1)
			{ "36513974-5a50-54c3-aae5-fe115b96df31", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.14-0.2 A) (rev 1)
			{ "4b09b051-b238-513a-9539-39ffd9d43662", 3, { { 1, 0, -2 }, { 2, 0, 2 } } },	// DC supply (rev 2)
			{ "52719f99-90f4-53d1-bfd6-6d7cea84d628", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (2.2-3.2 A) (rev 1)
			{ "579a5d52-3e4d-5900-97f1-281d8190d59e", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.11-0.16 A) (rev 1)
			{ "5f2089e8-2344-5c5d-8ef5-14ce19a115ed", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Inductor (rev 1)
			{ "5f64ebbc-541e-563a-bf87-f0d1fbe6584b", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (11-16 A) (rev 1)
			{ "723bf89e-69bf-5897-89ff-517e4f81c825", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (20-25 A) (rev 1)
			{ "75885b43-7c2e-5de9-8c1a-b42fdb998a84", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Ammeter (rev 1)
			{ "7722c994-1c8c-54fd-be56-d6195d620371", 3, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Rheostat (rev 2)
			{ "7eb44faf-ecb5-5a24-8d59-9582a8357645", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (7-10 A) (rev 1)
			{ "81413a30-cf79-53e5-83a5-0b4e2914b3ca", 3, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 }, { 7, 6, -2 }, { 8, 6, 2 }, { 9, 8, -2 }, { 10, 8, 2 } } },	// Thermal overload relay (rev 2)
			{ "86de75b8-f1e7-5a38-aedd-517225b7d231", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (5.5-8 A) (rev 1)
			{ "8797b441-9a40-5077-9b8d-d2a32991c146", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Fuse gG 1-pole (rev 1)
			{ "8e01aa8e-2173-5515-8b3d-8f145e763a00", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.9-1.25 A) (rev 1)
			{ "93b2829f-7449-5a6a-bcf1-f8b03336fb7b", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Fuse switch-disconnector 3-pole (rev 1)
			// T-220: rev 4, its contact mirror placed left of and below the poles (symbol key mirror.at).
			{ "95689011-75b9-5b04-a840-19fece5c72fc", 4, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 }, { 7, 6, -2 }, { 8, 6, 2 } } },	// RCD 4-pole (3+N) (rev 2)
			{ "987a2a9d-b442-5588-967d-666638995c76", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.7-1 A) (rev 1)
			{ "9a4e2f33-8f0c-51e0-9e19-4bdd99b157a1", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (9-12.5 A) (rev 1)
			{ "9e20db24-6924-5f1d-ae66-8996a1a79c91", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (17-22 A) (rev 1)
			{ "a1111b94-1312-5c31-95c6-8209dd2e0772", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (4.5-6.3 A) (rev 1)
			{ "a5c69f51-0a3d-54b4-9ea8-e8b6ff0633bd", 4, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (rev 3)
			{ "a5d3fe28-e2a8-535e-95bd-b7339b6a9f12", 3, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 } } },	// RCD 2-pole (1+N) (rev 2)
			{ "a74ce745-252b-5438-bc2a-486037374e6c", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (1.4-2 A) (rev 1)
			{ "aadc1e4d-5b77-5701-84ba-372e69927678", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (2.8-4 A) (rev 1)
			{ "b6b67b35-991a-5f59-bfe0-37809d6d3d10", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Resistor (rev 1)
			{ "bc1d341e-32da-5cd1-b97f-b448a28e464b", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.45-0.63 A) (rev 1)
			{ "c2419a38-6c46-520f-a40e-6dcc74ce343b", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.22-0.32 A) (rev 1)
			{ "c65c16a0-5434-5414-ad34-c205f1a3924c", 3, { { 1, 0, -2 }, { 2, 0, 2 } } },	// Capacitor (rev 2)
			{ "c8fda0c8-6020-5ebb-a50d-eaa6a50d9d80", 2, { { 1, 0, -2 }, { 2, 0, 2 } } },	// MCB 1-pole (rev 1)
			{ "d580686a-5789-50ea-8254-0cb33fbd3bee", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.28-0.4 A) (rev 1)
			{ "ece08e4f-2e90-56c8-81ee-b7032ec2bfc9", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// MCB 3-pole (rev 1)
			{ "ef90b1da-375f-5c10-8fcf-45a2b5781162", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, -2, -1 }, { 4, -2, 1 } } },	// Wattmeter 1~ (rev 1)
			{ "f18b6087-bc94-5e56-894d-5f843aa30883", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (3.5-5 A) (rev 1)
			{ "f8145db9-2e6f-52d5-b627-8f0268135eb7", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.55-0.8 A) (rev 1)
			{ "fd156485-6fe2-591e-83d0-2dcaed1165a2", 2, { { 1, 0, -2 }, { 2, 0, 2 }, { 3, 2, -2 }, { 4, 2, 2 }, { 5, 4, -2 }, { 6, 4, 2 } } },	// Motor protection switch 3-pole (0.18-0.25 A) (rev 1)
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
		ADD_TEST(TST_symbolStyle::dataLinesBelowTag);
		ADD_TEST(TST_symbolStyle::instrumentTexts);
		ADD_TEST(TST_symbolStyle::fuseBodiesClear);
		ADD_TEST(TST_symbolStyle::hornIsFunnel);
		ADD_TEST(TST_symbolStyle::logicSymbols);
	}

private:
	// Every revised part has exactly the pins it had before T-189 (and before batch A): same ids, same positions, same
	// order.
	TEST_FUNCTION(pinsUnchanged)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace SymbolStyleTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		TEST_COMPARE(revisedParts().size(), std::size_t(31));
		TEST_COMPARE(layoutParts().size(), std::size_t(41));
		std::vector<RecordedPart> recordedParts = revisedParts();
		recordedParts.insert(recordedParts.end(), layoutParts().begin(), layoutParts().end());
		for (const RecordedPart& recorded : recordedParts)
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

	// Each revised part is at its T-189 revision (or a later one: the RCDs got another in batch A) and each part of
	// batch A at its batch revision, with a change note for it in English and German.
	TEST_FUNCTION(revisionsAndNotes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace SymbolStyleTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		std::vector<std::pair<RecordedPart, bool>> recordedParts;
		for (const RecordedPart& recorded : revisedParts())
			recordedParts.emplace_back(recorded, false);
		for (const RecordedPart& recorded : layoutParts())
			recordedParts.emplace_back(recorded, true);
		for (const auto& [recorded, exact] : recordedParts)
		{
			const Definition* part = library.definition(QUuid::fromString(QLatin1String(recorded.id)));
			if (!part)
				continue;
			// T-224 gave every driver part one more revision for its contact mirror place, T-230 every part with an NC
			// contact one for the blade crossing the fixed contact; a part of batch A is above its batch revision by
			// exactly the later revisions with one of these notes.
			int later = 0;
			for (const ChangeNote& note : part->changeNotes)
				later += note.revision > recorded.revision && note.text.count("en") &&
								 (note.text.at("en").startsWith(QStringLiteral("The contact mirror sits below and left of the terminals")) ||
								  note.text.at("en").startsWith(QStringLiteral("The break contact is drawn with the moving and the fixed contact crossing")))
							 ? 1
							 : 0;
			TEST_ASSERT_M(exact ? part->revision == recorded.revision + later : part->revision >= recorded.revision,
						  std::string(recorded.id) + " revision " + std::to_string(part->revision));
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

	// No part keeps a data line 0.75 below its tag (I-047): every other text field at the tag's x sits at least 1.0
	// below the tag's anchor, so the 2.5 mm tag and the data line do not crowd each other.
	TEST_FUNCTION(dataLinesBelowTag)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		int lines = 0;
		for (const auto& [id, definition] : library.definitions())
		{
			const Symbol* symbol = definition.kind() == Definition::Kind::Part ? symbolOf(definition) : nullptr;
			if (!symbol)
				continue;
			const SymbolText* tag = nullptr;
			for (const SymbolText& field : symbol->texts)
				tag = field.key == QStringLiteral("tag") ? &field : tag;
			if (!tag)
				continue;
			for (const SymbolText& field : symbol->texts)
				if (&field != tag && field.anchor == tag->anchor && std::abs(field.position.x() - tag->position.x()) < 1e-9 && field.position.y() > tag->position.y())
				{
					++lines;
					TEST_ASSERT_M(field.position.y() - tag->position.y() >= 1.0 - 1e-9,
								  localized(definition.name, "en").toStdString() + "." + field.key.toStdString() + " of " + id.toString().toStdString());
				}
		}
		TEST_ASSERT(lines >= 37 + 27);	// the 37 parts of batch A and the 27 overload relay variants, with the older ones
	}

	// The instruments (I-047, I-044): no static text repeats a terminal designation (the renderer writes those beside
	// the leads), and the value text sits under the tag, left-aligned with it and 1.0 below its anchor, so it clears the
	// circle (r 1.2), the 2.5 mm tag and the designations on the left.
	TEST_FUNCTION(instrumentTexts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const char* type : { "voltmeter", "ammeter", "wattmeter", "multimeter" })
		{
			const Definition* part = library.definition(stableId(type));
			const Symbol* symbol = part ? symbolOf(*part) : nullptr;
			TEST_ASSERT_M(symbol != nullptr, type);
			if (!symbol)
				continue;
			QStringList repeated = { QStringLiteral("+"), QString(QChar(0x2212)) };
			for (const PinDecl& pin : part->pins())
				repeated << pin.designation;
			const SymbolText* tag = nullptr;
			for (const SymbolText& field : symbol->texts)
				tag = field.key == QStringLiteral("tag") ? &field : tag;
			TEST_ASSERT_M(tag != nullptr, type);
			int values = 0;
			for (const SymbolShape& shape : symbol->shapes)
			{
				if (shape.type != SymbolShape::Type::Text)
					continue;
				if (shape.rules.empty())
				{
					TEST_ASSERT_M(!repeated.contains(shape.text), std::string(type) + " repeats " + shape.text.toStdString());
					continue;
				}
				++values;
				TEST_ASSERT_M(tag && shape.anchor == TextAnchor::Left && std::abs(shape.position.x() - tag->position.x()) < 1e-9
								  && std::abs(shape.position.y() - tag->position.y() - 1.0) < 1e-9,
							  type);
			}
			TEST_COMPARE(values, 1);
		}
	}

	// The fuse bodies of the fuse switch-disconnector (I-047) stay above y 1.0 at rest, clear of the lower terminal
	// numbers (0.72 high, centred 0.5 above the pins at y 2).
	TEST_FUNCTION(fuseBodiesClear)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Definition* part = library.definition(stableId("fuse3"));
		const Symbol* symbol = part ? symbolOf(*part) : nullptr;
		TEST_ASSERT(symbol != nullptr);
		if (!symbol)
			return;
		int bodies = 0;
		for (const SymbolShape& group : symbol->shapes)
			for (const SymbolShape& shape : group.shapes)
				if (shape.type == SymbolShape::Type::Polyline && shape.closed)
				{
					++bodies;
					for (const QPointF& point : shape.points)
						TEST_ASSERT_M(point.y() <= 1.0, std::to_string(point.x()) + "," + std::to_string(point.y()));
				}
		TEST_COMPARE(bodies, 3);
	}

	// The horn (I-054) at revision 3 with an English and German note: one closed, paper-filled funnel whose narrow
	// throat sits on the leads (x 0) and whose mouth opens to the right; no filled half disc (the buzzer form). The two
	// sound arcs lie right of the mouth and are invisible at rest; the tag sits right of them. Pins as before.
	TEST_FUNCTION(hornIsFunnel)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Definition* part = library.definition(stableId("horn"));
		const Symbol* symbol = part ? symbolOf(*part) : nullptr;
		TEST_ASSERT(symbol != nullptr);
		if (!symbol)
			return;
		TEST_COMPARE(part->revision, 3);
		bool noted = false;
		for (const ChangeNote& note : part->changeNotes)
			noted = noted || (note.revision == 3 && note.text.count("en") && note.text.count("de") && !note.text.at("de").isEmpty());
		TEST_ASSERT(noted);
		TEST_ASSERT(part->pins().size() == 2 && part->pins()[0].position == QPoint(0, -2) && part->pins()[1].position == QPoint(0, 2));

		const SymbolShape* funnel = nullptr;
		double mouth = 0.0;
		int arcs = 0;
		for (const SymbolShape& shape : symbol->shapes)
		{
			if (shape.type == SymbolShape::Type::Polyline && shape.closed)
			{
				TEST_ASSERT(funnel == nullptr);
				funnel = &shape;
			}
			if (shape.type == SymbolShape::Type::Arc)
			{
				TEST_ASSERT_M(shape.fill.isEmpty() && shape.stroke.isEmpty() && !shape.rules.empty(), "sound arcs only");
				++arcs;
			}
		}
		TEST_ASSERT(funnel != nullptr);
		if (!funnel)
			return;
		TEST_COMPARE(funnel->fill, QStringLiteral("fill"));
		double throat = 0.0;
		for (const QPointF& point : funnel->points)
		{
			mouth = std::max(mouth, point.x());
			if (std::abs(point.x()) < 0.3)
				throat = std::max(throat, std::abs(point.y()));
		}
		double rim = 0.0;
		for (const QPointF& point : funnel->points)
			if (std::abs(point.x() - mouth) < 1e-9)
				rim = std::max(rim, std::abs(point.y()));
		TEST_ASSERT(mouth >= 1.0 && throat <= 0.3 && rim >= 2.5 * throat);
		TEST_COMPARE(arcs, 2);
		for (const SymbolShape& shape : symbol->shapes)
			if (shape.type == SymbolShape::Type::Arc)
				TEST_ASSERT(shape.position.x() + shape.radius * std::cos(qDegreesToRadians(shape.startAngle)) > mouth);
		const SymbolText* tag = nullptr;
		for (const SymbolText& field : symbol->texts)
			tag = field.key == QStringLiteral("tag") ? &field : tag;
		TEST_ASSERT(tag && tag->anchor == TextAnchor::Left && tag->position.x() >= symbol->bounds.right());
	}

	// The logic library (T-198, D-065 Q5): every pin on the integer grid and inside the bounds; logic inputs (IN*, EN) at
	// x < 0, logic outputs (OUT) at x > 0, so signals flow left to right. Gates: a box from x -2 to 2, 2 x max(inputs, 2)
	// high from y -2, inputs on the pitch of 2 from y -1 (top-aligned, 1 grid unit lead each), OUT at (3, 0); the
	// qualifier text (&, >=1, =1, 1) inside the box; a negation circle at the output of NOT, NAND and NOR; the tag above.
	// Bridges (T-200): an I/O module box from (-2, -2) to (2, 2), the electrical terminals at the top and the bottom
	// (y -3 and 3), the logic pin at the side (3, 0) or (-3, 0); the tag beside the box. Constants: the tag above the box,
	// clear of the output wire and the value (I-057). IEC function blocks (T-199): an FBD box from (-2, -2) to (2, 2), the
	// block name inside at the top, every pin named inside the box, pins at x -3 or 3 on rows -1, 0 or 1, the tag above.
	TEST_FUNCTION(logicSymbols)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(QStringLiteral(":/library/logic-basics.csim"));
		TEST_ASSERT(!library.definitions().empty());
		std::string problems;
		for (const auto& [id, part] : library.definitions())
		{
			const std::string name = localized(part.name, "en").toStdString();
			const Symbol* symbol = symbolOf(part);
			if (!symbol)
			{
				problems += "\nno IEC symbol: " + name;
				continue;
			}
			for (const PinDecl& pin : part.pins())
			{
				if (!symbol->bounds.contains(QPointF(pin.position)))
					problems += "\npin " + pin.name.toStdString() + " outside the bounds of " + name;
				if (pin.domain != Keys::kLogic)
				{
					if (std::abs(pin.position.y()) != 3)
						problems += "\nelectrical pin " + pin.name.toStdString() + " not at the top or the bottom of " + name;
					continue;
				}
				const bool output = behaviourLogicOutputs(part.behaviour).contains(pin.name);
				if (output ? pin.position.x() <= 0 : pin.position.x() >= 0)
					problems += "\npin " + pin.name.toStdString() + " on the wrong side of " + name;
			}
			const SymbolText* tag = nullptr;
			for (const SymbolText& field : symbol->texts)
				tag = field.key == QStringLiteral("tag") ? &field : tag;
			if (part.behaviour == Keys::kConstant && (!tag || tag->anchor != TextAnchor::Bottom || tag->position.x() != 0 || tag->position.y() >= -1))
				problems += "\ntag of " + name;
			if (part.behaviour == Keys::kBridge)
			{
				const SymbolShape* box = nullptr;
				for (const SymbolShape& shape : symbol->shapes)
					if (shape.type == SymbolShape::Type::Rect && !box)
						box = &shape;
				if (!box || box->points.size() != 2 || box->points[0] != QPointF(-2, -2) || box->points[1] != QPointF(2, 2))
					problems += "\nbox of " + name;
				const QPoint logic = part.pins().back().position;
				if (logic != QPoint(3, 0) && logic != QPoint(-3, 0))
					problems += "\nlogic pin of " + name;
				// The tag on the side away from the logic pin, clear of the box.
				const bool left = logic.x() > 0;
				if (!tag || tag->anchor != (left ? TextAnchor::Right : TextAnchor::Left) || std::abs(tag->position.x()) <= 2 || (tag->position.x() < 0) != left)
					problems += "\ntag of " + name;
			}
			const QStringList blocks = { Keys::kTimer, Keys::kCounter, Keys::kFlipFlop, Keys::kEdge, Keys::kCompare, Keys::kArithmetic, Keys::kConvert };
			if (blocks.contains(part.behaviour))
			{
				const SymbolShape* box = nullptr;
				QStringList texts;
				for (const SymbolShape& shape : symbol->shapes)
				{
					if (shape.type == SymbolShape::Type::Rect && !box)
						box = &shape;
					if (shape.type == SymbolShape::Type::Text)
						texts.append(shape.text);
				}
				if (!box || box->points.size() != 2 || box->points[0] != QPointF(-2, -2) || box->points[1] != QPointF(2, 2))
					problems += "\nbox of " + name;
				for (const PinDecl& pin : part.pins())
				{
					if (std::abs(pin.position.x()) != 3 || std::abs(pin.position.y()) > 1)
						problems += "\nposition of " + pin.name.toStdString() + " of " + name;
					if (!texts.contains(pin.name))
						problems += "\nno name of " + pin.name.toStdString() + " in " + name;
				}
				if (!tag || tag->anchor != TextAnchor::Bottom || tag->position.y() >= -2)
					problems += "\ntag of " + name;
			}
			if (part.behaviour != Keys::kGate)
				continue;
			const int inputs = int(part.pins().size()) - 1;
			const double height = 2.0 * std::max(inputs, 2);
			const SymbolShape* box = nullptr;
			QString qualifier;
			bool negated = false;
			for (const SymbolShape& shape : symbol->shapes)
			{
				if (shape.type == SymbolShape::Type::Rect && !box)
					box = &shape;
				if (shape.type == SymbolShape::Type::Text)
					qualifier = shape.text;
				if (shape.type == SymbolShape::Type::Circle && std::abs(shape.position.x() - 2.25) < 1e-9 && std::abs(shape.position.y()) < 1e-9)
					negated = true;
			}
			if (!box || box->points.size() != 2 || box->points[0] != QPointF(-2, -2) || box->points[1] != QPointF(2, -2 + height))
				problems += "\nbox of " + name;
			const QString kind = std::get<QString>(part.parameter(Keys::kKind)->defaultValue);
			const QString want = kind == Keys::kAnd || kind == Keys::kNand ? QStringLiteral("&")
								 : kind == Keys::kOr || kind == Keys::kNor ? QString::fromUtf8("\xe2\x89\xa5" "1")
								 : kind == Keys::kXor ? QStringLiteral("=1") : QStringLiteral("1");
			if (qualifier != want)
				problems += "\nqualifier of " + name;
			if (negated != (kind == Keys::kNot || kind == Keys::kNand || kind == Keys::kNor))
				problems += "\nnegation circle of " + name;
			for (const PinDecl& pin : part.pins())
			{
				const bool output = pin.name == QStringLiteral("OUT");
				const int k = output ? 0 : pin.name.mid(2).toInt();
				const QPoint at = output ? QPoint(3, 0) : QPoint(-3, inputs == 1 ? 0 : 2 * k - 3);
				if (pin.position != at)
					problems += "\nposition of " + pin.name.toStdString() + " of " + name;
			}
			if (!tag || tag->anchor != TextAnchor::Bottom || tag->position.y() >= -2)
				problems += "\ntag of " + name;
		}
		TEST_ASSERT_M(problems.empty(), "logic symbols:" + problems);
	}
};

TEST_INSTANTIATE(TST_symbolStyle);

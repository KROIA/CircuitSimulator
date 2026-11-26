// @file TST_delayedContacts.h
// @brief Contacts driven by a timer draw the IEC delay mark (T-190, D-061 G3): the delay derived from the binding
// (on-delay and off-delay timers, make and break contacts, coil-driven and unbound contacts, rebinding), and the mark
// drawn left of the blade of a timer-driven contact only, turning with the part.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"
#include "tests/TST_render.h"
#include <QImage>
#include <QPainter>

namespace DelayedContactTestHelpers
{
	using namespace CircuitSimulator;

	const QUuid kOffDelayTimer = QUuid(QStringLiteral("{7e1600ed-9992-55f5-90c0-1c4b8afb030c}"));

	// The star-delta example: -T1 (on-delay, at 42,46) drives the NC contact at (50,35) and the NO contact at (58,35);
	// the NC contact at (50,40) follows -Q2 (a coil, at 58,46).
	struct StarDelta
	{
		Project project;
		Id timer = 0;
		Id timerNc = 0;
		Id timerNo = 0;
		Id coilNc = 0;
		Id coil = 0;
	};

	inline StarDelta starDelta()
	{
		using RenderTestHelpers::instanceAt;
		StarDelta s;
		s.project = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kStarDeltaPath);
		const Definition* block = s.project.definition(s.project.root);
		if (!block || block->sheets().empty())
			return s;
		const Id sheet = block->sheets().front().id();
		s.timer = instanceAt(*block, sheet, { 42, 46 });
		s.timerNc = instanceAt(*block, sheet, { 50, 35 });
		s.timerNo = instanceAt(*block, sheet, { 58, 35 });
		s.coilNc = instanceAt(*block, sheet, { 50, 40 });
		s.coil = instanceAt(*block, sheet, { 58, 46 });
		return s;
	}

	// Dark pixels (Print theme: ink on white) in the grid rect `area` of an image of `shown` at 20 px per grid.
	inline int inkIn(const QImage& image, const QRectF& shown, const QRectF& area)
	{
		const int px = RenderTestHelpers::kPixelsPerGrid;
		int count = 0;
		for (int y = int((area.top() - shown.top()) * px); y < int((area.bottom() - shown.top()) * px); ++y)
			for (int x = int((area.left() - shown.left()) * px); x < int((area.right() - shown.left()) * px); ++x)
			{
				const QColor c = image.pixelColor(x, y);
				if (c.red() + c.green() + c.blue() < 3 * 128)
					++count;
			}
		return count;
	}

	// The grid rect `shown` of the root sheet in the Print theme at 20 px per grid, on white.
	inline QImage renderArea(const Project& project, const QRectF& shown)
	{
		const Definition& block = *project.definition(project.root);
		const int px = RenderTestHelpers::kPixelsPerGrid;
		QImage image(int(shown.width() * px), int(shown.height() * px), QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::white);
		SheetRenderer renderer(project, block, block.sheets().front().id(), Theme::get(Theme::Kind::Print));
		QPainter painter(&image);
		painter.scale(px, px);
		painter.translate(-shown.topLeft());
		renderer.paint(painter, shown);
		painter.end();
		return image;
	}
}

class TST_delayedContacts : public UnitTest::Test
{
	TEST_CLASS(TST_delayedContacts)
public:
	TST_delayedContacts()
		: Test("TST_delayedContacts")
	{
		ADD_TEST(TST_delayedContacts::onDelayContacts);
		ADD_TEST(TST_delayedContacts::offDelayContacts);
		ADD_TEST(TST_delayedContacts::coilDrivenAndUnbound);
		ADD_TEST(TST_delayedContacts::rebindingUpdatesTheDelay);
		ADD_TEST(TST_delayedContacts::markDrawnForTimerContactOnly);
	}

private:
	// -T1 is an on-delay timer: its make and break contacts are on-delay; the device map holds T1 only.
	TEST_FUNCTION(onDelayContacts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DelayedContactTestHelpers;

		const StarDelta s = starDelta();
		const Definition* block = s.project.definition(s.project.root);
		TEST_ASSERT(block && s.timer && s.timerNc && s.timerNo && s.coilNc && s.coil);
		if (!block || !s.timer || !s.timerNc || !s.timerNo || !s.coilNc || !s.coil)
			return;
		TEST_ASSERT(driverDelay(s.project, *block->instance(s.timer)) == ContactDelay::OnDelay);
		TEST_ASSERT(driverDelay(s.project, *block->instance(s.coil)) == ContactDelay::None);
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timerNc)) == ContactDelay::OnDelay);
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timerNo)) == ContactDelay::OnDelay);
		// The timer itself is no follower.
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timer)) == ContactDelay::None);
		const std::map<Id, ContactDelay> delays = deviceDelays(s.project, *block);
		TEST_COMPARE(delays.size(), std::size_t(1));
		TEST_ASSERT(delays.count(block->instance(s.timer)->device()) == 1);
	}

	// The same timer as the library's off-delay timer, and an on-delay timer whose own timing says off-delay: its
	// contacts are off-delay.
	TEST_FUNCTION(offDelayContacts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DelayedContactTestHelpers;

		StarDelta s = starDelta();
		Definition* block = s.project.definition(s.project.root);
		TEST_ASSERT(block && s.timer);
		if (!block || !s.timer)
			return;
		const Project library = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath);
		const Definition* offDelay = library.definition(kOffDelayTimer);
		TEST_ASSERT(offDelay != nullptr);
		if (!offDelay)
			return;
		s.project.addDefinition(*offDelay);
		block = s.project.definition(s.project.root);
		const QUuid onDelay = block->instance(s.timer)->definition;
		block->instance(s.timer)->definition = kOffDelayTimer;
		TEST_ASSERT(driverDelay(s.project, *block->instance(s.timer)) == ContactDelay::OffDelay);
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timerNc)) == ContactDelay::OffDelay);
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timerNo)) == ContactDelay::OffDelay);

		block->instance(s.timer)->definition = onDelay;
		block->instance(s.timer)->parameters[Keys::kTiming] = Keys::kOffDelay;
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timerNo)) == ContactDelay::OffDelay);
		block->instance(s.timer)->parameters[Keys::kTiming] = Keys::kNoTiming;
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timerNo)) == ContactDelay::None);
	}

	// A contact that follows a coil, and an unbound one, have no delay.
	TEST_FUNCTION(coilDrivenAndUnbound)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DelayedContactTestHelpers;

		StarDelta s = starDelta();
		Definition* block = s.project.definition(s.project.root);
		TEST_ASSERT(block && s.coilNc && s.timerNo);
		if (!block || !s.coilNc || !s.timerNo)
			return;
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.coilNc)) == ContactDelay::None);
		TEST_ASSERT(block->setDevice(s.timerNo, 0));
		TEST_ASSERT(isUnboundFollower(s.project, *block->instance(s.timerNo)));
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timerNo)) == ContactDelay::None);
	}

	// Rebinding a contact from the timer to a coil drops the delay, binding a coil's contact to the timer gives it.
	TEST_FUNCTION(rebindingUpdatesTheDelay)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DelayedContactTestHelpers;

		StarDelta s = starDelta();
		Definition* block = s.project.definition(s.project.root);
		TEST_ASSERT(block && s.timer && s.coil && s.timerNo && s.coilNc);
		if (!block || !s.timer || !s.coil || !s.timerNo || !s.coilNc)
			return;
		const Id timerDevice = block->instance(s.timer)->device();
		const Id coilDevice = block->instance(s.coil)->device();
		TEST_ASSERT(block->setDevice(s.timerNo, coilDevice));
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timerNo)) == ContactDelay::None);
		TEST_ASSERT(block->setDevice(s.coilNc, timerDevice));
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.coilNc)) == ContactDelay::OnDelay);
		TEST_ASSERT(block->setDevice(s.timerNo, timerDevice));
		TEST_ASSERT(contactDelay(s.project, *block, *block->instance(s.timerNo)) == ContactDelay::OnDelay);
	}

	// The mark lies left of the blade (symbol x -0.95 to -0.6 around the blade's middle) of the timer's make contact;
	// bound to a coil the same place stays empty. Turned by 90 the mark turns with the part (above the pivot line).
	TEST_FUNCTION(markDrawnForTimerContactOnly)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DelayedContactTestHelpers;

		StarDelta s = starDelta();
		Definition* block = s.project.definition(s.project.root);
		TEST_ASSERT(block && s.coil && s.timerNo);
		if (!block || !s.coil || !s.timerNo)
			return;
		const QRectF shown(54, 31, 8, 8);
		const QRectF mark(58 - 0.95, 35 - 0.15, 0.35, 0.4);
		const int timerInk = inkIn(renderArea(s.project, shown), shown, mark);
		TEST_ASSERT_M(timerInk >= 15, "mark of the timer-driven contact: " + std::to_string(timerInk));

		const Id timerDevice = block->instance(s.timerNo)->device();
		TEST_ASSERT(block->setDevice(s.timerNo, block->instance(s.coil)->device()));
		const int coilInk = inkIn(renderArea(s.project, shown), shown, mark);
		TEST_ASSERT_M(coilInk == 0, "no mark on the coil-driven contact: " + std::to_string(coilInk));

		// Turned clockwise by 90: symbol (x, y) lands at (-y, x) from the position.
		TEST_ASSERT(block->setDevice(s.timerNo, timerDevice));
		block->instance(s.timerNo)->rotation = 90;
		const QRectF turned(58 - 0.25, 35 - 0.95, 0.4, 0.35);
		const int turnedInk = inkIn(renderArea(s.project, shown), shown, turned);
		TEST_ASSERT_M(turnedInk >= 15, "mark of the turned contact: " + std::to_string(turnedInk));
	}
};

TEST_INSTANTIATE(TST_delayedContacts);

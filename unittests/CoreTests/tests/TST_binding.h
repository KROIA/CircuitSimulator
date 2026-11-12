// @file TST_binding.h
// @brief Binding roles (T-043; 02 section 5, 01 rule 3): drivers and followers of the library, bind targets and links
// on the latch, edit.unbind, and the renderer's "unbound" label and link lines.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_library.h"
#include "tests/TST_render.h"
#include <QImage>
#include <QPainter>
#include <algorithm>

namespace BindingTestHelpers
{
	using namespace CircuitSimulator;

	// Pixels of the grid rect `area` within a small distance of `colour` (antialiased edges excluded).
	inline int pixelsNear(const QImage& image, const QRectF& area, const QColor& colour)
	{
		int count = 0;
		const int px = RenderTestHelpers::kPixelsPerGrid;
		for (int y = int(area.top() * px); y < int(area.bottom() * px); ++y)
			for (int x = int(area.left() * px); x < int(area.right() * px); ++x)
			{
				const QColor c = image.pixelColor(x, y);
				if (std::abs(c.red() - colour.red()) + std::abs(c.green() - colour.green()) + std::abs(c.blue() - colour.blue()) < 40
					&& c.alpha() > 200)
					++count;
			}
		return count;
	}

	inline QImage renderSelected(const Project& project, const std::vector<Id>& selection)
	{
		const Definition& block = *project.definition(project.root);
		QImage image(40 * RenderTestHelpers::kPixelsPerGrid, 25 * RenderTestHelpers::kPixelsPerGrid, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		SheetRenderer renderer(project, block, block.sheets().front().id(), Theme::get(Theme::Kind::Light));
		renderer.setSelection(selection);
		QPainter painter(&image);
		painter.scale(RenderTestHelpers::kPixelsPerGrid, RenderTestHelpers::kPixelsPerGrid);
		renderer.paint(painter, QRectF(0, 0, 40, 25));
		painter.end();
		return image;
	}
}

class TST_binding : public UnitTest::Test
{
	TEST_CLASS(TST_binding)
public:
	TST_binding()
		: Test("TST_binding")
	{
		ADD_TEST(TST_binding::libraryRoles);
		ADD_TEST(TST_binding::targetsAndLinksOnLatch);
		ADD_TEST(TST_binding::unbindCommand);
		ADD_TEST(TST_binding::unboundLabelAndLinkLines);
	}

private:
	TEST_FUNCTION(libraryRoles)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		TEST_ASSERT(!library.definitions().empty());
		const auto byName = [&library](const QString& name) -> const Definition* {
			for (const auto& entry : library.definitions())
				if (localized(entry.second.name, QStringLiteral("en")) == name)
					return &entry.second;
			return nullptr;
		};
		for (const char* name : { "Contactor / relay coil", "Timer on-delay", "Timer off-delay", "Pushbutton NO", "Pushbutton NC", "Switch NC" })
		{
			const Definition* definition = byName(QString::fromLatin1(name));
			TEST_ASSERT_M(definition && isDriver(*definition) && !isFollower(*definition), std::string("driver ") + name);
		}
		for (const char* name : { "Aux contact NO" })
		{
			const Definition* definition = byName(QString::fromLatin1(name));
			TEST_ASSERT_M(definition && isFollower(*definition) && !isDriver(*definition), std::string("follower ") + name);
		}
		for (const char* name : { "Lamp", "DC supply", "Earth (PE)" })
		{
			const Definition* definition = byName(QString::fromLatin1(name));
			TEST_ASSERT_M(definition && !isFollower(*definition) && !isDriver(*definition), std::string("neither ") + name);
		}
	}

	TEST_FUNCTION(targetsAndLinksOnLatch)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using RenderTestHelpers::instanceAt;

		const Project project = loadOrEmpty(kLatchPath);
		const Definition* block = project.definition(project.root);
		TEST_ASSERT(block != nullptr);
		if (!block)
			return;
		const Id sheet = block->sheets().front().id();
		const Instance* k1 = block->instance(instanceAt(*block, sheet, { 8, 17 }));
		const Instance* t1 = block->instance(instanceAt(*block, sheet, { 24, 15 }));
		const Instance* lamp = block->instance(instanceAt(*block, sheet, { 30, 15 }));
		const Instance* k1Contact = block->instance(instanceAt(*block, sheet, { 18, 8 }));
		const Instance* t1Contact = block->instance(instanceAt(*block, sheet, { 30, 8 }));
		TEST_ASSERT(k1 && t1 && lamp && k1Contact && t1Contact);
		if (!k1 || !t1 || !lamp || !k1Contact || !t1Contact)
			return;

		TEST_ASSERT(bindRole(project, *k1) == BindRole::Driver);
		TEST_ASSERT(bindRole(project, *k1Contact) == BindRole::Follower);
		TEST_ASSERT(bindRole(project, *lamp) == BindRole::None);
		// A coil binds contacts (also one of another device), a contact binds to coils; never itself or a lamp.
		TEST_ASSERT(canBind(project, *k1, *t1Contact));
		TEST_ASSERT(canBind(project, *k1, *k1Contact));
		TEST_ASSERT(canBind(project, *t1Contact, *k1));
		TEST_ASSERT(!canBind(project, *k1, *t1));
		TEST_ASSERT(!canBind(project, *k1Contact, *t1Contact));
		TEST_ASSERT(!canBind(project, *k1, *lamp));
		TEST_ASSERT(!canBind(project, *k1, *k1));

		// K1 drives three contacts; a contact's link is its coil.
		std::vector<Id> expected = { instanceAt(*block, sheet, { 12, 12 }), k1Contact->id(), instanceAt(*block, sheet, { 24, 8 }) };
		std::vector<Id> linked = linkedInstances(project, *block, k1->id());
		std::sort(expected.begin(), expected.end());
		std::sort(linked.begin(), linked.end());
		TEST_ASSERT(linked == expected);
		TEST_ASSERT(linkedInstances(project, *block, t1Contact->id()) == std::vector<Id>{ t1->id() });
		TEST_ASSERT(linkedInstances(project, *block, lamp->id()).empty());
		TEST_ASSERT(!isUnboundFollower(project, *k1Contact));
	}

	TEST_FUNCTION(unbindCommand)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using RenderTestHelpers::instanceAt;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		const Definition* block = context.project.definition(context.block);
		const Id sheet = block->sheets().front().id();
		const Id contact = instanceAt(*block, sheet, { 18, 8 });
		const Id lamp = instanceAt(*block, sheet, { 30, 15 });

		// Only bound contacts are unbound; the lamp in the list is left alone. A list without one is refused.
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.unbind"), context, { { "elements", QVariantList{ qulonglong(lamp) } } })),
					 QString("edit.notBound"));
		context.selection = { contact, lamp };
		TEST_ASSERT(registry.run(QStringLiteral("edit.unbind"), context).ok);
		block = context.project.definition(context.block);
		TEST_COMPARE(block->instance(contact)->device(), Id(0));
		TEST_ASSERT(block->instance(lamp)->device() != 0);
		TEST_ASSERT(isUnboundFollower(context.project, *block->instance(contact)));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.unbind"), context, { { "elements", QVariantList{ qulonglong(contact) } } })),
					 QString("edit.notBound"));
	}

	// An unbound contact shows "unbound" in `warn`; bound, it does not. A selected coil draws dashed `hl` lines to its
	// contacts.
	TEST_FUNCTION(unboundLabelAndLinkLines)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace BindingTestHelpers;
		using RenderTestHelpers::instanceAt;

		Project project = loadOrEmpty(kLatchPath);
		Definition* block = project.definition(project.root);
		TEST_ASSERT(block != nullptr);
		if (!block)
			return;
		const Id sheet = block->sheets().front().id();
		const Id contact = instanceAt(*block, sheet, { 30, 8 });	// T1's contact, the label right of it
		const Id k1 = instanceAt(*block, sheet, { 8, 17 });
		const Theme& theme = Theme::get(Theme::Kind::Light);
		const QRectF around(26, 5, 13, 6);

		const int boundWarn = pixelsNear(renderSelected(project, {}), around, theme.warn);
		const Id device = block->instance(contact)->device();
		TEST_ASSERT(block->setDevice(contact, 0));
		const int unboundWarn = pixelsNear(renderSelected(project, {}), around, theme.warn);
		TEST_ASSERT_M(unboundWarn > boundWarn + 10, "unbound label drawn in warn: " + std::to_string(boundWarn) + " -> " + std::to_string(unboundWarn));
		TEST_ASSERT(block->setDevice(contact, device));

		// K1's links: its three contacts lie above and right of it.
		const QRectF links(8.5, 8.5, 16, 8);
		const int plain = pixelsNear(renderSelected(project, {}), links, theme.hl);
		const int selected = pixelsNear(renderSelected(project, { k1 }), links, theme.hl);
		TEST_ASSERT_M(selected > plain + 20, "link lines in hl: " + std::to_string(plain) + " -> " + std::to_string(selected));
	}
};

TEST_INSTANTIATE(TST_binding);

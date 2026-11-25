// @file TST_rotationReach.h
// @brief The swept reach of rule-turned symbol groups (I-042): the potentiometer's wiper and the rheostat's arrow at the
// minimum and maximum position lie inside instanceReach() in every orientation, a click on the rheostat's arrow tip at
// an extreme that lies outside its bounds still hits the part, Motor 1~, Motor DC and Motor 3~ (U V W) reach as far as
// their spinning arc, and every other library part keeps its box.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"
#include "tests/TST_model.h"
#include <QTransform>

namespace RotationReachTestHelpers
{
	using namespace CircuitSimulator;

	const QUuid kRheostat("7722c994-1c8c-54fd-be56-d6195d620371");
	const QUuid kPotentiometer("ff866c99-ebce-58c1-9f17-30ce6c85e26b");
	const QUuid kMotor1("5e34bc56-aaab-51e5-96a7-64a02f4781be");	// Motor 1~: an arc of radius 1.3 spins around the centre
	const QUuid kMotorDc("bec06456-8384-5d27-a455-ed51c254350a");	// Motor DC: the same arc
	const QUuid kMotor3("e5cfa0ec-cd41-5d40-a2e9-9b1d889a97eb");	// Motor 3~ (U V W): an arc of radius 1.5, bounds 1.5 below

	// The library with a root block whose one sheet holds `instance`; `placed` receives its id.
	inline Project withInstance(const Instance& instance, Id& placed)
	{
		Project project = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath);
		Definition root(Definition::Kind::Block);
		root.name = { { "en", "Main" } };
		const Id sheet = root.addSheet("Main");
		placed = root.addInstance(sheet, instance);
		project.root = root.id();
		project.addDefinition(root);
		return project;
	}

	// A point in symbol coordinates on the sheet, as Instance::pinPosition places a pin: mirrored, turned, moved.
	inline QPointF toSheet(const Instance& instance, const QPointF& local)
	{
		QPointF p = local;
		if (instance.mirrored)
			p.setX(-p.x());
		for (int turns = ((instance.rotation / 90) % 4 + 4) % 4; turns > 0; --turns)
			p = QPointF(-p.y(), p.x());
		return QPointF(instance.position) + p;
	}

	// The extreme points of the turning group of `part` on the sheet (the corners of its line and polyline shapes,
	// turned as SymbolDrawer turns them) at the rule's angle for `position`.
	inline std::vector<QPointF> turnedPoints(const Definition& part, const Instance& instance, double position)
	{
		std::vector<QPointF> points;
		const Symbol* symbol = symbolOf(part);
		if (!symbol)
			return points;
		for (const SymbolShape& group : symbol->shapes)
			for (const SymbolRule& rule : group.rules)
			{
				if (rule.target != SymbolRule::Target::Rotation || rule.kind != SymbolRule::Kind::Proportional)
					continue;
				QTransform turn;
				turn.translate(group.pivot.x(), group.pivot.y());
				turn.rotate(std::get<double>(rule.base) + std::get<double>(rule.factor) * position);
				turn.translate(-group.pivot.x(), -group.pivot.y());
				for (const SymbolShape& child : group.shapes)
					for (const QPointF& point : child.points)
						points.push_back(toSheet(instance, turn.map(point)));
			}
		return points;
	}
}

class TST_rotationReach : public UnitTest::Test
{
	TEST_CLASS(TST_rotationReach)
public:
	TST_rotationReach()
		: Test("TST_rotationReach")
	{
		ADD_TEST(TST_rotationReach::extremesInsideReach);
		ADD_TEST(TST_rotationReach::clickOnTurnedArrow);
		ADD_TEST(TST_rotationReach::otherPartsUnchanged);
	}

private:
	// Potentiometer and rheostat, in four orientations and mirrored: the turned group's corners at position 0 and 100
	// lie inside instanceReach(); the rheostat's arrow reaches past its declared bounds there, the reach covers it.
	TEST_FUNCTION(extremesInsideReach)
	{
		TEST_START;
		using namespace RotationReachTestHelpers;

		for (const QUuid& id : { kPotentiometer, kRheostat })
			for (int rotation : { 0, 90, 180, 270 })
				for (bool mirrored : { false, true })
				{
					Id placed = 0;
					const Project project = withInstance(ModelTestHelpers::instanceOf(id, 10, 10, rotation, mirrored), placed);
					const Definition* part = project.definition(id);
					TEST_ASSERT(part != nullptr);
					if (!part)
						return;
					const Instance& instance = *project.definition(project.root)->instance(placed);
					const QRectF reach = instanceReach(project, instance);
					const QRectF bounds = instanceBounds(project, instance);
					TEST_ASSERT(reach.contains(bounds));
					bool beyond = false;
					std::size_t count = 0;
					for (double position : { 0.0, 100.0 })
						for (const QPointF& point : turnedPoints(*part, instance, position))
						{
							++count;
							TEST_ASSERT_M(reach.contains(point), (part->id().toString() + QString(" %1 %2 at %3: %4, %5").arg(rotation).arg(mirrored).arg(position).arg(point.x()).arg(point.y())).toStdString());
							beyond = beyond || !bounds.contains(point);
						}
					TEST_ASSERT(count >= 8);
					if (id == kRheostat)
					{
						TEST_ASSERT(beyond);	// the arrow leaves the declared bounds at its extremes (I-042)
						TEST_ASSERT(reach != bounds);
					}
					else
						TEST_ASSERT(reach == bounds);	// the wiper stays inside the potentiometer's bounds
				}
	}

	// A click on the rheostat's arrow tip at position 0 (outside its declared bounds) takes the part, as does a crossing
	// selection touching only that tip; a click well beyond takes nothing.
	TEST_FUNCTION(clickOnTurnedArrow)
	{
		TEST_START;
		using namespace RotationReachTestHelpers;

		Id placed = 0;
		const Project project = withInstance(ModelTestHelpers::instanceOf(kRheostat, 10, 10), placed);
		const Definition& root = *project.definition(project.root);
		const Id sheet = root.sheets().front().id();
		const Instance& instance = *root.instance(placed);
		const QRectF bounds = instanceBounds(project, instance);
		QPointF outside;
		for (const QPointF& point : turnedPoints(*project.definition(kRheostat), instance, 0.0))
			if (!bounds.contains(point))
				outside = point;
		TEST_ASSERT(!outside.isNull());
		TEST_COMPARE(elementAt(project, root, sheet, outside), placed);
		const QRectF touch(outside - QPointF(0.01, 0.01), QSizeF(0.02, 0.02));
		TEST_ASSERT(!touch.intersects(bounds));
		const std::vector<Id> crossed = elementsIn(project, root, sheet, touch, AreaSelection::Crossing);
		TEST_ASSERT(std::find(crossed.begin(), crossed.end(), placed) != crossed.end());
		TEST_COMPARE(elementAt(project, root, sheet, QPointF(12, 10)), Id(0));
	}

	// Motor 1~ and Motor DC (their arc of radius 1.3 spins while they run, outside the 2.4 wide bounds) and Motor 3~
	// (U V W: radius 1.5, its bounds end 1.5 below the centre) reach the arc's circle and its line; every other library part (contacts with a turning blade, the other motors, everything without a rotation
	// rule) keeps instanceReach() == instanceBounds().
	TEST_FUNCTION(otherPartsUnchanged)
	{
		TEST_START;
		using namespace RotationReachTestHelpers;

		for (const auto& [motor, radius] : { std::pair{ kMotor1, 1.3 }, std::pair{ kMotorDc, 1.3 }, std::pair{ kMotor3, 1.5 } })
		{
			Id placed = 0;
			const Project project = withInstance(ModelTestHelpers::instanceOf(motor, 20, 20, 90), placed);
			const Instance& instance = *project.definition(project.root)->instance(placed);
			const double reach = radius + 0.05;	// radius and half the line width
			const QRectF circle(QPointF(20 - reach, 20 - reach), QSizeF(2 * reach, 2 * reach));
			const QRectF expected = instanceBounds(project, instance) | circle;
			const QRectF actual = instanceReach(project, instance);
			TEST_ASSERT_M(std::abs(actual.left() - expected.left()) < 1e-9 && std::abs(actual.right() - expected.right()) < 1e-9
							  && std::abs(actual.top() - expected.top()) < 1e-9 && std::abs(actual.bottom() - expected.bottom()) < 1e-9,
						  QString("%1 %2 %3 %4").arg(actual.left()).arg(actual.top()).arg(actual.right()).arg(actual.bottom()).toStdString());
		}

		const Project library = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath);
		std::size_t checked = 0;
		for (const auto& [id, definition] : library.definitions())
		{
			if (definition.kind() != Definition::Kind::Part || id == kRheostat || id == kMotor1 || id == kMotorDc || id == kMotor3 || definition.symbols.empty())
				continue;
			for (int rotation : { 0, 90 })
			{
				Id placed = 0;
				const Project project = withInstance(ModelTestHelpers::instanceOf(id, 20, 20, rotation), placed);
				const Instance& instance = *project.definition(project.root)->instance(placed);
				for (const auto& [standard, symbol] : definition.symbols)
				{
					CS_UNUSED(symbol);
					TEST_ASSERT_M(instanceReach(project, instance, standard) == instanceBounds(project, instance, standard),
								  (id.toString() + " " + standard).toStdString());
					++checked;
				}
			}
		}
		TEST_ASSERT(checked > 100);
	}
};

TEST_INSTANTIATE(TST_rotationReach);

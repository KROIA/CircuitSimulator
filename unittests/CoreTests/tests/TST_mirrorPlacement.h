// @file TST_mirrorPlacement.h
// @brief Where contact mirrors go (T-224, Review 3 item 11): every driver part of both standard libraries places its
// mirror clear of the wire column of each of its pins, and in every built-in example each contact mirror is clear of
// the wires, the parts, the other texts and labels, inside the drawing area.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"
#include "tests/TST_logicLibrary.h"
#include <QDir>
#include <optional>

namespace MirrorPlacementTestHelpers
{
	using namespace CircuitSimulator;

	constexpr double kClearance = 0.1;	// grid units a mirror keeps from what it must not touch

	// Whether the axis-parallel or slanted segment a-b touches `box` grown by kClearance.
	inline bool touches(const QRectF& box, const QPointF& a, const QPointF& b)
	{
		const QRectF grown = box.adjusted(-kClearance, -kClearance, kClearance, kClearance);
		if (grown.contains(a) || grown.contains(b))
			return true;
		const QLineF segment(a, b);
		const QLineF edges[] = { { grown.topLeft(), grown.topRight() }, { grown.topRight(), grown.bottomRight() },
								 { grown.bottomRight(), grown.bottomLeft() }, { grown.bottomLeft(), grown.topLeft() } };
		for (const QLineF& edge : edges)
			if (segment.intersects(edge, nullptr) == QLineF::BoundedIntersection)
				return true;
		return false;
	}

	// What a contact mirror on a sheet runs into: one line per wire segment, part drawing, text or label it touches,
	// and the frame when the sheet has paper and the mirror leaves the drawing area or covers the title block.
	inline QStringList mirrorConflicts(const Project& project, const Definition& block, const Sheet& sheet)
	{
		QStringList conflicts;
		const std::vector<InstanceLabel> labels = instanceLabels(project, block, sheet.id());
		const SheetLayout layout = sheetLayout(project, sheet);
		const auto rect = [](const QRectF& r) { return QStringLiteral("(%1,%2 %3x%4)").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()); };
		for (const InstanceLabel& mirror : labels)
		{
			if (mirror.kind != InstanceLabel::Kind::ContactMirror)
				continue;
			const QString where = sheet.name + QStringLiteral(" #") + QString::number(mirror.instance) + QLatin1Char(' ') + rect(mirror.box) + QStringLiteral(": ");
			for (const Wire& wire : sheet.wires())
				for (std::size_t k = 1; k < wire.points.size(); ++k)
					if (touches(mirror.box, QPointF(wire.points[k - 1]), QPointF(wire.points[k])))
						conflicts << where + QStringLiteral("wire #") + QString::number(wire.id());
			const QRectF grown = mirror.box.adjusted(-kClearance, -kClearance, kClearance, kClearance);
			for (const Instance& instance : sheet.instances())
				if (drawingBounds(project, instance).intersects(grown))
					conflicts << where + QStringLiteral("part #") + QString::number(instance.id());
			for (const InstanceLabel& other : labels)
				if (!(other.instance == mirror.instance && other.key == mirror.key) && other.box.intersects(grown))
					conflicts << where + QStringLiteral("text ") + other.key + QStringLiteral(" of #") + QString::number(other.instance);
			for (const Label& label : sheet.labels())
				if (labelBounds(label).intersects(grown))
					conflicts << where + QStringLiteral("label #") + QString::number(label.id());
			if (layout.hasPaper() && (!layout.drawing.contains(mirror.box) || layout.titleBlock.intersects(mirror.box)))
				conflicts << where + QStringLiteral("outside the drawing area");
		}
		return conflicts;
	}

	// The built-in examples (resource paths).
	inline QStringList examplePaths()
	{
		QStringList paths;
		for (const QString& name : QDir(QStringLiteral(":/examples")).entryList({ QStringLiteral("*.csim") }, QDir::Files, QDir::Name))
			paths << QStringLiteral(":/examples/") + name;
		return paths;
	}
}

class TST_mirrorPlacement : public UnitTest::Test
{
	TEST_CLASS(TST_mirrorPlacement)
public:
	TST_mirrorPlacement()
		: Test("TST_mirrorPlacement")
	{
		ADD_TEST(TST_mirrorPlacement::libraryMirrorsClearOfPinColumns);
		ADD_TEST(TST_mirrorPlacement::exampleMirrorsClear);
	}

private:
	// Every driver part (a part with `drives`) of both libraries, placed upright with an NO and an NC auxiliary contact
	// of its device on the same sheet: its mirror touches no pin's wire column. A pin on the top or bottom row of the
	// part leaves it vertically (up or down); any other pin sideways, away from the part's middle. The mirror is at the
	// symbol's own place (`mirror.at`, 08 section 7), so this holds wherever the part is used.
	TEST_FUNCTION(libraryMirrorsClearOfPinColumns)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace MirrorPlacementTestHelpers;

		const Project electrical = loadOrEmpty(kLibraryPath);
		const Project logic = loadOrEmpty(LogicLibraryTestHelpers::kLogicLibraryPath);
		std::size_t drivers = 0;
		std::string problems;
		for (const Project* library : { &electrical, &logic })
			for (const auto& [id, part] : library->definitions())
			{
				if (part.drives.isEmpty() || part.pins().empty())
					continue;
				++drivers;
				Project project;
				project.addDefinition(part);
				for (const char* contact : { "no", "nc" })
					project.addDefinition(*electrical.definition(stableId(contact)));
				Definition root(Definition::Kind::Block);
				const Id sheet = root.addSheet(QStringLiteral("Main"));
				root.sheet(sheet)->format = QStringLiteral("A3-landscape");
				const Id driver = placeAt(root, sheet, id, 30, 30, QStringLiteral("K1"));
				placeAt(root, sheet, stableId("no"), 60, 30, QStringLiteral("K1"));
				placeAt(root, sheet, stableId("nc"), 66, 30, QStringLiteral("K1"));
				project.root = root.id();
				project.addDefinition(root);
				const Definition& block = *project.definition(project.root);

				std::optional<QRectF> mirror;
				for (const InstanceLabel& label : instanceLabels(project, block, sheet, QStringLiteral("IEC"), driver))
					if (label.kind == InstanceLabel::Kind::ContactMirror)
						mirror = label.box;
				const std::string name = localized(part.name, "en").toStdString();
				if (!mirror)
				{
					problems += "\n  no mirror: " + name;
					continue;
				}
				const Instance& instance = *block.instance(driver);
				int top = part.pins().front().position.y();
				int bottom = top;
				for (const PinDecl& pin : part.pins())
				{
					top = std::min(top, pin.position.y());
					bottom = std::max(bottom, pin.position.y());
				}
				const QPointF middle = drawingBounds(project, instance).center();
				for (const PinDecl& pin : part.pins())
				{
					const QPointF at(instance.pinPosition(pin));
					QPointF away;
					if (pin.position.y() == bottom)
						away = QPointF(0, 1000);
					else if (pin.position.y() == top)
						away = QPointF(0, -1000);
					else
						away = QPointF(at.x() < middle.x() ? -1000 : 1000, 0);
					if (touches(*mirror, at, at + away))
						problems += "\n  mirror on the wire of pin " + pin.name.toStdString() + ": " + name;
				}
			}
		TEST_ASSERT_M(problems.empty(), "library mirrors:" + problems);
		TEST_ASSERT(drivers >= 80);
	}

	// Each contact mirror of every built-in example sits clear of the wires (below them), the parts, the other texts
	// and the labels, inside the drawing area (Review 3 item 11).
	TEST_FUNCTION(exampleMirrorsClear)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace MirrorPlacementTestHelpers;

		const QStringList paths = examplePaths();
		TEST_COMPARE(paths.size(), qsizetype(12));
		std::size_t mirrors = 0;
		for (const QString& path : paths)
		{
			const Project example = loadOrEmpty(path);
			TEST_ASSERT_M(!example.root.isNull(), path.toStdString());
			QStringList conflicts;
			for (const auto& [id, definition] : example.definitions())
			{
				if (definition.kind() != Definition::Kind::Block)
					continue;
				for (const Sheet& sheet : definition.sheets())
				{
					conflicts << mirrorConflicts(example, definition, sheet);
					for (const InstanceLabel& label : instanceLabels(example, definition, sheet.id()))
						mirrors += label.kind == InstanceLabel::Kind::ContactMirror ? 1 : 0;
				}
			}
			TEST_ASSERT_M(conflicts.isEmpty(), path.toStdString() + ":\n  " + conflicts.join(QStringLiteral("\n  ")).toStdString());
		}
		TEST_ASSERT(mirrors > 10);
	}
};

TEST_INSTANTIATE(TST_mirrorPlacement);

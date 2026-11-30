// @file BenchGenerators.h
// @brief Generated circuits of the CLI benchmarks: the flat relay ladder (T-021), the same ladder inside a block placed
// twice for a per-instance view, a nested block hierarchy with one rung per leaf and a bus section (T-089), and gate
// chains driven by a clock (T-197).
// Header-only, so CoreTests can check that they compile and run (TST_benchGenerators).
#pragma once

#include "CircuitSimulator.h"
#include <map>
#include <tuple>

namespace CircuitSimulator::Bench
{
	// Id of a library part by its web-app type (as LibraryTestHelpers::stableId).
	inline QUuid stableId(const char* name)
	{
		static const QUuid space("3ed3a733-e2bd-4102-930a-40a957c35297");
		return QUuid::createUuidV5(space, QString::fromLatin1(name));
	}

	// What a generator made.
	struct Generated
	{
		QUuid view;			// the block whose sheet holds the (first) ladder: the root, or the Panel block
		Id sheet = 0;		// its sheet
		InstancePath path;	// the instance path of that view; empty = the root
		QString prefix;		// notation prefix of the first rung's tags: "" flat, "A1/" in a block, "A1/A1/A1/" nested
		int rungs = 0;		// rungs in the whole circuit
	};

	namespace Detail
	{
		// Places library parts on one sheet of a block; the parts are added to the project on first use.
		struct SheetWriter
		{
			Project& project;
			const Project& library;
			Definition& block;
			Id sheet = 0;
			bool unlimitedSupply = false;	// see generateLadder()
			std::map<QString, Id> devices;	// tag -> device of `block`
			QPoint offset;					// added to every point placed or wired (the rows of generateDocLadder)

			Id place(const QUuid& type, int x, int y, const QString& tag)
			{
				if (!project.definition(type))
					if (const Definition* part = library.definition(type))
					{
						Definition definition = *part;
						if (unlimitedSupply)
							for (ParameterDecl& parameter : definition.parameters)
								if (parameter.key == Keys::kShortCircuitLimit)
									parameter.defaultValue = 1e9;	// read-only: the instance cannot override it
						project.addDefinition(definition);
					}
				Instance instance;
				instance.definition = type;
				instance.position = QPoint(x, y) + offset;
				const Id id = block.addInstance(sheet, instance);
				if (!tag.isEmpty())
				{
					Id& device = devices[tag];
					if (device == 0)
						device = block.addDevice(tag);
					block.setDevice(id, device);
				}
				return id;
			}

			Id place(const char* type, int x, int y, const QString& tag) { return place(stableId(type), x, y, tag); }

			Id wire(std::vector<QPoint> points)
			{
				for (QPoint& point : points)
					point += offset;
				return block.addWire(sheet, { {}, std::move(points) });
			}

			// An input port named `name` at (0, y): its pin is at (2, y).
			Id port(const char* name, int y)
			{
				const Id id = place("port_in", 0, y, {});
				block.instance(id)->parameters[Keys::kName] = QString::fromLatin1(name);
				return id;
			}

			// The source: the supply G1 at (2, 12), or (`ports`) the ports P at (0, 10) and N at (0, 14). Either way its
			// pins are at (2, 10) and (2, 14).
			void source(bool ports)
			{
				if (!ports)
					place("supply", 2, 12, QStringLiteral("G1"));
				else
				{
					port("P", 10);
					port("N", 14);
				}
			}

			// `rungs` rungs between a rail at y 4 fed from (2, 10) and one at y 20 fed from (2, 14). Rung k: start button
			// Sk with the self-holding contact of Kk in parallel, coil Kk, and lamp Hk switched by a second contact of
			// Kk. `voltage`: a formula for the rated voltage of each coil and lamp (empty = the part's default).
			void ladder(int rungs, const QString& voltage = {})
			{
				const int right = 10 * rungs + 4;	// the lamp column of the last rung
				wire({ QPoint(2, 10), QPoint(2, 4) });
				wire({ QPoint(2, 14), QPoint(2, 20) });
				wire({ QPoint(2, 4), QPoint(right, 4) });
				wire({ QPoint(2, 20), QPoint(right, 20) });
				for (int k = 0; k < rungs; ++k)
					rung(8 + 10 * k, QString::number(k + 1), voltage);
			}

			// One rung of ladder() at column x between the rails at y 4 and 20, its devices numbered `n`.
			void rung(int x, const QString& n, const QString& voltage = {})
			{
				place("pb_no", x, 8, "S" + n);
				place("no", x + 3, 8, "K" + n);
				const Id coil = place("coil", x, 14, "K" + n);
				place("no", x + 6, 8, "K" + n);
				const Id lamp = place("lamp", x + 6, 14, "H" + n);
				if (!voltage.isEmpty())
					for (const Id id : { coil, lamp })
						block.instance(id)->parameters[Keys::kRatedVoltage] = Formula{ voltage };
				wire({ QPoint(x, 4), QPoint(x, 6) });
				wire({ QPoint(x + 3, 4), QPoint(x + 3, 6) });
				wire({ QPoint(x, 10), QPoint(x + 3, 10) });
				wire({ QPoint(x, 10), QPoint(x, 12) });
				wire({ QPoint(x, 16), QPoint(x, 20) });
				wire({ QPoint(x + 6, 4), QPoint(x + 6, 6) });
				wire({ QPoint(x + 6, 10), QPoint(x + 6, 12) });
				wire({ QPoint(x + 6, 16), QPoint(x + 6, 20) });
			}
		};

		inline Definition newBlock(const QString& name)
		{
			Definition block(Definition::Kind::Block);
			block.name = { { "en", name } };
			block.addSheet("Main");
			return block;
		}

		// The child block of nested(): its ports P and N.
		struct Child
		{
			QUuid id;
			Id p = 0;
			Id n = 0;
		};

		// Places `count` instances of `child` (A1, A2, ...) in a column at x 12, fed from (2, 10) and (2, 14): rail P
		// (2, 10) - (2, 4) - (6, 4) - (6, y) with a branch to each P pin, rail N (2, 14) - (4, 14) - (4, y) with a
		// branch to each N pin (crossing rail P without a node).
		inline void feedChildren(SheetWriter& writer, const Child& child, int count)
		{
			const Definition& definition = *writer.project.definition(child.id);
			const std::optional<PinDecl> p = pinOf(writer.project, definition, child.p);
			const std::optional<PinDecl> n = pinOf(writer.project, definition, child.n);
			int bottomP = 4;
			int bottomN = 14;
			for (int k = 0; k < count; ++k)
			{
				const Id id = writer.place(child.id, 12, 20 + 10 * k, QStringLiteral("A%1").arg(k + 1));
				const Instance& placed = *writer.block.instance(id);
				const QPoint pinP = placed.pinPosition(*p);
				const QPoint pinN = placed.pinPosition(*n);
				writer.wire({ QPoint(6, pinP.y()), pinP });
				writer.wire({ QPoint(4, pinN.y()), pinN });
				bottomP = std::max(bottomP, pinP.y());
				bottomN = std::max(bottomN, pinN.y());
			}
			writer.wire({ QPoint(2, 10), QPoint(2, 4), QPoint(6, 4), QPoint(6, bottomP) });
			writer.wire({ QPoint(2, 14), QPoint(4, 14), QPoint(4, bottomN) });
		}

		// Adds `block` (with the ports P and N) to the project.
		inline Child addBlock(Project& project, const Definition& block)
		{
			Child child{ block.id(), 0, 0 };
			for (const Instance& instance : block.sheets().front().instances())
				if (instance.definition == stableId("port_in"))
				{
					const auto name = instance.parameters.find(Keys::kName);
					(name != instance.parameters.end() && std::get<QString>(name->second) == QLatin1String("P") ? child.p : child.n) = instance.id();
				}
			project.addDefinition(block);
			return child;
		}
	}

	// `rungs` rungs on the root, fed by the supply G1 (Detail::SheetWriter::ladder). `unlimitedSupply` (--bench-render,
	// T-059) lifts G1's short-circuit limit (50 A) so that every rung stays live: from about 185 rungs the load would
	// trip it and nothing would animate. `inBlock` (T-089): the ladder is the content of the block Panel (ports P and N
	// instead of G1), placed twice on the root (A1, A2) and fed by G1 there; the view is Panel as A1.
	inline bool generateLadder(int rungs, Project& project, Diagnostic& error, bool unlimitedSupply = false, bool inBlock = false,
							   Generated* generated = nullptr)
	{
		Project library;
		if (!loadProject(QStringLiteral(":/library/electrical-basics.csim"), library, error))
			return false;
		Definition root(Definition::Kind::Block, stableId("bench:ladder"));
		root.name = { { "en", "Ladder" } };
		const Id rootSheet = root.addSheet("Main");
		Detail::SheetWriter top{ project, library, root, rootSheet, unlimitedSupply, {} };
		Generated made{ root.id(), rootSheet, {}, {}, inBlock ? 2 * rungs : rungs };
		if (!inBlock)
		{
			top.source(false);
			top.ladder(rungs);
		}
		else
		{
			Definition panel = Detail::newBlock(QStringLiteral("Panel"));
			Detail::SheetWriter inner{ project, library, panel, panel.sheets().front().id(), unlimitedSupply, {} };
			inner.source(true);
			inner.ladder(rungs);
			const Detail::Child child = Detail::addBlock(project, panel);
			top.source(false);
			Detail::feedChildren(top, child, 2);
			made.view = child.id;
			made.sheet = project.definition(child.id)->sheets().front().id();
			for (const Instance& instance : root.sheets().front().instances())
				if (instance.definition == child.id && made.path.empty())
					made.path = { instance.id() };
			made.prefix = QStringLiteral("A1/");
		}
		project.root = root.id();
		project.addDefinition(root);
		if (generated)
			*generated = made;
		return true;
	}

	// The ladder as an M4 document (T-122, --doc): the root's sheets are A3 landscape with frame and title block (the
	// project properties filled), each holding up to three rows of up to 14 rungs (rows at y 6, 32, 58, shifted 12 grid
	// right so that everything sits inside the frame). Only the first row of the first sheet is fed by G1; each row
	// continues to the next one (on the same or the next sheet) through a page-reference pair per rail ("P2"/"N2" into
	// row 2). Each row carries the potentials L+ and M on its rails, a net label W<n> on every rung's middle wire, a
	// dashed outline and a heading; every sheet has a note (rectangle, two texts, a line and a circle) above the title
	// block. The coils drive two contacts each, so every coil gets a contact mirror and every contact a "/1.3" text.
	// The view is the first sheet. 40 rungs: one sheet, 200 parts, as the D-038 budget; 625: 15 sheets (compile).
	// Compile reports ERC notes only (erc.singleNetLabel for W<n>, erc.namedNetsJoined for the page references on L+/M).
	inline bool generateDocLadder(int rungs, Project& project, Diagnostic& error, Generated* generated = nullptr)
	{
		constexpr int kRungsPerRow = 14;
		constexpr int kRowsPerSheet = 3;
		constexpr int kRowPitch = 26;
		const QPoint origin(12, 6);	// first row's offset on the sheet
		Project library;
		if (!loadProject(QStringLiteral(":/library/electrical-basics.csim"), library, error))
			return false;
		project.properties.title = QStringLiteral("Bench documentation");
		project.properties.author = QStringLiteral("CircuitSimCli");
		project.properties.company = QStringLiteral("Bench");
		project.properties.drawingNumber = QStringLiteral("BENCH-001");
		project.properties.documentRevision = QStringLiteral("A");
		project.properties.plant = QStringLiteral("Ladder");
		Definition root(Definition::Kind::Block, stableId("bench:docLadder"));
		root.name = { { "en", "Ladder" } };
		Detail::SheetWriter writer{ project, library, root, 0, true, {} };
		const auto label = [&](Label::Kind kind, const QString& name, QPoint at, int rotation)
		{
			Label made;
			made.kind = kind;
			made.name = name;
			made.position = at + writer.offset;
			made.rotation = rotation;
			root.addLabel(writer.sheet, made);
		};
		const auto graphic = [&](SymbolShape shape) { root.addGraphic(writer.sheet, { {}, std::move(shape) }); };
		const auto text = [](const QString& content, QPointF at, double size, bool bold)
		{
			SymbolShape shape;
			shape.type = SymbolShape::Type::Text;
			shape.text = content;
			shape.position = at;
			shape.anchor = TextAnchor::Left;
			shape.size = size;
			shape.bold = bold;
			return shape;
		};
		const int rows = (rungs + kRungsPerRow - 1) / kRungsPerRow;
		Id firstSheet = 0;
		for (int row = 0; row < rows; ++row)
		{
			const int rowOnSheet = row % kRowsPerSheet;
			if (rowOnSheet == 0)
			{
				writer.sheet = root.addSheet(QStringLiteral("Control %1").arg(row / kRowsPerSheet + 1));
				root.sheet(writer.sheet)->format = QStringLiteral("A3-landscape");
				if (firstSheet == 0)
					firstSheet = writer.sheet;
				writer.offset = QPoint();
				SymbolShape note;
				note.type = SymbolShape::Type::Rect;
				note.points = { QPointF(12, 86), QPointF(84, 112) };
				graphic(note);
				graphic(text(QStringLiteral("Bench documentation sheet"), QPointF(14, 89), 1.2, true));
				graphic(text(QStringLiteral("Generated by CircuitSimCli --bench-render --doc"), QPointF(14, 92), 0.8, false));
				SymbolShape line;
				line.points = { QPointF(14, 94), QPointF(82, 94) };
				graphic(line);
				SymbolShape circle;
				circle.type = SymbolShape::Type::Circle;
				circle.position = QPointF(78, 104);
				circle.radius = 4;
				graphic(circle);
			}
			writer.offset = origin + QPoint(0, kRowPitch * rowOnSheet);
			const int first = row * kRungsPerRow;
			const int count = std::min(kRungsPerRow, rungs - first);
			const bool last = row + 1 == rows;
			const int right = 10 * count + (last ? 4 : 6);	// the last lamp column, then 2 more for the outgoing page references
			if (row == 0)
			{
				writer.source(false);
				writer.wire({ QPoint(2, 10), QPoint(2, 4) });
				writer.wire({ QPoint(2, 14), QPoint(2, 20) });
			}
			else
			{
				label(Label::Kind::PageReference, QStringLiteral("P%1").arg(row + 1), QPoint(2, 4), 180);
				label(Label::Kind::PageReference, QStringLiteral("N%1").arg(row + 1), QPoint(2, 20), 180);
			}
			writer.wire({ QPoint(2, 4), QPoint(right, 4) });
			writer.wire({ QPoint(2, 20), QPoint(right, 20) });
			if (!last)
			{
				label(Label::Kind::PageReference, QStringLiteral("P%1").arg(row + 2), QPoint(right, 4), 0);
				label(Label::Kind::PageReference, QStringLiteral("N%1").arg(row + 2), QPoint(right, 20), 0);
			}
			label(Label::Kind::Potential, QStringLiteral("L+"), QPoint(5, 4), 270);
			label(Label::Kind::Potential, QStringLiteral("M"), QPoint(5, 20), 90);
			for (int k = 0; k < count; ++k)
			{
				const int x = 8 + 10 * k;
				const QString n = QString::number(first + k + 1);
				writer.rung(x, n);
				label(Label::Kind::Net, "W" + n, QPoint(x + 1, 10), 0);
			}
			SymbolShape outline;
			outline.type = SymbolShape::Type::Rect;
			outline.points = { QPointF(writer.offset + QPoint(-1, 1)), QPointF(writer.offset + QPoint(right + 1, 23)) };
			outline.stroke = QStringLiteral("label");
			outline.dash = { 0.5, 0.5 };
			graphic(outline);
			graphic(text(QStringLiteral("Row %1: rungs %2 - %3").arg(row + 1).arg(first + 1).arg(first + count),
						 QPointF(writer.offset + QPoint(8, 2)), 0.8, false));
		}
		project.root = root.id();
		project.addDefinition(root);
		if (generated)
			*generated = { root.id(), firstSheet, {}, {}, rungs };
		return true;
	}

	// A hierarchy `depth` blocks deep with `fanout` instances per level (T-089): the root places `fanout` instances of
	// Level 1 (A1, A2, ...) fed by G1, Level d places `fanout` instances of Level d+1 fed from its ports P and N, and the
	// leaf (Level `depth`) holds one ladder rung between its ports, so fanout^depth rungs in all, as many as the flat
	// ladder of generateLadder(fanout^depth). Parameter resolution has work at every level: Level 1 declares u = 24,
	// each deeper level u = "u" (its enclosing block's), and the leaf's coil and lamp take their rated voltage from "u".
	inline bool generateNested(int depth, int fanout, Project& project, Diagnostic& error, Generated* generated = nullptr)
	{
		Project library;
		if (!loadProject(QStringLiteral(":/library/electrical-basics.csim"), library, error))
			return false;
		const QString u = QStringLiteral("u");
		Detail::Child child;
		for (int level = depth; level >= 1; --level)
		{
			Definition block = Detail::newBlock(QStringLiteral("Level %1").arg(level));
			ParameterDecl parameter;
			parameter.key = u;
			parameter.unit = QStringLiteral("V");
			parameter.defaultValue = level == 1 ? ParameterValue(24.0) : ParameterValue(Formula{ u });
			block.parameters.push_back(parameter);
			Detail::SheetWriter writer{ project, library, block, block.sheets().front().id(), false, {} };
			writer.source(true);
			if (level == depth)
				writer.ladder(1, u);
			else
				Detail::feedChildren(writer, child, fanout);
			child = Detail::addBlock(project, block);
		}
		Definition root(Definition::Kind::Block, stableId("bench:nested"));
		root.name = { { "en", "Nested" } };
		Detail::SheetWriter top{ project, library, root, root.addSheet("Main"), false, {} };
		top.source(false);
		Detail::feedChildren(top, child, fanout);
		project.root = root.id();
		project.addDefinition(root);
		if (generated)
		{
			int rungs = 1;
			for (int level = 0; level < depth; ++level)
				rungs *= fanout;
			*generated = { root.id(), top.sheet, {}, QStringLiteral("A1/").repeated(depth), rungs };
		}
		return true;
	}

	// Adds a bus type with five members (L1, L2, L3, N, PE) and `pairs` pairs of its fan-out under the ladder of the
	// view, each pair joined by a bus wire: fan-out k at (8 + 10 k, 30) and (8 + 10 k, 44), the bus wire between their
	// bus pins; the member pins stay open. Returns the bus wire ids.
	inline std::vector<Id> addBusSection(Project& project, const Generated& generated, int pairs)
	{
		BusType bus;
		bus.id = QUuid::createUuidV5(stableId("bench:bus"), QStringLiteral("3P+N+PE"));
		bus.name = QStringLiteral("3P+N+PE");
		for (const char* member : { "L1", "L2", "L3", "N", "PE" })
			bus.members.push_back({ QString::fromLatin1(member), Keys::kElectrical, {} });
		project.busTypes.push_back(bus);
		project.addDefinition(fanOutDefinition(bus));
		Definition& block = *project.definition(generated.view);
		std::vector<Id> wires;
		for (int k = 0; k < pairs; ++k)
		{
			const int x = 8 + 10 * k;
			for (const int y : { 30, 44 })
			{
				Instance fanOut;
				fanOut.definition = fanOutId(bus.id);
				fanOut.position = QPoint(x, y);
				block.setDevice(block.addInstance(generated.sheet, fanOut), block.addDevice(QStringLiteral("W%1").arg(2 * k + (y == 30 ? 1 : 2))));
			}
			wires.push_back(block.addWire(generated.sheet, { {}, { QPoint(x - 2, 30), QPoint(x - 2, 44) } }));
		}
		return wires;
	}

	// Logic gate chains (T-197, --generate-logic): `chains` chains of `kGatesPerChain` gates on the root, all fed by one
	// clock C1 (period `period` s, duty 0.5). Own part definitions (no logic library yet): a gate (behaviour Gate, text
	// parameter kind; logic pins IN1 (-2, -1), IN2 (-2, 1), OUT (2, 0)) and a clock (behaviour Clock, tunable period and
	// duty; OUT (2, 0)). C1 at (2, 10) drives a vertical rail at x 6; chain k runs along y = 10 + 4 k, gate j at
	// x = 10 + 6 j; the kinds cycle and, or, xor, not, nand, nor. and/or/nand/nor take the previous output on both
	// inputs, xor and not on IN1 only (IN2 open reads 0), so every gate passes each clock edge on (inverted or not).
	// The chain ends drive nothing. `generated.rungs` = the number of gates.
	inline constexpr int kGatesPerChain = 10;

	inline Definition logicGateDefinition()
	{
		Definition part(Definition::Kind::Part, stableId("bench:gate"));
		part.behaviour = Keys::kGate;
		part.name = { { "en", "Gate" } };
		for (const auto& [name, x, y] : { std::tuple{ "IN1", -2, -1 }, std::tuple{ "IN2", -2, 1 }, std::tuple{ "OUT", 2, 0 } })
		{
			PinDecl pin;
			pin.name = QString::fromLatin1(name);
			pin.designation = pin.name;
			pin.position = QPoint(x, y);
			pin.domain = Keys::kLogic;
			pin.signalType = Keys::kBit;
			part.addPin(pin);
		}
		ParameterDecl kind;
		kind.key = Keys::kKind;
		kind.defaultValue = Keys::kAnd;
		part.parameters.push_back(kind);
		return part;
	}

	inline Definition logicClockDefinition()
	{
		Definition part(Definition::Kind::Part, stableId("bench:clock"));
		part.behaviour = Keys::kClock;
		part.name = { { "en", "Clock" } };
		PinDecl out;
		out.name = QStringLiteral("OUT");
		out.designation = out.name;
		out.position = QPoint(2, 0);
		out.domain = Keys::kLogic;
		out.signalType = Keys::kBit;
		part.addPin(out);
		for (const auto& [key, value] : { std::pair{ Keys::kPeriod, 1.0 }, std::pair{ Keys::kDuty, 0.5 } })
		{
			ParameterDecl parameter;
			parameter.key = key;
			parameter.defaultValue = value;
			parameter.tunable = true;
			part.parameters.push_back(parameter);
		}
		return part;
	}

	inline void generateLogic(int chains, double period, Project& project, Generated* generated = nullptr)
	{
		static const QString kinds[] = { Keys::kAnd, Keys::kOr, Keys::kXor, Keys::kNot, Keys::kNand, Keys::kNor };
		const Definition gatePart = logicGateDefinition();
		const Definition clockPart = logicClockDefinition();
		project.addDefinition(gatePart);
		project.addDefinition(clockPart);
		Definition root(Definition::Kind::Block, stableId("bench:logic"));
		root.name = { { "en", "Logic" } };
		const Id sheet = root.addSheet("Main");
		const auto place = [&](const QUuid& type, int x, int y, const QString& tag)
		{
			Instance instance;
			instance.definition = type;
			instance.position = QPoint(x, y);
			const Id id = root.addInstance(sheet, instance);
			root.setDevice(id, root.addDevice(tag));
			return id;
		};
		const auto wire = [&](std::vector<QPoint> points) { root.addWire(sheet, { {}, std::move(points) }); };

		const Id clock = place(clockPart.id(), 2, 10, QStringLiteral("C1"));
		root.instance(clock)->parameters[Keys::kPeriod] = period;
		wire({ QPoint(4, 10), QPoint(6, 10) });
		int gates = 0;
		for (int k = 0; k < chains; ++k)
		{
			const int y = 10 + 4 * k;
			if (k > 0)
				wire({ QPoint(6, y - 4), QPoint(6, y) });
			for (int j = 0; j < kGatesPerChain; ++j)
			{
				const QString& kind = kinds[j % 6];
				const Id gate = place(gatePart.id(), 10 + 6 * j, y, QStringLiteral("U%1").arg(++gates));
				root.instance(gate)->parameters[Keys::kKind] = kind;
				const int from = 6 + 6 * j;	// the previous output (the rail for j = 0)
				wire({ QPoint(from, y), QPoint(from + 1, y), QPoint(from + 1, y - 1), QPoint(from + 2, y - 1) });
				if (kind != Keys::kXor && kind != Keys::kNot)
					wire({ QPoint(from + 1, y), QPoint(from + 1, y + 1), QPoint(from + 2, y + 1) });
			}
		}
		project.root = root.id();
		project.addDefinition(root);
		if (generated)
			*generated = { root.id(), sheet, {}, {}, gates };
	}
}

// @file PlaceTool.cpp
// @brief PlaceTool: the ghost, R to turn it, a click runs edit.place; the part actions and shortcuts of the
// Insert tab.
#include "ui/PlaceTool.h"
#include "ui/AppSettingsStore.h"
#include "model/Keys.h"
#include "model/SheetFormat.h"
#include "render/HitTest.h"
#include "render/SheetRenderer.h"
#include "render/Theme.h"
#include "ui/SheetView.h"
#include "ui/Translations.h"
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace CircuitSimulator
{
	namespace
	{
		QPoint rounded(const QPointF& p)
		{
			return QPoint(int(std::lround(p.x())), int(std::lround(p.y())));
		}

		// A definition by id text, else by English name (as edit.place resolves it).
		const Definition* lookUp(const Project& project, const QString& text)
		{
			if (const Definition* byId = project.definition(QUuid::fromString(text)))
				return byId;
			for (const auto& entry : project.definitions())
				if (entry.second.name.count(QStringLiteral("en")) && entry.second.name.at(QStringLiteral("en")) == text)
					return &entry.second;
			return nullptr;
		}

		// The standard library's parts in the web app's order (DEFS) with their keys (D-039 Q5); "" = no key.
		struct StandardPart
		{
			const char* id;
			const char* key;
		};
		const StandardPart kStandardParts[] = {
			{ "c1cc93bc-a863-5e40-8b0c-f91219ff4e77", "G" },	// Mains 3/N/PE 400/230 V
			{ "6dc0010d-51ae-5bce-aec9-c01012c95513", "" },		// Mains 1/N/PE 230 V
			{ "4b09b051-b238-513a-9539-39ffd9d43662", "1" },	// DC supply
			{ "f424358e-7153-521b-89e0-c2614b9daa92", "" },		// Power supply 230 V AC / 24 V DC (T-179)
			{ "1be89187-d939-5169-a9ab-1d018ad736dc", "E" },	// Earth (PE)
			{ "59b8945e-17c0-5504-be7e-dd1d3464339c", "T" },	// Transformer 1~
			{ "64ef16b6-7f75-5bf7-b07d-1c78edd387d9", "" },		// Transformer 3~ (Yyn)
			{ "bcdeff93-a58a-5773-b4ca-d4e99aea198d", "2" },	// Pushbutton NO
			{ "2a000b75-15d1-56ee-8396-ded8e8cd261c", "3" },	// Pushbutton NC
			{ "bdd1aa7c-137c-518e-b17d-21b73daf42ed", "4" },	// Switch NO
			{ "88e1b01f-f84b-5280-be7b-db0183fbe504", "5" },	// Switch NC
			{ "744f9c94-0195-500c-871c-a737d388f030", "" },		// Position switch NO (T-164)
			{ "42e64d71-cce3-576c-a720-0a6bfb926aab", "" },		// Position switch NC
			{ "ff3631ee-30de-5134-9231-ba7f2c95f8e0", "" },		// Selector switch 0-I-II
			{ "fc8faa10-c7b8-58e7-84ba-8a8474c8dec3", "Q" },	// Main switch 3-pole
			{ "1410d0ad-08bc-54da-8118-09f866f5b249", "6" },	// Contactor / relay coil
			{ "b15eef73-2555-50d4-baba-d04c7acce62d", "K" },	// Main contacts 3-pole
			{ "0851a98f-c79d-5ff2-881b-035d11a1f750", "7" },	// Aux contact NO
			{ "f318a0dd-2d56-5007-ae2b-c5bc2a3a8a3c", "8" },	// Aux contact NC
			{ "f415e688-4179-578d-88d0-9e22a1376eae", "9" },	// Timer on-delay
			{ "7e1600ed-9992-55f5-90c0-1c4b8afb030c", "0" },	// Timer off-delay
			{ "76be6b17-8096-53d4-bd53-6a2a5777b27a", "L" },	// Lamp
			{ "91c0ba4d-c637-5a98-bcc5-fb1a9ce108f7", "" },		// Horn / buzzer (T-164)
			{ "bec06456-8384-5d27-a455-ed51c254350a", "A" },	// Motor DC (A for "Antrieb": M moves the selection, T-137)
			{ "5e34bc56-aaab-51e5-96a7-64a02f4781be", "" },		// Motor 1~ (T-189)
			{ "e5cfa0ec-cd41-5d40-a2e9-9b1d889a97eb", "" },		// Motor 3~ (U V W)
			{ "8ba13d3f-2dc3-567f-9c16-ef1b19343d2e", "D" },	// Motor 3~ Y/Delta (6 terminals)
			{ "57a968b8-7f6a-5fc8-873a-39d329807a17", "" },		// Terminal (T-164)
			{ "acd6f143-29cd-57b3-8d41-555ee742058c", "" },		// Socket outlet 1/N/PE
			{ "b6b67b35-991a-5f59-bfe0-37809d6d3d10", "" },		// Resistor (T-175)
			{ "5f2089e8-2344-5c5d-8ef5-14ce19a115ed", "" },		// Inductor
			{ "c65c16a0-5434-5414-ad34-c205f1a3924c", "" },		// Capacitor
			{ "ff866c99-ebce-58c1-9f17-30ce6c85e26b", "" },		// Potentiometer
			{ "7722c994-1c8c-54fd-be56-d6195d620371", "" },		// Rheostat
			{ "33b01959-ba3a-540c-a9b5-80f13ce0aed9", "" },		// Voltmeter (T-178)
			{ "75885b43-7c2e-5de9-8c1a-b42fdb998a84", "" },		// Ammeter
			{ "ef90b1da-375f-5c10-8fcf-45a2b5781162", "" },		// Wattmeter 1~
			{ "30336352-4a77-5c17-a913-b0b2915d0a02", "" },		// Multimeter
			// The logic library (logic-basics.csim, T-198): gates, then the operating and display parts.
			{ "dc4a3fa8-078f-5b19-a4d6-dd0f7fd00462", "" },		// AND (2 inputs)
			{ "7b84d453-2292-5033-a6ec-7fcaf70cacdd", "" },		// AND (3 inputs)
			{ "328a770c-7e33-53ca-bbb2-20281f3e77fd", "" },		// AND (4 inputs)
			{ "46dd1f3e-7de6-5b51-9554-40a59dc5daf3", "" },		// OR (2 inputs)
			{ "8d7a993b-4684-5ba8-9b89-816e43130c60", "" },		// OR (3 inputs)
			{ "395683ff-4cb3-52c0-aabe-81f3bc8e6012", "" },		// OR (4 inputs)
			{ "f4744d1e-60f4-5733-867c-121ae3c0b565", "" },		// XOR
			{ "82f9f04a-2b17-5ed7-b6bd-4638659787ac", "" },		// NOT
			{ "6f6f12e7-8c60-5b8b-9d84-4da93008186a", "" },		// NAND (2 inputs)
			{ "aa381ff0-e3ea-5678-bf43-f51a15d63fd1", "" },		// NAND (3 inputs)
			{ "762cff4a-9fd9-5b21-868c-de5efc80b35d", "" },		// NAND (4 inputs)
			{ "41820f90-96d7-5661-8c08-95b09234df51", "" },		// NOR (2 inputs)
			{ "8675a67b-50f7-5cc8-a1dc-72f84d76afb8", "" },		// NOR (3 inputs)
			{ "fe2a679e-e289-5a94-9ef4-9b21dc560d48", "" },		// NOR (4 inputs)
			{ "ff0191ab-5d91-5938-84e3-b69575d01dce", "" },		// Logic switch
			{ "1b0c0a37-f190-5d18-990a-7c9ead700f5f", "" },		// Logic button
			{ "7a2f8fec-e5a3-5a44-ab39-e919075cac80", "" },		// Constant
			{ "f757a88b-f2bb-54cf-9f21-087a0823167e", "" },		// Constant (integer)
			{ "ce1b3fbd-ccc9-5a37-bc8f-76bf4167bb6b", "" },		// Constant (real)
			{ "e0af91b9-a046-5fdb-8b90-1bcec2f01542", "" },		// Clock generator
			{ "4f7a1623-3025-5076-819c-59993b1ed5f3", "" },		// Clock generator with enable
			{ "e830ec5c-857b-5c97-9599-3bb8ec78a181", "" },		// Indicator
			{ "33a168bb-06ec-5a82-a3a2-b9506252e348", "" },		// Numeric display
			{ "d32d8c6e-2655-55f3-984b-ac7d7227c13a", "" },		// Numeric display (real)
			{ "145d2189-94b2-5749-95ed-772365a482f5", "" },		// Digital input 24 V DC (T-200)
			{ "00d17b70-e403-5a18-b98b-858bcaaf5c2b", "" },		// Digital output 24 V DC
			{ "5e40d9b6-0ce5-5b62-93c2-4b1fecb95295", "" },		// Relay output
			{ "decd5cfa-3da7-55bd-a103-1b463e7da4dd", "" },		// Analog input 0-10 V
			{ "5dec8307-372b-5b92-ac57-8cd54e8a1dd1", "" },		// Analog output 0-10 V
			{ "1c9da950-42f8-5824-b856-f3ee799424a7", "" },		// TON on-delay timer (T-199)
			{ "e73e7268-51a4-5448-8344-6f8fb3db4238", "" },		// TOF off-delay timer
			{ "ae8cf5c6-f1fa-5cfa-a5df-ad3ce7c7ee48", "" },		// TP pulse timer
			{ "222769d2-5576-5ca5-8a5d-e3a152d87528", "" },		// CTU up counter
			{ "07a8f36e-5296-505a-a93c-efba9709c7bf", "" },		// CTD down counter
			{ "25e20495-f250-5490-a6d2-a7b274106e62", "" },		// SR flip-flop (set-dominant)
			{ "07a34285-cc02-5e5e-b50b-1603831837b7", "" },		// RS flip-flop (reset-dominant)
			{ "87b362f7-c30a-55c9-846f-1e2cc203e56e", "" },		// R_TRIG rising edge
			{ "c41c1280-411c-5a69-8ade-82c74b7d1b84", "" },		// F_TRIG falling edge
			{ "6cf04733-5fbf-5f34-b0d9-c14c414a1537", "" },		// GT greater than (integer)
			{ "f73d8a58-2fe9-5d2d-9f5c-e66856ad5d6f", "" },		// GE greater or equal (integer)
			{ "1011bd0d-19b4-500c-b37c-ade466744af9", "" },		// EQ equal (integer)
			{ "07fa4209-bee0-561f-8935-a6f935a60acc", "" },		// NE not equal (integer)
			{ "53e435d1-1c8e-5bec-8861-620ad28d821d", "" },		// LE less or equal (integer)
			{ "e0c1c909-8c64-59f2-ab2c-d284dfd7c0ea", "" },		// LT less than (integer)
			{ "60bba30a-4b29-5cc8-805e-4d35f1a9e47a", "" },		// GT greater than (real)
			{ "510c1bb7-a242-568f-adc8-ce8c4e6d8515", "" },		// GE greater or equal (real)
			{ "a37a38c1-e07e-54bc-a86f-62134acea7a9", "" },		// EQ equal (real)
			{ "98647563-a012-57ce-ba9a-dd4964150b19", "" },		// NE not equal (real)
			{ "c819da00-6098-5580-9d1c-c120b08712b8", "" },		// LE less or equal (real)
			{ "ddd962b2-045b-5d43-b4c0-fdaceb6657b3", "" },		// LT less than (real)
			{ "e306d30f-22f8-598d-9d16-5e0a362b0514", "" },		// ADD addition (integer)
			{ "3f89a595-63e5-59e6-abaf-78305ba3f0cf", "" },		// SUB subtraction (integer)
			{ "0915dab7-43c1-5fce-9d08-6a08b4091d5a", "" },		// MUL multiplication (integer)
			{ "dd1f9643-9565-5ee5-8cb5-0cf266eb5704", "" },		// DIV division (integer)
			{ "873ec27e-5426-5256-97af-fc5625e89606", "" },		// ADD addition (real)
			{ "c41a2422-1d21-5ce3-826b-b95fbd33b70a", "" },		// SUB subtraction (real)
			{ "98d1c33e-b92e-5bcd-9ae7-af563097a6eb", "" },		// MUL multiplication (real)
			{ "92ea57e1-8b65-51ba-8f2d-698723de7f8d", "" },		// DIV division (real)
			{ "da4ec46c-9cae-5e0f-a243-041778e93757", "" },		// BOOL_TO_INT bit to integer
			{ "de39feea-2f41-5803-8621-c51024b3ff06", "" },		// INT_TO_REAL integer to real
			{ "b056edf1-7b4f-50ba-ae96-acba2b3396fc", "" },		// REAL_TO_INT real to integer
		};
		// The standard categories in browser and Insert-tab order (D-058) with their fixed names: English, German (the
		// library's languages, so the names do not depend on a loaded translator), other languages via the translator.
		struct CategoryName
		{
			const char* key;
			const char* name;
			const char* german;
		};
		const CategoryName kCategories[] = {
			{ "sources", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Sources"), "Quellen" },
			{ "manualControls", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Switches and pushbuttons"), "Schalter und Taster" },
			{ "contactorsTimers", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Contactors and relays"), "Schütze und Relais" },
			{ "loads", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Loads"), "Verbraucher" },
			{ "transformers", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Transformers"), "Transformatoren" },
			{ "terminals", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Terminals and sockets"), "Klemmen und Steckdosen" },
			{ "protection", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Protection"), "Schutzgeräte" },	// T-165
			{ "passive", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Passive components"), "Passive Bauelemente" },	// T-175
			{ "measuring", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Measuring instruments"), "Messgeräte" },	// T-178
			{ "logic.gates", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Gates"), "Gatter" },	// T-198
			{ "logic.operate", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Operating and display"), "Bedienen und Anzeigen" },
			{ "logic.io", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Inputs and outputs"), "Ein-/Ausgänge" },	// T-200
			{ "logic.blocks", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Function blocks"), "Funktionsbausteine" },	// T-199
			{ "blocks", QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Blocks"), "Blöcke" },
		};

		int rankOf(const QUuid& id)
		{
			const auto found = std::find_if(std::begin(kStandardParts), std::end(kStandardParts),
											[&id](const StandardPart& part) { return QUuid::fromString(QLatin1String(part.id)) == id; });
			return int(found - std::begin(kStandardParts));	// unknown: after all known ones
		}

		int categoryRankOf(const QString& category)
		{
			const auto found = std::find_if(std::begin(kCategories), std::end(kCategories),
											[&category](const CategoryName& known) { return category == QLatin1String(known.key); });
			return int(found - std::begin(kCategories));
		}

		QString translatedName(const char* name, const QString& language)
		{
			return language == QLatin1String("en") ? QString::fromLatin1(name) : QCoreApplication::translate("CircuitSimulator::PlaceTool", name);
		}
	}

	PlaceTool::PlaceTool(ActionHub& hub)
		: m_hub(hub)
	{}

	bool PlaceTool::active() const
	{
		return !m_hub.session().context().simulating() && !m_definition.isNull();
	}

	const Definition* PlaceTool::findDefinition(const QString& definition) const
	{
		const CommandContext& context = m_hub.session().context();
		if (const Definition* own = lookUp(context.project, definition))
			return own;
		for (const Project& library : context.libraries)
			if (const Definition* found = lookUp(library, definition))
				return found;
		return nullptr;
	}

	bool PlaceTool::setDefinition(const QString& definition)
	{
		const Definition* found = findDefinition(definition);
		if (!found || (found->kind() != Definition::Kind::Part && found->kind() != Definition::Kind::Block)
			|| found->id() == m_hub.session().context().project.root)
			return false;
		m_definition = found->id();
		m_name = localized(found->name, uiLanguage());
		buildGhost(*found);
		return true;
	}

	void PlaceTool::buildGhost(const Definition& definition)
	{
		m_ghost = Project();
		m_ghost.addDefinition(definition);
		// A block's symbol needs the definitions its sheets use (its Port parts give the pins).
		for (const Sheet& sheet : definition.sheets())
			for (const Instance& inner : sheet.instances())
				if (!m_ghost.definition(inner.definition))
					if (const Definition* used = findDefinition(inner.definition.toString(QUuid::WithoutBraces)))
						m_ghost.addDefinition(*used);
		Definition block(Definition::Kind::Block);
		m_ghostSheet = block.addSheet(QStringLiteral("ghost"));
		Instance instance;
		instance.definition = definition.id();
		instance.rotation = m_rotation;
		m_ghostInstance = block.addInstance(m_ghostSheet, instance);
		m_ghostBlock = block.id();
		m_ghost.root = m_ghostBlock;
		m_ghost.addDefinition(block);
	}

	void PlaceTool::activate(SheetView& view)
	{
		view.setFocus(Qt::OtherFocusReason);	// R and Esc reach the view, not the ribbon
		const QPoint mouse = view.mapFromGlobal(QCursor::pos());
		m_visible = view.rect().contains(mouse);
		if (m_visible)
			moveGhost(view, rounded(view.toGrid(mouse)));
	}

	bool PlaceTool::moveGhost(const SheetView& view, const QPoint& position)
	{
		bool outside = false;
		const Definition* block = m_ghost.definition(m_ghostBlock);
		const Sheet* sheet = block ? block->sheet(m_ghostSheet) : nullptr;
		if (sheet && view.project())
			if (const std::optional<QRectF> area = drawingArea(*view.project(), view.block(), view.sheet()))
			{
				std::vector<QPointF> points = framePoints(m_ghost, *sheet, m_ghostInstance);
				for (QPointF& point : points)
					point += QPointF(position);
				outside = overshoot(*area, points) > 0;
			}
		const bool changed = position != m_position || outside != m_outside;
		m_position = position;
		m_outside = outside;
		return changed;
	}

	void PlaceTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		m_rotation = 0;	// the web app keeps the turn only while switching between parts
		m_visible = false;
		if (const Definition* definition = m_ghost.definition(m_definition))
			buildGhost(Definition(*definition));
	}

	void PlaceTool::leave()
	{
		m_hub.run(QStringLiteral("tool.select"));	// replaces this tool; nothing may follow
	}

	bool PlaceTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (!active())
			return false;
		if (event->button() == Qt::RightButton)
		{
			event->accept();	// leaves on release, so the release does not reach the select tool
			return true;
		}
		if (event->button() != Qt::LeftButton)
			return false;
		event->accept();
		moveGhost(view, rounded(view.toGrid(event->position())));
		m_visible = true;
		const CommandResult result = m_hub.run(QStringLiteral("edit.place"), { { "definition", m_definition.toString(QUuid::WithoutBraces) },
																			   { "x", m_position.x() },
																			   { "y", m_position.y() },
																			   { "rotation", m_rotation } });
		if (result.ok)
			m_hub.session().setSelection({ Id(result.data.toULongLong()) });
		view.update();
		return true;
	}

	bool PlaceTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (!active())
			return false;
		const bool wasOutside = m_outside;
		if (moveGhost(view, rounded(view.toGrid(event->position()))) || !m_visible)
		{
			m_visible = true;
			if (m_outside != wasOutside)
				view.toolStateChanged();	// the hint tells that a click here is refused
			view.update();
		}
		event->accept();
		return true;
	}

	bool PlaceTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		if (!active())
			return false;
		event->accept();
		if (event->button() == Qt::RightButton)
		{
			leave();
			return true;
		}
		return event->button() == Qt::LeftButton;
	}

	bool PlaceTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		if (!active() || event->modifiers() != Qt::NoModifier)
			return false;
		return event->key() == Qt::Key_R || event->key() == Qt::Key_Escape;
	}

	bool PlaceTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (!shortcutOverride(view, event))
			return false;
		event->accept();
		if (event->key() == Qt::Key_Escape)
		{
			leave();
			return true;
		}
		m_rotation = (m_rotation + 90) % 360;
		if (const Definition* definition = m_ghost.definition(m_definition))
			buildGhost(Definition(*definition));
		moveGhost(view, m_position);	// the turned ghost may reach outside the frame
		view.toolStateChanged();
		view.update();
		return true;
	}

	void PlaceTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		const Definition* block = m_ghost.definition(m_ghostBlock);
		const Instance* instance = block ? block->instance(m_ghostInstance) : nullptr;
		if (!active() || !m_visible || !instance)
			return;
		// The web app draws the ghost in the selection colour at half opacity.
		Theme theme = Theme::get(view.theme());
		theme.bg = Qt::transparent;
		theme.showGrid = false;
		theme.ink = theme.sel;
		theme.label = theme.sel;
		painter.save();
		painter.translate(QPointF(m_position));
		painter.setOpacity(kGhostOpacity);
		SheetRenderer renderer(m_ghost, *block, m_ghostSheet, theme);
		renderer.setGridVisible(false);
		renderer.setTextsVisible(view.zoom() >= SheetView::kTextMinZoom);
		renderer.paint(painter, instanceBounds(m_ghost, *instance).adjusted(-1, -1, 1, 1));
		painter.restore();
	}

	QCursor PlaceTool::cursor() const
	{
		return QCursor(Qt::CrossCursor);
	}

	QString PlaceTool::statusHint() const
	{
		if (m_visible && m_outside)
			return QCoreApplication::translate("CircuitSimulator::PlaceTool", "Outside the frame: %1 cannot be placed here. Move into the drawing area; R rotates, Esc stops").arg(m_name);
		return QCoreApplication::translate("CircuitSimulator::PlaceTool", "Placing %1 (turned %2 degrees): click to place, R to rotate, Esc to stop").arg(m_name).arg(m_rotation);
	}

	const std::map<QUuid, QKeySequence>& PlaceTool::defaultPartShortcuts()
	{
		static const std::map<QUuid, QKeySequence> shortcuts = []() {
			std::map<QUuid, QKeySequence> keys;
			for (const StandardPart& part : kStandardParts)
				if (*part.key)
					keys.emplace(QUuid::fromString(QLatin1String(part.id)), QKeySequence(QString::fromLatin1(part.key)));
			return keys;
		}();
		return shortcuts;
	}

	std::vector<const Definition*> PlaceTool::sortedParts(const Project& project)
	{
		std::vector<const Definition*> parts;
		// Contact and setting-range variants are reached through their part's Properties row; a logic variant (a gate with
		// more inputs, a clock with enable, T-198) has no such row, so it is listed as a part of its own.
		const auto logic = [&project](const Definition& part) {
			const std::vector<PinDecl> pins = pinsOf(project, part);
			return std::any_of(pins.begin(), pins.end(), [](const PinDecl& pin) { return pin.domain == Keys::kLogic; });
		};
		for (const auto& entry : project.definitions())
			if (entry.second.kind() == Definition::Kind::Part && (entry.second.variantOf.isNull() || logic(entry.second)))
				parts.push_back(&entry.second);
		const QString shown = uiLanguage();
		std::stable_sort(parts.begin(), parts.end(), [&shown](const Definition* a, const Definition* b) {
			return std::make_tuple(categoryRankOf(a->category), a->category, rankOf(a->id()), localized(a->name, shown))
				   < std::make_tuple(categoryRankOf(b->category), b->category, rankOf(b->id()), localized(b->name, shown));
		});
		return parts;
	}

	QString PlaceTool::categoryName(const Definition& part, const QString& language)
	{
		const QString key = part.kind() == Definition::Kind::Block ? QStringLiteral("blocks") : part.category;
		const int rank = categoryRankOf(key);
		if (rank < int(std::size(kCategories)))
			return language == QLatin1String("de") ? QString::fromUtf8(kCategories[rank].german) : translatedName(kCategories[rank].name, language);
		const QString name = localized(part.categoryName, language);
		if (!name.isEmpty())
			return name;
		if (!part.category.isEmpty())
			return part.category;
		return translatedName(QT_TRANSLATE_NOOP("CircuitSimulator::PlaceTool", "Other"), language);
	}

	QIcon PlaceTool::partIcon(const Definition& part, Theme::Kind theme, int pixels, const Project* source)
	{
		return QIcon(QPixmap::fromImage(renderThumbnail(part, QSize(pixels, pixels), Theme::get(theme), QStringLiteral("IEC"), source, uiLanguage())));
	}

	void PlaceTool::setPartIcons(const std::vector<PartAction>& actions, const Project& library, Theme::Kind theme)
	{
		const QString prefix = QStringLiteral("tool.place.");
		for (const PartAction& part : actions)
			if (const Definition* definition = library.definition(QUuid::fromString(part.action->objectName().mid(prefix.size()))))
				part.action->setIcon(partIcon(*definition, theme));
	}

	std::vector<PlaceTool::PartAction> PlaceTool::createPartActions(ActionHub& hub, const Project& library, QObject* parent)
	{
		const QString shown = uiLanguage();
		const Theme::Kind theme = QApplication::palette().color(QPalette::Window).lightness() < 128 ? Theme::Kind::Dark : Theme::Kind::Light;
		const std::vector<const Definition*> parts = sortedParts(library);
		QAction* place = hub.action(QStringLiteral("tool.place"));
		// The part shortcuts are application settings; a change applies to the actions at once.
		AppSettingsStore& settings = AppSettingsStore::instance();
		std::vector<AppSettingsStore::Part> settingParts;
		for (const Definition* part : parts)
		{
			const auto shortcut = defaultPartShortcuts().find(part->id());
			settingParts.push_back({ part->id(), localized(part->name, shown), shortcut != defaultPartShortcuts().end() ? shortcut->second : QKeySequence() });
		}
		settings.addParts(settingParts);
		std::vector<PartAction> actions;
		for (const Definition* part : parts)
		{
			const QString id = part->id().toString(QUuid::WithoutBraces);
			QAction* action = new QAction(partIcon(*part, theme), mnemonicSafe(localized(part->name, shown)), parent);
			action->setObjectName(QStringLiteral("tool.place.") + id);
			action->setShortcut(settings.partShortcut(part->id()));
			QObject::connect(&settings, &AppSettingsStore::partShortcutChanged, action, [action, partId = part->id()](const QUuid& changed, const QKeySequence& sequence) {
				if (changed == partId)
					action->setShortcut(sequence);
			});
			action->setToolTip(QCoreApplication::translate("CircuitSimulator::PlaceTool", "Place: %1").arg(localized(part->name, shown)));
			action->setStatusTip(action->toolTip());
			QObject::connect(action, &QAction::triggered, &hub, [&hub, id]() { hub.run(QStringLiteral("tool.place"), { { "definition", id } }); });
			if (place)
			{
				action->setEnabled(place->isEnabled());
				QObject::connect(place, &QAction::changed, action, [action, place]() { action->setEnabled(place->isEnabled()); });
			}
			actions.push_back({ categoryName(*part, shown), action });
		}
		return actions;
	}
}

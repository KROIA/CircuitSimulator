// @file Reports.cpp
// @brief billOfMaterials, wireList, the report tables and naturalLess (T-105).
#include "model/Reports.h"
#include "model/Designation.h"
#include "model/Keys.h"
#include "model/SheetFormat.h"
#include <QCoreApplication>
#include <algorithm>
#include <map>
#include <optional>
#include <tuple>

namespace CircuitSimulator
{
	namespace
	{
		QString reportText(const char* text)
		{
			return QCoreApplication::translate("CircuitSimulator::Reports", text);
		}

		// The instances of a block with their sheet, in id order (the order the compiler and the instance paths walk).
		std::vector<std::pair<const Instance*, const Sheet*>> instancesById(const Definition& block)
		{
			std::vector<std::pair<const Instance*, const Sheet*>> instances;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					instances.emplace_back(&instance, &sheet);
			std::sort(instances.begin(), instances.end(), [](const auto& a, const auto& b) { return a.first->id() < b.first->id(); });
			return instances;
		}

		bool isBlock(const Definition* definition)
		{
			return definition && definition->kind() == Definition::Kind::Block;
		}

		// Distinct non-empty texts in natural order, joined by ", ".
		QString joinDistinct(QStringList texts)
		{
			texts.removeAll(QString());
			texts.removeDuplicates();
			std::sort(texts.begin(), texts.end(), naturalLess);
			return texts.join(QStringLiteral(", "));
		}

		// One placed device of the BOM.
		struct BomItem
		{
			QString tag;
			QString part;
			const DeviceArticle* article = nullptr;
		};

		// The BOM items of `block` placed at `prefix` ("" for the root, else "A1/A3/"), then those of its block instances.
		void collectItems(const Project& project, const Definition& block, const QString& prefix, const QString& language,
						  std::vector<QUuid>& open, std::vector<BomItem>& items)
		{
			open.push_back(block.id());
			const std::vector<std::pair<const Instance*, const Sheet*>> instances = instancesById(block);
			for (const Device& device : block.devices())
			{
				// The part that names the device: the first bound part with a tag letter, else the first bound part.
				const Instance* named = nullptr;
				const Sheet* namedSheet = nullptr;
				const Definition* namedPart = nullptr;
				for (const auto& [instance, sheet] : instances)
				{
					const Definition* part = project.definition(instance->definition);
					if (instance->device() != device.id() || !part || part->kind() != Definition::Kind::Part)
						continue;
					if (!named || (namedPart->tagLetter.isEmpty() && !part->tagLetter.isEmpty()))
					{
						named = instance;
						namedSheet = sheet;
						namedPart = part;
					}
				}
				if (!named)
					continue;
				const QString designation = prefix + deviceDesignation(project, block.id(), namedSheet->id(), device.id());
				if (namedPart->behaviour == Keys::kTerminal && pinsOf(project, *namedPart).size() == 1)
				{
					// A terminal strip (T-164): one item per terminal, "-X1:1", "-X1:2", ...
					for (const auto& [instance, sheet] : instances)
					{
						const Definition* part = project.definition(instance->definition);
						if (instance->device() != device.id() || !part || part->kind() != Definition::Kind::Part)
							continue;
						const std::vector<PinDecl> pins = pinsOf(project, *part);
						const QString number = pins.size() == 1 ? block.terminal(project, { instance->id(), pins.front().id() }) : QString();
						items.push_back({ number.isEmpty() ? designation : designation + QLatin1Char(':') + number, localized(part->name, language), &device.article });
					}
					continue;
				}
				items.push_back({ designation, localized(namedPart->name, language), &device.article });
			}
			for (const auto& [instance, sheet] : instances)
			{
				const Definition* inner = project.definition(instance->definition);
				if (!isBlock(inner) || std::find(open.begin(), open.end(), inner->id()) != open.end())
					continue;
				const Device* device = block.device(instance->device());
				const QString step = device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(instance->id());
				collectItems(project, *inner, prefix + step + QLatin1Char('/'), language, open, items);
			}
			open.pop_back();
		}

		// The block definitions of the wire list: `block`, then those its instances reach, depth-first, each once.
		void collectBlocks(const Project& project, const Definition& block, std::vector<const Definition*>& blocks)
		{
			blocks.push_back(&block);
			for (const auto& [instance, sheet] : instancesById(block))
			{
				const Definition* inner = project.definition(instance->definition);
				if (isBlock(inner) && std::find(blocks.begin(), blocks.end(), inner) == blocks.end())
					collectBlocks(project, *inner, blocks);
			}
		}

		// One pin of a net in the wire list.
		struct WireEnd
		{
			int sheetNumber = 0;
			QPoint point;
			QString text;
			QString location;
		};

		// The connections of the nets of `block`.
		void collectConnections(const Project& project, const Definition& block, const QString& language, std::vector<WireListEntry>& entries)
		{
			const QString blockName = localized(block.name, language);
			std::map<Id, std::map<PinRef, QString>> terminals;	// device -> its terminal designations
			for (const Net& net : block.nets(project))
			{
				std::vector<WireEnd> ends;
				for (const PinRef& ref : net.pins)
				{
					const Instance* instance = block.instance(ref.instance);
					const Sheet* sheet = block.sheetOf(ref.instance);
					const Definition* definition = instance ? project.definition(instance->definition) : nullptr;
					const std::optional<PinDecl> pin = definition ? pinOf(project, *definition, ref.pin) : std::nullopt;
					if (!sheet || !pin)
						continue;
					WireEnd end;
					end.sheetNumber = sheetNumberOf(block, sheet->id());
					end.point = instance->pinPosition(*pin);
					end.location = referenceText(end.sheetNumber, zoneOf(sheetLayout(project, block.id(), sheet->id()), QPointF(end.point)));
					QString terminal;
					if (instance->device() != 0)
					{
						auto found = terminals.find(instance->device());
						if (found == terminals.end())
							found = terminals.emplace(instance->device(), block.terminals(project, instance->device())).first;
						const auto designation = found->second.find(ref);
						terminal = designation != found->second.end() ? designation->second : pin->name;
						end.text = deviceDesignation(project, block.id(), sheet->id(), instance->device()) + QLatin1Char(':') + terminal;
					}
					else if (definition->behaviour == Keys::kPort)
					{
						const std::optional<PinDecl> port = pinOf(project, block, instance->id());
						end.text = port ? port->name : pin->name;
					}
					else
					{
						terminal = block.terminal(project, ref);
						end.text = localized(definition->name, language) + QLatin1Char(':') + (terminal.isEmpty() ? pin->name : terminal);
					}
					ends.push_back(end);
				}
				if (ends.size() < 2)
					continue;
				std::sort(ends.begin(), ends.end(), [](const WireEnd& a, const WireEnd& b) {
					const auto placeA = std::make_tuple(a.sheetNumber, a.point.x(), a.point.y());
					const auto placeB = std::make_tuple(b.sheetNumber, b.point.x(), b.point.y());
					return placeA != placeB ? placeA < placeB : naturalLess(a.text, b.text);
				});
				QStringList names;
				for (Id id : net.labels)
					if (const Label* label = block.label(id); label && label->kind != Label::Kind::Unknown)
						names.append(label->name);
				const QString netName = joinDistinct(names);
				for (std::size_t k = 1; k < ends.size(); ++k)
					entries.push_back({ blockName, netName, ends[k - 1].text, ends[k - 1].location, ends[k].text, ends[k].location });
			}
		}
	}

	ReportTable bomTable(const std::vector<BomEntry>& entries)
	{
		ReportTable table;
		table.name = reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "BOM"));
		table.headers = QStringList{ reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Quantity")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Device tags")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Part")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Manufacturer")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Order number")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Description")) };
		for (const BomEntry& entry : entries)
			table.rows.push_back(QVariantList{ entry.quantity, entry.tags.join(QStringLiteral(", ")), entry.part, entry.manufacturer, entry.orderNumber,
											   entry.description });
		return table;
	}

	ReportTable wireListTable(const std::vector<WireListEntry>& entries)
	{
		ReportTable table;
		table.name = reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Wire list"));
		table.headers = QStringList{ reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Block")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Net")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "From")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "From location")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "To")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "To location")) };
		for (const WireListEntry& entry : entries)
			table.rows.push_back(QVariantList{ entry.block, entry.net, entry.from, entry.fromLocation, entry.to, entry.toLocation });
		return table;
	}

	bool naturalLess(const QString& a, const QString& b)
	{
		qsizetype i = 0;
		qsizetype j = 0;
		while (i < a.size() && j < b.size())
		{
			if (a.at(i).isDigit() && b.at(j).isDigit())
			{
				// Compare the digit runs by value: leading zeros dropped, then the longer run is larger.
				qsizetype endA = i;
				qsizetype endB = j;
				while (endA < a.size() && a.at(endA).isDigit())
					++endA;
				while (endB < b.size() && b.at(endB).isDigit())
					++endB;
				qsizetype startA = i;
				qsizetype startB = j;
				while (startA + 1 < endA && a.at(startA) == QLatin1Char('0'))
					++startA;
				while (startB + 1 < endB && b.at(startB) == QLatin1Char('0'))
					++startB;
				if (endA - startA != endB - startB)
					return endA - startA < endB - startB;
				const int order = QStringView(a).mid(startA, endA - startA).compare(QStringView(b).mid(startB, endB - startB));
				if (order != 0)
					return order < 0;
				i = endA;
				j = endB;
				continue;
			}
			const QChar ca = a.at(i).toCaseFolded();
			const QChar cb = b.at(j).toCaseFolded();
			if (ca != cb)
				return ca < cb;
			++i;
			++j;
		}
		if ((a.size() - i) != (b.size() - j))
			return a.size() - i < b.size() - j;
		return a < b;
	}

	std::vector<BomEntry> billOfMaterials(const Project& project, BomGrouping grouping, const QString& language)
	{
		CS_MODEL_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		std::vector<BomEntry> entries;
		const Definition* root = project.definition(project.root);
		if (!isBlock(root))
			return entries;
		std::vector<BomItem> items;
		std::vector<QUuid> open;
		collectItems(project, *root, QString(), language, open, items);

		// Group key: the article (manufacturer, order number) or the part name; the separator cannot be typed in a line.
		std::map<QString, std::vector<const BomItem*>> groups;
		for (const BomItem& item : items)
		{
			const bool byArticle = grouping == BomGrouping::Article && !item.article->orderNumber.isEmpty();
			const QString key = byArticle ? QStringLiteral("a\x1f") + item.article->manufacturer + QChar(0x1f) + item.article->orderNumber
										  : QStringLiteral("p\x1f") + item.part;
			groups[key].push_back(&item);
		}
		for (const auto& [key, members] : groups)
		{
			BomEntry entry;
			entry.quantity = int(members.size());
			QStringList parts;
			QStringList manufacturers;
			QStringList orderNumbers;
			QStringList descriptions;
			for (const BomItem* item : members)
			{
				entry.tags.append(item->tag);
				parts.append(item->part);
				manufacturers.append(item->article->manufacturer);
				orderNumbers.append(item->article->orderNumber);
				descriptions.append(item->article->description);
			}
			std::sort(entry.tags.begin(), entry.tags.end(), naturalLess);
			entry.part = joinDistinct(parts);
			entry.manufacturer = joinDistinct(manufacturers);
			entry.orderNumber = joinDistinct(orderNumbers);
			entry.description = joinDistinct(descriptions);
			entries.push_back(entry);
		}
		std::sort(entries.begin(), entries.end(), [](const BomEntry& a, const BomEntry& b) {
			if (a.tags.front() != b.tags.front())
				return naturalLess(a.tags.front(), b.tags.front());
			return naturalLess(a.part, b.part);
		});
		return entries;
	}

	std::vector<WireListEntry> wireList(const Project& project, const QString& language)
	{
		CS_MODEL_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		std::vector<WireListEntry> entries;
		const Definition* root = project.definition(project.root);
		if (!isBlock(root))
			return entries;
		std::vector<const Definition*> blocks;
		collectBlocks(project, *root, blocks);
		for (const Definition* block : blocks)
			if (!block->locked)
				collectConnections(project, *block, language, entries);
		return entries;
	}
}

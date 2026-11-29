// @file CrossReferences.cpp
// @brief crossReferences(): drivers, followers, contact mirror and page-reference partners of a block (T-107).
#include "model/CrossReferences.h"
#include "model/Keys.h"
#include "model/Reports.h"
#include <algorithm>
#include <iterator>
#include <mutex>
#include <tuple>

namespace CircuitSimulator
{
	namespace
	{
		// The instance's normallyOpen value, else the part's default; a formula or a missing value counts as NO.
		bool isNormallyOpen(const Definition& part, const Instance& instance)
		{
			const auto own = instance.parameters.find(Keys::kNormallyOpen);
			const ParameterDecl* decl = part.parameter(Keys::kNormallyOpen);
			const ParameterValue* value = own != instance.parameters.end() ? &own->second : decl ? &decl->defaultValue : nullptr;
			return !value || !std::holds_alternative<bool>(*value) || std::get<bool>(*value);
		}

		bool isMainContact(const std::vector<PinDecl>& pins)
		{
			return std::any_of(pins.begin(), pins.end(), [](const PinDecl& pin) { return !pin.designation.isEmpty(); });
		}

		CrossReferencePlace placeOf(const SheetLayout& layout, const Definition& block, const Sheet& sheet, const QPointF& point)
		{
			CrossReferencePlace place;
			place.sheet = sheet.id();
			place.sheetNumber = sheetNumberOf(block, sheet.id());
			place.point = point;
			place.zone = zoneOf(layout, point);
			place.location = referenceText(place.sheetNumber, place.zone);
			return place;
		}

		// Centre of the bounding box of the instance's pins; its origin when it has none.
		QPointF referencePoint(const Instance& instance, const std::vector<PinDecl>& pins)
		{
			if (pins.empty())
				return QPointF(instance.position);
			QPoint low = instance.pinPosition(pins.front());
			QPoint high = low;
			for (const PinDecl& pin : pins)
			{
				const QPoint p = instance.pinPosition(pin);
				low = QPoint(std::min(low.x(), p.x()), std::min(low.y(), p.y()));
				high = QPoint(std::max(high.x(), p.x()), std::max(high.y(), p.y()));
			}
			return QPointF(low + high) / 2.0;
		}

		int kindRank(CrossReferenceContact::Kind kind)
		{
			switch (kind)
			{
				case CrossReferenceContact::Kind::Main:
					return 0;
				case CrossReferenceContact::Kind::NormallyOpen:
					return 1;
				case CrossReferenceContact::Kind::NormallyClosed:
					break;
			}
			return 2;
		}

		bool mirrorLess(const CrossReferenceContact& a, const CrossReferenceContact& b)
		{
			if (kindRank(a.kind) != kindRank(b.kind))
				return kindRank(a.kind) < kindRank(b.kind);
			if (a.terminals != b.terminals)
				return naturalLess(a.terminals, b.terminals);
			return std::make_tuple(a.place.sheetNumber, a.place.zone.column, a.instance, a.pole)
				 < std::make_tuple(b.place.sheetNumber, b.place.zone.column, b.instance, b.pole);
		}

		bool placeLess(const PageReferenceCrossReference& a, const PageReferenceCrossReference& b)
		{
			return std::make_tuple(a.place.sheetNumber, a.place.point.x(), a.place.point.y(), a.label)
				 < std::make_tuple(b.place.sheetNumber, b.place.point.x(), b.place.point.y(), b.label);
		}

		CrossReferences compute(const Project& project, const Definition& block)
		{
			CrossReferences result;
			result.block = block.id();
			std::map<Id, SheetLayout> layouts;
			for (const Sheet& sheet : block.sheets())
				layouts[sheet.id()] = sheetLayout(project, sheet);

			// Bound part instances per device, in instance id order.
			std::map<Id, std::vector<std::tuple<Id, const Instance*, const Sheet*, const Definition*>>> bound;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
				{
					const Definition* part = project.definition(instance.definition);
					if (instance.device() != 0 && part && part->kind() == Definition::Kind::Part)
						bound[instance.device()].emplace_back(instance.id(), &instance, &sheet, part);
				}

			for (const Device& device : block.devices())
			{
				auto found = bound.find(device.id());
				if (found == bound.end())
					continue;
				std::sort(found->second.begin(), found->second.end(), [](const auto& a, const auto& b) { return std::get<0>(a) < std::get<0>(b); });
				const std::map<PinRef, QString> terminals = block.terminals(project, device.id());
				const auto designation = [&terminals](Id instance, const PinDecl& pin)
				{
					const auto it = terminals.find({ instance, pin.id() });
					return it != terminals.end() ? it->second : pin.name;
				};

				DeviceCrossReference entry;
				entry.device = device.id();
				for (const auto& [id, instance, sheet, part] : found->second)
				{
					const std::vector<PinDecl> pins = pinsOf(project, *part);
					const CrossReferencePlace place = placeOf(layouts[sheet->id()], block, *sheet, referencePoint(*instance, pins));
					if (!part->drives.isEmpty())
					{
						QStringList names;
						for (const PinDecl& pin : pins)
							names.append(designation(id, pin));
						entry.drivers.push_back({ id, place, names.join(QLatin1Char('-')) });
						continue;
					}
					if (part->behaviour != Keys::kContact)
						continue;
					const CrossReferenceContact::Kind kind = isMainContact(pins) ? CrossReferenceContact::Kind::Main
															 : isNormallyOpen(*part, *instance) ? CrossReferenceContact::Kind::NormallyOpen
																								 : CrossReferenceContact::Kind::NormallyClosed;
					for (std::size_t first = 0; first < pins.size(); first += 2)
					{
						CrossReferenceContact contact;
						contact.instance = id;
						contact.pole = int(first / 2);
						contact.kind = kind;
						contact.place = place;
						contact.terminals = designation(id, pins[first]);
						if (first + 1 < pins.size())
							contact.terminals += QLatin1Char('-') + designation(id, pins[first + 1]);
						entry.contacts.push_back(contact);
					}
				}
				if (entry.drivers.empty() && entry.contacts.empty())
					continue;
				std::sort(entry.contacts.begin(), entry.contacts.end(), mirrorLess);
				result.devices.push_back(std::move(entry));
			}

			// Page references and their same-name partners (D-047).
			for (const Sheet& sheet : block.sheets())
				for (const Label& label : sheet.labels())
					if (label.kind == Label::Kind::PageReference)
						result.pageReferences.push_back({ label.id(), label.name, placeOf(layouts[sheet.id()], block, sheet, QPointF(label.position)), {} });
			std::sort(result.pageReferences.begin(), result.pageReferences.end(), placeLess);
			for (PageReferenceCrossReference& reference : result.pageReferences)
				for (const PageReferenceCrossReference& other : result.pageReferences)
					if (other.label != reference.label && other.name == reference.name)
						reference.partners.push_back(other.label);

			result.buildIndex();
			return result;
		}

		// An entry of the crossReferences() cache: one block with the stamps its result was computed from.
		struct CacheEntry
		{
			QUuid block;
			double gridMm = 0;
			TitleBlockStyle titleBlock = TitleBlockStyle::Iso;	// T-218: the project's layout moves the zone rows
			bool headerStrip = false;
			std::vector<quint64> stamps;	// `block`, then every definition of the project in map order
			std::shared_ptr<const CrossReferences> references;
		};
		constexpr std::size_t kCacheSize = 8;	// blocks kept; a session views a few
	}

	QString contactKindText(CrossReferenceContact::Kind kind)
	{
		switch (kind)
		{
			case CrossReferenceContact::Kind::NormallyOpen:
				return QStringLiteral("NO");
			case CrossReferenceContact::Kind::NormallyClosed:
				return QStringLiteral("NC");
			case CrossReferenceContact::Kind::Main:
				break;
		}
		return QStringLiteral("main");
	}

	QStringList DeviceCrossReference::mirror() const
	{
		QStringList rows;
		for (const CrossReferenceContact& contact : contacts)
			rows.append(contact.mirrorText());
		return rows;
	}

	void CrossReferences::buildIndex()
	{
		m_byDevice.clear();
		m_byInstance.clear();
		m_byLabel.clear();
		for (std::size_t k = 0; k < devices.size(); ++k)
		{
			m_byDevice[devices[k].device] = k;
			for (const CrossReferenceDriver& driver : devices[k].drivers)
				m_byInstance[driver.instance] = k;
			for (const CrossReferenceContact& contact : devices[k].contacts)
				m_byInstance[contact.instance] = k;
		}
		for (std::size_t k = 0; k < pageReferences.size(); ++k)
			m_byLabel[pageReferences[k].label] = k;
	}

	const DeviceCrossReference* CrossReferences::device(Id id) const
	{
		const auto it = m_byDevice.find(id);
		return it == m_byDevice.end() ? nullptr : &devices[it->second];
	}

	const DeviceCrossReference* CrossReferences::deviceOfInstance(Id instance) const
	{
		const auto it = m_byInstance.find(instance);
		return it == m_byInstance.end() ? nullptr : &devices[it->second];
	}

	const PageReferenceCrossReference* CrossReferences::pageReference(Id label) const
	{
		const auto it = m_byLabel.find(label);
		return it == m_byLabel.end() ? nullptr : &pageReferences[it->second];
	}

	const PageReferenceCrossReference* CrossReferences::nextPageReference(Id label, Id previous) const
	{
		const PageReferenceCrossReference* source = pageReference(label);
		if (!source || source->partners.empty())
			return nullptr;
		const std::vector<Id>& partners = source->partners;
		const auto last = std::find(partners.begin(), partners.end(), previous);
		if (previous != 0 && last != partners.end())
			return pageReference(std::next(last) == partners.end() ? partners.front() : *std::next(last));
		// The partners and `label` share one order (pageReferences); the first partner behind `label` in it.
		const std::size_t self = m_byLabel.at(label);
		for (std::size_t step = 1; step < pageReferences.size(); ++step)
		{
			const PageReferenceCrossReference& candidate = pageReferences[(self + step) % pageReferences.size()];
			if (std::find(partners.begin(), partners.end(), candidate.label) != partners.end())
				return &candidate;
		}
		return pageReference(partners.front());
	}

	std::shared_ptr<const CrossReferences> crossReferences(const Project& project, const Definition& block)
	{
		CS_MODEL_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		// Equal stamps of the block and of every definition (the parts: pins, drives, defaults) mean equal content.
		std::vector<quint64> stamps;
		stamps.reserve(project.definitions().size() + 1);
		stamps.push_back(block.stamp());
		for (const auto& entry : project.definitions())
			stamps.push_back(entry.second.stamp());
		const double gridMm = project.settings.gridMm;
		const TitleBlockStyle titleBlock = project.properties.titleBlock;
		const bool headerStrip = project.properties.headerStrip;

		static std::mutex mutex;
		static std::vector<CacheEntry> cache;	// most recently used first
		const std::lock_guard<std::mutex> lock(mutex);
		const auto hit = std::find_if(cache.begin(), cache.end(), [&](const CacheEntry& entry)
									  {
										  return entry.block == block.id() && entry.gridMm == gridMm && entry.titleBlock == titleBlock
											  && entry.headerStrip == headerStrip && entry.stamps == stamps;
									  });
		if (hit != cache.end())
		{
			std::rotate(cache.begin(), hit, hit + 1);
			return cache.front().references;
		}

		CS_MODEL_PROFILING_BLOCK("compute cross-references", CS_COLOR_STAGE_2);
		auto references = std::make_shared<const CrossReferences>(block.kind() == Definition::Kind::Block ? compute(project, block) : CrossReferences());
		// A block keeps one entry: the stale one goes.
		cache.erase(std::remove_if(cache.begin(), cache.end(), [&](const CacheEntry& entry) { return entry.block == block.id(); }), cache.end());
		cache.insert(cache.begin(), CacheEntry{ block.id(), gridMm, titleBlock, headerStrip, std::move(stamps), references });
		if (cache.size() > kCacheSize)
			cache.pop_back();
		return references;
	}

	std::shared_ptr<const CrossReferences> crossReferences(const Project& project, const QUuid& block)
	{
		const Definition* definition = project.definition(block);
		if (!definition || definition->kind() != Definition::Kind::Block)
			return std::make_shared<const CrossReferences>();
		return crossReferences(project, *definition);
	}
}

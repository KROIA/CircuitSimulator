// @file CrossReferences.h
// @brief Cross-references of a block definition (T-107, C1, C2, D-045 Q2): per device its drivers (coils) and
// followers (contacts) with their `sheet.column` location, kind and terminals, the EPLAN-style contact mirror, and the
// partners of every page reference. Derived from the model, never stored; cached by content stamp. Drawing is T-111.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include "model/SheetFormat.h"
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <map>
#include <memory>
#include <vector>

namespace CircuitSimulator
{
	// Where a cross-referenced element sits: its sheet and the zone of its reference point (sheetLayout(), zoneOf()).
	// A sheet with format `none` uses the kNoneZoneSize zones from (0, 0) (T-100), so it has columns 1, 2, ... without
	// paper; its `zone.inside` is always true.
	struct CrossReferencePlace
	{
		Id sheet = 0;
		int sheetNumber = 0;	// 1-based in the block (sheetNumberOf)
		QPointF point;			// reference point in grid units: an instance's pin centre, a label's point
		Zone zone;
		QString location;		// referenceText(): "2.7", no row letter (Q2); a text shows it as "/2.7"
	};

	// A part instance that drives a device: its part has a `drives` key (the coil of a contactor or timer; a pushbutton
	// or switch drives its own device). The same rule as erc.deviceWithoutDriver / erc.multipleDrivers.
	struct CrossReferenceDriver
	{
		Id instance = 0;
		CrossReferencePlace place;
		QString terminals;	// the designations of its pins in declared order joined by "-", e.g. "A1-A2"
	};

	// One row of the contact mirror: one pole (a pair of pins in declared order) of a follower.
	struct CrossReferenceContact
	{
		enum class Kind
		{
			NormallyOpen,	// "NO": auxiliary make contact (normallyOpen true)
			NormallyClosed,	// "NC": auxiliary break contact (normallyOpen false)
			Main			// "main": a main (power) contact; its part declares default terminal designations (1-2, 3-4, 5-6)
		};

		Id instance = 0;
		int pole = 0;		// 0-based pole of the instance
		Kind kind = Kind::NormallyOpen;
		CrossReferencePlace place;
		QString terminals;	// the pole's two designations joined by "-", e.g. "13-14"; one alone for an odd last pin

		// The mirror row text, EPLAN style (Q2): "1.5 13-14".
		QString mirrorText() const { return place.location + QLatin1Char(' ') + terminals; }
	};

	// The text of a kind in query.crossReferences: "NO", "NC" or "main". Not translated.
	CIRCUIT_SIMULATOR_API QString contactKindText(CrossReferenceContact::Kind kind);

	// The cross-references of one device.
	struct CIRCUIT_SIMULATOR_API DeviceCrossReference
	{
		Id device = 0;
		std::vector<CrossReferenceDriver> drivers;		// instance id order; ERC flags more than one
		std::vector<CrossReferenceContact> contacts;	// mirror order: main, then NO, then NC; each by terminals
														// (natural order), then sheet number and column, then instance

		// The contact mirror under the driver: one mirrorText() per row in mirror order.
		QStringList mirror() const;
		// The location the followers point to ("/1.3" next to a contact): the first driver's; empty without a driver.
		QString driverLocation() const { return drivers.empty() ? QString() : drivers.front().place.location; }
	};

	// A page reference label and the same-name page references of the block (D-047; any sheet, itself excluded).
	struct PageReferenceCrossReference
	{
		Id label = 0;
		QString name;
		CrossReferencePlace place;
		std::vector<Id> partners;	// labels, by sheet number, then x, then y, then id; empty = unpaired (ERC, T-108)
	};

	struct CIRCUIT_SIMULATOR_API CrossReferences
	{
		QUuid block;
		// Devices of the block with at least one driver or follower, in device id order. Followers are the instances of
		// Contact parts bound to the device that do not drive it; unbound instances, block instances and parts of other
		// behaviours (lamps, motors) have no cross-reference.
		std::vector<DeviceCrossReference> devices;
		// Every page reference of the block, by sheet number, then x, then y, then id.
		std::vector<PageReferenceCrossReference> pageReferences;

		// Lookups; nullptr when the device, instance or label has no cross-reference.
		const DeviceCrossReference* device(Id device) const;
		const DeviceCrossReference* deviceOfInstance(Id instance) const;	// a driver or a follower
		const PageReferenceCrossReference* pageReference(Id label) const;

		// Where a Ctrl+click on the page reference `label` goes (T-156): the partner after `previous` when `previous` is one
		// of its partners, else the first partner after `label` itself in the block's page reference order (sheet number,
		// x, y, id), wrapping around. So repeated jumps from the same label cycle through its partners, and jumping on
		// from each place reached visits every same-name page reference once. nullptr when `label` has no partner.
		const PageReferenceCrossReference* nextPageReference(Id label, Id previous = 0) const;

		// Builds the lookups from `devices` and `pageReferences`; crossReferences() calls it.
		void buildIndex();

	private:
		std::map<Id, std::size_t> m_byDevice;
		std::map<Id, std::size_t> m_byInstance;
		std::map<Id, std::size_t> m_byLabel;
	};

	// The cross-references of `block` (C1, C2). The reference point of an instance is the centre of its pins' bounding
	// box (its origin when it has no pins), of a label its point. Terminals come from Definition::terminals() (override,
	// pin default, else numbered from the device), else the pin's name. A contact is `Main` when its part declares a
	// default designation on any pin, else NO or NC by its normallyOpen value (a formula counts as NO).
	// Cached like junctionDots(): computed again only when the block, any definition of the project or the grid pitch
	// changed (content stamps, Definition::stamp()); an unchanged project returns the same object.
	CIRCUIT_SIMULATOR_API std::shared_ptr<const CrossReferences> crossReferences(const Project& project, const Definition& block);
	// The same for block `block` of `project`; an empty result when it is no block of the project.
	CIRCUIT_SIMULATOR_API std::shared_ptr<const CrossReferences> crossReferences(const Project& project, const QUuid& block);
}

// @file TST_propertiesPerPart.h
// @brief Properties per part type (T-141): every part of the standard library, placed alone and selected, shows only
// the groups its behaviour and data call for (tag or bound-to, device, contacts offered and used, linked, terminals,
// parameters, actions); a DC supply has no contact group, a contactor coil has one; a bound aux contact shows its
// device's contacts; authored parts of every behaviour follow the same rules; a contact count stored on a device that
// has no contacts stays untouched while other fields are edited; a motor protection switch picks its setting range
// (I-040). The form is built in a scratch panel that is not
// shown (no input events). Unthreaded; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QComboBox>
#include <QCoreApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>

namespace PropertiesPerPartTestHelpers
{
	using namespace CircuitSimulator;

	inline const QString kLibrary = QStringLiteral(":/library/electrical-basics.csim");

	// The groups a form shows, found by their object names.
	struct Groups
	{
		bool tag = false;		// properties.tag
		bool boundTo = false;	// properties.boundTo
		bool device = false;	// properties.device.designation
		bool contacts = false;	// properties.device.offered.no ("Contacts offered", "Contacts used")
		bool linked = false;	// a "Linked" row (its chips or "none yet")
		bool terminals = false;	// properties.terminal.<pin>

		bool operator==(const Groups& other) const
		{
			return tag == other.tag && boundTo == other.boundTo && device == other.device && contacts == other.contacts && linked == other.linked
				&& terminals == other.terminals;
		}
	};

	inline std::string describe(const Groups& groups)
	{
		return std::string("tag ") + (groups.tag ? "1" : "0") + " boundTo " + (groups.boundTo ? "1" : "0") + " device " + (groups.device ? "1" : "0")
			+ " contacts " + (groups.contacts ? "1" : "0") + " linked " + (groups.linked ? "1" : "0") + " terminals " + (groups.terminals ? "1" : "0");
	}

	// The current form (a rebuild replaces it; the old one is deleted later, so it is not searched).
	inline QWidget& form(PropertiesPanel& panel)
	{
		QScrollArea* scroll = panel.findChild<QScrollArea*>();
		return scroll && scroll->widget() ? *scroll->widget() : static_cast<QWidget&>(panel);
	}

	inline Groups shownGroups(PropertiesPanel& panel)
	{
		Groups groups;
		groups.tag = form(panel).findChild<QLineEdit*>(QStringLiteral("properties.tag")) != nullptr;
		groups.boundTo = form(panel).findChild<QWidget*>(QStringLiteral("properties.boundTo")) != nullptr;
		groups.device = form(panel).findChild<QLabel*>(QStringLiteral("properties.device.designation")) != nullptr;
		groups.contacts = form(panel).findChild<QSpinBox*>(QStringLiteral("properties.device.offered.no")) != nullptr;
		const QString linked = QCoreApplication::translate("CircuitSimulator::PropertiesPanel", "Linked (%1)").section(QLatin1Char('('), 0, 0);
		for (const QLabel* label : form(panel).findChildren<QLabel*>())
			groups.linked = groups.linked || (!linked.isEmpty() && label->text().startsWith(linked));
		for (const QWidget* widget : form(panel).findChildren<QWidget*>())
			groups.terminals = groups.terminals || widget->objectName().startsWith(QLatin1String("properties.terminal."));
		return groups;
	}

	// The groups a part alone (its own device, nothing bound to it) is to show, by behaviour (the T-141 table): a
	// driver (coil, timer, pushbutton, switch, main switch) has linked parts and, unless operated by hand, contacts; a source, transformer, lamp
	// or motor has a device without contacts; an aux or main contact starts unbound (bound-to only); earth has no
	// device; a port has neither device nor terminals.
	inline Groups expectedAlone(const Definition& part)
	{
		Groups groups;
		const bool port = part.behaviour == QLatin1String("Port");
		const bool driver = !part.drives.isEmpty();
		const bool follower = part.tagLetter.isEmpty() && !driver && part.behaviour == QLatin1String("Contact");
		const bool device = !part.tagLetter.isEmpty();
		groups.tag = device && !(part.behaviour == QLatin1String("Terminal") && part.pins().size() == 1);	// T-164: a strip terminal has the Strip row instead
		groups.boundTo = follower;
		groups.device = device;
		groups.contacts = device && driver && part.drives != QLatin1String("switchManual");	// T-162: a pushbutton's or switch's article states none
		groups.linked = device && driver;
		groups.terminals = !port;
		return groups;
	}

	inline const Definition* currentBlock(ProjectSession& session)
	{
		return session.context().project.definition(session.context().block);
	}

	// Places `definition` at (x, 0), selects it and builds the form; the instance id, 0 when refused.
	inline Id placeAndShow(ProjectSession& session, PropertiesPanel& panel, const QUuid& definition, int x)
	{
		const CommandResult placed = session.run(QStringLiteral("edit.place"),
												 { { "definition", definition.toString(QUuid::WithoutBraces) }, { "x", x }, { "y", 0 } });
		if (!placed.ok)
			return 0;
		const Id id = Id(placed.data.toULongLong());
		session.setSelection({ id });
		panel.rebuild();
		return id;
	}

	inline void show(ProjectSession& session, PropertiesPanel& panel, Id instance)
	{
		session.setSelection({ instance });
		panel.rebuild();
	}

	// The parameter and action rows follow the definition: each parameter not hidden and each editable action shows,
	// nothing else.
	inline bool parametersAndActionsMatch(PropertiesPanel& panel, const Definition& part)
	{
		for (const ParameterDecl& parameter : part.parameters)
			if ((form(panel).findChild<QWidget*>(QStringLiteral("properties.parameter.") + parameter.key) != nullptr) != (parameter.exposure != Exposure::Hidden))
				return false;
		for (const ActionDecl& action : part.actions)
			if ((form(panel).findChild<QWidget*>(QStringLiteral("properties.action.") + action.key) != nullptr) != (action.exposure == Exposure::Editable))
				return false;
		return true;
	}

	// The library part named `english`; nullptr when missing.
	inline const Definition* partNamed(const Project& library, const QString& english)
	{
		for (const auto& [id, definition] : library.definitions())
			if (definition.kind() == Definition::Kind::Part && localized(definition.name, QStringLiteral("en")) == english)
				return &definition;
		return nullptr;
	}
}

class TST_propertiesPerPart : public UnitTest::Test
{
	TEST_CLASS(TST_propertiesPerPart)
public:
	TST_propertiesPerPart()
		: Test("TST_propertiesPerPart")
	{
		ADD_TEST(TST_propertiesPerPart::everyStandardPart);
		ADD_TEST(TST_propertiesPerPart::boundContactAndCoil);
		ADD_TEST(TST_propertiesPerPart::authoredParts);
		ADD_TEST(TST_propertiesPerPart::hiddenCountsStay);
		ADD_TEST(TST_propertiesPerPart::settingRangeRow);
	}

private:
	// Every part of the standard library, placed alone: the groups of its behaviour, its parameters and editable
	// actions; explicitly no contact group for the DC supply, one for the contactor coil.
	TEST_FUNCTION(everyStandardPart)
	{
		TEST_START;
		using namespace PropertiesPerPartTestHelpers;
		Project library;
		Diagnostic error;
		TEST_ASSERT(loadLibrary(kLibrary, library, error));
		ProjectSession session;
		session.addLibrary(library);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "none" } }).ok);	// no frame: parts side by side (T-136)
		PropertiesPanel panel(session);

		int parts = 0;
		int x = 0;
		for (const auto& [id, definition] : library.definitions())
		{
			if (definition.kind() != Definition::Kind::Part)
				continue;
			const std::string name = localized(definition.name, QStringLiteral("en")).toStdString();
			const Id instance = placeAndShow(session, panel, id, x);
			x += 40;
			TEST_ASSERT_M(instance != 0, name);
			if (instance == 0)
				continue;
			++parts;
			const Groups shown = shownGroups(panel);
			const Groups expected = expectedAlone(definition);
			TEST_ASSERT_M(shown == expected, name + ": shown " + describe(shown) + ", expected " + describe(expected));
			TEST_ASSERT_M(parametersAndActionsMatch(panel, definition), name);
			// T-162: a pushbutton or switch (each contact variant too) has the Contacts row; the main switch has none.
			const bool contactsRow = definition.drives == QLatin1String("switchManual") && name.rfind("Main switch", 0) != 0;
			TEST_ASSERT_M((form(panel).findChild<QSpinBox*>(QStringLiteral("properties.contacts")) != nullptr) == contactsRow, name);
			// I-040, I-049: a motor protection switch or thermal overload relay (each setting-range variant too) has the
			// Setting range row.
			const bool rangeRow = name.rfind("Motor protection switch", 0) == 0 || name.rfind("Thermal overload relay", 0) == 0;
			TEST_ASSERT_M((form(panel).findChild<QComboBox*>(QStringLiteral("properties.settingRange")) != nullptr) == rangeRow, name);
		}
		TEST_COMPARE(parts, 119);	// 51 parts (signal source: T-219), the 18 contact variants of T-162 and T-164 (T-165, T-171: protective devices; T-175: passive; T-178: instruments; T-179: power supply; T-189: motor 1~) and the 23 + 27 setting-range variants (I-040, I-049)

		const Definition* supply = partNamed(library, QStringLiteral("DC supply"));
		const Definition* coil = partNamed(library, QStringLiteral("Contactor / relay coil"));
		TEST_ASSERT(supply && coil);
		if (!supply || !coil)
			return;
		TEST_ASSERT(placeAndShow(session, panel, supply->id(), x) != 0);
		TEST_ASSERT(form(panel).findChild<QLabel*>(QStringLiteral("properties.device.designation")) != nullptr);
		TEST_ASSERT(form(panel).findChild<QSpinBox*>(QStringLiteral("properties.device.offered.no")) == nullptr);
		TEST_ASSERT(form(panel).findChild<QSpinBox*>(QStringLiteral("properties.device.offered.main")) == nullptr);
		TEST_ASSERT(!shownGroups(panel).contacts && !shownGroups(panel).linked);
		TEST_ASSERT(placeAndShow(session, panel, coil->id(), x + 40) != 0);
		TEST_ASSERT(form(panel).findChild<QSpinBox*>(QStringLiteral("properties.device.offered.no")) != nullptr);
		TEST_ASSERT(form(panel).findChild<QSpinBox*>(QStringLiteral("properties.device.offered.nc")) != nullptr);
		TEST_ASSERT(form(panel).findChild<QSpinBox*>(QStringLiteral("properties.device.offered.main")) != nullptr);
		TEST_ASSERT(shownGroups(panel).contacts && shownGroups(panel).linked);
	}

	// An aux contact bound to a coil's device shows that device with its contacts (and bound-to, no tag); the coil
	// then links to it.
	TEST_FUNCTION(boundContactAndCoil)
	{
		TEST_START;
		using namespace PropertiesPerPartTestHelpers;
		Project library;
		Diagnostic error;
		TEST_ASSERT(loadLibrary(kLibrary, library, error));
		const Definition* coil = partNamed(library, QStringLiteral("Contactor / relay coil"));
		const Definition* aux = partNamed(library, QStringLiteral("Aux contact NO"));
		TEST_ASSERT(coil && aux);
		if (!coil || !aux)
			return;
		ProjectSession session;
		session.addLibrary(library);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "none" } }).ok);	// no frame: parts side by side (T-136)
		PropertiesPanel panel(session);

		const Id coilId = placeAndShow(session, panel, coil->id(), 0);
		const Id contactId = placeAndShow(session, panel, aux->id(), 20);
		TEST_ASSERT(coilId != 0 && contactId != 0);
		const Id device = currentBlock(session)->instance(coilId)->device();
		TEST_ASSERT(session.run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(contactId) }, { "device", qulonglong(device) } }).ok);

		show(session, panel, contactId);
		Groups shown = shownGroups(panel);
		TEST_ASSERT_M(shown.boundTo && !shown.tag && shown.device && shown.contacts && !shown.linked && shown.terminals, describe(shown));
		show(session, panel, coilId);
		shown = shownGroups(panel);
		TEST_ASSERT_M(shown.tag && shown.device && shown.contacts && shown.linked, describe(shown));
		TEST_ASSERT(form(panel).findChild<QPushButton*>(QStringLiteral("properties.linked.%1").arg(contactId)) != nullptr);
	}

	// A part authored on each behaviour gets the groups by the same rules: contacts and linked for one that drives its
	// device, a device without contacts for one with a tag letter only, bound-to for a follower.
	TEST_FUNCTION(authoredParts)
	{
		TEST_START;
		using namespace PropertiesPerPartTestHelpers;
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "none" } }).ok);	// no frame: parts side by side (T-136)
		PropertiesPanel panel(session);
		int x = 0;
		int authored = 0;
		for (const BehaviourInfo& info : behaviourInfos())
		{
			if (!info.authorable)
				continue;
			const std::string name = info.key.toStdString();
			const QString id = session.run(QStringLiteral("part.new"), { { "name", QStringLiteral("My ") + info.key }, { "behaviour", info.key } }).data.toString();
			TEST_ASSERT_M(!id.isEmpty(), name);
			const Definition* part = session.context().project.definition(QUuid(id));
			if (!part)
				continue;
			const Id instance = placeAndShow(session, panel, part->id(), x);
			x += 40;
			TEST_ASSERT_M(instance != 0, name);
			++authored;
			const Groups shown = shownGroups(panel);
			const Groups expected = expectedAlone(*part);
			TEST_ASSERT_M(shown == expected, name + ": shown " + describe(shown) + ", expected " + describe(expected));
			TEST_ASSERT_M(parametersAndActionsMatch(panel, *part), name);
		}
		TEST_ASSERT(authored >= 7);
	}

	// Contact counts stored on a DC supply's device (e.g. from an older file) are not shown and stay as they are when
	// the article's other fields are edited in the panel.
	TEST_FUNCTION(hiddenCountsStay)
	{
		TEST_START;
		using namespace PropertiesPerPartTestHelpers;
		Project library;
		Diagnostic error;
		TEST_ASSERT(loadLibrary(kLibrary, library, error));
		const Definition* supply = partNamed(library, QStringLiteral("DC supply"));
		TEST_ASSERT(supply != nullptr);
		if (!supply)
			return;
		ProjectSession session;
		session.addLibrary(library);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "none" } }).ok);	// no frame: parts side by side (T-136)
		PropertiesPanel panel(session);
		const Id instance = placeAndShow(session, panel, supply->id(), 0);
		TEST_ASSERT(instance != 0);
		const Id device = currentBlock(session)->instance(instance)->device();
		TEST_ASSERT(session.run(QStringLiteral("device.setArticle"), { { "device", qulonglong(device) }, { "contactsNo", 2 }, { "contactsMain", 3 } }).ok);

		show(session, panel, instance);
		TEST_ASSERT(form(panel).findChild<QSpinBox*>(QStringLiteral("properties.device.offered.no")) == nullptr);
		QLineEdit* maker = form(panel).findChild<QLineEdit*>(QStringLiteral("properties.device.manufacturer"));
		TEST_ASSERT(maker != nullptr);
		if (!maker)
			return;
		maker->setText(QStringLiteral("ACME"));
		emit maker->editingFinished();
		const DeviceArticle& article = currentBlock(session)->device(device)->article;
		TEST_COMPARE(article.manufacturer, QStringLiteral("ACME"));
		TEST_COMPARE(article.contacts.no, 2);
		TEST_COMPARE(article.contacts.nc, 0);
		TEST_COMPARE(article.contacts.main, 3);
	}

	// I-040: a placed motor protection switch lists the 24 setting ranges with its own (up to 2.5 A) current; choosing
	// 17 to 22 A swaps it to that variant through edit.setSettingRange (one undo step). I-049: a thermal overload relay
	// lists its 28 ranges (its own up to 1.6 A); choosing 34 to 40 A swaps it the same way.
	TEST_FUNCTION(settingRangeRow)
	{
		TEST_START;
		using namespace PropertiesPerPartTestHelpers;
		Project library;
		Diagnostic error;
		TEST_ASSERT(loadLibrary(kLibrary, library, error));
		const Definition* mps = partNamed(library, QStringLiteral("Motor protection switch 3-pole"));
		TEST_ASSERT(mps != nullptr);
		if (!mps)
			return;
		ProjectSession session;
		session.addLibrary(library);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "none" } }).ok);
		PropertiesPanel panel(session);
		const Id id = placeAndShow(session, panel, mps->id(), 20);
		TEST_ASSERT(id != 0);
		QComboBox* range = form(panel).findChild<QComboBox*>(QStringLiteral("properties.settingRange"));
		TEST_ASSERT(range != nullptr);
		if (!range)
			return;
		TEST_COMPARE(range->count(), 24);
		TEST_COMPARE(range->currentData().toDouble(), 2.5);
		const int index = range->findData(22.0);
		TEST_ASSERT(index >= 0);
		emit range->activated(index);
		const Definition* block = currentBlock(session);
		const Instance* instance = block ? block->instance(id) : nullptr;
		const Definition* part = instance ? session.context().project.definition(instance->definition) : nullptr;
		TEST_ASSERT(part && part->variantOf == mps->id());
		TEST_ASSERT(part && part->parameter(QStringLiteral("currentSetting")) && part->parameter(QStringLiteral("currentSetting"))->maximum == 22.0);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		block = currentBlock(session);
		instance = block ? block->instance(id) : nullptr;
		TEST_ASSERT(instance && instance->definition == mps->id());

		const Definition* olr = partNamed(library, QStringLiteral("Thermal overload relay"));
		TEST_ASSERT(olr != nullptr);
		if (!olr)
			return;
		const Id relay = placeAndShow(session, panel, olr->id(), 40);
		TEST_ASSERT(relay != 0);
		range = form(panel).findChild<QComboBox*>(QStringLiteral("properties.settingRange"));
		TEST_ASSERT(range != nullptr);
		if (!range)
			return;
		TEST_COMPARE(range->count(), 28);
		TEST_COMPARE(range->currentData().toDouble(), 1.6);
		const int top = range->findData(40.0);
		TEST_ASSERT(top >= 0);
		emit range->activated(top);
		block = currentBlock(session);
		instance = block ? block->instance(relay) : nullptr;
		part = instance ? session.context().project.definition(instance->definition) : nullptr;
		TEST_ASSERT(part && part->variantOf == olr->id());
		TEST_ASSERT(part && part->parameter(QStringLiteral("currentSetting")) && part->parameter(QStringLiteral("currentSetting"))->maximum == 40.0);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		block = currentBlock(session);
		instance = block ? block->instance(relay) : nullptr;
		TEST_ASSERT(instance && instance->definition == olr->id());
	}
};

TEST_INSTANTIATE(TST_propertiesPerPart);

// @file TST_behaviourCatalogue.h
// @brief Keeps the authoring catalogue of the behaviours (edit/PartOperations.cpp, behaviourInfos; D-049) in step with
// the simulation's behaviours (simulation/Behaviours.cpp; T-118). The catalogue cannot include simulation (include
// rule), so this test reads the behaviour sources as text (BehaviourSupport.h, the other *Behaviours.cpp files, then
// Behaviours.cpp with the table; T-165): the behaviour table (key, signals, class) and, per class, the parameters it
// reads (number/flag/text(component, Keys::k...)) and the actions it takes (ctx.action or, analog, ctx.analog(Keys::k...)), including those
// of helper classes it holds as members (Breaker). Keys::k... names are resolved through model/Keys.h.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <algorithm>
#include <map>
#include <set>

namespace BehaviourCatalogueTestHelpers
{
	using namespace CircuitSimulator;

	inline QString readCoreFile(const char* relative)
	{
		QFile file(QStringLiteral(CS_CORE_DIR) + QLatin1Char('/') + QLatin1String(relative));
		if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
			return QString();
		return QString::fromUtf8(file.readAll());
	}

	// Keys.h: identifier (kVoltage) -> value ("volt").
	inline std::map<QString, QString> keyValues()
	{
		std::map<QString, QString> values;
		static const QRegularExpression constant(QString::fromLatin1("inline const QString (k\\w+) = QStringLiteral\\(\"([^\"]*)\"\\)"));
		for (const QRegularExpressionMatch& match : constant.globalMatch(readCoreFile("inc/model/Keys.h")))
			values[match.captured(1)] = match.captured(2);
		return values;
	}

	// What one behaviour class of Behaviours.cpp reads: parameter key -> reader (number, flag, text), action keys, and
	// the member types (helper classes) it holds.
	struct ClassReads
	{
		std::map<QString, QString> parameters;
		std::set<QString> actions;
		std::set<QString> members;
	};

	struct BehaviourRow
	{
		QString className;	// empty: no implementation (nullptr in the table)
		QStringList signalNames;
	};

	struct Behaviours
	{
		std::map<QString, ClassReads> classes;	// by class name
		std::map<QString, BehaviourRow> table;	// by behaviour key value
	};

	inline Behaviours parseBehaviours(const std::map<QString, QString>& keys)
	{
		Behaviours parsed;
		// The helpers and the behaviour files, Behaviours.cpp last: its table follows the last class.
		QString source = readCoreFile("src/simulation/BehaviourSupport.h");
		QStringList files = QDir(QStringLiteral(CS_CORE_DIR) + QStringLiteral("/src/simulation")).entryList({ QStringLiteral("*Behaviours.cpp") }, QDir::Files, QDir::Name);
		files.removeAll(QStringLiteral("Behaviours.cpp"));
		files.append(QStringLiteral("Behaviours.cpp"));
		for (const QString& file : files)
			source += readCoreFile(("src/simulation/" + file).toUtf8().constData());
		const auto value = [&keys](const QString& identifier) {
			const auto found = keys.find(identifier);
			return found == keys.end() ? QStringLiteral("?") + identifier : found->second;
		};

		// The classes: from each "class Name" to the next one (the table's code follows the last one).
		static const QRegularExpression classLine(QString::fromLatin1(R"(^\t\tclass (\w+))"), QRegularExpression::MultilineOption);
		std::vector<std::pair<QString, qsizetype>> starts;
		for (const QRegularExpressionMatch& match : classLine.globalMatch(source))
			starts.emplace_back(match.captured(1), match.capturedStart());
		const qsizetype tableStart = source.indexOf(QStringLiteral("struct BehaviourType"));
		static const QRegularExpression parameterRead(QString::fromLatin1(R"(\b(number|flag|text)\(component, Keys::(k\w+))"));
		static const QRegularExpression actionRead(QString::fromLatin1(R"(ctx\.(?:action|analog)\(Keys::(k\w+)\))"));
		static const QRegularExpression member(QString::fromLatin1(R"(^\s*(\w+) m_\w+;)"), QRegularExpression::MultilineOption);
		for (std::size_t k = 0; k < starts.size(); ++k)
		{
			const qsizetype end = k + 1 < starts.size() ? starts[k + 1].second : (tableStart < 0 ? source.size() : tableStart);
			const QString body = source.mid(starts[k].second, end - starts[k].second);
			ClassReads& reads = parsed.classes[starts[k].first];
			for (const QRegularExpressionMatch& match : parameterRead.globalMatch(body))
				reads.parameters[value(match.captured(2))] = match.captured(1);
			for (const QRegularExpressionMatch& match : actionRead.globalMatch(body))
				reads.actions.insert(value(match.captured(1)));
			for (const QRegularExpressionMatch& match : member.globalMatch(body))
				reads.members.insert(match.captured(1));
		}

		// The table: { Keys::kSource, { { Keys::kTripped }, &make<Source> } }, { Keys::kLoad, { { ... }, &createLoad } } (a
		// class in another file) or { Keys::kPort, { {}, nullptr } }; a logic part names its output pins as a third element
		// ({ Keys::kGate, { {}, &createGate, { QStringLiteral("OUT") } } }, T-198) and its analog signals as a fourth (T-231);
		// a row may wrap.
		static const QRegularExpression row(
			QString::fromLatin1(R"(\{ Keys::(k\w+),\s*\{ \{([^}]*)\}, (?:&make<(\w+)>|&create(\w+)|nullptr)(?:,\s*\{[^}]*\})*\s*\} \})"));
		static const QRegularExpression signalKey(QString::fromLatin1(R"(Keys::(k\w+))"));
		for (const QRegularExpressionMatch& match : row.globalMatch(source))
		{
			BehaviourRow entry;
			entry.className = match.captured(3).isEmpty() ? match.captured(4) : match.captured(3);
			for (const QRegularExpressionMatch& signal : signalKey.globalMatch(match.captured(2)))
				entry.signalNames.append(value(signal.captured(1)));
			parsed.table[value(match.captured(1))] = entry;
		}
		return parsed;
	}

	// The reads of `className` with those of its member helper classes.
	inline ClassReads allReads(const Behaviours& behaviours, const QString& className)
	{
		ClassReads all;
		const auto found = behaviours.classes.find(className);
		if (found == behaviours.classes.end())
			return all;
		all = found->second;
		for (const QString& type : found->second.members)
			if (type != className && behaviours.classes.count(type))
			{
				const ClassReads inner = allReads(behaviours, type);
				all.parameters.insert(inner.parameters.begin(), inner.parameters.end());
				all.actions.insert(inner.actions.begin(), inner.actions.end());
			}
		return all;
	}

	inline QString joined(const std::set<QString>& keys)
	{
		return QStringList(keys.begin(), keys.end()).join(QStringLiteral(", "));
	}
}

class TST_behaviourCatalogue : public UnitTest::Test
{
	TEST_CLASS(TST_behaviourCatalogue)
public:
	TST_behaviourCatalogue()
		: Test("TST_behaviourCatalogue")
	{
		ADD_TEST(TST_behaviourCatalogue::sourcesParse);
		ADD_TEST(TST_behaviourCatalogue::sameBehaviours);
		ADD_TEST(TST_behaviourCatalogue::sameParametersAndActions);
		ADD_TEST(TST_behaviourCatalogue::drivesAndPins);
	}

private:
	// The parser finds the table and the classes (else the checks below would pass on nothing).
	TEST_FUNCTION(sourcesParse)
	{
		TEST_START;
		using namespace BehaviourCatalogueTestHelpers;
		const std::map<QString, QString> keys = keyValues();
		TEST_ASSERT(keys.size() > 20);
		const Behaviours behaviours = parseBehaviours(keys);
		TEST_ASSERT(behaviours.table.size() >= 9);
		// The logic rows with their output pins (T-198): Gate, Clock and the operating and display parts; the IEC function
		// blocks (T-199, LogicBlockBehaviours.cpp).
		for (const QString& logic : { Keys::kGate, Keys::kClock, Keys::kConstant, Keys::kLogicSwitch, Keys::kIndicator, Keys::kDisplay, Keys::kTimer,
									  Keys::kCounter, Keys::kFlipFlop, Keys::kEdge, Keys::kCompare, Keys::kArithmetic, Keys::kConvert })
			TEST_ASSERT_M(behaviours.table.count(logic) == 1 && !behaviours.table.at(logic).className.isEmpty(), logic.toStdString());
		TEST_ASSERT(allReads(behaviours, QStringLiteral("LogicSwitch")).actions.count(Keys::kSwitchManual) == 1);
		TEST_ASSERT(behaviours.classes.count(QStringLiteral("Breaker")) == 1);
		const ClassReads source = allReads(behaviours, QStringLiteral("Source"));
		TEST_ASSERT(source.parameters.count(Keys::kVoltage) == 1);
		TEST_ASSERT(source.actions.count(Keys::kReset) == 1);	// through its Breaker
		// The table is what behaviourSignals() answers.
		for (const auto& [key, row] : behaviours.table)
		{
			const QStringList* signalNames = behaviourSignals(key);
			TEST_ASSERT_M(signalNames != nullptr && *signalNames == row.signalNames, key.toStdString());
		}
	}

	// Every simulated behaviour is authorable and only those are; Port is listed, not authorable; FanOut is not listed.
	TEST_FUNCTION(sameBehaviours)
	{
		TEST_START;
		using namespace BehaviourCatalogueTestHelpers;
		const Behaviours behaviours = parseBehaviours(keyValues());
		for (const auto& [key, row] : behaviours.table)
		{
			const BehaviourInfo* info = behaviourInfo(key);
			if (row.className.isEmpty())
			{
				TEST_ASSERT_M(!info || !info->authorable, key.toStdString() + " has no implementation and is not authorable");
			}
			else
			{
				TEST_ASSERT_M(info && info->authorable, key.toStdString() + " is simulated, so the catalogue offers it");
			}
		}
		TEST_ASSERT(behaviourInfo(Keys::kFanOut) == nullptr);
		for (const BehaviourInfo& info : behaviourInfos())
			TEST_ASSERT_M(behaviours.table.count(info.key) == 1, info.key.toStdString() + " is a behaviour of the simulation");
	}

	// An authorable behaviour declares exactly the parameters its class reads (with a default of the kind it reads) and
	// the actions it takes.
	TEST_FUNCTION(sameParametersAndActions)
	{
		TEST_START;
		using namespace BehaviourCatalogueTestHelpers;
		const Behaviours behaviours = parseBehaviours(keyValues());
		for (const BehaviourInfo& info : behaviourInfos())
		{
			if (!info.authorable)
				continue;
			const std::string name = info.key.toStdString();
			const auto row = behaviours.table.find(info.key);
			if (row == behaviours.table.end())
				continue;	// sameBehaviours reports it
			const ClassReads reads = allReads(behaviours, row->second.className);
			std::set<QString> read;
			for (const auto& [key, reader] : reads.parameters)
				read.insert(key);
			std::set<QString> declared;
			for (const ParameterDecl& parameter : info.parameters)
			{
				declared.insert(parameter.key);
				const auto reader = reads.parameters.find(parameter.key);
				if (reader == reads.parameters.end())
					continue;
				const bool kindFits = (reader->second == QLatin1String("number") && std::holds_alternative<double>(parameter.defaultValue))
					|| (reader->second == QLatin1String("flag") && std::holds_alternative<bool>(parameter.defaultValue))
					|| (reader->second == QLatin1String("text") && std::holds_alternative<QString>(parameter.defaultValue));
				TEST_ASSERT_M(kindFits, name + "." + parameter.key.toStdString() + ": the default is of the kind " + reader->second.toStdString() + "() reads");
			}
			TEST_ASSERT_M(declared == read, name + " parameters: catalogue {" + joined(declared).toStdString() + "}, read {" + joined(read).toStdString() + "}");
			std::set<QString> actions;
			for (const ActionDecl& action : info.actions)
				actions.insert(action.key);
			TEST_ASSERT_M(actions == reads.actions,
						  name + " actions: catalogue {" + joined(actions).toStdString() + "}, taken {" + joined(reads.actions).toStdString() + "}");
		}
	}

	// A new part's drive is a signal of its behaviour or one of its actions, and its default pins fit the pin rule.
	TEST_FUNCTION(drivesAndPins)
	{
		TEST_START;
		using namespace CircuitSimulator;
		for (const BehaviourInfo& info : behaviourInfos())
		{
			if (!info.authorable)
				continue;
			const std::string name = info.key.toStdString();
			if (!info.drives.isEmpty())
			{
				const QStringList* signalNames = behaviourSignals(info.key);
				const bool action = std::any_of(info.actions.begin(), info.actions.end(), [&info](const ActionDecl& a) { return a.key == info.drives; });
				TEST_ASSERT_M((signalNames && signalNames->contains(info.drives)) || action, name + " drives " + info.drives.toStdString());
			}
			Project project;
			Transaction transaction(project, QStringLiteral("test"));
			const QUuid made = newPart(transaction, QStringLiteral("Catalogue ") + info.key, info.key);
			TEST_ASSERT_M(!made.isNull(), name + " makes a part");
			const Definition* part = transaction.project().definition(made);
			const std::optional<PinRule> rule = part ? behaviourPinRule(*part) : std::nullopt;
			TEST_ASSERT_M(rule && rule->allows(int(info.pins.size())), name + " default pins fit its rule");
		}
	}
};

TEST_INSTANTIATE(TST_behaviourCatalogue);

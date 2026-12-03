// @file TST_savedScope.h
// @brief The saved Scope of a project (T-174, 04 "scope"): the optional v2 key { traces: [...], window } reads and
// writes byte-identically (fixtures/scope/scope.csim, with every trace kind, a path, unknown keys kept); a measurement
// lane (kind "measure", I-043) writes and reads back and needs instance and name; a lane on a logic pin (I-059) is a
// "potential" trace that file.save writes and file.open restores; a lane's alias (T-229) writes and reads back; a project
// without it writes no key and an empty Scope writes none; bad traces and windows are refused with file.invalid.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_docSlice.h"
#include <QFile>
#include <QTemporaryDir>

namespace SavedScopeTestHelpers
{
	using namespace CircuitSimulator;

	inline QString goldenPath() { return QStringLiteral(CS_FIXTURES_DIR "/scope/scope.csim"); }

	inline QByteArray contentOf(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	// The golden file with its "scope" object replaced by `scope` (JSON text).
	inline QByteArray withScope(const QByteArray& golden, const QByteArray& scope)
	{
		const qsizetype from = golden.indexOf("\"scope\": {");
		const qsizetype to = golden.indexOf("\"writtenBy\"");
		if (from < 0 || to < 0)
			return QByteArray();
		return golden.left(from) + "\"scope\": " + scope + ",\n    " + golden.mid(to);
	}

	inline QString refusal(const QByteArray& bytes)
	{
		Project project;
		Diagnostic error;
		if (readProject(bytes, project, error))
			return QStringLiteral("read");
		return error.code + QLatin1Char(' ') + error.arguments.join(QLatin1Char(' '));
	}
}

class TST_savedScope : public UnitTest::Test
{
	TEST_CLASS(TST_savedScope)
public:
	TST_savedScope()
		: Test("TST_savedScope")
	{
		ADD_TEST(TST_savedScope::goldenRoundTrip);
		ADD_TEST(TST_savedScope::absentWritesNothing);
		ADD_TEST(TST_savedScope::invalidRefused);
		ADD_TEST(TST_savedScope::measureRoundTrip);
		ADD_TEST(TST_savedScope::logicPinRoundTrip);
		ADD_TEST(TST_savedScope::aliasRoundTrip);
	}

private:
	// The golden file reads into four traces (signal, command, potential, current with a path) and window 60; the
	// unknown keys stay; writing gives the same bytes (except "writtenBy"); a changed lane list writes and reads back.
	TEST_FUNCTION(goldenRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SavedScopeTestHelpers;

		const QByteArray bytes = contentOf(goldenPath());
		TEST_ASSERT(!bytes.isEmpty());
		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(bytes, project, error), (error.code + QLatin1Char(' ') + error.arguments.join(' ')).toStdString());
		const ProjectScope& scope = project.scope;
		TEST_COMPARE(scope.traces.size(), std::size_t(4));
		TEST_COMPARE(scope.window, 60.0);
		TEST_ASSERT(scope.extra.contains("zoom"));
		if (scope.traces.size() != 4)
			return;
		TEST_ASSERT(scope.traces[0].kind == ScopeTrace::Kind::Signal && scope.traces[0].instance == 12 && scope.traces[0].name == QLatin1String("output"));
		TEST_ASSERT(scope.traces[1].kind == ScopeTrace::Kind::Command && scope.traces[1].device == 3 && scope.traces[1].name == QLatin1String("actuated"));
		TEST_ASSERT(scope.traces[2].kind == ScopeTrace::Kind::Potential && scope.traces[2].instance == 12 && scope.traces[2].pin == 2);
		TEST_ASSERT(scope.traces[3].kind == ScopeTrace::Kind::Current && scope.traces[3].path == std::vector<Id>({ 5, 7 }) && scope.traces[3].pin == 1);
		TEST_ASSERT(scope.traces[3].extra.value("plugin").toString() == QLatin1String("kept"));
		TEST_ASSERT_M(DocSliceTestHelpers::withoutWriter(writeProject(project)) == DocSliceTestHelpers::withoutWriter(bytes), writeProject(project).toStdString());

		Project changed = project;
		changed.scope.traces.erase(changed.scope.traces.begin() + 1, changed.scope.traces.end());
		changed.scope.window = ProjectScope::defaultWindow;
		const QByteArray written = writeProject(changed);
		TEST_ASSERT(!written.contains("\"window\""));
		Project reread;
		TEST_ASSERT(readProject(written, reread, error));
		TEST_ASSERT(reread.scope == changed.scope);
		TEST_ASSERT(reread.scope != project.scope);
	}

	// Without the key the Scope is the default (no lanes, 10 s) and writing adds no "scope"; an emptied Scope (no
	// lanes, default window, no unknown keys) writes none either: older files load and save unchanged.
	TEST_FUNCTION(absentWritesNothing)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SavedScopeTestHelpers;

		const QByteArray bytes = contentOf(DocSliceTestHelpers::fixturePath());
		TEST_ASSERT(!bytes.isEmpty() && !bytes.contains("\"scope\""));
		Project project;
		Diagnostic error;
		TEST_ASSERT(readProject(bytes, project, error));
		TEST_ASSERT(project.scope.isDefault());
		TEST_ASSERT(!writeProject(project).contains("\"scope\""));

		Project golden;
		TEST_ASSERT(readProject(contentOf(goldenPath()), golden, error));
		golden.scope = ProjectScope();
		TEST_ASSERT(!writeProject(golden).contains("\"scope\""));
	}

	// file.invalid for a signal without instance or name, a command without device, a potential without pin, a
	// negative window, a window that is no number; file.unsupported for an unknown kind (as every unknown choice).
	TEST_FUNCTION(invalidRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SavedScopeTestHelpers;

		const QByteArray golden = contentOf(goldenPath());
		TEST_ASSERT(!withScope(golden, "{}").isEmpty());
		TEST_COMPARE(refusal(withScope(golden, "{}")), QString("read"));
		TEST_COMPARE(refusal(withScope(golden, "{ \"traces\": [], \"window\": 0 }")), QString("read"));
		const char* bad[] = {
			"{ \"traces\": [ { \"name\": \"output\" } ] }",
			"{ \"traces\": [ { \"instance\": 12 } ] }",
			"{ \"traces\": [ { \"kind\": \"command\", \"name\": \"actuated\" } ] }",
			"{ \"traces\": [ { \"kind\": \"potential\", \"instance\": 12 } ] }",
			"{ \"window\": -1 }",
			"{ \"window\": \"all\" }",
			"[]",
		};
		for (const char* scope : bad)
			TEST_ASSERT_M(refusal(withScope(golden, scope)).startsWith(QLatin1String("file.invalid")), (QString::fromLatin1(scope) + " -> " + refusal(withScope(golden, scope))).toStdString());
		TEST_COMPARE(refusal(withScope(golden, "{ \"traces\": [ { \"kind\": \"voltage\", \"instance\": 12, \"name\": \"output\" } ] }")),
					 QString("file.unsupported /scope/traces/0/kind"));
	}

	// A measurement lane (I-043: kind "measure", the quantity `name` of `instance`, e.g. M1.p) writes, reads back equal
	// and keeps its place among the other lanes; without instance or name it is refused.
	TEST_FUNCTION(measureRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SavedScopeTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(readProject(contentOf(goldenPath()), project, error));
		ScopeTrace measure;
		measure.kind = ScopeTrace::Kind::Measure;
		measure.instance = 12;
		measure.name = QStringLiteral("p");
		measure.path = { 5, 7 };
		project.scope.traces.insert(project.scope.traces.begin() + 1, measure);
		const QByteArray written = writeProject(project);
		TEST_ASSERT_M(written.contains("\"kind\": \"measure\""), written.toStdString());
		Project reread;
		TEST_ASSERT_M(readProject(written, reread, error), (error.code + QLatin1Char(' ') + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(reread.scope == project.scope);
		TEST_COMPARE(reread.scope.traces.size(), std::size_t(5));
		if (reread.scope.traces.size() == 5)
		{
			const ScopeTrace& read = reread.scope.traces[1];
			TEST_ASSERT(read.kind == ScopeTrace::Kind::Measure && read.instance == 12 && read.name == QLatin1String("p") && read.path == std::vector<Id>({ 5, 7 }));
		}
		TEST_ASSERT(writeProject(reread) == written);

		const QByteArray golden = contentOf(goldenPath());
		TEST_COMPARE(refusal(withScope(golden, "{ \"traces\": [ { \"kind\": \"measure\", \"instance\": 12, \"name\": \"p\" } ] }")), QString("read"));
		for (const char* scope : { "{ \"traces\": [ { \"kind\": \"measure\", \"name\": \"p\" } ] }", "{ \"traces\": [ { \"kind\": \"measure\", \"instance\": 12 } ] }" })
			TEST_ASSERT_M(refusal(withScope(golden, scope)).startsWith(QLatin1String("file.invalid")), refusal(withScope(golden, scope)).toStdString());
	}

	// I-059 (M6): a Scope lane on a logic pin names the net value (kind Potential, like an electrical potential). Stored
	// as the Scope panel stores a lane (ScopePanel::storeSaved: the ids of the lane's reference), file.save writes it as a
	// "potential" trace; file.open in another session restores the same lanes, which name the same pins and have a logic
	// value and a recorded trace while simulating.
	TEST_FUNCTION(logicPinRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("logic-scope.csim"));
		const QStringList notations{ QStringLiteral("K1.OUT"), QStringLiteral("P1.IN") };
		ProjectScope scope;
		{
			ProjectSession session;
			TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", ":/examples/logic-gates.csim" } }).ok);
			const Project& project = session.context().project;
			for (const QString& notation : notations)
			{
				const SignalLookup lookup = signalFromText(project, project.root, notation);
				TEST_ASSERT_M(lookup.ok() && lookup.ref.kind == SignalRef::Kind::Potential, notation.toStdString());
				ScopeTrace trace;
				trace.path = lookup.ref.path;
				trace.kind = ScopeTrace::Kind::Potential;
				trace.device = lookup.ref.device;
				trace.instance = lookup.ref.instance;
				trace.pin = lookup.ref.pin;
				trace.name = lookup.ref.name;
				scope.traces.push_back(trace);
			}
			scope.window = 30.0;
			session.setScope(scope);
			TEST_ASSERT(!session.isClean());
			TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", path } }).ok);
			TEST_ASSERT(session.run(QStringLiteral("file.close")).ok);
		}
		const QByteArray written = SavedScopeTestHelpers::contentOf(path);
		TEST_COMPARE(int(written.count("\"kind\": \"potential\"")), 2);

		ProjectSession reopened;
		TEST_ASSERT(reopened.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		const Project& project = reopened.context().project;
		TEST_ASSERT(project.scope == scope);
		TEST_COMPARE(project.scope.traces.size(), std::size_t(2));
		if (project.scope.traces.size() != 2)
			return;
		TEST_ASSERT(reopened.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(reopened.run(QStringLiteral("sim.advance"), { { "seconds", 0.05 } }).ok);
		for (std::size_t k = 0; k < project.scope.traces.size(); ++k)
		{
			const ScopeTrace& trace = project.scope.traces[k];
			TEST_ASSERT(trace.kind == ScopeTrace::Kind::Potential);
			SignalRef ref;
			ref.kind = SignalRef::Kind::Potential;
			ref.path = trace.path;
			ref.device = trace.device;
			ref.instance = trace.instance;
			ref.pin = trace.pin;
			ref.name = trace.name;
			TEST_COMPARE(signalToText(project, project.root, ref), notations[int(k)]);
			// The restored lane has a value and a recorded trace (a logic net is recorded from the start, T-197).
			const CommandResult value = reopened.run(QStringLiteral("query.signal"), { { "signal", notations[int(k)] } });
			TEST_ASSERT_M(value.ok && value.data.isValid(), notations[int(k)].toStdString());
			const CommandResult points = reopened.run(QStringLiteral("query.trace"), { { "signal", notations[int(k)] } });
			TEST_ASSERT_M(points.ok && !points.data.toList().isEmpty(), notations[int(k)].toStdString());
		}
		TEST_ASSERT(reopened.run(QStringLiteral("sim.stop")).ok);
	}

	// T-229 (D-071): a lane's alias writes as the trace's "alias" (only when set), reads back equal and is part of the
	// lane's equality, not of its signal (sameSignal); without aliases the golden file keeps its bytes. An alias that is
	// no text is refused with file.invalid.
	TEST_FUNCTION(aliasRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SavedScopeTestHelpers;

		const QByteArray golden = contentOf(goldenPath());
		Project project;
		Diagnostic error;
		TEST_ASSERT(readProject(golden, project, error));
		TEST_ASSERT(!golden.contains("\"alias\""));
		TEST_ASSERT(project.scope.traces.size() == 4);
		if (project.scope.traces.size() != 4)
			return;
		Project named = project;
		named.scope.traces[0].alias = QStringLiteral("Netzschütz \"Q1\", main");
		named.scope.traces[3].alias = QStringLiteral("I motor");
		TEST_ASSERT(!(named.scope == project.scope));
		TEST_ASSERT(named.scope.traces[0].sameSignal(project.scope.traces[0]) && !named.scope.traces[0].sameSignal(project.scope.traces[1]));
		const QByteArray written = writeProject(named);
		TEST_COMPARE(int(written.count("\"alias\"")), 2);
		Project reread;
		TEST_ASSERT_M(readProject(written, reread, error), (error.code + QLatin1Char(' ') + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(reread.scope == named.scope);
		TEST_COMPARE(reread.scope.traces[0].alias, QString("Netzschütz \"Q1\", main"));
		TEST_ASSERT(reread.scope.traces[1].alias.isEmpty());
		TEST_ASSERT(writeProject(reread) == written);
		// Cleared again: the file's bytes as before.
		reread.scope.traces[0].alias.clear();
		reread.scope.traces[3].alias.clear();
		TEST_ASSERT(DocSliceTestHelpers::withoutWriter(writeProject(reread)) == DocSliceTestHelpers::withoutWriter(golden));
		TEST_ASSERT(refusal(withScope(golden, "{ \"traces\": [ { \"instance\": 12, \"name\": \"output\", \"alias\": 5 } ] }")).startsWith(QLatin1String("file.invalid")));
	}
};

TEST_INSTANTIATE(TST_savedScope);

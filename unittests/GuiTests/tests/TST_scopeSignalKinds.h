// @file TST_scopeSignalKinds.h
// @brief The Scope shows logic and boolean signals only (T-231, D-071). The reproduction on stardelta-doc (230/400 V
// AC): scope.add refuses the motor's terminal potential M1.U1, its pin current, its power and its analog signals
// (current, speed) with scope.unsupportedSignal (which has a message text) and takes M1.mode; the operate tool's menu
// on M1 offers on, mode and warning but not current or speed; the Properties rows of M1's terminals and its Power group
// are no Scope source, its `on` row is. A project saved with an analog lane (stardelta-doc with
// M1.current, as 0.6.0 saved it) opens with that lane hidden, one info row in the Messages panel and the document clean; the lane stays
// in the project after a lane change and a save, and scope.clear removes it.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_propertiesPanel.h"
#include "tests/TST_scopeUi.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QTableWidget>
#include <QTemporaryDir>

class TST_scopeSignalKinds : public UnitTest::Test
{
	TEST_CLASS(TST_scopeSignalKinds)
public:
	TST_scopeSignalKinds()
		: Test("TST_scopeSignalKinds")
	{
		ADD_TEST(TST_scopeSignalKinds::analogSignalsRefused);
		ADD_TEST(TST_scopeSignalKinds::savedAnalogLaneHidden);
	}

private:
	TEST_FUNCTION(analogSignalsRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScopeUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/stardelta-doc.csim")));
		ScopePanel& scope = window.scopePanel();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("scope.clear")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(MessagesPanel::hasMessage(QStringLiteral("scope.unsupportedSignal")));

		// scope.add: the analog ones are refused with the code, naming the signal.
		for (const char* refused : { "M1.U1", "M1.U1.i", "M1.p", "M1.current", "M1.speed" })
		{
			const CommandResult result = session.run(QStringLiteral("scope.add"), { { "signal", QString::fromLatin1(refused) } });
			TEST_ASSERT_M(!result.ok && firstCode(result) == QLatin1String("scope.unsupportedSignal"), refused);
			TEST_ASSERT_M(!result.diagnostics.empty() && result.diagnostics.front().arguments.value(0) == QLatin1String(refused), refused);
		}
		TEST_ASSERT(scope.signalNames().isEmpty());
		TEST_ASSERT(session.run(QStringLiteral("scope.add"), { { "signal", "M1.mode" } }).ok);
		TEST_COMPARE(scope.signalNames(), QStringList{ "M1.mode" });
		// A name that names nothing keeps its notation error.
		TEST_COMPARE(firstCode(session.run(QStringLiteral("scope.add"), { { "signal", "M1.nothing" } })), QString("notation.unknownName"));

		// The operate tool's menu on M1: its boolean and choice signals, not the analog ones.
		const Project& project = session.context().project;
		const Definition* root = project.definition(project.root);
		const SignalRef motorRef = signalFromText(project, project.root, QStringLiteral("M1.mode")).ref;
		const Instance* motor = root ? root->instance(motorRef.instance) : nullptr;
		const Sheet* sheet = root ? root->sheetOf(motorRef.instance) : nullptr;
		TEST_ASSERT(motor && sheet);
		if (!motor || !sheet)
			return;
		SheetView* view = window.showLocation(project.root, sheet->id());
		TEST_ASSERT(view != nullptr);
		if (!view)
			return;
		view->fit();
		QApplication::processEvents();
		OperateTool* tool = dynamic_cast<OperateTool*>(&view->tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		QMenu* menu = tool->contextMenu(*view, view->toViewport(instanceBounds(project, *motor).center()));
		TEST_ASSERT(menu != nullptr);
		TEST_ASSERT(actionNamed(menu, QStringLiteral("operate.menu.scope.on")) != nullptr);
		TEST_ASSERT(actionNamed(menu, QStringLiteral("operate.menu.scope.mode")) != nullptr);
		TEST_ASSERT(actionNamed(menu, QStringLiteral("operate.menu.scope.warning")) != nullptr);
		TEST_ASSERT(actionNamed(menu, QStringLiteral("operate.menu.scope.current")) == nullptr);
		TEST_ASSERT(actionNamed(menu, QStringLiteral("operate.menu.scope.speed")) == nullptr);
		delete menu;

		// The Properties live rows of M1: `on` is a Scope source; its terminals (potentials) and the Power group are not.
		TEST_ASSERT(session.run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok);
		QLabel* on = PropertiesPanelTestHelpers::selectAndFind<QLabel>(window, motor->id(), QStringLiteral("properties.live.on"));
		TEST_ASSERT(on != nullptr);
		QMenu* onMenu = on ? ScopePanel::signalMenu(on) : nullptr;
		TEST_ASSERT(onMenu != nullptr);
		delete onMenu;
		int pins = 0;
		for (QLabel* label : window.findChildren<QLabel*>())
		{
			const QString name = label->objectName();
			if (!name.startsWith(QLatin1String("properties.live.pin.")) && !name.startsWith(QLatin1String("properties.live.power.")))
				continue;
			++pins;
			QMenu* rowMenu = ScopePanel::signalMenu(label);
			TEST_ASSERT_M(rowMenu == nullptr, name.toStdString());
			delete rowMenu;
		}
		TEST_ASSERT(pins >= 3 + 4);	// U1, V1, W1 (and more on six terminals), P, Q, S, cos phi
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();
	}

	TEST_FUNCTION(savedAnalogLaneHidden)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		// stardelta-doc as 0.6.0 saved it: its seven lanes and M1.current (instance 29).
		const QString copy = dir.filePath(QStringLiteral("old.csim"));
		QFile example(QStringLiteral(":/examples/stardelta-doc.csim"));
		TEST_ASSERT(example.open(QIODevice::ReadOnly));
		QJsonObject document = QJsonDocument::fromJson(example.readAll()).object();
		QJsonObject saved = document.value(QStringLiteral("scope")).toObject();
		QJsonArray traces = saved.value(QStringLiteral("traces")).toArray();
		TEST_COMPARE(int(traces.size()), 7);
		traces.insert(6, QJsonObject{ { QStringLiteral("instance"), 29 }, { QStringLiteral("name"), QStringLiteral("current") } });
		saved.insert(QStringLiteral("traces"), traces);
		document.insert(QStringLiteral("scope"), saved);
		QFile old(copy);
		TEST_ASSERT(old.open(QIODevice::WriteOnly) && old.write(QJsonDocument(document).toJson()) > 0);
		old.close();

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(copy));
		QApplication::processEvents();
		ScopePanel& scope = window.scopePanel();
		const QStringList shown = { "S1.closed", "Q1.output", "Q2.output", "Q3.output", "K1.output", "M1.mode", "Q0.tripped" };
		TEST_COMPARE(scope.signalNames(), shown);
		TEST_COMPARE(scope.hiddenSignals(), QStringList{ "M1.current" });
		TEST_ASSERT(session.isClean());
		const auto savedNames = [&session]() {
			QStringList names;
			for (const ScopeTrace& trace : session.context().project.scope.traces)
				names.append(trace.name);
			return names;
		};
		TEST_ASSERT(savedNames().contains(QStringLiteral("current")));

		// One info row in the Messages panel names it.
		QTableWidget* rows = UnitTest::Gui::find<QTableWidget>("messages.table");
		TEST_ASSERT(rows != nullptr);
		int listed = 0;
		for (int row = 0; rows && row < rows->rowCount(); ++row)
			if (rows->item(row, 0)->data(Qt::UserRole).toString() == QLatin1String("scope.unsupportedSignal"))
				++listed;
		TEST_COMPARE(listed, 1);
		TEST_ASSERT(window.messages().count(Diagnostic::Severity::Info) >= 1);
		const std::optional<Diagnostic> notice = scope.hiddenNotice();
		TEST_ASSERT(notice && notice->severity == Diagnostic::Severity::Info && notice->arguments.value(0) == QLatin1String("M1.current"));
		TEST_ASSERT(notice && MessagesPanel::messageText(*notice).contains(QStringLiteral("M1.current")));

		// A lane change keeps it in the project (after the shown lanes), a save writes it, opening again hides it again.
		TEST_ASSERT(session.run(QStringLiteral("scope.add"), { { "signal", "P4.on" } }).ok);
		TEST_COMPARE(savedNames().size(), 9);
		TEST_COMPARE(savedNames().last(), QString("current"));
		const QString path = dir.filePath(QStringLiteral("saved.csim"));
		TEST_ASSERT(session.run(QStringLiteral("file.saveAs"), { { "path", path } }).ok);
		TEST_ASSERT(window.openProject(path));
		QApplication::processEvents();
		TEST_COMPARE(scope.signalNames(), QStringList(shown) << QStringLiteral("P4.on"));
		TEST_COMPARE(scope.hiddenSignals(), QStringList{ "M1.current" });

		// scope.clear removes the hidden lane too.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("scope.clear")).ok);
		TEST_ASSERT(scope.hiddenSignals().isEmpty() && !scope.hiddenNotice());
		TEST_ASSERT(session.context().project.scope.traces.empty());

		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", path } }).ok);	// clean: no prompt on the next open

		// A project without analog lanes: no notice.
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/stardelta-doc.csim")));
		QApplication::processEvents();
		TEST_ASSERT(scope.hiddenSignals().isEmpty());
		TEST_COMPARE(window.messages().count(Diagnostic::Severity::Info), 0);
	}
};

TEST_INSTANTIATE(TST_scopeSignalKinds);

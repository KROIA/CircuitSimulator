// @file TestsPanel.h
// @brief The Tests panel (T-206; D-065 Q9/Q10/Q11): the project's embedded scenario tests and opened .test.js files,
// run privately on a worker thread with progress, their results with a jump to the part, Run Visibly (a replay in the
// user's simulation) and Add Test from Recording.
#pragma once

#include "commands/ProjectSession.h"
#include "commands/ScenarioRunner.h"
#include <QStringList>
#include <QTemporaryDir>
#include <QWidget>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QThread;
class QTreeWidget;
class QTreeWidgetItem;

namespace CircuitSimulator
{
	// The list ("tests.list") holds the embedded tests of the project (ProjectTest, by name; refreshed after every
	// command) and the .test.js files opened here (addFile; "name (file)", kept until removed). Run ("tests.run") runs
	// the selected ones, Run All ("tests.runAll", also test.runAll in the ribbon) every entry: each test is a
	// ScenarioRunner run (commands/TestCommands.h testInput: a copy of the project, test mode, files group off) on a
	// worker thread, one after the other, so the user's document, simulation and undo stack stay as they were and the
	// window stays responsive. Stop ("tests.stop") ends the batch after the running test. The progress bar
	// ("tests.progress") counts the finished tests, the status line ("tests.status") says what runs and the sum.
	// The results tree ("tests.results"; columns Test, Result, Points, Detail) has one row per test (passed, FAILED, or
	// error with the script error line) and below it one row per test result (TestResult::description, pass or FAIL,
	// points, the value found). Activating a result row (double-click, Enter; jumpToResult) goes to the part its signal
	// names (the jumper: MessagesPanel::jumpTo); the failures also go to Messages (the reporter).
	// Run Visibly ("tests.runVisibly", one selected test, Q11) runs it privately with a recording (ScenarioInput::
	// recordingPath), adds the test's point expectations with a boolean expected value (Expect results) to that
	// stimulus file and hands it to the replayer (SimulationControls::replay): the user watches the run in their own
	// simulation, the expectations are checked at their times as replay results in Messages.
	// Add from Recording ("tests.addRecording", simulation mode) saves the current simulation's stimuli as a test script
	// (sim.saveRecording format script) and embeds it (test.add) under a name the user gives; Open ("tests.open") adds
	// a .test.js file, Remove ("tests.remove") removes the selected embedded test (test.remove) or file entry. test.add
	// and test.remove are no undo steps, so the panel marks the document modified.
	class CIRCUIT_SIMULATOR_API TestsPanel : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr int kKindRole = Qt::UserRole;			// list entries: 0 embedded, 1 file
		static constexpr int kFileRole = Qt::UserRole + 1;		// list entries: the file's path
		static constexpr int kTestRole = Qt::UserRole + 2;		// result rows: index of the test in results()
		static constexpr int kResultRole = Qt::UserRole + 3;	// result rows: index of the TestResult, -1 for a test row

		using Jumper = std::function<bool(const Diagnostic& diagnostic)>;
		using Reporter = std::function<void(const CommandResult& failures)>;
		using Replayer = std::function<CommandResult(const QString& path)>;

		explicit TestsPanel(ProjectSession& session, QWidget* parent = nullptr);
		~TestsPanel() override;

		void setJumper(Jumper jumper) { m_jumper = std::move(jumper); }
		void setReporter(Reporter reporter) { m_reporter = std::move(reporter); }
		void setReplayer(Replayer replayer) { m_replayer = std::move(replayer); }

		// Re-reads the embedded tests (keeps the opened files).
		void refresh();
		// Adds a .test.js file (or resource) to the list; false when it cannot be read.
		bool addFile(const QString& path);
		// Entries of the list: an embedded test's name, a file's path.
		QStringList entries() const;
		int testCount() const;

		// Runs the entry (embedded name or file path); false when busy or there is none.
		bool run(const QString& entry);
		// Runs the selected entries; every entry when none is selected.
		bool runSelected();
		bool runAll();
		// Runs the entry privately with a recording, then replays that in the user's simulation (see above).
		bool runVisibly(const QString& entry);
		// Ends the batch after the running test.
		void stop();
		bool isBusy() const { return m_thread != nullptr; }

		// Embeds the current simulation's recording as test `name`; false (status line, Messages) when it fails.
		bool addFromRecording(const QString& name);
		// Removes the entry: test.remove for an embedded test, from the list for a file.
		bool remove(const QString& entry);

		// The results of the last batch, in run order.
		const std::vector<ScenarioResult>& results() const { return m_results; }
		QTreeWidget* resultTree() const { return m_tree; }
		// Goes to the part of a result row; false for a test row or a result without a location.
		bool jumpToResult(QTreeWidgetItem* item);

	signals:
		void busyChanged(bool busy);
		// The batch ended (all run or stopped); for Run Visibly after the replay started.
		void finished();

	private:
		struct Job
		{
			ScenarioInput input;
			QString entry;
		};
		bool start(std::vector<Job> jobs, bool visibly);
		bool makeJob(const QString& entry, Job& job);
		void addResult(int index, const ScenarioResult& result);
		void onWorkerDone();
		void replayVisibly();
		void updateButtons();
		void showStatus(const QString& text, bool error = false);
		void addRecordingDialog();
		void openDialog();
		QStringList selectedEntries() const;

		ProjectSession& m_session;
		Jumper m_jumper;
		Reporter m_reporter;
		Replayer m_replayer;
		QListWidget* m_list = nullptr;
		QPushButton* m_run = nullptr;
		QPushButton* m_runAll = nullptr;
		QPushButton* m_stop = nullptr;
		QPushButton* m_runVisibly = nullptr;
		QPushButton* m_addRecording = nullptr;
		QPushButton* m_open = nullptr;
		QPushButton* m_remove = nullptr;
		QProgressBar* m_progress = nullptr;
		QLabel* m_status = nullptr;
		QTreeWidget* m_tree = nullptr;
		QStringList m_files;					// the opened .test.js files, in order
		QStringList m_embedded;					// the embedded tests' names as listed
		std::vector<ScenarioResult> m_results;
		QStringList m_jobNames;					// the running batch's entries
		QThread* m_thread = nullptr;
		std::atomic_bool m_cancel{ false };
		bool m_visibly = false;					// the running batch is a Run Visibly
		QString m_recording;					// its stimulus file
		std::unique_ptr<QTemporaryDir> m_temp;
	};
}

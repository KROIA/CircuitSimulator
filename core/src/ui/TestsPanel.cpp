// @file TestsPanel.cpp
// @brief TestsPanel: the test list, private runs on a worker thread, the results tree, Run Visibly and Add from Recording.
#include "ui/TestsPanel.h"
#include "../commands/TestCommands.h"
#include "ui/AppTheme.h"
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSplitter>
#include <QThread>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	namespace
	{
		enum Column
		{
			TestColumn,
			ResultColumn,
			PointsColumn,
			DetailColumn
		};

		QString pointsText(double points, double maxPoints)
		{
			return QStringLiteral("%1 / %2").arg(QString::number(points, 'g', 4), QString::number(maxPoints, 'g', 4));
		}

		bool readText(const QString& path, QString& text)
		{
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly))
				return false;
			text = QString::fromUtf8(file.readAll());
			return true;
		}
	}

	TestsPanel::TestsPanel(ProjectSession& session, QWidget* parent)
		: QWidget(parent)
		, m_session(session)
	{
		setObjectName(QStringLiteral("tests.panel"));
		auto* layout = new QVBoxLayout(this);
		layout->setContentsMargins(2, 2, 2, 2);

		auto* bar = new QHBoxLayout();
		auto button = [this, bar](const QString& text, const QString& name, const QString& tip) {
			auto* b = new QPushButton(text, this);
			b->setObjectName(name);
			b->setToolTip(tip);
			b->setAutoDefault(false);
			bar->addWidget(b);
			return b;
		};
		m_run = button(tr("Run"), QStringLiteral("tests.run"), tr("Runs the selected tests privately: your document and simulation stay as they are."));
		m_runAll = button(tr("Run All"), QStringLiteral("tests.runAll"), tr("Runs every test in the list privately."));
		m_stop = button(tr("Stop"), QStringLiteral("tests.stop"), tr("Stops after the running test."));
		m_runVisibly = button(tr("Run Visibly"), QStringLiteral("tests.runVisibly"),
							  tr("Runs the selected test and replays it in your simulation, so you can watch it."));
		bar->addStretch();
		m_addRecording = button(tr("Add from Recording..."), QStringLiteral("tests.addRecording"),
								tr("Embeds the stimuli of the running simulation as a new test."));
		m_open = button(tr("Open..."), QStringLiteral("tests.open"), tr("Adds a test script file (.test.js) to the list."));
		m_remove = button(tr("Remove"), QStringLiteral("tests.remove"), tr("Removes the selected embedded test from the project, or the file from the list."));
		layout->addLayout(bar);

		auto* split = new QSplitter(Qt::Horizontal, this);
		m_list = new QListWidget(split);
		m_list->setObjectName(QStringLiteral("tests.list"));
		m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
		auto* right = new QWidget(split);
		auto* rightLayout = new QVBoxLayout(right);
		rightLayout->setContentsMargins(0, 0, 0, 0);
		auto* statusRow = new QHBoxLayout();
		m_progress = new QProgressBar(right);
		m_progress->setObjectName(QStringLiteral("tests.progress"));
		m_progress->setRange(0, 1);
		m_progress->setValue(0);
		m_progress->setMaximumWidth(200);
		m_status = new QLabel(right);
		m_status->setObjectName(QStringLiteral("tests.status"));
		statusRow->addWidget(m_progress);
		statusRow->addWidget(m_status, 1);
		rightLayout->addLayout(statusRow);
		m_tree = new QTreeWidget(right);
		m_tree->setObjectName(QStringLiteral("tests.results"));
		m_tree->setHeaderLabels({ tr("Test"), tr("Result"), tr("Points"), tr("Detail") });
		m_tree->header()->setSectionResizeMode(TestColumn, QHeaderView::Stretch);
		m_tree->setToolTip(tr("Double click a result to go to its part."));
		rightLayout->addWidget(m_tree, 1);
		split->addWidget(m_list);
		split->addWidget(right);
		split->setStretchFactor(0, 1);
		split->setStretchFactor(1, 3);
		layout->addWidget(split, 1);

		connect(m_run, &QPushButton::clicked, this, &TestsPanel::runSelected);
		connect(m_runAll, &QPushButton::clicked, this, &TestsPanel::runAll);
		connect(m_stop, &QPushButton::clicked, this, &TestsPanel::stop);
		connect(m_runVisibly, &QPushButton::clicked, this, [this]() {
			const QStringList selected = selectedEntries();
			if (selected.size() == 1)
				runVisibly(selected.front());
		});
		connect(m_addRecording, &QPushButton::clicked, this, &TestsPanel::addRecordingDialog);
		connect(m_open, &QPushButton::clicked, this, &TestsPanel::openDialog);
		connect(m_remove, &QPushButton::clicked, this, [this]() {
			for (const QString& entry : selectedEntries())
				remove(entry);
		});
		connect(m_list, &QListWidget::itemSelectionChanged, this, &TestsPanel::updateButtons);
		connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
			run(item->data(kKindRole).toInt() == 1 ? item->data(kFileRole).toString() : item->text());
		});
		connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { jumpToResult(item); });
		connect(&m_session, &ProjectSession::commandFinished, this, [this]() {
			refresh();
			updateButtons();
		});
		connect(&m_session, &ProjectSession::modeChanged, this, &TestsPanel::updateButtons);
		refresh();
		showStatus(QString());
	}

	TestsPanel::~TestsPanel()
	{
		m_cancel = true;
		if (m_thread)
		{
			m_thread->wait();
			delete m_thread;
		}
	}

	void TestsPanel::refresh()
	{
		QStringList names;
		for (const ProjectTest& test : m_session.context().project.tests)
			names.append(test.name);
		if (names == m_embedded && m_list->count() == names.size() + m_files.size())
			return;
		m_embedded = names;
		const QStringList selected = selectedEntries();
		m_list->clear();
		for (const QString& name : m_embedded)
		{
			auto* item = new QListWidgetItem(name, m_list);
			item->setData(kKindRole, 0);
			item->setToolTip(tr("Embedded in the project"));
		}
		for (const QString& path : m_files)
		{
			auto* item = new QListWidgetItem(tr("%1 (file)").arg(QFileInfo(path).fileName()), m_list);
			item->setData(kKindRole, 1);
			item->setData(kFileRole, path);
			item->setToolTip(QDir::toNativeSeparators(path));
		}
		for (int row = 0; row < m_list->count(); ++row)
		{
			QListWidgetItem* item = m_list->item(row);
			const QString entry = item->data(kKindRole).toInt() == 1 ? item->data(kFileRole).toString() : item->text();
			item->setSelected(selected.contains(entry));
		}
		updateButtons();
	}

	bool TestsPanel::addFile(const QString& path)
	{
		QString text;
		if (!readText(path, text))
		{
			showStatus(tr("Cannot read %1.").arg(QDir::toNativeSeparators(path)), true);
			return false;
		}
		if (!m_files.contains(path))
			m_files.append(path);
		m_embedded.clear();		// rebuilds the list
		refresh();
		return true;
	}

	QStringList TestsPanel::entries() const
	{
		QStringList result = m_embedded;
		result.append(m_files);
		return result;
	}

	int TestsPanel::testCount() const
	{
		return int(m_embedded.size() + m_files.size());
	}

	QStringList TestsPanel::selectedEntries() const
	{
		QStringList result;
		for (int row = 0; row < m_list->count(); ++row)
		{
			const QListWidgetItem* item = m_list->item(row);
			if (item->isSelected())
				result.append(item->data(kKindRole).toInt() == 1 ? item->data(kFileRole).toString() : item->text());
		}
		return result;
	}

	bool TestsPanel::makeJob(const QString& entry, Job& job)
	{
		job.entry = entry;
		if (m_files.contains(entry))
		{
			QString code;
			if (!readText(entry, code))
			{
				showStatus(tr("Cannot read %1.").arg(QDir::toNativeSeparators(entry)), true);
				return false;
			}
			job.input = testInput(m_session.context(), QFileInfo(entry).fileName(), code);
			return true;
		}
		const ProjectTest* test = m_session.context().project.test(entry);
		if (!test)
			return false;
		job.input = testInput(m_session.context(), test->name, test->code);
		return true;
	}

	bool TestsPanel::run(const QString& entry)
	{
		Job job;
		if (isBusy() || !makeJob(entry, job))
			return false;
		std::vector<Job> jobs;
		jobs.push_back(std::move(job));
		return start(std::move(jobs), false);
	}

	bool TestsPanel::runSelected()
	{
		const QStringList selected = selectedEntries();
		if (selected.isEmpty())
			return runAll();
		if (isBusy())
			return false;
		std::vector<Job> jobs;
		for (const QString& entry : selected)
		{
			Job job;
			if (makeJob(entry, job))
				jobs.push_back(std::move(job));
		}
		return start(std::move(jobs), false);
	}

	bool TestsPanel::runAll()
	{
		if (isBusy())
			return false;
		std::vector<Job> jobs;
		for (const QString& entry : entries())
		{
			Job job;
			if (makeJob(entry, job))
				jobs.push_back(std::move(job));
		}
		return start(std::move(jobs), false);
	}

	bool TestsPanel::runVisibly(const QString& entry)
	{
		Job job;
		if (isBusy() || !makeJob(entry, job))
			return false;
		m_temp = std::make_unique<QTemporaryDir>();
		if (!m_temp->isValid())
		{
			showStatus(tr("Cannot create a temporary folder for the recording."), true);
			return false;
		}
		m_recording = m_temp->filePath(QStringLiteral("visible.stim.json"));
		job.input.recordingPath = m_recording;
		std::vector<Job> jobs;
		jobs.push_back(std::move(job));
		return start(std::move(jobs), true);
	}

	void TestsPanel::stop()
	{
		if (isBusy())
		{
			m_cancel = true;
			showStatus(tr("Stopping after the running test..."));
		}
	}

	bool TestsPanel::start(std::vector<Job> jobs, bool visibly)
	{
		if (jobs.empty())
		{
			showStatus(tr("No test to run."), true);
			return false;
		}
		m_visibly = visibly;
		m_cancel = false;
		m_results.clear();
		m_tree->clear();
		m_jobNames.clear();
		std::vector<ScenarioInput> inputs;
		for (Job& job : jobs)
		{
			m_jobNames.append(job.input.name);
			inputs.push_back(std::move(job.input));
		}
		m_progress->setRange(0, int(inputs.size()));
		m_progress->setValue(0);
		showStatus(tr("Running %1 (1 of %2)...").arg(m_jobNames.front()).arg(inputs.size()));

		// The runs block their caller (ScenarioRunner::run), so they go one after the other on a worker; each result
		// comes back to this thread as a queued call. The destructor sets m_cancel and waits for the worker.
		m_thread = QThread::create([this, inputs = std::move(inputs)]() {
			for (std::size_t i = 0; i < inputs.size() && !m_cancel; ++i)
			{
				ScenarioResult result = ScenarioRunner::run(inputs[i]);
				QMetaObject::invokeMethod(this, [this, index = int(i), result = std::move(result)]() { addResult(index, result); }, Qt::QueuedConnection);
			}
		});
		m_thread->setObjectName(QStringLiteral("TestsPanel worker"));
		connect(m_thread, &QThread::finished, this, &TestsPanel::onWorkerDone, Qt::QueuedConnection);
		m_thread->start();
		updateButtons();
		emit busyChanged(true);
		return true;
	}

	void TestsPanel::addResult(int index, const ScenarioResult& result)
	{
		const int testIndex = int(m_results.size());
		m_results.push_back(result);
		m_progress->setValue(index + 1);
		if (index + 1 < m_jobNames.size() && !m_cancel)
			showStatus(tr("Running %1 (%2 of %3)...").arg(m_jobNames.at(index + 1)).arg(index + 2).arg(m_jobNames.size()));

		auto* top = new QTreeWidgetItem(m_tree);
		top->setText(TestColumn, result.testName.isEmpty() ? m_jobNames.value(index) : result.testName);
		top->setData(TestColumn, kTestRole, testIndex);
		top->setData(TestColumn, kResultRole, -1);
		const bool passed = result.passed();
		top->setText(ResultColumn, !result.ok ? tr("error") : passed ? tr("passed") : tr("FAILED"));
		top->setForeground(ResultColumn, passed ? palette().color(QPalette::Text) : messageColour(MessageTone::Error));
		top->setText(PointsColumn, pointsText(result.points(), result.maxPoints()));
		top->setText(DetailColumn, tr("%1 s simulated").arg(QString::number(result.simulatedTime, 'f', 3)));
		for (int i = 0; i < int(result.tests.size()); ++i)
		{
			const TestResult& entry = result.tests[std::size_t(i)];
			auto* item = new QTreeWidgetItem(top);
			item->setText(TestColumn, entry.description());
			item->setText(ResultColumn, entry.pass ? tr("pass") : tr("FAIL"));
			if (!entry.pass)
				item->setForeground(ResultColumn, messageColour(MessageTone::Error));
			item->setText(PointsColumn, pointsText(entry.points, entry.maxPoints));
			item->setText(DetailColumn, entry.pass ? QString() : entry.failure().trimmed());
			item->setData(TestColumn, kTestRole, testIndex);
			item->setData(TestColumn, kResultRole, i);
			if (!entry.locations.empty())
				item->setToolTip(TestColumn, tr("Double click to go to the part."));
		}
		if (!result.ok)
		{
			auto* item = new QTreeWidgetItem(top);
			item->setText(TestColumn, result.errorLine());
			item->setText(ResultColumn, tr("error"));
			item->setForeground(ResultColumn, messageColour(MessageTone::Error));
			item->setData(TestColumn, kTestRole, testIndex);
			item->setData(TestColumn, kResultRole, -1);
		}
		top->setExpanded(!passed);
		if (!passed && m_reporter)
		{
			CommandResult failures;
			failures.ok = false;
			failures.diagnostics = result.diagnostics();
			if (!failures.diagnostics.empty())
				m_reporter(failures);
		}
	}

	void TestsPanel::onWorkerDone()
	{
		if (!m_thread)
			return;
		m_thread->wait();
		m_thread->deleteLater();
		m_thread = nullptr;
		int passed = 0;
		double points = 0;
		double maxPoints = 0;
		for (const ScenarioResult& result : m_results)
		{
			passed += result.passed() ? 1 : 0;
			points += result.points();
			maxPoints += result.maxPoints();
		}
		const int failed = int(m_results.size()) - passed;
		QString text = tr("%1 passed, %2 failed (%3 points)").arg(passed).arg(failed).arg(pointsText(points, maxPoints));
		if (int(m_results.size()) < m_jobNames.size())
			text += tr("; stopped, %1 not run").arg(m_jobNames.size() - int(m_results.size()));
		showStatus(text, failed > 0);
		m_tree->resizeColumnToContents(ResultColumn);
		m_tree->resizeColumnToContents(PointsColumn);
		if (m_visibly && !m_results.empty())
			replayVisibly();
		m_visibly = false;
		updateButtons();
		emit busyChanged(false);
		emit finished();
	}

	void TestsPanel::replayVisibly()
	{
		// The private run's recording plus the point expectations that can be checked in a replay (a boolean value;
		// the tolerance of a number is not in the result) as one stimulus file.
		QFile file(m_recording);
		if (!file.open(QIODevice::ReadOnly))
		{
			showStatus(tr("The test applied no stimuli to replay."), true);
			return;
		}
		QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
		file.close();
		QJsonArray expectations = root.value(QStringLiteral("expectations")).toArray();
		for (const TestResult& entry : m_results.front().tests)
		{
			if (entry.kind != TestResult::Kind::Expect || (entry.expected != QLatin1String("true") && entry.expected != QLatin1String("false")))
				continue;
			expectations.append(QJsonObject{ { QStringLiteral("time"), entry.time }, { QStringLiteral("signal"), entry.signal },
											 { QStringLiteral("value"), entry.expected == QLatin1String("true") } });
		}
		root.insert(QStringLiteral("expectations"), expectations);
		QSaveFile out(m_recording);
		if (!out.open(QIODevice::WriteOnly) || out.write(QJsonDocument(root).toJson()) < 0 || !out.commit())
		{
			showStatus(tr("Cannot write the recording."), true);
			return;
		}
		if (!m_replayer)
			return;
		const CommandResult replayed = m_replayer(m_recording);
		if (!replayed.ok)
		{
			showStatus(tr("The replay could not start."), true);
			if (m_reporter)
				m_reporter(replayed);
			return;
		}
		showStatus(tr("Replaying %1 in your simulation: the results appear in Messages.").arg(m_jobNames.value(0)));
	}

	bool TestsPanel::jumpToResult(QTreeWidgetItem* item)
	{
		if (!item || !m_jumper)
			return false;
		const int test = item->data(TestColumn, kTestRole).toInt();
		const int index = item->data(TestColumn, kResultRole).toInt();
		if (test < 0 || test >= int(m_results.size()) || index < 0 || index >= int(m_results[std::size_t(test)].tests.size()))
			return false;
		const TestResult& result = m_results[std::size_t(test)].tests[std::size_t(index)];
		if (result.locations.empty())
			return false;
		Diagnostic diagnostic = result.diagnostic();
		diagnostic.locations = result.locations;	// a passed result has them too
		return m_jumper(diagnostic);
	}

	bool TestsPanel::addFromRecording(const QString& name)
	{
		const QString trimmed = name.trimmed();
		QTemporaryDir dir;
		if (trimmed.isEmpty() || !dir.isValid())
			return false;
		const QString path = dir.filePath(QStringLiteral("recording.test.js"));
		const CommandResult saved = m_session.run(QStringLiteral("sim.saveRecording"), { { QStringLiteral("path"), path }, { QStringLiteral("format"), QStringLiteral("script") } });
		QString code;
		if (!saved.ok || !readText(path, code))
		{
			showStatus(tr("The recording could not be saved as a test."), true);
			if (m_reporter && !saved.ok)
				m_reporter(saved);
			return false;
		}
		const CommandResult added = m_session.run(QStringLiteral("test.add"), { { QStringLiteral("name"), trimmed }, { QStringLiteral("code"), code } });
		if (!added.ok)
		{
			showStatus(tr("The test could not be added."), true);
			if (m_reporter)
				m_reporter(added);
			return false;
		}
		m_session.markModified();	// test.add is no undo step
		refresh();
		showStatus(tr("Added test %1.").arg(added.data.toString()));
		return true;
	}

	bool TestsPanel::remove(const QString& entry)
	{
		if (m_files.removeAll(entry) > 0)
		{
			m_embedded.clear();
			refresh();
			return true;
		}
		const CommandResult removed = m_session.run(QStringLiteral("test.remove"), { { QStringLiteral("name"), entry } });
		if (!removed.ok)
			return false;
		m_session.markModified();	// test.remove is no undo step
		refresh();
		return true;
	}

	void TestsPanel::addRecordingDialog()
	{
		bool ok = false;
		const QString name = QInputDialog::getText(this, tr("Add Test from Recording"), tr("Test name:"), QLineEdit::Normal,
												   tr("Recording %1").arg(m_embedded.size() + 1), &ok);
		if (ok && !name.trimmed().isEmpty())
			addFromRecording(name);
	}

	void TestsPanel::openDialog()
	{
		const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Open Test Script"), QString(),
																tr("Test scripts (*.test.js *.js);;All files (*)"));
		for (const QString& path : paths)
			addFile(path);
	}

	void TestsPanel::updateButtons()
	{
		const bool busy = isBusy();
		const int selected = int(selectedEntries().size());
		m_run->setEnabled(!busy && testCount() > 0);
		m_runAll->setEnabled(!busy && testCount() > 0);
		m_stop->setEnabled(busy);
		m_runVisibly->setEnabled(!busy && selected == 1);
		m_addRecording->setEnabled(m_session.context().simulating());
		m_remove->setEnabled(!busy && selected > 0);
	}

	void TestsPanel::showStatus(const QString& text, bool error)
	{
		m_status->setText(text);
		setMessageStyle(m_status, error ? std::optional<MessageTone>(MessageTone::Error) : std::nullopt);
	}
}

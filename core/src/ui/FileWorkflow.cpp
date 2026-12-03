// @file FileWorkflow.cpp
// @brief FileWorkflow: save prompt, lock file, untitled examples, recent files, the window title, autosave,
// recovery and the older-format questions (T-101).
#include "ui/FileWorkflow.h"
#include "file/AppFolders.h"
#include "file/Autosave.h"
#include "file/ProjectFile.h"
#include "file/ProjectLock.h"
#include "ui/ActionHub.h"
#include "ui/AppSettingsStore.h"
#include "ui/Translations.h"
#include <QAction>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTimer>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kMessageTimeout = 15000;	// ms a message stays in the status bar
		constexpr int kMsPerMinute = 60 * 1000;
		constexpr qint64 kMaxExampleNameRead = 16 * 1024 * 1024;	// larger example files are listed by their file name

		bool isResource(const QString& path)
		{
			return path.startsWith(QLatin1Char(':'));
		}

		QString absolute(const QString& path)
		{
			return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
		}

		bool sameFile(const QString& a, const QString& b)
		{
			return absolute(a).compare(absolute(b), Qt::CaseInsensitive) == 0;
		}

		// The text of a localized name (an object language -> text, or a plain string) in the interface language, else
		// English, else any.
		QString localizedName(const QJsonValue& name)
		{
			if (name.isString())
				return name.toString().trimmed();
			const QJsonObject texts = name.toObject();
			for (const QString& language : { uiLanguage(), QStringLiteral("en") })
				if (!texts.value(language).toString().trimmed().isEmpty())
					return texts.value(language).toString().trimmed();
			for (const QJsonValue& text : texts)
				if (!text.toString().trimmed().isEmpty())
					return text.toString().trimmed();
			return QString();
		}

		// The menu text of an example file (T-146): its root block's name, else the project's title, else the base name.
		QString exampleName(const QFileInfo& file)
		{
			QFile in(file.absoluteFilePath());
			if (file.size() <= kMaxExampleNameRead && in.open(QIODevice::ReadOnly))
			{
				const QJsonObject project = QJsonDocument::fromJson(in.readAll()).object();
				const QString root = project.value(QStringLiteral("root")).toString();
				for (const QJsonValue& definition : project.value(QStringLiteral("definitions")).toArray())
					if (!root.isEmpty() && definition.toObject().value(QStringLiteral("id")).toString() == root)
					{
						const QString name = localizedName(definition.toObject().value(QStringLiteral("name")));
						if (!name.isEmpty())
							return name;
						break;
					}
				const QString title = project.value(QStringLiteral("properties")).toObject().value(QStringLiteral("title")).toString().trimmed();
				if (!title.isEmpty())
					return title;
			}
			return file.completeBaseName();
		}

		// To the log file of the app (Logger; its file receiver is set up by the app).
		void log(const QString& text, bool warning)
		{
#if LOGGER_LIBRARY_AVAILABLE == 1
			if (warning)
				Logger::logWarning(text.toStdString());
			else
				Logger::logInfo(text.toStdString());
#else
			CS_UNUSED(text);
			CS_UNUSED(warning);
#endif
		}
	}

	FileWorkflow::FileWorkflow(QMainWindow& window, ProjectSession& session, ActionHub& hub)
		: QObject(&window)
		, m_window(window)
		, m_session(session)
		, m_hub(hub)
		, m_lock(std::make_unique<ProjectLock>())
	{
		const auto projectOpen = [this]() { return !m_session.context().project.root.isNull(); };
		m_hub.setHandler(QStringLiteral("file.new"), [this](bool) { newProject(); });
		m_hub.setHandler(QStringLiteral("file.open"), [this](bool) { openWithDialog(); });
		m_hub.setHandler(QStringLiteral("file.save"), [this](bool) { save(); });
		m_hub.setHandler(QStringLiteral("file.saveAs"), [this](bool) { saveAs(); });
		m_hub.setHandler(QStringLiteral("file.close"), [this](bool) { close(); });
		m_hub.setEnabledCondition(QStringLiteral("file.save"), projectOpen);
		m_hub.setEnabledCondition(QStringLiteral("file.saveAs"), projectOpen);

		// Recent files are not a command: the action only carries the menu.
		m_recentMenu = new QMenu(&m_window);
		m_recentMenu->setObjectName("menu.file.openRecent");
		connect(m_recentMenu, &QMenu::aboutToShow, this, &FileWorkflow::fillRecentMenu);
		m_recentAction = new QAction(ActionHub::iconFor(QStringLiteral(":/icons/commands/file.openRecent.svg")), tr("Recent"), this);
		m_recentAction->setObjectName("file.openRecent");
		m_recentAction->setToolTip(tr("Open a recently used project"));
		m_recentAction->setMenu(m_recentMenu);
		fillRecentMenu();

		// Open Example (T-146) is not a command either: the menu lists the examples each time it is about to show.
		m_exampleMenu = new QMenu(&m_window);
		m_exampleMenu->setObjectName("menu.file.openExample");
		m_exampleMenu->setToolTipsVisible(true);
		connect(m_exampleMenu, &QMenu::aboutToShow, this, &FileWorkflow::fillExampleMenu);
		m_exampleAction = new QAction(ActionHub::iconFor(QStringLiteral(":/icons/commands/file.example.svg")), tr("Open Example"), this);
		m_exampleAction->setObjectName("file.openExample");
		m_exampleAction->setToolTip(tr("Open an example project as an untitled copy"));
		m_exampleAction->setMenu(m_exampleMenu);
		fillExampleMenu();

		connect(&m_session, &ProjectSession::cleanChanged, this, &FileWorkflow::updateTitle);
		connect(&m_session, &ProjectSession::documentChanged, this, &FileWorkflow::updateTitle);
		connect(&m_session, &ProjectSession::commandFinished, this, [this]() {
			updateTitle();
			m_recentAction->setEnabled(m_session.isEnabled(QStringLiteral("file.open")));
			m_exampleAction->setEnabled(m_session.isEnabled(QStringLiteral("file.open")));
		});
		m_window.installEventFilter(this);
		updateTitle();

		m_autosaveTimer = new QTimer(this);
		connect(m_autosaveTimer, &QTimer::timeout, this, [this]() { autosaveNow(); });
		AppSettingsStore& settings = AppSettingsStore::instance();
		setAutosaveMinutes(settings.autosaveMinutes());
		connect(&settings, &AppSettingsStore::autosaveMinutesChanged, this, &FileWorkflow::setAutosaveMinutes);
		connect(&m_session, &ProjectSession::cleanChanged, this, [this](bool clean) {
			if (clean)
				discardAutosave();
		});
	}

	FileWorkflow::~FileWorkflow() = default;	// the lock goes with it

	void FileWorkflow::setSettingsDirectory(const QString& directory)
	{
		AppSettingsStore::setDirectory(directory);
	}

	QString FileWorkflow::settingsDirectory()
	{
		return AppSettingsStore::directory();
	}

	bool FileWorkflow::newProject()
	{
		if (!maySave())
			return false;
		return replace(QStringLiteral("file.new"), {}, nullptr, false);
	}

	bool FileWorkflow::open(const QString& path)
	{
		if (path.isEmpty() || !maySave())
			return false;
		// A resource (an example) opens as an untitled copy: nothing to lock.
		if (isResource(path))
			return replace(QStringLiteral("file.open"), { { "path", path }, { "untitled", true } }, nullptr, false);

		const QString file = absolute(path);
		std::unique_ptr<ProjectLock> lock;
		bool readOnly = false;
		if (!lockFor(file, lock, readOnly))
			return false;
		// T-101 (04 section 4): an older format asks before anything is opened or written.
		QVariantMap arguments{ { "path", file } };
		bool migrate = false;
		if (const int older = olderFormatOf(file))
		{
			switch (askOlderFormatOpen(file, older, !readOnly))
			{
			case OlderFormatChoice::Migrate:
				migrate = true;
				arguments.insert(QStringLiteral("older"), QStringLiteral("migrateAndSave"));
				break;
			case OlderFormatChoice::LoadOnly:
				arguments.insert(QStringLiteral("older"), QStringLiteral("loadOnly"));
				break;
			default:
				if (lock && !m_lock)
					m_lock = std::move(lock);	// the current lock was handed in (the same file again)
				return false;
			}
		}
		CommandResult result;
		if (!replace(QStringLiteral("file.open"), arguments, std::move(lock), readOnly, &result))
			return false;
		addRecent(file);
		if (migrate)
		{
			if (m_session.context().olderFormat != 0)	// the save failed: open as only loaded
				showError(tr("%1 is open, but it could not be saved in the new file format.").arg(QDir::toNativeSeparators(file)), QStringLiteral("file.open"), result);
			else
				status(tr("Saved %1 in the new file format; the old file is kept as %2.").arg(QFileInfo(file).fileName(), QFileInfo(file).fileName() + QStringLiteral(".bak")));
		}
		return true;
	}

	int FileWorkflow::olderFormatOf(const QString& file)
	{
		QFile in(file);
		if (!in.open(QIODevice::ReadOnly))
			return 0;
		const QJsonDocument document = QJsonDocument::fromJson(in.readAll());
		if (!document.isObject())
			return 0;
		const int version = document.object().value(QStringLiteral("formatVersion")).toInt(0);
		return version >= 1 && version < kFormatVersion ? version : 0;
	}

	FileWorkflow::OlderFormatChoice FileWorkflow::askOlderFormatOpen(const QString& file, int version, bool canMigrate)
	{
		QMessageBox box(QMessageBox::Question, tr("Circuit Simulator"),
						tr("%1 has the older file format %2.").arg(QDir::toNativeSeparators(file)).arg(version), QMessageBox::NoButton, &m_window);
		box.setObjectName("dialog.olderFormat");
		box.setInformativeText(canMigrate ? tr("Migrate and save converts it to the current file format %1 now and keeps the old file as a backup (.bak). "
											   "Only load opens it without changing the file; saving over it asks again.")
												.arg(kFormatVersion)
										  : tr("The file is open elsewhere, so it can only be loaded. Your changes can then only be saved to another file."));
		QPushButton* migrate = box.addButton(tr("Migrate and Save"), QMessageBox::AcceptRole);
		migrate->setObjectName("dialog.olderFormat.migrate");
		migrate->setEnabled(canMigrate);
		QPushButton* loadOnly = box.addButton(tr("Only Load"), QMessageBox::AcceptRole);
		loadOnly->setObjectName("dialog.olderFormat.loadOnly");
		QPushButton* cancel = box.addButton(QMessageBox::Cancel);
		cancel->setObjectName("dialog.olderFormat.cancel");
		box.setDefaultButton(canMigrate ? migrate : loadOnly);
		box.setEscapeButton(cancel);
		box.exec();
		if (box.clickedButton() == migrate && canMigrate)
			return OlderFormatChoice::Migrate;
		if (box.clickedButton() == loadOnly)
			return OlderFormatChoice::LoadOnly;
		return OlderFormatChoice::Cancel;
	}

	FileWorkflow::OlderFormatChoice FileWorkflow::askOlderFormatSave(QWidget* parent, const QString& file, int version)
	{
		QMessageBox box(QMessageBox::Question, tr("Circuit Simulator"),
						tr("%1 has the older file format %2. Save it in the new file format?").arg(QDir::toNativeSeparators(file)).arg(version),
						QMessageBox::NoButton, parent);
		box.setObjectName("dialog.olderFormatSave");
		box.setInformativeText(tr("The file is replaced by the current file format %1 and the old one is kept as a backup (.bak). "
								  "Older versions of Circuit Simulator cannot open it then.")
								   .arg(kFormatVersion));
		QPushButton* saveNew = box.addButton(tr("Save in New Format"), QMessageBox::AcceptRole);
		saveNew->setObjectName("dialog.olderFormatSave.saveNew");
		QPushButton* saveAs = box.addButton(tr("Save As..."), QMessageBox::ActionRole);
		saveAs->setObjectName("dialog.olderFormatSave.saveAs");
		QPushButton* cancel = box.addButton(QMessageBox::Cancel);
		cancel->setObjectName("dialog.olderFormatSave.cancel");
		box.setDefaultButton(saveNew);
		box.setEscapeButton(cancel);
		box.exec();
		if (box.clickedButton() == saveNew)
			return OlderFormatChoice::SaveNew;
		if (box.clickedButton() == saveAs)
			return OlderFormatChoice::SaveAs;
		return OlderFormatChoice::Cancel;
	}

	bool FileWorkflow::restore(const AutosaveEntry& entry)
	{
		if (entry.file.isEmpty() || !maySave())
			return false;
		const QString original = entry.originalPath.isEmpty() ? QString() : absolute(entry.originalPath);
		std::unique_ptr<ProjectLock> lock;
		bool readOnly = false;
		if (!original.isEmpty() && !lockFor(original, lock, readOnly))
			return false;
		QVariantMap arguments{ { "path", entry.file } };
		if (original.isEmpty())
			arguments.insert(QStringLiteral("untitled"), true);
		else
			arguments.insert(QStringLiteral("file"), original);
		if (!replace(QStringLiteral("file.open"), arguments, std::move(lock), readOnly))
			return false;
		m_session.markModified();
		if (!original.isEmpty())
			addRecent(original);
		autosaveNow();	// the autosave is this window's now
		log(QStringLiteral("Restored %1 from the autosave %2").arg(original.isEmpty() ? documentName() : original, entry.file), false);
		status(tr("Restored %1 from its autosave. Save it to keep the changes.").arg(documentName()));
		return true;
	}

	bool FileWorkflow::autosaveNow()
	{
		const CommandContext& context = m_session.context();
		if (context.project.root.isNull() || m_session.isClean())
			return false;
		if (m_autosaved != context.project.id)
			discardAutosave();	// another project's
		Diagnostic problem;
		if (!Autosave::write(context.project, context.path, documentName(), problem))
		{
			status(tr("Autosave failed: %1").arg(diagnosticLine(problem)));
			log(QStringLiteral("Autosave failed: ") + diagnosticLine(problem), true);
			return false;
		}
		m_autosaved = context.project.id;
		return true;
	}

	QString FileWorkflow::autosaveFile() const
	{
		return m_autosaved.isNull() ? QString() : Autosave::projectFile(m_autosaved);
	}

	int FileWorkflow::autosaveInterval() const
	{
		return m_autosaveTimer->isActive() ? m_autosaveTimer->interval() : 0;
	}

	void FileWorkflow::setAutosaveMinutes(int minutes)
	{
		if (minutes <= 0)
			m_autosaveTimer->stop();
		else
			m_autosaveTimer->start(minutes * kMsPerMinute);
	}

	void FileWorkflow::discardAutosave()
	{
		Autosave::remove(m_autosaved);
		m_autosaved = QUuid();
	}

	bool FileWorkflow::lockFor(const QString& file, std::unique_ptr<ProjectLock>& lock, bool& readOnly)
	{
		readOnly = false;
		if (m_lock->isLocked() && sameFile(m_lock->file(), file))
		{
			lock = std::move(m_lock);	// opened again: the lock stays
			return true;
		}
		lock = std::make_unique<ProjectLock>();
		switch (lock->acquire(file))
		{
		case ProjectLock::Status::Acquired:
			break;
		case ProjectLock::Status::Held:
			if (!offerReadOnly(file, *lock))
				return false;
			readOnly = true;
			lock.reset();
			break;
		case ProjectLock::Status::Failed:
			lock.reset();	// a write-protected folder: open it unlocked; a save there fails and says so
			break;
		}
		return true;
	}

	bool FileWorkflow::openWithDialog()
	{
		const QString path = m_pathPrompt ? m_pathPrompt(false, startDirectory())
										  : QFileDialog::getOpenFileName(&m_window, tr("Open Project"), startDirectory(),
																		 tr("Circuit projects (*.csim);;All files (*)"));
		return !path.isEmpty() && open(path);
	}

	bool FileWorkflow::openExample(const QString& path)
	{
		if (path.isEmpty() || !maySave())
			return false;
		return replace(QStringLiteral("file.open"), { { "path", isResource(path) ? path : absolute(path) }, { "untitled", true } }, nullptr, false);
	}

	std::vector<FileWorkflow::Example> FileWorkflow::builtInExamples()
	{
		return {
			{ QStringLiteral(":/examples/latch.csim"), tr("Latch"), tr("Open the example: self-holding circuit with a delayed lamp") },
			{ QStringLiteral(":/examples/stardelta.csim"), tr("Star-delta"), tr("Open the example: star-delta starter") },
			{ QStringLiteral(":/examples/stardelta-doc.csim"), tr("Star-delta (documentation)"),
			  tr("Open the example: star-delta starter as a documentation project with power, control and lamp sheets, cross-references and a BOM") },
			{ QStringLiteral(":/examples/nested.csim"), tr("Nested blocks"), tr("Open the example: two delayed lights from one nested block with different delays") },
			{ QStringLiteral(":/examples/protection.csim"), tr("Protective devices"),
			  tr("Open the example: fuse, circuit breaker, residual current device and overload relay with an overload and a short-circuit trip") },
			{ QStringLiteral(":/examples/measurement.csim"), tr("AC measurement"),
			  tr("Open the example: resistor, inductor, capacitor and motor measured with a multimeter, voltmeter, ammeter and wattmeter") },
			{ QStringLiteral(":/examples/timing.csim"), tr("Timer relays"), tr("Open the example: on-delay and off-delay timer relays with a lamp and a horn") },
			{ QStringLiteral(":/examples/logic-contactor.csim"), tr("Logic-controlled contactor"),
			  tr("Open the example: a motor contactor controlled by logic (digital inputs and outputs, an RS flip-flop and an on-delay timer) with its test") },
			{ QStringLiteral(":/examples/logic-gates.csim"), tr("Logic gates"),
			  tr("Open the example: two logic switches drive every gate kind (AND, OR, NAND, NOR, XOR, NOT) with indicators, a truth-table board with its test") },
			{ QStringLiteral(":/examples/logic-counter.csim"), tr("Counter"),
			  tr("Open the example: a position switch counts pulses through a digital input into an up counter (CTU, preset 5) that lights a lamp, with a reset button and its test") },
			{ QStringLiteral(":/examples/logic-stardelta.csim"), tr("Star-delta with logic timers"),
			  tr("Open the example: the star-delta starter controlled by logic (an RS flip-flop and an on-delay timer instead of a timer relay) with its test") },
			{ QStringLiteral(":/examples/logic-traffic.csim"), tr("Traffic light"),
			  tr("Open the example: a traffic light from a clock, on-delay and pulse timers and indicators, with its test") },
		};
	}

	std::vector<FileWorkflow::Example> FileWorkflow::examples(const QString& folder)
	{
		std::vector<Example> found;
		if (!folder.isEmpty())
			for (const QFileInfo& file : QDir(folder).entryInfoList({ QStringLiteral("*.csim") }, QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase))
				found.push_back({ file.absoluteFilePath(), exampleName(file), QDir::toNativeSeparators(file.absoluteFilePath()) });
		return found.empty() ? builtInExamples() : found;
	}

	bool FileWorkflow::save()
	{
		const CommandContext& context = m_session.context();
		if (context.project.root.isNull())
			return false;
		// Untitled (new, an example) or read-only: ask for a file.
		if (context.path.isEmpty() || m_readOnly)
			return saveAs();
		// T-101: the file has an older format (opened with Only load).
		QVariantMap arguments;
		if (context.olderFormat != 0)
			switch (askOlderFormatSave(&m_window, context.path, context.olderFormat))
			{
			case OlderFormatChoice::SaveNew:
				arguments.insert(QStringLiteral("confirmOlder"), true);
				break;
			case OlderFormatChoice::SaveAs:
				return saveAs();
			default:
				return false;
			}
		const CommandResult result = m_session.run(QStringLiteral("file.save"), arguments);
		if (!result.ok)
		{
			showError(tr("Could not save %1.").arg(QDir::toNativeSeparators(context.path)), QStringLiteral("file.save"), result);
			return false;
		}
		status(tr("Saved %1.").arg(QDir::toNativeSeparators(context.path)));
		return true;
	}

	bool FileWorkflow::saveAs()
	{
		if (m_session.context().project.root.isNull())
			return false;
		const QString path = m_pathPrompt ? m_pathPrompt(true, startDirectory())
										  : QFileDialog::getSaveFileName(&m_window, tr("Save Project As"), startDirectory(), tr("Circuit projects (*.csim)"));
		return !path.isEmpty() && saveAs(path);
	}

	bool FileWorkflow::saveAs(const QString& path)
	{
		if (path.isEmpty() || m_session.context().project.root.isNull())
			return false;
		const QString file = absolute(path);
		// T-101: Save As onto the project's own file of an older format asks like Save.
		QVariantMap arguments{ { "path", file } };
		const CommandContext& context = m_session.context();
		if (context.olderFormat != 0 && !m_readOnly && sameFile(file, context.path))
			switch (askOlderFormatSave(&m_window, file, context.olderFormat))
			{
			case OlderFormatChoice::SaveNew:
				arguments.insert(QStringLiteral("confirmOlder"), true);
				break;
			case OlderFormatChoice::SaveAs:
				return saveAs();
			default:
				return false;
			}
		auto lock = std::make_unique<ProjectLock>();
		if (m_lock->isLocked() && sameFile(m_lock->file(), file))
			lock = std::move(m_lock);
		else if (lock->acquire(file) == ProjectLock::Status::Held)
		{
			const LockOwner& holder = lock->holder();
			QMessageBox box(QMessageBox::Warning, tr("Circuit Simulator"),
							tr("%1 is open on %2 by %3, so it cannot be overwritten.")
								.arg(QDir::toNativeSeparators(file), holder.host.isEmpty() ? tr("another computer") : holder.host,
									 holder.user.isEmpty() ? tr("another user") : holder.user),
							QMessageBox::Ok, &m_window);
			box.setObjectName("fileWorkflow.error");
			box.exec();
			return false;
		}
		const CommandResult result = m_session.run(QStringLiteral("file.saveAs"), arguments);
		if (!result.ok)
		{
			if (!m_lock)
				m_lock = std::move(lock);	// it was the current one
			showError(tr("Could not save %1.").arg(QDir::toNativeSeparators(file)), QStringLiteral("file.saveAs"), result);
			return false;
		}
		m_lock = lock->isLocked() ? std::move(lock) : std::make_unique<ProjectLock>();	// the old lock goes
		m_readOnly = false;
		addRecent(file);
		updateTitle();
		status(tr("Saved %1.").arg(QDir::toNativeSeparators(file)));
		return true;
	}

	bool FileWorkflow::close()
	{
		if (!maySave())
			return false;
		return replace(QStringLiteral("file.close"), {}, nullptr, false);
	}

	bool FileWorkflow::maySave()
	{
		if (m_session.context().project.root.isNull())
			return true;
		if (m_editorPrompt && !m_editorPrompt())	// T-144: the open editors' unsaved changes first
			return false;
		if (m_session.isClean())
			return true;
		QMessageBox box(QMessageBox::Warning, tr("Circuit Simulator"), tr("Save the changes to %1?").arg(documentName()),
						QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, &m_window);
		box.setObjectName("fileWorkflow.savePrompt");
		box.setInformativeText(tr("Your changes are lost if you do not save them."));
		box.setDefaultButton(QMessageBox::Save);
		switch (box.exec())
		{
		case QMessageBox::Save:
			return save();
		case QMessageBox::Discard:
			return true;
		default:
			return false;
		}
	}

	QString FileWorkflow::lockedFile() const
	{
		return m_lock ? m_lock->file() : QString();
	}

	QString FileWorkflow::projectFile() const
	{
		return m_session.context().project.root.isNull() ? QString() : m_session.context().path;
	}

	QStringList FileWorkflow::recentFiles() const
	{
		return AppSettingsStore::instance().recentFiles();
	}

	QString FileWorkflow::documentName() const
	{
		const CommandContext& context = m_session.context();
		const Definition* root = context.project.definition(context.project.root);
		if (!root)
			return QString();
		QString name;
		if (!context.path.isEmpty())
			name = QFileInfo(context.path).completeBaseName();
		else
			name = localized(root->name, uiLanguage());
		return name.isEmpty() ? tr("Untitled") : name;
	}

	QString FileWorkflow::title() const
	{
		QString name = documentName();
		if (name.isEmpty())
			return tr("Circuit Simulator");
		if (!m_session.isClean())
			name += QLatin1Char('*');
		if (m_readOnly)
			name = tr("%1 (read-only)").arg(name);
		return tr("%1 - Circuit Simulator").arg(name);
	}

	bool FileWorkflow::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == &m_window && event->type() == QEvent::Close)
		{
			if (!m_skipClosePrompt && !maySave())
			{
				event->ignore();
				return true;
			}
			m_skipClosePrompt = false;
			m_lock->release();
			discardAutosave();	// saved, discarded or clean
		}
		return QObject::eventFilter(watched, event);
	}

	bool FileWorkflow::replace(const QString& id, const QVariantMap& arguments, std::unique_ptr<ProjectLock> lock, bool readOnly,
							   CommandResult* resultOut)
	{
		const CommandResult result = m_session.run(id, arguments);
		if (resultOut)
			*resultOut = result;
		if (!result.ok)
		{
			if (lock && !m_lock)
				m_lock = std::move(lock);	// the current lock was handed in (the same file again)
			const QString path = arguments.value(QStringLiteral("path")).toString();
			showError(path.isEmpty() ? tr("The command %1 failed.").arg(id) : tr("Could not open %1.").arg(QDir::toNativeSeparators(path)), id, result);
			return false;
		}
		m_lock = lock ? std::move(lock) : std::make_unique<ProjectLock>();	// the old lock goes
		m_readOnly = readOnly;
		discardAutosave();	// the old project's: it was saved, discarded or clean
		updateTitle();
		emit projectReplaced();
		const QString path = arguments.value(QStringLiteral("path")).toString();
		if (!path.isEmpty())
			status(readOnly ? tr("Opened %1 read-only.").arg(QFileInfo(path).fileName())
							: tr("Opened %1. Press Space or Start to simulate.").arg(QFileInfo(path).fileName()));
		return true;
	}

	bool FileWorkflow::offerReadOnly(const QString& path, const ProjectLock& lock)
	{
		const LockOwner& holder = lock.holder();
		QMessageBox box(QMessageBox::Question, tr("Circuit Simulator"),
						tr("%1 is already open on %2 by %3.")
							.arg(QDir::toNativeSeparators(path), holder.host.isEmpty() ? tr("another computer") : holder.host,
								 holder.user.isEmpty() ? tr("another user") : holder.user),
						QMessageBox::NoButton, &m_window);
		box.setObjectName("fileWorkflow.readOnlyPrompt");
		box.setInformativeText(tr("Open it read-only? Your changes can then only be saved to another file."));
		QPushButton* readOnly = box.addButton(tr("Open Read-Only"), QMessageBox::AcceptRole);
		readOnly->setObjectName("fileWorkflow.readOnlyPrompt.open");
		box.addButton(QMessageBox::Cancel);
		box.setDefaultButton(readOnly);
		box.exec();
		return box.clickedButton() == readOnly;
	}

	void FileWorkflow::showError(const QString& what, const QString& command, const CommandResult& result)
	{
		emit failed(what, command, result);
		QStringList lines;
		for (const Diagnostic& diagnostic : result.diagnostics)
			lines.append(diagnosticLine(diagnostic));
		QMessageBox box(QMessageBox::Warning, tr("Circuit Simulator"), what, QMessageBox::Ok, &m_window);
		box.setObjectName("fileWorkflow.error");
		box.setInformativeText(lines.join(QLatin1Char('\n')));
		box.exec();
	}

	void FileWorkflow::addRecent(const QString& path)
	{
		QStringList files = AppSettingsStore::instance().recentFiles();
		files.erase(std::remove_if(files.begin(), files.end(), [&path](const QString& file) { return sameFile(file, path); }), files.end());
		files.prepend(QDir::toNativeSeparators(path));
		AppSettingsStore::instance().setRecentFiles(files.mid(0, kRecentCount));
		fillRecentMenu();
	}

	void FileWorkflow::fillRecentMenu()
	{
		// Not clear(): an entry being triggered rebuilds the menu, and it must not delete itself during its signal.
		for (QAction* old : m_recentMenu->actions())
		{
			m_recentMenu->removeAction(old);
			old->deleteLater();
		}
		const QStringList files = AppSettingsStore::instance().recentFiles();
		for (int i = 0; i < files.size(); ++i)
		{
			const QString file = files.at(i);
			// "&1" .. "&9", then "1&0": the digit is the accelerator.
			const QString number = i < 9 ? QStringLiteral("&%1").arg(i + 1) : QStringLiteral("1&0");
			QAction* action = m_recentMenu->addAction(QStringLiteral("%1  %2").arg(number, QString(file).replace(QLatin1Char('&'), QStringLiteral("&&"))));
			action->setObjectName(QStringLiteral("file.recent.%1").arg(i));
			connect(action, &QAction::triggered, this, [this, file]() { open(file); });
		}
		if (files.isEmpty())
			m_recentMenu->addAction(tr("No recent files"))->setEnabled(false);
	}

	void FileWorkflow::fillExampleMenu()
	{
		// Not clear(): like the recent files, an entry being triggered must not delete itself during its signal.
		for (QAction* old : m_exampleMenu->actions())
		{
			m_exampleMenu->removeAction(old);
			old->deleteLater();
		}
		const std::vector<Example> list = examples(AppFolders::examplesDirectory());
		for (std::size_t i = 0; i < list.size(); ++i)
		{
			const Example& example = list[i];
			QAction* action = m_exampleMenu->addAction(QString(example.text).replace(QLatin1Char('&'), QStringLiteral("&&")));
			action->setObjectName(QStringLiteral("file.openExample.%1").arg(i));
			action->setData(example.path);
			action->setToolTip(example.toolTip);
			const QString path = example.path;
			connect(action, &QAction::triggered, this, [this, path]() { openExample(path); });
		}
	}

	QString FileWorkflow::startDirectory() const
	{
		const QString path = m_session.context().path;
		if (!path.isEmpty())
			return QFileInfo(path).absolutePath();
		const QStringList files = AppSettingsStore::instance().recentFiles();
		if (!files.isEmpty())
			return QFileInfo(files.front()).absolutePath();
		return AppFolders::userDataDirectory();
	}

	void FileWorkflow::updateTitle()
	{
		m_window.setWindowTitle(title());
	}

	void FileWorkflow::status(const QString& message)
	{
		m_window.statusBar()->showMessage(message, kMessageTimeout);
	}
}

// @file FileWorkflow.cpp
// @brief FileWorkflow: save prompt, lock file, untitled examples, recent files, the window title, autosave and
// recovery.
#include "ui/FileWorkflow.h"
#include "file/Autosave.h"
#include "file/ProjectLock.h"
#include "ui/ActionHub.h"
#include "ui/AppSettingsStore.h"
#include <QAction>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLocale>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kMessageTimeout = 15000;	// ms a message stays in the status bar
		constexpr int kMsPerMinute = 60 * 1000;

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

		connect(&m_session, &ProjectSession::cleanChanged, this, &FileWorkflow::updateTitle);
		connect(&m_session, &ProjectSession::documentChanged, this, &FileWorkflow::updateTitle);
		connect(&m_session, &ProjectSession::commandFinished, this, [this]() {
			updateTitle();
			m_recentAction->setEnabled(m_session.isEnabled(QStringLiteral("file.open")));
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
		if (!replace(QStringLiteral("file.open"), { { "path", file } }, std::move(lock), readOnly))
			return false;
		addRecent(file);
		return true;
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

	bool FileWorkflow::save()
	{
		const CommandContext& context = m_session.context();
		if (context.project.root.isNull())
			return false;
		// Untitled (new, an example) or read-only: ask for a file.
		if (context.path.isEmpty() || m_readOnly)
			return saveAs();
		const CommandResult result = m_session.run(QStringLiteral("file.save"));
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
		const CommandResult result = m_session.run(QStringLiteral("file.saveAs"), { { "path", file } });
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
		if (m_session.context().project.root.isNull() || m_session.isClean())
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
			name = localized(root->name, QLocale().name().section(QLatin1Char('_'), 0, 0));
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
			if (!maySave())
			{
				event->ignore();
				return true;
			}
			m_lock->release();
			discardAutosave();	// saved, discarded or clean
		}
		return QObject::eventFilter(watched, event);
	}

	bool FileWorkflow::replace(const QString& id, const QVariantMap& arguments, std::unique_ptr<ProjectLock> lock, bool readOnly)
	{
		const CommandResult result = m_session.run(id, arguments);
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

	QString FileWorkflow::startDirectory() const
	{
		const QString path = m_session.context().path;
		if (!path.isEmpty())
			return QFileInfo(path).absolutePath();
		const QStringList files = AppSettingsStore::instance().recentFiles();
		if (!files.isEmpty())
			return QFileInfo(files.front()).absolutePath();
		return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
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

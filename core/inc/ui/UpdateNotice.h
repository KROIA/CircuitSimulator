// @file UpdateNotice.h
// @brief The update check in the window (T-223, T-237): NetworkUpdateFetcher (Qt Network) and UpdateNotice, the update
// button in the ribbon's corner and what its click does (portable: the release page; installed: save, download, verify,
// run the installer, quit; the installer starts the app again).
#pragma once

#include "CircuitSimulator_base.h"
#include "file/UpdateChecker.h"
#include <QIcon>
#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <functional>
#include <vector>

class QMainWindow;
class QMenu;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressDialog;
class QTabWidget;
class QToolButton;

namespace CircuitSimulator
{
	class ChangelogDialog;
	class FileWorkflow;
	class UpdateChangelogLoader;

	// The real fetcher: QNetworkAccessManager over HTTPS (the TLS backend plugin tls/qschannelbackend.dll is deployed
	// next to the exe). Requests send a User-Agent (GitHub requires one) and follow redirects (the asset downloads go
	// to GitHub's file host). A JSON request times out after 30 s, a download after 60 s without data.
	class CIRCUIT_SIMULATOR_API NetworkUpdateFetcher : public QObject, public UpdateFetcher
	{
		Q_OBJECT
	public:
		explicit NetworkUpdateFetcher(QObject* parent = nullptr);
		~NetworkUpdateFetcher() override;

		void fetchJson(const QUrl& url, JsonDone done) override;
		void download(const QUrl& url, const QString& path, Progress progress, DownloadDone done) override;
		void cancel() override;

	private:
		void forget(QNetworkReply* reply);

		QNetworkAccessManager* m_network = nullptr;
		std::vector<QPointer<QNetworkReply>> m_replies;
	};

	// The update check of one window (T-223, Review 3 item 15; T-237). The checker (UpdateChecker) follows the settings
	// (AppSettingsStore: updateCheckEnabled, updateRepository, updateLastCheck; the last check is saved when it
	// changes, as information only). The app (main.cpp) calls checkAtStart() once after the window shows, at every
	// start; the window itself starts no check, so a test window never opens a connection.
	// Button (T-237): the icon button "updateButton" in the top right corner of the ribbon's tab widget (its corner
	// widget, right of the tabs), hidden until a check found a newer version, then shown highlighted: a green round
	// download icon (icon()) on a green tinted frame, the same in the light and the dark theme. Tooltip: "Version X
	// available (installed Y). Click for the options." While the installer downloads, the icon draws the progress as a
	// ring (icon(percent)) and the tooltip gives the percent. A check that finds no newer version hides it again; a
	// failed check changes nothing. A click (left or right, T-241) only opens the menu (see "Context menu" below); the
	// update starts from its entry "Download and install" (takeUpdate):
	// - portable (AppFolders::isPortable): opens the release page (UpdateRelease::htmlUrl) in the browser;
	// - installed: the save prompt of closing the window (FileWorkflow::maySave; Cancel stops here), then the
	//   download into downloadFolder() with the window-modal progress dialog "dialog.updateDownload" (its Cancel stops
	//   the download), the checksum check, then the installer starts with installerArguments() (detached) and the
	//   window closes without asking again (FileWorkflow::skipClosePrompt) and the app quits, so the installer's
	//   AppMutex check finds it gone. The argument /RELAUNCH makes the installer start the new CircuitSim when it is
	//   done (tools/installer/CircuitSimulator.iss, [Run]). A refused or failed download shows why in a message box
	//   "dialog.updateFailed".
	//   Reopen (T-238): just before the installer starts, the project's file (FileWorkflow::projectFile: the saved
	//   file, also when the prompt discarded its changes; empty while untitled) is written to the setting
	//   updateState/reopenProject (AppSettingsStore, saved at once); a launch that fails clears it again. Cancel, a
	//   refused or a failed download write nothing. The next start calls reopenAtStart() once.
	// A failed check shows nothing (one log line, UpdateChecker).
	// Context menu (T-239, T-241): a left-click (below the button, like a drop-down) or a right-click (at the mouse) on
	// the button opens a fresh createContextMenu() through showMenu(), so its states and texts are current: "What's new
	// in X..." ("update.whatsNew", showChangelog), "Download and install X" ("update.install", takeUpdate; disabled
	// while a download runs) and
	// "Open the release page" ("update.releasePage", the release's html_url). Every entry is disabled while no update is
	// known (the button is hidden then anyway). showChangelog() opens the non-modal ChangelogDialog "dialog.changelog"
	// (one at a time; a second call raises it): its data comes from UpdateChangelogLoader through the checker's fetcher,
	// loaded once per installed/newest pair and kept (a failed load is tried again at the next open). Its install button
	// closes it and calls takeUpdate. Offline or a failed fetch: no message box, the dialog says it could not load.
	class CIRCUIT_SIMULATOR_API UpdateNotice : public QObject
	{
		Q_OBJECT
	public:
		using Launcher = std::function<bool(const QString& program, const QStringList& arguments)>;
		using UrlOpener = std::function<bool(const QUrl& url)>;

		// `ribbonTabs`: the ribbon's tab widget; the button becomes its top right corner widget.
		UpdateNotice(QMainWindow& window, FileWorkflow& files, QTabWidget& ribbonTabs);
		~UpdateNotice() override;

		UpdateChecker& checker() { return *m_checker; }
		QToolButton* button() const { return m_button; }

		// The check at the app's start (when on; every start, T-237); asynchronous.
		void checkAtStart();
		// Settings' "Check now" (`repository` empty: the saved one).
		void checkNow(const QString& repository = QString());
		// "Download and install" (see above); nothing while no update is available.
		void takeUpdate();
		// T-241: opens a new menu of the button at `globalPosition` (the one shown before goes); the button's clicks
		// call it.
		QMenu* showMenu(const QPoint& globalPosition);
		// The menu last opened by showMenu (it stays until the next one; null before).
		QMenu* menu() const { return m_menu; }
		// T-239: the button's context menu (see above); the caller owns it.
		QMenu* createContextMenu(QWidget* parent);
		// T-239: opens (or raises) the "What's new" dialog; null while no update is known.
		ChangelogDialog* showChangelog();
		// T-239: opens the available release's page; false while no update is known.
		bool openReleasePage();
		UpdateChangelogLoader& changelog() { return *m_changelog; }
		// T-238, at the app's start (main.cpp, after the recovery offer): reads and always clears
		// updateState/reopenProject. Without a project on the command line (`commandLineProject` false) it opens the
		// recorded file through FileWorkflow::open (as Open does); a missing or unreadable file gives one log line and
		// no dialog. True when a file was opened.
		bool reopenAtStart(bool commandLineProject);

		// Tests: replace QProcess::startDetached and QDesktopServices::openUrl.
		void setLauncher(Launcher launcher) { m_launcher = std::move(launcher); }
		void setUrlOpener(UrlOpener opener) { m_urlOpener = std::move(opener); }

		// The installer's command line: a silent upgrade that closes the programs that use its files and starts the
		// app again when it is done (/RELAUNCH, T-237; the Setup's own switch, see CircuitSimulator.iss).
		static QStringList installerArguments()
		{
			return { QStringLiteral("/SILENT"), QStringLiteral("/CLOSEAPPLICATIONS"), QStringLiteral("/RELAUNCH") };
		}
		// <temp>/CircuitSimulator-update
		static QString downloadFolder();
		// The button's icon: a green disc with a white download arrow; with `percent` (0..100) a green ring that fills
		// with the download's progress around a green arrow.
		static QIcon icon(int percent = -1);

	private:
		void showAvailable(const QString& version);
		void showProgress(qint64 received, qint64 total);
		void resetButton();
		void closeProgress();
		void runInstaller(const QString& path);
		void showFailure(const QString& message);
		void fillChangelog();
		void openUrl(const QUrl& url);

		QMainWindow& m_window;
		FileWorkflow& m_files;
		UpdateChecker* m_checker = nullptr;
		QToolButton* m_button = nullptr;
		int m_shownPercent = -2;	// the percent the button shows while downloading; -1 while unknown
		QPointer<QProgressDialog> m_progress;
		UpdateChangelogLoader* m_changelog = nullptr;
		QPointer<ChangelogDialog> m_changelogDialog;
		QPointer<QMenu> m_menu;
		Launcher m_launcher;
		UrlOpener m_urlOpener;
	};
}

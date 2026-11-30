// @file UpdateNotice.h
// @brief The update check in the window (T-223): NetworkUpdateFetcher (Qt Network) and UpdateNotice, the status-bar
// notice "Version X available" and what its click does (portable: the release page; installed: save, download,
// verify, run the installer, quit).
#pragma once

#include "CircuitSimulator_base.h"
#include "file/UpdateChecker.h"
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <functional>
#include <vector>

class QMainWindow;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressDialog;
class QToolButton;

namespace CircuitSimulator
{
	class FileWorkflow;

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

	// The update check of one window (T-223, Review 3 item 15). The checker (UpdateChecker) follows the settings
	// (AppSettingsStore: updateCheckEnabled, updateRepository, updateLastCheck; the last check is saved when it
	// changes). The app (main.cpp) calls checkIfDue() once after the window shows; the window itself starts no check,
	// so a test window never opens a connection.
	// Notice: the status bar's permanent button "statusBar.update", hidden until a check found a newer version, then
	// "Version X available" (bold). Its click (takeUpdate):
	// - portable (AppFolders::isPortable): opens the release page (UpdateRelease::htmlUrl) in the browser;
	// - installed: the save prompt of closing the window (FileWorkflow::maySave; Cancel stops here), then the
	//   download into downloadFolder() with the window-modal progress dialog "dialog.updateDownload" (its Cancel stops
	//   the download), the checksum check, then the installer starts with installerArguments() (detached) and the
	//   window closes without asking again (FileWorkflow::skipClosePrompt) and the app quits, so the installer's
	//   AppMutex check finds it gone. A refused or failed download shows why in a message box "dialog.updateFailed".
	// A failed check shows nothing (one log line, UpdateChecker).
	class CIRCUIT_SIMULATOR_API UpdateNotice : public QObject
	{
		Q_OBJECT
	public:
		using Launcher = std::function<bool(const QString& program, const QStringList& arguments)>;
		using UrlOpener = std::function<bool(const QUrl& url)>;

		UpdateNotice(QMainWindow& window, FileWorkflow& files);
		~UpdateNotice() override;

		UpdateChecker& checker() { return *m_checker; }
		QToolButton* button() const { return m_button; }

		// The daily check (when on and due); asynchronous.
		void checkIfDue();
		// Settings' "Check now" (`repository` empty: the saved one).
		void checkNow(const QString& repository = QString());
		// The click on the notice (see above); nothing while no update is available.
		void takeUpdate();

		// Tests: replace QProcess::startDetached and QDesktopServices::openUrl.
		void setLauncher(Launcher launcher) { m_launcher = std::move(launcher); }
		void setUrlOpener(UrlOpener opener) { m_urlOpener = std::move(opener); }

		// The installer's command line: a silent upgrade that closes the programs that use its files.
		static QStringList installerArguments() { return { QStringLiteral("/SILENT"), QStringLiteral("/CLOSEAPPLICATIONS") }; }
		// <temp>/CircuitSimulator-update
		static QString downloadFolder();

	private:
		void showAvailable(const QString& version);
		void closeProgress();
		void runInstaller(const QString& path);
		void showFailure(const QString& message);

		QMainWindow& m_window;
		FileWorkflow& m_files;
		UpdateChecker* m_checker = nullptr;
		QToolButton* m_button = nullptr;
		QPointer<QProgressDialog> m_progress;
		Launcher m_launcher;
		UrlOpener m_urlOpener;
	};
}

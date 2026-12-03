// @file UpdateNotice.cpp
// @brief NetworkUpdateFetcher (Qt Network) and UpdateNotice: the update button in the ribbon's corner and the update's
// download and installer start (T-223, T-237).
#include "ui/UpdateNotice.h"
#include "ui/AppSettingsStore.h"
#include "ui/FileWorkflow.h"
#include "CircuitSimulator_info.h"
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMainWindow>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QProgressDialog>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kJsonTimeoutMs = 30000;
		constexpr int kDownloadTimeoutMs = 60000;	// without data
		constexpr int kButtonIconSize = 18;

		// One log line (the app's log file); never a dialog.
		void logLine(const QString& text, bool warning)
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

		// The button's green: readable on the light and the dark theme's window colour, with a white arrow on it.
		QColor updateGreen(int alpha = 255)
		{
			return QColor(0x2e, 0xa0, 0x43, alpha);
		}

		// A down arrow onto a base line, centred in the square `box`, drawn with `pen`.
		void drawArrow(QPainter& painter, const QRectF& box, const QPen& pen)
		{
			const qreal w = box.width();
			const QPointF c = box.center();
			painter.setPen(pen);
			painter.setBrush(Qt::NoBrush);
			painter.drawLine(QPointF(c.x(), c.y() - w * 0.24), QPointF(c.x(), c.y() + w * 0.12));
			QPainterPath head;
			head.moveTo(c.x() - w * 0.17, c.y() - w * 0.03);
			head.lineTo(c.x(), c.y() + w * 0.14);
			head.lineTo(c.x() + w * 0.17, c.y() - w * 0.03);
			painter.drawPath(head);
			painter.drawLine(QPointF(c.x() - w * 0.2, c.y() + w * 0.27), QPointF(c.x() + w * 0.2, c.y() + w * 0.27));
		}

		// percent < 0: the green disc with the white arrow; else the progress ring around a green arrow.
		QPixmap iconPixmap(int size, int percent)
		{
			QPixmap pixmap(size, size);
			pixmap.fill(Qt::transparent);
			QPainter painter(&pixmap);
			painter.setRenderHint(QPainter::Antialiasing);
			const qreal s = size;
			if (percent < 0)
			{
				painter.setPen(Qt::NoPen);
				painter.setBrush(updateGreen());
				painter.drawEllipse(QRectF(0.5, 0.5, s - 1.0, s - 1.0));
				drawArrow(painter, QRectF(0, 0, s, s), QPen(Qt::white, s * 0.11, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
				return pixmap;
			}
			const qreal ring = s * 0.12;
			const QRectF circle(ring / 2 + 0.5, ring / 2 + 0.5, s - ring - 1.0, s - ring - 1.0);
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(updateGreen(70), ring));
			painter.drawEllipse(circle);
			painter.setPen(QPen(updateGreen(), ring, Qt::SolidLine, Qt::FlatCap));
			painter.drawArc(circle, 90 * 16, -(std::clamp(percent, 0, 100) * 360 * 16 / 100));	// clockwise from the top
			drawArrow(painter, QRectF(0, 0, s, s).adjusted(s * 0.12, s * 0.12, -s * 0.12, -s * 0.12),
					  QPen(updateGreen(), s * 0.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			return pixmap;
		}

		QNetworkRequest makeRequest(const QUrl& url, int timeout, const QByteArray& accept)
		{
			QNetworkRequest request(url);
			request.setHeader(QNetworkRequest::UserAgentHeader,
							  QByteArray("CircuitSimulator/") + QByteArray::fromStdString(LibraryInfo::versionText()));
			request.setRawHeader("Accept", accept);
			request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
			request.setTransferTimeout(timeout);
			return request;
		}

		// Empty when the reply succeeded, else why not.
		QString replyError(QNetworkReply* reply)
		{
			if (reply->error() != QNetworkReply::NoError)
				return reply->errorString();
			const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
			if (status != 0 && (status < 200 || status >= 300))
				return QStringLiteral("HTTP %1").arg(status);
			return QString();
		}
	}

	NetworkUpdateFetcher::NetworkUpdateFetcher(QObject* parent)
		: QObject(parent)
		, m_network(new QNetworkAccessManager(this))
	{
	}

	NetworkUpdateFetcher::~NetworkUpdateFetcher()
	{
		// No callback after this point: the replies are cut loose first.
		for (const QPointer<QNetworkReply>& reply : m_replies)
			if (reply)
			{
				reply->disconnect(this);
				reply->abort();
				delete reply.data();
			}
	}

	void NetworkUpdateFetcher::forget(QNetworkReply* reply)
	{
		m_replies.erase(std::remove_if(m_replies.begin(), m_replies.end(),
									   [reply](const QPointer<QNetworkReply>& entry) { return !entry || entry == reply; }),
						m_replies.end());
		reply->deleteLater();
	}

	void NetworkUpdateFetcher::fetchJson(const QUrl& url, JsonDone done)
	{
		QNetworkReply* reply = m_network->get(makeRequest(url, kJsonTimeoutMs, "application/vnd.github+json"));
		m_replies.emplace_back(reply);
		connect(reply, &QNetworkReply::finished, this, [this, reply, done = std::move(done)]() {
			const QString error = replyError(reply);
			const QByteArray body = error.isEmpty() ? reply->readAll() : QByteArray();
			forget(reply);
			done(error.isEmpty(), body, error);
		});
	}

	void NetworkUpdateFetcher::download(const QUrl& url, const QString& path, Progress progress, DownloadDone done)
	{
		QFile* file = new QFile(path);
		if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate))
		{
			const QString error = file->errorString();
			delete file;
			done(false, error);
			return;
		}
		QNetworkReply* reply = m_network->get(makeRequest(url, kDownloadTimeoutMs, "application/octet-stream"));
		file->setParent(reply);
		m_replies.emplace_back(reply);
		connect(reply, &QNetworkReply::readyRead, this, [reply, file]() { file->write(reply->readAll()); });
		if (progress)
			connect(reply, &QNetworkReply::downloadProgress, this, [progress](qint64 received, qint64 total) { progress(received, total); });
		connect(reply, &QNetworkReply::finished, this, [this, reply, file, done = std::move(done)]() {
			QString error = replyError(reply);
			if (error.isEmpty())
			{
				const QByteArray rest = reply->readAll();
				if (file->write(rest) != rest.size() || !file->flush())
					error = file->errorString();
			}
			file->close();
			forget(reply);
			done(error.isEmpty(), error);
		});
	}

	void NetworkUpdateFetcher::cancel()
	{
		const std::vector<QPointer<QNetworkReply>> running = m_replies;
		for (const QPointer<QNetworkReply>& reply : running)
			if (reply && reply->isRunning())
				reply->abort();	// finished: done(false)
	}

	UpdateNotice::UpdateNotice(QMainWindow& window, FileWorkflow& files, QTabWidget& ribbonTabs)
		: QObject(&window)
		, m_window(window)
		, m_files(files)
		, m_checker(new UpdateChecker(this))
	{
		m_checker->setFetcher(std::make_unique<NetworkUpdateFetcher>());

		AppSettingsStore& settings = AppSettingsStore::instance();
		m_checker->setEnabled(settings.updateCheckEnabled());
		m_checker->setRepository(settings.updateRepository());
		m_checker->setLastCheck(settings.updateLastCheck());
		connect(&settings, &AppSettingsStore::updateCheckChanged, this, [this](bool enabled) { m_checker->setEnabled(enabled); });
		connect(&settings, &AppSettingsStore::updateRepositoryChanged, this, [this](const QString& repository) { m_checker->setRepository(repository); });
		connect(m_checker, &UpdateChecker::lastCheckChanged, this, [](const QDateTime& when) { AppSettingsStore::instance().setUpdateLastCheck(when); });

		// T-237: the icon button in the ribbon's top right corner (right of the tabs), hidden until an update is found.
		m_button = new QToolButton(&ribbonTabs);
		m_button->setObjectName("updateButton");
		m_button->setAccessibleName(tr("Update available"));
		m_button->setToolButtonStyle(Qt::ToolButtonIconOnly);
		m_button->setIconSize(QSize(kButtonIconSize, kButtonIconSize));
		m_button->setIcon(icon());
		m_button->setCursor(Qt::PointingHandCursor);
		// Highlighted: a green tinted frame, the same in light and dark (the tint lets the window colour through).
		m_button->setStyleSheet(QStringLiteral("QToolButton#updateButton { background-color: rgba(46, 160, 67, 40); "
											   "border: 1px solid rgb(46, 160, 67); border-radius: 4px; padding: 1px 4px; margin: 1px 4px 1px 2px; }"
											   "QToolButton#updateButton:hover { background-color: rgba(46, 160, 67, 90); }"
											   "QToolButton#updateButton:pressed { background-color: rgba(46, 160, 67, 140); }"));
		ribbonTabs.setCornerWidget(m_button, Qt::TopRightCorner);
		m_button->hide();
		connect(m_button, &QToolButton::clicked, this, &UpdateNotice::takeUpdate);

		connect(m_checker, &UpdateChecker::updateAvailable, this, &UpdateNotice::showAvailable);
		connect(m_checker, &UpdateChecker::checkFinished, this, [this](UpdateChecker::Result result) {
			if (result == UpdateChecker::Result::UpToDate && !m_checker->isDownloading())
				m_button->hide();
		});
		connect(m_checker, &UpdateChecker::openPage, this, [this](const QUrl& url) {
			if (m_urlOpener)
				m_urlOpener(url);
			else
				QDesktopServices::openUrl(url);
		});
		connect(m_checker, &UpdateChecker::downloadProgress, this, &UpdateNotice::showProgress);
		connect(m_checker, &UpdateChecker::installerReady, this, &UpdateNotice::runInstaller);
		connect(m_checker, &UpdateChecker::installFailed, this, &UpdateNotice::showFailure);
		connect(m_checker, &UpdateChecker::installCancelled, this, [this]() {
			closeProgress();
			resetButton();
		});
	}

	UpdateNotice::~UpdateNotice() = default;

	QString UpdateNotice::downloadFolder()
	{
		return QDir(QDir::tempPath()).filePath(QStringLiteral("CircuitSimulator-update"));
	}

	QIcon UpdateNotice::icon(int percent)
	{
		QIcon result;
		for (const int size : { 16, 18, 24, 32, 36, 48 })
			result.addPixmap(iconPixmap(size, percent));
		return result;
	}

	void UpdateNotice::checkAtStart()
	{
		m_checker->checkAtStart();
	}

	void UpdateNotice::checkNow(const QString& repository)
	{
		m_checker->checkNow(repository);
	}

	void UpdateNotice::showAvailable(const QString& version)
	{
		CS_UNUSED(version);	// resetButton reads it from the checker
		resetButton();
		m_button->show();
	}

	void UpdateNotice::resetButton()
	{
		m_shownPercent = -2;
		m_button->setIcon(icon());
		const QString version = m_checker->available() ? m_checker->available()->version : QString();
		const QString installed = m_checker->currentVersion();
		m_button->setText(tr("Version %1 available").arg(version));	// for screen readers; the button shows its icon only
		m_button->setToolTip(m_checker->isPortable() ? tr("Version %1 available (installed %2). Click to open the release page.").arg(version, installed)
													 : tr("Version %1 available (installed %2). Click to download and install.").arg(version, installed));
	}

	void UpdateNotice::showProgress(qint64 received, qint64 total)
	{
		if (m_progress)
		{
			if (total > 0)
			{
				m_progress->setMaximum(1000);
				m_progress->setValue(int(std::clamp<qint64>(received * 1000 / total, 0, 1000)));
			}
			else
				m_progress->setMaximum(0);	// busy indicator while the size is unknown
		}
		const int percent = total > 0 ? int(std::clamp<qint64>(received * 100 / total, 0, 100)) : -1;
		if (percent == m_shownPercent)
			return;
		m_shownPercent = percent;
		const QString version = m_checker->available() ? m_checker->available()->version : QString();
		m_button->setIcon(icon(std::max(percent, 0)));
		m_button->setToolTip(percent < 0 ? tr("Downloading version %1...").arg(version)
										 : tr("Downloading version %1: %2 %").arg(version).arg(percent));
	}

	void UpdateNotice::takeUpdate()
	{
		if (!m_checker->available() || m_checker->isDownloading())
			return;
		if (m_checker->isPortable())
		{
			m_checker->apply(QString());	// openPage
			return;
		}
		if (!m_files.maySave())
			return;
		const QString version = m_checker->available()->version;
		m_progress = new QProgressDialog(tr("Downloading Circuit Simulator %1...").arg(version), tr("Cancel"), 0, 0, &m_window);
		m_progress->setObjectName("dialog.updateDownload");
		m_progress->setWindowTitle(tr("Update"));
		m_progress->setWindowModality(Qt::WindowModal);
		m_progress->setAutoClose(false);
		m_progress->setAutoReset(false);
		m_progress->setMinimumDuration(0);
		m_progress->setAttribute(Qt::WA_DeleteOnClose);
		connect(m_progress, &QProgressDialog::canceled, m_checker, &UpdateChecker::cancelDownload);
		m_progress->show();
		showProgress(0, -1);
		m_checker->apply(downloadFolder());
	}

	bool UpdateNotice::reopenAtStart(bool commandLineProject)
	{
		AppSettingsStore& settings = AppSettingsStore::instance();
		const QString file = settings.updateReopenProject();
		if (file.isEmpty())
			return false;
		settings.setUpdateReopenProject(QString());	// once only, whatever happens next
		if (commandLineProject)
		{
			logLine(QStringLiteral("Update: the project of the command line is opened instead of %1").arg(QDir::toNativeSeparators(file)), false);
			return false;
		}
		const QFileInfo info(file);
		if (!info.isFile() || !info.isReadable())
		{
			logLine(QStringLiteral("Update: the project %1 to reopen is missing or unreadable").arg(QDir::toNativeSeparators(file)), true);
			return false;
		}
		logLine(QStringLiteral("Update: reopening %1").arg(QDir::toNativeSeparators(file)), false);
		return m_files.open(file);
	}

	void UpdateNotice::closeProgress()
	{
		if (m_progress)
		{
			m_progress->disconnect(m_checker);
			m_progress->close();
		}
	}

	void UpdateNotice::showFailure(const QString& message)
	{
		closeProgress();
		resetButton();
		QMessageBox box(QMessageBox::Warning, tr("Update"), tr("The update could not be installed."), QMessageBox::Ok, &m_window);
		box.setObjectName("dialog.updateFailed");
		box.setInformativeText(message);
		box.exec();
	}

	void UpdateNotice::runInstaller(const QString& path)
	{
		closeProgress();
		resetButton();
		const QString program = QDir::toNativeSeparators(path);
		// T-238: the file the relaunched app opens, on disk before the installer starts (it may stop this process).
		AppSettingsStore& settings = AppSettingsStore::instance();
		const QString reopen = m_files.projectFile();
		if (!settings.setUpdateReopenProject(reopen))
			logLine(QStringLiteral("Update: could not record the project to reopen (%1)").arg(QDir::toNativeSeparators(reopen)), true);
		const bool started = m_launcher ? m_launcher(program, installerArguments()) : QProcess::startDetached(program, installerArguments());
		if (!started)
		{
			settings.setUpdateReopenProject(QString());
			showFailure(tr("The installer %1 could not be started.").arg(program));
			return;
		}
		// Quit at once: the installer's AppMutex check must find the app gone (T-222). The save prompt was answered.
		m_files.skipClosePrompt();
		if (m_window.close())
			QTimer::singleShot(0, qApp, &QCoreApplication::quit);
	}
}

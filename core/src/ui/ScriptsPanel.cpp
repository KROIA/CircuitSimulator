// @file ScriptsPanel.cpp
// @brief ScriptsPanel: the embedded ScriptHost editor, macro methods on the user's session, one undo step per run, .js files.
#include "ui/ScriptsPanel.h"
#include "commands/ScenarioRunner.h"
#include "commands/ScriptFrontEnd.h"
#include "ui/AppSettingsStore.h"
#include "ScriptEditorDialog.h"
#include "ScriptEngine.h"
#include <QEvent>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	namespace
	{
		// Swallows Esc on the embedded editor: in a dock it must not hide itself (QDialog::reject).
		class EscapeFilter : public QObject
		{
		public:
			using QObject::QObject;

		protected:
			bool eventFilter(QObject* watched, QEvent* event) override
			{
				if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape)
					return true;
				return QObject::eventFilter(watched, event);
			}
		};

		// The commands that end the document a macro edits: the undo step is closed before them.
		bool replacesDocument(const QString& id)
		{
			return id == QLatin1String("file.open") || id == QLatin1String("file.new") || id == QLatin1String("file.close");
		}

		// Methods a macro must not call: they block the GUI thread (a scenario run inside the window) or open a modal window.
		bool lockedOff(const QString& id)
		{
			return id == QLatin1String("test.run") || id == QLatin1String("test.runAll") || id.startsWith(QLatin1String("dialog."))
				|| id.startsWith(QLatin1String("help."));
		}
	}

	ScriptsPanel::ScriptsPanel(ProjectSession& session, QWidget* parent)
		: QWidget(parent)
		, m_session(session)
	{
		setObjectName(QStringLiteral("scripts.panel"));
		m_engine = new ScriptHost::ScriptEngine(this);
		m_engine->setRequesterName(QStringLiteral("CircuitSimulator"));	// I-061: "Allow CircuitSimulator to run scripts" (Settings > Scripts)
		m_engine->setApiBudgetChars(0);
		ScriptHost::ScriptEngine::Limits limits = m_engine->limits();
		limits.maxConcurrentRuns = 1;
		limits.maxCalls = ScenarioLimits::defaultMaxCalls;
		m_engine->setLimits(limits);

		auto* layout = new QVBoxLayout(this);
		layout->setContentsMargins(2, 2, 2, 2);
		auto* bar = new QHBoxLayout();
		auto button = [this, bar](const QString& text, const QString& name, const QString& tip) {
			auto* b = new QToolButton(this);
			b->setText(text);
			b->setToolTip(tip);
			b->setObjectName(name);
			bar->addWidget(b);
			return b;
		};
		QToolButton* open = button(tr("Open..."), QStringLiteral("scripts.open"), tr("Opens a script file (.js)."));
		QToolButton* save = button(tr("Save"), QStringLiteral("scripts.save"), tr("Saves the script to its file."));
		QToolButton* saveAs = button(tr("Save As..."), QStringLiteral("scripts.saveAs"), tr("Saves the script to a new file."));
		m_file = new QLabel(this);
		m_file->setObjectName(QStringLiteral("scripts.file"));
		bar->addWidget(m_file, 1);
		layout->addLayout(bar);

		m_editor = new ScriptHost::ScriptEditorDialog(m_engine, this);
		m_editor->setWindowFlags(Qt::Widget);
		m_editor->installEventFilter(new EscapeFilter(m_editor));
		// Only the code matters here: no name, description and parameters, no library Save, no Close.
		if (auto* form = m_editor->findChild<QFormLayout*>())
		{
			for (int row = form->rowCount() - 1; row >= 0; --row)
				form->setRowVisible(row, false);
		}
		for (const char* name : { "scripthost_scriptEditorSave", "scripthost_scriptEditorClose" })
		{
			if (auto* hidden = m_editor->findChild<QPushButton*>(QString::fromLatin1(name)))
				hidden->hide();
		}
		layout->addWidget(m_editor, 1);

		m_api = new QPlainTextEdit(this);
		m_api->setObjectName(QStringLiteral("scripts.api"));
		m_api->setReadOnly(true);
		m_api->setLineWrapMode(QPlainTextEdit::NoWrap);
		m_api->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
		if (auto* tabs = m_editor->findChild<QTabWidget*>(QStringLiteral("scripthost_scriptEditorOutputTabs")))
			tabs->addTab(m_api, tr("API"));
		m_api->installEventFilter(this);

		connect(open, &QToolButton::clicked, this, &ScriptsPanel::openDialog);
		connect(save, &QToolButton::clicked, this, [this]() { saveDialog(false); });
		connect(saveAs, &QToolButton::clicked, this, [this]() { saveDialog(true); });
		connect(m_engine, &ScriptHost::ScriptEngine::methodsChanged, this, &ScriptsPanel::fillApi);
		connect(m_engine, &ScriptHost::ScriptEngine::settingsChanged, this, &ScriptsPanel::fillApi);
		// One run, one undo step.
		connect(m_engine, &ScriptHost::ScriptEngine::runStarted, this, [this]() {
			m_session.beginUndoGroup(tr("Run Script"));
			m_inGroup = true;
		});
		connect(m_engine, &ScriptHost::ScriptEngine::runFinished, this, [this](ScriptHost::ScriptEngine::RunId, const QJsonObject& result) {
			if (m_inGroup)
				m_session.endUndoGroup();
			m_inGroup = false;
			emit finished(result);
		});
		setPath(QString());
	}

	ScriptsPanel::~ScriptsPanel()
	{
		m_engine->stopAll();
		if (m_inGroup)
			m_session.endUndoGroup();
	}

	void ScriptsPanel::installMethods()
	{
		if (m_installed)
			return;
		m_installed = true;
		{
			// Each registration emits methodsChanged, and the editor's reference rebuilds on every one of them (I-058):
			// quiet until all are in, then one methodsChanged.
			const QSignalBlocker quiet(m_engine);
			// Every command of the session's registry: the scenario API (addStandardCommands; T-203) plus the window's tools.
			installScriptMethods(*m_engine, m_session.registry().all(), [this](const QString& id, const QVariantMap& arguments) {
				return runCommand(id, arguments);
			});
			for (const ScriptHost::ScriptMethod& method : m_engine->methods())
			{
				if (lockedOff(method.name()))
				{
					m_engine->setMethodEnabled(method.name(), false);
					m_engine->setMethodUserConfigurable(method.name(), false);
				}
			}
		}
		emit m_engine->methodsChanged();
		if (AppSettingsStore::exists())
			m_engine->applyUserSettings(AppSettingsStore::instance().scriptSettings());
	}

	void ScriptsPanel::showEvent(QShowEvent* event)
	{
		installMethods();	// I-058: on first show
		QWidget::showEvent(event);
	}

	bool ScriptsPanel::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == m_api && event->type() == QEvent::Show && m_apiStale)
			fillApi();
		return QWidget::eventFilter(watched, event);
	}

	CommandResult ScriptsPanel::runCommand(const QString& id, const QVariantMap& arguments)
	{
		if (!replacesDocument(id) && id != QLatin1String("edit.undo") && id != QLatin1String("edit.redo"))
			return m_session.run(id, arguments);
		// The undo step cannot reach over another document or over undo itself: close it, run, open a new one.
		if (m_inGroup)
			m_session.endUndoGroup();
		const CommandResult result = m_session.run(id, arguments);
		if (m_inGroup)
			m_session.beginUndoGroup(tr("Run Script"));
		return result;
	}

	QString ScriptsPanel::code() const
	{
		return m_editor->script().code;
	}

	void ScriptsPanel::setCode(const QString& code)
	{
		ScriptHost::ScriptLibrary::Script script;
		script.code = code;
		m_editor->setScript(script);
	}

	bool ScriptsPanel::openFile(const QString& path)
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
		{
			m_file->setText(tr("Cannot read %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
			return false;
		}
		setCode(QString::fromUtf8(file.readAll()));
		setPath(path);
		return true;
	}

	bool ScriptsPanel::saveFile(const QString& path)
	{
		QSaveFile file(path);
		if (!file.open(QIODevice::WriteOnly) || file.write(code().toUtf8()) < 0 || !file.commit())
		{
			m_file->setText(tr("Cannot write %1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
			return false;
		}
		setPath(path);
		return true;
	}

	bool ScriptsPanel::run()
	{
		installMethods();
		return m_editor->runScript(false);
	}

	void ScriptsPanel::stop()
	{
		m_editor->stopRun();
	}

	bool ScriptsPanel::isRunning() const
	{
		return m_editor->isOwnRunActive();
	}

	void ScriptsPanel::openDialog()
	{
		const QString path = QFileDialog::getOpenFileName(this, tr("Open Script"), QFileInfo(m_path).absolutePath(),
														  tr("Scripts (*.js);;All files (*)"));
		if (!path.isEmpty())
			openFile(path);
	}

	void ScriptsPanel::saveDialog(bool ask)
	{
		QString path = m_path;
		if (ask || path.isEmpty())
			path = QFileDialog::getSaveFileName(this, tr("Save Script"), m_path, tr("Scripts (*.js)"));
		if (!path.isEmpty())
			saveFile(path);
	}

	void ScriptsPanel::setPath(const QString& path)
	{
		m_path = path;
		m_file->setText(path.isEmpty() ? tr("Unsaved script") : QDir::toNativeSeparators(path));
		m_file->setToolTip(m_file->text());
	}

	void ScriptsPanel::fillApi()
	{
		// Only while the API tab is visible (I-058); a hidden one is filled when it is shown.
		m_apiStale = !m_api->isVisible();
		if (!m_apiStale)
			m_api->setPlainText(m_engine->apiDefinition());
	}
}

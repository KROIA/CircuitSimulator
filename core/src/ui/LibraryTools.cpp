// @file LibraryTools.cpp
// @brief LibraryTools: library.open (a second process) and the ribbon's Export to library (T-083); update from
// library (T-084).
#include "ui/LibraryTools.h"
#include "file/ProjectFile.h"
#include "ui/AppSettingsStore.h"
#include "ui/FileWorkflow.h"
#include "ui/ComponentBrowser.h"
#include "ui/UpdateFromLibraryDialog.h"
#include <QCoreApplication>
#include <QFileDialog>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QWidget>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

		CommandResult refused(const Diagnostic& diagnostic)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}
	}

	LibraryTools::LibraryTools(ActionHub& hub, QWidget* window)
		: QObject(window)
		, m_hub(hub)
		, m_window(window)
	{
		setObjectName(QStringLiteral("libraryTools"));
		m_launcher = [](const QString& program, const QStringList& arguments) { return QProcess::startDetached(program, arguments); };

		m_hub.session().registry().add(
			{ QStringLiteral("library.open"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens a library file in a new window (a second CircuitSim) to edit it; without a file it asks for one.")),
			  { { QStringLiteral("file"), Type::Text, false, QStringLiteral("library file path; default: ask") } },
			  CommandFlag::EditMode | CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Open Library")), {},
			  QStringLiteral(":/icons/commands/library.open.svg") },
			{}, [this](CommandContext&, const QVariantMap& args) {
				const QString file = args.contains(QStringLiteral("file")) ? args.value(QStringLiteral("file")).toString() : askFile(false);
				if (file.isEmpty())
					return CommandResult();	// cancelled
				Project library;
				Diagnostic problem;
				if (!loadLibrary(file, library, problem))
					return refused(ComponentBrowser::unreadableLibrary(file, problem));	// T-097
				if (!m_launcher(QCoreApplication::applicationFilePath(), { file }))
					return refused({ Diagnostic::Severity::Error, QStringLiteral("library.launchFailed"), { file }, {}, Diagnostic::Source::Command });
				return CommandResult();
			});

		m_hub.setHandler(QStringLiteral("library.export"), [this](bool) {
			const QUuid definition = exportDefinition();
			if (definition.isNull())
				return;
			QString file = askFile(true);
			// T-101: an existing library file of an older format asks before it is written in the current one.
			while (!file.isEmpty())
			{
				const int older = FileWorkflow::olderFormatOf(file);
				if (older == 0)
					break;
				const FileWorkflow::OlderFormatChoice choice = FileWorkflow::askOlderFormatSave(m_window, file, older);
				if (choice == FileWorkflow::OlderFormatChoice::SaveNew)
					break;
				file = choice == FileWorkflow::OlderFormatChoice::SaveAs ? askFile(true) : QString();
			}
			if (!file.isEmpty())
				m_hub.run(QStringLiteral("library.export"), { { "definition", definition.toString(QUuid::WithoutBraces) }, { "file", file } });
		});
		m_hub.setEnabledCondition(QStringLiteral("library.export"), [this]() { return !exportDefinition().isNull(); });

		// Update from library (T-084): the dialog asks first, on Tools -> Update and after opening a project.
		m_hub.session().registry().add(
			{ QStringLiteral("dialog.updateFromLibrary"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Lists the library definitions whose library has a newer revision, with its change notes; update them or stay.")),
			  { { QStringLiteral("onOpen"), Type::Bool, false, QStringLiteral("true: leave out the ones kept with Stay and open nothing when none is left") } },
			  CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Update from Library")), {},
			  QStringLiteral(":/icons/commands/library.update.svg") },
			[](const CommandContext& context) { return !context.project.root.isNull(); },
			[this](CommandContext&, const QVariantMap& args) { return showUpdates(args.value(QStringLiteral("onOpen")).toBool()); });
		m_hub.setHandler(QStringLiteral("library.update"), [this](bool) { m_hub.run(QStringLiteral("dialog.updateFromLibrary")); });
		connect(&m_hub.session(), &ProjectSession::commandFinished, this, [this](const QString& id, bool ok) {
			if (ok && id == QStringLiteral("file.open"))
				QTimer::singleShot(0, this, [this]() {
					if (m_hub.session().isEnabled(QStringLiteral("dialog.updateFromLibrary")))
						m_hub.run(QStringLiteral("dialog.updateFromLibrary"), { { "onOpen", true } });
				});
		});
	}

	CommandResult LibraryTools::showUpdates(bool onOpen)
	{
		ProjectSession& session = m_hub.session();
		if (!onOpen || !AppSettingsStore::instance().libraryFolders().isEmpty())
			if (ComponentBrowser* panel = m_window ? m_window->findChild<ComponentBrowser*>() : nullptr)
				panel->reloadLibraries();
		const CommandResult query = session.run(QStringLiteral("query.outdatedDefinitions"));
		if (!query.ok)
			return query;
		QVariantList outdated;
		for (const QVariant& entry : query.data.toList())
			if (!onOpen
				|| !UpdateFromLibraryDialog::stayed(QUuid::fromString(entry.toMap().value(QStringLiteral("id")).toString()),
												   entry.toMap().value(QStringLiteral("offered")).toInt()))
				outdated.append(entry);
		if (onOpen && outdated.isEmpty())
			return CommandResult();
		if (m_window)
			if (UpdateFromLibraryDialog* open = m_window->findChild<UpdateFromLibraryDialog*>(QStringLiteral("dialog.updateFromLibrary"), Qt::FindDirectChildrenOnly))
			{
				open->setObjectName(QString());	// until it is deleted, nothing finds it by name
				open->close();
			}
		const QPointer<LibraryTools> self(this);
		UpdateFromLibraryDialog* dialog = new UpdateFromLibraryDialog(session.context().project, outdated, [self](const QStringList& definitions) {
			if (!self)
				return CommandResult();
			return self->m_hub.run(QStringLiteral("library.update"), { { "definitions", definitions.join(QLatin1Char(';')) } });
		}, m_window);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->open();
		return CommandResult();
	}

	QUuid LibraryTools::exportDefinition() const
	{
		const CommandContext& context = m_hub.session().context();
		const Project& project = context.project;
		const auto blockOf = [&project](const QUuid& id) {
			const Definition* definition = project.definition(id);
			return definition && definition->kind() == Definition::Kind::Block && id != project.root ? id : QUuid();
		};
		if (context.selection.size() == 1)
			if (const Definition* holder = project.definition(context.block))
				if (const Instance* instance = holder->instance(context.selection.front()))
					if (const QUuid selected = blockOf(instance->definition); !selected.isNull())
						return selected;
		return blockOf(context.block);
	}

	QString LibraryTools::askFile(bool save) const
	{
		if (m_prompt)
			return m_prompt(save);
		const QStringList folders = AppSettingsStore::instance().libraryFolders();
		const QString start = folders.isEmpty() ? QString() : folders.front();
		const QString filter = tr("Circuit libraries (*.csim)");
		return save ? QFileDialog::getSaveFileName(m_window, tr("Export to Library"), start, filter)
					: QFileDialog::getOpenFileName(m_window, tr("Open Library"), start, filter);
	}
}

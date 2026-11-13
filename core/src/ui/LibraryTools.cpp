// @file LibraryTools.cpp
// @brief LibraryTools: library.open (a second process) and the ribbon's Export to library (T-083).
#include "ui/LibraryTools.h"
#include "file/ProjectFile.h"
#include "ui/AppSettingsStore.h"
#include <QCoreApplication>
#include <QFileDialog>
#include <QProcess>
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
					return refused(problem);
				if (!m_launcher(QCoreApplication::applicationFilePath(), { file }))
					return refused({ Diagnostic::Severity::Error, QStringLiteral("library.launchFailed"), { file }, {}, Diagnostic::Source::Command });
				return CommandResult();
			});

		m_hub.setHandler(QStringLiteral("library.export"), [this](bool) {
			const QUuid definition = exportDefinition();
			if (definition.isNull())
				return;
			const QString file = askFile(true);
			if (!file.isEmpty())
				m_hub.run(QStringLiteral("library.export"), { { "definition", definition.toString(QUuid::WithoutBraces) }, { "file", file } });
		});
		m_hub.setEnabledCondition(QStringLiteral("library.export"), [this]() { return !exportDefinition().isNull(); });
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

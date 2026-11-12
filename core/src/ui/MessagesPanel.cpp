// @file MessagesPanel.cpp
// @brief MessagesPanel: diagnostics table, message texts, location texts, source filter and jump to the location.
#include "ui/MessagesPanel.h"
#include "ui/SheetView.h"
#include <QApplication>
#include <algorithm>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QStyle>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	namespace
	{
		enum Column
		{
			SeverityColumn,
			MessageColumn,
			LocationColumn,
			SourceColumn,
			ColumnCount
		};

		struct MessageEntry
		{
			const char* code;
			const char* text;	// %1, %2, ... are the diagnostic's arguments
		};

		// English source texts, translated in MessagesPanel's context.
		const MessageEntry kMessages[] = {
			{ "erc.unconnectedPin", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Pin %1 is not connected.") },
			// %3 is the net ("X1:N"); the coordinates %1, %2 stay in the arguments for scripts (I-009).
			{ "erc.danglingWireEnd", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "A wire end of net %3 is not connected.") },
			{ "erc.requiredActionWithoutSource",
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Action \"%1\" has no source: bind the part to a device or give it a source.") },
			{ "erc.deviceWithoutDriver", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Nothing drives device %1 (no coil or drive).") },
			{ "erc.duplicateTag", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Tag %1 is used by more than one device.") },
			{ "erc.multipleDrivers", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Device %1 is driven by more than one part.") },
			{ "compile.missingDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The definition %1 is missing.") },
			{ "compile.unknownBehaviour", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Unknown behaviour \"%1\".") },
			{ "compile.unknownDefinitionKind",
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Unknown definition kind \"%1\": the part is kept, but this version cannot simulate it.") },
			{ "compile.recursiveDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The block %1 contains itself.") },
			{ "runtime.overvoltage", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Overvoltage: %1 V at a rating of %2 V.") },
			{ "runtime.shortCircuit", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Short circuit: %1 A over the limit of %2 A; the source tripped.") },
			{ "runtime.singular", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The circuit has no unique solution.") },
			{ "runtime.noConvergence", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The solver did not converge.") },
			{ "command.unknown", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Unknown command %1.") },
			{ "command.disabled", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not available now.") },
			{ "command.missingArgument", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1: the argument %2 is missing.") },
			{ "command.unknownArgument", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1: unknown argument %2.") },
			{ "command.badArgument", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1: the value of %2 is not valid.") },
			{ "file.notJson", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Not a project file (%1: %2).") },
			{ "file.wrongFormat", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Wrong file format at %1: %2.") },
			{ "file.newerVersion", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The file was written by a newer version (%3).") },
			{ "file.invalid", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The project file is not valid at %1.") },
			{ "file.unsupported", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The project file uses content this version does not support at %1.") },
			{ "file.readFailed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Could not read %1: %2") },
			{ "file.writeFailed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Could not write %1: %2") },
			{ "file.backupFailed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Could not create the backup %1; nothing was saved.") },
			{ "edit.unknownElement", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The element %1 does not exist.") },
			{ "edit.unknownDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The definition %1 is missing.") },
			{ "edit.noElements", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Nothing is selected.") },
			{ "edit.notBound", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The selection has no bound contact.") },
			{ "edit.notBindable", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Select one coil or contact to bind.") },
			{ "edit.terminalCollision",
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The terminal designation %1 is already used by another terminal of %2.") },
			{ "edit.badParameterValue", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "This value does not fit the parameter %1.") },
		};

		// Fills %1, %2, ... from `arguments`; placeholders without an argument stay as they are.
		QString filled(QString text, const QStringList& arguments)
		{
			for (qsizetype i = arguments.size(); i > 0; --i)	// %10 before %1
				text.replace(QLatin1Char('%') + QString::number(i), arguments[i - 1]);
			return text;
		}

		QString deviceText(const Definition& block, Id device)
		{
			const Device* found = block.device(device);
			return found && !found->tag.isEmpty() ? found->tag : QStringLiteral("#%1").arg(device);
		}
	}

	MessagesPanel::MessagesPanel(ProjectSession& session, QWidget* parent)
		: QWidget(parent)
		, m_session(session)
	{
		setObjectName("messages");

		QHBoxLayout* bar = new QHBoxLayout();
		bar->setContentsMargins(0, 0, 0, 0);
		const std::pair<Category, QString> filters[] = { { Category::Compile, tr("Compile") }, { Category::Erc, tr("ERC") },
														 { Category::Runtime, tr("Runtime") }, { Category::Command, tr("Command") } };
		const char* const names[] = { "compile", "erc", "runtime", "command" };
		for (const auto& [category, title] : filters)
		{
			QToolButton* button = new QToolButton(this);
			button->setObjectName(QStringLiteral("messages.filter.") + QString::fromLatin1(names[int(category)]));
			button->setText(title);
			button->setToolTip(tr("Show or hide the %1 messages").arg(title));
			button->setCheckable(true);
			button->setChecked(true);
			button->setAutoRaise(true);
			connect(button, &QToolButton::toggled, this, [this]() { applyFilter(); });
			bar->addWidget(button);
			m_filters.emplace(category, button);
		}
		bar->addStretch();
		QToolButton* clearButton = new QToolButton(this);
		clearButton->setObjectName("messages.clear");
		clearButton->setText(tr("Clear"));
		clearButton->setToolTip(tr("Remove all messages"));
		clearButton->setAutoRaise(true);
		connect(clearButton, &QToolButton::clicked, this, [this]() { clear(); });
		bar->addWidget(clearButton);

		m_table = new QTableWidget(0, ColumnCount, this);
		m_table->setObjectName("messages.table");
		m_table->setHorizontalHeaderLabels({ tr("Severity"), tr("Message"), tr("Location"), tr("Source") });
		m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
		m_table->setSelectionMode(QAbstractItemView::SingleSelection);
		m_table->setWordWrap(false);
		m_table->verticalHeader()->hide();
		m_table->horizontalHeader()->setSectionResizeMode(SeverityColumn, QHeaderView::ResizeToContents);
		m_table->horizontalHeader()->setSectionResizeMode(MessageColumn, QHeaderView::Stretch);
		m_table->horizontalHeader()->setSectionResizeMode(LocationColumn, QHeaderView::ResizeToContents);
		m_table->horizontalHeader()->setSectionResizeMode(SourceColumn, QHeaderView::ResizeToContents);
		connect(m_table, &QTableWidget::activated, this, [this](const QModelIndex& index) { activate(index.row()); });
		connect(m_table, &QTableWidget::cellClicked, this, [this](int row, int) { attend(row); });

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(2, 2, 2, 2);
		layout->setSpacing(2);
		layout->addLayout(bar);
		layout->addWidget(m_table);

		connect(&m_session, &ProjectSession::modeChanged, this, [this](bool simulating) {
			if (!simulating)
				return;
			// A new run: its compile findings (ERC warnings do not block, D1) and a fresh runtime log.
			m_check.clear();
			for (const Diagnostic& diagnostic : m_session.context().findings)
				m_check.push_back({ diagnostic, {} });
			m_runtime.clear();
			m_logRead = 0;
			rebuild();
		});
		connect(&m_session, &ProjectSession::framePublished, this, [this](const std::shared_ptr<const Frame>& frame) { readFrame(frame); });
		connect(&m_session, &ProjectSession::commandFinished, this, [this](const QString& id, bool ok) {
			// A replaced document (file.open, file.new, file.close) makes every row stale.
			if (ok && (id == QLatin1String("file.open") || id == QLatin1String("file.new") || id == QLatin1String("file.close")))
				clear();
			// A command that ran the simulation (sim.advance, sim.step) need not wait for the queued frame.
			else if (const SimulationRunner* runner = m_session.context().runner.get())
				readFrame(runner->frame());
		});
	}

	MessagesPanel::~MessagesPanel() = default;

	void MessagesPanel::setView(SheetView* view)
	{
		m_view = view;
	}

	void MessagesPanel::setCheckResults(const std::vector<Diagnostic>& diagnostics)
	{
		m_check.clear();
		for (const Diagnostic& diagnostic : diagnostics)
			m_check.push_back({ diagnostic, {} });
		rebuild();
	}

	void MessagesPanel::addFailure(const QString& command, const CommandResult& result)
	{
		std::vector<Row> check;
		for (const Diagnostic& diagnostic : result.diagnostics)
		{
			const Category category = categoryOf(diagnostic.source);
			if (category == Category::Compile || category == Category::Erc)
				check.push_back({ diagnostic, command });
			else
				m_command.push_back({ diagnostic, command });
		}
		if (result.diagnostics.empty())
		{
			Diagnostic failed;
			failed.source = Diagnostic::Source::Command;
			failed.code = QStringLiteral("command.failed");
			failed.arguments = QStringList{ command };
			m_command.push_back({ failed, command });
		}
		if (!check.empty())
			m_check = std::move(check);
		if (m_command.size() > std::size_t(kMaxCommandRows))
			m_command.erase(m_command.begin(), m_command.end() - kMaxCommandRows);
		rebuild();
	}

	void MessagesPanel::clear()
	{
		m_check.clear();
		m_runtime.clear();
		m_command.clear();
		// The runtime log already read stays read: clearing hides it until new entries come.
		if (const SimulationRunner* runner = m_session.context().runner.get())
			if (const std::shared_ptr<const Frame> frame = runner->frame())
				m_logRead = std::max(m_logRead, frame->log.size());
		rebuild();
	}

	int MessagesPanel::rowCount() const
	{
		return m_table->rowCount();
	}

	int MessagesPanel::count(Diagnostic::Severity severity) const
	{
		int n = 0;
		for (const Row* row : m_shown)
			if (row->diagnostic.severity == severity)
				++n;
		return n;
	}

	void MessagesPanel::setCategoryShown(Category category, bool shown)
	{
		m_filters.at(category)->setChecked(shown);
	}

	bool MessagesPanel::categoryShown(Category category) const
	{
		return m_filters.at(category)->isChecked();
	}

	int MessagesPanel::shownRowCount() const
	{
		int n = 0;
		for (int row = 0; row < m_table->rowCount(); ++row)
			if (!m_table->isRowHidden(row))
				++n;
		return n;
	}

	bool MessagesPanel::activate(int row)
	{
		if (row < 0 || std::size_t(row) >= m_shown.size())
			return false;
		const std::optional<Jump> jump = jumpOf(m_shown[std::size_t(row)]->diagnostic);
		if (!jump)
			return false;
		SheetView* view = m_view;
		if (!shows(view, *jump))
		{
			if (!m_locator)
				return false;
			view = m_locator(jump->block, jump->sheet, jump->exact ? jump->path : InstancePath());	// becomes current
			if (!shows(view, *jump))
				return false;
		}
		m_session.setSelection({ jump->element });
		view->centreOn(jump->element);
		view->attend(jump->element);
		view->setFocus();
		return true;
	}

	bool MessagesPanel::attend(int row)
	{
		if (row < 0 || std::size_t(row) >= m_shown.size() || !m_view)
			return false;
		const std::optional<Jump> jump = jumpOf(m_shown[std::size_t(row)]->diagnostic);
		return jump && shows(m_view, *jump) && m_view->attend(jump->element);
	}

	MessagesPanel::Category MessagesPanel::categoryOf(Diagnostic::Source source)
	{
		switch (source)
		{
		case Diagnostic::Source::Erc:
			return Category::Erc;
		case Diagnostic::Source::Compile:
			return Category::Compile;
		case Diagnostic::Source::Runtime:
			return Category::Runtime;
		case Diagnostic::Source::Test:
		case Diagnostic::Source::File:
		case Diagnostic::Source::Edit:
		case Diagnostic::Source::Command:
			break;
		}
		return Category::Command;
	}

	QString MessagesPanel::messageText(const Diagnostic& diagnostic, bool withTime)
	{
		QString text;
		if (diagnostic.code == QLatin1String("command.failed"))
			text = filled(tr("%1 failed."), diagnostic.arguments);
		// A collision with a terminal of a part without a device names no device.
		else if (diagnostic.code == QLatin1String("edit.terminalCollision") && diagnostic.arguments.size() >= 2 && diagnostic.arguments[1].isEmpty())
			text = filled(tr("The terminal designation %1 is already used."), diagnostic.arguments);
		// A dangling wire whose net reaches no pin has no net name.
		else if (diagnostic.code == QLatin1String("erc.danglingWireEnd") && (diagnostic.arguments.size() < 3 || diagnostic.arguments[2].isEmpty()))
			text = tr("A wire end is not connected; its wire reaches no part.");
		// The number of live windings picks the plural form.
		else if (diagnostic.code == QLatin1String("runtime.phaseMissing"))
			text = tr("Phase loss: only %n winding(s) are live.", nullptr, diagnostic.arguments.value(0).toInt());
		else
			for (const MessageEntry& entry : kMessages)
				if (diagnostic.code == QLatin1String(entry.code))
				{
					text = filled(tr(entry.text), diagnostic.arguments);
					break;
				}
		if (text.isEmpty())
			text = diagnostic.arguments.isEmpty() ? diagnostic.code
												  : diagnostic.code + QStringLiteral(" (") + diagnostic.arguments.join(QStringLiteral(", ")) + QLatin1Char(')');
		if (withTime && diagnostic.source == Diagnostic::Source::Runtime)
			text += QLatin1Char(' ') + tr("(t = %1 s)").arg(diagnostic.time, 0, 'f', 3);
		return text;
	}

	void MessagesPanel::readFrame(const std::shared_ptr<const Frame>& frame)
	{
		if (!frame || frame->log.size() <= m_logRead)
			return;
		for (std::size_t i = m_logRead; i < frame->log.size(); ++i)
		{
			const LogEntry& entry = frame->log[i];
			if (entry.kind != LogEntry::Kind::Cleared)
				m_runtime.push_back({ entry.diagnostic, {} });
		}
		m_logRead = frame->log.size();
		if (m_runtime.size() > std::size_t(kMaxRuntimeRows))
			m_runtime.erase(m_runtime.begin(), m_runtime.end() - kMaxRuntimeRows);
		rebuild();
	}

	void MessagesPanel::rebuild()
	{
		m_shown.clear();
		for (const std::vector<Row>* group : { &m_check, &m_runtime, &m_command })
			for (const Row& row : *group)
				m_shown.push_back(&row);

		QStyle* style = QApplication::style();
		const QIcon errorIcon = style->standardIcon(QStyle::SP_MessageBoxCritical);
		const QIcon warningIcon = style->standardIcon(QStyle::SP_MessageBoxWarning);
		const QIcon infoIcon = style->standardIcon(QStyle::SP_MessageBoxInformation);
		const QString sources[] = { tr("Compile"), tr("ERC"), tr("Runtime"), tr("Command") };

		m_table->setUpdatesEnabled(false);
		m_table->clearContents();
		m_table->setRowCount(int(m_shown.size()));
		for (std::size_t i = 0; i < m_shown.size(); ++i)
		{
			const Diagnostic& diagnostic = m_shown[i]->diagnostic;
			const int row = int(i);
			QTableWidgetItem* severity = nullptr;
			switch (diagnostic.severity)
			{
			case Diagnostic::Severity::Error:
				severity = new QTableWidgetItem(errorIcon, tr("Error"));
				break;
			case Diagnostic::Severity::Warning:
				severity = new QTableWidgetItem(warningIcon, tr("Warning"));
				break;
			case Diagnostic::Severity::Info:
				severity = new QTableWidgetItem(infoIcon, tr("Info"));
				break;
			}
			severity->setData(Qt::UserRole, diagnostic.code);
			const std::optional<Jump> jump = jumpOf(diagnostic);
			severity->setData(kElementRole, qulonglong(jump ? jump->element : 0));
			m_table->setItem(row, SeverityColumn, severity);
			QTableWidgetItem* message = new QTableWidgetItem(messageText(diagnostic));
			message->setToolTip(diagnosticLine(diagnostic));
			m_table->setItem(row, MessageColumn, message);
			m_table->setItem(row, LocationColumn, new QTableWidgetItem(locationText(m_session.context().project, diagnostic)));
			m_table->setItem(row, SourceColumn, new QTableWidgetItem(sources[int(categoryOf(diagnostic.source))]));
		}
		applyFilter();
		m_table->setUpdatesEnabled(true);

		emit countsChanged(count(Diagnostic::Severity::Warning), count(Diagnostic::Severity::Error));
	}

	void MessagesPanel::applyFilter()
	{
		for (std::size_t i = 0; i < m_shown.size(); ++i)
			m_table->setRowHidden(int(i), !categoryShown(categoryOf(m_shown[i]->diagnostic.source)));
	}

	std::optional<MessagesPanel::Jump> MessagesPanel::jumpOf(const Diagnostic& diagnostic) const
	{
		const CommandContext& context = m_session.context();
		const Project& project = context.project;
		const QUuid shownBlock = m_view ? m_view->block() : context.block;
		const Id shownSheet = m_view ? m_view->sheet() : context.sheet;
		const InstancePath shownPath = m_view ? m_view->instancePath() : context.instancePath;
		for (const Diagnostic::Location& location : diagnostic.locations)
		{
			const Definition* block = project.definition(location.definition);
			if (!block || block->kind() != Definition::Kind::Block || location.element == 0)
				continue;	// a part's pins are named by the message
			// The sheet that holds the element, the shown one first; a device jumps to its first instance there.
			std::vector<const Sheet*> sheets;
			if (block->id() == shownBlock)
				if (const Sheet* shown = block->sheet(shownSheet))
					sheets.push_back(shown);
			for (const Sheet& sheet : block->sheets())
				if (std::find(sheets.begin(), sheets.end(), &sheet) == sheets.end())
					sheets.push_back(&sheet);
			for (const Sheet* sheet : sheets)
			{
				const auto& instances = sheet->instances();
				const auto& wires = sheet->wires();
				Id element = 0;
				if (std::any_of(instances.begin(), instances.end(), [&location](const Instance& instance) { return instance.id() == location.element; })
					|| std::any_of(wires.begin(), wires.end(), [&location](const Wire& wire) { return wire.id() == location.element; }))
					element = location.element;
				else if (block->device(location.element))
				{
					const auto first = std::find_if(instances.begin(), instances.end(), [&location](const Instance& instance) { return instance.device() == location.element; });
					element = first == instances.end() ? 0 : first->id();
				}
				if (element == 0)
					continue;
				Jump jump{ block->id(), sheet->id(), element, {}, false };
				if (!location.instancePath.empty())
				{
					// A runtime path counts from the simulated block: below a standalone root, its first instance leads there.
					if (!context.simulationRoot.isNull() && context.simulationRoot != project.root)
					{
						const std::vector<InstancePath> prefixes = instancePathsOf(project, context.simulationRoot);
						if (!prefixes.empty())
							jump.path = prefixes.front();
					}
					jump.path.insert(jump.path.end(), location.instancePath.begin(), location.instancePath.end());
					jump.exact = true;
				}
				else if (block->id() == shownBlock)
					jump.path = shownPath;
				return jump;
			}
		}
		return std::nullopt;
	}

	bool MessagesPanel::shows(const SheetView* view, const Jump& jump)
	{
		return view && view->block() == jump.block && view->sheet() == jump.sheet && (!jump.exact || view->instancePath() == jump.path);
	}

	QString MessagesPanel::locationText(const Project& project, const Diagnostic& diagnostic)
	{
		QStringList parts;
		for (const Diagnostic::Location& location : diagnostic.locations)
		{
			const Definition* definition = project.definition(location.definition);
			// Locations in a part (its pins) are named by the message; a block element by its tag or id.
			if (!definition || definition->kind() == Definition::Kind::Part || location.element == 0)
				continue;
			QString text;
			if (const Instance* instance = definition->instance(location.element))
				text = instance->device() != 0 ? deviceText(*definition, instance->device()) : QStringLiteral("#%1").arg(location.element);
			else if (definition->wire(location.element))
				text = tr("wire #%1").arg(location.element);
			else if (definition->device(location.element))
				text = deviceText(*definition, location.element);
			else if (const Sheet* sheet = definition->sheet(location.element))
				text = sheet->name;
			else
				text = QStringLiteral("#%1").arg(location.element);
			if (!parts.contains(text))
				parts.append(text);
		}
		return parts.join(QStringLiteral(", "));
	}
}

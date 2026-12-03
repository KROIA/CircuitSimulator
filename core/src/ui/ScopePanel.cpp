// @file ScopePanel.cpp
// @brief ScopePanel: the lanes of the session, the time window, follow-live, cursors, the cached diagram, the scope.*
// commands and the signal sources of the Properties panel (T-173).
#include "ui/ScopePanel.h"
#include "simulation/Runtime.h"
#include "simulation/SimulationRunner.h"
#include "file/SafeWrite.h"
#include "ui/ExportTools.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDrag>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

		constexpr double kGrabPixels = 4.0;		// px around a cursor line that drags it
		constexpr int kScrollSteps = 10;		// wheel notches per window width
		constexpr int kPresetWindows = 5;		// the window box's fixed entries (1 s .. All); a Custom entry follows
		const char* const kSourceName = "scope.signalSource";

		CommandResult failure(std::vector<Diagnostic> diagnostics)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics = std::move(diagnostics);
			return result;
		}

		CommandResult badArgument(const QString& command, const QString& argument)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Command;
			diagnostic.code = QStringLiteral("command.badArgument");
			diagnostic.arguments = QStringList{ command, argument };
			return failure({ diagnostic });
		}

		QString seconds(double time)
		{
			return QLocale().toString(std::abs(time) < 1e-9 ? 0.0 : time, 'f', 3) + QStringLiteral(" s");
		}

		// The block a notation is resolved in: the simulated one, else the root.
		QUuid rootOf(const CommandContext& context)
		{
			return context.simulating() && !context.simulationRoot.isNull() ? context.simulationRoot : context.project.root;
		}

		bool traced(const SignalRef& ref)
		{
			return ref.sampled();
		}

		// One lane: the same ref, or two refs of the same net (T-232: a lane saved by a wire of a net that has a net label now).
		bool sameLane(const Project& project, const QUuid& root, const SignalRef& a, const SignalRef& b)
		{
			if (a == b)
				return true;
			if (a.kind != SignalRef::Kind::Net || b.kind != SignalRef::Kind::Net || a.path != b.path)
				return false;
			const std::optional<SignalRef> net = netSignal(project, root, a.path, a.instance);
			return net && net == netSignal(project, root, b.path, b.instance);
		}

		// scope.unsupportedSignal (T-231): `names` (notations, joined by ", ") are analog and cannot be shown.
		Diagnostic unsupported(const QString& names, Diagnostic::Severity severity)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Command;
			diagnostic.severity = severity;
			diagnostic.code = QStringLiteral("scope.unsupportedSignal");
			diagnostic.arguments = QStringList{ names };
			return diagnostic;
		}

		// A saved lane (Project::scope, T-174) and the reference it stands for: the same ids.
		const std::pair<ScopeTrace::Kind, SignalRef::Kind> kTraceKinds[] = {
			{ ScopeTrace::Kind::Signal, SignalRef::Kind::Signal },
			{ ScopeTrace::Kind::Command, SignalRef::Kind::Command },
			{ ScopeTrace::Kind::Potential, SignalRef::Kind::Potential },
			{ ScopeTrace::Kind::Current, SignalRef::Kind::Current },
			{ ScopeTrace::Kind::Measure, SignalRef::Kind::Measure },
			{ ScopeTrace::Kind::Net, SignalRef::Kind::Net } };

		SignalRef refOf(const ScopeTrace& trace)
		{
			SignalRef ref;
			ref.path = trace.path;
			for (const auto& [saved, kind] : kTraceKinds)
				if (saved == trace.kind)
					ref.kind = kind;
			ref.device = trace.device;
			ref.instance = trace.instance;
			ref.pin = trace.pin;
			ref.name = trace.name;
			return ref;
		}

		ScopeTrace traceOf(const SignalRef& ref)
		{
			ScopeTrace trace;
			trace.path = ref.path;
			for (const auto& [saved, kind] : kTraceKinds)
				if (kind == ref.kind)
					trace.kind = saved;
			trace.device = ref.device;
			trace.instance = ref.instance;
			trace.pin = ref.pin;
			trace.name = ref.name;
			return trace;
		}

		// A Properties live row as a source of a signal: its notation, the menu's session, and the drag.
		class SignalSource : public QObject
		{
		public:
			SignalSource(QWidget* widget, ProjectSession& session, const QString& notation)
				: QObject(widget)
				, session(session)
				, notation(notation)
			{
				setObjectName(QString::fromLatin1(kSourceName));
				widget->installEventFilter(this);
			}

			ProjectSession& session;
			QString notation;

		protected:
			bool eventFilter(QObject* watched, QEvent* event) override
			{
				QWidget* widget = qobject_cast<QWidget*>(watched);
				if (!widget)
					return false;
				if (event->type() == QEvent::MouseButtonPress)
				{
					const QMouseEvent* press = static_cast<QMouseEvent*>(event);
					if (press->button() == Qt::LeftButton)
					{
						m_pressAt = press->position().toPoint();
						return true;	// taken, so the moves come here (a label passes a press on to its parent)
					}
				}
				else if (event->type() == QEvent::MouseMove && m_pressAt)
				{
					const QMouseEvent* move = static_cast<QMouseEvent*>(event);
					if (!(move->buttons() & Qt::LeftButton))
						m_pressAt.reset();
					else if ((move->position().toPoint() - *m_pressAt).manhattanLength() >= QApplication::startDragDistance())
					{
						m_pressAt.reset();
						QDrag* drag = new QDrag(widget);
						QMimeData* data = new QMimeData;
						data->setData(QString::fromLatin1(ScopePanel::kMimeType), notation.toUtf8());
						data->setText(notation);
						drag->setMimeData(data);
						drag->exec(Qt::CopyAction);
						return true;
					}
				}
				else if (event->type() == QEvent::MouseButtonRelease)
					m_pressAt.reset();
				return false;
			}

		private:
			std::optional<QPoint> m_pressAt;
		};
	}

	// ---- ScopePanel ----------------------------------------------------------------

	ScopePanel::ScopePanel(ActionHub& hub, QWidget* parent)
		: QWidget(parent)
		, m_hub(hub)
	{
		setObjectName(QStringLiteral("scope"));
		registerCommands();

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(4, 4, 4, 4);
		layout->setSpacing(4);
		QHBoxLayout* tools = new QHBoxLayout;
		QLabel* windowLabel = new QLabel(tr("&Window:"), this);
		m_windowBox = new QComboBox(this);
		m_windowBox->setObjectName(QStringLiteral("scope.window"));
		for (const double width : { 1.0, 5.0, 10.0, 60.0 })
			m_windowBox->addItem(tr("%1 s").arg(QLocale().toString(width)), width);
		m_windowBox->addItem(tr("All"), 0.0);
		m_windowBox->setCurrentIndex(2);
		windowLabel->setBuddy(m_windowBox);
		m_followBox = new QCheckBox(tr("&Follow"), this);
		m_followBox->setObjectName(QStringLiteral("scope.follow"));
		m_followBox->setToolTip(tr("The window ends at the latest time; scrolling turns this off."));
		m_followBox->setChecked(true);
		m_showAll = new QAction(tr("Show All"), this);
		m_showAll->setObjectName(QStringLiteral("scope.showAll"));
		m_showAll->setToolTip(tr("Shows the whole recorded time (Ctrl+0). Ctrl+wheel over the diagram zooms the time."));
		m_showAll->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
		m_showAll->setShortcutContext(Qt::WidgetWithChildrenShortcut);
		addAction(m_showAll);
		connect(m_showAll, &QAction::triggered, this, [this]() { setTimeWindow(0.0); });
		QToolButton* showAllButton = new QToolButton(this);
		showAllButton->setObjectName(QStringLiteral("scope.showAllButton"));
		showAllButton->setDefaultAction(m_showAll);
		m_readout = new QLabel(this);
		m_readout->setObjectName(QStringLiteral("scope.readout"));
		m_hover = new QLabel(this);
		m_hover->setObjectName(QStringLiteral("scope.hover"));
		tools->addWidget(windowLabel);
		tools->addWidget(m_windowBox);
		tools->addWidget(showAllButton);
		tools->addWidget(m_followBox);
		tools->addSpacing(12);
		tools->addWidget(m_readout);
		tools->addSpacing(12);
		tools->addWidget(m_hover, 1);
		for (const char* id : { "scope.export", "scope.clear" })
		{
			QToolButton* button = new QToolButton(this);
			button->setObjectName(QString::fromLatin1(id) + QStringLiteral("Button"));
			button->setDefaultAction(m_hub.action(QString::fromLatin1(id)));
			button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
			tools->addWidget(button);
		}
		layout->addLayout(tools);

		QSplitter* splitter = new QSplitter(Qt::Horizontal, this);
		splitter->setObjectName(QStringLiteral("scope.splitter"));
		QWidget* left = new QWidget(splitter);
		QVBoxLayout* leftLayout = new QVBoxLayout(left);
		leftLayout->setContentsMargins(0, 0, 0, 0);
		leftLayout->setSpacing(2);
		m_table = new QTreeWidget(left);
		m_table->setObjectName(QStringLiteral("scope.lanes"));
		m_table->setHeaderLabels({ tr("Signal"), tr("Cursor 1"), tr("Cursor 2") });
		m_table->setRootIsDecorated(false);
		m_table->setUniformRowHeights(true);
		m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);	// only the name, by F2 or a double click
		connect(m_table, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int column) {
			if (column == 0)
				m_table->editItem(item, 0);
		});
		connect(m_table, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
			const int row = m_table->indexOfTopLevelItem(item);
			if (m_updatingTable || column != 0 || row < 0 || row >= int(m_lanes.size()))
				return;
			const Lane& lane = m_lanes[std::size_t(row)];
			const QString text = item->text(0).trimmed();
			if (text != lane.shownName())
				m_hub.run(QStringLiteral("scope.alias"), { { QStringLiteral("signal"), lane.notation }, { QStringLiteral("alias"), text } });
			updateTable();	// the name shown, also after a refusal
		});
		m_table->setAcceptDrops(true);
		m_table->viewport()->setAcceptDrops(true);
		m_table->installEventFilter(this);
		m_table->viewport()->installEventFilter(this);
		leftLayout->addWidget(m_table, 1);
		QHBoxLayout* laneButtons = new QHBoxLayout;
		struct LaneButton
		{
			const char* name;
			QString text;
			QString tip;
		};
		const LaneButton buttons[] = { { "scope.lanes.up", tr("Up"), tr("Moves the lane up.") },
									   { "scope.lanes.down", tr("Down"), tr("Moves the lane down.") },
									   { "scope.lanes.remove", tr("Remove"), tr("Removes the lane from the scope.") } };
		for (const LaneButton& entry : buttons)
		{
			QToolButton* button = new QToolButton(left);
			button->setObjectName(QString::fromLatin1(entry.name));
			button->setText(entry.text);
			button->setToolTip(entry.tip);
			laneButtons->addWidget(button);
			const QString name = QString::fromLatin1(entry.name);
			connect(button, &QToolButton::clicked, this, [this, name]() {
				const int row = m_table->indexOfTopLevelItem(m_table->currentItem());
				if (row < 0)
					return;
				if (name.endsWith(QLatin1String("remove")))
					m_hub.run(QStringLiteral("scope.remove"), { { QStringLiteral("signal"), m_lanes[std::size_t(row)].notation } });
				else
					moveLane(row, name.endsWith(QLatin1String("up")) ? row - 1 : row + 1);
			});
		}
		laneButtons->addStretch(1);
		leftLayout->addLayout(laneButtons);

		QWidget* right = new QWidget(splitter);
		QVBoxLayout* rightLayout = new QVBoxLayout(right);
		rightLayout->setContentsMargins(0, 0, 0, 0);
		rightLayout->setSpacing(0);
		m_scrollArea = new QScrollArea(right);
		m_scrollArea->setObjectName(QStringLiteral("scope.area"));
		m_scrollArea->setWidgetResizable(true);
		m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		m_diagram = new ScopeDiagram(*this);
		m_scrollArea->setWidget(m_diagram);
		rightLayout->addWidget(m_scrollArea, 1);
		m_scroll = new QScrollBar(Qt::Horizontal, right);
		m_scroll->setObjectName(QStringLiteral("scope.scroll"));
		rightLayout->addWidget(m_scroll);
		splitter->addWidget(left);
		splitter->addWidget(right);
		splitter->setStretchFactor(0, 0);
		splitter->setStretchFactor(1, 1);
		splitter->setSizes({ 260, 900 });
		layout->addWidget(splitter, 1);

		m_timer = new QTimer(this);
		m_timer->setSingleShot(true);
		connect(m_timer, &QTimer::timeout, this, &ScopePanel::render);
		connect(m_windowBox, &QComboBox::currentIndexChanged, this, [this]() { setTimeWindow(m_windowBox->currentData().toDouble()); });
		connect(m_followBox, &QCheckBox::toggled, this, [this](bool on) { setFollow(on); });
		connect(m_scroll, &QScrollBar::valueChanged, this, [this](int value) {
			if (m_updatingScroll)
				return;
			m_from = value / 1000.0;
			setFollow(false);
			scheduleRender();
		});
		ProjectSession& session = m_hub.session();
		connect(&session, &ProjectSession::framePublished, this, [this](const std::shared_ptr<const Frame>& frame) { readFrame(frame); });
		connect(&session, &ProjectSession::commandFinished, this, [this](const QString& id, bool ok) {
			// Another project: the lanes named its parts; its own saved lanes come instead (T-174).
			if (ok && (id == QLatin1String("file.open") || id == QLatin1String("file.new") || id == QLatin1String("file.close")))
			{
				m_frame.reset();
				m_model.reset();
				restoreSaved();
			}
		});
		// Undo and redo of scope.alias change the saved aliases (T-229).
		connect(&session, &ProjectSession::documentChanged, this, [this]() {
			readAliases();
			followNets();
			followSelection();
		});
		// T-232: the lanes of the selected wires' nets are highlighted.
		connect(&session, &ProjectSession::selectionChanged, this, [this]() { followSelection(); });
		connect(&session, &ProjectSession::modeChanged, this, [this]() { followSelection(); });
		restoreSaved();
	}

	std::optional<InstancePath> ScopePanel::scopePath(const CommandContext& context, const QUuid& block, const InstancePath& path)
	{
		if (context.simulating())
			return livePath(context, block, path);
		if (context.project.root.isNull() || blockAtPath(context.project, context.project.root, path) != block)
			return std::nullopt;
		return path;
	}

	QString ScopePanel::netNotation(const CommandContext& context, const QUuid& block, const InstancePath& path, Id element)
	{
		const std::optional<InstancePath> at = scopePath(context, block, path);
		if (!at)
			return {};
		const QUuid root = rootOf(context);
		const std::optional<SignalRef> ref = netSignal(context.project, root, *at, element);
		if (!ref || !scopeable(context.project, root, *ref))
			return {};
		return signalToText(context.project, root, *ref);
	}

	std::vector<int> ScopePanel::highlightedLanes() const
	{
		std::vector<int> lanes;
		for (std::size_t k = 0; k < m_lanes.size(); ++k)
			if (m_lanes[k].highlighted)
				lanes.push_back(int(k));
		return lanes;
	}

	void ScopePanel::followNets()
	{
		const CommandContext& context = m_hub.session().context();
		if (context.project.root.isNull())
			return;
		const QUuid root = rootOf(context);
		bool changed = false;
		for (Lane& lane : m_lanes)
		{
			if (lane.ref.kind != SignalRef::Kind::Net)
				continue;
			const SignalLookup named = signalFromText(context.project, root, lane.notation);
			if (named.ok() && named.ref == lane.ref)
				continue;	// still names it
			const QString text = signalToText(context.project, root, lane.ref);
			if (text.isEmpty() || text == lane.notation)
				continue;	// the net is gone: the lane stays, without points
			lane.notation = text;
			changed = true;
		}
		if (!changed)
			return;
		updateTable();
		scheduleRender();
	}

	void ScopePanel::followSelection()
	{
		const CommandContext& context = m_hub.session().context();
		const QUuid root = rootOf(context);
		std::vector<SignalRef> nets;
		if (!context.project.root.isNull())
			if (const std::optional<InstancePath> path = scopePath(context, context.block, context.instancePath))
				for (Id id : context.selection)
					if (const std::optional<SignalRef> net = netSignal(context.project, root, *path, id))
						nets.push_back(*net);
		bool changed = false;
		for (Lane& lane : m_lanes)
		{
			bool on = false;
			if (!nets.empty() && lane.ref.kind == SignalRef::Kind::Net)
			{
				// By the net's ref now (the lane may name it by another of its elements).
				const std::optional<SignalRef> net = netSignal(context.project, root, lane.ref.path, lane.ref.instance);
				on = net && std::find(nets.begin(), nets.end(), *net) != nets.end();
			}
			if (on != lane.highlighted)
			{
				lane.highlighted = on;
				changed = true;
			}
		}
		if (!changed)
			return;
		updateTable();
		scheduleRender();
	}

	void ScopePanel::restoreSaved()
	{
		const CommandContext& context = m_hub.session().context();
		const ProjectScope saved = context.project.scope;
		m_restoring = true;
		m_lanes.clear();
		m_hidden.clear();
		m_hiddenNames.clear();
		m_cursors[0].reset();
		m_cursors[1].reset();
		for (const ScopeTrace& trace : saved.traces)
		{
			const SignalRef ref = refOf(trace);
			const QString text = context.project.root.isNull() ? QString() : signalToText(context.project, context.project.root, ref);
			if (text.isEmpty()
				|| std::any_of(m_lanes.begin(), m_lanes.end(), [&](const Lane& lane) { return sameLane(context.project, context.project.root, lane.ref, ref); }))
				continue;	// its part is gone (or a duplicate): skipped, and dropped at the next change
			if (!scopeable(context.project, context.project.root, ref))
			{
				// An analog lane (T-231): not shown, kept in the project.
				m_hidden.push_back(trace);
				m_hiddenNames.append(text);
				continue;
			}
			m_lanes.push_back({ text, ref, trace.alias });
		}
		setTimeWindow(saved.window);
		lanesChanged();
		m_restoring = false;
	}

	void ScopePanel::storeSaved()
	{
		if (m_restoring)
			return;
		ProjectSession& session = m_hub.session();
		const Project& project = session.context().project;
		if (project.root.isNull())
			return;
		ProjectScope scope = project.scope;	// keeps unknown keys
		scope.traces.clear();
		for (const Lane& lane : m_lanes)
			if (const std::optional<ScopeTrace> trace = savedTraceOf(lane))
				scope.traces.push_back(*trace);
		scope.traces.insert(scope.traces.end(), m_hidden.begin(), m_hidden.end());	// T-231: kept, not shown
		scope.window = m_window;
		session.setScope(scope);	// a change makes the document modified, without an undo step (I-041)
	}

	std::optional<ScopeTrace> ScopePanel::savedTraceOf(const Lane& lane) const
	{
		// By the project's root, also while a block runs standalone (the lane's ref is then relative to that block).
		const Project& project = m_hub.session().context().project;
		if (project.root.isNull())
			return std::nullopt;
		const SignalLookup lookup = signalFromText(project, project.root, lane.notation);
		if (!lookup.ok())
			return std::nullopt;
		ScopeTrace trace = traceOf(lookup.ref);
		trace.alias = lane.alias;
		return trace;
	}

	void ScopePanel::readAliases()
	{
		const Project& project = m_hub.session().context().project;
		bool changed = false;
		for (Lane& lane : m_lanes)
		{
			const std::optional<ScopeTrace> wanted = savedTraceOf(lane);
			if (!wanted)
				continue;
			for (const ScopeTrace& trace : project.scope.traces)
				if (trace.sameSignal(*wanted) && trace.alias != lane.alias)
				{
					lane.alias = trace.alias;
					changed = true;
				}
		}
		if (!changed)
			return;
		updateTable();
		scheduleRender();
	}

	int ScopePanel::laneIndex(const QString& signal) const
	{
		const CommandContext& context = m_hub.session().context();
		const SignalLookup lookup = signalFromText(context.project, rootOf(context), signal);
		for (std::size_t k = 0; k < m_lanes.size(); ++k)
			if (m_lanes[k].notation.compare(signal, Qt::CaseInsensitive) == 0 || (lookup.ok() && m_lanes[k].ref == lookup.ref))
				return int(k);
		return -1;
	}

	ScopePanel::~ScopePanel() = default;

	void ScopePanel::registerCommands()
	{
		CommandRegistry& registry = m_hub.session().registry();
		const unsigned anyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;
		const auto projectOpen = [](const CommandContext& context) { return !context.project.root.isNull(); };
		const auto hasLanes = [this](const CommandContext&) { return !m_lanes.empty(); };

		registry.add({ QStringLiteral("scope.add"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Adds a logic or boolean signal to the Scope panel as a lane, e.g. K1.output, M1.mode or a logic pin K2.OUT; it shows the panel. Analog signals are refused.")),
					   { { QStringLiteral("signal"), Type::Text, true, QStringLiteral("notation, e.g. K1.output") } }, anyMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Add to Scope")), {}, QStringLiteral(":/icons/commands/scope.add.svg") },
					 projectOpen, [this](CommandContext&, const QVariantMap& args) {
						 std::vector<Diagnostic> problems;
						 if (!addSignal(args.value(QStringLiteral("signal")).toString().trimmed(), &problems))
							 return failure(problems);
						 CommandResult result;
						 result.data = m_lanes.back().notation;
						 for (const Lane& lane : m_lanes)	// an existing lane: its notation
							 if (lane.notation.compare(args.value(QStringLiteral("signal")).toString().trimmed(), Qt::CaseInsensitive) == 0)
								 result.data = lane.notation;
						 emit signalAdded(result.data.toString());
						 return result;
					 });
		registry.add({ QStringLiteral("scope.remove"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Removes a lane from the Scope panel.")),
					   { { QStringLiteral("signal"), Type::Text, true, QStringLiteral("notation of a lane") } }, anyMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Remove from Scope")), {}, {} },
					 hasLanes, [this](CommandContext&, const QVariantMap& args) {
						 if (!removeSignal(args.value(QStringLiteral("signal")).toString().trimmed()))
							 return badArgument(QStringLiteral("scope.remove"), QStringLiteral("signal"));
						 return CommandResult();
					 });
		registry.add({ QStringLiteral("scope.clear"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Removes every lane and both cursors from the Scope panel.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Clear Scope")), {}, QStringLiteral(":/icons/commands/scope.clear.svg") },
					 [this](const CommandContext&) { return !m_lanes.empty() || !m_hidden.empty(); },	// hidden lanes too (T-231)
					 [this](CommandContext&, const QVariantMap&) {
						 clear();
						 return CommandResult();
					 });
		registry.add({ QStringLiteral("scope.alias"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the name a Scope lane shows instead of its notation, also in the exports; an empty alias shows the notation again.")),
					   { { QStringLiteral("signal"), Type::Text, true, QStringLiteral("notation of a lane") },
						 { QStringLiteral("alias"), Type::Text, false, QStringLiteral("the lane's name; empty: the notation") } },
					   anyMode | CommandFlag::ChangesDocument, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Rename Scope Lane")), {}, {} },
					 hasLanes, [this](CommandContext& context, const QVariantMap& args) {
						 const int index = laneIndex(args.value(QStringLiteral("signal")).toString().trimmed());
						 if (index < 0)
							 return badArgument(QStringLiteral("scope.alias"), QStringLiteral("signal"));
						 Lane& lane = m_lanes[std::size_t(index)];
						 QString alias = args.value(QStringLiteral("alias")).toString().trimmed();
						 if (alias == lane.notation)
							 alias.clear();
						 if (alias == lane.alias)
							 return CommandResult();
						 // The saved lane takes the alias now; the session makes the change one undo step.
						 const std::optional<ScopeTrace> before = savedTraceOf(lane);
						 lane.alias = alias;
						 CommandResult result;
						 if (before)
						 {
							 ScopeTrace after = *before;
							 after.alias = alias;
							 for (ScopeTrace& trace : context.project.scope.traces)
								 if (trace.sameSignal(after))
								 {
									 trace.alias = alias;
									 result.project.scopeAlias = ProjectChange::Swap<ScopeTrace>{ *before, after };
								 }
						 }
						 if (!result.project.scopeAlias)
							 storeSaved();	// a lane not saved yet: no undo step
						 updateTable();
						 scheduleRender();
						 return result;
					 });
		registry.add({ QStringLiteral("scope.export"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Writes the Scope panel's lanes, time window and cursors as a timing diagram (SVG, PNG) or a table (CSV).")),
					   { { QStringLiteral("file"), Type::Text, false, QStringLiteral(".svg, .png or .csv; default: ask") } }, anyMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export Scope")), {}, QStringLiteral(":/icons/commands/scope.export.svg") },
					 hasLanes, [this](CommandContext&, const QVariantMap& args) {
						 const QString path = args.value(QStringLiteral("file")).toString();
						 if (!isTimingFile(path))
							 return badArgument(QStringLiteral("scope.export"), QStringLiteral("file"));
						 Diagnostic error;
						 if (!exportTo(path, error))
							 return failure({ error });
						 CommandResult result;
						 result.data = path;
						 return result;
					 });
		m_hub.setHandler(QStringLiteral("scope.export"), [this](bool) {
			const QString suggested = suggestedExportFile(m_hub.session().context(), QStringLiteral("-timing.svg"));
			const QString path = m_prompt ? m_prompt(suggested)
										  : QFileDialog::getSaveFileName(window(), tr("Export Scope"), suggested,
																		 tr("SVG image (*.svg);;PNG image (*.png);;CSV table (*.csv)"));
			if (!path.isEmpty())
				m_hub.run(QStringLiteral("scope.export"), { { QStringLiteral("file"), path } });
		});
	}

	QStringList ScopePanel::signalNames() const
	{
		QStringList names;
		for (const Lane& lane : m_lanes)
			names.append(lane.notation);
		return names;
	}

	bool ScopePanel::addSignal(const QString& notation, std::vector<Diagnostic>* problems)
	{
		const CommandContext& context = m_hub.session().context();
		const QUuid root = rootOf(context);
		const SignalLookup lookup = signalFromText(context.project, root, notation);
		if (!lookup.ok())
		{
			if (problems)
				*problems = lookup.diagnostics;
			return false;
		}
		const QString text = signalToText(context.project, root, lookup.ref);
		if (!scopeable(context.project, root, lookup.ref))
		{
			if (problems)
				*problems = { unsupported(text.isEmpty() ? notation : text, Diagnostic::Severity::Error) };
			return false;
		}
		if (std::any_of(m_lanes.begin(), m_lanes.end(), [&](const Lane& lane) { return sameLane(context.project, root, lane.ref, lookup.ref); }))
			return true;
		m_lanes.push_back({ text.isEmpty() ? notation : text, lookup.ref, {} });
		// A potential or a current is recorded from now on (T-172); the runner's latest frame has its trace at once.
		if (traced(lookup.ref) && context.runner && context.runner->addTrace(lookup.ref))
			m_frame = context.runner->frame();
		lanesChanged();
		return true;
	}

	bool ScopePanel::removeSignal(const QString& notation)
	{
		const int index = laneIndex(notation);
		if (index < 0)
			return false;
		m_lanes.erase(m_lanes.begin() + index);
		lanesChanged();
		return true;
	}

	void ScopePanel::moveLane(int from, int to)
	{
		const int count = int(m_lanes.size());
		if (from < 0 || from >= count || to < 0 || to >= count || from == to)
			return;
		const Lane lane = m_lanes[std::size_t(from)];
		m_lanes.erase(m_lanes.begin() + from);
		m_lanes.insert(m_lanes.begin() + to, lane);
		lanesChanged();
		m_table->setCurrentItem(m_table->topLevelItem(to));
	}

	void ScopePanel::clear()
	{
		m_lanes.clear();
		m_hidden.clear();	// T-231: the hidden lanes go too
		m_hiddenNames.clear();
		m_cursors[0].reset();
		m_cursors[1].reset();
		lanesChanged();
	}

	std::optional<Diagnostic> ScopePanel::hiddenNotice() const
	{
		if (m_hiddenNames.isEmpty())
			return std::nullopt;
		return unsupported(m_hiddenNames.join(QStringLiteral(", ")), Diagnostic::Severity::Info);
	}

	void ScopePanel::setTimeWindow(double seconds)
	{
		const double width = std::max(0.0, seconds);
		if (width == m_window)
			return;
		if (!m_follow)
			m_from = view().from;	// the window keeps its start
		m_window = width;
		// A preset entry, else the Custom entry after them (T-229), there only while it is the window.
		const QSignalBlocker blocker(m_windowBox);
		int index = -1;
		for (int k = 0; k < kPresetWindows && index < 0; ++k)
			if (m_windowBox->itemData(k).toDouble() == width)
				index = k;
		if (index < 0)
		{
			if (m_windowBox->count() == kPresetWindows)
				m_windowBox->addItem(QString());
			index = kPresetWindows;
			m_windowBox->setItemText(index, tr("Custom (%1)").arg(TraceRenderer::durationText(width)));
			m_windowBox->setItemData(index, width);
		}
		m_windowBox->setCurrentIndex(index);
		if (index < kPresetWindows && m_windowBox->count() > kPresetWindows)
			m_windowBox->removeItem(kPresetWindows);
		storeSaved();
		scheduleRender();
	}

	void ScopePanel::zoomAt(double time, double factor)
	{
		const double end = endTime();
		if (end <= 0 || !(factor > 0))
			return;
		const TimingView shown = view();
		const TraceRenderer::Zoom zoom = TraceRenderer::zoomTime(shown.from, shown.to - shown.from, time, factor, end);
		setFollow(false);
		setTimeWindow(zoom.width);
		m_from = zoom.from;
		scheduleRender();
	}

	QStringList ScopePanel::aliases() const
	{
		QStringList result;
		for (const Lane& lane : m_lanes)
			result.append(lane.alias);
		return result;
	}

	void ScopePanel::setFollow(bool on)
	{
		if (on == m_follow)
			return;
		if (!on)
			m_from = view().from;
		m_follow = on;
		const QSignalBlocker blocker(m_followBox);
		m_followBox->setChecked(on);
		scheduleRender();
	}

	double ScopePanel::endTime() const
	{
		return m_frame ? m_frame->time : 0.0;
	}

	TimingView ScopePanel::view() const
	{
		TimingView result;
		const double end = endTime();
		result.end = end;
		if (m_window <= 0)
		{
			result.from = 0.0;
			result.to = end > 0 ? end : 1.0;
		}
		else if (m_follow)
		{
			result.to = std::max(m_window, end);
			result.from = result.to - m_window;
		}
		else
		{
			result.from = std::clamp(m_from, 0.0, std::max(0.0, end - m_window));
			result.to = result.from + m_window;
		}
		for (const std::optional<double>& cursor : m_cursors)
			result.cursors.push_back(cursor ? *cursor : std::nan(""));
		return result;
	}

	std::optional<double> ScopePanel::cursor(int index) const
	{
		return index == 0 || index == 1 ? m_cursors[index] : std::nullopt;
	}

	void ScopePanel::setCursor(int index, std::optional<double> time)
	{
		if (index != 0 && index != 1)
			return;
		m_cursors[index] = time;
		updateTable();
		updateReadout();
		m_diagram->update();
	}

	double ScopePanel::snappedTime(double x) const
	{
		const double time = m_layout.timeAt(x);
		const double perPixel = (m_layout.to - m_layout.from) / std::max(1.0, m_layout.plot.width());
		const std::optional<double> change = m_renderer ? m_renderer->nearestChange(time, kSnapPixels * perPixel) : std::nullopt;
		return std::clamp(change ? *change : time, 0.0, std::max(0.0, endTime()));
	}

	std::optional<double> ScopePanel::delta() const
	{
		if (!m_cursors[0] || !m_cursors[1])
			return std::nullopt;
		return *m_cursors[1] - *m_cursors[0];
	}

	std::vector<TimingLane> ScopePanel::timingLanes() const
	{
		std::vector<TimingLane> lanes;
		for (const Lane& lane : m_lanes)
		{
			if (m_frame)
				lanes.push_back(timingLane(*m_frame, lane.ref, lane.shownName()));
			else
				lanes.push_back({ lane.shownName(), {}, {}, {} });
		}
		return lanes;
	}

	bool ScopePanel::exportTo(const QString& path, Diagnostic& error) const
	{
		if (!isTimingFile(path))
		{
			error = Diagnostic();
			error.source = Diagnostic::Source::File;
			error.code = QStringLiteral("file.writeFailed");
			error.arguments = QStringList{ path, QStringLiteral("unsupported format") };
			return false;
		}
		return writeFileBytes(path, timingFileBytes(path, timingLanes(), view(), TraceRenderer::kExportWidth), error);
	}

	void ScopePanel::setTheme(Theme::Kind kind)
	{
		m_theme = kind;
		scheduleRender();
	}

	void ScopePanel::readFrame(const std::shared_ptr<const Frame>& frame)
	{
		if (!frame || !frame->model)
			return;
		m_frame = frame;
		if (frame->model != m_model)
		{
			m_model = frame->model;	// a new run
			resolveLanes();
		}
		scheduleRender();
	}

	void ScopePanel::resolveLanes()
	{
		const CommandContext& context = m_hub.session().context();
		const QUuid root = rootOf(context);
		for (Lane& lane : m_lanes)
		{
			const SignalLookup lookup = signalFromText(context.project, root, lane.notation);
			if (!lookup.ok())
				continue;	// the lane stays, without points
			lane.ref = lookup.ref;
			if (traced(lane.ref) && context.runner && context.runner->addTrace(lane.ref))
				m_frame = context.runner->frame();
		}
	}

	void ScopePanel::lanesChanged()
	{
		storeSaved();
		followSelection();	// a new lane of a selected wire's net (T-232)
		updateTable();
		m_hub.refresh();	// scope.clear and scope.export follow the lanes
		scheduleRender();
	}

	void ScopePanel::scheduleRender()
	{
		m_dirty = true;
		if (!m_timer->isActive())
			m_timer->start(kRepaintInterval);
	}

	void ScopePanel::refresh()
	{
		m_timer->stop();
		m_dirty = true;
		render();
	}

	void ScopePanel::showEvent(QShowEvent* event)
	{
		QWidget::showEvent(event);
		if (m_dirty)
			scheduleRender();
	}

	void ScopePanel::render()
	{
		// Hidden: nothing to draw; the show renders (D-038: a hidden panel costs nothing per frame).
		if (!isVisible() && sender() == m_timer)
			return;
		CS_UI_PROFILING_BLOCK("scope diagram", CS_COLOR_STAGE_1);
		m_dirty = false;
		std::vector<TimingLane> lanes = timingLanes();
		for (std::size_t k = 0; k < lanes.size() && k < m_lanes.size(); ++k)
			lanes[k].highlighted = m_lanes[k].highlighted;	// the panel only, not the exports (T-232)
		m_renderer = std::make_unique<TraceRenderer>(std::move(lanes), m_theme);
		m_diagram->setMinimumHeight(m_renderer->preferredHeight());
		const QSize size = m_diagram->size().expandedTo(QSize(1, 1));
		TimingView shown = view();
		shown.cursors.clear();	// drawn over the image
		m_layout = m_renderer->layout(QSizeF(size), shown);
		const qreal ratio = m_diagram->devicePixelRatioF();
		QImage image(size * ratio, QImage::Format_ARGB32_Premultiplied);
		image.setDevicePixelRatio(ratio);
		QPainter painter(&image);
		m_renderer->paint(painter, QSizeF(size), shown);
		painter.end();
		m_diagram->m_image = image;
		++m_renders;
		m_diagram->update();
		updateTable();
		updateReadout();
		updateScrollBar();
	}

	void ScopePanel::updateTable()
	{
		m_updatingTable = true;
		if (m_table->topLevelItemCount() != int(m_lanes.size()))
		{
			const int current = m_table->indexOfTopLevelItem(m_table->currentItem());
			m_table->clear();
			for (std::size_t k = 0; k < m_lanes.size(); ++k)
				(new QTreeWidgetItem(m_table))->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable);
			if (current >= 0 && current < m_table->topLevelItemCount())
				m_table->setCurrentItem(m_table->topLevelItem(current));
		}
		const bool current = m_renderer && m_renderer->lanes().size() == m_lanes.size();
		for (std::size_t k = 0; k < m_lanes.size(); ++k)
		{
			QTreeWidgetItem* item = m_table->topLevelItem(int(k));
			item->setText(0, m_lanes[k].shownName());
			item->setToolTip(0, m_lanes[k].notation);
			// T-232: the lane of the selected wire's net.
			QFont font = item->font(0);
			font.setBold(m_lanes[k].highlighted);
			QColor tint = m_table->palette().color(QPalette::Highlight);
			tint.setAlpha(64);
			for (int c = 0; c < 3; ++c)
			{
				item->setFont(c, font);
				item->setBackground(c, m_lanes[k].highlighted ? QBrush(tint) : QBrush());
			}
			for (int c = 0; c < 2; ++c)
				item->setText(c + 1, current && m_cursors[c] ? m_renderer->valueText(k, *m_cursors[c]) : QString());
		}
		m_updatingTable = false;
	}

	void ScopePanel::updateReadout()
	{
		QStringList parts;
		for (int c = 0; c < 2; ++c)
			if (m_cursors[c])
				parts.append(tr("%1: %2").arg(c + 1).arg(seconds(*m_cursors[c])));
		if (const std::optional<double> distance = delta())
			parts.append(TraceRenderer::deltaText(*distance));	// with 1/Δt (T-229)
		m_readout->setText(parts.isEmpty() ? tr("Click: cursor 1, Shift+click: cursor 2") : parts.join(QStringLiteral("   ")));
	}

	void ScopePanel::updateScrollBar()
	{
		const TimingView shown = view();
		m_updatingScroll = true;
		m_scroll->setVisible(m_window > 0);
		m_scroll->setRange(0, int(std::lround(std::max(0.0, shown.end - m_window) * 1000)));
		m_scroll->setPageStep(int(std::lround(m_window * 1000)));
		m_scroll->setSingleStep(std::max(1, int(std::lround(m_window * 1000 / kScrollSteps))));
		m_scroll->setValue(int(std::lround(shown.from * 1000)));
		m_updatingScroll = false;
	}

	void ScopePanel::showHover(double x, double y)
	{
		if (!m_renderer || x < m_layout.plot.left() || x > m_layout.plot.right())
		{
			m_hover->clear();
			return;
		}
		const double time = m_layout.timeAt(x);
		QString text = seconds(time);
		const int lane = m_layout.laneAt(y);
		if (lane >= 0 && std::size_t(lane) < m_renderer->lanes().size() && time <= endTime())
			text += QStringLiteral(" · ") + m_renderer->lanes()[std::size_t(lane)].name + QStringLiteral(" = ") + m_renderer->valueText(std::size_t(lane), time);
		m_hover->setText(text);
	}

	QMenu* ScopePanel::diagramMenu(const QPointF& position)
	{
		QMenu* menu = new QMenu(m_diagram);
		menu->setObjectName(QStringLiteral("scope.diagramMenu"));
		QAction* clearCursors = menu->addAction(tr("Clear Cursors"));
		clearCursors->setObjectName(QStringLiteral("scope.menu.clearCursors"));
		clearCursors->setEnabled(m_cursors[0] || m_cursors[1]);
		connect(clearCursors, &QAction::triggered, this, [this]() {
			setCursor(0, std::nullopt);
			setCursor(1, std::nullopt);
		});
		menu->addAction(m_showAll);
		const int lane = m_layout.laneAt(position.y());
		if (lane >= 0 && std::size_t(lane) < m_lanes.size())
		{
			const QString notation = m_lanes[std::size_t(lane)].notation;
			QAction* remove = menu->addAction(tr("Remove %1").arg(notation));
			remove->setObjectName(QStringLiteral("scope.menu.removeLane"));
			connect(remove, &QAction::triggered, this, [this, notation]() { m_hub.run(QStringLiteral("scope.remove"), { { QStringLiteral("signal"), notation } }); });
		}
		return menu;
	}

	bool ScopePanel::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == m_table && event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_F2)
		{
			if (QTreeWidgetItem* item = m_table->currentItem())
				m_table->editItem(item, 0);	// the alias (T-229)
			return true;
		}
		if (watched == m_table && event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Delete)
		{
			const int row = m_table->indexOfTopLevelItem(m_table->currentItem());
			if (row >= 0)
				m_hub.run(QStringLiteral("scope.remove"), { { QStringLiteral("signal"), m_lanes[std::size_t(row)].notation } });
			return true;
		}
		// Drops on the lane table add the signal, as on the diagram.
		if (watched == m_table->viewport() && (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove))
		{
			QDropEvent* drag = static_cast<QDropEvent*>(event);
			if (drag->mimeData()->hasFormat(QString::fromLatin1(kMimeType)))
			{
				drag->acceptProposedAction();
				return true;
			}
		}
		if (watched == m_table->viewport() && event->type() == QEvent::Drop)
		{
			QDropEvent* drop = static_cast<QDropEvent*>(event);
			if (drop->mimeData()->hasFormat(QString::fromLatin1(kMimeType)))
			{
				m_hub.run(QStringLiteral("scope.add"), { { QStringLiteral("signal"), QString::fromUtf8(drop->mimeData()->data(QString::fromLatin1(kMimeType))) } });
				drop->acceptProposedAction();
				return true;
			}
		}
		return QWidget::eventFilter(watched, event);
	}

	void ScopePanel::makeSignalSource(QWidget* source, ProjectSession& session, const QString& notation)
	{
		if (!source || notation.isEmpty())
			return;
		// T-231: only a signal the Scope can show.
		const CommandContext& context = session.context();
		const QUuid root = rootOf(context);
		const SignalLookup lookup = signalFromText(context.project, root, notation);
		if (!lookup.ok() || !scopeable(context.project, root, lookup.ref))
			return;
		new SignalSource(source, session, notation);
		source->setContextMenuPolicy(Qt::CustomContextMenu);
		connect(source, &QWidget::customContextMenuRequested, source, [source](const QPoint& position) {
			if (QMenu* menu = signalMenu(source))
			{
				menu->setAttribute(Qt::WA_DeleteOnClose);
				menu->popup(source->mapToGlobal(position));
			}
		});
	}

	QMenu* ScopePanel::signalMenu(QWidget* source)
	{
		QObject* found = source ? source->findChild<QObject*>(QString::fromLatin1(kSourceName), Qt::FindDirectChildrenOnly) : nullptr;
		if (!found)
			return nullptr;
		SignalSource* signal = static_cast<SignalSource*>(found);
		QMenu* menu = new QMenu(source);
		menu->setObjectName(QStringLiteral("scope.signalMenu"));
		QAction* add = menu->addAction(ActionHub::iconFor(QStringLiteral(":/icons/commands/scope.add.svg")), tr("Add %1 to Scope").arg(signal->notation));
		add->setObjectName(QStringLiteral("scope.menu.add"));
		ProjectSession* session = &signal->session;
		const QString notation = signal->notation;
		connect(add, &QAction::triggered, menu, [session, notation]() { session->run(QStringLiteral("scope.add"), { { QStringLiteral("signal"), notation } }); });
		return menu;
	}

	// ---- ScopeDiagram ------------------------------------------------------------------

	ScopeDiagram::ScopeDiagram(ScopePanel& panel)
		: QWidget(nullptr)
		, m_panel(panel)
	{
		setObjectName(QStringLiteral("scope.diagram"));
		setMouseTracking(true);
		setAcceptDrops(true);
		setFocusPolicy(Qt::ClickFocus);
		setMinimumSize(200, TraceRenderer::kTopMargin + TraceRenderer::kAxisHeight);
	}

	void ScopeDiagram::paintEvent(QPaintEvent* event)
	{
		CS_UNUSED(event);
		QPainter painter(this);
		if (m_image.isNull())
			painter.fillRect(rect(), palette().base());
		else
			painter.drawImage(QPointF(0, 0), m_image);
		const TraceRenderer* renderer = m_panel.renderer();
		if (!renderer)
			return;
		const TraceRenderer::Layout& layout = m_panel.layout();
		if (m_hoverX)
		{
			QColor colour = Theme::get(m_panel.m_theme).label;
			painter.setPen(QPen(colour, 1, Qt::DashLine));
			painter.drawLine(QPointF(*m_hoverX, layout.plot.top()), QPointF(*m_hoverX, layout.plot.bottom()));
		}
		renderer->paintCursors(painter, layout, m_panel.view().cursors);
	}

	void ScopeDiagram::resizeEvent(QResizeEvent* event)
	{
		QWidget::resizeEvent(event);
		m_panel.scheduleRender();
	}

	void ScopeDiagram::mousePressEvent(QMouseEvent* event)
	{
		if (event->button() != Qt::LeftButton || !m_panel.renderer())
		{
			QWidget::mousePressEvent(event);
			return;
		}
		const double x = event->position().x();
		const TraceRenderer::Layout& layout = m_panel.layout();
		if (x < layout.plot.left() - kGrabPixels || x > layout.plot.right() + kGrabPixels)
			return;
		m_dragging = event->modifiers().testFlag(Qt::ShiftModifier) ? 1 : 0;
		for (int c = 0; c < 2; ++c)	// a press on a cursor line drags that cursor
			if (const std::optional<double> time = m_panel.cursor(c); time && std::abs(layout.xOf(*time) - x) <= kGrabPixels)
			{
				m_dragging = c;
				break;
			}
		m_panel.setCursor(m_dragging, m_panel.snappedTime(x));
		event->accept();
	}

	void ScopeDiagram::mouseMoveEvent(QMouseEvent* event)
	{
		const QPointF position = event->position();
		if (m_dragging >= 0 && (event->buttons() & Qt::LeftButton))
			m_panel.setCursor(m_dragging, m_panel.snappedTime(position.x()));
		m_hoverX = position.x();
		m_panel.showHover(position.x(), position.y());
		update();
	}

	void ScopeDiagram::mouseReleaseEvent(QMouseEvent* event)
	{
		if (event->button() == Qt::LeftButton)
			m_dragging = -1;
		QWidget::mouseReleaseEvent(event);
	}

	void ScopeDiagram::leaveEvent(QEvent* event)
	{
		QWidget::leaveEvent(event);
		m_hoverX.reset();
		m_panel.m_hover->clear();
		update();
	}

	void ScopeDiagram::wheelEvent(QWheelEvent* event)
	{
		// Ctrl+wheel zooms around the time under the mouse; up is narrower (T-229).
		if (event->modifiers().testFlag(Qt::ControlModifier))
		{
			const double notches = event->angleDelta().y() / 120.0;
			if (notches != 0.0 && m_panel.renderer())
			{
				const TraceRenderer::Layout& layout = m_panel.layout();
				const double time = std::clamp(layout.timeAt(event->position().x()), layout.from, layout.to);
				m_panel.zoomAt(time, std::pow(ScopePanel::kZoomStep, -notches));
			}
			event->accept();
			return;
		}
		if (m_panel.timeWindow() <= 0)
		{
			QWidget::wheelEvent(event);
			return;
		}
		// A notch scrolls a tenth of the window; up goes back in time.
		const double notches = event->angleDelta().y() / 120.0;
		const double from = m_panel.view().from;
		m_panel.setFollow(false);
		m_panel.m_from = std::max(0.0, from - notches * m_panel.timeWindow() / kScrollSteps);
		m_panel.scheduleRender();
		event->accept();
	}

	void ScopeDiagram::contextMenuEvent(QContextMenuEvent* event)
	{
		QMenu* menu = m_panel.diagramMenu(event->pos());
		menu->setAttribute(Qt::WA_DeleteOnClose);
		menu->popup(event->globalPos());
		event->accept();
	}

	void ScopeDiagram::dragEnterEvent(QDragEnterEvent* event)
	{
		if (event->mimeData()->hasFormat(QString::fromLatin1(ScopePanel::kMimeType)))
			event->acceptProposedAction();
	}

	void ScopeDiagram::dropEvent(QDropEvent* event)
	{
		if (!event->mimeData()->hasFormat(QString::fromLatin1(ScopePanel::kMimeType)))
			return;
		m_panel.m_hub.run(QStringLiteral("scope.add"), { { QStringLiteral("signal"), QString::fromUtf8(event->mimeData()->data(QString::fromLatin1(ScopePanel::kMimeType))) } });
		event->acceptProposedAction();
	}
}

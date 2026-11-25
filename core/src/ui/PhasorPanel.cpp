// @file PhasorPanel.cpp
// @brief PhasorPanel: the selection while simulating, the cached phasor diagram and the phasor.export command (T-177).
#include "ui/PhasorPanel.h"
#include "file/SafeWrite.h"
#include "simulation/Runtime.h"
#include "simulation/SimulationRunner.h"
#include "ui/ExportTools.h"
#include <QFileDialog>
#include <QHBoxLayout>
#include <QPainter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

		CommandResult failure(std::vector<Diagnostic> diagnostics)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics = std::move(diagnostics);
			return result;
		}
	}

	// ---- PhasorPanel ---------------------------------------------------------------

	PhasorPanel::PhasorPanel(ActionHub& hub, QWidget* parent)
		: QWidget(parent)
		, m_hub(hub)
	{
		setObjectName(QStringLiteral("phasor"));
		registerCommands();

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(4, 4, 4, 4);
		layout->setSpacing(4);
		QHBoxLayout* tools = new QHBoxLayout;
		tools->addStretch(1);
		QToolButton* exportButton = new QToolButton(this);
		exportButton->setObjectName(QStringLiteral("phasor.exportButton"));
		exportButton->setDefaultAction(m_hub.action(QStringLiteral("phasor.export")));
		exportButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		tools->addWidget(exportButton);
		layout->addLayout(tools);
		m_diagram = new PhasorDiagram(*this);
		layout->addWidget(m_diagram, 1);

		m_timer = new QTimer(this);
		m_timer->setSingleShot(true);
		connect(m_timer, &QTimer::timeout, this, &PhasorPanel::render);
		ProjectSession& session = m_hub.session();
		connect(&session, &ProjectSession::framePublished, this, [this](const std::shared_ptr<const Frame>& frame) {
			if (!frame || !frame->model)
				return;
			if (frame->model != m_renderer.model())
				m_selectionDirty = true;	// a new run: the selection is resolved in its model
			m_frame = frame;
			scheduleRender();
		});
		connect(&session, &ProjectSession::selectionChanged, this, &PhasorPanel::selectionChanged);
		connect(&session, &ProjectSession::modeChanged, this, [this]() {
			if (!m_hub.session().context().simulating())
				m_frame.reset();
			selectionChanged();
		});
		// Moves to another block or instance (view.down, file.open, ...) change what the selection names.
		connect(&session, &ProjectSession::commandFinished, this, [this]() { selectionChanged(); });
		m_renderer.setHint(tr("Start the simulation and select a part or a wire."));
	}

	PhasorPanel::~PhasorPanel() = default;

	void PhasorPanel::registerCommands()
	{
		CommandRegistry& registry = m_hub.session().registry();
		registry.add({ QStringLiteral("phasor.export"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Writes the phasor diagram of the selected part or wire as an image (SVG, PNG).")),
					   { { QStringLiteral("file"), Type::Text, false, QStringLiteral(".svg or .png; default: ask") } }, CommandFlag::SimulationMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export Phasors")), {}, QStringLiteral(":/icons/commands/phasor.export.svg") },
					 {}, [this](CommandContext&, const QVariantMap& args) {
						 const QString path = args.value(QStringLiteral("file")).toString();
						 if (!isPhasorFile(path))
						 {
							 Diagnostic diagnostic;
							 diagnostic.source = Diagnostic::Source::Command;
							 diagnostic.code = QStringLiteral("command.badArgument");
							 diagnostic.arguments = QStringList{ QStringLiteral("phasor.export"), QStringLiteral("file") };
							 return failure({ diagnostic });
						 }
						 Diagnostic error;
						 if (!exportTo(path, error))
							 return failure({ error });
						 CommandResult result;
						 result.data = path;
						 return result;
					 });
		m_hub.setHandler(QStringLiteral("phasor.export"), [this](bool) {
			const QString suggested = suggestedExportFile(m_hub.session().context(), QStringLiteral("-phasors.svg"));
			const QString path = m_prompt ? m_prompt(suggested)
										  : QFileDialog::getSaveFileName(window(), tr("Export Phasors"), suggested, tr("SVG image (*.svg);;PNG image (*.png)"));
			if (!path.isEmpty())
				m_hub.run(QStringLiteral("phasor.export"), { { QStringLiteral("file"), path } });
		});
	}

	void PhasorPanel::selectionChanged()
	{
		m_selectionDirty = true;
		scheduleRender();
	}

	void PhasorPanel::select()
	{
		m_selectionDirty = false;
		m_renderer.clear();
		const CommandContext& context = m_hub.session().context();
		std::shared_ptr<const Frame> frame = m_frame;
		if (!frame && context.runner)
			frame = context.runner->frame();
		if (!context.simulating() || !frame || !frame->model)
		{
			m_renderer.setHint(tr("Start the simulation and select a part or a wire."));
			return;
		}
		m_frame = frame;
		m_renderer.setHint(tr("Select a part or a wire in the simulated circuit."));
		const Project& project = context.project;
		const Definition* block = project.definition(context.block);
		const std::optional<InstancePath> path = livePath(context, context.block, context.instancePath);
		if (!block || !path || context.selection.size() != 1)
			return;
		const QUuid root = context.simulationRoot.isNull() ? project.root : context.simulationRoot;
		const Id element = context.selection.front();
		bool selected = false;
		if (block->instance(element))
		{
			InstancePath part = *path;
			part.push_back(element);
			selected = m_renderer.selectPart(*frame, project, root, part);
		}
		else if (block->wire(element))
		{
			const int segment = frame->model->segment(*path, element, 0);
			if (segment >= 0)
				selected = m_renderer.selectNet(*frame, project, root, frame->model->segments[std::size_t(segment)].a);
		}
		if (selected)
			m_renderer.setHint(tr("%1 carries no AC voltage or current.").arg(m_renderer.title()));
	}

	void PhasorPanel::prepare()
	{
		if (m_selectionDirty || (m_frame && m_renderer.netChanged(*m_frame)))
			select();	// reads the frame too; a selected net follows the contacts that switch (I-045)
		else if (m_frame)
			m_renderer.update(*m_frame);
	}

	bool PhasorPanel::exportTo(const QString& path, Diagnostic& error)
	{
		if (!isPhasorFile(path))
		{
			error = Diagnostic();
			error.source = Diagnostic::Source::File;
			error.code = QStringLiteral("file.writeFailed");
			error.arguments = QStringList{ path, QStringLiteral("unsupported format") };
			return false;
		}
		prepare();
		return writeFileBytes(path, phasorFileBytes(path, m_renderer), error);
	}

	void PhasorPanel::setTheme(Theme::Kind kind)
	{
		m_renderer.setTheme(kind);
		scheduleRender();
	}

	void PhasorPanel::scheduleRender()
	{
		m_dirty = true;
		if (!m_timer->isActive())
			m_timer->start(kRepaintInterval);
	}

	void PhasorPanel::refresh()
	{
		m_timer->stop();
		m_dirty = true;
		render();
	}

	void PhasorPanel::showEvent(QShowEvent* event)
	{
		QWidget::showEvent(event);
		if (m_dirty)
			scheduleRender();
	}

	void PhasorPanel::render()
	{
		// Hidden: nothing to do; the show renders (D-038: a hidden panel costs nothing per frame).
		if (!isVisible() && sender() == m_timer)
			return;
		CS_UI_PROFILING_BLOCK("phasor diagram", CS_COLOR_STAGE_1);
		m_dirty = false;
		prepare();
		const QSize size = m_diagram->size().expandedTo(QSize(1, 1));
		const qreal ratio = m_diagram->devicePixelRatioF();
		const QSize pixels = (QSizeF(size) * ratio).toSize();
		QImage& image = m_diagram->m_image;
		if (image.size() != pixels || image.devicePixelRatio() != ratio)
		{
			image = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
			image.setDevicePixelRatio(ratio);
		}
		QPainter painter(&image);
		m_renderer.paint(painter, QSizeF(size));
		painter.end();
		++m_renders;
		m_diagram->update();
	}

	// ---- PhasorDiagram -------------------------------------------------------------

	PhasorDiagram::PhasorDiagram(PhasorPanel& panel)
		: QWidget(&panel)
		, m_panel(panel)
	{
		setObjectName(QStringLiteral("phasor.diagram"));
		setMinimumSize(160, 160);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	}

	void PhasorDiagram::paintEvent(QPaintEvent* event)
	{
		CS_UNUSED(event);
		QPainter painter(this);
		if (m_image.isNull())
			painter.fillRect(rect(), palette().base());
		else
			painter.drawImage(QPointF(0, 0), m_image);
	}

	void PhasorDiagram::resizeEvent(QResizeEvent* event)
	{
		QWidget::resizeEvent(event);
		m_panel.scheduleRender();
	}
}

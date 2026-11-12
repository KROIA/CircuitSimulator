// @file AppearanceEditor.cpp
// @brief AppearanceEditor: the canvas with pin and size dragging, the text fields, image import and the preview.
#include "ui/AppearanceEditor.h"
#include "ui/ActionHub.h"
#include "ui/Translations.h"
#include "render/SheetRenderer.h"
#include "../render/SymbolPainter.h"
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kMargin = 3;			// grid units around the body
		constexpr double kMinScale = 8;			// px per grid
		constexpr double kMaxScale = 40;
		constexpr double kPinGrab = 0.5;		// grid units
		constexpr double kEdgeGrab = 0.3;
		constexpr double kHandle = 0.25;		// half the size of a handle, grid units

		QString sideText(PinSide side)
		{
			switch (side)
			{
			case PinSide::Left:
				return QStringLiteral("left");
			case PinSide::Right:
				return QStringLiteral("right");
			case PinSide::Top:
				return QStringLiteral("top");
			case PinSide::Bottom:
				break;
			}
			return QStringLiteral("bottom");
		}

		double segmentDistance(const QPointF& p, const QPointF& a, const QPointF& b)
		{
			const QPointF ab = b - a;
			const double length = QPointF::dotProduct(ab, ab);
			const double t = length > 0 ? std::clamp(QPointF::dotProduct(p - a, ab) / length, 0.0, 1.0) : 0.0;
			const QPointF d = p - (a + t * ab);
			return std::hypot(d.x(), d.y());
		}

		// The placement nearest to grid point `p` on a body of `size`: the nearest side, a whole offset off the corners.
		PinPlacement placementAt(const QPointF& p, const QSize& size)
		{
			const double w = size.width();
			const double h = size.height();
			const struct
			{
				PinSide side;
				QPointF a;
				QPointF b;
			} sides[] = { { PinSide::Left, { 0, 0 }, { 0, h } }, { PinSide::Right, { w, 0 }, { w, h } },
						  { PinSide::Top, { 0, 0 }, { w, 0 } }, { PinSide::Bottom, { 0, h }, { w, h } } };
			PinPlacement best;
			double nearest = -1;
			for (const auto& side : sides)
			{
				const double distance = segmentDistance(p, side.a, side.b);
				if (nearest < 0 || distance < nearest)
				{
					nearest = distance;
					best.side = side.side;
				}
			}
			const bool vertical = best.side == PinSide::Left || best.side == PinSide::Right;
			const int length = vertical ? size.height() : size.width();
			const double along = vertical ? p.y() : p.x();
			const int low = length >= 2 ? 1 : 0;
			const int high = length >= 2 ? length - 1 : length;
			best.offset = std::clamp(int(std::lround(along)), low, high);
			return best;
		}
	}

	// The drawing and dragging surface of the editor.
	class AppearanceCanvas : public QWidget
	{
	public:
		explicit AppearanceCanvas(AppearanceEditor& editor)
			: QWidget(&editor)
			, m_editor(editor)
		{
			setMouseTracking(true);
			setMinimumSize(240, 200);
			setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		}

		// The definition as drawn now: the stored one with the drag in progress.
		std::optional<Definition> shown() const
		{
			const Definition* block = m_editor.block();
			if (!block)
				return std::nullopt;
			Definition copy = *block;
			if (m_drag == Drag::Pin)
				copy.appearance.pins[m_port] = m_placement;
			else if (m_drag != Drag::None)
				copy.appearance.size = m_size;
			return copy;
		}

		QSize shownSize(const Definition& definition) const
		{
			return blockSize(project(), definition);
		}

		QPointF toViewport(const QPointF& grid) const
		{
			const Layout layout = currentLayout();
			return layout.origin + grid * layout.scale;
		}

		QPointF toGrid(const QPointF& viewport) const
		{
			const Layout layout = currentLayout();
			return (viewport - layout.origin) / layout.scale;
		}

		std::optional<QPointF> pinPosition(Id port) const
		{
			const std::optional<Definition> definition = shown();
			if (!definition)
				return std::nullopt;
			for (const PinDecl& pin : pinsOf(project(), *definition))
				if (pin.id() == port)
					return toViewport(QPointF(pin.position));
			return std::nullopt;
		}

	protected:
		void paintEvent(QPaintEvent* event) override
		{
			CS_UNUSED(event);
			const Theme& theme = Theme::get(m_editor.theme());
			QPainter painter(this);
			painter.fillRect(rect(), theme.bg);
			const std::optional<Definition> definition = shown();
			if (!definition)
				return;
			painter.setRenderHint(QPainter::Antialiasing);
			const Layout layout = currentLayout();
			const QSize size = shownSize(*definition);
			const std::vector<PinDecl> pins = pinsOf(project(), *definition);

			// Grid dots.
			painter.setPen(QPen(theme.grid, 1.5));
			const QPointF first = toGrid(QPointF(0, 0));
			const QPointF last = toGrid(QPointF(width(), height()));
			for (int x = int(std::floor(first.x())); x <= int(std::ceil(last.x())); ++x)
				for (int y = int(std::floor(first.y())); y <= int(std::ceil(last.y())); ++y)
					painter.drawPoint(layout.origin + QPointF(x, y) * layout.scale);

			// The symbol as placed blocks show it (T-067).
			painter.save();
			painter.translate(layout.origin);
			painter.scale(layout.scale, layout.scale);
			Painting::Fonts fonts;
			Painting::SymbolContext context;
			context.theme = &theme;
			context.fonts = &fonts;
			context.base = painter.worldTransform();
			Painting::drawSymbol(painter, Painting::blockSymbol(*definition, pins, size, uiLanguage()), context);
			Painting::drawImageFitted(painter, Painting::blockImage(*definition), Painting::blockImageArea(pins, size));
			painter.restore();

			// Handles: the pins, the right and bottom edges and the corner.
			painter.setPen(QPen(theme.sel, 1.5));
			const double handle = std::max(4.0, kHandle * layout.scale);
			for (const PinDecl& pin : pins)
			{
				const QPointF at = toViewport(QPointF(pin.position));
				painter.setBrush(m_drag == Drag::Pin && pin.id() == m_port ? QBrush(theme.sel) : QBrush(Qt::NoBrush));
				painter.drawEllipse(at, handle, handle);
			}
			painter.setBrush(theme.sel);
			const double w = size.width();
			const double h = size.height();
			for (const QPointF& at : { QPointF(w, h / 2), QPointF(w / 2, h), QPointF(w, h) })
				painter.drawRect(QRectF(toViewport(at) - QPointF(handle, handle), QSizeF(2 * handle, 2 * handle)));
		}

		void mousePressEvent(QMouseEvent* event) override
		{
			const std::optional<Definition> definition = shown();
			if (event->button() != Qt::LeftButton || !definition || !isEnabled())
				return QWidget::mousePressEvent(event);
			const Drag grabbed = grab(event->position(), *definition, &m_port);
			if (grabbed == Drag::None)
				return QWidget::mousePressEvent(event);
			m_frozen = currentLayout();	// the canvas keeps its scale while dragging
			m_layoutFrozen = true;
			m_size = shownSize(*definition);
			if (grabbed == Drag::Pin)
				m_placement = pinPlacements(project(), *definition).at(m_port);
			m_drag = grabbed;
			event->accept();
			update();
		}

		void mouseMoveEvent(QMouseEvent* event) override
		{
			const QPointF grid = toGrid(event->position());
			if (m_drag == Drag::None)
			{
				const std::optional<Definition> definition = shown();
				Id port = 0;
				const Drag over = definition ? grab(event->position(), *definition, &port) : Drag::None;
				setCursor(over == Drag::Pin ? Qt::OpenHandCursor
						  : over == Drag::Width ? Qt::SizeHorCursor
						  : over == Drag::Height ? Qt::SizeVerCursor
						  : over == Drag::Corner ? Qt::SizeFDiagCursor
												 : Qt::ArrowCursor);
				return QWidget::mouseMoveEvent(event);
			}
			if (m_drag == Drag::Pin)
				m_placement = placementAt(grid, m_size);
			else
			{
				const int width = std::max(AppearanceEditor::kMinSide, int(std::lround(grid.x())));
				const int height = std::max(AppearanceEditor::kMinSide, int(std::lround(grid.y())));
				if (m_drag == Drag::Width || m_drag == Drag::Corner)
					m_size.setWidth(width);
				if (m_drag == Drag::Height || m_drag == Drag::Corner)
					m_size.setHeight(height);
			}
			event->accept();
			update();
		}

		void mouseReleaseEvent(QMouseEvent* event) override
		{
			if (m_drag == Drag::None || event->button() != Qt::LeftButton)
				return QWidget::mouseReleaseEvent(event);
			const Drag drag = m_drag;
			m_drag = Drag::None;
			m_layoutFrozen = false;
			event->accept();
			const Definition* block = m_editor.block();
			if (!block)
				return;
			// One command per gesture; nothing when it ends where it started.
			if (drag == Drag::Pin)
			{
				const std::map<Id, PinPlacement> placements = pinPlacements(project(), *block);
				const auto before = placements.find(m_port);
				if (before == placements.end() || before->second.side != m_placement.side || before->second.offset != m_placement.offset)
					m_editor.runAppearance({ { QStringLiteral("pins"),
											   QVariantList{ QVariantMap{ { QStringLiteral("port"), qulonglong(m_port) },
																		  { QStringLiteral("side"), sideText(m_placement.side) },
																		  { QStringLiteral("offset"), m_placement.offset } } } } });
			}
			else if (m_size != blockSize(project(), *block))
				m_editor.runAppearance({ { QStringLiteral("size"), QVariantList{ m_size.width(), m_size.height() } } });
			update();
		}

	private:
		enum class Drag
		{
			None,
			Pin,
			Width,
			Height,
			Corner
		};
		struct Layout
		{
			double scale = 20;
			QPointF origin;
		};

		const Project& project() const;

		Layout currentLayout() const
		{
			if (m_layoutFrozen)
				return m_frozen;
			const std::optional<Definition> definition = shown();
			const QSize size = definition ? shownSize(*definition) : QSize(4, 4);
			const QRectF area(-kMargin, -kMargin, size.width() + 2 * kMargin, size.height() + 2 * kMargin);
			Layout layout;
			layout.scale = std::clamp(std::min(width() / area.width(), height() / area.height()), kMinScale, kMaxScale);
			layout.origin = QPointF(width() / 2.0, height() / 2.0) - area.center() * layout.scale;
			return layout;
		}

		Drag grab(const QPointF& viewport, const Definition& definition, Id* port) const
		{
			const QPointF grid = toGrid(viewport);
			for (const PinDecl& pin : pinsOf(project(), definition))
				if (std::hypot(grid.x() - pin.position.x(), grid.y() - pin.position.y()) <= kPinGrab)
				{
					*port = pin.id();
					return Drag::Pin;
				}
			const QSize size = shownSize(definition);
			const double w = size.width();
			const double h = size.height();
			if (std::hypot(grid.x() - w, grid.y() - h) <= kPinGrab)
				return Drag::Corner;
			if (std::abs(grid.x() - w) <= kEdgeGrab && grid.y() >= 0 && grid.y() <= h)
				return Drag::Width;
			if (std::abs(grid.y() - h) <= kEdgeGrab && grid.x() >= 0 && grid.x() <= w)
				return Drag::Height;
			return Drag::None;
		}

		AppearanceEditor& m_editor;
		Drag m_drag = Drag::None;
		Id m_port = 0;
		PinPlacement m_placement;
		QSize m_size;
		Layout m_frozen;
		bool m_layoutFrozen = false;
	};

	const Project& AppearanceCanvas::project() const
	{
		return m_editor.m_hub.session().context().project;
	}

	AppearanceEditor::AppearanceEditor(ActionHub& hub, const QUuid& definition, QWidget* parent)
		: QWidget(parent)
		, m_hub(hub)
		, m_definition(definition)
	{
		const QString name = QStringLiteral("appearanceEditor.") + definition.toString(QUuid::WithoutBraces);
		setObjectName(name);

		m_canvas = new AppearanceCanvas(*this);
		m_canvas->setObjectName(name + QStringLiteral(".canvas"));

		m_title = new QLineEdit(this);
		m_title->setObjectName(name + QStringLiteral(".title"));
		m_description = new QLineEdit(this);
		m_description->setObjectName(name + QStringLiteral(".description"));
		connect(m_title, &QLineEdit::editingFinished, this, [this]() { commitText(m_title, QStringLiteral("title")); });
		connect(m_description, &QLineEdit::editingFinished, this, [this]() { commitText(m_description, QStringLiteral("description")); });

		m_import = new QPushButton(tr("Import Image..."), this);
		m_import->setObjectName(name + QStringLiteral(".importImage"));
		m_remove = new QPushButton(tr("Remove Image"), this);
		m_remove->setObjectName(name + QStringLiteral(".removeImage"));
		connect(m_import, &QPushButton::clicked, this, &AppearanceEditor::askImage);
		connect(m_remove, &QPushButton::clicked, this, [this]() { removeImage(); });
		QHBoxLayout* imageButtons = new QHBoxLayout;
		imageButtons->addWidget(m_import);
		imageButtons->addWidget(m_remove);

		m_previewLabel = new QLabel(this);
		m_previewLabel->setObjectName(name + QStringLiteral(".preview"));
		m_previewLabel->setFixedSize(kPreviewPixels, kPreviewPixels);
		m_previewLabel->setAlignment(Qt::AlignCenter);

		QLabel* hint = new QLabel(tr("Drag a pin along the sides to move it; drag the right or bottom edge to resize the block."), this);
		hint->setWordWrap(true);
		hint->setEnabled(false);

		QFormLayout* form = new QFormLayout;
		form->addRow(tr("Title"), m_title);
		form->addRow(tr("Description"), m_description);
		form->addRow(tr("Image"), imageButtons);
		form->addRow(tr("Preview"), m_previewLabel);
		QVBoxLayout* side = new QVBoxLayout;
		side->addLayout(form);
		side->addWidget(hint);
		side->addStretch();
		QWidget* panel = new QWidget(this);
		panel->setLayout(side);
		panel->setFixedWidth(320);

		QHBoxLayout* layout = new QHBoxLayout(this);
		layout->addWidget(m_canvas, 1);
		layout->addWidget(panel);

		ProjectSession& session = hub.session();
		connect(&session, &ProjectSession::documentChanged, this, &AppearanceEditor::refresh);
		connect(&session, &ProjectSession::modeChanged, this, [this](bool simulating) { setEnabled(!simulating && !m_gone); });
		setEnabled(!session.context().simulating());
		refresh();
	}

	AppearanceEditor::~AppearanceEditor() = default;

	const Definition* AppearanceEditor::block() const
	{
		const Definition* definition = m_hub.session().context().project.definition(m_definition);
		return definition && definition->kind() == Definition::Kind::Block ? definition : nullptr;
	}

	void AppearanceEditor::setTheme(Theme::Kind theme)
	{
		m_theme = theme;
		refresh();
	}

	QWidget& AppearanceEditor::canvas() const
	{
		return *m_canvas;
	}

	std::optional<QPointF> AppearanceEditor::pinPosition(Id port) const
	{
		return m_canvas->pinPosition(port);
	}

	QPointF AppearanceEditor::canvasPosition(const QPointF& grid) const
	{
		return m_canvas->toViewport(grid);
	}

	void AppearanceEditor::refresh()
	{
		const Definition* definition = block();
		if (!definition)
		{
			if (!m_gone)
			{
				m_gone = true;
				setEnabled(false);
				emit definitionGone();
			}
			return;
		}
		m_gone = false;
		setEnabled(!m_hub.session().context().simulating());
		// A field being edited keeps its text until it is committed.
		if (!m_title->hasFocus())
			m_title->setText(localized(definition->appearance.title, QStringLiteral("en")));
		m_title->setPlaceholderText(localized(definition->name, uiLanguage()));
		if (!m_description->hasFocus())
			m_description->setText(localized(definition->appearance.description, QStringLiteral("en")));
		m_remove->setEnabled(!definition->appearance.image.isEmpty());
		m_preview = renderThumbnail(*definition, QSize(kPreviewPixels, kPreviewPixels), Theme::get(m_theme), QStringLiteral("IEC"),
									&m_hub.session().context().project, uiLanguage());
		m_previewLabel->setPixmap(QPixmap::fromImage(m_preview));
		m_canvas->update();
	}

	void AppearanceEditor::commitText(QLineEdit* field, const QString& argument)
	{
		const Definition* definition = block();
		if (!definition)
			return;
		const LocalizedText& stored = argument == QLatin1String("title") ? definition->appearance.title : definition->appearance.description;
		const QString text = field->text().trimmed();
		if (text == localized(stored, QStringLiteral("en")))
			return;
		if (!runAppearance({ { argument, text } }))
			refresh();	// back to the stored text
	}

	void AppearanceEditor::askImage()
	{
		const QString file = m_imagePrompt ? m_imagePrompt()
										   : QFileDialog::getOpenFileName(this, tr("Import Image"), QString(),
																		  tr("Images (*.png *.jpg *.jpeg *.gif *.bmp *.svg);;All files (*)"));
		if (!file.isEmpty())
			importImage(file);
	}

	bool AppearanceEditor::importImage(const QString& file)
	{
		if (!block())
			return false;
		return m_hub.run(QStringLiteral("block.setImage"), { { QStringLiteral("definition"), m_definition.toString(QUuid::WithoutBraces) }, { QStringLiteral("file"), file } }).ok;
	}

	bool AppearanceEditor::removeImage()
	{
		const Definition* definition = block();
		if (!definition || definition->appearance.image.isEmpty())
			return false;
		return runAppearance({ { QStringLiteral("image"), QString() } });
	}

	bool AppearanceEditor::runAppearance(const QVariantMap& arguments)
	{
		QVariantMap all = arguments;
		all.insert(QStringLiteral("definition"), m_definition.toString(QUuid::WithoutBraces));
		const bool ok = m_hub.run(QStringLiteral("block.setAppearance"), all).ok;
		if (!ok)
			m_canvas->update();
		return ok;
	}
}

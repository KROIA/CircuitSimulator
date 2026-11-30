// @file SymbolEditor.cpp
// @brief SymbolEditor: the scene the canvas draws, the edits (one command each), the side panel and the previews.
#include "ui/SymbolEditor.h"
#include "../render/SymbolPainter.h"
#include "edit/PartOperations.h"
#include "file/ProjectFile.h"
#include "model/Binding.h"
#include "model/Keys.h"
#include "render/HitTest.h"
#include "render/SheetRenderer.h"
#include "ui/ActionHub.h"
#include "ui/ShapeTools.h"
#include "ui/SheetView.h"
#include "ui/SymbolTools.h"
#include "ui/Translations.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPaintEvent>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kBoundsDash = 0.15;		// grid units
		constexpr double kBoundsWidth = 0.03;
		constexpr double kOutlinePixels = 1.2;
		constexpr double kOutlineMarginPixels = 3;
		constexpr double kMaxWidth = 2;			// line width field, grid units
		constexpr double kMaxSize = 5;			// text size field
		constexpr double kMaxBounds = 1000;
		constexpr double kMirrorTextSize = 0.5;	// the placeholder's sample text (T-220)

		// The theme tokens offered for stroke and fill (02 section 7), after "none".
		const char* const kTokens[] = { "ink", "fill", "label", "on", "lamp", "warn", "hl", "dead", "plus", "m", "l1", "l2", "l3", "n", "peG", "peY", "grid", "tint", "tintLit" };

		const char* themeName(Theme::Kind kind)
		{
			switch (kind)
			{
			case Theme::Kind::Dark:
				return "dark";
			case Theme::Kind::Light:
				return "light";
			case Theme::Kind::Print:
				break;
			}
			return "print";
		}

		bool samePins(const std::vector<PinDecl>& a, const std::vector<PinDecl>& b)
		{
			return a.size() == b.size()
				&& std::equal(a.begin(), a.end(), b.begin(), [](const PinDecl& x, const PinDecl& y) {
					   return x.id() == y.id() && x.position == y.position && x.name == y.name && x.designation == y.designation && x.domain == y.domain
						   && x.busType == y.busType && x.signalType == y.signalType;
				   });
		}

		// `rect` grown outward to multiples of `step`.
		QRectF outward(const QRectF& rect, double step)
		{
			const double left = std::floor(rect.left() / step) * step;
			const double top = std::floor(rect.top() / step) * step;
			const double right = std::ceil(rect.right() / step) * step;
			const double bottom = std::ceil(rect.bottom() / step) * step;
			return QRectF(QPointF(left, top), QPointF(right, bottom));
		}

		// Applies `change` to `shape`, or to the shapes of a group.
		void applyStyle(SymbolShape& shape, const std::function<void(SymbolShape&)>& change)
		{
			if (shape.type == SymbolShape::Type::Group)
			{
				for (SymbolShape& inner : shape.shapes)
					applyStyle(inner, change);
				return;
			}
			if (shape.type != SymbolShape::Type::Image && shape.type != SymbolShape::Type::Unknown)
				change(shape);
		}

		// T-220: a mirror key that says nothing but the defaults (shown, default place) goes, so the file stays as before.
		void dropDefaultMirror(Symbol& symbol)
		{
			if (symbol.mirror && symbol.mirror->shown && !symbol.mirror->at && symbol.mirror->extra.isEmpty())
				symbol.mirror.reset();
		}

		// The first drawn (not group) shape of `shape`: the one whose style the panel shows.
		const SymbolShape* styleShape(const SymbolShape& shape)
		{
			if (shape.type != SymbolShape::Type::Group)
				return &shape;
			for (const SymbolShape& inner : shape.shapes)
				if (const SymbolShape* found = styleShape(inner))
					return found;
			return nullptr;
		}

		// The canvas: a sheet view on the scene that outlines the selection in every tool and keeps the keys of the
		// window's sheet commands (isSheetCommandKey).
		// Fit (T-142; F and the start view): the symbol's bounds in the middle of the view, the whole drawing (shapes,
		// texts, pins and their names) inside it with the sheet's fit margin, at most at the views' zoom limit
		// (SheetView::kMaxZoom); a symbol with nothing drawn has its origin in the middle at 100 %. The fit needs the
		// laid-out size, so a hidden canvas fits when it is first shown, and again on each resize until the user
		// clicks, scrolls or types in it or the view no longer shows the fit (pan or zoom). Showing the tab again does
		// not fit.
		class SymbolCanvas : public SheetView
		{
		public:
			explicit SymbolCanvas(SymbolEditor& editor)
				: SheetView(0, &editor)
				, m_editor(editor)
			{}

			void fit() override
			{
				if (!isVisible() || size().isEmpty())
				{
					m_fitOnShow = true;
					return;
				}
				m_fitOnShow = false;
				const SymbolScene& scene = m_editor.scene();
				const Definition* block = scene.project().definition(scene.block());
				const QRectF content = block ? contentBounds(scene.project(), *block, scene.sheet()) : QRectF();
				const QRectF bounds = m_editor.draft().symbol.bounds.normalized();
				if (content.isNull() && bounds.isNull())
				{
					fitRect(QRectF());	// 100 %
					setOrigin(-QPointF(width(), height()) / (2 * pixelsPerGrid()));
				}
				else
				{
					// The box centred on the bounds that holds the drawing.
					const QRectF box = bounds.isNull() ? content : content.isNull() ? bounds : content | bounds;
					const QPointF centre = bounds.isNull() ? box.center() : bounds.center();
					const double halfWidth = std::max(centre.x() - box.left(), box.right() - centre.x());
					const double halfHeight = std::max(centre.y() - box.top(), box.bottom() - centre.y());
					fitRect(QRectF(centre.x() - halfWidth, centre.y() - halfHeight, 2 * halfWidth, 2 * halfHeight));
				}
				m_fitted = true;
				m_fitZoom = zoom();
				m_fitOrigin = origin();
			}

		protected:
			bool event(QEvent* event) override
			{
				switch (event->type())
				{
				case QEvent::MouseButtonPress:
				case QEvent::Wheel:
				case QEvent::KeyPress:
					m_autoFit = false;	// the user works in the view now
					break;
				default:
					break;
				}
				if (event->type() == QEvent::ShortcutOverride && isSheetCommandKey(static_cast<QKeyEvent*>(event)))
				{
					event->accept();
					return true;
				}
				return SheetView::event(event);
			}

			void showEvent(QShowEvent* event) override
			{
				SheetView::showEvent(event);
				if (m_fitOnShow)
					fit();
			}

			void resizeEvent(QResizeEvent* event) override
			{
				SheetView::resizeEvent(event);
				if (isVisible() && (m_fitOnShow || (m_autoFit && showsFit())))
					fit();
			}

			void paintEvent(QPaintEvent* event) override
			{
				SheetView::paintEvent(event);
				if (m_editor.selection().empty() || m_editor.previewBlock())
					return;
				const Theme& theme = Theme::get(this->theme());
				const double pixel = 1 / pixelsPerGrid();
				QPainter painter(this);
				painter.setRenderHint(QPainter::Antialiasing);
				painter.scale(pixelsPerGrid(), pixelsPerGrid());
				painter.translate(-origin());
				painter.setPen(QPen(theme.sel, kOutlinePixels * pixel, Qt::DashLine));
				painter.setBrush(Qt::NoBrush);
				for (const SymbolItem& item : m_editor.selection())
				{
					const QRectF box = m_editor.scene().boundsOf({ item });
					if (!box.isNull())
						painter.drawRect(box.adjusted(-kOutlineMarginPixels * pixel, -kOutlineMarginPixels * pixel, kOutlineMarginPixels * pixel,
													  kOutlineMarginPixels * pixel));
				}
			}

		private:
			// The view still shows the last fit.
			bool showsFit() const { return m_fitted && zoom() == m_fitZoom && origin() == m_fitOrigin; }

			SymbolEditor& m_editor;
			bool m_fitOnShow = false;
			bool m_autoFit = true;
			bool m_fitted = false;
			double m_fitZoom = 0;
			QPointF m_fitOrigin;
		};
	}

	// ---- SymbolScene ----

	SymbolScene::SymbolScene()
	{
		Definition block(Definition::Kind::Block);
		m_block = block.id();
		m_sheet = block.addSheet(QStringLiteral("symbol"));
		m_project.root = m_block;
		m_project.addDefinition(block);
	}

	void SymbolScene::set(const SymbolDraft& draft)
	{
		std::map<Id, SymbolItem> items;
		Definition block = build(draft, &items);
		*m_project.definition(m_block) = std::move(block);
		m_items = std::move(items);
	}

	Definition SymbolScene::build(const SymbolDraft& draft, std::map<Id, SymbolItem>* items) const
	{
		Definition block(Definition::Kind::Block, m_block);
		const Id sheet = block.addSheet(QStringLiteral("symbol"), m_sheet);
		block.resources = draft.resources;
		const auto add = [&](const SymbolShape& shape, const std::optional<SymbolItem>& item) {
			Graphic graphic;
			graphic.shape = shape;
			const Id id = block.addGraphic(sheet, graphic);
			if (items && item && id != 0)
				(*items)[id] = *item;
		};
		const Symbol& symbol = draft.symbol;
		if (!symbol.bounds.isNull())
		{
			SymbolShape bounds;
			bounds.type = SymbolShape::Type::Rect;
			bounds.points = { symbol.bounds.topLeft(), symbol.bounds.bottomRight() };
			bounds.stroke = QStringLiteral("grid");
			bounds.width = kBoundsWidth;
			bounds.dash = { kBoundsDash, kBoundsDash };
			add(bounds, std::nullopt);
		}
		for (std::size_t k = 0; k < symbol.shapes.size(); ++k)
			add(symbol.shapes[k], SymbolItem{ SymbolItem::Kind::Shape, k });
		for (std::size_t k = 0; k < symbol.texts.size(); ++k)
		{
			const SymbolText& field = symbol.texts[k];
			SymbolShape text;
			text.type = SymbolShape::Type::Text;
			text.text = field.text.isEmpty() ? field.key : field.text;
			text.position = field.position;
			text.anchor = field.anchor;
			text.size = field.size;
			text.stroke = QStringLiteral("label");
			add(text, SymbolItem{ SymbolItem::Kind::Text, k });
		}
		for (const PinDecl& pin : draft.pins)
		{
			const SymbolItem item{ SymbolItem::Kind::Pin, std::size_t(pin.id()) };
			SymbolShape dot;
			dot.type = SymbolShape::Type::Circle;
			dot.position = QPointF(pin.position);
			dot.radius = kPinRadius;
			dot.stroke = QStringLiteral("hl");
			dot.fill = QStringLiteral("hl");
			add(dot, item);
			if (!pin.name.isEmpty())
			{
				SymbolShape name;
				name.type = SymbolShape::Type::Text;
				name.text = pin.name;
				name.position = QPointF(pin.position) + QPointF(kPinRadius * 2, -kPinRadius * 2);
				name.anchor = TextAnchor::BottomLeft;
				name.size = kPinTextSize;
				name.stroke = QStringLiteral("hl");
				add(name, item);
			}
		}
		if (draft.mirror)
		{
			// T-220: the contact mirror placeholder, greyed while the mirror is hidden by default.
			const SymbolItem item{ SymbolItem::Kind::Mirror, 0 };
			const QString token = !symbol.mirror || symbol.mirror->shown ? QStringLiteral("label") : QStringLiteral("dead");
			const QPointF anchor = contactMirrorAnchor(symbol);
			SymbolShape box;
			box.type = SymbolShape::Type::Rect;
			box.points = { anchor - QPointF(kMirrorWidth / 2, 0), anchor + QPointF(kMirrorWidth / 2, kMirrorHeight) };
			box.stroke = token;
			box.width = kBoundsWidth;
			box.dash = { kBoundsDash, kBoundsDash };
			add(box, item);
			SymbolShape sample;
			sample.type = SymbolShape::Type::Text;
			sample.text = QStringLiteral("13-14");
			sample.position = anchor + QPointF(0, kMirrorHeight / 2);
			sample.anchor = TextAnchor::Center;
			sample.size = kMirrorTextSize;
			sample.stroke = token;
			add(sample, item);
		}
		return block;
	}

	std::optional<SymbolItem> SymbolScene::itemOf(Id graphic) const
	{
		const auto found = m_items.find(graphic);
		return found == m_items.end() ? std::nullopt : std::optional<SymbolItem>(found->second);
	}

	std::vector<Id> SymbolScene::graphicsOf(const SymbolItem& item) const
	{
		std::vector<Id> graphics;
		for (const auto& [id, of] : m_items)
			if (of == item)
				graphics.push_back(id);
		return graphics;
	}

	std::optional<SymbolItem> SymbolScene::itemAt(const QPointF& point, double tolerance) const
	{
		const Definition* block = m_project.definition(m_block);
		return block ? itemOf(elementAt(m_project, *block, m_sheet, point, tolerance)) : std::nullopt;
	}

	std::vector<SymbolItem> SymbolScene::itemsIn(const QRectF& rect, AreaSelection mode) const
	{
		const Definition* block = m_project.definition(m_block);
		if (!block)
			return {};
		const std::vector<Id> inside = elementsIn(m_project, *block, m_sheet, rect.normalized(), mode);
		const std::set<Id> in(inside.begin(), inside.end());
		std::set<SymbolItem> out;	// items with a graphic not taken
		std::set<SymbolItem> found;
		for (const auto& [id, item] : m_items)
			(in.count(id) ? found : out).insert(item);
		std::vector<SymbolItem> items;
		for (const SymbolItem& item : found)
			if (mode == AreaSelection::Crossing || !out.count(item))
				items.push_back(item);
		return items;
	}

	QRectF SymbolScene::boundsOf(const std::vector<SymbolItem>& items) const
	{
		const Definition* block = m_project.definition(m_block);
		const Sheet* sheet = block ? block->sheet(m_sheet) : nullptr;
		QRectF box;
		if (!sheet)
			return box;
		for (const Graphic& graphic : sheet->graphics())
		{
			const auto found = m_items.find(graphic.id());
			if (found == m_items.end() || std::find(items.begin(), items.end(), found->second) == items.end())
				continue;
			const QRectF drawn = graphicBounds(graphic);
			if (!drawn.isNull())
				box = box.isNull() ? drawn : box.united(drawn);
		}
		return box;
	}

	// ---- SymbolEditor ----

	SymbolEditor::SymbolEditor(ActionHub& hub, const QUuid& definition, QWidget* parent)
		: QWidget(parent)
		, m_hub(hub)
		, m_definition(definition)
	{
		const QString name = QStringLiteral("symbolTab.") + definition.toString(QUuid::WithoutBraces);
		setObjectName(name);

		m_canvas = new SymbolCanvas(*this);
		m_canvas->setObjectName(name + QStringLiteral(".canvas"));
		m_canvas->setTheme(m_theme);

		m_target = std::make_unique<SymbolShapeTarget>(*this);
		m_selectTool = std::make_unique<SymbolSelectTool>(*this);
		for (SymbolShape::Type type : { SymbolShape::Type::Line, SymbolShape::Type::Polyline, SymbolShape::Type::Rect, SymbolShape::Type::Circle,
										SymbolShape::Type::Arc, SymbolShape::Type::Text })
			m_shapeTools.push_back(std::make_unique<ShapeTool>(*m_target, type));
		m_textFieldTool = std::make_unique<SymbolTextFieldTool>(*this);
		m_pinTool = std::make_unique<SymbolPinTool>(*this);

		buildPanel();

		if (const Definition* edited = target())	// T-144: the baseline of the unsaved changes
			m_baseline = *edited;

		ProjectSession& session = hub.session();
		connect(&session, &ProjectSession::documentChanged, this, &SymbolEditor::refresh);
		connect(&session, &ProjectSession::modeChanged, this, &SymbolEditor::refresh);
		connect(m_canvas, &SheetView::statusHintChanged, m_hint, &QLabel::setText);
		refresh();
		m_canvas->setDocument(&m_scene.project(), m_scene.block(), m_scene.sheet());	// fits the drawn symbol
		setTool(Tool::Select);
	}

	SymbolEditor::~SymbolEditor()
	{
		m_canvas->setTool(nullptr);	// the tools go before the canvas
		delete m_panel;	// T-143: it may sit in the Properties dock; its pages refer to this editor
	}

	const Definition* SymbolEditor::part() const
	{
		const Definition* definition = m_hub.session().context().project.definition(m_definition);
		return definition && definition->kind() == Definition::Kind::Part ? definition : nullptr;
	}

	const Definition* SymbolEditor::target() const
	{
		const Project& project = m_hub.session().context().project;
		const Definition* definition = project.definition(m_definition);
		if (!definition)
			return nullptr;
		if (definition->kind() == Definition::Kind::Part)
			return definition;
		return definition->kind() == Definition::Kind::Block && definition->id() != project.root ? definition : nullptr;
	}

	bool SymbolEditor::isBlock() const
	{
		const Definition* definition = target();
		return definition && definition->kind() == Definition::Kind::Block;
	}

	bool SymbolEditor::usesAppearance() const
	{
		return isBlock() && !hasSymbol();
	}

	bool SymbolEditor::useAppearance()
	{
		if (!editable() || !isBlock() || !hasSymbol())
			return false;
		setSelection({});
		return run(QStringLiteral("definition.setSymbol"), { { QStringLiteral("definition"), m_definition.toString(QUuid::WithoutBraces) },
															 { QStringLiteral("standard"), m_standard } });
	}

	QStringList SymbolEditor::themeTokens()
	{
		QStringList tokens;
		for (const char* token : kTokens)
			tokens.append(QString::fromLatin1(token));
		return tokens;
	}

	bool SymbolEditor::editable() const
	{
		const Definition* definition = target();
		return definition && !definition->readOnly() && !m_hub.session().context().simulating();
	}

	void SymbolEditor::setStandard(const QString& standard)
	{
		if ((standard != QLatin1String("IEC") && standard != QLatin1String("ANSI")) || standard == m_standard)
			return;
		m_standard = standard;
		m_selection.clear();
		refresh();
	}

	void SymbolEditor::setTheme(Theme::Kind theme)
	{
		m_theme = theme;
		m_canvas->setTheme(theme);
		updatePanel();	// the colour swatches
	}

	SheetView& SymbolEditor::canvas() const
	{
		return *m_canvas;
	}

	bool SymbolEditor::hasSymbol() const
	{
		const Definition* definition = target();
		return definition && definition->symbols.count(m_standard) > 0;
	}

	void SymbolEditor::setTool(Tool tool)
	{
		m_tool = tool;
		SheetTool* active = m_selectTool.get();
		switch (tool)
		{
		case Tool::Select:
			break;
		case Tool::Line:
		case Tool::Polyline:
		case Tool::Rect:
		case Tool::Circle:
		case Tool::Arc:
		case Tool::Text:
			active = m_shapeTools[std::size_t(int(tool) - int(Tool::Line))].get();
			break;
		case Tool::TextField:
			active = m_textFieldTool.get();
			break;
		case Tool::Pin:
			active = m_pinTool.get();
			break;
		}
		m_canvas->setTool(active);
		m_hint->setText(active->statusHint());
		emit stateChanged();
	}

	void SymbolEditor::setSelection(std::vector<SymbolItem> items)
	{
		const auto exists = [this](const SymbolItem& item) {
			switch (item.kind)
			{
			case SymbolItem::Kind::Shape:
				return item.index < m_draft.symbol.shapes.size();
			case SymbolItem::Kind::Text:
				return item.index < m_draft.symbol.texts.size();
			case SymbolItem::Kind::Pin:
				break;
			case SymbolItem::Kind::Mirror:
				return m_draft.mirror;
			}
			// A block's pins are its ports: shown, not edited here.
			return !isBlock()
				&& std::any_of(m_draft.pins.begin(), m_draft.pins.end(), [&item](const PinDecl& pin) { return std::size_t(pin.id()) == item.index; });
		};
		items.erase(std::remove_if(items.begin(), items.end(), [&exists](const SymbolItem& item) { return !exists(item); }), items.end());
		std::sort(items.begin(), items.end());
		items.erase(std::unique(items.begin(), items.end()), items.end());
		const bool changed = items != m_selection;
		m_selection = std::move(items);
		m_canvas->update();
		updatePanel();
		if (changed)
			emit stateChanged();
	}

	bool SymbolEditor::selectionResizable() const
	{
		return !m_selection.empty() && std::none_of(m_selection.begin(), m_selection.end(), [](const SymbolItem& item) {
				   return item.kind == SymbolItem::Kind::Pin || item.kind == SymbolItem::Kind::Mirror;
			   });
	}

	bool SymbolEditor::run(const QString& command, const QVariantMap& arguments)
	{
		const bool ok = m_hub.run(command, arguments).ok;
		refresh();	// also after a refusal: drop a preview the tool left
		return ok;
	}

	bool SymbolEditor::commit(const SymbolDraft& draft)
	{
		const Definition* definition = target();
		if (!definition || !editable())
			return false;
		// A block's pins are its ports (not edited here); without a symbol of its own it shows its appearance, which the
		// first change turns into its symbol.
		const bool block = definition->kind() == Definition::Kind::Block;
		const bool pinsChanged = !block && !samePins(draft.pins, pinsOf(m_hub.session().context().project, *definition));
		const auto stored = definition->symbols.find(m_standard);
		const bool symbolChanged = stored != definition->symbols.end() ? !(stored->second == draft.symbol)
								   : block							   ? !(m_draft.symbol == draft.symbol)
																	   : !(draft.symbol == Symbol());
		if (!pinsChanged && !symbolChanged)
			return false;
		QVariantMap arguments{ { QStringLiteral("definition"), m_definition.toString(QUuid::WithoutBraces) }, { QStringLiteral("standard"), m_standard } };
		if (symbolChanged)
			arguments.insert(QStringLiteral("symbol"), writeSymbolJson(draft.symbol).toVariantMap());
		if (!pinsChanged)
			return run(QStringLiteral("definition.setSymbol"), arguments);
		QVariantList pins;
		for (const PinDecl& pin : draft.pins)
		{
			QVariantMap record{ { QStringLiteral("x"), pin.position.x() }, { QStringLiteral("y"), pin.position.y() } };
			if (pin.id() != 0)
			{
				record.insert(QStringLiteral("id"), qulonglong(pin.id()));
				record.insert(QStringLiteral("name"), pin.name);
				record.insert(QStringLiteral("designation"), pin.designation);
				if (!signalTypeOf(pin).isEmpty())
					record.insert(QStringLiteral("signalType"), signalTypeOf(pin));
			}
			pins.append(record);
		}
		arguments.insert(QStringLiteral("pins"), pins);
		return run(QStringLiteral("part.setPins"), arguments);
	}

	bool SymbolEditor::addShape(const SymbolShape& shape)
	{
		SymbolDraft draft = m_draft;
		draft.symbol.shapes.push_back(shape);
		if (!commit(draft))
			return false;
		setSelection({ { SymbolItem::Kind::Shape, m_draft.symbol.shapes.size() - 1 } });
		return true;
	}

	bool SymbolEditor::addTextField(const QPointF& position, const QString& text)
	{
		const QString trimmed = text.trimmed();
		if (trimmed.isEmpty())
			return false;
		SymbolDraft draft = m_draft;
		SymbolText field;
		field.key = newTextKey(draft.symbol, trimmed);
		field.text = trimmed;
		field.position = position;
		field.anchor = TextAnchor::Left;
		draft.symbol.texts.push_back(field);
		if (!commit(draft))
			return false;
		setSelection({ { SymbolItem::Kind::Text, m_draft.symbol.texts.size() - 1 } });
		return true;
	}

	bool SymbolEditor::addPins(const std::vector<QPoint>& points)
	{
		if (points.empty())
			return false;
		SymbolDraft draft = m_draft;
		for (const QPoint& point : points)
		{
			PinDecl pin;
			pin.position = point;
			draft.pins.push_back(pin);
		}
		const std::size_t before = m_draft.pins.size();
		if (!commit(draft))
			return false;
		std::vector<SymbolItem> added;
		for (std::size_t k = before; k < m_draft.pins.size(); ++k)
			added.push_back({ SymbolItem::Kind::Pin, std::size_t(m_draft.pins[k].id()) });
		setSelection(added);
		return true;
	}

	bool SymbolEditor::deleteSelection()
	{
		if (m_selection.empty())
			return false;
		SymbolDraft draft = m_draft;
		// Back to front, so the indices still hold (the selection is sorted).
		for (auto item = m_selection.rbegin(); item != m_selection.rend(); ++item)
			switch (item->kind)
			{
			case SymbolItem::Kind::Shape:
				draft.symbol.shapes.erase(draft.symbol.shapes.begin() + std::ptrdiff_t(item->index));
				break;
			case SymbolItem::Kind::Text:
				draft.symbol.texts.erase(draft.symbol.texts.begin() + std::ptrdiff_t(item->index));
				break;
			case SymbolItem::Kind::Pin:
				draft.pins.erase(std::remove_if(draft.pins.begin(), draft.pins.end(), [&item](const PinDecl& pin) { return std::size_t(pin.id()) == item->index; }),
								 draft.pins.end());
				break;
			case SymbolItem::Kind::Mirror:	// T-220: the mirror is not drawn by default any more; the placeholder stays
				if (!draft.symbol.mirror)
					draft.symbol.mirror = SymbolMirror();
				draft.symbol.mirror->shown = false;
				break;
			}
		if (!commit(draft))
			return false;
		setSelection({});
		return true;
	}

	bool SymbolEditor::setMirrorShown(bool shown)
	{
		if (!m_draft.mirror)
			return false;
		SymbolDraft draft = m_draft;
		if (!draft.symbol.mirror)
			draft.symbol.mirror = SymbolMirror();
		draft.symbol.mirror->shown = shown;
		dropDefaultMirror(draft.symbol);
		return commit(draft);
	}

	bool SymbolEditor::resetMirrorPosition()
	{
		if (!m_draft.mirror || !m_draft.symbol.mirror || !m_draft.symbol.mirror->at)
			return false;
		SymbolDraft draft = m_draft;
		draft.symbol.mirror->at.reset();
		dropDefaultMirror(draft.symbol);
		return commit(draft);
	}

	bool SymbolEditor::reorderSelection(ShapeOrder order)
	{
		std::vector<std::size_t> indices;
		std::vector<SymbolItem> others;
		for (const SymbolItem& item : m_selection)
			if (item.kind == SymbolItem::Kind::Shape)
				indices.push_back(item.index);
			else
				others.push_back(item);
		if (indices.empty())
			return false;
		SymbolDraft draft = m_draft;
		const std::vector<std::size_t> placed = reorderShapes(draft.symbol.shapes, indices, order);
		if (!commit(draft))
			return false;
		for (std::size_t index : placed)
			others.push_back({ SymbolItem::Kind::Shape, index });
		setSelection(others);
		return true;
	}

	bool SymbolEditor::groupSelection()
	{
		std::vector<std::size_t> indices;
		std::vector<SymbolItem> shapes;
		for (const SymbolItem& item : m_selection)
			if (item.kind == SymbolItem::Kind::Shape)
			{
				indices.push_back(item.index);
				shapes.push_back(item);
			}
		if (indices.size() < 2)
			return false;
		const QRectF box = m_scene.boundsOf(shapes);
		const QPointF pivot = box.isNull() ? QPointF() : QPointF(std::round(box.center().x() / kSnap) * kSnap, std::round(box.center().y() / kSnap) * kSnap);
		SymbolDraft draft = m_draft;
		const std::optional<std::size_t> group = groupShapes(draft.symbol.shapes, indices, pivot);
		if (!group || !commit(draft))
			return false;
		setSelection({ { SymbolItem::Kind::Shape, *group } });
		return true;
	}

	bool SymbolEditor::ungroupSelection()
	{
		if (m_selection.size() != 1 || m_selection.front().kind != SymbolItem::Kind::Shape)
			return false;
		SymbolDraft draft = m_draft;
		const std::vector<std::size_t> placed = ungroupShape(draft.symbol.shapes, m_selection.front().index);
		if (placed.empty() || !commit(draft))
			return false;
		std::vector<SymbolItem> items;
		for (std::size_t index : placed)
			items.push_back({ SymbolItem::Kind::Shape, index });
		setSelection(items);
		return true;
	}

	bool SymbolEditor::fitBounds()
	{
		std::vector<SymbolItem> shapes;
		for (std::size_t k = 0; k < m_draft.symbol.shapes.size(); ++k)
			shapes.push_back({ SymbolItem::Kind::Shape, k });
		QRectF box = m_scene.boundsOf(shapes);
		bool any = !box.isNull();
		for (const PinDecl& pin : m_draft.pins)
		{
			// QRectF::united skips empty rectangles, so the pins widen the box by hand.
			const QPointF point(pin.position);
			box = any ? QRectF(QPointF(std::min(box.left(), point.x()), std::min(box.top(), point.y())),
							   QPointF(std::max(box.right(), point.x()), std::max(box.bottom(), point.y())))
					  : QRectF(point, point);
			any = true;
		}
		if (!any)
			return false;
		if (box.width() <= 0 || box.height() <= 0)
			box.adjust(-kSnap, -kSnap, kSnap, kSnap);
		SymbolDraft draft = m_draft;
		draft.symbol.bounds = outward(box, kSnap);
		return commit(draft);
	}

	bool SymbolEditor::copyIec()
	{
		const Definition* definition = target();
		if (!definition || m_standard == QLatin1String("IEC"))
			return false;
		const auto iec = definition->symbols.find(QStringLiteral("IEC"));
		if (iec == definition->symbols.end())
			return false;
		SymbolDraft draft = m_draft;
		draft.symbol = iec->second;
		return commit(draft);
	}

	std::optional<QString> SymbolEditor::itemText(const SymbolItem& item) const
	{
		if (item.kind == SymbolItem::Kind::Shape && item.index < m_draft.symbol.shapes.size()
			&& m_draft.symbol.shapes[item.index].type == SymbolShape::Type::Text)
			return m_draft.symbol.shapes[item.index].text;
		if (item.kind == SymbolItem::Kind::Text && item.index < m_draft.symbol.texts.size())
			return m_draft.symbol.texts[item.index].text;
		return std::nullopt;
	}

	QPointF SymbolEditor::itemTextPosition(const SymbolItem& item) const
	{
		if (item.kind == SymbolItem::Kind::Shape && item.index < m_draft.symbol.shapes.size())
			return m_draft.symbol.shapes[item.index].position;
		if (item.kind == SymbolItem::Kind::Text && item.index < m_draft.symbol.texts.size())
			return m_draft.symbol.texts[item.index].position;
		return QPointF();
	}

	bool SymbolEditor::setItemText(const SymbolItem& item, const QString& text)
	{
		if (!itemText(item))
			return false;
		SymbolDraft draft = m_draft;
		if (item.kind == SymbolItem::Kind::Shape)
		{
			if (text.trimmed().isEmpty())
				return false;	// an empty text shape would not draw: delete it instead
			draft.symbol.shapes[item.index].text = text;
		}
		else
			draft.symbol.texts[item.index].text = text.trimmed();
		return commit(draft);
	}

	SymbolDraft SymbolEditor::moved(const QPointF& delta) const
	{
		SymbolDraft draft = m_draft;
		const bool pins = std::any_of(m_selection.begin(), m_selection.end(), [](const SymbolItem& item) { return item.kind == SymbolItem::Kind::Pin; });
		const QPointF step = pins ? QPointF(std::round(delta.x()), std::round(delta.y())) : delta;
		for (const SymbolItem& item : m_selection)
			switch (item.kind)
			{
			case SymbolItem::Kind::Shape:
				translateShape(draft.symbol.shapes[item.index], step);
				break;
			case SymbolItem::Kind::Text:
				translateText(draft.symbol.texts[item.index], step);
				break;
			case SymbolItem::Kind::Pin:
				for (PinDecl& pin : draft.pins)
					if (std::size_t(pin.id()) == item.index)
						pin.position += QPoint(int(step.x()), int(step.y()));
				break;
			case SymbolItem::Kind::Mirror:	// T-220: from wherever it is drawn now
			{
				const QPointF at = contactMirrorAnchor(draft.symbol) + step;
				if (!draft.symbol.mirror)
					draft.symbol.mirror = SymbolMirror();
				draft.symbol.mirror->at = at;
				break;
			}
			}
		return draft;
	}

	SymbolDraft SymbolEditor::scaled(const QPointF& origin, double sx, double sy) const
	{
		SymbolDraft draft = m_draft;
		for (const SymbolItem& item : m_selection)
			if (item.kind == SymbolItem::Kind::Shape)
				scaleShape(draft.symbol.shapes[item.index], origin, sx, sy);
			else if (item.kind == SymbolItem::Kind::Text)
				scaleText(draft.symbol.texts[item.index], origin, sx, sy);
		return draft;
	}

	SymbolDraft SymbolEditor::styled(const std::function<void(SymbolShape&)>& change) const
	{
		SymbolDraft draft = m_draft;
		for (const SymbolItem& item : m_selection)
			if (item.kind == SymbolItem::Kind::Shape)
				applyStyle(draft.symbol.shapes[item.index], change);
		return draft;
	}

	int SymbolEditor::pinsPerGesture() const
	{
		const Definition* definition = target();
		const std::optional<PinRule> rule = definition ? behaviourPinRule(*definition) : std::nullopt;
		if (!rule)
			return 1;
		const int count = int(m_draft.pins.size());
		for (int more = 1; more <= 6; ++more)
			if (rule->allows(count + more))
				return more;
		return 1;
	}

	QStringList SymbolEditor::textCompletions() const
	{
		QStringList completions{ QStringLiteral("{tag}") };
		if (const Definition* definition = target())
			for (const ParameterDecl& parameter : definition->parameters)
				completions.append(QLatin1Char('{') + parameter.key + QLatin1Char('}'));
		return completions;
	}

	void SymbolEditor::setPreview(const std::optional<SymbolDraft>& draft)
	{
		if (draft)
			m_preview = m_scene.build(*draft);
		else
			m_preview.reset();
		m_canvas->update();
	}

	void SymbolEditor::addPage(QWidget* page, const QString& title)
	{
		m_pages->addTab(page, title);
	}

	QImage SymbolEditor::previewImage(Theme::Kind theme) const
	{
		const auto found = m_previewImages.find(theme);
		return found == m_previewImages.end() ? QImage() : found->second;
	}

	bool SymbolEditor::isModified() const
	{
		const Definition* definition = target();
		if (!definition || definition->readOnly())
			return false;
		return m_created || !m_baseline || !sameEditedContent(*definition, *m_baseline);
	}

	void SymbolEditor::markSaved()
	{
		const Definition* definition = target();
		if (!definition)
			return;
		m_baseline = *definition;
		m_created = false;
	}

	bool SymbolEditor::sameEditedContent(const Definition& a, const Definition& b)
	{
		if (std::tie(a.name, a.description, a.category, a.categoryName, a.tagLetter, a.drives, a.symbols)
			!= std::tie(b.name, b.description, b.category, b.categoryName, b.tagLetter, b.drives, b.symbols))
			return false;
		if (a.kind() != Definition::Kind::Part || b.kind() != Definition::Kind::Part)
			return a.kind() == b.kind();
		static const Project kNoProject;	// a part's pinsOf() are its declared pins, whatever the project
		return pinsOf(kNoProject, a) == pinsOf(kNoProject, b) && std::tie(a.parameters, a.actions, a.resources) == std::tie(b.parameters, b.actions, b.resources);
	}

	void SymbolEditor::restoreEditedContent(Definition& definition, const Definition& baseline)
	{
		if (definition.kind() == Definition::Kind::Part && baseline.kind() == Definition::Kind::Part)
		{
			// A part has nothing the editor does not edit but its bookkeeping: the baseline with the current one of that.
			Definition restored = baseline;
			restored.revision = definition.revision;
			restored.changeNotes = definition.changeNotes;
			restored.setNextId(definition.nextId());
			definition = restored;
			return;
		}
		definition.name = baseline.name;
		definition.description = baseline.description;
		definition.category = baseline.category;
		definition.categoryName = baseline.categoryName;
		definition.tagLetter = baseline.tagLetter;
		definition.drives = baseline.drives;
		definition.symbols = baseline.symbols;
		for (const Resource& resource : baseline.resources)	// an image shape put back finds its image
			if (std::none_of(definition.resources.begin(), definition.resources.end(), [&resource](const Resource& r) { return r.id == resource.id; }))
				definition.resources.push_back(resource);
	}

	void SymbolEditor::refresh()
	{
		const Definition* definition = target();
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
		setEnabled(true);
		SymbolDraft draft;
		const Project& project = m_hub.session().context().project;
		draft.pins = pinsOf(project, *definition);	// a part: its declared pins; a block: its ports
		const auto symbol = definition->symbols.find(m_standard);
		if (symbol != definition->symbols.end())
			draft.symbol = symbol->second;
		else if (definition->kind() == Definition::Kind::Block)	// its appearance, the start of its own symbol
			draft.symbol = Painting::blockSymbol(*definition, draft.pins, blockSize(project, *definition), uiLanguage());
		draft.resources = definition->resources;
		draft.mirror = isDriver(*definition);	// T-220: the sheet draws a contact mirror under it
		m_draft = std::move(draft);
		m_preview.reset();
		updateCanvas();
		setSelection(m_selection);	// drops elements that are gone; fills the panel
		updatePreviews();
		emit stateChanged();
	}

	void SymbolEditor::updateCanvas()
	{
		m_scene.set(m_draft);
		m_canvas->update();
	}

	void SymbolEditor::updatePreviews()
	{
		if (!m_panel)
			return;	// deleted with the window's Properties dock
		const Definition* definition = target();
		for (const auto& [kind, label] : m_previews)
		{
			const QImage image = definition ? renderThumbnail(*definition, QSize(kPreviewPixels, kPreviewPixels), Theme::get(kind), m_standard,
															  &m_hub.session().context().project, uiLanguage())
											: QImage();
			m_previewImages[kind] = image;
			label->setPixmap(QPixmap::fromImage(image));
		}
	}

	void SymbolEditor::buildPanel()
	{
		const QString name = objectName();
		// T-143: the pages sit in a panel the window shows in the Properties dock while this editor is the active tab.
		m_panel = new QWidget(this);
		m_panel->setObjectName(name + QStringLiteral(".panel"));
		m_panel->setVisible(false);
		// The Properties dock keeps the width the part forms ask for (T-140); the pages take what it has.
		m_panel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		m_pages = new QTabWidget(m_panel);
		m_pages->setObjectName(name + QStringLiteral(".pages"));
		QWidget* page = new QWidget(m_pages);
		page->setObjectName(name + QStringLiteral(".page.symbol"));
		QVBoxLayout* pageLayout = new QVBoxLayout(page);

		m_readOnly = new QLabel(tr("This part is read-only. Copy it (Library: Edit Copy) to change its symbol."), page);
		m_readOnly->setObjectName(name + QStringLiteral(".readOnly"));
		m_readOnly->setWordWrap(true);
		pageLayout->addWidget(m_readOnly);

		// Standard.
		m_standardBox = new QComboBox(page);
		m_standardBox->setObjectName(name + QStringLiteral(".standard"));
		m_standardBox->addItem(tr("IEC"), QStringLiteral("IEC"));
		m_standardBox->addItem(tr("ANSI"), QStringLiteral("ANSI"));
		m_standardBox->setToolTip(tr("The symbol standard edited here. Sheets draw the IEC symbol."));
		connect(m_standardBox, &QComboBox::activated, this, [this](int index) { setStandard(m_standardBox->itemData(index).toString()); });
		m_copyIec = new QPushButton(tr("Copy IEC"), page);
		m_copyIec->setObjectName(name + QStringLiteral(".copyIec"));
		m_copyIec->setToolTip(tr("Starts this standard's symbol as a copy of the IEC symbol."));
		connect(m_copyIec, &QPushButton::clicked, this, [this]() { copyIec(); });
		QHBoxLayout* standardRow = new QHBoxLayout;
		standardRow->addWidget(m_standardBox, 1);
		standardRow->addWidget(m_copyIec);
		QFormLayout* standardForm = new QFormLayout;
		standardForm->addRow(tr("Standard"), standardRow);
		pageLayout->addLayout(standardForm);

		// A block: its own symbol or its appearance (T-119).
		m_appearance = new QLabel(page);
		m_appearance->setObjectName(name + QStringLiteral(".appearance"));
		m_appearance->setWordWrap(true);
		m_useAppearance = new QPushButton(tr("Use Appearance"), page);
		m_useAppearance->setObjectName(name + QStringLiteral(".useAppearance"));
		m_useAppearance->setToolTip(tr("Removes the block's own symbol of this standard; the block is drawn from its appearance again."));
		connect(m_useAppearance, &QPushButton::clicked, this, [this]() { useAppearance(); });
		pageLayout->addWidget(m_appearance);
		pageLayout->addWidget(m_useAppearance);

		// Bounds.
		QGroupBox* boundsBox = new QGroupBox(tr("Bounds"), page);
		QFormLayout* boundsForm = new QFormLayout(boundsBox);
		const char* boundsNames[] = { "x", "y", "width", "height" };
		const QString boundsLabels[] = { tr("X"), tr("Y"), tr("Width"), tr("Height") };
		for (int k = 0; k < 4; ++k)
		{
			QDoubleSpinBox* field = new QDoubleSpinBox(boundsBox);
			field->setObjectName(name + QStringLiteral(".bounds.") + QString::fromLatin1(boundsNames[k]));
			field->setDecimals(2);
			field->setSingleStep(kSnap);
			field->setRange(k < 2 ? -kMaxBounds : 0, kMaxBounds);
			field->setKeyboardTracking(false);
			connect(field, &QDoubleSpinBox::valueChanged, this, [this]() { commitBounds(); });
			m_bounds[k] = field;
			boundsForm->addRow(boundsLabels[k], field);
		}
		m_fitBounds = new QPushButton(tr("Fit to Drawing"), boundsBox);
		m_fitBounds->setObjectName(name + QStringLiteral(".fitBounds"));
		m_fitBounds->setToolTip(tr("Sets the bounds to the box of the shapes and pins."));
		connect(m_fitBounds, &QPushButton::clicked, this, [this]() { fitBounds(); });
		boundsForm->addRow(m_fitBounds);
		pageLayout->addWidget(boundsBox);

		// The selection's style, text and pin.
		m_selectionBox = new QGroupBox(tr("Selection"), page);
		QFormLayout* style = new QFormLayout(m_selectionBox);
		const auto tokenBox = [&](const char* field) {
			QComboBox* box = new QComboBox(m_selectionBox);
			box->setObjectName(name + QStringLiteral(".style.") + QString::fromLatin1(field));
			box->addItem(tr("None"), QString());
			for (const char* token : kTokens)
				box->addItem(QString::fromLatin1(token), QString::fromLatin1(token));
			return box;
		};
		m_stroke = tokenBox("stroke");
		m_fill = tokenBox("fill");
		connect(m_stroke, &QComboBox::activated, this, [this](int index) {
			const QString token = m_stroke->itemData(index).toString();
			commitStyle([token](SymbolShape& shape) { shape.stroke = token; });
		});
		connect(m_fill, &QComboBox::activated, this, [this](int index) {
			const QString token = m_fill->itemData(index).toString();
			commitStyle([token](SymbolShape& shape) {
				if (shape.type != SymbolShape::Type::Line && shape.type != SymbolShape::Type::Text)
					shape.fill = token;
			});
		});
		m_width = new QDoubleSpinBox(m_selectionBox);
		m_width->setObjectName(name + QStringLiteral(".style.width"));
		m_width->setRange(0, kMaxWidth);
		m_width->setSingleStep(0.05);
		m_width->setDecimals(2);
		m_width->setSpecialValueText(tr("Theme"));
		m_width->setKeyboardTracking(false);
		connect(m_width, &QDoubleSpinBox::valueChanged, this, [this](double width) {
			if (!m_updating)
				commitStyle([width](SymbolShape& shape) {
					if (shape.type != SymbolShape::Type::Text)
						shape.width = width;
				});
		});
		m_size = new QDoubleSpinBox(m_selectionBox);
		m_size->setObjectName(name + QStringLiteral(".style.size"));
		m_size->setRange(0, kMaxSize);
		m_size->setSingleStep(0.1);
		m_size->setDecimals(2);
		m_size->setSpecialValueText(tr("Theme"));
		m_size->setKeyboardTracking(false);
		connect(m_size, &QDoubleSpinBox::valueChanged, this, [this](double size) {
			if (!m_updating)
				commitSize(size);
		});
		m_bold = new QCheckBox(tr("Bold"), m_selectionBox);
		m_bold->setObjectName(name + QStringLiteral(".style.bold"));
		connect(m_bold, &QCheckBox::clicked, this, [this](bool bold) {
			commitStyle([bold](SymbolShape& shape) {
				if (shape.type == SymbolShape::Type::Text)
					shape.bold = bold;
			});
		});
		m_text = new QLineEdit(m_selectionBox);
		m_text->setObjectName(name + QStringLiteral(".text"));
		connect(m_text, &QLineEdit::editingFinished, this, [this]() {
			if (!m_updating && m_selection.size() == 1 && itemText(m_selection.front()) && *itemText(m_selection.front()) != m_text->text())
				if (!setItemText(m_selection.front(), m_text->text()))
					updatePanel();	// back to the stored text
		});
		m_pinName = new QLineEdit(m_selectionBox);
		m_pinName->setObjectName(name + QStringLiteral(".pin.name"));
		m_pinDesignation = new QLineEdit(m_selectionBox);
		m_pinDesignation->setObjectName(name + QStringLiteral(".pin.designation"));
		connect(m_pinName, &QLineEdit::editingFinished, this, [this]() { commitPin(); });
		connect(m_pinDesignation, &QLineEdit::editingFinished, this, [this]() { commitPin(); });
		// T-196: the signal type of a logic pin.
		m_pinSignalType = new QComboBox(m_selectionBox);
		m_pinSignalType->setObjectName(name + QStringLiteral(".pin.signalType"));
		m_pinSignalType->addItem(tr("Bit"), Keys::kBit);
		m_pinSignalType->addItem(tr("Integer"), Keys::kInt);
		m_pinSignalType->addItem(tr("Real"), Keys::kReal);
		m_pinSignalType->setToolTip(tr("Signal type of a logic pin: all pins on one logic net must have the same type."));
		connect(m_pinSignalType, &QComboBox::activated, this, [this](int) { commitPin(); });
		style->addRow(tr("Stroke"), m_stroke);
		style->addRow(tr("Fill"), m_fill);
		style->addRow(tr("Line width"), m_width);
		style->addRow(tr("Text size"), m_size);
		style->addRow(QString(), m_bold);
		style->addRow(tr("Text"), m_text);
		style->addRow(tr("Pin name"), m_pinName);
		style->addRow(tr("Terminal designation"), m_pinDesignation);
		style->addRow(tr("Signal type"), m_pinSignalType);
		pageLayout->addWidget(m_selectionBox);

		// T-220: the contact mirror of a driver part.
		m_mirrorBox = new QGroupBox(tr("Contact mirror"), page);
		m_mirrorBox->setObjectName(name + QStringLiteral(".mirror"));
		QVBoxLayout* mirrorLayout = new QVBoxLayout(m_mirrorBox);
		m_mirrorShown = new QCheckBox(tr("Show contact mirror by default"), m_mirrorBox);
		m_mirrorShown->setObjectName(name + QStringLiteral(".mirror.shown"));
		m_mirrorShown->setToolTip(tr("Off: placed parts draw no contact mirror unless Properties shows it for one part. "
									 "The dashed box on the canvas marks where the mirror goes; drag it to move it."));
		connect(m_mirrorShown, &QCheckBox::clicked, this, [this](bool shown) {
			if (!setMirrorShown(shown))
				updatePanel();
		});
		m_mirrorReset = new QPushButton(tr("Default Position"), m_mirrorBox);
		m_mirrorReset->setObjectName(name + QStringLiteral(".mirror.reset"));
		m_mirrorReset->setToolTip(tr("Puts the contact mirror back centred below the drawing."));
		connect(m_mirrorReset, &QPushButton::clicked, this, [this]() { resetMirrorPosition(); });
		mirrorLayout->addWidget(m_mirrorShown);
		mirrorLayout->addWidget(m_mirrorReset);
		pageLayout->addWidget(m_mirrorBox);

		// The previews in the three themes.
		QGroupBox* previewBox = new QGroupBox(tr("Preview"), page);
		QHBoxLayout* previews = new QHBoxLayout(previewBox);
		for (Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
		{
			QLabel* label = new QLabel(previewBox);
			label->setObjectName(name + QStringLiteral(".preview.") + QString::fromLatin1(themeName(kind)));
			label->setFixedSize(kPreviewPixels + 4, kPreviewPixels + 4);
			label->setAlignment(Qt::AlignCenter);
			const Theme& theme = Theme::get(kind);
			label->setStyleSheet(QStringLiteral("QLabel { background-color: %1; border: 1px solid %2; }").arg(theme.bg.name(), theme.border.name()));
			m_previews[kind] = label;
			previews->addWidget(label);
		}
		previews->addStretch();
		pageLayout->addWidget(previewBox);
		pageLayout->addStretch();
		m_pages->addTab(page, tr("Symbol"));

		m_hint = new QLabel(this);
		m_hint->setObjectName(name + QStringLiteral(".hint"));
		m_hint->setWordWrap(true);
		m_hint->setEnabled(false);

		QVBoxLayout* side = new QVBoxLayout(m_panel);
		side->setContentsMargins(0, 0, 0, 0);
		side->addWidget(m_pages, 1);

		// The canvas takes the tab's full width; the tool hint goes below it.
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(m_canvas, 1);
		layout->addWidget(m_hint);
	}

	void SymbolEditor::updatePanel()
	{
		if (!m_panel)
			return;	// not built yet, or deleted with the window's Properties dock
		m_updating = true;
		const bool editing = editable();
		const Definition* definition = target();
		const bool block = definition && definition->kind() == Definition::Kind::Block;
		m_readOnly->setText(block ? tr("This block is read-only. Make a local copy (Project panel) to change its symbol.")
								  : tr("This part is read-only. Copy it (Library: Edit Copy) to change its symbol."));
		m_readOnly->setVisible(definition && definition->readOnly());
		m_appearance->setVisible(block);
		m_appearance->setText(usesAppearance() ? tr("The block is drawn from its appearance. Any change gives it its own symbol, starting from this drawing.")
											   : tr("The block has its own symbol; its pins stay where the appearance places them."));
		m_useAppearance->setVisible(block);
		m_useAppearance->setEnabled(editing && block && hasSymbol());
		m_standardBox->setCurrentIndex(m_standardBox->findData(m_standard));
		m_copyIec->setEnabled(editing && m_standard != QLatin1String("IEC") && !hasSymbol() && definition && definition->symbols.count(QStringLiteral("IEC")));

		const QRectF& bounds = m_draft.symbol.bounds;
		const double values[] = { bounds.x(), bounds.y(), bounds.width(), bounds.height() };
		for (int k = 0; k < 4; ++k)
		{
			if (!m_bounds[k]->hasFocus())
				m_bounds[k]->setValue(values[k]);
			m_bounds[k]->setEnabled(editing);
		}
		m_fitBounds->setEnabled(editing);

		// The style of the first selected shape; the fields that apply to something selected are enabled.
		const SymbolShape* first = nullptr;
		bool lines = false;
		bool fills = false;
		bool texts = false;
		bool fieldTexts = false;
		for (const SymbolItem& item : m_selection)
		{
			if (item.kind == SymbolItem::Kind::Text)
				fieldTexts = true;
			if (item.kind != SymbolItem::Kind::Shape)
				continue;
			const std::function<void(const SymbolShape&)> visit = [&](const SymbolShape& shape) {
				if (shape.type == SymbolShape::Type::Group)
				{
					for (const SymbolShape& inner : shape.shapes)
						visit(inner);
					return;
				}
				if (shape.type == SymbolShape::Type::Image || shape.type == SymbolShape::Type::Unknown)
					return;
				if (!first)
					first = &shape;
				texts = texts || shape.type == SymbolShape::Type::Text;
				lines = lines || shape.type != SymbolShape::Type::Text;
				fills = fills || (shape.type != SymbolShape::Type::Line && shape.type != SymbolShape::Type::Text);
			};
			visit(m_draft.symbol.shapes[item.index]);
		}
		const Theme& theme = Theme::get(m_theme);
		for (QComboBox* box : { m_stroke, m_fill })
			for (int k = 1; k < box->count(); ++k)
			{
				QPixmap swatch(12, 12);
				swatch.fill(theme.token(box->itemData(k).toString()));
				box->setItemIcon(k, QIcon(swatch));
			}
		m_stroke->setCurrentIndex(first ? std::max(0, m_stroke->findData(first->stroke)) : 0);
		m_fill->setCurrentIndex(first ? std::max(0, m_fill->findData(first->fill)) : 0);
		m_stroke->setEnabled(editing && first != nullptr);
		m_fill->setEnabled(editing && fills);
		m_width->setValue(first ? first->width : 0);
		m_width->setEnabled(editing && lines);
		double size = 0;
		if (first && first->type == SymbolShape::Type::Text)
			size = first->size;
		else
			for (const SymbolItem& item : m_selection)
				if (item.kind == SymbolItem::Kind::Text)
				{
					size = m_draft.symbol.texts[item.index].size;
					break;
				}
		m_size->setValue(size);
		m_size->setEnabled(editing && (texts || fieldTexts));
		m_bold->setChecked(first && first->type == SymbolShape::Type::Text && first->bold);
		m_bold->setEnabled(editing && texts);
		const std::optional<QString> text = m_selection.size() == 1 ? itemText(m_selection.front()) : std::nullopt;
		if (!m_text->hasFocus() || !text)
			m_text->setText(text.value_or(QString()));
		m_text->setEnabled(editing && text.has_value());
		if (text && m_selection.front().kind == SymbolItem::Kind::Text)
			m_text->setToolTip(tr("Template of text field \"%1\": {tag}, {<parameter>}").arg(m_draft.symbol.texts[m_selection.front().index].key));
		else
			m_text->setToolTip(QString());
		const PinDecl* pin = nullptr;
		if (m_selection.size() == 1 && m_selection.front().kind == SymbolItem::Kind::Pin)
			for (const PinDecl& candidate : m_draft.pins)
				if (std::size_t(candidate.id()) == m_selection.front().index)
					pin = &candidate;
		if (!m_pinName->hasFocus() || !pin)
			m_pinName->setText(pin ? pin->name : QString());
		if (!m_pinDesignation->hasFocus() || !pin)
			m_pinDesignation->setText(pin ? pin->designation : QString());
		m_pinName->setEnabled(editing && pin != nullptr);
		m_pinDesignation->setEnabled(editing && pin != nullptr);
		const QString signalType = pin ? signalTypeOf(*pin) : QString();
		m_pinSignalType->setCurrentIndex(signalType.isEmpty() ? 0 : std::max(0, m_pinSignalType->findData(signalType)));
		m_pinSignalType->setEnabled(editing && !block && !signalType.isEmpty());	// a block's pin: its port's parameter

		const std::optional<SymbolMirror>& mirror = m_draft.symbol.mirror;
		m_mirrorBox->setVisible(m_draft.mirror);
		m_mirrorShown->setChecked(!mirror || mirror->shown);
		m_mirrorShown->setEnabled(editing);
		m_mirrorReset->setEnabled(editing && mirror && mirror->at);
		m_updating = false;
	}

	void SymbolEditor::commitStyle(const std::function<void(SymbolShape&)>& change)
	{
		if (m_updating)
			return;
		if (!commit(styled(change)))
			updatePanel();
	}

	void SymbolEditor::commitSize(double size)
	{
		SymbolDraft draft = styled([size](SymbolShape& shape) {
			if (shape.type == SymbolShape::Type::Text)
				shape.size = size;
		});
		for (const SymbolItem& item : m_selection)
			if (item.kind == SymbolItem::Kind::Text)
				draft.symbol.texts[item.index].size = size;
		if (!commit(draft))
			updatePanel();
	}

	void SymbolEditor::commitBounds()
	{
		if (m_updating)
			return;
		SymbolDraft draft = m_draft;
		draft.symbol.bounds = QRectF(m_bounds[0]->value(), m_bounds[1]->value(), m_bounds[2]->value(), m_bounds[3]->value());
		if (!commit(draft))
			updatePanel();
	}

	void SymbolEditor::commitPin()
	{
		if (m_updating || m_selection.size() != 1 || m_selection.front().kind != SymbolItem::Kind::Pin)
			return;
		SymbolDraft draft = m_draft;
		for (PinDecl& pin : draft.pins)
			if (std::size_t(pin.id()) == m_selection.front().index)
			{
				const QString name = m_pinName->text().trimmed();
				if (!name.isEmpty())
					pin.name = name;
				pin.designation = m_pinDesignation->text().trimmed();
				if (!signalTypeOf(pin).isEmpty())
					pin.signalType = m_pinSignalType->currentData().toString();
			}
		if (!commit(draft))
			updatePanel();
	}
}

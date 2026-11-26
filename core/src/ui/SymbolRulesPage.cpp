// @file SymbolRulesPage.cpp
// @brief SymbolRulesPage and SymbolAnimationPreview: the animation rules of a symbol's shapes and their local preview.
#include "ui/SymbolRulesPage.h"
#include "../render/SymbolPainter.h"
#include "simulation/Compile.h"
#include "ui/SymbolEditor.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kPinDot = 0.15;		// grid units
		constexpr double kMargin = 0.5;
		constexpr double kMaxDuration = 60;		// seconds
		constexpr double kSignalRange = 10000;
		constexpr Id kInstance = 1;

		enum StateColumn
		{
			SignalColumn,
			TestColumn,
			CompareColumn,
			ValueColumn,
			StateColumnCount
		};

		const SymbolRule::Target kTargets[] = { SymbolRule::Target::Visible, SymbolRule::Target::Opacity, SymbolRule::Target::Stroke, SymbolRule::Target::Fill,
												SymbolRule::Target::Offset,	 SymbolRule::Target::Rotation, SymbolRule::Target::Scale,  SymbolRule::Target::DashOffset,
												SymbolRule::Target::Glow,	 SymbolRule::Target::Text };

		QString targetName(SymbolRule::Target target)
		{
			switch (target)
			{
			case SymbolRule::Target::Visible:
				return SymbolRulesPage::tr("Visible");
			case SymbolRule::Target::Opacity:
				return SymbolRulesPage::tr("Opacity");
			case SymbolRule::Target::Stroke:
				return SymbolRulesPage::tr("Stroke");
			case SymbolRule::Target::Fill:
				return SymbolRulesPage::tr("Fill");
			case SymbolRule::Target::Offset:
				return SymbolRulesPage::tr("Offset");
			case SymbolRule::Target::Rotation:
				return SymbolRulesPage::tr("Rotation");
			case SymbolRule::Target::Scale:
				return SymbolRulesPage::tr("Scale");
			case SymbolRule::Target::Glow:
				return SymbolRulesPage::tr("Glow");
			case SymbolRule::Target::Text:
				return SymbolRulesPage::tr("Value text");
			case SymbolRule::Target::DashOffset:
				break;
			}
			return SymbolRulesPage::tr("Dash offset");
		}

		QString shapeName(SymbolShape::Type type)
		{
			switch (type)
			{
			case SymbolShape::Type::Line:
				return SymbolRulesPage::tr("line");
			case SymbolShape::Type::Polyline:
				return SymbolRulesPage::tr("polyline");
			case SymbolShape::Type::Rect:
				return SymbolRulesPage::tr("rectangle");
			case SymbolShape::Type::Circle:
				return SymbolRulesPage::tr("circle");
			case SymbolShape::Type::Arc:
				return SymbolRulesPage::tr("arc");
			case SymbolShape::Type::Text:
				return SymbolRulesPage::tr("text");
			case SymbolShape::Type::Group:
				return SymbolRulesPage::tr("group");
			case SymbolShape::Type::Image:
				return SymbolRulesPage::tr("image");
			case SymbolShape::Type::Unknown:
				break;
			}
			return SymbolRulesPage::tr("shape");
		}

		QString numberText(double value)
		{
			return QString::number(value, 'g', 6);
		}

		QString arrowText()
		{
			return QStringLiteral(" ") + QChar(0x2192) + QStringLiteral(" ");
		}

		QString timesText()
		{
			return QStringLiteral(" ") + QChar(0x00d7) + QStringLiteral(" ");
		}

		std::optional<double> numberOf(QString text)
		{
			text = text.trimmed().replace(QLatin1Char(','), QLatin1Char('.'));
			bool ok = false;
			const double value = text.toDouble(&ok);
			return ok && std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
		}

		QString conditionValueText(const std::variant<bool, double, QString>& value)
		{
			if (const bool* on = std::get_if<bool>(&value))
				return *on ? QStringLiteral("true") : QStringLiteral("false");
			if (const double* number = std::get_if<double>(&value))
				return numberText(*number);
			return std::get<QString>(value);
		}

		std::variant<bool, double, QString> conditionValueOf(const QString& text)
		{
			const QString trimmed = text.trimmed();
			if (trimmed == QLatin1String("true"))
				return true;
			if (trimmed == QLatin1String("false"))
				return false;
			if (const std::optional<double> number = numberOf(trimmed))
				return *number;
			return trimmed;
		}

		QString conditionText(const SymbolCondition& when)
		{
			switch (when.test)
			{
			case SymbolCondition::Test::On:
				return when.signal;
			case SymbolCondition::Test::Off:
				return QLatin1Char('!') + when.signal;
			case SymbolCondition::Test::Equal:
				return when.signal + QStringLiteral(" == ") + conditionValueText(when.value);
			case SymbolCondition::Test::Greater:
				return when.signal + QStringLiteral(" > ") + conditionValueText(when.value);
			case SymbolCondition::Test::Less:
				break;
			}
			return when.signal + QStringLiteral(" < ") + conditionValueText(when.value);
		}

		bool pointTarget(SymbolRule::Target target)
		{
			return target == SymbolRule::Target::Offset || target == SymbolRule::Target::Scale;
		}

		SymbolValue factorDefault(SymbolRule::Target target)
		{
			return pointTarget(target) ? SymbolValue(QPointF(1, 1)) : SymbolValue(1.0);
		}

		// Visits every rule of `shapes`, groups included.
		void forEachRule(const std::vector<SymbolShape>& shapes, const std::function<void(const SymbolRule&)>& visit)
		{
			for (const SymbolShape& shape : shapes)
			{
				for (const SymbolRule& rule : shape.rules)
					visit(rule);
				forEachRule(shape.shapes, visit);
			}
		}

		std::size_t ruleCount(const SymbolShape& shape)
		{
			std::size_t count = shape.rules.size();
			for (const SymbolShape& inner : shape.shapes)
				count += ruleCount(inner);
			return count;
		}
	}

	// ---- SymbolAnimationPreview ----

	SymbolAnimationPreview::SymbolAnimationPreview(SymbolEditor& editor, QWidget* parent)
		: QWidget(parent)
		, m_editor(editor)
	{
		setMinimumSize(kPixels, kPixels);
		m_timer = new QTimer(this);
		m_timer->setInterval(int(kTick * 1000));
		connect(m_timer, &QTimer::timeout, this, [this]() { advance(kTick); });
	}

	QSize SymbolAnimationPreview::sizeHint() const
	{
		return QSize(kPixels, kPixels);
	}

	void SymbolAnimationPreview::setSymbol(const Symbol& symbol, const std::vector<PinDecl>& pins)
	{
		m_pins = pins;
		if (!(symbol == m_symbol))
		{
			m_symbol = symbol;
			m_state.clear();
			m_time = 0.0;
			m_moving = false;
			forEachRule(m_symbol.shapes, [this](const SymbolRule& rule) {
				m_moving = m_moving || rule.kind == SymbolRule::Kind::Rate || rule.transition.has_value()
						   || std::any_of(rule.states.begin(), rule.states.end(), [](const SymbolState& state) { return state.transition.has_value(); });
			});
		}
		advance(0.0);
		updateTimer();
	}

	void SymbolAnimationPreview::setSignal(const QString& signal, const SignalValue& value)
	{
		m_signals[signal] = value;
		advance(0.0);
	}

	std::optional<SignalValue> SymbolAnimationPreview::signal(const QString& signal) const
	{
		const auto found = m_signals.find(signal);
		return found == m_signals.end() ? std::nullopt : std::optional<SignalValue>(found->second);
	}

	void SymbolAnimationPreview::advance(double seconds)
	{
		m_time += std::max(0.0, seconds);
		m_state.update({}, kInstance, m_symbol, [this](const QString& name) { return signal(name); }, m_time);
		update();
	}

	void SymbolAnimationPreview::restart()
	{
		m_state.clear();
		m_time = 0.0;
		advance(0.0);
	}

	const AnimatedValue* SymbolAnimationPreview::value(std::size_t rule) const
	{
		return m_state.value({}, kInstance, rule);
	}

	QImage SymbolAnimationPreview::image(const QSize& size) const
	{
		QImage image(size, QImage::Format_ARGB32_Premultiplied);
		QPainter painter(&image);
		paint(painter, size);
		return image;
	}

	QRectF SymbolAnimationPreview::area() const
	{
		QRectF box = m_symbol.bounds.normalized();
		for (const PinDecl& pin : m_pins)
		{
			const QRectF dot(QPointF(pin.position) - QPointF(kPinDot, kPinDot), QSizeF(2 * kPinDot, 2 * kPinDot));
			box = box.isNull() ? dot : box.united(dot);
		}
		if (box.isNull())
			box = QRectF(-2, -2, 4, 4);
		return box.adjusted(-kMargin, -kMargin, kMargin, kMargin);
	}

	QPointF SymbolAnimationPreview::imagePosition(const QPointF& point, const QSize& size) const
	{
		const QRectF box = area();
		const double scale = std::min(size.width() / box.width(), size.height() / box.height());
		return QPointF(size.width() / 2.0, size.height() / 2.0) + (point - box.center()) * scale;
	}

	void SymbolAnimationPreview::paint(QPainter& painter, const QSize& size) const
	{
		const Theme& theme = Theme::get(m_editor.theme());
		painter.fillRect(QRect(QPoint(0, 0), size), theme.bg);
		const QRectF box = area();
		const double scale = std::min(size.width() / box.width(), size.height() / box.height());
		painter.setRenderHint(QPainter::Antialiasing);
		painter.translate(size.width() / 2.0, size.height() / 2.0);
		painter.scale(scale, scale);
		painter.translate(-box.center());
		Painting::Fonts fonts;
		Painting::SymbolContext context;
		context.theme = &theme;
		context.fonts = &fonts;
		context.base = painter.worldTransform();
		context.animation = &m_state;
		const InstancePath root;
		context.path = &root;
		context.instance = kInstance;
		context.resources = &m_editor.draft().resources;
		Painting::drawSymbol(painter, m_symbol, context);
		painter.setPen(Qt::NoPen);
		painter.setBrush(theme.hl);
		for (const PinDecl& pin : m_pins)
			painter.drawEllipse(QPointF(pin.position), kPinDot, kPinDot);
	}

	void SymbolAnimationPreview::paintEvent(QPaintEvent*)
	{
		QPainter painter(this);
		paint(painter, size());
	}

	void SymbolAnimationPreview::showEvent(QShowEvent* event)
	{
		QWidget::showEvent(event);
		updateTimer();
	}

	void SymbolAnimationPreview::hideEvent(QHideEvent* event)
	{
		QWidget::hideEvent(event);
		updateTimer();
	}

	void SymbolAnimationPreview::updateTimer()
	{
		const bool run = m_moving && isVisible();
		if (run && !m_timer->isActive())
			m_timer->start();
		else if (!run)
			m_timer->stop();
	}

	// ---- SymbolRulesPage ----

	SymbolRulesPage::SymbolRulesPage(SymbolEditor& editor, QWidget* parent)
		: QWidget(parent)
		, m_editor(editor)
		, m_name(editor.objectName() + QStringLiteral(".rules"))
	{
		setObjectName(editor.objectName() + QStringLiteral(".page.rules"));
		build();
		connect(&editor, &SymbolEditor::stateChanged, this, &SymbolRulesPage::refresh);
		refresh();
	}

	std::optional<std::size_t> SymbolRulesPage::shape() const
	{
		const std::vector<SymbolItem>& selection = m_editor.selection();
		if (selection.size() != 1 || selection.front().kind != SymbolItem::Kind::Shape || selection.front().index >= m_editor.draft().symbol.shapes.size())
			return std::nullopt;
		return selection.front().index;
	}

	void SymbolRulesPage::setCurrentRule(int rule)
	{
		m_rule = rule;
		refresh();
	}

	const SymbolRule* SymbolRulesPage::rule() const
	{
		if (!m_shape || *m_shape >= m_editor.draft().symbol.shapes.size())
			return nullptr;
		const std::vector<SymbolRule>& rules = m_editor.draft().symbol.shapes[*m_shape].rules;
		return m_rule >= 0 && std::size_t(m_rule) < rules.size() ? &rules[std::size_t(m_rule)] : nullptr;
	}

	QStringList SymbolRulesPage::signalNames() const
	{
		QStringList names;
		if (const Definition* part = m_editor.part())
			if (const QStringList* own = behaviourSignals(part->behaviour))
				names = *own;
		const auto add = [&names](const QString& name) {
			if (!name.isEmpty() && !names.contains(name))
				names.append(name);
		};
		forEachRule(m_editor.draft().symbol.shapes, [&add](const SymbolRule& rule) {
			add(rule.signal);
			for (const SymbolState& state : rule.states)
				add(state.when.signal);
		});
		return names;
	}

	std::size_t SymbolRulesPage::ruleNumber(const Symbol& symbol, std::size_t shape, std::size_t rule)
	{
		std::size_t number = rule;
		for (std::size_t k = 0; k < shape && k < symbol.shapes.size(); ++k)
			number += ruleCount(symbol.shapes[k]);
		return number;
	}

	QString SymbolRulesPage::describe(const SymbolRule& rule)
	{
		const QString target = targetName(rule.target);
		switch (rule.kind)
		{
		case SymbolRule::Kind::State:
		{
			QStringList states;
			for (const SymbolState& state : rule.states)
				states.append(conditionText(state.when) + arrowText() + valueText(state.value));
			return target + QStringLiteral(": ") + (states.isEmpty() ? tr("(no states)") : states.join(QStringLiteral("; ")));
		}
		case SymbolRule::Kind::Proportional:
			if (rule.target == SymbolRule::Target::Text)
				return target + QStringLiteral(": \"") + rule.format + QStringLiteral("\", ") + valueText(rule.base) + QStringLiteral(" + ")
					+ valueText(rule.factor) + timesText() + rule.signal;
			return target + QStringLiteral(": ") + valueText(rule.base) + QStringLiteral(" + ") + valueText(rule.factor) + timesText() + rule.signal;
		case SymbolRule::Kind::Rate:
			return target + QStringLiteral(": ") + valueText(rule.factor) + timesText() + rule.signal + tr(" per second");
		case SymbolRule::Kind::Unknown:
			break;
		}
		return tr("Unknown rule (kept as it is)");
	}

	SymbolValue SymbolRulesPage::defaultValue(SymbolRule::Target target)
	{
		switch (target)
		{
		case SymbolRule::Target::Visible:
			return true;
		case SymbolRule::Target::Opacity:
			return 1.0;
		case SymbolRule::Target::Stroke:
			return QStringLiteral("ink");
		case SymbolRule::Target::Fill:
			return QStringLiteral("lamp");
		case SymbolRule::Target::Offset:
			return QPointF(0, 0);
		case SymbolRule::Target::Scale:
			return QPointF(1, 1);
		case SymbolRule::Target::Glow:
			return 1.0;
		case SymbolRule::Target::Text:	// the base of base + factor * signal
		case SymbolRule::Target::Rotation:
		case SymbolRule::Target::DashOffset:
			break;
		}
		return 0.0;
	}

	QString SymbolRulesPage::valueText(const SymbolValue& value)
	{
		if (const bool* on = std::get_if<bool>(&value))
			return *on ? QStringLiteral("true") : QStringLiteral("false");
		if (const double* number = std::get_if<double>(&value))
			return numberText(*number);
		if (const QPointF* point = std::get_if<QPointF>(&value))
			return numberText(point->x()) + QStringLiteral("; ") + numberText(point->y());
		const QString token = std::get<QString>(value);
		return token.isEmpty() ? tr("none") : token;
	}

	std::optional<SymbolValue> SymbolRulesPage::parseValue(SymbolRule::Target target, const QString& text)
	{
		const QString trimmed = text.trimmed();
		switch (target)
		{
		case SymbolRule::Target::Visible:
			if (trimmed == QLatin1String("true"))
				return SymbolValue(true);
			if (trimmed == QLatin1String("false"))
				return SymbolValue(false);
			return std::nullopt;
		case SymbolRule::Target::Stroke:
		case SymbolRule::Target::Fill:
			if (trimmed.isEmpty() || SymbolEditor::themeTokens().contains(trimmed))
				return SymbolValue(trimmed);
			return std::nullopt;
		case SymbolRule::Target::Offset:
		case SymbolRule::Target::Scale:
		{
			const QStringList parts = trimmed.split(QLatin1Char(';'));
			if (parts.size() != 2)
				return std::nullopt;
			const std::optional<double> x = numberOf(parts[0]);
			const std::optional<double> y = numberOf(parts[1]);
			if (!x || !y)
				return std::nullopt;
			return SymbolValue(QPointF(*x, *y));
		}
		case SymbolRule::Target::Opacity:
		case SymbolRule::Target::Rotation:
		case SymbolRule::Target::DashOffset:
		case SymbolRule::Target::Glow:
		case SymbolRule::Target::Text:	// base and factor
			break;
		}
		const std::optional<double> number = numberOf(trimmed);
		return number ? std::optional<SymbolValue>(SymbolValue(*number)) : std::nullopt;
	}

	void SymbolRulesPage::build()
	{
		QVBoxLayout* layout = new QVBoxLayout(this);

		m_shapeLabel = new QLabel(this);
		m_shapeLabel->setObjectName(m_name + QStringLiteral(".shape"));
		m_shapeLabel->setWordWrap(true);
		layout->addWidget(m_shapeLabel);

		m_list = new QListWidget(this);
		m_list->setObjectName(m_name + QStringLiteral(".list"));
		m_list->setMaximumHeight(90);
		connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
			if (!m_loading && row != m_rule)
				setCurrentRule(row);
		});
		layout->addWidget(m_list);

		m_add = new QPushButton(tr("Add Rule"), this);
		m_add->setObjectName(m_name + QStringLiteral(".add"));
		m_add->setToolTip(tr("Adds a state rule to the selected shape: its fill turns lamp-coloured while the first signal is on."));
		connect(m_add, &QPushButton::clicked, this, [this]() { addRule(); });
		m_remove = new QPushButton(tr("Remove Rule"), this);
		m_remove->setObjectName(m_name + QStringLiteral(".remove"));
		connect(m_remove, &QPushButton::clicked, this, [this]() { removeRule(); });
		QHBoxLayout* buttons = new QHBoxLayout;
		buttons->addWidget(m_add);
		buttons->addWidget(m_remove);
		layout->addLayout(buttons);

		m_ruleBox = new QGroupBox(tr("Rule"), this);
		m_ruleForm = new QFormLayout(m_ruleBox);
		m_kind = new QComboBox(m_ruleBox);
		m_kind->setObjectName(m_name + QStringLiteral(".kind"));
		m_kind->addItem(tr("State"), int(SymbolRule::Kind::State));
		m_kind->addItem(tr("Proportional"), int(SymbolRule::Kind::Proportional));
		m_kind->addItem(tr("Rate"), int(SymbolRule::Kind::Rate));
		m_kind->setToolTip(tr("State: the first matching state sets the value. Proportional: base + factor * signal. Rate: changes by factor * signal per second."));
		connect(m_kind, &QComboBox::activated, this, [this](int index) {
			const SymbolRule::Kind kind = SymbolRule::Kind(m_kind->itemData(index).toInt());
			const QStringList names = signalNames();
			const QString first = names.isEmpty() ? QStringLiteral("on") : names.front();
			changeRule([kind, first](SymbolRule& rule) {
				if (rule.kind == kind)
					return;
				rule.kind = kind;
				if (rule.target == SymbolRule::Target::Text && kind != SymbolRule::Kind::Proportional)
					rule.target = SymbolRule::Target::Visible;	// a value text is proportional only (T-178)
				if (kind == SymbolRule::Kind::State)
				{
					rule.signal.clear();
					rule.base = 0.0;
					rule.factor = 0.0;
					if (rule.states.empty())
					{
						SymbolState state;
						state.when.signal = first;
						state.value = defaultValue(rule.target);
						rule.states.push_back(state);
					}
					return;
				}
				rule.states.clear();
				if (rule.signal.isEmpty())
					rule.signal = first;
				rule.base = kind == SymbolRule::Kind::Proportional ? defaultValue(rule.target) : SymbolValue(0.0);
				rule.factor = factorDefault(rule.target);
			});
		});
		m_target = new QComboBox(m_ruleBox);
		m_target->setObjectName(m_name + QStringLiteral(".target"));
		for (SymbolRule::Target target : kTargets)
			m_target->addItem(targetName(target), int(target));
		connect(m_target, &QComboBox::activated, this, [this](int index) {
			const SymbolRule::Target target = SymbolRule::Target(m_target->itemData(index).toInt());
			const QStringList names = signalNames();
			const QString valueSignal = names.contains(QStringLiteral("value")) ? QStringLiteral("value") : names.isEmpty() ? QStringLiteral("on") : names.front();
			changeRule([target, valueSignal](SymbolRule& rule) {
				if (rule.target == target)
					return;
				rule.target = target;
				if (target == SymbolRule::Target::Text)
				{
					// A value text (T-178): base + factor * signal into the format, proportional only.
					rule.kind = SymbolRule::Kind::Proportional;
					rule.states.clear();
					if (rule.signal.isEmpty())
						rule.signal = valueSignal;
					rule.base = 0.0;
					rule.factor = 1.0;
					if (rule.format.isEmpty())
						rule.format = QStringLiteral("{value}");
					return;
				}
				rule.format.clear();
				for (SymbolState& state : rule.states)
					state.value = defaultValue(target);
				if (rule.kind == SymbolRule::Kind::Proportional)
					rule.base = defaultValue(target);
				if (rule.kind != SymbolRule::Kind::State)
					rule.factor = factorDefault(target);
			});
		});
		m_ruleForm->addRow(tr("Kind"), m_kind);
		m_ruleForm->addRow(tr("Property"), m_target);

		m_states = new QTableWidget(0, StateColumnCount, m_ruleBox);
		m_states->setObjectName(m_name + QStringLiteral(".states"));
		m_states->setHorizontalHeaderLabels({ tr("Signal"), tr("Test"), tr("Compare"), tr("Value") });
		m_states->verticalHeader()->setVisible(false);
		m_states->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
		m_states->setSelectionBehavior(QAbstractItemView::SelectRows);
		m_states->setSelectionMode(QAbstractItemView::SingleSelection);
		m_states->setMinimumHeight(90);
		m_ruleForm->addRow(m_states);
		m_addState = new QPushButton(tr("Add State"), m_ruleBox);
		m_addState->setObjectName(m_name + QStringLiteral(".addState"));
		connect(m_addState, &QPushButton::clicked, this, [this]() { addState(); });
		m_removeState = new QPushButton(tr("Remove State"), m_ruleBox);
		m_removeState->setObjectName(m_name + QStringLiteral(".removeState"));
		connect(m_removeState, &QPushButton::clicked, this, [this]() { removeState(); });
		QHBoxLayout* stateButtons = new QHBoxLayout;
		stateButtons->addWidget(m_addState);
		stateButtons->addWidget(m_removeState);
		m_ruleForm->addRow(stateButtons);

		m_signal = signalBox(m_name + QStringLiteral(".signal"), QString());
		m_signal->setParent(m_ruleBox);
		connect(m_signal, &QComboBox::textActivated, this, [this](const QString& text) {
			const QString name = text.trimmed();
			if (!m_loading && !name.isEmpty())
				changeRule([name](SymbolRule& rule) { rule.signal = name; });
		});
		m_base = new QLineEdit(m_ruleBox);
		m_base->setObjectName(m_name + QStringLiteral(".base"));
		m_factor = new QLineEdit(m_ruleBox);
		m_factor->setObjectName(m_name + QStringLiteral(".factor"));
		for (QLineEdit* field : { m_base, m_factor })
			connect(field, &QLineEdit::editingFinished, this, [this, field]() {
				const SymbolRule* current = rule();
				if (m_loading || !current)
					return;
				const std::optional<SymbolValue> value = parseValue(current->target, field->text());
				const bool base = field == m_base;
				if (!value || !changeRule([value, base](SymbolRule& changed) { (base ? changed.base : changed.factor) = *value; }))
					refresh();	// back to the stored value
			});
		m_format = new QLineEdit(m_ruleBox);
		m_format->setObjectName(m_name + QStringLiteral(".format"));
		m_format->setToolTip(tr("The text of the text shape: {value} is base + factor * signal with 3 significant digits ({value:4}: 4), "
								"with an SI prefix before the unit after it (\"{value} V\" reads 12.3 mV); {name} is the signal name. "
								"Without a value it shows a dash."));
		connect(m_format, &QLineEdit::editingFinished, this, [this]() {
			const QString format = m_format->text();
			if (!m_loading && rule() && !changeRule([format](SymbolRule& changed) { changed.format = format; }))
				refresh();
		});
		m_ruleForm->addRow(tr("Signal"), m_signal);
		m_ruleForm->addRow(tr("Base"), m_base);
		m_ruleForm->addRow(tr("Factor"), m_factor);
		m_ruleForm->addRow(tr("Format"), m_format);

		m_duration = new QDoubleSpinBox(m_ruleBox);
		m_duration->setObjectName(m_name + QStringLiteral(".duration"));
		m_leave = new QDoubleSpinBox(m_ruleBox);
		m_leave->setObjectName(m_name + QStringLiteral(".leave"));
		for (QDoubleSpinBox* field : { m_duration, m_leave })
		{
			field->setDecimals(3);
			field->setSingleStep(0.01);
			field->setSuffix(QStringLiteral(" s"));
			field->setKeyboardTracking(false);
		}
		m_duration->setRange(0, kMaxDuration);
		m_leave->setRange(-0.001, kMaxDuration);
		m_leave->setSpecialValueText(tr("As entering"));
		m_easing = new QComboBox(m_ruleBox);
		m_easing->setObjectName(m_name + QStringLiteral(".easing"));
		m_easing->addItem(tr("Linear"), int(SymbolTransition::Easing::Linear));
		m_easing->addItem(tr("Ease in-out"), int(SymbolTransition::Easing::EaseInOut));
		const auto commitTransition = [this]() {
			if (m_loading)
				return;
			const double duration = m_duration->value();
			const std::optional<double> leave = m_leave->value() < 0 ? std::nullopt : std::optional<double>(m_leave->value());
			const SymbolTransition::Easing easing = SymbolTransition::Easing(m_easing->currentData().toInt());
			if (!changeRule([duration, leave, easing](SymbolRule& changed) {
					if (duration == 0 && !leave && easing == SymbolTransition::Easing::Linear && (!changed.transition || changed.transition->extra.isEmpty()))
					{
						changed.transition.reset();
						return;
					}
					SymbolTransition transition = changed.transition.value_or(SymbolTransition());
					transition.duration = duration;
					transition.leave = leave;
					transition.easing = easing;
					changed.transition = transition;
				}))
				refresh();
		};
		connect(m_duration, &QDoubleSpinBox::valueChanged, this, commitTransition);
		connect(m_leave, &QDoubleSpinBox::valueChanged, this, commitTransition);
		connect(m_easing, &QComboBox::activated, this, commitTransition);
		m_ruleForm->addRow(tr("Transition"), m_duration);
		m_ruleForm->addRow(tr("Leaving"), m_leave);
		m_ruleForm->addRow(tr("Easing"), m_easing);
		layout->addWidget(m_ruleBox);

		// The preview with its signals.
		m_previewBox = new QGroupBox(tr("Preview"), this);
		QVBoxLayout* previewLayout = new QVBoxLayout(m_previewBox);
		m_preview = new SymbolAnimationPreview(m_editor, m_previewBox);
		m_preview->setObjectName(m_name + QStringLiteral(".preview"));
		m_preview->setToolTip(tr("The symbol with its rules, driven by the signal values below; no simulation needed."));
		previewLayout->addWidget(m_preview, 0, Qt::AlignHCenter);
		m_signalForm = new QFormLayout;
		previewLayout->addLayout(m_signalForm);
		QPushButton* restart = new QPushButton(tr("Restart"), m_previewBox);
		restart->setObjectName(m_name + QStringLiteral(".restart"));
		restart->setToolTip(tr("Starts the preview's time over."));
		connect(restart, &QPushButton::clicked, this, [this]() { m_preview->restart(); });
		previewLayout->addWidget(restart, 0, Qt::AlignLeft);
		layout->addWidget(m_previewBox);
		layout->addStretch();
	}

	QComboBox* SymbolRulesPage::signalBox(const QString& name, const QString& current)
	{
		QComboBox* box = new QComboBox;
		box->setObjectName(name);
		box->setEditable(true);
		box->setInsertPolicy(QComboBox::NoInsert);
		box->addItems(signalNames());
		box->setCurrentText(current);
		return box;
	}

	QWidget* SymbolRulesPage::valueWidget(const QString& name, SymbolRule::Target target, const SymbolValue& value,
										  const std::function<void(const SymbolValue&)>& commit)
	{
		if (target == SymbolRule::Target::Visible || target == SymbolRule::Target::Stroke || target == SymbolRule::Target::Fill)
		{
			QComboBox* box = new QComboBox;
			box->setObjectName(name);
			if (target == SymbolRule::Target::Visible)
			{
				box->addItem(tr("Shown"), true);
				box->addItem(tr("Hidden"), false);
				const bool* on = std::get_if<bool>(&value);
				box->setCurrentIndex(on && !*on ? 1 : 0);
			}
			else
			{
				box->addItem(tr("None"), QString());
				for (const QString& token : SymbolEditor::themeTokens())
					box->addItem(token, token);
				const QString* token = std::get_if<QString>(&value);
				box->setCurrentIndex(std::max(0, box->findData(token ? *token : QString())));
			}
			connect(box, &QComboBox::activated, this, [this, box, target, commit](int index) {
				if (m_loading)
					return;
				const QVariant data = box->itemData(index);
				commit(target == SymbolRule::Target::Visible ? SymbolValue(data.toBool()) : SymbolValue(data.toString()));
			});
			return box;
		}
		QLineEdit* field = new QLineEdit(valueText(value));
		field->setObjectName(name);
		field->setToolTip(pointTarget(target) ? tr("x; y in grid units") : tr("A number"));
		connect(field, &QLineEdit::editingFinished, this, [this, field, target, commit]() {
			if (m_loading)
				return;
			const std::optional<SymbolValue> parsed = parseValue(target, field->text());
			if (parsed)
				commit(*parsed);
			else
				refresh();
		});
		return field;
	}

	bool SymbolRulesPage::commitRules(const std::function<void(std::vector<SymbolRule>&)>& change)
	{
		if (!m_shape || !m_editor.editable() || m_editor.isBlock() || *m_shape >= m_editor.draft().symbol.shapes.size())
			return false;
		SymbolDraft draft = m_editor.draft();
		std::vector<SymbolRule>& rules = draft.symbol.shapes[*m_shape].rules;
		const std::vector<SymbolRule> before = rules;
		change(rules);
		if (rules == before)
			return false;
		return m_editor.commit(draft);
	}

	bool SymbolRulesPage::setRules(const std::vector<SymbolRule>& rules)
	{
		m_shape = shape();
		return commitRules([&rules](std::vector<SymbolRule>& stored) { stored = rules; });
	}

	bool SymbolRulesPage::changeRule(const std::function<void(SymbolRule&)>& change)
	{
		const int current = m_rule;
		return commitRules([current, &change](std::vector<SymbolRule>& rules) {
			if (current >= 0 && std::size_t(current) < rules.size())
				change(rules[std::size_t(current)]);
		});
	}

	bool SymbolRulesPage::addRule()
	{
		m_shape = shape();
		if (!m_shape)
			return false;
		const QStringList names = signalNames();
		SymbolRule rule;
		rule.kind = SymbolRule::Kind::State;
		rule.target = SymbolRule::Target::Fill;
		SymbolState state;
		state.when.signal = names.isEmpty() ? QStringLiteral("on") : names.front();
		state.value = defaultValue(rule.target);
		rule.states.push_back(state);
		const int previous = m_rule;
		m_rule = int(m_editor.draft().symbol.shapes[*m_shape].rules.size());	// the new one, kept by the refresh
		if (commitRules([&rule](std::vector<SymbolRule>& rules) { rules.push_back(rule); }))
			return true;
		m_rule = previous;
		refresh();
		return false;
	}

	bool SymbolRulesPage::removeRule()
	{
		const int current = m_rule;
		return commitRules([current](std::vector<SymbolRule>& rules) {
			if (current >= 0 && std::size_t(current) < rules.size())
				rules.erase(rules.begin() + current);
		});
	}

	bool SymbolRulesPage::addState()
	{
		const QStringList names = signalNames();
		const QString first = names.isEmpty() ? QStringLiteral("on") : names.front();
		return changeRule([first](SymbolRule& rule) {
			if (rule.kind != SymbolRule::Kind::State)
				return;
			SymbolState state;
			state.when.signal = first;
			state.value = defaultValue(rule.target);
			rule.states.push_back(state);
		});
	}

	bool SymbolRulesPage::removeState()
	{
		const int row = m_states->currentRow();
		return changeRule([row](SymbolRule& rule) {
			if (rule.states.empty())
				return;
			const std::size_t index = row >= 0 && std::size_t(row) < rule.states.size() ? std::size_t(row) : rule.states.size() - 1;
			rule.states.erase(rule.states.begin() + std::ptrdiff_t(index));
		});
	}

	void SymbolRulesPage::refresh()
	{
		m_loading = true;
		const bool block = m_editor.isBlock();
		const bool editing = m_editor.editable() && !block;
		const std::optional<std::size_t> selected = shape();
		if (selected != m_shape)
		{
			m_shape = selected;
			m_rule = 0;
		}
		const Symbol& symbol = m_editor.draft().symbol;
		const std::vector<SymbolRule>* rules = m_shape ? &symbol.shapes[*m_shape].rules : nullptr;
		const int count = rules ? int(rules->size()) : 0;
		m_rule = std::clamp(m_rule, count > 0 ? 0 : -1, count - 1);

		if (block)
			m_shapeLabel->setText(tr("A block's symbol is static: animation rules for blocks come in a later version."));
		else if (!m_shape)
			m_shapeLabel->setText(tr("Select one shape or group to edit its animation rules."));
		else
			m_shapeLabel->setText(tr("Rules of the selected %1").arg(shapeName(symbol.shapes[*m_shape].type)));
		m_list->clear();
		if (rules)
			for (const SymbolRule& each : *rules)
				m_list->addItem(describe(each));
		m_list->setCurrentRow(m_rule);
		m_list->setEnabled(m_shape.has_value() && !block);
		m_add->setEnabled(editing && m_shape.has_value());
		m_remove->setEnabled(editing && m_rule >= 0);
		fillRule();
		m_ruleBox->setEnabled(editing && rule() && rule()->kind != SymbolRule::Kind::Unknown);
		m_preview->setSymbol(symbol, m_editor.draft().pins);
		m_previewBox->setVisible(!block);
		fillSignals();
		m_loading = false;
	}

	void SymbolRulesPage::fillRule()
	{
		const SymbolRule* current = rule();
		const bool known = current && current->kind != SymbolRule::Kind::Unknown;
		const bool state = known && current->kind == SymbolRule::Kind::State;
		const bool proportional = known && current->kind == SymbolRule::Kind::Proportional;
		m_kind->setCurrentIndex(known ? m_kind->findData(int(current->kind)) : -1);
		m_target->setCurrentIndex(known ? m_target->findData(int(current->target)) : -1);
		fillStates(state ? current : nullptr);
		m_ruleForm->setRowVisible(m_states, state);
		m_addState->setVisible(state);
		m_removeState->setVisible(state);
		m_removeState->setEnabled(state && !current->states.empty());
		m_ruleForm->setRowVisible(m_signal, known && !state);
		m_ruleForm->setRowVisible(m_base, proportional);
		m_ruleForm->setRowVisible(m_factor, known && !state);
		const bool text = proportional && current->target == SymbolRule::Target::Text;
		m_ruleForm->setRowVisible(m_format, text);
		m_format->setText(text ? current->format : QString());
		const QStringList names = signalNames();
		m_signal->clear();
		m_signal->addItems(names);
		m_signal->setCurrentText(known ? current->signal : QString());
		m_base->setText(known ? valueText(current->base) : QString());
		m_factor->setText(known ? valueText(current->factor) : QString());
		const std::optional<SymbolTransition> transition = known ? current->transition : std::nullopt;
		m_duration->setValue(transition ? transition->duration : 0.0);
		m_leave->setValue(transition && transition->leave ? *transition->leave : m_leave->minimum());
		m_easing->setCurrentIndex(m_easing->findData(int(transition ? transition->easing : SymbolTransition::Easing::Linear)));
	}

	void SymbolRulesPage::fillStates(const SymbolRule* current)
	{
		m_states->setRowCount(0);	// the cell widgets go with deleteLater
		if (!current)
			return;
		const int rows = int(current->states.size());
		m_states->setRowCount(rows);
		const SymbolRule::Target target = current->target;
		for (int row = 0; row < rows; ++row)
		{
			const SymbolState& state = current->states[std::size_t(row)];
			const QString cell = m_name + QStringLiteral(".state.%1.").arg(row);
			const std::size_t index = std::size_t(row);

			QComboBox* signal = signalBox(cell + QStringLiteral("signal"), state.when.signal);
			connect(signal, &QComboBox::textActivated, this, [this, index](const QString& text) {
				const QString name = text.trimmed();
				if (!m_loading && !name.isEmpty())
					changeRule([index, name](SymbolRule& rule) {
						if (index < rule.states.size())
							rule.states[index].when.signal = name;
					});
			});
			m_states->setCellWidget(row, SignalColumn, signal);

			QComboBox* test = new QComboBox;
			test->setObjectName(cell + QStringLiteral("test"));
			test->addItem(tr("is on"), int(SymbolCondition::Test::On));
			test->addItem(tr("is off"), int(SymbolCondition::Test::Off));
			test->addItem(QStringLiteral("="), int(SymbolCondition::Test::Equal));
			test->addItem(QStringLiteral(">"), int(SymbolCondition::Test::Greater));
			test->addItem(QStringLiteral("<"), int(SymbolCondition::Test::Less));
			test->setCurrentIndex(test->findData(int(state.when.test)));
			connect(test, &QComboBox::activated, this, [this, test, index](int item) {
				if (m_loading)
					return;
				const SymbolCondition::Test chosen = SymbolCondition::Test(test->itemData(item).toInt());
				changeRule([index, chosen](SymbolRule& rule) {
					if (index >= rule.states.size())
						return;
					SymbolCondition& when = rule.states[index].when;
					when.test = chosen;
					if ((chosen == SymbolCondition::Test::Greater || chosen == SymbolCondition::Test::Less) && !std::holds_alternative<double>(when.value))
						when.value = 0.0;
					else if (chosen == SymbolCondition::Test::On || chosen == SymbolCondition::Test::Off)
						when.value = false;
				});
			});
			m_states->setCellWidget(row, TestColumn, test);

			QLineEdit* compare = new QLineEdit(conditionValueText(state.when.value));
			compare->setObjectName(cell + QStringLiteral("compare"));
			compare->setEnabled(state.when.test != SymbolCondition::Test::On && state.when.test != SymbolCondition::Test::Off);
			connect(compare, &QLineEdit::editingFinished, this, [this, compare, index]() {
				if (m_loading)
					return;
				const std::variant<bool, double, QString> value = conditionValueOf(compare->text());
				changeRule([index, value](SymbolRule& rule) {
					if (index < rule.states.size())
						rule.states[index].when.value = value;
				});
			});
			m_states->setCellWidget(row, CompareColumn, compare);

			m_states->setCellWidget(row, ValueColumn, valueWidget(cell + QStringLiteral("value"), target, state.value, [this, index](const SymbolValue& value) {
										if (!changeRule([index, value](SymbolRule& rule) {
												if (index < rule.states.size())
													rule.states[index].value = value;
											}))
											refresh();
									}));
		}
	}

	void SymbolRulesPage::fillSignals()
	{
		// A signal reads as a number when a proportional or rate rule or a number comparison reads it.
		QStringList numeric;
		forEachRule(m_editor.draft().symbol.shapes, [&numeric](const SymbolRule& rule) {
			if (rule.kind == SymbolRule::Kind::Proportional || rule.kind == SymbolRule::Kind::Rate)
				numeric.append(rule.signal);
			for (const SymbolState& state : rule.states)
				if (state.when.test == SymbolCondition::Test::Greater || state.when.test == SymbolCondition::Test::Less
					|| (state.when.test == SymbolCondition::Test::Equal && std::holds_alternative<double>(state.when.value)))
					numeric.append(state.when.signal);
		});
		QStringList keys;
		const QStringList names = m_editor.isBlock() ? QStringList() : signalNames();
		for (const QString& name : names)
			keys.append((numeric.contains(name) ? QStringLiteral("n:") : QStringLiteral("b:")) + name);
		if (keys == m_signalKeys)
			return;
		m_signalKeys = keys;
		while (m_signalForm->rowCount() > 0)
			m_signalForm->removeRow(0);
		for (const QString& key : keys)
		{
			const QString name = key.mid(2);
			const QString widgetName = m_name + QStringLiteral(".signal.") + name;
			const std::optional<SignalValue> current = m_preview->signal(name);
			if (key.startsWith(QLatin1String("n:")))
			{
				QDoubleSpinBox* field = new QDoubleSpinBox(m_previewBox);
				field->setObjectName(widgetName);
				field->setRange(-kSignalRange, kSignalRange);
				field->setDecimals(3);
				const double* number = current ? std::get_if<double>(&*current) : nullptr;
				field->setValue(number ? *number : 0.0);
				connect(field, &QDoubleSpinBox::valueChanged, this, [this, name](double value) { m_preview->setSignal(name, value); });
				m_signalForm->addRow(name, field);
			}
			else
			{
				QCheckBox* box = new QCheckBox(m_previewBox);
				box->setObjectName(widgetName);
				const bool* on = current ? std::get_if<bool>(&*current) : nullptr;
				box->setChecked(on && *on);
				connect(box, &QCheckBox::toggled, this, [this, name](bool on) { m_preview->setSignal(name, on); });
				m_signalForm->addRow(name, box);
			}
		}
	}
}

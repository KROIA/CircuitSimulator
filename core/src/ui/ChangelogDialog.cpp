// @file ChangelogDialog.cpp
// @brief ChangelogDialog: the "What's new" dialog of the update button (T-239).
#include "ui/ChangelogDialog.h"
#include "ui/Translations.h"
#include "ui/UpdateNotice.h"
#include <QAbstractButton>
#include <QAction>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QGuiApplication>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QStackedWidget>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSvgRenderer>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kCollapsedRows = 3;
		constexpr int kSideMargin = 20;

		QColor accentGreen(int alpha = 255)
		{
			return QColor(0x2e, 0xa0, 0x43, alpha);
		}

		QColor withAlpha(QColor color, int alpha)
		{
			color.setAlpha(alpha);
			return color;
		}

		// `a` blended towards `b` by t (0: a, 1: b).
		QColor mix(const QColor& a, const QColor& b, qreal t)
		{
			return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
									float(a.blueF() + (b.blueF() - a.blueF()) * t));
		}

		QColor mutedColor(const QPalette& palette)
		{
			return mix(palette.color(QPalette::Text), palette.color(QPalette::Base), 0.42);
		}

		QColor lineColor(const QPalette& palette)
		{
			return mix(palette.color(QPalette::Text), palette.color(QPalette::Base), 0.8);
		}

		QColor softColor(const QPalette& palette)
		{
			return mix(palette.color(QPalette::Text), palette.color(QPalette::Base), 0.95);
		}

		void setTextColor(QWidget* widget, const QColor& color)
		{
			QPalette palette = widget->palette();
			palette.setColor(QPalette::WindowText, color);
			palette.setColor(QPalette::Text, color);
			widget->setPalette(palette);
		}

		QFont scaledFont(const QFont& base, qreal factor, bool bold)
		{
			QFont font = base;
			if (font.pointSizeF() > 0)
				font.setPointSizeF(font.pointSizeF() * factor);
			else
				font.setPixelSize(std::max(1, int(font.pixelSize() * factor + 0.5)));
			font.setBold(bold);
			return font;
		}

		// A 1-pixel separator in the line colour.
		QWidget* separator(QWidget* parent, bool vertical)
		{
			QWidget* line = new QWidget(parent);
			if (vertical)
				line->setFixedWidth(1);
			else
				line->setFixedHeight(1);
			line->setAutoFillBackground(true);
			QPalette palette = line->palette();
			palette.setColor(QPalette::Window, lineColor(parent->palette()));
			line->setPalette(palette);
			return line;
		}

		QWidget* filledPanel(QWidget* parent, const QColor& color)
		{
			QWidget* panel = new QWidget(parent);
			panel->setAutoFillBackground(true);
			QPalette palette = panel->palette();
			palette.setColor(QPalette::Window, color);
			panel->setPalette(palette);
			return panel;
		}

		// Lays out its widgets left to right in rows that wrap at its width (the filter chips, T-242: they no longer
		// widen the window).
		class FlowLayout : public QLayout
		{
		public:
			FlowLayout(QWidget* parent, int gap)
				: QLayout(parent)
				, m_gap(gap)
			{
				setContentsMargins(0, 0, 0, 0);
			}
			~FlowLayout() override
			{
				while (QLayoutItem* item = takeAt(0))
					delete item;
			}

			void addItem(QLayoutItem* item) override { m_items.push_back(item); }
			int count() const override { return int(m_items.size()); }
			QLayoutItem* itemAt(int index) const override { return index >= 0 && index < count() ? m_items[std::size_t(index)] : nullptr; }
			QLayoutItem* takeAt(int index) override
			{
				if (index < 0 || index >= count())
					return nullptr;
				QLayoutItem* item = m_items[std::size_t(index)];
				m_items.erase(m_items.begin() + index);
				return item;
			}
			Qt::Orientations expandingDirections() const override { return {}; }
			bool hasHeightForWidth() const override { return true; }
			int heightForWidth(int available) const override { return arrange(QRect(0, 0, available, 0), false); }
			void setGeometry(const QRect& area) override
			{
				QLayout::setGeometry(area);
				arrange(area, true);
			}
			// One row.
			QSize sizeHint() const override
			{
				int rowWidth = 0;
				int rowHeight = 0;
				for (QLayoutItem* item : m_items)
				{
					if (item->isEmpty())
						continue;
					rowWidth += (rowWidth > 0 ? m_gap : 0) + item->sizeHint().width();
					rowHeight = std::max(rowHeight, item->sizeHint().height());
				}
				const QMargins margins = contentsMargins();
				return QSize(rowWidth + margins.left() + margins.right(), rowHeight + margins.top() + margins.bottom());
			}
			// The widest widget.
			QSize minimumSize() const override
			{
				QSize widest;
				for (QLayoutItem* item : m_items)
					if (!item->isEmpty())
						widest = widest.expandedTo(item->sizeHint());
				const QMargins margins = contentsMargins();
				return widest + QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
			}

		private:
			// The height the rows take in `area`'s width; `apply` places the widgets.
			int arrange(const QRect& area, bool apply) const
			{
				const QMargins margins = contentsMargins();
				const QRect inner = area.marginsRemoved(margins);
				int x = inner.x();
				int y = inner.y();
				int rowHeight = 0;
				for (QLayoutItem* item : m_items)
				{
					if (item->isEmpty())
						continue;
					const QSize hint = item->sizeHint();
					if (x > inner.x() && x + hint.width() > inner.x() + inner.width())
					{
						x = inner.x();
						y += rowHeight + m_gap;
						rowHeight = 0;
					}
					if (apply)
						item->setGeometry(QRect(QPoint(x, y), hint));
					x += hint.width() + m_gap;
					rowHeight = std::max(rowHeight, hint.height());
				}
				return y + rowHeight - area.y() + margins.bottom();
			}

			std::vector<QLayoutItem*> m_items;
			int m_gap;
		};

		// An icon on a tinted rounded box (the topic icon, the kind badge, the header's download icon).
		class IconBox : public QWidget
		{
		public:
			IconBox(const QIcon& icon, int box, int iconSize, qreal radius, const QColor& background, QWidget* parent)
				: QWidget(parent)
				, m_icon(icon)
				, m_iconSize(iconSize)
				, m_radius(radius)
				, m_background(background)
			{
				setFixedSize(box, box);
			}

		protected:
			void paintEvent(QPaintEvent*) override
			{
				QPainter painter(this);
				painter.setRenderHint(QPainter::Antialiasing);
				painter.setPen(Qt::NoPen);
				painter.setBrush(m_background);
				painter.drawRoundedRect(QRectF(rect()), m_radius, m_radius);
				const QRect target((width() - m_iconSize) / 2, (height() - m_iconSize) / 2, m_iconSize, m_iconSize);
				m_icon.paint(&painter, target);
			}

		private:
			QIcon m_icon;
			int m_iconSize;
			qreal m_radius;
			QColor m_background;
		};

		QWidget* kindBadge(ChangelogEntry::Kind kind, QWidget* parent)
		{
			const QColor color = ChangelogDialog::kindColor(kind);
			return new IconBox(ChangelogDialog::tintedIcon(ChangelogDialog::kindIconPath(kind), color), 18, 12, 9.0,
							   withAlpha(color, 36), parent);
		}

		// One change: badge, text, optional details; a soft background under the mouse.
		class EntryRow : public QWidget
		{
		public:
			EntryRow(const ChangelogEntry& entry, const QString& language, QWidget* parent)
				: QWidget(parent)
			{
				setObjectName(QStringLiteral("changelog.entry"));
				setAttribute(Qt::WA_Hover);
				QHBoxLayout* row = new QHBoxLayout(this);
				row->setContentsMargins(30, 5, 8, 5);
				row->setSpacing(10);
				row->addWidget(kindBadge(entry.kind, this), 0, Qt::AlignTop);
				QVBoxLayout* texts = new QVBoxLayout();
				texts->setContentsMargins(0, 0, 0, 0);
				texts->setSpacing(2);
				m_text = new QLabel(entry.textIn(language), this);
				m_text->setTextFormat(Qt::PlainText);
				m_text->setWordWrap(true);
				m_text->setTextInteractionFlags(Qt::TextSelectableByMouse);
				texts->addWidget(m_text);
				const QString details = entry.detailsIn(language);
				if (!details.isEmpty())
				{
					QLabel* more = new QLabel(details, this);
					more->setObjectName(QStringLiteral("changelog.details"));
					more->setTextFormat(Qt::PlainText);
					more->setWordWrap(true);
					more->setFont(scaledFont(font(), 0.92, false));
					setTextColor(more, mutedColor(palette()));
					texts->addWidget(more);
				}
				row->addLayout(texts, 1);
				m_haystack = (entry.textIn(language) + QLatin1Char('\n') + details).toLower();
			}

			const QString& haystack() const { return m_haystack; }

		protected:
			void paintEvent(QPaintEvent*) override
			{
				if (!underMouse())
					return;
				QPainter painter(this);
				painter.setRenderHint(QPainter::Antialiasing);
				painter.setPen(Qt::NoPen);
				painter.setBrush(softColor(palette()));
				painter.drawRoundedRect(QRectF(rect()), 6, 6);
			}

		private:
			QLabel* m_text = nullptr;
			QString m_haystack;
		};

		// The header of a version: "Version x.y.z", the date, "patch" / "feature release", a line below. Also the
		// pinned copy over the list (inset: the list's side margin).
		class VersionHeader : public QWidget
		{
		public:
			VersionHeader(int inset, QWidget* parent)
				: QWidget(parent)
				, m_inset(inset)
			{
				setAttribute(Qt::WA_OpaquePaintEvent);
			}

			void setTexts(const QString& title, const QString& date, const QString& tag)
			{
				m_title = title;
				m_date = date;
				m_tag = tag;
				updateGeometry();
				update();
			}
			const QString& title() const { return m_title; }

			QSize sizeHint() const override
			{
				const QFontMetrics metrics(titleFont());
				return QSize(200, 14 + metrics.height() + 8);
			}
			QSize minimumSizeHint() const override { return QSize(100, sizeHint().height()); }

		protected:
			void paintEvent(QPaintEvent*) override
			{
				QPainter painter(this);
				painter.fillRect(rect(), palette().color(QPalette::Base));
				const QFont major = titleFont();
				const QFontMetrics majorMetrics(major);
				const int baseline = 14 + majorMetrics.ascent();
				painter.setFont(major);
				painter.setPen(palette().color(QPalette::Text));
				painter.drawText(m_inset, baseline, m_title);
				const int dateX = m_inset + majorMetrics.horizontalAdvance(m_title) + 10;
				const QFont minor = scaledFont(font(), 0.92, false);
				painter.setFont(minor);
				painter.setPen(mutedColor(palette()));
				painter.drawText(dateX, baseline, m_date);
				const QFont tiny = scaledFont(font(), 0.85, false);
				painter.setFont(tiny);
				const int tagWidth = QFontMetrics(tiny).horizontalAdvance(m_tag);
				painter.drawText(width() - m_inset - tagWidth, baseline, m_tag);
				painter.fillRect(QRect(m_inset, height() - 1, width() - 2 * m_inset, 1), lineColor(palette()));
			}

		private:
			QFont titleFont() const { return scaledFont(font(), 1.15, true); }

			int m_inset;
			QString m_title;
			QString m_date;
			QString m_tag;
		};

		// A filter chip: icon, label, count, as a rounded pill. Checked (on): tinted with the topic colour (the "All" chip
		// neutral), the label bold; unchecked (off): the plain background, muted label and grey icon.
		class FilterChip : public QAbstractButton
		{
		public:
			FilterChip(const QString& key, const QString& iconPath, const QColor& color, const QString& label, int count, QWidget* parent)
				: QAbstractButton(parent)
				, m_key(key)
				, m_label(label)
				, m_count(count)
				, m_neutral(key == QLatin1String("all"))
			{
				setObjectName(QStringLiteral("changelog.chip.") + key);
				setCheckable(true);
				setText(label);
				setCursor(Qt::PointingHandCursor);
				setAttribute(Qt::WA_Hover);
				setAccessibleName(QStringLiteral("%1 %2").arg(label).arg(count));
				const QPalette& colors = palette();
				const QColor text = colors.color(QPalette::Text);
				const bool dark = colors.color(QPalette::Base).lightness() < 128;
				m_ink = m_neutral ? text : (dark ? mix(color, text, 0.35) : color);
				m_onIcon = ChangelogDialog::tintedIcon(iconPath, m_neutral ? color : m_ink);
				m_offIcon = ChangelogDialog::tintedIcon(iconPath, mutedColor(colors));
				m_fill = m_neutral ? softColor(colors) : withAlpha(color, dark ? 60 : 34);
				m_border = m_neutral ? mix(text, colors.color(QPalette::Base), 0.62) : withAlpha(m_ink, 150);
			}

			const QString& key() const { return m_key; }
			int count() const { return m_count; }

			QSize sizeHint() const override
			{
				const QFont bold = scaledFont(font(), 1.0, true);
				const int chipWidth = 7 + 14 + 6 + QFontMetrics(bold).horizontalAdvance(m_label) + 5
									+ QFontMetrics(font()).horizontalAdvance(QString::number(m_count)) + 10;
				return QSize(chipWidth, std::max(24, QFontMetrics(font()).height() + 8));
			}

		protected:
			void paintEvent(QPaintEvent*) override
			{
				QPainter painter(this);
				painter.setRenderHint(QPainter::Antialiasing);
				const QPalette& colors = palette();
				const QRectF pill = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
				const bool on = isChecked();
				painter.setPen(QPen(on ? m_border : lineColor(colors), 1));
				painter.setBrush(on ? m_fill : (underMouse() ? softColor(colors) : colors.color(QPalette::Base)));
				painter.drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
				int x = 7;
				(on ? m_onIcon : m_offIcon).paint(&painter, QRect(x, (height() - 14) / 2, 14, 14));
				x += 14 + 6;
				const QFont labelFont = scaledFont(font(), 1.0, on);
				painter.setFont(labelFont);
				painter.setPen(on ? m_ink : mutedColor(colors));
				const QFontMetrics metrics(labelFont);
				const int baseline = (height() + metrics.ascent() - metrics.descent()) / 2;
				painter.drawText(x, baseline, m_label);
				x += metrics.horizontalAdvance(m_label) + 5;
				painter.setFont(font());
				painter.setPen(on ? mix(m_ink, colors.color(QPalette::Base), 0.3) : mutedColor(colors));
				painter.drawText(x, baseline, QString::number(m_count));
			}

		private:
			QString m_key;
			QString m_label;
			int m_count;
			bool m_neutral;
			QColor m_ink;
			QColor m_fill;
			QColor m_border;
			QIcon m_onIcon;
			QIcon m_offIcon;
		};

		// A version in the navigation: version bold, a second muted line; marked with the green bar.
		class NavItem : public QAbstractButton
		{
		public:
			NavItem(const QString& version, const QString& line, QWidget* parent)
				: QAbstractButton(parent)
				, m_version(version)
				, m_line(line)
			{
				setObjectName(QStringLiteral("changelog.nav.") + version);
				setText(version);
				setCursor(Qt::PointingHandCursor);
				setAccessibleName(version + QLatin1Char(' ') + line);
			}

			const QString& version() const { return m_version; }
			void setMarked(bool marked)
			{
				if (marked == m_marked)
					return;
				m_marked = marked;
				update();
			}
			bool isMarked() const { return m_marked; }

			QSize sizeHint() const override
			{
				const QFontMetrics major(scaledFont(font(), 1.0, true));
				const QFontMetrics minor(scaledFont(font(), 0.85, false));
				return QSize(150, 7 + major.height() + minor.height() + 7);
			}

		protected:
			void paintEvent(QPaintEvent*) override
			{
				QPainter painter(this);
				if (!isEnabled())
					painter.setOpacity(0.55);
				const QPalette& colors = palette();
				if (m_marked)
				{
					painter.fillRect(rect(), colors.color(QPalette::Base));
					painter.fillRect(QRect(0, 0, 3, height()), accentGreen());
				}
				const QFont major = scaledFont(font(), 1.0, true);
				const QFont minor = scaledFont(font(), 0.85, false);
				const QFontMetrics majorMetrics(major);
				painter.setFont(major);
				painter.setPen(colors.color(QPalette::Text));
				painter.drawText(16, 7 + majorMetrics.ascent(), m_version);
				painter.setFont(minor);
				painter.setPen(mutedColor(colors));
				painter.drawText(16, 7 + majorMetrics.height() + QFontMetrics(minor).ascent(), m_line);
			}

		private:
			QString m_version;
			QString m_line;
			bool m_marked = false;
		};

		QLabel* pill(const QString& text, bool highlighted, QWidget* parent)
		{
			QLabel* label = new QLabel(text, parent);
			const QPalette& colors = parent->palette();
			const QString style = highlighted
									  ? QStringLiteral("QLabel { background: %1; color: white; border: 1px solid %1; border-radius: 10px; padding: 0px 9px; }")
											.arg(accentGreen().name())
									  : QStringLiteral("QLabel { background: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 0px 9px; }")
											.arg(softColor(colors).name(), colors.color(QPalette::Text).name(), lineColor(colors).name());
			label->setStyleSheet(style);
			label->setFont(scaledFont(label->font(), 0.95, true));
			label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
			label->setFixedHeight(std::max(22, label->fontMetrics().height() + 6));
			return label;
		}

		// "module:logic" -> "Logic"; "user-manual" -> "User manual".
		QString wordsOf(const QString& key)
		{
			QString words = key;
			words.replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
			words = words.simplified();
			if (!words.isEmpty())
				words[0] = words[0].toUpper();
			return words;
		}

		bool isModule(const QString& topic)
		{
			return topic.startsWith(QLatin1String("module:"));
		}
	}

	struct ChangelogDialog::Group
	{
		QWidget* widget = nullptr;
		QString topic;
		QLabel* count = nullptr;
		QPushButton* more = nullptr;
		std::vector<QWidget*> rows;	// EntryRow
		bool expanded = false;
	};

	struct ChangelogDialog::Section
	{
		QWidget* widget = nullptr;
		QWidget* header = nullptr;	// VersionHeader
		QString version;
		QString date;
		QString tag;
		QLabel* notes = nullptr;
		QLabel* empty = nullptr;	// "No changes shown for this version" while the chips hide all its entries
		std::vector<std::unique_ptr<Group>> groups;
	};

	QString ChangelogDialog::topicTitle(const QString& topic)
	{
		if (topic == QLatin1String("features"))
			return tr("New features");
		if (topic == QLatin1String("ui"))
			return tr("User interface");
		if (topic == QLatin1String("files"))
			return tr("Files & examples");
		if (topic == QLatin1String("bugfixes"))
			return tr("Bug fixes");
		if (isModule(topic))
			return tr("Module · %1").arg(chipTitle(topic));
		return wordsOf(topic);
	}

	QString ChangelogDialog::chipTitle(const QString& topic)
	{
		if (topic == QLatin1String("module:electrical"))
			return tr("Electrical");
		if (topic == QLatin1String("module:logic"))
			return tr("Logic");
		if (topic == QLatin1String("module:pneumatics"))
			return tr("Pneumatics");
		if (isModule(topic))
			return wordsOf(topic.mid(7));
		return topicTitle(topic);
	}

	QColor ChangelogDialog::topicColor(const QString& topic)
	{
		static const QHash<QString, QColor> colors{
			{ QStringLiteral("all"), QColor(0x57, 0x60, 0x6a) },
			{ QStringLiteral("features"), QColor(0x2e, 0xa0, 0x43) },
			{ QStringLiteral("ui"), QColor(0x82, 0x50, 0xdf) },
			{ QStringLiteral("module:electrical"), QColor(0xb8, 0x86, 0x0b) },
			{ QStringLiteral("module:logic"), QColor(0x0b, 0x72, 0x85) },
			{ QStringLiteral("module:pneumatics"), QColor(0x1f, 0x6f, 0xeb) },
			{ QStringLiteral("files"), QColor(0x57, 0x60, 0x6a) },
			{ QStringLiteral("bugfixes"), QColor(0xcf, 0x22, 0x2e) },
		};
		return colors.value(topic, QColor(0x6e, 0x77, 0x81));
	}

	QString ChangelogDialog::topicIconPath(const QString& topic)
	{
		static const QHash<QString, QString> icons{
			{ QStringLiteral("all"), QStringLiteral("all") },
			{ QStringLiteral("features"), QStringLiteral("features") },
			{ QStringLiteral("ui"), QStringLiteral("ui") },
			{ QStringLiteral("module:electrical"), QStringLiteral("electrical") },
			{ QStringLiteral("module:logic"), QStringLiteral("logic") },
			{ QStringLiteral("module:pneumatics"), QStringLiteral("pneumatics") },
			{ QStringLiteral("files"), QStringLiteral("files") },
			{ QStringLiteral("bugfixes"), QStringLiteral("bugfixes") },
		};
		return QStringLiteral(":/icons/changelog/%1.svg").arg(icons.value(topic, QStringLiteral("topic")));
	}

	QColor ChangelogDialog::kindColor(ChangelogEntry::Kind kind)
	{
		switch (kind)
		{
		case ChangelogEntry::Kind::New:
			return QColor(0x2e, 0xa0, 0x43);
		case ChangelogEntry::Kind::Fixed:
			return QColor(0xcf, 0x22, 0x2e);
		case ChangelogEntry::Kind::Changed:
			return QColor(0x9a, 0x67, 0x00);
		case ChangelogEntry::Kind::Improved:
			break;
		}
		return QColor(0x09, 0x69, 0xda);
	}

	QString ChangelogDialog::kindIconPath(ChangelogEntry::Kind kind)
	{
		switch (kind)
		{
		case ChangelogEntry::Kind::New:
			return QStringLiteral(":/icons/changelog/new.svg");
		case ChangelogEntry::Kind::Fixed:
			return QStringLiteral(":/icons/changelog/fixed.svg");
		case ChangelogEntry::Kind::Changed:
			return QStringLiteral(":/icons/changelog/changed.svg");
		case ChangelogEntry::Kind::Improved:
			break;
		}
		return QStringLiteral(":/icons/changelog/improved.svg");
	}

	QIcon ChangelogDialog::tintedIcon(const QString& path, const QColor& color)
	{
		static QHash<QString, QIcon> cache;
		const QString key = path + QLatin1Char('|') + color.name(QColor::HexArgb);
		const auto found = cache.constFind(key);
		if (found != cache.constEnd())
			return found.value();
		QIcon icon;
		QSvgRenderer renderer(path);
		if (renderer.isValid())
			for (const int size : { 12, 14, 16, 18, 21, 24, 28, 32, 42, 48 })
			{
				QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
				image.fill(Qt::transparent);
				QPainter painter(&image);
				painter.setRenderHint(QPainter::Antialiasing);
				renderer.render(&painter, QRectF(0, 0, size, size));
				painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
				painter.fillRect(image.rect(), color);
				painter.end();
				icon.addPixmap(QPixmap::fromImage(image));
			}
		cache.insert(key, icon);
		return icon;
	}

	ChangelogDialog::ChangelogDialog(const QString& installed, const QString& newest, QWidget* parent)
		: QDialog(parent)
		, m_installed(installed)
		, m_newest(newest)
		, m_language(uiLanguage())
	{
		setObjectName("dialog.changelog");
		setWindowTitle(tr("What's new — Circuit Simulator"));
		// T-242: the final size from the start, the mockup's 980 x 680, at most 85 % of the available area of the screen
		// the main window is on; QDialog centres it over its parent when it shows. Loading the data never changes it
		// (the chips wrap, the list scrolls); the user may resize it.
		const QScreen* screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
		QSize initial(980, 680);
		if (screen)
		{
			const QSize available = screen->availableGeometry().size();
			initial = initial.boundedTo(QSize(int(available.width() * 0.85), int(available.height() * 0.85)));
		}
		resize(initial);
		const QPalette& colors = palette();
		const QColor base = colors.color(QPalette::Base);
		const QColor side = mix(base, colors.color(QPalette::Text), 0.02);

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(0);

		// Header.
		QWidget* head = filledPanel(this, base);
		QHBoxLayout* headLayout = new QHBoxLayout(head);
		headLayout->setContentsMargins(20, 16, 20, 12);
		headLayout->setSpacing(14);
		headLayout->addWidget(new IconBox(UpdateNotice::icon(), 42, 26, 10.0, accentGreen(36), head));
		QVBoxLayout* titles = new QVBoxLayout();
		titles->setSpacing(2);
		m_title = new QLabel(head);
		m_title->setObjectName(QStringLiteral("changelog.title"));
		m_title->setFont(scaledFont(font(), 1.3, true));
		m_subtitle = new QLabel(head);
		m_subtitle->setObjectName(QStringLiteral("changelog.subtitle"));
		m_subtitle->setFont(scaledFont(font(), 0.95, false));
		setTextColor(m_subtitle, mutedColor(colors));
		titles->addWidget(m_title);
		titles->addWidget(m_subtitle);
		headLayout->addLayout(titles, 1);
		headLayout->addWidget(pill(tr("%1 installed").arg(installed), false, head), 0, Qt::AlignVCenter);
		QLabel* arrow = new QLabel(QStringLiteral("→"), head);
		arrow->setFont(scaledFont(font(), 1.0, true));
		headLayout->addWidget(arrow, 0, Qt::AlignVCenter);
		headLayout->addWidget(pill(tr("%1 newest").arg(newest), true, head), 0, Qt::AlignVCenter);
		layout->addWidget(head);
		layout->addWidget(separator(this, false));

		// T-242: two pages between header and footer: the centred loading (or failed) page and the list page.
		m_pages = new QStackedWidget(this);
		m_pages->setObjectName(QStringLiteral("changelog.pages"));
		QWidget* waiting = filledPanel(m_pages, base);
		waiting->setObjectName(QStringLiteral("changelog.loadingPage"));
		QVBoxLayout* waitingLayout = new QVBoxLayout(waiting);
		waitingLayout->setContentsMargins(40, 20, 40, 20);
		waitingLayout->setSpacing(12);
		waitingLayout->addStretch(1);
		m_status = new QLabel(waiting);
		m_status->setObjectName(QStringLiteral("changelog.status"));
		m_status->setWordWrap(true);
		m_status->setAlignment(Qt::AlignCenter);
		m_status->setMaximumWidth(520);
		setTextColor(m_status, mutedColor(colors));
		waitingLayout->addWidget(m_status, 0, Qt::AlignHCenter);
		m_loadingBar = new QProgressBar(waiting);
		m_loadingBar->setObjectName(QStringLiteral("changelog.loadingBar"));
		m_loadingBar->setRange(0, 0);	// busy
		m_loadingBar->setTextVisible(false);
		m_loadingBar->setFixedWidth(240);
		waitingLayout->addWidget(m_loadingBar, 0, Qt::AlignHCenter);
		waitingLayout->addStretch(1);
		m_pages->addWidget(waiting);
		QWidget* listPage = new QWidget(m_pages);
		listPage->setObjectName(QStringLiteral("changelog.listPage"));
		QVBoxLayout* listLayout = new QVBoxLayout(listPage);
		listLayout->setContentsMargins(0, 0, 0, 0);
		listLayout->setSpacing(0);
		m_pages->addWidget(listPage);
		layout->addWidget(m_pages, 1);

		// Filter chips (rows that wrap) and search.
		QWidget* filters = filledPanel(listPage, base);
		QHBoxLayout* filterRow = new QHBoxLayout(filters);
		filterRow->setContentsMargins(20, 10, 20, 10);
		filterRow->setSpacing(12);
		QWidget* chips = new QWidget(filters);
		chips->setObjectName(QStringLiteral("changelog.chips"));
		m_chipRow = new FlowLayout(chips, 6);
		filterRow->addWidget(chips, 1);
		m_searchBox = new QLineEdit(filters);
		m_searchBox->setObjectName(QStringLiteral("changelog.search"));
		m_searchBox->setPlaceholderText(tr("Search changes"));
		m_searchBox->setClearButtonEnabled(true);
		m_searchBox->setFixedWidth(190);
		m_searchBox->addAction(tintedIcon(QStringLiteral(":/icons/changelog/search.svg"), mutedColor(colors)), QLineEdit::LeadingPosition);
		connect(m_searchBox, &QLineEdit::textChanged, this, [this](const QString& text) {
			m_search = text;
			applyFilter();
		});
		filterRow->addWidget(m_searchBox, 0, Qt::AlignTop);
		listLayout->addWidget(filters);
		listLayout->addWidget(separator(listPage, false));

		// Navigation and list.
		QHBoxLayout* body = new QHBoxLayout();
		body->setContentsMargins(0, 0, 0, 0);
		body->setSpacing(0);
		QWidget* nav = filledPanel(listPage, side);
		nav->setObjectName(QStringLiteral("changelog.versions"));
		nav->setFixedWidth(150);
		m_navigation = new QVBoxLayout(nav);
		m_navigation->setContentsMargins(0, 10, 0, 10);
		m_navigation->setSpacing(0);
		m_navigation->addStretch(1);
		body->addWidget(nav);
		body->addWidget(separator(listPage, true));

		m_scroll = new QScrollArea(listPage);
		m_scroll->setObjectName(QStringLiteral("changelog.list"));
		m_scroll->setFrameShape(QFrame::NoFrame);
		m_scroll->setWidgetResizable(true);
		m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		m_content = filledPanel(m_scroll, base);
		m_contentLayout = new QVBoxLayout(m_content);
		m_contentLayout->setContentsMargins(kSideMargin, 0, kSideMargin, 20);
		m_contentLayout->setSpacing(0);
		m_noMatch = new QLabel(tr("No change matches the filter."), m_content);
		m_noMatch->setObjectName(QStringLiteral("changelog.noMatch"));
		m_noMatch->setContentsMargins(0, 16, 0, 0);
		setTextColor(m_noMatch, mutedColor(colors));
		m_noMatch->hide();
		m_contentLayout->addWidget(m_noMatch);
		m_contentLayout->addStretch(1);
		m_scroll->setWidget(m_content);
		m_scroll->viewport()->setAutoFillBackground(true);
		{
			QPalette viewport = m_scroll->viewport()->palette();
			viewport.setColor(QPalette::Window, base);
			m_scroll->viewport()->setPalette(viewport);
		}
		VersionHeader* pinned = new VersionHeader(kSideMargin, m_scroll->viewport());
		pinned->setObjectName(QStringLiteral("changelog.pinnedHeader"));
		pinned->hide();
		m_pinned = pinned;
		connect(m_scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() { updatePinnedHeader(); });
		connect(m_scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, [this]() { updatePinnedHeader(); });
		body->addWidget(m_scroll, 1);
		listLayout->addLayout(body, 1);
		layout->addWidget(separator(this, false));

		// Footer: legend, Close, Download and install.
		QWidget* foot = filledPanel(this, side);
		QHBoxLayout* footLayout = new QHBoxLayout(foot);
		footLayout->setContentsMargins(16, 10, 16, 10);
		footLayout->setSpacing(12);
		const std::pair<ChangelogEntry::Kind, QString> legend[] = { { ChangelogEntry::Kind::New, tr("new") },
																	{ ChangelogEntry::Kind::Improved, tr("improved") },
																	{ ChangelogEntry::Kind::Fixed, tr("fixed") },
																	{ ChangelogEntry::Kind::Changed, tr("changed behaviour") } };
		for (const auto& [kind, text] : legend)
		{
			QHBoxLayout* item = new QHBoxLayout();
			item->setSpacing(4);
			item->addWidget(kindBadge(kind, foot));
			QLabel* label = new QLabel(text, foot);
			label->setFont(scaledFont(font(), 0.9, false));
			setTextColor(label, mutedColor(colors));
			item->addWidget(label);
			footLayout->addLayout(item);
		}
		footLayout->addStretch(1);
		QPushButton* close = new QPushButton(tr("Close"), foot);
		close->setObjectName(QStringLiteral("changelog.close"));
		connect(close, &QPushButton::clicked, this, &QDialog::reject);
		footLayout->addWidget(close);
		m_install = new QPushButton(UpdateNotice::icon(), tr("Download and install %1").arg(newest), foot);
		m_install->setObjectName(QStringLiteral("changelog.install"));
		m_install->setDefault(true);
		m_install->setStyleSheet(QStringLiteral("QPushButton#changelog\\.install { background-color: rgb(46, 160, 67); color: white; font-weight: 600; "
												"border: 1px solid rgb(46, 160, 67); border-radius: 5px; padding: 5px 14px; }"
												"QPushButton#changelog\\.install:hover { background-color: rgb(40, 140, 59); }"
												"QPushButton#changelog\\.install:pressed { background-color: rgb(33, 118, 49); }"));
		connect(m_install, &QPushButton::clicked, this, &ChangelogDialog::installRequested);
		footLayout->addWidget(m_install);
		layout->addWidget(foot);

		rebuildChips();
		rebuildNavigation();
		showLoading();
	}

	ChangelogDialog::~ChangelogDialog()
	{
		for (Section* section : m_sections)
			delete section;
	}

	void ChangelogDialog::setStatus(const QString& text, bool busy)
	{
		m_status->setText(text);
		m_status->setVisible(!text.isEmpty());
		m_loadingBar->setVisible(busy);
		m_pages->setCurrentIndex(text.isEmpty() ? 1 : 0);
	}

	void ChangelogDialog::showLoading()
	{
		m_title->setText(tr("Version %1 is available").arg(m_newest));
		m_subtitle->setText(tr("Loading the changes from GitHub Releases..."));
		setStatus(tr("Loading changes..."), true);
	}

	void ChangelogDialog::showFailed()
	{
		clearContent();
		m_releases.clear();
		rebuildChips();
		rebuildNavigation();
		m_title->setText(tr("Version %1 is available").arg(m_newest));
		m_subtitle->setText(tr("The list of changes could not be loaded."));
		setStatus(tr("The list of changes could not be loaded from GitHub Releases. Check the connection and open this window again."));
		m_noMatch->hide();
	}

	void ChangelogDialog::clearContent()
	{
		for (Section* section : m_sections)
		{
			m_contentLayout->removeWidget(section->widget);
			delete section->widget;
			delete section;
		}
		m_sections.clear();
		m_pinned->hide();
	}

	void ChangelogDialog::setReleases(const std::vector<ReleaseChanges>& releases)
	{
		clearContent();
		m_releases = releases;
		const QLocale locale;
		int changes = 0;
		int index = m_contentLayout->indexOf(m_noMatch);
		for (const ReleaseChanges& release : m_releases)
		{
			Section* section = new Section();
			section->version = release.version;
			section->date = release.date.isValid() ? locale.toString(release.date, QStringLiteral("d MMMM yyyy")) : QString();
			section->tag = release.isPatch() ? tr("patch") : tr("feature release");
			section->widget = new QWidget(m_content);
			section->widget->setObjectName(QStringLiteral("changelog.section.") + release.version);
			QVBoxLayout* sectionLayout = new QVBoxLayout(section->widget);
			sectionLayout->setContentsMargins(0, 0, 0, 4);
			sectionLayout->setSpacing(0);
			VersionHeader* header = new VersionHeader(0, section->widget);
			header->setTexts(tr("Version %1").arg(release.version), section->date, section->tag);
			section->header = header;
			sectionLayout->addWidget(header);
			if (!release.hasChangelog)
			{
				section->notes = new QLabel(release.notes.isEmpty() ? tr("No release notes.") : release.notes, section->widget);
				section->notes->setObjectName(QStringLiteral("changelog.notes"));
				section->notes->setTextFormat(Qt::PlainText);
				section->notes->setWordWrap(true);
				section->notes->setTextInteractionFlags(Qt::TextSelectableByMouse);
				section->notes->setContentsMargins(0, 12, 0, 0);
				sectionLayout->addWidget(section->notes);
			}
			else
			{
				section->empty = new QLabel(tr("No changes shown for this version"), section->widget);
				section->empty->setObjectName(QStringLiteral("changelog.empty"));
				section->empty->setContentsMargins(0, 12, 0, 0);
				setTextColor(section->empty, mutedColor(palette()));
				section->empty->hide();
				sectionLayout->addWidget(section->empty);
			}
			for (const ChangelogEntry& entry : release.entries)
			{
				auto found = std::find_if(section->groups.begin(), section->groups.end(),
										  [&entry](const std::unique_ptr<Group>& group) { return group->topic == entry.topic; });
				Group* group = nullptr;
				if (found == section->groups.end())
				{
					auto created = std::make_unique<Group>();
					group = created.get();
					group->topic = entry.topic;
					group->widget = new QWidget(section->widget);
					group->widget->setObjectName(QStringLiteral("changelog.group.%1.%2").arg(release.version, entry.topic));
					QVBoxLayout* groupLayout = new QVBoxLayout(group->widget);
					groupLayout->setContentsMargins(0, 14, 0, 0);
					groupLayout->setSpacing(0);
					QHBoxLayout* title = new QHBoxLayout();
					title->setContentsMargins(0, 0, 0, 4);
					title->setSpacing(8);
					const QColor color = topicColor(entry.topic);
					title->addWidget(new IconBox(tintedIcon(topicIconPath(entry.topic), color), 22, 14, 6.0, withAlpha(color, 30), group->widget));
					QLabel* name = new QLabel(topicTitle(entry.topic), group->widget);
					name->setTextFormat(Qt::PlainText);
					name->setFont(scaledFont(font(), 0.97, true));
					title->addWidget(name);
					group->count = new QLabel(group->widget);
					group->count->setObjectName(QStringLiteral("changelog.count"));
					setTextColor(group->count, mutedColor(palette()));
					title->addWidget(group->count);
					title->addStretch(1);
					groupLayout->addLayout(title);
					group->more = new QPushButton(group->widget);
					group->more->setObjectName(QStringLiteral("changelog.more"));
					group->more->setFlat(true);
					group->more->setCursor(Qt::PointingHandCursor);
					group->more->setStyleSheet(QStringLiteral("QPushButton { border: none; text-align: left; padding: 6px 0px 0px 30px; color: %1; }"
															  "QPushButton:hover { text-decoration: underline; }")
												   .arg(mutedColor(palette()).name()));
					groupLayout->addWidget(group->more);
					connect(group->more, &QPushButton::clicked, this, [this, group]() {
						group->expanded = true;
						applyFilter();
					});
					sectionLayout->addWidget(group->widget);
					section->groups.push_back(std::move(created));
				}
				else
					group = found->get();
				EntryRow* row = new EntryRow(entry, m_language, group->widget);
				QVBoxLayout* groupLayout = static_cast<QVBoxLayout*>(group->widget->layout());
				groupLayout->insertWidget(groupLayout->indexOf(group->more), row);
				group->rows.push_back(row);
				++changes;
			}
			m_contentLayout->insertWidget(index++, section->widget);
			m_sections.push_back(section);
		}

		const int versions = int(m_releases.size());
		if (versions == 0)
		{
			m_title->setText(tr("Version %1 is available").arg(m_newest));
			m_subtitle->setText(tr("No release notes were found."));
			setStatus(tr("No release notes were found for the versions after %1.").arg(m_installed));
		}
		else
		{
			m_title->setText(versions == 1 ? tr("1 new version since yours") : tr("%1 new versions since yours").arg(versions));
			m_subtitle->setText(changes == 1 ? tr("1 change · from GitHub Releases") : tr("%1 changes · from GitHub Releases").arg(changes));
			setStatus(QString());
		}
		rebuildChips();
		rebuildNavigation();
		applyFilter();
	}

	void ChangelogDialog::rebuildChips()
	{
		for (QWidget* chip : m_chips)
			delete chip;
		m_chips.clear();
		// Order: features, ui, the modules (first appearance), files, other topics (first appearance), bugfixes.
		QStringList modules;
		QStringList others;
		QHash<QString, int> counts;
		int total = 0;
		for (const ReleaseChanges& release : m_releases)
			for (const ChangelogEntry& entry : release.entries)
			{
				++counts[entry.topic];
				++total;
				static const QStringList fixed{ QStringLiteral("features"), QStringLiteral("ui"), QStringLiteral("files"), QStringLiteral("bugfixes") };
				QStringList& list = isModule(entry.topic) ? modules : others;
				if (!fixed.contains(entry.topic) && !list.contains(entry.topic))
					list << entry.topic;
			}
		counts.insert(QStringLiteral("all"), total);
		QStringList keys{ QStringLiteral("all") };
		const auto addPresent = [&keys, &counts](const QString& key) {
			if (counts.contains(key))
				keys << key;
		};
		addPresent(QStringLiteral("features"));
		addPresent(QStringLiteral("ui"));
		keys << modules;
		addPresent(QStringLiteral("files"));
		keys << others;
		addPresent(QStringLiteral("bugfixes"));
		QSet<QString> hidden;
		for (const QString& key : std::as_const(m_hiddenTopics))
			if (keys.contains(key))
				hidden.insert(key);
		m_hiddenTopics = hidden;
		for (const QString& key : keys)
		{
			const QString label = key == QLatin1String("all") ? tr("All") : chipTitle(key);
			FilterChip* chip = new FilterChip(key, topicIconPath(key), topicColor(key), label, counts.value(key), m_chipRow->parentWidget());
			if (key == QLatin1String("all"))
				connect(chip, &QAbstractButton::clicked, this, [this]() { setTopicShown(QStringLiteral("all"), !isTopicShown(QStringLiteral("all"))); });
			else
				connect(chip, &QAbstractButton::clicked, this, [this, key](bool checked) { setTopicShown(key, checked); });
			m_chipRow->addWidget(chip);
			m_chips.push_back(chip);
		}
		updateChips();
	}

	void ChangelogDialog::updateChips()
	{
		const bool all = m_hiddenTopics.isEmpty();
		for (QWidget* widget : m_chips)
		{
			FilterChip* chip = static_cast<FilterChip*>(widget);
			chip->setChecked(chip->key() == QLatin1String("all") ? all : !m_hiddenTopics.contains(chip->key()));
		}
	}

	void ChangelogDialog::rebuildNavigation()
	{
		for (QWidget* item : m_navItems)
			delete item;
		m_navItems.clear();
		int position = 0;
		const auto add = [this, &position](NavItem* item) {
			m_navigation->insertWidget(position++, item);
			m_navItems.push_back(item);
		};
		for (const ReleaseChanges& release : m_releases)
		{
			const QString date = release.date.isValid() ? release.date.toString(Qt::ISODate) : QString();
			const QString count = release.hasChangelog ? (release.entries.size() == 1 ? tr("1 change") : tr("%1 changes").arg(int(release.entries.size()))) : tr("release notes");
			NavItem* item = new NavItem(release.version, date.isEmpty() ? count : date + QStringLiteral(" · ") + count, m_navigation->parentWidget());
			const QString version = release.version;
			connect(item, &QAbstractButton::clicked, this, [this, version]() { scrollToVersion(version); });
			add(item);
		}
		NavItem* installed = new NavItem(m_installed, tr("installed"), m_navigation->parentWidget());
		installed->setEnabled(false);
		add(installed);
		if (!m_releases.empty())
			static_cast<NavItem*>(m_navItems.front())->setMarked(true);
	}

	void ChangelogDialog::setTopicShown(const QString& key, bool shown)
	{
		if (key == QLatin1String("all"))
		{
			m_hiddenTopics.clear();
			if (!shown)
				for (const QString& chip : chipKeys())
					if (chip != QLatin1String("all"))
						m_hiddenTopics.insert(chip);
		}
		else
		{
			if (!chipKeys().contains(key))
				return;
			if (shown)
				m_hiddenTopics.remove(key);
			else
				m_hiddenTopics.insert(key);
		}
		updateChips();
		applyFilter();
	}

	bool ChangelogDialog::isTopicShown(const QString& key) const
	{
		if (key == QLatin1String("all"))
			return m_hiddenTopics.isEmpty();
		return chipKeys().contains(key) && !m_hiddenTopics.contains(key);
	}

	void ChangelogDialog::setSearchText(const QString& text)
	{
		m_searchBox->setText(text);	// textChanged applies it
		m_search = text;
		applyFilter();
	}

	void ChangelogDialog::applyFilter()
	{
		const QString search = m_search.trimmed().toLower();
		bool anyShown = false;
		for (Section* section : m_sections)
		{
			int shown = 0;
			for (const std::unique_ptr<Group>& group : section->groups)
			{
				const bool topic = !m_hiddenTopics.contains(group->topic);
				std::vector<QWidget*> matches;
				if (topic)
					for (QWidget* row : group->rows)
						if (search.isEmpty() || static_cast<EntryRow*>(row)->haystack().contains(search))
							matches.push_back(row);
				const int matching = int(matches.size());
				const bool collapsed = search.isEmpty() && !group->expanded && matching > kCollapsedRows;
				for (QWidget* row : group->rows)
				{
					const auto at = std::find(matches.begin(), matches.end(), row);
					const bool visible = at != matches.end() && (!collapsed || at - matches.begin() < kCollapsedRows);
					if (row->isHidden() == visible)
						row->setVisible(visible);
				}
				group->count->setText(QString::number(matching));
				group->more->setText(tr("+%1 more · show all").arg(matching - kCollapsedRows));
				group->more->setVisible(collapsed);
				group->widget->setVisible(matching > 0);
				shown += matching;
			}
			// Release notes have no topic: only the search filters them.
			if (section->notes)
			{
				const bool visible = search.isEmpty() || section->notes->text().toLower().contains(search);
				section->notes->setVisible(visible);
				shown += visible ? 1 : 0;
			}
			// Without a search a version stays in the list; when the chips hide all its entries it says so.
			if (section->empty)
				section->empty->setVisible(shown == 0 && search.isEmpty());
			section->widget->setVisible(shown > 0 || search.isEmpty());
			anyShown = anyShown || shown > 0;
		}
		m_noMatch->setVisible(!m_sections.empty() && !anyShown && !search.isEmpty());
		QTimer::singleShot(0, this, [this]() { updatePinnedHeader(); });
	}

	ChangelogDialog::Section* ChangelogDialog::sectionOf(const QString& version) const
	{
		const auto found = std::find_if(m_sections.begin(), m_sections.end(), [&version](Section* section) { return section->version == version; });
		return found == m_sections.end() ? nullptr : *found;
	}

	void ChangelogDialog::scrollToVersion(const QString& version)
	{
		Section* section = sectionOf(version);
		if (!section || section->widget->isHidden())
			return;
		m_contentLayout->activate();
		m_scroll->verticalScrollBar()->setValue(section->widget->y());
		updatePinnedHeader();
		for (QWidget* item : m_navItems)
			static_cast<NavItem*>(item)->setMarked(static_cast<NavItem*>(item)->version() == version);
	}

	void ChangelogDialog::updatePinnedHeader()
	{
		std::vector<Section*> shown;
		for (Section* section : m_sections)
			if (!section->widget->isHidden())
				shown.push_back(section);
		VersionHeader* pinned = static_cast<VersionHeader*>(m_pinned);
		if (shown.empty())
		{
			pinned->hide();
			return;
		}
		const int value = m_scroll->verticalScrollBar()->value();
		std::size_t current = 0;
		for (std::size_t i = 0; i < shown.size(); ++i)
			if (shown[i]->widget->y() <= value + 1)
				current = i;
		// Near the end the last sections cannot reach the top: the one scrolled to (or the last) is marked then.
		const QScrollBar* bar = m_scroll->verticalScrollBar();
		const bool atEnd = bar->maximum() > 0 && value >= bar->maximum();
		bool keepMark = false;
		if (atEnd)
			for (QWidget* item : m_navItems)
			{
				NavItem* nav = static_cast<NavItem*>(item);
				if (nav->isMarked())
				{
					Section* marked = sectionOf(nav->version());
					keepMark = marked && !marked->widget->isHidden() && marked->widget->y() >= shown[current]->widget->y();
				}
			}
		if (!keepMark)
			for (QWidget* item : m_navItems)
				static_cast<NavItem*>(item)->setMarked(static_cast<NavItem*>(item)->version() == shown[current]->version);

		if (value <= shown.front()->widget->y())
		{
			pinned->hide();
			return;
		}
		Section* section = shown[current];
		pinned->setTexts(static_cast<VersionHeader*>(section->header)->title(), section->date, section->tag);
		const int headerHeight = section->header->height();
		int offset = 0;
		if (current + 1 < shown.size())
		{
			const int distance = shown[current + 1]->widget->y() - value;
			if (distance < headerHeight)
				offset = distance - headerHeight;
		}
		pinned->setGeometry(0, offset, m_scroll->viewport()->width(), headerHeight);
		pinned->show();
		pinned->raise();
	}

	QStringList ChangelogDialog::chipKeys() const
	{
		QStringList keys;
		for (QWidget* chip : m_chips)
			keys << static_cast<FilterChip*>(chip)->key();
		return keys;
	}

	int ChangelogDialog::chipCount(const QString& key) const
	{
		for (QWidget* chip : m_chips)
			if (static_cast<FilterChip*>(chip)->key() == key)
				return static_cast<FilterChip*>(chip)->count();
		return -1;
	}

	int ChangelogDialog::visibleEntryCount() const
	{
		int count = 0;
		for (Section* section : m_sections)
		{
			if (section->widget->isHidden())
				continue;
			for (const std::unique_ptr<Group>& group : section->groups)
			{
				if (group->widget->isHidden())
					continue;
				for (QWidget* row : group->rows)
					count += row->isHidden() ? 0 : 1;
			}
		}
		return count;
	}

	QStringList ChangelogDialog::visibleVersions() const
	{
		QStringList versions;
		for (Section* section : m_sections)
			if (!section->widget->isHidden())
				versions << section->version;
		return versions;
	}

	QStringList ChangelogDialog::visibleTopics(const QString& version) const
	{
		QStringList topics;
		if (Section* section = sectionOf(version))
			for (const std::unique_ptr<Group>& group : section->groups)
				if (!group->widget->isHidden())
					topics << group->topic;
		return topics;
	}

	QString ChangelogDialog::currentVersion() const
	{
		for (QWidget* item : m_navItems)
			if (static_cast<NavItem*>(item)->isMarked())
				return static_cast<NavItem*>(item)->version();
		return QString();
	}
}

// @file AppTheme.cpp
// @brief AppTheme: the stored mode, the platform colour scheme and the application palette; view.theme and the
// View > Theme actions.
#include "ui/AppTheme.h"
#include "ui/ActionHub.h"
#include "ui/AppSettingsStore.h"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCoreApplication>
#include <QIcon>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QWidget>
#include <algorithm>
#include <vector>

// Q_INIT_RESOURCE must be used outside any namespace; a static library does not register its resources itself.
static void initAppIcon()
{
	Q_INIT_RESOURCE(icons);
}

namespace CircuitSimulator
{
	namespace
	{
		QColor mix(const QColor& a, const QColor& b)
		{
			return QColor((a.red() + b.red()) / 2, (a.green() + b.green()) / 2, (a.blue() + b.blue()) / 2);
		}

		const ThemeMode kModes[] = { ThemeMode::System, ThemeMode::Light, ThemeMode::Dark };

		const char* const kMessageStyleName = "csMessageStyle";

		// setMessageStyle's helper, a child of the widget: sets the style sheet now and again when AppTheme sets a
		// new application palette (refreshMessageStyles). A style sheet colour gives the widget a palette of its
		// own, so no palette change event would reach it.
		class MessageStyle;
		std::vector<MessageStyle*>& messageStyles()
		{
			static std::vector<MessageStyle*> styles;
			return styles;
		}

		class MessageStyle : public QObject
		{
		public:
			explicit MessageStyle(QWidget* widget)
				: QObject(widget)
			{
				setObjectName(QString::fromLatin1(kMessageStyleName));
				messageStyles().push_back(this);
			}

			~MessageStyle() override
			{
				std::vector<MessageStyle*>& styles = messageStyles();
				styles.erase(std::remove(styles.begin(), styles.end(), this), styles.end());
			}

			void apply()
			{
				QWidget* widget = static_cast<QWidget*>(parent());
				QString style = extra;
				if (tone)
					style.prepend(QStringLiteral("color: %1; ").arg(messageColour(*tone).name()));
				if (widget->styleSheet() != style)
					widget->setStyleSheet(style);
			}

			std::optional<MessageTone> tone;
			QString extra;
		};

		void refreshMessageStyles()
		{
			const std::vector<MessageStyle*> styles = messageStyles();	// a copy, the list may change meanwhile
			for (MessageStyle* style : styles)
				style->apply();
		}
	}

	AppTheme::AppTheme(QObject* parent)
		: QObject(parent)
	{
		useFusionStyle();
		AppSettingsStore& settings = AppSettingsStore::instance();
		m_mode = themeModeFromName(settings.theme()).value_or(ThemeMode::System);
		connect(&settings, &AppSettingsStore::themeChanged, this,
				[this](const QString& name) { applyMode(themeModeFromName(name).value_or(ThemeMode::System)); });
		connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this]()
				{
					if (!m_applying && m_mode == ThemeMode::System)
						apply(false);
				});
		apply(true);
	}

	AppTheme::~AppTheme() = default;

	void AppTheme::setMode(ThemeMode mode)
	{
		AppSettingsStore::instance().setTheme(themeModeName(mode));	// themeChanged applies it
		applyMode(mode);
	}

	void AppTheme::applyMode(ThemeMode mode)
	{
		if (mode == m_mode)
			return;
		m_mode = mode;
		apply(false);
		emit modeChanged(mode);
	}

	void AppTheme::apply(bool force)
	{
		// The platform's scheme first: with System it is the system's again, and colorScheme() reads it.
		m_applying = true;
		QStyleHints* hints = QGuiApplication::styleHints();
		if (m_mode == ThemeMode::System)
			hints->unsetColorScheme();
		else
			hints->setColorScheme(m_mode == ThemeMode::Dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
		const Theme::Kind kind = resolveTheme(m_mode, hints->colorScheme());
		// An explicit application palette: every widget is repainted with it, and it stays when the platform
		// sends its own palette later.
		if (force || kind != m_kind)
		{
			QApplication::setPalette(palette(kind));
			refreshMessageStyles();	// message colours of setMessageStyle (T-214)
		}
		m_applying = false;

		if (force || kind != m_kind)
		{
			m_kind = kind;
			emit changed(kind);
		}
	}

	QPalette AppTheme::palette(Theme::Kind kind)
	{
		const bool dark = kind == Theme::Kind::Dark;
		const Theme& theme = Theme::get(dark ? Theme::Kind::Dark : Theme::Kind::Light);
		// Panels: the sheet's panel colour on dark, a grey a shade below the paper on light; fields on the paper.
		const QColor window = dark ? theme.panel : theme.bg.darker(104);
		const QColor button = dark ? theme.border : theme.bg;
		const QColor disabled = mix(theme.label, window);

		QPalette palette;
		palette.setColor(QPalette::Window, window);
		palette.setColor(QPalette::WindowText, theme.ink);
		palette.setColor(QPalette::Base, theme.bg);
		palette.setColor(QPalette::AlternateBase, dark ? theme.fill : window);
		palette.setColor(QPalette::Text, theme.ink);
		palette.setColor(QPalette::Button, button);
		palette.setColor(QPalette::ButtonText, theme.ink);
		palette.setColor(QPalette::BrightText, dark ? QColor(Qt::white) : QColor(Qt::black));
		palette.setColor(QPalette::PlaceholderText, theme.label);
		palette.setColor(QPalette::ToolTipBase, theme.panel);
		palette.setColor(QPalette::ToolTipText, theme.ink);
		palette.setColor(QPalette::Highlight, theme.sel);
		palette.setColor(QPalette::HighlightedText, QColor(Qt::white));
		palette.setColor(QPalette::Accent, theme.sel);
		palette.setColor(QPalette::Link, theme.sel);
		palette.setColor(QPalette::LinkVisited, theme.sel.darker(120));
		palette.setColor(QPalette::Light, dark ? theme.border.lighter(140) : QColor(Qt::white));
		palette.setColor(QPalette::Midlight, dark ? theme.border.lighter(115) : theme.bg);
		palette.setColor(QPalette::Mid, theme.border);
		palette.setColor(QPalette::Dark, dark ? theme.bg.darker(130) : theme.border.darker(130));
		palette.setColor(QPalette::Shadow, dark ? QColor(Qt::black) : theme.label);
		for (const QPalette::ColorRole role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::PlaceholderText })
			palette.setColor(QPalette::Disabled, role, disabled);
		palette.setColor(QPalette::Disabled, QPalette::Highlight, theme.border);
		return palette;
	}

	void AppTheme::useFusionStyle()
	{
		if (QApplication::style() && QApplication::style()->name().compare(QLatin1String("fusion"), Qt::CaseInsensitive) == 0)
			return;
		QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"));
		if (!fusion)
			return;
		const bool explicitPalette = QCoreApplication::testAttribute(Qt::AA_SetPalette);
		const QPalette kept = QApplication::palette();
		QApplication::setStyle(fusion);
		if (explicitPalette)
			QApplication::setPalette(kept);
	}

	void AppTheme::useAppIcon()
	{
		initAppIcon();
		QIcon icon;
		for (const int size : { 16, 24, 32, 48, 64, 128, 256 })
			icon.addFile(QStringLiteral(":/icons/app/AppIcon_%1.png").arg(size), QSize(size, size));
		QApplication::setWindowIcon(icon);
	}

	QColor messageColour(MessageTone tone, Theme::Kind kind)
	{
		const bool dark = kind == Theme::Kind::Dark;
		if (tone == MessageTone::Error)
			return dark ? QColor(0xff6b6b) : QColor(0xc62828);
		return dark ? QColor(0xffa94d) : QColor(0xb35900);
	}

	QColor messageColour(MessageTone tone)
	{
		const bool dark = QApplication::palette().color(QPalette::Window).lightness() < 128;
		return messageColour(tone, dark ? Theme::Kind::Dark : Theme::Kind::Light);
	}

	void setMessageStyle(QWidget* widget, std::optional<MessageTone> tone, const QString& extraStyle)
	{
		if (!widget)
			return;
		MessageStyle* style = static_cast<MessageStyle*>(widget->findChild<QObject*>(QString::fromLatin1(kMessageStyleName), Qt::FindDirectChildrenOnly));
		if (!style)
			style = new MessageStyle(widget);
		style->tone = tone;
		style->extra = extraStyle;
		style->apply();
	}

	void addThemeCommands(CommandRegistry& registry, AppTheme& theme)
	{
		CommandInfo info;
		info.id = QStringLiteral("view.theme");
		info.description = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the app theme: follow the system, light or dark; without `mode` it steps to the next one"));
		info.arguments = { { QStringLiteral("mode"), ArgumentInfo::Type::Text, false, QStringLiteral("system, light or dark; default: the next one") } };
		info.flags = CommandFlag::EditMode | CommandFlag::SimulationMode;
		info.title = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Theme"));
		info.icon = QStringLiteral(":/icons/commands/view.theme.svg");
		registry.add(info, {}, [&theme](CommandContext&, const QVariantMap& arguments)
					 {
						 CommandResult result;
						 ThemeMode mode = kModes[(static_cast<int>(theme.mode()) + 1) % 3];
						 if (arguments.contains(QStringLiteral("mode")))
						 {
							 const std::optional<ThemeMode> named = themeModeFromName(arguments.value(QStringLiteral("mode")).toString());
							 if (!named)
							 {
								 Diagnostic bad;
								 bad.source = Diagnostic::Source::Command;
								 bad.code = QStringLiteral("command.badArgument");
								 bad.arguments = QStringList{ QStringLiteral("view.theme"), QStringLiteral("mode") };
								 result.ok = false;
								 result.diagnostics.push_back(bad);
								 return result;
							 }
							 mode = *named;
						 }
						 theme.setMode(mode);
						 result.data = themeModeName(mode);
						 return result;
					 });
	}

	QList<QAction*> createThemeActions(ActionHub& hub, AppTheme& theme, QObject* parent)
	{
		const char* const titles[] = { QT_TRANSLATE_NOOP("AppTheme", "System"), QT_TRANSLATE_NOOP("AppTheme", "Light"),
									   QT_TRANSLATE_NOOP("AppTheme", "Dark") };
		const char* const tips[] = { QT_TRANSLATE_NOOP("AppTheme", "Follow the system's colour scheme"),
									 QT_TRANSLATE_NOOP("AppTheme", "Use the light theme"), QT_TRANSLATE_NOOP("AppTheme", "Use the dark theme") };
		QActionGroup* group = new QActionGroup(parent);
		group->setExclusive(true);
		QList<QAction*> actions;
		for (int i = 0; i < 3; ++i)
		{
			const ThemeMode mode = kModes[i];
			const QString name = themeModeName(mode);
			QAction* action = new QAction(ActionHub::iconFor(QStringLiteral(":/icons/commands/view.theme.") + name + QStringLiteral(".svg")),
										  QCoreApplication::translate("AppTheme", titles[i]), parent);
			action->setObjectName(QStringLiteral("view.theme.") + name);
			action->setToolTip(QCoreApplication::translate("AppTheme", tips[i]));
			action->setStatusTip(action->toolTip());
			action->setCheckable(true);
			action->setChecked(theme.mode() == mode);
			group->addAction(action);
			QObject::connect(action, &QAction::triggered, &hub, [&hub, name]() { hub.run(QStringLiteral("view.theme"), { { QStringLiteral("mode"), name } }); });
			QObject::connect(&theme, &AppTheme::modeChanged, action, [action, mode](ThemeMode now) { action->setChecked(now == mode); });
			actions.append(action);
		}
		return actions;
	}
}

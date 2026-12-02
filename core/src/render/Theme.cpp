// @file Theme.cpp
// @brief The token tables, ported from the web app's THEMES, and the bundled schematic font.
#include "render/Theme.h"
#include <QFontDatabase>
#include <QGuiApplication>

// Q_INIT_RESOURCE must be used outside any namespace; a static library does not register its resources itself.
static void initFonts()
{
	Q_INIT_RESOURCE(fonts);
}

namespace CircuitSimulator
{
	namespace
	{
		Theme makeDark()
		{
			Theme t;
			t.bg = QColor(0x1b1e24);
			t.desk = QColor(0x121418);
			t.grid = QColor(0x30353f);
			t.ink = QColor(0xd7dae0);
			t.dead = QColor(0x4a505b);
			t.fill = QColor(0x22262d);
			t.label = QColor(0x9aa1ad);
			t.sel = QColor(0x4c9aff);
			t.hl = QColor(0xff922b);
			t.plus = QColor(0xff6b6b);
			t.m = QColor(0x5c7cfa);
			t.l1 = QColor(0xc8814a);
			t.l2 = QColor(0xf1f3f5);
			t.l3 = QColor(0x8d96a3);
			t.n = QColor(0x4dabf7);
			t.peG = QColor(0x40c057);
			t.peY = QColor(0xfcc419);
			t.on = QColor(0x51cf66);
			t.lamp = QColor(0xffd43b);
			t.warn = QColor(0xfab005);
			t.flow = QColor(0xffe066);
			t.panel = QColor(0x1d2026);
			t.border = QColor(0x2f343d);
			t.logicHigh = QColor(0x69db7c);
			t.logicLow = QColor(0x1098ad);
			t.logicData = QColor(0xda77f2);
			t.bitWire = QColor(0x66d9e8);
			t.intWire = QColor(0xffa94d);
			t.realWire = QColor(0xb197fc);
			t.busWidth = 6.0 / 20;	// 6 px at 20 px per grid, three wires wide
			return t;
		}

		Theme makeLight()
		{
			Theme t;
			t.bg = QColor(0xffffff);
			t.desk = QColor(0xe4e7eb);
			t.grid = QColor(0xd3d8de);
			t.ink = QColor(0x24292f);
			t.dead = QColor(0xc3c8cf);
			t.fill = QColor(0xffffff);
			t.label = QColor(0x57606a);
			t.sel = QColor(0x1a73e8);
			t.hl = QColor(0xe8590c);
			t.plus = QColor(0xe03131);
			t.m = QColor(0x364fc7);
			t.l1 = QColor(0x8b4513);
			t.l2 = QColor(0x111111);
			t.l3 = QColor(0x8d96a3);
			t.n = QColor(0x339af0);
			t.peG = QColor(0x2f9e44);
			t.peY = QColor(0xe6b800);
			t.on = QColor(0x40c057);
			t.lamp = QColor(0xfcc419);
			t.warn = QColor(0xf59f00);
			t.flow = QColor(0xf08c00);
			t.panel = QColor(0xffffff);
			t.border = QColor(0xd8dce2);
			t.logicHigh = QColor(0x2b8a3e);
			t.logicLow = QColor(0x1864ab);
			t.logicData = QColor(0x9c36b5);
			t.bitWire = QColor(0x0b7285);
			t.intWire = QColor(0xc2410c);
			t.realWire = QColor(0x6741d9);
			t.busWidth = 6.0 / 20;
			return t;
		}

		Theme makePrint()
		{
			Theme t = makeLight();
			t.bg = QColor(Qt::white);
			t.desk = QColor(Qt::white);
			t.fill = QColor(Qt::white);
			t.showGrid = false;
			t.busWidth = 5.0 / 20;	// paper: a bit finer
			return t;
		}
	}

	const Theme& Theme::get(Kind kind)
	{
		static const Theme dark = makeDark();
		static const Theme light = makeLight();
		static const Theme print = makePrint();
		switch (kind)
		{
		case Kind::Dark:
			return dark;
		case Kind::Light:
			return light;
		case Kind::Print:
			break;
		}
		return print;
	}

	QColor Theme::potential(const QString& label) const
	{
		if (label == QLatin1String("L1"))
			return l1;
		if (label == QLatin1String("L2"))
			return l2;
		if (label == QLatin1String("L3"))
			return l3;
		if (label == QLatin1String("N"))
			return n;
		if (label == QLatin1String("PE"))
			return peG;
		if (label == QLatin1String("M"))
			return m;
		if (label == QLatin1String("DC+"))
			return plus;
		return QColor();
	}

	QColor Theme::token(const QString& name) const
	{
		static const std::pair<const char*, QColor Theme::*> kTokens[] = { { "bg", &Theme::bg },	   { "grid", &Theme::grid },
																			{ "ink", &Theme::ink },	   { "dead", &Theme::dead },
																			{ "fill", &Theme::fill },  { "label", &Theme::label },
																			{ "sel", &Theme::sel },	   { "hl", &Theme::hl },
																			{ "plus", &Theme::plus },  { "m", &Theme::m },
																			{ "l1", &Theme::l1 },	   { "l2", &Theme::l2 },
																			{ "l3", &Theme::l3 },	   { "n", &Theme::n },
																			{ "peG", &Theme::peG },	   { "peY", &Theme::peY },
																			{ "on", &Theme::on },	   { "lamp", &Theme::lamp },
																			{ "warn", &Theme::warn },  { "flow", &Theme::flow },
																			{ "panel", &Theme::panel }, { "border", &Theme::border },
																			{ "logicHigh", &Theme::logicHigh }, { "logicLow", &Theme::logicLow },
																			{ "logicData", &Theme::logicData } };
		for (const auto& [key, member] : kTokens)
			if (name == QLatin1String(key))
				return this->*member;
		return QColor();
	}

	QString Theme::fontFamily()
	{
		if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
			return QStringLiteral("Sans Serif");
		static const QString family = []()
		{
			initFonts();
			const int regular = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/NotoSans-Regular.ttf"));
			const int bold = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/NotoSans-Bold.ttf"));
			const QStringList families = QFontDatabase::applicationFontFamilies(regular);
			if (!families.isEmpty() && bold >= 0)
				return families.front();
			return QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
		}();
		return family;
	}

	Theme::Kind resolveTheme(ThemeMode mode, Qt::ColorScheme system)
	{
		switch (mode)
		{
		case ThemeMode::Light:
			return Theme::Kind::Light;
		case ThemeMode::Dark:
			return Theme::Kind::Dark;
		case ThemeMode::System:
			break;
		}
		return system == Qt::ColorScheme::Dark ? Theme::Kind::Dark : Theme::Kind::Light;
	}

	QString themeModeName(ThemeMode mode)
	{
		switch (mode)
		{
		case ThemeMode::Light:
			return QStringLiteral("light");
		case ThemeMode::Dark:
			return QStringLiteral("dark");
		case ThemeMode::System:
			break;
		}
		return QStringLiteral("system");
	}

	std::optional<ThemeMode> themeModeFromName(const QString& name)
	{
		for (const ThemeMode mode : { ThemeMode::System, ThemeMode::Light, ThemeMode::Dark })
			if (name.compare(themeModeName(mode), Qt::CaseInsensitive) == 0)
				return mode;
		return std::nullopt;
	}
}

// @file AppSettingsStore.cpp
// @brief AppSettingsStore: the AppSettings groups with stable keys, the mouse buttons' stable values around save and
// load, the shortcut clash check, the window layout and the recent files.
#include "ui/AppSettingsStore.h"
#include "commands/CommandRegistry.h"
#include "file/AppFolders.h"
#include "file/UpdateCheck.h"
#include "model/Keys.h"
#include "AppSettings.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <algorithm>
#include <map>

namespace CircuitSimulator
{
	namespace
	{
		namespace AS = AppSettings;

		const unsigned kBothModes = CommandFlag::EditMode | CommandFlag::SimulationMode;

		AppSettingsStore*& current()
		{
			static AppSettingsStore* store = nullptr;
			return store;
		}

		const char* const kViewStateFile = "viewState.json";

		QJsonObject readJsonFile(const QString& path)
		{
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly))
				return QJsonObject();
			return QJsonDocument::fromJson(file.readAll()).object();
		}

		QString& directoryOverride()
		{
			static QString directory;
			return directory;
		}

		// The library adds settings and groups through protected members only.
		class Group : public AS::SettingsGroup
		{
		public:
			using SettingsGroup::SettingsGroup;
			void add(AS::ISetting& setting) { addSetting(setting); }
		};

		class File : public AS::ApplicationSettings
		{
		public:
			File(const QString& directory, const QString& name)
				: ApplicationSettings(directory, name)
			{
			}
			void add(AS::SettingsGroup& group) { addGroup(group); }
		};

		QString sequenceText(const QKeySequence& sequence)
		{
			return sequence.toString(QKeySequence::NativeText);
		}

		using SettingPtr = std::unique_ptr<AS::Setting>;

		// A choice: shown as `labels`, stored as `values` (the file has the selected value).
		QVariant selection(const QStringList& values, const QStringList& labels, int index)
		{
			return QVariant::fromValue(AS::Selection(values, labels, size_t(index)));
		}

		AS::Selection selectionOf(const AS::Setting& setting)
		{
			return setting.getValue().value<AS::Selection>();
		}

		// The line patterns of a wire style (T-233): stored as wirePatternName().
		const std::vector<WirePattern>& wirePatterns()
		{
			static const std::vector<WirePattern> patterns = { WirePattern::Solid, WirePattern::Dash, WirePattern::Dot, WirePattern::DashDot };
			return patterns;
		}

		QStringList wirePatternValues()
		{
			QStringList values;
			for (const WirePattern pattern : wirePatterns())
				values.append(wirePatternName(pattern));
			return values;
		}

		QStringList wirePatternLabels()
		{
			return { AppSettingsStore::tr("Solid"), AppSettingsStore::tr("Dashed"), AppSettingsStore::tr("Dotted"), AppSettingsStore::tr("Dash-dot") };
		}

		// The three settings of one signal type's wire style (T-233), keyed <type>.colour, .width and .pattern.
		struct WireStyleSettings
		{
			WireStyleSettings(const QString& type, const QString& title, const WireStyle& defaults)
				: type(type)
				, colour(AppSettingsStore::tr("%1: colour (#rrggbb; empty = the theme's colour)").arg(title), QString())
				, width(AppSettingsStore::tr("%1: line width in pixels at 100 %").arg(title), defaults.width)
				, pattern(AppSettingsStore::tr("%1: line pattern").arg(title),
						  selection(wirePatternValues(), wirePatternLabels(),
									int(std::find(wirePatterns().begin(), wirePatterns().end(), defaults.pattern) - wirePatterns().begin())))
			{
				colour.setKey(type + QStringLiteral(".colour"));
				width.setKey(type + QStringLiteral(".width"));
				pattern.setKey(type + QStringLiteral(".pattern"));
			}

			QString type;
			AS::Setting colour;
			AS::Setting width;
			AS::Setting pattern;
		};

		// The navigation commands (T-094) and their defaults. The titles are the registry's (context "Commands").
		struct NavigationDefault
		{
			const char* id;
			const char* title;
			QKeySequence key;
			QKeySequence secondKey;
			Qt::MouseButton button;
		};

		const std::vector<NavigationDefault>& navigationDefaults()
		{
			static const std::vector<NavigationDefault> defaults{
				{ "view.up", QT_TRANSLATE_NOOP("Commands", "Up One Level"), QKeySequence(Qt::ALT | Qt::Key_Up), QKeySequence(Qt::Key_PageUp), Qt::NoButton },
				{ "view.down", QT_TRANSLATE_NOOP("Commands", "Down One Level"), QKeySequence(Qt::Key_PageDown), QKeySequence(), Qt::NoButton },
				{ "view.back", QT_TRANSLATE_NOOP("Commands", "Back"), QKeySequence(Qt::ALT | Qt::Key_Left), QKeySequence(), Qt::BackButton },
				{ "view.forward", QT_TRANSLATE_NOOP("Commands", "Forward"), QKeySequence(Qt::ALT | Qt::Key_Right), QKeySequence(), Qt::ForwardButton },
			};
			return defaults;
		}

		constexpr int kExtraButtons = 24;	// Qt::ExtraButton1 (Back) to Qt::ExtraButton24

		// Qt::ExtraButton<n>, n = 1 ... kExtraButtons.
		Qt::MouseButton extraButton(int n)
		{
			return Qt::MouseButton(0x04u << n);
		}

		// The stable value of a mouse button in the file: back | forward | extra<n>; empty for none.
		QString mouseButtonKey(Qt::MouseButton button)
		{
			if (button == Qt::BackButton)
				return QStringLiteral("back");
			if (button == Qt::ForwardButton)
				return QStringLiteral("forward");
			for (int n = 3; n <= kExtraButtons; ++n)
				if (button == extraButton(n))
					return QStringLiteral("extra%1").arg(n);
			return QString();
		}

		// A mouse button from its stable value or its readable name.
		Qt::MouseButton parseMouseButton(const QString& text)
		{
			if (text.isEmpty())
				return Qt::NoButton;
			for (int n = 1; n <= kExtraButtons; ++n)
				if (text == mouseButtonKey(extraButton(n)) || text == AppSettingsStore::mouseButtonName(extraButton(n)))
					return extraButton(n);
			return Qt::NoButton;
		}
	}

	struct AppSettingsStore::Impl
	{
		struct Shortcut
		{
			SettingPtr setting;
			unsigned modes = kBothModes;
			QString label;
		};
		// The second key and the mouse button of a navigation command (its key is its entry in `commands`).
		struct Navigation
		{
			Shortcut secondKey;
			SettingPtr mouse;
			QString mouseLabel;
		};

		explicit Impl(const QString& directory)
			: settings(directory, QStringLiteral("settings"))
			, recent(directory, QStringLiteral("recentFiles"))
		{
			settings.add(general);
			settings.add(appearance);
			settings.add(wireStyles);
			settings.add(language);
			settings.add(navigation);
			settings.add(shortcuts);
			settings.add(parts);
			settings.add(libraries);
			settings.add(scripts);
			settings.add(updates);
			settings.add(window);
			settings.add(scriptHost);
			settings.add(updateState);
			recent.add(files);
			general.add(undoLimit);
			general.add(autosave);
			general.add(dataFolder);
			appearance.add(theme);
			appearance.add(uiScale);
			for (WireStyleSettings* style : wireStyleSettings())
			{
				wireStyles.add(style->colour);
				wireStyles.add(style->width);
				wireStyles.add(style->pattern);
			}
			language.add(languageChoice);
			libraries.add(libraryFolders);
			window.add(geometry);
			window.add(state);
			window.add(browserCollapsed);
			scriptHost.add(scriptUserSettings);
			updates.add(updateCheck);
			updates.add(updateRepository);
			updateState.add(updateLastCheck);
			updateState.add(updateReopenProject);
			files.add(recentList);

			general.setKey(QStringLiteral("general"));
			appearance.setKey(QStringLiteral("appearance"));
			wireStyles.setKey(QStringLiteral("wireStyles"));
			language.setKey(QStringLiteral("language"));
			navigation.setKey(QStringLiteral("navigation"));
			shortcuts.setKey(QStringLiteral("shortcuts"));
			parts.setKey(QStringLiteral("partShortcuts"));
			libraries.setKey(QStringLiteral("libraries"));
			scripts.setKey(QStringLiteral("scripts"));
			updates.setKey(QStringLiteral("updates"));
			updateCheck.setKey(QStringLiteral("checkForUpdates"));
			updateRepository.setKey(QStringLiteral("repository"));
			libraryFolders.setKey(QStringLiteral("libraryFolders"));
			undoLimit.setKey(QStringLiteral("undoLimit"));
			autosave.setKey(QStringLiteral("autosaveMinutes"));
			dataFolder.setKey(QStringLiteral("dataFolder"));
			theme.setKey(QStringLiteral("theme"));
			uiScale.setKey(QStringLiteral("uiScale"));
			languageChoice.setKey(QStringLiteral("language"));
		}

		// The mouse buttons' stable values for the file, their readable names for the dialog.
		void useKeys(bool keys)
		{
			for (auto& [id, entry] : navigationEntries)
			{
				const Qt::MouseButton button = parseMouseButton(entry.mouse->getValue().toString());
				const QSignalBlocker blocker(entry.mouse.get());
				entry.mouse->setValue(keys ? mouseButtonKey(button) : AppSettingsStore::mouseButtonName(button));
			}
		}

		static QStringList themeValues() { return { QStringLiteral("system"), QStringLiteral("light"), QStringLiteral("dark") }; }
		static QStringList themeLabels()
		{
			return { AppSettingsStore::tr("System"), AppSettingsStore::tr("Light"), AppSettingsStore::tr("Dark") };
		}
		static QStringList scaleValues() { return { "100", "125", "150", "175", "200" }; }
		static QStringList scaleLabels() { return { "100 %", "125 %", "150 %", "175 %", "200 %" }; }
		static int systemLanguageIndex() { return QLocale::system().language() == QLocale::German ? 0 : 1; }

		std::vector<WireStyleSettings*> wireStyleSettings() { return { &bitStyle, &intStyle, &realStyle }; }

		File settings;
		File recent;
		// Constructed in the order the dialog shows them (each one adds itself to the root groups).
		Group general{ AppSettingsStore::tr("General") };
		Group appearance{ AppSettingsStore::tr("Appearance") };
		Group wireStyles{ AppSettingsStore::tr("Wire styles") };	// T-233
		Group language{ AppSettingsStore::tr("Language") };
		Group navigation{ AppSettingsStore::tr("Navigation") };
		Group shortcuts{ AppSettingsStore::tr("Shortcuts") };
		Group parts{ AppSettingsStore::tr("Part shortcuts") };
		Group libraries{ AppSettingsStore::tr("Libraries") };
		// T-206: the settings dialog's page of the script settings (ScriptHost's ScriptsWidget); no rows of its own.
		Group scripts{ AppSettingsStore::scriptsGroupName() };
		Group updates{ AppSettingsStore::tr("Updates") };	// T-223
		Group window{ QStringLiteral("window") };
		Group scriptHost{ QStringLiteral("scriptHost") };	// T-206: the ScriptHost user settings (not shown in the dialog)
		Group updateState{ QStringLiteral("updateState") };	// T-223: the time of the last update check (not shown in the dialog)
		Group files{ QStringLiteral("Files") };	// the key of recentFiles.json since T-053

		AS::Setting undoLimit{ AppSettingsStore::tr("Undo steps (0 = unlimited)"), AppSettingsStore::kDefaultUndoLimit };
		AS::Setting autosave{ AppSettingsStore::tr("Autosave interval in minutes (0 = off)"), AppSettingsStore::kDefaultAutosaveMinutes };
		AS::Setting dataFolder{ AppSettingsStore::tr("Data folder (projects and examples; empty = default)"), QString() };	// T-147
		AS::Setting theme{ AppSettingsStore::tr("Theme"), selection(themeValues(), themeLabels(), 0) };
		AS::Setting uiScale{ AppSettingsStore::tr("Interface scale (next start)"), selection(scaleValues(), scaleLabels(), 0) };
		AS::Setting languageChoice{ AppSettingsStore::tr("Language (next start)"),
									selection({ QStringLiteral("de"), QStringLiteral("en") }, { QStringLiteral("Deutsch"), QStringLiteral("English") },
											  systemLanguageIndex()) };
		AS::ListSetting libraryFolders{ AppSettingsStore::tr("Library folders") };
		AS::Setting geometry{ QStringLiteral("geometry"), QString() };
		AS::Setting state{ QStringLiteral("state"), QString() };
		AS::Setting browserCollapsed{ QStringLiteral("componentBrowserCollapsed"), QString() };	// section keys, one per line (T-127)
		AS::Setting scriptUserSettings{ QStringLiteral("userSettings"), QString() };	// ScriptEngine::userSettings as compact JSON (T-206)
		AS::ListSetting recentList{ QStringLiteral("Recent files") };	// the key since T-053
		// T-223: the update check through GitHub Releases.
		AS::Setting updateCheck{ AppSettingsStore::tr("Check for updates at every start"), true };
		AS::Setting updateRepository{ AppSettingsStore::tr("GitHub repository of the releases (owner/name)"), UpdateCheck::defaultRepository() };
		AS::Setting updateLastCheck{ QStringLiteral("lastCheck"), QString() };	// ISO 8601, UTC; empty = never
		AS::Setting updateReopenProject{ QStringLiteral("reopenProject"), QString() };	// T-238: a file; empty = none
		// T-233: the wire styles per signal type.
		WireStyleSettings bitStyle{ Keys::kBit, AppSettingsStore::tr("Bit signals"), defaultWireStyles().bit };
		WireStyleSettings intStyle{ Keys::kInt, AppSettingsStore::tr("Integer signals"), defaultWireStyles().integer };
		WireStyleSettings realStyle{ Keys::kReal, AppSettingsStore::tr("Real signals"), defaultWireStyles().real };

		std::map<QString, Shortcut> commands;
		std::map<QUuid, Shortcut> partShortcuts;
		std::map<QString, Navigation> navigationEntries;
	};

	AppSettingsStore& AppSettingsStore::instance()
	{
		if (!current())
		{
			current() = new AppSettingsStore(directory());
			current()->setParent(QCoreApplication::instance());	// none: it lives as long as the process
		}
		return *current();
	}

	bool AppSettingsStore::exists()
	{
		return current() != nullptr;
	}

	QString AppSettingsStore::directory()
	{
		if (!directoryOverride().isEmpty())
			return directoryOverride();
		return AppFolders::configDirectory();
	}

	void AppSettingsStore::setDirectory(const QString& directory)
	{
		directoryOverride() = directory;
		AppSettingsStore* store = current();
		if (!store)
			return;
		store->m_directory = AppSettingsStore::directory();
		store->m->settings.setPath(store->m_directory);
		store->m->recent.setPath(store->m_directory);
		store->m_busy = true;
		for (AS::SettingsGroup* group : { static_cast<AS::SettingsGroup*>(&store->m->general), static_cast<AS::SettingsGroup*>(&store->m->appearance),
										   static_cast<AS::SettingsGroup*>(&store->m->wireStyles),
										   static_cast<AS::SettingsGroup*>(&store->m->language), static_cast<AS::SettingsGroup*>(&store->m->navigation),
										   static_cast<AS::SettingsGroup*>(&store->m->shortcuts),
										   static_cast<AS::SettingsGroup*>(&store->m->parts), static_cast<AS::SettingsGroup*>(&store->m->libraries),
										   static_cast<AS::SettingsGroup*>(&store->m->scripts), static_cast<AS::SettingsGroup*>(&store->m->window),
										   static_cast<AS::SettingsGroup*>(&store->m->scriptHost), static_cast<AS::SettingsGroup*>(&store->m->updates),
										   static_cast<AS::SettingsGroup*>(&store->m->updateState),
										   static_cast<AS::SettingsGroup*>(&store->m->files) })
			group->resetToDefault();
		store->m_busy = false;
		store->load();
	}

	AppSettingsStore::AppSettingsStore(const QString& directory)
		: m(std::make_unique<Impl>(directory))
		, m_directory(directory)
	{
		connect(&m->settings, &AS::ApplicationSettings::saveStarted, this, [this]() {
			m_busy = true;
			m->useKeys(true);
		});
		connect(&m->settings, &AS::ApplicationSettings::saveFinished, this, [this]() {
			m->useKeys(false);
			m_busy = false;
		});
		connect(&m->settings, &AS::ApplicationSettings::loadStarted, this, [this]() {
			m_busy = true;
			m->useKeys(true);
		});
		connect(&m->settings, &AS::ApplicationSettings::loadFinished, this, [this]() {
			m->useKeys(false);
			m_busy = false;
		});

		m->general.setValidator([this](const AS::SettingsGroup&) -> QString {
			const int limit = m->undoLimit.getValue().toInt();
			const int autosave = m->autosave.getValue().toInt();
			if (limit < 0 || limit > kMaxUndoLimit)
				return tr("The number of undo steps must be between 0 and %1.").arg(kMaxUndoLimit);
			if (autosave < 0 || autosave > kMaxAutosaveMinutes)
				return tr("The autosave interval must be between 0 and %1 minutes.").arg(kMaxAutosaveMinutes);
			const QString folder = m->dataFolder.getValue().toString().trimmed();
			if (!folder.isEmpty() && QDir::isRelativePath(QDir::fromNativeSeparators(folder)))
				return tr("The data folder must be a full path, such as %1.").arg(QDir::toNativeSeparators(AppFolders::defaultUserDataDirectory()));
			return QString();
		});
		m->updates.setValidator([this](const AS::SettingsGroup&) -> QString {
			const QString repository = m->updateRepository.getValue().toString().trimmed();
			if (!repository.isEmpty() && UpdateCheck::normalizeRepository(repository).isEmpty())
				return tr("The repository must be given as owner/name, such as %1.").arg(UpdateCheck::defaultRepository());
			return QString();
		});
		m->wireStyles.setValidator([this](const AS::SettingsGroup&) -> QString {
			for (const WireStyleSettings* style : m->wireStyleSettings())
			{
				const QString colour = style->colour.getValue().toString().trimmed();
				if (!colour.isEmpty() && !isColourText(colour))
					return tr("A wire colour must be given as #rrggbb, such as #1a73e8, or left empty for the theme's colour.");
				const double width = style->width.getValue().toDouble();
				if (width < WireStyle::kMinWidth || width > WireStyle::kMaxWidth)
					return tr("A wire width must be between %1 and %2 pixels.").arg(WireStyle::kMinWidth).arg(WireStyle::kMaxWidth);
			}
			return QString();
		});
		m->shortcuts.setValidator([this](const AS::SettingsGroup&) { return findClash(); });
		m->navigation.setValidator([this](const AS::SettingsGroup&) { return findClash(); });
		addNavigation();

		watch(&m->undoLimit, [this]() { emit undoLimitChanged(undoLimit()); });
		watch(&m->autosave, [this]() { emit autosaveMinutesChanged(autosaveMinutes()); });
		watch(&m->theme, [this]() { emit themeChanged(theme()); });
		for (WireStyleSettings* style : m->wireStyleSettings())
			for (AS::ISetting* setting : { static_cast<AS::ISetting*>(&style->colour), static_cast<AS::ISetting*>(&style->width),
										   static_cast<AS::ISetting*>(&style->pattern) })
				watch(setting, [this]() { applyWireStyles(); });
		watch(&m->libraryFolders, [this]() { emit libraryFoldersChanged(libraryFolders()); });
		watch(&m->updateCheck, [this]() { emit updateCheckChanged(updateCheckEnabled()); });
		watch(&m->updateRepository, [this]() { emit updateRepositoryChanged(updateRepository()); });
		watch(&m->dataFolder, [this]() {
			AppFolders::setUserDataChoice(dataFolder());
			emit dataFolderChanged(dataFolder());
		});
		load();
	}

	void AppSettingsStore::addNavigation()
	{
		for (const NavigationDefault& entry : navigationDefaults())
		{
			const QString id = QString::fromLatin1(entry.id);
			const QString title = QCoreApplication::translate("Commands", entry.title);

			Impl::Shortcut key;
			key.label = tr("%1 (%2)").arg(title, id);
			key.setting = std::make_unique<AS::Setting>(key.label, QVariant::fromValue(entry.key));
			key.setting->setKey(id);
			AS::Setting* keySetting = key.setting.get();
			watch(keySetting, [this, id, keySetting]() { emit shortcutChanged(id, keySetting->getValue().value<QKeySequence>()); });
			m->navigation.add(*keySetting);
			m->commands.emplace(id, std::move(key));

			Impl::Navigation navigation;
			navigation.secondKey.label = tr("%1, second key").arg(title);
			navigation.secondKey.setting = std::make_unique<AS::Setting>(navigation.secondKey.label, QVariant::fromValue(entry.secondKey));
			navigation.secondKey.setting->setKey(id + QStringLiteral(".secondKey"));
			AS::Setting* secondSetting = navigation.secondKey.setting.get();
			watch(secondSetting, [this, id]() { emit shortcutChanged(id, shortcut(id)); });
			m->navigation.add(*secondSetting);

			navigation.mouseLabel = tr("%1, mouse button").arg(title);
			navigation.mouse = std::make_unique<AS::Setting>(navigation.mouseLabel, mouseButtonName(entry.button));
			navigation.mouse->setKey(id + QStringLiteral(".mouseButton"));
			m->navigation.add(*navigation.mouse);
			m->navigationEntries.emplace(id, std::move(navigation));
		}
	}

	AppSettingsStore::~AppSettingsStore()
	{
		if (current() == this)
			current() = nullptr;
	}

	void AppSettingsStore::watch(AS::ISetting* setting, std::function<void()> changed)
	{
		connect(setting, &AS::ISetting::valueChanged, this, &AppSettingsStore::onSettingChanged);
		m_watched[setting] = std::move(changed);
	}

	void AppSettingsStore::onSettingChanged()
	{
		const auto found = m_watched.find(sender());
		if (!m_busy && found != m_watched.end())
			found->second();
	}

	void AppSettingsStore::load()
	{
		if (QFileInfo::exists(m->settings.getFilePath()))
		{
			m->settings.load();
			migrateNavigation();
			resetClashingPartKeys();
		}
		emitAll();
	}

	void AppSettingsStore::migrateNavigation()
	{
		QFile file(m->settings.getFilePath());
		if (!file.open(QIODevice::ReadOnly))
			return;
		const QJsonObject content = QJsonDocument::fromJson(file.readAll()).object();
		if (content.contains(QStringLiteral("navigation")))
			return;
		const QJsonObject old = content.value(QStringLiteral("shortcuts")).toObject();
		for (const NavigationDefault& entry : navigationDefaults())
		{
			const QString id = QString::fromLatin1(entry.id);
			const auto found = m->commands.find(id);
			if (!old.contains(id) || found == m->commands.end())
				continue;
			const QKeySequence key = QKeySequence::fromString(old.value(id).toString(), QKeySequence::PortableText);
			if (key != entry.key)
				found->second.setting->setValue(QVariant::fromValue(key));	// the second key keeps its default
		}
	}

	void AppSettingsStore::resetClashingPartKeys()
	{
		for (auto& entry : m->partShortcuts)
		{
			Impl::Shortcut& part = entry.second;
			const QKeySequence key = part.setting->getValue().value<QKeySequence>();
			if (key.isEmpty() || part.setting->isDefault())
				continue;
			const bool clash = std::any_of(m->commands.begin(), m->commands.end(), [&key, &part](const std::map<QString, Impl::Shortcut>::value_type& command) {
				return (command.second.modes & part.modes) != 0 && command.second.setting->getValue().value<QKeySequence>() == key;
			});
			if (clash)
				part.setting->resetToDefault();	// announced by its watch
		}
	}

	void AppSettingsStore::emitAll()
	{
		for (const auto& [id, entry] : m->commands)
			emit shortcutChanged(id, entry.setting->getValue().value<QKeySequence>());
		for (const auto& [id, entry] : m->partShortcuts)
			emit partShortcutChanged(id, entry.setting->getValue().value<QKeySequence>());
		emit undoLimitChanged(undoLimit());
		emit autosaveMinutesChanged(autosaveMinutes());
		emit themeChanged(theme());
		applyWireStyles();
		emit libraryFoldersChanged(libraryFolders());
		AppFolders::setUserDataChoice(dataFolder());
		emit dataFolderChanged(dataFolder());
		emit updateCheckChanged(updateCheckEnabled());
		emit updateRepositoryChanged(updateRepository());
	}

	bool AppSettingsStore::save()
	{
		return m->settings.save();
	}

	std::vector<AS::SettingsGroup*> AppSettingsStore::dialogGroups() const
	{
		return { &m->general, &m->appearance, &m->wireStyles, &m->language, &m->navigation, &m->shortcuts, &m->parts, &m->libraries, &m->scripts, &m->updates };
	}

	bool AppSettingsStore::isColourText(const QString& text)
	{
		static const QRegularExpression colour(QStringLiteral("^#[0-9a-fA-F]{6}$"));
		return colour.match(text.trimmed()).hasMatch();
	}

	WireStyles AppSettingsStore::wireStyles() const
	{
		WireStyles styles = defaultWireStyles();
		for (const WireStyleSettings* setting : m->wireStyleSettings())
		{
			WireStyle& style = styles.of(setting->type);
			const QString colour = setting->colour.getValue().toString().trimmed();
			style.colour = isColourText(colour) ? QColor(colour) : QColor();
			bool number = false;
			const double width = setting->width.getValue().toDouble(&number);
			if (number)
				style.width = std::clamp(width, WireStyle::kMinWidth, WireStyle::kMaxWidth);
			if (const std::optional<WirePattern> pattern = wirePatternFromName(selectionOf(setting->pattern).getSelectedValue()))
				style.pattern = *pattern;
		}
		return styles;
	}

	void AppSettingsStore::setWireStyles(const WireStyles& styles)
	{
		if (styles == wireStyles())
			return;
		m_busy = true;	// one announcement for all of them
		for (WireStyleSettings* setting : m->wireStyleSettings())
		{
			const WireStyle& style = styles.of(setting->type);
			setting->colour.setValue(style.colour.isValid() ? style.colour.name(QColor::HexRgb) : QString());
			setting->width.setValue(std::clamp(style.width, WireStyle::kMinWidth, WireStyle::kMaxWidth));
			AS::Selection choice = selectionOf(setting->pattern);
			const qsizetype index = choice.getValues().indexOf(wirePatternName(style.pattern));
			if (index >= 0)
				choice.select(size_t(index));
			setting->pattern.setValue(QVariant::fromValue(choice));
		}
		m_busy = false;
		applyWireStyles();
		save();
	}

	bool AppSettingsStore::isWireColourSetting(const QObject* setting, QString* type) const
	{
		for (const WireStyleSettings* style : m->wireStyleSettings())
			if (setting == &style->colour)
			{
				if (type)
					*type = style->type;
				return true;
			}
		return false;
	}

	void AppSettingsStore::applyWireStyles()
	{
		::CircuitSimulator::setWireStyles(wireStyles());
		emit wireStylesChanged();
	}

	int AppSettingsStore::undoLimit() const
	{
		return qBound(0, m->undoLimit.getValue().toInt(), kMaxUndoLimit);
	}

	int AppSettingsStore::autosaveMinutes() const
	{
		return qBound(0, m->autosave.getValue().toInt(), kMaxAutosaveMinutes);
	}

	QString AppSettingsStore::dataFolder() const
	{
		return m->dataFolder.getValue().toString().trimmed();
	}

	void AppSettingsStore::setDataFolder(const QString& folder)
	{
		if (folder.trimmed() == dataFolder())
			return;
		m->dataFolder.setValue(folder.trimmed());	// emits dataFolderChanged
		save();
	}

	bool AppSettingsStore::isDataFolderSetting(const QObject* setting) const
	{
		return setting == &m->dataFolder;
	}

	QString AppSettingsStore::theme() const
	{
		return selectionOf(m->theme).getSelectedValue();
	}

	void AppSettingsStore::setTheme(const QString& theme)
	{
		AS::Selection choice = selectionOf(m->theme);
		const qsizetype index = choice.getValues().indexOf(theme);
		if (index < 0 || size_t(index) == choice.getSelectedIndex())
			return;
		choice.select(size_t(index));
		m->theme.setValue(QVariant::fromValue(choice));	// emits themeChanged
		save();
	}

	int AppSettingsStore::uiScalePercent() const
	{
		return selectionOf(m->uiScale).getSelectedValue().toInt();
	}

	QString AppSettingsStore::language() const
	{
		return selectionOf(m->languageChoice).getSelectedValue();
	}

	QStringList AppSettingsStore::libraryFolders() const
	{
		QStringList folders;
		for (const QVariant& folder : m->libraryFolders.getData())
			if (!folder.toString().trimmed().isEmpty())
				folders.append(folder.toString().trimmed());
		return folders;
	}

	void AppSettingsStore::setLibraryFolders(const QStringList& folders)
	{
		if (folders == libraryFolders())
			return;
		std::vector<QVariant> data;
		for (const QString& folder : folders)
			data.push_back(folder);
		m->libraryFolders.setData(data);	// emits libraryFoldersChanged
		save();
	}

	void AppSettingsStore::addCommands(const std::vector<Command>& commands)
	{
		bool added = false;
		for (const Command& command : commands)
		{
			if (m->commands.count(command.id))
				continue;
			Impl::Shortcut entry;
			entry.label = tr("%1 (%2)").arg(command.title, command.id);
			entry.setting = std::make_unique<AS::Setting>(entry.label, QVariant::fromValue(command.defaultShortcut));
			entry.setting->setKey(command.id);
			entry.modes = (command.modes & kBothModes) != 0 ? (command.modes & kBothModes) : kBothModes;
			const QString id = command.id;
			AS::Setting* setting = entry.setting.get();
			watch(setting, [this, id, setting]() { emit shortcutChanged(id, setting->getValue().value<QKeySequence>()); });
			m->shortcuts.add(*setting);
			m->commands.emplace(id, std::move(entry));
			added = true;
		}
		if (added && QFileInfo::exists(m->settings.getFilePath()))
		{
			m->settings.load();	// the saved values of the new ones; the others equal the file
			resetClashingPartKeys();
		}
	}

	bool AppSettingsStore::hasCommand(const QString& id) const
	{
		return m->commands.count(id) != 0;
	}

	QKeySequence AppSettingsStore::shortcut(const QString& id) const
	{
		const auto found = m->commands.find(id);
		return found == m->commands.end() ? QKeySequence() : found->second.setting->getValue().value<QKeySequence>();
	}

	bool AppSettingsStore::setShortcut(const QString& id, const QKeySequence& sequence, QString* clash)
	{
		const auto found = m->commands.find(id);
		if (found == m->commands.end())
			return false;
		AS::Setting& setting = *found->second.setting;
		const QVariant old = setting.getValue();
		{
			const QSignalBlocker blocker(&setting);
			setting.setValue(QVariant::fromValue(sequence));
		}
		const QString problem = findClash();
		if (!problem.isEmpty())
		{
			const QSignalBlocker blocker(&setting);
			setting.setValue(old);
			if (clash)
				*clash = problem;
			return false;
		}
		save();
		emit shortcutChanged(id, sequence);
		return true;
	}

	void AppSettingsStore::resetShortcut(const QString& id)
	{
		const auto found = m->commands.find(id);
		if (found == m->commands.end() || found->second.setting->isDefault())
			return;
		found->second.setting->resetToDefault();	// emits shortcutChanged
		save();
	}

	void AppSettingsStore::resetAllShortcuts()
	{
		m->navigation.resetToDefault();
		m->shortcuts.resetToDefault();
		m->parts.resetToDefault();
		save();
	}

	void AppSettingsStore::addParts(const std::vector<Part>& parts)
	{
		bool added = false;
		for (const Part& part : parts)
		{
			if (m->partShortcuts.count(part.id))
				continue;
			Impl::Shortcut entry;
			entry.label = part.name;
			entry.setting = std::make_unique<AS::Setting>(entry.label, QVariant::fromValue(part.defaultShortcut));
			entry.setting->setKey(part.id.toString(QUuid::WithoutBraces));
			entry.modes = CommandFlag::EditMode;
			const QUuid id = part.id;
			AS::Setting* setting = entry.setting.get();
			watch(setting, [this, id, setting]() { emit partShortcutChanged(id, setting->getValue().value<QKeySequence>()); });
			m->parts.add(*setting);
			m->partShortcuts.emplace(id, std::move(entry));
			added = true;
		}
		if (added && QFileInfo::exists(m->settings.getFilePath()))
		{
			m->settings.load();
			resetClashingPartKeys();
		}
	}

	QKeySequence AppSettingsStore::partShortcut(const QUuid& id) const
	{
		const auto found = m->partShortcuts.find(id);
		return found == m->partShortcuts.end() ? QKeySequence() : found->second.setting->getValue().value<QKeySequence>();
	}

	bool AppSettingsStore::setPartShortcut(const QUuid& id, const QKeySequence& sequence, QString* clash)
	{
		const auto found = m->partShortcuts.find(id);
		if (found == m->partShortcuts.end())
			return false;
		AS::Setting& setting = *found->second.setting;
		const QVariant old = setting.getValue();
		{
			const QSignalBlocker blocker(&setting);
			setting.setValue(QVariant::fromValue(sequence));
		}
		const QString problem = findClash();
		if (!problem.isEmpty())
		{
			const QSignalBlocker blocker(&setting);
			setting.setValue(old);
			if (clash)
				*clash = problem;
			return false;
		}
		save();
		emit partShortcutChanged(id, sequence);
		return true;
	}

	const QStringList& AppSettingsStore::navigationCommands()
	{
		static const QStringList ids = []() {
			QStringList list;
			for (const NavigationDefault& entry : navigationDefaults())
				list.append(QString::fromLatin1(entry.id));
			return list;
		}();
		return ids;
	}

	QList<QKeySequence> AppSettingsStore::shortcuts(const QString& id) const
	{
		QList<QKeySequence> list;
		const QKeySequence key = shortcut(id);
		if (!key.isEmpty())
			list.append(key);
		const auto found = m->navigationEntries.find(id);
		if (found != m->navigationEntries.end())
		{
			const QKeySequence second = found->second.secondKey.setting->getValue().value<QKeySequence>();
			if (!second.isEmpty() && second != key)
				list.append(second);
		}
		return list;
	}

	Qt::MouseButton AppSettingsStore::mouseButton(const QString& id) const
	{
		const auto found = m->navigationEntries.find(id);
		return found == m->navigationEntries.end() ? Qt::NoButton : parseMouseButton(found->second.mouse->getValue().toString());
	}

	QString AppSettingsStore::commandForMouseButton(Qt::MouseButton button) const
	{
		if (button == Qt::NoButton)
			return QString();
		for (const QString& id : navigationCommands())
			if (mouseButton(id) == button)
				return id;
		return QString();
	}

	QString AppSettingsStore::mouseButtonCommand(const QObject* setting) const
	{
		for (const auto& [id, entry] : m->navigationEntries)
			if (setting && setting == entry.mouse.get())
				return id;
		return QString();
	}

	QString AppSettingsStore::mouseButtonName(Qt::MouseButton button)
	{
		if (button == Qt::BackButton)
			return tr("Back button");
		if (button == Qt::ForwardButton)
			return tr("Forward button");
		for (int n = 3; n <= kExtraButtons; ++n)
			if (button == extraButton(n))
				return tr("Extra button %1").arg(n);
		return QString();
	}

	bool AppSettingsStore::isReservedShortcut(const QKeySequence& sequence)
	{
		if (sequence.count() != 1)
			return false;
		const Qt::KeyboardModifiers modifiers = sequence[0].keyboardModifiers() & ~Qt::KeypadModifier;
		const Qt::Key key = sequence[0].key();
		if (key == Qt::Key_Return || key == Qt::Key_Enter)
			return (modifiers & ~(Qt::ShiftModifier | Qt::ControlModifier)) == Qt::NoModifier;	// a click, Shift- or Ctrl-click
		if (modifiers != Qt::NoModifier && modifiers != Qt::ShiftModifier)
			return false;
		switch (key)
		{
		case Qt::Key_Left:
		case Qt::Key_Right:
		case Qt::Key_Up:
		case Qt::Key_Down:
		case Qt::Key_Escape:
		case Qt::Key_Tab:
		case Qt::Key_Backtab:
			return true;
		default:
			return false;
		}
	}

	QString AppSettingsStore::findClash() const
	{
		struct Entry
		{
			QKeySequence sequence;
			unsigned modes;
			QString label;
		};
		std::vector<Entry> entries;
		for (const std::map<QString, Impl::Shortcut>::value_type& command : m->commands)
			entries.push_back({ command.second.setting->getValue().value<QKeySequence>(), command.second.modes, command.second.label });
		for (const std::map<QUuid, Impl::Shortcut>::value_type& part : m->partShortcuts)
			entries.push_back({ part.second.setting->getValue().value<QKeySequence>(), part.second.modes, part.second.label });
		for (const std::map<QString, Impl::Navigation>::value_type& navigation : m->navigationEntries)
			entries.push_back({ navigation.second.secondKey.setting->getValue().value<QKeySequence>(), navigation.second.secondKey.modes,
								navigation.second.secondKey.label });
		for (const Entry& entry : entries)
			if (isReservedShortcut(entry.sequence))
				return tr("The shortcut %1 is reserved for keyboard navigation: %2.").arg(sequenceText(entry.sequence), entry.label);
		for (size_t i = 0; i < entries.size(); ++i)
		{
			if (entries[i].sequence.isEmpty())
				continue;
			for (size_t j = i + 1; j < entries.size(); ++j)
				if (entries[j].sequence == entries[i].sequence && (entries[i].modes & entries[j].modes) != 0)
					return tr("The shortcut %1 is used twice: %2 and %3.").arg(sequenceText(entries[i].sequence), entries[i].label, entries[j].label);
		}
		const QStringList& navigation = navigationCommands();
		for (qsizetype i = 0; i < navigation.size(); ++i)
		{
			const Qt::MouseButton button = mouseButton(navigation[i]);
			if (button == Qt::NoButton)
				continue;
			for (qsizetype j = i + 1; j < navigation.size(); ++j)
				if (mouseButton(navigation[j]) == button)
					return tr("The mouse button %1 is used twice: %2 and %3.")
						.arg(mouseButtonName(button), m->navigationEntries.at(navigation[i]).mouseLabel, m->navigationEntries.at(navigation[j]).mouseLabel);
		}
		return QString();
	}

	QByteArray AppSettingsStore::windowGeometry() const
	{
		return QByteArray::fromBase64(m->geometry.getValue().toString().toLatin1());
	}

	QByteArray AppSettingsStore::windowState() const
	{
		return QByteArray::fromBase64(m->state.getValue().toString().toLatin1());
	}

	void AppSettingsStore::setWindowLayout(const QByteArray& geometry, const QByteArray& state)
	{
		m->geometry.setValue(QString::fromLatin1(geometry.toBase64()));
		m->state.setValue(QString::fromLatin1(state.toBase64()));
		save();
	}

	QStringList AppSettingsStore::componentBrowserCollapsed() const
	{
		return m->browserCollapsed.getValue().toString().split(QLatin1Char(';'), Qt::SkipEmptyParts);
	}

	void AppSettingsStore::setComponentBrowserCollapsed(const QStringList& sections)
	{
		m->browserCollapsed.setValue(sections.join(QLatin1Char(';')));
		save();
	}

	bool AppSettingsStore::updateCheckEnabled() const
	{
		return m->updateCheck.getValue().toBool();
	}

	void AppSettingsStore::setUpdateCheckEnabled(bool enabled)
	{
		if (enabled == updateCheckEnabled())
			return;
		m->updateCheck.setValue(enabled);	// emits updateCheckChanged
		save();
	}

	QString AppSettingsStore::updateRepository() const
	{
		const QString repository = UpdateCheck::normalizeRepository(m->updateRepository.getValue().toString());
		return repository.isEmpty() ? UpdateCheck::defaultRepository() : repository;
	}

	void AppSettingsStore::setUpdateRepository(const QString& repository)
	{
		if (repository.trimmed() == m->updateRepository.getValue().toString().trimmed())
			return;
		m->updateRepository.setValue(repository.trimmed());	// emits updateRepositoryChanged
		save();
	}

	QDateTime AppSettingsStore::updateLastCheck() const
	{
		return QDateTime::fromString(m->updateLastCheck.getValue().toString(), Qt::ISODate);
	}

	void AppSettingsStore::setUpdateLastCheck(const QDateTime& when)
	{
		const QString text = when.isValid() ? when.toUTC().toString(Qt::ISODate) : QString();
		if (text == m->updateLastCheck.getValue().toString())
			return;
		m->updateLastCheck.setValue(text);
		save();
	}

	QString AppSettingsStore::updateReopenProject() const
	{
		return m->updateReopenProject.getValue().toString();
	}

	bool AppSettingsStore::setUpdateReopenProject(const QString& file)
	{
		if (file == m->updateReopenProject.getValue().toString())
			return true;
		m->updateReopenProject.setValue(file);
		return save();
	}

	bool AppSettingsStore::isUpdateCheckSetting(const QObject* setting) const
	{
		return setting == &m->updateCheck;
	}

	bool AppSettingsStore::isUpdateRepositorySetting(const QObject* setting) const
	{
		return setting == &m->updateRepository;
	}

	QString AppSettingsStore::scriptsGroupName()
	{
		return tr("Scripts");
	}

	QJsonObject AppSettingsStore::scriptSettings() const
	{
		return QJsonDocument::fromJson(m->scriptUserSettings.getValue().toString().toUtf8()).object();
	}

	void AppSettingsStore::setScriptSettings(const QJsonObject& settings)
	{
		const QString text = settings.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Compact));
		if (text == m->scriptUserSettings.getValue().toString())
			return;
		m->scriptUserSettings.setValue(text);
		save();
	}

	QStringList AppSettingsStore::recentFiles()
	{
		if (QFileInfo::exists(m->recent.getFilePath()))
			m->recent.load();
		QStringList list;
		for (const QVariant& file : m->recentList.getData())
			if (!file.toString().isEmpty())
				list.append(file.toString());
		return list;
	}

	void AppSettingsStore::setRecentFiles(const QStringList& files)
	{
		std::vector<QVariant> data;
		for (const QString& file : files)
			data.push_back(file);
		m->recentList.setData(data);
		m->recent.save();
	}

	AppSettingsStore::OpenTabs AppSettingsStore::openTabs(const QUuid& project) const
	{
		OpenTabs open;
		const QJsonObject entry = readJsonFile(QDir(m_directory).filePath(QLatin1String(kViewStateFile)))
									  .value(project.toString(QUuid::WithoutBraces)).toObject();
		for (const QJsonValue& tab : entry.value(QStringLiteral("tabs")).toArray())
		{
			const QJsonObject fields = tab.toObject();
			const QUuid block = QUuid::fromString(fields.value(QStringLiteral("block")).toString());
			const double sheet = fields.value(QStringLiteral("sheet")).toDouble(-1);
			if (!block.isNull() && sheet >= 0)
				open.tabs.emplace_back(block, std::uint32_t(sheet));
		}
		open.current = std::clamp(entry.value(QStringLiteral("current")).toInt(), 0, std::max(0, int(open.tabs.size()) - 1));
		return open;
	}

	bool AppSettingsStore::setOpenTabs(const QUuid& project, const OpenTabs& tabs)
	{
		if (project.isNull())
			return false;
		const QString path = QDir(m_directory).filePath(QLatin1String(kViewStateFile));
		QJsonObject all = readJsonFile(path);
		QJsonArray list;
		for (const auto& [block, sheet] : tabs.tabs)
			list.append(QJsonObject{ { QStringLiteral("block"), block.toString(QUuid::WithoutBraces) }, { QStringLiteral("sheet"), double(sheet) } });
		all.insert(project.toString(QUuid::WithoutBraces), QJsonObject{ { QStringLiteral("tabs"), list }, { QStringLiteral("current"), tabs.current } });
		QDir().mkpath(m_directory);
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
			return false;
		return file.write(QJsonDocument(all).toJson()) >= 0;
	}
}

// @file TST_changelogDialog.h
// @brief The "What's new" dialog (T-239): built from the fixtures update/releases.json and changelog-0.7.x.json
// through a fake fetcher (no network): installed 0.6.0, newest 0.7.1 gives four sections (0.7.1, 0.7.0 from
// changelog.json; 0.6.2 with an invalid asset and 0.6.1 without one show their release notes), topic groups in file
// order, the filter chips with their counts (All 20, one chip per topic present), the chips as on/off toggles (all on
// at first, one or two off, the All chip; T-240), the search together with an off chip, the
// collapsed group ("+2 more · show all"), the version list (a click scrolls to the version, the installed one is
// disabled). The update button's context menu: What's new, Download and install, Open the release page, disabled
// before an update is known; the dialog's install button takes the update (portable: the release page); offline the
// dialog shows its quiet "could not be loaded" line and no message box. T-242: while loading a centred page with the
// busy bar replaces the list; the dialog opens at its final size (980 x 680 at most) and loading does not change it;
// narrower, the chips wrap inside the window. Review aid: with CS_UPDATE_SCREENSHOTS the
// dialog is written there (as shown, light, dark, scrolled, two chips off).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_fileWorkflow.h"
#include "tests/TST_updateNotice.h"
#include <QAbstractButton>
#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QToolButton>
#include <QDir>
#include <QFile>
#include <QScrollArea>
#include <QScreen>
#include <QScrollBar>
#include <memory>

namespace ChangelogDialogTestHelpers
{
	using namespace CircuitSimulator;

	inline QByteArray fixture(const QString& name)
	{
		QFile file(QStringLiteral(CS_FIXTURES_DIR "/update/") + name);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	inline QString assetUrl(const QString& tag)
	{
		return QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/download/%1/changelog.json").arg(tag);
	}

	// The release list and the changelogs; 0.6.2's asset is no JSON.
	inline void answer(UpdateNoticeTestHelpers::FakeFetcher& fake)
	{
		fake.answers[UpdateChangelog::releasesUrl(UpdateCheck::defaultRepository()).toString()] = fixture(QStringLiteral("releases.json"));
		fake.answers[assetUrl(QStringLiteral("v0.7.1"))] = fixture(QStringLiteral("changelog-0.7.1.json"));
		fake.answers[assetUrl(QStringLiteral("v0.7.0"))] = fixture(QStringLiteral("changelog-0.7.0.json"));
		fake.answers[assetUrl(QStringLiteral("v0.6.2"))] = "<html>Not Found</html>";
	}

	// The releases between 0.6.0 and 0.7.1 as the loader gives them.
	inline std::vector<ReleaseChanges> releases()
	{
		UpdateNoticeTestHelpers::FakeFetcher fake;
		answer(fake);
		UpdateChangelogLoader loader;
		loader.load(&fake, UpdateCheck::defaultRepository(), QStringLiteral("0.6.0"), QStringLiteral("0.7.1"));
		return loader.releases();
	}

	inline QAction* action(QMenu& menu, const char* name)
	{
		for (QAction* entry : menu.actions())
			if (entry->objectName() == QLatin1String(name))
				return entry;
		return nullptr;
	}

	inline void shot(QWidget* widget, const QString& name)
	{
		const QString folder = qEnvironmentVariable("CS_UPDATE_SCREENSHOTS");
		if (folder.isEmpty() || !widget)
			return;
		QDir().mkpath(folder);
		QCoreApplication::processEvents();
		widget->grab().save(QDir(folder).filePath(name));
	}
}

class TST_changelogDialog : public UnitTest::Test
{
	TEST_CLASS(TST_changelogDialog)
public:
	TST_changelogDialog()
		: Test("TST_changelogDialog")
	{
		ADD_TEST(TST_changelogDialog::loadingPageAndSize);
		ADD_TEST(TST_changelogDialog::sectionsGroupsAndChips);
		ADD_TEST(TST_changelogDialog::filterSearchAndCollapse);
		ADD_TEST(TST_changelogDialog::navigationScrolls);
		ADD_TEST(TST_changelogDialog::contextMenuAndInstall);
		ADD_TEST(TST_changelogDialog::offlineIsQuiet);
	}

private:
	TEST_FUNCTION(loadingPageAndSize)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ChangelogDialogTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		ChangelogDialog dialog(QStringLiteral("0.6.0"), QStringLiteral("0.7.1"));
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(dialog));
		QWidget* loading = dialog.findChild<QWidget*>(QStringLiteral("changelog.loadingPage"));
		QWidget* list = dialog.findChild<QWidget*>(QStringLiteral("changelog.listPage"));
		QWidget* bar = dialog.findChild<QWidget*>(QStringLiteral("changelog.loadingBar"));
		QLabel* status = dialog.findChild<QLabel*>(QStringLiteral("changelog.status"));
		TEST_ASSERT(loading && list && bar && status);
		if (!loading || !list || !bar || !status)
			return;
		// Loading: the centred page with the busy bar, no chips or list.
		TEST_ASSERT(loading->isVisible() && bar->isVisible() && status->isVisible());
		TEST_ASSERT(!list->isVisible());
		TEST_COMPARE(status->text(), QStringLiteral("Loading changes..."));
		// The final size from the start: 980 x 680, at most 85 % of the screen.
		const QSize opened = dialog.size();
		TEST_ASSERT(opened.width() <= 980 && opened.height() <= 680);
		if (const QScreen* screen = dialog.screen())
		{
			const QSize available = screen->availableGeometry().size();
			if (available.width() * 0.85 >= 980 && available.height() * 0.85 >= 680)
				TEST_COMPARE(opened, QSize(980, 680));
		}

		// Loaded: the list, the same size.
		dialog.setReleases(releases());
		QCoreApplication::processEvents();
		TEST_ASSERT(list->isVisible() && !loading->isVisible());
		TEST_ASSERT(status->isHidden());
		TEST_COMPARE(dialog.size(), opened);
		TEST_COMPARE(dialog.chipKeys().size(), qsizetype(9));

		// Narrower by hand: the chips wrap inside the window.
		dialog.resize(760, opened.height());
		QCoreApplication::processEvents();
		TEST_COMPARE(dialog.width(), 760);
		QWidget* chips = dialog.findChild<QWidget*>(QStringLiteral("changelog.chips"));
		TEST_ASSERT(chips != nullptr);
		if (chips)
			for (const QString& key : dialog.chipKeys())
			{
				QWidget* chip = dialog.findChild<QWidget*>(QStringLiteral("changelog.chip.") + key);
				TEST_ASSERT_M(chip && chip->isVisible() && chip->geometry().right() < chips->width(), key.toStdString());
			}
		dialog.resize(opened);
		QCoreApplication::processEvents();

		// Loading again, then failed: the centred page, the size stays.
		dialog.showLoading();
		QCoreApplication::processEvents();
		TEST_ASSERT(loading->isVisible() && bar->isVisible());
		dialog.showFailed();
		QCoreApplication::processEvents();
		TEST_ASSERT(loading->isVisible() && !bar->isVisible() && status->isVisible());
		TEST_ASSERT(status->text().startsWith(QStringLiteral("The list of changes could not be loaded")));
		TEST_COMPARE(dialog.size(), opened);
		dialog.close();
	}

	TEST_FUNCTION(sectionsGroupsAndChips)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ChangelogDialogTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		ChangelogDialog dialog(QStringLiteral("0.6.0"), QStringLiteral("0.7.1"));
		dialog.setReleases(releases());
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(dialog));

		TEST_COMPARE(dialog.visibleVersions(), (QStringList{ QStringLiteral("0.7.1"), QStringLiteral("0.7.0"), QStringLiteral("0.6.2"), QStringLiteral("0.6.1") }));
		TEST_COMPARE(dialog.visibleTopics(QStringLiteral("0.7.1")),
					 (QStringList{ QStringLiteral("bugfixes"), QStringLiteral("ui"), QStringLiteral("module:pneumatics") }));
		TEST_COMPARE(dialog.visibleTopics(QStringLiteral("0.7.0")),
					 (QStringList{ QStringLiteral("features"), QStringLiteral("module:logic"), QStringLiteral("module:electrical"),
								   QStringLiteral("files"), QStringLiteral("performance") }));
		TEST_ASSERT(dialog.visibleTopics(QStringLiteral("0.6.1")).isEmpty());
		// Chips: All, New features, User interface, the modules present, Files, other topics, Bug fixes; all on.
		TEST_COMPARE(dialog.chipKeys(), (QStringList{ QStringLiteral("all"), QStringLiteral("features"), QStringLiteral("ui"),
													  QStringLiteral("module:pneumatics"), QStringLiteral("module:logic"),
													  QStringLiteral("module:electrical"), QStringLiteral("files"),
													  QStringLiteral("performance"), QStringLiteral("bugfixes") }));
		for (const QString& key : dialog.chipKeys())
		{
			QAbstractButton* chip = dialog.findChild<QAbstractButton*>(QStringLiteral("changelog.chip.") + key);
			TEST_ASSERT_M(chip && chip->isCheckable() && chip->isChecked(), key.toStdString());
			TEST_ASSERT_M(dialog.isTopicShown(key), key.toStdString());
		}
		TEST_COMPARE(dialog.chipCount(QStringLiteral("all")), 20);
		TEST_COMPARE(dialog.chipCount(QStringLiteral("features")), 5);
		TEST_COMPARE(dialog.chipCount(QStringLiteral("ui")), 2);
		TEST_COMPARE(dialog.chipCount(QStringLiteral("module:pneumatics")), 1);
		TEST_COMPARE(dialog.chipCount(QStringLiteral("module:logic")), 4);
		TEST_COMPARE(dialog.chipCount(QStringLiteral("module:electrical")), 2);
		TEST_COMPARE(dialog.chipCount(QStringLiteral("bugfixes")), 3);
		TEST_COMPARE(dialog.chipCount(QStringLiteral("files")), 2);
		TEST_COMPARE(dialog.chipCount(QStringLiteral("performance")), 1);
		TEST_COMPARE(dialog.chipCount(QStringLiteral("unknown")), -1);
		// 0.7.1: 6; 0.7.0: features and logic collapsed to 3 each, + 2 + 2 + 1.
		TEST_COMPARE(dialog.visibleEntryCount(), 17);
		// Header and the release notes of the releases without a valid changelog.json.
		QLabel* title = dialog.findChild<QLabel*>(QStringLiteral("changelog.title"));
		TEST_ASSERT(title && title->text() == QStringLiteral("4 new versions since yours"));
		QLabel* subtitle = dialog.findChild<QLabel*>(QStringLiteral("changelog.subtitle"));
		TEST_ASSERT(subtitle && subtitle->text().startsWith(QStringLiteral("20 changes")));
		QStringList notes;
		for (QLabel* label : dialog.findChildren<QLabel*>(QStringLiteral("changelog.notes")))
			notes << label->text();
		TEST_COMPARE(notes.size(), qsizetype(2));
		TEST_ASSERT(notes.value(0).startsWith(QStringLiteral("Fixes for 0.6.1:")));
		TEST_ASSERT(notes.value(1).startsWith(QStringLiteral("Release notes of 0.6.1")));
		QLabel* status = dialog.findChild<QLabel*>(QStringLiteral("changelog.status"));
		TEST_ASSERT(status && status->isHidden());
		QPushButton* install = dialog.findChild<QPushButton*>(QStringLiteral("changelog.install"));
		TEST_ASSERT(install && install->text() == QStringLiteral("Download and install 0.7.1"));
		shot(&dialog, QStringLiteral("changelog-dialog.png"));
		dialog.close();
	}

	TEST_FUNCTION(filterSearchAndCollapse)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ChangelogDialogTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		ChangelogDialog dialog(QStringLiteral("0.6.0"), QStringLiteral("0.7.1"));
		dialog.setReleases(releases());
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(dialog));

		const auto chipOf = [&dialog](const QString& key) { return dialog.findChild<QAbstractButton*>(QStringLiteral("changelog.chip.") + key); };
		const auto emptyLineOf = [&dialog](const QString& version) {
			QWidget* section = dialog.findChild<QWidget*>(QStringLiteral("changelog.section.") + version);
			return section ? section->findChild<QLabel*>(QStringLiteral("changelog.empty")) : nullptr;
		};
		const QStringList versions{ QStringLiteral("0.7.1"), QStringLiteral("0.7.0"), QStringLiteral("0.6.2"), QStringLiteral("0.6.1") };
		QAbstractButton* all = chipOf(QStringLiteral("all"));
		QAbstractButton* chip = chipOf(QStringLiteral("features"));
		QAbstractButton* ui = chipOf(QStringLiteral("ui"));
		QAbstractButton* fixes = chipOf(QStringLiteral("bugfixes"));
		QAbstractButton* pneumatics = chipOf(QStringLiteral("module:pneumatics"));
		TEST_ASSERT(all && chip && ui && fixes && pneumatics);
		if (!all || !chip || !ui || !fixes || !pneumatics)
			return;
		TEST_ASSERT(all->isChecked() && dialog.isTopicShown(QStringLiteral("all")));
		TEST_COMPARE(dialog.visibleEntryCount(), 17);

		// One chip off hides its topic (All is no longer checked); on again shows it.
		TEST_ASSERT(UnitTest::Gui::click(chip));
		TEST_ASSERT(!chip->isChecked());
		TEST_ASSERT(!dialog.isTopicShown(QStringLiteral("features")));
		TEST_ASSERT(!all->isChecked() && !dialog.isTopicShown(QStringLiteral("all")));
		TEST_COMPARE(dialog.visibleTopics(QStringLiteral("0.7.0")),
					 (QStringList{ QStringLiteral("module:logic"), QStringLiteral("module:electrical"), QStringLiteral("files"), QStringLiteral("performance") }));
		TEST_COMPARE(dialog.visibleEntryCount(), 14);
		TEST_COMPARE(dialog.visibleVersions(), versions);
		TEST_ASSERT(UnitTest::Gui::click(chip));
		TEST_ASSERT(chip->isChecked() && all->isChecked());
		TEST_COMPARE(dialog.visibleEntryCount(), 17);

		// The New features group is collapsed to 3; "show all" opens it.
		QWidget* group = dialog.findChild<QWidget*>(QStringLiteral("changelog.group.0.7.0.features"));
		QPushButton* more = group ? group->findChild<QPushButton*>(QStringLiteral("changelog.more")) : nullptr;
		TEST_ASSERT(more && !more->isHidden());
		if (!more)
			return;
		TEST_COMPARE(more->text(), QStringLiteral("+2 more · show all"));
		TEST_ASSERT(UnitTest::Gui::click(more));
		TEST_COMPARE(dialog.visibleEntryCount(), 19);
		TEST_ASSERT(more->isHidden());

		// Two chips off at once: 0.7.1 keeps only Pneumatics.
		TEST_ASSERT(UnitTest::Gui::click(ui));
		TEST_ASSERT(UnitTest::Gui::click(fixes));
		TEST_ASSERT(!ui->isChecked() && !fixes->isChecked() && chip->isChecked());
		TEST_COMPARE(dialog.visibleTopics(QStringLiteral("0.7.1")), QStringList{ QStringLiteral("module:pneumatics") });
		TEST_COMPARE(dialog.visibleEntryCount(), 14);
		shot(&dialog, QStringLiteral("changelog-dialog-two-off.png"));
		// The third: 0.7.1 shows nothing but stays in the list with its muted line.
		TEST_ASSERT(UnitTest::Gui::click(pneumatics));
		TEST_ASSERT(dialog.visibleTopics(QStringLiteral("0.7.1")).isEmpty());
		TEST_COMPARE(dialog.visibleVersions(), versions);
		QLabel* empty = emptyLineOf(QStringLiteral("0.7.1"));
		TEST_ASSERT(empty && !empty->isHidden());
		TEST_ASSERT(empty && empty->text() == QStringLiteral("No changes shown for this version"));
		QLabel* emptyOld = emptyLineOf(QStringLiteral("0.7.0"));
		TEST_ASSERT(emptyOld && emptyOld->isHidden());
		TEST_COMPARE(dialog.visibleEntryCount(), 13);

		// All: turns every chip on; when all are on, every chip off (the release notes stay, they have no topic).
		TEST_ASSERT(UnitTest::Gui::click(all));
		TEST_ASSERT(all->isChecked() && ui->isChecked() && fixes->isChecked() && pneumatics->isChecked());
		TEST_COMPARE(dialog.visibleEntryCount(), 19);
		TEST_ASSERT(empty && empty->isHidden());
		TEST_ASSERT(UnitTest::Gui::click(all));
		for (const QString& key : dialog.chipKeys())
			TEST_ASSERT_M(!chipOf(key)->isChecked() && !dialog.isTopicShown(key), key.toStdString());
		TEST_COMPARE(dialog.visibleEntryCount(), 0);
		TEST_COMPARE(dialog.visibleVersions(), versions);
		TEST_ASSERT(empty && !empty->isHidden() && emptyOld && !emptyOld->isHidden());
		QLabel* none = dialog.findChild<QLabel*>(QStringLiteral("changelog.noMatch"));
		TEST_ASSERT(none && none->isHidden());
		TEST_ASSERT(UnitTest::Gui::click(chip));	// one chip on again
		TEST_COMPARE(dialog.visibleEntryCount(), 5);
		TEST_ASSERT(!all->isChecked());
		TEST_ASSERT(UnitTest::Gui::click(all));
		TEST_ASSERT(all->isChecked());
		TEST_COMPARE(dialog.visibleEntryCount(), 19);
		// Through the API; unknown keys are ignored.
		dialog.setTopicShown(QStringLiteral("module:electrical"), false);
		TEST_ASSERT(!chipOf(QStringLiteral("module:electrical"))->isChecked());
		TEST_COMPARE(dialog.visibleEntryCount(), 17);
		dialog.setTopicShown(QStringLiteral("unknown"), false);
		TEST_ASSERT(!dialog.isTopicShown(QStringLiteral("unknown")));
		dialog.setTopicShown(QStringLiteral("all"), true);
		TEST_ASSERT(dialog.isTopicShown(QStringLiteral("all")));

		// Search (in the UI language): every match is shown, collapsed or not.
		QLineEdit* search = dialog.findChild<QLineEdit*>(QStringLiteral("changelog.search"));
		TEST_ASSERT(search != nullptr);
		if (!search)
			return;
		const QString word = uiLanguage() == QLatin1String("de") ? QStringLiteral("Oszilloskop") : QStringLiteral("Scope");
		TEST_ASSERT(UnitTest::Gui::clearAndType(search, word));
		TEST_COMPARE(dialog.visibleEntryCount(), 5);	// 0.7.1: 1, 0.7.0: 4 New features
		TEST_ASSERT(dialog.visibleVersions().contains(QStringLiteral("0.7.1")) && dialog.visibleVersions().contains(QStringLiteral("0.7.0")));
		TEST_ASSERT(!dialog.visibleVersions().contains(QStringLiteral("0.6.1")));
		TEST_COMPARE(dialog.visibleTopics(QStringLiteral("0.7.0")), QStringList{ QStringLiteral("features") });
		// The search together with an off chip: 0.7.0 has no other match and leaves the list.
		TEST_ASSERT(UnitTest::Gui::click(chip));
		TEST_COMPARE(dialog.visibleEntryCount(), 1);
		TEST_COMPARE(dialog.visibleVersions(), QStringList{ QStringLiteral("0.7.1") });
		TEST_ASSERT(none && none->isHidden());
		TEST_ASSERT(UnitTest::Gui::click(chip));
		TEST_COMPARE(dialog.visibleEntryCount(), 5);
		// Details are searched too.
		dialog.setSearchText(uiLanguage() == QLatin1String("de") ? QStringLiteral("separaten Gatter") : QStringLiteral("separate 3- and 4-input"));
		TEST_COMPARE(dialog.visibleEntryCount(), 1);
		// The release notes are searched in their own text.
		dialog.setSearchText(QStringLiteral("no changelog.json"));
		TEST_COMPARE(dialog.visibleVersions(), QStringList{ QStringLiteral("0.6.1") });
		TEST_COMPARE(dialog.visibleEntryCount(), 0);
		// Nothing matches: the quiet line.
		dialog.setSearchText(QStringLiteral("zzzz-nothing"));
		TEST_ASSERT(dialog.visibleVersions().isEmpty());
		TEST_ASSERT(none && !none->isHidden());
		dialog.setSearchText(QString());
		TEST_ASSERT(none && none->isHidden());
		TEST_COMPARE(dialog.visibleEntryCount(), 19);	// the features group stays open
		dialog.close();
	}

	TEST_FUNCTION(navigationScrolls)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ChangelogDialogTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		ChangelogDialog dialog(QStringLiteral("0.6.0"), QStringLiteral("0.7.1"));
		dialog.setReleases(releases());
		dialog.resize(760, 520);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(dialog));
		QScrollArea* list = dialog.findChild<QScrollArea*>(QStringLiteral("changelog.list"));
		TEST_ASSERT(list != nullptr);
		if (!list)
			return;
		TEST_ASSERT(UnitTest::Gui::waitFor([list]() { return list->verticalScrollBar()->maximum() > 0; }, 3000));
		TEST_COMPARE(dialog.currentVersion(), QStringLiteral("0.7.1"));
		QAbstractButton* installed = dialog.findChild<QAbstractButton*>(QStringLiteral("changelog.nav.0.6.0"));
		TEST_ASSERT(installed && !installed->isEnabled());
		QAbstractButton* item = dialog.findChild<QAbstractButton*>(QStringLiteral("changelog.nav.0.7.0"));
		TEST_ASSERT(item != nullptr);
		if (!item)
			return;
		TEST_ASSERT(UnitTest::Gui::click(item));
		TEST_ASSERT(list->verticalScrollBar()->value() > 0);
		TEST_COMPARE(dialog.currentVersion(), QStringLiteral("0.7.0"));
		QWidget* pinned = dialog.findChild<QWidget*>(QStringLiteral("changelog.pinnedHeader"));
		TEST_ASSERT(pinned && pinned->isVisible());	// the version's header stays at the top
		shot(&dialog, QStringLiteral("changelog-dialog-scrolled.png"));
		dialog.scrollToVersion(QStringLiteral("0.7.1"));
		TEST_COMPARE(list->verticalScrollBar()->value(), 0);
		TEST_COMPARE(dialog.currentVersion(), QStringLiteral("0.7.1"));
		TEST_ASSERT(pinned && !pinned->isVisible());
		dialog.close();
	}

	TEST_FUNCTION(contextMenuAndInstall)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ChangelogDialogTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		UpdateNoticeTestHelpers::FakeFetcher* fake = UpdateNoticeTestHelpers::useFake(window);
		answer(*fake);
		fake->answers[UpdateNoticeTestHelpers::apiUrl()] = QByteArray(UpdateNoticeTestHelpers::fixture()).replace("v0.6.0", "v0.7.1").replace("0.6.0", "0.7.1");
		UpdateNotice& updates = window.updates();
		updates.checker().setCurrentVersion(QStringLiteral("0.6.0"));
		QStringList opened;
		updates.setUrlOpener([&opened](const QUrl& url) {
			opened << url.toString();
			return true;
		});
		QToolButton* button = UpdateNoticeTestHelpers::updateButton(window);
		TEST_ASSERT(button && button->contextMenuPolicy() == Qt::CustomContextMenu);

		// No update known: every entry disabled, no dialog.
		{
			std::unique_ptr<QMenu> menu(updates.createContextMenu(&window));
			TEST_COMPARE(menu->actions().size(), qsizetype(4));	// three entries and a separator
			for (const char* name : { "update.whatsNew", "update.install", "update.releasePage" })
				TEST_ASSERT_M(action(*menu, name) && !action(*menu, name)->isEnabled(), name);
			TEST_ASSERT(updates.showChangelog() == nullptr);
		}

		updates.checkAtStart();
		TEST_ASSERT(button && button->isVisible());
		// T-241: the click opens the same menu (a new one each time) and starts nothing.
		if (button)
		{
			TEST_ASSERT(UnitTest::Gui::click(button));
			QMenu* shown = updates.menu();
			TEST_ASSERT(shown && shown->isVisible());
			if (shown)
			{
				TEST_COMPARE(shown->actions().size(), qsizetype(4));
				TEST_ASSERT(action(*shown, "update.install") && action(*shown, "update.install")->isEnabled());
				shown->hide();
			}
			TEST_ASSERT(fake->downloads.isEmpty());
			TEST_ASSERT(opened.isEmpty());
			TEST_ASSERT(QApplication::activeModalWidget() == nullptr);
		}
		std::unique_ptr<QMenu> menu(updates.createContextMenu(&window));
		QAction* whatsNew = action(*menu, "update.whatsNew");
		QAction* install = action(*menu, "update.install");
		QAction* page = action(*menu, "update.releasePage");
		TEST_ASSERT(whatsNew && install && page);
		if (!whatsNew || !install || !page)
			return;
		TEST_COMPARE(whatsNew->text(), QStringLiteral("What's new in 0.7.1..."));
		TEST_COMPARE(install->text(), QStringLiteral("Download and install 0.7.1"));
		TEST_COMPARE(page->text(), QStringLiteral("Open the release page"));
		TEST_ASSERT(whatsNew->isEnabled() && install->isEnabled() && page->isEnabled());
		TEST_ASSERT(menu->defaultAction() == whatsNew);

		// The release page.
		page->trigger();
		TEST_COMPARE(opened, QStringList{ QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/tag/v0.7.1") });

		// What's new: the list, then the assets; one dialog, loaded once.
		whatsNew->trigger();
		ChangelogDialog* dialog = window.findChild<ChangelogDialog*>(QStringLiteral("dialog.changelog"));
		TEST_ASSERT(dialog && dialog->isVisible());
		if (!dialog)
			return;
		TEST_COMPARE(dialog->visibleVersions().size(), qsizetype(4));
		TEST_COMPARE(dialog->chipCount(QStringLiteral("all")), 20);
		const qsizetype requests = fake->jsonRequests.size();
		TEST_ASSERT(updates.showChangelog() == dialog);
		TEST_COMPARE(fake->jsonRequests.size(), requests);
		TEST_ASSERT(QApplication::activeModalWidget() == nullptr);

		// Its install button: the same as the menu's Download and install (portable: the release page), the dialog closes.
		updates.checker().setPortable(true);
		QPointer<ChangelogDialog> watched(dialog);
		QPushButton* installButton = dialog->findChild<QPushButton*>(QStringLiteral("changelog.install"));
		TEST_ASSERT(installButton && UnitTest::Gui::click(installButton));
		TEST_COMPARE(opened.size(), qsizetype(2));
		TEST_ASSERT(UnitTest::Gui::waitFor([&watched]() { return watched.isNull(); }, 3000));
		TEST_ASSERT(fake->downloads.isEmpty());

		// A second open uses the loaded data: no request.
		ChangelogDialog* again = updates.showChangelog();
		TEST_ASSERT(again != nullptr);
		TEST_COMPARE(fake->jsonRequests.size(), requests);
		if (again)
		{
			TEST_COMPARE(again->visibleVersions().size(), qsizetype(4));
			again->close();
		}
		updates.setUrlOpener({});
	}

	TEST_FUNCTION(offlineIsQuiet)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ChangelogDialogTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		UpdateNoticeTestHelpers::FakeFetcher* fake = UpdateNoticeTestHelpers::useFake(window);
		UpdateNotice& updates = window.updates();
		updates.checkAtStart();	// 0.6.0 is newer than 0.5.1; the release list is not answered (offline since)
		ChangelogDialog* dialog = updates.showChangelog();
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(QApplication::activeModalWidget() == nullptr);
		QLabel* status = dialog->findChild<QLabel*>(QStringLiteral("changelog.status"));
		TEST_ASSERT(status && !status->isHidden());
		if (status)
			TEST_ASSERT(status->text().startsWith(QStringLiteral("The list of changes could not be loaded")));
		TEST_ASSERT(dialog->visibleVersions().isEmpty());
		TEST_COMPARE(dialog->chipCount(QStringLiteral("all")), 0);
		dialog->close();

		// Online again: the next open loads.
		answer(*fake);
		dialog = updates.showChangelog();
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(updates.changelog().state() == UpdateChangelogLoader::State::Loaded);
		TEST_COMPARE(dialog->visibleVersions(), QStringList{ QStringLiteral("0.6.0") });	// 0.5.1 < 0.6.0 <= 0.6.0
		if (!qEnvironmentVariable("CS_UPDATE_SCREENSHOTS").isEmpty())
		{
			dialog->close();
			// The full fixture in the light and the dark theme.
			const QString theme = AppSettingsStore::instance().theme();
			for (const QString& look : { QStringLiteral("light"), QStringLiteral("dark") })
			{
				AppSettingsStore::instance().setTheme(look);
				QCoreApplication::processEvents();
				ChangelogDialog themed(QStringLiteral("0.6.0"), QStringLiteral("0.7.1"), &window);
				themed.setReleases(releases());
				TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(themed));
				shot(&themed, QStringLiteral("changelog-dialog-%1.png").arg(look));
				themed.setTopicShown(QStringLiteral("ui"), false);
				themed.setTopicShown(QStringLiteral("bugfixes"), false);
				shot(&themed, QStringLiteral("changelog-dialog-two-off-%1.png").arg(look));
				themed.close();
			}
			AppSettingsStore::instance().setTheme(theme);
			QCoreApplication::processEvents();
			return;
		}
		dialog->close();
	}
};

TEST_INSTANTIATE(TST_changelogDialog);

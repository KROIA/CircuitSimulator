// @file ChangelogDialog.h
// @brief ChangelogDialog (T-239): the "What's new" dialog of the update button's context menu: the changes of every
// version between the installed and the newest one (UpdateChangelog), grouped by version and topic, with filter
// chips, a search box and a version list (layout: .claude/nimbalyst/changelog-dialog.mockup.html).
#pragma once

#include "CircuitSimulator_base.h"
#include "file/UpdateChangelog.h"
#include <QColor>
#include <QDialog>
#include <QIcon>
#include <QSet>
#include <QString>
#include <QStringList>
#include <vector>

class QLayout;
class QProgressBar;
class QStackedWidget;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVBoxLayout;
class QWidget;

namespace CircuitSimulator
{
	// "dialog.changelog", 980 x 680 (at most 85 % of the main window's screen; T-242), opened at that size and never
	// resized by loading. From the top:
	// - header: the download icon, "N new versions since yours", "M changes · from GitHub Releases" and the pills
	//   "<installed> installed" -> "<newest> newest";
	// - filter chips "changelog.chip.<key>" (key "all", "features", "ui", one "module:<name>" per module that has
	//   entries, "files", other topics, "bugfixes"; one per topic present) with their entry counts. Each chip is an
	//   on/off toggle (checked = on, tinted in the topic colour); all are on at first, an off chip hides its topic's
	//   entries. "All" is checked while every chip is on; a click turns every chip on, or off when all are on. The
	//   search box "changelog.search" keeps the entries whose text or details (in the UI language) contain its text,
	//   together with the chips. Release notes (no changelog.json) are filtered only by the search;
	// - left: one item "changelog.nav.<version>" per version (newest first; date and number of changes), a click
	//   scrolls to that version; the installed version at the bottom, dimmed and disabled. The item of the version at
	//   the top of the list is marked;
	// - the list: one section per version with its header (version, date, "patch" or "feature release"; the header of
	//   the section at the top stays pinned while it scrolls), topic groups "changelog.group.<version>.<topic>" in the
	//   order of the file (icon and colour per topic, the count of matching entries), rows with a kind badge (new +,
	//   improved arrow, fixed tick, changed !), the text and an optional details line. A group with more than 3 matching
	//   entries shows 3 and the button "changelog.more" ("+N more · show all"); a search shows all matches. A release
	//   without changelog.json shows its release notes as plain text. While loading, and when loading failed or found
	//   nothing, a centred page "changelog.loadingPage" replaces chips, versions and list: the muted line
	//   "changelog.status" ("Loading changes..." with the busy bar "changelog.loadingBar", or why nothing is shown).
	//   A version whose entries the chips all hide stays in the list with the muted line "changelog.empty"; a search
	//   hides the versions without a match and shows "changelog.noMatch" when nothing matches;
	// - footer: the legend, "changelog.close" and the primary button "changelog.install" (installRequested).
	// Texts of the entries come in uiLanguage(), else in English.
	class CIRCUIT_SIMULATOR_API ChangelogDialog : public QDialog
	{
		Q_OBJECT
	public:
		ChangelogDialog(const QString& installed, const QString& newest, QWidget* parent = nullptr);
		~ChangelogDialog() override;

		// Shows the loading page until setReleases or showFailed.
		void showLoading();
		// The releases, newest first.
		void setReleases(const std::vector<ReleaseChanges>& releases);
		// The quiet "could not be loaded" line.
		void showFailed();

		// Turns a chip's topic on (its entries are shown) or off; "all" turns every chip on or off. Unknown keys are
		// ignored.
		void setTopicShown(const QString& key, bool shown);
		// Whether the chip `key` is on; "all": every chip is on.
		bool isTopicShown(const QString& key) const;
		void setSearchText(const QString& text);
		// Scrolls the list so that the section of `version` is at the top.
		void scrollToVersion(const QString& version);

		// For tests and screenshots.
		QStringList chipKeys() const;
		// The chip's count; -1 when there is no such chip.
		int chipCount(const QString& key) const;
		// The rows shown (not hidden by a filter or a collapsed group).
		int visibleEntryCount() const;
		// The versions whose sections are shown.
		QStringList visibleVersions() const;
		// The topics whose groups are shown in `version`'s section.
		QStringList visibleTopics(const QString& version) const;
		// The version whose navigation item is marked.
		QString currentVersion() const;

		// Topic presentation: title in a group header, title on a chip, colour, monochrome icon (tinted).
		static QString topicTitle(const QString& topic);
		static QString chipTitle(const QString& topic);
		static QColor topicColor(const QString& topic);
		static QString topicIconPath(const QString& topic);
		static QColor kindColor(ChangelogEntry::Kind kind);
		static QString kindIconPath(ChangelogEntry::Kind kind);
		// An icon of :/icons/changelog/ tinted in `color`.
		static QIcon tintedIcon(const QString& path, const QColor& color);

	signals:
		void installRequested();

	private:
		struct Section;
		struct Group;

		void clearContent();
		void rebuildChips();
		void updateChips();
		void rebuildNavigation();
		void applyFilter();
		void updatePinnedHeader();
		// A text: the centred page (with the busy bar when `busy`); empty: the list.
		void setStatus(const QString& text, bool busy = false);
		Section* sectionOf(const QString& version) const;

		QString m_installed;
		QString m_newest;
		QString m_language;
		QSet<QString> m_hiddenTopics;	// the topics whose chips are off
		QString m_search;
		std::vector<ReleaseChanges> m_releases;
		std::vector<Section*> m_sections;

		QLabel* m_title = nullptr;
		QLabel* m_subtitle = nullptr;
		QLayout* m_chipRow = nullptr;	// FlowLayout
		std::vector<QWidget*> m_chips;
		QLineEdit* m_searchBox = nullptr;
		QVBoxLayout* m_navigation = nullptr;
		std::vector<QWidget*> m_navItems;
		QScrollArea* m_scroll = nullptr;
		QWidget* m_content = nullptr;
		QVBoxLayout* m_contentLayout = nullptr;
		QLabel* m_status = nullptr;
		QProgressBar* m_loadingBar = nullptr;
		QStackedWidget* m_pages = nullptr;	// 0: loading or failed (centred), 1: the list
		QLabel* m_noMatch = nullptr;
		QWidget* m_pinned = nullptr;
		QPushButton* m_install = nullptr;
	};
}

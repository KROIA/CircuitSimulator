// @file ComponentBrowser.h
// @brief The component browser (06-ui-layout, section 3, dock.library; T-127, D-051; replaces the Library panel of
// T-044): a filter field on top, one collapsible group per domain and per source, one level of categories inside
// (D-058, T-161), the parts as a grid of tiles; a click arms the place tool, a drag drops the part on the sheet. Also keeps the
// user libraries and the recently used parts of the Insert tab.
#pragma once

#include "render/Theme.h"
#include "ui/ActionHub.h"
#include "ui/PlaceTool.h"
#include <QList>
#include <QStringList>
#include <QUuid>
#include <QWidget>
#include <map>
#include <set>
#include <vector>

class QAction;
class QLabel;
class QLineEdit;
class QMenu;
class QMimeData;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

namespace CircuitSimulator
{
	// Groups, top to bottom:
	// - one per domain of the built-in libraries' parts (the standard library): electrical, electronics, logic,
	//   pneumatic, hydraulic, mechanical, others by key. A part's domain is the first pin domain other than electrical,
	//   else electrical; a Port part's is its `domain` parameter's default. Key "domain:<domain>".
	// - "This project" (key "project", shown when it has entries): the project's parts and its blocks except the root
	//   (T-070) that are in no library (a definition embedded from a library is listed only there).
	// - one per user library (key "library:<file>"), titled with the library's title, tooltip the file: what it offers
	//   (as query.libraryDefinitions: not its root, nothing with an origin).
	// Inside a group the parts are sorted by category, one level (sections, collapsible like the group; D-058, T-161:
	// the derived second level of T-127 is gone): the part's category key, named by PlaceTool::categoryName (the
	// standard keys by their fixed names, so an older file's "Manual controls" shows as "Switches and pushbuttons";
	// none = "Other"); blocks have the category "Blocks" beside the Port parts. Contact variants are not listed.
	// Categories and tiles follow the Insert-tab order (PlaceTool::sortedParts), blocks by name last.
	// A tile: the thumbnail (PlaceTool::partIcon in the current theme, drawn again by setTheme) above the short name
	// (two lines, elided); its tooltip has the full name, the part shortcut (the part action's, else
	// PlaceTool::defaultPartShortcuts), the description and the hint; a logic block with a signal preview (T-235,
	// LogicPreview.h) has a rich-text tooltip with the preview image (in the browser's theme, as a PNG data URL) and its
	// caption before the hint. The grid has 3 columns, 4 once the viewport is
	// wide enough for 4 tiles of readableTileWidth(); the tiles share the width. The browser's size hint (the dock's
	// default width, T-140) shows 3 tiles of readableTileWidth() beside each other with the vertical scroll bar.
	// A click on a tile runs tool.place {definition} while tool.place is enabled; a drag carries dragData(); a double
	// click on a part of the project opens the symbol editor when the context menu offers Edit Symbol.
	// Beside the filter, "componentBrowser.newPart" runs dialog.newPart (T-119) when the window has that command.
	// The filter field narrows all groups: every word must be found in the part's name (UI language or English), its
	// category name, or equal its tag letter (case-insensitive). A section without a shown tile hides;
	// while filtering, the sections with matches are open whatever their collapsed state; clearing the filter restores
	// it. Without a match the label "componentBrowser.empty" says so.
	// Collapsed sections are kept by key (group key, "/category"): collapsedSections(); a stored key of an older
	// subcategory matches no section and is ignored; the window
	// saves them with its layout (AppSettingsStore::componentBrowserCollapsed).
	// Recently used: the last kMaxRecent parts placed through the hub (ActionHub::commandSucceeded of edit.place),
	// newest first, each part once. recentActions() are kMaxRecent actions "insert.recent.<1..6>" for the Insert tab:
	// the n-th recent part (icon, name; a trigger runs tool.place), invisible while unused, enabled while tool.place is.
	// User libraries (T-083, A10): every readable `.csim` file in the library folders (AppSettingsStore::libraryFolders,
	// not recursive, by name; a file listed twice or failing loadLibrary is left out) is loaded with loadLibrary and put
	// into the session's libraries after the ones it had when the browser was made (the standard library), so
	// edit.place embeds from it (with its dependencies; each embedded definition gets the library as origin and is
	// read-only). They are loaded again when the folders change and after a library.export through the hub
	// (reloadLibraries). A file that fails loadLibrary gives a library.unreadable warning (unreadableLibrary(): file,
	// reason) in unreadable(); librariesUnreadable() brings the ones not reported by the load before (T-097), so a file
	// broken the same way is reported once until it loads again or changes how it fails. The window puts them into the
	// Messages panel.
	// Object names: "componentBrowser", the filter "componentBrowser.filter", the scroll area "componentBrowser.scroll",
	// a group "componentBrowser.group.<domain|project|library.<n>>" (n: 1-based user library), a category
	// "<group name>.<category key>"; the header button of each
	// section "<section name>.header" (checked = open); a tile "componentBrowser.part.<definition id without braces>"
	// with the properties "definition" (id text), "source" (kProjectSource or the library index) and "name" (the full
	// name in the UI language).
	class CIRCUIT_SIMULATOR_API ComponentBrowser : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr int kMaxRecent = 6;
		static constexpr int kThumbnailPixels = 40;
		static constexpr int kProjectSource = -1;
		static constexpr int kAnySource = -2;	// tile(): any source
		static constexpr int kMinTilePixels = 84;		// readableTileWidth() is at least this
		static constexpr int kMaxTileTextChars = 20;	// a tile name line wider than this many average characters may elide

		explicit ComponentBrowser(ActionHub& hub, QWidget* parent = nullptr);
		~ComponentBrowser() override;

		// Draws the thumbnails (tiles and recent actions) in `theme`.
		void setTheme(Theme::Kind theme);
		Theme::Kind theme() const { return m_theme; }
		// The part actions of the standard library; the tooltips show their shortcuts (and follow changes of them).
		void setPartActions(const std::vector<PlaceTool::PartAction>& actions);
		// Shows the dock, focuses the filter field and selects its text (the key /).
		void focusSearch();
		// Rebuilds the groups from the session (done on its own when what the groups show changes: placing a library part
		// embeds it into the project but changes nothing shown, so it does not rebuild; a changed block only draws its
		// thumbnail again; I-051). A rebuild keeps the vertical scroll position, the collapsed sections and the focused
		// tile.
		void refresh();
		// Loads the user libraries again (see above) and rebuilds.
		void reloadLibraries();
		// The file of a user library source; empty for the project and the built-in libraries.
		QString libraryFile(int source) const;
		// The library.unreadable warnings of the last load, one per file that failed.
		const std::vector<Diagnostic>& unreadable() const { return m_unreadable; }
		// The warning library.unreadable {file (native separators), reason (the problem's message text)} for a library
		// file that failed loadLibrary with `problem` (also library.open's refusal).
		static Diagnostic unreadableLibrary(const QString& file, const Diagnostic& problem);
		// What a tile's drag carries: SheetView::kDefinitionMimeType and the text, the id without braces.
		static QMimeData* dragData(const QString& definition);

		// The tile of `definition` (id without braces) not hidden by the filter, from `source` if given; null when none.
		QToolButton* tile(const QString& definition, int source = kAnySource) const;
		// The definition ids of the tiles not hidden by the filter (a part listed by two sources twice).
		std::multiset<QString> shownParts() const;
		// The section widget of a key (see above); null when there is none.
		QWidget* section(const QString& key) const;
		// Columns of the tile grids (3 or 4).
		int columns() const { return m_columns; }
		// The tile width at which every tile's name (UI language, current font) shows in its two lines without eliding;
		// a name needing lines wider than kMaxTileTextChars average characters is measured at that width (it elides).
		// At least kMinTilePixels.
		int readableTileWidth() const;
		// The viewport width that holds `columns` tiles of readableTileWidth() (with the indents and the spacing).
		int viewportWidthFor(int columns) const;
		// Width: viewportWidthFor(3) plus the margins and a vertical scroll bar (T-140).
		QSize sizeHint() const override;

		// The collapsed sections by key; setting them opens all others.
		QStringList collapsedSections() const;
		void setCollapsedSections(const QStringList& keys);
		// Opens or collapses the section `key` (as a click on its header).
		void setSectionOpen(const QString& key, bool open);

		// Recently used parts, newest first.
		const QList<QUuid>& recentParts() const { return m_recent; }
		QList<QAction*> recentActions() const { return m_recentActions; }
		// Puts a part at the front of the recently used parts.
		void notePlaced(const QUuid& definition);
		// The tile's context menu "library.menu" for `definition` of `source` (T-118); the caller owns it:
		//   "library.menu.editSymbol"  view.symbolEditor, for a part of the project that is not read-only, or a block of the
		//                              project below the root (none for a block where view.symbolEditor takes no blocks)
		//   "library.menu.editCopy"    part.new {from} named "<English name> (copy)", then view.symbolEditor on the copy
		//   "library.menu.newPart"     dialog.newPart (T-119), when the window has that command
		QMenu* contextMenu(int source, const QString& definition);

	signals:
		void recentChanged();
		// Library files that failed to load and were not reported by the load before (see above).
		void librariesUnreadable(const std::vector<Diagnostic>& diagnostics);

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		struct Section;
		struct Tile;
		const Definition* definitionOf(int source, const QUuid& id) const;
		// The project of a source (null for an unknown one).
		const Project* projectOf(int source) const;
		// `source` supplies the Port parts of a block's pins.
		QIcon iconOf(const Definition& definition, const Project* source);
		QKeySequence shortcutOf(const QUuid& id) const;
		// Rebuilds when the project's parts change: added, removed, or what a tile shows of one (name, description,
		// category, tag letter). A part edited otherwise (symbol, pins) only gets a new thumbnail (I-022).
		void rebuildIfPartsChanged();
		Section* addSection(const QString& key, const QString& name, const QString& title, QWidget* parent, QVBoxLayout* into, int level);
		void addTile(Section& section, const Definition& part, int source, const Project& project);
		void applyFilter();
		void updateSection(Section& section, bool filtering);
		void layoutTiles();
		void updateTooltips();
		void updateRecentActions();
		void arm(int source, const QString& definition);
		void activate(int source, const QString& definition);

		ActionHub& m_hub;
		QLineEdit* m_filter = nullptr;
		QScrollArea* m_scroll = nullptr;
		QWidget* m_content = nullptr;
		QLabel* m_empty = nullptr;
		std::vector<Section*> m_sections;	// in tree order, parents first
		std::vector<Tile*> m_tiles;
		std::set<QString> m_collapsed;		// section keys
		int m_columns = 3;
		int m_keptScroll = -1;	// the scroll position a rebuild keeps until the new content's range holds it (I-051)
		Theme::Kind m_theme = Theme::Kind::Light;
		std::map<QUuid, QIcon> m_icons;	// thumbnails in m_theme, by definition id
		std::map<QUuid, QAction*> m_partActions;
		struct ProjectPart
		{
			QUuid id;
			quint64 stamp = 0;	// Definition::stamp(): renewed by every committed edit
			QString shown;		// what its tile shows (see rebuildIfPartsChanged)
		};
		std::vector<ProjectPart> m_projectParts;	// the project's parts the groups were built from, in tile order
		std::size_t m_builtInLibraries = 0;	// the session's libraries before the user libraries
		QStringList m_libraryFiles;			// the file of each user library, in source order
		std::vector<Diagnostic> m_unreadable;	// library.unreadable of the last load
		std::set<QString> m_reported;			// file and reason of each of them (to report a file once)
		QList<QUuid> m_recent;
		QList<QAction*> m_recentActions;
	};
}

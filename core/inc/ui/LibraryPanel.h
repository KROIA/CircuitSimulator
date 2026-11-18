// @file LibraryPanel.h
// @brief The Library panel (06-ui-layout, section 3, dock.library; T-044; web app buildLib): a search field, a
// category tree and the part list with symbol thumbnails; a click arms the place tool, a drag drops the part on the
// sheet. Also keeps the recently used parts of the Insert tab.
#pragma once

#include "render/Theme.h"
#include "ui/ActionHub.h"
#include "ui/PlaceTool.h"
#include <QList>
#include <QUuid>
#include <QWidget>
#include <map>
#include <set>
#include <vector>

class QAction;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QTreeWidget;

namespace CircuitSimulator
{
	// Sources: the part definitions of the session's project ("This project") and of its libraries (the shipped
	// standard library). "This project" also lists the project's block definitions except the root (T-070), after
	// its parts under the category "Blocks" (kCategoryRole "@blocks"), drawn from their appearance with the project
	// as the thumbnail's source; a click arms the place tool with the block like with a part. A changed block draws
	// its thumbnail again. The tree has one top item per source with one child per category; selecting an item
	// narrows the list to it. Without a selection the list shows every part once (a project part with the id of a
	// library part only under its library). The search field narrows further: every word must be found in the part's
	// name (UI language or English) or category name, or equal its tag letter (case-insensitive). Tree items without a
	// shown part are hidden, except the selected one.
	// List entries: the thumbnail (PlaceTool::partIcon in the current theme, drawn again by setTheme), the name, a
	// tooltip with the part shortcut (the part action's, else PlaceTool::defaultPartShortcuts). A click (or Enter)
	// runs tool.place {definition} while tool.place is enabled; a drag carries SheetView::kDefinitionMimeType.
	// Recently used: the last kMaxRecent parts placed through the hub (ActionHub::commandSucceeded of edit.place),
	// newest first, each part once. recentActions() are kMaxRecent actions "insert.recent.<1..6>" for the Insert tab:
	// the n-th recent part (icon, name; a trigger runs tool.place), invisible while unused, enabled while tool.place
	// is.
	// User libraries (T-083, A10): every readable `.csim` file in the library folders (AppSettingsStore::libraryFolders,
	// not recursive, by name; a file listed twice or failing loadLibrary is left out) is loaded with loadLibrary and
	// put into the session's libraries after the ones it had when the panel was made (the standard library), so
	// edit.place embeds from it (with its dependencies; each embedded definition gets the library as origin and is
	// read-only). Each is a source titled with the library's title (tooltip: the file); it lists the definitions the
	// library offers (as query.libraryDefinitions: not its root, none with an origin), parts by category, then its
	// blocks under "Blocks", drawn from the library. The libraries are loaded again when the folders change and after a
	// library.export through the hub (reloadLibraries). A file that fails loadLibrary gives a library.unreadable
	// warning (unreadableLibrary(): file, reason) in unreadable(); librariesUnreadable() brings the ones not reported
	// by the load before (T-097), so a file broken the same way is reported once until it loads again or changes how
	// it fails. The window puts them into the Messages panel.
	// Object names: "library", the search field "library.search", the tree "library.tree", the list "library.list".
	// Items carry the definition id (kDefinitionRole, without braces) and the source (kSourceRole: -1 = project,
	// else the library index); tree items also the category key (kCategoryRole; empty on a source item).
	class CIRCUIT_SIMULATOR_API LibraryPanel : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr int kMaxRecent = 6;
		static constexpr int kThumbnailPixels = 40;
		static constexpr int kDefinitionRole = Qt::UserRole;
		static constexpr int kSourceRole = Qt::UserRole + 1;
		static constexpr int kCategoryRole = Qt::UserRole + 2;
		static constexpr int kProjectSource = -1;

		explicit LibraryPanel(ActionHub& hub, QWidget* parent = nullptr);
		~LibraryPanel() override;

		// Draws the thumbnails (list and recent actions) in `theme`.
		void setTheme(Theme::Kind theme);
		Theme::Kind theme() const { return m_theme; }
		// The part actions of the Insert tab; the list shows their shortcuts (and follows changes of them).
		void setPartActions(const std::vector<PlaceTool::PartAction>& actions);
		// Focuses the search field and selects its text (the key /).
		void focusSearch();
		// Rebuilds tree and list from the session (done on its own when the project's parts change).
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

		// Recently used parts, newest first.
		const QList<QUuid>& recentParts() const { return m_recent; }
		QList<QAction*> recentActions() const { return m_recentActions; }
		// Puts a part at the front of the recently used parts.
		void notePlaced(const QUuid& definition);
		// The list's context menu "library.menu" for `item` (T-118); the caller owns it:
		//   "library.menu.editSymbol"  view.symbolEditor, for a part of the project that is not read-only
		//   "library.menu.editCopy"    part.new {from} named "<English name> (copy)", then view.symbolEditor on the copy
		QMenu* contextMenu(QListWidgetItem* item);

	signals:
		void recentChanged();
		// Library files that failed to load and were not reported by the load before (see above).
		void librariesUnreadable(const std::vector<Diagnostic>& diagnostics);

	private:
		const Definition* definitionOf(int source, const QUuid& id) const;
		// The project of a source (null for an unknown one).
		const Project* projectOf(int source) const;
		// `source` supplies the Port parts of a block's pins.
		QIcon iconOf(const Definition& definition, const Project* source);
		QKeySequence shortcutOf(const QUuid& id) const;
		void rebuildIfPartsChanged();
		void applyFilter();
		void updateTooltips();
		void updateRecentActions();
		void arm(QListWidgetItem* item);

		ActionHub& m_hub;
		QLineEdit* m_search = nullptr;
		QTreeWidget* m_tree = nullptr;
		QListWidget* m_list = nullptr;
		Theme::Kind m_theme = Theme::Kind::Light;
		std::map<QUuid, QIcon> m_icons;	// thumbnails in m_theme, by definition id
		std::map<QUuid, QAction*> m_partActions;
		std::vector<QUuid> m_projectParts;	// the project's part ids the list was built from
		std::size_t m_builtInLibraries = 0;	// the session's libraries before the user libraries
		QStringList m_libraryFiles;			// the file of each user library, in source order
		std::vector<Diagnostic> m_unreadable;	// library.unreadable of the last load
		std::set<QString> m_reported;			// file and reason of each of them (to report a file once)
		QList<QUuid> m_recent;
		QList<QAction*> m_recentActions;
	};
}

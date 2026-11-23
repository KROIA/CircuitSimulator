// @file ProjectNavigator.h
// @brief The Project panel (06-ui-layout, section 3, dock.project; B9; T-074): a tree of the open project's sheets,
// block definitions with where-used rows, parts in use, devices and unsupported items, with a context menu for the
// structure commands.
#pragma once

#include "ui/ActionHub.h"
#include <QPointer>
#include <QWidget>
#include <functional>
#include <vector>

class QDockWidget;
class QMenu;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;

namespace CircuitSimulator
{
	class BusTypeDialog;
	class MainWindow;
	class SheetView;

	// Sections (top items, in this order; each carries its Section in kSectionRole):
	//   Sheets:      the schematic sheets of the current block (the session's context block), in their order; the
	//                current sheet in bold. Double click (open()) shows it at the current instance path.
	//   Blocks:      the project's block definitions, the root first, the others by name; column 1 the number of
	//                instances in the tree under the root (instancePathsOf); a locked block (T-085) shows the lock icon
	//                and does not open (MainWindow::showLocation refuses it; the context menu's Unlock unlocks it).
	//                Each has one where-used row per instance path ("A1/A3", instancePathText). A double click on a
	//                definition opens its first sheet without a path (the root at the root; else SheetView's instance
	//                chooser), on a where-used row its first sheet at that path.
	//   Parts:       the project's part definitions placed anywhere, by name; column 1 the number of placements.
	//   Devices:     the devices of the current block, by tag (numbers in numeric order); column 1 the number of
	//                instances bound to it. The text is the tag, followed by the article's manufacturer and order
	//                number in brackets when set; the tooltip lists designation, aspects and article (T-116). Each has
	//                one row per bound part (Kind DevicePart; kIdRole the instance id): the part's name, column 1 its
	//                location "sheet.column" (D-045 Q2), in sheet order, then x, then y. A double click on a device
	//                shows the sheet of its first part, on a part row that part's: the part is brought into view (T-135), pulsed and,
	//                in edit mode, selected.
	//   Bus types:   the project's bus types by name (T-081); column 1 their uses (busTypeUses), the tooltip the
	//                members. Always shown (New Bus Type works on the section). A double click edits it (the dialog).
	//   Unsupported: definitions and sheets of a kind this version does not know (kept as raw JSON, 04 section 5),
	//                greyed (not enabled), not openable or editable. Text: unsupportedName() (a sheet: "<block> / <sheet
	//                name>"), column 1 the kind text. Only shown when there is one.
	// Sheet and block items are editable in place (F2 or the context menu's Rename): a changed text runs sheet.rename or
	// block.rename (an empty text is put back).
	// Updates: on documentChanged, locationChanged and a moved current location (selectionChanged with another block or
	// sheet), coalesced into one update per event loop pass, and only while the panel is visible (else when it shows).
	// An update changes the existing items in place (matched by kind and id), so expansion, selection and scrolling stay.
	// Context menu (contextMenu(); actions named "project.menu.<newSheet|rename|delete|newBlock|open|whereUsed|
	// lock|unlock|makeLocal|newBusType|editBusType>"): New Sheet (sheet.add, then edits the new item's name), Rename,
	// Delete (sheet.delete, definition.delete or bus.delete; a bus type in use is refused with edit.busTypeInUse, shown in
	// the Messages panel), New Block (block.new with "Block <n>", then edits its name), Open, Where Used (expands the
	// definition and selects its first where-used row), Lock or Unlock (I-011; one of the two, by the block's state:
	// block.lock or block.unlock {definition} for a block definition or where-used row; disabled for the root, a library
	// definition (read-only) and any other item), Make Local Copy (definition.makeLocal {definition}; enabled
	// for a block or part with a library origin, or a where-used row of such a block (T-097), once that command is
	// registered, T-082), New Bus Type and Edit Bus Type
	// (busTypeDialog(): bus.define or bus.edit). Disabled entries are shown disabled. Commands run through the action
	// hub, so a failure goes to the Messages panel.
	// Object names: "project", the tree "project.tree"; the dock (addDock) "dock.project". Items carry kKindRole (Kind),
	// kIdRole (definition id text without braces, or the sheet or device id), kPathRole (a where-used row's instance
	// path as a QVariantList of ids) and kBlockRole (the definition id text of the block that holds a sheet or device).
	class CIRCUIT_SIMULATOR_API ProjectNavigator : public QWidget
	{
		Q_OBJECT
	public:
		enum class Section
		{
			Sheets,
			Blocks,
			Parts,
			Devices,
			BusTypes,
			Unsupported
		};
		enum class Kind
		{
			Section,
			Sheet,
			Block,
			WhereUsed,
			Part,
			Device,
			UnsupportedDefinition,
			UnsupportedSheet,
			BusType,	// kIdRole: the bus type id text without braces
			DevicePart	// a part bound to a device (T-116); kIdRole: the instance id, kBlockRole: its block
		};
		static constexpr int kKindRole = Qt::UserRole;
		static constexpr int kIdRole = Qt::UserRole + 1;
		static constexpr int kPathRole = Qt::UserRole + 2;
		static constexpr int kBlockRole = Qt::UserRole + 3;
		static constexpr int kSectionRole = Qt::UserRole + 4;
		static constexpr const char* kMakeLocalCommand = "definition.makeLocal";

		explicit ProjectNavigator(ActionHub& hub, QWidget* parent = nullptr);
		~ProjectNavigator() override;

		// Creates the dock "dock.project" with a navigator for `window` (opening through MainWindow::showLocation),
		// tabbed with `tabWith` (the Library dock), hidden like the other panels at start. Registers bus.types (edit
		// mode, a project open; Insert > Bus Types, "ribbon.bus.types", T-097), which runs showBusTypes().
		static ProjectNavigator* addDock(MainWindow& window, QDockWidget& tabWith);

		// Shows a location in a view (MainWindow::showLocation); without it open() does nothing.
		using Locator = std::function<SheetView*(const QUuid& block, Id sheet, const InstancePath& path)>;
		void setLocator(Locator locator) { m_locator = std::move(locator); }

		QTreeWidget& tree() const { return *m_tree; }
		// The top item of `section`; null while it is not shown (Unsupported without such items).
		QTreeWidgetItem* section(Section section) const;
		// Updates the tree from the session now (normally deferred, see above).
		void refresh();
		// Opens what `item` stands for (see the sections); false when it cannot be opened (an unsupported item, a part,
		// a section) or there is no locator.
		bool open(QTreeWidgetItem* item);
		// The context menu for `item` (may be null: the empty area). The caller owns the menu.
		QMenu* contextMenu(QTreeWidgetItem* item);
		// Opens (open(), not modal: the call returns at once) the bus type dialog for the bus type with id text `id`, or
		// for a new one when `id` is empty; OK runs bus.edit or bus.define and lists the bus type. Null when there is no
		// such bus type or no session. The dialog deletes itself when closed.
		BusTypeDialog* busTypeDialog(const QString& id = QString());
		// Shows and raises the panel's dock, expands the Bus types section and makes it current; when the project has
		// no bus type yet, opens busTypeDialog() for a new one and returns it (else null).
		BusTypeDialog* showBusTypes();

		// The shown name of a definition: its name in `language`; for an unknown kind the `name` of its raw JSON
		// (localized text or plain text), else "Unsupported (<kind>)".
		static QString definitionName(const Definition& definition, const QString& language);

	protected:
		void showEvent(QShowEvent* event) override;

	private:
		struct Node;
		void scheduleRefresh();
		void followLocation();
		void build(std::vector<Node>& sections) const;
		void sync(QTreeWidgetItem* parent, const std::vector<Node>& nodes);
		void renamed(QTreeWidgetItem* item, int column);
		void showMenu(const QPoint& at);
		void editName(Kind kind, const QString& id);
		QTreeWidgetItem* findItem(Kind kind, const QString& id) const;
		ProjectSession* session() const;

		QPointer<ActionHub> m_hub;
		QTreeWidget* m_tree = nullptr;
		QTimer* m_refreshTimer = nullptr;
		Locator m_locator;
		bool m_dirty = true;	// changed while hidden
		bool m_syncing = false;	// item texts set by sync, not by the user
		QUuid m_block;			// the current block and sheet of the last update
		Id m_sheet = 0;
	};
}

# Blocks

A **block** is a piece of circuit with its own sheets, packed into one symbol. You draw it once and place it as often as you like. Every placed copy is an **instance** of the block. Inside, a block can place other blocks, so a circuit can have several levels.

Example: a "Delayed light" block holds a timer relay, a contact and a lamp. You place it twice, as A1 and A2, and give each instance its own delay.

To see blocks in action, open **File → Open Example → Nested blocks**: two delayed lights, each a block with a nested timer stage.

The top level of a project is the **root**. It is listed as "Root" when it has no name of its own.

## Creating a block

### New block

**Insert → Block → New Block**, or right-click **Blocks** in the Project panel and choose **New Block**.

1. Enter a name and click OK. Esc or Cancel creates nothing.
2. The new block opens in the current view. It has one sheet, "Main".
3. Draw the circuit as usual.
4. Add ports for the connections to the outside (see [Ports and pins](#ports-and-pins)).

Instances of a block get the device letter A: A1, A2, and so on.

### Block from selection

This turns part of an existing sheet into a block.

1. Select the parts and wires that should go into the block.
2. Right-click one of them and choose **Create Block from Selection**.
3. Enter a name and click OK.

The selection is replaced by one instance of the new block, at the top-left corner of the selection. The circuit stays electrically the same:
- Each net that leaves the selection becomes a port of the block. The port is named after the first outside terminal on that net, for example `G1_L+`.
- Wires that only join selected parts move into the block.
- The devices inside keep their tags.

The command is refused, with a message, when:
- the selection lies on more than one sheet;
- the selection contains a port;
- a device has parts both inside and outside the selection (a device always moves with all its parts);
- there is no free place for the block's pins and wires.

### Dissolve a block

Right-click a block instance and choose **Dissolve Block**. The block's content comes back onto the sheet in place of the instance, and each port becomes a wire to the outside net. A tag that is already used gets the next free number (K1 becomes, for example, K3). The block itself stays in the project, so other instances are not affected.

Dissolving works only for a block whose content is on one sheet.

## Ports and pins

A block connects to the outside through **ports**. Each port you place inside the block becomes a **pin** on the block's symbol.

Insert a port with **Insert → Block**, or from the Component Browser (type "port" into its filter):

| Port | Pin on the symbol |
|---|---|
| Input port | left side |
| Output port | right side |
| Bidirectional port | bottom side |

Select a port and set its fields in the Properties panel:
- **Name**: the pin name shown on the symbol, for example `IN` or `L+`.
- **Domain**: Electrical, Logic, Pneumatic, Hydraulic, Mechanical or Electronics. Joining pins of different domains on one net gives a warning.
- **Bus type**: leave this empty for a single conductor, or enter the name of a bus type to make the pin a bus pin (see [Buses](#buses)).

Inside the block, a wire to the port works like a wire to the pin outside: the port and the pin are the same point of the circuit.

An unconnected block pin is reported once per instance.

## Appearance

While a block is shown in a view, the ribbon has a **Block** tab. **Block → Appearance** opens the appearance editor as a tab next to the sheets.

- **Pins:** drag a pin along the sides of the block to move it.
- **Size:** drag the right or bottom edge to resize the block.
- **Title** and **Description**: the text on the symbol and the description in the Component Browser.
- **Image:** **Import Image...** puts a picture (PNG, JPG, GIF, BMP or SVG) on the block; **Remove Image** takes it off. Files over 4 MiB or 4096 pixels are refused.
- **Preview:** shows the block as it appears in the Component Browser.

Every drag or change is one undo step.

## Parameters and formulas

A block can have its own **parameters**, for example a delay that each instance sets.

### Declaring parameters

Open the block, then **Block → Parameters**. The table has one row per parameter:

| Column | Meaning |
|---|---|
| Key | the name used in formulas, for example `delay` |
| Label (EN), Label (DE) | the label shown in the Properties panel |
| Type | Number, Integer, Boolean, Choice or Text |
| Unit | for example `s` or `V` |
| Default | the value an instance gets unless it sets its own |
| Min, Max | the allowed range (optional) |
| Exposure | Editable, Read-only or Hidden |
| Tunable | marks a parameter meant to be changed while the simulation runs |

Use **Add Parameter**, **Remove Parameter**, **Move Up** and **Move Down** to edit the list. OK saves all changes as one undo step. If something is wrong (for example a default outside Min/Max), the dialog stays open and tells you why.

### Setting values per instance

Select a block instance. Its parameters appear in the Properties panel. Each instance keeps its own values; an empty value means the default.

### Formulas

A value that starts with `=` is a **formula**. Formulas are allowed for Number and Integer parameters, both on block instances and on parts inside a block.

- Numbers with a decimal point or comma: `2.5`, `2,5`, `1e3`
- SI prefixes directly after the number: `p n u µ m k M G`, for example `4.7k` or `100m`
- `+ - * /`, a minus sign in front, and parentheses
- Names: the parameter keys of the block the part sits in

Example: inside the "Delayed light" block, the timer relay's delay is `=delay*2`. In instance A1 with `delay` = 1, the relay waits 2 s; in A2 with `delay` = 3, it waits 6 s.

The Properties panel checks the formula while you type and shows the resulting value in grey. A formula with a syntax error is not accepted. A name the enclosing block does not have, or a division by zero, is reported in the Messages panel when the simulation starts.

### Orphaned values

If a block no longer declares a parameter, instances keep their old value for it. The Properties panel lists these under **Orphaned values** with a **Remove** button, and the circuit check reports them as a warning.

## Navigating

### Tabs and split view

Sheets open in tabs in the middle of the window. Each tab keeps its own position, zoom and selection.

- **View → Window → Split** opens the current sheet in a second view beside the current one, **Split Down** in a second view below it. Each split adds a new tab group; the views can show different sheets or different instances of the same block.
- Right-click a tab for its menu: **Close**, **Close Others** (the other tabs of the group), **Split Right**, **Split Down** and **Move to Other Group**. Drag a tab sideways to change the order within its group.
- When the last tab of a group closes, the group goes and the others take its space.
- **View → Window → Close Tab** (Ctrl+F4) closes the current tab. The last tab stays.
- Undo and redo bring the tab of the changed sheet to the front.
- The open tabs are saved with the project's settings and come back when you open the project again.

### Project panel

The **Project** panel sits next to the Component Browser (**View → Panels → Project**). It lists:
- **Sheets** of the current block;
- **Blocks**, each with the places where it is used;
- **Parts in use**, **Devices** and **Bus types**.

Double-click (or press Enter on) an entry to open it. A "where used" entry opens that instance; if a tab already shows that block's sheet, that tab comes to the front and shows the instance. Right-click for **Open**, **New Sheet**, **New Block**, **Rename**, **Delete**, **Where Used**, **Lock** or **Unlock** and **Make Local Copy**. A block that is still placed somewhere cannot be deleted.

### Going into and out of a block

- **Double-click** a block instance to go into it. This works in edit mode and while simulating.
- In edit mode, changes inside an instance change the block itself, and so every instance of it.
- In edit mode, if the block is already open in another tab, the double-click brings that tab to the front instead (it keeps the instance it shows). Down One Level into a block instance does the same.
- **Open in New Tab** (right-click a block instance) opens the block in a tab of its own. If a tab already shows the block, that tab comes to the front. Only in edit mode.
- While the simulation runs, each instance has its own state, so going into a block always happens in the view you are in, never in another tab. Open in New Tab is not available then; use **Split** to watch two instances side by side.
- **Up One Level** (PageUp or Alt+Up) or **Esc** goes back out. Esc first cancels the current action and clears the selection; the next Esc goes up.
- **Down One Level** (PageDown) goes into the selected block instance. With no block instance selected, it goes into the block instance under the mouse pointer (this also works while the simulation runs, where a click does not select). Otherwise it goes back into the block you last came up from, one level per key press.
- **Back** (Alt+Left, or the mouse's Back button) and **Forward** (Alt+Right, or the mouse's Forward button) move through the places this view has shown. The mouse buttons work anywhere in the window, also while simulating.
- When you go back to a level you have already seen in this view (with Up One Level, Down One Level, the breadcrumb, Back or Forward), it shows the zoom and position you left it with. A level you open for the first time is fitted into the view.

### Breadcrumb

Inside a block, the top left of each view shows the **path** to where you are, for example `Root › A1 (Delayed light) › A1 (Timer stage)`. The level you are on is bold. The levels above it are links: click one to go straight to that level. Back returns to where you were. In edit mode, if another tab already shows that sheet (for example the main sheet), that tab comes to the front instead and this tab stays in the block. While the simulation runs, the click always moves this view.

When you open a block without choosing an instance (for example from the Project panel), the breadcrumb shows an **instance chooser**: pick which instance the view shows. "No instance" means the block is not placed yet.

### Changing the navigation keys and mouse buttons

**File → Settings → Settings**, group **Navigation**, has a row for each key and mouse button of Up One Level, Down One Level, Back and Forward:
- Each command has a key and a second key. Click the field and press the new key; **X** clears it.
- For a mouse button, click into the field, then press the mouse button you want, for example one of the thumb buttons on the side of the mouse. The field shows its name ("Back button", "Forward button", "Extra button 3", ...). The clear button or Delete removes it.
- A key or mouse button that is already used elsewhere is refused when you save.
- **Reset group** brings back the defaults. The changes apply as soon as you save.

### Live view per instance

While the simulation runs, each view shows the live state of the instance it is in. Go into A1 in one view and into A2 in a second (split) view to watch both instances side by side: each shows its own contact states, potentials and flow.

## Buses

A **bus** groups several conductors into one thick wire, for example L1, L2, L3 and N.

### Bus types

In the Project panel, right-click **Bus types** and choose **New Bus Type...**. Give it a name and add its **members** (the conductors) with **Add Member**; each member has a name and a domain. **Edit Bus Type...** changes it later. A bus type that is still used cannot be deleted.

### Bus pins and fan-outs

- To give a block a bus pin, set the port's **Bus type** to the name of the bus type.
- For each bus type, the Component Browser offers a **fan-out** part, "Fan-out *name*", in the group **This project**. Its bus pin joins the bus; its other pins break the bus out into the single members.
- Wires that carry a bus are drawn thick.
- If a net joins pins of different bus types, or a bus with a single conductor, a warning marker appears on the net and the Messages panel explains it.
- While simulating, hovering over a bus wire shows "Bus wire" with the member.

## Libraries

A **library** is an ordinary project file (`.csim`) whose blocks and parts you reuse in other projects.

### Library folders

Add your library folders in **File → Settings → Settings**, group **Libraries**, **Library folders**. Every `.csim` file in these folders appears as its own group in the Component Browser, after the groups of the standard library and **This project**.

### Placing from a library

Click or drag a block from a library onto the sheet, as with any part. The block is copied into the project together with everything it uses.

A block placed from a library is **read-only** in your project: you can place it as often as you like, but not change it. When you open it, the breadcrumb shows **read-only**; the tooltip names the library.

### Make local copy

To change a library block in your project, right-click it in the Project panel and choose **Make Local Copy**. The project gets an editable copy, and all instances use the copy from then on. The copy is no longer linked to the library and will not be updated.

### Export to library

**Tools → Library → Export to Library** writes a block into a library file:
- The block of the selected instance is exported; with nothing selected, the block shown in the view.
- Choose the library file. A new file is created if it does not exist.
- The blocks it uses are exported with it.
- A block that changed since the last export gets the next revision number in the library.

A block that came from another library can only be exported from that library. You cannot export into the project that is open.

**Tools → Library → Open Library** opens a library file in a second window to edit it there.

### Update from library

When a library has a newer revision of a block your project uses, CircuitSim offers the update:
- after opening the project, if there is anything new;
- at any time with **Tools → Library → Update from Library**.

The dialog lists each block with its library and the revisions (for example `2 → 3`), and the change notes below.
- **Update** replaces the checked blocks with the new revision, in one undo step. Instances, wires and parameter values stay. Values for parameters the new revision no longer has become [orphaned values](#orphaned-values).
- **Stay** keeps the checked blocks at their current revision. You are not asked again about this revision, only when an even newer one comes.
- **Close** changes nothing.

## Locked blocks

A **locked** block can be placed, simulated and exported, but nobody can look inside or change it. Its pins, name and parameters stay visible.

- Lock the block while it is open: **Block → Lock**. The button stays pressed while the block is locked; press it again to unlock.
- The view that showed the block stays open until you leave it. After that, the block cannot be opened: double-click, breadcrumb, Project panel, Find and Messages refuse with "The block … is locked; unlock it to open it."
- To unlock a block that is no longer open, right-click it (or one of its "where used" entries) in the Project panel and choose **Unlock**. The same menu has **Lock** for a block that is not locked. Library blocks are read-only and cannot be locked or unlocked. Locking and unlocking are one undo step each.
- The Project panel shows a lock icon on locked blocks.
- Copy, paste, autosave and library export keep the lock.

## Find

**Home → Find** (Ctrl+F) opens the find bar above the sheet tabs. Type a tag, a terminal notation, a block name or a sheet name. The results list one row per hit and instance, for example `A1/K1 (Delayed light)`. A device with several parts, such as a coil and its contacts, is one row.

- Enter or double-click on a result jumps there: the right tab and instance open and the element is selected and briefly highlighted. For a device, all its parts on that sheet are selected and the first is highlighted.
- Hits inside a locked block are marked with a lock and cannot be opened.
- Esc closes the find bar.

## Messages from inside blocks

The Messages panel shows where inside the hierarchy a problem is: the instance path, then the element, then the block name, for example `A2/K1 (Timer stage)`. Double-click the message to jump there: the right tab and instance open and the element is briefly highlighted. If the highlighted elements are not fully visible, the view scrolls to them, and zooms out only as far as needed to show them with some space around; if they are already visible, the view stays where it is (the same applies to Find results, cross-reference jumps and the Project panel's device rows).

To pass messages on, select one or more rows (Ctrl+click, Shift+click) and press Ctrl+C, or right-click and choose **Copy**; **Copy all** copies every row the filter shows. Each row becomes one line with its columns separated by tabs, so it pastes into a spreadsheet as a table. Hover a message to read its full text when the column is too narrow.

## Editing improvements

These changes make everyday drawing easier (they apply to all sheets, not only blocks).

- **Drag preview:** while you drag parts or wires, they and their attached wires are shown exactly as they will be after you let go.
- **NC contacts** (normally closed contacts, Pushbutton NC, Switch NC, Aux contact NC) now open to the right, away from the fixed contact, in every rotation.

## Wires

Wires work as in common schematic editors such as KiCad. A wire is made of straight pieces, the **segments**; each segment runs from one point to the next, horizontally or vertically.

### Drawing wires

Choose the **Wire** tool (W, or **Home → Tools → Wire**).

1. Click where the wire starts.
2. Move the mouse: the next piece is drawn as an L with one corner. The first mouse movement decides whether the L goes across first or down first. Press **/** to switch the corner to the other side.
3. Click to fix the corner and go on. Every click adds the next piece.
4. The wire ends by itself when you click a pin, another wire, a label or the wire you are drawing.
5. To end it anywhere else, double-click, or right-click: the wire ends at the last point you clicked.

- **Esc** throws away the wire you are drawing. Esc or a right-click when no wire is open returns to the Select tool.
- The whole wire you drew, from the first click to the end, is **one undo step**.
- **Snapping:** the point jumps to the nearest pin, label or wire nearby, otherwise to the grid. This also works when you are zoomed out.
- A **ring** around the point shows that the wire will connect there.
- Starting or ending a wire on the middle of another wire connects the two: the other wire is split there and a junction dot is drawn. Wires that only cross each other are not connected.
- A wire drawn along an existing wire is never stored twice: only the part that goes beyond the existing wire is added and joins it, and a wire drawn entirely over existing wire changes nothing.

### Editing wires

With the **Select** tool (V):

| Action | Result |
|---|---|
| Click a wire | selects that one segment and shows a grip at each end |
| Drag a grip | moves that point; the wire stays straight, and wires joined at the point follow |
| Drag the wire | moves the segment; the wires joined to it stretch, so its connections stay |
| Alt+drag the wire | moves the segment alone; it comes loose from the other wires |
| Press **U**, or right-click → **Select Net** | selects the whole net of the wire on this sheet at once |
| Double-click a wire | selects the connected run of wire up to the next junction, pin or label; double-click again to select the whole net on this sheet |
| Delete | removes the selected segment |
| Point at a wire, pin or label and press **H**, or right-click a wire → **Highlight Net** | highlights the whole net on this sheet in orange: every wire segment, every pin on it, and the net labels, potentials and page references of the same name; the selection stays as it is |

- **Highlight Net** (H) only marks the net, it selects nothing. When the mouse is not on a wire, pin or label, H waits for your next click on one (press H again or Esc to cancel); with the keyboard, move the cursor there with the arrow keys and press Enter. With the mouse outside the sheet (for example from the right-click menu), H takes the selected wire or label. Esc, or your next click anywhere, removes the highlight; so do editing the drawing, switching sheets and starting or stopping the simulation. It also works while the simulation runs.
- The end of a wire on a pin can be dragged off the pin. This disconnects it.
- When you move a part, the wires on its pins come along and get new corners where needed. Labels on a dragged wire move with it. Hold **Alt** while dragging to move the part without its wires.
- **R** during a drag turns the dragged elements and **Shift+M** mirrors them, at once and where they are; releasing places them moved and turned in one undo step.
- Esc during a drag cancels it, the turn included.

### Moving with the mouse, pasting and duplicating

Select one or more elements and press **M** (**Move with Mouse**, also in the right-click menu). The selection now follows the mouse, on the grid, as a light preview. It keeps its distance to the mouse pointer from the moment you pressed M.

- **Click** to place it. This is **one undo step**, the same as dragging it there: the wires on its pins come along.
- **R** turns it and **Shift+M** mirrors it while it follows the mouse; it is still one undo step.
- **Esc** or a **right-click** cancels. Everything stays as it was, and nothing is added to the undo history.
- Without a selection, and while the simulation runs, M does nothing.

**Paste** (Ctrl+V) and **Duplicate** (Ctrl+D) work the same way: the copy follows the mouse until you click, and paste plus placing is one undo step. Esc leaves nothing behind. A pasted copy starts at the mouse pointer; a duplicate starts at the mouse pointer when it is over the sheet, else 2 grid steps right and down of the original.

The part key of the **motor** is **A** ("Antrieb"), since M moves the selection. Settings saved by an older version that still give the motor M get A instead. You can choose other keys in **File → Settings → Settings**, groups **Shortcuts** and **Part shortcuts**.

### Wires in the simulation

Wires are **ideal**: they have no resistance, and the same goes for closed contacts. The simulation result therefore never depends on how a wire is drawn or split into segments. When several wires carry current in parallel, the flow display shares the current evenly among them.

A short circuit, for example a wire straight across a source, draws its current through a small built-in fault resistance (0.1 Ω). The source trips as before and the wires that carried the over-current are marked.

## Keyboard shortcuts

| Key | Action |
|---|---|
| PageUp or Alt+Up | Up one level |
| PageDown | Down one level: into the selected block, else the block under the mouse, else back into the block you came up from |
| Esc | cancel, clear the selection, then up one level |
| Alt+Left / Alt+Right, mouse Back / Forward buttons | Back / Forward |
| Ctrl+F | Find |
| Ctrl+A | Select All: every part, wire, label and graphic of the shown sheet (edit mode; in a text field it selects the text) |
| Ctrl+F4 | Close tab |
| W | Wire tool |
| / | while drawing a wire: switch the corner |
| U | Select Net (the whole net of the selected wire on the sheet) |
| H | Highlight Net: the net under the mouse (else click one); Esc or the next click clears it |
| Alt+drag | move without the attached wires |
| M | Move with Mouse: the selection follows the mouse, a click places it (R turns, Shift+M mirrors, Esc or right-click cancels) |
| Ctrl+V / Ctrl+D | Paste / Duplicate: the copy follows the mouse, a click places it |
| A | place a motor |
| Delete | delete the selection (for a wire: the selected segment) |
| V | Select tool |
| F | Fit the sheet in the view |
| Shift+F | Fit the page (paper) in the view |
| Ctrl+P | Print |
| F6 / Shift+F6 | next / previous pane |

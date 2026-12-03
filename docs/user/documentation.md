# Documenting a project

CircuitSim draws your circuit as a real schematic document: sheets on paper with a frame and a title block, device tags after IEC 81346, net labels and page references between sheets, contact mirrors under the coils, and a bill of materials and a wire list. You can print the document or export it as PDF, SVG or PNG.

To see a finished example, open **File → Open Example → Star-delta (documentation)** (see [The documentation example](#the-documentation-example)).

## Sheets and pages

### Sheet format

Every sheet has a **sheet format**: a paper size with a frame and a title block, or **None**.

- **None**: an endless sheet without paper or frame, as in older projects.
- **A4, A3, A2, A1, A0**, each in portrait or landscape.

New projects and new sheets start as **A3 landscape**. To change the format of new sheets, open **File → Settings → Project Settings**, tab **General**, **Sheet format of new sheets**.

To change the format of the sheet you are on, use either of these:
- **Insert → Sheet → Sheet format**: a dropdown next to **New Sheet**.
- The **Properties** panel with nothing selected: **Sheet format**.

Each change is one undo step.

### Paper, frame and title block

A sheet with a format is drawn on its paper. The area around the paper is the desk, in a darker colour. The frame has a margin of 10 mm on every side. The grid is shown only inside the drawing area, so the margin looks the same all round.

- **Frame:** the drawing area is split into 10 columns (1 to 10) and 6 rows (A to F). The numbers and letters are written in the margin around the frame. The columns are used in cross-references (see [Page references and cross-references](#page-references-and-cross-references)).
- **Title block:** filled in automatically. Its layout is chosen per project, see [Title block layouts](#title-block-layouts).

**Everything stays inside the drawing area.** On a sheet with a format, parts, wires, labels and graphics can only be placed or moved inside the frame, and not on the strips of the compact layout:

- Moving with the mouse (dragging, **M**, pasting and duplicating with Ctrl+V and Ctrl+D) stops at the frame. The status bar then says "Stopped at the frame".
- Wire corners, labels and shapes snap to the nearest point inside the frame.
- A part does not go down outside the frame. The status bar says so while the part hangs over the edge, and a click there is refused.
- Rotating, mirroring, pasting or duplicating that would push something out of the frame is refused, with a message in the status bar. The same applies to script commands.
- Panning stops when the middle of the view reaches the edge of the paper.

Older projects can have elements outside the frame. They load unchanged and are reported in the Messages panel as "Lies outside the frame of sheet ...". You can move them inwards or delete them, but not further out. Sheets without a format (**None**) have no such limits.

**View → Zoom → Fit Page** (Shift+F) zooms to the whole paper. **Fit** (F) zooms to the drawn content.

### Sheet properties

Click an empty part of the sheet so that nothing is selected. The **Properties** panel then shows the sheet:

| Field | Meaning |
|---|---|
| Name | the sheet name, also shown in the title block and on the sheet tab |
| Sheet format | the paper size, see above |
| Frame | the frame that goes with the format (read-only) |
| Circuit | the circuit the sheet shows, for example `0 - 9`; shown in the compact title block |
| Title block | **As the project** (the default), or a layout of its own for this sheet |
| Function (=) | the function aspect of the sheet, for example `SD1` |
| Mounting location (+) | the location aspect of the sheet, for example `CAB1` |
| Custom field | adds your own field to the sheet |

The devices on a sheet take its function and mounting location unless you give them their own.

Below the sheet, the section **Project** shows the title block fields of the whole project, with the buttons **Project Properties...** and **Project Settings...**.

### Project properties

**File → Settings → Project Properties** opens the fields that fill the title block on every sheet: Title, Drawing number, Revision, Company, Address, Customer, Plant, Plant section, Project, Location, Topic, Subject, Author and Checked by. The date is the date the project was last saved. The same dialog holds the **Title block** layout, the **Header strip** checkbox, the **Logo** (**Choose...** and **Remove**) and the **Revisions** table with three rows (index, date, name). Under **Custom title-block fields**, **Add Field** and **Remove Field** edit your own fields. Custom fields are saved with the project, but the title block does not show them yet.

### Title block layouts

The layout of the title block is set for the whole project: in **Project Properties**, or in the **Properties** panel under **Project → Title block**. A single sheet can use another layout: **Title block** in its sheet properties. Each change is one undo step. The layouts are:

| Layout | What it draws |
|---|---|
| **Compact** | a strip 20 mm high across the full width of the frame, at the bottom: company and address; title and sheet name; the revision table (index, date, name; three rows); plant, plant section and project; drawing number and circuit; the page |
| **ISO 7200** | the block of 180 × 40 mm in the bottom right corner, as in earlier versions |
| **None** | no title block; the frame and the zones stay |

With the compact layout you can also switch on the **Header strip**: a strip 10 mm high across the top of the frame with the logo, the topic, the subject and the page. The logo is an image file chosen in Project Properties; it is saved in the project file.

The strips are not part of the drawing area: the zones (columns and rows) divide only the area between them, and nothing can be placed on them. With ISO and None the drawing area is the whole frame.

New projects and the examples use the compact layout. Projects saved before this version open with the ISO 7200 layout, as before, and stay unchanged when saved. Printing and the PDF, SVG and PNG export draw the same layout as the screen. Report pages (BOM, wire list) use the project's layout.

### Drawing on a sheet

**Insert → Drawing** has Line, Polyline, Rectangle, Circle, Arc, Text and Image. These shapes are only drawings: they have no electrical meaning. Use them for notes, boxes around a group of parts or a company logo. Double-click a text (or select it and press F2) to change it.

## Net labels and potentials

The ribbon group **Insert → Labels** has three kinds of labels. Each label has a name, and its point connects like a pin: a wire end, a corner or a point on a wire there is connected to it.

| Label | Look | Connects |
|---|---|---|
| **Net Label** | name with a line under it | to every label with the same name on all sheets of the same block |
| **Page Reference** | name in a flag with an arrow tip | like a net label; also shows where its partners are (see below) |
| **Potential** | a short bar with the name next to it | like a net label, and also to the same potential in every block of the project, for example PE or N |

To place a label:
1. Click **Net Label**, **Page Reference** or **Potential**.
2. Click a wire or a pin.
3. Type the name and press Enter. The list suggests PE, N, L1, L2, L3 and the names already used in the project.

Press **R** to turn the label before you place it. Esc or a right-click returns to the Select tool.

To change a label later:
- Double-click it, or select it and press F2, to edit its name in place.
- In the Properties panel, select a label to change its name, its **Kind** (net label, page reference, potential) and its **Rotation**.

To watch a logic net over time, right-click the label (or any wire of the net) → **Add @NAME to Scope**; the Scope lane follows the net when you rename the label (see *Simulation → Scope and timing diagram*).

The names are case-sensitive: `L+` and `l+` are two different nets. Potentials join only within the same domain, so an electrical PE and a pneumatic PE stay apart.

The circuit check (**Simulation → Check**) reports labels that may be a mistake:
- a label with no wire or pin at its point;
- a net label whose name appears only once (information only);
- a page reference without a partner of the same name;
- one net with two different names, because the names were joined by a wire.

## Page references and cross-references

A document with several sheets needs to show where things continue. CircuitSim writes these cross-references for you and keeps them up to date when you move parts or add sheets.

A location is written as **sheet.column**: `2.4` means sheet 2, column 4 of the frame. The sheet number counts the sheets of the block, starting at 1. On a sheet without a format, the columns are 16 grid units wide.

### Page references

Use a pair of page references with the same name where a wire leaves one sheet and continues on another, for example `L+` on the Power sheet and `L+` on the Control sheet. Next to each flag, CircuitSim writes where its partners are, for example `/2.1`.

### Contact mirror

Below every coil that switches contacts, CircuitSim draws a **contact mirror**: a small table of all contacts of that device. Pushbuttons, switches and protective devices whose device has contacts elsewhere draw it in the same way. The mirror sits below and left of the part's terminals, so the wires that leave the terminals do not cross it; drag it elsewhere if your wiring needs it (see **Moving the texts of a part**).
- There is one column per contact kind: main contacts, normally open (NO) and normally closed (NC). A contact symbol heads each column.
- There is one row per contact: its location and its terminals, for example `1.5 13-14` (sheet 1, column 5, terminals 13 and 14).

Next to every contact, CircuitSim writes where its coil is, for example `/1.3`.

### Jumping to the other end

Double-click a row of a contact mirror, a `/1.3` text next to a contact, or a partner location next to a page reference: the view jumps there and highlights the target. **Back** (Alt+Left, or the mouse's Back button) returns. This works while editing and while the simulation runs.

In the **Project** panel, **Devices** lists each device with all its parts and their sheet.column. Double-click a part to jump to it.

### Hiding or moving a cross-reference

Select a coil or a contact. The Properties panel has a section **Contact mirror** (for a coil) or **Cross-reference** (for a contact):
- **Show contact mirror** (for a coil) or **Show cross-reference** (for a contact): clear it to hide the mirror or the text, tick it to show it again.
- **Offset (grid)** moves it away from the symbol.

You can also drag the mirror or the text, see **Moving the texts of a part** below.

To hide one contact mirror straight on the sheet, click the mirror itself: the part is selected and the mirror gets a frame. Press **Delete**: only the mirror is hidden, the part stays. This is one undo step. **Show contact mirror** in the Properties panel brings it back. The **Delete** button of the ribbon still deletes the selected part.

Some symbols hide their contact mirror unless you ask for it (see **Contact mirror** in [Drawing your own parts](symbol-editor.md)). For such a part, tick **Show contact mirror** to draw its mirror anyway.

When you select a coil, its contact mirror gets a highlight and a dashed line to the coil. A selected contact shows the same for its `/1.3` text. This also happens when you click the mirror or the text.

### Moving the texts of a part

The tag (for example `-Q1`), the other texts of a part (a voltage, a delay), the contact mirror and the `/1.3` text of a contact sit close to the symbol. You can move each of them for one part:
- **Drag a text** with the select tool. Only the text moves, in quarter-grid steps; the part stays where it is. Each drag is one undo step. Esc during the drag cancels it.
- **Click a text** to select its part. With Ctrl or Shift held, a text acts like its part (Ctrl+click adds the part to the selection, a drag moves the part).
- **Right-click a text** for the part's menu. **Reset Label Position** puts the text back at its default place.

A moved text stays with its part: it moves, rotates and mirrors with it and stays upright. Copy, paste and duplicate keep the moved texts. While a moved part is selected, a dashed line joins it to each moved text.

Texts cannot be moved while the simulation runs, and only when the view is zoomed in far enough to show them. Texts inside the symbol (for example the voltage inside a coil) are not dragged; a drag there moves the part. Moved texts are printed and exported where you put them. A moved text may reach past the sheet frame; the frame only limits the parts and wires.

## Device tags

Every device has a **tag** (BMK), for example `Q1`. A coil and its contacts share one tag, wherever they are drawn.

### Tag letters

New parts from the library get tag letters after IEC 81346-2: a contactor coil is **Q**, a timer relay **K**, a lamp **P**, a motor **M**. Tags that do not follow the scheme (one to three letters without I and O, then a number) are allowed. When you type one, CircuitSim shows a note, but it keeps the tag.

### How tags are shown

On the sheet, tags are shown with the prefix sign: `-Q1`. A device can also show its function and mounting location, for example `=SD1+CAB1-Q1`. **File → Settings → Project Settings**, tab **General**, sets this:
- **Show tags with the prefix sign (-Q1)**;
- **Function and location in tags**: **Where they differ from the sheet's** (default), **Always** or **Never**.

### Device data

Select a part that belongs to a device. The **Device** section of the Properties panel shows:
- **Designation**: the tag as it is drawn;
- **Function (=)** and **Mounting location (+)**: leave them empty to use the sheet's. For example, give pushbuttons in the cabinet door the location `DOOR`;
- **Manufacturer**, **Order number** and **Description**: the article data for the bill of materials;
- **Contacts offered**: how many NO, NC and main contacts the article has ("-" = not stated);
- **Contacts used**: how many are drawn, for example "2 NO of 3". When more are drawn than the article offers, the count turns to the warning colour and the circuit check reports it.

**Contacts offered** and **Contacts used** show only for a device that has contacts: a contactor or relay coil, a timer, a pushbutton, a switch or a main switch, and the contacts bound to it. A supply, transformer, lamp or motor has no contacts, so these rows are not shown there. The same goes for **Linked**, the list of the contacts bound to a coil or a pushbutton. A port has no terminal designations.

The contacts of a device are numbered by themselves, in the order they were placed. A contactor, relay or timer gives its auxiliary contacts two-digit numbers: the first digit counts the contacts, the second shows the kind (NO `13-14`, `23-24`, NC `21-22`; a timer NO `17-18`, NC `25-26`). A pushbutton, switch or position switch, and the contacts bound to it, are numbered in order, NO and NC alike: `1-2`, `3-4`, and so on. Main contacts are `1-6`. To use another number, type it in the terminal row of the Properties panel.

On the sheet, a contact or switch shows its tag left of the symbol, with the `/1.3` reference to its coil or pushbutton below it, and its terminal numbers right of the symbol. A mirrored contact has them the other way round.

### Contacts of a switch

A pushbutton, switch or position switch can have **1 to 8 contacts** side by side in one symbol, under one tag. All contacts switch together, so pressing the button opens every NC contact and closes every NO contact at once.
- Select the switch on the sheet and press **+** to add a contact or **-** to remove the last one. A new contact copies the type of the last contact.
- In the Properties panel, **Contacts** sets the number, and one row per contact (**Contact 1**, **Contact 2**, …) sets its type: **NO** (normally open) or **NC** (normally closed).
- The symbol grows to the right by one grid step pair per contact, and the new terminals are numbered on: `1-2`, `3-4`, `5-6`, and so on.
- A contact that is still wired can't be removed. Delete its wires first; the Messages panel names the terminal.

Each change is one undo step. In scripts the commands are `edit.addContact({instance: id})`, `edit.removeContact({instance: id})` and `edit.setContactTypes({instance: id, contacts: 'no,nc,no'})`. The project file stores the list only for a switch whose contacts differ from the library part.

### Renumbering

**Tools → Devices → Renumber** opens **Renumber Devices**:
- **Scope:** **Current sheet** or **Whole block**.
- **Letter codes:** leave empty for all devices, or enter for example `Q, K`.
- **Start number:** the first number for each letter.
- **Tags that change:** a preview such as `Q4 → Q1`.

**Renumber** applies all changes in one undo step. Devices are numbered in reading order: sheet by sheet, then column by column, then from top to bottom. Numbers already held by other devices are skipped. Library blocks and locked blocks are not changed.

### Find and Replace

**Home → Find** (Ctrl+F) opens the find bar. The second row replaces text:
1. Type the text to find in **Find:**, and the new text in **Replace with:**.
2. Tick where to replace: **Tags** (device tags), **Labels** (net labels, page references and potentials) and **Texts** (text drawings).
3. **Replace** changes only the selected result. **Replace All** changes all results in every block you can edit, in one undo step.

The bar shows "Nothing to replace." or the reason when a replacement is refused, for example when a new tag already exists.

## Reports: bill of materials and wire list

CircuitSim builds two reports from the schematic. They are never stored, so they always match the drawing.

**Bill of materials (BOM).** One row per article, with the columns Quantity, Device tags, Part, Manufacturer, Order number and Description. Devices with the same manufacturer and order number are counted together. Devices inside blocks are counted once per placed block, with their path, for example `A1/-K1`. Parts that do not belong to a device (they have no tag) are not listed.

**Wire list.** For each block, one row per connection: from and to as `designation:terminal` (for example `-Q1:A1`), the net name from its labels, and the location as sheet.column.

### Reports as pages

When you print or export the document, the BOM and the wire list follow the sheets as extra pages. They use the project's default sheet format with frame and title block. A long table continues on the next page, and the column headings are repeated. An empty report gives no page. In the Export dialog you can switch the report pages off.

### Reports as Excel or CSV files

**File → Output → Export Reports...**:

| Field | Choices |
|---|---|
| Report | **BOM and wire list**, **BOM** or **Wire list** |
| Format | **Excel workbook (\*.xlsx)** or **CSV file (\*.csv)** |
| BOM grouping | **By article (manufacturer and order number)** or **By part** |
| File | the file to write; **...** to choose it |

An Excel workbook holds both reports on the sheets "BOM" and "Wire list". A CSV file holds one report; it uses semicolons and opens directly in Excel.

## Printing and exporting

The ribbon group **File → Output** has everything to get the document out of CircuitSim.

The document has these pages, in this order:
1. the sheets of the top level (root);
2. the sheets of each block that is placed, once per block, sorted by name (locked blocks are left out);
3. the BOM and the wire list.

Each page is printed 1:1 on its paper, in black on white, with "Page n of N" in the bottom right corner. A sheet without a format is fitted onto an A3 landscape page without a frame.

### Print

**File → Output → Print...** (Ctrl+P) opens the printer dialog. Choose:
- all pages;
- a page range, for example pages 2 to 4;
- the current page: the sheet you are looking at.

The page numbers in the footer stay the numbers of the whole document. If the printer does not have the paper size (for example A3 on an A4 printer), the page is scaled down to fit and turned when that fits better.

### Export

**File → Output → Export...** opens the Export dialog:

| Field | Choices |
|---|---|
| Format | **PDF document**, **SVG drawing** or **PNG image** |
| Pages | **All pages of the document** or **Shown sheet** |
| Include BOM and wire list | adds the report pages after the sheets |
| Resolution | for PNG only, 10 to 1200 dpi |
| File | the file to write |

A PDF holds all pages in one file. SVG and PNG write one file per page, numbered `name-1`, `name-2`, and so on.

The buttons **Export PDF**, **Export SVG** and **Export PNG** in the same group skip the dialog and only ask for the file. Export PDF writes all pages with the reports; Export SVG and Export PNG write the shown sheet.

### Export Reports

See [Reports as Excel or CSV files](#reports-as-excel-or-csv-files).

## The documentation example

**File → Open Example → Star-delta (documentation)** is a complete documented project: a star-delta starter for an 11 kW motor.

- Three A3 landscape sheets: **Power**, **Control** and **Lamps**, all with the function `SD1` and the mounting location `CAB1`.
- A filled title block: title, drawing number, revision, company, customer, plant and checked by.
- Potentials L1, L2, L3, N and PE on the Power sheet, and the page references `L+` and `M-` on every sheet for the 24 V control supply.
- Tags after IEC 81346: contactors Q1 to Q3, timer relay K1, motor M1 (location `FIELD`), pushbuttons and lamps in the door (location `DOOR`).
- Article data for every device, matching the contacts drawn, so the circuit check finds nothing.
- Contact mirrors under the coils and cross-references next to every contact.

Things to try:
- Press **Start Simulation** (Space) and then the start button S1 on the Control sheet: the motor starts in star and switches to delta after the timer. S0 stops it.
- Double-click a row of a contact mirror to jump to that contact; Alt+Left returns.
- **File → Output → Export...** as PDF: you get six pages, the three sheets, the BOM and the wire list.

The other examples (**Latch**, **Star-delta** and **Nested blocks**) are smaller circuits for the simulation.

## Your data folder and the examples

The **data folder** is where your projects live. **File → Open**, **Save As** and the export dialogs start there while no project file is open; once you have opened or saved a project, they start in the folder of your most recent project instead.

Which folder it is:

1. the folder you chose in **File → Settings → Settings**, group **General**, **Data folder** (type a full path or use **Browse...**; leave it empty for the default, which the field shows in grey);
2. in the portable version, the folder **Data** next to CircuitSim.exe;
3. the folder the installer set up;
4. otherwise **CircuitSimulator** in your Documents folder.

The folder is created when it is missing. Choosing another folder does not move any files: copy your projects yourself if you want them in the new place.

**File → Open Example** lists the projects in the subfolder **Examples** of the data folder, sorted by file name, each with its project name (hover over an entry to see the file). Put your own `.csim` files there to have them in the list too; the list is read again each time you open it. When the folder has no projects, the menu offers the twelve examples built into the program. The portable version ships them in **Data\\Examples**.

An example always opens as an untitled copy: **Save** asks for a new file name (starting in the data folder), so the example file itself is never changed.

When a newer version of CircuitSim ships newer examples, the copies in **Examples** that you did not change are replaced by the new ones at the next start. A copy you changed is kept as it is, and an example you deleted does not come back.

### Installing a newer version

Run the Setup of the newer version (or click **Version X available** in the status bar, see [Updates](updates.md)). The Setup finds the installed CircuitSim and upgrades it in place: the program folder, the shortcuts and the install mode stay, and it does not ask for the data folder again. Your settings, your data folder and your projects are kept. If CircuitSim is still running, the Setup asks you to close it first.

# Drawing your own parts

You can add your own parts to a project: a buzzer, a special contactor, a signal tower. You draw the symbol in the **symbol editor**. The part simulates with one of the built-in behaviours, for example like a lamp or like a coil.

This page shows the whole path: create the part, draw it, give it pins, place it and simulate it.

## Example: a buzzer

1. **Insert → Part → New Part...**
2. Name: `Buzzer`. Based on: **Load**. Click OK.
3. The symbol editor opens as a tab, "Symbol: Buzzer". The part already has two pins, X1 and X2, and a plain symbol.
4. On the **Symbol** ribbon tab, choose **Circle** and draw the body of the buzzer between the pins. Add lines with **Line**.
5. Select the circle. On the **Rules** page of the Properties panel, click **Add Rule**. The circle now fills while the buzzer is on. Tick the signal `on` in the **Preview** box below to see it.
6. Save the project (Ctrl+S).
7. In the **Component Browser**, open the group **This project** and click **Buzzer**. Click on the sheet to place it.
8. Wire it to a 24 V source through a pushbutton, and start the simulation (Space). Press the pushbutton: the buzzer turns on.

The sections below explain each step.

## Creating a part

### New Part

Open the **New Part** dialog in one of these ways:
- **Insert → Part → New Part...**
- the **New Part** button (a part with a plus sign) next to the filter field of the Component Browser;
- right-click in the Component Browser or in the Project panel and choose **New Part...**

| Field | Meaning |
|---|---|
| Name | the English name of the part, for example `Buzzer`; the German name can be added later on the Info page |
| Based on | the built-in behaviour the part simulates with (see the table below) |
| Category | `custom` lists the part in the Component Browser under **This project**; you can also pick an existing category |
| Standard | IEC or ANSI: the symbol standard the editor starts with |

OK creates the part in one undo step and opens it in the symbol editor.

| Based on | Behaves like | Pins | Signals for animation |
|---|---|---|---|
| Source | a DC or AC supply with short-circuit trip | DC 2, AC single-phase 3, AC three-phase 5 | `tripped` |
| Earth | the protective earth | 1 | – |
| Transformer | an ideal transformer | 4 or 7 | `tripped` |
| Contact | a contact that follows its device (bind it to a coil) | an even number, at least 2 | `closed` |
| Coil | a relay or contactor coil, also with on-delay or off-delay | 2 | `on`, `output`, `progress` |
| Load | a lamp, buzzer or heater: on from 70 % of its rated voltage | 2 | `on`, `warning` |
| Three-phase motor | a three-phase motor | 3, 4 or 7 | `on`, `speed`, `mode`, `warning` |

The new part starts with the pins, parameters, actions and tag letter of its behaviour.

### Changing an existing part

- **Your own parts:** right-click the part in the Component Browser and choose **Edit Symbol**, or double-click it. In the Project panel, right-click it and choose **Edit Symbol**.
- **Parts of the standard library or of a user library** are read-only. Right-click them in the Component Browser and choose **Edit Copy**: CircuitSim copies the part into your project and opens the copy.
- **Blocks:** **Edit Symbol** also works for a block of your project. The block then gets its own drawn symbol instead of the box from its appearance; its pins are its ports and stay where the appearance puts them. **Use Appearance** on the Symbol page removes the drawn symbol again.

## The symbol editor

The symbol editor opens as a tab next to the sheets. The whole tab is the drawing area with a fine grid (a quarter of the sheet grid); the hint of the active tool is shown below it.

The pages **Symbol**, **Rules**, **Parameters**, **Actions** and **Info** are in the **Properties** panel. The panel always belongs to the tab in front: for a sheet it shows the selected part, wire or label as usual, and for a symbol editor it shows that editor's pages. Switch tabs and the panel switches with them. With several symbol editors open, each has its own pages and keeps the page you had open. The first time a symbol editor opens while the Properties panel is hidden, the panel is shown; if you hide it later, it stays hidden. Show it again with **View → Panels → Properties**.

Every change is one undo step and is saved with the project. There is no separate save for the symbol.

### The Symbol ribbon tab

The **Symbol** tab is shown while the symbol editor has the focus.

| Group | Buttons |
|---|---|
| Tools | **Select**, **Line**, **Polyline**, **Rectangle**, **Circle**, **Arc**, **Text**, **Text Field**, **Pin** |
| Arrange | **Bring to Front**, **Send to Back**, **Bring Forward**, **Send Backward**, **Group**, **Ungroup**, **Fit Bounds** |

How the drawing tools work:
- **Line** and **Rectangle**: drag, or click two points.
- **Polyline**: click the corners; double-click to finish, or click the first corner to close it.
- **Circle**: drag from the centre, or click the centre and a point on the circle.
- **Arc**: click the centre, the start and the end (clockwise).
- **Text**: click and type a fixed text; Enter adds it.
- **Text Field**: click and type a template, for example `{tag}` or `{ratedVoltage} V`. Each placed part fills in its own tag or parameter value. The field suggests the names you can use.

With **Select**: click or drag a box to select; drag to move; drag a corner to resize; double-click a text to edit it; Delete removes the selection. Esc or a right-click in a drawing tool returns to Select.

### Symbol page

- **Standard:** IEC or ANSI. **Copy IEC** starts the ANSI symbol as a copy of the IEC one. Sheets draw the IEC symbol for now.
- **Bounds:** X, Y, Width and Height of the box used to select the part on a sheet. **Fit to Drawing** sets it around all shapes and pins.
- **Selection:** the look of the selected shapes: **Stroke**, **Fill**, **Line width**, **Text size**, **Bold**, the **Text**, and for a pin its **Pin name** and **Terminal designation**. Colours are theme colours, so the symbol looks right in the dark, light and print themes.
- **Contact mirror** (only for a part that drives a device, such as a coil, a switch or an RCD): **Show contact mirror by default** and **Default Position**. See below.
- **Preview:** the symbol in the Dark, Light and Print themes.

### Contact mirror

A part that drives a device (a coil, a pushbutton, a switch, a protective device) gets a contact mirror on the sheet: the table of the contacts of its device. In the symbol editor a dashed box with the sample text `13-14` shows where the mirror goes. Without a place of its own it is centred just below the drawing. The parts of the library put it below and left of their terminals, so the wires that leave the terminals never cross it; a new part of your own starts centred below.

- **Move it:** drag the box with **Select**. Use this when wires run through the part from top to bottom, for example on a 4-pole RCD: put the mirror beside the poles so that no wire crosses it. The top centre of the mirror goes where the top centre of the box is.
- **Back to the default place:** **Default Position** on the Symbol page.
- **Hidden by default:** clear **Show contact mirror by default**, or select the box and press **Delete**. The box stays, greyed out, so you still see where the mirror would go. Placed parts then draw no mirror. For one placed part you can show it anyway: select the part and tick **Show contact mirror** in its Properties.

Each change is one undo step. On every sheet the mirrors of the placed parts follow the new place. A mirror that was dragged on a sheet keeps its offset from the new place.

### Pins

Choose **Pin** and click a grid point to add a pin. Where the behaviour needs pins in pairs (a contact), you click two points and both pins are added together.

Select a pin to set its **Pin name** and **Terminal designation** (for example `13` and `14`). Drag a pin to move it. On every sheet where the part is placed, the wires follow the moved pin.

The number of pins must fit the behaviour (see the table above): a load always has 2 pins, a contact an even number. A change that breaks the rule is refused, and CircuitSim tells you why.

### Rules page: animation

A rule makes a shape react to the part's signals while the simulation runs. Select one shape or group, then:
- **Add Rule** adds a state rule: the fill turns lamp-coloured while the first signal (for example `on`) is true. **Remove Rule** deletes the selected rule.
- **Kind:**
  - **State**: a list of states; the first matching one sets the value. A state is a **Signal**, a **Test** (is on, is off, =, >, <), a **Compare** value and the **Value** to use.
  - **Proportional**: value = **Base** + **Factor** × signal, for example a pointer that follows the speed.
  - **Rate**: the value changes by **Factor** × signal per second, for example a turning motor shaft.
- **Property:** Visible, Opacity, Stroke, Fill, Offset, Rotation, Scale or Dash offset.
- **Transition**, **Leaving** and **Easing:** how long the change takes when a state is entered and left, and whether it runs linear or eases in and out.

The **Preview** below shows the symbol with its rules. Set the signal values there by hand; no simulation is needed. **Restart** starts the preview's time over.

### Parameters, Actions and Info pages

- **Parameters** lists the parameters of the part (Key, Label, Default, Unit, Exposure). **Edit Parameters...** opens the table to change defaults, labels, units, ranges, choices and exposure. Only keys the behaviour reads can be used; the page lists them.
- **Actions** lists what the user can operate on the part: Key, Label (English), Label (German), Required, Exposure and Default binding, for example `mouse`, `mouse toggle`, `key F5` or `device`. **Add Action** and **Remove Action** edit the list.
- **Info** has the names and descriptions in English and German, the **Category** and its names, the **Tag letter** (for example `P` for a lamp; empty means the part starts without a tag) and **Drives** (what drives the part's device, such as a coil's output). **Export to Library...** writes the part into a library file, so other projects can use it.

## Placing the part

Your parts are listed in the **Component Browser** in the group **This project** (or in the category you chose). Type part of the name into the filter field (shortcut `/`) to find it quickly.

- Click the tile, then click on the sheet to place the part. Or drag the tile onto the sheet.
- The part gets the next free tag with its tag letter, for example `P2`.
- Its parameters, such as the rated voltage, are set per placed part in the Properties panel, as for any other part.

## Simulating the part

A part you drew simulates exactly like the built-in part with the same behaviour. A buzzer based on **Load** turns on when it gets at least 70 % of its rated voltage, and shows a warning when the voltage is too high. Its rules animate the symbol from these signals.

A part based on **Contact** follows the device it is bound to: bind it to a coil with the **Bind** tool (Home → Tools), as for the built-in contacts.

If the part does not react, check:
- that its pins are connected (an unconnected pin shows in the Messages panel when you run **Simulation → Check**);
- that the rule reads a signal the behaviour sets (see the table above).

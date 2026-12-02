# Logic circuits

A short guide to the logic domain of CircuitSim. The documentation site (repository *CircuitSimulatorDocumentation*) has full tutorials; the matching pages are named at the end of each section.

## Logic parts

The component browser has the category **Logic** with four groups:

- **Gates**: AND, OR, NAND, NOR (2 to 8 inputs), XOR and NOT.
- **Operating and display**: logic switch and button, constants (bit, integer, real), clock generators, indicator and numeric displays.
- **Inputs and outputs**: digital input and output 24 V DC, relay output, analog input and output 0–10 V. They connect the logic to the electrical circuit.
- **Function blocks**: the IEC 61131-3 blocks TON, TOF, TP, CTU, CTD, SR, RS, R_TRIG, F_TRIG, compare blocks, arithmetic and type conversions (32 blocks).

Logic parts are wired like other parts. A logic wire carries a bit, an integer or a real number. An open input reads 0. The tooltip of a timer, counter, flip-flop, edge, clock or gate tile shows its [signal preview](#signal-preview).

### Number of gate inputs

AND, OR, NAND and NOR are each one part with 2 to 8 inputs. A new gate has 2. To change the number of inputs:

- select the gate on the sheet and press **+** or **-**. Each key press adds or removes one input at the bottom of the symbol;
- or set **Inputs** in the Properties panel.

The symbol grows or shrinks with the inputs. IN1, IN2 and OUT keep their place and their wires. You cannot remove an input while a wire, a net name or another pin is on it; the Messages panel names the input. Remove the wire first. Every change can be undone.

With several parts selected, + and - change all of them at once: gates get an input, pushbuttons and switches get a contact. XOR and NOT have a fixed number of inputs.

Older versions of the library had separate gates with 3 and 4 inputs. Projects that contain them still open and simulate as before, and these gates also take + and -.

Docs site: *Reference → Logic parts*; *Tutorials → Logic circuits*.

## Signal types on wires

A logic wire takes the signal type of the first logic pin it connects to: bit, integer or real. A wire that touches no logic pin yet has no type. Each type has its own line style, so you can tell the nets apart while you edit:

| Type | Default line | Default colour (light / dark theme) |
|---|---|---|
| Bit | solid, 1.4 px | teal / cyan |
| Integer | dashed, 1.8 px | dark orange / orange |
| Real | dash-dot, 1.8 px | violet / light violet |

CircuitSim refuses an edit that would join logic nets of different types, and the Messages panel names the two pins and their types. This holds for drawing a wire, placing, moving and pasting parts, net names and potentials, and changing the number of contacts or gate inputs. While you draw a wire, the preview has the style of the start pin's type; over a pin of another type the connection ring turns into a crossed-out ring in the warning colour. A click there is refused; the wire stays open, so you can draw on or press Esc.

Projects saved by older versions may contain a net that already mixes types. They still open. You can edit such a net, but you cannot add a pin of a further type to it. The compile check still reports the mixed net.

To change the colour, width or line pattern of a type, open **File → Settings → Settings**, group **Wire styles**. Each type has three rows:

- **colour**: `#rrggbb`, or empty for the theme's colour (shown in grey). The button next to the field opens a colour picker.
- **line width** in pixels at 100 % zoom, 0.5 to 6.
- **line pattern**: Solid, Dashed, Dotted or Dash-dot.

Changes show at once on every open sheet.

## Values and colours

While the simulation runs, logic wires show their value by colour: green for 1, blue for 0, purple for numbers, orange for X (undefined) and grey for Z (open). The width and line pattern of the signal type stay; a Z wire is drawn dashed in grey. The **Legend** on the Simulation tab explains the colours. A numeric display shows an integer or real value.

X comes, for example, from a division by zero or from two outputs that drive one wire with different values. The Messages panel names the cause.

Docs site: *Tutorials → Logic circuits*.

## Timers, counters and flip-flops

TON, TOF and TP have a preset time **PT**; CTU and CTD have a preset value **PV**. Both are tunable while the simulation runs. The output **ET** or **CV** shows the elapsed time or the count. Add the pins to the Scope to see a timing diagram.

### Signal preview

To see what a block does before you place it, hover its tile in the component browser: the tooltip shows a small timing diagram, inputs above and outputs below, over one second. The Properties panel shows the same diagram under **Signal preview** when you select the block on the sheet. CircuitSim makes each diagram by simulating the block itself with a fixed sample input, so it always matches how the block behaves. The diagram follows the light or dark theme.

The sample inputs use their own settings, not those of your part:

| Block | Sample |
|---|---|
| TON | PT 0.3 s. IN is on from 0.1 to 0.6 s: Q rises at 0.4 s and falls with IN. A second pulse of 0.15 s is shorter than PT and gives no output. |
| TOF | PT 0.3 s. Q rises with IN and falls 0.3 s after IN's last fall; a short off-time in between does not reset it. |
| TP | PT 0.3 s. Each rise of IN starts a pulse of 0.3 s; a rise during a pulse is ignored. |
| CTU, CTD | PV 3. CTU counts five pulses on CU and is reset by R; CTD is loaded with LD and counts down to 0. |
| SR, RS | Set, reset, then both inputs on together: SR stays set, RS stays reset. |
| R_TRIG, F_TRIG | CLK on from 0.2 to 0.6 s: a pulse one step long at the rise or the fall. |
| Clock | Period 0.2 s, duty 50 %. With enable: it runs while EN is on. |
| AND, OR, XOR, NAND, NOR, NOT | The inputs count through 00, 01, 10, 11 (NOT: 0, 1). A gate with more inputs shows the two-input version. |

Compare blocks, arithmetic, conversions, constants, switches, displays and the inputs and outputs have no preview: their outputs follow the input values, not the time.

Docs site: *Tutorials → IEC function blocks*.

## Logic and the control circuit

A **digital input 24 V DC** reads a voltage of the electrical circuit and gives a bit. A **digital output 24 V DC** or a **relay output** switches the electrical circuit from a bit. The example *Logic-controlled contactor (3~ motor)* switches a motor contactor from logic: pushbuttons on digital inputs, a reset-dominant RS flip-flop for the self-holding, and digital outputs for the coil and a lamp.

Docs site: *Tutorials → Connecting logic to the control circuit*.

## Examples

*File → Open Example* has five logic examples: *Logic gates (truth table)*, *Counter (CTU)*, *Traffic light*, *Logic-controlled contactor (3~ motor)* and *Star-delta starter with logic timers (3~ motor)*. Each has an embedded test (see [Scripts and tests](scripts.md)).

Docs site: *Getting started → Examples and saving*.

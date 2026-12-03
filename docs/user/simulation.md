# Simulating a circuit

A short guide to the simulation features of CircuitSim. The documentation site (repository *CircuitSimulatorDocumentation*) has full tutorials; the matching pages are named at the end of each section.

## Time control

- **Start / Stop Simulation** (Space) switches between edit mode and simulation mode. Stop discards the live state.
- **Pause** (Ctrl+Space) and **Single Step** (F10, while paused) control the run; **Speed** sets real time, slow motion or *As fast as possible*.
- **Run Until** runs to a time or until a signal has a value, then pauses.

Docs site: *Tutorials → Running a simulation* (Pause, single step and speed; Run Until).

## Pause When

**Pause When** keeps a list of conditions that pause the run on the step where they come true, like breakpoints: a signal and a value (for example `Q1.output` = `true`), or **On a protection trip**. The status bar names the condition, for example *Simulation (paused at condition: Q0 tripped)*. The list belongs to the open project and stays across runs.

Docs site: *Tutorials → Running a simulation → Pause When*.

## Snapshots

While paused, **Take Snapshot** keeps the simulation state; **Restore Snapshot** goes back to it, and cuts the recording, the messages and the stimulus log to that time. A run keeps up to 20 snapshots; Stop discards them.

Docs site: *Tutorials → Running a simulation → Snapshots*.

## Changing values while running

Tunable parameters (for example the load of a motor, the current setting of a motor protection switch, a supply voltage, a resistance) stay editable in the Properties panel while the simulation runs; the document does not change. Adjustable actions such as the wiper of a potentiometer are set with the spin box, the mouse wheel over the symbol or a key pair. Where such an action starts is set in edit mode with the Properties row *… at start* (`edit.setAnalogValue`, an undo step, saved with the project). Right-clicking a part while the simulation runs lists its actions by name: a pushbutton action is pressed briefly, a switch action toggles, also without a binding (for example the test button of an RCD).

Docs site: *Tutorials → Running a simulation → Changing values while running*.

## What operates a part

The **Actions** section of the Properties panel says, per action, what operates it: **Mouse** (the left button on the symbol), **Key** (a keyboard key), or the **linked device**. The last one reads **Linked device (K1)** when the part is linked to device K1: the action is on while K1 is switched on, so a contact switches when the coil of K1 picks up. A help line under the rows says the same. On a part that is not linked to any device it reads **Device (not linked)**, and the circuit check warns (*Device source without a linked device*): link the part under **Bound to** or give it the device's tag. The linked device is not offered on a part that drives its own device (a coil, a pushbutton), because the action would follow itself, nor for an adjustable value such as a potentiometer wiper.

## Scope and timing diagram

Every signal of the parts is recorded from the start of a run. The **Scope** panel shows chosen signals as lanes over time (right-click a part → **Add to Scope**), with a time window, Follow, and two cursors for measuring Δt. **Export Scope** writes the diagram as SVG/PNG or the values as CSV; the lanes are saved with the project; changing them marks the project as changed.

- **What the Scope shows:** logic signals (the pins of logic parts: bits as bars, numbers as a line) and the on/off and choice signals of parts, such as `K1.output`, `Q0.tripped` or `M1.mode`. Analog values, such as a voltage (a potential like 230 V AC), a current, a measured power or an instrument's reading, cannot be shown in the Scope yet: **Add to Scope** does not offer them, and adding one by name reports *The Scope cannot show …*. Read them in the Properties panel or the tooltip instead.
- **Nets:** right-click a wire or a net label of a logic net → **Add @… to Scope**, in edit mode and while simulating. The lane is named after the net: `@CLK` for a net with the net label CLK, `@#17` (the number of one of its wires) for a net without a net label. When you rename the net label, or place one on the net later, the lane takes the new name and keeps its recording. Power nets (a potential such as 230 V) cannot be shown yet. A net in a block is written with its path, e.g. `A1/@CLK`; scripts and the command line take the same notation.
- **Selected wire:** while simulating, a click on a wire or a label selects it (it cannot be changed then). The Scope then highlights the lane of its net, in the lane list (bold, tinted) and in the diagram; the exports are not tinted. Selecting the wire in edit mode does the same.
- **Older projects:** a project saved with such a lane still opens. The lane is not shown, the Messages panel names it once (info), and it stays in the file; **Clear Scope** removes it.

- **Zoom:** Ctrl+mouse wheel over the diagram zooms the time axis around the time under the mouse (down to 10 ms, out to the whole recording) and turns Follow off; the mouse wheel alone scrolls. The window list then shows **Custom (…)** with the zoomed width. **Show All** (Ctrl+0, also in the diagram's right-click menu) shows the whole recording again.
- **Δt and frequency:** with both cursors set (click, Shift+click) the diagram draws a dimension arrow between them with **Δt** and **1/Δt** in Hz or kHz; the readout above shows the same, and the SVG/PNG export contains the arrow.
- **Alias:** select a lane in the list and press F2 (or double-click its name) to give it a name of your own, e.g. "Main contactor". The diagram, the CSV header and the SVG/PNG use it; the tooltip still shows the signal. An empty name brings the signal name back. The alias is saved with the project, and setting it can be undone (Ctrl+Z).

From the command line, `CircuitSimCli --signals ... --export-timing file.svg --trace file.csv` does the same for a whole stimulus run.

Docs site: *Tutorials → Scope and timing diagram*; *Reference → Command line*; *Reference → Commands*.

## Measurements and power

Resistors, inductors and capacitors are computed with complex impedance in steady state. Voltmeter, ammeter, wattmeter 1~ and multimeter show their reading on the symbol. Every part that takes power shows P, Q, S and cos φ in its tooltip and in the **Power** group of the Properties panel; the same values are signals (`M1.p`, `M1.q`, `M1.s`, `M1.pf`, `R1.u`, `M1.i`). The **Phasors** panel draws the voltages and currents of the selected part or wire as arrows; a wire stands for its whole net across sheets and closed contacts.

Docs site: *Tutorials → AC measurement, power and phasors*; *Reference → Signals and measurements*.

## Supplies and signal sources

The mains 3/N/PE and 1/N/PE, the DC supply, the transformers and the power supply feed a circuit. All of them share one reference: the N of the mains, the M of a DC supply and earth (PE) are the same earthed 0 V. A **Signal source** (category *Sources*) feeds a single potential into its net without a supply part: set *Potential* to L1, L2 or L3 (230 V to N at 0°, −120° and +120°, 50 Hz), N, PE, L+ (24 V DC) or M (0 V). The voltages and the frequency are properties of the part. It has no device tag; the symbol shows the potential. A lamp between a signal source L1 and a signal source N lights up, so a control circuit can be drawn without its feed.

Do not wire a signal source to a net another source already feeds. The ERC warns about a signal source on the same net as a supply, a transformer secondary or a power supply output (*Signal source on a supplied net*), and about two signal sources with different potentials on one net (*Signal sources of different potentials joined*). Even a matching potential fights: a mains 3/N/PE at 400 V gives 230.9 V per phase, a signal source 230 V, so current circulates between them. Both warnings can be set to Off under the ERC settings.

## Protection devices

MCBs (curve B/C), fuses, RCDs, motor protection switches (with setting ranges) and the thermal overload relay trip as real ones do: thermally on overload, magnetically on a short circuit, or on residual current. MCBs, motor protection switches and RCDs start switched off; click them to switch on. After a thermal trip a device switches on again only once it has cooled down. The Messages panel says which release tripped and at what current.

Docs site: *Tutorials → Protection devices*; *Reference → Standard parts → Protection*.

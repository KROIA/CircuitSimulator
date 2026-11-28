# Logic circuits

A short guide to the logic domain of CircuitSim. The documentation site (repository *CircuitSimulatorDocumentation*) has full tutorials; the matching pages are named at the end of each section.

## Logic parts

The component browser has the category **Logic** with four groups:

- **Gates**: AND, OR, NAND, NOR (2 to 4 inputs), XOR and NOT.
- **Operating and display**: logic switch and button, constants (bit, integer, real), clock generators, indicator and numeric displays.
- **Inputs and outputs**: digital input and output 24 V DC, relay output, analog input and output 0–10 V. They connect the logic to the electrical circuit.
- **Function blocks**: the IEC 61131-3 blocks TON, TOF, TP, CTU, CTD, SR, RS, R_TRIG, F_TRIG, compare blocks, arithmetic and type conversions (32 blocks).

Logic parts are wired like other parts. A logic wire carries a bit, an integer or a real number. An open input reads 0.

Docs site: *Reference → Logic parts*; *Tutorials → Logic circuits*.

## Values and colours

While the simulation runs, logic wires show their value by colour: green for 1, blue for 0, purple for numbers, orange for X (undefined) and grey for Z (open). The **Legend** on the Simulation tab explains the colours. A numeric display shows an integer or real value.

X comes, for example, from a division by zero or from two outputs that drive one wire with different values. The Messages panel names the cause.

Docs site: *Tutorials → Logic circuits*.

## Timers, counters and flip-flops

TON, TOF and TP have a preset time **PT**; CTU and CTD have a preset value **PV**. Both are tunable while the simulation runs. The output **ET** or **CV** shows the elapsed time or the count. Add the pins to the Scope to see a timing diagram.

Docs site: *Tutorials → IEC function blocks*.

## Logic and the control circuit

A **digital input 24 V DC** reads a voltage of the electrical circuit and gives a bit. A **digital output 24 V DC** or a **relay output** switches the electrical circuit from a bit. The example *Logic-controlled contactor (3~ motor)* switches a motor contactor from logic: pushbuttons on digital inputs, a reset-dominant RS flip-flop for the self-holding, and digital outputs for the coil and a lamp.

Docs site: *Tutorials → Connecting logic to the control circuit*.

## Examples

*File → Open Example* has five logic examples: *Logic gates (truth table)*, *Counter (CTU)*, *Traffic light*, *Logic-controlled contactor (3~ motor)* and *Star-delta starter with logic timers (3~ motor)*. Each has an embedded test (see [Scripts and tests](scripts.md)).

Docs site: *Getting started → Examples and saving*.

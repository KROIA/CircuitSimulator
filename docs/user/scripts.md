# Scripts and tests

A short guide to scripting in CircuitSim. The documentation site (repository *CircuitSimulatorDocumentation*) has full tutorials; the matching pages are named at the end of each section.

## Macros in the Scripts panel

**Tools → Automation → Scripts** opens the Scripts panel. A script is JavaScript. Every command is a method with the same name, and each method takes one object with named arguments, for example `edit.setParameter({instance: id, key: 'colour', value: '#e03131'})`. `log(text)` writes to the Output tab.

- **Check** compiles the script; **Run** runs it; **Dry run** only records the calls that would change something (tab **Calls**); **Debug** stops before the first statement and has Step, Next call and Continue.
- One run is one undo step (*Run Script*).
- The **API** tab lists every method with its arguments as TypeScript declarations.
- Scripts run in a sandbox: they can only call CircuitSim methods. Macros cannot open dialogs or run tests.
- **File → Settings → Settings**, group **Scripts**, controls whether scripts may run and which methods they may call.

Docs site: *Tutorials → Automation with scripts*; *Reference → Script API*.

## Command palette

**Ctrl+Shift+P** opens the command palette. Type part of a command name and press Enter to run it. `@K3` jumps to a device, `+indicator` places a part.

Docs site: *Tutorials → Automation with scripts → Run a command by name*.

## Test scripts

A test script checks a circuit: it presses buttons, lets time pass and checks signals, for example:

```js
test.name('Start and stop');
set('S1.switchManual', true);
waitUntil('Q1.output', true, 0.017, {label: 'S1 starts Q1', points: 2});
test.expect('M1.on', true, {label: 'M1 runs'});
```

Tests can be embedded in the project. **Tools → Automation → Tests** opens the Tests panel. **Run All** runs every test on a private copy of the project. **Run Visibly** runs the selected test, then replays what it operated in your own simulation, so you can watch it. When you operate the circuit yourself while the simulation records, **Add from Recording...** turns the recording into a test; **Save as Test Script** (Simulation tab, group **Recording**) writes it to a `.test.js` file. The helpers `press`, `set`, `wait`, `waitUntil` and `value` exist in test scripts and with `CircuitSimCli --script`, not in the Scripts panel.

Docs site: *Tutorials → Test scripts*.

## Command line

`CircuitSimCli` runs scripts and tests without a window:

- `--script file.js` runs a script on a copy of the project, or on a new empty project when you give no `--project`; add `--allow-files` to let it write files.

As in the window, `edit.place({definition: 'Indicator', x: 20, y: 20})` places any part of the standard library by its English name or id, also when the project does not contain it yet; the part is added to the project. A part of the project comes first when the project has one of the same name.
- `--test <file.test.js | test name | all>` runs a test script or the tests embedded in the project.
- `--grade <test.js> --submissions <folder or pattern> --report <file.xlsx or file.csv>` runs one test script against many student projects and writes a report with checks, points and score per file.

Docs site: *Reference → Command line*; *Tutorials → Grading student solutions*.

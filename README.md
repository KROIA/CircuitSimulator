# CircuitSimulator

A simulator for electrical control circuits: draw a schematic, then operate it live.

## User guide

- [Blocks](docs/user/blocks.md): hierarchical blocks, ports, parameters, buses, libraries, navigation, Find, and drawing and editing wires.
- [Documenting a project](docs/user/documentation.md): sheets with frame and title block, net labels and potentials, page references and contact mirrors, device tags, renumbering, BOM and wire list, printing and export.
- [Drawing your own parts](docs/user/symbol-editor.md): New Part, the symbol editor, pins and animation rules, placing and simulating the part.
- [Logic circuits](docs/user/logic.md): logic parts, values and wire colours, IEC function blocks, digital and analog inputs and outputs, the logic examples.
- [Simulating a circuit](docs/user/simulation.md): time control, Run Until, Pause When, snapshots, changing values while running, the Scope and timing diagram, measurements, power and phasors, protection devices.
- [Scripts and tests](docs/user/scripts.md): macros in the Scripts panel, the command palette, test scripts and the Tests panel, scripts, tests and grading on the command line.
- [Updates](docs/user/updates.md): the update check at every start, the update button at the top right, installing an update, the settings.

## Building the installer / releasing

Developer notes (Windows; needs Visual Studio 2022 with C++, CMake, Qt 6 under `C:\Qt`, Git).

- **Portable folder:** `tools\make_portable.bat [<preset>]` (default `x64-Release`) builds the programs and writes `build\portable\<preset>\CircuitSim-<version>\` and its `.zip`. The folder has the `portable` marker (settings, autosaves and logs stay in the folder) and the example projects in `Data\Examples\`.
- **Installer:** `tools\make_installer.bat [<preset>]` runs make_portable, then Inno Setup 6 compiles `tools\installer\CircuitSimulator.iss` into `build\installer\CircuitSim-Setup-<version>.exe`. Next to it, it writes the checksum `CircuitSim-Setup-<version>.exe.sha256` (one line: the SHA-256 in hex, two spaces, the file name, as `sha256sum` writes it). Install Inno Setup once with `winget install --id JRSoftware.InnoSetup -e --scope user`. The script finds `ISCC.exe` on PATH, in `%LOCALAPPDATA%\Programs\Inno Setup 6` or in Program Files (or set `ISCC` to its full path). The version is `LIBRARY_VERSION` in `CMakeLists.txt`. Use a preset without profiling.
- **What the installer does:** it installs the portable folder without the `portable` marker and without `Data`, per user (`%LOCALAPPDATA%\Programs\CircuitSimulator`) or, chosen by an administrator, for all users (`Program Files\CircuitSimulator`). The "Data folder" page writes `HKCU\Software\CircuitSimulator\DataFolder`; the app copies the examples to `<data folder>\Examples` at its start and keeps the ones you changed. A newer Setup upgrades in place: same program folder, install mode, shortcuts and one uninstall entry; it removes files older versions shipped (`[InstallDelete]`) and asks to close a running Circuit Simulator. The uninstaller removes the program, the shortcuts and the file association; it keeps the data folder, the examples and the registry value.
- **Silent install** (tests, deployment): `CircuitSim-Setup-<version>.exe /VERYSILENT /SUPPRESSMSGBOXES /DIR="<program folder>" /TASKS="" /DATAFOLDER="<data folder>"`. Tasks: `desktopicon`, `assoc` (the `.csim` association). Uninstall: `"<program folder>\unins000.exe" /VERYSILENT /SUPPRESSMSGBOXES`.
- **Release:** set `LIBRARY_VERSION`, commit, then push a tag `v<version>` (for example `v0.3.0`). The GitHub Actions workflow `.github/workflows/release.yml` builds Release, runs CoreTests, builds the installer and the portable zip and attaches both to the GitHub release of the tag. It fails when the tag does not match `LIBRARY_VERSION`. **The release must have the Setup and its checksum as assets** (the workflow attaches both): `CircuitSim-Setup-<version>.exe` and `CircuitSim-Setup-<version>.exe.sha256`. The app's update check (T-223) looks at `https://api.github.com/repos/KROIA/CircuitSimulator/releases/latest`; an installed app downloads the Setup, refuses it when the `.sha256` asset is missing or does not match, else runs it with `/SILENT /CLOSEAPPLICATIONS /RELAUNCH` and quits; `/RELAUNCH` (T-237) makes the Setup start the new app when it is done. A portable app opens the release page. A release marked pre-release, or a tag with a suffix (`v0.7.0-rc1`), is never offered. The tag is the version: `v<major>.<minor>.<patch>`. Before a release, run the manual upgrade test `tools\installer\UPGRADE_TEST.md` (previous release to the new Setup) on a test machine. "Run workflow" on the Actions tab is a dry run: the files are only uploaded as workflow artifacts. The workflow pins the user's libraries (QtLLM, ScriptHost, ...) to known-good commits (see the comment at its top); update those commits to ship newer library versions.

## Licence

Circuit Simulator is free software under the MIT licence, see [LICENSE](LICENSE). The licences of the bundled third-party components are listed in the `licenses` folder of the portable folder (`licenses/README.txt`).

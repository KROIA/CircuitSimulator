# Manual upgrade test: 0.5.1 → 0.6.0 (T-222)

Run this before every release that ships a new Setup, from the previous release to the new one. Use a test machine
or a VM snapshot, never a development machine: the test installs and uninstalls the app and writes
`HKCU\Software\CircuitSimulator`.

What it checks: a newer Setup upgrades in place (same AppId, same folder, one uninstall entry, shortcuts kept), the
example a user changed is kept, stale files of the old version are removed, a running app is detected, and the
settings are kept.

## Inputs

- `CircuitSim-Setup-0.5.1.exe` (the previous release, from the GitHub release `v0.5.1`).
- `CircuitSim-Setup-0.6.0.exe` (the new one): set `LIBRARY_VERSION` to `0.6.0`, run `tools\make_installer.bat`,
  take it from `build\installer\`.

## Steps

1. **Clean start.** Settings > Apps shows no "Circuit Simulator". If it does, uninstall it. Delete
   `HKCU\Software\CircuitSimulator` and the old data folder only on a test machine.
2. **Install 0.5.1.** Run `CircuitSim-Setup-0.5.1.exe`. Choose per user (the default). Keep the default program folder
   (`%LOCALAPPDATA%\Programs\CircuitSimulator`) and the default data folder (`Documents\CircuitSimulator`). Tick
   "Create a desktop shortcut" and "Open .csim project files with Circuit Simulator". Finish.
3. **Note the state of 0.5.1.**
   - `%LOCALAPPDATA%\Programs\CircuitSimulator\styles\qmodernwindowsstyle.dll` exists.
   - The Start menu entry and the desktop shortcut "Circuit Simulator" exist.
4. **Start 0.5.1 once and change a setting.** Settings: change the language or the interface scale. Close the app.
5. **Change an example.** Open `Documents\CircuitSimulator\Examples\latch.csim` in a text editor. Change a text, for
   example a label, and save. Note the change. Also delete `nested.csim` from the folder.
6. **Start 0.5.1 again and leave it running.**
7. **Install 0.6.0 while the app runs.** Run `CircuitSim-Setup-0.6.0.exe`.
   - [ ] Setup says Circuit Simulator is running and asks you to close it (the AppMutex). Choose Cancel or Retry.
     It must not install over the running program.
   - [ ] Close the app, then choose Retry or run Setup again.
   - [ ] The wizard skips the program folder and data folder pages. The install mode is the previous one (per user):
     either Setup does not ask, or it preselects that mode.
   - [ ] "Ready to Install" shows the folder `%LOCALAPPDATA%\Programs\CircuitSimulator`.
   - Finish the install. Tick "Launch Circuit Simulator" on the last page.
8. **Check the result.**
   - [ ] **Same folder.** The program is in `%LOCALAPPDATA%\Programs\CircuitSimulator`, and there is no second
     install folder. The About dialog shows 0.6.0.
   - [ ] **One uninstall entry.** Settings > Apps lists "Circuit Simulator 0.6.0" once. No 0.5.1 entry is left. The
     registry has only one key `...\Uninstall\{A6F29F5E-FE14-4EB3-8505-8D894BB58D7C}_is1` (under HKCU for a per-user
     install).
   - [ ] **Shortcuts kept.** The Start menu entry and the desktop shortcut still exist and start 0.6.0.
   - [ ] **Association kept.** Double-clicking a `.csim` file opens it in 0.6.0.
   - [ ] **Changed example kept.** `Examples\latch.csim` still has your change from step 5.
   - [ ] **Deleted example stays deleted.** `Examples\nested.csim` is not back.
   - [ ] **New examples added.** The new examples, for example `logic-gates.csim`, are in `Examples`. The other
     examples you did not change match the new version.
   - [ ] **Stale files removed.** `%LOCALAPPDATA%\Programs\CircuitSimulator\styles` is gone.
     `licenses\README.txt` names 0.6.0.
   - [ ] **Settings kept.** The language or scale from step 4 is still set. The settings live in the user folder
     (`%LOCALAPPDATA%\CircuitSim`), not in the program folder. `HKCU\Software\CircuitSimulator\DataFolder` still names
     the data folder.
   - [ ] **The app runs normally.** Open an example and start a simulation. The theme is Fusion in light and dark.
9. **Upgrade again with the same Setup** (a repair). Run `CircuitSim-Setup-0.6.0.exe` again. Expect the same checks as
   step 8: still one entry, and `latch.csim` still has your change.
10. **Uninstall.** Use Settings > Apps > Circuit Simulator > Uninstall.
    - [ ] The program folder and the shortcuts are gone.
    - [ ] The data folder, the examples and `HKCU\Software\CircuitSimulator\DataFolder` are kept.

## All users (optional, needs an administrator)

Repeat steps 2–8 with "Install for all users" in step 2. Upgrading must keep that mode: the folder is
`C:\Program Files\CircuitSimulator`, and the uninstall entry is under HKLM. Then also check:

- `%ProgramData%\CircuitSimulator\Examples` has the new templates.
- With a second Windows user signed in and the app running in their session, Setup also reports the running app
  (the `Global\CircuitSimulatorAppMutex`).

## Silent upgrade (the update check, T-223)

`CircuitSim-Setup-0.6.0.exe /SILENT /CLOSEAPPLICATIONS` over 0.5.1, with the app closed. Expect the same results as
step 8, and no wizard pages. With the app running and `/SUPPRESSMSGBOXES`, Setup must not install over it: it stops
at the running-app check. Note what happens, for T-223.

## Relaunch after the update (T-237, from the second release with T-237 on)

The app passes `/RELAUNCH` since T-237; an older app (0.6.x) does not, so its update does not start the new version.

1. With the app closed, run `CircuitSim-Setup-<new>.exe /SILENT /CLOSEAPPLICATIONS /RELAUNCH` over the previous
   release (per user).
   - [ ] No wizard pages; when Setup is done, the new CircuitSim starts by itself, as the signed-in user, and its About
     dialog shows the new version.
   - [ ] For an all-users install (Setup elevated): the started CircuitSim is not elevated (Task Manager, Details,
     column "Elevated": No).
2. Run `CircuitSim-Setup-<new>.exe /SILENT /CLOSEAPPLICATIONS` (without `/RELAUNCH`).
   - [ ] Nothing starts after the install.
3. Run `CircuitSim-Setup-<new>.exe` normally (the wizard).
   - [ ] The last page offers "Launch Circuit Simulator", unticked. Finish without ticking it: nothing starts.
4. **In the app** (a release that is older than the newest GitHub release): start it with the update check on.
   - [ ] A few seconds after the start, the green update button shows at the top right, right of the ribbon tabs, in
     the light and the dark theme. Its tooltip names the new and the installed version.
   - [ ] Click it: the save prompt (with changes), the progress window and the ring on the button, then the app closes,
     Setup runs without pages, and the new version starts by itself.
   - [ ] With a saved project open (T-238): the relaunched version opens the same file. Start the app once more: it
     starts without that project (the reopen happens once only).
   - [ ] Start the app again: the button stays hidden (up to date). Without network: no message, the button stays
     hidden.

Record the result (date, versions, pass or fail per check) in the release notes of the task.

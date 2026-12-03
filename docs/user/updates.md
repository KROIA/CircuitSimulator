# Updates

CircuitSim checks for a newer version every time it starts, a few seconds after the window opens. It asks GitHub for the latest release of the repository *KROIA/CircuitSimulator*. The check runs in the background and never holds up your work. Without a network connection, nothing happens: no message and no dialog.

## The update button

When a newer version exists, a small green download button appears at the top right of the window, right of the ribbon tabs. Its tooltip names the new version and the installed one, for example *Version 0.8.0 available (installed 0.7.0). Click for the options.* While no update is available, the button is hidden.

A click on the button (left or right) only opens its menu; nothing is downloaded until you choose an entry:

- **What's new in X...**: the changes of every version between yours and the new one, with filters and a search. Its **Download and install** button does the same as the menu entry.
- **Download and install X**: takes the update, see below. It is disabled while a download runs.
- **Open the release page**: opens the release on GitHub in your browser.

**Download and install** does this:

- **Installed** (with the Setup): CircuitSim first asks whether to save your changes, as it does when you close it. **Cancel** stops the update. It then downloads the Setup of the new version and shows the progress in a progress window and as a ring on the button. **Cancel** in the progress window stops the download. CircuitSim checks the download against the SHA-256 checksum published with the release. If the checksum is missing or does not match, the file is deleted and nothing is installed. If it matches, the Setup starts and CircuitSim closes. The Setup upgrades the installation in place: your settings, data folder and examples are kept. When it is done, the new CircuitSim starts by itself and opens the project you had open, if it was saved to a file (an untitled project is not reopened; a project you open from the command line comes first).
- **Portable folder**: CircuitSim opens the release page in your browser. Download the new zip there and unpack it into a new folder.

Pre-releases are never offered.

## Settings

**Settings → Updates**:

- **Check for updates at every start**: on by default. Clear it to turn off the check at start.
- **GitHub repository of the releases (owner/name)**: empty means *KROIA/CircuitSimulator*.
- **Check now**: checks at once, also when the check at start is off. The result is shown next to the button.

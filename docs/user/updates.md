# Updates

CircuitSim checks for a newer version once a day, a few seconds after it starts. It asks GitHub for the latest release of the repository *KROIA/CircuitSimulator*. The check runs in the background and never holds up your work. Without a network connection, nothing happens: no message and no dialog.

## The notice

When a newer version exists, the status bar shows **Version X available** at its right end. Click it:

- **Installed** (with the Setup): CircuitSim first asks whether to save your changes, as it does when you close it. **Cancel** stops the update. It then downloads the Setup of the new version and shows the progress. **Cancel** in the progress window stops the download. CircuitSim checks the download against the SHA-256 checksum published with the release. If the checksum is missing or does not match, the file is deleted and nothing is installed. If it matches, the Setup starts and CircuitSim closes. The Setup upgrades the installation in place: your settings, data folder and examples are kept.
- **Portable folder**: CircuitSim opens the release page in your browser. Download the new zip there and unpack it into a new folder.

Pre-releases are never offered.

## Settings

**Settings → Updates**:

- **Check for updates once a day**: on by default. Clear it to turn off the daily check.
- **GitHub repository of the releases (owner/name)**: empty means *KROIA/CircuitSimulator*.
- **Check now**: checks at once, also when the daily check is off or has already run today. The result is shown next to the button.

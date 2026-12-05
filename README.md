# Lumen EQ

A parametric/dynamic EQ plugin (AU, VST3, Standalone) built with JUCE 8.

- **Vintage page** (default): stainless-steel rack unit with a passive "EQP" style low/high shelf section and the **Fortify** harmonic-character button.
- **Graphic EQ page**: up to 12 bands with bells, shelves, cuts, notch, tilt and band-pass, per-band M/S placement, and optional dynamic EQ (enable with the global **Dynamics** toggle).

## Build (macOS)

Requires CMake 3.22+ and Xcode or the Command Line Tools.

```bash
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build-release --target LumenEQ_AU LumenEQ_VST3 -j8
```

JUCE 8.0.9 is downloaded automatically unless a checkout exists at `./JUCE` (or `-DJUCE_DIR=...`).

## AAX (Pro Tools)

`cmake --build build-universal --target LumenEQ_AAX` builds `Lumen EQ.aaxplugin` (JUCE bundles the AAX SDK).
Retail Pro Tools only loads AAX plug-ins signed with PACE's wraptool, which needs an Avid developer
account and a PACE (iLok) signing account. Until it is signed, the AAX loads only in the Pro Tools
Developer build, so it is not part of the installer or releases yet.

## Installer (for other people)

Download `LumenEQ-<version>.pkg` from the [latest release](https://github.com/kevinoneill571-ux/LumenEQ/releases/latest) and open it.
It installs the AU and VST3 for the current user (`~/Library/Audio/Plug-Ins`) and a small background updater.
The plug-in isn't notarized, so the first time macOS blocks it: open **System Settings > Privacy & Security** and click **Open Anyway**.

### Auto-updates

The installer adds a LaunchAgent (`com.lumenaudio.lumeneq.updater`) that runs at login and every 6 hours.
It reads `version.txt` from the latest GitHub release; if it differs from the installed version it downloads
`LumenEQ-mac.zip`, checks its SHA-256, and swaps the plug-ins in place. The DAW uses the new version after a restart.
Log: `~/Library/Logs/LumenEQ-updater.log`. To remove everything, run
`~/Library/Application Support/Lumen EQ/Uninstall Lumen EQ.command`.

### Publishing an update

```bash
./scripts/release.sh 0.2.0 "What changed"
```

Bumps the version, builds the universal plug-in and installer, commits, tags, pushes, and creates the GitHub release
with the installer and update files. Installed copies update themselves.

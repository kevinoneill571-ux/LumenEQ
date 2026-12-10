# Lumen EQ

A parametric/dynamic EQ plugin (AU, VST3, Standalone) built with JUCE 8.

- **Vintage page** (default): stainless-steel rack unit modelled on the Pulse Techniques EQP-1A program equalizer, plus the **Fortify** harmonic-character button. An **OUTPUT** knob on the faceplate (-24 to +24 dB, same control as the header's OUT bar) trims the overall level after boosting.
- **Graphic EQ page**: up to 12 bands with bells, shelves, cuts, notch, tilt and band-pass, per-band M/S placement, and optional dynamic EQ (enable with the global **Dynamics** toggle).

## The EQP-1A model

The vintage unit simulates the EQP-1A's passive network from its schematic, component for component
(selector capacitors, the HF boost inductors, the 10k/100k log and 10k/1k/2.5k linear pots, source and
load), in the time domain and oversampled to at least 176.4 kHz, so the response follows the circuit
right up to 20 kHz and turning a knob behaves like turning the real pot. With every control at zero
the unit is bit-transparent (the IN/OUT key). Lumen extras on top of the original: LF positions
200/400/800 Hz, the bandwidth knob also shaping the low band (no effect at its centre setting) and
the high cut; at their defaults the unit behaves exactly like the original.

The **AMP** switch (on by default, as the hardware's amplifier is always in circuit) adds the EQP-1A's
make-up amplifier after the network: push-pull 12AX7 / 12AU7 stages with input, interstage and output
transformers. Calibrated to the published figures with +4 dBu = -18 dBFS: 0.15% THD at +10 dBm
(mostly 3rd harmonic, rising below 30 Hz from output-transformer saturation), response 20 Hz-20 kHz
within +0/-1 dB, hiss 92 dB below +10 dBm. Switch AMP and EQ out for a bit-transparent unit.

- `Source/EQPCircuit.h`: the network (exact transfer function for the display, and the simulation)
- `tools/eqp_circuit.py`: independent reference model used to check both
- `tests/EQPRenderTest.cpp`: renders through the real plug-in and checks response vs the circuit
  (44.1/48/96 kHz), click-free knob sweeps, transparency at zero, the amp's response / THD / noise
  against the spec sheet, and CPU:
  `cmake -S . -B build-test -DLUMEN_BUILD_TESTS=ON && cmake --build build-test --target LumenEQRenderTest`
- `docs/eqp-curves.png`: the factory-sheet curve families measured through the plug-in

![EQP curves](docs/eqp-curves.png)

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

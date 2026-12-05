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

## Installer

```bash
./scripts/make_installer.sh
```

Produces `dist/LumenEQ-<version>.pkg`, which installs the AU and VST3 into `/Library/Audio/Plug-Ins`.

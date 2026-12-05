#!/bin/bash
# Builds a universal (Apple Silicon + Intel) Release of Lumen EQ and wraps the
# AU + VST3 in a per-user macOS installer (no admin password) that also sets up
# the auto-updater. Also writes the release assets the updater downloads:
#   dist/LumenEQ-<version>.pkg, dist/LumenEQ-mac.zip(+.sha256), dist/version.txt
set -euo pipefail
cd "$(dirname "$0")/.."
TOP="$PWD"

BUILD_DIR="${BUILD_DIR:-build-universal}"
VERSION=$(sed -nE 's/^project\(LumenEQ VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
ART="$BUILD_DIR/LumenEQ_artefacts/Release"

if [ "${SKIP_BUILD:-0}" != "1" ]; then
  cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
  cmake --build "$BUILD_DIR" --target LumenEQ_AU LumenEQ_VST3 -j8
fi

STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
ROOT="$STAGE/root"
mkdir -p "$ROOT/Library/Audio/Plug-Ins/Components" "$ROOT/Library/Audio/Plug-Ins/VST3" "$ROOT/Library/Application Support/Lumen EQ"
install -m 755 scripts/updater/lumeneq-update.sh "$ROOT/Library/Application Support/Lumen EQ/lumeneq-update.sh"
install -m 755 scripts/updater/uninstall.sh "$ROOT/Library/Application Support/Lumen EQ/Uninstall Lumen EQ.command"
ditto "$ART/AU/Lumen EQ.component"  "$ROOT/Library/Audio/Plug-Ins/Components/Lumen EQ.component"
ditto "$ART/VST3/Lumen EQ.vst3"     "$ROOT/Library/Audio/Plug-Ins/VST3/Lumen EQ.vst3"

# Ad-hoc signature (no Apple Developer ID): required for arm64 to load at all.
codesign --force --deep -s - "$ROOT/Library/Audio/Plug-Ins/Components/Lumen EQ.component"
codesign --force --deep -s - "$ROOT/Library/Audio/Plug-Ins/VST3/Lumen EQ.vst3"

# Keep the installer from "relocating" bundles to wherever another copy lives.
pkgbuild --analyze --root "$ROOT" "$STAGE/components.plist" >/dev/null
n=$(plutil -extract . raw -expect array "$STAGE/components.plist" 2>/dev/null || echo 0)
for ((i=0; i<n; i++)); do
  plutil -replace "$i.BundleIsRelocatable" -bool NO "$STAGE/components.plist"
done

pkgbuild --root "$ROOT" --component-plist "$STAGE/components.plist" \
  --identifier com.lumenaudio.lumeneq.plugins --version "$VERSION" \
  --install-location / --scripts scripts/pkg "$STAGE/LumenEQ-plugins.pkg"

cat > "$STAGE/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>Lumen EQ $VERSION</title>
  <options customize="never" require-scripts="false" hostArchitectures="arm64,x86_64"/>
  <domains enable_currentUserHome="true" enable_localSystem="false" enable_anywhere="false"/>
  <choices-outline><line choice="default"/></choices-outline>
  <choice id="default" title="Lumen EQ (AU + VST3)">
    <pkg-ref id="com.lumenaudio.lumeneq.plugins"/>
  </choice>
  <pkg-ref id="com.lumenaudio.lumeneq.plugins" version="$VERSION">LumenEQ-plugins.pkg</pkg-ref>
</installer-gui-script>
XML

rm -rf dist && mkdir -p dist
productbuild --distribution "$STAGE/distribution.xml" --package-path "$STAGE" "dist/LumenEQ-$VERSION.pkg"
# Assets the auto-updater pulls from the latest GitHub release.
mkdir -p "$STAGE/zip"
ditto "$ROOT/Library/Audio/Plug-Ins/Components/Lumen EQ.component" "$STAGE/zip/Lumen EQ.component"
ditto "$ROOT/Library/Audio/Plug-Ins/VST3/Lumen EQ.vst3" "$STAGE/zip/Lumen EQ.vst3"
( cd "$STAGE/zip" && ditto -c -k --sequesterRsrc . "$TOP/dist/LumenEQ-mac.zip" )
( cd dist && shasum -a 256 LumenEQ-mac.zip > LumenEQ-mac.zip.sha256 )
echo "$VERSION" > dist/version.txt
echo "Built dist/LumenEQ-$VERSION.pkg and update assets"

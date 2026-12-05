#!/bin/bash
# Publish a new Lumen EQ version to GitHub; installed copies pick it up
# automatically within ~6 hours (or at next login).
#   ./scripts/release.sh 0.2.0 "What changed"
set -euo pipefail
cd "$(dirname "$0")/.."
VERSION="${1:?usage: release.sh <version> [notes]}"
NOTES="${2:-Lumen EQ $VERSION}"
GH="${GH:-gh}"

[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "version must look like 1.2.3"; exit 1; }
sed -i '' -E "s/^project\(LumenEQ VERSION [0-9.]+/project(LumenEQ VERSION $VERSION/" CMakeLists.txt

./scripts/make_installer.sh

git add -A
git commit -q -m "Release $VERSION" || true
git tag -a "v$VERSION" -m "Lumen EQ $VERSION"
git push -q origin HEAD "v$VERSION"
"$GH" release create "v$VERSION" --title "Lumen EQ $VERSION" --notes "$NOTES" --latest \
  "dist/LumenEQ-$VERSION.pkg" dist/LumenEQ-mac.zip dist/LumenEQ-mac.zip.sha256 dist/version.txt

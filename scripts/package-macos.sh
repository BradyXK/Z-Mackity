#!/usr/bin/env bash
# Packages a macOS build into Z-Mackity-<version>-macOS.zip.
# Usage: scripts/package-macos.sh <build-dir> <version> <output-dir>
set -euo pipefail

BUILD_DIR="$1"
VERSION="$2"
OUT_DIR="$3"

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ART="$BUILD_DIR/ZMackity_artefacts/Release"
NAME="Z-Mackity-$VERSION-macOS"
STAGE_PARENT="$(mktemp -d)"
STAGE="$STAGE_PARENT/$NAME"

mkdir -p "$STAGE"/{CLAP,VST3,AU,Standalone} "$OUT_DIR"
ditto "$ART/CLAP/Z-Mackity.clap" "$STAGE/CLAP/Z-Mackity.clap"
ditto "$ART/VST3/Z-Mackity.vst3" "$STAGE/VST3/Z-Mackity.vst3"
ditto "$ART/AU/Z-Mackity.component" "$STAGE/AU/Z-Mackity.component"
ditto "$ART/Standalone/Z-Mackity.app" "$STAGE/Standalone/Z-Mackity.app"

# Ad-hoc signatures (no Apple Developer ID). Apple Silicon won't run unsigned code at all.
for bundle in "$STAGE"/CLAP/*.clap "$STAGE"/VST3/*.vst3 "$STAGE"/AU/*.component "$STAGE"/Standalone/*.app; do
    codesign --force --deep --sign - "$bundle"
    echo "$(lipo -archs "$bundle/Contents/MacOS/Z-Mackity")  $(basename "$bundle")"
done

sed "s/@VERSION@/$VERSION/g" "$ROOT/packaging/INSTALL-macOS.txt" > "$STAGE/INSTALL.txt"
cp "$ROOT/LICENSE" "$ROOT/THIRD_PARTY_NOTICES.md" "$STAGE/"

# ditto keeps bundle structure, symlinks and permissions intact.
rm -f "$OUT_DIR/$NAME.zip"
ditto -c -k --keepParent "$STAGE" "$OUT_DIR/$NAME.zip"
rm -rf "$STAGE_PARENT"
echo "Created $OUT_DIR/$NAME.zip"

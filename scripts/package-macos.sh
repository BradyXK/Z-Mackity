#!/usr/bin/env bash
# Packages a macOS build into Z-Mackity-<version>-macOS.zip.
# Usage: scripts/package-macos.sh <build-dir> <version> <output-dir>
#
# Signing, from environment variables:
#   MACOS_SIGN_IDENTITY   Developer ID Application identity (name or SHA-1). Without it the
#                         bundles get ad-hoc signatures, which run but aren't trusted by Gatekeeper.
# Notarization (only with MACOS_SIGN_IDENTITY), either:
#   NOTARY_PROFILE        a notarytool keychain profile (local use), or
#   NOTARY_KEY_PATH, NOTARY_KEY_ID, NOTARY_ISSUER_ID   an App Store Connect API key (CI).
# With signing and notarization the bundles are notarized, stapled and checked with Gatekeeper,
# and the script fails if any step doesn't pass.
set -euo pipefail

BUILD_DIR="$1"
VERSION="$2"
OUT_DIR="$3"

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ART="$BUILD_DIR/ZMackity_artefacts/Release"
NAME="Z-Mackity-$VERSION-macOS"
STAGE_PARENT="$(mktemp -d)"
STAGE="$STAGE_PARENT/$NAME"
trap 'rm -rf "$STAGE_PARENT"' EXIT

mkdir -p "$STAGE"/{CLAP,VST3,AU,Standalone} "$OUT_DIR"
ditto "$ART/CLAP/Z-Mackity.clap" "$STAGE/CLAP/Z-Mackity.clap"
ditto "$ART/VST3/Z-Mackity.vst3" "$STAGE/VST3/Z-Mackity.vst3"
ditto "$ART/AU/Z-Mackity.component" "$STAGE/AU/Z-Mackity.component"
ditto "$ART/Standalone/Z-Mackity.app" "$STAGE/Standalone/Z-Mackity.app"

BUNDLES=("$STAGE"/CLAP/*.clap "$STAGE"/VST3/*.vst3 "$STAGE"/AU/*.component "$STAGE"/Standalone/*.app)
IDENTITY="${MACOS_SIGN_IDENTITY:-}"

for bundle in "${BUNDLES[@]}"; do
    # A failed or partial build can leave a bundle without its binary; don't package it.
    if [[ ! -f "$bundle/Contents/MacOS/Z-Mackity" ]]; then
        echo "error: $(basename "$bundle") has no binary; is the build complete?" >&2
        exit 1
    fi
    if [[ -n "$IDENTITY" ]]; then
        # Hardened runtime and a secure timestamp are required for notarization. The Standalone
        # app also needs the audio-input entitlement, or the hardened runtime blocks its input.
        extra=()
        [[ "$bundle" == *.app ]] && extra=(--entitlements "$ROOT/packaging/Standalone.entitlements")
        codesign --force --deep --options runtime --timestamp ${extra[@]+"${extra[@]}"} --sign "$IDENTITY" "$bundle"
    else
        # Ad-hoc signature: Apple Silicon won't run unsigned code at all.
        codesign --force --deep --sign - "$bundle"
    fi
    codesign --verify --strict "$bundle"
    echo "$(lipo -archs "$bundle/Contents/MacOS/Z-Mackity")  $(basename "$bundle")"
done

if [[ -n "$IDENTITY" ]]; then
    notary=()
    if [[ -n "${NOTARY_PROFILE:-}" ]]; then
        notary=(--keychain-profile "$NOTARY_PROFILE")
    elif [[ -n "${NOTARY_KEY_PATH:-}" && -n "${NOTARY_KEY_ID:-}" && -n "${NOTARY_ISSUER_ID:-}" ]]; then
        notary=(--key "$NOTARY_KEY_PATH" --key-id "$NOTARY_KEY_ID" --issuer "$NOTARY_ISSUER_ID")
    fi

    if [[ ${#notary[@]} -gt 0 ]]; then
        # One submission covers every bundle; each then gets its own stapled ticket, so a bundle
        # copied out on its own (or checked offline) still passes Gatekeeper.
        submission="$STAGE_PARENT/notarize.zip"
        ditto -c -k --keepParent "$STAGE" "$submission"
        echo "Submitting to Apple for notarization..."
        result="$(xcrun notarytool submit "$submission" "${notary[@]}" --wait --output-format json)"
        echo "$result"
        status="$(plutil -extract status raw -o - - <<<"$result" 2>/dev/null || true)"
        if [[ "$status" != "Accepted" ]]; then
            id="$(plutil -extract id raw -o - - <<<"$result" 2>/dev/null || true)"
            [[ -n "$id" ]] && xcrun notarytool log "$id" "${notary[@]}" || true
            echo "Notarization failed (status: ${status:-unknown})" >&2
            exit 1
        fi
        rm -f "$submission"

        for bundle in "${BUNDLES[@]}"; do
            xcrun stapler staple "$bundle"
            xcrun stapler validate "$bundle"
            # Gatekeeper: plugins are assessed as installed content, the app as an executable.
            type=install
            [[ "$bundle" == *.app ]] && type=execute
            spctl --assess --type "$type" --verbose=2 "$bundle"
        done
    else
        echo "warning: signed with Developer ID but not notarized (no notarization credentials)" >&2
    fi
fi

sed "s/@VERSION@/$VERSION/g" "$ROOT/packaging/INSTALL-macOS.txt" > "$STAGE/INSTALL.txt"
cp "$ROOT/LICENSE" "$ROOT/THIRD_PARTY_NOTICES.md" "$STAGE/"

# ditto keeps bundle structure, symlinks, permissions and stapled tickets intact.
rm -f "$OUT_DIR/$NAME.zip"
ditto -c -k --keepParent "$STAGE" "$OUT_DIR/$NAME.zip"
echo "Created $OUT_DIR/$NAME.zip"

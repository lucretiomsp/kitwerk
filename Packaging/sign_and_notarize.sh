#!/bin/bash
# Sign Kitwerk.app with Developer ID + hardened runtime, notarize, staple, zip for sharing.
#
# No entitlements: Kitwerk only plays audio, and hosts no plugins or JIT. Recording would need
# com.apple.security.device.audio-input (and MICROPHONE_PERMISSION_ENABLED in CMakeLists.txt).
#
# Notarization credentials live in the login keychain. They are not tied to an app,
# so a profile stored for another app is reused when no Kitwerk one exists.
# To store a dedicated one (it asks for the app-specific password):
#   xcrun notarytool store-credentials KitwerkNotary \
#       --apple-id <your-apple-id> --team-id 942QZZDHJ8
#
# Usage (build Release first):
#   Packaging/sign_and_notarize.sh            # sign + notarize + staple + zip
#   Packaging/sign_and_notarize.sh --sign-only
#
# Overrides: SIGN_IDENTITY, NOTARY_PROFILE, APP
set -euo pipefail

cd "$(dirname "$0")/.."

IDENTITY="${SIGN_IDENTITY:-Developer ID Application: Domenico Cipriani (942QZZDHJ8)}"
APP="${APP:-build/Kitwerk_artefacts/Release/Kitwerk.app}"
DIST="dist"

# First keychain profile that works, unless NOTARY_PROFILE is given
pick_profile() {
    if [ -n "${NOTARY_PROFILE:-}" ]; then echo "$NOTARY_PROFILE"; return; fi
    for p in KitwerkNotary MiniDawNotary SoftComputingTrackerNotary LondonTrackerNotary; do
        if xcrun notarytool history --keychain-profile "$p" >/dev/null 2>&1; then echo "$p"; return; fi
    done
    echo "KitwerkNotary"
}

[ -d "$APP" ] || { echo "App not found: $APP (build Release first)"; exit 1; }

VERSION=$(/usr/libexec/PlistBuddy -c "Print CFBundleShortVersionString" "$APP/Contents/Info.plist")

echo "==> Signing $APP"
codesign --force --timestamp --options runtime --sign "$IDENTITY" "$APP"
codesign --verify --deep --strict --verbose=2 "$APP"

if [ "${1:-}" = "--sign-only" ]; then
    echo "==> Signed (not notarized)."
    exit 0
fi

PROFILE=$(pick_profile)

mkdir -p "$DIST"
ZIP="$DIST/Kitwerk-$VERSION-notarize.zip"
rm -f "$ZIP"
ditto -c -k --keepParent "$APP" "$ZIP"

echo "==> Submitting to Apple notary service (profile: $PROFILE)"
# The status is checked below, so that a rejection still prints Apple's log
xcrun notarytool submit "$ZIP" --keychain-profile "$PROFILE" --wait 2>&1 | tee "$DIST/notary.log" || true

if ! grep -q "status: Accepted" "$DIST/notary.log"; then
    ID=$(awk '/^  id:/{print $2; exit}' "$DIST/notary.log")
    echo "==> Notarization failed."
    [ -n "$ID" ] && xcrun notarytool log "$ID" --keychain-profile "$PROFILE"
    exit 1
fi

echo "==> Stapling"
xcrun stapler staple "$APP"
xcrun stapler validate "$APP"

spctl --assess --type execute --verbose=4 "$APP"

# Final distributable zip (with stapled ticket)
OUT="$DIST/Kitwerk-$VERSION-macOS.zip"
rm -f "$OUT" "$ZIP"
ditto -c -k --keepParent "$APP" "$OUT"
echo "==> Done: $OUT"

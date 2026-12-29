#!/bin/bash
# One-shot release: build Release -> codesign (Developer ID, hardened runtime)
# -> notarize with Apple -> staple -> dist/Kitwerk-<version>-macOS.zip
#
#   ./release.sh              full build + sign + notarize
#   ./release.sh --sign-only  build + sign, skip notarization
#   ./release.sh --no-build   sign + notarize the existing build
#
# Notarization credentials are reused from the login keychain: the first working
# profile of KitwerkNotary, MiniDawNotary, SoftComputingTrackerNotary, LondonTrackerNotary.
# If none exists, the first run asks for your Apple ID and an app-specific password
# (create one at https://account.apple.com -> Sign-In and Security ->
# App-Specific Passwords) and stores them as "KitwerkNotary". Later runs need no input.
set -euo pipefail

cd "$(dirname "$0")"
export PATH=/opt/homebrew/bin:$PATH

TEAM_ID="942QZZDHJ8"

BUILD=1
SIGN_ARGS=()
for arg in "$@"; do
    case "$arg" in
        --no-build)  BUILD=0 ;;
        --sign-only) SIGN_ARGS+=(--sign-only) ;;
        *) echo "Unknown option: $arg"; exit 1 ;;
    esac
done

# --- 1. Notary credentials (one-time) -------------------------------------
if [ ${#SIGN_ARGS[@]} -eq 0 ]; then
    if [ -z "${NOTARY_PROFILE:-}" ]; then
        for p in KitwerkNotary MiniDawNotary SoftComputingTrackerNotary LondonTrackerNotary; do
            if xcrun notarytool history --keychain-profile "$p" >/dev/null 2>&1; then
                NOTARY_PROFILE="$p"; break
            fi
        done
    fi
    if [ -z "${NOTARY_PROFILE:-}" ]; then
        NOTARY_PROFILE=KitwerkNotary
        echo "==> No notarization credentials stored yet (profile: $NOTARY_PROFILE)."
        read -r -p "Apple ID (email): " APPLE_ID
        echo "You will now be asked for the app-specific password."
        xcrun notarytool store-credentials "$NOTARY_PROFILE" \
            --apple-id "$APPLE_ID" --team-id "$TEAM_ID"
    fi
    export NOTARY_PROFILE
fi

# --- 2. Build ---------------------------------------------------------------
if [ "$BUILD" -eq 1 ]; then
    echo "==> Building Release"
    if [ ! -f build/CMakeCache.txt ]; then
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    fi
    cmake --build build -j8 --config Release
fi

# --- 3. Sign + notarize + staple -------------------------------------------
Packaging/sign_and_notarize.sh "${SIGN_ARGS[@]+"${SIGN_ARGS[@]}"}"

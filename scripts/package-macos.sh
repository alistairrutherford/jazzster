#!/usr/bin/env bash
# Builds a universal (Apple silicon + Intel) release of Jazzster and packages it as a macOS installer.
#
#   scripts/package-macos.sh
#
# Output in dist/: Jazzster-<version>-macOS.pkg (installs the AU, VST3 and standalone app for all users)
# and Jazzster-<version>-macOS.zip (the same bundles, for manual installs).
#
# Signing and notarisation are optional and driven by environment variables:
#   DEVELOPER_ID_APP        "Developer ID Application: Your Name (TEAMID)"  signs the bundles (hardened runtime)
#   DEVELOPER_ID_INSTALLER  "Developer ID Installer: Your Name (TEAMID)"    signs the .pkg
#   NOTARY_PROFILE          a keychain profile made once with
#                           `xcrun notarytool store-credentials <profile> --apple-id ... --team-id ...`
# Without them the bundles are ad-hoc signed: fine on your own Mac, but Gatekeeper blocks them on others.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build/release"
DIST="$ROOT/dist"
export PATH="$ROOT/.venv/bin:$PATH"

echo "==> Configuring a universal release build"
cmake -S "$ROOT" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
    -DJAZZSTER_BUILD_TESTS=OFF \
    -DJAZZSTER_COPY_PLUGINS=OFF > "$BUILD.configure.log" 2>&1 || { cat "$BUILD.configure.log"; exit 1; }
VERSION="$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$BUILD/CMakeCache.txt")"

echo "==> Building Jazzster $VERSION"
cmake --build "$BUILD" --target Jazzster_AU Jazzster_VST3 Jazzster_Standalone

ARTEFACTS="$BUILD/plugin/Jazzster_artefacts/Release"
AU="$ARTEFACTS/AU/Jazzster.component"
VST3="$ARTEFACTS/VST3/Jazzster.vst3"
APP="$ARTEFACTS/Standalone/Jazzster.app"

for bundle in "$AU" "$VST3" "$APP"; do
    binary="$bundle/Contents/MacOS/Jazzster"
    archs="$(lipo -archs "$binary")"
    [[ "$archs" == *arm64* && "$archs" == *x86_64* ]] || { echo "error: $binary is not universal ($archs)"; exit 1; }
done
echo "    universal binaries: arm64 + x86_64"

echo "==> Signing"
STAGE="$BUILD/stage"
rm -rf "$STAGE" && mkdir -p "$STAGE/AU" "$STAGE/VST3" "$STAGE/App"
ditto "$AU" "$STAGE/AU/Jazzster.component"
ditto "$VST3" "$STAGE/VST3/Jazzster.vst3"
ditto "$APP" "$STAGE/App/Jazzster.app"
for bundle in "$STAGE/AU/Jazzster.component" "$STAGE/VST3/Jazzster.vst3" "$STAGE/App/Jazzster.app"; do
    if [[ -n "${DEVELOPER_ID_APP:-}" ]]; then
        codesign --force --deep --options runtime --timestamp --sign "$DEVELOPER_ID_APP" "$bundle"
    else
        codesign --force --deep --sign - "$bundle"
    fi
    codesign --verify --strict "$bundle"
done
[[ -n "${DEVELOPER_ID_APP:-}" ]] && echo "    signed with $DEVELOPER_ID_APP" || echo "    ad-hoc signed (set DEVELOPER_ID_APP to sign for distribution)"

echo "==> Packaging"
mkdir -p "$DIST"
PKGS="$BUILD/pkgs"
rm -rf "$PKGS" && mkdir -p "$PKGS"
pkgbuild --root "$STAGE/AU" --install-location "/Library/Audio/Plug-Ins/Components" \
    --identifier com.jazzster.jazzster.au --version "$VERSION" "$PKGS/au.pkg" > /dev/null
pkgbuild --root "$STAGE/VST3" --install-location "/Library/Audio/Plug-Ins/VST3" \
    --identifier com.jazzster.jazzster.vst3 --version "$VERSION" "$PKGS/vst3.pkg" > /dev/null
pkgbuild --root "$STAGE/App" --install-location "/Applications" \
    --identifier com.jazzster.jazzster.app --version "$VERSION" "$PKGS/app.pkg" > /dev/null

cat > "$PKGS/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Jazzster $VERSION</title>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <os-version min="11.0"/>
    <choices-outline>
        <line choice="au"/>
        <line choice="vst3"/>
        <line choice="app"/>
    </choices-outline>
    <choice id="au" title="Audio Unit (Logic, GarageBand, Ableton Live)"><pkg-ref id="com.jazzster.jazzster.au"/></choice>
    <choice id="vst3" title="VST3 (Ableton Live, Cubase, Reaper, FL Studio...)"><pkg-ref id="com.jazzster.jazzster.vst3"/></choice>
    <choice id="app" title="Standalone app"><pkg-ref id="com.jazzster.jazzster.app"/></choice>
    <pkg-ref id="com.jazzster.jazzster.au" version="$VERSION">au.pkg</pkg-ref>
    <pkg-ref id="com.jazzster.jazzster.vst3" version="$VERSION">vst3.pkg</pkg-ref>
    <pkg-ref id="com.jazzster.jazzster.app" version="$VERSION">app.pkg</pkg-ref>
</installer-gui-script>
XML

PKG="$DIST/Jazzster-$VERSION-macOS.pkg"
SIGN_ARGS=()
[[ -n "${DEVELOPER_ID_INSTALLER:-}" ]] && SIGN_ARGS=(--sign "$DEVELOPER_ID_INSTALLER" --timestamp)
productbuild --distribution "$PKGS/distribution.xml" --package-path "$PKGS" ${SIGN_ARGS[@]+"${SIGN_ARGS[@]}"} "$PKG" > /dev/null
echo "    $PKG"

ZIP="$DIST/Jazzster-$VERSION-macOS.zip"
rm -f "$ZIP"
(cd "$STAGE" && zip -qry "$ZIP" AU/Jazzster.component VST3/Jazzster.vst3 App/Jazzster.app)
echo "    $ZIP"

if [[ -n "${NOTARY_PROFILE:-}" ]]; then
    [[ -n "${DEVELOPER_ID_INSTALLER:-}" && -n "${DEVELOPER_ID_APP:-}" ]] || { echo "error: notarising needs both Developer ID identities"; exit 1; }
    echo "==> Notarising (this takes a few minutes)"
    xcrun notarytool submit "$PKG" --keychain-profile "$NOTARY_PROFILE" --wait
    xcrun stapler staple "$PKG"
    spctl --assess --type install --verbose "$PKG"
else
    echo "    not notarised (set NOTARY_PROFILE, DEVELOPER_ID_APP and DEVELOPER_ID_INSTALLER to notarise)"
fi
echo "==> Done"

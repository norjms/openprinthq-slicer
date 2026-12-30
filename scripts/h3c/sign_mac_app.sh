#!/bin/bash
# H3C fork only, not for upstream: sign a built OrcaSlicer.app with an Apple certificate, so macOS sees every build
# as the same app. An ad-hoc signature changes with each build, and macOS then asks again for the keychain and for
# privacy permissions the app already had.
# Usage: scripts/h3c/sign_mac_app.sh <OrcaSlicer.app>
#   ORCA_SIGN_IDENTITY  certificate name or SHA-1, default "Apple Development"
#   ORCA_SIGN_RUNTIME   1 for a public download: Apple approves only programs with the hardened runtime on. The programs in
#                       the app then get scripts/disable_validation.entitlements, so that its plug-ins still load
#   ORCA_SIGN_KEYCHAIN  keychain that holds it; its password is read from stdin when ORCA_SIGN_UNLOCK=1
set -euo pipefail
app="${1:?path of OrcaSlicer.app}"
identity="${ORCA_SIGN_IDENTITY:-Apple Development}"
bundle_id=$(plutil -extract CFBundleIdentifier raw "$app/Contents/Info.plist")
keychain=()
if [ -n "${ORCA_SIGN_KEYCHAIN:-}" ]; then
    keychain=(--keychain "$ORCA_SIGN_KEYCHAIN")
    if [ "${ORCA_SIGN_UNLOCK:-0}" = 1 ]; then
        IFS= read -r pw || true
        security unlock-keychain -p "$pw" "$ORCA_SIGN_KEYCHAIN"
        unset pw
    fi
fi
runtime=() rights=()
if [ "${ORCA_SIGN_RUNTIME:-0}" = 1 ]; then
    runtime=(--options runtime)
    rights=(--entitlements "$(cd "$(dirname "$0")/.." && pwd)/disable_validation.entitlements")
fi
sign() { codesign --force --timestamp ${runtime[@]+"${runtime[@]}"} --sign "$identity" ${keychain[@]+"${keychain[@]}"} "$@"; }

# Inside out, as the release workflow does it: Sparkle's helpers, every other Mach-O file, then the bundle.
sparkle="$app/Contents/Frameworks/Sparkle.framework"
if [ -d "$sparkle" ]; then
    sign --preserve-metadata=entitlements "$sparkle/Versions/B/XPCServices/Downloader.xpc"
    sign "$sparkle/Versions/B/XPCServices/Installer.xpc"
    sign "$sparkle/Versions/B/Autoupdate"
    sign "$sparkle/Versions/B/Updater.app"
    sign "$sparkle"
fi
machos=()
while IFS= read -r f; do machos+=("$f"); done < <(
    find "$app" -type f -not -path "*/Contents/Frameworks/Sparkle.framework/*" -print0 |
        xargs -0 file --no-pad --mime-type -- | grep -v ' (for architecture ' |
        grep ': application/x-mach-binary$' | sed 's|: application/x-mach-binary$||')
[ "${#machos[@]}" -gt 0 ] || { echo "no Mach-O files found in $app" >&2; exit 1; }
echo "signing ${#machos[@]} Mach-O files in $app"
sign "${machos[@]}"
# The programs among them (the app itself and its Python) again, with their rights; a library takes those of its program.
if [ "${#rights[@]}" -gt 0 ]; then
    while IFS= read -r f; do sign "${rights[@]}" "$f"; done < <(
        for f in "${machos[@]}"; do if file --brief "$f" | grep -q executable; then printf '%s\n' "$f"; fi; done)
fi

# Bound to the bundle id and the team, not to this one certificate, so permissions also outlast its renewal.
team=$(codesign -dv "${machos[0]}" 2>&1 | sed -n 's/^TeamIdentifier=//p')
[[ "$team" =~ ^[A-Z0-9]{10}$ ]] || { echo "the certificate names no team: $team" >&2; exit 1; }
sign ${rights[@]+"${rights[@]}"} --requirements "=designated => identifier \"$bundle_id\" and anchor apple generic and certificate leaf[subject.OU] = \"$team\"" "$app"
codesign --verify --deep --strict "$app"
codesign -dvv "$app" 2>&1 | grep -E '^(Identifier|Authority|TeamIdentifier|Timestamp|Sealed)'
codesign -d -r- "$app" 2>/dev/null

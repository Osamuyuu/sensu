#!/bin/bash
# Sensu for macOS: download the latest release and install it for the current user (no admin password).
#   curl -fsSL https://raw.githubusercontent.com/Osamuyuu/sensu/main/install-mac.sh | bash
# Files downloaded with curl are not quarantined by macOS, so Gatekeeper does not block the plug-ins.
set -e
URL="https://github.com/Osamuyuu/sensu/releases/latest/download/Sensu-mac.zip"
VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "Downloading Sensu..."
curl -fsSL "$URL" -o "$TMP/Sensu-mac.zip"
ditto -x -k "$TMP/Sensu-mac.zip" "$TMP"

mkdir -p "$VST3_DIR" "$AU_DIR"
rm -rf "$VST3_DIR/Sensu.vst3" "$AU_DIR/Sensu.component"
cp -R "$TMP/Sensu-mac/Sensu.vst3" "$VST3_DIR/"
cp -R "$TMP/Sensu-mac/Sensu.component" "$AU_DIR/"
xattr -dr com.apple.quarantine "$VST3_DIR/Sensu.vst3" "$AU_DIR/Sensu.component" 2>/dev/null || true
killall -9 AudioComponentRegistrar 2>/dev/null || true

echo "[OK] Sensu installed:"
echo "  $VST3_DIR/Sensu.vst3"
echo "  $AU_DIR/Sensu.component"
for f in /Library/Audio/Plug-Ins/VST3/Sensu.vst3 /Library/Audio/Plug-Ins/Components/Sensu.component; do
    if [ -e "$f" ]; then
        echo "Note: an older copy is also in $f - remove it with:  sudo rm -rf \"$f\""
    fi
done
echo "Restart Studio One / Logic."

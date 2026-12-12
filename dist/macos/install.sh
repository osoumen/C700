#!/bin/bash
# Usage: ./install.sh

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PLUGIN_NAME="C700"
AUv2_SRC="$SCRIPT_DIR/$PLUGIN_NAME.component"
VST3_SRC="$SCRIPT_DIR/$PLUGIN_NAME.vst3"
VST2_SRC="$SCRIPT_DIR/$PLUGIN_NAME.vst"
AUv2_DST="/Library/Audio/Plug-Ins/Components"
VST3_DST="/Library/Audio/Plug-Ins/VST3"
VST2_DST="/Library/Audio/Plug-Ins/VST"

# AudioUnit
echo "Installing AudioUnit plug-in..."
sudo mkdir -p "$AUv2_DST"
sudo rm -rf "$AUv2_DST/$PLUGIN_NAME.component"
sudo cp -R "$AUv2_SRC" "$AUv2_DST/"
sudo xattr -rd com.apple.quarantine "$AUv2_DST/$PLUGIN_NAME.component" 2>/dev/null || true
echo "  → $AUv2_DST/$PLUGIN_NAME.component"

# VST3
echo "Installing VST3 plug-in..."
sudo mkdir -p "$VST3_DST"
sudo rm -rf "$VST3_DST/$PLUGIN_NAME.vst3"
sudo cp -R "$VST3_SRC" "$VST3_DST/"
sudo xattr -rd com.apple.quarantine "$VST3_DST/$PLUGIN_NAME.vst3" 2>/dev/null || true
echo "  → $VST3_DST/$PLUGIN_NAME.vst3"

# VST2
echo "Installing VST2 plug-in..."
sudo mkdir -p "$VST2_DST"
sudo rm -rf "$VST2_DST/$PLUGIN_NAME.vst"
sudo cp -R "$VST2_SRC" "$VST2_DST/"
sudo xattr -rd com.apple.quarantine "$VST2_DST/$PLUGIN_NAME.vst" 2>/dev/null || true
echo "  → $VST2_DST/$PLUGIN_NAME.vst"

echo ""
echo "Installation complete!"
echo ""

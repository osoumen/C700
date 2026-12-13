#!/bin/bash
# Usage: ./install.sh [--system] [--clean-other] [-h|--help]
#
#   (no option)    Install to ~/Library/Audio/Plug-Ins (no administrator privileges required)
#   --system       Install to /Library/Audio/Plug-Ins (requires sudo)
#   --clean-other  Delete the plugin with the same name from the other location.
#                  (Warning only if not specified)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PLUGIN_NAME="C700"

USER_BASE="$HOME/Library/Audio/Plug-Ins"
SYSTEM_BASE="/Library/Audio/Plug-Ins"

MODE="user"
CLEAN_OTHER=0
DUPLICATES_FOUND=0

usage() {
    sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//'
}

for arg in "$@"; do
    case "$arg" in
        --system)       MODE="system" ;;
        --clean-other)  CLEAN_OTHER=1 ;;
        -h|--help)      usage; exit 0 ;;
        *)
            echo "Unknown option: $arg" >&2
            usage >&2
            exit 1
            ;;
    esac
done

# Running as root is disallowed, as it would set $HOME to the root user's home directory and result in incorrect file ownership.
if [ "$(id -u)" -eq 0 ]; then
    echo "Do not run this script with sudo. It will ask for permission when needed." >&2
    exit 1
fi

if [ "$MODE" = "system" ]; then
    BASE="$SYSTEM_BASE"
    OTHER_BASE="$USER_BASE"
    SUDO="sudo"        # Used for operations at the installation destination
    OTHER_SUDO=""      # Used for deleting the other one (~/Library)
else
    BASE="$USER_BASE"
    OTHER_BASE="$SYSTEM_BASE"
    SUDO=""
    OTHER_SUDO="sudo"
fi

# install_plugin <Display Name> <File Extension> <Folder Name under 'Plug-Ins'>
install_plugin() {
    local label="$1" ext="$2" subdir="$3"
    local name="$PLUGIN_NAME.$ext"
    local src="$SCRIPT_DIR/$name"
    local dst="$BASE/$subdir"
    local other="$OTHER_BASE/$subdir/$name"

    echo "Installing $label plug-in..."
    if [ ! -e "$src" ]; then
        echo "  skipped (not found: $src)"
        return 0
    fi

    $SUDO mkdir -p "$dst"
    $SUDO rm -rf "$dst/$name"
    $SUDO cp -R "$src" "$dst/"
    $SUDO xattr -rd com.apple.quarantine "$dst/$name" 2>/dev/null || true
    echo "  → $dst/$name"

    # Check whether a plugin with the same name still exists in the other location
    if [ -e "$other" ]; then
        if [ "$CLEAN_OTHER" -eq 1 ]; then
            $OTHER_SUDO rm -rf "$other"
            echo "  removed duplicate: $other"
        else
            echo "  warning: duplicate found: $other"
            DUPLICATES_FOUND=1
        fi
    fi
}

install_plugin "AudioUnit" "component" "Components"
install_plugin "VST3"      "vst3"      "VST3"
install_plugin "VST2"      "vst"       "VST"

echo ""
echo "Installation complete! ($MODE: $BASE)"

if [ "$DUPLICATES_FOUND" -eq 1 ]; then
    echo ""
    echo "Same-named plug-ins also exist in $OTHER_BASE."
    echo "DAWs may load both. Re-run with --clean-other to remove them,"
    echo "or delete them manually."
fi
echo ""

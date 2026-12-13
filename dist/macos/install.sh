#!/bin/bash
# Usage: ./install.sh [--user | --system] [--clean-other] [-h|--help]

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PLUGIN_NAME="C700"

# Default for new installations (if no existing installation is found): "user" or "system"
DEFAULT_SCOPE="user"

USER_BASE="$HOME/Library/Audio/Plug-Ins"
SYSTEM_BASE="/Library/Audio/Plug-Ins"

SCOPE=""
REASON=""
CLEAN_OTHER=0
DUPLICATES_FOUND=0

usage() {
    cat <<'USAGE'
Usage: ./install.sh [--user | --system] [--clean-other] [-h|--help]

  (no option)    Update the existing install if one is found;
                 otherwise do a new install into the default location (user).
  --user         Install to ~/Library/Audio/Plug-Ins (no admin rights needed)
  --system       Install to /Library/Audio/Plug-Ins (asks for sudo)
  --clean-other  Remove same-named plug-ins from the other location
                 (without this option, only a warning is shown)
USAGE
}

for arg in "$@"; do
    case "$arg" in
        --user|--system)
            new_scope="${arg#--}"
            if [ -n "$SCOPE" ] && [ "$SCOPE" != "$new_scope" ]; then
                echo "Cannot specify both --user and --system." >&2
                exit 1
            fi
            SCOPE="$new_scope"
            REASON="specified by option"
            ;;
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

# Whether this plugin exists in any format at the specified location
has_plugin() {
    local base="$1"
    [ -e "$base/Components/$PLUGIN_NAME.component" ] ||
    [ -e "$base/VST3/$PLUGIN_NAME.vst3" ] ||
    [ -e "$base/VST/$PLUGIN_NAME.vst" ]
}

# If no options are specified, detect the existing installation location and update it.
if [ -z "$SCOPE" ]; then
    in_user=0
    in_system=0
    has_plugin "$USER_BASE"   && in_user=1   || true
    has_plugin "$SYSTEM_BASE" && in_system=1 || true

    case "$in_user$in_system" in
        10) SCOPE="user";   REASON="existing install found in $USER_BASE" ;;
        01) SCOPE="system"; REASON="existing install found in $SYSTEM_BASE" ;;
        11) SCOPE="$DEFAULT_SCOPE"; REASON="found in both locations; using the default" ;;
        *)  SCOPE="$DEFAULT_SCOPE"; REASON="new install; using the default" ;;
    esac
fi

if [ "$SCOPE" = "system" ]; then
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

echo "Install location: $BASE ($REASON)"
if [ "$SCOPE" = "system" ]; then
    echo "Administrator permission (sudo) is required."
fi
echo ""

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

    # Check whether a plugin with the same name remains in the other location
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
echo "Installation complete!"

if [ "$DUPLICATES_FOUND" -eq 1 ]; then
    echo ""
    echo "Same-named plug-ins also exist in $OTHER_BASE."
    echo "DAWs may load both. Re-run with --clean-other to remove them,"
    echo "or delete them manually."
fi
echo ""

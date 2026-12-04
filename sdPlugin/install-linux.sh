#!/bin/sh
# Installs (or repairs) the patched Audio Switcher plugin for OpenDeck on Linux.
#
# Two jobs:
#   1. copy the plugin into OpenDeck's plugin directory, if it isn't there yet
#   2. mark sdaudioswitch-linux.py executable
#
# Step 2 matters even if you installed through OpenDeck's "install from file":
# the archive was built on Windows, which cannot store the Unix executable bit,
# so the script arrives non-executable and OpenDeck silently fails to launch it.
# Running this script from inside an already-installed plugin folder does just
# the repair, which is the normal way to fix that.
#
# Usage:  ./install-linux.sh [target-plugins-dir]

set -eu

PLUGIN="com.fredemmott.audiooutputswitch.sdPlugin"
HERE="$(cd "$(dirname "$0")" && pwd)"

# This script ships inside the plugin folder, but also works if it sits next to
# one - handle both rather than assuming.
case "$HERE" in
    */"$PLUGIN") SRC_DIR="$HERE" ;;
    *)           SRC_DIR="$HERE/$PLUGIN" ;;
esac

if [ ! -f "$SRC_DIR/manifest.json" ]; then
    echo "error: cannot find $PLUGIN (no manifest.json at $SRC_DIR)" >&2
    exit 1
fi

find_plugins_dir() {
    if [ $# -ge 1 ] && [ -n "$1" ]; then
        printf '%s\n' "$1"
        return
    fi
    # An existing install wins, wherever it lives.
    for base in \
        "${XDG_CONFIG_HOME:-$HOME/.config}/opendeck" \
        "$HOME/.config/opendeck" \
        "$HOME/.local/share/opendeck" \
        "$HOME/.var/app/me.amankhanna.opendeck/config/opendeck" \
        "$HOME/.var/app/dev.theari.opendeck/config/opendeck"
    do
        if [ -d "$base/plugins" ]; then
            printf '%s\n' "$base/plugins"
            return
        fi
    done
    # Nothing found - use the XDG config location OpenDeck creates by default.
    printf '%s\n' "${XDG_CONFIG_HOME:-$HOME/.config}/opendeck/plugins"
}

DEST_DIR="$(find_plugins_dir "${1:-}")"
DEST="$DEST_DIR/$PLUGIN"

if pgrep -x opendeck >/dev/null 2>&1; then
    echo "warning: OpenDeck is running. Quit it fully and re-run this." >&2
    echo "         It may sit in the system tray rather than exiting." >&2
fi

echo "plugin dir: $DEST_DIR"

if [ "$SRC_DIR" = "$DEST" ]; then
    # Already in place - this is the post-"install from file" repair path.
    echo "already installed here; repairing permissions only"
else
    mkdir -p "$DEST_DIR"
    if [ -d "$DEST" ]; then
        echo "already installed - refreshing files"
    else
        echo "installing"
    fi
    cp -r "$SRC_DIR" "$DEST_DIR/"
fi

chmod +x "$DEST/sdaudioswitch-linux.py"
echo "marked sdaudioswitch-linux.py executable"

# Fail loudly here rather than leaving OpenDeck to fail silently later.
missing=""
command -v python3 >/dev/null 2>&1 || missing="python"
command -v pactl   >/dev/null 2>&1 || missing="$missing libpulse"

if [ -n "$missing" ]; then
    echo >&2
    echo "warning: missing dependencies:$missing" >&2
    if command -v pacman >/dev/null 2>&1; then
        echo "  Arch:          sudo pacman -S --needed$missing pipewire-pulse" >&2
    fi
    echo "  Debian/Ubuntu: sudo apt install python3 pulseaudio-utils" >&2
    echo "  Fedora:        sudo dnf install python3 pipewire-pulse" >&2
else
    echo "python3 and pactl both present"
fi

# On PipeWire, pactl is served by pipewire-pulse; warn if that link is absent.
if command -v pactl >/dev/null 2>&1; then
    server="$(pactl info 2>/dev/null | sed -n 's/^Server Name: *//p')" || server=""
    if [ -n "$server" ]; then
        echo "audio server: $server"
        case "$server" in
            *PipeWire*) : ;;
            *) echo "note: not PipeWire, but the PulseAudio path works the same" ;;
        esac
    else
        echo "warning: pactl cannot reach an audio server - is pipewire-pulse running?" >&2
        echo "         Arch: systemctl --user enable --now pipewire-pulse.socket" >&2
    fi
fi

echo
echo "done. Start OpenDeck, add a 'Toggle Audio Device' button, and pick your"
echo "two devices in the button's settings."

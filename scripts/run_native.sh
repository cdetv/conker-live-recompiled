#!/usr/bin/env bash
# Start Conker: Live & Reloaded (native Linux build) from its folder.
#
#   ./run_native.sh [-e NAME=VALUE]... [-- conker arguments]
#
#   -e A=B   a switch for the game (repeatable), e.g. -e RECOMP_GPU=sw for the
#            CPU renderer (no Vulkan), -e RECOMP_LOG_STDOUT=1 for the log on
#            the terminal instead of userdata/logs/
#
# Started from a desktop, Steam or a terminal there, it simply runs the game.
# Started over SSH (no display), it borrows the desktop's display from the
# running Steam client or Plasma session (as scripts/run_proton.sh), so the
# game shows on that screen; it stays in the foreground until the game ends
# (SteamOS ends the processes of a closed SSH session).
#
# The game writes its log to userdata/logs/ next to it (or the XDG fallback
# when this folder is read-only), its shader cache and saves to userdata/.
# Native Linux, branch native-linux (N3.13); scripts/package_linux.sh puts it
# into the tarball.
set -u
D=$(cd "$(dirname "$0")" && pwd)
ENVS=()
while getopts "e:h" o; do
    case $o in
        e) ENVS+=("$OPTARG") ;;
        *) sed -n '2,19p' "$0"; exit 2 ;;
    esac
done
shift $((OPTIND - 1))

if [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
    S=$(pgrep -u "$(id -u)" -f 'steamrt64/steam( |$)|ubuntu12_32/steam( |$)' | head -1)
    [ -z "$S" ] && S=$(pgrep -u "$(id -u)" -x plasmashell | head -1)
    if [ -n "$S" ]; then
        while IFS= read -r kv; do
            case $kv in
                DISPLAY=*|WAYLAND_DISPLAY=*|XAUTHORITY=*|XDG_RUNTIME_DIR=*|DBUS_SESSION_BUS_ADDRESS=*|PULSE_SERVER=*)
                    export "$kv" ;;
            esac
        done < <(tr '\0' '\n' < "/proc/$S/environ")
        echo "No display here: using the desktop session's (process $S): DISPLAY=${DISPLAY:-} ${WAYLAND_DISPLAY:-}"
    else
        echo "No display and no desktop session found: start it from the desktop (or set DISPLAY)."
        exit 1
    fi
fi
for kv in "${ENVS[@]}"; do export "$kv"; done

cd "$D" || exit 1
./conker "$@"

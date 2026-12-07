#!/bin/bash

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

# Resolve the wrapper directory before PortMaster changes the working directory.
dfu_wrapper_dir=${BASH_SOURCE[0]%/*}
case "$dfu_wrapper_dir" in
  "${BASH_SOURCE[0]}") dfu_wrapper_dir=. ;;
esac
source "$dfu_wrapper_dir/daggerfallunity/runtime/dfu-portmaster-shim.sh"

source $controlfolder/control.txt
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/${directory#/}/ports/daggerfallunity"
BINARY=dfu-native-loader

cd $GAMEDIR

export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
# The runtime driver owns the rest of the PortMaster setup.
export DFU_WRAPPED=1
export DFU_PORT_DIR="$GAMEDIR"
export DFU_USER_DATA_PORT_DIR="$GAMEDIR"
# The runtime driver prefixes LD_LIBRARY_PATH with the PortMaster libs folders.
export DFU_CONTROL_FOLDER="$controlfolder"

$GPTOKEYB2 "dfu-native-load" > /dev/null 2>&1 &

pm_platform_helper "$GAMEDIR/runtime/$BINARY"

# AmberELEC runs ports through runemu and shows a "general error" dialog with a
# zipped log whenever the wrapper exits non-zero.  Its frontend kills the port
# process group when the game quits to the menu, so a normal exit arrives here
# as 130/137/143.  Report success for those three codes on that firmware only;
# every other firmware keeps the real status.
dfu_normalized_status()
{
    case "$1" in
        130|137|143)
            if [ -r /etc/os-release ] &&
                grep -qs '^NAME="AmberELEC"' /etc/os-release; then
                printf '0'
                return 0
            fi
            ;;
    esac
    printf '%s' "$1"
}

# The console reset at exit clears the panel and leaves the next launch on a
# black screen. On Knulli the next launch owns the console text, so skip it.
# The temporary PortMaster shim directory lives only for this session.
dfu_frontend_finish()
{
    if [ -f /usr/share/knulli/knulli.version ]; then
        CUR_TTY=
    fi
    pm_finish
    if [ -n "${DFU_PM_SHIM_DIR:-}" ] && [ -d "$DFU_PM_SHIM_DIR" ]; then
        rm -rf -- "$DFU_PM_SHIM_DIR"
        DFU_PM_SHIM_DIR=
    fi
}

# Forward a frontend stop to the runtime driver so the guest releases DRM.
DFU_CHILD_PID=
dfu_forward_signal()
{
    [ -n "$DFU_CHILD_PID" ] || return 0
    kill -TERM "$DFU_CHILD_PID" 2>/dev/null || true
    wait "$DFU_CHILD_PID" 2>/dev/null || true
    DFU_CHILD_PID=
    status=$(dfu_normalized_status 143)
    dfu_frontend_finish
    exit "$status"
}
trap dfu_forward_signal HUP INT TERM

"$GAMEDIR/runtime/dfu-launch.sh" &
DFU_CHILD_PID=$!
wait "$DFU_CHILD_PID"
status=$(dfu_normalized_status $?)
DFU_CHILD_PID=
dfu_frontend_finish
exit "$status"

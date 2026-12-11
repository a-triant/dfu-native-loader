#!/bin/bash
# Runtime driver for the Daggerfall Unity native loader.
# Started by Daggerfall Unity.sh; DFU_WRAPPED=1 skips PortMaster setup.

if [ "${DFU_WRAPPED:-0}" != 1 ]; then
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

if [ ! -f "$controlfolder/control.txt" ]; then
  for dfu_control_candidate in \
      /roms/tools/PortMaster \
      /userdata/system/.local/share/PortMaster \
      /mmc/MUOS/PortMaster; do
    if [ -f "$dfu_control_candidate/control.txt" ]; then
      controlfolder="$dfu_control_candidate"
      break
    fi
  done
  unset dfu_control_candidate
fi

source $controlfolder/control.txt
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls
fi

# PortMaster entry point for the native AArch64 DFU runtime.

DFU_LAUNCHER_FINISHED=0
DFU_LAUNCHER_DIR=""
DFU_PROVIDER_SHIM_DIR=""
DFU_ZRAM_SWAPPINESS=""
DFU_ZRAM_SWAPPINESS_CHANGED=0
DFU_ZRAM_PRIVILEGE=""

# Privileged zram operations run directly as root, or through passwordless
# sudo only when DFU_ZRAM_USE_SUDO=1 is explicitly enabled for a test.  The
# normal launch leaves the sudo path off.
dfu_zram_write()
{
    local path=$1 value=$2
    if [ "$DFU_ZRAM_PRIVILEGE" = sudo ]; then
        printf '%s\n' "$value" | sudo -n tee "$path" >/dev/null 2>&1
    else
        printf '%s\n' "$value" > "$path" 2>/dev/null
    fi
}

dfu_zram_run()
{
    if [ "$DFU_ZRAM_PRIVILEGE" = sudo ]; then
        sudo -n "$@"
    else
        "$@"
    fi
}

# Resolve a privileged helper even when the non-root PATH omits /sbin.
dfu_zram_tool()
{
    local name=$1 candidate

    if command -v "$name" >/dev/null 2>&1; then
        printf '%s\n' "$name"
        return 0
    fi
    for candidate in /sbin/$name /usr/sbin/$name /bin/$name /usr/bin/$name; do
        [ -x "$candidate" ] || continue
        printf '%s\n' "$candidate"
        return 0
    done
    return 1
}

# Firmware zram/swap policy: on the 1 GiB class the port creates or reuses a
# high-priority zram device before the guest starts.  Several firmwares mount
# a low-priority or SD-card swapfile and set vm.swappiness low, so a default
# zram device would be ignored.  The setup is capability-based, best effort,
# and never aborts the launch.
dfu_zram_restore()
{
    [ "$DFU_ZRAM_SWAPPINESS_CHANGED" -eq 1 ] || return 0
    DFU_ZRAM_SWAPPINESS_CHANGED=0
    if dfu_zram_write /proc/sys/vm/swappiness "${DFU_ZRAM_SWAPPINESS:-60}"; then
        printf 'memory-policy=zram=swappiness-restored value=%s\n' \
            "${DFU_ZRAM_SWAPPINESS:-60}"
    else
        printf 'memory-policy=zram=swappiness-restore-failed value=%s\n' \
            "${DFU_ZRAM_SWAPPINESS:-60}"
    fi
}

dfu_launcher_finish()
{
    [ "$DFU_LAUNCHER_FINISHED" -eq 0 ] || return 0
    DFU_LAUNCHER_FINISHED=1
    dfu_zram_restore
    if [ "${DFU_WRAPPED:-0}" != 1 ] &&
       command -v pm_finish >/dev/null 2>&1; then
        pm_finish >/dev/null 2>&1 || true
    fi
    if [ -n "$DFU_PROVIDER_SHIM_DIR" ] &&
       [ -d "$DFU_PROVIDER_SHIM_DIR" ] &&
       [ ! -L "$DFU_PROVIDER_SHIM_DIR" ]; then
        if rm -rf -- "$DFU_PROVIDER_SHIM_DIR"; then
            printf 'graphics-provider-shim-cleanup=PASS path=%s\n' \
                "$DFU_PROVIDER_SHIM_DIR"
        else
            printf 'graphics-provider-shim-cleanup=FAIL path=%s\n' \
                "$DFU_PROVIDER_SHIM_DIR"
        fi
    fi
    DFU_PROVIDER_SHIM_DIR=""
}

dfu_launcher_on_exit()
{
    local status=$?
    local waited
    # A background subshell inherits this trap and would run the whole exit
    # path (splash stop, provider-shim removal) in the middle of a healthy
    # launch.  Only the main shell may finish the launcher.
    if [ "${BASHPID:-$$}" != "$$" ]; then
        exit "$status"
    fi
    # Disarm every handler: a second TERM while the child is being reaped would
    # otherwise exit from the signal path with the EXIT trap already removed,
    # skipping pm_finish and the frontend restore.
    trap - EXIT HUP INT QUIT TERM
    trap '' HUP INT QUIT TERM
    if [ -n "${DFU_CHILD_PID:-}" ]; then
        kill -TERM "$DFU_CHILD_PID" 2>/dev/null || true
        # Do not hand the display back while the guest may still hold DRM
        # master.  Give it five seconds, then stop it hard and reap it.
        waited=0
        while kill -0 "$DFU_CHILD_PID" 2>/dev/null && [ "$waited" -lt 5 ]; do
            sleep 1
            waited=$((waited + 1))
        done
        if kill -0 "$DFU_CHILD_PID" 2>/dev/null; then
            kill -KILL "$DFU_CHILD_PID" 2>/dev/null || true
        fi
        wait "$DFU_CHILD_PID" 2>/dev/null || true
        DFU_CHILD_PID=""
    fi
    if command -v dfu_splash_stop >/dev/null 2>&1; then
        dfu_splash_stop || true
    fi
    dfu_launcher_finish
    exit "$status"
}

# The runtime is the only child; a frontend that stops the port sends HUP/INT/
# TERM to the launcher, and without forwarding the guest keeps the GPU and the
# frontend comes back to a black screen.
DFU_CHILD_PID=""

# First-run progress screen. Extracting the payload from the APK is the only
# part of a launch with no window at all, so the loader is started in its
# splash mode before preparation and stopped as soon as the real runtime is
# about to take the display. A loader without the flag, a firmware where SDL
# cannot open the panel, or a repeat launch never shows it.
DFU_SPLASH_PID=""
DFU_SPLASH_WATCHDOG=""

dfu_splash_start()
{
    local binary=$1
    local progress=$2
    [ -n "$binary" ] && [ -x "$binary" ] || return 0
    grep -aq -- '--splash' "$binary" 2>/dev/null || return 0
    : >"$progress" 2>/dev/null || true
    if [ -n "${DFU_PROVIDER_SHIM_DIR:-}" ] &&
       [ -d "$DFU_PROVIDER_SHIM_DIR" ]; then
        env LD_LIBRARY_PATH="$DFU_PROVIDER_SHIM_DIR${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
            "$binary" --splash --progress-file "$progress" --parent-pid $$ \
            >/dev/null 2>&1 &
    else
        "$binary" --splash --progress-file "$progress" --parent-pid $$ \
            >/dev/null 2>&1 &
    fi
    DFU_SPLASH_PID=$!
    printf 'splash=started pid=%s\n' "$DFU_SPLASH_PID"
    return 0
}

dfu_splash_stop()
{
    if [ -z "${DFU_SPLASH_PID:-}" ]; then
        return 0
    fi
    local pid=$DFU_SPLASH_PID
    # The PID may already be gone, and a recycled PID could belong to anything.
    # Only skip a process whose command line is readable, non-empty and clearly
    # foreign.  A just-forked child can still have an empty cmdline before exec,
    # and a zombie has an empty one too: both are ours and must be signalled
    # (the zombie so `wait` can reap it).
    local cmdline
    cmdline=$(tr '\0' ' ' <"/proc/$pid/cmdline" 2>/dev/null || true)
    if [ -n "$cmdline" ] && ! printf '%s' "$cmdline" | grep -q -- '--splash'; then
        DFU_SPLASH_PID=""
        return 0
    fi
    kill -TERM "$pid" 2>/dev/null || true
    # A splash stuck in a display call ignores TERM, and one parked in an
    # uninterruptible driver sleep ignores KILL too.  Poll instead of blocking
    # in wait: the launcher must never be parked behind the splash.
    local waited=0
    while [ "$waited" -lt 10 ] && kill -0 "$pid" 2>/dev/null; do
        sleep 1
        waited=$((waited + 1))
    done
    if kill -0 "$pid" 2>/dev/null; then
        kill -KILL "$pid" 2>/dev/null || true
        sleep 1
    fi
    if kill -0 "$pid" 2>/dev/null; then
        # Uninterruptible: detach it so the shell does not wait or reap it, and
        # report the state instead of hanging the launch.
        printf 'splash=stop-timeout pid=%s state=%s\n' "$pid" \
            "$(awk '{print $3}' "/proc/$pid/stat" 2>/dev/null || printf unknown)"
        disown "$pid" 2>/dev/null || true
    else
        wait "$pid" 2>/dev/null || true
    fi
    DFU_SPLASH_PID=""
    printf 'splash=stopped pid=%s\n' "$pid"
    return 0
}

dfu_launcher_forwarded_signal()
{
    local signal=$1 signo=$2 child=${DFU_CHILD_PID:-} waited=0
    printf 'launcher-signal=%s child=%s\n' "$signal" "${child:-none}"
    if [ -n "$child" ] && kill -0 "$child" 2>/dev/null; then
        kill -"$signal" "$child" 2>/dev/null || true
        # Unity's teardown can take a moment.  The frontend has already asked
        # for the port to stop, so escalate instead of leaving the guest with
        # the display.
        while [ "$waited" -lt 5 ] && kill -0 "$child" 2>/dev/null; do
            sleep 1
            waited=$((waited + 1))
        done
        if kill -0 "$child" 2>/dev/null; then
            kill -KILL "$child" 2>/dev/null || true
        fi
        wait "$child" 2>/dev/null || true
        if [ "${DFU_CHILD_PID:-}" = "$child" ]; then
            DFU_CHILD_PID=""
        fi
    fi
    if command -v dfu_splash_stop >/dev/null 2>&1; then
        dfu_splash_stop || true
    fi
    # A stopped launch is not a clean quit.
    exit "$((128 + signo))"
}

dfu_launcher_install_traps()
{
    trap dfu_launcher_on_exit EXIT
    trap 'dfu_launcher_forwarded_signal HUP 1' HUP
    trap 'dfu_launcher_forwarded_signal INT 2' INT
    trap 'dfu_launcher_forwarded_signal QUIT 3' QUIT
    trap 'dfu_launcher_forwarded_signal TERM 15' TERM
}

# The launch screen is the splash, not the framebuffer console. Console text
# is never used: on Kulli it is a proven display deadlock, and on the other
# firmwares it only duplicates the splash. Every message stays in log.txt and
# the splash carries the progress; a preparation failure is shown there too.
dfu_console_writes_safe()
{
    return 1
}

# User-facing text: always the log, and the framebuffer console when the
# firmware exposes one and the frontend is not still holding the display.  A
# message that reaches only log.txt is indistinguishable from the port doing
# nothing, but a console write that deadlocks the display is worse.
dfu_say()
{
    printf '%s\n' "$*"
    if [ -n "${CUR_TTY:-}" ] && [ -w "$CUR_TTY" ] &&
       dfu_console_writes_safe; then
        printf '%s\n' "$*" >"$CUR_TTY" 2>/dev/null || true
    fi
}

# bash defers a signal trap until the current foreground command returns, so a
# frontend HUP/INT/TERM sent while unzip, the KeyBinds installer, or the
# graphics-provider probe runs would only be serviced after it finished and
# would leave the frontend waiting on the display.  Every long child is started
# in the background and waited instead, exactly like preparation and the
# runtime itself.
dfu_run_child()
{
    local status

    "$@" &
    DFU_CHILD_PID=$!
    if wait "$DFU_CHILD_PID"; then
        status=0
    else
        status=$?
    fi
    DFU_CHILD_PID=""
    return "$status"
}

dfu_launcher_install_traps

DFU_LAUNCHER_DIR=$(CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]:-$0}")" \
    2>/dev/null && pwd -P) || {
    dfu_say 'Daggerfall Unity: cannot resolve the launcher directory'
    exit 72
}

# PortMaster supplies control.txt and the device controller definition.
DFU_CONTROL_FOLDER="${DFU_CONTROL_FOLDER:-${controlfolder:-}}"
if [ -n "${sdl_controllerconfig:-}" ]; then
    export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
fi
# Knulli's rk3326 kernel reports the GO-Super face buttons mirrored and its SDL
# has no mapping for the pad, so the loader's positional fallback needs the
# matching A/B and X/Y permutation.
if [ -f /usr/share/knulli/knulli.version ]; then
    export DFU_GO_SUPER_FACE_SWAP=1
fi
dfu_launcher_install_traps
export NXCOMPAT_PORTMASTER_DIR="$DFU_CONTROL_FOLDER"

: "${ESUDO:=}"
: "${CUR_TTY:=/dev/tty0}"
DFU_MESSAGE_TTY=$CUR_TTY
dfu_console_writes_safe || DFU_MESSAGE_TTY=/dev/null

DFU_ENTRY_PORT_NAME=daggerfallunity
DFU_USER_DATA_PORT_NAME=daggerfallunity
DFU_GENERIC_DIAGNOSTIC_TOOLBOX_ENTRY="${DFU_GENERIC_DIAGNOSTIC_TOOLBOX_ENTRY:-0}"
if [ "$DFU_GENERIC_DIAGNOSTIC_TOOLBOX_ENTRY" != 0 ]; then
    dfu_say 'Daggerfall Unity: diagnostic selector is unavailable in this production entry'
    exit 72
fi
if [ "${DFU_WRAPPED:-0}" = 1 ] && [ -n "${DFU_PORT_DIR:-}" ]; then
    DFU_USER_DATA_PORT_DIR="${DFU_USER_DATA_PORT_DIR:-$DFU_PORT_DIR}"
else
if [ -n "${directory:-}" ]; then
    DFU_PORTS_ROOT="/${directory#/}/ports"
    # muOS keeps the installed port folders under /mmc and only its launchers
    # under the ROMS mount.  A `directory` that points at the ROMS mount would
    # otherwise create a second, empty port tree and a different user-data
    # root while the real install stays under /mmc/ports.
    if [ ! -d "$DFU_PORTS_ROOT/$DFU_ENTRY_PORT_NAME" ] &&
       [ -d "/mmc/ports/$DFU_ENTRY_PORT_NAME" ]; then
        DFU_PORTS_ROOT="/mmc/ports"
    fi
    DFU_PORT_DIR="$DFU_PORTS_ROOT/$DFU_ENTRY_PORT_NAME"
    DFU_USER_DATA_PORT_DIR="$DFU_PORTS_ROOT/$DFU_USER_DATA_PORT_NAME"
else
    # Without PortMaster's sourced directory, look for the ports folder the way
    # the distributions actually lay it out (AmberELEC/ROCKNIX /roms, dArkOS
    # /roms2, Knulli /userdata/roms, muOS /mnt/mmc/ROMS) instead of assuming one.
    DFU_ROM_ROOT=""
    DFU_PORTS_ROOT=""
    for DFU_ROM_CANDIDATE in "${ROMS:-}" "${SDCARD_PATH:-}/roms" \
        "/roms" "/roms2" "/storage/roms" "/userdata/roms" \
        "/mnt/mmc/ROMS" "${HOME:-/tmp}/roms"; do
        [ -n "$DFU_ROM_CANDIDATE" ] || continue
        for DFU_PORTS_NAME in ports Ports; do
            if [ -d "$DFU_ROM_CANDIDATE/$DFU_PORTS_NAME" ]; then
                DFU_ROM_ROOT=$(CDPATH= cd -- "$DFU_ROM_CANDIDATE" 2>/dev/null && pwd -P) || break
                DFU_PORTS_ROOT="$DFU_ROM_ROOT/$DFU_PORTS_NAME"
                break 2
            fi
        done
    done
    if [ -z "$DFU_PORTS_ROOT" ] && [ -d "/mmc/ports" ]; then
        # muOS keeps the port folders here and only the launchers under ROMS.
        DFU_PORTS_ROOT="/mmc/ports"
    fi
    if [ -n "$DFU_PORTS_ROOT" ]; then
        DFU_PORT_DIR="$DFU_PORTS_ROOT/$DFU_ENTRY_PORT_NAME"
        DFU_USER_DATA_PORT_DIR="$DFU_PORTS_ROOT/$DFU_USER_DATA_PORT_NAME"
    else
        # Keep the executable package separate from shared owner data. This makes
        # loader-family rollback a launcher selection, while saves and settings
        # stay under the stable Daggerfall Unity data root.
        DFU_PORT_DIR="$DFU_LAUNCHER_DIR/$DFU_ENTRY_PORT_NAME"
        DFU_USER_DATA_PORT_DIR="$DFU_LAUNCHER_DIR/$DFU_USER_DATA_PORT_NAME"
    fi
fi
fi

mkdir -m 700 -p -- \
    "$DFU_PORT_DIR/apk" \
    "$DFU_PORT_DIR/runtime" \
    "$DFU_PORT_DIR/logs" \
    "$DFU_USER_DATA_PORT_DIR/gamedata" \
    "$DFU_USER_DATA_PORT_DIR/import" \
    "$DFU_USER_DATA_PORT_DIR/config" || {
    dfu_say 'Daggerfall Unity: cannot create the installed port layout'
    exit 72
}

DFU_PORT_DIR=$(CDPATH= cd -- "$DFU_PORT_DIR" 2>/dev/null && pwd -P) || {
    dfu_say 'Daggerfall Unity: cannot resolve the installed port directory'
    exit 72
}
DFU_USER_DATA_PORT_DIR=$(CDPATH= cd -- "$DFU_USER_DATA_PORT_DIR" 2>/dev/null && pwd -P) || {
    dfu_say 'Daggerfall Unity: cannot resolve the user data directory'
    exit 72
}
DFU_APK_DIR="$DFU_PORT_DIR/apk"
DFU_RUNTIME_DIR="$DFU_PORT_DIR/runtime"
# Preparation runs the same way on every firmware: the tools shipped next to
# the runtime are put on PATH first, and the firmware's own BusyBox is only used
# when a shipped tool cannot run here. The smoke test below is what decides it,
# so a system whose tools already work is still left untouched on disk.
DFU_PORTABLE_TOOLS_STATUS=fallback
if [ -d "$DFU_RUNTIME_DIR/portable-tools" ] &&
    "$DFU_RUNTIME_DIR/portable-tools/stat" -c '%s' -- / >/dev/null 2>&1 &&
    "$DFU_RUNTIME_DIR/portable-tools/find" "$DFU_RUNTIME_DIR" -maxdepth 0 \
        -printf '' >/dev/null 2>&1; then
    PATH="$DFU_RUNTIME_DIR/portable-tools:$PATH"
    export PATH
    DFU_PORTABLE_TOOLS_STATUS=active
fi
DFU_GAMEDATA_DIR="$DFU_USER_DATA_PORT_DIR/gamedata"
DFU_IMPORT_DIR="$DFU_USER_DATA_PORT_DIR/import"
DFU_CONFIG_DIR="$DFU_USER_DATA_PORT_DIR/config"
DFU_LOG_DIR="$DFU_PORT_DIR/logs"
DFU_PHASE052_CRASH_ATTRIBUTION_MARKER="${DFU_PHASE052_CRASH_ATTRIBUTION_MARKER:-$DFU_RUNTIME_DIR/phase052-sigsegv-attribution.enabled}"

# These names are the stable installed contract.  In ZIP fallback mode the
# runtime triggers the original DFU Import action after the authentic wizard
# exists; the picker bridge then consults DFU_IMPORT_DIR.  This launcher does
# only the measured preflight; the original importer owns archive operations,
# and the runtime removes the exact source only after managed success.
DFU_BINARY="${DFU_BINARY:-$DFU_RUNTIME_DIR/dfu-native-loader}"
DFU_PAYLOAD_DIR="${DFU_PAYLOAD_DIR:-$DFU_RUNTIME_DIR/payload}"
DFU_PROVIDER_PROBE="${DFU_PROVIDER_PROBE:-$DFU_RUNTIME_DIR/dfu-provider-probe}"
DFU_DIAG_SUPERVISOR="${DFU_DIAG_SUPERVISOR:-}"
DFU_DIAG_RECEIPT="${DFU_DIAG_RECEIPT:-}"
# The physically qualified DFU controller path is the normal production
# contract. Explicit pointer mode remains available for bounded diagnostics;
# publication=0 remains an explicit event-only diagnostic override.
DFU_INPUT_MODE="${DFU_INPUT_MODE:-gamepad}"
case "$DFU_INPUT_MODE" in
    pointer)
        DFU_INPUT_GAMEPAD_PUBLICATION=0
        ;;
    gamepad)
        DFU_INPUT_GAMEPAD_PUBLICATION="${DFU_INPUT_GAMEPAD_PUBLICATION:-1}"
        ;;
    *)
        dfu_say "Daggerfall Unity: invalid DFU_INPUT_MODE=$DFU_INPUT_MODE"
        exit 73
        ;;
esac
# Device text multipliers. DFU scales every label independently and has no
# global factor, so without these the whole interface falls back to the classic
# 5x7 size, which reads as unreadable on the 640x480 handheld screen. The
# runtime clamps a bad value back to its fallback, and any of these can be
# overridden from the environment before launch.
DFU_TEXT_SCALE="${DFU_TEXT_SCALE:-1.40}"
DFU_TEXT_SCALE_LOG="${DFU_TEXT_SCALE_LOG:-1.9}"
DFU_TEXT_SCALE_TALK="${DFU_TEXT_SCALE_TALK:-1.25}"
DFU_TEXT_SCALE_HUD="${DFU_TEXT_SCALE_HUD:-1.8}"
DFU_TEXT_SCALE_CLASS="${DFU_TEXT_SCALE_CLASS:-1.2}"
DFU_TEXT_SCALE_HISTORY="${DFU_TEXT_SCALE_HISTORY:-1.9}"
export DFU_TEXT_SCALE DFU_TEXT_SCALE_LOG DFU_TEXT_SCALE_TALK DFU_TEXT_SCALE_HUD \
    DFU_TEXT_SCALE_CLASS DFU_TEXT_SCALE_HISTORY

# Lab gate: exterior RMB draw-call batch.  Off for a normal launch; the test
# entry enables it to measure the dense city view without changing the
# qualified production presentation.
DFU_EXTERIOR_BLOCK_BATCH="${DFU_EXTERIOR_BLOCK_BATCH:-0}"
export DFU_EXTERIOR_BLOCK_BATCH

# Bounded frame-gap trace, opt-in through a marker file so a normal install
# stays quiet: the load screen logs every gap above 0.5 s, at most 200 lines,
# which is how a freeze between two locations is measured.
if [ -f "$DFU_PORT_DIR/.dfu-gap-log" ]; then
    DFU_GAP_LOG=1
fi
export DFU_GAP_LOG="${DFU_GAP_LOG:-0}"
# The FN performance overlay reads DRAW/TRI from the observatory; memory-only
# mode keeps its counters without opening the per-frame JSONL sink.
DFU_PERF_MEMORY_ONLY="${DFU_PERF_MEMORY_ONLY:-0}"
export DFU_PERF_MEMORY_ONLY

# Shedding the exterior before a dungeon build is qualified on 1 GiB-class
# devices (family 394+): the exit rebuilds the city synchronously and holds the
# player until a real doorway surface is proven. The owner keeps the same policy
# on every RAM class, including the 2 GiB unit; an explicit 0 still opts out.
DFU_DUNGEON_SHED_EXTERIOR="${DFU_DUNGEON_SHED_EXTERIOR:-1}"
export DFU_DUNGEON_SHED_EXTERIOR
printf 'memory-policy=dungeon-shed-exterior=%s\n' "$DFU_DUNGEON_SHED_EXTERIOR"

# Dungeon draw-call optimizations qualified in Phase 175 on the R36S: block
# dormancy, static prop merge and flat billboard batching.  They stayed lab
# gates (Phase 174 launcher environment) instead of production defaults, so a
# normal install rendered the dungeon at the unoptimized ~19 fps while the lab
# measured 23-28 on the same content.  An explicit 0 still opts out.
DFU_BLOCK_DORMANCY="${DFU_BLOCK_DORMANCY:-1}"
DFU_PROP_MERGE="${DFU_PROP_MERGE:-1}"
DFU_DUNGEON_FLATS_BATCH="${DFU_DUNGEON_FLATS_BATCH:-1}"
export DFU_BLOCK_DORMANCY DFU_PROP_MERGE DFU_DUNGEON_FLATS_BATCH
printf 'dungeon-policy=dormancy=%s prop-merge=%s flats-batch=%s\n' \
    "$DFU_BLOCK_DORMANCY" "$DFU_PROP_MERGE" "$DFU_DUNGEON_FLATS_BATCH"

# The governor's pre-load shed is on by default in its contract, but its
# environment reader treats an unset variable as false. Set it explicitly so a
# city-to-city save load really frees the city being left before the restore;
# "0" stays an opt-out.
DFU_SAVE_SHED="${DFU_SAVE_SHED:-1}"
export DFU_SAVE_SHED
printf 'memory-policy=save-shed=%s\n' "$DFU_SAVE_SHED"
# The port-owned cursor is an opt-in diagnostic/compatibility aid.  It is
# deliberately off for the normal Ports-menu launch and is exported so a
# controlled transaction can enable it without changing guest input.
DFU_VISUAL_CURSOR="${DFU_VISUAL_CURSOR:-0}"
DFU_INPUT_CONTRACT_DIAGNOSTICS="${DFU_INPUT_CONTRACT_DIAGNOSTICS:-0}"
DFU_AUTOMATED_INPUT_TEST="${DFU_AUTOMATED_INPUT_TEST:-0}"
DFU_AUTOMATED_INPUT_SOURCE="${DFU_AUTOMATED_INPUT_SOURCE:-}"
DFU_REQUIRE_PERSISTENT_STATE="${DFU_REQUIRE_PERSISTENT_STATE:-0}"
# Unity's Android Application.persistentDataPath is backed by the loader's
# files-dir.  Put that root under gamedata so the original importer owns the
# resulting DaggerfallUnity/Daggerfall/arena2 tree inside the user-facing
# persistent data area.  Keep the temporary cache and launcher configuration
# under config instead.
DFU_FILES_DIR="${DFU_FILES_DIR:-$DFU_GAMEDATA_DIR}"
DFU_ASSET_ROOT="${DFU_ASSET_ROOT:-$DFU_FILES_DIR/DaggerfallUnity/assets}"
# Controller profiles are shared user data.  Keep the directory below the
# persistent files root so runtime replacement cannot erase profiles or the
# selected profile.  The launcher/profile UI owns the same directory.
DFU_CONTROLLER_PROFILE_DIR="${DFU_CONTROLLER_PROFILE_DIR:-$DFU_FILES_DIR/controller-profiles}"
export DFU_CONTROLLER_PROFILE_DIR

# First-run settings: a fresh installation starts from the tuned device values
# (terrain distance, controller sensitivity, text scales, quality) instead of
# the stock defaults. An existing settings.ini is never touched, so a player's
# own settings survive every update. The template ships with the runtime and
# carries a placeholder for the per-install game data path.
DFU_SETTINGS_DEFAULT="${DFU_SETTINGS_DEFAULT:-$DFU_RUNTIME_DIR/settings.default.ini}"
DFU_SETTINGS_FILE="$DFU_FILES_DIR/DaggerfallUnity/settings.ini"
# The runtime scales pointer input between window pixels and the game's own
# resolution by reading this file, so it never has to call into Unity while it
# is still starting.
export DFU_GUEST_SETTINGS="$DFU_SETTINGS_FILE"
# The session log is not open yet, so the outcome is recorded here and written
# after the header: a firmware without a framebuffer console would otherwise
# never show a failed template install.
DFU_SETTINGS_DEFAULTS_STATUS="settings-defaults=preserved path=$DFU_SETTINGS_FILE"
if [ ! -e "$DFU_SETTINGS_FILE" ] && [ -f "$DFU_SETTINGS_DEFAULT" ] &&
   [ ! -L "$DFU_SETTINGS_DEFAULT" ] && [ ! -L "$DFU_SETTINGS_FILE" ]; then
    if mkdir -p -- "$DFU_FILES_DIR/DaggerfallUnity" 2>/dev/null &&
       sed "s|@DFU_GAMEDATA_DIR@|$DFU_GAMEDATA_DIR|g" "$DFU_SETTINGS_DEFAULT" \
           > "$DFU_SETTINGS_FILE.new" 2>/dev/null; then
        if mv -f -- "$DFU_SETTINGS_FILE.new" "$DFU_SETTINGS_FILE"; then
            DFU_SETTINGS_DEFAULTS_STATUS="settings-defaults=installed path=$DFU_SETTINGS_FILE"
        else
            rm -f -- "$DFU_SETTINGS_FILE.new"
            DFU_SETTINGS_DEFAULTS_STATUS="settings-defaults=FAIL reason=publish path=$DFU_SETTINGS_FILE"
        fi
    else
        rm -f -- "$DFU_SETTINGS_FILE.new"
        DFU_SETTINGS_DEFAULTS_STATUS="settings-defaults=FAIL reason=template-copy path=$DFU_SETTINGS_FILE template=$DFU_SETTINGS_DEFAULT"
    fi
elif [ ! -e "$DFU_SETTINGS_FILE" ]; then
    # A fresh install without the shipped tuned template runs on stock
    # defaults.  That is recoverable, but it is not an installed template and
    # the log has to say so instead of looking like a normal first run.
    DFU_SETTINGS_DEFAULTS_STATUS="settings-defaults=UNAVAILABLE reason=no-template template=$DFU_SETTINGS_DEFAULT path=$DFU_SETTINGS_FILE"
fi

# The same card can run on a handheld with another panel.  The shipped template
# is 640x480, so a 1080p device would render a quarter of its screen and
# upscale.  Follow the panel when it changes: the active framebuffer mode is the
# mode SDL hands to the runtime, and the preferred mode of the internal
# connector is the fallback.  On an unchanged panel the player's own resolution
# is kept, because every resolution works now.
DFU_SYS_CLASS="${DFU_SYS_CLASS:-/sys/class}"
DFU_DISPLAY_PROFILE_FILE="$DFU_FILES_DIR/DaggerfallUnity/.display-profile"

dfu_display_size_valid()
{
    case "${1:-}" in ''|*[!0-9]*) return 1 ;; esac
    case "${2:-}" in ''|*[!0-9]*) return 1 ;; esac
    [ "$1" -ge 320 ] && [ "$1" -le 8192 ] || return 1
    [ "$2" -ge 200 ] && [ "$2" -le 8192 ] || return 1
    [ "$1" -le $(( $2 * 4 )) ] || return 1
    [ "$2" -le $(( $1 * 4 )) ] || return 1
}

dfu_display_fb_geometry()
{
    local candidate=
    local fbset_bin=
    local mode=
    local size=

    if command -v fbset >/dev/null 2>&1; then
        fbset_bin=$(command -v fbset)
    else
        for candidate in /usr/sbin/fbset /usr/bin/fbset /sbin/fbset /bin/fbset; do
            if [ -x "$candidate" ]; then
                fbset_bin=$candidate
                break
            fi
        done
    fi
    if [ -n "$fbset_bin" ]; then
        size=$("$fbset_bin" -i -fb /dev/fb0 2>/dev/null |
            awk '/geometry/{print $2"x"$3; exit}')
        [ -n "$size" ] || size=$("$fbset_bin" 2>/dev/null |
            awk '/geometry/{print $2"x"$3; exit}')
        if [ -n "$size" ] &&
           dfu_display_size_valid "${size%x*}" "${size#*x}"; then
            printf '%s\n' "$size"
            return 0
        fi
    fi
    for candidate in "$DFU_SYS_CLASS/graphics/fb0/mode" \
                     "$DFU_SYS_CLASS/graphics/fb0/modes"; do
        [ -r "$candidate" ] || continue
        mode=$(cat -- "$candidate" 2>/dev/null) || mode=
        size=$(printf '%s\n' "$mode" |
            sed -n -e 's/.*:\([0-9][0-9]*x[0-9][0-9]*\).*/\1/p' \
                   -e 's/^\([0-9][0-9]*x[0-9][0-9]*\).*/\1/p' |
            head -n 1)
        if [ -n "$size" ] &&
           dfu_display_size_valid "${size%x*}" "${size#*x}"; then
            printf '%s\n' "$size"
            return 0
        fi
    done
    return 1
}

dfu_display_connector_mode()
{
    local connector=$1
    local accept=${2:-connected}
    local status=
    local mode=

    [ -r "$connector/modes" ] || return 1
    if [ "$accept" = connected ]; then
        [ -r "$connector/status" ] || return 1
        [ "$(cat -- "$connector/status" 2>/dev/null)" = connected ] || return 1
    elif [ -r "$connector/status" ]; then
        status=$(cat -- "$connector/status" 2>/dev/null) || status=
        [ "$status" = disconnected ] && return 1
    fi
    { read -r mode < "$connector/modes"; } 2>/dev/null || return 1
    [ -n "$mode" ] || return 1
    printf '%s\n' "$mode"
}

dfu_display_panel()
{
    local size=
    local width=
    local height=
    local connector=
    local name=

    # The active framebuffer geometry is the panel on fbdev firmware.  Knulli
    # H700 programs a double-height virtual buffer (720x1440 for a 720x720
    # panel), so virtual_size is not a resolution.  fbset/fb0/mode report the
    # active xres/yres.  DRM connector modes are the fallback for mainline
    # firmware.
    if size=$(dfu_display_fb_geometry); then
        printf '%s\n' "$size"
        return 0
    fi
    for name in eDP DSI LVDS DPI; do
        for connector in "$DFU_SYS_CLASS"/drm/card*-*"$name"*; do
            [ -d "$connector" ] || continue
            size=$(dfu_display_connector_mode "$connector") || continue
            dfu_display_size_valid "${size%x*}" "${size#*x}" || continue
            printf '%s\n' "$size"
            return 0
        done
    done
    # Some vendor kernels report the internal panel as "unknown" instead of
    # "connected".  It is still the screen the game runs on, so accept an
    # internal connector that has modes and is not explicitly disconnected.
    for name in eDP DSI LVDS DPI; do
        for connector in "$DFU_SYS_CLASS"/drm/card*-*"$name"*; do
            [ -d "$connector" ] || continue
            size=$(dfu_display_connector_mode "$connector" any) || continue
            dfu_display_size_valid "${size%x*}" "${size#*x}" || continue
            printf '%s\n' "$size"
            return 0
        done
    done
    for connector in "$DFU_SYS_CLASS"/drm/card*-*/; do
        [ -d "$connector" ] || continue
        size=$(dfu_display_connector_mode "$connector") || continue
        dfu_display_size_valid "${size%x*}" "${size#*x}" || continue
        printf '%s\n' "$size"
        return 0
    done
    if [ -r "$DFU_SYS_CLASS/graphics/fb0/virtual_size" ]; then
        size=$(cat -- "$DFU_SYS_CLASS/graphics/fb0/virtual_size" 2>/dev/null) ||
            size=
        width=${size%%,*}
        height=${size#*,}
        if dfu_display_size_valid "$width" "$height"; then
            printf '%sx%s\n' "$width" "$height"
            return 0
        fi
    fi
    return 1
}

dfu_display_settings_value()
{
    local key=$1
    local file=${2:-$DFU_SETTINGS_FILE}

    awk -F= -v key="$key" '
        { name = $1; gsub(/[ \t]/, "", name) }
        name == key { value = $2; gsub(/[ \t]/, "", value); print value; exit }
    ' "$file" 2>/dev/null
}

dfu_display_profile_record()
{
    local panel=$1

    # exfat-fuse (Knulli) stalls on mktemp/rename in this tree: the launch
    # froze inside `mktemp .display-profile.XXXXXX`.  Eight bytes of state do
    # not need an atomic publish, so write the file in place and never rename.
    printf '%s\n' "$panel" >"$DFU_DISPLAY_PROFILE_FILE" 2>/dev/null || true
    return 0
}

dfu_display_profile_apply()
{
    local panel=
    local width=
    local height=
    local recorded=
    local current_width=
    local current_height=
    local new_width=
    local new_height=
    local mode=
    local tmp=
    local display_profile_reason=
    local same_aspect=1
    local cw=
    local ch=

    if [ "${DFU_ALLOW_GUEST_RESOLUTION:-0}" = 1 ]; then
        printf 'display-profile=preserved reason=guest-resolution-allowed\n' >&2
        return 0
    fi
    panel=$(dfu_display_panel) || panel=
    if [ -z "$panel" ]; then
        printf 'display-profile=unavailable reason=no-panel-mode\n' >&2
        return 0
    fi
    width=${panel%x*}
    height=${panel#*x}
    if ! dfu_display_size_valid "$width" "$height"; then
        printf 'display-profile=ignored panel=%s reason=implausible-size\n' "$panel" >&2
        return 0
    fi
    if [ -L "$DFU_SETTINGS_FILE" ]; then
        printf 'display-profile=preserved panel=%s reason=settings-is-symlink\n' \
            "$panel" >&2
        return 0
    fi
    if [ ! -f "$DFU_SETTINGS_FILE" ]; then
        printf 'display-profile=preserved panel=%s reason=no-settings-file\n' \
            "$panel" >&2
        return 0
    fi
    if [ -f "$DFU_DISPLAY_PROFILE_FILE" ] &&
       [ ! -L "$DFU_DISPLAY_PROFILE_FILE" ]; then
        { read -r recorded < "$DFU_DISPLAY_PROFILE_FILE"; } 2>/dev/null || recorded=
    fi
    current_width=$(dfu_display_settings_value ResolutionWidth) ||
        current_width=
    current_height=$(dfu_display_settings_value ResolutionHeight) ||
        current_height=
    printf 'display-profile=check panel=%s recorded=%s resolution=%sx%s\n' \
        "$panel" "${recorded:-none}" "${current_width:-none}" \
        "${current_height:-none}" >&2
    if [ -z "$current_width" ] || [ -z "$current_height" ]; then
        printf 'display-profile=preserved panel=%s reason=resolution-keys-missing\n' \
            "$panel" >&2
        return 0
    fi
    # Same panel: keep the player's chosen resolution.  On a square or
    # portrait panel a different aspect would make the managed layout and
    # the guest buffer disagree, so that case is re-seated.  Landscape
    # panels keep any recorded size: the presenter scales it, and a 4:3
    # choice on a 16:9 panel is a legitimate player choice.  Ladder stops
    # are integer-truncated, so accept up to 1% aspect drift.
    same_aspect=1
    if [ "$height" -ge "$width" ]; then
        same_aspect=0
        if dfu_display_size_valid "$current_width" "$current_height"; then
            cw=$(( 10#$current_width * height * 1000 ))
            ch=$(( 10#$current_height * width * 1000 ))
            if [ "$cw" -ge $(( ch * 99 / 100 )) ] &&
               [ "$cw" -le $(( ch * 101 / 100 )) ]; then
                same_aspect=1
            fi
        fi
    fi
    if [ "$recorded" = "$panel" ] && [ "$same_aspect" -eq 1 ]; then
        printf 'display-profile=preserved panel=%s resolution=%sx%s reason=panel-unchanged\n' \
            "$panel" "$current_width" "$current_height" >&2
        return 0
    fi
    if [ "$current_width" = "$width" ] && [ "$current_height" = "$height" ]; then
        dfu_display_profile_record "$panel"
        printf 'display-profile=recorded panel=%s resolution=%sx%s note=settings-already-match\n' \
            "$panel" "$width" "$height" >&2
        return 0
    fi
    # First launch on this panel, or the card moved to another device: the
    # guest resolution has to be a size this panel can present.  A resolution
    # the player chose on an already recorded panel is kept above, because the
    # runtime scales any guest size into the live drawable.
    display_profile_reason=panel-changed
    if [ "$recorded" = "$panel" ]; then
        display_profile_reason=aspect-mismatch
    fi
    tmp=$(mktemp "$DFU_FILES_DIR/DaggerfallUnity/.settings.XXXXXX" 2>/dev/null) || {
        printf 'display-profile=FAIL panel=%s reason=mktemp\n' "$panel" >&2
        return 0
    }
    if ! sed -e "s|^ResolutionWidth[[:space:]]*=.*|ResolutionWidth = $width|" \
             -e "s|^ResolutionHeight[[:space:]]*=.*|ResolutionHeight = $height|" \
             "$DFU_SETTINGS_FILE" > "$tmp" 2>/dev/null; then
        rm -f -- "$tmp"
        printf 'display-profile=FAIL panel=%s reason=rewrite\n' "$panel" >&2
        return 0
    fi
    new_width=$(dfu_display_settings_value ResolutionWidth "$tmp") || new_width=
    new_height=$(dfu_display_settings_value ResolutionHeight "$tmp") || new_height=
    if [ "$new_width" != "$width" ] || [ "$new_height" != "$height" ] ||
       [ "$(wc -l < "$DFU_SETTINGS_FILE")" != "$(wc -l < "$tmp")" ]; then
        rm -f -- "$tmp"
        printf 'display-profile=FAIL panel=%s reason=verify\n' "$panel" >&2
        return 0
    fi
    mode=$(stat -c '%a' -- "$DFU_SETTINGS_FILE" 2>/dev/null) || mode=
    [ -n "$mode" ] && chmod "$mode" "$tmp" 2>/dev/null
    if ! mv -f -- "$tmp" "$DFU_SETTINGS_FILE"; then
        rm -f -- "$tmp"
        printf 'display-profile=FAIL panel=%s reason=publish\n' "$panel" >&2
        return 0
    fi
    dfu_display_profile_record "$panel"
    printf 'display-profile=applied panel=%s resolution=%sx%s previous=%sx%s reason=%s\n' \
        "$panel" "$width" "$height" "$current_width" "$current_height" \
        "$display_profile_reason" >&2
    return 0
}

# SDL only knows the pads compiled into its own database. The port ships the
# community database next to the runtime so a handpad that was never tested on
# this device still maps to the same buttons instead of the raw ordinal guess.
# A caller-supplied path (for example the frontend's generated database for an
# unknown pad) must be read before the variable is reset, otherwise the explicit
# request is silently replaced by "no database".
DFU_GAMECONTROLLERDB_REQUESTED="${DFU_GAMECONTROLLERDB:-}"
DFU_GAMECONTROLLERDB=""
for DFU_GAMECONTROLLERDB_CANDIDATE in \
    "$DFU_GAMECONTROLLERDB_REQUESTED" \
    "${SDL_GAMECONTROLLERCONFIG_FILE:-}" \
    "$DFU_RUNTIME_DIR/gamecontrollerdb.txt" \
    "$DFU_LAUNCHER_DIR/gamecontrollerdb.txt"; do
    [ -n "$DFU_GAMECONTROLLERDB_CANDIDATE" ] || continue
    if [ -f "$DFU_GAMECONTROLLERDB_CANDIDATE" ]; then
        DFU_GAMECONTROLLERDB="$DFU_GAMECONTROLLERDB_CANDIDATE"
        break
    fi
done
if [ -n "$DFU_GAMECONTROLLERDB" ]; then
    export DFU_GAMECONTROLLERDB
else
    unset DFU_GAMECONTROLLERDB
fi
# The frontend builds its pad mapping from its own input configuration.  On the
# GO-Super that generated line can leave the right stick unmapped and give the
# guide button the right stick's slot, which hides R3 and FN from SDL entirely.
# Repair only that exact shape, only for that exact pad; a firmware that already
# maps rightstick and guide is left untouched.
if [ -n "${SDL_GAMECONTROLLERCONFIG:-}" ] &&
   printf '%s\n' "$SDL_GAMECONTROLLERCONFIG" |
       grep -qE 'GO-Super Gamepad.*,guide:b15,' &&
   ! printf '%s\n' "$SDL_GAMECONTROLLERCONFIG" |
       grep -qE 'GO-Super Gamepad.*rightstick:'; then
    DFU_REPAIRED_CONFIG=
    while IFS= read -r DFU_MAPPING_LINE; do
        case "$DFU_MAPPING_LINE" in
            *"GO-Super Gamepad"*",guide:b15,"*)
                DFU_MAPPING_LINE=${DFU_MAPPING_LINE/",guide:b15,"/",rightstick:b15,guide:b16,"}
                ;;
            *"GO-Super Gamepad"*",guide:b15")
                DFU_MAPPING_LINE=${DFU_MAPPING_LINE/",guide:b15"/",rightstick:b15,guide:b16"}
                ;;
        esac
        DFU_REPAIRED_CONFIG="${DFU_REPAIRED_CONFIG:+$DFU_REPAIRED_CONFIG
}$DFU_MAPPING_LINE"
    done <<EOF
$SDL_GAMECONTROLLERCONFIG
EOF
    export SDL_GAMECONTROLLERCONFIG="$DFU_REPAIRED_CONFIG"
    printf 'controller-mapping=repaired pad=GO-Super rightstick=b15 guide=b16\n' >&2
fi
DFU_CACHE_DIR="${DFU_CACHE_DIR:-$DFU_CONFIG_DIR/cache}"
DFU_OWNER_DATA_ROOT="${DFU_OWNER_DATA_ROOT:-$DFU_PAYLOAD_DIR/assets/bin/Data}"
DFU_COOKED_DATA_DIR="${DFU_COOKED_DATA_DIR:-$DFU_ASSET_ROOT/PortableCookedRuntime}"
DFU_PORTABLE_COOKED_CONFIG="${DFU_PORTABLE_COOKED_CONFIG:-$DFU_CONFIG_DIR/portable-cooked-runtime.ini}"
DFU_KEYBINDS_INSTALLER="${DFU_KEYBINDS_INSTALLER:-$DFU_RUNTIME_DIR/dfu-keybinds-install}"
DFU_KEYBINDS_DEFAULT="${DFU_KEYBINDS_DEFAULT:-$DFU_RUNTIME_DIR/KeyBinds.txt}"
DFU_KEYBINDS_PATH="${DFU_KEYBINDS_PATH:-$DFU_FILES_DIR/DaggerfallUnity/KeyBinds.txt}"
mkdir -m 700 -p -- "$DFU_FILES_DIR" "$DFU_CACHE_DIR" || {
    dfu_say 'Daggerfall Unity: cannot create the runtime cache directories'
    exit 72
}
# The same broken GO-Super line can also sit in the database file the runtime
# loads after SDL starts, where it would override the repaired environment
# string. Rewrite that one pad's line into a cache copy and point the runtime at
# it; every other line and every other pad stays byte for byte identical.
if [ -n "${DFU_GAMECONTROLLERDB:-}" ] && [ -f "$DFU_GAMECONTROLLERDB" ] &&
   grep -qE 'GO-Super Gamepad.*,guide:b15,' "$DFU_GAMECONTROLLERDB" &&
   ! grep -qE 'GO-Super Gamepad.*rightstick:' "$DFU_GAMECONTROLLERDB"; then
    DFU_DB_REPAIRED="$DFU_CACHE_DIR/gamecontrollerdb.go-super.txt"
    if awk '
        /GO-Super Gamepad/ && /,guide:b15,/ && !/rightstick:/ {
            gsub(/,guide:b15,/, ",rightstick:b15,guide:b16,")
        }
        { print }
    ' "$DFU_GAMECONTROLLERDB" >"$DFU_DB_REPAIRED" 2>/dev/null
    then
        export DFU_GAMECONTROLLERDB="$DFU_DB_REPAIRED"
        printf 'controller-db=repaired pad=GO-Super source=%s\n' \
            "$DFU_DB_REPAIRED" >&2
    else
        rm -f -- "$DFU_DB_REPAIRED"
    fi
fi

if [ ! -f "$DFU_BINARY" ] || [ ! -x "$DFU_BINARY" ]; then
    # The session log is created later, so name the missing file directly
    # instead of pointing at a log that does not exist yet.
    dfu_say "Daggerfall Unity: runtime is incomplete: $DFU_BINARY is missing or not executable"
    printf 'Daggerfall Unity: runtime is incomplete: %s\n' "$DFU_BINARY" >&2
    exit 73
fi

# Phase 052 crash attribution is an explicit, installed diagnostic switch for
# the next manual development launch.  The ordinary Ports-menu launch has no
# marker and therefore retains the existing opt-in DFU_DIAG_* behavior.  The
# marker is content-checked and may not be a symlink.  `enabled` arms only the
# in-process receipt: the live Development payload showed Unity's debugger
# attachment dialog when the outer ptrace supervisor was also armed.  Keep
# ptrace available only through the explicit `enabled-ptrace` value or the
# existing DFU_DIAG_SUPERVISOR environment override.
DFU_PHASE052_SIGSEGV_ATTRIBUTION=0
DFU_PHASE052_MARKER_VALUE=
if [ -f "$DFU_PHASE052_CRASH_ATTRIBUTION_MARKER" ] &&
   [ ! -L "$DFU_PHASE052_CRASH_ATTRIBUTION_MARKER" ]; then
    DFU_PHASE052_MARKER_VALUE=$(<"$DFU_PHASE052_CRASH_ATTRIBUTION_MARKER")
fi
case "$DFU_PHASE052_MARKER_VALUE" in
    enabled)
        DFU_PHASE052_SIGSEGV_ATTRIBUTION=1
        ;;
    enabled-ptrace)
        DFU_PHASE052_SIGSEGV_ATTRIBUTION=1
        DFU_DIAG_SUPERVISOR="${DFU_DIAG_SUPERVISOR:-$DFU_RUNTIME_DIR/dfu-ptrace-supervisor}"
        ;;
esac
if [ "$DFU_PHASE052_SIGSEGV_ATTRIBUTION" = 1 ] && [ -z "$DFU_DIAG_RECEIPT" ]; then
    # The native writer creates a fresh receipt exclusively. A repeated
    # marker-enabled launch must retain the preceding session's evidence.
    DFU_PHASE052_RECEIPT_DIR=$(mktemp -d "$DFU_LOG_DIR/phase052-sigsegv-attribution.XXXXXX") || {
        dfu_say 'Daggerfall Unity: cannot create a fresh diagnostic receipt directory'
        exit 73
    }
    DFU_DIAG_RECEIPT="$DFU_PHASE052_RECEIPT_DIR/receipt"
fi
if [ -n "$DFU_DIAG_SUPERVISOR" ] &&
   { [ ! -f "$DFU_DIAG_SUPERVISOR" ] ||
     [ -L "$DFU_DIAG_SUPERVISOR" ] ||
     [ ! -x "$DFU_DIAG_SUPERVISOR" ]; }; then
    dfu_say "Daggerfall Unity: diagnostic supervisor unavailable: $DFU_DIAG_SUPERVISOR"
    exit 73
fi

cd "$DFU_PORT_DIR" || {
    dfu_say "Daggerfall Unity: cannot enter the port directory: $DFU_PORT_DIR"
    exit 72
}

# PortMaster convention: the session log is log.txt in the port root, and the
# previous two sessions are kept so the run that reproduced a fault survives the
# following launch. Rotation keeps the folder bounded on a small SD card.
DFU_LOG_FILE="$DFU_PORT_DIR/log.txt"
DFU_LOG_PREV="$DFU_PORT_DIR/log.prev.txt"
DFU_LOG_PREV2="$DFU_PORT_DIR/log.prev2.txt"
if [ -f "$DFU_LOG_FILE" ] && [ -s "$DFU_LOG_FILE" ]; then
    if [ -f "$DFU_LOG_PREV" ]; then
        mv -f "$DFU_LOG_PREV" "$DFU_LOG_PREV2" 2>/dev/null || true
    fi
    mv -f "$DFU_LOG_FILE" "$DFU_LOG_PREV" 2>/dev/null || true
fi
exec >> "$DFU_LOG_FILE" 2>&1 || {
    dfu_say "Daggerfall Unity: cannot open the session log: $DFU_LOG_FILE"
    exit 72
}
printf '=== Daggerfall Unity native port ===\n'
printf '%s\n' "$DFU_SETTINGS_DEFAULTS_STATUS"
printf 'session-start=%s\n' "$(date -u '+%Y-%m-%dT%H:%M:%SZ' 2>/dev/null)"
printf 'log=%s\n' "$DFU_LOG_FILE"
if [ "$DFU_MESSAGE_TTY" = /dev/null ]; then
    printf 'console-messages=log-only reason=splash-progress\n'
else
    printf 'console-messages=tty path=%s\n' "$DFU_MESSAGE_TTY"
fi
printf 'port-dir=%s\n' "$DFU_PORT_DIR"
printf 'runtime=%s\n' "$DFU_RUNTIME_DIR"
printf 'portable-tools=%s\n' "$DFU_PORTABLE_TOOLS_STATUS"
printf 'gamedata=%s import=%s config=%s logs=%s\n' \
    "$DFU_GAMEDATA_DIR" "$DFU_IMPORT_DIR" "$DFU_CONFIG_DIR" "$DFU_LOG_DIR"
printf 'controller-profiles=%s\n' "$DFU_CONTROLLER_PROFILE_DIR"
printf 'input-policy=mode=%s publication=%s\n' \
    "$DFU_INPUT_MODE" "$DFU_INPUT_GAMEPAD_PUBLICATION"
printf 'input-contract-diagnostics=%s\n' "$DFU_INPUT_CONTRACT_DIAGNOSTICS"
printf 'visual-cursor=%s\n' "$DFU_VISUAL_CURSOR"
printf 'phase052-sigsegv-attribution=%s\n' \
    "$DFU_PHASE052_SIGSEGV_ATTRIBUTION"
if [ "$DFU_PHASE052_SIGSEGV_ATTRIBUTION" -eq 1 ]; then
    printf 'phase052-sigsegv-receipt=%s supervisor=%s marker=%s\n' \
        "$DFU_DIAG_RECEIPT" "$DFU_DIAG_SUPERVISOR" \
        "$DFU_PHASE052_MARKER_VALUE"
fi

# Firmware swap managers differ: AmberELEC mounts an SD-card swapfile at
# priority 10000 with swappiness 1; Knulli, ROCKNIX and muOS may already own a
# zram or swap device.  The launcher therefore keys on capabilities, not on the
# firmware name: root, the 1 GiB class, an active zram device or a loadable
# zram module.  It reuses an active device and never resizes it.  Every step is
# best effort: a missing module or a failed command leaves the normal launch
# untouched, and any existing swapfile stays as the fallback.
dfu_zram_arm_swappiness()
{
    local current=

    current=$(cat /proc/sys/vm/swappiness 2>/dev/null)
    case "$current" in
        ''|*[!0-9]*) current=60 ;;
    esac
    # Keep the value from before the first change; a repeated arm must not
    # overwrite it with the already-raised 100.
    [ "$DFU_ZRAM_SWAPPINESS_CHANGED" -eq 1 ] ||
        DFU_ZRAM_SWAPPINESS=$current
    if [ "$current" -ge 100 ]; then
        printf 'memory-policy=zram=swappiness value=%s previous=%s reason=at-least-100\n' \
            "$current" "$current"
        return 0
    fi
    if dfu_zram_write /proc/sys/vm/swappiness 100; then
        DFU_ZRAM_SWAPPINESS_CHANGED=1
        printf 'memory-policy=zram=swappiness value=100 previous=%s\n' "$current"
        return 0
    fi
    printf 'memory-policy=zram=swappiness-failed previous=%s\n' "$current"
    return 1
}

# Pick the first supported compressor in preference order and leave the kernel
# default alone when the device advertises none of them.  The sysfs file lists
# the active choice in brackets, for example "[lzo] deflate".
dfu_zram_pick_algorithm()
{
    local sysdir=${1:-/sys/block/zram0}
    local available= candidate= current=0 normalized=

    available=$(cat "$sysdir/comp_algorithm" 2>/dev/null) || return 1
    [ -n "$available" ] || return 1
    normalized=${available//[/}
    normalized=${normalized//]/}
    for candidate in lz4 lzo-rle lzo zstd deflate; do
        case " $normalized " in
            *" $candidate "*) ;;
            *) continue ;;
        esac
        current=0
        case "$available" in
            *"[$candidate]"*) current=1 ;;
        esac
        if [ "$current" -eq 1 ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
        if dfu_zram_write "$sysdir/comp_algorithm" "$candidate"; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    return 1
}

dfu_zram_start()
{
    local memtotal=0 max_memtotal=1572864 attempt=0
    local zram_priority= other_priority= zram_device= zram_used=
    local zram_algorithm= zram_config=
    local modprobe_bin= mkswap_bin= swapon_bin= swapoff_bin=

    zram_config=${DFU_ZRAM:-${DFU_AMBERELEC_ZRAM:-1}}
    case "$zram_config" in
        1) ;;
        *)
            printf 'memory-policy=zram=off reason=config value=%s\n' "$zram_config"
            return 0
            ;;
    esac
    memtotal=$(awk '/^MemTotal:/{print $2; exit}' /proc/meminfo 2>/dev/null)
    case "$memtotal" in
        ''|*[!0-9]*) memtotal=0 ;;
    esac
    case "${DFU_ZRAM_MAX_KB:-}" in
        ''|*[!0-9]*)
            case "${DFU_AMBERELEC_ZRAM_MAX_KB:-}" in
                ''|*[!0-9]*) ;;
                *) max_memtotal=$DFU_AMBERELEC_ZRAM_MAX_KB ;;
            esac
            ;;
        *) max_memtotal=$DFU_ZRAM_MAX_KB ;;
    esac
    if [ "$memtotal" -le 0 ] || [ "$memtotal" -ge "$max_memtotal" ]; then
        printf 'memory-policy=zram=skip reason=ram-class memtotal-kb=%s max-kb=%s\n' \
            "$memtotal" "$max_memtotal"
        return 0
    fi
    # The 1 GiB class is the only place where the port manages zram.  A
    # non-root firmware is used only when passwordless sudo is available; the
    # port itself stays non-root and the privileged commands are narrow.
    DFU_ZRAM_PRIVILEGE=
    if [ "$(id -u 2>/dev/null)" = 0 ]; then
        DFU_ZRAM_PRIVILEGE=root
    elif command -v sudo >/dev/null 2>&1 &&
         sudo -n true 2>/dev/null; then
        DFU_ZRAM_PRIVILEGE=sudo
        printf 'memory-policy=zram=privilege value=sudo\n'
    else
        printf 'memory-policy=zram=skip reason=not-root\n'
        return 0
    fi
    swapoff_bin=$(dfu_zram_tool swapoff 2>/dev/null) || swapoff_bin=
    swapon_bin=$(dfu_zram_tool swapon 2>/dev/null) || swapon_bin=
    if grep -q '^/dev/zram' /proc/swaps 2>/dev/null; then
        zram_device=$(awk '$1 ~ /^\/dev\/zram/ {print $1; exit}' \
            /proc/swaps 2>/dev/null)
        zram_priority=$(awk '$1 ~ /^\/dev\/zram/ {print $5; exit}' \
            /proc/swaps 2>/dev/null)
        zram_used=$(awk '$1 ~ /^\/dev\/zram/ {print $4; exit}' \
            /proc/swaps 2>/dev/null)
        other_priority=$(awk '
            BEGIN { max = -2147483648 }
            $1 != "Filename" && $1 !~ /^\/dev\/zram/ && NF >= 5 {
                if ($5 + 0 > max) { max = $5 + 0; seen = 1 }
            }
            END { if (seen) print max }
        ' /proc/swaps 2>/dev/null)
        case "$zram_priority" in
            ''|*[!0-9-]*) zram_priority=-1 ;;
        esac
        case "$zram_used" in
            ''|*[!0-9]*) zram_used=-1 ;;
        esac
        printf 'memory-policy=zram=reuse reason=already-active device=%s priority=%s other-priority=%s used-kb=%s\n' \
            "${zram_device:-none}" "$zram_priority" "${other_priority:-none}" "$zram_used"
        if [ "$DFU_ZRAM_PRIVILEGE" = sudo ]; then
            printf 'memory-policy=zram=reuse-skip reason=firmware-owned device=%s\n' \
                "${zram_device:-none}"
            return 0
        fi
        if [ -z "$other_priority" ] ||
           [ "$zram_priority" -gt "$other_priority" ]; then
            dfu_zram_arm_swappiness || true
        elif [ "$zram_used" -eq 0 ] && [ -n "$zram_device" ]; then
            if [ -n "$swapoff_bin" ] && [ -n "$swapon_bin" ] &&
               "$swapoff_bin" "$zram_device" 2>/dev/null; then
                if "$swapon_bin" -p 20000 "$zram_device" 2>/dev/null &&
                   awk -v dev="$zram_device" '
                       $1 == dev && $5 == 20000 { found = 1 }
                       END { exit(found ? 0 : 1) }
                   ' /proc/swaps 2>/dev/null; then
                    printf 'memory-policy=zram=reprioritized device=%s old-priority=%s new-priority=20000 used-kb=0\n' \
                        "$zram_device" "$zram_priority"
                    dfu_zram_arm_swappiness || true
                else
                    printf 'memory-policy=zram=reprioritize-failed device=%s stage=swapon\n' \
                        "$zram_device"
                fi
            else
                printf 'memory-policy=zram=reprioritize-failed device=%s stage=swapoff\n' \
                    "$zram_device"
            fi
        else
            printf 'memory-policy=zram=reuse-skip reason=priority used-kb=%s swappiness=unchanged\n' \
                "$zram_used"
        fi
        return 0
    fi
    # An initialized zram device can also be a mounted filesystem.  Never reset
    # or reformat one that is in use: skip and let the firmware keep it.
    if awk '$1 == "/dev/zram0" { found = 1 } END { exit(found ? 0 : 1) }' \
        /proc/mounts 2>/dev/null; then
        printf 'memory-policy=zram=skip reason=device-in-use device=/dev/zram0\n'
        return 0
    fi
    if [ -d /sys/block/zram0/holders ] &&
       [ -n "$(ls -A /sys/block/zram0/holders 2>/dev/null)" ]; then
        printf 'memory-policy=zram=skip reason=device-in-use device=/dev/zram0 holders=present\n'
        return 0
    fi
    modprobe_bin=$(dfu_zram_tool modprobe 2>/dev/null) || modprobe_bin=
    if [ -n "$modprobe_bin" ]; then
        dfu_zram_run "$modprobe_bin" zram 2>/dev/null || true
    fi
    while [ ! -e /dev/zram0 ] && [ "$attempt" -lt 10 ]; do
        sleep 0.1 2>/dev/null
        attempt=$((attempt + 1))
    done
    if [ ! -e /dev/zram0 ]; then
        printf 'memory-policy=zram=skip reason=no-device\n'
        return 0
    fi
    # A previous failed attempt can leave an initialized but unswapped device.
    # Reset it only when /proc/swaps and /proc/mounts prove nothing is using it.
    if [ -e /sys/block/zram0/disksize ] &&
       [ "$(cat /sys/block/zram0/disksize 2>/dev/null)" != 0 ]; then
        if ! dfu_zram_write /sys/block/zram0/reset 1; then
            printf 'memory-policy=zram=skip reason=reset\n'
            return 0
        fi
    fi
    zram_algorithm=$(dfu_zram_pick_algorithm /sys/block/zram0 2>/dev/null) || \
        zram_algorithm=
    if [ -n "$zram_algorithm" ]; then
        printf 'memory-policy=zram=algorithm value=%s\n' "$zram_algorithm"
    else
        printf 'memory-policy=zram=algorithm value=default reason=unavailable\n'
    fi
    mkswap_bin=$(dfu_zram_tool mkswap 2>/dev/null) || mkswap_bin=
    if [ -z "$mkswap_bin" ]; then
        printf 'memory-policy=zram=skip reason=mkswap-tool\n'
        return 0
    fi
    if [ -z "$swapon_bin" ]; then
        printf 'memory-policy=zram=skip reason=swapon-tool\n'
        return 0
    fi
    if ! dfu_zram_write /sys/block/zram0/disksize 768M; then
        printf 'memory-policy=zram=skip reason=disksize\n'
        return 0
    fi
    if ! dfu_zram_run "$mkswap_bin" /dev/zram0 >/dev/null 2>&1; then
        printf 'memory-policy=zram=skip reason=mkswap\n'
        return 0
    fi
    if ! dfu_zram_run "$swapon_bin" -p 20000 /dev/zram0 2>/dev/null; then
        printf 'memory-policy=zram=skip reason=swapon\n'
        return 0
    fi
    if ! grep -q '^/dev/zram0' /proc/swaps 2>/dev/null; then
        printf 'memory-policy=zram=skip reason=swap-not-listed\n'
        return 0
    fi
    printf 'memory-policy=zram=active size=768M priority=20000\n'
    dfu_zram_arm_swappiness || true
}

dfu_zram_start

dfu_install_keybinds()
{
    local keybinds_parent="${DFU_KEYBINDS_PATH%/*}"

    if [ "$keybinds_parent" = "$DFU_KEYBINDS_PATH" ]; then
        keybinds_parent=.
    fi
    if [ -L "$keybinds_parent" ] ||
       { [ -e "$keybinds_parent" ] && [ ! -d "$keybinds_parent" ]; }; then
        printf 'keybinds=PRESERVED_UNSAFE target=%s warning=parent-is-not-managed-directory\n' \
            "$DFU_KEYBINDS_PATH"
        return 0
    fi
    mkdir -m 700 -p -- "$keybinds_parent" || {
        printf 'keybinds=FAIL target=%s reason=cannot-create-parent\n' \
            "$DFU_KEYBINDS_PATH"
        return 1
    }
    if [ ! -f "$DFU_KEYBINDS_INSTALLER" ] ||
       [ -L "$DFU_KEYBINDS_INSTALLER" ] ||
       [ ! -x "$DFU_KEYBINDS_INSTALLER" ]; then
        printf 'keybinds=FAIL target=%s reason=installer-unavailable path=%s\n' \
            "$DFU_KEYBINDS_PATH" "$DFU_KEYBINDS_INSTALLER"
        return 1
    fi
    if [ ! -f "$DFU_KEYBINDS_DEFAULT" ] ||
       [ -L "$DFU_KEYBINDS_DEFAULT" ]; then
        printf 'keybinds=FAIL target=%s reason=default-unavailable path=%s\n' \
            "$DFU_KEYBINDS_PATH" "$DFU_KEYBINDS_DEFAULT"
        return 1
    fi
    dfu_run_child "$DFU_KEYBINDS_INSTALLER" \
        --default "$DFU_KEYBINDS_DEFAULT" \
        --target "$DFU_KEYBINDS_PATH"
}

printf 'keybinds-default=%s\n' "$DFU_KEYBINDS_DEFAULT"
printf 'keybinds-target=%s\n' "$DFU_KEYBINDS_PATH"
dfu_install_keybinds || exit 74

DFU_PREPARE_SCRIPT="${DFU_PREPARE_SCRIPT:-$DFU_RUNTIME_DIR/prepare_dfu_runtime.sh}"
if [ ! -f "$DFU_PREPARE_SCRIPT" ] || [ ! -x "$DFU_PREPARE_SCRIPT" ]; then
    DFU_PREPARE_SCRIPT="$DFU_LAUNCHER_DIR/prepare_dfu_runtime.sh"
fi
if [ ! -f "$DFU_PREPARE_SCRIPT" ] || [ ! -x "$DFU_PREPARE_SCRIPT" ]; then
    printf 'Daggerfall Unity: first-run preparation helper is missing\n'
    exit 73
fi

# A user may drop either the unpacked tree (gamedata/arena2) or an archive of
# it (gamedata/arena2.zip) and expect the port to sort it out. Extract the first
# archive found in gamedata/ only when the tree is absent, then normalise both
# layouts: an inner arena2/ARENA2 directory, or the files at the archive root.
dfu_expand_gamedata_archive()
{
    staging="$DFU_GAMEDATA_DIR/.arena2-extract.$$"
    target="$DFU_GAMEDATA_DIR/arena2"
    archive=""
    extracted=0

    if [ -d "$DFU_GAMEDATA_DIR/arena2" ] || [ -d "$DFU_GAMEDATA_DIR/ARENA2" ]; then
        return 0
    fi
    archive=$(find "$DFU_GAMEDATA_DIR" -maxdepth 1 -type f -iname '*.zip' \
        -print -quit 2>/dev/null)
    if [ -z "$archive" ]; then
        return 0
    fi
    printf 'gamedata-archive=%s\n' "$archive"
    rm -rf -- "$staging"
    mkdir -p -- "$staging" 2>/dev/null || return 0
    if command -v unzip >/dev/null 2>&1; then
        dfu_run_child unzip -q -o "$archive" -d "$staging" >/dev/null 2>&1 &&
            extracted=1
    fi
    if [ "$extracted" -eq 0 ] && command -v bsdtar >/dev/null 2>&1; then
        dfu_run_child bsdtar -xf "$archive" -C "$staging" >/dev/null 2>&1 &&
            extracted=1
    fi
    if [ "$extracted" -eq 0 ] && command -v 7z >/dev/null 2>&1; then
        dfu_run_child 7z x -y -o"$staging" "$archive" >/dev/null 2>&1 &&
            extracted=1
    fi
    if [ "$extracted" -eq 0 ] && command -v python3 >/dev/null 2>&1; then
        dfu_run_child python3 -m zipfile -e "$archive" "$staging" \
            >/dev/null 2>&1 && extracted=1
    fi
    if [ "$extracted" -ne 1 ]; then
        rm -rf -- "$staging"
        printf 'gamedata-archive=FAILED reason=no-extractor\n'
        return 0
    fi
    if [ -d "$staging/arena2" ]; then
        mv -- "$staging/arena2" "$target" || {
            rm -rf -- "$staging"
            printf 'gamedata-archive=FAILED reason=move-failed\n'
            return 0
        }
    elif [ -d "$staging/ARENA2" ]; then
        mv -- "$staging/ARENA2" "$target" || {
            rm -rf -- "$staging"
            printf 'gamedata-archive=FAILED reason=move-failed\n'
            return 0
        }
    else
        # An archive that produced nothing must not be published as an empty
        # arena2 directory: the next launch short-circuits on its presence and
        # the archive is never retried.
        if [ -z "$(find "$staging" -mindepth 1 -maxdepth 1 -print -quit 2>/dev/null)" ]; then
            rm -rf -- "$staging"
            printf 'gamedata-archive=FAILED reason=empty-archive\n'
            return 0
        fi
        mv -- "$staging" "$target" || {
            rm -rf -- "$staging"
            printf 'gamedata-archive=FAILED reason=move-failed\n'
            return 0
        }
    fi
    rm -rf -- "$staging"
    if [ -n "$(find "$target" -mindepth 1 -maxdepth 1 -print -quit 2>/dev/null)" ]; then
        printf 'gamedata-archive=extracted path=%s\n' "$target"
    else
        printf 'gamedata-archive=FAILED reason=empty-archive\n'
    fi
}
dfu_expand_gamedata_archive

# The frontend's service environment may export an unversioned EGL/GL selector
# (dArkOS EmulationStation exports SDL_VIDEO_EGL_DRIVER), which the native loader
# must not inherit.  SDL_VIDEODRIVER is deliberately kept: on a compositor
# firmware (Wayland/X11) it is the session's own choice and forcing KMSDRM there
# cannot become DRM master.  When it is unset the loader picks KMSDRM itself.
unset SDL_VIDEO_EGL_DRIVER
unset SDL_VIDEO_GL_DRIVER
# A driver inherited from the frontend's service environment can block inside
# SDL_OpenAudioDevice (ROCKNIX exports pulseaudio).  Let SDL autodetect instead,
# unless the frontend asked for a specific backend through DFU_AUDIODRIVER.
# ROCKNIX is the case that matters: it exposes a PulseAudio-compatible socket,
# SDL prefers Pulse over ALSA there, and the Pulse path costs about three
# frames per second in the dungeon on the RK3326 (measured: 14 with Pulse,
# 17 with ALSA on the same scene).  The default stays ALSA only on ROCKNIX, so
# every other firmware keeps exactly the autodetected driver it qualified with.
if [ -z "${DFU_AUDIODRIVER:-}" ] && [ -r /etc/os-release ] &&
   grep -q '^OS_NAME="ROCKNIX"' /etc/os-release 2>/dev/null; then
    DFU_AUDIODRIVER=alsa
fi
if [ -n "${DFU_AUDIODRIVER:-}" ]; then
    SDL_AUDIODRIVER="$DFU_AUDIODRIVER"
    export SDL_AUDIODRIVER
    printf 'audio-policy=driver=%s source=%s\n' "$SDL_AUDIODRIVER" \
        "${DFU_AUDIODRIVER:+DFU_AUDIODRIVER}"
else
    unset SDL_AUDIODRIVER
fi
unset AUDIODEV

dfu_launcher_prepare_provider_shim()
{
    local provider_path
    local provider_name
    local probe_output
    local shim_root

    if [ ! -f "$DFU_PROVIDER_PROBE" ] ||
       [ -L "$DFU_PROVIDER_PROBE" ] ||
       [ ! -x "$DFU_PROVIDER_PROBE" ]; then
        printf 'graphics-provider-probe=UNAVAILABLE path=%s\n' \
            "$DFU_PROVIDER_PROBE"
        return 0
    fi
    probe_output=$(mktemp "${TMPDIR:-/tmp}/dfu-provider-probe.XXXXXX" \
        2>/dev/null) || probe_output=""
    if [ -z "$probe_output" ]; then
        printf 'graphics-provider-probe=FAIL reason=mktemp path=%s\n' \
            "$DFU_PROVIDER_PROBE"
        return 0
    fi
    if dfu_run_child "$DFU_PROVIDER_PROBE" >"$probe_output" 2>/dev/null; then
        provider_path=$(head -n 1 -- "$probe_output" 2>/dev/null)
    else
        provider_path=""
    fi
    rm -f -- "$probe_output"
    if [ -n "$provider_path" ]; then
        case "$provider_path" in
            /*) ;;
            *)
                printf 'graphics-provider-probe=INVALID path=%s\n' \
                    "$provider_path"
                return 0
                ;;
        esac
        if [ ! -f "$provider_path" ] || [ -L "$provider_path" ]; then
            printf 'graphics-provider-probe=INVALID path=%s\n' \
                "$provider_path"
            return 0
        fi
        printf 'graphics-provider-probe=PASS path=%s\n' "$provider_path"
    else
        printf 'graphics-provider-probe=FAIL path=%s\n' \
            "$DFU_PROVIDER_PROBE"
        return 0
    fi

    shim_root=$(mktemp -d "${TMPDIR:-/tmp}/dfu-provider-shim.XXXXXX") || {
        printf 'graphics-provider-shim=FAIL reason=mktemp\n'
        return 0
    }
    for provider_name in libEGL.so.1 libEGL.so libGLESv2.so.2 libGLESv2.so; do
        if ! ln -s -- "$provider_path" "$shim_root/$provider_name"; then
            rm -rf -- "$shim_root"
            printf 'graphics-provider-shim=FAIL reason=alias name=%s\n' \
                "$provider_name"
            return 0
        fi
    done
    if [ "$(readlink -- "$shim_root/libEGL.so.1")" != "$provider_path" ] ||
       [ "$(readlink -- "$shim_root/libEGL.so")" != "$provider_path" ] ||
       [ "$(readlink -- "$shim_root/libGLESv2.so.2")" != "$provider_path" ] ||
       [ "$(readlink -- "$shim_root/libGLESv2.so")" != "$provider_path" ]; then
        rm -rf -- "$shim_root"
        printf 'graphics-provider-shim=FAIL reason=canonical-binding\n'
        return 0
    fi
    DFU_PROVIDER_SHIM_DIR="$shim_root"
    DFU_PROVIDER_PATH="$provider_path"
    export DFU_PROVIDER_PATH DFU_PROVIDER_SHIM_DIR
    printf 'graphics-provider-shim=PASS path=%s aliases=4\n' "$shim_root"
}

# The shim is prepared before the first-run screen so that screen resolves
# the same EGL/GLES provider as the runtime, but the runtime library path
# is only changed for the runtime itself and for that screen.
dfu_launcher_activate_provider_shim()
{
    if [ -n "${DFU_PROVIDER_SHIM_DIR:-}" ] &&
       [ -d "$DFU_PROVIDER_SHIM_DIR" ]; then
        export LD_LIBRARY_PATH="$DFU_PROVIDER_SHIM_DIR${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    fi
    return 0
}

dfu_launcher_prepare_provider_shim

export DFU_APK_DIR DFU_PREPARE_SCRIPT
DFU_PREPARE_PROGRESS="$DFU_PORT_DIR/logs/prepare-progress.txt"
# Knulli's wrapper replaces PortMaster's SDL helper with a framebuffer shim
# before this launcher starts. The splash then polls this file on tmpfs, so
# its reads never interleave with the preparation writes on the exfat card.
case "${DFU_CONTROL_FOLDER:-}" in
    */dfu-portmaster-shim*) DFU_PREPARE_PROGRESS=/tmp/dfu-preparation-progress ;;
esac
export DFU_PREPARE_PROGRESS
# Select+Start kill switch; the game reads the pad natively.
if [ "${DFU_WRAPPED:-0}" != 1 ]; then
    $GPTOKEYB2 "dfu-native-load" > /dev/null 2>&1 &
fi

# Release the frontend before anything takes the display.  The splash and the
# first-run preparation both draw through KMSDRM, so calling the platform hook
# only just before the game left the frontend owning the panel while the splash
# tried to become DRM master.
if [ "${DFU_WRAPPED:-0}" != 1 ] &&
   command -v pm_platform_helper >/dev/null 2>&1; then
    pm_platform_helper "$DFU_BINARY" || {
        dfu_say 'Daggerfall Unity: pm_platform_helper failed'
        exit 74
    }
fi

# The splash is worth showing only when preparation is actually slow.  A first
# launch always is; a repeat launch re-hashes only after a deployment, and that
# is exactly the run whose previous duration was long.  A truly identical
# repeat finished in under two seconds, so it gets no black panel.
prepare_seconds_prev=0
if [ -r "$DFU_PORT_DIR/logs/prepare-seconds.txt" ]; then
    read -r prepare_seconds_prev <"$DFU_PORT_DIR/logs/prepare-seconds.txt" ||
        prepare_seconds_prev=0
fi
case "$prepare_seconds_prev" in ''|*[!0-9]*) prepare_seconds_prev=0 ;; esac
dfu_splash_is_safe()
{
    local dir fstype
    # Read the mount table instead of asking stat: the port puts its own stat
    # first in PATH, and that one deliberately implements only the -c fields
    # the preparation uses.
    dir=$(cd -- "$DFU_RUNTIME_DIR" 2>/dev/null && pwd -P) || return 0
    fstype=$(awk -v target="$dir" '
        function unescape(text) { gsub(/\\040/, " ", text); return text }
        {
            mount = unescape($2)
            if (mount == "/" || target == mount || index(target, mount "/") == 1) {
                if (length(mount) >= best) {
                    best = length(mount)
                    type = $3
                }
            }
        }
        END { if (type != "") print type }
    ' "${DFU_MOUNT_TABLE:-/proc/mounts}" 2>/dev/null)
    case "$fstype" in
        fuseblk|fuse|fuse.*)
            # The wrapper's shim removed PortMaster's SDL resolution helper,
            # so the splash is the only pre-game display client and its
            # progress file lives on tmpfs. It still waits for the frontend
            # teardown below.
            case "${DFU_CONTROL_FOLDER:-}" in
                */dfu-portmaster-shim*) return 0 ;;
            esac
            return 1
            ;;
    esac
    return 0
}

# A quick reuse prediction: the stamp exists, the manifest is not newer than
# it, and no APK was staged after it. In that state the preparation will take
# the fast path in about a second, so the splash would only flash and then
# restore the console logo before the game. A clean install or a deployment
# makes this false and the splash is shown.
dfu_fast_stamp_reuse_likely()
{
    local stamp="$DFU_CONFIG_DIR/preparation-fast.v1"
    local manifest="$DFU_RUNTIME_DIR/dfu-preparation.manifest"
    local newer
    [ -f "$stamp" ] && [ -f "$manifest" ] || return 1
    [ "$manifest" -nt "$stamp" ] && return 1
    newer=$(find "$DFU_APK_DIR" -maxdepth 1 -type f -name '*.apk' \
        -newer "$stamp" -print -quit 2>/dev/null)
    [ -z "$newer" ] || return 1
    return 0
}

# A deployment stages a new APK with a newer mtime than the fast stamp. The
# next preparation is then stale even if the previous one took a second, so
# the splash must be shown instead of a long black console wait.
dfu_apk_staged_after_stamp()
{
    local stamp="$DFU_CONFIG_DIR/preparation-fast.v1"
    local newer
    [ -f "$stamp" ] || return 1
    newer=$(find "$DFU_APK_DIR" -maxdepth 1 -type f -name '*.apk' \
        -newer "$stamp" -print -quit 2>/dev/null)
    [ -n "$newer" ]
}

# Knulli (exfat-fuse) stalls when the SDL/EGL splash runs during the full
# extraction and its framebuffer console deadlocks while the frontend still
# holds the display, so those installs skip both.  The log keeps the phases.
if { [ ! -f "$DFU_RUNTIME_DIR/dfu-preparation.manifest" ] ||
     [ "$prepare_seconds_prev" -ge 2 ] ||
     dfu_apk_staged_after_stamp; } &&
   ! dfu_fast_stamp_reuse_likely &&
   dfu_splash_is_safe; then
    # The frontend released the display just before this process started.
    # Give its last modeset and console restore a moment to settle before the
    # splash takes the card, otherwise the splash can enter the same vblank
    # wait that the console text did.
    sleep 1
    dfu_splash_start "$DFU_BINARY" \
        "$DFU_PREPARE_PROGRESS"
else
    if dfu_fast_stamp_reuse_likely; then
        printf 'splash=skipped reason=fast-reuse\n'
    else
        printf 'splash=skipped reason=%s\n' \
            "$(dfu_splash_is_safe && printf repeat-fast || printf fuse-mount)"
    fi
    # The console keeps the previous session's progress lines, so the new
    # launch would otherwise print its first phrase under a stale copy of the
    # same phrase. Clear once when the picture splash is not in use.
    if [ -n "${CUR_TTY:-}" ] && [ -w "$CUR_TTY" ] &&
       dfu_console_writes_safe; then
        printf '\033[2J\033[H' >"$CUR_TTY" 2>/dev/null || true
    fi
fi
prepare_started_at=$SECONDS
# Preparation is the longest step of a first launch. Run it as a child and
# wait, exactly like the runtime: bash defers traps until a foreground command
# returns, so a frontend HUP/INT/TERM would otherwise be ignored for minutes.
"$DFU_PREPARE_SCRIPT" \
    --port-dir "$DFU_PORT_DIR" \
    --apk-dir "$DFU_APK_DIR" \
    --runtime-dir "$DFU_RUNTIME_DIR" \
    --gamedata-dir "$DFU_GAMEDATA_DIR" \
    --app-assets-dir "$DFU_ASSET_ROOT" \
    --config-dir "$DFU_CONFIG_DIR" \
    --message-tty "$DFU_MESSAGE_TTY" &
DFU_PREPARE_PID=$!
DFU_CHILD_PID=$DFU_PREPARE_PID
if wait "$DFU_PREPARE_PID"; then
    DFU_PREPARE_STATUS=0
else
    DFU_PREPARE_STATUS=$?
fi
DFU_CHILD_PID=""
printf '%s\n' "$((SECONDS - prepare_started_at))" \
    >"$DFU_PORT_DIR/logs/prepare-seconds.txt" 2>/dev/null || true
splash_was_started=${DFU_SPLASH_PID:-}
dfu_splash_stop
if [ -n "$splash_was_started" ]; then
    # The splash restored the console mode on exit; let that settle before
    # the runtime takes the card again.
    sleep 1
fi
if [ "$DFU_PREPARE_STATUS" -ne 0 ]; then
    if [ ! -e "$DFU_GAMEDATA_DIR/arena2" ] &&
       [ ! -e "$DFU_GAMEDATA_DIR/ARENA2" ] &&
       [ -z "$(find "$DFU_IMPORT_DIR" -mindepth 1 -maxdepth 1 -type f \
            -iname '*.zip' -print -quit 2>/dev/null)" ]; then
        dfu_say 'Daggerfall Unity requires both user inputs:'
        dfu_say "  exact approved v1.1.1.9 ARM64 IL2CPP APK in $DFU_APK_DIR"
        dfu_say "  complete ARENA2 tree in $DFU_GAMEDATA_DIR/arena2, or arena2.zip in $DFU_GAMEDATA_DIR"
    else
        # The preparation script states its own reason on the last
        # preparation=FAIL line; repeat it here so the user is not sent to the
        # log for something that fits on one line.
        prepare_reason=$(grep -a '^preparation=FAIL' "$DFU_LOG_FILE" \
            2>/dev/null | tail -n 1)
        if [ -n "$prepare_reason" ]; then
            dfu_say "Daggerfall Unity: $prepare_reason"
            dfu_say "Daggerfall Unity: full log: $DFU_LOG_FILE"
        else
            dfu_say "Daggerfall Unity: APK preparation failed; see $DFU_LOG_FILE"
        fi
    fi
    exit 75
fi
dfu_splash_stop

if [ ! -d "$DFU_PAYLOAD_DIR" ]; then
    dfu_say 'Daggerfall Unity: prepared runtime payload is missing'
    exit 73
fi

DFU_PREPARATION_MANIFEST="$DFU_RUNTIME_DIR/dfu-preparation.manifest"
DFU_PREPARED_FAMILY=$(awk -F= '$1 == "family" { print $2; exit }' \
    "$DFU_PREPARATION_MANIFEST" 2>/dev/null || true)
DFU_UI_HOOK_CONTRACT=$(awk -F= '$1 == "ui-hook-contract" { print $2; exit }' \
    "$DFU_PREPARATION_MANIFEST" 2>/dev/null || true)
case "$DFU_PREPARED_FAMILY" in
    portable-runtime-v2-*)
        [ "$DFU_UI_HOOK_CONTRACT" = owner-on-gui-listbox-draw-v1 ] || {
            printf 'Daggerfall Unity: Runtime V2 UI hook contract is missing or invalid\n'
            exit 79
        }
        ;;
esac
printf 'ui-hook-contract=%s family=%s\n' \
    "${DFU_UI_HOOK_CONTRACT:-missing}" "${DFU_PREPARED_FAMILY:-unknown}"
# Compact device-generated families never open the PC-cooked pack; only its
# absence is tolerated, a pack that is present must still be complete.
dfu_cooked_runtime_check()
{
    case "$DFU_PREPARED_FAMILY" in
        portable-runtime-v2-r36s-compact-astc-texture-*)
            if [ ! -e "$DFU_COOKED_DATA_DIR" ] && [ ! -L "$DFU_COOKED_DATA_DIR" ]; then
                return 0
            fi
            ;;
    esac
    [ -d "$DFU_COOKED_DATA_DIR" ] && [ ! -L "$DFU_COOKED_DATA_DIR" ] &&
        [ -f "$DFU_COOKED_DATA_DIR/manifest.ini" ] &&
        [ -f "$DFU_COOKED_DATA_DIR/.portable-cooked-runtime-staged" ]
}

case "$DFU_PREPARED_FAMILY" in
portable-runtime-v2-r36s-compact-astc-texture-ui322-20261128-082549-934|portable-runtime-v2-r36s-compact-astc-texture-ui323-20261130-122042-597|portable-runtime-v2-r36s-compact-astc-texture-ui324-20261130-133921-786|portable-runtime-v2-r36s-compact-astc-texture-ui325-20261130-141836-360|portable-runtime-v2-r36s-compact-astc-texture-ui326-20261130-153922-964|portable-runtime-v2-r36s-compact-astc-texture-ui327-20261206-093943-301|portable-runtime-v2-r36s-compact-astc-texture-ui328-20261206-112942-683|portable-runtime-v2-r36s-compact-astc-texture-ui329-20261206-123810-137|portable-runtime-v2-r36s-compact-astc-texture-ui330-20261206-135558-941|portable-runtime-v2-r36s-compact-astc-texture-ui331-20261206-143335-140|portable-runtime-v2-r36s-compact-astc-texture-ui332-20261206-160604-743|portable-runtime-v2-r36s-compact-astc-texture-ui334-20261206-164417-542|portable-runtime-v2-r36s-compact-astc-texture-ui335-20261206-173209-898|portable-runtime-v2-r36s-compact-astc-texture-rdbbudget-20261208-143842-853|portable-runtime-v2-r36s-compact-astc-texture-travelmap-20261208-161557-231|portable-runtime-v2-r36s-compact-astc-texture-uifont-20261208-165437-188|portable-runtime-v2-r36s-compact-astc-texture-fontfix-20261208-173501-447|portable-runtime-v2-r36s-compact-astc-texture-buttonhints-20261210-153726-368|portable-runtime-v2-r36s-compact-astc-texture-wizardnav-20261210-164436-119|portable-runtime-v2-r36s-compact-astc-texture-startplay-20261210-184113-013|portable-runtime-v2-r36s-compact-astc-texture-hintfix-20261210-202149-338|portable-runtime-v2-r36s-compact-astc-texture-selecthint-20261211-093610-567)
        dfu_cooked_runtime_check || {
                printf 'Daggerfall Unity: Portable Cooked Runtime data is missing: %s\n' \
                    "$DFU_COOKED_DATA_DIR"
                exit 79
            }
        if [ -L "$DFU_PORTABLE_COOKED_CONFIG" ]; then
            printf 'Daggerfall Unity: cooked-runtime config is a symlink: %s\n' \
                "$DFU_PORTABLE_COOKED_CONFIG"
            exit 79
        fi
        if [ ! -e "$DFU_PORTABLE_COOKED_CONFIG" ]; then
            DFU_COOKED_CONFIG_TMP=$(mktemp \
                "$DFU_CONFIG_DIR/.portable-cooked-runtime.XXXXXX") || exit 79
            if ! printf '%s\n' \
                'Schema=1' \
                'Profile=Balanced' \
                'Enabled=true' \
                'DirectStaticPages=true' \
                'AllowLegacyFallback=true' \
                'CookedPackPreferred=true' \
                'TargetFrameRate=30' \
                'WorldRenderScale=1.0' \
                'KeepUiHudResolution=true' \
                'EnableDiagnostics=true' >"$DFU_COOKED_CONFIG_TMP"; then
                rm -f -- "$DFU_COOKED_CONFIG_TMP"
                exit 79
            fi
            chmod 600 -- "$DFU_COOKED_CONFIG_TMP" || {
                rm -f -- "$DFU_COOKED_CONFIG_TMP"
                exit 79
            }
            mv -- "$DFU_COOKED_CONFIG_TMP" "$DFU_PORTABLE_COOKED_CONFIG" || {
                rm -f -- "$DFU_COOKED_CONFIG_TMP"
                exit 79
            }
            printf 'portable-cooked-config=created profile=Balanced path=%s\n' \
                "$DFU_PORTABLE_COOKED_CONFIG"
        else
            printf 'portable-cooked-config=preserved path=%s profile=%s\n' \
                "$DFU_PORTABLE_COOKED_CONFIG" \
                "$(awk -F= '$1 == "Profile" { print $2; exit }' \
                    "$DFU_PORTABLE_COOKED_CONFIG" 2>/dev/null || printf UNKNOWN)"
        fi
        printf 'portable-cooked-data=ready path=%s manifest=%s\n' \
            "$DFU_COOKED_DATA_DIR" "$DFU_COOKED_DATA_DIR/manifest.ini"
        ;;
    stock)
        printf 'portable-cooked-data=not-selected family=stock\n'
        ;;
    *)
        printf 'Daggerfall Unity: preparation family is unavailable\n'
        exit 79
        ;;
esac

DFU_VALIDATE_ARENA2_SCRIPT="${DFU_VALIDATE_ARENA2_SCRIPT:-$DFU_RUNTIME_DIR/validate_dfu_arena2.sh}"
if [ ! -f "$DFU_VALIDATE_ARENA2_SCRIPT" ] ||
   [ ! -x "$DFU_VALIDATE_ARENA2_SCRIPT" ]; then
    DFU_VALIDATE_ARENA2_SCRIPT="$DFU_LAUNCHER_DIR/validate_dfu_arena2.sh"
fi
if [ ! -f "$DFU_VALIDATE_ARENA2_SCRIPT" ] ||
   [ ! -x "$DFU_VALIDATE_ARENA2_SCRIPT" ]; then
    printf 'Daggerfall Unity: Arena2 validation helper is missing\n'
    exit 73
fi

DFU_DIRECT_ARENA2="$DFU_GAMEDATA_DIR/arena2"
DFU_UPPER_ARENA2="$DFU_GAMEDATA_DIR/ARENA2"
# The game resolves the data folder as gamedata/arena2, and Linux filesystems
# are case-sensitive.  A user who drops the classic ARENA2 folder as-is would
# otherwise fail on ext4 while the same copy works on FAT.  Rename the folder
# once; the contents are untouched and the rename is reversible.  On FAT the
# lowercase test already succeeds, so nothing happens.
if [ ! -d "$DFU_DIRECT_ARENA2" ] && [ ! -L "$DFU_DIRECT_ARENA2" ]; then
    for dfu_arena2_candidate in "$DFU_GAMEDATA_DIR"/*; do
        [ -d "$dfu_arena2_candidate" ] || continue
        [ ! -L "$dfu_arena2_candidate" ] || continue
        case "$(basename -- "$dfu_arena2_candidate" | tr '[:upper:]' '[:lower:]')" in
            arena2)
                if mv -- "$dfu_arena2_candidate" "$DFU_DIRECT_ARENA2" 2>/dev/null; then
                    printf 'arena2-case=migrated old=%s new=arena2\n' \
                        "$(basename -- "$dfu_arena2_candidate")"
                fi
                break
                ;;
        esac
    done
    unset dfu_arena2_candidate
fi
DFU_AUTO_IMPORT=0
DFU_DATA_MODE=missing

dfu_persistent_state_preflight()
{
    local settings_path="$DFU_FILES_DIR/DaggerfallUnity/settings.ini"
    local settings_value
    local show_options
    local startup_ui

    [ "$DFU_REQUIRE_PERSISTENT_STATE" = 1 ] || return 0
    [ -d "$DFU_GAMEDATA_DIR" ] && [ ! -L "$DFU_GAMEDATA_DIR" ] || {
        printf 'persistent-state=FAIL reason=gamedata-missing path=%s\n' \
            "$DFU_GAMEDATA_DIR"
        return 1
    }
    [ -d "$DFU_DIRECT_ARENA2" ] && [ ! -L "$DFU_DIRECT_ARENA2" ] || {
        printf 'persistent-state=FAIL reason=arena2-missing path=%s\n' \
            "$DFU_DIRECT_ARENA2"
        return 1
    }
    [ -f "$settings_path" ] && [ ! -L "$settings_path" ] || {
        printf 'persistent-state=FAIL reason=settings-missing path=%s\n' \
            "$settings_path"
        return 1
    }
    settings_value=$(awk '
        /^[[:space:]]*MyDaggerfallPath[[:space:]]*=/ {
            value = $0
            sub(/^[[:space:]]*MyDaggerfallPath[[:space:]]*=/, "", value)
            sub(/^[[:space:]]*/, "", value)
            sub(/[[:space:]]*$/, "", value)
            print value
            exit
        }
    ' "$settings_path")
    [ "$settings_value" = "$DFU_GAMEDATA_DIR" ] || {
        printf 'persistent-state=FAIL reason=settings-path value=%s expected=%s\n' \
            "${settings_value:-MISSING}" "$DFU_GAMEDATA_DIR"
        return 1
    }
    "$DFU_VALIDATE_ARENA2_SCRIPT" "$DFU_DIRECT_ARENA2" >/dev/null || {
        printf 'persistent-state=FAIL reason=arena2-validator\n'
        return 1
    }
    if [ "$DFU_PREPARED_FAMILY" = portable ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-development ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-isolation-release ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-framework-profiling ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-framework-no-profiler-recorder ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-source-timings ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-clean-performance ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-global-array-clean-performance ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-array-perf-diagnostics ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-array-activation-diagnostics ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-array-slot-reject-reasons-diagnostics ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-array-shader-packaging-fix-diagnostics ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-array-freeze-isolation-clean-runtime ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-device-pause-diagnostic-release ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-generic-diagnostic-toolbox-release ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-terrain-solid-albedo-diagnostic ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-terrain-solid-albedo-release-equivalent ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-rk3326-low-end-renderer ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-rk3326-low-end-renderer-release-20260928-01 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-rk3326-dungeonblock-culling-ab-release-20261007 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-rk3326-dungeonblock-culling-ab-release-20261007-02 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-rk3326-production-release-20261010-084837-560 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-rk3326-production-release-20261011-194929-282 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-far-only-diagnostic-release-20261020-061826-666 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261028-051840-324 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261028-090320-144 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261028-173829-789 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261029-125918-888 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261029-194218-177 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261030-073721-511 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261030-114127-899 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261030-214101-524 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261031-083949-353 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261031-191003-638 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261101-120206-654 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261101-170923-483 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-device-generated-release-20261102-093517-465 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-memory-counters-20261106-132747-550 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-memory-snapshot-20261106-164150-531 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-stale-reader-fix-20261106-204320-677 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-arena2-disk-experiment-20261107-055336-347 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-texture-16bit-experiment-20261107-112827-597 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-probe-20261107-141326-764 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-probe-v2-20261107-160150-565 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-job-20261107-192236-054 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-plugin-20261107-201648-160 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui-20261107-212323-496 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-city-20261107-215141-600 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-final-20261108-063630-790 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui2-20261108-111928-479 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui3-20261108-153116-563 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui4-20261108-174450-772 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui5-20261108-191032-134 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui6-20261108-201055-266 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui7-20261108-205454-002 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui8-20261108-212406-852 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui9-20261109-055532-489 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui10-20261109-063650-129 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui11-20261109-072156-968 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui12-20261109-083043-465 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui13-20261109-094355-061 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui14-20261109-110054-487 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui15-20261109-115639-996 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui16-20261109-124623-230 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui17-20261109-133153-151 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui18-20261109-140201-623 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui19-20261109-143807-484 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui20-20261109-150226-926 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui21-20261109-152400-983 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui22-20261109-165651-190 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui23-20261109-173353-514 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui24-20261109-175117-713 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui25-20261109-182630-478 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui26-20261109-184854-365 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui27-20261109-190724-983 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui28-20261109-192843-610 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui29-20261109-194813-756 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui30-20261109-200553-047 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui31-20261109-203020-364 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui32-20261109-205452-687 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui33-20261109-211226-769 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui34-20261109-213329-979 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui35-20261109-220004-818 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui36-20261109-222557-085 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui37-20261109-224800-132 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui38-20261109-230804-626 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui39-20261109-232347-191 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui40-20261109-233914-288 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui41-20261110-051402-515 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui42-20261110-061035-898 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui43-20261110-063240-783 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui44-20261110-091920-773 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui45-20261110-100252-562 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui46-20261110-103315-962 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui47-20261110-105152-267 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui48-20261110-110702-320 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui49-20261110-112308-214 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui50-20261110-115800-870 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui51-20261110-122155-494 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui52-20261110-130650-031 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui53-20261110-131613-298 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui54-20261110-133555-698 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui55-20261110-140828-427 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui56-20261110-143240-622 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui57-20261110-145700-085 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui58-20261110-151705-916 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui59-20261110-153129-202 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui60-20261110-154840-810 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui61-20261110-161256-963 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui62-20261110-163050-585 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui63-20261110-165356-804 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui64-20261110-172937-654 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui65-20261110-181215-749 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui66-20261110-183012-700 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui67-20261110-184953-492 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui68-20261110-192440-944 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui69-20261110-194131-952 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui70-20261110-201453-142 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui71-20261110-212116-143 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui72-20261110-213445-815 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui73-20261110-215423-142 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui74-20261111-064522-399 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui76-20261111-072206-079 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui77-20261111-074903-337 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui78-20261111-090042-613 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui79-20261111-104224-386 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui80-20261111-120029-530 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui81-20261111-184137-153 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui82-20261111-191400-848 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui83-20261111-222451-285 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui84-20261112-052214-068 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui85-20261112-085841-367 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui86-20261112-091732-462 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui87-20261112-092217-412 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui88-20261112-102303-739 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui89-20261112-131106-656 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui90-20261112-195247-186 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui91-20261112-203031-825 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui92-20261112-204932-557 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui93-20261112-212645-424 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui94-20261112-220053-191 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui95-20261112-222809-537 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui96-20261113-065253-496 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui97-20261113-073358-810 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui98-20261113-075526-359 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui99-20261113-081624-663 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui100-20261113-085418-551 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui101-20261113-092404-125 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui102-20261113-095823-112 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui103-20261113-105105-076 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui104-20261113-123919-338 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui105-20261113-125549-618 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui106-20261113-133403-400 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui107-20261113-134600-326 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui108-20261113-141324-953 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui109-20261113-151520-255 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui110-20261113-155525-530 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui111-20261113-163526-100 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui112-20261113-165314-001 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui113-20261113-181321-232 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui114-20261113-194249-664 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui115-20261114-055825-759 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui116-20261114-062231-476 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui117-20261114-073606-195 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui118-20261114-075921-232 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui119-20261114-081315-349 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui120-20261114-091803-456 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui121-20261114-094730-681 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui122-20261114-123551-244 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui123-20261114-133603-950 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui124-20261114-140242-887 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui125-20261114-154013-173 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui127-20261114-160742-000 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui128-20261114-190131-052 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui129-20261114-194321-594 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui130-20261114-200303-768 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui131-20261114-203751-185 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui132-20261114-210716-399 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui133-20261114-211417-383 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui134-20261115-054141-659 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui135-20261115-074030-177 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui136-20261115-091916-672 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui137-20261115-092916-954 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui138-20261115-095654-719 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui139-20261115-102218-071 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui140-20261115-105424-660 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui141-20261115-112512-533 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui142-20261115-120156-446 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui143-20261115-123814-998 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui144-20261115-142031-481 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui145-20261115-151055-229 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui146-20261115-153517-647 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui147-20261115-163533-934 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui148-20261115-173240-240 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui149-20261115-175746-579 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui150-20261115-181329-971 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui151-20261115-185545-741 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui152-20261115-192446-610 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui153-20261115-203559-198 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui154-20261116-094558-749 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui155-20261116-102604-777 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui156-20261116-104512-608 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui158-20261116-111807-554 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui159-20261116-114633-233 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui160-20261116-122704-436 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui161-20261116-124619-742 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui162-20261116-130552-157 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui163-20261116-131540-108 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui164-20261116-133006-312 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui165-20261116-134942-425 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui166-20261116-140503-959 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui167-20261116-162108-075 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui169-20261116-181253-024 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui170-20261116-182827-042 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui171-20261116-193454-004 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui172-20261116-195215-230 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui173-20261117-070711-368 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui174-20261117-073704-390 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui175-20261117-081145-924 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui176-20261117-083523-201 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui177-20261117-085132-148 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui179-20261117-091204-417 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui180-20261117-095117-471 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui181-20261117-100835-824 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui182-20261117-104522-718 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui183-20261117-110845-810 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui184-20261117-115937-801 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui185-20261117-124124-490 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui186-20261117-130147-085 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui187-20261117-134919-951 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui188-20261117-140343-250 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui189-20261117-142804-216 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui190-20261117-145658-285 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui191-20261117-153601-183 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui192-20261117-160703-652 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui193-20261117-162600-461 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui194-20261117-164623-300 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui195-20261117-170347-960 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui196-20261117-171442-529 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui198-20261117-180602-377 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui199-20261117-191539-209 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui200-20261117-193251-514 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui201-20261117-195209-054 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui202-20261117-200335-686 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui203-20261117-201448-334 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui204-20261117-202932-249 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui205-20261117-204308-847 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui206-20261117-205813-684 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui207-20261117-211045-089 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui208-20261118-062557-429 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui209-20261118-064139-664 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui210-20261118-090630-493 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui211-20261118-094557-494 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui212-20261118-100751-550 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui213-20261118-102241-549 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui214-20261118-104355-111 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui215-20261118-110240-619 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui216-20261118-111716-445 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui218-20261118-115204-443 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui219-20261118-123135-556 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui220-20261118-125249-634 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui221-20261118-140333-286 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui223-20261118-142304-692 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui224-20261118-154306-949 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui226-20261118-174558-429 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui227-20261118-183825-278 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui228-20261118-192553-122 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui229-20261118-204543-725 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui230-20261118-211112-104 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui231-20261119-093300-358 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui232-20261119-095949-328 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui233-20261119-102203-282 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui234-20261119-104758-067 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui235-20261119-120215-380 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui237-20261119-132350-095 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui238-20261119-152042-394 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui239-20261119-154937-925 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui240-20261119-161450-383 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui241-20261119-165728-151 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui242-20261119-173233-546 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui243-20261119-175002-189 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui244-20261119-180950-517 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui245-20261119-184001-551 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui246-20261119-191028-159 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui249-20261119-203146-430 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui250-20261120-063832-643 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui251-20261120-073146-560 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui252-20261120-075037-373 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui253-20261120-084200-071 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui254-20261120-090920-158 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui255-20261120-092935-429 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui256-20261120-100828-043 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui257-20261120-125338-241 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui258-20261120-153321-746 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui259-20261120-161408-730 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui260-20261120-180714-724 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui261-20261120-195944-254 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui262-20261121-075747-307 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui263-20261121-083708-674 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui264-20261121-111226-878 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui265-20261121-133727-963 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui266-20261121-140348-673 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui267-20261121-144117-787 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui268-20261121-152340-868 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui269-20261121-155225-714 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui270-20261121-172046-499 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui271-20261121-180715-433 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui272-20261121-182652-715 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui273-20261121-192023-900 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui274-20261122-101850-627 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui275-20261122-105345-934 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui276-20261122-114231-962 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui278-20261122-145027-017 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui279-20261122-161130-782 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui280-20261122-163159-637 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui281-20261122-172516-666 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui282-20261122-175639-713 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui283-20261122-182145-752 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui284-20261122-184053-596 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui285-20261122-200416-794 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui286-20261122-210000-669 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui287-20261123-073103-726 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui288-20261123-111731-619 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui289-20261123-145609-520 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui290-20261123-154449-531 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui291-20261123-162653-593 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui292-20261124-115149-415 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui293-20261124-142714-653 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui297-20261124-173426-518 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui298-20261125-103652-469 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui299-20261125-122353-852 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui300-20261125-150642-972 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui301-20261125-172556-566 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui301-20261125-185212-566 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui315-20261126-164253-423 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui316-20261127-114616-384 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui317-20261127-124349-956 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui318-20261127-141416-586 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui327-20261206-093943-301 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui328-20261206-112942-683 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui329-20261206-123810-137 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui330-20261206-135558-941 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui331-20261206-143335-140 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui332-20261206-160604-743 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui334-20261206-164417-542 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui335-20261206-173209-898 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-rdbbudget-20261208-143842-853 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-travelmap-20261208-161557-231 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-uifont-20261208-165437-188 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-fontfix-20261208-173501-447 ] ||
       { [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui322-20261128-082549-934 ] || [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui323-20261130-122042-597 ] || [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui324-20261130-133921-786 ] || [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui325-20261130-141836-360 ] || [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui326-20261130-153922-964 ]; } ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui314-20261126-163329-337 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui313-20261126-152953-024 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui312-20261126-124832-919 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui311-20261126-123051-570 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui310-20261126-120439-794 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui309-20261126-114351-176 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui308-20261126-105712-475 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui307-20261126-094642-599 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui306-20261126-085431-716 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui305-20261126-081320-041 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui304-20261126-065935-817 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui303-20261125-220220-743 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui302-20261125-200128-989 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui296-20261124-172147-184 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui295-20261124-163606-265 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui294-20261124-150042-343 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui247-20261119-195421-482 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui157-20261116-111119-165 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-runtime-v2-r36s-compact-astc-texture-ui126-20261114-155658-033 ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-rk3326-hybrid-nature-distance-tiers ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-rk3326-hybrid-nature-distance-tiers-visibility-diagnostic ] ||
       [ "$DFU_PREPARED_FAMILY" = portable-rk3326-hybrid-nature-distance-tiers-visibility-snapshot-only ]; then
        { case "$DFU_PREPARED_FAMILY" in
              portable-runtime-v2-r36s-compact-astc-texture-*)
                  [ ! -e "$DFU_COOKED_DATA_DIR" ] ||
                      [ -f "$DFU_COOKED_DATA_DIR/manifest.ini" ] ;;
              *)
                  [ -f "$DFU_COOKED_DATA_DIR/manifest.ini" ] ;;
          esac; } &&
            [ -d "$DFU_FILES_DIR/DaggerfallUnity/assets/Text" ] &&
            [ -d "$DFU_FILES_DIR/DaggerfallUnity/assets/Fonts" ] || {
            printf 'persistent-state=FAIL reason=installed-cooked-app-assets\n'
            return 1
        }
    else
        [ -f "$DFU_FILES_DIR/DaggerfallUnity/assets/aa/catalog.json" ] &&
            [ -d "$DFU_FILES_DIR/DaggerfallUnity/assets/Text" ] &&
            [ -d "$DFU_FILES_DIR/DaggerfallUnity/assets/Fonts" ] || {
            printf 'persistent-state=FAIL reason=installed-app-assets\n'
            return 1
        }
    fi
    show_options=$(awk '
        /^[[:space:]]*ShowOptionsAtStart[[:space:]]*=/ {
            value = $0
            sub(/^[[:space:]]*ShowOptionsAtStart[[:space:]]*=/, "", value)
            sub(/^[[:space:]]*/, "", value)
            sub(/[[:space:]]*$/, "", value)
            print tolower(value)
            exit
        }
    ' "$settings_path")
    case "$show_options" in
        true|1) startup_ui=options ;;
        false|0) startup_ui=title-or-game ;;
        *)
            printf 'persistent-state=FAIL reason=startup-ui-setting value=%s\n' \
                "${show_options:-MISSING}"
            return 1
            ;;
    esac
    printf 'persistent-state=PASS settings=%s arena2=%s is-path-validated=EXPECTED-1 expected-startup-ui=%s\n' \
        "$settings_path" "$DFU_DIRECT_ARENA2" "$startup_ui"
    return 0
}

dfu_persistent_state_preflight || exit 78

set +e
"$DFU_VALIDATE_ARENA2_SCRIPT" "$DFU_DIRECT_ARENA2"
DFU_ARENA2_STATUS=$?
# This pair used to re-enable errexit here, although the script never enabled
# it: every unguarded command after this line became a silent abort. Keep the
# shell in its original non-errexit mode instead.
set +e

dfu_make_direct_alias()
{
    local alias_parent="$DFU_FILES_DIR/DaggerfallUnity"
    local alias_path="$alias_parent/arena2"
    local target_path="$DFU_DIRECT_ARENA2"
    local alias_target
    local settings_path="$alias_parent/settings.ini"
    local settings_tmp
    local recorded_path recorded_real current_real

    dfu_settings_matches_path()
    {
        awk -v expected="$DFU_GAMEDATA_DIR" '
            /^[[:space:]]*MyDaggerfallPath[[:space:]]*=/ {
                value = $0
                sub(/^[[:space:]]*MyDaggerfallPath[[:space:]]*=/, "", value)
                sub(/^[[:space:]]*/, "", value)
                sub(/[[:space:]]*$/, "", value)
                if (value == expected)
                    found = 1
            }
            END { exit(found ? 0 : 1) }
        ' "$1"
    }

    dfu_settings_recorded_path()
    {
        awk '
            /^[[:space:]]*MyDaggerfallPath[[:space:]]*=/ {
                value = $0
                sub(/^[[:space:]]*MyDaggerfallPath[[:space:]]*=/, "", value)
                sub(/^[[:space:]]*/, "", value)
                sub(/[[:space:]]*$/, "", value)
                print value
                exit
            }
        ' "$1"
    }

    dfu_settings_rewrite_path()
    {
        local file="$1"
        local tmp
        tmp=$(mktemp "$alias_parent/.dfu-settings-rewrite.XXXXXX") || return 1
        awk -v expected="$DFU_GAMEDATA_DIR" '
            BEGIN { replaced = 0; saw_section = 0; in_daggerfall = 0 }
            /^[[:space:]]*\[/ {
                saw_section = 1
                section = $0
                gsub(/^[[:space:]]*\[|\][[:space:]]*$/, "", section)
                in_daggerfall = (section == "Daggerfall")
                print
                next
            }
            /^[[:space:]]*MyDaggerfallPath[[:space:]]*=/ {
                if (in_daggerfall && !replaced) {
                    print "MyDaggerfallPath=" expected
                    replaced = 1
                    next
                }
                if (in_daggerfall)
                    next
            }
            { print }
            END {
                if (replaced)
                    exit
                if (!saw_section)
                    print "[Daggerfall]"
                print "MyDaggerfallPath=" expected
            }
        ' "$file" >"$tmp" || { rm -f -- "$tmp"; return 1; }
        mv -f -- "$tmp" "$file" || { rm -f -- "$tmp"; return 1; }
        return 0
    }

    if [ -L "$alias_parent" ] ||
       { [ -e "$alias_parent" ] && [ ! -d "$alias_parent" ]; }; then
        printf 'Daggerfall Unity: persistent DaggerfallUnity path conflicts with the port layout\n'
        return 1
    fi
    mkdir -m 700 -p -- "$alias_parent" || return 1
    if [ -e "$alias_path" ] || [ -L "$alias_path" ]; then
        [ -L "$alias_path" ] || {
            printf 'Daggerfall Unity: existing DaggerfallUnity/arena2 is not the managed flat-data link\n'
            return 1
        }
        alias_target=$(readlink -f -- "$alias_path" 2>/dev/null || true)
        [ "$alias_target" = "$(readlink -f -- "$target_path")" ] || {
            printf 'Daggerfall Unity: existing DaggerfallUnity/arena2 link points elsewhere\n'
            return 1
        }
        return 0
    fi
    if [ "$DFU_REQUIRE_PERSISTENT_STATE" = 1 ]; then
        printf 'direct-data-link=UNAVAILABLE strict-persistent-settings=%s\n' \
            "$settings_path"
        return 0
    fi
    if [ "$DFU_FILES_DIR" = "$DFU_GAMEDATA_DIR" ]; then
        # exFAT has no symlinks: the expected EPERM is reported by the
        # structured direct-data-link line below, not as a raw ln error.
        if ln -s -- ../arena2 "$alias_path" 2>/dev/null; then
            return 0
        fi
        # The R36S /roms volume is commonly exFAT, which has no POSIX
        # symlink support.  Preserve the flat user-facing ARENA2 directory
        # and use the original DFU settings contract instead: SetupArena2Path
        # first tests Settings.MyDaggerfallPath, then appends arena2 itself.
        # Never overwrite a user-created settings file with a different path.
        if [ -e "$settings_path" ] || [ -L "$settings_path" ]; then
            if ! dfu_settings_matches_path "$settings_path"; then
                # Rewrite only when the recorded path no longer exists: a path
                # that still resolves may be a deliberate second data root, and
                # repointing it would silently send the game at an empty tree.
                recorded_path=$(dfu_settings_recorded_path "$settings_path")
                if [ -n "$recorded_path" ] && [ -d "$recorded_path" ]; then
                    recorded_real=$(CDPATH= cd -- "$recorded_path" 2>/dev/null &&
                        pwd -P) || recorded_real=
                    current_real=$(CDPATH= cd -- "$DFU_GAMEDATA_DIR" 2>/dev/null &&
                        pwd -P) || current_real=
                    if [ -n "$recorded_real" ] &&
                       [ "$recorded_real" = "$current_real" ]; then
                        printf 'settings-path=alias-accepted recorded=%s canonical=%s\n' \
                            "$recorded_path" "$DFU_GAMEDATA_DIR"
                        printf 'direct-data-link=UNAVAILABLE using-existing-settings-path=%s\n' \
                            "$settings_path"
                        return 0
                    fi
                    printf 'Daggerfall Unity: existing settings.ini points at another existing data root: %s\n' \
                        "$recorded_path"
                    return 1
                fi
                if dfu_settings_rewrite_path "$settings_path"; then
                    printf 'settings-path=migrated new-root=%s\n' "$DFU_GAMEDATA_DIR"
                else
                    printf 'Daggerfall Unity: existing settings.ini has a different MyDaggerfallPath and could not be migrated\n'
                    return 1
                fi
            fi
            printf 'direct-data-link=UNAVAILABLE using-existing-settings-path=%s\n' \
                "$settings_path"
            return 0
        fi
        settings_tmp=$(mktemp "$alias_parent/.dfu-settings.XXXXXX") || return 1
        # Keep the tuned device template on exFAT.  A two-line stub would look
        # like an installed settings.ini while every tuned value silently fell
        # back to the stock defaults.
        if [ -f "$DFU_SETTINGS_DEFAULT" ] && [ ! -L "$DFU_SETTINGS_DEFAULT" ]; then
            sed "s|@DFU_GAMEDATA_DIR@|$DFU_GAMEDATA_DIR|g" \
                "$DFU_SETTINGS_DEFAULT" >"$settings_tmp" || {
                rm -f -- "$settings_tmp"
                return 1
            }
            printf 'settings-defaults=installed-from-template path=%s template=%s\n' \
                "$settings_path" "$DFU_SETTINGS_DEFAULT"
        else
            if ! printf '[Daggerfall]\nMyDaggerfallPath=%s\n' \
                "$DFU_GAMEDATA_DIR" >"$settings_tmp"; then
                rm -f -- "$settings_tmp"
                return 1
            fi
            printf 'settings-defaults=MINIMAL reason=no-template path=%s template=%s\n' \
                "$settings_path" "$DFU_SETTINGS_DEFAULT"
        fi
        if ! mv -- "$settings_tmp" "$settings_path"; then
            rm -f -- "$settings_tmp"
            return 1
        fi
        printf 'direct-data-link=UNAVAILABLE using-settings-path=%s\n' \
            "$settings_path"
        return 0
    else
        ln -s -- "$target_path" "$alias_path"
    fi
}

if [ "$DFU_ARENA2_STATUS" -eq 0 ]; then
    dfu_make_direct_alias || exit 76
    DFU_DATA_MODE=direct
    printf 'data-mode=direct path=%s\n' "$DFU_DIRECT_ARENA2"
elif [ "$DFU_ARENA2_STATUS" -eq 11 ]; then
    if [ -d "$DFU_UPPER_ARENA2" ] || [ -L "$DFU_UPPER_ARENA2" ]; then
        printf 'Daggerfall Unity: use canonical lowercase gamedata/arena2; ARENA2 was not selected\n'
    fi
    printf 'data-mode=invalid-direct\n'
else
    printf 'data-mode=missing-direct\n'
fi

DFU_IMPORT_CANDIDATES=()
while IFS= read -r -d '' DFU_IMPORT_CANDIDATE; do
    DFU_IMPORT_NAME=${DFU_IMPORT_CANDIDATE##*/}
    DFU_IMPORT_LOWER=${DFU_IMPORT_NAME,,}
    [[ "$DFU_IMPORT_NAME" == .* ]] && continue
    [[ "$DFU_IMPORT_LOWER" == *.zip ]] || continue
    [ -f "$DFU_IMPORT_CANDIDATE" ] || continue
    [ ! -L "$DFU_IMPORT_CANDIDATE" ] || continue
    DFU_IMPORT_CANDIDATES+=("$DFU_IMPORT_CANDIDATE")
done < <(find "$DFU_IMPORT_DIR" -mindepth 1 -maxdepth 1 -type f -print0)

if [ "$DFU_DATA_MODE" = direct ]; then
    printf 'data-priority=direct-over-zip\n'
elif [ "${#DFU_IMPORT_CANDIDATES[@]}" -eq 1 ]; then
    DFU_IMPORT_PREFLIGHT_SCRIPT="${DFU_IMPORT_PREFLIGHT_SCRIPT:-$DFU_RUNTIME_DIR/preflight_dfu_import.sh}"
    if [ ! -f "$DFU_IMPORT_PREFLIGHT_SCRIPT" ] ||
       [ ! -x "$DFU_IMPORT_PREFLIGHT_SCRIPT" ]; then
        DFU_IMPORT_PREFLIGHT_SCRIPT="$DFU_LAUNCHER_DIR/preflight_dfu_import.sh"
    fi
    if [ ! -f "$DFU_IMPORT_PREFLIGHT_SCRIPT" ] ||
       [ ! -x "$DFU_IMPORT_PREFLIGHT_SCRIPT" ]; then
        printf 'Daggerfall Unity: ZIP import free-space preflight helper is missing\n'
        exit 77
    fi
    if ! "$DFU_IMPORT_PREFLIGHT_SCRIPT" \
        --zip "${DFU_IMPORT_CANDIDATES[0]}" \
        --cache-dir "$DFU_CACHE_DIR" \
        --output-dir "$DFU_FILES_DIR" \
        --message-tty "$DFU_MESSAGE_TTY"; then
        printf 'Daggerfall Unity: ZIP import was not started; free space or archive validation failed\n'
        exit 77
    fi
    DFU_DATA_MODE=zip-fallback
    DFU_AUTO_IMPORT=1
    printf 'data-mode=zip-fallback candidate=%s\n' "${DFU_IMPORT_CANDIDATES[0]}"
    printf 'data-bridge=original-managed-action-and-picker-result auto-import-requested=1\n'
elif [ "${#DFU_IMPORT_CANDIDATES[@]}" -gt 1 ]; then
    DFU_DATA_MODE=ambiguous-import
    printf 'Daggerfall Unity: multiple ZIP files are in import/; leave exactly one supported candidate\n'
else
    if [ "$DFU_ARENA2_STATUS" -eq 11 ]; then
        printf 'Daggerfall Unity: game data are incomplete or invalid; replace %s\n' \
            "$DFU_DIRECT_ARENA2"
    else
        printf 'Daggerfall Unity: copy complete ARENA2 to %s\n' \
            "$DFU_DIRECT_ARENA2"
        printf 'Daggerfall Unity: or place one ZIP archive in %s\n' \
            "$DFU_GAMEDATA_DIR"
    fi
fi

# Firmware/PortMaster graphics and audio libraries precede the port runtime;
# the current Phase 4A loader and SDL/EGL semantics are otherwise unchanged.
DFU_LIBRARY_PATH=
for DFU_LIBRARY_DIR in \
    "${DFU_CONTROL_FOLDER:-}/libs" \
    "${DFU_CONTROL_FOLDER:-}/libs.aarch64" \
    /usr/local/lib/aarch64-linux-gnu \
    /usr/local/lib \
    /usr/lib/aarch64-linux-gnu \
    /lib/aarch64-linux-gnu \
    /usr/lib \
    /lib \
    "$DFU_RUNTIME_DIR"; do
    [ -d "$DFU_LIBRARY_DIR" ] || continue
    case ":$DFU_LIBRARY_PATH:" in
        *":$DFU_LIBRARY_DIR:"*) ;;
        *) DFU_LIBRARY_PATH="${DFU_LIBRARY_PATH:+$DFU_LIBRARY_PATH:}$DFU_LIBRARY_DIR" ;;
    esac
done
if [ -n "${LD_LIBRARY_PATH:-}" ]; then
    export LD_LIBRARY_PATH="${DFU_LIBRARY_PATH:+$DFU_LIBRARY_PATH:}$LD_LIBRARY_PATH"
else
    export LD_LIBRARY_PATH="$DFU_LIBRARY_PATH"
fi

export XDG_CONFIG_HOME="$DFU_CONFIG_DIR"
export XDG_DATA_HOME="$DFU_GAMEDATA_DIR"
export XDG_CACHE_HOME="$DFU_CONFIG_DIR/cache"
mkdir -p -- "$XDG_CACHE_HOME" 2>/dev/null || true
export DFU_PORT_DIR DFU_RUNTIME_DIR DFU_GAMEDATA_DIR DFU_IMPORT_DIR \
    DFU_GENERIC_DIAGNOSTIC_TOOLBOX_ENTRY \
    DFU_CONFIG_DIR DFU_LOG_DIR DFU_BINARY DFU_PAYLOAD_DIR DFU_FILES_DIR \
    DFU_CACHE_DIR DFU_OWNER_DATA_ROOT DFU_ASSET_ROOT DFU_COOKED_DATA_DIR \
    DFU_PORTABLE_COOKED_CONFIG DFU_PREPARED_FAMILY DFU_DATA_MODE DFU_AUTO_IMPORT \
    DFU_PROVIDER_PROBE DFU_DIAG_SUPERVISOR DFU_DIAG_RECEIPT \
    DFU_INPUT_MODE DFU_INPUT_GAMEPAD_PUBLICATION DFU_INPUT_CONTRACT_DIAGNOSTICS \
    DFU_VISUAL_CURSOR DFU_AUTOMATED_INPUT_TEST DFU_AUTOMATED_INPUT_SOURCE \
    DFU_CURSOR_TRACE \
    DFU_REQUIRE_PERSISTENT_STATE DFU_PHASE052_SIGSEGV_ATTRIBUTION

# Match the established dArkOS/PortMaster AArch64 launcher contract used by
# the working NextOS ports: make the kernel uinput node usable by the native
# diagnostic/guest process before SDL enumerates controllers. ESUDO is
# supplied by control.txt when privilege elevation is required; failure is
# intentionally non-fatal because other firmware may already expose the node.
# -n keeps a sudo that would ask for a password from blocking the launch, and
# /dev/uinput is only widened for the opt-in automated-input diagnostic.
chmod 666 "$CUR_TTY" 2>/dev/null || true
if [ "${DFU_AUTOMATED_INPUT_TEST:-0}" = "1" ]; then
    chmod 666 "$CUR_TTY" /dev/uinput 2>/dev/null || true
fi
if [ -n "${ESUDO:-}" ] && $ESUDO -n true 2>/dev/null; then
    $ESUDO -n chmod 666 "$CUR_TTY" 2>/dev/null || true
    if [ "${DFU_AUTOMATED_INPUT_TEST:-0}" = "1" ]; then
        $ESUDO -n chmod 666 "$CUR_TTY" /dev/uinput 2>/dev/null || true
    fi
fi
# dArkOS/R36S firmware exposes the Mali EGL/GLES entry points through a GBM
# provider whose real file is not necessarily the file selected by SDL's
# canonical libEGL/libGLESv2 SONAMEs.  The controlled TxH/TxI path proved the
# generic NextOS-compatible fix: identify the provider by an exported graphics
# symbol, then bind all four canonical names to that one provider for the
# lifetime of this child only.  Keep the probe optional for older installs and
# other firmware where the canonical wrappers already work.

# A zero frame count is the native loop's explicit indefinite sentinel.  Keep
# positive values overridable for engineering/package validation, but do not
# add a normal-launch observation cap or a second display owner, SSH service
# fallback, picker, or importer here.

DFU_FRAMES="${DFU_FRAMES:-0}"
DFU_MAX_SECONDS="${DFU_MAX_SECONDS:-0}"
# A malformed diagnostic override must not silently become "unlimited": zero is
# the native indefinite sentinel, so a typo would invert the operator's intent.
case "$DFU_FRAMES" in
    ''|*[!0-9]*)
        dfu_say "Daggerfall Unity: DFU_FRAMES must be a non-negative integer (got '$DFU_FRAMES')"
        exit 74
        ;;
esac
case "$DFU_MAX_SECONDS" in
    ''|*[!0-9]*)
        dfu_say "Daggerfall Unity: DFU_MAX_SECONDS must be a non-negative integer (got '$DFU_MAX_SECONDS')"
        exit 74
        ;;
esac

# The frontend has released the display by now, so the mode read here is the
# mode the runtime receives.  Only a panel change rewrites settings.ini.
dfu_display_profile_apply

# Hand the configured game resolution to the runtime, so the display metrics it
# reports match what the game renders.  Without this the game sees the panel
# size for hit-testing and its own resolution for rendering, and menu
# activation misses by the difference.
DFU_GUEST_WIDTH=$(dfu_display_settings_value ResolutionWidth) ||
    DFU_GUEST_WIDTH=
DFU_GUEST_HEIGHT=$(dfu_display_settings_value ResolutionHeight) ||
    DFU_GUEST_HEIGHT=
if [ -n "$DFU_GUEST_WIDTH" ] && [ -n "$DFU_GUEST_HEIGHT" ]; then
    export DFU_SURFACE_WIDTH="$DFU_GUEST_WIDTH"
    export DFU_SURFACE_HEIGHT="$DFU_GUEST_HEIGHT"
fi

DFU_RUNTIME_ARGS=(
    --payload-dir "$DFU_PAYLOAD_DIR"
    --files-dir "$DFU_FILES_DIR"
    --cache-dir "$DFU_CACHE_DIR"
    --continue-after-present
    --frames "$DFU_FRAMES"
)
[ "$DFU_MAX_SECONDS" -gt 0 ] &&
    DFU_RUNTIME_ARGS+=(--max-seconds "$DFU_MAX_SECONDS")

# Optional Tx1 crash attribution only.  With both variables unset, this is
# exactly the ordinary PortMaster launch command.  The supervisor is the
# already-proven outer ptrace process; the guest loader receives only the
# observe-only receipt option in addition to its normal arguments.
if [ -n "$DFU_DIAG_RECEIPT" ]; then
    DFU_RUNTIME_ARGS+=(--diag-receipt "$DFU_DIAG_RECEIPT")
fi
if [ -n "$DFU_DIAG_SUPERVISOR" ]; then
    DFU_RUNTIME_COMMAND=("$DFU_DIAG_SUPERVISOR" -- "$DFU_BINARY" \
        "${DFU_RUNTIME_ARGS[@]}")
else
    DFU_RUNTIME_COMMAND=("$DFU_BINARY" "${DFU_RUNTIME_ARGS[@]}")
fi

# pm_platform_helper is a firmware hook and may rewrite LD_LIBRARY_PATH, so the
# provider shim is prepended only after it has run and immediately before the
# runtime takes the display.
dfu_launcher_activate_provider_shim

"${DFU_RUNTIME_COMMAND[@]}" &
DFU_CHILD_PID=$!
printf 'runtime-start epoch=%s pid=%s binary=%s frames=%s max-seconds=%s\n' \
    "$(date +%s 2>/dev/null || printf UNKNOWN)" \
    "$DFU_CHILD_PID" "$DFU_BINARY" "$DFU_FRAMES" \
    "$DFU_MAX_SECONDS"
if wait "$DFU_CHILD_PID"; then
    DFU_RUNTIME_STATUS=0
else
    DFU_RUNTIME_STATUS=$?
fi
DFU_CHILD_PID=""
printf 'runtime-exit=%s\n' "$DFU_RUNTIME_STATUS"
dfu_launcher_finish
exit "$DFU_RUNTIME_STATUS"

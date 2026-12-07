#!/bin/bash
# Knulli's PortMaster device_info starts an SDL/KMSDRM helper just to read the
# panel size. That extra KMS client races the display handoff and can deadlock
# the console. The runtime reads the live drawable itself, so point device_info
# at a shim directory that answers from the framebuffer instead.
dfu_prepare_portmaster_shim()
{
    local real=$1 shim=/tmp/dfu-portmaster-shim entry name
    [ -f /usr/share/knulli/knulli.version ] || return 0
    [ -d "$real" ] || return 0
    rm -rf -- "$shim" || return 0
    mkdir -p -- "$shim" || return 0
    for entry in "$real"/*; do
        [ -e "$entry" ] || continue
        name=${entry##*/}
        case "$name" in
            sdl_resolution.*) continue ;;
        esac
        ln -s -- "$entry" "$shim/$name" || { rm -rf -- "$shim"; return 0; }
    done
    for name in aarch64 armhf x86_64 x86; do
        cat >"$shim/sdl_resolution.$name" <<'EOF'
#!/bin/sh
size=
for fbset_bin in /usr/sbin/fbset /usr/bin/fbset /sbin/fbset /bin/fbset; do
    [ -x "$fbset_bin" ] || continue
    size=$("$fbset_bin" -i -fb /dev/fb0 2>/dev/null |
        awk '/geometry/{print $2"x"$3; exit}')
    [ -n "$size" ] && break
done
if [ -z "$size" ]; then
    for mode_file in /sys/class/graphics/fb0/mode \
                     /sys/class/graphics/fb0/modes; do
        [ -r "$mode_file" ] || continue
        size=$(cat "$mode_file" 2>/dev/null |
            sed -n -e 's/.*:\([0-9][0-9]*x[0-9][0-9]*\).*/\1/p' \
                   -e 's/^\([0-9][0-9]*x[0-9][0-9]*\).*/\1/p' | head -n 1)
        [ -n "$size" ] && break
    done
fi
[ -n "$size" ] || size=$(cat /sys/class/graphics/fb0/virtual_size 2>/dev/null |
    tr ',' 'x')
printf 'Current: %s\n' "${size:-640x480}"
EOF
        chmod 0755 -- "$shim/sdl_resolution.$name" 2>/dev/null || true
    done
    printf '%s\n' "$shim"
}

DFU_PM_SHIM_DIR=
dfu_portmaster_shim=$(dfu_prepare_portmaster_shim "$controlfolder")
if [ -n "$dfu_portmaster_shim" ]; then
    controlfolder=$dfu_portmaster_shim
    DFU_PM_SHIM_DIR=$dfu_portmaster_shim
fi


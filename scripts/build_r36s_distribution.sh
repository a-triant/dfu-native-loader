#!/usr/bin/env bash
# Build the R36S test distribution: layout, texts, and zip.
#
# Everything user-facing is derived from the APK that is actually packaged, so
# the README and port.json cannot name a different file than the one inside.
set -euo pipefail

PROJECT_ROOT=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
BUILD=${DFU_LOADER_BUILD_DIR:-$PROJECT_ROOT/build/dfu-aarch64}
APK=${DFU_DIST_APK:?set DFU_DIST_APK to the APK to package}
APK_SHA=${DFU_DIST_APK_SHA:-}
NAME=${DFU_DIST_NAME:-DFU-R36S-runtime}
OUT=$PROJECT_ROOT/dist/$NAME
PORT=$OUT/daggerfallunity

[ -x "$BUILD/dfu-native-loader" ] || { echo "loader build missing: $BUILD" >&2; exit 1; }
[ -f "$APK" ] || { echo "APK missing: $APK" >&2; exit 1; }

APK_NAME=$(basename -- "$APK")
APK_BYTES=$(stat -c '%s' -- "$APK")
actual_sha=$(sha256sum "$APK" | awk '{print $1}')
if [ -n "$APK_SHA" ] && [ "$actual_sha" != "$APK_SHA" ]; then
    echo "APK hash mismatch: $actual_sha" >&2
    exit 1
fi
APK_SHA=$actual_sha

rm -rf "$OUT" "$OUT.zip"
mkdir -p "$PORT/runtime" "$PORT/apk" "$PORT/config" "$PORT/gamedata" "$PORT/logs"

sed 's/\r$//' "$PROJECT_ROOT/package/Daggerfall Unity.sh" > "$OUT/Daggerfall Unity.sh"

cp "$BUILD/dfu-native-loader"            "$PORT/runtime/dfu-native-loader"
cp "$BUILD/dfu-keybinds-install"         "$PORT/runtime/dfu-keybinds-install"
cp "$BUILD/dfu-provider-probe"           "$PORT/runtime/dfu-provider-probe"

SYSROOT=${DFU_AARCH64_SYSROOT:-}

# The ASTC plugin is a vendored build from the pinned buster g++-8 toolchain.
# Its source is in astc-plugin/ and astcenc/; set DFU_BUILD_ASTC=1 to rebuild
# it with a compatible toolchain and overwrite the vendored binary.
LIBDFUASTC=${DFU_LIBDFUASTC:-$PROJECT_ROOT/package/libdfuastc.so}
[ -f "$LIBDFUASTC" ] ||
    { echo "libdfuastc.so missing: $LIBDFUASTC" >&2; exit 1; }
cp "$LIBDFUASTC" "$PORT/runtime/libdfuastc.so"
if [ "${DFU_BUILD_ASTC:-0}" = 1 ]; then
    ASTC_BUILD=${DFU_ASTC_BUILD_DIR:-$PROJECT_ROOT/build/dfuastc-aarch64}
    ASTC_SYSROOT_ARGS=()
    if [ -n "$SYSROOT" ]; then
        ASTC_SYSROOT_ARGS+=("-DCMAKE_SYSROOT=$SYSROOT")
    fi
    cmake -S "$PROJECT_ROOT/astc-plugin" -B "$ASTC_BUILD" \
        -DCMAKE_TOOLCHAIN_FILE="$PROJECT_ROOT/cmake/aarch64-portmaster-toolchain.cmake" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER=/usr/bin/aarch64-linux-gnu-gcc \
        -DCMAKE_CXX_COMPILER=/usr/bin/aarch64-linux-gnu-g++ \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        "${ASTC_SYSROOT_ARGS[@]}"
    cmake --build "$ASTC_BUILD" --parallel "${JOBS:-2}"
    cp "$ASTC_BUILD/libdfuastc.so" "$PORT/runtime/libdfuastc.so"
fi
cp "$PROJECT_ROOT/package/prepare_dfu_runtime.sh" \
    "$PORT/runtime/prepare_dfu_runtime.sh"
cp "$PROJECT_ROOT/package/validate_dfu_arena2.sh" \
    "$PORT/runtime/validate_dfu_arena2.sh"
cp "$PROJECT_ROOT/package/preflight_dfu_import.sh" \
    "$PORT/runtime/preflight_dfu_import.sh"
cp "$PROJECT_ROOT/package/dfu-launch.sh" \
    "$PORT/runtime/dfu-launch.sh"
cp "$PROJECT_ROOT/package/dfu-portmaster-shim.sh" \
    "$PORT/runtime/dfu-portmaster-shim.sh"
cp "$PROJECT_ROOT/packaging/r36s/KeyBinds.txt" "$PORT/runtime/KeyBinds.txt"
cp "$PROJECT_ROOT/package/settings.default.ini" \
    "$PORT/runtime/settings.default.ini"
cp -a "$PROJECT_ROOT/package/portable-tools" "$PORT/runtime/portable-tools"
rm -rf "$PORT/runtime/portable-tools/__pycache__"

# Build the portable stat from source.  find remains the vendored, unmodified
# findutils 4.9.0 binary; its complete source tarball ships under licenses/.
STAT_CC=${DFU_AARCH64_CC:-aarch64-linux-gnu-gcc}
STAT_SYSROOT_ARGS=()
if [ -n "$SYSROOT" ]; then
    STAT_SYSROOT_ARGS+=("--sysroot=$SYSROOT"
        "-B$SYSROOT/usr/aarch64-linux-gnu/lib"
        "-L$SYSROOT/usr/aarch64-linux-gnu/lib")
fi
"$STAT_CC" "${STAT_SYSROOT_ARGS[@]}" -O2 -Wall \
    -o "$PORT/runtime/portable-tools/stat" \
    "$PROJECT_ROOT/package/portable-tools/stat.c"

cp "$APK" "$PORT/apk/"

cat > "$PORT/runtime/README.txt" <<'EOF'
Daggerfall Unity (R36S) - runtime
===============================

dfu-native-loader      native AArch64 loader for the Android ARM64 IL2CPP payload
dfu-launch.sh          runtime driver started by Daggerfall Unity.sh
dfu-portmaster-shim.sh firmware helper bypass sourced by Daggerfall Unity.sh
prepare_dfu_runtime.sh first-run preparation: validates the APK, extracts the
                       payload and writes runtime/dfu-preparation.manifest
validate_dfu_arena2.sh checks the user-supplied ARENA2 tree
preflight_dfu_import.sh archive preflight for the optional ZIP import route
dfu-keybinds-install   installs or migrates KeyBinds.txt (invoked by the
                       launcher, not by prepare_dfu_runtime.sh)
dfu-provider-probe     graphics provider selection helper
libdfuastc.so          ASTC texture plugin
KeyBinds.txt           packaged controller/keyboard defaults
settings.default.ini   first-run settings template (never overwrites an
                       existing settings.ini)
portable-tools/        AArch64 `find` and `stat` used during preparation, put
                       on PATH only when they start successfully here. Build
                       notes and source are in licenses/.

The launcher, not the preparation script, installs KeyBinds.txt and creates
gamedata/DaggerfallUnity/settings.ini from settings.default.ini. Nothing in
this directory is game data; the payload is extracted from the APK on first
launch.
EOF

chmod 755 "$OUT/Daggerfall Unity.sh"
chmod 644 "$PORT/runtime/README.txt" "$PORT/runtime/KeyBinds.txt" \
    "$PORT/runtime/settings.default.ini"
chmod 755 "$PORT/runtime/dfu-native-loader" \
    "$PORT/runtime/dfu-keybinds-install" "$PORT/runtime/dfu-provider-probe" \
    "$PORT/runtime/libdfuastc.so" "$PORT/runtime/prepare_dfu_runtime.sh" \
    "$PORT/runtime/validate_dfu_arena2.sh" \
    "$PORT/runtime/preflight_dfu_import.sh" "$PORT/runtime/dfu-launch.sh" \
    "$PORT/runtime/dfu-portmaster-shim.sh"
chmod 755 "$PORT/runtime/portable-tools/find" \
    "$PORT/runtime/portable-tools/stat" \
    "$PORT/runtime/portable-tools/dfu-verify"
chmod 644 "$PORT/runtime/portable-tools/stat.c" \
    "$PORT/runtime/portable-tools/isoc23-shim.S" \
    "$PORT/runtime/portable-tools/BUILD.txt"

cat > "$PORT/port.json" <<EOF
{
    "version": 4,
    "name": "daggerfallunity.zip",
    "items": [
        "Daggerfall Unity.sh",
        "daggerfallunity"
    ],
    "items_opt": [],
    "attr": {
        "title": "Daggerfall Unity",
        "desc": "Daggerfall Unity is an open-source reimplementation of The Elder Scrolls II: Daggerfall, a first-person open-world RPG set in the Iliac Bay with deep character creation, guilds, dungeon crawling and a non-linear main quest.",
        "inst": "Copy the ARENA2 folder from the free Steam version of The Elder Scrolls II: Daggerfall into ports/daggerfallunity/gamedata/ before launching. The engine payload is already bundled and is extracted on first launch, which needs about 500 MB free.",
        "genres": ["rpg"],
        "porter": ["a_tri"],
        "image": null,
        "rtr": false,
        "exp": false,
        "runtime": [],
        "store": [
            {
                "name": "Steam",
                "gameurl": "https://store.steampowered.com/app/1812390/The_Elder_Scrolls_II_Daggerfall/",
                "developerurl": "https://elderscrolls.bethesda.net/daggerfall"
            }
        ],
        "availability": "free",
        "reqs": [],
        "arch": ["aarch64"],
        "desc_md": null,
        "inst_md": null,
        "min_glibc": "2.27"
    }
}
EOF

cat > "$PORT/README.md" <<'EOF'
## Notes

Thanks to the Daggerfall Unity team (Interkarma and contributors) for the
open-source engine, and to the Daggerfall Unity Android project for the ARM64
build this port runs:

https://github.com/Interkarma/daggerfall-unity
https://github.com/Vwing/daggerfall-unity-android

This is a native AArch64 compatibility port of the Daggerfall Unity Android
ARM64 IL2CPP build. The original ARM64 machine code runs directly; this is not
an emulator and not a Mono rebuild. A gamepad with analog sticks is required.

## Installation

PortMaster installs the port into your firmware's ports folder. If you copy by
hand, put the two items from the zip side by side in that folder:

    Daggerfall Unity.sh   -> <ports>/Daggerfall Unity.sh
    daggerfallunity/      -> <ports>/daggerfallunity/

Do not copy the zip's top folder itself: a launcher one level deeper is not
listed by EmulationStation.

## Game data (required, once)

Download The Elder Scrolls II: Daggerfall free from Steam:

https://store.steampowered.com/app/1812390/The_Elder_Scrolls_II_Daggerfall/

Install it, then copy its ARENA2 folder into `daggerfallunity/gamedata/`. The
name does not matter: on a case-sensitive filesystem the port renames `ARENA2`
to `arena2` on first launch, and on FAT/exFAT both names are the same folder.
A single ARENA2 `.zip` dropped into `daggerfallunity/gamedata/` is also
accepted and is unpacked on first launch.

The tree must contain ARCH3D.BSA, BLOCKS.BSA, MAPS.BSA, DAGGER.SND, WOODS.WLD,
at least 472 `TEXTURE.???` files and at least 17 `*.VID` files. The port checks
it on every launch and logs `arena2-validation=PASS|INVALID|MISSING`.

## Bundled payload

The APK in `daggerfallunity/apk/` is the exact approved engine build, not the
original Daggerfall game data. Do not rename or replace it: the port checks
the filename, byte size and sha256:

    @APK_NAME@
    @APK_BYTES@ bytes
    sha256 @APK_SHA@

First launch extracts about 183 MB of payload and needs roughly 500 MB free
(up to 700 MB when it replaces an earlier build).

## Runtime files

`dfu-native-loader` is the AArch64 loader; `prepare_dfu_runtime.sh` validates
the APK and writes `runtime/dfu-preparation.manifest`; the launcher installs
`KeyBinds.txt` and creates `gamedata/DaggerfallUnity/settings.ini` from
`runtime/settings.default.ini` on first launch and never overwrites an
existing file.

`runtime/portable-tools/` holds the `find` and `stat` used while the payload is
prepared, so first launch behaves the same on firmware with full GNU tools and
on firmware with BusyBox only. They go on PATH for the launch only, and only
after a smoke test shows they run on this system; otherwise the firmware's own
tools are used and nothing else changes. Sources and build notes are in
`licenses/`.

## Controls

| Button | Action |
| --- | --- |
| A | Activate |
| B | Cast spell |
| X | Ready weapon (draw or sheathe) |
| Y | Jump |
| R2 | Swing weapon |
| L2 | Gameplay modifier |
| Start | Pause |
| Select | Rest |
| L3 | Crouch |
| R3 | Transport |
| L1 | AutoRun |
| R1 | Switch hand |
| D-pad Up | Character sheet |
| D-pad Down | Status |
| D-pad Left | Automap |
| D-pad Right | Travel map |

L2 combinations: A recast, B use magic item, Y inventory, L3 sneak, X notebook,
Start quicksave, Select quickload, L1 run, R1 logbook, D-pad grab/steal/info/talk.

## Source

Android source with the Linux handheld / PortMaster changes (exact source for
the bundled APK, base `0fa65294523a132a0e5389d125f58d6566a1e815`, branch
commit `dbfc93596d09de91595579783bc80d536022a648`):

https://github.com/a-triant/daggerfall-unity-android-portmaster/tree/portmaster-source

Native loader, nxloader, libdfuastc and ASTC codec source:

https://github.com/a-triant/dfu-native-loader

The Android payload is built with Unity 2022.3.62f3. The APK and Daggerfall
game data are not part of the source repositories.

## Compile

The loader is built from the loader repository above:

```bash
git clone https://github.com/a-triant/dfu-native-loader
cd dfu-native-loader
DFU_AARCH64_CC=aarch64-linux-gnu-gcc \
DFU_AARCH64_SYSROOT=/path/to/aarch64-glibc-sysroot \
DFU_AARCH64_BUILD_DIR=build/dfu-aarch64 \
bash build_aarch64_portmaster.sh
```

`build/dfu-aarch64/dfu-native-loader` is the loader. `libdfuastc.so` is built
separately from `astc-plugin/dfu_astc_plugin.cpp` in the same repository,
linked against the static ASTC encoder built from `astcenc/src` for AArch64.

The APK is built from the `portmaster-source` branch of
https://github.com/a-triant/daggerfall-unity-android-portmaster (base
`0fa6529`, branch commit `dbfc93596`) with Unity 2022.3.62f3, Android IL2CPP,
arm64-v8a, GLES3.

Logs: `daggerfallunity/log.txt`, with the two previous sessions kept as
`log.prev.txt` and `log.prev2.txt`.
EOF
sed -i -e "s|@APK_NAME@|${APK_NAME}|" -e "s|@APK_BYTES@|${APK_BYTES}|" -e "s|@APK_SHA@|${APK_SHA}|" "$PORT/README.md"

SCREENSHOT=$PROJECT_ROOT/packaging/r36s/screenshot.png
[ -f "$SCREENSHOT" ] || { echo "screenshot missing: $SCREENSHOT" >&2; exit 1; }
cp "$SCREENSHOT" "$PORT/screenshot.png"

COVER=$PROJECT_ROOT/packaging/r36s/cover.png
[ -f "$COVER" ] || { echo "cover missing" >&2; exit 1; }
cp "$COVER" "$PORT/cover.png"

cat > "$PORT/gameinfo.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
    <game>
        <path>./Daggerfall Unity.sh</path>
        <name>Daggerfall Unity</name>
        <desc>First-person open-world RPG in the Iliac Bay: create a character, join guilds, explore towns and dungeons, and follow a non-linear main quest. This port runs the Daggerfall Unity engine natively on AArch64.</desc>
        <image>./daggerfallunity/cover.png</image>
        <releasedate>19960920T000000</releasedate>
        <developer>Bethesda Softworks</developer>
        <publisher>Bethesda Softworks</publisher>
        <genre>Role playing game</genre>
    </game>
</gameList>
EOF

mkdir -p "$PORT/licenses"
GPL_TEXT=$PROJECT_ROOT/LICENSES/GPL-3.0.txt
[ -f "$GPL_TEXT" ] || { echo "GPL-3.0 text missing: $GPL_TEXT" >&2; exit 1; }
cp "$GPL_TEXT" "$PORT/licenses/LICENSE.GPL-3.0.txt"
cat > "$PORT/licenses/LICENSE.MIT.txt" <<'EOF'
MIT License

Copyright (c) Daggerfall Unity contributors
Copyright (c) 2009-2023 Daggerfall Workshop
Daggerfall Unity Android: https://github.com/Vwing/daggerfall-unity-android

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
EOF
cat > "$PORT/licenses/LICENSE.SDL2.txt" <<'EOF'
SDL2 is provided by the device firmware and is not bundled with this port.

Copyright (c) 1997-2024 Sam Lantinga <slouken@libsdl.org>

This software is provided 'as-is', without any express or implied warranty.
In no event will the authors be held liable for any damages arising from the
use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not claim
   that you wrote the original software. If you use this software in a
   product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
EOF
cat > "$PORT/licenses/LICENSE.NXLOADER.txt" <<'EOF'
The native ELF loader core (nxloader) and libdfuastc.so are distributed under
the GNU General Public License, version 3 or later. The full text is in
LICENSE.GPL-3.0.txt.

The ASTC encoder is distributed under the Apache License 2.0; see
LICENSE.astcenc.txt.

The complete corresponding source for the GPL components and the ASTC codec is
available at:

https://github.com/a-triant/dfu-native-loader
EOF
cat > "$PORT/licenses/LICENSE.Unity.txt" <<'EOF'
Unity runtime and Android ARM64 player
Copyright (c) Unity Technologies.

This package includes the Unity runtime as part of the Daggerfall Unity Android
ARM64 build. The APK was built by the Daggerfall Unity Linux handheld /
PortMaster port project from the Vwing/daggerfall-unity-android source (MIT)
with Unity 2022.3.62f3 under a Unity Personal license. Use and redistribution
of that runtime are governed by the Unity terms that apply to that build. See
https://unity.com/legal.

The exact Android source with the Linux handheld / PortMaster changes:
https://github.com/a-triant/daggerfall-unity-android-portmaster/tree/portmaster-source

The Daggerfall game data (ARENA2) is not part of this package.
EOF
cat > "$PORT/licenses/LICENSE.THIRD-PARTY-NOTICES.txt" <<'EOF'
Daggerfall Unity (Linux handheld / PortMaster) bundles or links the following
components:

- Daggerfall Unity, MIT licensed. https://github.com/Interkarma/daggerfall-unity
- Daggerfall Unity Android, MIT licensed.
  https://github.com/Vwing/daggerfall-unity-android
  Linux handheld / PortMaster changes:
  https://github.com/a-triant/daggerfall-unity-android-portmaster/tree/portmaster-source
- Unity runtime and the Android ARM64 player, (c) Unity Technologies, included
  as part of the Daggerfall Unity Android build under the Unity terms that
  apply to that build. The APK was built by the Daggerfall Unity Linux
  handheld / PortMaster port project from the Vwing/daggerfall-unity-android
  source (MIT) with Unity 2022.3.62f3 under a Unity Personal license. See
  LICENSE.Unity.txt and https://unity.com/legal.
- FMOD, part of the Unity runtime, (c) Firelight Technologies.
- Native loader core (nxloader) and libdfuastc.so, GPL-3.0-or-later; the full
  text is in LICENSE.GPL-3.0.txt. Source:
  https://github.com/a-triant/dfu-native-loader
- ASTC encoder, Apache License 2.0; see LICENSE.astcenc.txt. Source is included
  in the loader repository.
- GNU findutils 4.9.0, GPL-3.0-or-later, as `runtime/portable-tools/find`; the
  complete source is shipped as findutils-4.9.0.tar.xz and described in
  LICENSE.findutils.txt.
- Portable `stat`, `dfu-verify` and the build shim, GPL-3.0-or-later, written
  for this port; see LICENSE.portable-tools.txt.
- SDL2, zlib license; provided by the device firmware, not bundled.

The Daggerfall game data (ARENA2) is not included. It is supplied by the player
from the free Steam release:
https://store.steampowered.com/app/1812390/The_Elder_Scrolls_II_Daggerfall/
EOF

cp "$PROJECT_ROOT/LICENSES/ASTCENC.txt" \
    "$PORT/licenses/LICENSE.astcenc.txt"

# The preparation helpers include GNU findutils, so the release package carries
# its complete source next to the binary instead of a written offer.
FINDUTILS_SRC=${DFU_FINDUTILS_SRC:-$PROJECT_ROOT/LICENSES/findutils-4.9.0.tar.xz}
[ -f "$FINDUTILS_SRC" ] ||
    { echo "findutils source missing: $FINDUTILS_SRC" >&2; exit 1; }
cp "$FINDUTILS_SRC" "$PORT/licenses/findutils-4.9.0.tar.xz"
chmod 644 "$PORT/licenses/findutils-4.9.0.tar.xz"
cat > "$PORT/licenses/LICENSE.findutils.txt" <<'EOF'
GNU findutils 4.9.0

The preparation helper `runtime/portable-tools/find` is an unmodified build of
GNU findutils 4.9.0, distributed under the GNU General Public License,
version 3 or later. The complete source is the pristine upstream tarball
shipped beside this notice as `findutils-4.9.0.tar.xz`
(https://ftp.gnu.org/gnu/findutils/findutils-4.9.0.tar.xz).

The link-time compatibility shim used for that build
(`runtime/portable-tools/isoc23-shim.S`), the build command lines
(`runtime/portable-tools/BUILD.txt`) and the local `stat` implementation
(`runtime/portable-tools/stat.c`) are included in this package.

The full GPL-3.0 text is in LICENSE.GPL-3.0.txt. The licence of the small
helpers written for this port is in LICENSE.portable-tools.txt.
EOF

cat > "$PORT/licenses/LICENSE.portable-tools.txt" <<'EOF'
Portable preparation helpers
============================

`runtime/portable-tools/find` is GNU findutils 4.9.0, GPL-3.0-or-later; its
source is `licenses/findutils-4.9.0.tar.xz`.

`runtime/portable-tools/stat` (source `stat.c`),
`runtime/portable-tools/isoc23-shim.S` and
`runtime/portable-tools/dfu-verify` are written for this port and are
distributed under the GNU General Public License, version 3 or later.

Each of those files carries an `SPDX-License-Identifier: GPL-3.0-or-later`
line in its header. The full GPL-3.0 text is in LICENSE.GPL-3.0.txt.

These helpers are separate programs. The launcher puts them on PATH for the
preparation only; they are not linked into the loader or the game runtime.
EOF


cat > "$PORT/gamedata/README.txt" <<'EOF'
gamedata
========

Download The Elder Scrolls II: Daggerfall free from Steam:

  https://store.steampowered.com/app/1812390/The_Elder_Scrolls_II_Daggerfall/

Install it, then put the game data here, in either form:

  arena2/      the unpacked ARENA2 tree.  The name does not matter: on a
               case-sensitive filesystem the port renames ARENA2 to arena2
               on first launch.
  arena2.zip   the ARENA2 archive

On launch the port uses the folder if it is present; otherwise it extracts the
first *.zip found here into arena2/ (handles both an inner ARENA2/ folder and
files at the archive root). No need to unpack by hand.

  gamedata/DaggerfallUnity/Saves/   save games (created by the game)

Saves, settings.ini and KeyBinds.txt live under gamedata/DaggerfallUnity/ and
are shared by every installation that points at this gamedata directory.

The port checks the tree on every launch and appends the result to ../log.txt:
arena2-validation=PASS, arena2-validation=INVALID (present but incomplete) or
arena2-validation=MISSING. An incomplete tree still starts the game, so check
that line if the world looks empty.
EOF

cat > "$PORT/config/README.txt" <<'EOF'
config
======

Launcher-managed cache and the legacy cooked-runtime profile file. Created and
owned by the port; do not edit by hand. This build family does not read a
cooked runtime pack.
EOF

cat > "$PORT/logs/README.txt" <<'EOF'
logs
====

Holds the first-run progress file (prepare-progress.txt) and diagnostic
receipts. The session log itself is written to ../log.txt, with two previous
sessions kept beside it.
EOF


cd "$PROJECT_ROOT/dist"
python3 - "$PROJECT_ROOT/dist" "$NAME" <<'PY'
import os
import sys
import zipfile

base, name = sys.argv[1], sys.argv[2]
src = os.path.join(base, name)
out = os.path.join(base, "daggerfallunity.zip")
executables = {
    "Daggerfall Unity.sh",
    "dfu-native-loader",
    "dfu-launch.sh",
    "dfu-portmaster-shim.sh",
    "dfu-keybinds-install",
    "dfu-provider-probe",
    "libdfuastc.so",
    "prepare_dfu_runtime.sh",
    "validate_dfu_arena2.sh",
    "preflight_dfu_import.sh",
    "find",
    "stat",
    "dfu-verify",
}
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as archive:
    for root_dir, dirs, files in os.walk(src):
        dirs.sort()
        # Explicit directory entries: PortMaster's check_port requires at
        # least one directory at the archive root.
        for entry in sorted(dirs):
            full = os.path.join(root_dir, entry)
            arcname = os.path.relpath(full, src) + "/"
            info = zipfile.ZipInfo(arcname)
            info.external_attr = (0o040000 | 0o755) << 16
            info.compress_type = zipfile.ZIP_STORED
            archive.writestr(info, b"")
        for entry in sorted(files):
            full = os.path.join(root_dir, entry)
            # Flat archive root: the launch script and the port directory must
            # sit directly in the zip, or PortMaster's check_port sees no
            # script and refuses to install.
            arcname = os.path.relpath(full, src)
            mode = 0o755 if entry in executables else 0o644
            info = zipfile.ZipInfo(arcname)
            info.external_attr = (0o100000 | mode) << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            with open(full, "rb") as handle:
                archive.writestr(info, handle.read())
print("zip:", out)
PY

# PR layout: metadata next to the .sh, one inner game folder.
PR="$OUT-pr"
rm -rf "$PR"
mkdir -p "$PR"
cp "$OUT/Daggerfall Unity.sh" "$PR/Daggerfall Unity.sh"
cp "$PORT/port.json" "$PR/port.json"
cp "$PORT/README.md" "$PR/README.md"
cp "$PORT/gameinfo.xml" "$PR/gameinfo.xml"
cp "$PORT/screenshot.png" "$PR/screenshot.png"
cp "$PORT/cover.png" "$PR/cover.png"
cp "$PROJECT_ROOT/packaging/r36s/testing_thread.txt" "$PR/testing_thread.txt"
cp -a "$PORT" "$PR/daggerfallunity"
rm -f "$PR/daggerfallunity/port.json" "$PR/daggerfallunity/README.md" \
    "$PR/daggerfallunity/gameinfo.xml" "$PR/daggerfallunity/screenshot.png" \
    "$PR/daggerfallunity/cover.png"
chmod 644 "$PR/Daggerfall Unity.sh" "$PR/port.json" "$PR/README.md" \
    "$PR/gameinfo.xml" "$PR/screenshot.png" "$PR/cover.png" "$PR/testing_thread.txt"

echo "=== layout"
find "$OUT" -maxdepth 3 -type f | sed "s|$PROJECT_ROOT/dist/||" | sort
echo "=== sizes"
du -sh "$OUT" "$PROJECT_ROOT/dist/daggerfallunity.zip"

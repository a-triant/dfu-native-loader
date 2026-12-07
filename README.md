# DFU Native Loader

Native AArch64 compatibility loader for the Daggerfall Unity Android ARM64
IL2CPP payload on Linux handhelds (PortMaster-class firmware).

This repository contains source only. It contains no APK, no Daggerfall game
data, no saves and no build outputs.

## Contents

- `src/` — the loader: ELF mapping, relocations, Bionic/glibc compatibility,
  JNI, pthread/TLS bridges, SDL2/EGL/GLES presentation, audio bridge,
  controller input, OSK and memory policy.
- `src/loader/nxloader/` — the ELF loader core.
- `astc-plugin/dfu_astc_plugin.cpp` — Unity texture plugin source.
- `astcenc/` — ASTC encoder source (Apache-2.0) used by `libdfuastc.so`.
- `cmake/aarch64-portmaster-toolchain.cmake` — cross-build toolchain file.

## Build the loader

```bash
DFU_AARCH64_CC=aarch64-linux-gnu-gcc \
DFU_AARCH64_SYSROOT=/path/to/aarch64-glibc-2.28-sysroot \
DFU_AARCH64_BUILD_DIR=build/dfu-aarch64 \
bash build_aarch64_portmaster.sh
```

Outputs in `build/dfu-aarch64/`:

- `dfu-native-loader` — the loader itself;
- `dfu-keybinds-install` — KeyBinds default installation/migration helper;
- `dfu-provider-probe` — graphics provider selection helper;
- `dfu-graphics-runtime-probe` — graphics runtime diagnostics.

The script checks the ELF class, machine, interpreter, RPATH/RUNPATH, RWE
segments and the maximum `GLIBC_2.x` symbol version. A device build keeps the
`GLIBC <= 2.30` ceiling.

## Build libdfuastc.so

`libdfuastc.so` is built separately from `astc-plugin/dfu_astc_plugin.cpp`,
linked statically against astcenc 5.7.1 built from `astcenc/src` for AArch64:

```bash
# build the static ASTC encoder for AArch64 first, then:
aarch64-linux-gnu-g++ -O2 -std=c++14 -fPIC -shared -pthread \
    -I astcenc/src/Source \
    astc-plugin/dfu_astc_plugin.cpp libastcenc-neon-static.a \
    -static-libstdc++ -static-libgcc -lm -lpthread \
    -Wl,-soname,libdfuastc.so -Wl,-z,relro,-z,now -o libdfuastc.so
```

## Build the PortMaster package

The runtime package is assembled from the loader build, the launcher, the
vendored `libdfuastc.so`, and an APK:

```bash
DFU_AARCH64_SYSROOT=/path/to/buster-sysroot ./build_aarch64_portmaster.sh
DFU_AARCH64_SYSROOT=/path/to/buster-sysroot \
DFU_DIST_APK=/path/to/R36S_Compact_DeviceGenerated_Release_ARM64_GLES3.apk \
scripts/build_r36s_distribution.sh
```

The output is `dist/daggerfallunity.zip`.

`libdfuastc.so` is vendored because it must be built with the pinned buster
g++-8 toolchain; its source is in `astc-plugin/` and `astcenc/`, and
`astc-plugin/CMakeLists.txt` builds it with a compatible toolchain. `find` is
the unmodified findutils 4.9.0 binary; its source tarball is in `LICENSES/`.
`stat` is built from `package/portable-tools/stat.c` during packaging.

## Runtime contract

The loader executes the original Android ARM64 machine code directly. It is
not an emulator and not a Mono rebuild. The Android payload is supplied by the
port package; the player supplies the original Daggerfall `ARENA2` data from
the free Steam release.

## License

GNU General Public License v3.0 or later. See `LICENSE`.
The ASTC encoder is Apache-2.0; see `astcenc/LICENSE.txt`.

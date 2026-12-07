# DFU Native Loader / R36S Runtime

Native AArch64 compatibility loader and PortMaster runtime source for the
Daggerfall Unity Android ARM64 IL2CPP payload on low-power Linux handhelds.

This is the runtime source repository. It contains the loader, the PortMaster
launcher and the package assembly scripts. The APK source lives in
[`a-triant/daggerfall-unity-android-portmaster`](https://github.com/a-triant/daggerfall-unity-android-portmaster);
the runtime package is built here from that APK.

The repository does not contain the APK, Daggerfall game data, saves, reports
or build outputs.

## Contents

- `src/` — the loader: ELF mapping, relocations, Bionic/glibc compatibility,
  JNI, pthread/TLS bridges, SDL2/EGL/GLES presentation, audio bridge,
  controller input, OSK and memory policy.
- `src/loader/nxloader/` — the ELF loader core.
- `package/` — PortMaster runtime: `Daggerfall Unity.sh`, `dfu-launch.sh`,
  `dfu-portmaster-shim.sh`, first-run preparation, validation helpers,
  `settings.default.ini` and `portable-tools/`.
- `packaging/r36s/` — KeyBinds, testing thread and package artwork.
- `scripts/` — loader build, buster sysroot preparation, package assembly and
  the native pacing qualifier.
- `tests/` — only the three mandatory pacing-release tests. The rest of the
  development test suite stays in the port working repository.
- `tools/` — release input verification helper.
- `astc-plugin/`, `astcenc/` — ASTC plugin and encoder source.
- `cmake/aarch64-portmaster-toolchain.cmake` — cross-build toolchain file.
- `LICENSES/` — GPL-3.0, ASTC Apache-2.0 and the findutils source tarball.
- `package/libdfuastc.so` and `package/portable-tools/find` are the two
  vendored runtime binaries; their sources and licenses are in this
  repository.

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

The loader target depends on `dfu-pacing-release-gate`. The build runs the
three native pacing tests and fails closed if the gate is missing or skipped.

The script checks the ELF class, machine, interpreter, RPATH/RUNPATH, RWE
segments and the maximum `GLIBC_2.x` symbol version. A device build keeps the
`GLIBC <= 2.30` ceiling.

## Build the PortMaster package

```bash
DFU_AARCH64_SYSROOT=/path/to/buster-sysroot ./build_aarch64_portmaster.sh
DFU_AARCH64_SYSROOT=/path/to/buster-sysroot \
DFU_DIST_APK=/path/to/R36S_Compact_DeviceGenerated_Release_ARM64_GLES3.apk \
scripts/build_r36s_distribution.sh
```

The output is `dist/daggerfallunity.zip`. The APK is an input from the APK
source repository and is not committed here.

`libdfuastc.so` is vendored because it must be built with the pinned buster
g++-8 toolchain; its source is in `astc-plugin/` and `astcenc/`, and
`astc-plugin/CMakeLists.txt` builds it with a compatible toolchain. `find` is
the unmodified findutils 4.9.0 binary; its source tarball is in `LICENSES/`.
`stat` is built from `package/portable-tools/stat.c` during packaging.

## Rebuild libdfuastc.so

The shipped binary was built with the pinned buster g++-8 toolchain. A GCC 15
host cross compiler is not compatible with the buster C++ headers. To rebuild
with a compatible toolchain:

```bash
cmake -S astc-plugin -B build/dfuastc-aarch64 \
    -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-portmaster-toolchain.cmake \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=/usr/bin/aarch64-linux-gnu-gcc \
    -DCMAKE_CXX_COMPILER=/usr/bin/aarch64-linux-gnu-g++ \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON
cmake --build build/dfuastc-aarch64 --parallel
```

Then pass `DFU_LIBDFUASTC=build/dfuastc-aarch64/libdfuastc.so` to
`scripts/build_r36s_distribution.sh`.

## Runtime contract

The loader executes the original Android ARM64 machine code directly. It is
not an emulator and not a Mono rebuild. The Android payload is supplied by the
port package; the player supplies the original Daggerfall `ARENA2` data from
the free Steam release.

## License

The loader, nxloader, launcher and portable tools are GPL-3.0-or-later. The
ASTC encoder is Apache-2.0. GNU findutils 4.9.0 is GPL-3.0-or-later; its
complete source is in `LICENSES/findutils-4.9.0.tar.xz`. See `LICENSE` and
`LICENSES/`.

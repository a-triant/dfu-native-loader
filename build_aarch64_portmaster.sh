#!/usr/bin/env bash
# Build the native AArch64 loader for Linux handhelds.
# Inputs:
#   DFU_AARCH64_CC          cross compiler (default aarch64-linux-gnu-gcc)
#   DFU_AARCH64_SYSROOT     optional low-glibc sysroot
#   DFU_AARCH64_BUILD_DIR   build directory (default ./build/dfu-aarch64)
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
BUILD_DIR=${DFU_AARCH64_BUILD_DIR:-"$ROOT/build/dfu-aarch64"}
CC=${DFU_AARCH64_CC:-aarch64-linux-gnu-gcc}
READELF=${DFU_AARCH64_READELF:-aarch64-linux-gnu-readelf}
GLIBC_CEILING_VERSION=${DFU_AARCH64_GLIBC_CEILING:-2.30}
SYSROOT=${DFU_AARCH64_SYSROOT:-}
EXTRA_LINKER_FLAGS=${DFU_AARCH64_EXTRA_LINKER_FLAGS:-}
NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME=${DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME:-ON}
CONTROLLER_PROFILE_RUNTIME_IN_BUILD=${DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD:-ON}
SETUP_GATE_DIAGNOSTICS=${DFU_SETUP_GATE_DIAGNOSTICS:-OFF}

if [[ -n "$SYSROOT" ]]; then
  SYSROOT=$(CDPATH= cd -- "$SYSROOT" && pwd -P)
fi

command -v "$CC" >/dev/null 2>&1 || {
  echo "AARCH64_TOOLCHAIN_UNAVAILABLE: $CC" >&2
  exit 2
}
CC_PATH=$(command -v "$CC")

SYSROOT_ARGS=()
LINKER_FLAGS="$EXTRA_LINKER_FLAGS -pie -Wl,-z,relro,-z,now,-z,noexecstack"
C_FLAGS="-fPIE -fstack-protector-strong -D_FORTIFY_SOURCE=2"
LOW_GLIBC_COMPAT=OFF
if [[ -n "$SYSROOT" ]]; then
  [[ -d "$SYSROOT" ]] || { echo "AARCH64_TARGET_SYSROOT=INVALID:$SYSROOT" >&2; exit 2; }
  TARGET_LIBDIR="$SYSROOT/usr/aarch64-linux-gnu/lib"
  TARGET_INCLUDEDIR="$SYSROOT/usr/aarch64-linux-gnu/include"
  [[ -d "$TARGET_LIBDIR" ]] || { echo "SYSROOT_MISSING_LIBDIR=$TARGET_LIBDIR" >&2; exit 2; }
  [[ -d "$TARGET_INCLUDEDIR" ]] || { echo "SYSROOT_MISSING_INCLUDEDIR=$TARGET_INCLUDEDIR" >&2; exit 2; }
  TARGET_LIBC_LINK="$TARGET_LIBDIR/libc.so.6"
  [[ -e "$TARGET_LIBC_LINK" ]] || { echo "SYSROOT_MISSING_LIBC=$TARGET_LIBC_LINK" >&2; exit 2; }
  TARGET_LIBC_FILE=$(basename -- "$(readlink -f -- "$TARGET_LIBC_LINK")")
  SYSROOT_ARGS+=("-DCMAKE_SYSROOT=$SYSROOT")
  C_FLAGS+=" -isystem $TARGET_INCLUDEDIR"
  LINKER_FLAGS="$EXTRA_LINKER_FLAGS -B$TARGET_LIBDIR/ -static-libgcc -Wl,-l:$TARGET_LIBC_FILE -L$TARGET_LIBDIR -Wl,-rpath-link,$TARGET_LIBDIR -pie -Wl,-z,relro,-z,now,-z,noexecstack"
  LOW_GLIBC_COMPAT=ON
fi

echo "AARCH64_COMPILER_PATH=$CC_PATH"
echo "AARCH64_COMPILER_VERSION=$($CC_PATH --version | head -1)"
echo "AARCH64_SYSROOT=${SYSROOT:-none}"
echo "AARCH64_BUILD_MODE=$([[ -n "$SYSROOT" ]] && echo low-glibc-sysroot || echo system-cross-compiler)"

cmake -S "$ROOT" -B "$BUILD_DIR" \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/aarch64-portmaster-toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER="$CC_PATH" \
  -DCMAKE_C_ARCHIVE_FINISH='<CMAKE_RANLIB> <TARGET>' \
  "${SYSROOT_ARGS[@]}" \
  -DDFU_LOW_GLIBC_COMPAT="$LOW_GLIBC_COMPAT" \
  -DDFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME="$NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME" \
  -DDFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD="$CONTROLLER_PROFILE_RUNTIME_IN_BUILD" \
  -DDFU_SETUP_GATE_DIAGNOSTICS="$SETUP_GATE_DIAGNOSTICS" \
  -DCMAKE_C_FLAGS="$C_FLAGS" \
  -DCMAKE_EXE_LINKER_FLAGS="$LINKER_FLAGS"
cmake --build "$BUILD_DIR" --parallel "${JOBS:-2}"

status=0
for name in dfu-native-loader dfu-keybinds-install dfu-provider-probe dfu-graphics-runtime-probe; do
  artifact="$BUILD_DIR/$name"
  echo "AARCH64_ARTIFACT=$artifact"
  if [[ ! -f "$artifact" ]]; then
    echo "AARCH64_ARTIFACT_MISSING=$artifact" >&2
    status=1
    continue
  fi
  sha256sum "$artifact"
  class=$("$READELF" -h "$artifact" | awk -F: '/Class:/{gsub(/^ +/,"",$2);print $2;exit}')
  machine=$("$READELF" -h "$artifact" | awk -F: '/Machine:/{gsub(/^ +/,"",$2);print $2;exit}')
  type=$("$READELF" -h "$artifact" | awk -F: '/Type:/{gsub(/^ +/,"",$2);print $2;exit}')
  interp=$("$READELF" -lW "$artifact" | awk -F': ' '/Requesting program interpreter:/{gsub(/]/,"",$2);print $2;exit}')
  max_glibc=$("$READELF" --version-info "$artifact" | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sort -Vu | tail -1 || true)
  echo "ELF_CLASS=$class ELF_MACHINE=$machine ELF_TYPE=$type"
  echo "INTERPRETER=${interp:-none} GLIBC_MAX=${max_glibc:-none}"
  if [[ "$class" != "ELF64" || "$machine" != "AArch64" || "$type" != *"DYN"* ]]; then
    echo "ELF_IDENTITY_GATE=FAIL" >&2
    status=1
  else
    echo "ELF_IDENTITY_GATE=PASS"
  fi
  if "$READELF" -d "$artifact" | grep -Eq 'RPATH|RUNPATH'; then
    echo "RPATH_GATE=FAIL" >&2; status=1
  else
    echo "RPATH_RUNPATH=NONE"
  fi
  if "$READELF" -lW "$artifact" | grep -Eq 'RWE[[:space:]]'; then
    echo "RWE_GATE=FAIL" >&2; status=1
  else
    echo "RWE_LOAD=NONE"
  fi
done
[[ "$status" -eq 0 ]] || { echo "AARCH64_LOADER_BUILD=FAIL" >&2; exit 3; }
echo "AARCH64_LOADER_BUILD=PASS"

#!/usr/bin/env bash
set -euo pipefail

# Reconstruct the direct Debian Buster arm64-cross sysroot used by the
# project's previously qualified GLIBC_2.17 AArch64 artifacts.  The generated
# cache is intentionally outside Git (the default is under build/, which is
# ignored); pass --output-root to place it elsewhere.

ROOT=$(CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
SNAPSHOT_BASE=${DFU_AARCH64_BUSTER_SNAPSHOT_BASE:-https://snapshot.debian.org/archive/debian/20190430T164415Z/pool/main/c/cross-toolchain-base}
DEFAULT_CACHE="$ROOT/build/toolchains/dfu-aarch64-buster-sysroot-2.28-9cross1"
CACHE_ROOT=${DFU_AARCH64_BUSTER_CACHE:-$DEFAULT_CACHE}
OUTPUT_ROOT=
READELF_BIN=${DFU_AARCH64_READELF:-aarch64-linux-gnu-readelf}

usage()
{
    echo "usage: $0 [--output-root PATH] [--cache-root PATH] [--readelf PATH]" >&2
    exit 64
}

while [[ "$#" -gt 0 ]]; do
    case "$1" in
        --output-root)
            [[ "$#" -ge 2 ]] || usage
            OUTPUT_ROOT=$2
            shift 2
            ;;
        --cache-root)
            [[ "$#" -ge 2 ]] || usage
            CACHE_ROOT=$2
            shift 2
            ;;
        --readelf)
            [[ "$#" -ge 2 ]] || usage
            READELF_BIN=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

if [[ -z "$OUTPUT_ROOT" ]]; then
    OUTPUT_ROOT="$CACHE_ROOT/root"
fi

command -v curl >/dev/null 2>&1 || {
    echo "prepare_aarch64_buster_sysroot: curl is required" >&2
    exit 65
}
command -v dpkg-deb >/dev/null 2>&1 || {
    echo "prepare_aarch64_buster_sysroot: dpkg-deb is required" >&2
    exit 65
}
command -v "$READELF_BIN" >/dev/null 2>&1 || {
    echo "prepare_aarch64_buster_sysroot: readelf is required: $READELF_BIN" >&2
    exit 65
}

PACKAGE_DIR="$CACHE_ROOT/debs"
MARKER="$CACHE_ROOT/SYSROOT_MANIFEST.txt"

declare -a PACKAGE_FILES=(
    libc6-arm64-cross_2.28-9cross1_all.deb
    libc6-dev-arm64-cross_2.28-9cross1_all.deb
    linux-libc-dev-arm64-cross_4.19.28-2cross1_all.deb
)

declare -A PACKAGE_SHA256=(
    [libc6-arm64-cross_2.28-9cross1_all.deb]=472c9ba5b1902fafd57b8b77e716e60131af4b8933b152a46a1b755fbf52a64d
    [libc6-dev-arm64-cross_2.28-9cross1_all.deb]=272122fbb21385a9947d89f891a19b8cdb517d0fbd9469034da0529c064a507c
    [linux-libc-dev-arm64-cross_4.19.28-2cross1_all.deb]=3644ee943588c01e7b53b2889997d491c1a438ee8497249e11a5f4e7c2a01ac3
)

verify_package()
{
    local file=$1
    local expected=${PACKAGE_SHA256[$file]}
    local path="$PACKAGE_DIR/$file"
    [[ -f "$path" && ! -L "$path" ]] || return 1
    [[ "$(sha256sum "$path" | awk '{print $1}')" == "$expected" ]]
}

install -d -m 0755 "$CACHE_ROOT" "$PACKAGE_DIR"

for file in "${PACKAGE_FILES[@]}"; do
    path="$PACKAGE_DIR/$file"
    if [[ -e "$path" ]] && ! verify_package "$file"; then
        echo "prepare_aarch64_buster_sysroot: refusing to replace hash-mismatched package: $path" >&2
        exit 66
    fi
    if [[ ! -e "$path" ]]; then
        curl --fail --silent --show-error --location --proto '=https' --tlsv1.2 \
            "$SNAPSHOT_BASE/$file" -o "$path"
    fi
    verify_package "$file" || {
        echo "prepare_aarch64_buster_sysroot: package hash mismatch: $path" >&2
        exit 66
    }
done

if [[ -e "$OUTPUT_ROOT" ]]; then
    if [[ ! -f "$MARKER" || "$OUTPUT_ROOT" != "$CACHE_ROOT/root" ]]; then
        echo "prepare_aarch64_buster_sysroot: output exists without an owned marker: $OUTPUT_ROOT" >&2
        exit 67
    fi
    echo "SYSROOT_REUSE=existing-verified-cache"
else
    install -d -m 0755 "$OUTPUT_ROOT"
    for file in "${PACKAGE_FILES[@]}"; do
        dpkg-deb -x "$PACKAGE_DIR/$file" "$OUTPUT_ROOT"
    done
fi

LIB_DIR="$OUTPUT_ROOT/usr/aarch64-linux-gnu/lib"
LIBC="$LIB_DIR/libc.so.6"
LOADER="$LIB_DIR/ld-linux-aarch64.so.1"
[[ -d "$LIB_DIR" && -e "$LIBC" && -e "$LOADER" ]] || {
    echo "prepare_aarch64_buster_sysroot: incomplete AArch64 libc layout" >&2
    exit 68
}

SYSROOT_GLIBC_MAX=$(
    "$READELF_BIN" --version-info "$LIBC" |
        grep -oE 'GLIBC_[0-9]+(\.[0-9]+)*' | sort -Vu | tail -n 1
)
[[ "$SYSROOT_GLIBC_MAX" == GLIBC_2.28 ]] || {
    echo "prepare_aarch64_buster_sysroot: unexpected libc ceiling: $SYSROOT_GLIBC_MAX" >&2
    exit 68
}

{
    printf '%s\n' \
        'schema=direct-debian-buster-aarch64-cross-sysroot-1' \
        'snapshot=20190430T164415Z' \
        'source=cross-toolchain-base' \
        'source-version=34' \
        'architecture=aarch64-linux-gnu' \
        'libc-version=2.28-9cross1' \
        'linux-headers-version=4.19.28-2cross1' \
        "snapshot-base=$SNAPSHOT_BASE" \
        "sysroot=$OUTPUT_ROOT" \
        "sysroot-max-glibc=$SYSROOT_GLIBC_MAX" \
        '' \
        'PACKAGES'
    for file in "${PACKAGE_FILES[@]}"; do
        printf '%s\t%s\n' "$file" "${PACKAGE_SHA256[$file]}"
    done
} > "$MARKER"

echo "SYSROOT_OUTPUT=$OUTPUT_ROOT"
echo "SYSROOT_MANIFEST=$MARKER"
echo "SYSROOT_MAX_GLIBC=$SYSROOT_GLIBC_MAX"
echo "SYSROOT_PACKAGE_SOURCE=cross-toolchain-base_34"
echo "SYSROOT_REPRODUCIBLE=PASS"

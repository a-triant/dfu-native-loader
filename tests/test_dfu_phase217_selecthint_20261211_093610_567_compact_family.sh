#!/usr/bin/env bash
# Exact SELECTHINT family-421 (portable-runtime-v2-r36s-compact-astc-texture-selecthint-20261211-093610-567) owner-binary qualification. Never executes Android guest code.
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
APK=${DFU_PHASE217_SELECTHINT_APK:-$ROOT/artifacts/phase217/apk/R36S_Compact_DeviceGenerated_Release_ARM64_GLES3_20261211_093610_567.apk}
FAMILY_TEST=${1:?host build-family test executable required}
ELF_TEST=${2:?exact owner ELF probe executable required}
FAMILY=PORTABLE_RUNTIME_V2_R36S_COMPACT_ASTC_TEXTURE_SELECTHINT_20261211_093610_567_V1_1_1_9
BUILD_ID=e93e410071380b54fc50b84c71f22c026b8a69e6
fail() { echo "SELECTHINT family: FAIL: $*" >&2; exit 1; }
[[ -f "$APK" ]] || { echo "SKIP: candidate APK is not present at $APK"; exit 77; }
[[ "$(stat -c '%s' -- "$APK")" == 66305953 ]] || fail 'APK byte size'
[[ "$(sha256sum -- "$APK" | cut -d ' ' -f1)" == 6760a620cf50edade172b4941fe82ebce2c51677a943b287403d7def4d418497 ]] || fail 'APK sha256 identity'
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
unzip -qq "$APK" 'lib/arm64-v8a/*' 'assets/bin/Data/Managed/Metadata/global-metadata.dat' -d "$work"
lib="$work/lib/arm64-v8a"
cp "$work/assets/bin/Data/Managed/Metadata/global-metadata.dat" "$work/global-metadata.dat"
for pair in \
    'libmain.so|e6ee684092c38dd1f604c572506ada33238dd94fb0ac0220b06d4d82ead2cf31|b127d7fea2226dab34fde9fe0aacd14ecd7ab220' \
    'libunity.so|026219e392e0149df5db3d735feb45494e4a0bd5c5b1a06c7ac897b41b70c10b|9e137add6b0f003b' \
    'libil2cpp.so|2853ac54c05ed4d59afe7914ec0a853d24f4a0d9555ed34b4c7ee3b6e1240ff8|e93e410071380b54fc50b84c71f22c026b8a69e6' \
    'lib_burst_generated.so|16d75dfb13e9bf164272386a5b921b99d234d243d40e55f5f032d51bcdd61a78|a6562e24f437f3fd'; do
    IFS='|' read -r name hash build_id <<<"$pair"
    [[ "$(sha256sum -- "$lib/$name" | cut -d ' ' -f1)" == "$hash" ]] || fail "$name SHA256"
    [[ "$(aarch64-linux-gnu-readelf -n "$lib/$name" | awk '/Build ID:/{print $3;exit}')" == "$build_id" ]] || fail "$name Build ID"
done
[[ "$(sha256sum -- "$work/global-metadata.dat" | cut -d ' ' -f1)" == 09a3f947f7b017fc86bca7fb6a4cb113418721dcf69088255d58221eed2cdff8 ]] || fail METADATA_SHA256
python3 "$ROOT/tools/verify_dfu_il2cpp_owner_methods.py" --libil2cpp "$lib/libil2cpp.so" \
    --metadata "$work/global-metadata.dat" --build-id "$BUILD_ID" \
    --expect InputManager_OnGUI:0x220d574:0x98:a9be57fe \
    --expect ListBox_Draw:0x2365334:0x270:6dbb23e9 \
    --expect Application_get_streamingAssetsPath:0x4381d94:0x28:a9bf4ffe
python3 "$ROOT/tools/audit_dfu_unity_resolver.py" --libunity "$lib/libunity.so" --libil2cpp "$lib/libil2cpp.so" \
    --resolver-start 0x5e3b80 --resolver-end 0x5e67b4 --call-target 0x59a97c --table-base 0x11c71e8 --output "$work/resolver.tsv"
cmp "$work/resolver.tsv" "$ROOT/data/dfu_r36s_compact_astc_texture_selecthint_20261211_093610_567_resolver.tsv" || fail 'exact resolver inventory mismatch'
"$FAMILY_TEST" --expect-detect "$FAMILY" "$lib/libmain.so" "$lib/libunity.so" "$lib/libil2cpp.so" "$lib/lib_burst_generated.so"
"$FAMILY_TEST" --expect-detect-no-burst "$FAMILY" "$lib/libmain.so" "$lib/libunity.so" "$lib/libil2cpp.so"
"$FAMILY_TEST" --expect-detect UNKNOWN "$lib/libmain.so" "$lib/libunity.so" "$lib/libunity.so" "$lib/lib_burst_generated.so"
"$ELF_TEST" "$lib" 421 0x220d574 0x2365334
echo 'SELECTHINT family: PASS; family-421 identities, metadata, guards, resolver, and no-execution ELF finalization'

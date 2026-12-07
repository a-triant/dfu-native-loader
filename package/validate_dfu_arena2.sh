#!/usr/bin/env bash
set -u

usage()
{
    echo "usage: $0 ARENA2-DIRECTORY" >&2
    exit 2
}

arena2=${1:-}
[[ -n "$arena2" ]] || usage

emit()
{
    printf '%s\n' "$*"
    if [[ -n "${DFU_MESSAGE_TTY:-}" && -w "${DFU_MESSAGE_TTY}" ]]; then
        local note='checking game data'
        case "$1" in
            arena2-validation=PASS*) note='game data ok' ;;
            arena2-validation=*) note='game data problem' ;;
        esac
        printf '%s\n' "$note" >"${DFU_MESSAGE_TTY}" 2>/dev/null || true
    fi
}

if [[ ! -e "$arena2" ]]; then
    emit "arena2-validation=MISSING path=$arena2"
    exit 10
fi
if [[ -L "$arena2" || ! -d "$arena2" ]]; then
    emit "arena2-validation=INVALID path=$arena2 reason=not-a-regular-directory"
    exit 11
fi

if [[ -n "$(find "$arena2" -mindepth 1 -type l -print -quit 2>/dev/null)" ]]; then
    emit "arena2-validation=INVALID path=$arena2 reason=symlink-member"
    exit 11
fi

declare -A required=(
    [ARCH3D.BSA]=0
    [BLOCKS.BSA]=0
    [MAPS.BSA]=0
    [DAGGER.SND]=0
    [WOODS.WLD]=0
)
texture_count=0
video_count=0

while IFS= read -r -d '' file; do
    name=${file##*/}
    upper=${name^^}
    case "$upper" in
        ARCH3D.BSA|BLOCKS.BSA|MAPS.BSA|DAGGER.SND|WOODS.WLD)
            required["$upper"]=1
            ;;
    esac
    if [[ "$upper" == TEXTURE.??? ]]; then
        texture_count=$((texture_count + 1))
    fi
    if [[ "$upper" == *.VID ]]; then
        video_count=$((video_count + 1))
    fi
done < <(find "$arena2" -mindepth 1 -maxdepth 1 -type f -print0 2>/dev/null)

missing=
for name in ARCH3D.BSA BLOCKS.BSA MAPS.BSA DAGGER.SND WOODS.WLD; do
    if [[ "${required[$name]}" -ne 1 ]]; then
        missing+=" $name"
    fi
done
if [[ "$texture_count" -lt 472 ]]; then
    missing+=" TEXTURE.???(>=472;actual=$texture_count)"
fi
if [[ "$video_count" -lt 17 ]]; then
    missing+=" '*.VID'(>=17;actual=$video_count)"
fi

if [[ -n "$missing" ]]; then
    emit "arena2-validation=INVALID path=$arena2 missing=${missing# }"
    exit 11
fi

emit "arena2-validation=PASS path=$arena2 textures=$texture_count videos=$video_count"
exit 0

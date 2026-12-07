#!/usr/bin/env bash
set -euo pipefail

usage()
{
    echo "usage: $0 --zip PATH --cache-dir PATH --output-dir PATH [--message-tty PATH]" >&2
    exit 70
}

zip_path=
cache_dir=
output_dir=
message_tty=${DFU_MESSAGE_TTY:-}

while [[ "$#" -gt 0 ]]; do
    case "$1" in
        --zip)
            [[ "$#" -ge 2 ]] || usage
            zip_path=$2
            shift 2
            ;;
        --cache-dir)
            [[ "$#" -ge 2 ]] || usage
            cache_dir=$2
            shift 2
            ;;
        --output-dir)
            [[ "$#" -ge 2 ]] || usage
            output_dir=$2
            shift 2
            ;;
        --message-tty)
            [[ "$#" -ge 2 ]] || usage
            message_tty=$2
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

[[ -n "$zip_path" && -n "$cache_dir" && -n "$output_dir" ]] || usage

emit()
{
    local message=$*
    printf '%s\n' "$message"
    if [[ -n "$message_tty" && -w "$message_tty" ]]; then
        printf '%s\n' "$message" >"$message_tty" 2>/dev/null || true
    fi
}

fail()
{
    emit "zip-preflight=FAIL $*"
    exit 12
}

for tool in df du stat unzip awk; do
    command -v "$tool" >/dev/null 2>&1 ||
        fail "required tool unavailable: $tool"
done

[[ -f "$zip_path" && ! -L "$zip_path" ]] ||
    fail "source is not a regular file: $zip_path"
[[ -d "$cache_dir" && ! -L "$cache_dir" ]] ||
    fail "cache directory unavailable: $cache_dir"
[[ -d "$output_dir" && ! -L "$output_dir" ]] ||
    fail "output directory unavailable: $output_dir"

# The source, temporary extraction tree, and persistent output must be
# measured on one filesystem for a single aggregate peak estimate.  A split
# layout is safe to support later, but treating its free-space totals as
# interchangeable would make the preflight dishonest.
source_device=$(stat -c '%d' -- "$zip_path")
cache_device=$(stat -c '%d' -- "$cache_dir")
output_device=$(stat -c '%d' -- "$output_dir")
[[ "$source_device" == "$cache_device" && "$cache_device" == "$output_device" ]] ||
    fail 'source, cache, and persistent output use different filesystems'

unzip -tqq -- "$zip_path" >/dev/null 2>&1 ||
    fail "source is not a readable ZIP archive: $zip_path"

expanded_bytes=$(unzip -l -- "$zip_path" | awk '
    $1 ~ /^[0-9]+$/ && $2 ~ /^[0-9]{4}-[0-9]{2}-[0-9]{2}$/ {
        total += $1
    }
    END { print total + 0 }
')
[[ "$expanded_bytes" =~ ^[0-9]+$ ]] ||
    fail 'cannot calculate ZIP uncompressed size'

source_bytes=$(stat -c '%s' -- "$zip_path")
temporary_output="$cache_dir/DaggerfallArena2Unzipped"
persistent_output="$output_dir/DaggerfallUnity/Daggerfall"

directory_bytes()
{
    local path=$1
    if [[ -d "$path" && ! -L "$path" ]]; then
        du -sk -- "$path" | awk '{ print ($1 + 0) * 1024 }'
    else
        printf '0\n'
    fi
}

temporary_existing_bytes=$(directory_bytes "$temporary_output")
persistent_existing_bytes=$(directory_bytes "$persistent_output")

# Peak storage is deliberately conservative and measured from the actual
# archive: source ZIP + extracted temporary tree + persistent output while
# the original importer copies, plus any stale importer trees and a 10%%
# safety margin.  The source is not deleted or moved by this script.
base_bytes=$((source_bytes + expanded_bytes + expanded_bytes +
              temporary_existing_bytes + persistent_existing_bytes))
margin_bytes=$(((base_bytes + 9) / 10))
required_bytes=$((base_bytes + margin_bytes))
available_bytes=$(df -Pk -- "$cache_dir" | awk 'NR == 2 { print $4 * 1024 }')
[[ "$available_bytes" =~ ^[0-9]+$ ]] ||
    fail 'cannot determine free space for ZIP import'

if [[ "${DFU_IMPORT_PREFLIGHT_TESTING:-0}" == 1 &&
      "${DFU_IMPORT_FREE_BYTES_OVERRIDE:-}" =~ ^[0-9]+$ ]]; then
    available_bytes=$DFU_IMPORT_FREE_BYTES_OVERRIDE
    emit 'zip-preflight=test-override enabled'
fi

emit "zip-preflight=MEASURED required=$required_bytes available=$available_bytes source=$source_bytes expanded=$expanded_bytes temporary-existing=$temporary_existing_bytes persistent-existing=$persistent_existing_bytes"
if [[ "$available_bytes" -lt "$required_bytes" ]]; then
    free_amount=$((required_bytes - available_bytes))
    fail "insufficient free space; Required=$required_bytes Available=$available_bytes Amount-to-free=$free_amount"
fi

emit "zip-preflight=PASS Required=$required_bytes Available=$available_bytes Amount-to-free=0"

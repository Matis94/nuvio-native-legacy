#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR:-/tmp}/nuvio-custom-id.XXXXXX")
trap 'rm -rf "$work"' EXIT
flags=(-std=gnu11 -O1 -g -pthread -Isrc -ffunction-sections -fdata-sections
       -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -Wno-macro-redefined)
if [[ $(uname -s) == Darwin ]]; then flags+=(-Wl,-dead_strip); else flags+=(-Wl,--gc-sections); fi
cc "${flags[@]}" tests/custom_id_stream.c src/idcanal.c src/js.c src/jsw.c src/watchstate.c src/addonstats.c src/fontefalha.c \
  src/stream_parse.c src/fontefiltro.c src/linguas.c src/badges.c -o "$work/test"
"$work/test" > "$work/log" 2>&1 || { printf 'FAIL custom ID stream regression\n'; tail -35 "$work/log"; exit 1; }
printf 'PASS custom ID stream regression (offline)\n'

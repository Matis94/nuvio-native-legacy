#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR:-/tmp}/nuvio-source-cancel.XXXXXX")
trap 'rm -rf "$work"' EXIT
flags=(-std=gnu11 -O1 -g -pthread -Isrc -ffunction-sections -fdata-sections -I/opt/homebrew/include -I/opt/homebrew/include/SDL2)
if [ "$(uname -s)" = Darwin ]; then flags+=(-Wl,-dead_strip); else flags+=(-Wl,--gc-sections); fi
cc "${flags[@]}" tests/addons_source_cancel.c src/js.c src/jsw.c src/watchstate.c src/addonstats.c src/fontefalha.c src/idcanal.c src/linguas.c src/legextras.c -o "$work/test"
"$work/test"

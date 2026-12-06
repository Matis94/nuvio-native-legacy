#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR:-/tmp}/nuvio-legenda-contorno-grosso.XXXXXX")
trap 'rm -rf "$work"' EXIT
cc tests/legenda_contorno_grosso.c -Isrc -std=c11 -Wall -Wextra -Werror -o "$work/t" -lm
"$work/t"

#!/bin/bash
export TMPDIR="${TMPDIR:-/tmp}"
TMPDIR="${TMPDIR%/}"
# Subtitle Outline (sharp) shot at 1080p (GL window, not in the suite:
# *_shot.sh). See tests/legenda_contorno_nitido_shot.c.
#   bash tests/legenda_contorno_nitido_shot.sh <dir>
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c src/dts/*.c; do [ "$source" != src/main.c ] && sources+=("$source"); done
bin="${TMPDIR:-/tmp}/nuvio-legenda-contorno-nitido-shot"
if [ "$(uname -s)" = Darwin ]; then
  flags=(-I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -L/opt/homebrew/lib
         -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL)
else
  read -r -a flags <<< "$(pkg-config --cflags --libs sdl2 SDL2_image SDL2_ttf glesv2 egl zlib)"
  flags+=(-DNV_LINUX_DESKTOP -ldl -pthread -lm)
fi
cc "${sources[@]}" tests/legenda_contorno_nitido_shot.c -Isrc -o "$bin" -O1 -g \
  "${flags[@]}" -Wno-deprecated-declarations
D=$(mktemp -d); trap 'rm -rf "$D" "$bin"' EXIT
mkdir -p "${1:-${TMPDIR:-/tmp}/nv-legenda-contorno-nitido}"
NUVIO_DADOS="$D" NUVIO_TESTE_DIR="$D" "$bin" "${1:-${TMPDIR:-/tmp}/nv-legenda-contorno-nitido}"

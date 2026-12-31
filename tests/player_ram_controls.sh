#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d);trap 'rm -rf "$work"' EXIT
python3 - "$work/playback-hud-controls.c" <<'PY'
from pathlib import Path
import sys
s=Path('src/player.c').read_text()
a=s.index('static int playbackHudTecla(');b=s.index('\n}',a)+2
Path(sys.argv[1]).write_text(s[a:b])
assert 'bufferTestRamVisible' not in s
assert s.count('playback_hud_desenhar(agora, ajustes_playback_hud(), bar_top);') == 1
assert 'if(playbackHudTecla(e))return;' in s
PY
read -r -a flags <<< "$(pkg-config --cflags --libs sdl2)"
cc -std=c11 -Wall -Wextra -Werror -I"$work" -Isrc -DNV_WEBOS -DNV_DV_FEL tests/player_ram_controls.c "${flags[@]}" -o "$work/test"
"$work/test"

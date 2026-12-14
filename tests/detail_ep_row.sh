#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
bin=$(mktemp "${TMPDIR:-/tmp}/nuvio-ep-row.XXXXXX")
trap 'rm -f "$bin" "$bin.integration"' EXIT
cc -std=c11 -O1 -g -Wall -Wextra -Isrc tests/detail_ep_row.c src/focus.c -o "$bin" -lm
"$bin"
# Linux: link the actual detail implementation with only the exercised
# functions retained. SDL/GLES development headers are needed, not a GL context.
if [ "$(uname -s)" = Linux ]; then
  cc -O1 -g -ffunction-sections -fdata-sections -Isrc tests/detail_ep_row_integration.c \
    -Wl,--gc-sections -lm -o "$bin.integration"
  "$bin.integration"
fi
# The production detail uses the unbounded row count and viewport interval.
python3 - <<'PY'
from pathlib import Path
s=Path('src/detail.c').read_text()
block=s[s.index('static int secaoN(int r) {'):s.index('case SEC_ABAS_INFO:',s.index('static int secaoN(int r) {'))]
assert 'return q;' in block and 'q < N_ITENS' not in block
assert 'detail_ep_focus_tick(&epFocus' in s
assert 'detail_ep_window(n, ANC(NV_DETP_X)' in s
assert 'detail_ep_window(epVisiveis(), ANC(NV_DETP_X)' in s
assert 'epRow.absolute[c]' in s
assert 'if (r == SEC_EPISODIOS) return x + (float)c * epCardPasso();' in s
print('PASS: production renderer and navigation use the virtualized episode row')
PY

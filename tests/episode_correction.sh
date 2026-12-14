#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
cc -std=c11 -Wall -Wextra -Werror -O2 -Isrc tests/episode_correction.c -o "${TMPDIR:-/tmp}/nuvio-episode-correction"
"${TMPDIR:-/tmp}/nuvio-episode-correction"

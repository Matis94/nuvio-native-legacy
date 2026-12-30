#!/usr/bin/env bash
set -euo pipefail
sample=${1:-}
if [[ -n $sample ]]; then sample=$(realpath "$sample"); fi
cd "$(dirname "$0")/.."
prefix=${NUVIO_DTS_ROOT:-/tmp/nuvio-dts-host}
dv7=${NUVIO_DV7_ROOT:-$PWD/build/dv7-host}
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
NV_DV7_FIXTURE_OUT="$dir" cargo test --locked --manifest-path tools/dv7/Cargo.toml
NUVIO_DV7_ROOT="$dv7" bash tools/build-dv7.sh

ffmpeg -v error -f lavfi -i color=size=3840x2160:rate=25:duration=0.8 \
 -f lavfi -i color=size=1920x1080:rate=25:duration=0.8 \
 -f lavfi -i anullsrc=r=48000:cl=stereo -t 0.8 \
 -map 0:v -map 1:v -map 2:a -map 2:a -c:v libx265 -pix_fmt yuv420p10le -preset ultrafast \
 -x265-params 'bframes=2:b-adapt=0:pools=1:frame-threads=1:log-level=error:keyint=5:min-keyint=5:scenecut=0:colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc' \
 -c:a ac3 "$dir/split.mkv"
ffprobe -v error -show_streams -show_packets -show_data -of json "$dir/split.mkv" > "$dir/split.json"
python3 tests/mp4_bd_fixture.py "$dir" --fel-single
ffmpeg -v error -i "$dir/fel-p7-single.mp4" -map 0 -c copy -strict unofficial "$dir/fel-regression.mkv"
ffmpeg -v error -i "$dir/mel-p7-single.mp4" -map 0 -c copy -strict unofficial "$dir/mel-regression.mkv"

cc -std=gnu11 -O1 -g -Wall -Wextra -Werror -DNV_DTS_FFMPEG -DNV_DTS_WEBOS_RECOVERY \
 -DNV_DV7_CONVERSION -DNV_MP4_BD_TEST -DNV_DV_FEL -DNV_DV_FIXED_AUDIO_TEST -DNV_DV_TRUEHD_TEST \
 -I"$prefix/include" src/dts/dts_engine.c src/dts/third_party/felshvc/felshvc.c tests/fel_mp4_engine.c \
 -o "$dir/test" -L"$prefix/lib" -Wl,--start-group -lavformat -lavcodec -lswresample -lavutil -Wl,--end-group \
 "$dv7/libnuvio_dv7.a" -Wl,--wrap=fopen -lm -pthread -ldl -lz

args=("$dir/fel-p7-single.mp4" "$dir/fel-p7-single-tail.mp4" "$dir/fel-p7-single-silent.mp4"
      "$dir/fel-dual.mp4" "$dir/fel-p81.mp4" "$dir/fel-regression.mkv" "$dir/fel-p7-single-no-el.mp4"
      "$dir/mel-regression.mkv" "$dir/mel-p7-single.mp4" "$dir/mel-p7-single-silent.mp4"
      "$dir/mel-p7-single-mixed.mp4")
if [[ -n $sample ]]; then args+=("$sample"); fi
"$dir/test" "${args[@]}"
NV_TEST_VX_CODEC=1 "$dir/test" "${args[@]}"

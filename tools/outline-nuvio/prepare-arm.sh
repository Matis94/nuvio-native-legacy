#!/usr/bin/env bash
# Build the subtitle renderers and stage their fonts and license notices.
set -euo pipefail
tool_dir="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$tool_dir/../.." && pwd)"
build="$repo/build/outline-nuvio"
src="$build/sources"
fonts="$repo/deploy/app/fonts"
jobs="${NUVIO_BUILD_JOBS:-3}"
cc="$(command -v "${CC:-arm-webos-linux-gnueabi-gcc}")"
cxx="$(command -v "${CXX:-arm-webos-linux-gnueabi-g++}")"
ar="$(command -v "${AR:-arm-webos-linux-gnueabi-ar}")"
aosp=https://android.googlesource.com/platform/external
mkdir -p "$src"

verify_download() {
  local file="$1" digest="$2" format="$3"
  if [[ "$format" == source-tree ]]; then
    # Gitiles can regenerate tar headers and compression without changing the source.
    python3 "$tool_dir/verify-source-archive.py" "$file" "$digest"
  else
    printf '%s  %s\n' "$digest" "$file" | sha256sum -c
  fi
}

fetch_checked() {
  local url="$1" digest="$2" file="$3" format="${4:-binary}"
  if [[ -f "$file" ]] && verify_download "$file" "$digest" "$format" >/dev/null 2>&1; then
    return
  fi
  local tmp
  tmp="$(mktemp "$src/download.XXXXXX")"
  if [[ "$format" == text ]]; then
    if ! curl -fsSL --retry 3 "$url" | base64 -d >"$tmp"; then
      rm -f "$tmp"
      return 1
    fi
  elif ! curl -fsSL --retry 3 "$url" -o "$tmp"; then
    rm -f "$tmp"
    return 1
  fi
  if ! verify_download "$tmp" "$digest" "$format"; then
    printf 'Verification failed for %s\n' "$url" >&2
    rm -f "$tmp"
    return 1
  fi
  install -m 644 "$tmp" "$file"
  rm "$tmp"
}

fetch_checked "$aosp/noto-fonts/+/android-9.0.0_r1/other/NotoSansDevanagariUI-Regular.ttf?format=TEXT" \
  b019fb840603db9fa5c5de37130d4848b5f969919fa20853a85332775ae79e31 "$fonts/NotoSansDevanagariUI-Regular.ttf" text
fetch_checked "$aosp/roboto-fonts/+/android-9.0.0_r1/Roboto-Regular.ttf?format=TEXT" \
  797e35f7f5d6020a5c6ea13b42ecd668bcfb3bbc4baa0e74773527e5b6cb3174 "$fonts/Roboto-AndroidTV-Regular.ttf" text

fetch_checked "$aosp/skia/+archive/8b86cd71c2664b2d13fc2f0acc5b6ec7eabc10d8.tar.gz" \
  5aeca6ddf19a0783fe0c40521ddde026af32f15a76713f3569cb0b13139c80fb "$src/skia.tar.gz" source-tree
fetch_checked "$aosp/freetype/+archive/8501559cba844802348ad6028bcc65a3bfe1f87b.tar.gz" \
  d2e565cda4abdd1df1a141e70447b6f52446b55190cdeea80b96333dc30eb481 "$src/freetype.tar.gz" source-tree
fetch_checked "https://github.com/harfbuzz/harfbuzz/releases/download/10.2.0/harfbuzz-10.2.0.tar.xz" \
  620e3468faec2ea8685d32c46a58469b850ef63040b3565cde05959825b48227 "$src/harfbuzz.tar.xz"

# Gitiles archives are pinned by the verified content of their complete trees.
fetch_checked "$aosp/skia/+archive/android-15.0.0_r1.tar.gz" \
  46dfe8ebabe9f73a186ad2e75c22318f358bd67699ae374a15b0c70e7c197ee3 "$src/skia-android15.tar.gz" source-tree
fetch_checked "$aosp/freetype/+archive/android-15.0.0_r1.tar.gz" \
  622e2796c7a4d003334363b0c9210455718c0bb4b20bd6887e15768010c7c59a "$src/freetype-android15.tar.gz" source-tree

if [[ -z "${NUVIO_OUTLINE_GN:-}" ]]; then
  if [[ "$(uname -m)" == x86_64 ]]; then
    gn_platform=linux-amd64
    gn_digest=0e95305c4fcb2f5cca0aabd8c2eadae3e9d6cf7a2f36d0fb38148dbd4968bdca
  elif [[ "$(uname -m)" == aarch64 ]]; then
    gn_platform=linux-arm64
    gn_digest=4c4583400c26f7727f1ecb9434ea01a02b03c0971667e2e6e187c378599092fe
  else
    echo 'Set NUVIO_OUTLINE_GN to a GN executable for this host.' >&2
    exit 2
  fi
  fetch_checked "https://chrome-infra-packages.appspot.com/dl/gn/gn/$gn_platform/+/git_revision:29828383fc3a513c12161d717ed78e5c176db978" \
    "$gn_digest" "$src/gn-$gn_platform.zip"
  python3 -m zipfile -e "$src/gn-$gn_platform.zip" "$src/gn-$gn_platform"
  gn="$src/gn-$gn_platform/gn"
  chmod +x "$gn"
else
  gn="$(command -v "$NUVIO_OUTLINE_GN")"
fi

digest() {
  { sha256sum "$@" ; "$cc" -dumpfullversion; } | sha256sum | cut -d' ' -f1
}
dep_key="$(digest "$0" "$tool_dir/skia-webos.patch" "$tool_dir/freetype-webos.patch" "$tool_dir/verify-source-archive.py")"
deps="$build/deps-$dep_key"
skia="$deps/skia"
ft="$deps/freetype"
hb="$deps/harfbuzz"

if [[ ! -s "$deps/ready" ]]; then
  mkdir -p "$skia" "$ft" "$hb" "$deps/ft-objects"
  tar -xzf "$src/skia.tar.gz" -C "$skia"
  tar -xzf "$src/freetype.tar.gz" -C "$ft"
  tar -xJf "$src/harfbuzz.tar.xz" --strip-components=1 -C "$hb"
  patch -s -d "$skia" -p1 <"$tool_dir/skia-webos.patch"
  patch -s -d "$ft" -p1 <"$tool_dir/freetype-webos.patch"

  modules=(
    autofit/autofit.c cff/cff.c base/ftbase.c base/ftbbox.c base/ftbitmap.c
    base/ftfntfmt.c base/ftfstype.c base/ftgasp.c base/ftglyph.c gzip/ftgzip.c
    base/ftinit.c base/ftlcdfil.c base/ftmm.c base/ftstroke.c base/ftsystem.c
    base/fttype1.c psaux/psaux.c pshinter/pshinter.c psnames/psnames.c
    raster/raster.c sfnt/sfnt.c smooth/smooth.c truetype/truetype.c type1/type1.c cid/type1cid.c
  )
  objects=()
  for module in "${modules[@]}"; do
    obj="$deps/ft-objects/${module##*/}.o"
    "$cc" -O2 -fPIC -DFT2_BUILD_LIBRARY -I"$ft/include" -c "$ft/src/$module" -o "$obj"
    objects+=("$obj")
  done
  "$ar" rcs "$deps/freetype.a" "${objects[@]}"
  "$cxx" -std=c++17 -O2 -fPIC -DHAVE_FREETYPE -I"$ft/include" \
    -c "$hb/src/harfbuzz.cc" -o "$deps/harfbuzz.o"

  (
    cd "$skia"
    "$gn" gen out/webos --script-executable=python3 --args="
      target_cpu=\"arm\" cc=\"$cc\" cxx=\"$cxx\" ar=\"$ar\"
      is_official_build=true skia_enable_gpu=false skia_enable_tools=false
      skia_enable_pdf=false skia_enable_effects=true skia_use_fontconfig=false
      skia_use_expat=false skia_use_icu=false skia_use_libjpeg_turbo=false
      skia_use_libpng=false skia_use_libwebp=false skia_use_piex=false skia_use_zlib=false
      skia_use_skcms=false skia_use_libheif=false skia_use_freetype=true skia_use_system_freetype2=true
      extra_cflags=[\"-fPIC\", \"-Wno-error\", \"-I$ft/include\"]
      extra_cflags_cc=[\"-include\", \"cstdint\"]
    "
    ninja -C out/webos -j "$jobs" skia
  )
  printf '%s\n' "$dep_key" >"$deps/ready"
fi

android_key="$(digest "$0" "$tool_dir/prepare-android15.sh" "$tool_dir/verify-source-archive.py" \
  "$tool_dir/skia-android15-webos.patch" "$tool_dir/freetype-android15-webos.patch")"
android="$build/android15-$android_key"
if [[ ! -s "$android/ready" ]]; then
  CC="$cc" CXX="$cxx" AR="$ar" bash "$tool_dir/prepare-android15.sh" "$src" "$android" "$gn" "$jobs"
  printf '%s\n' "$android_key" >"$android/ready"
fi

licenses="$repo/deploy/app/licencas"
install -D -m 644 "$android/skia/LICENSE" "$licenses/skia-android15-LICENSE.txt"
install -D -m 644 "$android/freetype/docs/FTL.TXT" "$licenses/freetype-android15-FTL.txt"
install -D -m 644 "$android/freetype/NOTICE" "$licenses/freetype-android15-NOTICE.txt"

renderer_key="$(digest "$deps/ready" "$android/ready" "$tool_dir/build-arm.sh" "$tool_dir/exports.map" \
  "$tool_dir/skia-coverage.patch" "$repo"/src/legnuvio/*)"
if [[ ! -s "$build/libnuvio-outline.so" || ! -s "$build/libnuvio-raster-android15.so" ||
      ! -f "$build/renderer-key" ||
      "$(cat "$build/renderer-key")" != "$renderer_key" ]]; then
  CC="$cc" CXX="$cxx" NUVIO_OUTLINE_OUT="$build" NUVIO_OUTLINE_ANDROID15="$android" \
    NUVIO_OUTLINE_SKIA="$skia" NUVIO_OUTLINE_SKIA_LIB="$skia/out/webos/libskia.a" \
    NUVIO_OUTLINE_FT_INCLUDE="$ft/include" NUVIO_OUTLINE_FT_LIB="$deps/freetype.a" \
    NUVIO_OUTLINE_HB_INCLUDE="$hb/src" NUVIO_OUTLINE_HB_LIB="$deps/harfbuzz.o" \
    bash "$tool_dir/build-arm.sh"
  printf '%s\n' "$renderer_key" >"$build/renderer-key"
fi

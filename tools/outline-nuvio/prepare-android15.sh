#!/usr/bin/env bash
# Build the CPU rasterizer used for Roboto subtitle masks and glyph metrics.
set -euo pipefail
tool_dir="$(cd "$(dirname "$0")" && pwd)"
src="$1"
deps="$2"
gn="$3"
jobs="$4"
cc="$CC"
cxx="$CXX"
ar="$AR"
skia="$deps/skia"
ft="$deps/freetype"
mkdir -p "$skia" "$ft" "$deps/ft-objects"
tar -xzf "$src/skia-android15.tar.gz" -C "$skia"
tar -xzf "$src/freetype-android15.tar.gz" -C "$ft"
patch --batch -s -d "$skia" -p1 <"$tool_dir/skia-android15-webos.patch"
patch --batch -s -d "$ft" -p1 <"$tool_dir/freetype-android15-webos.patch"

modules=(
  autofit/autofit.c cff/cff.c base/ftbase.c base/ftbbox.c base/ftbitmap.c
  base/ftdebug.c base/ftfntfmt.c base/ftfstype.c base/ftgasp.c base/ftglyph.c
  gzip/ftgzip.c base/ftinit.c base/ftlcdfil.c base/ftmm.c base/ftstroke.c
  base/ftsystem.c base/fttype1.c psaux/psaux.c pshinter/pshinter.c psnames/psnames.c
  raster/raster.c sdf/sdf.c sfnt/sfnt.c smooth/smooth.c svg/svg.c
  truetype/truetype.c type1/type1.c cid/type1cid.c
)
objects=()
for module in "${modules[@]}"; do
  obj="$deps/ft-objects/${module##*/}.o"
  "$cc" -O2 -fPIC -DFT2_BUILD_LIBRARY -DFT_CONFIG_OPTION_NUVIO_DDA -I"$ft/include" \
    -c "$ft/src/$module" -o "$obj"
  objects+=("$obj")
done
"$ar" rcs "$deps/freetype.a" "${objects[@]}"

(
  cd "$skia"
  # The AOSP tree provides a platform config for Soong. GN uses its own defaults.
  printf '#pragma once\n' > include/config/SkUserConfig.h
  "$gn" gen out/webos --script-executable=python3 --args="
    target_cpu=\"arm\" cc=\"$cc\" cxx=\"$cxx\" ar=\"$ar\"
    is_official_build=true skia_enable_gpu=false skia_enable_ganesh=false skia_enable_graphite=false
    skia_enable_pdf=false skia_enable_tools=false skia_enable_svg=false skia_enable_skottie=false
    skia_enable_precompile=false skia_use_fontconfig=false skia_use_freetype=true
    skia_use_system_freetype2=true skia_system_freetype2_include_path=\"$ft/include\"
    skia_use_expat=false skia_use_harfbuzz=false skia_use_icu=false skia_use_gl=false skia_use_x11=false
    skia_use_libjpeg_turbo_decode=false skia_use_libjpeg_turbo_encode=false
    skia_use_libpng_decode=false skia_use_libpng_encode=false
    skia_use_libwebp_decode=false skia_use_libwebp_encode=false
    skia_use_no_png_encode=true skia_use_no_jpeg_encode=true skia_use_no_webp_encode=true
    skia_use_libavif=false skia_use_piex=false skia_use_wuffs=false skia_use_zlib=false
    skia_use_perfetto=false skia_use_skcms=false skia_use_fixed_gamma_text=true
    extra_cflags=[\"-O2\", \"-fPIC\", \"-Wno-error\"]
  "
  ninja -C out/webos -j "$jobs" skia skcms
)

#!/usr/bin/env bash
# Build the isolated renderer with the webOS SDK and matching ARM libraries.
set -euo pipefail
tool_dir="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$tool_dir/../.." && pwd)"
out="${NUVIO_OUTLINE_OUT:-$repo/build/outline-nuvio}"
android="${NUVIO_OUTLINE_ANDROID15:?Set the Android 15 dependency build directory}"
skia="${NUVIO_OUTLINE_SKIA:?Set the Android 9 Skia source directory}"
skia_lib="${NUVIO_OUTLINE_SKIA_LIB:?Set the matching ARM libskia.a path}"
ft_include="${NUVIO_OUTLINE_FT_INCLUDE:?Set the FreeType 2.9 headers directory}"
ft_lib="${NUVIO_OUTLINE_FT_LIB:?Set the matching ARM FreeType archive path}"
hb_include="${NUVIO_OUTLINE_HB_INCLUDE:?Set the HarfBuzz 10.2.0 headers directory}"
hb_lib="${NUVIO_OUTLINE_HB_LIB:?Set the matching ARM HarfBuzz object or archive path}"
cc="${CC:-arm-webos-linux-gnueabi-gcc}"
cxx="${CXX:-arm-webos-linux-gnueabi-g++}"
src="$repo/src/legnuvio"

mkdir -p "$out"
tmp="$(mktemp -d "$out/renderer.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
"$cxx" -std=c++17 -O2 -fPIC -DNDEBUG -DSK_R32_SHIFT=16 -march=armv7-a -mfpu=neon -mthumb \
    -fno-exceptions -fno-rtti -I"$android/skia" \
    -c "$src/pie-raster-android15.cpp" -o "$tmp/raster-android15.o"
"$cxx" -shared -static-libstdc++ -static-libgcc -Wl,--gc-sections -Wl,-z,defs \
    -Wl,--exclude-libs,ALL -Wl,-soname,libnuvio-raster-android15.so "$tmp/raster-android15.o" \
    -Wl,--start-group "$android/skia/out/webos/libskia.a" "$android/skia/out/webos/libskcms.a" \
    "$android/freetype.a" -Wl,--end-group \
    -ldl -lpthread -lm -lrt -Wl,-Bstatic -latomic -Wl,-Bdynamic -o "$tmp/libnuvio-raster-android15.so"

patch --batch -s "$skia/src/core/SkScalerContext.cpp" \
    -i "$tool_dir/skia-coverage.patch" -o "$tmp/SkScalerContext.cpp"

skia_headers=()
for dir in include/core include/config include/private include/gpu include/effects \
           src/core src/ports src/utils src/images src/opts src/shaders; do
    skia_headers+=("-I$skia/$dir")
done
"$cxx" -DNDEBUG -DSK_SUPPORT_GPU=0 -DSK_SAMPLES_FOR_X -DSK_ALLOW_STATIC_GLOBAL_INITIALIZERS=0 \
    -DSK_GAMMA_APPLY_TO_A8 -DSK_ENABLE_DISCRETE_GPU -DSKIA_IMPLEMENTATION=1 \
    -march=armv7-a -mfpu=neon -mthumb -O3 -fPIC -std=c++11 "${skia_headers[@]}" \
    -c "$tmp/SkScalerContext.cpp" -o "$tmp/scaler.o"
"$cxx" -DNDEBUG -DSK_SUPPORT_GPU=0 -O2 -fPIC -std=c++11 "${skia_headers[@]}" \
    -c "$src/pie-raster.cpp" -o "$tmp/raster.o"
"$cc" -DNV_WEBOS -O2 -fPIC -I"$repo/src" -I"$ft_include" -I"$hb_include" \
    -c "$src/legnuvio_subpixel.c" -o "$tmp/layout.o"
"$cxx" -shared -static-libstdc++ -static-libgcc -Wl,-z,defs -Wl,--exclude-libs,ALL \
    -Wl,--version-script="$tool_dir/exports.map" -Wl,-soname,libnuvio-outline.so \
    "$tmp/layout.o" "$tmp/raster.o" "$tmp/scaler.o" \
    -Wl,--start-group "$skia_lib" "$hb_lib" "$ft_lib" -Wl,--end-group \
    -L"$tmp" -lnuvio-raster-android15 -Wl,-rpath,'$ORIGIN' -Wl,-z,origin \
    -lSDL2 -ldl -lpthread -lm -lrt -Wl,-Bstatic -latomic -Wl,-Bdynamic \
    -o "$tmp/libnuvio-outline.so"
mv "$tmp/libnuvio-raster-android15.so" "$tmp/libnuvio-outline.so" "$out/"

#include "pie-raster.h"
#include "legnuvio_subpixel.h"

#include "SkCanvas.h"
#include "SkPaint.h"
#include "SkStream.h"
#include "SkSurface.h"
#include "SkTypeface.h"

#include <cstring>
#include <vector>

static sk_sp<SkTypeface> loaded_face(const unsigned char *font, size_t size) {
    static std::vector<unsigned char> loaded;
    static sk_sp<SkTypeface> face;
    if (loaded.size() != size || std::memcmp(loaded.data(), font, size) != 0) {
        const int index = size >= 4 && std::memcmp(font, "ttcf", 4) == 0 ? 1 : 0;
        face = SkTypeface::MakeFromStream(new SkMemoryStream(font, size, true), index);
        loaded.assign(font, font + size);
    }
    return face;
}

int nv_pie_rasterize(const unsigned char *font, size_t font_size, int size,
                     const NvPieGlyph *glyphs, unsigned int count, float radius, int pass, int style,
                     unsigned char *rgba, int width, int height, int pitch) {
    auto face = loaded_face(font, font_size);
    const auto info = SkImageInfo::Make(width, height, kRGBA_8888_SkColorType, kPremul_SkAlphaType);
    const SkSurfaceProps props(0, kUnknown_SkPixelGeometry);
    auto surface = SkSurface::MakeRasterDirect(info, rgba, pitch, &props);
    if (!face || !surface) return 0;

    std::vector<uint16_t> ids;
    std::vector<SkPoint> positions;
    ids.reserve(count);
    positions.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        ids.push_back(glyphs[i].id);
        positions.push_back(SkPoint::Make(glyphs[i].x, glyphs[i].y));
    }

    auto *canvas = surface->getCanvas();
    SkPaint paint;
    paint.setTypeface(face);
    paint.setTextSize(size);
    paint.setAntiAlias(true);
    paint.setSubpixelText(true);
    paint.setFakeBoldText((style & LEGNUVIO_NEGRITO) != 0);
    if (style & LEGNUVIO_ITALICO) paint.setTextSkewX(-0.2f);
    paint.setTextEncoding(SkPaint::kGlyphID_TextEncoding);
    if (pass == NV_PIE_STROKE || pass == NV_PIE_BOTH) {
        paint.setColor(SK_ColorBLACK);
        paint.setStyle(SkPaint::kStrokeAndFill_Style);
        paint.setStrokeWidth(2 * radius);
        paint.setStrokeJoin(SkPaint::kRound_Join);
        canvas->drawPosText(ids.data(), ids.size() * sizeof(ids[0]), positions.data(), paint);
    }
    if (pass == NV_PIE_FILL || pass == NV_PIE_BOTH) {
        paint.setColor(SK_ColorWHITE);
        paint.setStyle(SkPaint::kFill_Style);
        canvas->drawPosText(ids.data(), ids.size() * sizeof(ids[0]), positions.data(), paint);
    }
    return 1;
}

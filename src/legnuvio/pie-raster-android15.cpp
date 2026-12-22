#include "pie-raster.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTypeface.h"
#include "include/ports/SkFontMgr_empty.h"
#include <new>
#include <utility>
#include <vector>

struct NvAndroid15Font {
  struct GlyphMetrics {
    int advance = -1;
    SkRect bounds = SkRect::MakeEmpty();
  };

  SkFont font;
  std::vector<GlyphMetrics> glyphs;

  NvAndroid15Font(sk_sp<SkTypeface> face, int size)
      : font(std::move(face), size), glyphs(font.getTypeface()->countGlyphs()) {
    font.setEdging(SkFont::Edging::kAntiAlias);
    font.setSubpixel(true);
    font.setHinting(SkFontHinting::kNormal);
  }

  GlyphMetrics metrics(uint16_t glyph) {
    if (glyph >= glyphs.size()) return {};
    auto& cached = glyphs[glyph];
    if (cached.advance < 0) {
      SkScalar width;
      font.getWidthsBounds(&glyph, 1, &width, &cached.bounds, nullptr);
      // Minikin passes Skia's glyph advances to HarfBuzz in 24.8 fixed point.
      cached.advance = static_cast<int>(width * 256 + 0.5f);
    }
    return cached;
  }
};

extern "C" __attribute__((visibility("default")))
NvAndroid15Font *nv_android15_font_create(const unsigned char *font, size_t font_size, int size) {
  auto face = SkFontMgr_New_Custom_Empty()->makeFromData(SkData::MakeWithCopy(font, font_size));
  return face ? new (std::nothrow) NvAndroid15Font(std::move(face), size) : nullptr;
}

extern "C" __attribute__((visibility("default")))
void nv_android15_font_destroy(NvAndroid15Font *font) {
  delete font;
}

extern "C" __attribute__((visibility("default")))
int nv_android15_glyph_advance(NvAndroid15Font *font, uint16_t glyph) {
  return font->metrics(glyph).advance;
}

extern "C" __attribute__((visibility("default")))
void nv_android15_glyph_vertical_bounds(NvAndroid15Font *font, uint16_t glyph,
                                        float *top, float *bottom) {
  const auto bounds = font->metrics(glyph).bounds;
  *top = bounds.top();
  *bottom = bounds.bottom();
}

extern "C" __attribute__((visibility("default")))
int nv_android15_rasterize(const NvAndroid15Font *font, const NvPieGlyph *glyphs, unsigned int count,
                           float radius, int pass, uint32_t fill, uint32_t stroke,
                           unsigned char *rgba, int width, int height, int pitch) {
  // Use the native 32-bit raster path for the same coverage as Android.
  const auto info = SkImageInfo::Make(width, height, kN32_SkColorType, kPremul_SkAlphaType);
  const SkSurfaceProps props(0,kUnknown_SkPixelGeometry);
  auto surface=SkSurfaces::WrapPixels(info,rgba,pitch,&props);
  if (!surface) return 0;
  std::vector<SkGlyphID> ids;
  std::vector<SkPoint> positions;
  ids.reserve(count);
  positions.reserve(count);
  for(unsigned i=0;i<count;++i) {
    ids.push_back(glyphs[i].id);
    positions.push_back(SkPoint::Make(glyphs[i].x,glyphs[i].y));
  }
  auto *canvas=surface->getCanvas();
  SkPaint paint;
  paint.setAntiAlias(true);
  if(pass==NV_PIE_STROKE || pass==NV_PIE_BOTH) {
    paint.setColor(stroke);
    paint.setStyle(SkPaint::kStrokeAndFill_Style);
    paint.setStrokeWidth(2*radius);
    paint.setStrokeJoin(SkPaint::kRound_Join);
    canvas->drawGlyphs(count,ids.data(),positions.data(),{0,0},font->font,paint);
  }
  if(pass==NV_PIE_FILL || pass==NV_PIE_BOTH) {
    paint.setColor(fill);
    paint.setStyle(SkPaint::kFill_Style);
    canvas->drawGlyphs(count,ids.data(),positions.data(),{0,0},font->font,paint);
  }
#if SK_PMCOLOR_BYTE_ORDER(B,G,R,A)
  // The cache uploads RGBA. Grayscale captions already have the same byte order.
  if ((SkColorGetR(fill) != SkColorGetB(fill)) || (SkColorGetR(stroke) != SkColorGetB(stroke))) {
    for (int y = 0; y < height; ++y) {
      unsigned char *pixel = rgba + y * pitch;
      for (int x = 0; x < width; ++x, pixel += 4) std::swap(pixel[0], pixel[2]);
    }
  }
#endif
  return 1;
}

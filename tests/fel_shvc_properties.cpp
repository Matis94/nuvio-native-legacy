#include "fel_decoder_probe.h"
#include <gst/gst.h>
#include <cassert>

typedef struct {
  GstBin parent;
  gchar *shvc, *dv;
} GstLXVideoDec;

typedef GstBinClass GstLXVideoDecClass;
G_DEFINE_TYPE(GstLXVideoDec, gst_lx_video_dec, GST_TYPE_BIN)

enum { PROP_ZERO, PROP_SHVC, PROP_DOLBY };

static void decoder_get(GObject *object, guint prop, GValue *value, GParamSpec *spec) {
  auto *decoder = reinterpret_cast<GstLXVideoDec *>(object);
  switch (prop) {
    case PROP_SHVC: g_value_set_string(value, decoder->shvc); break;
    case PROP_DOLBY: g_value_set_string(value, decoder->dv); break;
    default: G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop, spec);
  }
}

static void decoder_set(GObject *object, guint prop, const GValue *value, GParamSpec *spec) {
  auto *decoder = reinterpret_cast<GstLXVideoDec *>(object);
  switch (prop) {
    case PROP_SHVC:
      g_free(decoder->shvc);
      decoder->shvc = g_value_dup_string(value);
      break;
    case PROP_DOLBY:
      g_free(decoder->dv);
      decoder->dv = g_value_dup_string(value);
      break;
    default: G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop, spec);
  }
}

static void decoder_finalize(GObject *object) {
  auto *decoder = reinterpret_cast<GstLXVideoDec *>(object);
  g_free(decoder->shvc);
  g_free(decoder->dv);
  G_OBJECT_CLASS(gst_lx_video_dec_parent_class)->finalize(object);
}

static void gst_lx_video_dec_class_init(GstLXVideoDecClass *klass) {
  auto *object = G_OBJECT_CLASS(klass);
  object->get_property = decoder_get;
  object->set_property = decoder_set;
  object->finalize = decoder_finalize;
  g_object_class_install_property(object, PROP_SHVC, g_param_spec_string(
    "shvc-layer", "SHVC layer", "SHVC layer", "off", G_PARAM_READWRITE));
  g_object_class_install_property(object, PROP_DOLBY, g_param_spec_string(
    "dolby-vision-layer", "Dolby Vision layer", "Dolby Vision layer", "off", G_PARAM_READWRITE));
}

static void gst_lx_video_dec_init(GstLXVideoDec *decoder) {
  decoder->shvc = g_strdup("off");
  decoder->dv = g_strdup("off");
}

extern "C" int check_fel_shvc_properties() {
  gst_init(nullptr, nullptr);
  FelDecoderProbe probe;
  auto *bin = GST_BIN(gst_bin_new(nullptr));
  auto *decoder = GST_ELEMENT(g_object_new(gst_lx_video_dec_get_type(), nullptr));

  probe.start(true);
  assert(probe.watching());
  assert(gst_bin_add(bin, decoder));
  assert(!probe.decoder_configured());
  gchar *unchanged = nullptr;
  g_object_get(decoder, "shvc-layer", &unchanged, nullptr);
  assert(!std::strcmp(unchanged, "off"));
  g_free(unchanged);
  probe.stop();

  probe.start(true, true);
  assert(probe.watching());
  auto *shvc = GST_ELEMENT(g_object_new(gst_lx_video_dec_get_type(), nullptr));
  assert(gst_bin_add(bin, shvc));
  assert(probe.decoder_configured() && probe.decoder_values_match("before-first-frame"));
  g_object_set(shvc, "dolby-vision-layer", "off", nullptr);
  assert(!probe.decoder_values_match("overwritten"));
  probe.stop();
  gst_object_unref(bin);
  return 0;
}

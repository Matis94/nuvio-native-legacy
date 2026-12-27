#include "fel_decoder_probe.h"
#include <gst/gst.h>
#include <gst/video/video.h>
#include <cassert>
#include <vector>

static_assert(offsetof(fel_gst::BufferHead, pts) == offsetof(GstBuffer, pts), "GstBuffer PTS");
static_assert(fel_gst::memory_readonly == GST_MEMORY_FLAG_READONLY, "GstMemory readonly ABI");
static_assert(offsetof(fel_gst::ProbeWithFlow, abi) == offsetof(GstPadProbeInfo, ABI.abi.flow_ret),
              "GstPad probe flow ABI");
static_assert(offsetof(fel_gst::EventHead, type) == offsetof(GstEvent, type), "GstEvent type ABI");
static_assert(fel_gst::stream_start == GST_EVENT_STREAM_START && fel_gst::caps == GST_EVENT_CAPS &&
              fel_gst::segment == GST_EVENT_SEGMENT && fel_gst::flush_stop == GST_EVENT_FLUSH_STOP &&
              fel_gst::event_sticky == GST_EVENT_TYPE_STICKY && fel_gst::event_flush == GST_PAD_PROBE_TYPE_EVENT_FLUSH &&
              fel_gst::probe_handled == GST_PAD_PROBE_HANDLED, "GStreamer relay event ABI");
static_assert(offsetof(fel_gst::BufferHead, dts) == offsetof(GstBuffer, dts) &&
              offsetof(fel_gst::BufferHead, duration) == offsetof(GstBuffer, duration), "GstBuffer clocks");
static_assert(offsetof(fel_gst::ProbeInfo, data) == offsetof(GstPadProbeInfo, data), "GstPadProbeInfo data");
static_assert(fel_gst::discont == GST_BUFFER_FLAG_DISCONT &&
              fel_gst::delta_unit == GST_BUFFER_FLAG_DELTA_UNIT &&
              fel_gst::probe_drop == GST_PAD_PROBE_DROP, "Gst flags and drop ABI");
static_assert(sizeof(fel_gst::MapInfo) == sizeof(GstMapInfo), "GstMapInfo ABI");
static_assert(offsetof(fel_gst::MapInfo, data) == offsetof(GstMapInfo, data), "GstMapInfo data");
static_assert(offsetof(fel_gst::MapInfo, size) == offsetof(GstMapInfo, size), "GstMapInfo size");
static_assert(offsetof(GstPadProbeInfo, type) == 0, "GstPadProbeInfo type");
static_assert(fel_gst::buffer == GST_PAD_PROBE_TYPE_BUFFER &&
              fel_gst::buffer_list == GST_PAD_PROBE_TYPE_BUFFER_LIST &&
              fel_gst::event_downstream == GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM &&
              fel_gst::probe_ok == GST_PAD_PROBE_OK, "GstPad probe ABI");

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

static GstFlowReturn discard_buffer(GstPad *, GstObject *, GstBuffer *buffer) {
  gst_buffer_unref(buffer);
  return GST_FLOW_OK;
}

static void gst_lx_video_dec_init(GstLXVideoDec *decoder) {
  decoder->shvc = g_strdup("off");
  decoder->dv = g_strdup("off");
  auto *sink = gst_pad_new("sink", GST_PAD_SINK);
  gst_pad_set_chain_function(sink, discard_buffer);
  assert(gst_element_add_pad(GST_ELEMENT(decoder), sink));
}

static GstBuffer *make_buffer(const std::vector<uint8_t> &data) {
  auto *buffer = gst_buffer_new_allocate(nullptr, data.size(), nullptr);
  assert(gst_buffer_fill(buffer,0,data.data(),data.size()) == data.size());
  GST_BUFFER_PTS(buffer) = 78 * GST_SECOND;
  return buffer;
}

static void check_packet_trace(FelDecoderProbe &probe, GstBin *bin, unsigned id, bool prefixed) {
  probe.start(true, true, id);
  auto *decoder = GST_ELEMENT(g_object_new(gst_lx_video_dec_get_type(), nullptr));
  assert(gst_bin_add(bin, decoder));
  assert(probe.decoder_configured());
  auto *src = gst_pad_new("src", GST_PAD_SRC);
  auto *sink = gst_element_get_static_pad(decoder, "sink");
  assert(gst_pad_set_active(src,TRUE) && gst_pad_set_active(sink,TRUE));
  assert(gst_pad_link(src,sink) == GST_PAD_LINK_OK);
  assert(gst_pad_push_event(src,gst_event_new_stream_start("fel-test")));

  GstCaps *caps = gst_caps_new_simple("video/x-h265",
    "stream-format", G_TYPE_STRING, prefixed ? "hvc1" : "byte-stream",
    "alignment", G_TYPE_STRING, "au", nullptr);
  if (prefixed) {
    std::vector<uint8_t> hvcc(22);
    hvcc[21] = 3;
    GstBuffer *config = make_buffer(hvcc);
    gst_caps_set_simple(caps,"codec_data",GST_TYPE_BUFFER,config,nullptr);
    gst_buffer_unref(config);
  }
  assert(gst_pad_push_event(src,gst_event_new_caps(caps)));
  gst_caps_unref(caps);
  GstSegment segment;
  gst_segment_init(&segment,GST_FORMAT_TIME);
  assert(gst_pad_push_event(src,gst_event_new_segment(&segment)));

  const std::vector<uint8_t> annexb = {
    0,0,0,1,64,1,11, 0,0,1,66,1,12, 0,0,0,1,68,1,13, 0,0,0,1,2,1,17,
    0,0,0,1,66,9,36, 0,0,1,68,9,37, 0,0,1,2,9,23, 0,0,0,1,124,1,31,
  };
  const std::vector<uint8_t> layer0 = {
    0,0,0,3,64,1,11, 0,0,0,3,66,1,12, 0,0,0,3,68,1,13, 0,0,0,3,2,1,17,
  };
  const std::vector<uint8_t> layer1_rpu = {
    0,0,0,3,66,9,36, 0,0,0,3,68,9,37, 0,0,0,3,2,9,23, 0,0,0,3,124,1,31,
  };
  const auto expected = fel_trace_inspect(annexb.data(),annexb.size(),0,{});
  assert(expected.valid && expected.packet.layer[0].nals == 1 &&
         expected.packet.layer[1].nals == 1 && expected.packet.rpu.nals == 1);
  if (prefixed) {
    auto *list = gst_buffer_list_new();
    gst_buffer_list_add(list,make_buffer(layer0));
    gst_buffer_list_add(list,make_buffer(layer1_rpu));
    assert(gst_pad_push_list(src,list) == GST_FLOW_OK);
  } else {
    assert(gst_pad_push(src,make_buffer(annexb)) == GST_FLOW_OK);
  }
  const auto seen = probe.sink_samples();
  assert(!std::strcmp(seen.status,"attached"));
  assert(seen.window.buffers == (prefixed ? 2u : 1u) && seen.window.invalid == 0);
  assert(seen.window.total.ordered.nals == 3 && seen.window.total.ordered.hash == expected.cumulative.ordered.hash);
  assert(seen.window.total.layer[0].hash == expected.cumulative.layer[0].hash);
  assert(seen.window.total.layer[1].hash == expected.cumulative.layer[1].hash);
  assert(seen.window.total.rpu.hash == expected.cumulative.rpu.hash);
  assert(seen.window.total.all.nals == 8 && seen.window.total.all.hash == expected.cumulative.all.hash);
  for (unsigned layer = 0; layer < 2; ++layer) {
    for (unsigned type = 0; type < 3; ++type) {
      const auto &set = seen.window.total.sets[layer][type];
      assert(set.nals == (layer == 1 && type == 0 ? 0u : 1u));
      assert(set.hash == expected.cumulative.sets[layer][type].hash);
    }
  }
  // An altered layer-1 PPS must be visible even when the picture and RPU hashes agree.
  auto changed = layer1_rpu;
  changed[13] ^= 1;
  const auto base = fel_trace_inspect(layer0.data(),layer0.size(),4,{});
  const auto edited = fel_trace_inspect(changed.data(),changed.size(),4,base.cumulative);
  assert(edited.valid && edited.cumulative.ordered.hash == expected.cumulative.ordered.hash);
  assert(edited.cumulative.sets[1][2].hash != expected.cumulative.sets[1][2].hash);
  assert(edited.cumulative.all.hash != expected.cumulative.all.hash);
  if (prefixed) {
    // The following genuine buffer may repeat earlier bytes and PTS.
    // The list replay tracking must still count it as a new buffer.
    assert(gst_pad_push(src,make_buffer(layer0)) == GST_FLOW_OK);
    const auto after = probe.sink_samples();
    const auto next = fel_trace_inspect(layer0.data(),layer0.size(),4,expected.cumulative);
    assert(after.window.buffers == 3 && after.window.total.ordered.nals == 4);
    assert(after.window.total.ordered.hash == next.cumulative.ordered.hash);

    // A scene mark keeps the pad and its negotiated format after the global
    // startup observer is gone. Data already queued by Starfish is skipped.
    probe.stop_observing();
    assert(!probe.watching() && probe.rearm_sink(id + 100));
    assert(gst_pad_push(src,make_buffer(layer0)) == GST_FLOW_OK);
    assert(probe.sink_samples().window.buffers == 0);
    probe.set_sink_anchor(expected.packet.layer[0]);
    assert(gst_pad_push(src,make_buffer(layer1_rpu)) == GST_FLOW_OK);
    assert(probe.sink_samples().window.buffers == 0);
    assert(gst_pad_push(src,make_buffer(layer0)) == GST_FLOW_OK);
    assert(gst_pad_push(src,make_buffer(layer1_rpu)) == GST_FLOW_OK);
    const auto scene = probe.sink_samples();
    assert(!std::strcmp(scene.status,"aligned") && scene.window.buffers == 2);
    assert(scene.window.total.ordered.hash == expected.cumulative.ordered.hash);
    assert(scene.window.total.all.hash == expected.cumulative.all.hash);
  }

  probe.stop();
  gst_pad_unlink(src,sink);
  assert(gst_pad_set_active(src,FALSE) && gst_pad_set_active(sink,FALSE));
  gst_object_unref(src);
  gst_object_unref(sink);
  assert(gst_bin_remove(bin,decoder));
}

struct WholeAuCheck {
  std::vector<uint8_t> expected;
  unsigned received;
  const uint8_t *shared_data;
  GstBuffer *held;
};

static GstFlowReturn check_decoder_au(GstPad *sink, GstObject *, GstBuffer *buffer) {
  auto *check = static_cast<WholeAuCheck *>(g_object_get_data(G_OBJECT(sink), "whole-au-check"));
  assert(gst_buffer_get_size(buffer) == check->expected.size());
  assert(gst_buffer_memcmp(buffer, 0, check->expected.data(), check->expected.size()) == 0);
  GstMapInfo map{};
  assert(gst_buffer_map(buffer, &map, GST_MAP_READ));
  assert(map.data == check->shared_data && GST_MEMORY_IS_READONLY(gst_buffer_peek_memory(buffer, 0)));
  gst_buffer_unmap(buffer, &map);
  if (!check->received) check->held = gst_buffer_ref(buffer);
  assert(GST_BUFFER_PTS(buffer) == 9 * GST_MSECOND && GST_BUFFER_DTS(buffer) == GST_CLOCK_TIME_NONE);
  assert(GST_BUFFER_DURATION(buffer) == 41 * GST_MSECOND);
  assert(bool(GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DISCONT)) == (check->received == 0));
  assert(bool(GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT)) == (check->received != 0));
  ++check->received;
  gst_buffer_unref(buffer);
  return GST_FLOW_OK;
}

static void check_whole_au(FelDecoderProbe &probe, GstBin *bin) {
  probe.start(true, true, 3, true);
  auto *bridge = probe.au_bridge();
  assert(bridge);
  auto *decoder = GST_ELEMENT(g_object_new(gst_lx_video_dec_get_type(), nullptr));
  assert(gst_bin_add(bin, decoder));
  assert(probe.decoder_configured());
  auto *sink = gst_element_get_static_pad(decoder, "sink");
  auto *src = gst_pad_new("src", GST_PAD_SRC);
  const std::vector<uint8_t> bl = {0,0,0,1,2,1,11, 0,0,0,1,2,1,12};
  const std::vector<uint8_t> el = {0,0,0,1,2,9,23, 0,0,0,1,124,1,31};
  WholeAuCheck check{bl, 0, nullptr, nullptr};
  check.expected.insert(check.expected.end(), el.begin(), el.end());
  FelAuBridge::Packet shared = std::make_shared<FelAuBridge::Payload>(check.expected);
  const std::weak_ptr<const FelAuBridge::Payload> lifetime = shared;
  check.shared_data = shared->data();
  g_object_set_data(G_OBJECT(sink), "whole-au-check", &check);
  gst_pad_set_chain_function(sink, check_decoder_au);
  assert(gst_pad_set_active(src,TRUE) && gst_pad_set_active(sink,TRUE));
  assert(gst_pad_link(src,sink) == GST_PAD_LINK_OK);
  assert(gst_pad_push_event(src,gst_event_new_stream_start("fel-whole-au")));
  auto *caps = gst_caps_new_simple("video/x-h265",
    "stream-format", G_TYPE_STRING, "byte-stream", "alignment", G_TYPE_STRING, "au", nullptr);
  assert(gst_pad_push_event(src,gst_event_new_caps(caps)));
  gst_caps_unref(caps);
  GstSegment segment;
  gst_segment_init(&segment,GST_FORMAT_TIME);
  assert(gst_pad_push_event(src,gst_event_new_segment(&segment)));

  auto enqueue = [&](bool key) {
    auto id = bridge->enqueue(shared, 9 * GST_MSECOND, 41 * GST_MSECOND, key);
    assert(id);
    return id;
  };
  enqueue(true);
  bridge->cancel(enqueue(false)); // BufferFull must not leave the retry or clear the in-flight AU.
  assert(gst_pad_push(src,make_buffer(bl)) == GST_FLOW_OK && check.received == 0);
  auto *end_first = make_buffer(el);
  GST_BUFFER_PTS(end_first) = GST_CLOCK_TIME_NONE;
  assert(gst_pad_push(src,end_first) == GST_FLOW_OK && check.received == 1);

  probe.stop_observing();
  enqueue(false);
  enqueue(false);
  auto *list = gst_buffer_list_new();
  gst_buffer_list_add(list,make_buffer(bl));
  gst_buffer_list_add(list,make_buffer(el));
  gst_buffer_list_add(list,make_buffer(check.expected));
  assert(gst_pad_push_list(src,list) == GST_FLOW_OK && check.received == 3);
  assert(!bridge->error());
  const auto seen = probe.sink_samples();
  assert(seen.window.buffers == 3 && !seen.window.invalid);
  assert(seen.window.total.layer[0].nals == 6 && seen.window.total.layer[1].nals == 3);
  const auto counters = bridge->take_metrics();
  assert(counters.wrapped == 3 && counters.bytes == 3 * check.expected.size() && counters.queued == 0);
  assert(counters.callbacks >= 3 && counters.work_us >= counters.peak_us);
  assert(bridge->take_metrics().wrapped == 0);

  enqueue(false);
  auto changed = bl;
  changed.back() ^= 1;
  assert(gst_pad_push(src,make_buffer(changed)) == GST_FLOW_OK);
  assert(bridge->error() && check.received == 3); // Never forward unverified fragments in B.
  shared.reset();
  probe.stop();
  assert(check.held && !lifetime.expired());
  assert(gst_buffer_memcmp(check.held, 0, check.expected.data(), check.expected.size()) == 0);
  gst_buffer_unref(check.held);
  assert(lifetime.expired());
  gst_pad_unlink(src,sink);
  assert(gst_pad_set_active(src,FALSE) && gst_pad_set_active(sink,FALSE));
  gst_object_unref(src);
  gst_object_unref(sink);
  assert(gst_bin_remove(bin,decoder));
}

struct RelayFixture {
  std::vector<uint8_t> expected;
  unsigned received = 0, parser_calls = 0;
};

static void relay_handoff(GstElement *, GstBuffer *buffer, GstPad *pad, void *data) {
  auto &f = *static_cast<RelayFixture *>(data);
  assert(gst_buffer_get_size(buffer) == f.expected.size());
  assert(gst_buffer_memcmp(buffer, 0, f.expected.data(), f.expected.size()) == 0);
  assert(GST_BUFFER_PTS(buffer) == 9 * GST_MSECOND && GST_BUFFER_DTS(buffer) == GST_CLOCK_TIME_NONE);
  assert(GST_BUFFER_DURATION(buffer) == 41 * GST_MSECOND);
  auto *caps = gst_pad_get_current_caps(pad);
  auto *s = gst_caps_get_structure(caps, 0);
  assert(!std::strcmp(gst_structure_get_string(s, "stream-format"), "byte-stream"));
  assert(!std::strcmp(gst_structure_get_string(s, "alignment"), "au"));
  assert(!gst_structure_has_field(s, "codec_data"));
  int profile = 0;
  assert(gst_structure_get_int(s, "dolby-vision-profile", &profile) && profile == 8);
  gst_caps_unref(caps);
  assert(bool(GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DISCONT)) == (f.received == 0));
  ++f.received;
}

static void parser_handoff(GstElement *, GstBuffer *, void *data) {
  ++static_cast<RelayFixture *>(data)->parser_calls;
}

static void check_parser_relay() {
  void *gst = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_NOLOAD);
  assert(gst);
  RelayFixture f;
  const std::vector<uint8_t> bl = {0,0,0,1,2,1,11, 0,0,0,1,2,1,12};
  const std::vector<uint8_t> el = {0,0,0,1,2,9,23, 0,0,0,1,124,1,31};
  f.expected = bl;
  f.expected.insert(f.expected.end(), el.begin(), el.end());
  auto data = std::make_shared<FelAuBridge::Payload>(f.expected);
  auto *pipeline = gst_pipeline_new("fel-relay-fixture");
  auto *parser = gst_element_factory_make("identity", nullptr);
  auto *sink = gst_element_factory_make("fakesink", nullptr);
  auto *wrong = gst_element_factory_make("fakesink", nullptr);
  assert(parser && sink && wrong);
  g_object_set(sink, "sync", FALSE, "async", FALSE, "signal-handoffs", TRUE, nullptr);
  g_signal_connect(sink, "handoff", G_CALLBACK(relay_handoff), &f);
  g_signal_connect(parser, "handoff", G_CALLBACK(parser_handoff), &f);
  assert(gst_bin_add(GST_BIN(pipeline), parser));
  assert(gst_bin_add(GST_BIN(pipeline), sink));
  auto *input = gst_element_get_static_pad(parser, "sink");
  auto *src = gst_pad_new("src", GST_PAD_SRC);
  assert(gst_pad_set_active(src, TRUE));
  assert(gst_pad_link(src, input) == GST_PAD_LINK_OK);
  assert(gst_element_link(parser, sink));
  assert(gst_element_set_state(pipeline, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);

  {
    FelAuBridge bridge;
    FelParserRelay relay;
    assert(bridge.init(gst, "C") && relay.init(gst));
    assert(!relay.arm(parser, wrong, bridge) && !relay.error());
    // An event may have reached the original chain before we arm.
    assert(gst_pad_push_event(src, gst_event_new_stream_start("fel-relay")));
    assert(relay.arm(parser, sink, bridge));
    auto *caps = gst_caps_new_simple("video/x-h265",
      "stream-format", G_TYPE_STRING, "hvc1", "alignment", G_TYPE_STRING, "nal", nullptr);
    auto *config = make_buffer(bl);
    gst_caps_set_simple(caps, "codec_data", GST_TYPE_BUFFER, config, nullptr);
    gst_buffer_unref(config);
    assert(gst_pad_push_event(src, gst_event_new_caps(caps)));
    gst_caps_unref(caps);
    GstSegment segment;
    gst_segment_init(&segment,GST_FORMAT_TIME);
    assert(gst_pad_push_event(src, gst_event_new_segment(&segment)));
    assert(bridge.enqueue(data, 9 * GST_MSECOND, 41 * GST_MSECOND, true));
    assert(gst_pad_push(src, make_buffer(bl)) == GST_FLOW_OK && f.received == 0);
    assert(gst_pad_push(src, make_buffer(el)) == GST_FLOW_OK && f.received == 1);

    assert(gst_pad_push_event(src, gst_event_new_flush_start()));
    assert(gst_pad_push_event(src, gst_event_new_flush_stop(TRUE)));
    assert(gst_pad_push_event(src, gst_event_new_segment(&segment)));
    assert(bridge.enqueue(data, 9 * GST_MSECOND, 41 * GST_MSECOND, false));
    assert(bridge.enqueue(data, 9 * GST_MSECOND, 41 * GST_MSECOND, false));
    auto *list = gst_buffer_list_new();
    gst_buffer_list_add(list, make_buffer(bl));
    gst_buffer_list_add(list, make_buffer(el));
    gst_buffer_list_add(list, make_buffer(f.expected));
    assert(gst_pad_push_list(src, list) == GST_FLOW_OK && f.received == 3);
    assert(f.parser_calls == 0 && !relay.error() && !bridge.error());
    assert(gst_pad_push_event(src, gst_event_new_eos()));
  }

  assert(gst_element_set_state(pipeline, GST_STATE_NULL) != GST_STATE_CHANGE_FAILURE);
  gst_pad_unlink(src,input);
  assert(gst_pad_set_active(src,FALSE));
  gst_object_unref(src);
  gst_object_unref(input);
  gst_object_unref(wrong);
  gst_object_unref(pipeline);
  dlclose(gst);
}

static void add_ghost(GstElement *bin, GstElement *child, const char *name) {
  auto *target = gst_element_get_static_pad(child, name);
  assert(target);
  assert(gst_element_add_pad(bin, gst_ghost_pad_new(name, target)));
  gst_object_unref(target);
}

static void check_output_probe() {
  FelDecoderProbe probe;
  probe.start(true, false, 0, false, true); // 8.1/single: no layer changes.
  assert(probe.watching());
  auto *pipeline = gst_pipeline_new("output-probe-test");
  auto *decoder = GST_ELEMENT(g_object_new(gst_lx_video_dec_get_type(), nullptr));
  auto *out = gst_pad_new("src", GST_PAD_SRC);
  assert(gst_element_add_pad(decoder, out));
  assert(gst_bin_add(GST_BIN(pipeline), decoder));
  assert(!probe.decoder_configured());
  gchar *layer = nullptr;
  g_object_get(decoder, "shvc-layer", &layer, nullptr);
  assert(!std::strcmp(layer, "off"));
  g_free(layer);
  auto stats = probe.output_samples();
  assert(stats.decoder.pads == 1 && stats.renderer.pads == 0);

  auto *relay = gst_bin_new(nullptr);
  auto *identity = gst_element_factory_make("identity", nullptr);
  auto *sink = gst_element_factory_make("fakesink", nullptr);
  assert(identity && sink);
  g_object_set(sink, "sync", FALSE, "async", FALSE, nullptr);
  assert(gst_bin_add(GST_BIN(relay), identity));
  add_ghost(relay, identity, "sink");
  add_ghost(relay, identity, "src");
  assert(gst_bin_add(GST_BIN(pipeline), relay));
  assert(gst_bin_add(GST_BIN(pipeline), sink));
  assert(gst_element_link(decoder, relay) && gst_element_link(relay, sink));

  // No worker graph poll before Play. The decoder source probe must
  // discover the renderer in time to observe the very first buffer list.
  probe.stop_observing();
  assert(gst_element_set_state(pipeline, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
  assert(gst_pad_push_event(out, gst_event_new_stream_start("fel-output")));
  auto *caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "I420",
                                  "width", G_TYPE_INT, 16, "height", G_TYPE_INT, 16, nullptr);
  assert(gst_pad_push_event(out, gst_event_new_caps(caps)));
  gst_caps_unref(caps);
  GstSegment segment;
  gst_segment_init(&segment, GST_FORMAT_TIME);
  assert(gst_pad_push_event(out, gst_event_new_segment(&segment)));
  assert(gst_pad_push_event(out, gst_event_new_gap(GST_SECOND, GST_MSECOND)));

  std::vector<uint8_t> pixels(16 * 16 * 3 / 2, 32);
  std::fill(pixels.begin() + 256, pixels.begin() + 320, 100);
  std::fill(pixels.begin() + 320, pixels.end(), 170);
  auto *list = gst_buffer_list_new();
  gst_buffer_list_add(list, make_buffer(pixels));
  gst_buffer_list_add(list, make_buffer(pixels));
  assert(gst_pad_push_list(out, list) == GST_FLOW_OK);
  assert(gst_pad_push(out, make_buffer(pixels)) == GST_FLOW_OK);
  stats = probe.output_samples();
  assert(stats.decoder.pads == 1 && stats.renderer.pads == 1);
  assert(stats.decoder.buffers == 3 && stats.renderer.buffers == 3);
  probe.log_output_timestamps(1, "fixture");
  assert(stats.decoder.gaps == 1 && stats.renderer.gaps == 1);
  assert(stats.decoder.pts == 78 * GST_SECOND && stats.renderer.pts == 78 * GST_SECOND);
  assert(!std::strcmp(stats.decoder.memory, "system") && std::strstr(stats.renderer.caps, "I420 16x16"));
  assert(stats.sink_stats && stats.rendered > 0 && stats.dropped == 0);
  assert(stats.decoder.pixel_count == 1 && stats.renderer.pixel_count == 1);
  const auto base = stats.decoder.pixels[0];
  assert(base.pts == 78 * GST_SECOND && !std::strcmp(base.layout, "i420-default"));
  assert(base.planes[0].low == 32 && base.planes[1].low == 100 && base.planes[2].low == 170);
  assert(fel_pixel_delta(base, stats.renderer.pixels[0]).peak[2] == 0);

  std::vector<uint8_t> padded(576, 255);
  for (unsigned y = 0; y < 16; ++y)
    std::fill_n(padded.begin() + 24 * y, 16, 35);
  for (unsigned y = 0; y < 8; ++y) {
    std::fill_n(padded.begin() + 384 + 12 * y, 8, 102);
    std::fill_n(padded.begin() + 480 + 12 * y, 8, 190);
  }
  auto *with_meta = make_buffer(padded);
  GST_BUFFER_PTS(with_meta) = 79 * GST_SECOND;
  gsize offsets[GST_VIDEO_MAX_PLANES] = {0, 384, 480, 0};
  gint strides[GST_VIDEO_MAX_PLANES] = {24, 12, 12, 0};
  assert(gst_buffer_add_video_meta_full(with_meta, GST_VIDEO_FRAME_FLAG_NONE,
                                       GST_VIDEO_FORMAT_I420, 16, 16, 3, offsets, strides));
  assert(gst_pad_push(out, with_meta) == GST_FLOW_OK);
  stats = probe.output_samples();
  assert(stats.decoder.pixel_count == 1 && stats.renderer.pixel_count == 1);
  auto other = stats.renderer.pixels[0];
  assert(other.pts == 79 * GST_SECOND && !std::strcmp(other.layout, "video-meta"));
  assert(other.planes[0].high == 35 && other.planes[1].high == 102 && other.planes[2].high == 190);
  assert(!fel_pixel_delta(base, other).comparable);
  assert(probe.output_samples().renderer.pixel_count == 0);

  static FelPixelCompare compare;
  assert(!compare.add(42, 1, true, false, base).path.comparable);
  const auto same_path = compare.add(42, 1, true, true, base);
  assert(same_path.path.comparable && same_path.path.changed[2] == 0);
  assert(!compare.add(42, 2, false, false, other).modes.comparable);
  other.pts = base.pts;
  assert(!compare.add(43, 3, false, false, other).modes.comparable);
  assert(!compare.add(42, 2, false, false, other).path.comparable);
  const auto same_pts = compare.add(42, 2, false, true, other);
  assert(same_pts.path.comparable && same_pts.path.peak[2] == 0);
  assert(same_pts.modes.comparable && same_pts.modes.peak[0] == 3 &&
         same_pts.modes.peak[1] == 2 && same_pts.modes.peak[2] == 20);

  auto *short_buffer = make_buffer(std::vector<uint8_t>(8, 0));
  GST_BUFFER_PTS(short_buffer) = 80 * GST_SECOND;
  assert(gst_pad_push(out, short_buffer) == GST_FLOW_OK);
  stats = probe.output_samples();
  assert(stats.decoder.pixel_count == 0 && stats.decoder.pixel_bytes == 8);
  assert(!std::strcmp(stats.decoder.pixel_status, "i420-size-mismatch"));
  assert(!std::strcmp(stats.renderer.pixel_status, "i420-size-mismatch"));
  assert(gst_element_set_state(pipeline, GST_STATE_NULL) != GST_STATE_CHANGE_FAILURE);
  probe.stop();
  gst_object_unref(pipeline);
}

static void check_pts_window() {
  FelPtsWindow trace;
  trace.record(1000, UINT64_MAX, 42, GST_BUFFER_FLAG_DISCONT, 1);
  trace.record(1000, 1000, 42, 0, 42);
  trace.record(900, 1001, 42, 0, 43);
  trace.record(UINT64_MAX, 1002, 42, 0, 44);
  assert(trace.count == 4 && trace.open());
  assert(trace.entries[0].duration == 42 && trace.entries[0].flags == GST_BUFFER_FLAG_DISCONT);
  assert(!std::strcmp(trace.entries[1].order_after(trace.entries[0].pts), "repeat"));
  assert(!std::strcmp(trace.entries[2].order_after(trace.entries[1].pts), "backward"));
  assert(!std::strcmp(trace.entries[3].order_after(trace.entries[2].pts), "missing"));
  trace.record(5000, 1003, 42, 0, 5000001);
  assert(trace.count == 4 && !std::strcmp(trace.end_reason, "five-seconds"));

  FelPtsWindow bounded;
  for (unsigned i = 0; i <= FelPtsWindow::max_frames; ++i) bounded.record(i, i, 42, 0, i);
  assert(bounded.count == FelPtsWindow::max_frames && !std::strcmp(bounded.end_reason, "buffer-limit"));
}

extern "C" int check_fel_shvc_properties() {
  assert(!gst_is_initialized());
  FelDecoderProbe probe;
  probe.start(true, true);
  assert(gst_is_initialized() && probe.watching());
  probe.stop();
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
  check_packet_trace(probe,bin,1,false);
  check_packet_trace(probe,bin,2,true);
  check_whole_au(probe,bin);
  check_parser_relay();
  check_output_probe();
  check_pts_window();
  gst_object_unref(bin);
  return 0;
}

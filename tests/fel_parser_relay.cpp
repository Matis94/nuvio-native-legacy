#include "fel_parser_relay.h"
#include "fel_output_probe.h"
#include <gst/gst.h>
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

static GstBuffer *make_buffer(const std::vector<uint8_t> &data) {
  auto *buffer = gst_buffer_new_allocate(nullptr, data.size(), nullptr);
  assert(gst_buffer_fill(buffer,0,data.data(),data.size()) == data.size());
  GST_BUFFER_PTS(buffer) = 78 * GST_SECOND;
  return buffer;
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

static void check_parser_relay(bool diagnostics) {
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
    auto output = std::make_shared<FelOutputProbe>(diagnostics);
    assert(output->init(gst));
    output->watch_decoder(parser);
    assert(bridge.init(gst, "C", diagnostics) && relay.init(gst, diagnostics));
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
    const auto metrics = bridge.take_metrics();
    assert(metrics.queued == 0);
    assert(metrics.wrapped == (diagnostics ? f.received : 0));
    assert(metrics.bytes == (diagnostics ? f.received * f.expected.size() : 0));
    assert(diagnostics ? metrics.callbacks > 0 : metrics.callbacks == 0);
    const auto stats = output->samples();
    GstStructure *sink_stats = nullptr;
    g_object_get(sink, "stats", &sink_stats, nullptr);
    guint64 rendered = 0, dropped = 0;
    assert(sink_stats && gst_structure_get_uint64(sink_stats, "rendered", &rendered));
    assert(gst_structure_get_uint64(sink_stats, "dropped", &dropped));
    gst_structure_free(sink_stats);
    assert(stats.sink_stats && rendered > 0 && stats.rendered == rendered && stats.dropped == dropped);
    assert(bool(stats.decoder.pads) == diagnostics && bool(stats.renderer.pads) == diagnostics);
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

static void check_queue_backpressure() {
  FelAuBridge bridge;
  const auto data = std::make_shared<FelAuBridge::Payload>(1, 0x7f);
  uint64_t tail = 0;
  for (unsigned i = 0; i < 512; ++i) {
    tail = bridge.enqueue(data, i, 1, false);
    assert(tail);
  }
  assert(!bridge.enqueue(data, 512, 1, false));
  assert(!bridge.error() && bridge.take_metrics().queued == 512);
  bridge.cancel(tail);
  assert(bridge.enqueue(data, 512, 1, false));
  assert(!bridge.error() && bridge.take_metrics().queued == 512);
  assert(!bridge.enqueue({}, 513, 1, false) && bridge.error());
}

#ifdef NV_WEBOS5_BX_FEL_TRIAL
static GstPadProbeReturn record_startup(GstPad *, GstPadProbeInfo *info, gpointer data) {
  const auto type = GST_EVENT_TYPE(GST_PAD_PROBE_INFO_EVENT(info));
  if (type == GST_EVENT_STREAM_START || type == GST_EVENT_CAPS || type == GST_EVENT_SEGMENT)
    static_cast<std::vector<GstEventType> *>(data)->push_back(type);
  return GST_PAD_PROBE_OK;
}

static void check_bx_reordered_startup(bool fel) {
  void *gst = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_NOLOAD);
  assert(gst);
  RelayFixture f;
  f.expected = {0,0,0,1,2,1,11, 0,0,0,1,2,1,12};
  if (fel) {
    const unsigned char el[] = {0,0,0,1,2,9,23, 0,0,0,1,124,1,31};
    f.expected.insert(f.expected.end(), std::begin(el), std::end(el));
  }
  auto *pipeline = gst_pipeline_new("bx-startup");
  auto *parser = gst_element_factory_make("identity", nullptr);
  auto *sink = gst_element_factory_make("fakesink", nullptr);
  assert(pipeline && parser && sink);
  g_object_set(sink, "sync", FALSE, "async", FALSE, "signal-handoffs", TRUE, nullptr);
  g_signal_connect(sink, "handoff", G_CALLBACK(relay_handoff), &f);
  assert(gst_bin_add(GST_BIN(pipeline), parser) && gst_bin_add(GST_BIN(pipeline), sink));
  assert(gst_element_link(parser, sink));
  auto *input = gst_element_get_static_pad(parser, "sink");
  auto *output = gst_element_get_static_pad(sink, "sink");
  auto *src = gst_pad_new("src", GST_PAD_SRC);
  assert(gst_pad_set_active(src, TRUE) && gst_pad_link(src, input) == GST_PAD_LINK_OK);
  std::vector<GstEventType> events;
  gst_pad_add_probe(output, GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, record_startup, &events, nullptr);
  assert(gst_element_set_state(pipeline, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
  {
    FelAuBridge bridge;
    FelParserRelay relay;
    assert(bridge.init(gst, "C", true) && relay.init(gst, true));
    assert(relay.arm(parser, sink, bridge, true));
    GstSegment segment;
    gst_segment_init(&segment, GST_FORMAT_TIME);
    assert(gst_pad_push_event(src, gst_event_new_stream_start("bx-ab")));
    assert(gst_pad_send_event(input, gst_event_new_segment(&segment)));
    assert(events.empty());
    auto *caps = gst_caps_new_simple("video/x-h265",
      "stream-format", G_TYPE_STRING, "hvc1", "alignment", G_TYPE_STRING, "nal", nullptr);
    assert(gst_pad_push_event(src, gst_event_new_caps(caps)));
    gst_caps_unref(caps);
    assert(bridge.enqueue(std::make_shared<FelAuBridge::Payload>(f.expected),
                         9 * GST_MSECOND, 41 * GST_MSECOND, true));
    assert(gst_pad_chain(input, make_buffer(f.expected)) == GST_FLOW_OK);
    const std::vector<GstEventType> ordered{GST_EVENT_STREAM_START, GST_EVENT_CAPS, GST_EVENT_SEGMENT};
    assert(events == ordered && f.received == 1 && !bridge.error() && !relay.error());
  }
  assert(gst_element_set_state(pipeline, GST_STATE_NULL) != GST_STATE_CHANGE_FAILURE);
  gst_pad_unlink(src, input);
  assert(gst_pad_set_active(src, FALSE));
  gst_object_unref(src);
  gst_object_unref(input);
  gst_object_unref(output);
  gst_object_unref(pipeline);
  dlclose(gst);
}
#endif

int main(int argc, char **argv) {
  gst_init(&argc, &argv);
  check_queue_backpressure();
  check_parser_relay(false);
  check_parser_relay(true);
#ifdef NV_WEBOS5_BX_FEL_TRIAL
  check_bx_reordered_startup(false);
  check_bx_reordered_startup(true);
#endif
  return 0;
}

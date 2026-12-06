#include <clap/clap.h>
#include <clap/factory/preset-discovery.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

extern const clap_plugin_entry_t clap_entry;
extern "C" void TriggerCLAPAdapterParamChange();
extern "C" void CLAPAdapterSetZeroParameters(bool enabled);
extern "C" int CLAPAdapterCurrentPreset();
extern "C" void TriggerCLAPAdapterLatencyChange(int samples);
extern "C" bool TriggerCLAPAdapterEditorResize(int width, int height);
extern "C" int CLAPAdapterParentResizeCount();
extern "C" void CLAPAdapterResetParentResizeCount();
extern "C" uintptr_t CLAPAdapterLastParent();
extern "C" void CLAPAdapterSetOpenWindowSucceeds(bool succeeds);
extern "C" int CLAPAdapterViewWidth();
extern "C" int CLAPAdapterViewHeight();
extern "C" void CLAPAdapterSetResizeOnOpen(int size);

namespace
{
int gFailures = 0;
int gFlushRequests = 0;
int gCallbackRequests = 0;
int gRescanRequests = 0;
int gRestartRequests = 0;
int gLatencyChanges = 0;
int gPresetsLoaded = 0;
int gPresetErrors = 0;
int gResizeRequests = 0;
uint32_t gLastResizeWidth = 0;
uint32_t gLastResizeHeight = 0;
const clap_plugin_t* gResizePlugin = nullptr;
int gResizeReply = 0;

#define CHECK(condition) \
  do \
  { \
    if (!(condition)) \
    { \
      std::cerr << __FILE__ << ':' << __LINE__ << ": CHECK failed: " #condition "\n"; \
      ++gFailures; \
    } \
  } while (false)

const void* HostGetExtension(const clap_host_t*, const char* extensionId);
void HostRequestRestart(const clap_host_t*) { ++gRestartRequests; }
void HostRequestProcess(const clap_host_t*) {}
void HostRequestCallback(const clap_host_t*) { ++gCallbackRequests; }
void HostParamsRescan(const clap_host_t*, clap_param_rescan_flags flags)
{
  if (flags & CLAP_PARAM_RESCAN_VALUES)
    ++gRescanRequests;
}
void HostParamsClear(const clap_host_t*, clap_id, clap_param_clear_flags) {}
void HostParamsRequestFlush(const clap_host_t*) { ++gFlushRequests; }

const clap_host_params_t kHostParams {
  HostParamsRescan,
  HostParamsClear,
  HostParamsRequestFlush,
};

void HostLatencyChanged(const clap_host_t*) { ++gLatencyChanges; }

const clap_host_latency_t kHostLatency {
  HostLatencyChanged,
};

const clap_host_preset_load_t kHostPresets {
  [](const clap_host_t*, uint32_t, const char*, const char*, int32_t, const char*) { ++gPresetErrors; },
  [](const clap_host_t*, uint32_t, const char*, const char*) { ++gPresetsLoaded; },
};

bool HostRequestResize(const clap_host_t*, uint32_t width, uint32_t height)
{
  ++gResizeRequests;
  gLastResizeWidth = width;
  gLastResizeHeight = height;
  if (gResizePlugin && (gResizeReply == 1 || gResizeReply == 2))
  {
    const auto* gui = static_cast<const clap_plugin_gui_t*>(gResizePlugin->get_extension(gResizePlugin, CLAP_EXT_GUI));
    gui->set_size(gResizePlugin, gResizeReply == 1 ? width : 160, gResizeReply == 1 ? height : 160);
  }
  return true;
}

const clap_host_gui_t kHostGUI {
  [](const clap_host_t*) {},
  HostRequestResize,
  [](const clap_host_t*) { return true; },
  [](const clap_host_t*) { return true; },
  [](const clap_host_t*, bool) {},
};

const void* HostGetExtension(const clap_host_t*, const char* extensionId)
{
  if (!extensionId)
    return nullptr;
  if (std::strcmp(extensionId, CLAP_EXT_PRESET_LOAD) == 0)
    return &kHostPresets;
  if (std::strcmp(extensionId, CLAP_EXT_PARAMS) == 0)
    return &kHostParams;
  if (std::strcmp(extensionId, CLAP_EXT_LATENCY) == 0)
    return &kHostLatency;
  if (std::strcmp(extensionId, CLAP_EXT_GUI) == 0)
    return &kHostGUI;
  return nullptr;
}

clap_host_t MakeHost()
{
  return {
    CLAP_VERSION,
    nullptr,
    "IPlug CLAP Adapter Tests",
    "Stillwell Audio",
    "https://www.stillwellaudio.com",
    "1.0.0",
    HostGetExtension,
    HostRequestRestart,
    HostRequestProcess,
    HostRequestCallback,
  };
}

struct MemoryOutput
{
  clap_ostream_t stream;
  std::vector<uint8_t> bytes;
  int64_t maxWrite = INT64_MAX;

  static int64_t Write(const clap_ostream_t* stream, const void* buffer, uint64_t size)
  {
    auto& self = *static_cast<MemoryOutput*>(stream->ctx);
    const auto count = static_cast<size_t>(std::min<uint64_t>(size, static_cast<uint64_t>(self.maxWrite)));
    const auto* first = static_cast<const uint8_t*>(buffer);
    self.bytes.insert(self.bytes.end(), first, first + count);
    return static_cast<int64_t>(count);
  }

  explicit MemoryOutput(int64_t writeLimit = INT64_MAX)
    : stream {this, Write}
    , maxWrite(writeLimit)
  {}
};

struct MemoryInput
{
  clap_istream_t stream;
  const std::vector<uint8_t>& bytes;
  size_t offset = 0;
  size_t maxRead = SIZE_MAX;

  static int64_t Read(const clap_istream_t* stream, void* buffer, uint64_t size)
  {
    auto& self = *static_cast<MemoryInput*>(stream->ctx);
    const size_t remaining = self.bytes.size() - self.offset;
    const size_t count = std::min({remaining, static_cast<size_t>(size), self.maxRead});
    std::memcpy(buffer, self.bytes.data() + self.offset, count);
    self.offset += count;
    return static_cast<int64_t>(count);
  }

  MemoryInput(const std::vector<uint8_t>& source, size_t readLimit)
    : stream {this, Read}
    , bytes(source)
    , maxRead(readLimit)
  {}
};

struct EventList
{
  clap_input_events_t input;
  std::vector<const clap_event_header_t*> events;

  static uint32_t Size(const clap_input_events_t* list)
  {
    return static_cast<uint32_t>(static_cast<const EventList*>(list->ctx)->events.size());
  }

  static const clap_event_header_t* Get(const clap_input_events_t* list, uint32_t index)
  {
    const auto& self = *static_cast<const EventList*>(list->ctx);
    return index < self.events.size() ? self.events[index] : nullptr;
  }

  EventList()
    : input {this, Size, Get}
  {}
};

struct OutputEvents
{
  clap_output_events_t output;
  std::vector<uint16_t> eventTypes;

  static bool Push(const clap_output_events_t* list, const clap_event_header_t* event)
  {
    auto& self = *static_cast<OutputEvents*>(list->ctx);
    if (!event)
      return false;
    self.eventTypes.push_back(event->type);
    return true;
  }

  OutputEvents()
    : output {this, Push}
  {}
};


struct PresetIndex
{
  int locations = 0;
  int loaded = 0;
  std::vector<std::string> names, keys;
  bool accept = true;
  static bool Location(const clap_preset_discovery_indexer_t* indexer, const clap_preset_discovery_location_t* loc)
  {
    auto& self = *static_cast<PresetIndex*>(indexer->indexer_data);
    ++self.locations;
    CHECK(loc->kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN);
    CHECK(loc->location == nullptr);
    CHECK(loc->flags & CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
    return self.accept;
  }
  static bool Begin(const clap_preset_discovery_metadata_receiver_t* receiver, const char* name, const char* key)
  {
    auto& self = *static_cast<PresetIndex*>(receiver->receiver_data);
    self.names.emplace_back(name);
    self.keys.emplace_back(key);
    return self.accept;
  }
  static void PluginID(const clap_preset_discovery_metadata_receiver_t*, const clap_universal_plugin_id_t* id)
  {
    CHECK(std::strcmp(id->abi, "clap") == 0);
    CHECK(std::strcmp(id->id, "com.stillwellaudio.clapadaptertest") == 0);
  }
};

void TestFactoryPresets(bool zeroParameters = false)
{
  CLAPAdapterSetZeroParameters(zeroParameters);
  const int errorsBefore = gPresetErrors;
  CHECK(clap_entry.init("/tmp/clapadaptertest.clap"));
  const auto* discovery = static_cast<const clap_preset_discovery_factory_t*>(clap_entry.get_factory(CLAP_PRESET_DISCOVERY_FACTORY_ID));
  CHECK(discovery);
  if (!discovery) { clap_entry.deinit(); return; }
  CHECK(clap_entry.get_factory(CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == discovery);
  CHECK(discovery->count(discovery) == 1);
  CHECK(!discovery->get_descriptor(discovery, 1));
  const auto* desc = discovery->get_descriptor(discovery, 0);
  CHECK(desc);
  CHECK(std::strcmp(desc->id, "com.stillwellaudio.clapadaptertest") == 0);
  PresetIndex capture;
  clap_preset_discovery_indexer_t indexer {};
  indexer.clap_version = CLAP_VERSION;
  indexer.indexer_data = &capture;
  indexer.declare_location = PresetIndex::Location;
  CHECK(!discovery->create(discovery, nullptr, desc->id));
  CHECK(!discovery->create(discovery, &indexer, "unknown"));
  const auto* provider = discovery->create(discovery, &indexer, desc->id);
  CHECK(provider);
  CHECK(capture.locations == 0); // No callbacks until init.
  CHECK(provider->init(provider));
  CHECK(provider->init(provider));
  CHECK(capture.locations == 1);
  clap_preset_discovery_metadata_receiver_t receiver {};
  receiver.receiver_data = &capture;
  receiver.begin_preset = PresetIndex::Begin;
  receiver.add_plugin_id = PresetIndex::PluginID;
  CHECK(!provider->get_metadata(provider, CLAP_PRESET_DISCOVERY_LOCATION_FILE, "/tmp/foo", &receiver));
  CHECK(!provider->get_metadata(provider, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, "", &receiver));
  CHECK(provider->get_metadata(provider, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, &receiver));
  CHECK(capture.names == std::vector<std::string>({"Quiet", "Loud"})); // Vacant slot is not factory content.
  CHECK(capture.keys == std::vector<std::string>({"0", "1"}));
  capture.names.clear(); capture.keys.clear(); capture.accept = false;
  provider->get_metadata(provider, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, &receiver);
  CHECK(capture.names.size() == 1); // Receiver cancellation stops enumeration.
  provider->destroy(provider);

  auto host = MakeHost();
  const auto* factory = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
  const auto* plugin = factory->create_plugin(factory, &host, factory->get_plugin_descriptor(factory, 0)->id);
  CHECK(plugin && plugin->init(plugin));
  const auto* load = static_cast<const clap_plugin_preset_load_t*>(plugin->get_extension(plugin, CLAP_EXT_PRESET_LOAD));
  const auto* params = static_cast<const clap_plugin_params_t*>(plugin->get_extension(plugin, CLAP_EXT_PARAMS));
  CHECK(load);
  if (load)
  {
    for (int i = 0; i < 2; ++i)
    {
      const int rescans = gRescanRequests;
      const int loaded = gPresetsLoaded;
      CHECK(load->from_location(plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, i ? "1" : "0"));
      double value = 0;
      CHECK(CLAPAdapterCurrentPreset() == i);
      if (!zeroParameters)
      {
        CHECK(params->get_value(plugin, 0, &value) && value == (i ? 0.75 : 0.25));
        CHECK(params->get_value(plugin, 1, &value) && value == i);
      }
      else
        CHECK(params->count(plugin) == 0);
      CHECK(gRescanRequests == rescans + 1);
      CHECK(gPresetsLoaded == loaded + 1);
    }
    for (const char* key : {"", "-1", "+1", "01", "1x", "2", "999999999999999999999999"})
      CHECK(!load->from_location(plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key));
    CHECK(!load->from_location(plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, nullptr));
    CHECK(!load->from_location(plugin, CLAP_PRESET_DISCOVERY_LOCATION_FILE, "/tmp/foo", "0"));
    CHECK(gPresetErrors == errorsBefore + 9);
    double value = 0;
    CHECK(CLAPAdapterCurrentPreset() == 1);
    if (!zeroParameters)
      CHECK(params->get_value(plugin, 0, &value) && value == 0.75);
  }
  plugin->destroy(plugin);
  clap_entry.deinit();
  CLAPAdapterSetZeroParameters(false);
}

void TestEntryAndFactoryLifetime()
{
  CHECK(clap_entry.init("/tmp/clapadaptertest.clap"));
  CHECK(clap_entry.init("/tmp/clapadaptertest.clap"));
  CHECK(!clap_entry.init("/tmp/different.clap"));

  const auto* factory = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
  CHECK(factory != nullptr);
  CHECK(factory && factory->get_plugin_count(factory) == 1);

  const clap_plugin_descriptor_t* descriptor = factory ? factory->get_plugin_descriptor(factory, 0) : nullptr;
  CHECK(descriptor != nullptr);
  CHECK(descriptor && std::strcmp(descriptor->id, "com.stillwellaudio.clapadaptertest") == 0);
  CHECK(factory && factory->get_plugin_descriptor(factory, 1) == nullptr);

  clap_entry.deinit();
  CHECK(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID) != nullptr);
  clap_entry.deinit();
  CHECK(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID) == nullptr);
  CHECK(!clap_entry.init(nullptr));
  CHECK(!clap_entry.init(""));
}

clap_window_t TestParentWindow()
{
  clap_window_t window {};
#if defined __APPLE__
  window.api = CLAP_WINDOW_API_COCOA;
  window.cocoa = reinterpret_cast<void*>(0x1234);
#elif defined _WIN32
  window.api = CLAP_WINDOW_API_WIN32;
  window.win32 = reinterpret_cast<void*>(0x1234);
#else
  window.api = CLAP_WINDOW_API_X11;
  window.x11 = 0x1234;
#endif
  return window;
}

void TestGUISizeLifecycle()
{
  CHECK(clap_entry.init("/tmp/clapadaptertest.clap"));
  const auto* factory = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
  clap_host_t host = MakeHost();
  const auto* plugin = factory->create_plugin(factory, &host, factory->get_plugin_descriptor(factory, 0)->id);
  CHECK(plugin && plugin->init(plugin));
  const auto* gui = static_cast<const clap_plugin_gui_t*>(plugin->get_extension(plugin, CLAP_EXT_GUI));
  auto window = TestParentWindow();
  CHECK(gui->create(plugin, window.api, false));
  CLAPAdapterResetParentResizeCount();

  // A host can set the initial size before attaching the parent window.
  CHECK(gui->set_size(plugin, 110, 115));
  CHECK(CLAPAdapterParentResizeCount() == 0);
  CHECK(gui->set_parent(plugin, &window));
  CHECK(CLAPAdapterViewWidth() == 110 && CLAPAdapterViewHeight() == 115);
  CHECK(CLAPAdapterParentResizeCount() == 1);
  CHECK(gui->set_size(plugin, 110, 115));
  CHECK(CLAPAdapterParentResizeCount() == 1);
  uint32_t width = 0, height = 0;
  CHECK(gui->get_size(plugin, &width, &height));
  CHECK(width == 110 && height == 115);

  // Hidden editors must receive the latest requested size after reopening.
  CHECK(gui->hide(plugin));
  CHECK(gui->set_size(plugin, 140, 145));
  CHECK(gui->set_size(plugin, 150, 155));
  CHECK(CLAPAdapterParentResizeCount() == 1);
  CLAPAdapterSetOpenWindowSucceeds(false);
  CHECK(!gui->show(plugin));
  CHECK(CLAPAdapterParentResizeCount() == 1);
  CLAPAdapterSetOpenWindowSucceeds(true);
  CHECK(gui->show(plugin));
  CHECK(CLAPAdapterViewWidth() == 150 && CLAPAdapterViewHeight() == 155);
  CHECK(CLAPAdapterParentResizeCount() == 2);
  CHECK(gui->get_size(plugin, &width, &height));
  CHECK(width == 150 && height == 155);
  CHECK(gui->show(plugin));
  CHECK(CLAPAdapterParentResizeCount() == 2);
  CHECK(gui->hide(plugin));
  CHECK(gui->set_size(plugin, 175, 180));
  gui->destroy(plugin);
  CHECK(gui->create(plugin, window.api, false));
  CHECK(gui->set_parent(plugin, &window));
  CHECK(CLAPAdapterParentResizeCount() == 2);
  CHECK(CLAPAdapterViewWidth() == 100 && CLAPAdapterViewHeight() == 100);
  gui->destroy(plugin);

  // Initial/default or saved-scale reports during OpenWindow must not
  // supersede a size already accepted from the host while the UI was closed.
  for (int reply = 0; reply < 3; ++reply)
  {
    CHECK(gui->create(plugin, window.api, false));
    CHECK(gui->set_size(plugin, 110, 110));
    CLAPAdapterResetParentResizeCount();
    CLAPAdapterSetResizeOnOpen(175);
    gResizePlugin = plugin;
    gResizeReply = reply;
    gResizeRequests = 0;
    CHECK(gui->set_parent(plugin, &window));
    CHECK(CLAPAdapterViewWidth() == 110 && CLAPAdapterViewHeight() == 110);
    CHECK(CLAPAdapterParentResizeCount() == 1);
    CHECK(gResizeRequests == 0);
    CHECK(gui->get_size(plugin, &width, &height));
    CHECK(width == 110 && height == 110);
    gui->destroy(plugin);

    // With no pending host size, restoring a scale may request its size.
    // Matching synchronous acknowledgments must not resize the view again.
    CHECK(gui->create(plugin, window.api, false));
    CLAPAdapterResetParentResizeCount();
    CHECK(gui->set_parent(plugin, &window));
    const int expectedSize = reply < 2 ? 175 : 160;
    CHECK(CLAPAdapterViewWidth() == expectedSize && CLAPAdapterViewHeight() == expectedSize);
    CHECK(CLAPAdapterParentResizeCount() == (reply < 2 ? 0 : 1));
    CHECK(gResizeRequests == 1);
    CHECK(gui->get_size(plugin, &width, &height));
    CHECK(width == static_cast<uint32_t>(expectedSize) && height == static_cast<uint32_t>(expectedSize));
    gui->destroy(plugin);
  }
  CLAPAdapterSetResizeOnOpen(0);
  gResizePlugin = nullptr;
  gResizeReply = 0;
  plugin->destroy(plugin);
  clap_entry.deinit();
}

void TestAudioPortsStateAndFactoryValidation()
{
  CHECK(clap_entry.init("/tmp/clapadaptertest.clap"));
  const auto* factory = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
  const auto* descriptor = factory->get_plugin_descriptor(factory, 0);
  clap_host_t host = MakeHost();

  clap_host_t incompatibleHost = host;
  incompatibleHost.clap_version = {0, 99, 0};

  CHECK(factory->create_plugin(factory, &host, nullptr) == nullptr);
  CHECK(factory->create_plugin(factory, &host, "com.stillwellaudio.wrong") == nullptr);
  CHECK(factory->create_plugin(factory, &incompatibleHost, descriptor->id) == nullptr);

  const clap_plugin_t* plugin = factory->create_plugin(factory, &host, descriptor->id);
  CHECK(plugin != nullptr);
  CHECK(plugin && plugin->init(plugin));

  const auto* gui = static_cast<const clap_plugin_gui_t*>(plugin->get_extension(plugin, CLAP_EXT_GUI));
  CHECK(gui != nullptr);

  auto initialWindow = TestParentWindow();
  CHECK(gui && gui->create(plugin, initialWindow.api, false));
  CHECK(gui && gui->set_parent(plugin, &initialWindow));
  gResizeRequests = 0;
  CLAPAdapterResetParentResizeCount();
  CHECK(TriggerCLAPAdapterEditorResize(125, 125));
  CHECK(gResizeRequests == 1);
  CHECK(gLastResizeWidth == 125);
  CHECK(gLastResizeHeight == 125);
  CHECK(gui && gui->set_size(plugin, 125, 125));
  CHECK(CLAPAdapterParentResizeCount() == 0);
  CHECK(gui && gui->set_size(plugin, 120, 120));
  CHECK(CLAPAdapterParentResizeCount() == 1);
  uint32_t editorWidth = 0;
  uint32_t editorHeight = 0;
  CHECK(gui && gui->get_size(plugin, &editorWidth, &editorHeight));
  CHECK(editorWidth == 120 && editorHeight == 120);
  CHECK(gui && gui->set_size(plugin, 125, 125));
  CHECK(CLAPAdapterParentResizeCount() == 2);
  CHECK(gui && gui->get_size(plugin, &editorWidth, &editorHeight));
  CHECK(editorWidth == 125 && editorHeight == 125);
  CHECK(gui && gui->set_size(plugin, 125, 125));
  CHECK(CLAPAdapterParentResizeCount() == 2);
  CHECK(gResizeRequests == 1);

#if defined OS_LINUX
  CHECK(gui && gui->is_api_supported(plugin, CLAP_WINDOW_API_X11, false));
  CHECK(gui && !gui->is_api_supported(plugin, CLAP_WINDOW_API_X11, true));
  CHECK(gui && !gui->is_api_supported(plugin, "wayland", false));
  CHECK(gui && !gui->is_api_supported(plugin, nullptr, false));
  CHECK(gui && gui->create(plugin, CLAP_WINDOW_API_X11, false));

  constexpr uint64_t kParent = UINT64_C(0x12345678abcdef01);
  clap_window_t window {};
  window.api = CLAP_WINDOW_API_X11;
  window.x11 = kParent;
  CHECK(gui && gui->set_parent(plugin, &window));
  CHECK(CLAPAdapterLastParent() == static_cast<uintptr_t>(kParent));
  CHECK(gui && gui->show(plugin));
  CHECK(gui && gui->hide(plugin));

  CLAPAdapterSetOpenWindowSucceeds(false);
  CHECK(gui && !gui->show(plugin));
  CLAPAdapterSetOpenWindowSucceeds(true);
  CHECK(gui && gui->show(plugin));
  CHECK(gui && gui->hide(plugin));
  if (gui)
    gui->destroy(plugin);
#endif

  const auto* params = static_cast<const clap_plugin_params_t*>(plugin->get_extension(plugin, CLAP_EXT_PARAMS));
  CHECK(params != nullptr);
  clap_param_info_t paramInfo {};
  CHECK(params && params->get_info(plugin, 0, &paramInfo));
  CHECK(params && params->get_info(plugin, 1, &paramInfo));
  CHECK(params && !params->get_info(plugin, 2, &paramInfo));
  double paramValue = 0.0;
  CHECK(params && !params->get_value(plugin, 2, &paramValue));

  char initialModeText[CLAP_NAME_SIZE] {};
  char roundTripModeText[CLAP_NAME_SIZE] {};
  double parsedModeValue = 0.0;
  CHECK(params && params->value_to_text(plugin, 1, 0.020202020202020204,
                                        initialModeText, sizeof(initialModeText)));
  CHECK(params && params->text_to_value(plugin, 1, initialModeText, &parsedModeValue));
  CHECK(params && params->value_to_text(plugin, 1, parsedModeValue,
                                        roundTripModeText, sizeof(roundTripModeText)));
  CHECK(std::strcmp(initialModeText, roundTripModeText) == 0);

  TriggerCLAPAdapterParamChange();
  CHECK(gCallbackRequests > 0);
  plugin->on_main_thread(plugin);
  CHECK(gFlushRequests > 0);

  clap_event_param_value_t validParam {{
    sizeof(clap_event_param_value_t), 0, CLAP_CORE_EVENT_SPACE_ID,
    CLAP_EVENT_PARAM_VALUE, 0}, 0, nullptr, -1, -1, -1, -1, 0.25};
  clap_event_param_value_t invalidParam = validParam;
  invalidParam.header.time = 4;
  invalidParam.param_id = CLAP_INVALID_ID;
  EventList inputEvents;
  inputEvents.events = {&invalidParam.header, &validParam.header};
  OutputEvents outputEvents;
  params->flush(plugin, &inputEvents.input, &outputEvents.output);
  CHECK(params->get_value(plugin, 0, &paramValue));
  CHECK(paramValue == 0.25);

  const auto* configs = static_cast<const clap_plugin_audio_ports_config_t*>(
    plugin->get_extension(plugin, CLAP_EXT_AUDIO_PORTS_CONFIG));
  CHECK(configs != nullptr);
  CHECK(configs && configs->count(plugin) == 2);

  clap_audio_ports_config_t effect {};
  CHECK(configs && configs->get(plugin, 0, &effect));
  CHECK(effect.input_port_count == 1);
  CHECK(effect.output_port_count == 1);
  CHECK(effect.has_main_input);
  CHECK(effect.has_main_output);
  CHECK(effect.main_input_channel_count == 1);
  CHECK(effect.main_output_channel_count == 1);

  clap_audio_ports_config_t instrument {};
  CHECK(configs && configs->get(plugin, 1, &instrument));
  CHECK(instrument.input_port_count == 0);
  CHECK(instrument.output_port_count == 1);
  CHECK(!instrument.has_main_input);
  CHECK(instrument.has_main_output);
  CHECK(instrument.main_input_channel_count == 0);
  CHECK(instrument.main_output_channel_count == 2);
  CHECK(configs && !configs->get(plugin, 2, &instrument));
  CHECK(configs && !configs->select(plugin, 2));

  const auto* latency = static_cast<const clap_plugin_latency_t*>(plugin->get_extension(plugin, CLAP_EXT_LATENCY));
  const auto* tail = static_cast<const clap_plugin_tail_t*>(plugin->get_extension(plugin, CLAP_EXT_TAIL));
  CHECK(latency && latency->get(plugin) == 64);
  CHECK(tail && tail->get(plugin) == 0);

  CHECK(plugin->activate(plugin, 48000.0, 1, 64));
  CHECK(plugin->start_processing(plugin));
  TriggerCLAPAdapterLatencyChange(128);
  plugin->on_main_thread(plugin);
  CHECK(gRestartRequests == 1);
  CHECK(latency && latency->get(plugin) == 64);
  CHECK(gLatencyChanges == 0);

  TriggerCLAPAdapterLatencyChange(256);
  plugin->on_main_thread(plugin);
  CHECK(gRestartRequests == 1);
  CHECK(latency && latency->get(plugin) == 64);

  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
  CHECK(plugin->activate(plugin, 48000.0, 1, 64));
  CHECK(latency && latency->get(plugin) == 256);
  CHECK(gLatencyChanges == 1);
  CHECK(plugin->start_processing(plugin));
  clap_process_t zeroFrames {};
  zeroFrames.frames_count = 0;
  zeroFrames.in_events = &inputEvents.input;
  zeroFrames.out_events = &outputEvents.output;
  CHECK(plugin->process(plugin, &zeroFrames) != CLAP_PROCESS_ERROR);
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);

  const auto* state = static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
  MemoryOutput saved;
  CHECK(state && state->save(plugin, &saved.stream));
  CHECK(!saved.bytes.empty());

  MemoryInput shortReads(saved.bytes, 3);
  CHECK(state && state->load(plugin, &shortReads.stream));
  CHECK(gRescanRequests > 0);

  const std::vector<uint8_t> emptyState;
  MemoryInput empty(emptyState, SIZE_MAX);
  CHECK(state && !state->load(plugin, &empty.stream));

  auto stateWithTrailingBytes = saved.bytes;
  stateWithTrailingBytes.push_back(0xff);
  MemoryInput trailingBytes(stateWithTrailingBytes, SIZE_MAX);
  CHECK(state && !state->load(plugin, &trailingBytes.stream));

  MemoryOutput shortWrite(1);
  CHECK(state && state->save(plugin, &shortWrite.stream));
  CHECK(shortWrite.bytes == saved.bytes);

  plugin->destroy(plugin);
  clap_entry.deinit();
}
}

int main(int argc, char** argv)
{
  TestFactoryPresets();
  TestFactoryPresets(true);
  if (argc == 2 && std::strcmp(argv[1], "--presets-only") == 0)
    return gFailures == 0 ? 0 : 1;
  TestEntryAndFactoryLifetime();
  TestGUISizeLifecycle();
  TestAudioPortsStateAndFactoryValidation();
  return gFailures == 0 ? 0 : 1;
}

/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

// The controller's side of the plugin window: setting the channel from the
// window, the status request between controller and processor, and the
// status texts. The window itself is tested in VSTOrgueTestEditorWin.

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "gobridge/GOBridgeEndpoint.h"
#include "pluginterfaces/gui/iplugview.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"

#include "VSTOrgueFakeServer.h"
#include "VSTOrgueIDs.h"
#include "VSTOrgueStateStream.h"
#include "VSTOrgueTestPlugin.h"
#include "check.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using Bytes = std::vector<uint8_t>;
using S = VSTOrgueSettings;
using Status = VSTOrgueSender::Status;

static void test_status_names() {
  CHECK_EQ(
    std::string(VSTOrgueSender::getStatusName(Status::NOT_CONNECTED)),
    std::string("Not connected"));
  CHECK_EQ(
    std::string(VSTOrgueSender::getStatusName(Status::CONNECTED)),
    std::string("Connected"));
  CHECK_EQ(
    std::string(VSTOrgueSender::getStatusName(Status::REFUSED)),
    std::string("Refused"));
  for (unsigned statusI = 0; statusI <= VSTOrgueSender::N_STATUS_STEPS;
       ++statusI)
    CHECK(
      VSTOrgueSender::statusFromNormalized(
        VSTOrgueSender::statusToNormalized(Status(statusI)))
      == Status(statusI));
  CHECK(VSTOrgueSender::statusFromNormalized(2.0) == Status::REFUSED);

  VSTOrgueTestPlugin plugin;
  String128 text;

  // the parameter shows the same texts
  plugin.o_controller->getParamStringByValue(
    VSTOrgueIDs::PARAM_STATUS,
    VSTOrgueSender::statusToNormalized(Status::VERSION_MISMATCH),
    text);
  CHECK(text[0] == 'V' && text[1] == 'e');
}

static void test_channel_from_editor() {
  VSTOrgueTestPlugin plugin;
  VSTOrgueController &controller = *plugin.o_controller;
  const auto &edits = plugin.o_handler->m_edits;
  const ParamValue value5 = S::toNormalized(S::CHANNEL, 5);

  CHECK_EQ(controller.GetChannel(), S::CHANNEL_FROM_HOST);
  controller.SetChannelFromEditor(5);
  CHECK_EQ(controller.GetChannel(), 5u);
  // the host is told, so that it passes the value on to the processor
  CHECK_EQ(edits.size(), 3u);
  CHECK(
    edits.size() == 3 && edits[0].m_kind == 'b'
    && edits[0].m_id == VSTOrgueIDs::PARAM_CHANNEL && edits[1].m_kind == 'p'
    && edits[1].m_value == value5 && edits[2].m_kind == 'e');
}

static void test_channel_names() {
  VSTOrgueTestPlugin plugin;
  String128 text;

  CHECK_EQ(VSTOrgueController::getChannelName(0), std::string("From host"));
  CHECK_EQ(VSTOrgueController::getChannelName(16), std::string("16"));
  plugin.o_controller->getParamStringByValue(
    VSTOrgueIDs::PARAM_CHANNEL, S::toNormalized(S::CHANNEL, 0), text);
  CHECK(text[0] == 'F' && text[1] == 'r');
  plugin.o_controller->getParamStringByValue(
    VSTOrgueIDs::PARAM_CHANNEL, S::toNormalized(S::CHANNEL, 12), text);
  CHECK(text[0] == '1' && text[1] == '2' && text[2] == 0);
}

/** The status the controller gets by asking the processor */
static Status ask_status(VSTOrgueController &controller) {
  controller.setParamNormalized(
    VSTOrgueIDs::PARAM_STATUS,
    VSTOrgueSender::statusToNormalized(Status::REFUSED)); // a marker
  controller.RequestStatus();
  return controller.GetStatus();
}

static void test_status_request() {
#ifndef _WIN32
  const std::string runtimeDir
    = std::filesystem::path(VSTOrgueFakeServer::makeEndpoint("controller"))
        .parent_path()
        .string();

  std::filesystem::create_directories(runtimeDir);
  setenv("XDG_RUNTIME_DIR", runtimeDir.c_str(), 1);
#endif

  const std::string endpoint = GOBridgeEndpoint::getDefaultName("");
  VSTOrgueFakeServer server(endpoint);
  VSTOrgueTestPlugin plugin;
  VSTOrgueController &controller = *plugin.o_controller;
  const auto deadline
    = std::chrono::steady_clock::now() + std::chrono::seconds(3);

  CHECK(server.IsListening());
  // inactive: the processor answers at once that it is not connected
  CHECK(ask_status(controller) == Status::NOT_CONNECTED);

  plugin.o_processor->setActive(true);
  while (ask_status(controller) != Status::CONNECTED
         && std::chrono::steady_clock::now() < deadline)
    server.Serve(20);
  CHECK(controller.GetStatus() == Status::CONNECTED);

  plugin.o_processor->setActive(false);
  CHECK(ask_status(controller) == Status::NOT_CONNECTED);
  VSTOrgueFakeServer::removeEndpoint(endpoint);
}

/** Runs one process block with no events and no parameter changes. */
static void process_block(VSTOrgueProcessor &processor) {
  ProcessData data;

  data.numSamples = 0;
  processor.process(data);
}

/** Runs one process block with a Note On on a host channel (0..15). */
static void play_note(
  VSTOrgueProcessor &processor, int16 pitch, int16 hostChannel) {
  EventList events;
  Event event = {};
  ProcessData data;

  event.type = Event::kNoteOnEvent;
  event.noteOn.channel = hostChannel;
  event.noteOn.pitch = pitch;
  event.noteOn.velocity = 1.0f;
  events.addEvent(event);
  data.numSamples = 0;
  data.inputEvents = &events;
  processor.process(data);
}

/**
 * The window's channel reaches GrandOrgue and the saved state even when
 * the host does not pass the edit on to the processor.
 * Before it, the notes keep the host's channel, which the window is told.
 */
static void test_channel_without_host_relay() {
#ifndef _WIN32
  const std::string runtimeDir
    = std::filesystem::path(VSTOrgueFakeServer::makeEndpoint("relay"))
        .parent_path()
        .string();

  std::filesystem::create_directories(runtimeDir);
  setenv("XDG_RUNTIME_DIR", runtimeDir.c_str(), 1);
#endif

  const std::string endpoint = GOBridgeEndpoint::getDefaultName("");
  VSTOrgueFakeServer server(endpoint);
  VSTOrgueTestPlugin plugin;
  VSTOrgueProcessor &processor = *plugin.o_processor;
  ProcessSetup setup = {kRealtime, kSample32, 256, 48000.0};
  IPtr<MemoryStream> oState = owned(new MemoryStream());
  VSTOrgueSettings saved;
  int64 position = 0;

  CHECK(server.IsListening());
  processor.setupProcessing(setup);
  processor.setActive(true);
  process_block(processor);
  server.Serve(200);
  CHECK_EQ(server.GetHellos().size(), 1u);
  CHECK_EQ(plugin.o_controller->GetHostChannel(), 0u); // no note yet

  // from the host by default: the window learns the host's channel
  play_note(processor, 60, 6);
  server.Serve(100);
  CHECK(server.GetMidi() == std::vector<Bytes>({{0x96, 60, 127}}));
  plugin.o_controller->RequestStatus();
  CHECK_EQ(plugin.o_controller->GetHostChannel(), 7u);

  // the host records the edit (the handler) but never passes it on
  plugin.o_controller->SetChannelFromEditor(3);
  process_block(processor);
  play_note(processor, 62, 6);
  server.Serve(100);
  CHECK(
    !server.GetMidi().empty()
    && server.GetMidi().back() == Bytes({0x92, 62, 127}));
  CHECK_EQ(server.GetNResets(), 1u); // the held note of channel 7 released
  CHECK_EQ(server.GetHellos().size(), 1u); // without reconnecting

  // and the project saves the new channel
  CHECK(processor.getState(oState) == kResultOk);
  oState->seek(0, IBStream::kIBSeekSet, &position);
  CHECK(VSTOrgueStateStream::read(oState, saved) == kResultOk);
  CHECK_EQ(saved.GetChannel(), 3u);
  processor.setActive(false);
  VSTOrgueFakeServer::removeEndpoint(endpoint);
}

/** A stream that claims to have read a wrong number of bytes */
class WrongCountStream : public MemoryStream {
private:
  const int32 m_NClaimed;

public:
  explicit WrongCountStream(int32 nClaimed) : m_NClaimed(nClaimed) {}

  tresult PLUGIN_API read(void *pBuffer, int32 nBytes, int32 *pNRead) override {
    const tresult result = MemoryStream::read(pBuffer, nBytes, pNRead);

    if (pNRead)
      *pNRead = m_NClaimed;
    return result;
  }
};

static void test_wrong_state_size() {
  for (int32 nClaimed : {-1, 257}) {
    IPtr<WrongCountStream> oStream = owned(new WrongCountStream(nClaimed));
    VSTOrgueSettings settings;
    int64 position = 0;

    CHECK(VSTOrgueStateStream::write(settings, oStream) == kResultOk);
    oStream->seek(0, IBStream::kIBSeekSet, &position);
    CHECK(VSTOrgueStateStream::read(oStream, settings) != kResultOk);
  }
}

static void test_unrelated_messages() {
  VSTOrgueTestPlugin plugin;
  VSTOrgueController &controller = *plugin.o_controller;
  IMessage *pMessage = nullptr;
  TUID messageIid;

  IMessage::iid.toTUID(messageIid);
  plugin.o_host->createInstance(
    messageIid, messageIid, reinterpret_cast<void **>(&pMessage));

  IPtr<IMessage> oMessage = owned(pMessage);

  CHECK(oMessage);
  if (oMessage) {
    // the status message without its attribute changes nothing
    oMessage->setMessageID(VSTOrgueIDs::MSG_STATUS);
    controller.setParamNormalized(
      VSTOrgueIDs::PARAM_STATUS,
      VSTOrgueSender::statusToNormalized(Status::CONNECTED));
    controller.notify(oMessage);
    CHECK(controller.GetStatus() == Status::CONNECTED);
    // an out of range status is clamped
    oMessage->getAttributes()->setInt(VSTOrgueIDs::STATUS_ATTRIBUTE, 99);
    CHECK(controller.notify(oMessage) == kResultOk);
    CHECK(controller.GetStatus() == Status::REFUSED);
  }
  CHECK(controller.notify(nullptr) != kResultOk);
}

static void test_no_window_off_windows() {
  VSTOrgueTestPlugin plugin;
  IPlugView *pView = plugin.o_controller->createView("not-an-editor");

  CHECK(!pView);
#ifndef _WIN32
  CHECK(!plugin.o_controller->createView(ViewType::kEditor));
#endif
}

int main() {
  test_status_names();
  test_channel_from_editor();
  test_channel_names();
  test_status_request();
  test_channel_without_host_relay();
  test_wrong_state_size();
  test_unrelated_messages();
  test_no_window_off_windows();
  return check_result();
}

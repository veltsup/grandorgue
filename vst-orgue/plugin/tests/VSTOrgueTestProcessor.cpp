/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

// Runs VSTOrgueProcessor the way a host does - activation, process blocks
// with note events, parameter changes, transport and offline export - with
// a fake GrandOrgue listening at the plugin's default endpoint.

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "base/source/fobject.h"
#include "gobridge/GOBridgeEndpoint.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"

#include "VSTOrgueFakeServer.h"
#include "VSTOrgueIDs.h"
#include "VSTOrgueProcessor.h"
#include "VSTOrgueStateStream.h"
#include "check.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using Bytes = VSTOrgueFakeServer::Bytes;
using Clock = std::chrono::steady_clock;

static constexpr int32 BLOCK_SIZE = 256;
static constexpr double SAMPLE_RATE = 48000.0;

/** Plays the host's part for one processor. */
class TestHost {
private:
  float m_left[BLOCK_SIZE];
  float m_right[BLOCK_SIZE];
  float *m_channels[2] = {m_left, m_right};

public:
  IPtr<VSTOrgueProcessor> m_processor = owned(new VSTOrgueProcessor());
  EventList m_events;
  ParameterChanges m_InParams{8};
  ParameterChanges m_OutParams{8};
  ProcessContext m_context = {};
  /** The last status the processor reported, -1 if none */
  int m_status = -1;

  void Setup(int32 processMode) {
    ProcessSetup setup = {processMode, kSample32, BLOCK_SIZE, SAMPLE_RATE};

    m_processor->setupProcessing(setup);
  }

  void Process() {
    AudioBusBuffers bus;
    ProcessData data;

    bus.numChannels = 2;
    bus.channelBuffers32 = m_channels;
    data.numSamples = BLOCK_SIZE;
    data.symbolicSampleSize = kSample32;
    data.numOutputs = 1;
    data.outputs = &bus;
    data.inputEvents = &m_events;
    data.inputParameterChanges = &m_InParams;
    data.outputParameterChanges = &m_OutParams;
    data.processContext = &m_context;
    m_processor->process(data);
    ReadStatus();
    m_events.clear();
    m_InParams.clearQueue();
    m_OutParams.clearQueue();
  }

  void ReadStatus() {
    for (int32 n = m_OutParams.getParameterCount(), i = 0; i < n; i++) {
      IParamValueQueue *pQueue = m_OutParams.getParameterData(i);
      int32 offset = 0;
      ParamValue value = 0;

      if (
        pQueue->getParameterId() == VSTOrgueIDs::PARAM_STATUS
        && pQueue->getPoint(pQueue->getPointCount() - 1, offset, value)
          == kResultOk)
        m_status = int(VSTOrgueSender::statusFromNormalized(value));
    }
  }

  /** Processes blocks while the server serves, until the status is seen. */
  bool WaitStatus(VSTOrgueFakeServer &server, VSTOrgueSender::Status status) {
    const auto deadline = Clock::now() + std::chrono::seconds(3);

    while (m_status != int(status) && Clock::now() < deadline) {
      server.Serve(10);
      Process();
    }
    return m_status == int(status);
  }

  void AddNote(
    bool isOn,
    int16 pitch,
    float velocity,
    int32 sampleOffset,
    int16 channel = 0) {
    Event event = {};

    event.sampleOffset = sampleOffset;
    event.type = isOn ? Event::kNoteOnEvent : Event::kNoteOffEvent;
    if (isOn) {
      event.noteOn.channel = channel;
      event.noteOn.pitch = pitch;
      event.noteOn.velocity = velocity;
    } else {
      event.noteOff.channel = channel;
      event.noteOff.pitch = pitch;
    }
    m_events.addEvent(event);
  }

  void SetParameter(ParamID id, ParamValue value) {
    int32 queueIndex = 0;
    int32 pointIndex = 0;

    m_InParams.addParameterData(id, queueIndex)->addPoint(0, value, pointIndex);
  }
};

/** Points the plugin's default endpoint to a private place for the test. */
static std::string make_default_endpoint() {
#ifndef _WIN32
  const std::string runtimeDir
    = std::filesystem::path(VSTOrgueFakeServer::makeEndpoint("processor"))
        .parent_path()
        .string();

  std::filesystem::create_directories(runtimeDir);
  setenv("XDG_RUNTIME_DIR", runtimeDir.c_str(), 1);
#endif
  return GOBridgeEndpoint::getDefaultName("");
}

static void test_processor() {
  const std::string endpoint = make_default_endpoint();
  VSTOrgueFakeServer server(endpoint);
  TestHost host;
  VSTOrgueProcessor &processor = *host.m_processor;

  CHECK(server.IsListening());
  CHECK(processor.initialize(nullptr) == kResultOk);
  host.Setup(kRealtime);
  host.Process();
  CHECK_EQ(host.m_status, int(VSTOrgueSender::Status::NOT_CONNECTED));
  CHECK(server.GetHellos().empty()); // nothing before activation

  // activation connects
  processor.setActive(true);
  processor.setProcessing(true);
  CHECK(host.WaitStatus(server, VSTOrgueSender::Status::CONNECTED));
  CHECK_EQ(server.GetHellos().size(), 1u);

  // notes arrive in order, on the host's channels by default
  host.m_context.state = ProcessContext::kPlaying;
  host.AddNote(true, 60, 0.5f, 0);
  host.AddNote(false, 60, 0.0f, 128);
  host.AddNote(true, 36, 0.5f, 200, 2);
  host.AddNote(false, 36, 0.0f, 300, 2);
  host.AddNote(true, 37, 0.5f, 300, 99); // a bad channel: channel 1
  host.Process();
  server.Serve(100);
  CHECK(
    server.GetMidi()
    == std::vector<Bytes>(
      {{0x90, 60, 64},
       {0x80, 60, 0},
       {0x92, 36, 64},
       {0x82, 36, 0},
       {0x90, 37, 64}}));

  // a channel change releases the held notes, without reconnecting
  const unsigned nResets = server.GetNResets();

  host.SetParameter(
    VSTOrgueIDs::PARAM_CHANNEL,
    VSTOrgueSettings::toNormalized(VSTOrgueSettings::CHANNEL, 5));
  host.Process();
  server.Serve(150);
  host.Process();
  CHECK_EQ(server.GetHellos().size(), 1u);
  CHECK_EQ(server.GetNResets(), nResets + 1);
  host.AddNote(true, 62, 1.0f, 0, 2);
  host.Process();
  server.Serve(100);
  CHECK(
    !server.GetMidi().empty()
    && server.GetMidi().back() == Bytes({0x94, 62, 127}));

  // stopping playback releases the notes
  const unsigned nResetsBeforeStop = server.GetNResets();

  host.m_context.state = 0;
  host.Process();
  server.Serve(100);
  CHECK_EQ(server.GetNResets(), nResetsBeforeStop + 1);

  // deactivation releases the notes and closes the connection
  processor.setProcessing(false);
  processor.setActive(false);
  server.Serve(100);
  CHECK(server.GetNResets() >= nResetsBeforeStop + 2);

  // an offline export sends nothing
  const size_t nMidi = server.GetMidi().size();

  host.Setup(kOffline);
  processor.setActive(true);
  processor.setProcessing(true);
  CHECK(host.WaitStatus(server, VSTOrgueSender::Status::CONNECTED));
  host.AddNote(true, 64, 1.0f, 0);
  host.Process();
  server.Serve(100);
  CHECK_EQ(server.GetMidi().size(), nMidi);
  processor.setProcessing(false);
  processor.setActive(false);
  processor.terminate();
  VSTOrgueFakeServer::removeEndpoint(endpoint);
}

static void test_state_round_trip() {
  TestHost source;
  TestHost target;
  IPtr<MemoryStream> oStream = owned(new MemoryStream());
  int64 position = 0;

  source.m_processor->initialize(nullptr);
  source.SetParameter(
    VSTOrgueIDs::PARAM_DELAY_MS,
    VSTOrgueSettings::toNormalized(VSTOrgueSettings::DELAY_MS, 120));
  source.Process();
  CHECK(source.m_processor->getState(oStream) == kResultOk);
  oStream->seek(0, IBStream::kIBSeekSet, &position);
  target.m_processor->initialize(nullptr);
  CHECK(target.m_processor->setState(oStream) == kResultOk);

  IPtr<MemoryStream> oCopy = owned(new MemoryStream());
  VSTOrgueSettings settings;

  target.m_processor->getState(oCopy);
  oCopy->seek(0, IBStream::kIBSeekSet, &position);
  CHECK(VSTOrgueStateStream::read(oCopy, settings) == kResultOk);
  CHECK_EQ(settings.GetDelayMs(), 120);
  source.m_processor->terminate();
  target.m_processor->terminate();
}

int main() {
  test_processor();
  test_state_round_trip();
  return check_result();
}

/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include "VSTOrgueSender.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "gobridge/GOBridgeFrameCodec.h"
#include "gobridge/GOBridgeTransport.h"

using namespace GOBridgeProtocol;

static constexpr unsigned READ_BUFFER_SIZE = 128;
static constexpr unsigned HANDSHAKE_POLL_MS = 20;

static const char *const STATUS_NAMES[VSTOrgueSender::N_STATUS_STEPS + 1]
  = {"Not connected", "Connected", "Version mismatch", "Refused"};

int64_t VSTOrgueSender::nowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
           std::chrono::steady_clock::now().time_since_epoch())
    .count();
}

const char *VSTOrgueSender::getStatusName(Status status) {
  return STATUS_NAMES[std::min(unsigned(status), N_STATUS_STEPS)];
}

double VSTOrgueSender::statusToNormalized(Status status) {
  return double(status) / N_STATUS_STEPS;
}

VSTOrgueSender::Status VSTOrgueSender::statusFromNormalized(double normalized) {
  return Status(std::lround(std::clamp(normalized, 0.0, 1.0) * N_STATUS_STEPS));
}

VSTOrgueSender::VSTOrgueSender(Options options)
  : m_options(std::move(options)) {}

VSTOrgueSender::~VSTOrgueSender() { Stop(); }

void VSTOrgueSender::Start() {
  if (!m_thread.joinable()) {
    m_IsStopping = false;
    m_thread = std::thread([this]() { Run(); });
  }
}

void VSTOrgueSender::Stop() {
  m_IsStopping = true;
  if (m_thread.joinable())
    m_thread.join();
}

void VSTOrgueSender::Run() {
  while (!m_IsStopping) {
    Cycle(nowUs());
    std::this_thread::sleep_for(std::chrono::milliseconds(m_options.m_PollMs));
  }
  Disconnect();
  m_status = Status::NOT_CONNECTED;
}

void VSTOrgueSender::Cycle(int64_t nowUs) {
  const InstanceMode mode = m_mode;
  const int64_t delayUs = m_DelayUs;
  VSTOrgueEvent event;

  if (o_stream && mode != m_ConnectedMode) {
    Disconnect(); // the mode is part of the handshake
    m_NextAttemptUs = nowUs;
  }
  if (!o_stream && nowUs >= m_NextAttemptUs) {
    Connect(mode);
    if (!o_stream)
      m_NextAttemptUs = nowUs + int64_t(m_options.m_RetryMs) * 1000;
  }
  m_frames.clear();
  if (m_IsResetRequested.exchange(false) && o_stream)
    GOBridgeFrameEncoder::appendReset(m_frames);
  // without a connection every event is due: it is dropped
  while (m_ring.Peek(event)
         && (!o_stream || event.m_TimeUs + delayUs <= nowUs)) {
    if (o_stream)
      GOBridgeFrameEncoder::appendMidi(
        event.m_message, MIDI_MESSAGE_SIZE, m_frames);
    m_ring.Drop();
  }
  if (
    o_stream && !m_frames.empty()
    && !o_stream->Write(m_frames.data(), m_frames.size())) {
    o_stream.reset();
    m_status = Status::NOT_CONNECTED;
  }
  CheckClosed();
}

void VSTOrgueSender::Connect(InstanceMode mode) {
  std::unique_ptr<GOBridgeStream> oStream
    = GOBridgeStream::connect(m_options.m_EndpointName);
  GOBridgeHello hello;
  GOBridgeWelcome welcome;
  GOBridgeFrameDecoder decoder;
  std::vector<GOBridgeFrame> frames;
  std::vector<uint8_t> bytes;
  const int64_t deadlineUs = nowUs() + int64_t(HANDSHAKE_TIMEOUT_MS) * 1000;
  bool isOpen = bool(oStream);

  hello.m_mode = mode;
  hello.m_InstanceName = m_options.m_InstanceName;
  GOBridgeFrameEncoder::appendHello(hello, bytes);
  isOpen = isOpen && oStream->Write(bytes.data(), bytes.size());
  while (isOpen && frames.empty() && nowUs() < deadlineUs && !m_IsStopping) {
    uint8_t buffer[READ_BUFFER_SIZE];

    oStream->WaitReadable(HANDSHAKE_POLL_MS);

    const int nRead = oStream->Read(sizeof(buffer), buffer);

    isOpen = nRead >= 0 && decoder.Feed(buffer, nRead > 0 ? nRead : 0, frames);
  }

  const bool hasWelcome = isOpen && !frames.empty()
    && GOBridgeFrameDecoder::parseWelcome(frames[0], welcome);

  if (hasWelcome && welcome.m_result == WelcomeResult::OK) {
    o_stream = std::move(oStream);
    m_ConnectedMode = mode;
    m_status = Status::CONNECTED;
  } else if (hasWelcome && welcome.m_result == WelcomeResult::VERSION_MISMATCH)
    m_status = Status::VERSION_MISMATCH;
  else if (hasWelcome)
    m_status = Status::REFUSED;
  else
    m_status = Status::NOT_CONNECTED;
}

void VSTOrgueSender::Disconnect() {
  if (o_stream) {
    std::vector<uint8_t> bytes;

    GOBridgeFrameEncoder::appendReset(bytes);
    o_stream->Write(bytes.data(), bytes.size());
    o_stream.reset();
  }
  m_status = Status::NOT_CONNECTED;
}

void VSTOrgueSender::CheckClosed() {
  uint8_t buffer[READ_BUFFER_SIZE];

  // GrandOrgue sends nothing after WELCOME; reading notices a close
  if (o_stream && o_stream->Read(sizeof(buffer), buffer) < 0) {
    o_stream.reset();
    m_status = Status::NOT_CONNECTED;
  }
}

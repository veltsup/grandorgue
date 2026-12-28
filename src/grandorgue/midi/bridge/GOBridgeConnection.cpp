/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOBridgeConnection.h"

#include <utility>

using namespace GOBridgeProtocol;

static constexpr uint8_t STATUS_NOTE_OFF = 0x80;
static constexpr uint8_t STATUS_NOTE_ON = 0x90;

GOBridgeConnection::GOBridgeConnection(DeliverFunction fDeliver, uint64_t nowMs)
  : f_deliver(std::move(fDeliver)),
    m_HandshakeDeadlineMs(nowMs + HANDSHAKE_TIMEOUT_MS) {}

void GOBridgeConnection::ProcessBytes(
  const uint8_t *pBytes,
  unsigned nBytes,
  bool isAccepting,
  const std::string &serverName,
  std::vector<uint8_t> &ioReply) {
  if (!IsClosed()) {
    const bool isStreamOk = m_decoder.Feed(pBytes, nBytes, m_frames);

    for (const GOBridgeFrame &frame : m_frames)
      if (m_state == State::AWAITING_HELLO)
        ProcessHello(frame, isAccepting, serverName, ioReply);
      else if (m_state == State::ACTIVE)
        ProcessActiveFrame(frame);
    m_frames.clear();
    if (!isStreamOk)
      Close();
  }
}

void GOBridgeConnection::ProcessHello(
  const GOBridgeFrame &frame,
  bool isAccepting,
  const std::string &serverName,
  std::vector<uint8_t> &ioReply) {
  GOBridgeHello hello;
  GOBridgeWelcome welcome;

  welcome.m_ServerName = serverName;
  if (!GOBridgeFrameDecoder::parseHello(frame, hello))
    welcome.m_result = WelcomeResult::BAD_HELLO;
  else if (hello.m_version != VERSION)
    welcome.m_result = WelcomeResult::VERSION_MISMATCH;
  else if (!isAccepting)
    welcome.m_result = WelcomeResult::TOO_MANY_CONNECTIONS;
  GOBridgeFrameEncoder::appendWelcome(welcome, ioReply);
  if (welcome.m_result == WelcomeResult::OK) {
    m_hello = hello;
    m_state = State::ACTIVE;
  } else
    Close();
}

void GOBridgeConnection::ProcessActiveFrame(const GOBridgeFrame &frame) {
  uint8_t message[MIDI_MESSAGE_SIZE];

  switch (frame.m_type) {
  case FrameType::MIDI:
    // a message GrandOrgue does not accept is dropped, not fatal
    if (GOBridgeFrameDecoder::parseMidi(frame, message))
      DeliverMidi(message);
    break;
  case FrameType::RESET:
    ReleaseHeldNotes();
    break;
  case FrameType::STATUS:
    break;
  case FrameType::HELLO:
  case FrameType::WELCOME:
    Close(); // only one HELLO, and WELCOME goes the other way
    break;
  }
}

void GOBridgeConnection::DeliverMidi(const uint8_t *pBytes) {
  const uint8_t kind = pBytes[0] & 0xF0;
  const unsigned bitI = (pBytes[0] & 0x0F) * N_NOTES + pBytes[1];

  if (kind == STATUS_NOTE_ON && pBytes[2] > 0)
    m_HeldNotes.set(bitI);
  else if (kind == STATUS_NOTE_ON || kind == STATUS_NOTE_OFF)
    m_HeldNotes.reset(bitI);
  f_deliver(pBytes);
}

void GOBridgeConnection::ReleaseHeldNotes() {
  for (unsigned channelI = 0; channelI < N_CHANNELS; ++channelI)
    for (unsigned noteI = 0; noteI < N_NOTES; ++noteI)
      if (m_HeldNotes.test(channelI * N_NOTES + noteI)) {
        const uint8_t message[MIDI_MESSAGE_SIZE] = {
          static_cast<uint8_t>(STATUS_NOTE_OFF | channelI),
          static_cast<uint8_t>(noteI),
          0};

        f_deliver(message);
      }
  m_HeldNotes.reset();
}

void GOBridgeConnection::CheckTimeout(uint64_t nowMs) {
  if (m_state == State::AWAITING_HELLO && nowMs >= m_HandshakeDeadlineMs)
    Close();
}

void GOBridgeConnection::Close() {
  if (m_state == State::ACTIVE)
    ReleaseHeldNotes();
  m_state = State::CLOSED;
}

bool GOBridgeConnection::IsControlMode() const {
  return IsActive() && m_hello.m_mode == InstanceMode::CONTROL;
}

/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

#include "gobridge/GOBridgeFrameCodec.h"

using namespace GOBridgeProtocol;

namespace {

constexpr unsigned VERSION_PREFIX_SIZE = 4 + 2; // magic + version
constexpr unsigned WELCOME_MIN_SIZE = 2 + 1;    // version + result

unsigned read_u16(const uint8_t *p) {
  return static_cast<unsigned>(p[0]) | (static_cast<unsigned>(p[1]) << 8);
}

uint32_t read_u32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8)
    | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void append_u16(unsigned value, std::vector<uint8_t> &ioBuffer) {
  ioBuffer.push_back(static_cast<uint8_t>(value & 0xFF));
  ioBuffer.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

void append_u32(uint32_t value, std::vector<uint8_t> &ioBuffer) {
  for (unsigned byteI = 0; byteI < 4; ++byteI)
    ioBuffer.push_back(static_cast<uint8_t>((value >> (8 * byteI)) & 0xFF));
}

void append_header(
  FrameType type, unsigned payloadLength, std::vector<uint8_t> &ioBuffer) {
  ioBuffer.push_back(static_cast<uint8_t>(type));
  ioBuffer.push_back(0);
  append_u16(payloadLength, ioBuffer);
}

/** Appends a name as exactly NAME_LENGTH bytes, NUL-padded. */
void append_name(const std::string &name, std::vector<uint8_t> &ioBuffer) {
  const std::string truncated
    = GOBridgeFrameEncoder::truncateUtf8(name, NAME_LENGTH);

  ioBuffer.insert(ioBuffer.end(), truncated.begin(), truncated.end());
  ioBuffer.insert(ioBuffer.end(), NAME_LENGTH - truncated.size(), 0);
}

/** Reads a NUL-padded name field of up to nBytes bytes. */
std::string read_name(const uint8_t *p, unsigned nBytes) {
  unsigned length = 0;

  while (length < nBytes && p[length] != 0)
    ++length;
  return std::string(reinterpret_cast<const char *>(p), length);
}

/** @return whether a payload length is allowed for a frame type */
bool is_valid_payload_length(FrameType type, unsigned payloadLength) {
  bool isValid = payloadLength <= MAX_PAYLOAD;

  switch (type) {
  case FrameType::HELLO:
    isValid = isValid && payloadLength >= VERSION_PREFIX_SIZE;
    break;
  case FrameType::WELCOME:
    isValid = isValid && payloadLength >= WELCOME_MIN_SIZE;
    break;
  case FrameType::MIDI:
    isValid = payloadLength == MIDI_PAYLOAD_SIZE;
    break;
  case FrameType::RESET:
    isValid = payloadLength == 0;
    break;
  case FrameType::STATUS:
    break;
  }
  return isValid;
}

} // namespace

bool GOBridgeFrameDecoder::Feed(
  const uint8_t *pBytes,
  unsigned nBytes,
  std::vector<GOBridgeFrame> &ioFrames) {
  if (!m_IsBroken && nBytes) {
    size_t pos = 0;
    bool isFrameComplete = true;

    m_pending.insert(m_pending.end(), pBytes, pBytes + nBytes);
    while (!m_IsBroken && isFrameComplete
           && m_pending.size() - pos >= HEADER_SIZE) {
      const uint8_t *pHeader = m_pending.data() + pos;
      const uint8_t rawType = pHeader[0];
      const unsigned payloadLength = read_u16(pHeader + 2);

      if (
        !isKnownFrameType(rawType) || pHeader[1] != 0
        || !is_valid_payload_length(
          static_cast<FrameType>(rawType), payloadLength))
        m_IsBroken = true;
      else if (m_pending.size() - pos - HEADER_SIZE < payloadLength)
        isFrameComplete = false;
      else {
        const uint8_t *pPayload = pHeader + HEADER_SIZE;
        GOBridgeFrame frame;

        frame.m_type = static_cast<FrameType>(rawType);
        frame.m_payload.assign(pPayload, pPayload + payloadLength);
        ioFrames.push_back(std::move(frame));
        pos += HEADER_SIZE + payloadLength;
      }
    }
    if (m_IsBroken)
      m_pending.clear();
    else
      m_pending.erase(m_pending.begin(), m_pending.begin() + pos);
  }
  return !m_IsBroken;
}

bool GOBridgeFrameDecoder::parseHello(
  const GOBridgeFrame &frame, GOBridgeHello &outHello) {
  const std::vector<uint8_t> &payload = frame.m_payload;
  const uint8_t *p = payload.data();
  bool isValid = frame.m_type == FrameType::HELLO
    && payload.size() >= VERSION_PREFIX_SIZE && read_u32(p) == MAGIC;

  if (isValid) {
    outHello = GOBridgeHello();
    outHello.m_version = read_u16(p + 4);
    // a HELLO of this version must be complete before its fields are read
    isValid
      = outHello.m_version != VERSION || payload.size() == HELLO_PAYLOAD_SIZE;
    if (isValid && outHello.m_version == VERSION) {
      const uint8_t reserved = p[6];
      const uint8_t mode = p[7];

      isValid
        = reserved == 0 && mode <= static_cast<uint8_t>(InstanceMode::CONTROL);
      if (isValid) {
        outHello.m_mode = static_cast<InstanceMode>(mode);
        outHello.m_InstanceName = read_name(p + 8, NAME_LENGTH);
      }
    }
  }
  return isValid;
}

bool GOBridgeFrameDecoder::parseWelcome(
  const GOBridgeFrame &frame, GOBridgeWelcome &outWelcome) {
  const std::vector<uint8_t> &payload = frame.m_payload;
  const uint8_t *p = payload.data();
  const bool isValid = frame.m_type == FrameType::WELCOME
    && payload.size() >= WELCOME_MIN_SIZE
    && p[2] <= static_cast<uint8_t>(WelcomeResult::BAD_HELLO);

  if (isValid) {
    outWelcome = GOBridgeWelcome();
    outWelcome.m_version = read_u16(p);
    outWelcome.m_result = static_cast<WelcomeResult>(p[2]);
    if (payload.size() > 4)
      outWelcome.m_ServerName = read_name(p + 4, payload.size() - 4);
  }
  return isValid;
}

bool GOBridgeFrameDecoder::parseMidi(
  const GOBridgeFrame &frame, uint8_t outBytes[MIDI_MESSAGE_SIZE]) {
  const std::vector<uint8_t> &payload = frame.m_payload;
  const bool isValid = frame.m_type == FrameType::MIDI
    && payload.size() == MIDI_PAYLOAD_SIZE
    && isAllowedMidiMessage(payload.data() + 1, payload[0]);

  if (isValid)
    for (unsigned byteI = 0; byteI < MIDI_MESSAGE_SIZE; ++byteI)
      outBytes[byteI] = payload[1 + byteI];
  return isValid;
}

void GOBridgeFrameEncoder::appendHello(
  const GOBridgeHello &hello, std::vector<uint8_t> &ioBuffer) {
  append_header(FrameType::HELLO, HELLO_PAYLOAD_SIZE, ioBuffer);
  append_u32(MAGIC, ioBuffer);
  append_u16(hello.m_version, ioBuffer);
  ioBuffer.push_back(0); // reserved; the instance's channel in version 1
  ioBuffer.push_back(static_cast<uint8_t>(hello.m_mode));
  append_name(hello.m_InstanceName, ioBuffer);
}

void GOBridgeFrameEncoder::appendWelcome(
  const GOBridgeWelcome &welcome, std::vector<uint8_t> &ioBuffer) {
  append_header(FrameType::WELCOME, WELCOME_PAYLOAD_SIZE, ioBuffer);
  append_u16(welcome.m_version, ioBuffer);
  ioBuffer.push_back(static_cast<uint8_t>(welcome.m_result));
  ioBuffer.push_back(0);
  append_name(welcome.m_ServerName, ioBuffer);
}

void GOBridgeFrameEncoder::appendMidi(
  const uint8_t *pBytes, unsigned nBytes, std::vector<uint8_t> &ioBuffer) {
  append_header(FrameType::MIDI, MIDI_PAYLOAD_SIZE, ioBuffer);
  ioBuffer.push_back(static_cast<uint8_t>(nBytes));
  for (unsigned byteI = 0; byteI < MIDI_MESSAGE_SIZE; ++byteI)
    ioBuffer.push_back(byteI < nBytes ? pBytes[byteI] : 0);
}

void GOBridgeFrameEncoder::appendReset(std::vector<uint8_t> &ioBuffer) {
  append_header(FrameType::RESET, 0, ioBuffer);
}

std::string GOBridgeFrameEncoder::truncateUtf8(
  const std::string &text, unsigned maxBytes) {
  size_t length = text.size();

  if (length > maxBytes) {
    length = maxBytes;
    // step back over continuation bytes (10xxxxxx) to a character start
    while (length > 0 && (static_cast<uint8_t>(text[length]) & 0xC0) == 0x80)
      --length;
  }
  return text.substr(0, length);
}

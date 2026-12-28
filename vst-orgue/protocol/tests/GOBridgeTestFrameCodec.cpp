/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

#include <cstdint>
#include <string>
#include <vector>

#include "gobridge/GOBridgeFrameCodec.h"

#include "check.h"

using namespace GOBridgeProtocol;

static void test_allowed_midi_messages() {
  const uint8_t noteOn[] = {0x91, 0x3C, 0x64};
  const uint8_t noteOff[] = {0x80, 0x3C, 0x00};
  const uint8_t controlChange[] = {0xBF, 0x66, 0x7F};
  const uint8_t programChange[] = {0xC0, 0x01, 0x00};
  const uint8_t sysEx[] = {0xF0, 0x7D, 0xF7};
  const uint8_t dataStatus[] = {0x7F, 0x3C, 0x64};
  const uint8_t badData1[] = {0x90, 0x80, 0x64};
  const uint8_t badData2[] = {0x90, 0x3C, 0x80};

  CHECK(isAllowedMidiMessage(noteOn, 3));
  CHECK(isAllowedMidiMessage(noteOff, 3));
  CHECK(isAllowedMidiMessage(controlChange, 3));
  CHECK(!isAllowedMidiMessage(programChange, 3));
  CHECK(!isAllowedMidiMessage(sysEx, 3));
  CHECK(!isAllowedMidiMessage(dataStatus, 3));
  CHECK(!isAllowedMidiMessage(badData1, 3));
  CHECK(!isAllowedMidiMessage(badData2, 3));
  CHECK(!isAllowedMidiMessage(noteOn, 2));
  CHECK(!isAllowedMidiMessage(nullptr, 3));
}

static void test_known_frame_types() {
  CHECK(!isKnownFrameType(0));
  for (uint8_t type = 1; type <= 5; ++type)
    CHECK(isKnownFrameType(type));
  CHECK(!isKnownFrameType(6));
  CHECK(!isKnownFrameType(0xFF));
}

static void test_midi_frame_bytes() {
  const uint8_t noteOn[] = {0x91, 0x3C, 0x64};
  const std::vector<uint8_t> expected
    = {0x03, 0x00, 0x04, 0x00, 0x03, 0x91, 0x3C, 0x64};
  std::vector<uint8_t> buffer;

  GOBridgeFrameEncoder::appendMidi(noteOn, 3, buffer);
  CHECK(buffer == expected);
}

static void test_hello_round_trip() {
  GOBridgeHello hello;
  std::vector<uint8_t> buffer;
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;
  GOBridgeHello parsed;

  hello.m_mode = InstanceMode::CONTROL;
  hello.m_InstanceName = "Manual I";
  GOBridgeFrameEncoder::appendHello(hello, buffer);
  CHECK_EQ(buffer.size(), HEADER_SIZE + HELLO_PAYLOAD_SIZE);
  CHECK(decoder.Feed(buffer.data(), buffer.size(), frames));
  CHECK_EQ(frames.size(), 1u);
  CHECK(GOBridgeFrameDecoder::parseHello(frames[0], parsed));
  CHECK_EQ(parsed.m_version, VERSION);
  CHECK_EQ(buffer[HEADER_SIZE + 6], 0); // reserved
  CHECK_EQ(parsed.m_mode, InstanceMode::CONTROL);
  CHECK_EQ(parsed.m_InstanceName, std::string("Manual I"));
}

static void test_hello_validation() {
  GOBridgeHello hello;
  std::vector<uint8_t> buffer;
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;
  GOBridgeHello parsed;

  GOBridgeFrameEncoder::appendHello(hello, buffer);
  decoder.Feed(buffer.data(), buffer.size(), frames);

  GOBridgeFrame frame = frames[0];

  frame.m_payload[0] ^= 0xFF; // wrong magic
  CHECK(!GOBridgeFrameDecoder::parseHello(frame, parsed));

  frame = frames[0];
  frame.m_payload[6] = 1; // reserved, the channel of a version 1 HELLO
  CHECK(!GOBridgeFrameDecoder::parseHello(frame, parsed));

  frame = frames[0];
  frame.m_payload[7] = 2; // unknown mode
  CHECK(!GOBridgeFrameDecoder::parseHello(frame, parsed));

  frame = frames[0];
  frame.m_type = FrameType::WELCOME;
  CHECK(!GOBridgeFrameDecoder::parseHello(frame, parsed));
}

static void test_hello_too_short() {
  // a HELLO of the current version cut short: its fields must not be read
  // past the payload (found by a random-input test under AddressSanitizer)
  for (unsigned length : {6u, 7u, 8u, HELLO_PAYLOAD_SIZE - 1}) {
    GOBridgeHello hello;
    std::vector<uint8_t> buffer;
    std::vector<GOBridgeFrame> frames;
    GOBridgeFrameDecoder decoder;
    GOBridgeHello parsed;

    GOBridgeFrameEncoder::appendHello(hello, buffer);
    decoder.Feed(buffer.data(), buffer.size(), frames);

    GOBridgeFrame frame = frames[0];

    frame.m_payload.resize(length);
    frame.m_payload.shrink_to_fit();
    CHECK(!GOBridgeFrameDecoder::parseHello(frame, parsed));
  }
}

static void test_hello_other_version() {
  // a future client sends only magic and version 3: accepted for the answer
  const std::vector<uint8_t> bytes
    = {0x01, 0x00, 0x06, 0x00, 0x47, 0x4F, 0x42, 0x52, 0x03, 0x00};
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;
  GOBridgeHello parsed;

  CHECK(decoder.Feed(bytes.data(), bytes.size(), frames));
  CHECK_EQ(frames.size(), 1u);
  CHECK(GOBridgeFrameDecoder::parseHello(frames[0], parsed));
  CHECK_EQ(parsed.m_version, 3);
}

static void test_hello_version_1() {
  // a version 1 plugin, channel 3: answered with VERSION_MISMATCH, so its
  // fields are not read
  std::vector<uint8_t> bytes
    = {0x01, 0x00, 0x28, 0x00, 0x47, 0x4F, 0x42, 0x52, 0x01, 0x00, 0x03, 0x00};
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;
  GOBridgeHello parsed;

  bytes.resize(HEADER_SIZE + HELLO_PAYLOAD_SIZE, 0);
  CHECK(decoder.Feed(bytes.data(), bytes.size(), frames));
  CHECK_EQ(frames.size(), 1u);
  CHECK(GOBridgeFrameDecoder::parseHello(frames[0], parsed));
  CHECK_EQ(parsed.m_version, 1);
}

static void test_welcome_round_trip() {
  GOBridgeWelcome welcome;
  std::vector<uint8_t> buffer;
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;
  GOBridgeWelcome parsed;

  welcome.m_result = WelcomeResult::TOO_MANY_CONNECTIONS;
  welcome.m_ServerName = "GrandOrgue 3.17.0";
  GOBridgeFrameEncoder::appendWelcome(welcome, buffer);
  CHECK(decoder.Feed(buffer.data(), buffer.size(), frames));
  CHECK_EQ(frames.size(), 1u);
  CHECK(GOBridgeFrameDecoder::parseWelcome(frames[0], parsed));
  CHECK_EQ(parsed.m_result, WelcomeResult::TOO_MANY_CONNECTIONS);
  CHECK_EQ(parsed.m_ServerName, std::string("GrandOrgue 3.17.0"));

  frames[0].m_payload[2] = 4; // unknown result
  CHECK(!GOBridgeFrameDecoder::parseWelcome(frames[0], parsed));
}

static void test_midi_parse() {
  const uint8_t noteOn[] = {0x91, 0x3C, 0x64};
  const uint8_t programChange[] = {0xC0, 0x01, 0x00};
  std::vector<uint8_t> buffer;
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;
  uint8_t parsed[MIDI_MESSAGE_SIZE] = {};

  GOBridgeFrameEncoder::appendMidi(noteOn, 3, buffer);
  GOBridgeFrameEncoder::appendMidi(programChange, 3, buffer);
  GOBridgeFrameEncoder::appendMidi(noteOn, 2, buffer); // wrong size
  CHECK(decoder.Feed(buffer.data(), buffer.size(), frames));
  CHECK_EQ(frames.size(), 3u);
  CHECK(GOBridgeFrameDecoder::parseMidi(frames[0], parsed));
  CHECK_EQ(parsed[0], 0x91);
  CHECK_EQ(parsed[1], 0x3C);
  CHECK_EQ(parsed[2], 0x64);
  CHECK(!GOBridgeFrameDecoder::parseMidi(frames[1], parsed));
  CHECK(!GOBridgeFrameDecoder::parseMidi(frames[2], parsed));
}

static void test_decoder_byte_by_byte() {
  const uint8_t noteOn[] = {0x90, 0x40, 0x7F};
  std::vector<uint8_t> buffer;
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;

  GOBridgeFrameEncoder::appendHello(GOBridgeHello(), buffer);
  GOBridgeFrameEncoder::appendMidi(noteOn, 3, buffer);
  GOBridgeFrameEncoder::appendReset(buffer);
  for (uint8_t byte : buffer)
    CHECK(decoder.Feed(&byte, 1, frames));
  CHECK_EQ(frames.size(), 3u);
  CHECK_EQ(frames[0].m_type, FrameType::HELLO);
  CHECK_EQ(frames[1].m_type, FrameType::MIDI);
  CHECK_EQ(frames[2].m_type, FrameType::RESET);
  CHECK_EQ(decoder.GetNPendingBytes(), 0u);
}

static void test_decoder_partial_frame() {
  const uint8_t noteOn[] = {0x90, 0x40, 0x7F};
  std::vector<uint8_t> buffer;
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;

  GOBridgeFrameEncoder::appendMidi(noteOn, 3, buffer);
  CHECK(decoder.Feed(buffer.data(), 5, frames));
  CHECK_EQ(frames.size(), 0u);
  CHECK_EQ(decoder.GetNPendingBytes(), 5u);
  CHECK(decoder.Feed(buffer.data() + 5, 3, frames));
  CHECK_EQ(frames.size(), 1u);
}

static void test_decoder_rejects(const std::vector<uint8_t> &bytes) {
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;

  CHECK(!decoder.Feed(bytes.data(), bytes.size(), frames));
  CHECK(decoder.IsBroken());
  CHECK_EQ(frames.size(), 0u);

  // a broken stream stays broken
  const uint8_t reset[] = {0x04, 0x00, 0x00, 0x00};

  CHECK(!decoder.Feed(reset, sizeof(reset), frames));
  CHECK_EQ(frames.size(), 0u);
}

static void test_decoder_errors() {
  test_decoder_rejects({0x00, 0x00, 0x00, 0x00});          // type 0
  test_decoder_rejects({0x06, 0x00, 0x00, 0x00});          // type 6
  test_decoder_rejects({0x04, 0x01, 0x00, 0x00});          // reserved byte
  test_decoder_rejects({0x04, 0x00, 0x01, 0x00, 0x00});    // RESET with payload
  test_decoder_rejects({0x03, 0x00, 0x03, 0x00, 1, 2, 3}); // MIDI of 3 bytes
  test_decoder_rejects({0x05, 0x00, 0x41, 0x00});          // payload 65 bytes
  test_decoder_rejects({0x01, 0x00, 0x05, 0x00, 1, 2, 3, 4, 5}); // short HELLO
  test_decoder_rejects({0x02, 0x00, 0x02, 0x00, 1, 0}); // short WELCOME
}

static void test_truncate_utf8() {
  const std::string ascii = "Pedal";
  // "ä" is two bytes (C3 A4)
  const std::string umlauts = "\xC3\xA4\xC3\xA4\xC3\xA4";

  CHECK_EQ(GOBridgeFrameEncoder::truncateUtf8(ascii, 32), ascii);
  CHECK_EQ(GOBridgeFrameEncoder::truncateUtf8(ascii, 3), std::string("Ped"));
  CHECK_EQ(GOBridgeFrameEncoder::truncateUtf8(umlauts, 4).size(), 4u);
  CHECK_EQ(GOBridgeFrameEncoder::truncateUtf8(umlauts, 3).size(), 2u);
  CHECK_EQ(GOBridgeFrameEncoder::truncateUtf8(umlauts, 1).size(), 0u);

  GOBridgeHello hello;
  std::vector<uint8_t> buffer;
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;
  GOBridgeHello parsed;

  hello.m_InstanceName = std::string(40, 'x');
  GOBridgeFrameEncoder::appendHello(hello, buffer);
  decoder.Feed(buffer.data(), buffer.size(), frames);
  CHECK(GOBridgeFrameDecoder::parseHello(frames[0], parsed));
  CHECK_EQ(parsed.m_InstanceName, std::string(NAME_LENGTH, 'x'));
}

int main() {
  test_allowed_midi_messages();
  test_known_frame_types();
  test_midi_frame_bytes();
  test_hello_round_trip();
  test_hello_validation();
  test_hello_too_short();
  test_hello_other_version();
  test_hello_version_1();
  test_welcome_round_trip();
  test_midi_parse();
  test_decoder_byte_by_byte();
  test_decoder_partial_frame();
  test_decoder_errors();
  test_truncate_utf8();
  return check_result();
}

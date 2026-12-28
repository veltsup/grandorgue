/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOTestBridgeConnection.h"

#include <cstdint>
#include <vector>

#include "gobridge/GOBridgeFrameCodec.h"
#include "midi/bridge/GOBridgeConnection.h"

#include "GOTestScope.h"

using namespace GOBridgeProtocol;

const std::string GOTestBridgeConnection::TEST_NAME = "GOTestBridgeConnection";

using Message = std::vector<uint8_t>;

static const std::string SERVER_NAME = "GrandOrgue test";

/** A connection that records what it delivers. */
struct TestConnection {
  std::vector<Message> m_delivered;
  GOBridgeConnection m_connection;

  TestConnection()
    : m_connection(
      [this](const uint8_t *pBytes) {
        m_delivered.emplace_back(pBytes, pBytes + MIDI_MESSAGE_SIZE);
      },
      1000) {}

  /** Feeds bytes and returns the reply. */
  std::vector<uint8_t> Feed(
    const std::vector<uint8_t> &bytes, bool isAccepting = true) {
    std::vector<uint8_t> reply;

    m_connection.ProcessBytes(
      bytes.data(), bytes.size(), isAccepting, SERVER_NAME, reply);
    return reply;
  }
};

static std::vector<uint8_t> make_hello(InstanceMode mode = InstanceMode::PLAY) {
  GOBridgeHello hello;
  std::vector<uint8_t> bytes;

  hello.m_mode = mode;
  hello.m_InstanceName = "Test";
  GOBridgeFrameEncoder::appendHello(hello, bytes);
  return bytes;
}

static std::vector<uint8_t> make_midi(uint8_t status, uint8_t d1, uint8_t d2) {
  const uint8_t message[] = {status, d1, d2};
  std::vector<uint8_t> bytes;

  GOBridgeFrameEncoder::appendMidi(message, MIDI_MESSAGE_SIZE, bytes);
  return bytes;
}

/** Decodes the single WELCOME of a reply. */
static bool parse_reply(
  const std::vector<uint8_t> &reply, GOBridgeWelcome &outWelcome) {
  GOBridgeFrameDecoder decoder;
  std::vector<GOBridgeFrame> frames;

  decoder.Feed(reply.data(), reply.size(), frames);
  return frames.size() == 1
    && GOBridgeFrameDecoder::parseWelcome(frames[0], outWelcome);
}

void GOTestBridgeConnection::TestHandshake() {
  TestConnection test;
  GOBridgeWelcome welcome;

  GOAssert(
    test.m_connection.GetState() == GOBridgeConnection::State::AWAITING_HELLO,
    "a new connection must wait for HELLO");
  GOAssert(
    parse_reply(test.Feed(make_hello(InstanceMode::CONTROL)), welcome),
    "HELLO must be answered with one WELCOME");
  GOAssert(welcome.m_result == WelcomeResult::OK, "HELLO must be accepted");
  GOAssert(welcome.m_ServerName == SERVER_NAME, "WELCOME must name the server");
  GOAssert(test.m_connection.IsActive(), "the connection must be active");
  GOAssert(test.m_connection.IsControlMode(), "the mode must be control");
  GOAssert(
    test.m_connection.GetHello().m_InstanceName == "Test",
    "the instance name must be kept");
  test.m_connection.CheckTimeout(1000 + HANDSHAKE_TIMEOUT_MS * 2);
  GOAssert(
    test.m_connection.IsActive(),
    "the timeout must not close an active connection");
}

void GOTestBridgeConnection::TestHandshakeRefusals() {
  GOBridgeWelcome welcome;

  {
    TestConnection test;
    std::vector<uint8_t> hello = make_hello();

    hello[4] ^= 0xFF; // first byte of the magic
    GOAssert(
      parse_reply(test.Feed(hello), welcome)
        && welcome.m_result == WelcomeResult::BAD_HELLO,
      "a wrong magic must be refused with BAD_HELLO");
    GOAssert(test.m_connection.IsClosed(), "a refused connection closes");
  }
  {
    TestConnection test;
    std::vector<uint8_t> hello = make_hello();

    hello[8] = VERSION + 1; // low byte of the version
    GOAssert(
      parse_reply(test.Feed(hello), welcome)
        && welcome.m_result == WelcomeResult::VERSION_MISMATCH
        && welcome.m_version == VERSION,
      "another version must be refused with our version");
    GOAssert(test.m_connection.IsClosed(), "a refused connection closes");
  }
  {
    TestConnection test;

    GOAssert(
      parse_reply(test.Feed(make_hello(), false), welcome)
        && welcome.m_result == WelcomeResult::TOO_MANY_CONNECTIONS,
      "a full server must refuse with TOO_MANY_CONNECTIONS");
    GOAssert(test.m_connection.IsClosed(), "a refused connection closes");
  }
}

void GOTestBridgeConnection::TestHandshakeTimeout() {
  TestConnection test;

  test.m_connection.CheckTimeout(1000 + HANDSHAKE_TIMEOUT_MS - 1);
  GOAssert(
    !test.m_connection.IsClosed(),
    "the connection must wait until the timeout");
  test.m_connection.CheckTimeout(1000 + HANDSHAKE_TIMEOUT_MS);
  GOAssert(
    test.m_connection.IsClosed(), "the connection must close at the timeout");
}

void GOTestBridgeConnection::TestMidiBeforeHello() {
  TestConnection test;
  GOBridgeWelcome welcome;

  GOAssert(
    parse_reply(test.Feed(make_midi(0x90, 60, 100)), welcome)
      && welcome.m_result == WelcomeResult::BAD_HELLO,
    "MIDI instead of HELLO must be refused");
  GOAssert(test.m_delivered.empty(), "nothing may be delivered before HELLO");
  GOAssert(test.m_connection.IsClosed(), "the connection must close");
}

void GOTestBridgeConnection::TestChannelPassThroughAndFilter() {
  TestConnection test;
  std::vector<uint8_t> bytes = make_hello();

  for (const std::vector<uint8_t> &frame :
       {make_midi(0x90, 60, 100),  // Note On, channel 1
        make_midi(0x92, 48, 90),   // Note On, channel 3
        make_midi(0xBF, 102, 64),  // Control Change, channel 16
        make_midi(0xC0, 1, 0),     // Program Change: dropped
        make_midi(0xF0, 0x7D, 0)}) // SysEx: dropped
    bytes.insert(bytes.end(), frame.begin(), frame.end());
  test.Feed(bytes);
  GOAssert(test.m_connection.IsActive(), "dropped messages are not fatal");
  GOAssert(
    test.m_delivered.size() == 3, "only the allowed messages are delivered");
  GOAssert(
    test.m_delivered[0] == Message({0x90, 60, 100})
      && test.m_delivered[1] == Message({0x92, 48, 90})
      && test.m_delivered[2] == Message({0xBF, 102, 64}),
    "messages must keep the channel the plugin chose");
}

void GOTestBridgeConnection::TestHeldNotesRelease() {
  TestConnection test;
  std::vector<uint8_t> bytes = make_hello();
  std::vector<uint8_t> reset;

  for (const std::vector<uint8_t> &frame :
       {make_midi(0x91, 60, 100),
        make_midi(0x91, 64, 100),
        make_midi(0x91, 67, 100),
        make_midi(0x81, 64, 0),   // released with Note Off
        make_midi(0x91, 67, 0),   // released with Note On velocity 0
        make_midi(0x92, 60, 100), // the same key on another channel
        make_midi(0x80, 60, 0)})  // nothing held on channel 1
    bytes.insert(bytes.end(), frame.begin(), frame.end());
  test.Feed(bytes);
  GOAssert(test.m_connection.GetNHeldNotes() == 2, "two notes must be held");

  test.m_delivered.clear();
  GOBridgeFrameEncoder::appendReset(reset);
  test.Feed(reset);
  GOAssert(
    test.m_delivered.size() == 2
      && test.m_delivered[0] == Message({0x81, 60, 0})
      && test.m_delivered[1] == Message({0x82, 60, 0}),
    "RESET must release the held notes on their channels");
  GOAssert(test.m_connection.IsActive(), "RESET keeps the connection");

  test.Feed(make_midi(0x9F, 72, 90));
  test.m_delivered.clear();
  test.m_connection.Close();
  GOAssert(
    test.m_delivered.size() == 1
      && test.m_delivered[0] == Message({0x8F, 72, 0}),
    "closing must release the held note");
  test.m_connection.Close();
  GOAssert(test.m_delivered.size() == 1, "Close() must be idempotent");
}

void GOTestBridgeConnection::TestProtocolViolations() {
  {
    TestConnection test;

    test.Feed(make_hello());
    test.Feed(make_midi(0x90, 60, 100));
    test.Feed(make_hello());
    GOAssert(test.m_connection.IsClosed(), "a second HELLO must close");
    GOAssert(
      test.m_delivered.size() == 2
        && test.m_delivered[1] == Message({0x80, 60, 0}),
      "closing on a violation must release the held notes");
  }
  {
    TestConnection test;

    test.Feed(make_hello());
    test.Feed({0x03, 0x01, 0x04, 0x00}); // non-zero reserved byte
    GOAssert(test.m_connection.IsClosed(), "a broken stream must close");
  }
}

void GOTestBridgeConnection::run() {
  GO_RUN_TEST(TestHandshake())
  GO_RUN_TEST(TestHandshakeRefusals())
  GO_RUN_TEST(TestHandshakeTimeout())
  GO_RUN_TEST(TestMidiBeforeHello())
  GO_RUN_TEST(TestChannelPassThroughAndFilter())
  GO_RUN_TEST(TestHeldNotesRelease())
  GO_RUN_TEST(TestProtocolViolations())
}

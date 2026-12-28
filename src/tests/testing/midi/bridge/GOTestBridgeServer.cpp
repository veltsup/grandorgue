/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOTestBridgeServer.h"

#include <wx/utils.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "gobridge/GOBridgeFrameCodec.h"
#include "gobridge/GOBridgeTransport.h"
#include "midi/bridge/GOBridgeServer.h"

#include "GOTestScope.h"

using namespace GOBridgeProtocol;

const std::string GOTestBridgeServer::TEST_NAME = "GOTestBridgeServer";

using Message = std::vector<uint8_t>;
using Clock = std::chrono::steady_clock;

static constexpr std::chrono::seconds WAIT_LIMIT(2);

/** A unique endpoint for this process and test case. */
static std::string make_endpoint(const std::string &caseName) {
  const std::string unique
    = "gobridge-test-" + std::to_string(wxGetProcessId()) + "-" + caseName;

#ifdef _WIN32
  return "\\\\.\\pipe\\" + unique;
#else
  return (std::filesystem::temp_directory_path() / unique / "bridge.sock")
    .string();
#endif
}

static void remove_endpoint_dir(const std::string &endpoint) {
#ifndef _WIN32
  std::error_code error;

  std::filesystem::remove_all(
    std::filesystem::path(endpoint).parent_path(), error);
#else
  (void)endpoint;
#endif
}

/** A server whose delivered messages are collected for checking. */
class TestServer {
private:
  std::mutex m_mutex;
  std::vector<Message> m_delivered;

public:
  GOBridgeServer m_server;

  TestServer()
    : m_server(
      "GrandOrgue test",
      [this](const uint8_t *pBytes) {
        std::lock_guard<std::mutex> lock(m_mutex);

        m_delivered.emplace_back(pBytes, pBytes + MIDI_MESSAGE_SIZE);
      },
      GOBridgeServer::LogFunction()) {}

  /** Waits until nMessages messages have arrived; returns a copy of them. */
  std::vector<Message> WaitDelivered(unsigned nMessages) {
    const auto deadline = Clock::now() + WAIT_LIMIT;
    std::vector<Message> delivered;
    bool isDone = false;

    while (!isDone) {
      {
        std::lock_guard<std::mutex> lock(m_mutex);

        delivered = m_delivered;
      }
      isDone = delivered.size() >= nMessages || Clock::now() >= deadline;
      if (!isDone)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return delivered;
  }
};

/** Connects and completes the handshake; nullptr on failure. */
static std::unique_ptr<GOBridgeStream> connect_client(
  const std::string &endpoint) {
  auto oStream = GOBridgeStream::connect(endpoint);
  GOBridgeHello hello;
  GOBridgeWelcome welcome;
  GOBridgeFrameDecoder decoder;
  std::vector<GOBridgeFrame> frames;
  std::vector<uint8_t> bytes;
  const auto deadline = Clock::now() + WAIT_LIMIT;
  bool isOpen = bool(oStream);

  hello.m_InstanceName = "Test client";
  GOBridgeFrameEncoder::appendHello(hello, bytes);
  isOpen = isOpen && oStream->Write(bytes.data(), bytes.size());
  while (isOpen && frames.empty() && Clock::now() < deadline) {
    uint8_t buffer[64];

    oStream->WaitReadable(50);

    const int nRead = oStream->Read(sizeof(buffer), buffer);

    isOpen = nRead >= 0 && decoder.Feed(buffer, nRead > 0 ? nRead : 0, frames);
  }
  if (
    !isOpen || frames.empty()
    || !GOBridgeFrameDecoder::parseWelcome(frames[0], welcome)
    || welcome.m_result != WelcomeResult::OK)
    oStream.reset();
  return oStream;
}

static bool send_midi(GOBridgeStream &stream, Message message) {
  std::vector<uint8_t> bytes;

  GOBridgeFrameEncoder::appendMidi(message.data(), message.size(), bytes);
  return stream.Write(bytes.data(), bytes.size());
}

/** Waits until the server has the given number of active connections. */
static bool wait_n_active(const GOBridgeServer &server, unsigned nActive) {
  const auto deadline = Clock::now() + WAIT_LIMIT;

  while (server.GetNActiveConnections() != nActive && Clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  return server.GetNActiveConnections() == nActive;
}

void GOTestBridgeServer::TestPlayAndDisconnect() {
  const std::string endpoint = make_endpoint("play");
  TestServer test;
  std::string error;

  GOAssert(
    test.m_server.StartListening(endpoint, error),
    "the server must start: " + error);

  auto oClient = connect_client(endpoint);

  GOAssert(bool(oClient), "the client must complete the handshake");
  GOAssert(wait_n_active(test.m_server, 1), "one connection must be active");
  GOAssert(send_midi(*oClient, {0x93, 60, 100}), "Note On must be sent");
  GOAssert(send_midi(*oClient, {0x93, 62, 100}), "Note On must be sent");
  GOAssert(send_midi(*oClient, {0x83, 62, 0}), "Note Off must be sent");

  std::vector<Message> delivered = test.WaitDelivered(3);

  GOAssert(delivered.size() == 3, "three messages must arrive");
  GOAssert(
    delivered[0] == Message({0x93, 60, 100}),
    "the note must arrive on channel 4");

  oClient.reset(); // disconnect with note 60 held
  delivered = test.WaitDelivered(4);
  GOAssert(
    delivered.size() == 4 && delivered[3] == Message({0x83, 60, 0}),
    "a disconnect must release the held note");
  GOAssert(wait_n_active(test.m_server, 0), "no connection may stay active");
  test.m_server.Stop();
  remove_endpoint_dir(endpoint);
}

void GOTestBridgeServer::TestStopReleasesNotes() {
  const std::string endpoint = make_endpoint("stop");
  auto oTest = std::make_unique<TestServer>();
  std::string error;

  GOAssert(
    oTest->m_server.StartListening(endpoint, error),
    "the server must start: " + error);

  auto oClient = connect_client(endpoint);

  GOAssert(bool(oClient), "the client must complete the handshake");
  GOAssert(send_midi(*oClient, {0x90, 48, 80}), "Note On must be sent");
  GOAssert(oTest->WaitDelivered(1).size() == 1, "the note must arrive");
  oTest->m_server.Stop();

  const std::vector<Message> delivered = oTest->WaitDelivered(2);

  GOAssert(
    delivered.size() == 2 && delivered[1] == Message({0x80, 48, 0}),
    "stopping the server must release the held note");
  GOAssert(
    oTest->m_server.GetNActiveConnections() == 0,
    "a stopped server has no active connections");
  oTest.reset();
  remove_endpoint_dir(endpoint);
}

void GOTestBridgeServer::TestEndpointInUse() {
  const std::string endpoint = make_endpoint("inuse");
  TestServer first;
  TestServer second;
  std::string error;

  GOAssert(
    first.m_server.StartListening(endpoint, error),
    "the first server must start: " + error);
  GOAssert(
    !second.m_server.StartListening(endpoint, error),
    "the second server must not start");
  GOAssert(!error.empty(), "the failure must be explained");
  first.m_server.Stop();
  remove_endpoint_dir(endpoint);
}

void GOTestBridgeServer::run() {
  GO_RUN_TEST(TestPlayAndDisconnect())
  GO_RUN_TEST(TestStopReleasesNotes())
  GO_RUN_TEST(TestEndpointInUse())
}

/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

// Tests of the Windows named-pipe transport. They use real pipes with a
// name unique to the test process.

#include <windows.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "gobridge/GOBridgeEndpoint.h"
#include "gobridge/GOBridgeTransport.h"

#include "check.h"

using Clock = std::chrono::steady_clock;

static std::string make_endpoint(const char *suffix) {
  return "\\\\.\\pipe\\GOBridgeTest-" + std::to_string(GetCurrentProcessId())
    + "-" + suffix;
}

/** Waits until the listener accepts a connection, at most one second. */
static std::unique_ptr<GOBridgeStream> accept_one(GOBridgeListener &listener) {
  std::unique_ptr<GOBridgeStream> oStream;
  const auto deadline = Clock::now() + std::chrono::seconds(1);

  while (!oStream && Clock::now() < deadline) {
    listener.Wait({}, 100);
    oStream = listener.Accept();
  }
  return oStream;
}

/** Reads until nBytes bytes have arrived or one second has passed. */
static std::vector<uint8_t> read_bytes(
  GOBridgeStream &stream, unsigned nBytes) {
  std::vector<uint8_t> result;
  const auto deadline = Clock::now() + std::chrono::seconds(1);
  bool isOpen = true;

  while (isOpen && result.size() < nBytes && Clock::now() < deadline) {
    uint8_t buffer[64];

    stream.WaitReadable(100);

    const int nRead = stream.Read(sizeof(buffer), buffer);

    if (nRead > 0)
      result.insert(result.end(), buffer, buffer + nRead);
    isOpen = nRead >= 0;
  }
  return result;
}

static void test_exchange() {
  const std::string endpoint = make_endpoint("exchange");
  std::string error;
  auto oListener = GOBridgeListener::create(endpoint, error);

  CHECK(oListener);
  CHECK(error.empty());
  if (oListener) {
    auto oClient = GOBridgeStream::connect(endpoint);
    auto oServer = accept_one(*oListener);

    CHECK(oClient);
    CHECK(oServer);
    if (oClient && oServer) {
      const std::vector<uint8_t> request = {1, 2, 3, 4, 5};
      const std::vector<uint8_t> answer = {9, 8, 7};
      uint8_t buffer[16];

      CHECK_EQ(oServer->Read(sizeof(buffer), buffer), 0); // nothing yet
      CHECK(oClient->Write(request.data(), request.size()));
      CHECK(read_bytes(*oServer, request.size()) == request);
      CHECK(oServer->Write(answer.data(), answer.size()));
      CHECK(read_bytes(*oClient, answer.size()) == answer);

      // the listener wakes up for data on an accepted stream
      const auto start = Clock::now();

      CHECK(oClient->Write(request.data(), 1));
      oListener->Wait({oServer.get()}, 2000);
      CHECK(Clock::now() - start < std::chrono::milliseconds(1000));
      CHECK(read_bytes(*oServer, 1).size() == 1u);

      // a second client is served by the next pipe instance
      auto oClient2 = GOBridgeStream::connect(endpoint);
      auto oServer2 = accept_one(*oListener);

      CHECK(oClient2);
      CHECK(oServer2);
      if (oClient2 && oServer2) {
        CHECK(oClient2->Write(answer.data(), answer.size()));
        CHECK(read_bytes(*oServer2, answer.size()) == answer);
      }

      oClient.reset();
      CHECK(oServer->WaitReadable(1000));
      CHECK_EQ(oServer->Read(sizeof(buffer), buffer), -1);
    }
  }
  oListener.reset();
  CHECK(!GOBridgeStream::connect(endpoint));
}

static void test_second_listener_refused() {
  const std::string endpoint = make_endpoint("second");
  std::string error;
  auto oFirst = GOBridgeListener::create(endpoint, error);
  auto oSecond = GOBridgeListener::create(endpoint, error);

  CHECK(oFirst);
  CHECK(!oSecond);
  CHECK(!error.empty());
}

static void test_wakeup() {
  std::string error;
  auto oListener = GOBridgeListener::create(make_endpoint("wakeup"), error);

  CHECK(oListener);
  if (oListener) {
    const auto start = Clock::now();
    std::thread waker([&oListener]() {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      oListener->Wakeup();
    });

    oListener->Wait({}, 5000);
    waker.join();
    CHECK(Clock::now() - start < std::chrono::milliseconds(2000));
  }
}

static void test_connect_without_listener() {
  CHECK(!GOBridgeStream::connect(make_endpoint("nobody")));
}

static void test_default_name() {
  const std::string name = GOBridgeEndpoint::getDefaultName("");
  const std::string prefix = "\\\\.\\pipe\\GrandOrgueBridge-S-1-";

  CHECK_EQ(name.substr(0, prefix.size()), prefix);
  CHECK_EQ(GOBridgeEndpoint::getDefaultName("Studio 2"), name + "-Studio_2");
}

int main() {
  test_exchange();
  test_second_listener_refused();
  test_wakeup();
  test_connect_without_listener();
  test_default_name();
  return check_result();
}

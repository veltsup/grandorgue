/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

// Tests of the POSIX transport and of the endpoint names. They use real
// sockets in a private temporary directory.

#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "gobridge/GOBridgeEndpoint.h"
#include "gobridge/GOBridgeTransport.h"

#include "check.h"

using Clock = std::chrono::steady_clock;

static std::string make_temp_dir() {
  char pattern[] = "/tmp/gobridge-test-XXXXXX";

  return std::string(mkdtemp(pattern));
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

static void test_exchange(const std::string &endpoint) {
  std::string error;
  auto oListener = GOBridgeListener::create(endpoint, error);

  CHECK(oListener);
  CHECK(error.empty());
  if (oListener) {
    struct stat info;

    CHECK(lstat(endpoint.c_str(), &info) == 0);
    CHECK(S_ISSOCK(info.st_mode));
    CHECK_EQ(info.st_mode & 0777, 0600u);
    CHECK(lstat((endpoint.substr(0, endpoint.rfind('/'))).c_str(), &info) == 0);
    CHECK_EQ(info.st_mode & 0777, 0700u);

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
      CHECK_EQ(oServer->Read(sizeof(buffer), buffer), 1);

      oClient.reset();
      CHECK(oServer->WaitReadable(1000));
      CHECK_EQ(oServer->Read(sizeof(buffer), buffer), -1);
    }
  }
  oListener.reset();
  CHECK(access(endpoint.c_str(), F_OK) != 0); // socket file removed
  CHECK(!GOBridgeStream::connect(endpoint));
}

static void test_second_listener_refused(const std::string &endpoint) {
  std::string error;
  auto oFirst = GOBridgeListener::create(endpoint, error);
  auto oSecond = GOBridgeListener::create(endpoint, error);

  CHECK(oFirst);
  CHECK(!oSecond);
  CHECK(!error.empty());
}

static void test_stale_socket_replaced(const std::string &endpoint) {
  // a socket file whose server has gone away
  sockaddr_un address = {};
  const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  std::string error;

  mkdir(endpoint.substr(0, endpoint.rfind('/')).c_str(), 0700);
  address.sun_family = AF_UNIX;
  endpoint.copy(address.sun_path, sizeof(address.sun_path) - 1);
  CHECK(bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
  close(fd);
  CHECK(access(endpoint.c_str(), F_OK) == 0);

  auto oListener = GOBridgeListener::create(endpoint, error);

  CHECK(oListener);
  CHECK(error.empty());
}

static void test_public_directory_refused(const std::string &tempDir) {
  const std::string dir = tempDir + "/public";
  std::string error;

  mkdir(dir.c_str(), 0755);
  chmod(dir.c_str(), 0755);
  CHECK(!GOBridgeListener::create(dir + "/bridge.sock", error));
  CHECK(error.find("accessible to other users") != std::string::npos);
}

static void test_wakeup(const std::string &endpoint) {
  std::string error;
  auto oListener = GOBridgeListener::create(endpoint, error);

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

static void test_connect_without_listener(const std::string &tempDir) {
  CHECK(!GOBridgeStream::connect(tempDir + "/nobody.sock"));
  CHECK(!GOBridgeStream::connect(tempDir + "/" + std::string(200, 'x')));
}

static void test_too_long_path(const std::string &tempDir) {
  std::string error;

  CHECK(
    !GOBridgeListener::create(tempDir + "/" + std::string(200, 'x'), error));
  CHECK(!error.empty());
}

static void test_default_names() {
  setenv("XDG_RUNTIME_DIR", "/run/user/1000", 1);
  CHECK_EQ(
    GOBridgeEndpoint::getDefaultName(""),
    std::string("/run/user/1000/grandorgue/bridge.sock"));
  CHECK_EQ(
    GOBridgeEndpoint::getDefaultName("Studio 2/x"),
    std::string("/run/user/1000/grandorgue/bridge-Studio_2_x.sock"));
  unsetenv("XDG_RUNTIME_DIR");
  CHECK_EQ(
    GOBridgeEndpoint::getDefaultName(""),
    "/tmp/grandorgue-" + std::to_string(getuid()) + "/bridge.sock");
}

static void test_sanitize() {
  CHECK_EQ(
    GOBridgeEndpoint::sanitizeInstanceName("Abc-1_z"), std::string("Abc-1_z"));
  CHECK_EQ(
    GOBridgeEndpoint::sanitizeInstanceName("../a b"), std::string("___a_b"));
  CHECK_EQ(
    GOBridgeEndpoint::sanitizeInstanceName(std::string(40, 'a')).size(), 32u);
}

int main() {
  const std::string tempDir = make_temp_dir();

  test_exchange(tempDir + "/a/bridge.sock");
  test_second_listener_refused(tempDir + "/b/bridge.sock");
  test_stale_socket_replaced(tempDir + "/c/bridge.sock");
  test_public_directory_refused(tempDir);
  test_wakeup(tempDir + "/d/bridge.sock");
  test_connect_without_listener(tempDir);
  test_too_long_path(tempDir);
  test_default_names();
  test_sanitize();
  std::system(("rm -rf " + tempDir).c_str());
  return check_result();
}

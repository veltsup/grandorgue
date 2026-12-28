/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

// Tests of VSTOrgueSender against a fake GrandOrgue server on a real local
// endpoint.

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "VSTOrgueFakeServer.h"
#include "VSTOrgueSender.h"
#include "check.h"

using namespace GOBridgeProtocol;
using Bytes = VSTOrgueFakeServer::Bytes;

static constexpr unsigned RETRY_MS = 50;

static VSTOrgueSender::Options make_options(const std::string &endpoint) {
  VSTOrgueSender::Options options;

  options.m_EndpointName = endpoint;
  options.m_InstanceName = "Test";
  options.m_RetryMs = RETRY_MS;
  return options;
}

static VSTOrgueEvent make_event(Bytes message, int64_t delayUs = 0) {
  VSTOrgueEvent event;

  event.m_TimeUs = VSTOrgueSender::nowUs() + delayUs;
  for (unsigned byteI = 0; byteI < MIDI_MESSAGE_SIZE; ++byteI)
    event.m_message[byteI] = message[byteI];
  return event;
}

static void test_connect_send_reset() {
  const std::string endpoint = VSTOrgueFakeServer::makeEndpoint("send");
  VSTOrgueFakeServer server(endpoint);
  VSTOrgueSender sender(make_options(endpoint));

  CHECK(server.IsListening());
  sender.SetMode(InstanceMode::CONTROL);
  sender.Start();
  server.Serve(200);
  CHECK(sender.GetStatus() == VSTOrgueSender::Status::CONNECTED);

  const std::vector<GOBridgeHello> hellos = server.GetHellos();

  CHECK_EQ(hellos.size(), 1u);
  CHECK(
    !hellos.empty() && hellos[0].m_mode == InstanceMode::CONTROL
    && hellos[0].m_InstanceName == "Test");

  sender.Push(make_event({0x96, 60, 100}));
  sender.Push(make_event({0x86, 60, 0}));
  sender.RequestReset();
  server.Serve(100);
  CHECK(
    server.GetMidi() == std::vector<Bytes>({{0x96, 60, 100}, {0x86, 60, 0}}));
  CHECK_EQ(server.GetNResets(), 1u);

  sender.Stop();
  server.Serve(50);
  CHECK_EQ(server.GetNResets(), 2u); // stopping releases the notes too
  CHECK(sender.GetStatus() == VSTOrgueSender::Status::NOT_CONNECTED);
  VSTOrgueFakeServer::removeEndpoint(endpoint);
}

static void test_events_dropped_without_connection() {
  const std::string endpoint = VSTOrgueFakeServer::makeEndpoint("drop");
  VSTOrgueSender sender(make_options(endpoint));

  sender.Start();
  sender.Push(make_event({0x90, 40, 100})); // nobody listens: dropped
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  CHECK(sender.GetStatus() == VSTOrgueSender::Status::NOT_CONNECTED);

  VSTOrgueFakeServer server(endpoint);

  server.Serve(RETRY_MS * 4);
  CHECK(sender.GetStatus() == VSTOrgueSender::Status::CONNECTED);
  sender.Push(make_event({0x90, 41, 100}));
  server.Serve(50);
  // no stale burst: only the note played after the connection
  CHECK(server.GetMidi() == std::vector<Bytes>({{0x90, 41, 100}}));
  sender.Stop();
  VSTOrgueFakeServer::removeEndpoint(endpoint);
}

static void test_mode_change_reconnects() {
  const std::string endpoint = VSTOrgueFakeServer::makeEndpoint("mode");
  VSTOrgueFakeServer server(endpoint);
  VSTOrgueSender sender(make_options(endpoint));

  sender.Start();
  server.Serve(150);
  sender.SetMode(InstanceMode::CONTROL);
  server.Serve(200);

  const std::vector<GOBridgeHello> hellos = server.GetHellos();

  CHECK_EQ(hellos.size(), 2u);
  CHECK(hellos.size() == 2 && hellos[1].m_mode == InstanceMode::CONTROL);
  CHECK_EQ(server.GetNResets(), 1u); // the old mode's notes released
  CHECK(sender.GetStatus() == VSTOrgueSender::Status::CONNECTED);
  sender.Stop();
  VSTOrgueFakeServer::removeEndpoint(endpoint);
}

static void test_refusals() {
  for (WelcomeResult answer :
       {WelcomeResult::VERSION_MISMATCH, WelcomeResult::TOO_MANY_CONNECTIONS}) {
    const std::string endpoint = VSTOrgueFakeServer::makeEndpoint("refused");
    VSTOrgueFakeServer server(endpoint);
    VSTOrgueSender sender(make_options(endpoint));

    server.m_answer = answer;
    sender.Start();
    server.Serve(150);
    CHECK(
      sender.GetStatus()
      == (answer == WelcomeResult::VERSION_MISMATCH ? VSTOrgueSender::Status::VERSION_MISMATCH : VSTOrgueSender::Status::REFUSED));
    sender.Stop();
    VSTOrgueFakeServer::removeEndpoint(endpoint);
  }
}

static void test_delay() {
  const std::string endpoint = VSTOrgueFakeServer::makeEndpoint("delay");
  VSTOrgueFakeServer server(endpoint);
  VSTOrgueSender sender(make_options(endpoint));

  sender.SetDelayMs(300);
  sender.Start();
  server.Serve(150);
  sender.Push(make_event({0x90, 50, 90}));
  server.Serve(100);
  CHECK(server.GetMidi().empty()); // not due yet
  server.Serve(400);
  CHECK_EQ(server.GetMidi().size(), 1u);
  sender.Stop();
  VSTOrgueFakeServer::removeEndpoint(endpoint);
}

static void test_server_goes_away() {
  const std::string endpoint = VSTOrgueFakeServer::makeEndpoint("away");
  VSTOrgueFakeServer server(endpoint);
  VSTOrgueSender sender(make_options(endpoint));

  sender.Start();
  server.Serve(150);
  CHECK(sender.GetStatus() == VSTOrgueSender::Status::CONNECTED);
  server.DropClient();
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  CHECK(sender.GetStatus() == VSTOrgueSender::Status::NOT_CONNECTED);
  server.Serve(RETRY_MS * 4);
  CHECK(sender.GetStatus() == VSTOrgueSender::Status::CONNECTED);
  sender.Stop();
  VSTOrgueFakeServer::removeEndpoint(endpoint);
}

int main() {
  test_connect_send_reset();
  test_events_dropped_without_connection();
  test_mode_change_reconnects();
  test_refusals();
  test_delay();
  test_server_goes_away();
  return check_result();
}

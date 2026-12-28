/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include "VSTOrgueFakeServer.h"

#include <chrono>
#include <filesystem>

using namespace GOBridgeProtocol;
using Clock = std::chrono::steady_clock;

VSTOrgueFakeServer::VSTOrgueFakeServer(const std::string &endpoint) {
  std::string error;

  o_listener = GOBridgeListener::create(endpoint, error);
}

VSTOrgueFakeServer::~VSTOrgueFakeServer() = default;

std::string VSTOrgueFakeServer::makeEndpoint(const std::string &caseName) {
  const std::string unique = "vstorgue-test-"
    + std::to_string(Clock::now().time_since_epoch().count()) + "-" + caseName;

#ifdef _WIN32
  return "\\\\.\\pipe\\" + unique;
#else
  return (std::filesystem::temp_directory_path() / unique / "bridge.sock")
    .string();
#endif
}

void VSTOrgueFakeServer::removeEndpoint(const std::string &endpoint) {
#ifndef _WIN32
  std::error_code error;

  std::filesystem::remove_all(
    std::filesystem::path(endpoint).parent_path(), error);
#else
  (void)endpoint;
#endif
}

void VSTOrgueFakeServer::Serve(unsigned durationMs) {
  const auto deadline = Clock::now() + std::chrono::milliseconds(durationMs);

  while (o_listener && Clock::now() < deadline) {
    std::vector<GOBridgeStream *> mpStreams;

    if (o_client)
      mpStreams.push_back(o_client.get());
    o_listener->Wait(mpStreams, 10);
    if (!o_client) {
      o_client = o_listener->Accept();
      m_decoder = GOBridgeFrameDecoder();
    }
    if (o_client)
      ReadClient();
  }
}

void VSTOrgueFakeServer::ReadClient() {
  uint8_t buffer[256];
  const int nRead = o_client->Read(sizeof(buffer), buffer);
  std::vector<GOBridgeFrame> frames;

  if (nRead > 0)
    m_decoder.Feed(buffer, unsigned(nRead), frames);
  for (const GOBridgeFrame &frame : frames) {
    if (frame.m_type == FrameType::HELLO) {
      GOBridgeWelcome welcome;
      Bytes bytes;

      welcome.m_result = m_answer;
      GOBridgeFrameEncoder::appendWelcome(welcome, bytes);
      o_client->Write(bytes.data(), bytes.size());
    }
    m_frames.push_back(frame);
  }
  if (nRead < 0)
    o_client.reset();
}

std::vector<GOBridgeHello> VSTOrgueFakeServer::GetHellos() const {
  std::vector<GOBridgeHello> hellos;

  for (const GOBridgeFrame &frame : m_frames) {
    GOBridgeHello hello;

    if (GOBridgeFrameDecoder::parseHello(frame, hello))
      hellos.push_back(hello);
  }
  return hellos;
}

std::vector<VSTOrgueFakeServer::Bytes> VSTOrgueFakeServer::GetMidi() const {
  std::vector<Bytes> messages;

  for (const GOBridgeFrame &frame : m_frames) {
    uint8_t message[MIDI_MESSAGE_SIZE];

    if (GOBridgeFrameDecoder::parseMidi(frame, message))
      messages.emplace_back(message, message + MIDI_MESSAGE_SIZE);
  }
  return messages;
}

unsigned VSTOrgueFakeServer::GetNResets() const {
  unsigned nResets = 0;

  for (const GOBridgeFrame &frame : m_frames)
    if (frame.m_type == FrameType::RESET)
      ++nResets;
  return nResets;
}

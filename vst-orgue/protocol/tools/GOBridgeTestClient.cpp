/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

// Command-line client of the bridge protocol: connects to GrandOrgue like a
// VST Orgue instance and plays notes, so the server side can be tested
// without a plugin host.

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "gobridge/GOBridgeEndpoint.h"
#include "gobridge/GOBridgeFrameCodec.h"
#include "gobridge/GOBridgeTransport.h"

using namespace GOBridgeProtocol;

namespace {

const char *const USAGE
  = "Usage: GOBridgeTestClient [options] [note | low-high | cc:N=V] ...\n"
    "Plays the notes one after another on GrandOrgue's VST Orgue device.\n"
    "\n"
    "  --endpoint PATH   endpoint (default: GrandOrgue's default endpoint)\n"
    "  --instance NAME   GrandOrgue --instance value for the default endpoint\n"
    "  --channel N       MIDI channel 1-16 (default 1)\n"
    "  --mode MODE       play or control (default play)\n"
    "  --name NAME       instance name shown in GrandOrgue's log\n"
    "  --velocity V      note velocity 1-127 (default 100)\n"
    "  --duration MS     note length in milliseconds (default 400)\n"
    "\n"
    "  60        one note (MIDI note number)\n"
    "  60-72     every note from 60 to 72\n"
    "  cc:102=64 Control Change 102 with value 64\n";

struct Options {
  std::string m_endpoint;
  std::string m_instance;
  GOBridgeHello m_hello;
  unsigned m_channel = 1;
  unsigned m_velocity = 100;
  unsigned m_DurationMs = 400;
  std::vector<std::string> m_events;
  bool m_IsValid = true;
};

bool parse_number(
  const std::string &text, unsigned low, unsigned high, unsigned &outValue) {
  char *pEnd = nullptr;
  const unsigned long value = std::strtoul(text.c_str(), &pEnd, 10);
  const bool isValid
    = !text.empty() && *pEnd == '\0' && value >= low && value <= high;

  if (isValid)
    outValue = static_cast<unsigned>(value);
  return isValid;
}

Options parse_options(int argc, char **argv) {
  Options options;
  unsigned value = 0;

  options.m_hello.m_InstanceName = "GOBridgeTestClient";
  for (int argI = 1, nConsumed = 2; argI < argc && options.m_IsValid;
       argI += nConsumed) {
    const std::string arg = argv[argI];
    const bool hasValue = argI + 1 < argc;
    const std::string next = hasValue ? argv[argI + 1] : "";

    if (arg == "--endpoint" && hasValue)
      options.m_endpoint = next;
    else if (arg == "--instance" && hasValue)
      options.m_instance = next;
    else if (arg == "--name" && hasValue)
      options.m_hello.m_InstanceName = next;
    else if (arg == "--channel" && hasValue && parse_number(next, 1, 16, value))
      options.m_channel = value;
    else if (
      arg == "--mode" && hasValue && (next == "play" || next == "control"))
      options.m_hello.m_mode
        = next == "play" ? InstanceMode::PLAY : InstanceMode::CONTROL;
    else if (
      arg == "--velocity" && hasValue && parse_number(next, 1, 127, value))
      options.m_velocity = value;
    else if (
      arg == "--duration" && hasValue && parse_number(next, 1, 60000, value))
      options.m_DurationMs = value;
    else if (!arg.empty() && arg[0] != '-') {
      options.m_events.push_back(arg);
      nConsumed = 1; // a positional argument takes no value
    } else
      options.m_IsValid = false;
    if (arg[0] == '-')
      nConsumed = 2;
  }
  if (options.m_endpoint.empty())
    options.m_endpoint = GOBridgeEndpoint::getDefaultName(options.m_instance);
  return options;
}

/** Expands the positional arguments into MIDI messages. */
bool build_messages(
  const Options &options, std::vector<std::vector<uint8_t>> &outMessages) {
  const uint8_t channelBits = static_cast<uint8_t>(options.m_channel - 1);
  bool isValid = true;

  outMessages.clear();
  for (const std::string &event : options.m_events) {
    const size_t dashPos = event.find('-');
    const size_t equalPos = event.find('=');
    unsigned low = 0;
    unsigned high = 0;
    unsigned value = 0;

    if (event.rfind("cc:", 0) == 0 && equalPos != std::string::npos) {
      isValid = isValid
        && parse_number(event.substr(3, equalPos - 3), 0, 119, low)
        && parse_number(event.substr(equalPos + 1), 0, 127, value);
      if (isValid)
        outMessages.push_back(
          {static_cast<uint8_t>(0xB0 | channelBits),
           static_cast<uint8_t>(low),
           static_cast<uint8_t>(value)});
    } else {
      isValid = isValid
        && (dashPos == std::string::npos
              ? parse_number(event, 0, 127, low)
                && parse_number(event, 0, 127, high)
              : parse_number(event.substr(0, dashPos), 0, 127, low)
                && parse_number(event.substr(dashPos + 1), low, 127, high));
      for (unsigned note = low; isValid && note <= high; ++note)
        outMessages.push_back(
          {static_cast<uint8_t>(0x90 | channelBits),
           static_cast<uint8_t>(note),
           static_cast<uint8_t>(options.m_velocity)});
    }
  }
  return isValid;
}

/** Sends HELLO and waits for WELCOME. */
bool handshake(
  GOBridgeStream &stream,
  const GOBridgeHello &hello,
  GOBridgeWelcome &outWelcome) {
  std::vector<uint8_t> buffer;
  std::vector<GOBridgeFrame> frames;
  GOBridgeFrameDecoder decoder;
  const auto deadline = std::chrono::steady_clock::now()
    + std::chrono::milliseconds(HANDSHAKE_TIMEOUT_MS);
  bool isOpen = true;

  GOBridgeFrameEncoder::appendHello(hello, buffer);
  isOpen = stream.Write(buffer.data(), buffer.size());
  while (isOpen && frames.empty()
         && std::chrono::steady_clock::now() < deadline) {
    uint8_t bytes[128];

    stream.WaitReadable(100);

    const int nRead = stream.Read(sizeof(bytes), bytes);

    isOpen = nRead >= 0 && decoder.Feed(bytes, nRead > 0 ? nRead : 0, frames);
  }
  return isOpen && !frames.empty()
    && GOBridgeFrameDecoder::parseWelcome(frames[0], outWelcome);
}

bool send_message(GOBridgeStream &stream, const uint8_t *pBytes) {
  std::vector<uint8_t> buffer;

  GOBridgeFrameEncoder::appendMidi(pBytes, MIDI_MESSAGE_SIZE, buffer);
  return stream.Write(buffer.data(), buffer.size());
}

/** Plays the messages: a note on is followed by its note off. */
bool play(
  GOBridgeStream &stream,
  const std::vector<std::vector<uint8_t>> &messages,
  unsigned durationMs) {
  bool isOpen = true;

  for (const std::vector<uint8_t> &message : messages) {
    const bool isNote = (message[0] & 0xF0) == 0x90;

    std::cout << (isNote ? "note " : "cc ") << +message[1] << " " << +message[2]
              << std::endl;
    isOpen = isOpen && send_message(stream, message.data());
    if (isOpen && isNote) {
      const uint8_t noteOff[]
        = {static_cast<uint8_t>(0x80 | (message[0] & 0x0F)), message[1], 0};

      std::this_thread::sleep_for(std::chrono::milliseconds(durationMs));
      isOpen = send_message(stream, noteOff);
    }
  }
  if (isOpen) {
    std::vector<uint8_t> buffer;

    GOBridgeFrameEncoder::appendReset(buffer);
    isOpen = stream.Write(buffer.data(), buffer.size());
  }
  return isOpen;
}

} // namespace

int main(int argc, char **argv) {
  const Options options = parse_options(argc, argv);
  std::vector<std::vector<uint8_t>> messages;
  GOBridgeWelcome welcome;
  int exitCode = 0;

  if (!options.m_IsValid || !build_messages(options, messages)) {
    std::cerr << USAGE;
    exitCode = 2;
  } else {
    auto oStream = GOBridgeStream::connect(options.m_endpoint);

    if (!oStream) {
      std::cerr << "Nobody listens at " << options.m_endpoint << "\n";
      exitCode = 1;
    } else if (!handshake(*oStream, options.m_hello, welcome)) {
      std::cerr << "No valid WELCOME from the server\n";
      exitCode = 1;
    } else if (welcome.m_result != WelcomeResult::OK) {
      std::cerr << "The server refused the connection, result "
                << +static_cast<uint8_t>(welcome.m_result) << "\n";
      exitCode = 1;
    } else {
      std::cout << "Connected to " << welcome.m_ServerName << " at "
                << options.m_endpoint << std::endl;
      if (!play(*oStream, messages, options.m_DurationMs)) {
        std::cerr << "The connection was closed\n";
        exitCode = 1;
      }
    }
  }
  return exitCode;
}

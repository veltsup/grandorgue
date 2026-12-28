/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef GOBRIDGEPROTOCOL_H
#define GOBRIDGEPROTOCOL_H

#include <cstdint>

/**
 * Constants and wire types of the VST Orgue bridge protocol.
 *
 * The protocol runs over a local stream (a named pipe on Windows, a Unix
 * domain socket elsewhere). Every frame is a 4-byte header (type, reserved,
 * payload length as little-endian uint16) followed by the payload. All
 * integers are little-endian.
 */
namespace GOBridgeProtocol {

/**
 * Wire version. Incremented only on incompatible changes.
 *
 * Version 2: the channel of each MIDI message is the plugin's choice and is
 * delivered unchanged; the byte that held the instance's channel in a
 * version 1 HELLO is reserved.
 */
constexpr uint16_t VERSION = 2;

/** "GOBR" read as a little-endian uint32. Starts the HELLO payload. */
constexpr uint32_t MAGIC = 0x52424F47;

constexpr unsigned HEADER_SIZE = 4;
constexpr unsigned MAX_PAYLOAD = 64;
constexpr unsigned MAX_CONNECTIONS = 32;
constexpr unsigned HANDSHAKE_TIMEOUT_MS = 2000;
constexpr unsigned NAME_LENGTH = 32;

constexpr unsigned HELLO_PAYLOAD_SIZE = 4 + 2 + 1 + 1 + NAME_LENGTH;
constexpr unsigned WELCOME_PAYLOAD_SIZE = 2 + 1 + 1 + NAME_LENGTH;
constexpr unsigned MIDI_PAYLOAD_SIZE = 4;
constexpr unsigned MIDI_MESSAGE_SIZE = 3;

enum class FrameType : uint8_t {
  HELLO = 1,   // client -> server, first frame
  WELCOME = 2, // server -> client, answer to HELLO
  MIDI = 3,    // client -> server, one channel message
  RESET = 4,   // client -> server, release the instance's sounding notes
  STATUS = 5,  // server -> client, reserved for a later protocol version
};

enum class InstanceMode : uint8_t { PLAY = 0, CONTROL = 1 };

enum class WelcomeResult : uint8_t {
  OK = 0,
  VERSION_MISMATCH = 1,
  TOO_MANY_CONNECTIONS = 2,
  BAD_HELLO = 3,
};

/** @return true if the value is one of the FrameType values */
bool isKnownFrameType(uint8_t type);

/**
 * Checks that a message is an allowed channel message: a status byte
 * 0x80-0xBF (Note Off, Note On, Poly Aftertouch, Control Change) followed by
 * exactly two data bytes below 0x80. Everything else, notably SysEx and
 * Program Change, is rejected.
 */
bool isAllowedMidiMessage(const uint8_t *pBytes, unsigned nBytes);

} // namespace GOBridgeProtocol

#endif /* GOBRIDGEPROTOCOL_H */

/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef GOBRIDGEFRAMECODEC_H
#define GOBRIDGEFRAMECODEC_H

#include <cstdint>
#include <string>
#include <vector>

#include "gobridge/GOBridgeProtocol.h"

/** One decoded frame: its type and its raw payload. */
struct GOBridgeFrame {
  GOBridgeProtocol::FrameType m_type = GOBridgeProtocol::FrameType::RESET;
  std::vector<uint8_t> m_payload;
};

/** Contents of a HELLO frame. */
struct GOBridgeHello {
  uint16_t m_version = GOBridgeProtocol::VERSION;
  GOBridgeProtocol::InstanceMode m_mode = GOBridgeProtocol::InstanceMode::PLAY;
  std::string m_InstanceName; // UTF-8, at most NAME_LENGTH bytes on the wire
};

/** Contents of a WELCOME frame. */
struct GOBridgeWelcome {
  uint16_t m_version = GOBridgeProtocol::VERSION;
  GOBridgeProtocol::WelcomeResult m_result
    = GOBridgeProtocol::WelcomeResult::OK;
  std::string m_ServerName; // UTF-8, at most NAME_LENGTH bytes on the wire
};

/**
 * Decodes frames from a byte stream that may arrive in pieces of any size.
 *
 * The decoder checks the header of every frame: a known type, a zero reserved
 * byte and a payload length allowed for that type. Any violation marks the
 * stream as broken; the connection must then be closed. Payload contents are
 * checked by the parse functions.
 */
class GOBridgeFrameDecoder {
private:
  std::vector<uint8_t> m_pending;
  bool m_IsBroken = false;

public:
  /**
   * Adds received bytes and appends every complete frame to ioFrames.
   * @param pBytes the received bytes
   * @param nBytes the number of received bytes
   * @param ioFrames complete frames are appended here
   * @return false if the stream is broken (now or earlier)
   */
  bool Feed(
    const uint8_t *pBytes,
    unsigned nBytes,
    std::vector<GOBridgeFrame> &ioFrames);

  bool IsBroken() const { return m_IsBroken; }

  /** @return the number of buffered bytes of an incomplete frame */
  unsigned GetNPendingBytes() const { return m_pending.size(); }

  /**
   * Parses a HELLO frame.
   *
   * A HELLO with another protocol version is accepted with only m_version
   * filled, so that the server can answer VERSION_MISMATCH.
   * @return false if the frame is not a HELLO, the magic is wrong, or a
   *   current-version HELLO has a bad size, a nonzero reserved byte or a bad
   *   mode
   */
  static bool parseHello(const GOBridgeFrame &frame, GOBridgeHello &outHello);

  /**
   * Parses a WELCOME frame. The server name is optional on the wire.
   * @return false if the frame is not a WELCOME or the result is unknown
   */
  static bool parseWelcome(
    const GOBridgeFrame &frame, GOBridgeWelcome &outWelcome);

  /**
   * Parses a MIDI frame.
   * @return false if the frame is not a MIDI frame or the message is not
   *   allowed (GOBridgeProtocol::isAllowedMidiMessage)
   */
  static bool parseMidi(
    const GOBridgeFrame &frame,
    uint8_t outBytes[GOBridgeProtocol::MIDI_MESSAGE_SIZE]);
};

/** Appends encoded frames to a buffer. */
class GOBridgeFrameEncoder {
public:
  static void appendHello(
    const GOBridgeHello &hello, std::vector<uint8_t> &ioBuffer);
  static void appendWelcome(
    const GOBridgeWelcome &welcome, std::vector<uint8_t> &ioBuffer);

  /**
   * Appends a MIDI frame. The caller is responsible for passing an allowed
   * message; the server checks it again.
   */
  static void appendMidi(
    const uint8_t *pBytes, unsigned nBytes, std::vector<uint8_t> &ioBuffer);
  static void appendReset(std::vector<uint8_t> &ioBuffer);

  /**
   * Truncates a UTF-8 string to at most maxBytes bytes without splitting a
   * multi-byte character.
   */
  static std::string truncateUtf8(const std::string &text, unsigned maxBytes);
};

#endif /* GOBRIDGEFRAMECODEC_H */

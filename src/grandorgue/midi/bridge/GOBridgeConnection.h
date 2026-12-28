/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOBRIDGECONNECTION_H
#define GOBRIDGECONNECTION_H

#include <bitset>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "gobridge/GOBridgeFrameCodec.h"

/**
 * The protocol state of one VST Orgue connection, independent of the
 * transport: bytes go in, MIDI messages for GrandOrgue and reply bytes for
 * the plugin come out.
 *
 * A connection starts in AWAITING_HELLO and must send a valid HELLO before
 * the handshake timeout. In ACTIVE it delivers the allowed MIDI messages
 * unchanged, on the channel the plugin chose, and remembers which notes are
 * held on which channel, so that they can be released when the plugin sends
 * RESET or the connection closes. Any protocol violation closes the
 * connection.
 */
class GOBridgeConnection {
public:
  enum class State { AWAITING_HELLO, ACTIVE, CLOSED };

  /** Receives one MIDI message of MIDI_MESSAGE_SIZE bytes. */
  using DeliverFunction = std::function<void(const uint8_t *pBytes)>;

private:
  static constexpr unsigned N_CHANNELS = 16;
  static constexpr unsigned N_NOTES = 128;

  const DeliverFunction f_deliver;
  const uint64_t m_HandshakeDeadlineMs;
  GOBridgeFrameDecoder m_decoder;
  std::vector<GOBridgeFrame> m_frames;
  State m_state = State::AWAITING_HELLO;
  GOBridgeHello m_hello;
  /** Bit channelI * N_NOTES + note is set while the note is held */
  std::bitset<N_CHANNELS * N_NOTES> m_HeldNotes;

  /** Handles the first frame: answers with WELCOME and activates or closes. */
  void ProcessHello(
    const GOBridgeFrame &frame,
    bool isAccepting,
    const std::string &serverName,
    std::vector<uint8_t> &ioReply);

  /** Handles a frame received in ACTIVE. */
  void ProcessActiveFrame(const GOBridgeFrame &frame);

  /** Tracks held notes and delivers the message. */
  void DeliverMidi(const uint8_t *pBytes);

  /** Delivers a Note Off for every held note, on its channel. */
  void ReleaseHeldNotes();

public:
  /**
   * @param fDeliver receives the MIDI messages for GrandOrgue
   * @param nowMs the current time on a monotonic clock, in milliseconds
   */
  GOBridgeConnection(DeliverFunction fDeliver, uint64_t nowMs);

  /**
   * Processes bytes received from the plugin.
   * @param pBytes the received bytes
   * @param nBytes the number of received bytes
   * @param isAccepting false if the server has no room for one more active
   *   connection: a HELLO is then refused with TOO_MANY_CONNECTIONS
   * @param serverName the name sent in WELCOME
   * @param ioReply bytes to send to the plugin are appended here
   */
  void ProcessBytes(
    const uint8_t *pBytes,
    unsigned nBytes,
    bool isAccepting,
    const std::string &serverName,
    std::vector<uint8_t> &ioReply);

  /** Closes the connection if the HELLO has not arrived in time. */
  void CheckTimeout(uint64_t nowMs);

  /** Releases the held notes and closes the connection. Idempotent. */
  void Close();

  State GetState() const { return m_state; }
  bool IsClosed() const { return m_state == State::CLOSED; }
  bool IsActive() const { return m_state == State::ACTIVE; }

  /** @return true for an active connection of a control-mode instance */
  bool IsControlMode() const;

  /** The HELLO of an active connection. */
  const GOBridgeHello &GetHello() const { return m_hello; }

  /** The number of held notes on all channels */
  unsigned GetNHeldNotes() const { return m_HeldNotes.count(); }
};

#endif /* GOBRIDGECONNECTION_H */

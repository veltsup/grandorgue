/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUESENDER_H
#define VSTORGUESENDER_H

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "gobridge/GOBridgeProtocol.h"

#include "VSTOrgueEventRing.h"

class GOBridgeStream;

/**
 * The connection of one plugin instance to GrandOrgue, kept by a thread of
 * its own.
 *
 * The audio thread hands over MIDI messages through a lock-free ring and
 * changes the mode, the delay and the reset request through atomics, so it
 * never waits. The sender thread connects, retrying
 * every retry interval, and sends each event when its time plus the delay
 * has come. Events that arrive while there is no connection are dropped, so
 * a reconnection never plays a burst of stale notes. A change of mode
 * reconnects, because the mode is part of the handshake. The channel is
 * part of each message.
 */
class VSTOrgueSender {
public:
  /** The connection state shown to the user */
  enum class Status : uint8_t {
    NOT_CONNECTED,
    CONNECTED,
    /** GrandOrgue speaks another protocol version */
    VERSION_MISMATCH,
    /** GrandOrgue refused the connection, e.g. too many instances */
    REFUSED,
  };

  /** The status as a parameter has one step per status after the first */
  static constexpr unsigned N_STATUS_STEPS = 3;

  static constexpr unsigned RING_CAPACITY = 1024;

  /** How the sender connects */
  struct Options {
    std::string m_EndpointName;
    /** Shown in GrandOrgue's log */
    std::string m_InstanceName = "VST Orgue";
    unsigned m_RetryMs = 1000;
    unsigned m_PollMs = 1;
  };

private:
  const Options m_options;
  VSTOrgueEventRing<RING_CAPACITY> m_ring;
  /** The mode requested by the audio thread */
  std::atomic<GOBridgeProtocol::InstanceMode> m_mode
    = GOBridgeProtocol::InstanceMode::PLAY;
  std::atomic<int64_t> m_DelayUs = 0;
  std::atomic<bool> m_IsResetRequested = false;
  std::atomic<Status> m_status = Status::NOT_CONNECTED;
  std::atomic<bool> m_IsStopping = false;
  std::thread m_thread;

  // used by the sender thread only
  std::unique_ptr<GOBridgeStream> o_stream;
  GOBridgeProtocol::InstanceMode m_ConnectedMode
    = GOBridgeProtocol::InstanceMode::PLAY;
  int64_t m_NextAttemptUs = 0;
  std::vector<uint8_t> m_frames;

  void Run();

  /** One cycle of the thread: connect if due, then send what is due. */
  void Cycle(int64_t nowUs);

  /** Connects and performs the handshake; sets the status. */
  void Connect(GOBridgeProtocol::InstanceMode mode);

  /** Sends RESET if connected, then closes the connection. */
  void Disconnect();

  /** Notices a connection closed by GrandOrgue. */
  void CheckClosed();

public:
  explicit VSTOrgueSender(Options options);
  ~VSTOrgueSender();

  /** Starts the thread. Not real-time safe. */
  void Start();

  /** Releases GrandOrgue's notes, closes the connection, joins the thread. */
  void Stop();

  // Real-time safe: may be called from the audio thread

  /** @return false if the ring is full and the event is dropped */
  bool Push(const VSTOrgueEvent &event) { return m_ring.Push(event); }

  /** Asks GrandOrgue to release the notes of this instance. */
  void RequestReset() { m_IsResetRequested = true; }

  void SetMode(GOBridgeProtocol::InstanceMode mode) { m_mode = mode; }
  void SetDelayMs(unsigned delayMs) { m_DelayUs = int64_t(delayMs) * 1000; }
  Status GetStatus() const { return m_status; }
  unsigned GetNDropped() const { return m_ring.GetNDropped(); }

  /** The text shown to the user, e.g. "Connected" */
  static const char *getStatusName(Status status);

  /** The status as a normalised parameter value */
  static double statusToNormalized(Status status);

  /** The status of a normalised parameter value */
  static Status statusFromNormalized(double normalized);

  /** The current time on the steady clock, in microseconds */
  static int64_t nowUs();
};

#endif /* VSTORGUESENDER_H */

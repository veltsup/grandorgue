/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUEEVENTRING_H
#define VSTORGUEEVENTRING_H

#include <array>
#include <atomic>
#include <cstdint>

#include "gobridge/GOBridgeProtocol.h"

/** A MIDI message with the time it is due, on the steady clock. */
struct VSTOrgueEvent {
  int64_t m_TimeUs = 0;
  uint8_t m_message[GOBridgeProtocol::MIDI_MESSAGE_SIZE] = {};
};

/**
 * A lock-free queue from one writer (the audio thread) to one reader (the
 * sender thread). The writer never waits and never allocates: when the queue
 * is full, the event is dropped and counted.
 *
 * @tparam CAPACITY the number of slots, a power of two; one slot stays empty
 */
template <unsigned CAPACITY> class VSTOrgueEventRing {
  static_assert(
    CAPACITY >= 2 && (CAPACITY & (CAPACITY - 1)) == 0,
    "CAPACITY must be a power of two");

private:
  static constexpr unsigned MASK = CAPACITY - 1;

  std::array<VSTOrgueEvent, CAPACITY> m_events;
  /** The next slot to write; written by the writer only */
  std::atomic<unsigned> m_WriteIndex = 0;
  /** The next slot to read; written by the reader only */
  std::atomic<unsigned> m_ReadIndex = 0;
  std::atomic<unsigned> m_NDropped = 0;

public:
  /** Writer: @return false if the queue is full and the event is dropped */
  bool Push(const VSTOrgueEvent &event) {
    const unsigned writeIndex = m_WriteIndex.load(std::memory_order_relaxed);
    const unsigned nextIndex = (writeIndex + 1) & MASK;
    const bool isRoom
      = nextIndex != m_ReadIndex.load(std::memory_order_acquire);

    if (isRoom) {
      m_events[writeIndex] = event;
      m_WriteIndex.store(nextIndex, std::memory_order_release);
    } else
      m_NDropped.fetch_add(1, std::memory_order_relaxed);
    return isRoom;
  }

  /** Reader: copies the oldest event without removing it. */
  bool Peek(VSTOrgueEvent &outEvent) const {
    const unsigned readIndex = m_ReadIndex.load(std::memory_order_relaxed);
    const bool hasEvent
      = readIndex != m_WriteIndex.load(std::memory_order_acquire);

    if (hasEvent)
      outEvent = m_events[readIndex];
    return hasEvent;
  }

  /** Reader: removes the oldest event; call after a successful Peek(). */
  void Drop() {
    const unsigned readIndex = m_ReadIndex.load(std::memory_order_relaxed);

    m_ReadIndex.store((readIndex + 1) & MASK, std::memory_order_release);
  }

  /** Reader: removes the oldest event and returns it. */
  bool Pop(VSTOrgueEvent &outEvent) {
    const bool hasEvent = Peek(outEvent);

    if (hasEvent)
      Drop();
    return hasEvent;
  }

  /** The number of events dropped because the queue was full */
  unsigned GetNDropped() const {
    return m_NDropped.load(std::memory_order_relaxed);
  }
};

#endif /* VSTORGUEEVENTRING_H */

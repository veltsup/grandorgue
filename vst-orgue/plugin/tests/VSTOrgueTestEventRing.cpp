/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include <thread>

#include "VSTOrgueEventRing.h"

#include "check.h"

static VSTOrgueEvent make_event(int64_t timeUs) {
  VSTOrgueEvent event;

  event.m_TimeUs = timeUs;
  event.m_message[1] = uint8_t(timeUs & 0x7F);
  return event;
}

static void test_fifo_and_full() {
  VSTOrgueEventRing<4> ring; // holds three events
  VSTOrgueEvent event;

  CHECK(!ring.Peek(event));
  CHECK(ring.Push(make_event(1)));
  CHECK(ring.Push(make_event(2)));
  CHECK(ring.Push(make_event(3)));
  CHECK(!ring.Push(make_event(4)));
  CHECK_EQ(ring.GetNDropped(), 1u);
  CHECK(ring.Peek(event));
  CHECK_EQ(event.m_TimeUs, 1);
  CHECK(ring.Peek(event)); // peeking does not remove
  CHECK_EQ(event.m_TimeUs, 1);
  ring.Drop();
  CHECK(ring.Pop(event));
  CHECK_EQ(event.m_TimeUs, 2);
  CHECK(ring.Push(make_event(5))); // wraps around
  CHECK(ring.Pop(event));
  CHECK_EQ(event.m_TimeUs, 3);
  CHECK(ring.Pop(event));
  CHECK_EQ(event.m_TimeUs, 5);
  CHECK(!ring.Pop(event));
}

/** One writer and one reader at the same time: nothing lost or reordered. */
static void test_concurrent() {
  constexpr int64_t N_EVENTS = 200000;
  VSTOrgueEventRing<64> ring;
  int64_t nextExpected = 0;
  bool isInOrder = true;
  std::thread writer([&ring]() {
    for (int64_t eventI = 0; eventI < N_EVENTS; ++eventI)
      while (!ring.Push(make_event(eventI)))
        std::this_thread::yield();
  });

  while (nextExpected < N_EVENTS) {
    VSTOrgueEvent event;

    if (ring.Pop(event)) {
      isInOrder = isInOrder && event.m_TimeUs == nextExpected
        && event.m_message[1] == uint8_t(nextExpected & 0x7F);
      ++nextExpected;
    } else
      std::this_thread::yield();
  }
  writer.join();
  CHECK(isInOrder);
}

int main() {
  test_fifo_and_full();
  test_concurrent();
  return check_result();
}

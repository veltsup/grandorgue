/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOTESTBRIDGESERVER_H
#define GOTESTBRIDGESERVER_H

#include <string>

#include "GOTest.h"

/**
 * Coverage for GOBridgeServer over a real local endpoint: a client plays
 * notes through it, and the held notes are released when the client
 * disconnects or the server stops.
 */
class GOTestBridgeServer : public GOTest {
private:
  static const std::string TEST_NAME;

  /** Notes arrive on the HELLO channel; a disconnect releases held notes. */
  void TestPlayAndDisconnect();

  /** Stopping the server releases the notes still held. */
  void TestStopReleasesNotes();

  /** A second server cannot take an endpoint that is in use. */
  void TestEndpointInUse();

public:
  std::string GetName() override { return TEST_NAME; }
  void run() override;
};

#endif /* GOTESTBRIDGESERVER_H */

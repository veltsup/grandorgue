/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOTESTBRIDGECONNECTION_H
#define GOTESTBRIDGECONNECTION_H

#include <string>

#include "GOTest.h"

/**
 * Coverage for GOBridgeConnection, the protocol state of one VST Orgue
 * connection: the handshake and its refusals, channel forcing, the MIDI
 * filter, held-note release and protocol violations.
 */
class GOTestBridgeConnection : public GOTest {
private:
  static const std::string TEST_NAME;

  /** A valid HELLO is answered with WELCOME OK and activates. */
  void TestHandshake();

  /** Wrong magic, another version and a full server are refused. */
  void TestHandshakeRefusals();

  /** Without a HELLO the connection closes at the timeout. */
  void TestHandshakeTimeout();

  /** MIDI before HELLO closes the connection without delivering. */
  void TestMidiBeforeHello();

  /** Messages get the HELLO channel; disallowed ones are dropped. */
  void TestChannelPassThroughAndFilter();

  /** RESET and Close() release exactly the held notes. */
  void TestHeldNotesRelease();

  /** A second HELLO and a broken stream close the connection. */
  void TestProtocolViolations();

public:
  std::string GetName() override { return TEST_NAME; }
  void run() override;
};

#endif /* GOTESTBRIDGECONNECTION_H */

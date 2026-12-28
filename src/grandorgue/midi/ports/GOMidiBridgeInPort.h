/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOMIDIBRIDGEINPORT_H
#define GOMIDIBRIDGEINPORT_H

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "GOMidiInPort.h"

class GOBridgeServer;

/**
 * The "VST Orgue" MIDI input device: receives MIDI from VST Orgue plugin
 * instances over a local connection instead of from a MIDI driver.
 *
 * Opening the port starts a GOBridgeServer; opening it again while it is
 * open keeps the connections. Closing the port stops the server, which first
 * releases every note the plugins still hold.
 */
class GOMidiBridgeInPort : public GOMidiInPort {
private:
  const std::string m_EndpointName;
  std::unique_ptr<GOBridgeServer> o_server;
  /** Serialises Receive() from the server thread with Open() */
  std::mutex m_ReceiveMutex;

  /** Passes a message from the server thread to GrandOrgue. */
  void DeliverMessage(const uint8_t *pBytes);

public:
  /**
   * @param midi the MIDI system
   * @param fullName the device name shown to the user
   * @param endpointName where the server listens, see GOBridgeEndpoint
   */
  GOMidiBridgeInPort(
    GOMidiSystem *midi,
    const wxString &fullName,
    const std::string &endpointName);
  ~GOMidiBridgeInPort() override;

  using GOMidiInPort::Open;
  bool Open(unsigned id, int channelShift) override;
  void Close() override;
};

#endif /* GOMIDIBRIDGEINPORT_H */

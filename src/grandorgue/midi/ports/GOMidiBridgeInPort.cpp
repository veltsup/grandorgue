/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOMidiBridgeInPort.h"

#include <wx/intl.h>
#include <wx/log.h>

#include <vector>

#include "gobridge/GOBridgeProtocol.h"
#include "midi/bridge/GOBridgeServer.h"

#include "GOMidiBridgePortFactory.h"
#include "go_defs.h"

GOMidiBridgeInPort::GOMidiBridgeInPort(
  GOMidiSystem *midi, const wxString &fullName, const std::string &endpointName)
  : GOMidiInPort(
    midi,
    GOMidiBridgePortFactory::PORT_NAME,
    GOMidiBridgePortFactory::API_NAME,
    GOMidiBridgePortFactory::DEVICE_NAME,
    fullName),
    m_EndpointName(endpointName) {}

GOMidiBridgeInPort::~GOMidiBridgeInPort() { Close(); }

void GOMidiBridgeInPort::DeliverMessage(const uint8_t *pBytes) {
  std::lock_guard<std::mutex> lock(m_ReceiveMutex);

  Receive(std::vector<unsigned char>(
    pBytes, pBytes + GOBridgeProtocol::MIDI_MESSAGE_SIZE));
}

bool GOMidiBridgeInPort::Open(unsigned id, int channelShift) {
  std::lock_guard<std::mutex> lock(m_ReceiveMutex);

  if (!o_server) {
    std::string error;

    o_server = std::make_unique<GOBridgeServer>(
      std::string("GrandOrgue ") + APP_VERSION,
      [this](const uint8_t *pBytes) { DeliverMessage(pBytes); },
      [](const std::string &message) {
        wxLogMessage("%s", wxString::FromUTF8(message));
      });
    // set before the server thread can deliver anything
    m_IsActive = true;
    if (!o_server->StartListening(m_EndpointName, error)) {
      // not an error: usually another GrandOrgue is already listening
      wxLogWarning(
        _("Cannot start the VST Orgue connection at %s: %s"),
        wxString::FromUTF8(m_EndpointName),
        wxString::FromUTF8(error));
      o_server.reset();
    }
  }
  m_IsActive = bool(o_server);
  return GOMidiInPort::Open(id, channelShift);
}

void GOMidiBridgeInPort::Close() {
  // stopping delivers Note Off for the held notes, so the port is still active
  o_server.reset();
  m_IsActive = false;
  GOMidiInPort::Close();
}

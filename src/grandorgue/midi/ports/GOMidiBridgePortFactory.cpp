/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOMidiBridgePortFactory.h"

#include "config/GOConfig.h"
#include "gobridge/GOBridgeEndpoint.h"
#include "midi/GOMidiSystem.h"

#include "GOMidiBridgeInPort.h"

const wxString GOMidiBridgePortFactory::PORT_NAME = wxT("Bridge");
const wxString GOMidiBridgePortFactory::API_NAME = wxT("VST Orgue");
// must not contain "GrandOrgue": GOMidiPort::IsToUse() skips such devices
const wxString GOMidiBridgePortFactory::DEVICE_NAME = wxT("VST Orgue");

const std::vector<wxString> &GOMidiBridgePortFactory::getApis() {
  static const std::vector<wxString> apis = {API_NAME};

  return apis;
}

void GOMidiBridgePortFactory::addMissingInDevices(
  GOMidiSystem *midi,
  const GOPortsConfig &portsConfig,
  ptr_vector<GOMidiPort> &ports) {
  if (portsConfig.IsEnabled(PORT_NAME, API_NAME)) {
    bool isFound = false;

    for (const GOMidiPort *pPort : ports)
      if (pPort && pPort->IsEqualTo(PORT_NAME, API_NAME, DEVICE_NAME))
        isFound = true;
    if (!isFound) {
      // GOConfig keeps "-<name>" for an instance started with --instance
      const wxString instanceName
        = midi->GetConfig().GetInstanceName().AfterFirst('-');

      // the only device of its kind, so its name needs no API prefix
      ports.push_back(new GOMidiBridgeInPort(
        midi,
        DEVICE_NAME,
        GOBridgeEndpoint::getDefaultName(instanceName.ToStdString())));
    }
  }
}

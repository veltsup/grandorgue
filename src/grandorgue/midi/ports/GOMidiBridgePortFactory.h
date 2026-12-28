/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOMIDIBRIDGEPORTFACTORY_H
#define GOMIDIBRIDGEPORTFACTORY_H

#include <wx/string.h>

#include <vector>

#include "config/GOPortsConfig.h"
#include "ptrvector.h"

class GOMidiPort;
class GOMidiSystem;

/**
 * Creates the single "VST Orgue" input device that receives MIDI from the
 * VST Orgue plugin. The user can turn the port off in the settings.
 */
class GOMidiBridgePortFactory {
public:
  static const wxString PORT_NAME;
  /** Shown as the checkbox that enables the port */
  static const wxString API_NAME;
  static const wxString DEVICE_NAME;

  static const std::vector<wxString> &getApis();

  /**
   * Adds the VST Orgue device if the port is enabled and the device is not
   * in the list yet.
   */
  static void addMissingInDevices(
    GOMidiSystem *midi,
    const GOPortsConfig &portsConfig,
    ptr_vector<GOMidiPort> &ports);
};

#endif /* GOMIDIBRIDGEPORTFACTORY_H */

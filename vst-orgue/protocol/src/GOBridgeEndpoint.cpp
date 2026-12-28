/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

#include "gobridge/GOBridgeEndpoint.h"

static constexpr unsigned MAX_INSTANCE_NAME_LENGTH = 32;

std::string GOBridgeEndpoint::sanitizeInstanceName(
  const std::string &instanceName) {
  std::string result = instanceName.substr(0, MAX_INSTANCE_NAME_LENGTH);

  for (char &c : result) {
    const bool isSafe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
      || (c >= '0' && c <= '9') || c == '-' || c == '_';

    if (!isSafe)
      c = '_';
  }
  return result;
}

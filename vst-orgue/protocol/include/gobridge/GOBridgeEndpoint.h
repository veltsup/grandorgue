/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef GOBRIDGEENDPOINT_H
#define GOBRIDGEENDPOINT_H

#include <string>

/** Names of the local endpoint that GrandOrgue listens at. */
class GOBridgeEndpoint {
public:
  /**
   * The default endpoint for the current user and a GrandOrgue instance.
   *
   * - Linux: $XDG_RUNTIME_DIR/grandorgue/bridge[-<instance>].sock, or
   *   /tmp/grandorgue-<uid>/... if XDG_RUNTIME_DIR is not set
   * - macOS: $TMPDIR/grandorgue/bridge[-<instance>].sock
   * - Windows: \\.\pipe\GrandOrgueBridge-<user SID>[-<instance>]
   *
   * @param instanceName GrandOrgue's --instance value; empty for the default
   */
  static std::string getDefaultName(const std::string &instanceName);

  /**
   * Replaces every character except ASCII letters, digits, '-' and '_' with
   * '_' and limits the length to 32 characters, so that the instance name is
   * safe in a file or pipe name.
   */
  static std::string sanitizeInstanceName(const std::string &instanceName);
};

#endif /* GOBRIDGEENDPOINT_H */

/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUEFAKESERVER_H
#define VSTORGUEFAKESERVER_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "gobridge/GOBridgeFrameCodec.h"
#include "gobridge/GOBridgeTransport.h"

/**
 * A fake GrandOrgue for the tests: listens at an endpoint, accepts one
 * plugin connection at a time, answers HELLO and records every frame.
 */
class VSTOrgueFakeServer {
public:
  using Bytes = std::vector<uint8_t>;

private:
  std::unique_ptr<GOBridgeListener> o_listener;
  std::unique_ptr<GOBridgeStream> o_client;
  GOBridgeFrameDecoder m_decoder;

  void ReadClient();

public:
  std::vector<GOBridgeFrame> m_frames;
  GOBridgeProtocol::WelcomeResult m_answer
    = GOBridgeProtocol::WelcomeResult::OK;

  explicit VSTOrgueFakeServer(const std::string &endpoint);
  ~VSTOrgueFakeServer();

  bool IsListening() const { return bool(o_listener); }

  /** Serves for a while: accepts, answers HELLO, records frames. */
  void Serve(unsigned durationMs);

  /** Closes the plugin's connection, as a GrandOrgue that goes away. */
  void DropClient() { o_client.reset(); }

  std::vector<GOBridgeHello> GetHellos() const;
  std::vector<Bytes> GetMidi() const;
  unsigned GetNResets() const;

  /** A private endpoint name, unique to the call */
  static std::string makeEndpoint(const std::string &caseName);

  /** Removes what an endpoint leaves in the file system. */
  static void removeEndpoint(const std::string &endpoint);
};

#endif /* VSTORGUEFAKESERVER_H */

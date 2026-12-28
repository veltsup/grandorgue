/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOBRIDGESERVER_H
#define GOBRIDGESERVER_H

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "threading/GOThread.h"

#include "GOBridgeConnection.h"

class GOBridgeListener;
class GOBridgeStream;

/**
 * Listens for VST Orgue plugin instances and serves them in its own thread.
 *
 * Each cycle reads the connections of control-mode instances first, so that
 * swell and registration changes are applied before the notes of the same
 * moment. MIDI messages are delivered from the server thread; when the
 * server stops, every held note is released.
 */
class GOBridgeServer : public GOThread {
public:
  /** Receives a line for GrandOrgue's log. Called from the server thread. */
  using LogFunction = std::function<void(const std::string &message)>;

private:
  /** One accepted connection. */
  struct Client {
    std::unique_ptr<GOBridgeStream> o_stream;
    GOBridgeConnection m_connection;

    Client(
      std::unique_ptr<GOBridgeStream> oStream,
      GOBridgeConnection::DeliverFunction fDeliver,
      uint64_t nowMs);
    ~Client();
  };

  const std::string m_ServerName;
  const GOBridgeConnection::DeliverFunction f_deliver;
  const LogFunction f_log;
  std::unique_ptr<GOBridgeListener> o_listener;
  std::vector<std::unique_ptr<Client>> mo_clients;
  std::atomic<unsigned> m_NActiveConnections = 0;

  /** Accepts the pending connections. */
  void AcceptClients(uint64_t nowMs);

  /** Reads, processes and answers one client. */
  void ServeClient(Client &client, uint64_t nowMs);

  /** Serves all clients, control-mode ones first, and drops closed ones. */
  void ServeClients(uint64_t nowMs);

  /** Closes all clients, releasing their held notes. */
  void CloseClients();

  void Log(const std::string &message) const;

protected:
  void Entry() override;

public:
  /**
   * @param serverName the name sent to the plugins in WELCOME
   * @param fDeliver receives the MIDI messages, in the server thread
   * @param fLog receives log lines, in the server thread; may be empty
   */
  GOBridgeServer(
    const std::string &serverName,
    GOBridgeConnection::DeliverFunction fDeliver,
    LogFunction fLog);
  ~GOBridgeServer() override;

  /**
   * Starts listening at the endpoint and starts the server thread.
   * @param outError a description of the failure, empty on success
   * @return false if the endpoint cannot be used
   */
  bool StartListening(const std::string &endpointName, std::string &outError);

  /** Asks the server thread to stop and wakes it up. */
  void MarkForStop() override;

  /** The number of connections that have completed the handshake. */
  unsigned GetNActiveConnections() const { return m_NActiveConnections; }
};

#endif /* GOBRIDGESERVER_H */

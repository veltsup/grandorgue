/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOBridgeServer.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "gobridge/GOBridgeTransport.h"

using namespace GOBridgeProtocol;

/** How long one wait for activity lasts; bounds the handshake timeout check */
static constexpr unsigned WAIT_TIMEOUT_MS = 100;
/** Connections still in the handshake count against this limit too */
static constexpr unsigned MAX_CLIENTS = 2 * MAX_CONNECTIONS;
static constexpr unsigned READ_BUFFER_SIZE = 512;

static uint64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
           std::chrono::steady_clock::now().time_since_epoch())
    .count();
}

static std::string describe(const GOBridgeHello &hello) {
  return "\"" + hello.m_InstanceName + "\""
    + (hello.m_mode == InstanceMode::CONTROL ? " (control)" : "");
}

GOBridgeServer::Client::Client(
  std::unique_ptr<GOBridgeStream> oStream,
  GOBridgeConnection::DeliverFunction fDeliver,
  uint64_t nowMs)
  : o_stream(std::move(oStream)), m_connection(std::move(fDeliver), nowMs) {}

GOBridgeServer::Client::~Client() = default;

GOBridgeServer::GOBridgeServer(
  const std::string &serverName,
  GOBridgeConnection::DeliverFunction fDeliver,
  LogFunction fLog)
  : m_ServerName(serverName),
    f_deliver(std::move(fDeliver)),
    f_log(std::move(fLog)) {}

GOBridgeServer::~GOBridgeServer() { Stop(); }

bool GOBridgeServer::StartListening(
  const std::string &endpointName, std::string &outError) {
  o_listener = GOBridgeListener::create(endpointName, outError);
  if (o_listener)
    Start();
  return bool(o_listener);
}

void GOBridgeServer::MarkForStop() {
  GOThread::MarkForStop();
  if (o_listener)
    o_listener->Wakeup();
}

void GOBridgeServer::Log(const std::string &message) const {
  if (f_log)
    f_log(message);
}

void GOBridgeServer::Entry() {
  std::vector<GOBridgeStream *> mpStreams;

  while (!ShouldStop()) {
    mpStreams.clear();
    for (const auto &oClient : mo_clients)
      mpStreams.push_back(oClient->o_stream.get());
    o_listener->Wait(mpStreams, WAIT_TIMEOUT_MS);
    if (!ShouldStop()) {
      const uint64_t nowMs = now_ms();

      AcceptClients(nowMs);
      ServeClients(nowMs);
    }
  }
  CloseClients();
}

void GOBridgeServer::AcceptClients(uint64_t nowMs) {
  std::unique_ptr<GOBridgeStream> oStream = o_listener->Accept();

  while (oStream) {
    // beyond the limit the connection is closed without an answer
    if (mo_clients.size() < MAX_CLIENTS)
      mo_clients.push_back(
        std::make_unique<Client>(std::move(oStream), f_deliver, nowMs));
    oStream = o_listener->Accept();
  }
}

void GOBridgeServer::ServeClient(Client &client, uint64_t nowMs) {
  GOBridgeConnection &connection = client.m_connection;
  const bool wasActive = connection.IsActive();
  uint8_t buffer[READ_BUFFER_SIZE];
  const int nRead = client.o_stream->Read(sizeof(buffer), buffer);
  std::vector<uint8_t> reply;

  if (nRead > 0)
    connection.ProcessBytes(
      buffer,
      static_cast<unsigned>(nRead),
      m_NActiveConnections < MAX_CONNECTIONS,
      m_ServerName,
      reply);
  else if (nRead < 0)
    connection.Close();
  connection.CheckTimeout(nowMs);
  if (!reply.empty() && !client.o_stream->Write(reply.data(), reply.size()))
    connection.Close();
  if (!wasActive && connection.IsActive()) {
    ++m_NActiveConnections;
    Log("VST Orgue connected: " + describe(connection.GetHello()));
  } else if (wasActive && connection.IsClosed()) {
    --m_NActiveConnections;
    Log("VST Orgue disconnected: " + describe(connection.GetHello()));
  }
}

void GOBridgeServer::ServeClients(uint64_t nowMs) {
  const unsigned nClients = mo_clients.size();
  std::vector<bool> areControl(nClients);

  for (unsigned clientI = 0; clientI < nClients; ++clientI)
    areControl[clientI] = mo_clients[clientI]->m_connection.IsControlMode();
  for (bool isControlPass : {true, false})
    for (unsigned clientI = 0; clientI < nClients; ++clientI)
      if (areControl[clientI] == isControlPass)
        ServeClient(*mo_clients[clientI], nowMs);
  mo_clients.erase(
    std::remove_if(
      mo_clients.begin(),
      mo_clients.end(),
      [](const std::unique_ptr<Client> &oClient) {
        return oClient->m_connection.IsClosed();
      }),
    mo_clients.end());
}

void GOBridgeServer::CloseClients() {
  for (const auto &oClient : mo_clients) {
    if (oClient->m_connection.IsActive())
      --m_NActiveConnections;
    oClient->m_connection.Close();
  }
  mo_clients.clear();
}

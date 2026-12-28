/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef GOBRIDGETRANSPORT_H
#define GOBRIDGETRANSPORT_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/**
 * One bidirectional local connection: a Unix domain socket on POSIX systems,
 * a named pipe on Windows. Accessible only to the current user.
 */
class GOBridgeStream {
public:
  virtual ~GOBridgeStream() = default;

  /**
   * Reads the available bytes without waiting.
   * @param nMaxBytes the size of the output buffer
   * @param outPBytes the output buffer
   * @return the number of bytes read, 0 if no data is available, -1 if the
   *   connection is closed or broken
   */
  virtual int Read(unsigned nMaxBytes, uint8_t *outPBytes) = 0;

  /**
   * Writes all bytes, waiting at most one second for buffer space.
   * @return false if the connection is closed or broken
   */
  virtual bool Write(const uint8_t *pBytes, unsigned nBytes) = 0;

  /**
   * Waits until data is available or the connection is closed.
   * @return true if Read() would not return 0
   */
  virtual bool WaitReadable(unsigned timeoutMs) = 0;

  /** The handle a GOBridgeListener waits on (a file descriptor on POSIX). */
  virtual intptr_t GetNativeHandle() const = 0;

  /**
   * Connects to a listening server.
   * @return the connection, or nullptr if nobody listens at the endpoint
   */
  static std::unique_ptr<GOBridgeStream> connect(
    const std::string &endpointName);
};

/**
 * The server side: listens at an endpoint and waits for new connections and
 * for data on accepted ones. All methods except Wakeup() must be called from
 * one thread.
 */
class GOBridgeListener {
public:
  virtual ~GOBridgeListener() = default;

  /**
   * Waits until a new connection is pending, one of the streams has data or
   * is closed, Wakeup() is called, or the timeout expires.
   */
  virtual void Wait(
    const std::vector<GOBridgeStream *> &mpStreams, unsigned timeoutMs)
    = 0;

  /**
   * @return a pending connection from the same user, or nullptr if there is
   *   none. Connections from other users are closed and skipped.
   */
  virtual std::unique_ptr<GOBridgeStream> Accept() = 0;

  /** Makes a Wait() in another thread return immediately. */
  virtual void Wakeup() = 0;

  virtual const std::string &GetEndpointName() const = 0;

  /**
   * Starts listening.
   * @param endpointName see GOBridgeEndpoint::getDefaultName()
   * @param outError a description of the failure, empty on success
   * @return the listener, or nullptr if the endpoint is in use or cannot be
   *   created
   */
  static std::unique_ptr<GOBridgeListener> create(
    const std::string &endpointName, std::string &outError);
};

#endif /* GOBRIDGETRANSPORT_H */

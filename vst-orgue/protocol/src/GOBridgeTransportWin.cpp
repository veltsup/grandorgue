/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

// Windows implementation of the bridge transport: overlapped named pipes in
// byte mode. The pipe's DACL grants access only to the current user, remote
// clients are rejected, and the first pipe instance is created with
// FILE_FLAG_FIRST_PIPE_INSTANCE so that a second server (or a process that
// took the name first) is detected.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <sddl.h>

#include <algorithm>
#include <cstring>

#include "gobridge/GOBridgeEndpoint.h"
#include "gobridge/GOBridgeTransport.h"

namespace {

constexpr DWORD WRITE_TIMEOUT_MS = 1000;
constexpr DWORD PIPE_BUFFER_SIZE = 4096;
constexpr unsigned READ_CHUNK_SIZE = 512;

std::string error_text(DWORD error) {
  return "Windows error " + std::to_string(error);
}

/** @return the current user's SID as a string, or "" */
std::string get_user_sid() {
  HANDLE token = nullptr;
  std::string sid;

  if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    DWORD size = 0;

    GetTokenInformation(token, TokenUser, nullptr, 0, &size);

    std::vector<uint8_t> buffer(size);
    char *pSidText = nullptr;

    if (
      size && GetTokenInformation(token, TokenUser, buffer.data(), size, &size)
      && ConvertSidToStringSidA(
        reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid, &pSidText)) {
      sid = pSidText;
      LocalFree(pSidText);
    }
    CloseHandle(token);
  }
  return sid;
}

/** One connected pipe end with a background overlapped read. */
class GOBridgeWinStream : public GOBridgeStream {
private:
  HANDLE m_pipe;
  HANDLE m_ReadEvent;
  HANDLE m_WriteEvent;
  OVERLAPPED m_ReadOverlapped;
  uint8_t m_ReadBuffer[READ_CHUNK_SIZE];
  std::vector<uint8_t> m_received;
  bool m_IsReadPending = false;
  bool m_IsBroken = false;

  /** Starts an overlapped read if none is pending. */
  void EnsureReadStarted() {
    if (!m_IsReadPending && !m_IsBroken) {
      std::memset(&m_ReadOverlapped, 0, sizeof(m_ReadOverlapped));
      m_ReadOverlapped.hEvent = m_ReadEvent;
      ResetEvent(m_ReadEvent);
      // Completes now or later; either way the event is set on completion
      if (
        ReadFile(
          m_pipe,
          m_ReadBuffer,
          sizeof(m_ReadBuffer),
          nullptr,
          &m_ReadOverlapped)
        || GetLastError() == ERROR_IO_PENDING)
        m_IsReadPending = true;
      else {
        m_IsBroken = true;
        SetEvent(m_ReadEvent); // let a waiting listener notice the close
      }
    }
  }

  /** Moves the result of a finished read into m_received. */
  void CollectRead() {
    DWORD nRead = 0;

    if (m_IsReadPending) {
      if (GetOverlappedResult(m_pipe, &m_ReadOverlapped, &nRead, FALSE)) {
        m_received.insert(m_received.end(), m_ReadBuffer, m_ReadBuffer + nRead);
        m_IsReadPending = false;
      } else if (GetLastError() != ERROR_IO_INCOMPLETE) {
        m_IsReadPending = false;
        m_IsBroken = true;
      }
    }
  }

public:
  explicit GOBridgeWinStream(HANDLE pipe)
    : m_pipe(pipe),
      m_ReadEvent(CreateEventA(nullptr, TRUE, FALSE, nullptr)),
      m_WriteEvent(CreateEventA(nullptr, TRUE, FALSE, nullptr)) {
    EnsureReadStarted();
  }

  ~GOBridgeWinStream() override {
    DWORD nRead = 0;

    if (m_IsReadPending) {
      CancelIoEx(m_pipe, &m_ReadOverlapped);
      // wait so that the cancelled read no longer writes into m_ReadBuffer
      GetOverlappedResult(m_pipe, &m_ReadOverlapped, &nRead, TRUE);
    }
    CloseHandle(m_pipe);
    CloseHandle(m_ReadEvent);
    CloseHandle(m_WriteEvent);
  }

  int Read(unsigned nMaxBytes, uint8_t *outPBytes) override {
    int result = 0;

    CollectRead();
    if (!m_received.empty()) {
      const unsigned n = std::min<unsigned>(
        nMaxBytes, static_cast<unsigned>(m_received.size()));

      std::memcpy(outPBytes, m_received.data(), n);
      m_received.erase(m_received.begin(), m_received.begin() + n);
      result = static_cast<int>(n);
    } else if (m_IsBroken)
      result = -1;
    EnsureReadStarted();
    if (!m_received.empty() || m_IsBroken)
      SetEvent(m_ReadEvent); // more to read: keep the listener awake
    return result;
  }

  bool Write(const uint8_t *pBytes, unsigned nBytes) override {
    OVERLAPPED overlapped;
    DWORD nWritten = 0;
    bool isOk = !m_IsBroken;

    std::memset(&overlapped, 0, sizeof(overlapped));
    overlapped.hEvent = m_WriteEvent;
    ResetEvent(m_WriteEvent);
    if (
      isOk && !WriteFile(m_pipe, pBytes, nBytes, nullptr, &overlapped)
      && GetLastError() != ERROR_IO_PENDING)
      isOk = false;
    if (
      isOk
      && WaitForSingleObject(m_WriteEvent, WRITE_TIMEOUT_MS) != WAIT_OBJECT_0) {
      CancelIoEx(m_pipe, &overlapped);
      GetOverlappedResult(m_pipe, &overlapped, &nWritten, TRUE);
      isOk = false;
    } else if (isOk)
      isOk = GetOverlappedResult(m_pipe, &overlapped, &nWritten, FALSE)
        && nWritten == nBytes;
    if (!isOk)
      m_IsBroken = true;
    return isOk;
  }

  bool WaitReadable(unsigned timeoutMs) override {
    CollectRead();
    if (m_received.empty() && !m_IsBroken) {
      EnsureReadStarted();
      if (WaitForSingleObject(m_ReadEvent, timeoutMs) == WAIT_OBJECT_0)
        CollectRead();
    }
    return !m_received.empty() || m_IsBroken;
  }

  intptr_t GetNativeHandle() const override {
    return reinterpret_cast<intptr_t>(m_ReadEvent);
  }
};

class GOBridgeWinListener : public GOBridgeListener {
private:
  const std::string m_EndpointName;
  PSECURITY_DESCRIPTOR p_SecurityDescriptor = nullptr;
  HANDLE m_PendingPipe = INVALID_HANDLE_VALUE;
  HANDLE m_ConnectEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
  HANDLE m_WakeupEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
  OVERLAPPED m_ConnectOverlapped;
  bool m_IsConnectPending = false;

  /**
   * Creates the next pipe instance and starts waiting for a client on it.
   * @return false with outError set on failure
   */
  bool StartNextInstance(bool isFirst, std::string &outError) {
    SECURITY_ATTRIBUTES attributes
      = {sizeof(SECURITY_ATTRIBUTES), p_SecurityDescriptor, FALSE};
    const DWORD openMode = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED
      | (isFirst ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
    bool isOk = true;

    m_PendingPipe = CreateNamedPipeA(
      m_EndpointName.c_str(),
      openMode,
      PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT
        | PIPE_REJECT_REMOTE_CLIENTS,
      PIPE_UNLIMITED_INSTANCES,
      PIPE_BUFFER_SIZE,
      PIPE_BUFFER_SIZE,
      0,
      &attributes);
    if (
      isFirst && m_PendingPipe != INVALID_HANDLE_VALUE
      && GetLastError() == ERROR_ALREADY_EXISTS) {
      // Wine creates another instance instead of failing
      CloseHandle(m_PendingPipe);
      m_PendingPipe = INVALID_HANDLE_VALUE;
      SetLastError(ERROR_ACCESS_DENIED);
    }
    if (m_PendingPipe == INVALID_HANDLE_VALUE) {
      const DWORD error = GetLastError();

      outError = error == ERROR_ACCESS_DENIED
        ? "another server is listening at " + m_EndpointName
        : "cannot create " + m_EndpointName + ": " + error_text(error);
      isOk = false;
    } else {
      std::memset(&m_ConnectOverlapped, 0, sizeof(m_ConnectOverlapped));
      m_ConnectOverlapped.hEvent = m_ConnectEvent;
      ResetEvent(m_ConnectEvent);
      m_IsConnectPending = true;
      if (!ConnectNamedPipe(m_PendingPipe, &m_ConnectOverlapped)) {
        const DWORD error = GetLastError();

        if (error == ERROR_PIPE_CONNECTED) {
          m_IsConnectPending = false; // a client came before the call
          SetEvent(m_ConnectEvent);
        } else if (error != ERROR_IO_PENDING) {
          outError = "cannot wait for clients: " + error_text(error);
          isOk = false;
        }
      }
    }
    return isOk;
  }

public:
  explicit GOBridgeWinListener(const std::string &endpointName)
    : m_EndpointName(endpointName) {}

  ~GOBridgeWinListener() override {
    DWORD nBytes = 0;

    if (m_PendingPipe != INVALID_HANDLE_VALUE) {
      if (m_IsConnectPending) {
        CancelIoEx(m_PendingPipe, &m_ConnectOverlapped);
        GetOverlappedResult(m_PendingPipe, &m_ConnectOverlapped, &nBytes, TRUE);
      }
      CloseHandle(m_PendingPipe);
    }
    CloseHandle(m_ConnectEvent);
    CloseHandle(m_WakeupEvent);
    if (p_SecurityDescriptor)
      LocalFree(p_SecurityDescriptor);
  }

  bool Start(std::string &outError) {
    const std::string sid = get_user_sid();
    // Protected DACL: full access for the current user only
    const std::string sddl = "D:P(A;;GA;;;" + sid + ")";
    bool isOk = !sid.empty()
      && ConvertStringSecurityDescriptorToSecurityDescriptorA(
        sddl.c_str(), SDDL_REVISION_1, &p_SecurityDescriptor, nullptr);

    if (!isOk)
      outError = "cannot build the pipe security descriptor: "
        + error_text(GetLastError());
    // FILE_FLAG_FIRST_PIPE_INSTANCE closes the race on Windows; this check
    // also covers Wine, which ignores the flag. It does not connect: a free
    // instance makes the wait succeed, only busy ones make it time out.
    else if (
      WaitNamedPipeA(m_EndpointName.c_str(), 1)
      || GetLastError() == ERROR_SEM_TIMEOUT) {
      outError = "another server is listening at " + m_EndpointName;
      isOk = false;
    }
    return isOk && StartNextInstance(true, outError);
  }

  void Wait(const std::vector<GOBridgeStream *> &mpStreams, unsigned timeoutMs)
    override {
    std::vector<HANDLE> handles = {m_ConnectEvent, m_WakeupEvent};

    for (GOBridgeStream *pStream : mpStreams)
      if (handles.size() < MAXIMUM_WAIT_OBJECTS)
        handles.push_back(reinterpret_cast<HANDLE>(pStream->GetNativeHandle()));
    WaitForMultipleObjects(
      static_cast<DWORD>(handles.size()), handles.data(), FALSE, timeoutMs);
  }

  std::unique_ptr<GOBridgeStream> Accept() override {
    std::unique_ptr<GOBridgeStream> oStream;
    DWORD nBytes = 0;
    std::string error;
    bool isConnected
      = !m_IsConnectPending && m_PendingPipe != INVALID_HANDLE_VALUE;

    if (m_IsConnectPending) {
      if (GetOverlappedResult(
            m_PendingPipe, &m_ConnectOverlapped, &nBytes, FALSE)) {
        m_IsConnectPending = false;
        isConnected = true;
      } else if (GetLastError() != ERROR_IO_INCOMPLETE) {
        // the client went away before we noticed: reuse a fresh instance
        m_IsConnectPending = false;
        CloseHandle(m_PendingPipe);
        m_PendingPipe = INVALID_HANDLE_VALUE;
        StartNextInstance(false, error);
      }
    }
    if (isConnected) {
      oStream = std::make_unique<GOBridgeWinStream>(m_PendingPipe);
      m_PendingPipe = INVALID_HANDLE_VALUE;
      StartNextInstance(false, error);
    }
    return oStream;
  }

  void Wakeup() override { SetEvent(m_WakeupEvent); }

  const std::string &GetEndpointName() const override { return m_EndpointName; }
};

} // namespace

std::unique_ptr<GOBridgeStream> GOBridgeStream::connect(
  const std::string &endpointName) {
  std::unique_ptr<GOBridgeStream> oStream;
  // SECURITY_IDENTIFICATION: the server may identify but not impersonate us
  const DWORD flags
    = FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION;
  HANDLE pipe = CreateFileA(
    endpointName.c_str(),
    GENERIC_READ | GENERIC_WRITE,
    0,
    nullptr,
    OPEN_EXISTING,
    flags,
    nullptr);

  if (
    pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY
    && WaitNamedPipeA(endpointName.c_str(), 1000))
    pipe = CreateFileA(
      endpointName.c_str(),
      GENERIC_READ | GENERIC_WRITE,
      0,
      nullptr,
      OPEN_EXISTING,
      flags,
      nullptr);
  if (pipe != INVALID_HANDLE_VALUE)
    oStream = std::make_unique<GOBridgeWinStream>(pipe);
  return oStream;
}

std::unique_ptr<GOBridgeListener> GOBridgeListener::create(
  const std::string &endpointName, std::string &outError) {
  auto oListener = std::make_unique<GOBridgeWinListener>(endpointName);

  outError.clear();
  if (!oListener->Start(outError))
    oListener.reset();
  return oListener;
}

std::string GOBridgeEndpoint::getDefaultName(const std::string &instanceName) {
  const std::string safeInstance = sanitizeInstanceName(instanceName);

  return "\\\\.\\pipe\\GrandOrgueBridge-" + get_user_sid()
    + (safeInstance.empty() ? "" : "-" + safeInstance);
}

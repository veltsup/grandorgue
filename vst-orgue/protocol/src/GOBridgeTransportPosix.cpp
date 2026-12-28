/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

// POSIX implementation of the bridge transport: Unix domain stream sockets
// in a directory that only the current user can access.

#include <cerrno>
#include <cstdlib>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include "gobridge/GOBridgeEndpoint.h"
#include "gobridge/GOBridgeTransport.h"

namespace {

constexpr int WRITE_TIMEOUT_MS = 1000;
constexpr int LISTEN_BACKLOG = 8;

void set_non_blocking(int fd) {
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  fcntl(fd, F_SETFD, FD_CLOEXEC);
}

/** Disables SIGPIPE where the platform needs a socket option for that. */
void disable_sigpipe(int fd) {
#ifdef SO_NOSIGPIPE
  const int isOn = 1;

  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &isOn, sizeof(isOn));
#else
  (void)fd;
#endif
}

#ifdef MSG_NOSIGNAL
constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
constexpr int SEND_FLAGS = 0;
#endif

/** Fills a socket address; false if the path does not fit. */
bool make_address(const std::string &path, sockaddr_un &outAddress) {
  const bool isFitting = path.size() < sizeof(outAddress.sun_path);

  std::memset(&outAddress, 0, sizeof(outAddress));
  outAddress.sun_family = AF_UNIX;
  if (isFitting)
    std::memcpy(outAddress.sun_path, path.c_str(), path.size() + 1);
  return isFitting;
}

/** @return a connected, non-blocking socket, or -1 */
int connect_socket(const std::string &path) {
  sockaddr_un address;
  int fd = make_address(path, address) ? socket(AF_UNIX, SOCK_STREAM, 0) : -1;

  if (fd >= 0) {
    if (
      connect(fd, reinterpret_cast<const sockaddr *>(&address), sizeof(address))
      == 0) {
      set_non_blocking(fd);
      disable_sigpipe(fd);
    } else {
      close(fd);
      fd = -1;
    }
  }
  return fd;
}

/** @return true if the connected peer runs as the current user */
bool is_peer_same_user(int fd) {
  bool isSame = false;

#if defined(SO_PEERCRED)
  struct ucred credentials;
  socklen_t length = sizeof(credentials);

  isSame = getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &length) == 0
    && credentials.uid == getuid();
#else
  uid_t uid;
  gid_t gid;

  isSame = getpeereid(fd, &uid, &gid) == 0 && uid == getuid();
#endif
  return isSame;
}

/**
 * Creates the endpoint directory with mode 0700, or checks that an existing
 * one belongs to the current user and is not accessible to others.
 */
bool ensure_private_directory(const std::string &dir, std::string &outError) {
  struct stat info;
  bool isOk = false;

  if (mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST)
    outError = "cannot create " + dir + ": " + std::strerror(errno);
  else if (lstat(dir.c_str(), &info) != 0)
    outError = "cannot read " + dir + ": " + std::strerror(errno);
  else if (!S_ISDIR(info.st_mode) || info.st_uid != getuid())
    outError = dir + " is not a directory of the current user";
  else if (info.st_mode & (S_IRWXG | S_IRWXO))
    outError = dir + " is accessible to other users";
  else
    isOk = true;
  return isOk;
}

/**
 * Removes a socket file left behind by a crashed server. A file that still
 * accepts connections belongs to a running server and is kept.
 * @return false if the endpoint is in use or is not a stale socket of ours
 */
bool remove_stale_socket(const std::string &path, std::string &outError) {
  struct stat info;
  bool isFree = true;

  if (lstat(path.c_str(), &info) == 0) {
    const int fd = connect_socket(path);

    if (fd >= 0) {
      close(fd);
      outError = "another server is listening at " + path;
      isFree = false;
    } else if (!S_ISSOCK(info.st_mode) || info.st_uid != getuid()) {
      outError = path + " exists and is not a socket of the current user";
      isFree = false;
    } else
      unlink(path.c_str());
  }
  return isFree;
}

std::string get_directory(const std::string &path) {
  const size_t slashPos = path.rfind('/');

  return slashPos == std::string::npos ? std::string(".")
                                       : path.substr(0, slashPos);
}

class GOBridgePosixStream : public GOBridgeStream {
private:
  int m_fd;

public:
  explicit GOBridgePosixStream(int fd) : m_fd(fd) {}
  ~GOBridgePosixStream() override { close(m_fd); }

  int Read(unsigned nMaxBytes, uint8_t *outPBytes) override {
    const ssize_t nRead = recv(m_fd, outPBytes, nMaxBytes, 0);
    int result = -1;

    if (nRead > 0)
      result = static_cast<int>(nRead);
    else if (nRead < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
      result = 0;
    return result;
  }

  bool Write(const uint8_t *pBytes, unsigned nBytes) override {
    unsigned nWritten = 0;
    bool isOk = true;

    while (isOk && nWritten < nBytes) {
      const ssize_t n
        = send(m_fd, pBytes + nWritten, nBytes - nWritten, SEND_FLAGS);

      if (n > 0)
        nWritten += static_cast<unsigned>(n);
      else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        pollfd item = {m_fd, POLLOUT, 0};

        isOk = poll(&item, 1, WRITE_TIMEOUT_MS) > 0;
      } else if (!(n < 0 && errno == EINTR))
        isOk = false;
    }
    return isOk;
  }

  bool WaitReadable(unsigned timeoutMs) override {
    pollfd item = {m_fd, POLLIN, 0};

    return poll(&item, 1, static_cast<int>(timeoutMs)) > 0;
  }

  intptr_t GetNativeHandle() const override { return m_fd; }
};

class GOBridgePosixListener : public GOBridgeListener {
private:
  const std::string m_EndpointName;
  int m_ListenFd = -1;
  int m_WakeupFds[2] = {-1, -1};

public:
  explicit GOBridgePosixListener(const std::string &endpointName)
    : m_EndpointName(endpointName) {}

  ~GOBridgePosixListener() override {
    if (m_ListenFd >= 0) {
      close(m_ListenFd);
      unlink(m_EndpointName.c_str());
    }
    for (int fd : m_WakeupFds)
      if (fd >= 0)
        close(fd);
  }

  /** Binds and listens. @return false with outError set on failure */
  bool Start(std::string &outError) {
    sockaddr_un address;
    bool isOk
      = ensure_private_directory(get_directory(m_EndpointName), outError)
      && remove_stale_socket(m_EndpointName, outError);

    if (isOk && !make_address(m_EndpointName, address)) {
      outError = "endpoint path is too long: " + m_EndpointName;
      isOk = false;
    }
    if (isOk) {
      m_ListenFd = socket(AF_UNIX, SOCK_STREAM, 0);
      isOk = m_ListenFd >= 0
        && bind(
             m_ListenFd,
             reinterpret_cast<const sockaddr *>(&address),
             sizeof(address))
          == 0;
      if (!isOk) {
        outError
          = "cannot bind " + m_EndpointName + ": " + std::strerror(errno);
        if (m_ListenFd >= 0)
          close(m_ListenFd);
        m_ListenFd = -1;
      }
    }
    if (isOk) {
      chmod(m_EndpointName.c_str(), 0600);
      isOk = listen(m_ListenFd, LISTEN_BACKLOG) == 0 && pipe(m_WakeupFds) == 0;
      if (isOk) {
        set_non_blocking(m_ListenFd);
        set_non_blocking(m_WakeupFds[0]);
        set_non_blocking(m_WakeupFds[1]);
      } else
        outError
          = "cannot listen at " + m_EndpointName + ": " + std::strerror(errno);
    }
    return isOk;
  }

  void Wait(const std::vector<GOBridgeStream *> &mpStreams, unsigned timeoutMs)
    override {
    std::vector<pollfd> items;

    items.push_back({m_ListenFd, POLLIN, 0});
    items.push_back({m_WakeupFds[0], POLLIN, 0});
    for (GOBridgeStream *pStream : mpStreams)
      items.push_back(
        {static_cast<int>(pStream->GetNativeHandle()), POLLIN, 0});
    if (
      poll(items.data(), items.size(), static_cast<int>(timeoutMs)) > 0
      && (items[1].revents & POLLIN)) {
      uint8_t buffer[64];

      while (read(m_WakeupFds[0], buffer, sizeof(buffer)) > 0) {
      }
    }
  }

  std::unique_ptr<GOBridgeStream> Accept() override {
    std::unique_ptr<GOBridgeStream> oStream;
    bool isQueueEmpty = false;

    while (!oStream && !isQueueEmpty) {
      const int fd = accept(m_ListenFd, nullptr, nullptr);

      if (fd < 0)
        isQueueEmpty = errno != EINTR;
      else if (is_peer_same_user(fd)) {
        set_non_blocking(fd);
        disable_sigpipe(fd);
        oStream = std::make_unique<GOBridgePosixStream>(fd);
      } else
        close(fd);
    }
    return oStream;
  }

  void Wakeup() override {
    const uint8_t byte = 1;

    (void)!write(m_WakeupFds[1], &byte, 1);
  }

  const std::string &GetEndpointName() const override { return m_EndpointName; }
};

} // namespace

std::unique_ptr<GOBridgeStream> GOBridgeStream::connect(
  const std::string &endpointName) {
  const int fd = connect_socket(endpointName);

  return fd >= 0 ? std::make_unique<GOBridgePosixStream>(fd) : nullptr;
}

std::unique_ptr<GOBridgeListener> GOBridgeListener::create(
  const std::string &endpointName, std::string &outError) {
  auto oListener = std::make_unique<GOBridgePosixListener>(endpointName);

  outError.clear();
  if (!oListener->Start(outError))
    oListener.reset();
  return oListener;
}

std::string GOBridgeEndpoint::getDefaultName(const std::string &instanceName) {
  const char *pRuntimeDir = std::getenv("XDG_RUNTIME_DIR");
  const std::string safeInstance = sanitizeInstanceName(instanceName);
  std::string dir;

#ifdef __APPLE__
  const char *pTmpDir = std::getenv("TMPDIR");

  if (pTmpDir && *pTmpDir) {
    dir = pTmpDir;
    if (dir.back() == '/')
      dir.pop_back();
    dir += "/grandorgue";
  }
#endif
  if (dir.empty() && pRuntimeDir && *pRuntimeDir)
    dir = std::string(pRuntimeDir) + "/grandorgue";
  if (dir.empty())
    dir = "/tmp/grandorgue-" + std::to_string(getuid());
  return dir + "/bridge" + (safeInstance.empty() ? "" : "-" + safeInstance)
    + ".sock";
}

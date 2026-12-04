#include "LocalPipe.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

bool LocalPipeServer::Create(const std::string &name) {
  _path = "\\\\.\\pipe\\" + name;
  HANDLE h = CreateNamedPipeA(_path.c_str(), PIPE_ACCESS_DUPLEX,
                              PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                              1, 0x4000, 0x4000, 100, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    std::printf("CreateNamedPipe failed: %lu\n", GetLastError());
    return false;
  }
  _pipe = h;
  return true;
}

bool LocalPipeServer::IsOpen() const { return _pipe != INVALID_HANDLE_VALUE; }

bool LocalPipeServer::PollConnect() {
  if (!IsOpen())
    return false;
  if (ConnectNamedPipe(_pipe, nullptr))
    return true;
  return GetLastError() == ERROR_PIPE_CONNECTED;
}

int LocalPipeServer::Read(void *buf, size_t len) {
  DWORD avail = 0;
  if (!PeekNamedPipe(_pipe, nullptr, 0, nullptr, &avail, nullptr)) {
    if (GetLastError() == ERROR_BROKEN_PIPE) {
      DisconnectNamedPipe(_pipe);
      return -1;
    }
    return 0;
  }
  if (avail == 0)
    return 0;
  DWORD n = 0;
  if (!ReadFile(_pipe, buf, static_cast<DWORD>(len), &n, nullptr)) {
    DWORD e = GetLastError();
    if (e == ERROR_BROKEN_PIPE || e == ERROR_NO_DATA) {
      DisconnectNamedPipe(_pipe);
      return -1;
    }
    return 0;
  }
  return static_cast<int>(n);
}

bool LocalPipeServer::Write(const void *data, size_t len) {
  DWORD written = 0;
  if (!WriteFile(_pipe, data, static_cast<DWORD>(len), &written, nullptr)) {
    DWORD e = GetLastError();
    if (e == ERROR_BROKEN_PIPE || e == ERROR_NO_DATA)
      DisconnectNamedPipe(_pipe);
    return false;
  }
  return written == len;
}

void LocalPipeServer::Disconnect() {
  if (IsOpen())
    DisconnectNamedPipe(_pipe);
}

void LocalPipeServer::Close() {
  if (IsOpen()) {
    DisconnectNamedPipe(_pipe);
    CloseHandle(_pipe);
    _pipe = INVALID_HANDLE_VALUE;
  }
}

#else // POSIX

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

bool LocalPipeServer::Create(const std::string &name) {
  const char *dir = std::getenv("XDG_RUNTIME_DIR");
  _path = std::string(dir && *dir ? dir : "/tmp") + "/" + name + ".sock";

  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  if (_path.size() >= sizeof(addr.sun_path))
    return false;
  std::strcpy(addr.sun_path, _path.c_str());

  _listen = socket(AF_UNIX, SOCK_STREAM, 0);
  if (_listen < 0)
    return false;
  ::unlink(_path.c_str()); // stale socket from a previous run
  if (bind(_listen, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0 ||
      listen(_listen, 1) < 0) {
    std::printf("LocalPipe: cannot listen on %s: %s\n", _path.c_str(),
                std::strerror(errno));
    Close();
    return false;
  }
  fcntl(_listen, F_SETFL, fcntl(_listen, F_GETFL) | O_NONBLOCK);
  std::printf("LocalPipe: listening on %s\n", _path.c_str());
  return true;
}

bool LocalPipeServer::IsOpen() const { return _listen >= 0; }

bool LocalPipeServer::PollConnect() {
  if (_client >= 0)
    return true;
  if (_listen < 0)
    return false;
  int c = accept(_listen, nullptr, nullptr);
  if (c < 0)
    return false;
  _client = c;
  return true;
}

int LocalPipeServer::Read(void *buf, size_t len) {
  if (_client < 0)
    return -1;
  pollfd pfd{_client, POLLIN, 0};
  if (poll(&pfd, 1, 0) <= 0)
    return 0;
  ssize_t n = recv(_client, buf, len, 0);
  if (n > 0)
    return static_cast<int>(n);
  if (n < 0 && (errno == EAGAIN || errno == EINTR))
    return 0;
  Disconnect();
  return -1;
}

bool LocalPipeServer::Write(const void *data, size_t len) {
  if (_client < 0)
    return false;
  const char *p = static_cast<const char *>(data);
  while (len > 0) {
    ssize_t n = send(_client, p, len, MSG_NOSIGNAL);
    if (n <= 0) {
      if (n < 0 && errno == EINTR)
        continue;
      Disconnect();
      return false;
    }
    p += n;
    len -= static_cast<size_t>(n);
  }
  return true;
}

void LocalPipeServer::Disconnect() {
  if (_client >= 0) {
    ::close(_client);
    _client = -1;
  }
}

void LocalPipeServer::Close() {
  Disconnect();
  if (_listen >= 0) {
    ::close(_listen);
    _listen = -1;
    ::unlink(_path.c_str());
  }
}

#endif

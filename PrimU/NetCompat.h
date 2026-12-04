#pragma once
// Minimal Winsock-compatible surface over BSD sockets, so the TCP servers
// (GDB stub, CommandServer) build unchanged on POSIX systems.

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <WS2tcpip.h>
#include <WinSock2.h>
#pragma comment(lib, "Ws2_32.lib")
#else

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>

using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
constexpr int SOCKET_ERROR = -1;

struct WSADATA {};
#ifndef MAKEWORD
#define MAKEWORD(a, b) ((uint16_t)(((uint8_t)(a)) | ((uint16_t)((uint8_t)(b))) << 8))
#endif
inline int WSAStartup(uint16_t, WSADATA *) { return 0; }
inline int WSACleanup() { return 0; }

// On POSIX, close() does not wake a thread blocked in accept()/recv() on the
// same socket; shutdown() does. Winsock's closesocket() does both.
inline int closesocket(SOCKET s) {
  ::shutdown(s, SHUT_RDWR);
  return ::close(s);
}

#endif // _WIN32

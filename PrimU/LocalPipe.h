#pragma once
// Single-client local byte pipe used by HpInterOp to talk to host tools.
//   Windows: named pipe \\.\pipe\<name>
//   POSIX:   Unix domain socket $XDG_RUNTIME_DIR/<name>.sock (or /tmp)

#include <cstddef>
#include <string>

class LocalPipeServer {
public:
  LocalPipeServer() = default;
  ~LocalPipeServer() { Close(); }
  LocalPipeServer(const LocalPipeServer &) = delete;
  LocalPipeServer &operator=(const LocalPipeServer &) = delete;

  bool Create(const std::string &name);
  bool IsOpen() const;
  /// Non-blocking: returns true once a client is connected.
  bool PollConnect();
  /// Non-blocking read. >0 bytes read, 0 nothing available, -1 client gone
  /// (the server is then ready for the next client).
  int Read(void *buf, size_t len);
  bool Write(const void *data, size_t len);
  void Disconnect();
  void Close();
  std::string Path() const { return _path; }

private:
  std::string _path;
#ifdef _WIN32
  void *_pipe = reinterpret_cast<void *>(static_cast<intptr_t>(-1));
#else
  int _listen = -1;
  int _client = -1;
#endif
};

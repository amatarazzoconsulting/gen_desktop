// ai — local inference bridge using a newline-delimited JSON Unix-domain socket.
// The host service is configured by CPPUX_AI_SOCKET. No remote endpoint or
// credential is invented; without a reachable configured service the backend
// honestly reports unavailable.
#include <cppux/abi/syslib.hpp>
#include <atomic>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <chrono>
#include <fcntl.h>
#include <cerrno>
#if defined(CXSYS_POSIX)
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>
#include <unistd.h>
#endif
using namespace cppux::abi;
using namespace cppux::sys;
namespace {
std::atomic<uint64_t> g_request_id{1};
std::string socket_path() { return env("CPPUX_AI_SOCKET", ""); }
int timeout_from_env(const char* name, int fallback, int maximum) {
  const char* raw = std::getenv(name);
  if (!raw || !*raw) return fallback;
  char* end = nullptr;
  errno = 0;
  const long parsed = std::strtol(raw, &end, 10);
  if (errno || end == raw || *end != '\0' || parsed < 1 || parsed > maximum)
    return fallback;
  return static_cast<int>(parsed);
}
#if defined(CXSYS_POSIX)
int connect_service(int timeout_ms, std::string* error = nullptr) {
  const std::string path = socket_path();
  if (path.empty()) { if (error) *error = "CPPUX_AI_SOCKET is not configured"; return -1; }
  if (path.size() >= sizeof(((sockaddr_un*)nullptr)->sun_path)) {
    if (error) *error = "AI socket path too long";
    return -1;
  }
  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) { if (error) *error = std::strerror(errno); return -1; }
  // Do not leak a service socket into child processes spawned by the host.
  const int fd_flags = fcntl(fd, F_GETFD, 0);
  if (fd_flags >= 0) fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);
#if defined(SO_NOSIGPIPE)
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
  const int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    if (error) *error = std::strerror(errno);
    close(fd); return -1;
  }
  sockaddr_un addr{}; addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
  int rc = connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
  if (rc != 0 && errno != EINPROGRESS && errno != EAGAIN) {
    if (error) *error = std::strerror(errno);
    close(fd); return -1;
  }
  if (rc != 0) {
    pollfd pfd{fd, POLLOUT, 0};
    do { rc = poll(&pfd, 1, std::max(0, timeout_ms)); } while (rc < 0 && errno == EINTR);
    if (rc <= 0) {
      if (error) *error = rc == 0 ? "AI service connection timed out" : std::strerror(errno);
      close(fd); return -1;
    }
    int socket_error = 0; socklen_t error_size = sizeof(socket_error);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &socket_error, &error_size) != 0 || socket_error != 0) {
      if (error) *error = socket_error ? std::strerror(socket_error) : std::strerror(errno);
      close(fd); return -1;
    }
  }
  // Keep the descriptor nonblocking for the bounded write/read phases too.
  return fd;
}

value exchange(std::string_view method, const value* args, size_t count) {
  std::string error;
  const int connect_timeout = timeout_from_env("CPPUX_AI_CONNECT_TIMEOUT_MS", 5000, 60000);
  const int send_timeout = timeout_from_env("CPPUX_AI_SEND_TIMEOUT_MS", 5000, 60000);
  const int response_timeout = timeout_from_env("CPPUX_AI_RESPONSE_TIMEOUT_MS", 15000, 120000);
  int fd = connect_service(connect_timeout, &error);
  if (fd < 0) return fail("unsupported", "AI service unavailable: " + error);
  value::array_t params; params.reserve(count);
  for (size_t i = 0; i < count; ++i) params.push_back(args[i]);
  value request = value::record({{"id", value(double(g_request_id.fetch_add(1)))},
                                 {"method", value(std::string(method))},
                                 {"args", value(std::move(params))}});
  std::string wire = request.to_json() + "\n";
  constexpr size_t max_frame_bytes = 1024 * 1024;
  if (wire.size() > max_frame_bytes) {
    close(fd);
    return invalid("AI request exceeds the 1 MiB JSONL frame limit");
  }
  size_t sent = 0;
  const auto send_deadline = now_ms() + send_timeout;
  while (sent < wire.size()) {
#if defined(MSG_NOSIGNAL)
    ssize_t n = send(fd, wire.data() + sent, wire.size() - sent, MSG_NOSIGNAL);
#else
    ssize_t n = write(fd, wire.data() + sent, wire.size() - sent);
#endif
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      const long long remaining = send_deadline - now_ms();
      if (remaining <= 0) { close(fd); return timeout("AI service request write timed out"); }
      pollfd pfd{fd, POLLOUT, 0};
      int pr;
      do { pr = poll(&pfd, 1, int(remaining)); } while (pr < 0 && errno == EINTR);
      if (pr == 0) { close(fd); return timeout("AI service request write timed out"); }
      if (pr < 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
        error = pr < 0 ? std::strerror(errno) : "AI service closed during request write";
        close(fd); return ioerr("AI socket write: " + error);
      }
      continue;
    }
    if (n <= 0) { error = std::strerror(errno); close(fd); return ioerr("AI socket write: " + error); }
    sent += size_t(n);
  }
  std::string response; response.reserve(1024);
  const auto deadline = now_ms() + response_timeout;
  char buffer[2048];
  while (now_ms() < deadline && response.size() < 1024 * 1024) {
    pollfd pfd{fd, POLLIN, 0};
    int remaining = int(std::max<long long>(0, deadline - now_ms()));
    int pr = poll(&pfd, 1, remaining);
    if (pr < 0 && errno == EINTR) continue;
    if (pr == 0) { close(fd); return timeout("AI service response timed out"); }
    if (pr < 0) { error = std::strerror(errno); close(fd); return ioerr("AI socket poll: " + error); }
    ssize_t got = read(fd, buffer, sizeof(buffer));
    if (got < 0 && errno == EINTR) continue;
    if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue;
    if (got <= 0) break;
    response.append(buffer, size_t(got));
    if (response.find('\n') != std::string::npos) break;
  }
  close(fd);
  if (response.empty()) return ioerr("AI service closed without a response");
  size_t end = response.find('\n');
  if (end == std::string::npos) {
    if (response.size() >= max_frame_bytes)
      return invalid("AI response exceeds the 1 MiB JSONL frame limit");
    return ioerr("AI service closed before completing its newline-delimited response");
  }
  response.resize(end);
  // Keep the host's JSON response intact. Its schema is owned by the AI service;
  // callers can inspect the raw JSON string without lossy partial parsing.
  return value(std::move(response));
}
#endif
value call(std::string_view method, const value* args, size_t count) {
#if defined(CXSYS_POSIX)
  static const std::vector<std::string> subscriptions = {"on_text", "on_ui", "on_citation", "on_tool"};
  if (std::find(subscriptions.begin(), subscriptions.end(), std::string(method)) != subscriptions.end())
    return unsupported(std::string(method) + ": subscription streaming is not part of the request/response socket v1 contract");
  return exchange(method, args, count);
#else
  (void)args; (void)count;
  return unsupported(std::string(method) + ": local AI socket transport is unavailable on this platform build");
#endif
}
void call_async(std::string_view method, const value* args, size_t count, resume_fn resume) {
  try {
    value result = call(method, args, count);
    std::string error;
    if (result.is_obj() && result.get("ok").is_bool() && !result.get("ok").as_bool())
      error = result.get("err").as_str();
    resume(std::move(result), std::move(error));
  } catch (const std::exception& e) { resume(value::null(), std::string("io: ") + e.what()); }
  catch (...) { resume(value::null(), "io: unknown AI service error"); }
}
bool probe() {
#if defined(CXSYS_POSIX)
  int fd = connect_service(250, nullptr);
  if (fd < 0) return false;
  close(fd); return true;
#else
  return false;
#endif
}
}
void cppux_sys_register_ai(cppux::sys::facade& fx) {
  fx.add({"unix-jsonl", probe, call, call_async, [] {
    return rec({{"transport", value("unix-domain-stream")},
                {"protocol", value("newline-delimited JSON v1")},
                {"socket_env", value("CPPUX_AI_SOCKET")},
                {"connect_timeout_ms", value(timeout_from_env("CPPUX_AI_CONNECT_TIMEOUT_MS", 5000, 60000))},
                {"send_timeout_ms", value(timeout_from_env("CPPUX_AI_SEND_TIMEOUT_MS", 5000, 60000))},
                {"response_timeout_ms", value(timeout_from_env("CPPUX_AI_RESPONSE_TIMEOUT_MS", 15000, 120000))},
                {"max_response_bytes", value(1024 * 1024)},
                {"response", value("raw JSON string")}});
  }});
}

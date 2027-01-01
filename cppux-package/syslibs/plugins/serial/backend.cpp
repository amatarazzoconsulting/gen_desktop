#include <cppux/abi/syslib.hpp>
#if defined(CXSYS_LINUX)
#include <filesystem>
#include <map>
#include <set>
#include <cmath>
#include <termios.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <netdb.h>
#include <sys/socket.h>
#include <net/if.h>
#if __has_include(<linux/can.h>) && __has_include(<linux/can/raw.h>)
#define CX_HAVE_SOCKETCAN 1
#include <linux/can.h>
#include <linux/can/raw.h>
#endif
#endif
using namespace cppux::abi;
using namespace cppux::sys;
namespace {
#if defined(CXSYS_LINUX)
namespace fs = std::filesystem;
enum class kind { tty, modbus, can };
struct channel {
  int fd = -1;
  kind type;
  int timeout_ms = 2000, unit = 1;
  uint16_t transaction = 0;
  std::mutex mutex;
  explicit channel(kind k) : type(k) {}
  ~channel() { if (fd >= 0) ::close(fd); }
};
std::mutex handles_mutex;
std::map<void*, std::weak_ptr<channel>> handles;
value boxed(std::shared_ptr<channel> c) {
  std::lock_guard<std::mutex> lock(handles_mutex);
  for (auto it = handles.begin(); it != handles.end();)
    if (it->second.expired()) it = handles.erase(it); else ++it;
  handles[c.get()] = c;
  return value::box(c);
}
std::shared_ptr<channel> unbox(const value& v) {
  if (!v.is_handle()) return {};
  std::lock_guard<std::mutex> lock(handles_mutex);
  auto it = handles.find(v.handle_ptr().get());
  return it == handles.end() ? nullptr : it->second.lock();
}
bool integer(const value& v, double low, double high) {
  return v.is_num() && std::isfinite(v.as_num()) && v.as_num() >= low &&
         v.as_num() <= high && std::floor(v.as_num()) == v.as_num();
}
bool option(const value& opts, const char* key, int def, int lo, int hi, int& out) {
  auto v = opts.get(key);
  if (v.is_null()) { out = def; return true; }
  if (!integer(v, lo, hi)) return false;
  out = int(v.as_num()); return true;
}
speed_t baud_speed(int baud) {
  switch (baud) {
  case 50: return B50; case 75: return B75; case 110: return B110;
  case 300: return B300; case 600: return B600; case 1200: return B1200;
  case 2400: return B2400; case 4800: return B4800; case 9600: return B9600;
  case 19200: return B19200; case 38400: return B38400;
  case 57600: return B57600; case 115200: return B115200;
#ifdef B230400
  case 230400: return B230400;
#endif
  default: return 0;
  }
}
bool probe() { return fs::is_directory("/sys/class/tty"); }
// Nonblocking descriptors plus a single deadline bound partial transfers.
int wait_fd(int fd, short events, long long deadline) {
  for (;;) {
    int remaining = int(deadline - now_ms());
    if (remaining <= 0) { errno = ETIMEDOUT; return -1; }
    pollfd p{fd, events, 0};
    int rc = poll(&p, 1, remaining);
    if (rc < 0 && errno == EINTR) continue;
    if (rc == 0) { errno = ETIMEDOUT; return -1; }
    if (rc < 0) return -1;
    if (p.revents & events) return 0;
    errno = EIO; return -1;
  }
}
bool transfer(int fd, unsigned char* data, size_t len, bool sending, long long deadline, bool socket) {
  size_t pos = 0;
  while (pos < len) {
    if (wait_fd(fd, sending ? POLLOUT : POLLIN, deadline)) return false;
    ssize_t got = sending
      ? (socket ? ::send(fd, data + pos, len - pos, MSG_NOSIGNAL) : ::write(fd, data + pos, len - pos))
      : ::read(fd, data + pos, len - pos);
    if (got < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (got <= 0) { if (!got) errno = EIO; return false; }
    pos += size_t(got);
  }
  return true;
}
value ports() {
  value out = value::array();
  std::set<std::string> paths;
  std::error_code ec;
  for (auto& p : fs::directory_iterator("/sys/class/tty", ec)) {
    if (!fs::exists(p.path() / "device", ec)) continue;
    auto path = "/dev/" + p.path().filename().string();
    if (fs::exists(path, ec)) paths.insert(path);
  }
  for (auto& p : fs::directory_iterator("/dev/serial/by-id", ec))
    if (p.is_symlink(ec)) paths.insert(p.path().string());
  for (auto& p : paths) out.push(rec({{"path", value(p)}, {"name", value(fs::path(p).filename().string())}}));
  return out;
}
value open_tty(const value* a, size_t n) {
  if (!n || !a[0].is_str() || a[0].as_str().empty()) return invalid("open(path, options?)");
  value opts = n > 1 ? a[1] : value::null();
  if (!opts.is_null() && !opts.is_obj()) return invalid("open options must be a record");
  int baud, bits, stops, timeout_ms;
  if (!option(opts, "baud", 9600, 1, 4000000, baud) || !baud_speed(baud) ||
      !option(opts, "data_bits", 8, 5, 8, bits) ||
      !option(opts, "stop_bits", 1, 1, 2, stops) ||
      !option(opts, "timeout_ms", 2000, 1, 60000, timeout_ms))
    return invalid("unsupported baud/data_bits/stop_bits/timeout_ms");
  auto parity_value = opts.get("parity");
  std::string parity = parity_value.is_null() ? "none" : parity_value.as_str();
  if (parity != "none" && parity != "even" && parity != "odd") return invalid("parity: none/even/odd");
  auto c = std::make_shared<channel>(kind::tty);
  c->fd = ::open(a[0].as_str().c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
  if (c->fd < 0) return errno_fail("serial open");
  termios t{};
  if (tcgetattr(c->fd, &t)) return errno_fail("tcgetattr");
  cfmakeraw(&t);
  t.c_cflag &= ~(CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS);
  t.c_cflag |= CLOCAL | CREAD;
  t.c_cflag |= bits == 5 ? CS5 : bits == 6 ? CS6 : bits == 7 ? CS7 : CS8;
  if (stops == 2) t.c_cflag |= CSTOPB;
  if (parity != "none") { t.c_cflag |= PARENB; if (parity == "odd") t.c_cflag |= PARODD; }
  cfsetispeed(&t, baud_speed(baud)); cfsetospeed(&t, baud_speed(baud));
  t.c_cc[VMIN] = 0; t.c_cc[VTIME] = 0;
  if (tcsetattr(c->fd, TCSANOW, &t)) return errno_fail("tcsetattr");
  c->timeout_ms = timeout_ms;
  return boxed(c);
}
value open_modbus(const value* a, size_t n) {
  if (!n || !a[0].is_str() || a[0].as_str().empty()) return invalid("modbus_tcp(host, port=502, unit=1, timeout_ms=2000)");
  if ((n > 1 && !integer(a[1], 1, 65535)) ||
      (n > 2 && !integer(a[2], 0, 255)) || (n > 3 && !integer(a[3], 1, 60000)))
    return invalid("Modbus port/unit/timeout_ms");
  auto c = std::make_shared<channel>(kind::modbus);
  c->unit = n > 2 ? int(a[2].as_num()) : 1;
  c->timeout_ms = n > 3 ? int(a[3].as_num()) : 2000;
  std::string port = std::to_string(n > 1 ? int(a[1].as_num()) : 502);
  addrinfo hints{}, *addresses = nullptr;
  hints.ai_socktype = SOCK_STREAM; hints.ai_family = AF_UNSPEC;
  int rc = getaddrinfo(a[0].as_str().c_str(), port.c_str(), &hints, &addresses);
  if (rc) return notfound(std::string("Modbus host: ") + gai_strerror(rc));
  std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> guard(addresses, freeaddrinfo);
  long long deadline = now_ms() + c->timeout_ms;
  for (auto* p = addresses; p; p = p->ai_next) {
    int fd = socket(p->ai_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, p->ai_protocol);
    if (fd < 0) continue;
    rc = connect(fd, p->ai_addr, p->ai_addrlen);
    if (rc && errno == EINPROGRESS && !wait_fd(fd, POLLOUT, deadline)) {
      int error = 0; socklen_t len = sizeof error;
      if (!getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len)) {
        errno = error; rc = error ? -1 : 0;
      }
    }
    if (!rc) { c->fd = fd; return boxed(c); }
    int error = errno; ::close(fd); errno = error;
  }
  return errno_fail("Modbus connect");
}
value registers(channel& c, std::string_view m, const value* a, size_t n) {
  bool reading = m == "read_registers";
  if (n < 3 || !integer(a[1], 0, 65535) || !integer(a[2], reading ? 1 : 0, reading ? 125 : 65535))
    return invalid("read_registers(handle,address,count<=125) / write_register(handle,address,value)");
  uint16_t address = uint16_t(a[1].as_num()), arg = uint16_t(a[2].as_num());
  if (reading && unsigned(address) + unsigned(arg) > 65536) return invalid("register range");
  uint16_t tx = ++c.transaction;
  unsigned char request[12] = {static_cast<unsigned char>(tx >> 8), static_cast<unsigned char>(tx),
    0, 0, 0, 6, static_cast<unsigned char>(c.unit),
    static_cast<unsigned char>(reading ? 3 : 6),
    static_cast<unsigned char>(address >> 8), static_cast<unsigned char>(address),
    static_cast<unsigned char>(arg >> 8), static_cast<unsigned char>(arg)};
  auto deadline = now_ms() + c.timeout_ms;
  auto broken = [&](value failure) {
    ::close(c.fd); c.fd = -1; return failure;
  };
  if (!transfer(c.fd, request, sizeof request, true, deadline, true)) return broken(errno_fail("Modbus send"));
  unsigned char header[7];
  if (!transfer(c.fd, header, sizeof header, false, deadline, true)) return broken(errno_fail("Modbus header"));
  unsigned len = unsigned(header[4]) * 256 + header[5];
  if (header[0] != request[0] || header[1] != request[1] || header[2] || header[3] ||
      header[6] != c.unit || len < 2 || len > 254)
    return broken(ioerr("invalid Modbus MBAP header"));
  std::vector<unsigned char> body(len - 1);
  if (!transfer(c.fd, body.data(), body.size(), false, deadline, true)) return broken(errno_fail("Modbus response"));
  if (body[0] == (request[7] | 0x80)) {
    if (body.size() != 2) return broken(ioerr("malformed Modbus exception"));
    std::string msg = "Modbus exception " + std::to_string(body[1]);
    return fail(body[1] == 1 ? "unsupported" : body[1] == 2 || body[1] == 3 ? "invalid" :
                body[1] == 10 || body[1] == 11 ? "timeout" : "io", msg);
  }
  if (body[0] != request[7]) return broken(ioerr("Modbus function mismatch"));
  if (reading) {
    if (body.size() != size_t(2 + arg * 2) || body[1] != arg * 2)
      return broken(ioerr("Modbus byte count mismatch"));
    value out = value::array();
    for (unsigned i = 0; i < arg; ++i) out.push(value(double(body[2 + i * 2] * 256 + body[3 + i * 2])));
    return out;
  }
  if (body.size() != 5 || !std::equal(body.begin() + 1, body.end(), request + 8))
    return broken(ioerr("Modbus write echo mismatch"));
  return ok();
}
value can_open(const value* a, size_t n) {
#if defined(CX_HAVE_SOCKETCAN)
  if (!n || !a[0].is_str() || a[0].as_str().empty()) return invalid("can_open(interface)");
  unsigned index = if_nametoindex(a[0].as_str().c_str());
  if (!index) return notfound("CAN interface");
  auto c = std::make_shared<channel>(kind::can);
  c->fd = socket(PF_CAN, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, CAN_RAW);
  if (c->fd < 0) {
    if (errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT) return unsupported("SocketCAN unavailable");
    return errno_fail("SocketCAN");
  }
  sockaddr_can addr{}; addr.can_family = AF_CAN; addr.can_ifindex = int(index);
  if (bind(c->fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr)) return errno_fail("CAN bind");
  return boxed(c);
#else
  return unsupported("SocketCAN headers unavailable");
#endif
}
value call(std::string_view m, const value* a, size_t n) {
  if (m == "ports") return ports();
  if (!granted("serial")) return require_grant("serial", m);
  if (m == "open") return open_tty(a, n);
  if (m == "modbus_tcp") return open_modbus(a, n);
  if (m == "can_open") return can_open(a, n);
  if (!n) return invalid("serial handle required");
  auto c = unbox(a[0]);
  if (!c) return invalid("foreign or invalid serial handle");
  std::lock_guard<std::mutex> lock(c->mutex);
  if (c->fd < 0) return invalid("closed serial handle");
  if (m == "close") { ::close(c->fd); c->fd = -1; return ok(); }
  if (m == "read_registers" || m == "write_register") {
    if (c->type != kind::modbus) return invalid("Modbus handle required");
    return registers(*c, m, a, n);
  }
  if (m == "can_send") {
#if defined(CX_HAVE_SOCKETCAN)
    if (c->type != kind::can || n < 3 || !integer(a[1], 0, CAN_EFF_MASK) ||
        !a[2].is_str() || a[2].as_str().size() > CAN_MAX_DLEN ||
        (n > 3 && !a[3].is_bool())) return invalid("can_send(handle,id,bytes,extended=false)");
    bool extended = n > 3 && a[3].as_bool();
    if (!extended && a[1].as_num() > CAN_SFF_MASK) return invalid("standard CAN ID exceeds 11 bits");
    can_frame frame{}; frame.can_id = canid_t(a[1].as_num()) | (extended ? CAN_EFF_FLAG : 0);
    frame.can_dlc = static_cast<__u8>(a[2].as_str().size());
    std::memcpy(frame.data, a[2].as_str().data(), frame.can_dlc);
    long long deadline = now_ms() + c->timeout_ms;
    ssize_t sent;
    for (;;) {
      if (wait_fd(c->fd, POLLOUT, deadline)) return errno_fail("CAN send");
      sent = ::write(c->fd, &frame, sizeof frame);
      if (sent < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
      break;
    }
    if (sent >= 0 && sent != sizeof frame) return ioerr("short CAN frame write");
    return sent == sizeof frame ? ok() : errno_fail("CAN send");
#else
    return unsupported("SocketCAN headers unavailable");
#endif
  }
  if (c->type != kind::tty) return invalid("TTY handle required");
  if (m == "write") {
    if (n < 2 || !a[1].is_str()) return invalid("write(handle,bytes)");
    std::string data = a[1].as_str();
    if (data.size() > 1048576) return invalid("write limit: 1 MiB");
    if (!transfer(c->fd, reinterpret_cast<unsigned char*>(data.data()), data.size(), true,
                  now_ms() + c->timeout_ms, false)) return errno_fail("serial write");
    return value(double(data.size()));
  }
  if (m == "read") {
    if (n > 1 && !integer(a[1], 1, 1048576)) return invalid("read(handle,max_bytes=4096)");
    if (wait_fd(c->fd, POLLIN, now_ms() + c->timeout_ms)) return errno_fail("serial read");
    std::string data(n > 1 ? size_t(a[1].as_num()) : 4096, '\0');
    ssize_t count;
    do { count = ::read(c->fd, data.data(), data.size()); } while (count < 0 && errno == EINTR);
    if (count < 0) return errno_fail("serial read");
    data.resize(size_t(count)); return value(data);
  }
  return unsupported(m);
}
#endif
}
void cppux_sys_register_serial(cppux::sys::facade& fx) {
#if defined(CXSYS_LINUX)
  fx.add({"linux-termios-modbus-socketcan", probe, call, nullptr, [] {
    return rec({{"serial_grant", value(granted("serial"))},
#if defined(CX_HAVE_SOCKETCAN)
      {"socketcan_headers", value(true)}
#else
      {"socketcan_headers", value(false)}
#endif
    });
  }});
#else
  (void)fx;
#endif
}

#include <cppux/abi/syslib.hpp>
#include <cppux/abi/proc.hpp>
#if defined(CXSYS_LINUX)
#include <ifaddrs.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <filesystem>
#include <map>
#endif
using namespace cppux;
using namespace cppux::sys;
namespace {
#if defined(CXSYS_LINUX)
namespace fs = std::filesystem;
bool probe() {
  ifaddrs* p = nullptr;
  if (getifaddrs(&p)) return false;
  freeifaddrs(p);
  return fs::is_directory("/sys/class/net");
}
value interfaces() {
  ifaddrs* first = nullptr;
  if (getifaddrs(&first)) return errno_fail("getifaddrs");
  std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> guard(first, freeifaddrs);
  std::map<std::string, value> rows;
  for (auto* p = first; p; p = p->ifa_next) {
    std::string name = p->ifa_name, base = "/sys/class/net/" + name;
    if (!rows.count(name))
      rows[name] = rec({{"name", value(name)},
        {"up", value(bool(p->ifa_flags & IFF_UP))},
        {"loopback", value(bool(p->ifa_flags & IFF_LOOPBACK))},
        {"operstate", value(sysfs(base + "/operstate"))},
        {"carrier", value(sysfs(base + "/carrier") == "1")},
        {"wireless", value(fs::is_directory(base + "/wireless"))},
        {"addresses", value::array()}});
    if (!p->ifa_addr) continue;
    int family = p->ifa_addr->sa_family;
    char buf[INET6_ADDRSTRLEN];
    const void* addr = family == AF_INET
      ? static_cast<const void*>(&reinterpret_cast<sockaddr_in*>(p->ifa_addr)->sin_addr)
      : family == AF_INET6
      ? static_cast<const void*>(&reinterpret_cast<sockaddr_in6*>(p->ifa_addr)->sin6_addr) : nullptr;
    if (addr && inet_ntop(family, addr, buf, sizeof buf)) {
      auto addresses = rows[name].get("addresses");
      addresses.push(value(std::string(buf)));
      rows[name].set("addresses", addresses);
    }
  }
  value out = value::array();
  for (auto& row : rows) out.push(row.second);
  return out;
}
bool nm_present() {
  for (auto& dir : split(env("PATH", "/usr/bin:/bin"), ':'))
    if (access((dir + "/nmcli").c_str(), X_OK) == 0) return true;
  return false;
}
value nm(const std::vector<std::string>& args) {
  if (!nm_present()) return unsupported("nmcli not installed");
  std::vector<std::string> cmd{"nmcli", "-t", "--escape", "yes", "--wait", "10"};
  cmd.insert(cmd.end(), args.begin(), args.end());
  auto r = run_argv(cmd, true, 15000);
  if (!r.get("ok").as_bool()) return r;
  int code = int(r.get("code").as_num());
  if (code == 8) return notfound("NetworkManager is not running");
  if (code == 3) return timeout("NetworkManager operation");
  if (code == 4 || code == 7) return denied("NetworkManager: " + r.get("stdout").as_str());
  if (code) return ioerr("nmcli: " + r.get("stdout").as_str());
  return r;
}
// nmcli terse output escapes colons and backslashes in SSIDs.
std::vector<std::string> fields(const std::string& line) {
  std::vector<std::string> out(1);
  bool escape = false;
  for (char c : line) {
    if (escape) { out.back() += c; escape = false; }
    else if (c == '\\') escape = true;
    else if (c == ':') out.emplace_back();
    else out.back() += c;
  }
  return out;
}
value call(std::string_view m, const value* a, size_t n) {
  if (m == "interfaces" || m == "online" || m == "status") {
    auto rows = interfaces();
    if (!rows.is_arr()) return rows;
    bool up = false;
    for (auto& row : rows.as_arr())
      if (!row.get("loopback").as_bool() && row.get("up").as_bool() &&
          row.get("carrier").as_bool() && row.get("addresses").size()) up = true;
    if (m == "interfaces") return rows;
    if (m == "online") return value(up);
    return rec({{"online", value(up)}, {"interfaces", rows},
                {"scope", value("local link; not an Internet reachability probe")}});
  }
  if (m == "connect" || m == "disconnect") {
    if (!granted("net.connect")) return require_grant("net.connect", m);
    if (!n || !a[0].is_str() || a[0].as_str().empty()) return invalid("SSID/interface required");
    std::vector<std::string> args;
    if (m == "connect") {
      args = {"device", "wifi", "connect", a[0].as_str()};
      if (n > 1 && !a[1].as_str().empty()) {
        args.push_back("password"); args.push_back(a[1].as_str());
      }
    } else args = {"device", "disconnect", a[0].as_str()};
    auto r = nm(args);
    return r.get("ok").as_bool() ? ok() : r;
  }
  value r;
  if (m == "metered") r = nm({"-f", "GENERAL.METERED", "device", "show"});
  else if (m == "wireless_state") r = nm({"radio", "wifi"});
  else if (m == "networks") r = nm({"-f", "SSID,SIGNAL,SECURITY,IN-USE,DEVICE", "device", "wifi", "list"});
  else return unsupported(m);
  if (!r.get("ok").as_bool()) return r;
  std::string text = trim(r.get("stdout").as_str());
  if (m == "wireless_state") {
    if (text != "enabled" && text != "disabled") return ioerr("unexpected nmcli radio state");
    return value(text);
  }
  if (m == "metered") {
    bool known = false, yes = false;
    for (auto& line : split(text, '\n')) {
      auto f = fields(line);
      if (f.size() < 2) continue;
      if (starts(f[1], "yes")) { known = true; yes = true; }
      if (starts(f[1], "no")) known = true;
    }
    return known ? value(yes) : unsupported("NetworkManager metering unknown");
  }
  value rows = value::array();
  for (auto& line : split(text, '\n')) {
    if (line.empty()) continue;
    auto f = fields(line);
    if (f.size() != 5) return ioerr("malformed nmcli network row");
    rows.push(rec({{"ssid", value(f[0])}, {"signal", value(double(std::atoi(f[1].c_str())))},
      {"security", value(f[2])}, {"active", value(f[3] == "*")}, {"interface", value(f[4])}}));
  }
  return rows;
}
#endif
}
void cppux_sys_register_net(cppux::sys::facade& fx) {
#if defined(CXSYS_LINUX)
  fx.add({"linux-getifaddrs-nmcli", probe, call, nullptr, [] {
    return rec({{"networkmanager_cli", value(nm_present())},
                {"online_scope", value("local link only")}});
  }});
#else
  (void)fx;
#endif
}

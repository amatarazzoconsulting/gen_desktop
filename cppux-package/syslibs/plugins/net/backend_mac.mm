// net — macOS CoreWLAN and getifaddrs backend.
#include <cppux/abi/syslib.hpp>
#import <CoreWLAN/CoreWLAN.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <algorithm>
#include <cerrno>
#include <map>
#include <memory>
#include <mutex>
#include <string>

using namespace cppux::abi;
using namespace cppux::sys;
namespace {
std::mutex wifi_mutex;

std::string text(NSString* string) {
  if (!string) return {};
  const char* utf8 = string.UTF8String;
  return utf8 ? std::string(utf8) : std::string{};
}

NSArray<CWInterface*>* wifi_interfaces() {
  return [[CWWiFiClient sharedWiFiClient] interfaces];
}

bool probe() {
  ifaddrs* list = nullptr;
  if (getifaddrs(&list) != 0) return false;
  freeifaddrs(list);
  return true;
}

value interfaces() {
  ifaddrs* list = nullptr;
  if (getifaddrs(&list) != 0) return errno_fail("getifaddrs");
  std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> owner(list, freeifaddrs);
  std::map<std::string, value> rows;
  for (auto* item = list; item; item = item->ifa_next) {
    if (!item->ifa_name) continue;
    std::string name(item->ifa_name);
    if (!rows.count(name)) {
      bool up = (item->ifa_flags & IFF_UP) != 0;
      bool loopback = (item->ifa_flags & IFF_LOOPBACK) != 0;
      rows[name] = rec({{"name", value(name)}, {"id", value(name)},
        {"up", value(up)}, {"loopback", value(loopback)},
        {"operstate", value(up ? "up" : "down")},
        {"carrier", value((item->ifa_flags & IFF_RUNNING) != 0)},
        {"wireless", value(name.rfind("en", 0) == 0 || name.rfind("awdl", 0) == 0 ||
                           name.rfind("wl", 0) == 0)},
        {"addresses", value::array()}});
    }
    if (!item->ifa_addr) continue;
    int family = item->ifa_addr->sa_family;
    if (family != AF_INET && family != AF_INET6) continue;
    char buffer[INET6_ADDRSTRLEN]{};
    const void* address = family == AF_INET
      ? static_cast<const void*>(&reinterpret_cast<sockaddr_in*>(item->ifa_addr)->sin_addr)
      : static_cast<const void*>(&reinterpret_cast<sockaddr_in6*>(item->ifa_addr)->sin6_addr);
    if (inet_ntop(family, address, buffer, sizeof buffer)) {
      value values = rows[name].get("addresses");
      values.push(value(buffer));
      rows[name].set("addresses", values);
    }
  }
  value result = value::array();
  for (auto& row : rows) result.push(row.second);
  return result;
}

value online_state() {
  value rows = interfaces();
  if (!rows.is_arr()) return rows;
  bool online = false;
  for (const auto& row : rows.as_arr())
    online |= !row.get("loopback").as_bool() && row.get("up").as_bool() &&
              row.get("carrier").as_bool() && row.get("addresses").size() > 0;
  return rec({{"online", value(online)}, {"interfaces", rows},
              {"scope", value("local link; not an Internet reachability probe")}});
}

std::string security(CWSecurity value) {
  switch (value) {
    case kCWSecurityNone: return "open";
    case kCWSecurityWEP: return "WEP";
    case kCWSecurityWPAPersonal: return "WPA";
    case kCWSecurityWPA2Personal: return "WPA2";
    case kCWSecurityWPA3Personal: return "WPA3";
    case kCWSecurityWPAEnterprise: return "WPA-enterprise";
    case kCWSecurityWPA2Enterprise: return "WPA2-enterprise";
    case kCWSecurityWPA3Enterprise: return "WPA3-enterprise";
    default: return "secured";
  }
}

value networks() {
  @autoreleasepool {
    std::lock_guard<std::mutex> lock(wifi_mutex);
    NSArray<CWInterface*>* interfaces = wifi_interfaces();
    if (!interfaces) return unsupported("CoreWLAN has no Wi-Fi interface");
    value result = value::array();
    for (CWInterface* interface in interfaces) {
      if (!interface.powerOn) continue;
      NSError* error = nil;
      NSSet<CWNetwork*>* found = [interface scanForNetworksWithName:nil error:&error];
      if (!found) {
        NSString* description = error.localizedDescription;
        return ioerr("CoreWLAN scan: " +
          text(description ? description : @"network scan failed"));
      }
      std::string active = text(interface.ssid);
      for (CWNetwork* network in found) {
        std::string ssid = text(network.ssid);
        if (ssid.empty()) continue;
        int rssi = network.rssiValue;
        int signal = std::clamp((rssi + 100) * 2, 0, 100);
        result.push(rec({{"ssid", value(ssid)}, {"signal", value(double(signal))},
          {"security", value(security(network.security))},
          {"active", value(ssid == active)},
          {"interface", value(text(interface.interfaceName))}}));
      }
    }
    return result;
  }
}

value call(std::string_view method, const value* args, size_t count) {
  @autoreleasepool {
    if (method == "interfaces") return interfaces();
    if (method == "online") {
      value state = online_state();
      return state.is_obj() ? state.get("online") : state;
    }
    if (method == "status") return online_state();
    if (method == "metered")
      return unsupported("CoreWLAN does not expose network metering status");
    if (method == "wireless_state") {
      std::lock_guard<std::mutex> lock(wifi_mutex);
      NSArray<CWInterface*>* found = wifi_interfaces();
      if (!found) return unsupported("CoreWLAN has no Wi-Fi interface");
      for (CWInterface* interface in found)
        if (interface.powerOn) return value("enabled");
      return value("disabled");
    }
    if (method == "networks") return networks();
    if (method == "connect" || method == "disconnect") {
      if (!granted("net.connect")) return require_grant("net.connect", method);
      if (!count || !args[0].is_str() || args[0].as_str().empty())
        return invalid("SSID/interface required");
      std::string requested = args[0].as_str();
      std::string password;
      if (method == "connect") {
        if (count > 1 && !args[1].is_null() && !args[1].is_str())
          return invalid("password must be a string");
        if (count > 1) password = args[1].as_str();
        if (password.size() > 1024 || password.find_first_of("\r\n") != std::string::npos ||
            password.find('\0') != std::string::npos)
          return invalid("invalid password input");
      }
      NSString* target = [NSString stringWithUTF8String:requested.c_str()];
      NSString* secret = [NSString stringWithUTF8String:password.c_str()];
      if (!target || (method == "connect" && !secret))
        return invalid("SSID and password must be valid UTF-8");
      std::lock_guard<std::mutex> lock(wifi_mutex);
      NSArray<CWInterface*>* found = wifi_interfaces();
      if (!found) return unsupported("CoreWLAN has no Wi-Fi interface");
      for (CWInterface* interface in found) {
        if (method == "disconnect") {
          if (requested != text(interface.interfaceName)) continue;
          [interface disassociate];
          return ok();
        }
        if (!interface.powerOn) continue;
        NSError* error = nil;
        NSSet<CWNetwork*>* candidates =
          [interface scanForNetworksWithName:target error:&error];
        if (!candidates) {
          NSString* description = error.localizedDescription;
          return ioerr("CoreWLAN scan: " +
            text(description ? description : @"network scan failed"));
        }
        CWNetwork* selected = candidates.anyObject;
        if (!selected) continue;
        if (![interface associateToNetwork:selected password:(password.empty() ? nil : secret)
                                      error:&error]) {
          NSString* description = error.localizedDescription;
          return ioerr("CoreWLAN associate: " +
            text(description ? description : @"connection failed"));
        }
        return ok({{"ssid", value(requested)},
                   {"interface", value(text(interface.interfaceName))}});
      }
      return notfound(method == "connect" ? "Wi-Fi network " + requested
                                          : "Wi-Fi interface " + requested);
    }
    return unsupported(method);
  }
}
} // namespace

void cppux_sys_register_net_mac(cppux::sys::facade& fx) {
  fx.add({"macos-getifaddrs-corewlan", probe, call, nullptr, [] { return rec({
    {"interface_source", value("getifaddrs")},
    {"wireless_source", value("CoreWLAN")},
    {"online_scope", value("local link only")},
    {"metered", value(false)},
    {"grant", value(granted("net.connect"))}
  }); }});
}

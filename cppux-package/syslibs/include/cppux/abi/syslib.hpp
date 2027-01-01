// cppux/abi/syslib.hpp - backend registry (R3), typed degradation (R4), honest
// probes (R5), worker threads for async methods, capability grants (cxscript §6).
#pragma once
#include <cppux/value.hpp>
#include <string>
#include <string_view>
#include <vector>
#include <functional>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <chrono>
#include <fstream>
#include <sstream>
#if defined(_WIN32)
#  define CXSYS_WINDOWS 1
#elif defined(__APPLE__)
#  include <TargetConditionals.h>
#  if TARGET_OS_IPHONE
#    define CXSYS_MOBILE 1
#  else
#    define CXSYS_MACOS 1
#  endif
#elif defined(__ANDROID__)
#  define CXSYS_MOBILE 1
#  define CXSYS_POSIX 1
#else
#  define CXSYS_LINUX 1
#  define CXSYS_POSIX 1
#endif
#if defined(CXSYS_MACOS)
#  define CXSYS_POSIX 1
#endif
#if defined(CXSYS_POSIX) || defined(CXSYS_MACOS)
#  define CXSYS_HAVE_POSIX 1
#endif
namespace cppux::sys {
using cppux::abi::value;
using cppux::abi::resume_fn;
/* Event sinks: the host bridge boxes script callbacks as CX_HANDLE whose payload is
 * `new event_sink(fn)` with a deleting dtor. fs.watch / time.timer / sensors.watch /
 * ai.on_* / midi.learn receive that handle and may fire it many times. */
using event_sink = std::function<void(value)>;
inline event_sink* as_sink(const value& v) {
  return v.is_handle() ? static_cast<event_sink*>(v.handle_ptr().get()) : nullptr;
}
inline value rec(std::initializer_list<std::pair<std::string, value>> f) { return value::record(f); }
inline value ok()  { return rec({{"ok", value(true)}}); }
inline value ok(std::initializer_list<std::pair<std::string, value>> extra) {
  value r = ok(); for (auto& kv : extra) r.set(kv.first, kv.second); return r;
}
inline value fail(std::string_view cls, std::string msg) {
  return rec({{"ok", value(false)}, {"err", value(std::string(cls) + ": " + msg)}});
}
inline value unsupported(std::string_view m) { return fail("unsupported", std::string(m)); }
inline value denied(std::string m)     { return fail("denied", std::move(m)); }
inline value invalid(std::string m)    { return fail("invalid", std::move(m)); }
inline value notfound(std::string m)   { return fail("notfound", std::move(m)); }
inline value ioerr(std::string m)      { return fail("io", std::move(m)); }
inline value timeout(std::string m)    { return fail("timeout", std::move(m)); }
inline value errno_fail(std::string what) {
  int e = errno;
  std::string cls = (e == ENOENT || e == ENOTDIR) ? "notfound"
                  : (e == EACCES || e == EPERM)   ? "denied"
                  : (e == ETIMEDOUT)              ? "timeout" : "io";
  return fail(cls, what + ": " + std::strerror(e));
}
inline std::string env(const char* name, const char* dflt = "") {
  const char* v = std::getenv(name); return v ? v : dflt;
}
inline bool starts(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }
inline std::string trim(std::string s) {
  size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
  return b == std::string::npos ? "" : s.substr(b, e - b + 1);
}
inline std::vector<std::string> split(std::string_view s, char sep) {
  std::vector<std::string> out; size_t i = 0;
  while (i <= s.size()) { size_t j = s.find(sep, i); if (j == std::string_view::npos) j = s.size();
    out.emplace_back(s.substr(i, j - i)); i = j + 1; }
  return out;
}
inline long long now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline bool granted(std::string_view cap) {
  static const std::vector<std::string> grants = split(env("CPPUX_GRANTS", ""), ',');
  for (auto& g : grants) { std::string t = trim(g); if (t == "*" || t == cap) return true; }
  return false;
}
inline value require_grant(std::string_view cap, std::string_view m) {
  return denied(std::string(m) + " requires capability '" + std::string(cap) + "'");
}
inline bool read_file(const std::string& path, std::string& out) {
  std::ifstream f(path, std::ios::binary); if (!f) return false;
  std::ostringstream ss; ss << f.rdbuf(); out = ss.str(); return true;
}
inline bool write_file(const std::string& path, std::string_view data) {
  std::ofstream f(path, std::ios::binary | std::ios::trunc); if (!f) return false;
  f.write(data.data(), static_cast<std::streamsize>(data.size())); return f.good();
}
#if defined(CXSYS_HAVE_POSIX)
inline std::string sysfs(const std::string& path, const char* dflt = "") {
  std::string s; return read_file(path, s) ? trim(s) : dflt;
}
#endif
class workers {
public:
  static workers& instance() { static workers w; return w; }
  void post(std::function<void()> job) {
    { std::lock_guard<std::mutex> lk(m_); q_.push_back(std::move(job)); }
    cv_.notify_one();
  }
  ~workers() {
    { std::lock_guard<std::mutex> lk(m_); stop_ = true; }
    cv_.notify_all();
    for (auto& t : threads_) if (t.joinable()) t.join();
  }
private:
  workers() {
    unsigned n = static_cast<unsigned>(std::atoi(env("CX_WORKERS", "2").c_str()));
    if (n == 0) n = 2;
    for (unsigned i = 0; i < n; ++i) threads_.emplace_back([this] { loop(); });
  }
  void loop() {
    for (;;) {
      std::function<void()> job;
      { std::unique_lock<std::mutex> lk(m_);
        cv_.wait(lk, [this] { return stop_ || !q_.empty(); });
        if (stop_ && q_.empty()) return;
        job = std::move(q_.front()); q_.pop_front(); }
      try { job(); } catch (...) {}
    }
  }
  std::vector<std::thread> threads_;
  std::deque<std::function<void()>> q_;
  std::mutex m_; std::condition_variable cv_; bool stop_ = false;
};
inline void post(std::function<void()> job) { workers::instance().post(std::move(job)); }
struct backend {
  std::string id;
  std::function<bool()> probe;
  std::function<value(std::string_view, const value*, size_t)> call;
  std::function<void(std::string_view, const value*, size_t, resume_fn)> call_async;
  std::function<value()> caps;
};
class facade {
public:
  facade(std::string name, std::string level, std::string group,
         std::string capability, std::vector<std::string> platforms,
         std::vector<std::string> asyncs)
    : name_(std::move(name)), level_(std::move(level)), group_(std::move(group)),
      cap_(std::move(capability)), platforms_(std::move(platforms)), asyncs_(std::move(asyncs)) {}
  void add(backend b) { backs_.push_back(std::move(b)); }
  void select() {
    active_ = nullptr;
    for (auto& b : backs_) {
      bool up = false;
      try { up = b.probe && b.probe(); } catch (...) { up = false; }
      if (up) { active_ = &b; return; }
    }
  }
  bool available() const { return active_ != nullptr; }
  const std::string& backend_id() const { static const std::string none = "none"; return active_ ? active_->id : none; }
  value caps() const {
    value r = rec({{"available", value(available())},
                   {"backend", value(backend_id())},
                   {"level", value(level_)},
                   {"group", value(group_)},
                   {"capability", cap_.empty() ? value::null() : value(cap_)}});
    value ps = value::array(); for (auto& p : platforms_) ps.push(value(p));
    value as = value::array(); for (auto& a : asyncs_) as.push(value(a));
    r.set("platforms", ps); r.set("async", as);
    if (active_ && active_->caps) {
      try {
        value backend_caps = active_->caps();
        for (auto& kv : backend_caps.as_obj()) r.set(kv.first, kv.second);
      }
      catch (...) {}
    }
    return r;
  }
  value call(std::string_view m, const value* a, size_t n) {
    if (!active_) return fail("unsupported", "no " + name_ + " backend on this platform (" + std::string(m) + ")");
    try { return active_->call(m, a, n); }
    catch (const std::exception& e) { return ioerr(std::string(m) + ": " + e.what()); }
    catch (...) { return ioerr(std::string(m) + ": unknown exception"); }
  }
  void call_async(std::string_view m, const value* a, size_t n, resume_fn r) {
    if (!active_) { r(value::null(), "unsupported: no " + name_ + " backend on this platform (" + std::string(m) + ")"); return; }
    std::vector<value> args(a, a + n);           // copy arguments before threading
    std::string meth(m);
    auto be = active_;
    if (active_->call_async) {
      post([be, meth, args = std::move(args), r = std::move(r)]() mutable {
        try { be->call_async(meth, args.data(), args.size(), std::move(r)); }
        catch (const std::exception& e) { r(value::null(), std::string("io: ") + e.what()); }
        catch (...) { r(value::null(), "io: unknown exception"); }
      });
      return;
    }
    post([be, meth, args = std::move(args), r = std::move(r)]() mutable {
      value res = value::null(); std::string err;
      try {
        res = be->call(meth, args.data(), args.size());
        if (res.is_obj() && res.get("ok").is_bool() && !res.get("ok").as_bool())
          err = res.get("err").as_str();
      } catch (const std::exception& e) { err = std::string("io: ") + e.what(); }
        catch (...) { err = "io: unknown exception"; }
      r(std::move(res), err);
    });
  }
private:
  std::string name_, level_, group_, cap_;
  std::vector<std::string> platforms_, asyncs_;
  std::vector<backend> backs_;
  const backend* active_ = nullptr;
};
} // namespace cppux::sys
#include "proc.hpp"

#include <cppux/abi/syslib.hpp>
#include <cppux/abi/proc.hpp>
#if defined(CXSYS_LINUX)
#include <filesystem>
#include <map>
#include <set>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <chrono>
#endif
using namespace cppux::abi;
using namespace cppux::sys;
namespace {
#if defined(CXSYS_LINUX)
namespace fs = std::filesystem;
std::string xdg_home(const char* name, const char* suffix) {
  auto path = env(name);
  return fs::path(path).is_absolute() ? path : env("HOME") + suffix;
}
std::string data_home() { return xdg_home("XDG_DATA_HOME", "/.local/share"); }
std::vector<std::string> roots() {
  auto dirs = env("XDG_DATA_DIRS");
  if (dirs.empty()) dirs = "/usr/local/share:/usr/share";
  auto candidates = split(dirs, ':');
  std::vector<std::string> out;
  for (auto& p : candidates) if (fs::path(p).is_absolute()) out.push_back(p);
  out.insert(out.begin(), data_home());
  return out;
}
bool probe() { return fs::is_directory("/proc"); }
struct entry { value info; std::vector<std::string> argv; bool visible = false; };
// Desktop Entry Exec quoting is not shell syntax. Never invoke a shell or
// expand variables/substitutions. File/URL field codes have no launch inputs.
bool exec_args(const std::string& text, const std::string& name,
               const std::string& icon, const std::string& path,
               std::vector<std::string>& out) {
  std::string token;
  bool quote = false, escape = false, started = false;
  std::vector<std::string> raw;
  for (char c : text) {
    if (escape) { token += c; escape = false; started = true; }
    else if (c == '\\') escape = true;
    else if (c == '"') { quote = !quote; started = true; }
    else if (std::isspace(static_cast<unsigned char>(c)) && !quote) {
      if (started) raw.push_back(token);
      token.clear(); started = false;
    } else { token += c; started = true; }
  }
  if (quote || escape) return false;
  if (started) raw.push_back(token);
  for (const auto& arg : raw) {
    if (arg == "%i") {
      if (!icon.empty()) { out.push_back("--icon"); out.push_back(icon); }
      continue;
    }
    std::string expanded;
    for (size_t i = 0; i < arg.size(); ++i) {
      if (arg[i] != '%') { expanded += arg[i]; continue; }
      if (++i == arg.size()) return false;
      switch (arg[i]) {
      case '%': expanded += '%'; break;
      case 'c': expanded += name; break;
      case 'k': expanded += path; break;
      case 'f': case 'F': case 'u': case 'U':
      case 'd': case 'D': case 'n': case 'N': case 'v': case 'm': break;
      default: return false;
      }
    }
    if (!expanded.empty()) out.push_back(expanded);
  }
  return !out.empty() && !out[0].empty();
}
std::map<std::string, entry> entries() {
  std::map<std::string, entry> out;
  for (auto& root : roots()) {
    fs::path dir = fs::path(root) / "applications";
    std::error_code ec;
    fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
    for (; it != end; it.increment(ec)) {
      if (ec) { ec.clear(); continue; }
      if (!it->is_regular_file(ec) || it->path().extension() != ".desktop") continue;
      auto id = it->path().lexically_relative(dir).generic_string();
      std::replace(id.begin(), id.end(), '/', '-');
      if (out.count(id)) continue; // Includes Hidden tombstones in higher priority roots.
      entry e;
      std::map<std::string, std::string> kv;
      std::ifstream f(it->path());
      std::string line; bool section = false;
      while (std::getline(f, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') { section = line == "[Desktop Entry]"; continue; }
        auto eq = line.find('=');
        if (section && eq != std::string::npos) kv[line.substr(0, eq)] = line.substr(eq + 1);
      }
      value cats = value::array();
      for (auto& c : split(kv["Categories"], ';')) if (!c.empty()) cats.push(value(c));
      bool parsed = exec_args(kv["Exec"], kv["Name"], kv["Icon"], it->path().string(), e.argv);
      if (!parsed) e.argv.clear();
      value argv = value::array();
      for (auto& arg : e.argv) argv.push(value(arg));
      e.visible = kv["Type"] == "Application" && kv["Hidden"] != "true" &&
                  kv["NoDisplay"] != "true" && !kv["Name"].empty();
      e.info = rec({{"id", value(id)}, {"name", value(kv["Name"])},
        {"exec", value(parsed ? detail_proc::join_argv(e.argv) : "")},
        {"exec_raw", value(kv["Exec"])}, {"argv", argv},
        {"icon", value(kv["Icon"])}, {"categories", cats},
        {"path", value(it->path().string())}, {"hidden", value(kv["Hidden"] == "true")},
        {"nodisplay", value(kv["NoDisplay"] == "true")},
        {"launchable", value(parsed && kv["Terminal"] != "true" && kv["Path"].empty())}});
      out.emplace(id, std::move(e));
    }
  }
  return out;
}
std::mutex recent_mutex;
std::string recent_path() {
  return xdg_home("XDG_STATE_HOME", "/.local/state") + "/cppux/apps-recent";
}
// Unlike fire-and-forget spawn, acknowledge exec failures before reporting a
// successful launch. Only async-signal-safe calls are used after fork.
value launch_exec(const std::vector<std::string>& args) {
  std::vector<char*> argv;
  for (auto& s : args) argv.push_back(const_cast<char*>(s.c_str()));
  argv.push_back(nullptr);
  int error_pipe[2];
  // The protocol writes at most two small atomic status records, so the
  // nonblocking writer cannot fill the pipe. Never block after poll readiness.
  if (pipe2(error_pipe, O_CLOEXEC | O_NONBLOCK)) return errno_fail("launch pipe");
  pid_t pid = fork();
  if (pid < 0) {
    int error = errno; close(error_pipe[0]); close(error_pipe[1]); errno = error;
    return errno_fail("launch fork");
  }
  if (!pid) {
    close(error_pipe[0]);
    struct status { pid_t pid; int error; };
    if (setsid() >= 0) {
      pid_t grandchild = fork();
      if (grandchild > 0) {
        status result{grandchild, 0};
        (void)!write(error_pipe[1], &result, sizeof result);
        _exit(0);
      }
      if (grandchild < 0) {
        status result{0, errno};
        (void)!write(error_pipe[1], &result, sizeof result);
        _exit(127);
      }
      int nullfd = open("/dev/null", O_RDWR);
      if (nullfd >= 0) {
        dup2(nullfd, STDIN_FILENO); dup2(nullfd, STDOUT_FILENO); dup2(nullfd, STDERR_FILENO);
        if (nullfd > STDERR_FILENO) close(nullfd);
        execvp(argv[0], argv.data());
      }
    }
    status result{0, errno};
    (void)!write(error_pipe[1], &result, sizeof result);
    _exit(127);
  }
  close(error_pipe[1]);
  // Only the short-lived intermediate child is ours to reap. The application
  // is reparented; no thread executing plugin code survives the launch call.
  while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
  struct status { pid_t pid; int error; } result{};
  pid_t forked_pid = -1; int error = 0;
  size_t filled = 0;
  bool timed_out = false;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  for (;;) {
    auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now()).count();
    if (remaining <= 0) { timed_out = true; break; }
    pollfd ready{error_pipe[0], POLLIN, 0};
    int polled = poll(&ready, 1, int(remaining));
    if (polled < 0 && errno == EINTR) continue;
    if (polled < 0) { error = errno; break; }
    if (!polled) continue; // Recheck the same deadline, including after EINTR.
    ssize_t got = read(error_pipe[0], reinterpret_cast<char*>(&result) + filled, sizeof result - filled);
    if (got < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (got < 0) { error = errno; break; }
    if (!got) { if (filled) error = EIO; break; }
    filled += size_t(got);
    if (filled == sizeof result) {
      // A PID is only the intermediate child's fork report, NOT an exec
      // acknowledgement. Exec is confirmed by CLOEXEC EOF, so even a known
      // forked PID must time out if its exec stalls with the writer open.
      if (result.error) { error = result.error; break; }
      forked_pid = result.pid;
      filled = 0;
    }
  }
  close(error_pipe[0]);
  if (timed_out) {
    // setsid made the intermediate child the process-group leader. Cancel the
    // detached exec even if its PID record never arrived; our child is already
    // reaped above, and no reaper thread or descriptor survives this call.
    kill(-pid, SIGKILL);
    return timeout("launch exec acknowledgement timed out after 5s");
  }
  if (error || forked_pid <= 0) {
    errno = error ? error : EIO;
    return errno_fail("launch exec");
  }
  return ok({{"pid", value(double(forked_pid))}});
}
value call(std::string_view m, const value* a, size_t n) {
  if (m == "back") return unsupported("desktop has no host back navigation");
  if (m == "running") {
    value out = value::array();
    for (const auto& p : fs::directory_iterator("/proc")) {
      auto id = p.path().filename().string();
      if (id.empty() || !std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isdigit(c); })) continue;
      std::string cmd, comm;
      if (!read_file(p.path().string() + "/comm", comm)) continue;
      read_file(p.path().string() + "/cmdline", cmd);
      std::replace(cmd.begin(), cmd.end(), '\0', ' ');
      out.push(rec({{"pid", value(double(std::stol(id)))},
                    {"name", value(trim(comm))}, {"cmdline", value(trim(cmd))}}));
    }
    return out;
  }
  if (m == "terminate") {
    if (!granted("shell")) return require_grant("shell", m);
    if (!n || !a[0].is_num() || !std::isfinite(a[0].as_num()) || a[0].as_num() <= 1 ||
        a[0].as_num() > 2147483647 || a[0].as_num() != std::floor(a[0].as_num()))
      return invalid("terminate: positive PID greater than 1 required");
    return kill(pid_t(a[0].as_num()), SIGTERM) ? errno_fail("terminate") : ok();
  }
  if (m == "recent") {
    std::lock_guard<std::mutex> lock(recent_mutex);
    value out = value::array();
    std::ifstream f(recent_path()); std::string line;
    while (out.size() < 20 && std::getline(f, line)) if (!line.empty()) out.push(value(line));
    return out;
  }
  if (m != "list" && m != "categories" && m != "info" && m != "launch") return unsupported(m);
  auto all = entries();
  if (m == "list" || m == "categories") {
    value out = value::array(); std::set<std::string> cats;
    for (auto& kv : all) {
      if (!kv.second.visible) continue;
      if (m == "list") out.push(kv.second.info);
      else {
        auto categories = kv.second.info.get("categories");
        for (auto& c : categories.as_arr()) cats.insert(c.as_str());
      }
    }
    for (auto& c : cats) out.push(value(c));
    return out;
  }
  if (!n || !a[0].is_str()) return invalid("desktop entry ID required");
  auto it = all.find(a[0].as_str());
  if (it == all.end() || !it->second.visible) return notfound("desktop entry");
  if (m == "info") return it->second.info;
  if (!granted("shell")) return require_grant("shell", m);
  if (!it->second.info.get("launchable").as_bool())
    return unsupported("terminal, working-directory or invalid Exec desktop entry");
  auto r = launch_exec(it->second.argv);
  if (r.get("ok").as_bool()) {
    std::lock_guard<std::mutex> lock(recent_mutex);
    std::error_code ec;
    fs::create_directories(fs::path(recent_path()).parent_path(), ec);
    std::vector<std::string> lines{it->first};
    std::ifstream f(recent_path()); std::string line;
    while (lines.size() < 20 && std::getline(f, line)) if (line != it->first) lines.push_back(line);
    std::string text;
    for (auto& s : lines) text += s + "\n";
    write_file(recent_path(), text);
  }
  return r;
}
#endif
}
void cppux_sys_register_apps(cppux::sys::facade& fx) {
#if defined(CXSYS_LINUX)
  fx.add({"linux-xdg-proc", probe, call, nullptr, [] {
    return rec({{"shell_grant", value(granted("shell"))},
                {"recent_source", value("cppux launch history (up to 20 IDs)")}});
  }});
#else
  (void)fx;
#endif
}

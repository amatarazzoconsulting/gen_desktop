// audio — Linux/Unix playback adapter using FFmpeg's ffplay executable.
// It reports availability only when a real player is discoverable; software
// volume is applied to each new playback stream and is not system master volume.
#include <cppux/abi/syslib.hpp>
#if defined(CXSYS_MACOS)
void cppux_sys_register_audio_mac(cppux::sys::facade&);
void cppux_sys_register_audio(cppux::sys::facade& fx){ cppux_sys_register_audio_mac(fx); }
#else
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <mutex>
#if defined(CXSYS_POSIX)
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#else
#include <io.h>
#endif
using namespace cppux::abi;
using namespace cppux::sys;
namespace fs = std::filesystem;
namespace {
std::atomic<int> g_volume{100};
std::atomic<int> g_pid{-1};
std::string g_output = "default";
std::mutex g_audio_mutex;

std::string find_executable(const std::string& name) {
  const char* env_path = std::getenv("PATH");
  if (!env_path) return {};
  for (const auto& dir : split(env_path, ':')) {
    fs::path candidate = fs::path(dir.empty() ? "." : dir) / name;
    std::error_code ec;
    if (fs::is_regular_file(candidate, ec)) {
#if defined(CXSYS_POSIX)
      if (::access(candidate.c_str(), X_OK) == 0) return candidate.string();
#elif defined(CXSYS_WINDOWS)
      if (::_access(candidate.string().c_str(), 0) == 0) return candidate.string();
#else
      return candidate.string();
#endif
    }
  }
  return {};
}

void reap_player() {
#if defined(CXSYS_POSIX)
  int pid = g_pid.load();
  if (pid > 0) {
    int status = 0;
    pid_t rc = waitpid(static_cast<pid_t>(pid), &status, WNOHANG);
    if (rc == pid || (rc < 0 && errno == ECHILD)) g_pid.store(-1);
  }
#endif
}

value stop_player() {
#if defined(CXSYS_POSIX)
  reap_player();
  int pid = g_pid.exchange(-1);
  if (pid > 0) {
    if (kill(static_cast<pid_t>(pid), SIGTERM) != 0 && errno != ESRCH) return errno_fail("audio.stop");
    int status = 0;
    for (int i = 0; i < 20; ++i) {
      pid_t rc = waitpid(static_cast<pid_t>(pid), &status, WNOHANG);
      if (rc == pid || (rc < 0 && errno == ECHILD)) return ok();
      if (rc < 0 && errno != EINTR) return errno_fail("waitpid audio player");
      usleep(10000);
    }
    if (kill(static_cast<pid_t>(pid), SIGKILL) != 0 && errno != ESRCH)
      return errno_fail("kill audio player");
    for(;;){
      pid_t rc=waitpid(static_cast<pid_t>(pid),&status,0);
      if(rc==pid||(rc<0&&errno==ECHILD)) break;
      if(rc<0&&errno!=EINTR) return errno_fail("waitpid audio player");
    }
  }
  return ok();
#else
  return unsupported("audio.stop: process control backend unavailable on this platform");
#endif
}

value list_devices() {
  value out = value::array();
#if defined(CXSYS_LINUX)
  std::ifstream in("/proc/asound/cards");
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == ' ') continue;
    size_t pos = line.find(' ');
    std::string id = line.substr(0, pos);
    std::string name = pos == std::string::npos ? id : trim(line.substr(pos + 1));
    out.push(rec({{"id", value(id)}, {"name", value(name)}}));
  }
#endif
  if (out.size() == 0 && !find_executable("ffplay").empty())
    out.push(rec({{"id", value("default")}, {"name", value("Default system audio output")}}));
  return out;
}

value call(std::string_view m, const value* a, size_t n) {
  std::lock_guard<std::mutex> state_lock(g_audio_mutex);
  if (m == "available") return value(!find_executable("ffplay").empty());
  if (m == "devices") return list_devices();
  if (m == "volume") return value(double(g_volume.load()));
  if (m == "set_volume") {
    if (n < 1 || !a[0].is_num()) return invalid("set_volume(0..100)");
    double v = a[0].as_num();
    if (v < 0 || v > 100) return invalid("volume must be between 0 and 100");
    g_volume.store(int(std::lround(v)));
    return value(double(g_volume.load()));
  }
  if (m == "output_device") {
    if (n == 0) return value(g_output);
    if (!a[0].is_str() || a[0].as_str().empty()) return invalid("output_device(name)");
    if (a[0].as_str() != "default")
      return unsupported("ffplay adapter can select only the default output device; use a native PipeWire/ALSA adapter for named devices");
    g_output = "default";
    return value(g_output);
  }
  if (m == "stop") return stop_player();
  if (m == "play") {
#if defined(CXSYS_POSIX)
    if (n < 1 || !a[0].is_str() || a[0].as_str().empty()) return invalid("play(path)");
    const std::string path = a[0].as_str();
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return notfound("audio file " + path);
    const std::string player = find_executable("ffplay");
    if (player.empty()) return unsupported("install ffmpeg/ffplay to enable audio playback");
    value stopped=stop_player();
    if(!stopped.get("ok").as_bool()) return stopped;
    const int volume = g_volume.load();
    const std::string filter = "volume=" + std::to_string(volume) + "%";
    pid_t pid = fork();
    if (pid < 0) return errno_fail("fork audio player");
    if (pid == 0) {
      int nullfd = open("/dev/null", O_WRONLY);
      if (nullfd >= 0) { dup2(nullfd, STDERR_FILENO); close(nullfd); }
      execl(player.c_str(), player.c_str(), "-nodisp", "-autoexit", "-loglevel", "error",
            "-af", filter.c_str(), path.c_str(), static_cast<char*>(nullptr));
      _exit(127);
    }
    g_pid.store(static_cast<int>(pid));
    return ok({{"pid", value(double(pid))}, {"volume", value(volume)}, {"player", value("ffplay")}});
#else
    return unsupported("audio.play: this build has no process playback adapter");
#endif
  }
  return unsupported(m);
}
bool probe() { return !find_executable("ffplay").empty(); }
}

void cppux_sys_register_audio(cppux::sys::facade& fx) {
  fx.add({"ffplay", probe, call, nullptr, [] {
    return rec({{"formats", value("FFmpeg-supported media formats")},
                {"volume", value("per-stream software gain")},
                {"named_devices", value(false)}, {"system_volume_control", value(false)}});
  }});
}
#endif

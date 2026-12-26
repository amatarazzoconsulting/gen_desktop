// speech — Linux/Unix text-to-speech adapter using espeak/espeak-ng or spd-say.
// Listening and wake-word recognition are intentionally not advertised by this
// output-only adapter.
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#include <string>
#include <cstdlib>
#include <mutex>
#if defined(CXSYS_POSIX)
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <csignal>
#include <cerrno>
#else
#include <io.h>
#endif
using namespace cppux::abi;
using namespace cppux::sys;
namespace fs = std::filesystem;
namespace {
int g_speech_pid = -1;
std::mutex g_speech_mutex;
std::string find_executable(const std::string& name) {
  const char* path = std::getenv("PATH"); if (!path) return {};
  for (const auto& dir : split(path, ':')) {
    fs::path p = fs::path(dir.empty() ? "." : dir) / name;
    if (fs::is_regular_file(p)) {
#if defined(CXSYS_POSIX)
      if (::access(p.c_str(), X_OK) == 0) return p.string();
#elif defined(CXSYS_WINDOWS)
      if (::_access(p.string().c_str(), 0) == 0) return p.string();
#else
      return p.string();
#endif
    }
  }
  return {};
}
std::string speech_engine() {
  std::string p = find_executable("spd-say");
  if (!p.empty()) return p;
  p = find_executable("espeak-ng");
  if (!p.empty()) return p;
  return find_executable("espeak");
}
value stop_voice() {
#if defined(CXSYS_POSIX)
  if (g_speech_pid > 0) {
    kill(g_speech_pid, SIGTERM);
    int status = 0;
    for (int i = 0; i < 20; ++i) {
      pid_t rc = waitpid(g_speech_pid, &status, WNOHANG);
      if (rc == g_speech_pid || (rc < 0 && errno == ECHILD)) { g_speech_pid = -1; return ok(); }
      usleep(10000);
    }
    kill(g_speech_pid, SIGKILL);
    while (waitpid(g_speech_pid, &status, 0) < 0 && errno == EINTR) {}
    g_speech_pid = -1;
  }
  return ok();
#else
  return unsupported("speech.stop_speaking: process control unavailable");
#endif
}
value call(std::string_view m, const value* a, size_t n) {
  std::lock_guard<std::mutex> state_lock(g_speech_mutex);
  if (m == "available") {
#if defined(CXSYS_POSIX)
    return value(!speech_engine().empty());
#else
    return value(false);
#endif
  }
  if (m == "voices") {
    value out = value::array();
    out.push(value("default"));
    return out;
  }
  if (m == "stop_speaking" || m == "barge_in") return stop_voice();
  if (m == "wake_word" || m == "listen" || m == "stop_listening")
    return unsupported(std::string(m) + ": speech recognition requires a configured microphone/recognition engine; this adapter is output-only");
  if (m == "speak") {
#if defined(CXSYS_POSIX)
    if (n < 1 || !a[0].is_str() || a[0].as_str().empty()) return invalid("speak(text[, voice])");
    const std::string engine = speech_engine();
    if (engine.empty()) return unsupported("install espeak-ng, espeak, or speech-dispatcher to enable speech output");
    stop_voice();
    pid_t pid = fork(); if (pid < 0) return errno_fail("fork speech engine");
    if (pid == 0) {
      int nullfd = open("/dev/null", O_WRONLY);
      if (nullfd >= 0) { dup2(nullfd, STDERR_FILENO); close(nullfd); }
      if (engine.find("spd-say") != std::string::npos) {
        execl(engine.c_str(), engine.c_str(), "--", a[0].as_str().c_str(), static_cast<char*>(nullptr));
      } else {
        const std::string voice = n > 1 && a[1].is_str() ? a[1].as_str() : "default";
        if (voice == "default") execl(engine.c_str(), engine.c_str(), a[0].as_str().c_str(), static_cast<char*>(nullptr));
        else execl(engine.c_str(), engine.c_str(), "-v", voice.c_str(), a[0].as_str().c_str(), static_cast<char*>(nullptr));
      }
      _exit(127);
    }
    g_speech_pid = static_cast<int>(pid);
    return ok({{"pid", value(double(pid))}, {"engine", value(fs::path(engine).filename().string())}});
#else
    return unsupported("speech.speak: process adapter unavailable on this platform");
#endif
  }
  return unsupported(m);
}
bool probe() {
#if defined(CXSYS_POSIX)
  return !speech_engine().empty();
#else
  return false;
#endif
}
}
void cppux_sys_register_speech(cppux::sys::facade& fx) {
  fx.add({"espeak-or-spd-say", probe, call, nullptr, [] {
    return rec({{"mode", value("text-to-speech")}, {"recognition", value(false)},
                {"voices", value("default and engine-selected voice")}});
  }});
}

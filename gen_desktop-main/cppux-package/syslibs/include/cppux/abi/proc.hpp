// cppux/abi/proc.hpp - shared child-process helpers for the system-library
// backends (system, apps, net, session, telephony).
//
// Contract (see cppux-package/system_components.md §6):
//   run_argv(argv, capture, timeout_ms) -> record{ok,stdout,stderr,code}
//   spawn_detached(argv)               -> record{ok,pid}
//   win_run_argv(argv, capture, tmo)   -> same as run_argv on Win32
//   widen(std::string) / narrow(std::wstring)
//
// This header is included from inside namespace cppux::sys, so everything here
// uses `value` directly. No exceptions escape: failures are typed records via
// sys::fail/ok helpers from syslib.hpp. Implemented for POSIX and Win32; on
// other platforms every entry point degrades to a typed `unsupported:` result.
#pragma once

#include <string>
#include <vector>
#include <cstdint>

#if defined(CXSYS_WINDOWS)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <cerrno>
#  include <csignal>
#  include <cstring>
#  include <fcntl.h>
#  include <poll.h>
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#endif

namespace cppux::sys {

namespace detail_proc {

inline std::string join_argv(const std::vector<std::string>& argv) {
  std::string s;
  for (size_t i = 0; i < argv.size(); ++i) {
    if (i) s.push_back(' ');
    s += argv[i];
  }
  return s;
}

inline bool argv_valid(const std::vector<std::string>& argv) {
  return !argv.empty() && !argv[0].empty();
}

} // namespace detail_proc

#if defined(CXSYS_WINDOWS)

inline std::wstring widen(const std::string& s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  if (n <= 0) return std::wstring();
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}

inline std::string narrow(const std::wstring& w) {
  if (w.empty()) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0,
                              nullptr, nullptr);
  if (n <= 0) return std::string();
  std::string s(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n,
                      nullptr, nullptr);
  return s;
}

inline value win_run_argv(const std::vector<std::string>& argv, bool capture,
                          int timeout_ms) {
  if (!detail_proc::argv_valid(argv))
    return invalid("run: empty argv");
  std::wstring cmdline;
  for (size_t i = 0; i < argv.size(); ++i) {
    if (i) cmdline.push_back(L' ');
    cmdline += L"\"" + widen(argv[i]) + L"\"";
  }
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof sa;
  sa.bInheritHandle = TRUE;
  HANDLE rd = nullptr, wr = nullptr;
  if (capture && !CreatePipe(&rd, &wr, &sa, 0))
    return ioerr("run: CreatePipe failed");
  if (capture) SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

  STARTUPINFOW si{};
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = capture ? wr : GetStdHandle(STD_OUTPUT_HANDLE);
  si.hStdError = capture ? wr : GetStdHandle(STD_ERROR_HANDLE);
  si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  PROCESS_INFORMATION pi{};
  std::wstring mutable_cmd = cmdline;  // CreateProcessW may modify the buffer
  BOOL started = CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr,
                                capture ? TRUE : FALSE, CREATE_NO_WINDOW,
                                nullptr, nullptr, &si, &pi);
  if (capture) CloseHandle(wr);
  if (!started) {
    if (capture && rd) CloseHandle(rd);
    return fail("io", "run: CreateProcess failed");
  }

  std::string out;
  if (capture && rd) {
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(rd, buf, sizeof buf, &got, nullptr) && got)
      out.append(buf, got);
    CloseHandle(rd);
  }
  DWORD waited = WaitForSingleObject(pi.hProcess,
                                     timeout_ms > 0 ? DWORD(timeout_ms)
                                                    : INFINITE);
  bool timed_out = (waited == WAIT_TIMEOUT);
  if (timed_out) TerminateProcess(pi.hProcess, 124);
  DWORD code = 0;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  if (timed_out) {
    value r = timeout("run: timed out");
    r.set("stdout", value(out));
    return r;
  }
  value r = ok();
  r.set("stdout", value(out));
  r.set("stderr", value(std::string()));
  r.set("code", value(double(code)));
  if (!capture) r.set("pid", value(double(pi.dwProcessId)));
  return r;
}

inline value run_argv(const std::vector<std::string>& argv, bool capture,
                      int timeout_ms) {
  return win_run_argv(argv, capture, timeout_ms);
}

inline value spawn_detached(const std::vector<std::string>& argv) {
  if (!detail_proc::argv_valid(argv))
    return invalid("spawn: empty argv");
  std::wstring cmdline;
  for (size_t i = 0; i < argv.size(); ++i) {
    if (i) cmdline.push_back(L' ');
    cmdline += L"\"" + widen(argv[i]) + L"\"";
  }
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  std::wstring mutable_cmd = cmdline;
  if (!CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE,
                      CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr,
                      &si, &pi))
    return fail("io", "spawn: CreateProcess failed");
  DWORD pid = pi.dwProcessId;
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return ok({{"pid", value(double(pid))}});
}

#elif defined(CXSYS_HAVE_POSIX) || defined(CXSYS_POSIX) || defined(CXSYS_MACOS)

inline std::wstring widen(const std::string& s) {
  // POSIX has no wide-argv requirement in these helpers; keep a faithful
  // byte-per-wchar mapping for callers that only round-trip through narrow().
  std::wstring w;
  w.reserve(s.size());
  for (unsigned char c : s) w.push_back(wchar_t(c));
  return w;
}

inline std::string narrow(const std::wstring& w) {
  std::string s;
  s.reserve(w.size());
  for (wchar_t c : w) s.push_back(char(c & 0xFF));
  return s;
}

inline value run_argv(const std::vector<std::string>& argv, bool capture,
                      int timeout_ms, int stdin_fd = -1) {
  if (!detail_proc::argv_valid(argv))
    return invalid("run: empty argv");

  int pipefd[2] = {-1, -1};
  if (capture && pipe(pipefd) != 0)
    return errno_fail("run: pipe");

  pid_t pid = fork();
  if (pid < 0) {
    int e = errno;
    if (capture) {
      close(pipefd[0]);
      close(pipefd[1]);
    }
    errno = e;
    return errno_fail("run: fork");
  }
  if (pid == 0) {
    // Borrow a caller-prepared input stream (e.g. an anonymous secret pipe).
    if (stdin_fd >= 0) {
      if (dup2(stdin_fd, STDIN_FILENO) < 0) _exit(127);
      if (stdin_fd != STDIN_FILENO) close(stdin_fd);
      else fcntl(STDIN_FILENO, F_SETFD, 0);
    }
    if (capture) {
      dup2(pipefd[1], STDOUT_FILENO);
      dup2(pipefd[1], STDERR_FILENO);
      close(pipefd[0]);
      close(pipefd[1]);
    }
    std::vector<char*> cargv;
    cargv.reserve(argv.size() + 1);
    for (const auto& a : argv) cargv.push_back(const_cast<char*>(a.c_str()));
    cargv.push_back(nullptr);
    execvp(cargv[0], cargv.data());
    _exit(127);
  }

  std::string out;
  bool timed_out = false;
  if (capture) {
    close(pipefd[1]);
    int fd = pipefd[0];
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 60000);
    char buf[4096];
    for (;;) {
      int remaining = int(std::chrono::duration_cast<std::chrono::milliseconds>(
                             deadline - std::chrono::steady_clock::now())
                             .count());
      if (remaining <= 0) { timed_out = true; break; }
      pollfd p{fd, POLLIN, 0};
      int pr = poll(&p, 1, remaining > 50 ? 50 : remaining);
      if (pr < 0) {
        if (errno == EINTR) continue;
        break;
      }
      if (pr > 0) {
        ssize_t got = read(fd, buf, sizeof buf);
        if (got > 0) out.append(buf, size_t(got));
        else if (got == 0) break;
        else if (errno != EAGAIN && errno != EINTR) break;
      }
      int st = 0;
      if (waitpid(pid, &st, WNOHANG) == pid) {
        // Drain whatever is left, then report.
        for (;;) {
          ssize_t got = read(fd, buf, sizeof buf);
          if (got <= 0) break;
          out.append(buf, size_t(got));
        }
        close(fd);
        value r = ok();
        r.set("stdout", value(out));
        r.set("stderr", value(std::string()));
        r.set("code", value(double(WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st))));
        return r;
      }
    }
    close(fd);
    if (timed_out) kill(pid, SIGKILL);
  }

  int st = 0;
  if (!capture) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 60000);
    while (waitpid(pid, &st, WNOHANG) == 0) {
      if (std::chrono::steady_clock::now() >= deadline) {
        timed_out = true;
        kill(pid, SIGKILL);
        waitpid(pid, &st, 0);
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  } else {
    waitpid(pid, &st, 0);
  }

  if (timed_out) {
    value r = timeout("run: timed out");
    r.set("stdout", value(out));
    return r;
  }
  value r = ok();
  r.set("stdout", value(out));
  r.set("stderr", value(std::string()));
  r.set("code", value(double(WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st))));
  return r;
}

inline value spawn_detached(const std::vector<std::string>& argv) {
  if (!detail_proc::argv_valid(argv))
    return invalid("spawn: empty argv");
  pid_t pid = fork();
  if (pid < 0) return errno_fail("spawn: fork");
  if (pid == 0) {
    setsid();
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    std::vector<char*> cargv;
    cargv.reserve(argv.size() + 1);
    for (const auto& a : argv) cargv.push_back(const_cast<char*>(a.c_str()));
    cargv.push_back(nullptr);
    execvp(cargv[0], cargv.data());
    _exit(127);
  }
  return ok({{"pid", value(double(pid))}});
}

#else

inline std::wstring widen(const std::string& s) {
  return std::wstring(s.begin(), s.end());
}
inline std::string narrow(const std::wstring& w) {
  return std::string(w.begin(), w.end());
}
inline value run_argv(const std::vector<std::string>&, bool, int) {
  return unsupported("process execution on this platform");
}
inline value spawn_detached(const std::vector<std::string>&) {
  return unsupported("process execution on this platform");
}
inline value win_run_argv(const std::vector<std::string>&, bool, int) {
  return unsupported("win_run_argv on this platform");
}

#endif

} // namespace cppux::sys

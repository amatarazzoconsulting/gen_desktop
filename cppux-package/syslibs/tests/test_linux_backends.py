#!/usr/bin/env python3
"""Hardware-free tests through built plugins' public ctypes ABI.

Run: python3 tests/test_linux_backends.py build
No daemon, Internet, serial hardware, elevated privileges or CAN device needed.
"""
from __future__ import annotations

import ctypes as C
import os
from pathlib import Path
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch


class Pod(C.Structure):
    pass


class Pair(C.Structure):
    pass


class String(C.Structure):
    _fields_ = [("ptr", C.c_void_p), ("length", C.c_size_t)]


class Array(C.Structure):
    _fields_ = [("items", C.POINTER(Pod)), ("count", C.c_size_t)]


class Object(C.Structure):
    _fields_ = [("fields", C.POINTER(Pair)), ("count", C.c_size_t)]


class HandleBits(C.Structure):
    _fields_ = [("ptr", C.c_void_p), ("dtor", C.c_void_p)]


class Payload(C.Union):
    _fields_ = [("boolean", C.c_int), ("number", C.c_double), ("string", String),
                ("array", Array), ("object", Object), ("handle", HandleBits)]


Pod._fields_ = [("type", C.c_uint32), ("flags", C.c_uint32), ("data", Payload)]
Pair._fields_ = [("key", C.c_char_p), ("val", Pod)]
Callback = C.CFUNCTYPE(None, C.c_void_p, Pod, C.c_char_p)
libc = C.CDLL(None)
libc.free.argtypes = [C.c_void_p]
ROOT = Path(sys.argv[1] if len(sys.argv) > 1 else "build").resolve()


class Handle:
    def __init__(self, pod):
        self.pod = pod

    def release(self):
        if self.pod is not None:
            bits = self.pod.data.handle
            if bits.dtor:
                C.CFUNCTYPE(None, C.c_void_p)(bits.dtor)(bits.ptr)
            self.pod = None


def encode(value, refs):
    p = Pod()
    if isinstance(value, Handle):
        return value.pod
    if isinstance(value, bool):
        p.type, p.data.boolean = 1, value
    elif isinstance(value, (int, float)):
        p.type, p.data.number = 2, value
    elif isinstance(value, (str, bytes)):
        value = value.encode() if isinstance(value, str) else value
        buf = C.create_string_buffer(value)
        refs.append(buf)
        p.type = 3
        p.data.string = String(C.cast(buf, C.c_void_p), len(value))
    elif isinstance(value, (list, tuple)):
        items = (Pod * len(value))(*(encode(item, refs) for item in value))
        refs.append(items)
        p.type, p.data.array = 4, Array(items, len(items))
    elif isinstance(value, dict):
        fields = (Pair * len(value))()
        for i, (key, val) in enumerate(value.items()):
            key = key.encode()
            refs.append(key)
            fields[i] = Pair(key, encode(val, refs))
        refs.append(fields)
        p.type, p.data.object = 5, Object(fields, len(fields))
    elif value is not None:
        raise TypeError(value)
    return p


def decode(p):
    if p.type == 0:
        return None
    if p.type == 1:
        return bool(p.data.boolean)
    if p.type == 2:
        return p.data.number
    if p.type == 3:
        return C.string_at(p.data.string.ptr, p.data.string.length).decode(errors="surrogateescape")
    if p.type == 4:
        return [decode(p.data.array.items[i]) for i in range(p.data.array.count)]
    if p.type == 5:
        return {p.data.object.fields[i].key.decode(): decode(p.data.object.fields[i].val)
                for i in range(p.data.object.count)}
    if p.type == 6:
        return Handle(p)
    raise AssertionError(f"unknown pod type {p.type}")


def free(p):
    # SDK cx_free_pod is header-inline, not an exported symbol.
    if p.type == 3 and p.flags & 1:
        libc.free(p.data.string.ptr)
    elif p.type == 4:
        for i in range(p.data.array.count):
            free(p.data.array.items[i])
        if p.flags & 1:
            libc.free(p.data.array.items)
    elif p.type == 5:
        for i in range(p.data.object.count):
            pair = p.data.object.fields[i]
            # Read the actual key pointer; c_char_p access would copy the bytes.
            libc.free(C.cast(C.pointer(pair), C.POINTER(C.c_void_p))[0])
            free(pair.val)
        if p.flags & 1:
            libc.free(p.data.object.fields)


class Plugin:
    def __init__(self, name):
        self.lib = C.CDLL(str(next(ROOT.rglob(f"lib{name}.so"))))
        self.lib.cx_component_load.restype = C.c_int
        assert self.lib.cx_component_load() == 0

    def call(self, method, *args, asynchronous=False):
        refs = []
        pods = (Pod * len(args))(*(encode(arg, refs) for arg in args))
        fn = getattr(self.lib, "cx_" + method)
        if not asynchronous:
            fn.argtypes, fn.restype = [C.POINTER(Pod), C.c_size_t], Pod
            result = fn(pods, len(pods))
            try:
                return decode(result)
            finally:
                free(result)
        event, results, errors = threading.Event(), [], []

        @Callback
        def callback(ctx, result, error):
            try:
                results.append((decode(result), error.decode() if error else ""))
            except BaseException as exc:
                errors.append(exc)
            finally:
                free(result)
                event.set()

        fn.argtypes = [C.POINTER(Pod), C.c_size_t, Callback, C.c_void_p]
        fn.restype = None
        fn(pods, len(pods), callback, None)
        if not event.wait(10):
            # Do not free the callback while a worker could still invoke it.
            os._exit(2)
        if errors:
            raise errors[0]
        assert len(results) == 1, results
        return results[0]


class LinuxBackends(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        os.environ["CPPUX_GRANTS"] = "serial,net.connect,shell"
        cls.net, cls.apps, cls.serial = (Plugin(n) for n in ("net", "apps", "serial"))

    def failure(self, result, prefix):
        self.assertFalse(result["ok"])
        self.assertTrue(result["err"].startswith(prefix + ":"), result)

    def test_net_interfaces_and_status(self):
        rows = self.net.call("interfaces")
        self.assertIn("lo", [r["name"] for r in rows])
        self.assertIsInstance(self.net.call("online"), bool)
        status = self.net.call("status")
        self.assertIsInstance(status["online"], bool)
        self.assertIn("not an Internet", status["scope"])

    def test_caps_lifetime(self):
        for plugin in (self.net, self.apps, self.serial):
            for _ in range(10):
                caps = plugin.call("caps")
                self.assertTrue(caps["available"])
                self.assertTrue(caps["backend"].startswith("linux-"))

    def test_net_absent_nmcli(self):
        with patch.dict(os.environ, {"PATH": "/nonexistent"}):
            self.failure(self.net.call("networks"), "unsupported")
            self.failure(self.net.call("metered"), "unsupported")
            result, error = self.net.call("connect", "test", asynchronous=True)
            self.failure(result, "unsupported")
            self.assertTrue(error.startswith("unsupported:"))

    def test_net_nmcli_fixture_and_escaping(self):
        with tempfile.TemporaryDirectory() as d:
            cli = Path(d, "nmcli")
            cli.write_text("#!/bin/sh\ncase \"$*\" in\n"
                           "*GENERAL.METERED*) echo 'GENERAL.METERED:yes';;\n"
                           "*radio*) echo enabled;;\n"
                           "*list*) printf '%s\\n' 'Office\\:AP:75:WPA2:*:wlan0';;\n"
                           "*) exit 0;;\nesac\n")
            cli.chmod(0o755)
            with patch.dict(os.environ, {"PATH": d}):
                self.assertTrue(self.net.call("metered"))
                self.assertEqual(self.net.call("wireless_state"), "enabled")
                self.assertEqual(self.net.call("networks")[0]["ssid"], "Office:AP")
                self.assertTrue(self.net.call("disconnect", "wlan0")["ok"])
                result, error = self.net.call("connect", "Office:AP", "password", asynchronous=True)
                self.assertEqual(error, "")
                self.assertTrue(result["ok"])
                cli.write_text("#!/bin/sh\nexit 8\n")
                self.failure(self.net.call("networks"), "notfound")

    def test_net_password_not_in_argv(self):
        with tempfile.TemporaryDirectory() as d:
            cli = Path(d, "nmcli")
            cli.write_text("#!/bin/sh\ncase \"$*\" in *synthetic-secret*) exit 2;; esac\n"
                           "case \"$*\" in *--ask*) ;; *) exit 2;; esac\n"
                           "IFS= read -r password\n"
                           "[ \"$password\" = 'synthetic-secret' ] || exit 2\n")
            cli.chmod(0o755)
            with patch.dict(os.environ, {"PATH": d}):
                result, error = self.net.call("connect", "Fixture", "synthetic-secret", asynchronous=True)
                self.assertEqual(error, "")
                self.assertTrue(result["ok"])

    def test_net_invalid_password(self):
        for password in (123, True, {}, "bad\nline", "bad\0value", "x" * 1025):
            result, error = self.net.call("connect", "Fixture", password, asynchronous=True)
            self.failure(result, "invalid")
            self.assertTrue(error.startswith("invalid:"))

    def desktop_env(self, directory):
        return patch.dict(os.environ, {
            "XDG_DATA_HOME": str(Path(directory, "user")),
            "XDG_DATA_DIRS": str(Path(directory, "system")),
            "XDG_STATE_HOME": str(Path(directory, "state")),
        })

    def desktop(self, directory, root, name, extra=""):
        path = Path(directory, root, "applications", name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("[Desktop Entry]\nType=Application\nName=Fixture\n"
                        "Exec=/bin/true %f\nIcon=test-icon\nCategories=Utility;Test;\n" + extra)
        return path

    def test_apps_list_info_categories_and_precedence(self):
        with tempfile.TemporaryDirectory() as d, self.desktop_env(d):
            self.desktop(d, "user", "fixture.desktop")
            self.desktop(d, "user", "hidden.desktop", "Hidden=true\n")
            self.desktop(d, "system", "hidden.desktop")
            self.desktop(d, "user", "quiet.desktop", "NoDisplay=true\n")
            rows = self.apps.call("list")
            self.assertEqual([r["id"] for r in rows], ["fixture.desktop"])
            self.assertEqual(self.apps.call("info", "fixture.desktop")["icon"], "test-icon")
            self.assertEqual(rows[0]["argv"], ["/bin/true"])
            self.assertNotIn("%f", rows[0]["exec"])
            self.assertEqual(self.apps.call("categories"), ["Test", "Utility"])
            self.failure(self.apps.call("info", "hidden.desktop"), "notfound")
            self.failure(self.apps.call("back"), "unsupported")

    def test_apps_launch_exec_field_codes_and_recent(self):
        with tempfile.TemporaryDirectory() as d, self.desktop_env(d):
            output = Path(d, "output")
            program = Path(d, "record.py")
            program.write_text("import json,sys\nfrom pathlib import Path\n"
                               f"Path({str(output)!r}).write_text(json.dumps(sys.argv[1:]))\n")
            self.desktop(d, "user", "launch.desktop",
                         f'Exec="{sys.executable}" "{program}" "two words" %% %c %k %i %f\n')
            launched = self.apps.call("launch", "launch.desktop")
            self.assertTrue(launched["ok"], launched)
            deadline = time.monotonic() + 5
            while not output.exists() and time.monotonic() < deadline:
                time.sleep(0.01)
            import json
            argv = json.loads(output.read_text())
            self.assertEqual(argv[:3], ["two words", "%", "Fixture"])
            self.assertTrue(argv[3].endswith("launch.desktop"))
            self.assertEqual(argv[4:], ["--icon", "test-icon"])
            self.assertEqual(self.apps.call("recent"), ["launch.desktop"])
            self.desktop(d, "user", "terminal.desktop", "Terminal=true\n")
            self.failure(self.apps.call("launch", "terminal.desktop"), "unsupported")
            self.desktop(d, "user", "missing.desktop", "Exec=/cppux/nonexistent/program\n")
            self.failure(self.apps.call("launch", "missing.desktop"), "notfound")

    def test_apps_launch_exec_ack_timeout(self):
        compiler = shutil.which("cc")
        if not compiler:
            self.skipTest("C compiler required for exec syscall fixture")
        # Keep execvp stalled with its CLOEXEC acknowledgement fd still open.
        # Interrupt every other poll to prove retries share one deadline.
        source = r'''
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <poll.h>
#include <dlfcn.h>
#include <time.h>
int execvp(const char *file, char *const argv[]) {
  int fd = open(getenv("CPPUX_TEST_EXEC_PID"), O_WRONLY | O_CREAT, 0600);
  char buf[32];
  int n = snprintf(buf, sizeof buf, "%ld", (long)getpid());
  if (fd >= 0) { write(fd, buf, n); close(fd); }
  for (;;) pause();
}
int poll(struct pollfd *p, nfds_t n, int timeout) {
  static unsigned calls;
  int (*real)(struct pollfd*,nfds_t,int) = dlsym(RTLD_NEXT, "poll");
  if (++calls % 2) {
    struct timespec delay = {0, 20000000};
    nanosleep(&delay, NULL);
    errno = EINTR;
    return -1;
  }
  int ready = real(p, n, timeout > 40 ? 40 : timeout);
  if (!ready) { errno = EINTR; return -1; }
  return ready;
}
'''
        with tempfile.TemporaryDirectory() as d:
            library, pidfile = Path(d, "fake-exec.so"), Path(d, "exec.pid")
            built = subprocess.run([compiler, "-shared", "-fPIC", "-x", "c", "-",
                                    "-o", str(library), "-ldl"],
                                   input=source, capture_output=True, text=True, timeout=30)
            self.assertEqual(built.returncode, 0, built.stderr)
            env = dict(os.environ, LD_PRELOAD=str(library), CPPUX_TEST_EXEC_PID=str(pidfile))
            # Also reap the fixture if the regression subprocess times out on
            # an unfixed build: its double-fork grandchild must not leak.
            was_subreaper = C.c_int()
            self.assertEqual(libc.prctl(37, C.byref(was_subreaper), 0, 0, 0), 0)
            self.assertEqual(libc.prctl(36, 1, 0, 0, 0), 0)
            try:
                checked = subprocess.run([sys.executable, __file__, str(ROOT), "--apps-exec-timeout"],
                                         env=env, capture_output=True, text=True, timeout=8)
                self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)
            finally:
                if pidfile.exists():
                    pid = int(pidfile.read_text())
                    try:
                        if os.waitpid(pid, os.WNOHANG)[0] == 0:
                            os.kill(pid, 9)
                            os.waitpid(pid, 0)
                    except ChildProcessError:
                        pass
                libc.prctl(36, was_subreaper.value, 0, 0, 0)

    def test_apps_running_and_terminate_validation(self):
        self.assertIn(os.getpid(), [r["pid"] for r in self.apps.call("running")])
        for pid in (-1, 0, 1, 1.5, float("nan")):
            self.failure(self.apps.call("terminate", pid), "invalid")
        child = subprocess.Popen(["/bin/sleep", "10"])
        try:
            self.assertTrue(self.apps.call("terminate", child.pid)["ok"])
            self.assertEqual(child.wait(timeout=5), -15)
        finally:
            if child.poll() is None:
                child.kill()
                child.wait()

    def test_apps_invalid_exec_has_no_partial_argv(self):
        with tempfile.TemporaryDirectory() as d, self.desktop_env(d):
            self.desktop(d, "user", "invalid.desktop", "Exec=/bin/true %z\n")
            for entry in (self.apps.call("info", "invalid.desktop"), self.apps.call("list")[0]):
                self.assertFalse(entry["launchable"])
                self.assertEqual(entry["argv"], [])
                self.assertEqual(entry["exec"], "")
            self.failure(self.apps.call("launch", "invalid.desktop"), "unsupported")

    def test_apps_launch_has_no_reaper_thread(self):
        with tempfile.TemporaryDirectory() as d, self.desktop_env(d):
            self.desktop(d, "user", "sleep.desktop", "Exec=/bin/sleep 1\n")
            threads = len(list(Path("/proc/self/task").iterdir()))
            result = self.apps.call("launch", "sleep.desktop")
            self.assertTrue(result["ok"], result)
            self.assertEqual(len(list(Path("/proc/self/task").iterdir())), threads)
            status = Path(f"/proc/{int(result['pid'])}/status").read_text()
            parent = int(next(line.split()[1] for line in status.splitlines() if line.startswith("PPid:")))
            self.assertNotEqual(parent, os.getpid())

    def tty(self, **options):
        master, slave = os.openpty()
        handle = self.serial.call("open", os.ttyname(slave), options)
        self.assertIsInstance(handle, Handle)
        self.addCleanup(os.close, master)
        self.addCleanup(os.close, slave)
        self.addCleanup(handle.release)
        return master, handle

    def test_serial_ports_and_invalid_options(self):
        self.assertIsInstance(self.serial.call("ports"), list)
        for options in ({"baud": 12345}, {"parity": "mark"}, {"data_bits": 9},
                        {"stop_bits": 3}, {"timeout_ms": 0}, {"baud": float("nan")}):
            self.failure(self.serial.call("open", "/dev/null", options), "invalid")
        self.failure(self.serial.call("open", "/does/not/exist"), "notfound")
        self.failure(self.serial.call("close", 7), "invalid")

    def test_serial_pty_round_trip_and_close(self):
        master, handle = self.tty(baud=115200, parity="none", data_bits=8, stop_bits=1)
        self.assertEqual(self.serial.call("write", handle, b"a\0b"), 3)
        self.assertTrue(select.select([master], [], [], 2)[0])
        self.assertEqual(os.read(master, 3), b"a\0b")
        os.write(master, b"reply\0")
        result, error = self.serial.call("read", handle, 64, asynchronous=True)
        self.assertEqual((result, error), ("reply\0", ""))
        # Reuse exercises ownership across repeated ABI calls.
        self.assertEqual(self.serial.call("write", handle, "again"), 5)
        self.assertEqual(os.read(master, 5), b"again")
        self.assertTrue(self.serial.call("close", handle)["ok"])
        self.failure(self.serial.call("write", handle, "closed"), "invalid")
        self.failure(self.serial.call("close", handle), "invalid")

    def test_serial_read_timeout(self):
        _, handle = self.tty(timeout_ms=30)
        result, error = self.serial.call("read", handle, 8, asynchronous=True)
        self.failure(result, "timeout")
        self.assertTrue(error.startswith("timeout:"))

    def modbus(self, responder):
        server = socket.socket()
        server.bind(("127.0.0.1", 0))
        server.listen()
        server.settimeout(5)
        errors = []

        def exact(conn, count):
            data = b""
            while len(data) < count:
                more = conn.recv(count - len(data))
                if not more:
                    raise EOFError("client disconnected")
                data += more
            return data

        def serve():
            try:
                with server:
                    conn, _ = server.accept()
                    with conn:
                        conn.settimeout(5)
                        responder(conn, exact)
            except BaseException as exc:
                errors.append(exc)

        thread = threading.Thread(target=serve, daemon=True)
        thread.start()
        handle = self.serial.call("modbus_tcp", "127.0.0.1", server.getsockname()[1], 7, 500)
        self.assertIsInstance(handle, Handle)
        self.addCleanup(handle.release)

        def finish():
            self.serial.call("close", handle)
            thread.join(6)
            self.assertFalse(thread.is_alive())
            self.assertEqual(errors, [])

        self.addCleanup(finish)
        return handle

    def test_modbus_read_write_and_framing(self):
        def responder(conn, exact):
            request = exact(conn, 12)
            self.assertEqual(request[2:], b"\0\0\0\x06\x07\x03\0\x10\0\x02")
            reply = request[:2] + b"\0\0\0\x07\x07\x03\x04\x12\x34\xab\xcd"
            # Force fragmented TCP response (no assumption of single recv).
            for byte in reply:
                conn.sendall(bytes([byte]))
            request = exact(conn, 12)
            self.assertEqual(request[6:], b"\x07\x06\0\x20\xbe\xef")
            conn.sendall(request)

        handle = self.modbus(responder)
        self.assertEqual(self.serial.call("read_registers", handle, 16, 2, asynchronous=True),
                         ([0x1234, 0xABCD], ""))
        result, error = self.serial.call("write_register", handle, 32, 0xBEEF, asynchronous=True)
        self.assertTrue(result["ok"])
        self.assertEqual(error, "")

    def test_modbus_exception(self):
        def responder(conn, exact):
            request = exact(conn, 12)
            conn.sendall(request[:2] + b"\0\0\0\x03\x07\x83\x02")
        handle = self.modbus(responder)
        result, error = self.serial.call("read_registers", handle, 0, 1, asynchronous=True)
        self.failure(result, "invalid")
        self.assertIn("exception 2", error)

    def test_modbus_bad_mbap_invalidates_handle(self):
        def responder(conn, exact):
            exact(conn, 12)
            conn.sendall(b"\xff\xff\0\0\0\x03\x07")
        handle = self.modbus(responder)
        result, error = self.serial.call("read_registers", handle, 0, 1, asynchronous=True)
        self.failure(result, "io")
        self.assertIn("MBAP", error)
        self.failure(self.serial.call("write", handle, "bad"), "invalid")

    def test_modbus_validation(self):
        for args in (("localhost", 0), ("localhost", 502, 256), ("localhost", 502, 1, 0)):
            self.failure(self.serial.call("modbus_tcp", *args), "invalid")
        _, handle = self.tty()
        result, error = self.serial.call("read_registers", handle, 0, 1, asynchronous=True)
        self.failure(result, "invalid")
        self.assertTrue(error.startswith("invalid:"))

    def test_modbus_bad_write_echo(self):
        def responder(conn, exact):
            request = exact(conn, 12)
            conn.sendall(request[:-1] + bytes([request[-1] ^ 1]))
        handle = self.modbus(responder)
        result, error = self.serial.call("write_register", handle, 0, 42, asynchronous=True)
        self.failure(result, "io")
        self.assertIn("echo", error)

    def test_modbus_bad_byte_count(self):
        def responder(conn, exact):
            request = exact(conn, 12)
            conn.sendall(request[:2] + b"\0\0\0\x05\x07\x03\x04\0\x01")
        handle = self.modbus(responder)
        result, error = self.serial.call("read_registers", handle, 0, 1, asynchronous=True)
        self.failure(result, "io")
        self.assertIn("byte count", error)

    def test_modbus_ranges_and_timeout(self):
        def responder(conn, exact):
            exact(conn, 12)
            # Wait for client timeout/connection teardown, not a timed sleep.
            self.assertEqual(conn.recv(1), b"")
        handle = self.modbus(responder)
        for address, count in ((-1, 1), (65535, 2), (0, 126), (0, 0)):
            result, error = self.serial.call("read_registers", handle, address, count, asynchronous=True)
            self.failure(result, "invalid")
            self.assertTrue(error.startswith("invalid:"))
        result, error = self.serial.call("read_registers", handle, 0, 1, asynchronous=True)
        self.failure(result, "timeout")
        self.assertTrue(error.startswith("timeout:"))

    def test_can_if_available(self):
        interfaces = list(Path("/sys/class/net").glob("vcan*"))
        if not interfaces:
            self.skipTest("no vcan interface; real SocketCAN transmission not exercised")
        handle = self.serial.call("can_open", interfaces[0].name)
        if not isinstance(handle, Handle):
            self.skipTest(f"vcan not usable: {handle}")
        try:
            self.assertTrue(self.serial.call("can_send", handle, 0x123, b"\x01\x02")["ok"])
            self.failure(self.serial.call("can_send", handle, 0x800, b""), "invalid")
            self.assertTrue(self.serial.call("close", handle)["ok"])
        finally:
            handle.release()

    def test_can_send_retry_without_hardware(self):
        compiler = shutil.which("cc")
        if not compiler:
            self.skipTest("C compiler unavailable for SocketCAN syscall fixture")
        # Interpose only the synthetic CAN socket. All calls still cross the
        # built plugin ABI; no vcan setup or network privileges are needed.
        source = r'''
#define _GNU_SOURCE
#include <sys/socket.h>
#include <linux/can.h>
#include <net/if.h>
#include <poll.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <dlfcn.h>
static int canfd = -1, attempts = 0, mode = 0;
int cx_test_can_attempts(void) { return attempts; }
void cx_test_can_mode(int m) { mode = m; attempts = 0; }
unsigned if_nametoindex(const char *name) {
  if (!strcmp(name, "cppux-test-can")) return 42;
  unsigned (*real)(const char*) = dlsym(RTLD_NEXT, "if_nametoindex");
  return real(name);
}
int socket(int domain, int type, int protocol) {
  int (*real)(int,int,int) = dlsym(RTLD_NEXT, "socket");
  if (domain != PF_CAN) return real(domain, type, protocol);
  int pair[2];
  if (socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, pair)) return -1;
  canfd = pair[0]; return canfd;
}
int bind(int fd, const struct sockaddr *addr, socklen_t len) {
  int (*real)(int,const struct sockaddr*,socklen_t) = dlsym(RTLD_NEXT, "bind");
  return fd == canfd ? 0 : real(fd, addr, len);
}
int poll(struct pollfd *p, nfds_t n, int timeout) {
  int (*real)(struct pollfd*,nfds_t,int) = dlsym(RTLD_NEXT, "poll");
  if (mode == 1 && n == 1 && p[0].fd == canfd) return 0;
  return real(p, n, timeout);
}
ssize_t write(int fd, const void *buf, size_t n) {
  ssize_t (*real)(int,const void*,size_t) = dlsym(RTLD_NEXT, "write");
  if (fd != canfd) return real(fd, buf, n);
  ++attempts;
  if (mode == 2) return 1;
  if (attempts == 1) { errno = EINTR; return -1; }
  if (attempts == 2) { errno = EAGAIN; return -1; }
  return real(fd, buf, n);
}
'''
        with tempfile.TemporaryDirectory() as d:
            library = str(Path(d, "fake-can.so"))
            built = subprocess.run([compiler, "-shared", "-fPIC", "-x", "c", "-", "-o", library, "-ldl"],
                                   input=source, capture_output=True, text=True, timeout=30)
            self.assertEqual(built.returncode, 0, built.stderr)
            env = dict(os.environ, LD_PRELOAD=library)
            checked = subprocess.run([sys.executable, __file__, str(ROOT), "--can-fake"],
                                     env=env, capture_output=True, text=True, timeout=10)
            self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)

    def test_grants_denied_in_fresh_process(self):
        result = subprocess.run([sys.executable, __file__, str(ROOT), "--denied"],
                                capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    if "--apps-exec-timeout" in sys.argv:
        os.environ["CPPUX_GRANTS"] = "shell"
        # Adopt/reap the detached fixture here rather than relying on PID 1.
        assert libc.prctl(36, 1, 0, 0, 0) == 0
        plugin = Plugin("apps")
        with tempfile.TemporaryDirectory() as d, LinuxBackends().desktop_env(d):
            LinuxBackends().desktop(d, "user", "stall.desktop", "Exec=/cppux/stalled-exec\n")
            fds = len(list(Path("/proc/self/fd").iterdir()))
            start = time.monotonic()
            result = plugin.call("launch", "stall.desktop")
            elapsed = time.monotonic() - start
            assert not result["ok"] and result["err"].startswith("timeout:"), result
            assert "exec" in result["err"], result
            assert 4.5 <= elapsed < 7, elapsed
            assert len(list(Path("/proc/self/fd").iterdir())) == fds
            assert plugin.call("recent") == []
            pidfile = Path(os.environ["CPPUX_TEST_EXEC_PID"])
            pid = int(pidfile.read_text())
            deadline = time.monotonic() + 1
            while True:
                reaped, status = os.waitpid(pid, os.WNOHANG)
                if reaped:
                    assert os.WIFSIGNALED(status) and os.WTERMSIG(status) == 9, status
                    pidfile.unlink()
                    break
                assert time.monotonic() < deadline, "timed-out exec was not killed"
                time.sleep(0.01)
            try:
                os.waitpid(-1, os.WNOHANG)
            except ChildProcessError:
                pass
            else:
                raise AssertionError("launch left an unreaped child")
            print(f"exec acknowledgement: {result['err']} ({elapsed:.2f}s); no fd/child leaks")
    elif "--can-fake" in sys.argv:
        os.environ["CPPUX_GRANTS"] = "serial"
        fixture = C.CDLL(None)
        fixture.cx_test_can_mode.argtypes = [C.c_int]
        fixture.cx_test_can_attempts.restype = C.c_int
        plugin = Plugin("serial")
        handle = plugin.call("can_open", "cppux-test-can")
        assert isinstance(handle, Handle), handle
        try:
            answer = plugin.call("can_send", handle, 0x123, b"data")
            assert answer.get("ok"), answer
            assert fixture.cx_test_can_attempts() == 3
            fixture.cx_test_can_mode(1)
            answer = plugin.call("can_send", handle, 0x123, b"data")
            assert answer["err"].startswith("timeout:"), answer
            fixture.cx_test_can_mode(2)
            answer = plugin.call("can_send", handle, 0x123, b"data")
            assert answer["err"].startswith("io:"), answer
            assert plugin.call("close", handle)["ok"]
        finally:
            handle.release()
    elif "--denied" in sys.argv:
        os.environ["CPPUX_GRANTS"] = ""
        for plugin, method, args in (("serial", "open", ("/dev/null",)),
                                     ("apps", "terminate", (12345,)),
                                     ("net", "disconnect", ("lo",))):
            answer = Plugin(plugin).call(method, *args)
            assert answer["err"].startswith("denied:"), answer
    else:
        unittest.main(argv=[sys.argv[0]], verbosity=2)

#!/usr/bin/env python3
"""Hardware-free UI and AI adapter integration tests.

Run after building cx_ui and cx_ai:
  python3 tests/test_priority_backends.py build
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import socket
import sys
import tempfile
import threading
import unittest

from test_linux_backends import Handle, Plugin

ROOT = Path(sys.argv[1] if len(sys.argv) > 1 else "build").resolve()


class PriorityBackendTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.old_env = {k: os.environ.get(k) for k in (
            "CPPUX_AI_SOCKET", "CPPUX_DESKTOP_BACKEND", "CPPUX_UI_ALLOW_HEADLESS", "PATH",
            "CPPUX_TEST_FFPLAY_ARGS", "CPPUX_TEST_ESPEAK_ARGS",
            "CPPUX_AI_CONNECT_TIMEOUT_MS", "CPPUX_AI_SEND_TIMEOUT_MS",
            "CPPUX_AI_RESPONSE_TIMEOUT_MS")}
        cls.tmp = tempfile.TemporaryDirectory(prefix="cppux-priority-")
        cls.fixture_dir = Path(cls.tmp.name) / "bin"
        cls.fixture_dir.mkdir()
        ffplay_args = str(Path(cls.tmp.name) / "ffplay-args.txt")
        espeak_args = str(Path(cls.tmp.name) / "espeak-args.txt")
        ffplay = cls.fixture_dir / "ffplay"
        ffplay.write_text("#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$CPPUX_TEST_FFPLAY_ARGS\"\n")
        ffplay.chmod(0o755)
        espeak = cls.fixture_dir / "espeak-ng"
        espeak.write_text("#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$CPPUX_TEST_ESPEAK_ARGS\"\n")
        espeak.chmod(0o755)
        cls.ffplay_args = ffplay_args
        cls.espeak_args = espeak_args
        cls.socket_path = str(Path(cls.tmp.name) / "ai.sock")
        cls.server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        cls.server.bind(cls.socket_path)
        cls.server.listen(8)
        cls.server.settimeout(0.2)
        cls.stop_server = threading.Event()
        cls.requests = []
        cls.hold_response = threading.Event()
        cls.hold_request = threading.Event()

        def serve():
            while not cls.stop_server.is_set():
                try:
                    conn, _ = cls.server.accept()
                except socket.timeout:
                    continue
                except OSError:
                    break
                with conn:
                    if cls.hold_request.is_set():
                        # Deliberately do not read the request. This fills the
                        # peer receive window so the client's write deadline
                        # is exercised rather than only the response timeout.
                        __import__("time").sleep(0.5)
                        continue
                    conn.settimeout(0.2)
                    data = bytearray()
                    try:
                        while b"\n" not in data and len(data) < 1024 * 1024:
                            chunk = conn.recv(4096)
                            if not chunk:
                                break
                            data.extend(chunk)
                    except socket.timeout:
                        pass  # the initial availability probe connects then closes
                    if not data:
                        continue
                    request = json.loads(bytes(data).split(b"\n", 1)[0].decode())
                    cls.requests.append(request)
                    if cls.hold_response.is_set():
                        # Keep the connected stream open until the client enforces
                        # its response deadline and closes the socket.
                        conn.settimeout(0.05)
                        while not cls.stop_server.is_set():
                            try:
                                if not conn.recv(1):
                                    break
                            except socket.timeout:
                                continue
                            except OSError:
                                break
                        continue
                    response = {"id": request["id"], "ok": True,
                                "result": {"fixture": True, "method": request["method"]}}
                    conn.sendall(json.dumps(response).encode() + b"\n")

        cls.thread = threading.Thread(target=serve, daemon=True)
        cls.thread.start()
        os.environ["CPPUX_AI_SOCKET"] = cls.socket_path
        os.environ["CPPUX_DESKTOP_BACKEND"] = "headless"
        os.environ["CPPUX_UI_ALLOW_HEADLESS"] = "1"
        os.environ["CPPUX_TEST_FFPLAY_ARGS"] = cls.ffplay_args
        os.environ["CPPUX_TEST_ESPEAK_ARGS"] = cls.espeak_args
        os.environ["PATH"] = str(cls.fixture_dir) + os.pathsep + cls.old_env.get("PATH", "")
        cls.ai = Plugin("ai")
        cls.ui = Plugin("ui")
        cls.audio = Plugin("audio")
        cls.speech = Plugin("speech")
        cls.midi = Plugin("midi")

    @classmethod
    def tearDownClass(cls):
        cls.stop_server.set()
        cls.server.close()
        cls.thread.join(timeout=1)
        cls.tmp.cleanup()
        for key, value in cls.old_env.items():
            if value is None:
                os.environ.pop(key, None)
            else:
                os.environ[key] = value

    def test_ai_jsonl_request_response(self):
        result, error = self.ai.call("send", {"prompt": "hello fixture"}, asynchronous=True)
        self.assertEqual(error, "")
        decoded = json.loads(result)
        self.assertTrue(decoded["ok"])
        self.assertEqual(decoded["result"]["method"], "send")
        self.assertTrue(self.requests)
        self.assertEqual(self.requests[-1]["args"], [{"prompt": "hello fixture"}])

    def test_ai_response_timeout_is_enforced(self):
        import time
        self.hold_response.set()
        os.environ["CPPUX_AI_RESPONSE_TIMEOUT_MS"] = "120"
        started = time.monotonic()
        try:
            result, error = self.ai.call("send", {"prompt": "wait"}, asynchronous=True)
        finally:
            self.hold_response.clear()
            os.environ.pop("CPPUX_AI_RESPONSE_TIMEOUT_MS", None)
        elapsed = time.monotonic() - started
        self.assertLess(elapsed, 1.5, f"response timeout was not bounded ({elapsed:.2f}s)")
        self.assertTrue(error.startswith("timeout:"), (result, error))

    def test_ai_send_timeout_is_enforced(self):
        import time
        self.hold_request.set()
        os.environ["CPPUX_AI_SEND_TIMEOUT_MS"] = "120"
        started = time.monotonic()
        try:
            result, error = self.ai.call("send", {"blob": "x" * 950000}, asynchronous=True)
        finally:
            self.hold_request.clear()
            os.environ.pop("CPPUX_AI_SEND_TIMEOUT_MS", None)
        elapsed = time.monotonic() - started
        self.assertLess(elapsed, 1.5, f"send timeout was not bounded ({elapsed:.2f}s)")
        self.assertTrue(error.startswith("timeout:"), (result, error))

    def test_ui_headless_window_widget_tree_and_focus(self):
        root = self.ui.call("window", {"title": "Headless test", "width": 420, "height": 300})
        column = self.ui.call("column", root, {"padding": 8})
        button = self.ui.call("button", column, {"text": "Save"})
        checkbox = self.ui.call("checkbox", column, {"text": "Remember", "checked": False})
        self.assertIsInstance(root, Handle)
        self.assertIsInstance(button, Handle)
        self.assertEqual(self.ui.call("get", button, "text"), "Save")
        self.assertTrue(self.ui.call("set", button, "text", "Apply")["ok"])
        self.assertEqual(self.ui.call("get", button, "text"), "Apply")
        self.assertTrue(self.ui.call("focus", button)["ok"])
        self.assertTrue(self.ui.call("activate_focused")["ok"])
        self.assertTrue(self.ui.call("focus_next")["ok"])
        self.assertTrue(self.ui.call("activate_focused")["ok"])
        self.assertTrue(self.ui.call("get", checkbox, "checked"))
        # Wrapping flow, clipped scrolling, and radio-group selection are real
        # controls (not catalog-only stubs).
        flow = self.ui.call("flow", column, {"width": 380, "height": 92, "gap": 6})
        self.assertIsInstance(flow, Handle)
        for i in range(4):
            child = self.ui.call("button", flow, {"text": f"Flow {i}", "width": 110, "height": 32})
            self.assertIsInstance(child, Handle)
        scroll = self.ui.call("scroll", column, {"height": 96, "padding": 2, "gap": 2})
        self.assertIsInstance(scroll, Handle)
        for i in range(6):
            child = self.ui.call("label", scroll, {"text": f"Scrollable row {i}", "height": 34})
            self.assertIsInstance(child, Handle)
        radio = self.ui.call("radio_group", column, {
            "options": ["small", {"label": "Medium", "value": "medium"}, "large"],
            "selected": "medium", "option_height": 26})
        self.assertIsInstance(radio, Handle)
        self.assertEqual(self.ui.call("get", radio, "value"), "medium")
        self.assertTrue(self.ui.call("focus", radio)["ok"])
        self.assertTrue(self.ui.call("set", radio, "value", "large")["ok"])
        self.assertEqual(self.ui.call("get", radio, "selected"), "large")
        bad_selection = self.ui.call("set", radio, "value", "not-an-option")
        self.assertFalse(bad_selection["ok"])
        self.assertEqual(self.ui.call("get", radio, "value"), "large")

        frame = self.ui.call("render")
        self.assertTrue(frame["ok"], frame)
        self.assertEqual(frame["backend"], "headless")
        self.assertEqual(frame["windows"], 1)
        scroll_max = self.ui.call("get", scroll, "scroll_max")
        self.assertGreater(scroll_max, 0.0)
        self.assertTrue(self.ui.call("set", scroll, "scroll_y", 24)["ok"])
        self.assertEqual(self.ui.call("get", scroll, "scroll_y"), 24.0)
        self.assertTrue(self.ui.call("render")["ok"])
        caps = self.ui.call("caps")
        self.assertTrue(caps["headless_test_mode"])
        controls = caps.get("implemented_controls", [])
        self.assertTrue({"flow", "scroll", "radio_group"}.issubset(set(controls)), controls)

        # The script-facing window methods delegate to the same native manager.
        self.assertTrue(self.ui.call("hide", root)["ok"])
        self.assertTrue(self.ui.call("show", root)["ok"])
        self.assertTrue(self.ui.call("minimize_window", root)["ok"])
        self.assertTrue(self.ui.call("restore_window", root)["ok"])
        self.assertTrue(self.ui.call("maximize_window", root)["ok"])
        self.assertTrue(self.ui.call("focus_window", root)["ok"])

        # A catalog entry without a renderer must fail, not return a fake handle.
        unsupported = self.ui.call("image", {"source": "missing.png"})
        self.assertFalse(unsupported["ok"])
        self.assertTrue(unsupported["err"].startswith("unsupported:"), unsupported)
        self.assertTrue(self.ui.call("close_window", root)["ok"])
        closed_frame = self.ui.call("render")
        self.assertTrue(closed_frame["ok"], closed_frame)
        self.assertEqual(closed_frame["windows"], 0)

    def test_audio_player_argv_volume_and_stop(self):
        media = Path(self.tmp.name) / "silence fixture.wav"
        media.write_bytes(b"synthetic media placeholder")
        self.assertEqual(self.audio.call("set_volume", 37), 37)
        result = self.audio.call("play", str(media))
        self.assertTrue(result["ok"], result)
        args_file = Path(self.ffplay_args)
        deadline = __import__("time").monotonic() + 2
        while not args_file.exists() and __import__("time").monotonic() < deadline:
            __import__("time").sleep(0.01)
        self.assertTrue(args_file.exists(), "ffplay fixture was not invoked")
        args = args_file.read_text().splitlines()
        self.assertIn("-af", args)
        self.assertIn("volume=37%", args)
        self.assertIn(str(media), args)
        self.assertTrue(self.audio.call("stop")["ok"])

    def test_speech_tts_uses_argv_without_a_shell(self):
        result, error = self.speech.call("speak", "hello from fixture", "en-us", asynchronous=True)
        self.assertEqual(error, "")
        self.assertTrue(result["ok"], result)
        args_file = Path(self.espeak_args)
        deadline = __import__("time").monotonic() + 2
        while not args_file.exists() and __import__("time").monotonic() < deadline:
            __import__("time").sleep(0.01)
        self.assertTrue(args_file.exists(), "espeak fixture was not invoked")
        args = args_file.read_text().splitlines()
        self.assertEqual(args[:2], ["-v", "en-us"])
        self.assertEqual(args[2:], ["hello from fixture"])
        self.assertTrue(self.speech.call("stop_speaking")["ok"])

    def test_midi_without_alsa_is_reported_as_unsupported(self):
        result = self.midi.call("ports")
        available = self.midi.call("available")
        if isinstance(result, dict) and result.get("ok") is False:
            self.assertTrue(result["err"].startswith("unsupported:"), result)
        else:
            self.assertIsInstance(result, list)  # ALSA-enabled hosts may enumerate real ports.
            bad_open = self.midi.call("open", 123)
            self.assertFalse(bad_open["ok"], bad_open)
            self.assertTrue(bad_open["err"].startswith("invalid:"), bad_open)
        self.assertIsInstance(available, bool)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]], verbosity=2)

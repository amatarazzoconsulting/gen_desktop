#!/usr/bin/env python3
"""ABI smoke test for the generated system-library plugins.

Loads every built shared library with ctypes, checks the exported component
entry points (cppux_plugin_abi, cx_component_load/init/start/stop,
cx_available, cx_caps), and verifies that availability is an honest boolean
rather than a crash. It does not require any device or host runtime.

Usage: python3 tests/smoke.py [build-dir]
Exit code 0 means every plugin loaded and answered.
"""
from __future__ import annotations
import ctypes
import sys
from pathlib import Path


class CxPod(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_uint32),
        ("flags", ctypes.c_uint32),
        ("payload", ctypes.c_uint32 * 4),
    ]


class CxPluginInfo(ctypes.Structure):
    _fields_ = [
        ("abi", ctypes.c_uint32),
        ("name", ctypes.c_char_p),
        ("version", ctypes.c_char_p),
        ("describe_json", ctypes.c_char_p),
    ]


def load(path: Path):
    lib = ctypes.CDLL(str(path))
    lib.cppux_plugin_abi.restype = CxPluginInfo
    lib.cppux_plugin_abi.argtypes = []
    for fn in ("cx_component_load", "cx_component_init"):
        getattr(lib, fn).restype = ctypes.c_int
        getattr(lib, fn).argtypes = []
    for fn in ("cx_component_start", "cx_component_stop"):
        getattr(lib, fn).restype = None
        getattr(lib, fn).argtypes = []
    for fn in ("cx_available", "cx_caps"):
        getattr(lib, fn).restype = CxPod
        getattr(lib, fn).argtypes = [ctypes.c_void_p, ctypes.c_size_t]
    return lib


def main(argv):
    root = Path(argv[1]) if len(argv) > 1 else Path("build")
    libs = sorted(root.rglob("*.so")) + sorted(root.rglob("*.dylib")) + sorted(root.rglob("*.dll"))
    if not libs:
        print(f"no shared libraries under {root}", file=sys.stderr)
        return 2
    failures = []
    for path in libs:
        name = path.stem.removeprefix("lib")
        try:
            lib = load(path)
            info = lib.cppux_plugin_abi()
            if info.abi != 1:
                failures.append(f"{name}: abi={info.abi}")
                continue
            if info.name.decode() != name:
                failures.append(f"{name}: manifest name '{info.name.decode()}'")
                continue
            for fn in ("cx_component_load", "cx_component_init"):
                rc = getattr(lib, fn)()
                if rc != 0:
                    failures.append(f"{name}: {fn} -> {rc}")
            lib.cx_component_start()
            available = lib.cx_available(None, 0)
            caps = lib.cx_caps(None, 0)
            if available.type not in (1, 2):  # CX_BOOL or CX_NUM
                failures.append(f"{name}: available type {available.type}")
            avail = bool(available.payload[0]) if available.type == 1 else bool(available.payload[0])
            if caps.type not in (0, 5):  # CX_NULL or CX_OBJ
                failures.append(f"{name}: caps type {caps.type}")
            lib.cx_component_stop()
            print(f"ok   {name:<10} abi={info.abi} version={info.version.decode()} available={avail}")
        except Exception as exc:  # noqa: BLE001 - report every loader error
            failures.append(f"{name}: {exc}")
    if failures:
        for f in failures:
            print("FAIL " + f, file=sys.stderr)
        return 1
    print(f"{len(libs)} plugins loaded and answered")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))

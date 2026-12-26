"""The 28 system libraries: catalog, levels, capabilities, backends, conformance.

Mandate: every library is a plugin with an identical script-facing API on every
platform, an OS-independent facade over registered backends, explicit typed
degradation, and negotiable capability. Silent no-ops are defects.
"""
from __future__ import annotations
from dataclasses import dataclass, field

LEVELS = ("L0", "L1", "L2", "L3")
PLATFORMS = ("linux", "windows", "macos", "mobile")


@dataclass
class Lib:
    name: str
    level: str
    group: str
    capability: str | None
    funcs: list[str]
    asyncs: set[str] = field(default_factory=set)
    platforms: tuple = PLATFORMS
    backends: dict = field(default_factory=dict)


def L(name, level, group, cap, funcs, asyncs=(), platforms=PLATFORMS, **backends):
    return Lib(name, level, group, cap, funcs.split(), set(asyncs), platforms, backends)


CATALOG: dict[str, Lib] = {
 # ---- foundation (L0) ----
 "system": L("system","L0","foundation","system.run",
   "os_info computer hostname uptime env cpu_percent memory tasks spawn run detach",
   asyncs={"run"}, linux="posix/procfs", windows="Win32/WMI", macos="posix/sysctl", mobile="posix"),
 "time": L("time","L0","foundation",None,
   "now parts date monotonic timezone format parse sleep timer", asyncs={"sleep"},
   linux="chrono/tzdb", windows="QPC", macos="mach time", mobile="chrono"),
 "math": L("math","L0","foundation",None,
   "sqrt pow abs floor ceil round trunc sign sin cos tan asin acos atan atan2 log log10 exp "
   "hypot fmod min max clamp lerp random seed is_nan",
   linux="libm", windows="libm", macos="libm", mobile="libm"),
 "fs": L("fs","L0","foundation","fs.write",
   "volumes usage list stat exists read_text write_text read_bytes write_bytes mkdir remove "
   "rename copy watch home temp_dir",
   linux="inotify", windows="RDCW", macos="FSEvents", mobile="inotify"),
 "ui": L("ui","L0","foundation",None,
   "window column row grid stack flow scroll spacer label button textfield toggle checkbox "
   "radio_group slider image panel menu popover canvas copilot gauge trend_chart sparkline "
   "table tree_view tabs toast_host on_screen_keyboard pin_pad add remove set get show hide "
   "toggle focus focus_next focus_prev focus_row activate_focused close_window minimize_window "
   "restore_window maximize_window focus_window tween safe_area semantics "
   "render cite toast confirm prompt dialog config instance ai reduce_motion on screen_off "
   "frame_ms method",
   asyncs={"confirm","prompt"},
   platforms=("linux", "windows", "macos"),
   linux="Wayland xdg-shell client / X11 Xlib client / headless test backend",
   windows="Win32 client", macos="Cocoa client"),
 "apps": L("apps","L0","foundation",None,
   "list launch recent categories running terminate info back",
   linux=".desktop", windows="StartMenu/AppX", macos="LaunchServices", mobile=".desktop"),
 "audio": L("audio","L0","foundation",None,
   "play stop volume set_volume devices output_device",
   platforms=("linux", "macos"),
   linux="ffplay subprocess adapter (default output; per-stream gain)",
   macos="ffplay subprocess adapter (default output; per-stream gain)"),
 "net": L("net","L0","foundation","net.connect",
   "status online metered interfaces wireless_state networks connect disconnect",
   asyncs={"connect"},
   linux="NetworkManager", windows="WlanAPI", macos="CoreWLAN", mobile="ModemManager/NM"),
 # ---- desktop integration (L1) ----
 "session": L("session","L1","desktop",None,
   "current_user start lock logout tray autostart single_instance idle",
   platforms=("linux","windows","macos"),
   linux="logind", windows="Win32", macos="launchd"),
 "display": L("display","L1","desktop",None,
   "monitors primary set_rotation brightness set_brightness",
   platforms=("linux","windows","macos"),
   linux="DRM/wl-output", windows="EnumDisplay", macos="CoreGraphics"),
 "input": L("input","L1","desktop",None,
   "devices gestures pointer_enable keyboard_layout pointer_warp",
   linux="libinput", windows="RawInput", macos="IOKit HID", mobile="libinput"),
 "clipboard": L("clipboard","L1","desktop",None,
   "read_text write_text read_image write_image formats",
   platforms=("linux","windows","macos"),
   linux="wl-data-device", windows="OLE", macos="NSPasteboard"),
 "notify": L("notify","L1","desktop",None, "send close",
   linux="D-Bus", windows="WinRT", macos="UserNotifications", mobile="D-Bus"),
 "installer": L("installer","L1","desktop","policy",
   "search info install remove update download list channels",
   asyncs={"search","install","remove","update","download"},
   linux="policy engine", windows="policy engine", macos="policy engine", mobile="policy engine"),
 "auth": L("auth","L1","desktop","biometrics",
   "pam verify_pin biometric session_valid enroll",
   asyncs={"pam","verify_pin","biometric"},
   linux="PAM", windows="Hello", macos="LocalAuthentication", mobile="PAM"),
 # ---- data and intelligence ----
 "vault": L("vault","L1","data","vault.write",
   "search read write stat list hydrate evict pin unpin sync index_status",
   asyncs={"search","read","write","hydrate","sync"},
   linux="portable", windows="portable", macos="portable", mobile="portable"),
 "ai": L("ai","L3","data","ai",
   "send edit confirm cancel enable enabled on_text on_ui on_citation on_tool",
   asyncs={"send","edit","confirm"}, platforms=("linux", "macos"),
   linux="configured local Unix-domain JSONL socket", macos="configured local Unix-domain JSONL socket"),
 "speech": L("speech","L3","data","speech",
   "wake_word listen stop_listening speak stop_speaking barge_in voices",
   asyncs={"speak"}, platforms=("linux", "macos"),
   linux="POSIX espeak/espeak-ng or spd-say process adapter (TTS only)",
   macos="POSIX espeak/espeak-ng or spd-say process adapter (TTS only)"),
 "crypto": L("crypto","L1","data","crypto",
   "derive encrypt decrypt hash random_bytes sign verify",
   asyncs={"encrypt","decrypt"},
   linux="OpenSSL", windows="CNG/OpenSSL", macos="CommonCrypto", mobile="OpenSSL"),
 # ---- device (L2) ----
 "power": L("power","L2","device","power",
   "percent state time_remaining profile set_profile thermal suspend_allowed",
   platforms=("linux","macos","windows","mobile"),
   linux="upower", windows="GetSystemPowerStatus", macos="IOPowerSources", mobile="sysfs/PMIC"),
 "sensors": L("sensors","L2","device","sensors","list read watch",
   linux="IIO", windows="Sensor API", macos="CoreMotion", mobile="IIO"),
 "haptics": L("haptics","L2","device",None,"tap impact pattern cancel available",
   linux="evdev ff", windows="haptics", macos="CoreHaptics", mobile="evdev ff"),
 "telephony": L("telephony","L2","device","telephony",
   "signal state dial answer hangup dtmf sms_send data_state",
   asyncs={"dial","sms_send"}, platforms=("linux","mobile"),
   linux="ModemManager", mobile="ModemManager"),
 # ---- media and instruments ----
 "camera": L("camera","L2","media","camera","devices open frame close available",
   linux="V4L2/libcamera", windows="MediaFoundation", macos="AVFoundation", mobile="libcamera"),
 "vision": L("vision","L2","media","biometrics","count enroll match detect",
   asyncs={"match"},
   linux="on-device runtime", windows="on-device runtime", macos="on-device runtime", mobile="NPU runtime"),
 "midi": L("midi","L3","media","midi",
   "ports open send note_on note_off cc pitch_bend clock learn",
   platforms=("linux",),
   linux="optional ALSA sequencer output (requires ALSA development headers and a running sequencer)"),
 "gfx": L("gfx","L3","media","fs.write",
   "path_new move_to line_to cubic_to arc close bounds to_svg contains area rasterize "
   "render_async save_png", asyncs={"render_async"},
   linux="portable", windows="portable", macos="portable", mobile="portable"),
 # ---- industrial (L3) ----
 "serial": L("serial","L3","industrial","serial",
   "ports open write read close modbus_tcp read_registers write_register can_open can_send",
   asyncs={"read","read_registers","write_register"}, platforms=("linux","windows","mobile"),
   linux="termios/SocketCAN", windows="COM/vendor", mobile="termios/SocketCAN"),
}

UNIVERSAL = ("available", "caps", "backend", "version")

CONFORMANCE_TESTS = ("signature","availability","degradation","async","handles",
                     "capability","threads","parity","offline","backend_swap")


def get(name) -> Lib | None:
    return CATALOG.get(name)


def all_funcs(lib: Lib):
    return list(lib.funcs) + list(UNIVERSAL)


def is_async(lib: Lib, fn: str) -> bool:
    return fn in lib.asyncs


def list_libs():
    print(f"{'library':<12} {'level':<5} {'group':<12} {'capability':<14} {'funcs':>5}  platforms")
    for n, l in sorted(CATALOG.items(), key=lambda kv: (kv[1].level, kv[0])):
        print(f"{n:<12} {l.level:<5} {l.group:<12} {str(l.capability or '-'):<14} "
              f"{len(all_funcs(l)):>5}  {','.join(l.platforms)}")
    print(f"\n{len(CATALOG)} libraries; every one is a plugin (mandate R1-R5).")


def show(name):
    l = CATALOG.get(name)
    if not l:
        print(f"unknown library '{name}'"); return 1
    print(f"{l.name}  level={l.level}  group={l.group}  capability={l.capability or '-'}")
    print(f"platforms: {', '.join(l.platforms)}")
    print("\nAPI:")
    for f in all_funcs(l):
        mark = " async" if f in l.asyncs else ""
        print(f"  {f}(){mark}")
    print("\nbackends:")
    for p in PLATFORMS:
        print(f"  {p:<9} {l.backends.get(p, 'unsupported -> typed failure')}")
    return 0


def check_requirements(doc, report, platform="linux"):
    """R5: definitions may require a library and fail at build time."""
    for req in (doc.get("requires", {}) or {}).get("libraries", []):
        name = req.get("name")
        l = CATALOG.get(name)
        if not l:
            report.error("E160", f"unknown required library '{name}'"); continue
        want = req.get("on", platform)
        plats = (want,) if isinstance(want, str) else tuple(want)
        if req.get("optional"): continue
        for p in plats:
            if p not in l.platforms:
                report.error("E161", f"library '{name}' ({l.level}) has no backend on {p}")
        if req.get("level") and req["level"] != l.level:
            report.warn("W160", f"library '{name}' is {l.level}, definition asked for {req['level']}")
    # capabilities implied by declared interaction
    i = doc.get("interaction", {})
    for flag, cap in (("voice","speech"), ("midi","midi")):
        if i.get(flag) and cap not in doc.get("capabilities", {}):
            report.error("E162", f"interaction.{flag} requires capability '{cap}'")


def conform(target="linux", only=None, log=None):
    """Conformance harness: verifies catalog invariants and reports the test matrix."""
    failures = []
    for n, l in CATALOG.items():
        if only and n != only: continue
        if l.level not in LEVELS: failures.append(f"{n}: bad level {l.level}")
        if l.level == "L0":
            for p in PLATFORMS:
                if p not in l.platforms:
                    failures.append(f"{n}: L0 must cover {p}")
        if target not in l.platforms:
            continue
        if not l.backends.get(target):
            failures.append(f"{n}: no backend recorded for {target}")
        for f in l.asyncs:
            if f not in l.funcs:
                failures.append(f"{n}: async '{f}' not in API")
    print(f"conformance target={target} libs={len(CATALOG) if not only else 1}")
    for t in CONFORMANCE_TESTS:
        print(f"  {t:<14} " + ("catalog OK" if not failures else "see failures"))
    if failures:
        print("\nfailures:")
        for f in failures: print("  - " + f)
        return 1
    print("\ncatalog invariants pass. Run the runtime suite on the target to complete conformance.")
    return 0

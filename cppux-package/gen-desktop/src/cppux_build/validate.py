"""Cross-field semantics for kinds, boards, interaction, state, context, libraries."""
from __future__ import annotations
import re
from .paths import runtime_path_ok
from .toolchain import TRIPLES
from . import board as boardmod, interaction as imod, state as smod, libs

SHELL_ONLY = {"focus_policy","workspaces","workspace","tiling","snap"}
ANCHORS = {"free","top_left","top_right","bottom_left","bottom_right","center"}
LAYERS = {"desktop","normal","overlay"}


def validate_semantic(doc, report, args=None):
    t = doc.get("target", {})
    platform = t.get("platform","auto"); role = t.get("role","application")
    render = t.get("render","auto"); kind = doc.get("kind")
    mode = t.get("script_mode", getattr(args,"script_mode","aot") if args else "aot")
    arch = (t.get("arch") or getattr(args, "arch", None)
            or (doc.get("board") or {}).get("arch") or "x86_64")

    name = (doc.get("metadata") or {}).get("name")
    if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", name) or ".." in name:
        report.error("E020", "metadata.name must be 1-64 characters of [A-Za-z0-9._-] "
                             "and may not contain '..' or path separators")
    if arch not in TRIPLES: report.error("E220", f"unsupported arch '{arch}'")
    if role == "shell" and platform in ("windows","macos"):
        report.error("E210", "shell role is Linux-only")
    if render in ("x11","wayland","drm","qt","gtk","eink") and platform in ("windows","macos"):
        report.error("E201", f"render '{render}' not available on {platform}")

    boardmod.validate_board(doc, report, args)
    imod.validate(doc, report)
    smod.validate(doc, report)
    libs.check_requirements(doc, report, platform if platform != "auto" else "linux")

    if kind == "kiosk":
        k = doc.get("kiosk", {})
        if not k.get("primary_app") and not k.get("home_url"):
            report.error("E010", "kiosk requires primary_app or home_url")
    if kind == "embedded":
        e = doc.get("embedded", {})
        if e.get("min_temp_c",5) >= e.get("max_temp_c",30):
            report.error("E011", "embedded.min_temp_c must be < max_temp_c")
    if kind == "touch_grid":
        g = doc.get("grid", {})
        if g.get("columns",4)*g.get("rows",3) > 64: report.warn("W101","grid > 64 tiles; consider paging")
    if kind == "widget":
        w = doc.get("widget", {})
        if not w.get("id"): report.error("E012","widget requires widget.id")
        s, mn, mx = w.get("size",[260,260]), w.get("min_size",s), w.get("max_size",s)
        if mn[0]>s[0] or mn[1]>s[1] or mx[0]<s[0] or mx[1]<s[1]:
            report.error("E012","widget size outside min/max bounds")
        if w.get("anchor","free") not in ANCHORS: report.error("E013","unknown widget.anchor")
        if w.get("layer","normal") not in LAYERS: report.error("E013","unknown widget.layer")
    if kind == "ai_desktop":
        sh = doc.get("shell", {})
        if sh.get("presentation")=="ai" and not sh.get("fallback"):
            report.error("E710","ai presentation requires shell.fallback")
        if not doc.get("copilot"): report.error("E711","ai_desktop requires copilot section")
    if kind == "mobile":
        if role != "shell": report.error("E170","mobile kind requires role: shell")
        m = doc.get("mobile", {})
        if m.get("navigation") not in (None,"gestures","three_button"):
            report.error("E171","mobile.navigation must be gestures or three_button")
        if not doc.get("board"): report.warn("W170","mobile without a board file; geometry defaults apply")

    win = doc.get("windows", {})
    if role != "shell":
        for k in SHELL_ONLY:
            if k in win: report.warn("W211", f"shell-only window key '{k}' ignored")

    rt = doc.get("paths", {}).get("runtime", {})
    if "resource_root" in rt and not runtime_path_ok(rt["resource_root"]):
        report.error("E421","runtime.resource_root must be @exe-relative or absolute")
    for p in rt.get("plugin_dirs", []):
        if not runtime_path_ok(p): report.error("E421","runtime.plugin_dirs must be @exe-relative or absolute")

    vm = doc.get("vm", {})
    if mode in ("vm","hybrid"):
        if vm.get("allow_source") and vm.get("sandbox","standard")=="off":
            report.error("E331","allow_source requires a sandbox")
        if vm.get("allow_dynamic_import") and "dynamic_import" not in doc.get("capabilities", {}):
            report.error("E332","dynamic import requires dynamic_import capability")
        if vm.get("hot_reload") and role == "appliance":
            report.warn("W330","hot reload enabled on an appliance")

    ctx = doc.get("context", {}) or {}
    bio = ctx.get("biometrics", {}) or {}
    if bio.get("enabled"):
        caps = doc.get("capabilities", {})
        if "biometrics" not in caps: report.error("E180","biometrics enabled without the capability")
        if bio.get("processing") != "on_device": report.error("E181","biometrics must process on_device")
        if bio.get("retain_frames"): report.error("E182","biometrics must not retain frames")
        if bio.get("infer_sensitive"): report.error("E183","sensitive-attribute inference is forbidden")
        if bio.get("enrollment") != "required": report.error("E184","biometrics require enrollment")
        if bio.get("opt_out") != "always_visible": report.error("E185","opt_out must be always_visible")
        if not bio.get("notice"): report.error("E186","biometrics require a visible notice")
        if not bio.get("legal_review"): report.warn("W180","biometrics enabled without recorded legal review")

    if doc.get("image") and platform not in ("linux","auto"):
        report.error("E914","OS images require target.platform: linux")
    if doc.get("fonts", {}).get("system")=="bitmap" and not doc.get("fonts", {}).get("fontgen"):
        report.warn("W110","bitmap fonts without fontgen; falling back to builtin")

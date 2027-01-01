"""Board files: the motherboard is part of the definition."""
from __future__ import annotations
from pathlib import Path
from .errors import CppuxError

FIELDS = {"id","soc","arch","cpu_flags","gpu","display","touch","modem","audio",
          "sensors","power","kernel","drivers"}
GPU_API = {"gl","vulkan","none"}


def load_board(path: Path) -> dict:
    import yaml
    text = path.read_text(encoding="utf-8")
    if "\t" in text: raise CppuxError("E002", "tab character is not allowed", file=str(path))
    doc = yaml.safe_load(text) or {}
    board = doc.get("board", doc)
    if not isinstance(board, dict):
        raise CppuxError("E222", "board file must contain a mapping", file=str(path))
    unknown = set(board) - FIELDS
    if unknown:
        raise CppuxError("E222", f"unknown board keys: {', '.join(sorted(unknown))}", file=str(path))
    if not board.get("id"):
        raise CppuxError("E222", "board requires board.id", file=str(path))
    return {"board": board, "__board_file__": str(path)}


def apply_board(doc):
    """Board supplies defaults for target, icons, audio, and image."""
    b = doc.get("board")
    if not b: return
    if not isinstance(b, dict):
        return  # Keep malformed input for schema/semantic diagnostics.
    t = doc.setdefault("target", {})
    if not isinstance(t, dict):
        return
    t.setdefault("platform", "linux")
    t.setdefault("arch", b.get("arch", "x86_64"))
    gpu_cfg = b.get("gpu") if isinstance(b.get("gpu"), dict) else {}
    gpu = gpu_cfg.get("api")
    if gpu in GPU_API: t.setdefault("gpu", gpu)
    disp = b.get("display") if isinstance(b.get("display"), dict) else {}
    if disp:
        ic = doc.setdefault("icons", {})
        if "sizes" not in ic:
            dpi = disp.get("dpi", 96)
            ic["sizes"] = [24, 32] if dpi >= 300 else ([16, 24, 32] if dpi >= 160 else [16, 24])
        tk = doc.setdefault("tokens", {}).setdefault("display", {})
        for k in ("width","height","dpi","refresh_hz","rotation"):
            if k in disp: tk.setdefault(k, disp[k])
        if "safe_area" in disp:
            doc.setdefault("mobile", {}).setdefault("safe_area", disp["safe_area"])
    if b.get("audio"):
        a = doc.setdefault("audio", {})
        if isinstance(a, dict) and isinstance(b["audio"], dict):
            for k in ("rate","block"):
                if k in b["audio"]: a.setdefault(k, b["audio"][k])
    img = doc.setdefault("image", {})
    if not isinstance(img, dict):
        return
    if b.get("drivers"):
        current = img.get("drivers", [])
        if not isinstance(current, list): current = []
        img["drivers"] = sorted(set(current + ["board"]))
    k = b.get("kernel") if isinstance(b.get("kernel"), dict) else {}
    for src, dst in (("defconfig","kernel_defconfig"), ("dtb","kernel_dtb"), ("fragments","kernel_fragments")):
        if src in k: img.setdefault(dst, k[src])


def validate_board(doc, report, args=None):
    b = doc.get("board")
    if not b: return
    if not isinstance(b, dict):
        report.error("E222", "board must be a mapping")
        return
    t = doc.get("target", {})
    if not isinstance(t, dict):
        report.error("E220", "target must be a mapping")
        t = {}
    if t.get("platform") not in ("linux", "auto"):
        report.error("E222", "board files require target.platform: linux")
    if b.get("arch") and t.get("arch") and b["arch"] != t["arch"]:
        report.error("E222", f"board arch '{b['arch']}' conflicts with target arch '{t['arch']}'")
    gpu_cfg = b.get("gpu") if isinstance(b.get("gpu"), dict) else {}
    gpu = gpu_cfg.get("api")
    if gpu and t.get("gpu") not in (None, "none", gpu):
        report.warn("W220", f"target.gpu '{t['gpu']}' overrides board gpu '{gpu}'")
    d = b.get("display") if isinstance(b.get("display"), dict) else {}
    for k in ("width","height"):
        if k in d and (not isinstance(d[k], int) or d[k] <= 0):
            report.error("E223", f"board.display.{k} must be a positive integer")
    dpi = d.get("dpi", 96)
    if not isinstance(dpi, (int, float)) or isinstance(dpi, bool) or dpi <= 0:
        report.error("E223", "board.display.dpi must be a positive number")
    if doc.get("kind") == "mobile" and not d:
        report.error("E224", "mobile kind requires board.display geometry")
    if (b.get("modem") or {}) and "telephony" not in doc.get("capabilities", {}):
        report.warn("W221", "board has a modem but the telephony capability is not granted")


def kernel_recipe(doc):
    b = doc.get("board") or {}
    k = b.get("kernel") or {}
    return {"defconfig": k.get("defconfig"), "dtb": k.get("dtb"),
            "fragments": k.get("fragments", []), "drivers": b.get("drivers", [])}


def summary(doc):
    b = doc.get("board")
    if not b: return "none"
    d = b.get("display") or {}
    g = b.get("gpu") or {}
    return (f"{b.get('id')} arch={b.get('arch')} gpu={g.get('driver','?')}/{g.get('api','?')} "
            f"panel={d.get('width','?')}x{d.get('height','?')}@{d.get('refresh_hz','?')}Hz dpi={d.get('dpi','?')}")

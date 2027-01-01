"""Interaction profiles: how a human operates the device."""
from __future__ import annotations
import json
from pathlib import Path

DEFAULTS = {"pointer": True, "keyboard": True, "keypad": False, "touch": False,
            "gamepad": False, "voice": False, "midi": False,
            "focus_ring": "standard", "target_min": "44px", "timeout_s": 0}
RINGS = {"standard", "high_contrast", "ten_foot", "none"}
FLAGS = ("pointer", "keyboard", "keypad", "touch", "gamepad", "voice", "midi")


def px(v) -> int:
    if isinstance(v, (int, float)): return int(v)
    s = str(v).strip().lower()
    return int(float(s[:-2])) if s.endswith("px") else int(float(s))


def normalize(doc) -> dict:
    raw = doc.get("interaction", {})
    if raw is not None and not isinstance(raw, dict):
        return dict(DEFAULTS)  # Preserve malformed input so schema validation can report it.
    i = dict(DEFAULTS); i.update(raw or {})
    kind = doc.get("kind")
    if kind == "mobile":
        i.setdefault("pointer", False)
        i.update({k: v for k, v in {"pointer": False, "touch": True, "focus_ring": "none"}.items()
                  if "interaction" not in doc or k not in doc["interaction"]})
    if kind in ("kiosk",) and doc.get("kiosk", {}).get("hide_cursor"):
        i["pointer"] = False
    if kind == "signage":
        for f in FLAGS: i[f] = False
        i["focus_ring"] = "none"
    doc["interaction"] = i
    return i


def validate(doc, report):
    i = doc.get("interaction", {})
    if not isinstance(i, dict):
        report.error("E140", "interaction must be a mapping")
        return
    if i.get("focus_ring") not in RINGS:
        report.error("E140", f"unknown focus_ring '{i.get('focus_ring')}'")
    try:
        target_min = px(i.get("target_min", 44))
    except (TypeError, ValueError, OverflowError):
        report.error("E141", "interaction.target_min must be a pixel value or number")
        target_min = 44
    if target_min < 24:
        report.warn("W140", "target_min below 24px is unusable for touch or gloved input")
    if i.get("touch") and px(i.get("target_min", 44)) < 44:
        report.warn("W140", "touch devices should use target_min >= 44px (88px for gloves)")
    if i.get("gamepad") and i.get("focus_ring") == "none":
        report.error("E141", "gamepad navigation requires a visible focus_ring")
    if not any(i.get(f) for f in FLAGS) and doc.get("kind") not in ("signage", "eink_panel"):
        report.warn("W141", "no input channel enabled; device is display-only")
    if i.get("voice") and "speech" not in doc.get("capabilities", {}):
        report.error("E142", "voice interaction requires the speech capability")
    if i.get("midi") and "midi" not in doc.get("capabilities", {}):
        report.error("E143", "midi interaction requires the midi capability")
    if i.get("timeout_s", 0) and doc.get("target", {}).get("role") != "appliance":
        report.warn("W142", "timeout_s is intended for appliances")


def emit(doc, out: Path):
    i = doc.get("interaction", DEFAULTS)
    (out / "resources").mkdir(parents=True, exist_ok=True)
    (out / "resources" / "interaction.json").write_text(json.dumps(i, indent=2))
    return [f"CPPUX_INPUT_POINTER={int(bool(i.get('pointer')))}",
            f"CPPUX_INPUT_TOUCH={int(bool(i.get('touch')))}",
            f"CPPUX_INPUT_KEYPAD={int(bool(i.get('keypad')))}",
            f"CPPUX_INPUT_GAMEPAD={int(bool(i.get('gamepad')))}",
            f"CPPUX_FOCUS_RING={RINGS_ORDER[i.get('focus_ring','standard')]}",
            f"CPPUX_TARGET_MIN={px(i.get('target_min',44))}",
            f"CPPUX_TIMEOUT_S={int(i.get('timeout_s',0))}"]


RINGS_ORDER = {"standard": 0, "high_contrast": 1, "ten_foot": 2, "none": 3}

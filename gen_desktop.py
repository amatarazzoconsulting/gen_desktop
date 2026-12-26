#!/usr/bin/env python3
# gen_desktop.py — declarative desktop compiler, styler, packager, and image assembler
# for the cppux/ui runtime. Part of the LOWL gen_kernel pipeline.
# By Anthony Matarazzo (c) 2026 · MIT · single file, stdlib + PyYAML.
#
# cppux/v1 YAML in -> validated model, resolved styles, emitted C++20, CMake project,
# describe.json, sha256 manifest, lockfile, packages, bootable ISO/VM images out.
# Runtime discovered as "cppux" OR "ui" at tool time, CMake time, and compile time.
# USB writing is deliberately absent: separate privileged gen_media process.
#
# Exit codes: 0 ok · 1 validation · 2 usage · 4 compile/link · 6 asset
#             7 acquisition · 8 package/image · 10 missing dependency.
    
import argparse
import colorsys
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import urllib.request
import zipfile
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

VERSION = "2.0.0"
SCHEMA = "cppux/v1"
EXIT_OK, EXIT_VALIDATION, EXIT_USAGE, EXIT_COMPILE = 0, 1, 2, 4
EXIT_ASSET, EXIT_ACQUIRE, EXIT_IMAGE, EXIT_MISSING_DEP = 6, 7, 8, 10
DRY = False

try:
    import yaml
except ImportError:
    sys.stderr.write("E900: PyYAML is required.  install: pip install pyyaml\n")
    sys.exit(EXIT_MISSING_DEP)


class Fail(Exception):
    def __init__(self, code: int, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


# ---------------------------------------------------------------------------
# 1. Diagnostics and utilities
# ---------------------------------------------------------------------------

class Diag:
    def __init__(self, strict: bool = False):
        self.strict = strict
        self.items: List[Tuple[str, str, str]] = []

    def error(self, code: str, msg: str): self.items.append(("error", code, msg))
    def warn(self, code: str, msg: str):
        self.items.append(("error" if self.strict else "warning", code, msg))
    def note(self, msg: str): self.items.append(("note", "----", msg))

    @property
    def errors(self) -> int: return sum(1 for s, _, _ in self.items if s == "error")
    def ok(self) -> bool: return self.errors == 0

    def render(self, as_json: bool = False):
        if as_json:
            print(json.dumps([{"severity": s, "code": c, "message": m}
                              for s, c, m in self.items if s != "note"], indent=2))
            return
        for sev, code, msg in self.items:
            if sev != "note":
                sys.stderr.write("%s %s: %s\n" % (sev, code, msg))


def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""): h.update(chunk)
    return h.hexdigest()

def sha256_text(s: str) -> str: return hashlib.sha256(s.encode("utf-8")).hexdigest()

def dir_bytes(p: Path) -> int:
    if p.is_file(): return p.stat().st_size
    return sum(f.stat().st_size for f in p.rglob("*") if f.is_file())

def write_json(p: Path, obj: Any):
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(obj, indent=2) + "\n", encoding="utf-8")

def read_yaml(p: Path) -> Dict:
    data = yaml.safe_load(p.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise Fail(EXIT_VALIDATION, "E001: %s must contain a YAML mapping" % p)
    return data

def run(cmd: List[Any], cwd: Optional[Path] = None, env: Optional[Dict] = None,
        capture: bool = False, code: int = EXIT_COMPILE) -> subprocess.CompletedProcess:
    argv = [str(c) for c in cmd]
    print("  $ " + " ".join(argv))
    if DRY: return subprocess.CompletedProcess(argv, 0, "", "")
    merged = dict(os.environ)
    if env: merged.update({k: str(v) for k, v in env.items()})
    proc = subprocess.run(argv, cwd=str(cwd) if cwd else None, env=merged,
                          stdout=subprocess.PIPE if capture else None,
                          stderr=subprocess.PIPE if capture else None, text=True)
    if proc.returncode != 0:
        raise Fail(code, "command failed (%d): %s\n%s"
                   % (proc.returncode, " ".join(argv), proc.stderr or ""))
    return proc

def need_tool(name: str) -> str:
    found = shutil.which(name)
    if not found:
        raise Fail(EXIT_MISSING_DEP, "E920: missing required tool '%s'; install it and retry" % name)
    return found

def split_top(s: str, sep: str = ",") -> List[str]:
    parts, depth, cur = [], 0, []
    for ch in s:
        if ch == "(": depth += 1
        elif ch == ")": depth = max(0, depth - 1)
        if ch == sep and depth == 0:
            parts.append("".join(cur).strip()); cur = []
        else: cur.append(ch)
    if cur: parts.append("".join(cur).strip())
    return [p for p in parts if p]


# ---------------------------------------------------------------------------
# 2. Colors, units, values
# ---------------------------------------------------------------------------

NAMED_COLORS = {
    "black": "#000000", "white": "#ffffff", "red": "#ff0000", "green": "#008000",
    "blue": "#0000ff", "yellow": "#ffff00", "cyan": "#00ffff", "magenta": "#ff00ff",
    "gray": "#808080", "grey": "#808080", "silver": "#c0c0c0", "orange": "#ffa500",
    "purple": "#800080", "navy": "#000080", "teal": "#008080", "olive": "#808000",
    "maroon": "#800000", "lime": "#00ff00", "aqua": "#00ffff", "fuchsia": "#ff00ff",
    "pink": "#ffc0cb", "gold": "#ffd700", "indigo": "#4b0082", "violet": "#ee82ee",
    "brown": "#a52a2a", "salmon": "#fa8072", "coral": "#ff7f50", "crimson": "#dc143c",
    "darkgray": "#a9a9a9", "lightgray": "#d3d3d3", "slate": "#708090",
}
LENGTH_RE = re.compile(r"^-?(?:\d+(?:\.\d+)?|\.\d+)(px|pt|em|rem|dp|vw|vh|%)?$")
TIME_RE = re.compile(r"^\d+(?:\.\d+)?(?:s|ms)$")
BORDER_STYLES = {"none", "solid", "dashed", "dotted", "double", "groove", "ridge"}

def clamp01(x: float) -> float: return max(0.0, min(1.0, x))

def parse_color(v: Any) -> Optional[Tuple[float, float, float, float]]:
    v = str(v).strip().lower()
    if v == "transparent": return (0.0, 0.0, 0.0, 0.0)
    if v in NAMED_COLORS: v = NAMED_COLORS[v]
    m = re.fullmatch(r"#([0-9a-f]{3,8})", v)
    if m:
        h = m.group(1)
        if len(h) in (3, 4): h = "".join(c * 2 for c in h)
        if len(h) == 6: h += "ff"
        if len(h) != 8: return None
        return tuple(int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4, 6))
    m = re.fullmatch(r"rgba?\(([^)]*)\)", v)
    if m:
        n = [p.strip() for p in m.group(1).split(",")]
        if len(n) not in (3, 4): return None
        try:
            r, g, b = (float(x) / 255.0 for x in n[:3])
            a = float(n[3]) if len(n) == 4 else 1.0
        except ValueError: return None
        return (clamp01(r), clamp01(g), clamp01(b), clamp01(a))
    m = re.fullmatch(r"hsla?\(([^)]*)\)", v)
    if m:
        n = [p.strip() for p in m.group(1).split(",")]
        if len(n) not in (3, 4): return None
        try:
            h = float(n[0]) % 360.0
            s = float(n[1].rstrip("%")) / 100.0
            l = float(n[2].rstrip("%")) / 100.0
            a = float(n[3]) if len(n) == 4 else 1.0
        except ValueError: return None
        r, g, b = colorsys.hls_to_rgb(h / 360.0, clamp01(l), clamp01(s))
        return (r, g, b, clamp01(a))
    return None

def is_length(v: Any, percent: bool = True, auto: bool = False) -> bool:
    v = str(v).strip()
    if auto and v == "auto": return True
    m = LENGTH_RE.fullmatch(v)
    if not m: return False
    if m.group(1) == "%" and not percent: return False
    return True

def norm_length(v: Any) -> str:
    v = str(v).strip()
    m = LENGTH_RE.fullmatch(v)
    if m and not m.group(1) and v not in ("0", "-0", "0.0"): return v + "px"
    return v

def is_number(v: Any) -> bool:
    try: float(str(v)); return True
    except ValueError: return False

def luminance(c) -> float:
    def lin(u): return u / 12.92 if u <= 0.03928 else ((u + 0.055) / 1.055) ** 2.4
    return 0.2126 * lin(c[0]) + 0.7152 * lin(c[1]) + 0.0722 * lin(c[2])

def contrast_ratio(a, b) -> float:
    la, lb = luminance(a), luminance(b)
    return (max(la, lb) + 0.05) / (min(la, lb) + 0.05)

def norm_shadow(v: Any) -> Optional[str]:
    outs = []
    for part in split_top(str(v)):
        color, nums, inset = None, [], False
        for t in split_top(part, " "):
            tl = t.lower()
            if tl == "inset": inset = True; continue
            if tl == "currentcolor": color = t; continue
            if (t.startswith("#") or "(" in t or tl in NAMED_COLORS) and parse_color(t):
                color = t; continue
            if is_length(t, percent=False): nums.append(norm_length(t)); continue
            return None
        if not 2 <= len(nums) <= 4: return None
        while len(nums) < 4: nums.append("0px")
        outs.append(("inset " if inset else "") + " ".join(nums) + " " + (color or "currentcolor"))
    return ", ".join(outs) if outs else None

def css_color(v: str) -> str:
    c = parse_color(v)
    if not c: return "#000000"
    return "#%02x%02x%02x" % (int(c[0] * 255), int(c[1] * 255), int(c[2] * 255))


# ---------------------------------------------------------------------------
# 3. Property table, shorthands, validation
# ---------------------------------------------------------------------------

def E(*vals): return "enum:" + "|".join(vals)
LEN, LENA, LENP = "length", "length_auto", "length_nopct"
COL, NUM, INT, STR, TIME = "color", "number", "integer", "string", "time"

PROPERTY_SPECS: Dict[str, str] = {
    "display": E("block", "flex", "grid", "inline", "inline_block", "none", "contents"),
    "position": E("static", "relative", "absolute", "fixed", "sticky"),
    "box_sizing": E("content_box", "border_box"),
    "flex_direction": E("row", "row_reverse", "column", "column_reverse"),
    "flex_wrap": E("nowrap", "wrap", "wrap_reverse"),
    "justify_content": E("start", "end", "center", "space_between", "space_around", "space_evenly"),
    "align_items": E("start", "end", "center", "stretch", "baseline"),
    "align_content": E("start", "end", "center", "stretch", "space_between", "space_around"),
    "align_self": E("auto", "start", "end", "center", "stretch", "baseline"),
    "flex_grow": NUM, "flex_shrink": NUM, "flex_basis": LENA,
    "gap": LEN, "row_gap": LEN, "column_gap": LEN,
    "grid_template_columns": STR, "grid_template_rows": STR, "grid_template_areas": STR,
    "grid_column": STR, "grid_row": STR,
    "width": LENA, "height": LENA, "min_width": LENA, "max_width": LENA,
    "min_height": LENA, "max_height": LENA, "aspect_ratio": STR,
    "top": LENA, "right": LENA, "bottom": LENA, "left": LENA,
    "overflow": E("visible", "hidden", "auto", "scroll", "clip"),
    "overflow_x": E("visible", "hidden", "auto", "scroll", "clip"),
    "overflow_y": E("visible", "hidden", "auto", "scroll", "clip"),
    "z_index": INT, "opacity": NUM,
    "visibility": E("visible", "hidden", "collapse"),
    "cursor": E("auto", "default", "pointer", "text", "move", "grab", "grabbing",
                "not_allowed", "crosshair", "wait", "none"),
    "pointer_events": E("auto", "none"), "user_select": E("none", "auto", "text", "all"),
    "background_color": COL, "background_image": STR, "background_size": STR,
    "background_position": STR,
    "background_repeat": E("repeat", "no_repeat", "repeat_x", "repeat_y"),
    "backdrop_filter": STR, "filter": STR,
    "mix_blend_mode": E("normal", "multiply", "screen", "overlay", "darken", "lighten",
                        "color_dodge", "color_burn", "difference", "exclusion"),
    "color": COL, "font_family": STR, "font_size": LENP,
    "font_weight": E("normal", "bold", "bolder", "lighter",
                     "100", "200", "300", "400", "500", "600", "700", "800", "900"),
    "font_style": E("normal", "italic", "oblique"),
    "line_height": STR, "letter_spacing": LEN, "word_spacing": LEN,
    "text_align": E("left", "right", "center", "justify", "start", "end"),
    "text_decoration": E("none", "underline", "overline", "line_through"),
    "text_transform": E("none", "uppercase", "lowercase", "capitalize"),
    "white_space": E("normal", "nowrap", "pre", "pre_wrap"),
    "text_overflow": E("clip", "ellipsis"), "direction": E("ltr", "rtl"),
    "box_shadow": "shadow", "text_shadow": "shadow",
    "transform": STR, "transform_origin": STR,
    "transition_property": STR, "transition_duration": STR,
    "transition_timing_function": STR, "transition_delay": STR,
    "animation": STR, "animation_duration": TIME, "animation_iteration_count": STR,
    "outline_width": LENP, "outline_color": COL,
    "outline_style": E(*sorted(BORDER_STYLES)), "outline_offset": LEN,
}
for _s in ("top", "right", "bottom", "left"):
    PROPERTY_SPECS["margin_" + _s] = LENA
    PROPERTY_SPECS["padding_" + _s] = LEN
    PROPERTY_SPECS["border_" + _s + "_width"] = LENP
    PROPERTY_SPECS["border_" + _s + "_color"] = COL
    PROPERTY_SPECS["border_" + _s + "_style"] = E(*sorted(BORDER_STYLES))
PROPERTY_SPECS["border_width"] = LENP
PROPERTY_SPECS["border_color"] = COL
PROPERTY_SPECS["border_style"] = E(*sorted(BORDER_STYLES))
for _c in ("top_left", "top_right", "bottom_right", "bottom_left"):
    PROPERTY_SPECS["border_" + _c + "_radius"] = LEN
PROPERTY_SPECS["border_radius"] = LEN

SHORTHANDS = {"margin", "padding", "inset", "border", "border_radius", "font",
              "background", "flex", "flex_flow", "gap", "transition"}
INHERITABLE = {"color", "font_family", "font_size", "font_weight", "font_style",
               "line_height", "letter_spacing", "word_spacing", "text_align",
               "text_transform", "white_space", "direction", "cursor", "visibility"}
DEFAULTS = {"display": "block", "position": "static", "opacity": "1",
            "color": "#111318", "font_family": "Inter, system-ui, sans-serif",
            "font_size": "14px", "font_weight": "400", "font_style": "normal",
            "line_height": "1.5", "text_align": "start", "background_color": "transparent",
            "border_style": "none", "border_width": "0px", "border_radius": "0px",
            "visibility": "visible", "cursor": "auto", "z_index": "0",
            "flex_grow": "0", "flex_shrink": "1", "box_sizing": "content_box"}
STATES = {"hover", "focus", "focus_visible", "active", "disabled", "checked",
          "selected", "root", "first_child", "last_child"}

def four_sides(v: str) -> Optional[List[str]]:
    p = split_top(str(v), " ")
    if not 1 <= len(p) <= 4: return None
    if len(p) == 1: p = [p[0]] * 4
    elif len(p) == 2: p = [p[0], p[1], p[0], p[1]]
    elif len(p) == 3: p = [p[0], p[1], p[2], p[1]]
    return p

def expand_shorthand(prop: str, value: Any) -> Optional[Dict[str, str]]:
    v = str(value).strip()
    if prop in ("margin", "padding", "inset"):
        sides = four_sides(v)
        if sides is None: return None
        names = ("top", "right", "bottom", "left")
        if prop == "inset": return {names[i]: sides[i] for i in range(4)}
        return {prop + "_" + names[i]: sides[i] for i in range(4)}
    if prop == "border_radius":
        sides = four_sides(v)
        if sides is None: return None
        corners = ("top_left", "top_right", "bottom_right", "bottom_left")
        return {"border_" + corners[i] + "_radius": sides[i] for i in range(4)}
    if prop == "border":
        out = {}
        for p in split_top(v, " "):
            if p in BORDER_STYLES: out["border_style"] = p
            elif parse_color(p) is not None: out["border_color"] = p
            elif is_length(p, percent=False): out["border_width"] = norm_length(p)
            else: return None
        return out or None
    if prop == "font":
        toks = split_top(v, " "); out = {}; i = 0
        pre = {"italic", "oblique", "normal", "bold", "bolder", "lighter",
               "100", "200", "300", "400", "500", "600", "700", "800", "900"}
        while i < len(toks) and toks[i] in pre:
            t = toks[i]
            if t in ("italic", "oblique"): out["font_style"] = t
            elif t != "normal": out["font_weight"] = t
            i += 1
        if i >= len(toks): return None
        size = toks[i]
        if "/" in size:
            sz, lh = size.split("/", 1)
            out["font_size"], out["line_height"] = sz, lh
        else: out["font_size"] = size
        i += 1
        if i >= len(toks): return None
        out["font_family"] = " ".join(toks[i:])
        return out
    if prop == "background":
        if parse_color(v) is not None: return {"background_color": v}
        return {"background_image": v}
    if prop == "flex":
        p = split_top(v, " ")
        if not 1 <= len(p) <= 3: return None
        out = {"flex_grow": p[0]}
        if len(p) >= 2: out["flex_shrink"] = p[1]
        if len(p) == 3: out["flex_basis"] = p[2]
        return out
    if prop == "flex_flow":
        out = {}
        for t in split_top(v, " "):
            if t in ("row", "row_reverse", "column", "column_reverse"): out["flex_direction"] = t
            elif t in ("nowrap", "wrap", "wrap_reverse"): out["flex_wrap"] = t
            else: return None
        return out or None
    if prop == "gap":
        p = split_top(v, " ")
        if not 1 <= len(p) <= 2: return None
        return {"row_gap": p[0], "column_gap": p[1] if len(p) == 2 else p[0]}
    if prop == "transition":
        props, durs, tims, dels = [], [], [], []
        for part in split_top(v):
            times, others = [], []
            for t in split_top(part, " "):
                (times if TIME_RE.fullmatch(t) else others).append(t)
            props.append(others[0] if others else "all")
            durs.append(times[0] if times else "0s")
            dels.append(times[1] if len(times) > 1 else "0s")
            tims.append(" ".join(others[1:]) if len(others) > 1 else "ease")
        return {"transition_property": ", ".join(props),
                "transition_duration": ", ".join(durs),
                "transition_timing_function": ", ".join(tims),
                "transition_delay": ", ".join(dels)}
    return None

def validate_value(prop: str, value: Any) -> Tuple[Optional[str], Optional[str]]:
    spec = PROPERTY_SPECS.get(prop)
    if spec is None: return None, "unknown property '%s'" % prop
    v = str(value).strip()
    if spec.startswith("enum:"):
        allowed = spec[5:].split("|")
        if v in allowed: return v, None
        return None, "property '%s' expects one of {%s}, got '%s'" % (prop, ", ".join(allowed), v)
    if spec == "color":
        if v == "currentcolor" or parse_color(v) is not None: return v, None
        return None, "property '%s' expects a color, got '%s'" % (prop, v)
    if spec in ("length", "length_auto", "length_nopct"):
        if is_length(v, percent=(spec != "length_nopct"), auto=(spec == "length_auto")):
            return norm_length(v), None
        return None, "property '%s' expects a length, got '%s'" % (prop, v)
    if spec == "number":
        if not is_number(v): return None, "property '%s' expects a number, got '%s'" % (prop, v)
        if prop == "opacity" and not 0.0 <= float(v) <= 1.0:
            return None, "opacity must be within 0..1, got '%s'" % v
        return v, None
    if spec == "integer":
        try: return str(int(v)), None
        except ValueError: return None, "property '%s' expects an integer, got '%s'" % (prop, v)
    if spec == "time":
        if TIME_RE.fullmatch(v): return v, None
        return None, "property '%s' expects a time (s/ms), got '%s'" % (prop, v)
    if spec == "shadow":
        n = norm_shadow(v)
        if n: return n, None
        return None, "property '%s' expects '<x> <y> <blur> [spread] [color] [inset]'" % prop
    return v, None

def expand_decls(raw: Dict[str, Any], where: str, diag: Diag) -> Dict[str, str]:
    out: Dict[str, str] = {}
    for prop, value in (raw or {}).items():
        prop = str(prop).strip().lower().replace("-", "_")
        if prop in SHORTHANDS:
            exp = expand_shorthand(prop, value)
            if exp is None:
                diag.error("E311", "%s: bad shorthand '%s: %s'" % (where, prop, value)); continue
            out.update(exp)
        else: out[prop] = str(value)
    for kind in ("width", "style", "color"):
        base = "border_" + kind
        if base in out:
            for side in ("top", "right", "bottom", "left"):
                out.setdefault("border_%s_%s" % (side, kind), out[base])
    return out


# ---------------------------------------------------------------------------
# 4. Tokens and themes
# ---------------------------------------------------------------------------

TOKEN_REF = re.compile(r"\{([a-zA-Z0-9_.\-]+)\}")

def flatten_tokens(tokens: Dict[str, Any], prefix: str = "") -> Dict[str, Any]:
    flat: Dict[str, Any] = {}
    for k, v in (tokens or {}).items():
        key = prefix + str(k)
        if isinstance(v, dict) and not {"offset_x", "offset_y"} <= set(v):
            flat.update(flatten_tokens(v, key + "."))
        elif isinstance(v, dict):
            flat[key] = "%s %s %s %s %s" % (v.get("offset_x", "0px"), v.get("offset_y", "0px"),
                                            v.get("blur", "0px"), v.get("spread", "0px"),
                                            v.get("color", "currentcolor"))
        else: flat[key] = v
    return flat

def resolve_tokens(flat: Dict[str, Any], diag: Diag) -> Dict[str, str]:
    resolved: Dict[str, str] = {}
    def one(key: str, stack: Tuple[str, ...]) -> str:
        if key in resolved: return resolved[key]
        if key in stack:
            diag.error("E312", "token reference cycle: %s" % " -> ".join(stack + (key,))); return ""
        if key not in flat:
            diag.error("E310", "unknown token reference '{%s}'" % key); return ""
        val = TOKEN_REF.sub(lambda m: one(m.group(1), stack + (key,)), str(flat[key]))
        resolved[key] = val
        return val
    for k in flat: one(k, ())
    return resolved

def theme_chain(themes: Dict[str, Any], name: str, diag: Diag) -> List[str]:
    chain, seen, cur = [], set(), name
    while cur:
        if cur in seen: diag.error("E313", "theme extends cycle at '%s'" % cur); break
        if cur not in themes: diag.error("E314", "unknown theme '%s'" % cur); break
        seen.add(cur); chain.append(cur)
        cur = (themes[cur] or {}).get("extends")
    return list(reversed(chain))

def merge_theme(doc: Dict[str, Any], name: str, diag: Diag) -> Dict[str, Any]:
    themes = doc.get("themes") or {}
    tokens: Dict[str, Any] = dict(doc.get("tokens") or {})
    styles: List[Any] = list(doc.get("styles") or [])
    adaptive: Dict[str, Any] = {}
    for t in theme_chain(themes, name, diag):
        spec = themes[t] or {}
        for group, vals in (spec.get("tokens") or {}).items():
            if isinstance(vals, dict) and isinstance(tokens.get(group), dict):
                tokens[group] = dict(tokens[group], **vals)
            else: tokens[group] = vals
        styles.extend(spec.get("styles") or [])
        adaptive.update(spec.get("adaptive") or {})
    return {"name": name, "tokens": tokens, "styles": styles, "adaptive": adaptive}


# ---------------------------------------------------------------------------
# 5. Selectors and cascade
# ---------------------------------------------------------------------------

COMPOUND_RE = re.compile(r"^([a-zA-Z_][a-zA-Z0-9_-]*)?((?:[.#:][a-zA-Z0-9_-]+)*)$")

def parse_selector(text: str):
    compounds = []
    for part in str(text).split():
        m = COMPOUND_RE.fullmatch(part)
        if not m: return None
        ids, classes, states = [], [], []
        for mark, nm in re.findall(r"([.#:])([a-zA-Z0-9_-]+)", m.group(2) or ""):
            (ids if mark == "#" else classes if mark == "." else states).append(nm)
        compounds.append((m.group(1), ids, classes, states))
    if not compounds: return None
    spec = sum(len(c[1]) * 100 + (len(c[2]) + len(c[3])) * 10 + (1 if c[0] else 0)
               for c in compounds)
    return compounds, spec

def compound_matches(node: "Node", comp, states) -> bool:
    elem, ids, classes, sts = comp
    if elem and elem != node.type: return False
    if any(i != node.id for i in ids): return False
    if not set(classes) <= set(node.classes): return False
    return set(sts) <= states

def selector_matches(compounds, chain: List["Node"], states) -> bool:
    if not compound_matches(chain[-1], compounds[-1], states): return False
    idx = len(chain) - 2
    for comp in reversed(compounds[:-1]):
        while idx >= 0 and not compound_matches(chain[idx], comp, states): idx -= 1
        if idx < 0: return False
        idx -= 1
    return True


# ---------------------------------------------------------------------------
# 6. Component model
# ---------------------------------------------------------------------------

KINDS = ["full_desktop", "kiosk", "touch_grid", "embedded", "signage",
         "industrial_hmi", "greeter", "dashboard", "eink", "widget", "ai_desktop"]
CONTAINERS = {"window", "panel", "grid", "flex", "scroll", "stack", "group"}
LEAVES = {"button", "icon", "label", "image", "textbox", "slider", "toggle",
          "select", "progress", "separator", "canvas", "chart", "clock",
          "tooltip", "webview", "app_launcher", "tray", "workspace_switcher",
          "notification_center", "taskbar_buttons"}
SPECIAL_CHILDREN = {"taskbar": LEAVES | {"menu"}, "list": {"list_item"},
                    "menu": {"menu_item", "separator"}, "list_item": CONTAINERS | LEAVES,
                    "menu_item": set()}
REQUIRED_PROPS = {"image": {"src"}, "webview": {"url"}, "chart": {"source"}}
CAPABILITIES = {
    "button": ["click", "hover", "focus", "key"], "toggle": ["change", "focus"],
    "slider": ["input", "change", "focus"], "textbox": ["input", "change", "focus", "key"],
    "select": ["change", "focus"], "canvas": ["paint", "pointer", "hit_test"],
    "chart": ["render", "series_update"], "webview": ["navigate", "message"],
    "window": ["move", "resize", "close", "focus", "minimize", "maximize"],
    "taskbar": ["item_click", "overflow"], "clock": ["tick"],
    "list": ["select", "scroll"], "list_item": ["click", "select"],
}
ICON_NAMES = ["check", "close", "menu", "settings", "folder", "language", "terminal",
              "calculate", "screenshot", "apps", "delete", "edit", "calendar_today",
              "music_note", "movie", "photo", "store", "help", "network_wifi",
              "volume_up", "battery_full", "notifications", "bluetooth", "nightlight",
              "lock", "logout", "sleep", "restart", "power", "search", "home",
              "arrow_back", "arrow_forward", "add", "remove", "star", "info", "warning"]

@dataclass
class Node:
    type: str
    id: str
    classes: List[str] = field(default_factory=list)
    style: Dict[str, Any] = field(default_factory=dict)
    props: Dict[str, Any] = field(default_factory=dict)
    children: List["Node"] = field(default_factory=list)
    parent: Optional["Node"] = None

def build_tree(doc: Dict[str, Any], diag: Diag) -> Node:
    root = Node(doc.get("kind", "full_desktop"), "root")
    seen = {"root"}
    known = set(KINDS) | CONTAINERS | LEAVES | set(SPECIAL_CHILDREN) | {"list", "menu", "list_item", "menu_item", "taskbar"}
    def walk(spec: Any, parent: Node, path: str):
        if not isinstance(spec, dict):
            diag.error("E400", "%s: component must be a mapping" % path); return
        t = str(spec.get("type", ""))
        if t not in known:
            diag.error("E401", "%s: unknown component type '%s'" % (path, t)); return
        nid = str(spec.get("id") or "%s_%d" % (t, len(seen)))
        if nid in seen:
            diag.error("E404", "%s: duplicate component id '%s'" % (path, nid)); return
        seen.add(nid)
        node = Node(t, nid, list(spec.get("classes") or []),
                    dict(spec.get("style") or {}), dict(spec.get("props") or {}), parent=parent)
        for req in REQUIRED_PROPS.get(t, set()):
            if req not in node.props:
                diag.error("E403", "%s: component '%s' requires prop '%s'" % (path, t, req))
        allowed = SPECIAL_CHILDREN.get(t, CONTAINERS | LEAVES | {"list", "menu", "taskbar", "list_item", "menu_item"}
                                       if (t in CONTAINERS or t in KINDS) else set())
        for i, ch in enumerate(spec.get("children") or []):
            ct = (ch or {}).get("type", "")
            if t in LEAVES and t not in SPECIAL_CHILDREN:
                diag.error("E402", "%s: leaf '%s' cannot have children" % (path, t)); break
            if allowed and ct and ct not in allowed:
                diag.error("E402", "%s: '%s' not allowed child of '%s'" % (path, ct, t))
            walk(ch, node, path + "/" + ct)
        parent.children.append(node)
    for i, spec in enumerate(doc.get("components") or []):
        walk(spec, root, "components[%d]" % i)
    tb = (doc.get("shell") or {}).get("taskbar")
    if tb:
        node = Node("taskbar", "taskbar", [], dict(tb.get("style") or {}),
                    {k: v for k, v in tb.items() if k in ("position", "height", "auto_hide")},
                    parent=root)
        root.children.append(node)
        for i, item in enumerate(tb.get("items") or []):
            it = str((item or {}).get("type", "button"))
            if it not in SPECIAL_CHILDREN["taskbar"]:
                diag.error("E402", "shell.taskbar.items[%d]: '%s' not allowed" % (i, it)); continue
            node.children.append(Node(it, "taskbar_item_%d" % i, [],
                                      dict((item or {}).get("style") or {}),
                                      dict((item or {}).get("props") or {}), parent=node))
    return root

def dfs(node: Node):
    yield node
    for ch in node.children: yield from dfs(ch)

def chain_of(node: Node) -> List[Node]:
    out, cur = [], node
    while cur is not None: out.append(cur); cur = cur.parent
    return list(reversed(out))

def structural_states(node: Node) -> set:
    s = set()
    if node.parent is None: s.add("root")
    else:
        sibs = node.parent.children
        if sibs and sibs[0] is node: s.add("first_child")
        if sibs and sibs[-1] is node: s.add("last_child")
    return s


# ---------------------------------------------------------------------------
# 7. Style engine
# ---------------------------------------------------------------------------

class StyleEngine:
    def __init__(self, doc: Dict[str, Any], theme_name: str, diag: Diag):
        self.diag = diag
        self.root = build_tree(doc, diag)
        self.theme = merge_theme(doc, theme_name, diag)
        self.tokens = resolve_tokens(flatten_tokens(self.theme["tokens"]), diag)
        self.rules = []
        for order, rule in enumerate(self.theme["styles"] or []):
            sel = str((rule or {}).get("selector", ""))
            parsed = parse_selector(sel)
            if parsed is None:
                diag.error("E320", "styles[%d]: cannot parse selector '%s'" % (order, sel)); continue
            for st in sum((c[3] for c in parsed[0]), []):
                if st not in STATES:
                    diag.error("E321", "styles[%d]: unknown state ':%s'" % (order, st))
            decls = expand_decls((rule or {}).get("style") or {}, "styles[%d]" % order, diag)
            self.rules.append((parsed[0], parsed[1], order, decls))
        self.adaptive = self.theme["adaptive"] or {}

    def substitute(self, decls: Dict[str, str]) -> Dict[str, str]:
        return {k: TOKEN_REF.sub(lambda m: self.tokens.get(m.group(1), m.group(0)), v)
                for k, v in decls.items()}

    def compute(self, state: str = "base") -> Dict[str, Dict[str, str]]:
        result: Dict[str, Dict[str, str]] = {}
        scale = float(self.adaptive.get("font_scale", 1.0) or 1.0)
        reduced = bool(self.adaptive.get("reduced_motion", False))
        high = str(self.adaptive.get("contrast", "normal")) == "high"
        for node in dfs(self.root):
            states = structural_states(node) | ({state} if state != "base" else set())
            applicable = [(spec, order, d) for comps, spec, order, d in self.rules
                          if selector_matches(comps, chain_of(node), states)]
            applicable.sort(key=lambda r: (r[0], r[1]))
            decl: Dict[str, str] = {}
            for _, _, d in applicable: decl.update(d)
            decl.update(expand_decls(node.style, "component '%s'" % node.id, self.diag))
            decl = self.substitute(decl)
            norm: Dict[str, str] = {}
            for prop, val in decl.items():
                nv, err = validate_value(prop, val)
                if err: self.diag.error("E315", "component '%s': %s" % (node.id, err))
                else: norm[prop] = nv
            computed = dict(DEFAULTS)
            if node.parent is not None:
                pc = result.get(node.parent.id, {})
                for p in INHERITABLE:
                    if p in pc: computed[p] = pc[p]
            computed.update(norm)
            if scale != 1.0 and "font_size" in computed:
                m = LENGTH_RE.fullmatch(computed["font_size"])
                if m and m.group(1) in ("px", None):
                    computed["font_size"] = "%.2fpx" % (float(computed["font_size"].rstrip("px")) * scale)
            if reduced:
                for p in list(computed):
                    if p.startswith("transition") or p.startswith("animation"): computed.pop(p)
            if high:
                fg = parse_color(computed.get("color", ""))
                bg = parse_color(computed.get("background_color", ""))
                if fg and bg and bg[3] > 0 and contrast_ratio(fg, bg) < 7.0:
                    black, white = (0, 0, 0, 1), (1, 1, 1, 1)
                    computed["color"] = "#000000" if contrast_ratio(black, bg) >= contrast_ratio(white, bg) else "#ffffff"
            result[node.id] = computed
        return result


# ---------------------------------------------------------------------------
# 8. Secrets, scripts, assets, imports
# ---------------------------------------------------------------------------

SECRET_KEY_RE = re.compile(r"(password|passwd|secret|token|api_key|access_key|private_key)", re.I)
REF_RE = re.compile(r"^(vault://|sealed:|env:)")

def validate_secrets(node: Any, path: str, diag: Diag, under_auth: bool = False):
    if isinstance(node, dict):
        for k, v in node.items():
            kp = path + "." + str(k)
            is_secret = under_auth or str(k) == "auth" or bool(SECRET_KEY_RE.search(str(k)))
            if is_secret and isinstance(v, (str, int, float)) and not REF_RE.match(str(v)):
                diag.error("E601", "%s: literal secret forbidden; use vault://, sealed: or env:" % kp)
            validate_secrets(v, kp, diag, is_secret)
    elif isinstance(node, list):
        for i, v in enumerate(node):
            validate_secrets(v, "%s[%d]" % (path, i), diag, under_auth)

def validate_scripts(doc: Dict[str, Any], diag: Diag) -> List[Dict[str, Any]]:
    out = []
    for i, s in enumerate(doc.get("scripts") or []):
        src = s if isinstance(s, str) else (s or {}).get("source", "")
        mode = None if isinstance(s, str) else (s or {}).get("mode")
        sandbox = None if isinstance(s, str) else (s or {}).get("sandbox")
        fuel = None if isinstance(s, str) else (s or {}).get("fuel")
        ext = Path(str(src)).suffix.lower()
        if ext not in (".cx", ".ps", ".py", ".lowl"):
            diag.error("E350", "scripts[%d]: unsupported form '%s'" % (i, src)); continue
        if ext == ".ps":
            if mode not in (None, "vm"):
                diag.error("E351", "scripts[%d]: .ps scripts are VM-only" % i)
            mode = "vm"
        elif ext == ".cx":
            if mode not in (None, "aot", "vm", "hybrid"):
                diag.error("E352", "scripts[%d]: .cx mode must be aot|vm|hybrid" % i)
            mode = mode or "aot"
        elif ext == ".py": mode = "python"
        elif ext == ".lowl": mode = "lowl"
        if src and not Path(src).is_file():
            diag.warn("W451", "scripts[%d]: source '%s' not present yet" % (i, src))
        out.append({"source": str(src), "mode": mode, "sandbox": sandbox, "fuel": fuel, "ext": ext})
    return out

def parse_imports(doc: Dict[str, Any], base: Path, diag: Diag) -> List[Dict[str, Any]]:
    contracts = []
    for s in doc.get("scripts") or []:
        src = s if isinstance(s, str) else (s or {}).get("source", "")
        p = base / str(src)
        if not p.is_file() or p.suffix not in (".cx", ".ps"): continue
        text = p.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r'from\s+"lib:([^"]+)"\s+import\s+(\w+)\s*:', text):
            module, name = m.group(1), m.group(2)
            methods = []
            tail = text[m.end():]
            for line in tail.splitlines():
                dm = re.match(r"\s+def\s+(\w+)\(([^)]*)\)\s*->\s*(\w+)", line)
                if dm:
                    methods.append({"name": dm.group(1), "params": dm.group(2).strip(),
                                    "returns": dm.group(3)})
                elif line.strip() and not line.startswith((" ", "\t")): break
            contracts.append({"module": module, "name": name, "methods": methods, "source": str(src)})
    return contracts

def fetch_assets(doc: Dict[str, Any], base: Path, cache: Path, download: bool,
                 offline: bool, diag: Diag) -> Dict[str, Any]:
    lock = {"assets": []}
    for i, a in enumerate(doc.get("assets") or []):
        url, pin, target = a.get("url"), a.get("sha256"), a.get("target", "assets/asset_%d" % i)
        path = a.get("path")
        if path:
            p = base / path
            if not p.is_file():
                diag.error("E601", "assets[%d]: path missing '%s'" % (i, path)); continue
            lock["assets"].append({"target": target, "sha256": sha256_file(p), "origin": str(p)})
            continue
        if not url:
            diag.error("E602", "assets[%d]: needs url or path" % i); continue
        dest = cache / sha256_text(url)
        if not dest.is_file():
            if offline:
                diag.error("E603", "assets[%d]: offline and not cached '%s'" % (i, url)); continue
            if not download:
                raise Fail(EXIT_MISSING_DEP, "E920: acquisition of %s requires --download" % url)
            dest.parent.mkdir(parents=True, exist_ok=True)
            print("  GET %s" % url)
            if not DRY:
                with urllib.request.urlopen(url, timeout=60) as r, open(dest, "wb") as f:
                    shutil.copyfileobj(r, f)
        got = sha256_file(dest) if dest.is_file() else "dry"
        if pin and got != pin:
            diag.error("E604", "assets[%d]: sha256 mismatch for %s" % (i, url)); continue
        lock["assets"].append({"target": target, "sha256": got, "origin": url, "cache": str(dest)})
    return lock


# ---------------------------------------------------------------------------
# 9. Runtime discovery — cppux OR ui — and plugins
# ---------------------------------------------------------------------------

@dataclass
class LibProbe:
    name: str
    header: Optional[Path] = None
    include_dir: Optional[Path] = None
    library: Optional[Path] = None
    root: Optional[Path] = None

DEFAULT_ROOTS = ["cppux", "ui", "../cppux-native", "../ui-native", "../cppux", "../ui",
                 "/usr/local", "/usr"]
HEADER_NAMES = {"cppux": ["cppux.h", "cppux/cppux.h"], "ui": ["ui.h", "ui/ui.h"]}
LIB_EXTS = [".so", ".a", ".dll", ".dylib", ".lib"]

def probe_one(name: str, roots: List[str]) -> LibProbe:
    p = LibProbe(name)
    for r in roots:
        root = Path(r)
        if not root.exists(): continue
        for hn in HEADER_NAMES[name]:
            for cand in (root / "include" / hn, root / hn):
                if cand.is_file():
                    p.header, p.include_dir, p.root = cand, cand.parent, root; break
            if p.header: break
        for libdir in (root / "lib", root / "build", root / "build/Release", root):
            if not libdir.is_dir(): continue
            for ext in LIB_EXTS:
                for cand in (libdir / ("lib" + name + ext), libdir / (name + ext)):
                    if cand.is_file(): p.library = cand; break
                if p.library: break
            if p.library: break
        if p.header or p.library:
            p.root = p.root or root
            return p
    return p

def resolve_library(pref: str, extra_roots: List[str]) -> Tuple[Optional[LibProbe], List[LibProbe]]:
    roots = list(extra_roots) + DEFAULT_ROOTS
    order = ["cppux", "ui"] if pref == "auto" else [pref]
    probes = [probe_one(n, roots) for n in order]
    for p in probes:
        if p.header or p.library: return p, probes
    return None, probes

def scan_plugins(dirs: List[str]) -> List[Dict[str, Any]]:
    found = []
    for d in dirs:
        p = Path(d)
        if not p.is_dir(): continue
        for so in sorted(p.glob("*")):
            if so.suffix not in (".so", ".dll", ".dylib"): continue
            manifest = so.with_suffix(".describe.json")
            entry = {"path": str(so), "manifest": None, "sha256": sha256_file(so)}
            if manifest.is_file():
                try: entry["manifest"] = json.loads(manifest.read_text())
                except (ValueError, OSError): entry["manifest"] = {"error": "unreadable"}
            found.append(entry)
    return found


# ---------------------------------------------------------------------------
# 10. Definition loading
# ---------------------------------------------------------------------------

def load_definition(path: str, diag: Diag) -> Optional[Dict[str, Any]]:
    try:
        doc = yaml.safe_load(Path(path).read_text(encoding="utf-8"))
    except (OSError, yaml.YAMLError) as e:
        diag.error("E001", "cannot read definition: %s" % e); return None
    if not isinstance(doc, dict):
        diag.error("E002", "definition must be a YAML mapping"); return None
    if doc.get("apiVersion") != SCHEMA:
        diag.error("E003", "apiVersion must be '%s' (run migrate)" % SCHEMA)
    if doc.get("kind") not in KINDS:
        diag.error("E004", "kind must be one of: %s" % ", ".join(KINDS))
    name = ((doc.get("metadata") or {}).get("name")) or ""
    if not re.fullmatch(r"[a-z][a-z0-9_-]{0,63}", str(name)):
        diag.error("E010", "metadata.name must be lowercase [a-z0-9_-], 1..64 chars")
    target = doc.get("target") or {}
    for key, allowed in (("platform", {"linux", "windows", "macos"}),
                         ("render", {"drm", "wayland", "headless", "auto"}),
                         ("role", {"shell", "application"})):
        if key in target and target[key] not in allowed:
            diag.error("E201", "target.%s must be one of: %s" % (key, ", ".join(sorted(allowed))))
    lib_pref = ((doc.get("runtime") or {}).get("library") or "auto")
    if lib_pref not in ("auto", "cppux", "ui"):
        diag.error("E202", "runtime.library must be auto|cppux|ui")
    fmts = [str(f).lower() for f in ((doc.get("image") or {}).get("formats") or [])]
    if "usb" in fmts:
        diag.error("E801", "usb output removed; use the separate gen_media writer")
    validate_secrets(doc, "definition", diag)
    validate_scripts(doc, diag)
    return doc

def pick_theme(doc: Dict[str, Any], cli_theme: Optional[str]) -> str:
    themes = doc.get("themes") or {}
    if cli_theme: return cli_theme
    t = (doc.get("target") or {}).get("theme")
    if t: return str(t)
    if "light" in themes: return "light"
    return next(iter(themes), "default")


# ---------------------------------------------------------------------------
# 11. C++ emission
# ---------------------------------------------------------------------------

def cxx_str(s: str) -> str:
    return '"' + str(s).replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'

def cxx_map(d: Dict[str, str]) -> str:
    if not d: return "{}"
    return "{" + ", ".join("{%s, %s}" % (cxx_str(k), cxx_str(v)) for k, v in sorted(d.items())) + "}"

def cxx_list(items: List[str]) -> str:
    return "{" + ", ".join(cxx_str(i) for i in items) + "}"

APP_CPP = """// generated by gen_desktop @VER@ — identical across OS and library name.
#if __has_include(<cppux.h>)
  #include <cppux.h>
  namespace ui = cppux;
#elif __has_include(<ui.h>)
  #include <ui.h>
#else
  #error "gen_desktop: neither <cppux.h> nor <ui.h> on the include path"
#endif
#include "ui_model.hpp"
namespace gen { Theme theme(); Node tree(); }
#ifdef GEN_SCRIPT_MODE_VM
namespace gen { void vm_boot(void* app); }
#endif
int main(int argc, char** argv) {
  auto app = ui::app::create(argc, argv);
  ui::app::apply_theme(*app, gen::theme());
  ui::app::build(*app, gen::tree());
#ifdef GEN_SCRIPT_MODE_VM
  gen::vm_boot(app.get());
#endif
  return ui::app::run(*app);
}
"""

UI_MODEL_HPP = """#pragma once
// gen_desktop plain model — no runtime dependency; the runtime adapter consumes it.
#include <string>
#include <vector>
#include <map>
namespace gen {
struct Rule  { std::string selector; std::map<std::string,std::string> decls; };
struct Theme { std::string name; std::map<std::string,std::string> tokens;
               std::vector<Rule> rules; };
struct Node  { std::string type, id; std::vector<std::string> classes;
               std::map<std::string,std::string> props, style;
               std::vector<Node> children; };
}
"""

CMAKE_TMPL = """cmake_minimum_required(VERSION 3.16)
project(@NAME@ CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(GEN_UI_LIB "auto" CACHE STRING "cppux | ui | auto")
set(GEN_UI_SDK "" CACHE PATH "SDK root containing include/ and lib/")
set(GEN_CPPUX_SOURCE "" CACHE PATH "cppux CMake source tree to build from source")
set(GEN_BUILD_CPPUX_PLUGIN @PLUGIN@ CACHE BOOL "build cppux_vm_plugin alongside cppux")
set(GEN_SCRIPT_MODE "@MODE@" CACHE STRING "aot | vm | hybrid")
if(NOT GEN_SCRIPT_MODE STREQUAL "aot")
  add_compile_definitions(GEN_SCRIPT_MODE_VM=1)
endif()
if(GEN_CPPUX_SOURCE)
  add_subdirectory(${GEN_CPPUX_SOURCE} ${CMAKE_BINARY_DIR}/cppux_build)
  set(UI_LIBRARY cppux)
  set(UI_INCLUDE_DIR ${GEN_CPPUX_SOURCE}/include)
elseif(GEN_UI_LIB STREQUAL "cppux")
  find_path(UI_INCLUDE_DIR NAMES cppux.h PATHS ${GEN_UI_SDK} PATH_SUFFIXES include REQUIRED)
  find_library(UI_LIBRARY NAMES cppux PATHS ${GEN_UI_SDK} PATH_SUFFIXES lib build REQUIRED)
elseif(GEN_UI_LIB STREQUAL "ui")
  find_path(UI_INCLUDE_DIR NAMES ui.h PATHS ${GEN_UI_SDK} PATH_SUFFIXES include REQUIRED)
  find_library(UI_LIBRARY NAMES ui PATHS ${GEN_UI_SDK} PATH_SUFFIXES lib build REQUIRED)
else()
  find_path(UI_INCLUDE_DIR NAMES cppux.h ui.h PATHS ${GEN_UI_SDK} PATH_SUFFIXES include REQUIRED)
  find_library(UI_LIBRARY NAMES cppux ui PATHS ${GEN_UI_SDK} PATH_SUFFIXES lib build REQUIRED)
endif()
set(GEN_SOURCES gen/app.cpp gen/ui_theme.cpp gen/ui_tree.cpp)
if(NOT GEN_SCRIPT_MODE STREQUAL "aot")
  list(APPEND GEN_SOURCES gen/vm_boot.cpp)
endif()
add_executable(@NAME@ ${GEN_SOURCES})
target_include_directories(@NAME@ PRIVATE ${UI_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/gen)
target_link_libraries(@NAME@ PRIVATE ${UI_LIBRARY})
if(GEN_CPPUX_SOURCE AND GEN_BUILD_CPPUX_PLUGIN AND TARGET cppux_vm_plugin)
  target_link_libraries(@NAME@ PRIVATE cppux_vm_plugin)
endif()
"""

def emit_node(node: Node, indent: int = 1) -> str:
    pad = "  " * indent
    kids = ",\n".join(emit_node(c, indent + 1) for c in node.children)
    return (pad + "N(%s, %s, %s, %s, %s, {\n%s\n%s})" %
            (cxx_str(node.type), cxx_str(node.id), cxx_list(node.classes),
             cxx_map({k: str(v) for k, v in node.props.items()}),
             cxx_map({k: str(v) for k, v in node.style.items()}), kids, pad))

def compile_bytecode(script: Path, dest: Path):
    gen = need_tool("gen-desktop")
    dest.parent.mkdir(parents=True, exist_ok=True)
    run([gen, "bytecode", str(script), "-o", str(dest)])

def emit_project(doc, engine: StyleEngine, out: Path, lib: Optional[LibProbe],
                 pref: str, mode: str, base: Path, lock: Dict, contracts: List,
                 cppux_source: Optional[str], build_plugin: bool,
                 diag: Diag) -> Dict[str, str]:
    gen = out / "gen"; gen.mkdir(parents=True, exist_ok=True)
    (out / "resources").mkdir(exist_ok=True)
    meta = doc.get("metadata") or {}
    name = str(meta.get("name", "desktop"))
    files: Dict[str, str] = {}

    def write(rel: str, text: str):
        p = out / rel; p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
        files[rel] = sha256_text(text)

    write("gen/app.cpp", APP_CPP.replace("@VER@", VERSION))
    write("gen/ui_model.hpp", UI_MODEL_HPP)

    theme_lines = ["// generated by gen_desktop %s" % VERSION, '#include "ui_model.hpp"',
                   "namespace gen {", "Theme theme() {", "  Theme t;",
                   "  t.name = %s;" % cxx_str(engine.theme["name"]),
                   "  t.tokens = %s;" % cxx_map(engine.tokens)]
    for comps, spec, order, decls in engine.rules:
        sel = " ".join((c[0] or "") + "".join("#" + i for i in c[1]) +
                       "".join("." + x for x in c[2]) + "".join(":" + s for s in c[3])
                       for c in comps)
        theme_lines.append("  t.rules.push_back({%s, %s});" % (cxx_str(sel), cxx_map(decls)))
    theme_lines += ["  return t;", "}", "}"]
    write("gen/ui_theme.cpp", "\n".join(theme_lines) + "\n")

    tree_lines = ["// generated by gen_desktop %s" % VERSION, '#include "ui_model.hpp"',
                  "namespace gen {",
                  "static Node N(std::string t, std::string id, std::vector<std::string> c,",
                  "              std::map<std::string,std::string> p,",
                  "              std::map<std::string,std::string> s, std::vector<Node> ch) {",
                  "  return {t, id, c, p, s, ch};", "}",
                  "Node tree() {", "  return", emit_node(engine.root, 1) + ";", "}", "}"]
    write("gen/ui_tree.cpp", "\n".join(tree_lines) + "\n")

    scripts = []
    vm_arrays = []
    for i, s in enumerate(validate_scripts(doc, diag)):
        sp = base / s["source"]
        if not sp.is_file():
            diag.error("E452", "scripts[%d]: source '%s' missing at build time" % (i, s["source"]))
            continue
        dest = out / "resources" / "scripts" / sp.name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(sp, dest)
        rec = {"source": s["source"], "mode": s["mode"], "sandbox": s["sandbox"],
               "fuel": s["fuel"], "sha256": sha256_file(sp),
               "bundled": str(dest.relative_to(out))}
        effective = s["mode"]
        if mode == "aot" and s["ext"] == ".ps": effective = "vm"
        if mode == "vm" and s["ext"] in (".cx", ".ps"): effective = "vm"
        if mode == "hybrid" and s["ext"] == ".ps": effective = "vm"
        if effective == "vm" and s["ext"] in (".cx", ".ps"):
            cxb = gen / "vm" / (sp.stem + ".cxb")
            compile_bytecode(sp, cxb)
            if cxb.is_file():
                data = cxb.read_bytes()
                arr = "static const unsigned char bc_%s[] = {%s};" % (
                    sp.stem, ",".join(str(b) for b in data))
                vm_arrays.append((sp.stem, arr, len(data), s["fuel"] or 300000,
                                  s["sandbox"] or "strict"))
                rec["bytecode"] = str(cxb.relative_to(out))
        scripts.append(rec)

    if mode in ("vm", "hybrid"):
        vm_lines = ["// generated by gen_desktop %s — embedded bytecode" % VERSION,
                    "#include <cstddef>", "namespace gen {"]
        for stem, arr, size, fuel, sandbox in vm_arrays:
            vm_lines.append(arr)
        vm_lines += ["void vm_boot(void* app) {",
                     "  // Runtime adapter contract: ui::vm::load_bytecode(app, data, size, fuel, sandbox)",
                     "  (void)app;"]
        for stem, arr, size, fuel, sandbox in vm_arrays:
            vm_lines.append("  // load %s: %d bytes, fuel=%s, sandbox=%s" % (stem, size, fuel, sandbox))
        vm_lines += ["}", "}"]
        write("gen/vm_boot.cpp", "\n".join(vm_lines) + "\n")

    write("CMakeLists.txt", CMAKE_TMPL.replace("@NAME@", name)
          .replace("@MODE@", mode).replace("@PLUGIN@", "ON" if build_plugin else "OFF"))
    sdk_flag = (" -DGEN_UI_SDK=" + str(lib.root)) if lib and lib.root else ""
    src_flag = (" -DGEN_CPPUX_SOURCE=" + cppux_source) if cppux_source else ""
    write("build.sh", "#!/bin/sh\ncmake -S . -B build -DGEN_UI_LIB=%s%s%s -DGEN_SCRIPT_MODE=%s && cmake --build build\n"
          % (pref, sdk_flag, src_flag, mode))
    write("build.bat", "@echo off\r\ncmake -S . -B build -DGEN_UI_LIB=%s -DGEN_SCRIPT_MODE=%s && cmake --build build\r\n"
          % (pref, mode))

    icons = []
    icon_dir = base / ((doc.get("paths") or {}).get("icons") or "icons")
    wanted = set((doc.get("icons") or {}).get("names") or [])
    for n in dfs(engine.root):
        if "icon" in n.props: wanted.add(str(n.props["icon"]))
    for iname in sorted(wanted):
        src = icon_dir / (iname + ".svg")
        if src.is_file():
            dest = out / "resources" / "icons" / src.name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, dest)
            icons.append({"name": iname, "sha256": sha256_file(src)})
        else:
            diag.warn("W610", "icon '%s' not found in %s (not fabricated)" % (iname, icon_dir))

    deploy = doc.get("deploy") or {}
    if deploy.get("systemd", True):
        write("deploy/%s.service" % name,
              "[Unit]\nDescription=%s desktop\nAfter=graphical.target\n\n[Service]\n"
              "ExecStart=/opt/lowl/bin/%s\nRestart=on-failure\n\n[Install]\nWantedBy=graphical.target\n" % (name, name))
    if deploy.get("desktop_entry", True):
        write("deploy/%s.desktop" % name,
              "[Desktop Entry]\nType=Application\nName=%s\nExec=/opt/lowl/bin/%s\nTerminal=false\n" % (name, name))
    write("deploy/launch.sh", "#!/bin/sh\nexec /opt/lowl/bin/%s \"$@\"\n" % name)

    describe = {"abi": 1, "name": name, "version": str(meta.get("version", "0.0.0")),
                "kind": doc.get("kind"), "generator": "gen_desktop.py " + VERSION,
                "library": {"preference": pref, "resolved": lib.name if lib else None,
                            "header": str(lib.header) if lib and lib.header else None},
                "script_mode": mode, "theme": engine.theme["name"],
                "themes": sorted((doc.get("themes") or {}).keys()),
                "tokens": len(engine.tokens), "style_rules": len(engine.rules),
                "components": [{"id": n.id, "type": n.type,
                                "capabilities": CAPABILITIES.get(n.type, [])}
                               for n in dfs(engine.root)],
                "scripts": scripts, "imports": contracts, "icons": icons,
                "assets": lock.get("assets", [])}
    write("describe.json", json.dumps(describe, indent=2) + "\n")
    write("styles.resolved.json", json.dumps(
        {"theme": engine.theme["name"], "state": "base", "nodes": engine.compute("base")},
        indent=2) + "\n")
    write("cppux.lock.json", json.dumps(lock, indent=2) + "\n")
    write("manifest.json", json.dumps({"schema": SCHEMA, "files": files}, indent=2) + "\n")
    return files


# ---------------------------------------------------------------------------
# 12. SVG preview (honest headless approximation)
# ---------------------------------------------------------------------------

def render_svg(engine: StyleEngine, computed: Dict[str, Dict[str, str]],
               width: int = 1280, height: int = 800) -> str:
    parts = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d">' % (width, height),
             '<rect width="100%" height="100%" fill="#0a0a0f"/>']
    def px(v: str, default: float = 0.0) -> float:
        m = LENGTH_RE.fullmatch(str(v))
        return float(re.sub(r"[a-z%]+$", "", str(v))) if m else default
    def walk(node: Node, x: float, y: float, w: float) -> float:
        st = computed.get(node.id, {})
        pad = px(st.get("padding_top", "0"))
        bg = st.get("background_color", "transparent")
        fill = css_color(bg) if parse_color(bg) and parse_color(bg)[3] > 0 else "none"
        rx = px(st.get("border_top_left_radius", st.get("border_radius", "0")))
        h = max(px(st.get("height", "0")), 24.0 + pad * 2)
        child_y = y + pad
        for ch in node.children:
            child_y = walk(ch, x + pad, child_y, w - pad * 2) + px(st.get("row_gap", "4"))
        h = max(h, child_y - y + pad)
        parts.append('<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" rx="%.1f" fill="%s" stroke="#333"/>'
                     % (x, y, w, h, rx, fill))
        text = str(node.props.get("text", "")) or (node.id if node.type in ("label", "button") else "")
        if text:
            parts.append('<text x="%.1f" y="%.1f" fill="%s" font-size="%s" font-family="sans-serif">%s</text>'
                         % (x + pad + 4, y + pad + 16, css_color(st.get("color", "#111318")),
                            st.get("font_size", "14px"), text.replace("&", "&amp;").replace("<", "&lt;")))
        return y + h
    walk(engine.root, 0, 0, width)
    parts.append("</svg>")
    return "\n".join(parts)


# ---------------------------------------------------------------------------
# 13. Scaffolding, icons, packaging
# ---------------------------------------------------------------------------

def scaffold_component(name: str, kind: str, out: Path, contract: Optional[Dict] = None):
    out.mkdir(parents=True, exist_ok=True)
    methods = (contract or {}).get("methods") or [{"name": "hello", "params": "who: str", "returns": "str"}]
    sigs = ", ".join('"%s"' % m["name"] for m in methods)
    (out / (name + ".hpp")).write_text(
        "#pragma once\n#include <cppux/plugin_sdk.h>\n#include <cppux/abi/component.hpp>\n"
        "struct %s : cppux::abi::plugin_component<%s> {\n"
        "  static constexpr std::string_view name = \"%s\";\n"
        "  static constexpr std::string_view version = \"1.0.0\";\n"
        "  int on_load(); int on_init(); void on_unload(); bool probe();\n"
        "  cppux::value invoke(std::string_view m, const cppux::value* a, size_t n);\n};\n"
        % (name.capitalize(), name.capitalize(), name), encoding="utf-8")
    (out / (name + "_abi.cpp")).write_text(
        "#include \"%s.hpp\"\nCX_PLUGIN(%s, \"1.0.0\", \"%s\")\nCPPUX_EXPORT_COMPONENT(%s)\n"
        % (name, name.capitalize(), kind, name.capitalize()), encoding="utf-8")
    (out / (name + ".cpp")).write_text(
        "#include \"%s.hpp\"\nint %s::on_load(){return 0;}\nint %s::on_init(){return 0;}\n"
        "void %s::on_unload(){}\nbool %s::probe(){return true;}\n"
        "cppux::value %s::invoke(std::string_view m, const cppux::value* a, size_t n){\n"
        "  return cppux::value::failure(\"unimplemented\");\n}\n"
        % (name, name.capitalize(), name.capitalize(), name.capitalize(),
           name.capitalize(), name.capitalize()), encoding="utf-8")
    write_json(out / "describe.json", {"abi": 1, "name": name, "version": "1.0.0",
                                       "kind": kind, "methods": {m["name"]: {"signature": m["params"] + " -> " + m["returns"]}
                                                                 for m in methods}})
    (out / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.16)\nproject(%s CXX)\nset(CMAKE_CXX_STANDARD 20)\n"
        "add_library(%s SHARED %s.cpp %s_abi.cpp)\n" % (name, name, name, name), encoding="utf-8")
    print("scaffolded %s (%s) -> %s  [methods: %s]" % (name, kind, out, sigs))

def make_package(out: Path, name: str, fmt: str) -> Path:
    if fmt == "tar":
        dest = out / (name + ".tar.gz")
        if not DRY:
            with tarfile.open(dest, "w:gz") as tf: tf.add(out, arcname=name)
        return dest
    if fmt == "zip":
        dest = out / (name + ".zip")
        if not DRY:
            with zipfile.ZipFile(dest, "w", zipfile.ZIP_DEFLATED) as zf:
                for f in out.rglob("*"):
                    if f.is_file() and f != dest: zf.write(f, f.relative_to(out))
        return dest
    if fmt == "cxpkg":
        dest = out / (name + ".cxpkg")
        if not DRY:
            with tarfile.open(dest, "w:gz") as tf:
                for rel in ("manifest.json", "describe.json", "cppux.lock.json"):
                    if (out / rel).is_file(): tf.add(out / rel, arcname=rel)
                for sub in ("gen", "resources", "deploy"):
                    if (out / sub).is_dir(): tf.add(out / sub, arcname=sub)
        return dest
    tools = {"deb": "dpkg-deb", "rpm": "rpmbuild", "appimage": "appimagetool",
             "flatpak": "flatpak-builder", "snap": "snapcraft", "nsis": "makensis",
             "msi": "wixl", "dmg": "hdiutil", "pkg": "pkgbuild", "oci": "buildah"}
    if fmt in tools:
        need_tool(tools[fmt])
        raise Fail(EXIT_IMAGE, "E820: format '%s' requires its packaging recipe; tool present but recipe not implemented in this tool" % fmt)
    raise Fail(EXIT_USAGE, "E821: unknown package format '%s'" % fmt)


# ---------------------------------------------------------------------------
# 14. Image assembly (ISO + VM media; no USB)
# ---------------------------------------------------------------------------

CPU_GUARD_INIT = """#!/bin/sh
# LOWL initramfs init with CPU guard (isa_level=@ISA@)
mount -t proc none /proc
mount -t sysfs none /sys
mount -t devtmpfs none /dev
need="@ISA@"
flags=$(grep -m1 '^flags' /proc/cpuinfo)
ok=1
case "$need" in
  x86-64-v2) for f in sse4_2 popcnt cx16 lahf_lm; do echo "$flags"|grep -qw $f || ok=0; done;;
  x86-64-v3) for f in avx2 bmi1 bmi2 fma f16c movbe; do echo "$flags"|grep -qw $f || ok=0; done;;
  x86-64-v4) for f in avx512f avx512bw avx512vl avx512dq; do echo "$flags"|grep -qw $f || ok=0; done;;
esac
if [ "$ok" != "1" ]; then
  echo "LOWL cpu_guard: this image requires $need; CPU does not support it."
  echo "Select the portable fallback boot entry."
  exec /bin/sh
fi
[ -x /etc/lowl/provision_connections.py ] && /etc/lowl/provision_connections.py
exec /opt/lowl/bin/@NAME@
"""

def verify_kernel_manifest(mpath: Path) -> Dict:
    if not mpath.is_file():
        raise Fail(EXIT_VALIDATION, "E404: kernel manifest not found: %s" % mpath)
    m = json.loads(mpath.read_text(encoding="utf-8"))
    kdir = mpath.parent
    krel = m["kernel"]["path"]
    kfile = kdir / krel
    if not kfile.is_file():
        raise Fail(EXIT_VALIDATION, "E405: kernel file missing: %s" % kfile)
    if sha256_file(kfile) != m["kernel"]["sha256"]:
        raise Fail(EXIT_VALIDATION, "E406: kernel sha256 mismatch vs manifest")
    fb = m.get("fallback")
    if fb and fb.get("path"):
        ffile = kdir / fb["path"]
        if not ffile.is_file() or sha256_file(ffile) != fb["sha256"]:
            raise Fail(EXIT_VALIDATION, "E407: fallback kernel missing or hash mismatch")
    return m

def build_initramfs(staging: Path, dest: Path):
    if DRY: return
    listing = subprocess.run(["find", "."], cwd=str(staging), stdout=subprocess.PIPE, text=True, check=True)
    with open(dest, "wb") as f:
        subprocess.run(["cpio", "-o", "-H", "newc", "--quiet"], cwd=str(staging),
                       input=listing.stdout, stdout=f, text=True, check=True)

def assemble_image(doc: Dict, out: Path, manifest_path: Path, formats: List[str],
                   name: str, diag: Diag) -> Dict[str, str]:
    if "usb" in formats:
        raise Fail(EXIT_IMAGE, "E801: usb output removed; use the separate gen_media writer")
    m = verify_kernel_manifest(manifest_path)
    kdir = manifest_path.parent
    isa = (m.get("kernel", {}).get("cpu") or {}).get("isa_level", "x86-64")
    binary = out / "build" / name
    if not binary.is_file():
        binary = out / "bin" / name
    if not binary.is_file():
        raise Fail(EXIT_IMAGE, "E830: native binary not built; run build first (expected %s/build/%s)" % (out, name))

    img = out / "image"; img.mkdir(parents=True, exist_ok=True)
    staging = img / "initramfs_root"
    (staging / "opt" / "lowl" / "bin").mkdir(parents=True, exist_ok=True)
    (staging / "etc" / "lowl").mkdir(parents=True, exist_ok=True)
    shutil.copyfile(binary, staging / "opt" / "lowl" / "bin" / name)
    (staging / "opt" / "lowl" / "bin" / name).chmod(0o755)
    for sub in ("resources", "deploy"):
        if (out / sub).is_dir():
            shutil.copytree(out / sub, staging / "opt" / "lowl" / sub, dirs_exist_ok=True)
    (staging / "init").write_text(CPU_GUARD_INIT.replace("@ISA@", isa).replace("@NAME@", name), encoding="utf-8")
    (staging / "init").chmod(0o755)
    initramfs = img / "initramfs.img"
    build_initramfs(staging, initramfs)

    produced: Dict[str, str] = {}
    if "iso" in formats:
        grub = need_tool("grub-mkrescue")
        need_tool("xorriso")
        iso_root = img / "iso_root"
        (iso_root / "boot" / "grub").mkdir(parents=True, exist_ok=True)
        shutil.copyfile(kdir / m["kernel"]["path"], iso_root / "boot" / "vmlinuz")
        shutil.copyfile(initramfs, iso_root / "boot" / "initramfs.img")
        cfg = ["set timeout=5", "set default=0",
               'menuentry "LOWL (native, %s)" {' % isa,
               "  linux /boot/vmlinuz quiet loglevel=3", "  initrd /boot/initramfs.img", "}"]
        fb = m.get("fallback")
        if fb and fb.get("path"):
            shutil.copyfile(kdir / fb["path"], iso_root / "boot" / "vmlinuz-generic")
            cfg += ['menuentry "LOWL (portable fallback)" {',
                    "  linux /boot/vmlinuz-generic quiet loglevel=3",
                    "  initrd /boot/initramfs.img", "}"]
        (iso_root / "boot" / "grub" / "grub.cfg").write_text("\n".join(cfg) + "\n", encoding="utf-8")
        iso = img / ("%s-%s.iso" % (name, isa))
        run([grub, "-o", str(iso), str(iso_root)], code=EXIT_IMAGE)
        produced["iso"] = str(iso)
        produced["raw"] = str(iso)  # hybrid ISO is dd-able; raw media = ISO bytes

    vm_formats = [f for f in formats if f in ("qcow2", "vmdk", "vdi", "vhdx")]
    if vm_formats:
        qi = need_tool("qemu-img")
        raw = Path(produced.get("raw", str(img / "iso_root")))
        if "raw" not in produced:
            raise Fail(EXIT_IMAGE, "E831: VM media conversion requires the iso stage as source")
        for fmt in vm_formats:
            dest = img / ("%s.%s" % (name, fmt))
            opts = ["-O", fmt]
            if fmt == "qcow2": opts += ["-o", "compat=1.1"]
            run([qi, "convert"] + opts + [str(raw), str(dest)], code=EXIT_IMAGE)
            produced[fmt] = str(dest)

    total = sum(Path(p).stat().st_size for p in produced.values() if Path(p).is_file())
    budget = int(((doc.get("image") or {}).get("footprint") or {}).get("max_mb", 0) or 0)
    if budget and total > budget * 1024 * 1024:
        raise Fail(EXIT_IMAGE, "E810: footprint %.1f MB exceeds budget %d MB" % (total / 1048576.0, budget))
    write_json(img / "image.json", {"formats": produced, "bytes": total, "isa_level": isa,
                                    "kernel_manifest": str(manifest_path), "cpu_guard": "enforce"})
    return produced


# ---------------------------------------------------------------------------
# 15. Commands
# ---------------------------------------------------------------------------

def cmd_doctor(args) -> int:
    print("gen_desktop %s  host: %s" % (VERSION, sys.platform))
    print("  OK   python              %s" % sys.version.split()[0])
    print("  OK   py:yaml             %s" % yaml.__version__)
    for tool in ("g++", "clang++", "cl", "cmake", "ninja", "make", "xorriso",
                 "grub-mkrescue", "qemu-img", "cpio", "dpkg-deb", "gen-desktop"):
        w = shutil.which(tool)
        print("  %s %-22s %s" % ("OK  " if w else "MISS", tool, w or "not found"))
    _, probes = resolve_library(args.lib, args.sdk or [])
    for p in probes:
        state = "OK  " if (p.header or p.library) else "MISS"
        print("  %s lib:%-18s header=%s lib=%s" % (state, p.name, p.header or "-", p.library or "-"))
    return EXIT_OK

def cmd_lint(args) -> int:
    diag = Diag(args.strict)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(args.report == "json"); return EXIT_VALIDATION
    base = Path(args.file).resolve().parent
    parse_imports(doc, base, diag)
    themes = sorted((doc.get("themes") or {}).keys()) or [pick_theme(doc, args.theme)]
    for t in themes:
        eng = StyleEngine(doc, t, diag)
        for state in ("base", "hover", "focus", "active", "disabled"):
            eng.compute(state)
    diag.render(args.report == "json")
    if diag.ok():
        print("lint: OK (%d theme(s) validated across 5 states)" % len(themes))
        return EXIT_OK
    return EXIT_VALIDATION

def cmd_styles(args) -> int:
    diag = Diag(False)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(); return EXIT_VALIDATION
    eng = StyleEngine(doc, pick_theme(doc, args.theme), diag)
    computed = eng.compute(args.state)
    if not diag.ok(): diag.render(); return EXIT_VALIDATION
    if args.json:
        print(json.dumps({"theme": eng.theme["name"], "state": args.state,
                          "tokens": eng.tokens, "nodes": computed}, indent=2))
        return EXIT_OK
    for node in dfs(eng.root):
        if args.node and node.id != args.node: continue
        print("== %s (%s) [%s|%s]" % (node.id, node.type, eng.theme["name"], args.state))
        for k, v in sorted(computed[node.id].items()):
            print("   %-28s %s" % (k, v))
    return EXIT_OK

def cmd_themes(args) -> int:
    diag = Diag(False)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(); return EXIT_VALIDATION
    for name in sorted((doc.get("themes") or {}).keys()):
        merged = merge_theme(doc, name, diag)
        flat = resolve_tokens(flatten_tokens(merged["tokens"]), diag)
        print("theme '%s': %d tokens, %d rules, adaptive=%s"
              % (name, len(flat), len(merged["styles"]), merged["adaptive"] or "{}"))
    diag.render()
    return EXIT_OK if diag.ok() else EXIT_VALIDATION

def cmd_preview(args) -> int:
    diag = Diag(False)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(); return EXIT_VALIDATION
    eng = StyleEngine(doc, pick_theme(doc, args.theme), diag)
    computed = eng.compute(args.state)
    if not diag.ok(): diag.render(); return EXIT_VALIDATION
    svg = render_svg(eng, computed)
    Path(args.out).write_text(svg, encoding="utf-8")
    print("preview (SVG approximation of computed styles) -> %s" % args.out)
    return EXIT_OK

def cmd_components(args) -> int:
    print("built-in kinds:      " + ", ".join(KINDS))
    print("built-in containers: " + ", ".join(sorted(CONTAINERS)))
    print("built-in widgets:    " + ", ".join(sorted(LEAVES)))
    dirs = args.plugin_dir or ["plugins", "./bin/plugins"]
    plugins = scan_plugins(dirs)
    if not plugins: print("plugins: none discovered (searched: %s)" % ", ".join(dirs))
    for p in plugins:
        m = p["manifest"]
        if m and "methods" in m:
            print("plugin %s  abi=%s  methods=%d" % (p["path"], m.get("abi"), len(m["methods"])))
        else:
            print("plugin %s  W404: no describe.json sidecar — capabilities unverified" % p["path"])
    return EXIT_OK

def cmd_component(args) -> int:
    contract = None
    if args.from_import:
        diag = Diag(False)
        doc = load_definition(args.from_import, diag)
        if doc:
            contracts = parse_imports(doc, Path(args.from_import).resolve().parent, diag)
            for c in contracts:
                if c["name"] == args.name or c["module"] == args.name: contract = c; break
    scaffold_component(args.name, args.kind, Path(args.out), contract)
    return EXIT_OK

def cmd_plugin(args) -> int:
    scaffold_component(args.name, "service_component", Path(args.out))
    return EXIT_OK

def cmd_icons(args) -> int:
    if args.action == "list":
        print("built-in icon names (%d):" % len(ICON_NAMES))
        print(", ".join(ICON_NAMES))
        return EXIT_OK
    dest = Path(args.dir or "icons"); dest.mkdir(parents=True, exist_ok=True)
    for src in args.files or []:
        p = Path(src)
        if p.suffix != ".svg":
            print("skip %s (only .svg accepted)" % src); continue
        shutil.copyfile(p, dest / p.name)
        print("added %s  sha256=%s" % (p.name, sha256_file(dest / p.name)))
    return EXIT_OK

def cmd_bytecode(args) -> int:
    compile_bytecode(Path(args.script), Path(args.output))
    print("bytecode -> %s" % args.output)
    return EXIT_OK

def cmd_fetch(args) -> int:
    diag = Diag(False)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(); return EXIT_VALIDATION
    base = Path(args.file).resolve().parent
    cache = Path.home() / ".cache" / "gen_desktop" / "assets"
    lock = fetch_assets(doc, base, cache, args.download, args.offline, diag)
    write_json(base / "cppux.lock.json", lock)
    diag.render()
    print("fetched %d asset(s) -> cppux.lock.json" % len(lock["assets"]))
    return EXIT_OK if diag.ok() else EXIT_ACQUIRE

def cmd_migrate(args) -> int:
    doc = read_yaml(Path(args.file))
    old = str(doc.get("apiVersion", ""))
    doc["apiVersion"] = SCHEMA
    aliases = {"desktop": "full_desktop", "panel": "dashboard", "hmi": "industrial_hmi"}
    if doc.get("kind") in aliases: doc["kind"] = aliases[doc["kind"]]
    out = Path(args.output or args.file)
    out.write_text(yaml.safe_dump(doc, sort_keys=False), encoding="utf-8")
    print("migrated %s -> %s (%s)" % (old or "unknown", SCHEMA, out))
    return EXIT_OK

def cmd_schema(args) -> int:
    if args.json:
        schema = {
            "$schema": "https://json-schema.org/draft/2020-12/schema",
            "title": "cppux/v1 device definition", "type": "object",
            "required": ["apiVersion", "kind", "metadata"],
            "properties": {
                "apiVersion": {"const": SCHEMA},
                "kind": {"enum": KINDS},
                "metadata": {"type": "object", "required": ["name"],
                             "properties": {"name": {"type": "string",
                                                     "pattern": "^[a-z][a-z0-9_-]{0,63}$"},
                                            "version": {"type": "string"}}},
                "target": {"type": "object", "properties": {
                    "platform": {"enum": ["linux", "windows", "macos"]},
                    "render": {"enum": ["drm", "wayland", "headless", "auto"]},
                    "role": {"enum": ["shell", "application"]}, "theme": {"type": "string"}}},
                "runtime": {"type": "object", "properties": {
                    "library": {"enum": ["auto", "cppux", "ui"]}}},
                "tokens": {"type": "object"}, "themes": {"type": "object"},
                "styles": {"type": "array", "items": {"type": "object",
                                                      "required": ["selector", "style"]}},
                "components": {"type": "array"}, "shell": {"type": "object"},
                "scripts": {"type": "array"}, "assets": {"type": "array"},
                "icons": {"type": "object"}, "paths": {"type": "object"},
                "image": {"type": "object", "properties": {
                    "formats": {"type": "array",
                                "items": {"enum": ["iso", "qcow2", "raw", "vmdk", "vdi", "vhdx"]}}}},
                "deploy": {"type": "object"},
            },
        }
        print(json.dumps(schema, indent=2))
    else:
        print(EXAMPLE_YAML)
    return EXIT_OK

def cmd_build(args) -> int:
    diag = Diag(args.strict)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(args.report == "json"); return EXIT_VALIDATION
    base = Path(args.file).resolve().parent
    theme = pick_theme(doc, args.theme)
    eng = StyleEngine(doc, theme, diag)
    eng.compute("base")
    contracts = parse_imports(doc, base, diag)
    plugins = scan_plugins(((doc.get("paths") or {}).get("plugins")) or ["plugins"])
    for c in contracts:
        if not any(p["manifest"] and p["manifest"].get("name") == c["module"] for p in plugins):
            diag.warn("W404", "import 'lib:%s' has no verified plugin yet" % c["module"])
    if not diag.ok(): diag.render(args.report == "json"); return EXIT_VALIDATION
    pref = args.lib or ((doc.get("runtime") or {}).get("library") or "auto")
    roots = list(args.sdk or []) + list(((doc.get("paths") or {}).get("sdk")) or [])
    lib, _ = resolve_library(pref, roots)
    if lib is None and not args.cppux_source:
        diag.warn("W901", "no cppux/ui SDK found; emission continues, native build needs -DGEN_UI_SDK or --cppux-source")
    cache = Path.home() / ".cache" / "gen_desktop" / "assets"
    lock = fetch_assets(doc, base, cache, args.download, args.offline, diag)
    if not diag.ok(): diag.render(args.report == "json"); return EXIT_VALIDATION
    out = Path(args.out)
    mode = args.script_mode or "aot"
    files = emit_project(doc, eng, out, lib, pref, mode, base, lock, contracts,
                         args.cppux_source, args.build_cppux_plugin, diag)
    diag.render(args.report == "json")
    if not diag.ok(): return EXIT_VALIDATION
    print("emitted %d files -> %s (theme=%s, library=%s, mode=%s)"
          % (len(files), out, theme, lib.name if lib else "unresolved", mode))
    if args.emit_only: return EXIT_OK
    missing = [t for t in ("cmake",) if not shutil.which(t)]
    if not any(shutil.which(c) for c in ("g++", "clang++", "cl")): missing.append("c++ compiler")
    if lib is None and not args.cppux_source: missing.append("cppux/ui SDK")
    if missing:
        sys.stderr.write("E920: missing required dependencies for native build:\n")
        for m in missing: sys.stderr.write("  - %s\n" % m)
        return EXIT_MISSING_DEP
    cmd = ["cmake", "-S", str(out), "-B", str(out / "build"),
           "-DGEN_UI_LIB=" + pref, "-DGEN_SCRIPT_MODE=" + mode]
    if lib and lib.root: cmd.append("-DGEN_UI_SDK=" + str(lib.root))
    if args.cppux_source: cmd.append("-DGEN_CPPUX_SOURCE=" + str(Path(args.cppux_source).resolve()))
    if args.build_cppux_plugin: cmd.append("-DGEN_BUILD_CPPUX_PLUGIN=ON")
    run(cmd)
    run(["cmake", "--build", str(out / "build")])
    print("build: OK")
    return EXIT_OK

def cmd_package(args) -> int:
    diag = Diag(False)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(); return EXIT_VALIDATION
    name = str((doc.get("metadata") or {}).get("name", "desktop"))
    out = Path(args.out)
    if not (out / "manifest.json").is_file():
        raise Fail(EXIT_USAGE, "E822: run build first; %s has no manifest.json" % out)
    for fmt in args.format:
        dest = make_package(out, name, fmt)
        print("package %s -> %s" % (fmt, dest))
    return EXIT_OK

def cmd_image(args) -> int:
    diag = Diag(False)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(); return EXIT_VALIDATION
    name = str((doc.get("metadata") or {}).get("name", "desktop"))
    formats = [f.lower() for f in (args.formats.split(",") if args.formats
               else ((doc.get("image") or {}).get("formats") or ["iso"]))]
    produced = assemble_image(doc, Path(args.out), Path(args.kernel_manifest), formats, name, diag)
    print("image formats: %s" % json.dumps(produced, indent=2))
    print("no USB was written; use the separate gen_media writer for removable media")
    return EXIT_OK


EXAMPLE_YAML = """\
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: demo-desktop, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: dark }
runtime: { library: auto }            # auto | cppux | ui
paths:
  sdk: [../cppux-native, ../ui-native]
  plugins: [plugins]
  icons: icons
tokens:
  color: { primary: "#0078D4", surface: "#F5F5F5", ink: "#111318", accent: "{color.primary}" }
  space: { sm: 8px, md: 16px, lg: 24px }
  radius: { card: 12px }
  font:  { ui: "Inter, system-ui, sans-serif" }
themes:
  light: { tokens: { color: { surface: "#F5F5F5", ink: "#111318" } } }
  dark:
    extends: light
    tokens: { color: { surface: "#1a1a2e", ink: "#ECEFF4" } }
    adaptive: { contrast: high, font_scale: 1.0, reduced_motion: false }
styles:
  - selector: window
    style: { background: "{color.surface}", border_radius: "{radius.card}",
             padding: "{space.md}", box_shadow: "0 8px 24px rgba(0,0,0,0.25)" }
  - selector: button
    style: { font: "600 14px/1.4 {font.ui}", color: white, background: "{color.primary}",
             padding: "10px 20px", border_radius: 8px, transition: "background 0.2s ease" }
  - selector: "button:hover"
    style: { background: "#3391DD" }
  - selector: "button:disabled"
    style: { opacity: 0.5, cursor: not_allowed }
components:
  - type: window
    id: main
    props: { title: "Demo" }
    children:
      - { type: label, id: title, props: { text: "Hello LOWL" } }
      - { type: button, id: go, classes: [primary], props: { text: "Continue", icon: check } }
shell:
  taskbar:
    position: bottom
    height: 48px
    items: [ { type: app_launcher }, { type: taskbar_buttons }, { type: clock } ]
scripts:
  - { source: main.cx, mode: aot }
  - { source: user.ps, mode: vm, sandbox: strict, fuel: 300000 }
icons: { names: [check, settings, folder] }
assets: []
image:
  formats: [iso, qcow2]
  footprint: { max_mb: 250 }
deploy: { systemd: true, desktop_entry: true }
"""


# ---------------------------------------------------------------------------
# 16. Entry point
# ---------------------------------------------------------------------------

def main(argv: Optional[List[str]] = None) -> int:
    global DRY
    ap = argparse.ArgumentParser(prog="gen_desktop",
        description="Declarative desktop compiler, styler, packager, image assembler (cppux/ui).")
    ap.add_argument("--version", action="version", version=VERSION)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("doctor"); p.add_argument("--lib", default="auto", choices=["auto", "cppux", "ui"])
    p.add_argument("--sdk", action="append"); p.set_defaults(fn=cmd_doctor)

    p = sub.add_parser("lint"); p.add_argument("file"); p.add_argument("--strict", action="store_true")
    p.add_argument("--theme"); p.add_argument("--report", choices=["text", "json"], default="text")
    p.set_defaults(fn=cmd_lint)

    p = sub.add_parser("styles"); p.add_argument("file"); p.add_argument("--theme"); p.add_argument("--node")
    p.add_argument("--state", default="base",
                   choices=["base", "hover", "focus", "active", "disabled", "checked", "selected"])
    p.add_argument("--json", action="store_true"); p.set_defaults(fn=cmd_styles)

    p = sub.add_parser("themes"); p.add_argument("file"); p.set_defaults(fn=cmd_themes)

    p = sub.add_parser("preview"); p.add_argument("file"); p.add_argument("out")
    p.add_argument("--theme"); p.add_argument("--state", default="base"); p.set_defaults(fn=cmd_preview)

    p = sub.add_parser("components"); p.add_argument("--plugin-dir", action="append")
    p.set_defaults(fn=cmd_components)

    p = sub.add_parser("component"); p.add_argument("name")
    p.add_argument("--kind", default="service_component"); p.add_argument("--from-import")
    p.add_argument("--out", default="./scaffold"); p.set_defaults(fn=cmd_component)

    p = sub.add_parser("plugin"); p.add_argument("action", choices=["new"]); p.add_argument("name")
    p.add_argument("--out", default="./scaffold"); p.set_defaults(fn=cmd_plugin)

    p = sub.add_parser("icons"); p.add_argument("action", choices=["list", "add"])
    p.add_argument("--dir"); p.add_argument("files", nargs="*"); p.set_defaults(fn=cmd_icons)

    p = sub.add_parser("bytecode"); p.add_argument("script"); p.add_argument("-o", "--output", required=True)
    p.set_defaults(fn=cmd_bytecode)

    p = sub.add_parser("fetch"); p.add_argument("file"); p.add_argument("--download", action="store_true")
    p.add_argument("--offline", action="store_true"); p.set_defaults(fn=cmd_fetch)

    p = sub.add_parser("migrate"); p.add_argument("file"); p.add_argument("-o", "--output")
    p.set_defaults(fn=cmd_migrate)

    p = sub.add_parser("schema"); p.add_argument("--json", action="store_true"); p.set_defaults(fn=cmd_schema)

    p = sub.add_parser("build"); p.add_argument("file"); p.add_argument("--out", default="out")
    p.add_argument("--theme"); p.add_argument("--strict", action="store_true")
    p.add_argument("--lib", choices=["auto", "cppux", "ui"]); p.add_argument("--sdk", action="append")
    p.add_argument("--script-mode", choices=["aot", "vm", "hybrid"])
    p.add_argument("--cppux-source"); p.add_argument("--build-cppux-plugin", action="store_true")
    p.add_argument("--cppux-vm-plugin")
    p.add_argument("--emit-only", action="store_true"); p.add_argument("--download", action="store_true")
    p.add_argument("--offline", action="store_true"); p.add_argument("--dry-run", action="store_true")
    p.add_argument("--report", choices=["text", "json"], default="text"); p.set_defaults(fn=cmd_build)

    p = sub.add_parser("package"); p.add_argument("file"); p.add_argument("--format", action="append", required=True)
    p.add_argument("--out", default="out"); p.add_argument("--dry-run", action="store_true")
    p.set_defaults(fn=cmd_package)

    p = sub.add_parser("image"); p.add_argument("file"); p.add_argument("--kernel-manifest", required=True)
    p.add_argument("--out", default="out"); p.add_argument("--formats")
    p.add_argument("--dry-run", action="store_true"); p.set_defaults(fn=cmd_image)

    args = ap.parse_args(argv)
    DRY = getattr(args, "dry_run", False)
    try:
        return args.fn(args)
    except Fail as f:
        sys.stderr.write("\n%s\n" % f.message)
        return f.code
    except KeyboardInterrupt:
        sys.stderr.write("\ninterrupted\n")
        return EXIT_USAGE


if __name__ == "__main__":
    sys.exit(main())

Below is a complete, self-contained implementation written **from the documented contract** — not a copy of the repo's internals (which I've only seen at README level). It is the `gen_desktop` compiler front end and **styler**: it reads a `cppux/v1` YAML definition, resolves tokens → themes → cascade → computed styles, validates the component tree, and emits a rebuildable C++20 project. The runtime library is discovered under **either name — `cppux` or `ui`** — at build time, at CMake time, and even at compile time (`__has_include`), so the generated `app.cpp` never changes. Components carry the same capability/describe surface (`describe.json`, honest probes, typed failures) that cppux and the describing engine define.

---

## Part A — Complete Source: `gen_desktop.py`

```python
#!/usr/bin/env python3
# gen_desktop.py — declarative desktop compiler & styler for the cppux/ui runtime.
# By Anthony Matarazzo (c) 2026 · MIT · single-file, stdlib + PyYAML only.
#
# Contract: cppux/v1 YAML in -> validated model, resolved styles, emitted C++20,
# CMake project, describe.json, sha256 manifest out. Runtime discovered as
# "cppux" OR "ui" (headers <cppux.h>/<ui.h>, libs libcppux/libui).
# Exit codes: 0 ok · 1 validation · 2 usage · 4 compile/link · 10 missing dependency.

import argparse
import colorsys
import hashlib
import json
import math
import os
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

VERSION = "1.0.0"
SCHEMA = "cppux/v1"
EXIT_OK, EXIT_VALIDATION, EXIT_USAGE, EXIT_COMPILE, EXIT_MISSING_DEP = 0, 1, 2, 4, 10

try:
    import yaml
except ImportError:
    sys.stderr.write("E900: PyYAML is required.  install: pip install pyyaml\n")
    sys.exit(EXIT_MISSING_DEP)

# ---------------------------------------------------------------------------
# 1. Diagnostics
# ---------------------------------------------------------------------------

class Diag:
    def __init__(self, strict: bool = False):
        self.strict = strict
        self.items: List[Tuple[str, str, str]] = []   # (severity, code, message)

    def error(self, code: str, msg: str): self.items.append(("error", code, msg))
    def warn(self, code: str, msg: str):
        self.items.append(("error" if self.strict else "warning", code, msg))

    @property
    def errors(self) -> int: return sum(1 for s, _, _ in self.items if s == "error")

    def render(self):
        for sev, code, msg in self.items:
            sys.stderr.write("%s %s: %s\n" % (sev, code, msg))

    def ok(self) -> bool: return self.errors == 0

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

def split_top(s: str, sep: str = ",") -> List[str]:
    parts, depth, cur = [], 0, []
    for ch in s:
        if ch == "(": depth += 1
        elif ch == ")": depth = max(0, depth - 1)
        if ch == sep and depth == 0:
            parts.append("".join(cur).strip()); cur = []
        else:
            cur.append(ch)
    if cur: parts.append("".join(cur).strip())
    return [p for p in parts if p]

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

def is_length(v: Any, percent: bool = True, auto: bool = False, negative: bool = True) -> bool:
    v = str(v).strip()
    if auto and v == "auto": return True
    m = LENGTH_RE.fullmatch(v)
    if not m: return False
    if m.group(1) == "%" and not percent: return False
    if v.startswith("-") and not negative: return False
    return True

def norm_length(v: Any) -> str:
    v = str(v).strip()
    m = LENGTH_RE.fullmatch(v)
    if m and not m.group(1) and v not in ("0", "-0", "0.0"): return v + "px"
    return v

def is_number(v: Any) -> bool:
    try: float(str(v)); return True
    except ValueError: return False

def luminance(c: Tuple[float, float, float, float]) -> float:
    def lin(u): return u / 12.92 if u <= 0.03928 else ((u + 0.055) / 1.055) ** 2.4
    return 0.2126 * lin(c[0]) + 0.7152 * lin(c[1]) + 0.0722 * lin(c[2])

def contrast_ratio(a, b) -> float:
    la, lb = luminance(a), luminance(b)
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)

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

# ---------------------------------------------------------------------------
# 3. Property table, shorthands, validation
# ---------------------------------------------------------------------------

def E(*vals): return "enum:" + "|".join(vals)
LEN, LENA, LENP = "length", "length_auto", "length_nopct"
COL, NUM, INT, STR, TIME = "color", "number", "integer", "string", "time"

PROPERTY_SPECS: Dict[str, str] = {}
def _add(d): PROPERTY_SPECS.update(d)

_add({"display": E("block", "flex", "grid", "inline", "inline_block", "none", "contents"),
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
      "pointer_events": E("auto", "none"),
      "user_select": E("none", "auto", "text", "all"),
      "background_color": COL, "background_image": STR,
      "background_size": STR, "background_position": STR,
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
      "animation": STR, "animation_duration": TIME,
      "animation_iteration_count": STR,
      "outline_width": LENP, "outline_color": COL,
      "outline_style": E(*sorted(BORDER_STYLES)), "outline_offset": LEN})

for _s in ("top", "right", "bottom", "left"):
    PROPERTY_SPECS["margin_" + _s] = LENA
    PROPERTY_SPECS["padding_" + _s] = LEN
    PROPERTY_SPECS["border_" + _s + "_width"] = LENP
    PROPERTY_SPECS["border_" + _s + "_color"] = COL
    PROPERTY_SPECS["border_" + _s + "_style"] = E(*sorted(BORDER_STYLES))
for _b in ("width", "color", "style"):
    PROPERTY_SPECS["border_" + _b] = {"width": LENP, "color": COL,
                                      "style": E(*sorted(BORDER_STYLES))}[_b]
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
        if prop == "inset":
            return {names[i]: sides[i] for i in range(4)}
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
        else:
            out["font_size"] = size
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
        p = split_top(v, " "); out = {}
        for t in p:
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
    """Return (normalized, error)."""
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
        ok = is_length(v, percent=(spec != "length_nopct"), auto=(spec == "length_auto"))
        if ok: return norm_length(v), None
        return None, "property '%s' expects a length%s, got '%s'" % (
            prop, "/auto" if spec == "length_auto" else "", v)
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
        return None, "property '%s' expects '<x> <y> <blur> [spread] [color] [inset]', got '%s'" % (prop, v)
    return v, None   # string kinds pass through

def expand_decls(raw: Dict[str, Any], where: str, diag: Diag) -> Dict[str, str]:
    out: Dict[str, str] = {}
    for prop, value in (raw or {}).items():
        prop = str(prop).strip().lower().replace("-", "_")
        if prop in SHORTHANDS:
            exp = expand_shorthand(prop, value)
            if exp is None:
                diag.error("E311", "%s: bad shorthand '%s: %s'" % (where, prop, value))
                continue
            for k, val in exp.items(): out[k] = val
        else:
            out[prop] = str(value)
    # fan base border_* out to sides where the side is unset
    for kind in ("width", "style", "color"):
        base = "border_" + kind
        if base in out:
            for side in ("top", "right", "bottom", "left"):
                out.setdefault("border_%s_%s" % (side, kind), out[base])
    return out

# ---------------------------------------------------------------------------
# 4. Tokens & themes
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
        else:
            flat[key] = v
    return flat

def resolve_tokens(flat: Dict[str, Any], diag: Diag) -> Dict[str, str]:
    resolved: Dict[str, str] = {}
    def one(key: str, stack: Tuple[str, ...]) -> str:
        if key in resolved: return resolved[key]
        if key in stack:
            diag.error("E312", "token reference cycle: %s" % " -> ".join(stack + (key,)))
            return ""
        if key not in flat:
            diag.error("E310", "unknown token reference '{%s}'" % key)
            return ""
        raw = str(flat[key])
        def sub(m): return one(m.group(1), stack + (key,))
        val = TOKEN_REF.sub(sub, raw)
        resolved[key] = val
        return val
    for k in flat: one(k, ())
    return resolved

def theme_chain(themes: Dict[str, Any], name: str, diag: Diag) -> List[str]:
    chain, seen = [], set()
    cur = name
    while cur:
        if cur in seen:
            diag.error("E313", "theme extends cycle at '%s'" % cur); break
        if cur not in themes:
            diag.error("E314", "unknown theme '%s'" % cur); break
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
            else:
                tokens[group] = vals
        styles.extend(spec.get("styles") or [])
        adaptive.update(spec.get("adaptive") or {})
    return {"name": name, "tokens": tokens, "styles": styles, "adaptive": adaptive}

# ---------------------------------------------------------------------------
# 5. Selectors & the cascade
# ---------------------------------------------------------------------------

COMPOUND_RE = re.compile(r"^([a-zA-Z_][a-zA-Z0-9_-]*)?((?:[.#:][a-zA-Z0-9_-]+)*)$")

def parse_selector(text: str):
    compounds = []
    for part in str(text).split():
        m = COMPOUND_RE.fullmatch(part)
        if not m: return None
        elem = m.group(1)
        ids, classes, states = [], [], []
        for mark, nm in re.findall(r"([.#:])([a-zA-Z0-9_-]+)", m.group(2) or ""):
            (ids if mark == "#" else classes if mark == "." else states).append(nm)
        compounds.append((elem, ids, classes, states))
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
    kind = doc.get("kind", "full_desktop")
    root = Node(kind, "root")
    seen = {"root"}
    def walk(spec: Any, parent: Node, path: str):
        if not isinstance(spec, dict):
            diag.error("E400", "%s: component must be a mapping" % path); return
        t = str(spec.get("type", ""))
        known = set(KINDS) | CONTAINERS | LEAVES | set(SPECIAL_CHILDREN) | {"list", "menu", "list_item", "menu_item", "taskbar"}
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
                diag.error("E402", "%s: leaf component '%s' cannot have children" % (path, t)); break
            if allowed and ct and ct not in allowed:
                diag.error("E402", "%s: '%s' is not an allowed child of '%s'" % (path, ct, t))
            walk(ch, node, path + "/" + ct)
        parent.children.append(node)
    for i, spec in enumerate(doc.get("components") or []):
        walk(spec, root, "components[%d]" % i)
    shell = doc.get("shell") or {}
    tb = shell.get("taskbar")
    if tb:
        node = Node("taskbar", "taskbar", [], dict(tb.get("style") or {}),
                    {k: v for k, v in tb.items() if k in ("position", "height", "auto_hide")},
                    parent=root)
        root.children.append(node)
        for i, item in enumerate(tb.get("items") or []):
            it = str((item or {}).get("type", "button"))
            if it not in SPECIAL_CHILDREN["taskbar"]:
                diag.error("E402", "shell.taskbar.items[%d]: '%s' not allowed in taskbar" % (i, it))
                continue
            node.children.append(Node(it, "taskbar_item_%d" % i, [],
                                      dict((item or {}).get("style") or {}),
                                      dict((item or {}).get("props") or {}), parent=node))
    return root

def dfs(node: Node):
    yield node
    for ch in node.children:
        yield from dfs(ch)

def chain_of(node: Node) -> List[Node]:
    out = []
    cur: Optional[Node] = node
    while cur is not None:
        out.append(cur); cur = cur.parent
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
# 7. The style engine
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
        out = {}
        for k, v in decls.items():
            out[k] = TOKEN_REF.sub(lambda m: self.tokens.get(m.group(1), m.group(0)), v)
        return out

    def compute(self, state: str = "base") -> Dict[str, Dict[str, str]]:
        result: Dict[str, Dict[str, str]] = {}
        scale = float(self.adaptive.get("font_scale", 1.0) or 1.0)
        reduced = bool(self.adaptive.get("reduced_motion", False))
        high = str(self.adaptive.get("contrast", "normal")) == "high"
        for node in dfs(self.root):
            chain = chain_of(node)
            states = structural_states(node) | ({state} if state != "base" else set())
            applicable = [(spec, order, decls) for comps, spec, order, decls in self.rules
                          if selector_matches(comps, chain, states)]
            applicable.sort(key=lambda r: (r[0], r[1]))
            decl: Dict[str, str] = {}
            for _, _, d in applicable: decl.update(d)
            inline = expand_decls(node.style, "component '%s'" % node.id, self.diag)
            decl.update(inline)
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
                    if p.startswith("transition") or p.startswith("animation"):
                        computed.pop(p)
            if high:
                fg, bg = parse_color(computed.get("color", "")), parse_color(computed.get("background_color", ""))
                if fg and bg and bg[3] > 0 and contrast_ratio(fg, bg) < 7.0:
                    black, white = (0, 0, 0, 1), (1, 1, 1, 1)
                    computed["color"] = "#000000" if contrast_ratio(black, bg) >= contrast_ratio(white, bg) else "#ffffff"
            result[node.id] = computed
        return result

# ---------------------------------------------------------------------------
# 8. Runtime discovery — cppux OR ui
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
                    p.header, p.include_dir, p.root = cand, cand.parent, root
                    break
            if p.header: break
        for libdir in (root / "lib", root / "build", root / "build/Release", root):
            if not libdir.is_dir(): continue
            for ext in LIB_EXTS:
                cand = libdir / ("lib" + name + ext)
                if cand.is_file(): p.library = cand; break
                cand = libdir / (name + ext)
                if cand.is_file(): p.library = cand; break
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

def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""): h.update(chunk)
    return h.hexdigest()

# ---------------------------------------------------------------------------
# 9. Definition loading & validation
# ---------------------------------------------------------------------------

def load_definition(path: str, diag: Diag) -> Optional[Dict[str, Any]]:
    try:
        doc = yaml.safe_load(Path(path).read_text(encoding="utf-8"))
    except (OSError, yaml.YAMLError) as e:
        diag.error("E001", "cannot read definition: %s" % e); return None
    if not isinstance(doc, dict):
        diag.error("E002", "definition must be a YAML mapping"); return None
    if doc.get("apiVersion") != SCHEMA:
        diag.error("E003", "apiVersion must be '%s'" % SCHEMA)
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
    for i, s in enumerate(doc.get("scripts") or []):
        src = s if isinstance(s, str) else (s or {}).get("source", "")
        mode = None if isinstance(s, str) else (s or {}).get("mode")
        ext = Path(str(src)).suffix.lower()
        if ext not in (".cx", ".ps", ".py", ".lowl"):
            diag.error("E350", "scripts[%d]: unsupported script form '%s'" % (i, src))
        if ext == ".ps" and mode not in (None, "vm"):
            diag.error("E351", "scripts[%d]: .ps scripts are VM-only (mode: vm)" % i)
        if ext == ".cx" and mode not in (None, "aot", "vm", "hybrid"):
            diag.error("E352", "scripts[%d]: .cx mode must be aot|vm|hybrid" % i)
        if src and not Path(src).is_file():
            diag.warn("W451", "scripts[%d]: source '%s' not present yet" % (i, src))
    lib_pref = ((doc.get("runtime") or {}).get("library") or "auto")
    if lib_pref not in ("auto", "cppux", "ui"):
        diag.error("E202", "runtime.library must be auto|cppux|ui")
    return doc

def pick_theme(doc: Dict[str, Any], cli_theme: Optional[str]) -> str:
    themes = doc.get("themes") or {}
    if cli_theme: return cli_theme
    t = (doc.get("target") or {}).get("theme")
    if t: return str(t)
    if "light" in themes: return "light"
    return next(iter(themes), "default")

# ---------------------------------------------------------------------------
# 10. Emission — C++20, CMake, describe.json, manifest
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
int main(int argc, char** argv) {
  auto app = ui::app::create(argc, argv);
  ui::app::apply_theme(*app, gen::theme());
  ui::app::build(*app, gen::tree());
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
if(GEN_UI_LIB STREQUAL "cppux")
  find_path(UI_INCLUDE_DIR NAMES cppux.h PATHS ${GEN_UI_SDK} PATH_SUFFIXES include REQUIRED)
  find_library(UI_LIBRARY NAMES cppux PATHS ${GEN_UI_SDK} PATH_SUFFIXES lib build REQUIRED)
elseif(GEN_UI_LIB STREQUAL "ui")
  find_path(UI_INCLUDE_DIR NAMES ui.h PATHS ${GEN_UI_SDK} PATH_SUFFIXES include REQUIRED)
  find_library(UI_LIBRARY NAMES ui PATHS ${GEN_UI_SDK} PATH_SUFFIXES lib build REQUIRED)
else()
  find_path(UI_INCLUDE_DIR NAMES cppux.h ui.h PATHS ${GEN_UI_SDK} PATH_SUFFIXES include REQUIRED)
  find_library(UI_LIBRARY NAMES cppux ui PATHS ${GEN_UI_SDK} PATH_SUFFIXES lib build REQUIRED)
endif()
add_executable(@NAME@ gen/app.cpp gen/ui_theme.cpp gen/ui_tree.cpp)
target_include_directories(@NAME@ PRIVATE ${UI_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/gen)
target_link_libraries(@NAME@ PRIVATE ${UI_LIBRARY})
"""

def emit_node(node: Node, indent: int = 1) -> str:
    pad = "  " * indent
    kids = ",\n".join(emit_node(c, indent + 1) for c in node.children)
    return (pad + "N(%s, %s, %s, %s, %s, {\n%s\n%s})" %
            (cxx_str(node.type), cxx_str(node.id), cxx_list(node.classes),
             cxx_map({k: str(v) for k, v in node.props.items()}),
             cxx_map({k: str(v) for k, v in node.style.items()}),
             kids, pad))

def emit_project(doc, engine: StyleEngine, out: Path, lib: Optional[LibProbe],
                 pref: str, diag: Diag) -> Dict[str, str]:
    gen = out / "gen"; gen.mkdir(parents=True, exist_ok=True)
    (out / "resources").mkdir(exist_ok=True)
    meta = doc.get("metadata") or {}
    name = str(meta.get("name", "desktop"))
    files: Dict[str, str] = {}

    def write(rel: str, text: str):
        p = out / rel; p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
        files[rel] = hashlib.sha256(text.encode("utf-8")).hexdigest()

    write("gen/app.cpp", APP_CPP.replace("@VER@", VERSION))
    write("gen/ui_model.hpp", UI_MODEL_HPP)

    theme_lines = ["// generated by gen_desktop %s" % VERSION, '#include "ui_model.hpp"',
                   "namespace gen {", "Theme theme() {", "  Theme t;",
                   "  t.name = %s;" % cxx_str(engine.theme["name"]), "  t.tokens = %s;" % cxx_map(engine.tokens)]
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
    write("CMakeLists.txt", CMAKE_TMPL.replace("@NAME@", name))
    write("build.sh", "#!/bin/sh\ncmake -S . -B build -DGEN_UI_LIB=%s%s && cmake --build build\n"
          % (pref, (" -DGEN_UI_SDK=" + str(lib.root)) if lib and lib.root else ""))
    write("build.bat", "@echo off\r\ncmake -S . -B build -DGEN_UI_LIB=%s && cmake --build build\r\n" % pref)

    scripts = []
    for i, s in enumerate(doc.get("scripts") or []):
        src = s if isinstance(s, str) else (s or {}).get("source", "")
        mode = "vm" if str(src).endswith(".ps") else (None if isinstance(s, str) else (s or {}).get("mode")) or "aot"
        sp = Path(str(src))
        if sp.is_file():
            dest = out / "resources" / "scripts" / sp.name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(sp, dest)
            scripts.append({"source": str(sp), "mode": mode,
                            "sha256": sha256_file(sp), "bundled": str(dest.relative_to(out))})
        else:
            diag.error("E452", "scripts[%d]: source '%s' missing at build time" % (i, src))
    describe = {"abi": 1, "name": name, "version": str(meta.get("version", "0.0.0")),
                "kind": doc.get("kind"), "generator": "gen_desktop.py " + VERSION,
                "library": {"preference": pref,
                            "resolved": lib.name if lib else None,
                            "header": str(lib.header) if lib and lib.header else None},
                "theme": engine.theme["name"],
                "themes": sorted((doc.get("themes") or {}).keys()),
                "tokens": len(engine.tokens), "style_rules": len(engine.rules),
                "components": [{"id": n.id, "type": n.type,
                                "capabilities": CAPABILITIES.get(n.type, [])}
                               for n in dfs(engine.root)],
                "scripts": scripts}
    write("describe.json", json.dumps(describe, indent=2) + "\n")
    resolved = engine.compute("base")
    write("styles.resolved.json", json.dumps(
        {"theme": engine.theme["name"], "state": "base", "nodes": resolved}, indent=2) + "\n")
    write("manifest.json", json.dumps({"schema": SCHEMA, "files": files}, indent=2) + "\n")
    return files

# ---------------------------------------------------------------------------
# 11. Commands
# ---------------------------------------------------------------------------

def cmd_lint(args) -> int:
    diag = Diag(args.strict)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(); return EXIT_VALIDATION
    themes = sorted((doc.get("themes") or {}).keys()) or [pick_theme(doc, args.theme)]
    for t in themes:
        eng = StyleEngine(doc, t, diag)
        for state in ("base", "hover", "focus", "active", "disabled"):
            eng.compute(state)
    diag.render()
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

def cmd_components(args) -> int:
    print("built-in kinds:      " + ", ".join(KINDS))
    print("built-in containers: " + ", ".join(sorted(CONTAINERS)))
    print("built-in widgets:    " + ", ".join(sorted(LEAVES)))
    plugins = scan_plugins(args.plugin_dir or ["plugins", "./bin/plugins"])
    if not plugins:
        print("plugins: none discovered (searched: %s)" % ", ".join(args.plugin_dir or ["plugins", "./bin/plugins"]))
    for p in plugins:
        m = p["manifest"]
        if m and "methods" in m:
            print("plugin %s  abi=%s  methods=%d" % (p["path"], m.get("abi"), len(m["methods"])))
        else:
            print("plugin %s  W404: no describe.json sidecar — capabilities unverified" % p["path"])
    return EXIT_OK

def cmd_doctor(args) -> int:
    print("gen_desktop %s  host: %s" % (VERSION, sys.platform))
    print("  OK   python              %s" % sys.version.split()[0])
    print("  OK   py:yaml             %s" % yaml.__version__)
    for tool in ("g++", "clang++", "cl", "cmake", "ninja", "make"):
        w = shutil.which(tool)
        print("  %s %-22s %s" % ("OK  " if w else "MISS", tool, w or "not found"))
    _, probes = resolve_library(args.lib, args.sdk or [])
    for p in probes:
        state = "OK  " if (p.header or p.library) else "MISS"
        print("  %s lib:%-18s header=%s lib=%s"
              % (state, p.name, p.header or "-", p.library or "-"))
    return EXIT_OK

def cmd_build(args) -> int:
    diag = Diag(args.strict)
    doc = load_definition(args.file, diag)
    if doc is None: diag.render(); return EXIT_VALIDATION
    theme = pick_theme(doc, args.theme)
    eng = StyleEngine(doc, theme, diag)
    eng.compute("base")
    if not diag.ok(): diag.render(); return EXIT_VALIDATION
    pref = args.lib or ((doc.get("runtime") or {}).get("library") or "auto")
    roots = list(args.sdk or []) + list(((doc.get("paths") or {}).get("sdk")) or [])
    lib, probes = resolve_library(pref, roots)
    if lib is None:
        diag.warn("W901", "no cppux/ui SDK found; emission continues, native build will need -DGEN_UI_SDK")
    out = Path(args.out)
    files = emit_project(doc, eng, out, lib, pref, diag)
    diag.render()
    if not diag.ok(): return EXIT_VALIDATION
    print("emitted %d files -> %s (theme=%s, library=%s)"
          % (len(files), out, theme, lib.name if lib else "unresolved"))
    if args.emit_only: return EXIT_OK
    missing = [t for t in ("cmake",) if not shutil.which(t)]
    if not any(shutil.which(c) for c in ("g++", "clang++", "cl")): missing.append("c++ compiler")
    if lib is None: missing.append("cppux/ui SDK (searched: %s)" % ", ".join(roots + DEFAULT_ROOTS))
    if missing:
        sys.stderr.write("E920: missing required dependencies for native build:\n")
        for m in missing: sys.stderr.write("  - %s\n" % m)
        sys.stderr.write("install the items above, or pass --sdk DIR / --emit-only.\n")
        return EXIT_MISSING_DEP
    cmd = ["cmake", "-S", str(out), "-B", str(out / "build"), "-DGEN_UI_LIB=" + pref]
    if lib and lib.root: cmd.append("-DGEN_UI_SDK=" + str(lib.root))
    if subprocess.call(cmd) != 0: return EXIT_COMPILE
    if subprocess.call(["cmake", "--build", str(out / "build")]) != 0: return EXIT_COMPILE
    print("build: OK")
    return EXIT_OK

def cmd_schema(args) -> int:
    print(EXAMPLE_YAML)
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
tokens:
  color: { primary: "#0078D4", surface: "#F5F5F5", ink: "#111318", accent: "{color.primary}" }
  space: { sm: 8px, md: 16px, lg: 24px }
  radius: { card: 12px }
  font:  { ui: "Inter, system-ui, sans-serif" }
themes:
  light:
    tokens: { color: { surface: "#F5F5F5", ink: "#111318" } }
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
  - selector: "window #title"
    style: { font_size: 20px, font_weight: "700", color: "{color.ink}" }
components:
  - type: window
    id: main
    props: { title: "Demo" }
    children:
      - { type: label, id: title, props: { text: "Hello LOWL" } }
      - type: button
        id: go
        classes: [primary]
        props: { text: "Continue" }
shell:
  taskbar:
    position: bottom
    height: 48px
    items: [ { type: app_launcher }, { type: taskbar_buttons }, { type: clock } ]
scripts:
  - { source: main.cx, mode: aot }
  - { source: user.ps, mode: vm, sandbox: strict, fuel: 300000 }
"""

# ---------------------------------------------------------------------------
# 12. Entry point
# ---------------------------------------------------------------------------

def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(prog="gen_desktop",
        description="Declarative desktop compiler & styler (cppux/ui).")
    ap.add_argument("--version", action="version", version=VERSION)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("lint", help="validate definition, all themes, all states")
    p.add_argument("file"); p.add_argument("--strict", action="store_true")
    p.add_argument("--theme"); p.set_defaults(fn=cmd_lint)

    p = sub.add_parser("styles", help="resolve and print computed styles")
    p.add_argument("file"); p.add_argument("--theme"); p.add_argument("--node")
    p.add_argument("--state", default="base",
                   choices=["base", "hover", "focus", "active", "disabled", "checked", "selected"])
    p.add_argument("--json", action="store_true"); p.set_defaults(fn=cmd_styles)

    p = sub.add_parser("themes", help="list themes with merged token/rule counts")
    p.add_argument("file"); p.set_defaults(fn=cmd_themes)

    p = sub.add_parser("components", help="catalog + plugin capability probe")
    p.add_argument("--plugin-dir", action="append"); p.set_defaults(fn=cmd_components)

    p = sub.add_parser("doctor", help="probe toolchain and cppux/ui SDKs")
    p.add_argument("--lib", default="auto", choices=["auto", "cppux", "ui"])
    p.add_argument("--sdk", action="append"); p.set_defaults(fn=cmd_doctor)

    p = sub.add_parser("build", help="emit project; optionally configure+compile")
    p.add_argument("file"); p.add_argument("--out", default="out")
    p.add_argument("--theme"); p.add_argument("--strict", action="store_true")
    p.add_argument("--lib", choices=["auto", "cppux", "ui"])
    p.add_argument("--sdk", action="append")
    p.add_argument("--emit-only", action="store_true"); p.set_defaults(fn=cmd_build)

    p = sub.add_parser("schema", help="print an annotated example definition")
    p.set_defaults(fn=cmd_schema)

    args = ap.parse_args(argv)
    return args.fn(args)

if __name__ == "__main__":
    sys.exit(main())
```

---

## Part B — The Reference Manual

### Part I · The Tool

**Chapter 1 — What this program is, and its honest boundary.** `gen_desktop.py` is the declarative front end of the desktop pipeline: it consumes one `cppux/v1` YAML document and produces a validated component model, a fully resolved style system, and a rebuildable C++20 project. It is written from the documented cppux contract rather than copied from the upstream repository, and it deliberately does not reimplement the CXScript compiler, packaging formats, or image assembly — those belong to the upstream `gen-desktop` tool and to `gen_kernel`. Scripts declared in the definition are validated for form policy (`.cx` may be `aot|vm|hybrid`; `.ps` is VM-only, exactly as the v1.1 schema rules require), bundled with SHA-256 hashes, and recorded in `describe.json`, but their compilation is the CX compiler's job. The generated application talks to the runtime through three adapter entry points — `ui::app::create`, `ui::app::apply_theme`, `ui::app::build`/`run` — which the runtime must provide; this mirrors the upstream project's own documented "runtime boundary" honesty. Everything the tool claims to do, it does; everything it does not do, it says so.

**Chapter 2 — Commands and exit codes.** `lint` is the CI gate: it loads the definition, then runs the full style engine for *every* theme across five interaction states, so a bad declaration hiding in a `:hover` rule or a dark-theme override fails the gate just as loudly as one in the base path. `--strict` promotes warnings (such as a script source not yet present) to errors. `styles` is the styler's inspection surface: it prints the complete computed style of every node — defaults, inheritance, cascade, token substitution, and adaptive adjustments all applied — filterable by `--node`, `--state`, and `--theme`, or dumpable as JSON for diffing in review. `themes` reports each theme's merged token and rule counts so you can see what an `extends` chain actually contributes. `components` prints the built-in catalog and honestly probes plugin directories: a plugin without a `describe.json` sidecar is reported as *capabilities unverified*, never silently trusted. `doctor` probes the host toolchain and searches for the SDK under both names, reporting `cppux` and `ui` independently. `build` emits the project and, unless `--emit-only` is given, configures and compiles it. Exit codes follow the family convention: **0** success, **1** validation, **2** usage, **4** compile/link failure, **10** missing dependency — and this tool never downloads anything; acquisition remains the explicit, authorized concern of the upstream pipeline.

### Part II · The Definition File

**Chapter 3 — Document structure.** The top level carries `apiVersion: cppux/v1`, one of the eleven device `kind`s (`full_desktop`, `kiosk`, `touch_grid`, `embedded`, `signage`, `industrial_hmi`, `greeter`, `dashboard`, `eink`, `widget`, `ai_desktop`), and `metadata` whose `name` becomes the CMake project and executable name and is constrained to lowercase identifiers so it is safe everywhere a filename or target name appears. `target` declares platform, render path (`drm` for the LOWL direct-KMS compositor, `wayland`, `headless`, or `auto`), role (`shell` versus `application`), and the default theme. `runtime.library` expresses the name preference — `auto`, `cppux`, or `ui` — and `paths.sdk` / `paths.plugins` extend the search roots. The component tree lives under `components:`; the `shell:` block is sugar that synthesizes a taskbar node and its items, so simple desktops need almost no tree boilerplate while complex ones retain full control.

**Chapter 4 — Tokens.** Tokens are the single source of design truth, grouped by domain (`color`, `space`, `radius`, `font`, `shadow`, `motion` — the grouping is convention, not enforcement). Any token value may reference another with `{color.primary}`; references resolve recursively with cycle detection (E312) and unknown-reference detection (E310), so a typo in a token name is a build failure, not a silently unstyled control. Shadow tokens may be written as structured maps (`offset_x`, `offset_y`, `blur`, `spread`, `color`) and are serialized into the canonical shadow string during flattening. References also work inside style declarations and even inside shorthands — `font: "600 14px/1.4 {font.ui}"` substitutes before validation, which means the substituted value is held to exactly the same rules as a literal.

**Chapter 5 — Themes and adaptation.** A theme overrides token groups, appends style rules, and carries an `adaptive` block. `extends` forms a chain merged parent-first, with cycles rejected (E313); the effective order is base tokens → each ancestor → the theme itself, and rules concatenate in the same order so theme rules naturally win ties at equal specificity. Theme selection is CLI `--theme` → `target.theme` → `light` if present → first declared. The adaptive block is where accessibility becomes declarative: `font_scale` multiplies pixel font sizes across the whole computed tree; `reduced_motion` strips every transition and animation property from every computed style, honoring vestibular-sensitivity preferences without touching a single rule; `contrast: high` runs a WCAG luminance check on each node's resolved foreground/background pair and, when the ratio falls below 7:1, flips the text color to whichever of black or white contrasts better. These are computed-style transforms, not source edits, so the same definition serves every user.

### Part III · The Styler

**Chapter 6 — Selectors, specificity, and the cascade.** Selectors support element names, `#id`, `.class`, and `:state` compounds joined by descendant combinators (`window #title`, `panel .primary:hover`). Specificity is the familiar triple flattened to an integer — each id weighs 100, each class and state 10, an element name 1 — and ties break by source order, with theme rules ordered after base rules. Inline `style:` on a component instance always wins. The engine computes styles in a root-first traversal so inheritance is real: the inheritable set (color, all font properties, line/letter/word spacing, text alignment and transform, whitespace, direction, cursor, visibility) flows from each parent's *computed* style, meaning a token-substituted, adaptive-scaled color inherits correctly rather than re-resolving. Interaction states are computed as separate passes — `styles --state hover` shows precisely what the runtime should apply on hover, and lint validates all of them. Unknown states are errors (E321); the recognized set is `hover, focus, focus_visible, active, disabled, checked, selected, root, first_child, last_child`, with the structural three derived from the tree automatically.

**Chapter 7 — Units, colors, and shorthands.** Lengths accept `px`, `pt`, `em`, `rem`, `dp`, `vw`, `vh`, and `%`; a bare nonzero number is normalized to pixels so intent is never ambiguous in the emitted tables. Colors accept `#rgb/#rgba/#rrggbb/#rrggbbaa`, `rgb()/rgba()`, `hsl()/hsla()`, thirty-plus named colors, `transparent`, and `currentcolor`. Shorthands expand before validation: `margin`/`padding`/`inset` follow the one-to-four-value clock rule; `border_radius` maps four values to corners; `border` classifies its parts in any order into width/style/color and then fans base values out to all four sides where a side is unset; `font` parses style, weight, size with optional `/line-height`, and family; `background` distinguishes color from image; `flex`, `flex_flow`, and `gap` expand to their longhands; and `transition` parses comma-separated per-property clauses with two time values interpreted as duration then delay. Every expanded longhand is individually validated against the property table, so a malformed shorthand reports the exact offending property (E311/E315) rather than a vague parse failure.

**Chapter 8 — The property groups.** The layout group covers `display` (block/flex/grid/inline/none/contents), positioning with `top/right/bottom/left`, the full flex axis set, grid template columns/rows/areas with placement, sizing with min/max constraints and `aspect_ratio`, overflow per axis, `z_index`, and `box_sizing`. The spacing group is margin and padding per side, percentage-aware, with `auto` legal on margins for centering. The border group provides per-side width/color/style, four corner radii, and a complete outline set with offset. The background group covers color, image (including gradient strings passed through to the runtime), size/position/repeat, and `backdrop_filter` for the acrylic-blur surfaces the LOWL desktops use. The text group is the full typography surface from the font system: family, size, weight (keyword or numeric 100–900), style, line height, letter/word spacing, alignment, decoration, transform, whitespace, overflow ellipsis, and direction. The effects group carries opacity (range-checked 0..1), box and text shadows with inset and spread, filter, blend mode, transform and origin, visibility, cursor, pointer-events, and user-select. The motion group carries the transition longhands and animation name/duration/iteration-count. Defaults are conservative and explicit — 14px Inter at 1.5 line height, near-black ink, transparent backgrounds — so an unstyled tree is still legible, and every default is overridable at any cascade layer.

### Part IV · Components, Runtime, and Build

**Chapter 9 — The component catalog and capability surface.** Eleven device kinds root the tree; containers (`window`, `panel`, `grid`, `flex`, `scroll`, `stack`, `group`) accept children; widgets are leaves with declared capabilities — a button reports `click/hover/focus/key`, a canvas reports `paint/pointer/hit_test`, a window reports the full move/resize/close/focus lifecycle. Tree validation enforces allowed children (a taskbar accepts only its widget set; a list only `list_item`s), required props (`image.src`, `webview.url`, `chart.source`), and globally unique ids, each with a distinct diagnostic. Every instance's id, type, and capabilities land in `describe.json`, which is the same manifest discipline cppux plugins use — the describing engine and the styler speak one contract, so a component generated by `gen_data_component.py` and a widget declared here are verified the same way at load time.

**Chapter 10 — The dual-name runtime: cppux or ui.** Name resolution happens at three independent layers, any one of which suffices. At *tool* time, `resolve_library` probes the SDK roots for `cppux.h`/`ui.h` and `libcppux`/`libui` in preference order (`--lib` → `runtime.library` → auto, cppux first), and passes the discovered root to CMake as `GEN_UI_SDK`. At *CMake* time, `GEN_UI_LIB=cppux|ui|auto` selects which `find_path`/`find_library` names are required, with `REQUIRED` making a missing SDK a hard configure failure — never a silent skip. At *compile* time, the generated `app.cpp` uses `__has_include(<cppux.h>)` then `<ui.h>` and aliases the found namespace to `ui`, so the identical generated source builds against either library on any OS with flags alone — the upstream design rule, extended to the library's name. If neither header exists, the compiler emits an explicit `#error` naming both candidates.

**Chapter 11 — Emission, rebuild, and diagnostics.** A build writes `gen/app.cpp`, the dependency-free `gen/ui_model.hpp` plain structs, `gen/ui_theme.cpp` (tokens and every cascade rule as data), `gen/ui_tree.cpp` (the component tree as nested constructors), `CMakeLists.txt`, `build.sh`/`build.bat`, bundled scripts under `resources/scripts/`, `describe.json`, `styles.resolved.json` (the base-state computed styles for review), and `manifest.json` with a SHA-256 per emitted file. Once emitted, the tree rebuilds with CMake alone — no Python, no network. Diagnostics are stable and grouped: **E0xx** schema, **E2xx** target/runtime, **E3xx** styles/tokens/selectors/scripts-policy, **E4xx** components/scripts-bundling/plugins, **E9xx** dependencies, with **W** warnings promotable via `--strict`. Missing native dependencies print an actionable E920 list and exit 10; the tool never fetches them itself.

**Chapter 12 — Quick start.** `python gen_desktop.py schema > device.yaml`, then `lint device.yaml --strict`, then `styles device.yaml --theme dark --state hover` to inspect the styler's decisions, then `build device.yaml --out out --emit-only` to produce the project, and finally `build device.yaml --sdk ../cppux-native` (or `../ui-native`) for the native binary. `doctor` at any point tells you exactly which of the two runtime names is present on your machine.

---

Next step when you're ready: wire this styler's `describe.json` + `styles.resolved.json` into `gen_kernel`'s S8 desktop handoff, and add the `gen_data_component` plugin bridge so `import "lib:vault"` resolves through the same capability probe.

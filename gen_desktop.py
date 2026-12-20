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


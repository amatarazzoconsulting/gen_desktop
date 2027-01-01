"""Import model + resolution. Missing components are fatal unless downloadable."""
from __future__ import annotations
from dataclasses import dataclass, field
from pathlib import Path
from .cx import ast as A
from .errors import CppuxError
from .paths import find_in
from . import deps
from .libs import CATALOG


@dataclass
class ImportSpec:
    name: str; source: str; kind: str
    options: dict = field(default_factory=dict)
    signatures: list = field(default_factory=list)
    resolved: Path | None = None
    sha256: str = ""


def classify(source):
    if source.startswith("lib::"): return "builtin"
    if source.startswith("lib:"): return "lib"
    if source.startswith(("https://","http://")): return "url"
    if source.startswith("material:"): return "material"
    if source.startswith("image:"): return "image"
    if source.startswith("wav:"): return "wav"
    if source.startswith("application:"): return "application"
    ext = Path(source).suffix.lower()
    if ext in (".so",".dll",".dylib"): return "lib"
    if ext in (".png",".jpg",".jpeg",".svg",".bmp"): return "image"
    if ext == ".wav": return "wav"
    if ext == ".ps": return "application"
    if ext in (".cxpkg",".zip",".tar",".gz"): return "url"
    return "lib"


def collect(stmts):
    return [ImportSpec(st.name, st.source, classify(st.source), st.options, st.signatures,
                       str(st.options.get("sha256","")))
            for st in stmts if isinstance(st, A.Import)]


def dedupe(specs):
    seen, out = set(), []
    for s in specs:
        if s.name in seen: continue
        seen.add(s.name); out.append(s)
    return out


def check_platform(specs, platform, report):
    for s in specs:
        if s.kind != "builtin": continue
        lib = CATALOG.get(s.source.split("::",1)[1])
        if lib and platform not in lib.platforms:
            report.error("E161", f"library '{lib.name}' has no backend on {platform}")


def resolve_local(spec, search, base, args=None, log=None, repos=None):
    if spec.kind == "lib":
        name = spec.source[4:] if spec.source.startswith("lib:") else spec.source
        found = find_in(name, search, (".so",".dll",".dylib"))
        if not found and args is not None and deps.allowed(name, args):
            url = (repos or {}).get(name)
            if not url:
                d = getattr(args, "download", {}) or {}
                url = d.get(name) if isinstance(d.get(name), str) else None
            if url:
                spec.source = url; spec.kind = "url"; return spec
            raise CppuxError("E925", f"no download source for component '{name}'; "
                                     f"use --download {name}=URL", 7)
        if not found:
            raise CppuxError("E401", f"component '{name}' not found in {[str(p) for p in search]}\n"
                                     f"  supply it, or re-run with --download {name}=URL", 7)
        spec.resolved = found
    elif spec.kind in ("image","wav","application"):
        raw = spec.source.split(":",1)[1]
        p = (base / raw).resolve()
        if not p.is_file(): raise CppuxError("E410", f"asset '{raw}' not found at {p}", 6)
        spec.resolved = p
    return spec

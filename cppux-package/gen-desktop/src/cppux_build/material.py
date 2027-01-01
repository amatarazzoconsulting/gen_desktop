"""Material icons: pinned fetch, cache, offline fallback, license notice."""
from __future__ import annotations
import urllib.request
from pathlib import Path
from .errors import CppuxError

PINNED_TAG = "v1.0.0"
LICENSE = "Apache-2.0"
RAW = "https://raw.githubusercontent.com/google/material-design-icons/{tag}/src/{name}/materialicons{style}/24px.svg"
STYLE_DIR = {"filled":"","outlined":"_outlined","rounded":"_round","sharp":"_sharp"}
FALLBACK = {
 "wifi":"M12 21l3.5-4.5a4.5 4.5 0 0 0-7 0L12 21zM12 3C7 3 2.7 5 0 8l2 2.5C4.5 8 8 6.5 12 6.5S19.5 8 22 10.5L24 8C21.3 5 17 3 12 3z",
 "apps":"M4 4h4v4H4zM10 4h4v4h-4zM16 4h4v4h-4zM4 10h4v4H4zM10 10h4v4h-4zM16 10h4v4h-4zM4 16h4v4H4zM10 16h4v4h-4zM16 16h4v4h-4z",
 "search":"M15.5 14h-.8l-.3-.3a6.5 6.5 0 1 0-.7.7l.3.3v.8l5 5 1.5-1.5-5-5zm-6 0a4.5 4.5 0 1 1 0-9 4.5 4.5 0 0 1 0 9z",
 "check":"M9 16.2l-3.5-3.5L4 14.2 9 19.2 20 8.2l-1.5-1.5z",
 "warning":"M1 21h22L12 2 1 21zm12-3h-2v-2h2v2zm0-4h-2v-4h2v4z",
 "refresh":"M17.65 6.35A8 8 0 1 0 19.73 14h-2.08A6 6 0 1 1 12 6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z",
 "clock":"M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20zm1 10.4V6h-2v7.6l5.2 3.1 1-1.7-4.2-2.6z",
 "calendar":"M7 2v2H5a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2V6a2 2 0 0 0-2-2h-2V2h-2v2H9V2H7zm-2 8h14v10H5V10z",
 "phone":"M6.6 10.8a15 15 0 0 0 6.6 6.6l2.2-2.2a1 1 0 0 1 1-.25 11 11 0 0 0 3.5.56 1 1 0 0 1 1 1V20a1 1 0 0 1-1 1A17 17 0 0 1 3 4a1 1 0 0 1 1-1h3.5a1 1 0 0 1 1 1 11 11 0 0 0 .56 3.5 1 1 0 0 1-.25 1z",
 "battery":"M15 4h-2V2h-2v2H9a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h6a2 2 0 0 0 2-2V6a2 2 0 0 0-2-2z",
 "signal":"M2 22h4V10H2zM9 22h4V4H9zM16 22h4V14h-4z",
 "mic":"M12 14a3 3 0 0 0 3-3V5a3 3 0 0 0-6 0v6a3 3 0 0 0 3 3zm5-3a5 5 0 0 1-10 0H5a7 7 0 0 0 6 6.92V21h2v-3.08A7 7 0 0 0 19 11z",
}


def fetch_svg(name, style, cache: Path, offline, tag):
    d = cache / "material" / tag / style; d.mkdir(parents=True, exist_ok=True)
    f = d / f"{name}.svg"
    if f.is_file(): return f.read_text()
    if offline:
        if name in FALLBACK: return _wrap(FALLBACK[name])
        raise CppuxError("E432", f"icon '{name}' not cached (offline)", 6)
    url = RAW.format(tag=tag, name=name, style=STYLE_DIR.get(style,""))
    try:
        with urllib.request.urlopen(url, timeout=30) as r: svg = r.read().decode()
        f.write_text(svg); return svg
    except Exception:
        if name in FALLBACK: return _wrap(FALLBACK[name])
        raise CppuxError("E410", f"icon '{name}' unavailable; supply it or enable --download", 6)


def notice(res: Path, tag):
    (res / "NOTICE").write_text(
        "Material Design Icons\n"
        f"Source: google/material-design-icons {tag}\n"
        f"License: {LICENSE}\n"
        "https://www.apache.org/licenses/LICENSE-2.0\n")


def _wrap(d): return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="{d}"/></svg>'

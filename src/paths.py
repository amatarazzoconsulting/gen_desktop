"""Path resolution: CLI > board > config > defaults."""
from __future__ import annotations
from pathlib import Path


def expand(p, base: Path) -> Path:
    pp = Path(str(p)).expanduser()
    return pp if pp.is_absolute() else (base / pp).resolve()


def resolve_search_paths(cli_paths, cfg_paths, base):
    return [expand(p, base) for p in (cli_paths or cfg_paths)]


def find_in(name, search, exts=()):
    for d in search:
        c = d / name
        if c.is_file(): return c
        for e in exts:
            c = d / (name + e)
            if c.is_file(): return c
    return None


def runtime_path_ok(p: str) -> bool:
    return p.startswith("@exe") or Path(p).is_absolute()

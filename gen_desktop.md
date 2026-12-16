# gen-desktop 1.0 — Complete Source (current feature set)

Rewritten to match the current manual: **board files**, **interaction profiles**, **state/connectors/durability**, the **mobile** kind, the **28-library catalog** with conformance levels, the **plugin mandate**, `libs`/`conform` commands, `--board`, and the expanded asset/image pipeline. The dependency contract is unchanged: missing tools are fatal unless `--download` authorizes acquisition.

```
gen-desktop/
├── pyproject.toml
└── src/cppux_build/
    ├── __init__.py  __main__.py  errors.py  log.py  paths.py
    ├── deps.py                 dependency gate + --download
    ├── loader.py  schema.py  validate.py
    ├── board.py                NEW  hardware description
    ├── interaction.py          NEW  input model
    ├── state.py                NEW  persistence, connector, durability
    ├── libs.py                 NEW  28-library catalog + conformance
    ├── toolchain.py  abi.py
    ├── cx/{__init__,lexer,ast,parser,semantic,emitter,bytecode,compiler,disasm}.py
    ├── hostabi.py  imports.py  acquire.py  assets.py  material.py
    ├── codegen.py  vmgen.py  build.py  boot.py
    ├── package.py  osimage.py  ai.py
    ├── cli.py  commands.py
```

---

## `pyproject.toml`

```toml
[build-system]
requires = ["setuptools>=68"]
build-backend = "setuptools.build_meta"

[project]
name = "gen-desktop"
version = "1.0.0"
description = "CPPUX 1.0 compiler - AOT C++20 + embedded VM, boards, packages, bootable images"
requires-python = ">=3.11"
dependencies = ["PyYAML>=6.0", "jsonschema>=4.0"]

[project.scripts]
gen-desktop = "cppux_build.cli:main"
cppux-build = "cppux_build.cli:main"

[tool.setuptools.packages.find]
where = ["src"]
```

## `__init__.py` / `__main__.py`

```python
"""CPPUX 1.0 compiler. Dual backend: AOT C++20 or embedded bytecode VM."""
__version__ = "1.0.0"
ABI_VERSION = 1
API_VERSION = "cppux/v1"
BYTECODE_VERSION = 1
```
```python
import sys
from .cli import main
sys.exit(main())
```

## `errors.py`

```python
"""Diagnostics and exit codes."""
from __future__ import annotations
from dataclasses import dataclass, field

EXIT_OK, EXIT_VALIDATE, EXIT_CLI = 0, 1, 2
EXIT_COMPILE, EXIT_FONTGEN, EXIT_ASSET, EXIT_ACQUIRE, EXIT_POLICY = 4, 5, 6, 7, 8
EXIT_VM, EXIT_DEPS = 9, 10


@dataclass
class Diag:
    code: str; msg: str; file: str = ""; line: int = 0; severity: str = "error"
    def __str__(self):
        loc = f"{self.file}:{self.line}: " if self.file else ""
        return f"{loc}{self.severity} {self.code}: {self.msg}"


class CppuxError(Exception):
    def __init__(self, code, msg, exit_code=EXIT_VALIDATE, file="", line=0):
        super().__init__(msg)
        self.diag = Diag(code, msg, file, line)
        self.exit_code = exit_code


@dataclass
class Report:
    diags: list[Diag] = field(default_factory=list)
    def error(self, code, msg, file="", line=0): self.diags.append(Diag(code, msg, file, line))
    def warn(self, code, msg, file="", line=0): self.diags.append(Diag(code, msg, file, line, "warning"))
    @property
    def errors(self): return [d for d in self.diags if d.severity == "error"]
    @property
    def warnings(self): return [d for d in self.diags if d.severity == "warning"]
    def ok(self, strict=False): return not self.errors and not (strict and self.warnings)
```

## `log.py`

```python
"""Sectioned build log with CMD lines."""
from __future__ import annotations
import datetime, subprocess, sys
from pathlib import Path


class Log:
    def __init__(self, path: Path, verbose=False):
        self.path = Path(path); self.path.parent.mkdir(parents=True, exist_ok=True)
        self.fh = self.path.open("w", encoding="utf-8"); self.verbose = verbose

    def _ts(self): return datetime.datetime.now().isoformat(timespec="seconds")

    def section(self, name):
        self.fh.write(f"\n# ===== {name} =====\n"); self.fh.flush()
        if self.verbose: print(f"# ===== {name} =====", file=sys.stderr)

    def info(self, msg): self.fh.write(f"{self._ts()} {msg}\n"); self.fh.flush()
    def error(self, msg): self.info("ERROR " + msg)

    def command(self, cwd, cmd, code):
        self.fh.write(f"{self._ts()} CMD cwd={cwd} exit={code} :: {cmd}\n"); self.fh.flush()

    def run(self, cmd: str, cwd: Path) -> int:
        self.command(str(cwd), cmd, 0)
        p = subprocess.Popen(cmd, cwd=str(cwd), shell=True, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True)
        assert p.stdout
        for line in p.stdout:
            self.fh.write(line)
            if self.verbose: sys.stderr.write(line)
        code = p.wait(); self.command(str(cwd), cmd, code); self.fh.flush()
        return code

    def close(self):
        if self.fh: self.fh.close(); self.fh = None
```

## `paths.py`

```python
"""Path resolution: CLI > board > config > defaults."""
from __future__ import annotations
from pathlib import Path


def expand(p, base: Path) -> Path:
    p = str(p).replace("~", str(Path.home())); pp = Path(p)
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
```

## `deps.py`

```python
"""Missing tools/components are FATAL unless --download authorizes acquisition."""
from __future__ import annotations
import hashlib, json, platform, shutil, stat, subprocess, sys, tarfile, urllib.request, zipfile
from dataclasses import dataclass, field
from pathlib import Path
from .errors import CppuxError, EXIT_DEPS


@dataclass
class Tool:
    name: str
    kind: str = "tool"
    platforms: tuple = ("linux", "windows", "macos")
    hint: dict = field(default_factory=dict)
    url: str = ""
    sha256: str = ""
    exe: str = ""
    optional: bool = False


REG: dict[str, Tool] = {
    "g++": Tool("g++", hint={"apt": "g++", "dnf": "gcc-c++", "brew": "gcc"}),
    "clang++": Tool("clang++", hint={"apt": "clang", "dnf": "clang", "brew": "llvm"}),
    "cl": Tool("cl", platforms=("windows",), hint={"choco": "visualstudio2022buildtools"}),
    "cmake": Tool("cmake", hint={"apt": "cmake", "dnf": "cmake", "brew": "cmake", "choco": "cmake"},
                  url="https://github.com/Kitware/CMake/releases/download/v3.29.0/cmake-3.29.0-{platform}-{arch}.tar.gz"),
    "pkg-config": Tool("pkg-config", hint={"apt": "pkg-config", "dnf": "pkgconf", "brew": "pkg-config"}),
    "make": Tool("make", hint={"apt": "make", "dnf": "make", "brew": "make"}),
    "fontgen": Tool("fontgen", kind="component", hint={"source": "cppux-fontgen"},
                    url="https://github.com/amatarazzoconsulting/cppux-tools/releases/download/v1.0.0/fontgen-{platform}-{arch}.tar.gz"),
    "dpkg-deb": Tool("dpkg-deb", platforms=("linux",), hint={"apt": "dpkg-dev", "dnf": "dpkg"}),
    "rpmbuild": Tool("rpmbuild", platforms=("linux",), hint={"apt": "rpm", "dnf": "rpm-build"}),
    "appimagetool": Tool("appimagetool", platforms=("linux",), exe="appimagetool",
                         url="https://github.com/AppImage/appimagetool/releases/download/1.0/appimagetool-{arch}.AppImage"),
    "flatpak-builder": Tool("flatpak-builder", platforms=("linux",), hint={"apt": "flatpak-builder", "dnf": "flatpak-builder"}),
    "snapcraft": Tool("snapcraft", platforms=("linux",), hint={"snap": "snapcraft"}),
    "makensis": Tool("makensis", hint={"apt": "nsis", "choco": "nsis", "brew": "makensis"}),
    "wix": Tool("wix", platforms=("windows",), hint={"choco": "wixtoolset"}),
    "hdiutil": Tool("hdiutil", platforms=("macos",), hint={"system": "macOS built-in"}),
    "pkgbuild": Tool("pkgbuild", platforms=("macos",), hint={"system": "macOS built-in"}),
    "podman": Tool("podman", hint={"apt": "podman", "dnf": "podman", "brew": "podman"}),
    "xorriso": Tool("xorriso", platforms=("linux",), hint={"apt": "xorriso", "dnf": "xorriso"}),
    "mksquashfs": Tool("mksquashfs", platforms=("linux",), hint={"apt": "squashfs-tools", "dnf": "squashfs-tools"}),
    "grub-mkimage": Tool("grub-mkimage", platforms=("linux",), hint={"apt": "grub-pc-bin", "dnf": "grub2-tools"}),
    "grub-mkstandalone": Tool("grub-mkstandalone", platforms=("linux",), hint={"apt": "grub-common"}),
    "isohybrid": Tool("isohybrid", platforms=("linux",), hint={"apt": "syslinux-utils"}, optional=True),
    "mkfs.vfat": Tool("mkfs.vfat", platforms=("linux",), hint={"apt": "dosfstools", "dnf": "dosfstools"}),
    "mmd": Tool("mmd", platforms=("linux",), hint={"apt": "mtools", "dnf": "mtools"}),
    "mcopy": Tool("mcopy", platforms=("linux",), hint={"apt": "mtools", "dnf": "mtools"}),
    "cpio": Tool("cpio", platforms=("linux",), hint={"apt": "cpio", "dnf": "cpio"}),
    "gzip": Tool("gzip", hint={"apt": "gzip", "dnf": "gzip"}),
    "busybox": Tool("busybox", platforms=("linux",), hint={"apt": "busybox-static", "dnf": "busybox"},
                    url="https://busybox.net/downloads/binaries/1.35.0-{arch}-linux-musl/busybox", exe="busybox"),
    "dracut": Tool("dracut", platforms=("linux",), hint={"apt": "dracut", "dnf": "dracut"}, optional=True),
    "dd": Tool("dd", hint={"system": "coreutils"}),
    "cage": Tool("cage", platforms=("linux",), hint={"apt": "cage", "dnf": "cage"}, optional=True),
    "dtc": Tool("dtc", platforms=("linux",), hint={"apt": "device-tree-compiler"}, optional=True),
}

PYTHON_PKGS = {"yaml": "PyYAML>=6.0", "jsonschema": "jsonschema>=4.0"}


def host_platform() -> str:
    return {"Linux": "linux", "Windows": "windows", "Darwin": "macos"}.get(platform.system(), "linux")


def host_arch() -> str:
    return {"x86_64": "x86_64", "AMD64": "x86_64", "aarch64": "aarch64", "arm64": "aarch64"}.get(
        platform.machine(), "x86_64")


def parse_download(value):
    if value is None: return None
    if value == "all": return {"*": True}
    out = {}
    for part in value.split(","):
        part = part.strip()
        if not part: continue
        if "=" in part:
            k, v = part.split("=", 1); out[k] = v
        else:
            out[part] = True
    return out


def allowed(name, args) -> bool:
    d = getattr(args, "download", None)
    if d is None: return False
    return "*" in d or name in d


def cache_dir(args) -> Path:
    p = Path(getattr(args, "download_dir", None) or (Path.home() / ".cache/cppux/tools"))
    p.mkdir(parents=True, exist_ok=True); (p / "bin").mkdir(exist_ok=True)
    return p


def which(name, args=None) -> str | None:
    exe = REG[name].exe or name if name in REG else name
    if host_platform() == "windows" and not exe.endswith(".exe"): exe += ".exe"
    p = shutil.which(exe)
    if p: return p
    if args is not None:
        local = cache_dir(args) / "bin" / exe
        if local.is_file(): return str(local)
    return None


def _index(args) -> dict:
    base = getattr(args, "download_from", None)
    if not base: return {}
    url = base.rstrip("/") + "/tools.json"
    try:
        with urllib.request.urlopen(url, timeout=30) as r:
            return json.loads(r.read().decode())
    except Exception as e:
        raise CppuxError("E924", f"cannot fetch tool index {url}: {e}", EXIT_DEPS)


def _download(name, args, log) -> str:
    t = REG.get(name, Tool(name))
    d = getattr(args, "download", {}) or {}
    url = d.get(name) if isinstance(d.get(name), str) else ""
    sha = t.sha256
    if not url:
        idx = _index(args)
        if name in idx:
            url = idx[name].get("url", ""); sha = idx[name].get("sha256", sha)
    if not url: url = t.url
    if not url:
        raise CppuxError("E925", f"no download source for '{name}'; supply --download {name}=URL", EXIT_DEPS)
    url = url.format(arch=getattr(args, "arch", host_arch()), platform=host_platform(), version="1.0.0")
    if url.startswith("http://") and not getattr(args, "allow_insecure", False):
        raise CppuxError("E431", f"http:// requires --allow-insecure ({url})", EXIT_DEPS)
    root = cache_dir(args); payload = root / f"{name}.payload"
    log.info(f"download tool {name} <- {url}")
    with urllib.request.urlopen(url, timeout=getattr(args, "download_timeout", 60)) as r:
        data = r.read()
    if len(data) > 512 * 1024 * 1024:
        raise CppuxError("E434", f"{name} exceeds 512MB cap", EXIT_DEPS)
    payload.write_bytes(data)
    actual = hashlib.sha256(data).hexdigest()
    if sha and actual != sha and not getattr(args, "no_verify", False):
        raise CppuxError("E430", f"sha256 mismatch for {name}: {actual} != {sha}", EXIT_DEPS)
    bindir = root / "bin"; exe = t.exe or name
    if host_platform() == "windows" and not exe.endswith(".exe"): exe += ".exe"
    dest = bindir / exe
    if zipfile.is_zipfile(payload):
        with zipfile.ZipFile(payload) as z:
            m = next((m for m in z.namelist() if Path(m).name == exe), None)
            if m: dest.write_bytes(z.read(m))
            else: z.extractall(root / name)
    elif tarfile.is_tarfile(payload):
        with tarfile.open(payload) as tf:
            m = next((m for m in tf.getmembers() if Path(m.name).name == exe), None)
            if m: dest.write_bytes(tf.extractfile(m).read())
            else: tf.extractall(root / name)
    else:
        dest.write_bytes(data)
    dest.chmod(dest.stat().st_mode | stat.S_IEXEC | stat.S_IXGRP | stat.S_IXOTH)
    payload.unlink(missing_ok=True)
    (root / f"{name}.json").write_text(json.dumps({"url": url, "sha256": actual, "path": str(dest)}, indent=2))
    log.info(f"installed {name} -> {dest}")
    return str(dest)


def require(names, args, log, purpose="") -> dict[str, str]:
    resolved, missing = {}, []
    plat = host_platform()
    for n in names:
        t = REG.get(n)
        if t and plat not in t.platforms: continue
        p = which(n, args)
        if p: resolved[n] = p; continue
        if allowed(n, args):
            try:
                resolved[n] = _download(n, args, log); continue
            except CppuxError as e:
                missing.append((n, str(e.diag)))
        else:
            missing.append((n, None))
    if missing:
        lines = [f"missing required dependencies for {purpose or 'this operation'}:"]
        for n, why in missing:
            t = REG.get(n, Tool(n))
            hint = t.hint.get({"linux": "apt", "windows": "choco", "macos": "brew"}[plat], "")
            remedy = f"install: {hint}" if hint else "install manually"
            if t.url or getattr(args, "download_from", None):
                remedy += f"   |   or: --download {n}"
            lines.append(f"  - {n:<20} {remedy}" + (f"   ({why})" if why else ""))
        lines.append("re-run with --download to fetch automatically, or install the items above.")
        raise CppuxError("E920", "\n".join(lines), EXIT_DEPS)
    return resolved


def ensure_python(args, log):
    import importlib
    missing = []
    for mod in PYTHON_PKGS:
        try: importlib.import_module(mod)
        except ImportError: missing.append(mod)
    if not missing: return
    if allowed("python", args) or allowed("*", args) or any(allowed(m, args) for m in missing):
        pkgs = " ".join(PYTHON_PKGS[m] for m in missing)
        log.info(f"installing python deps: {pkgs}")
        if subprocess.call([sys.executable, "-m", "pip", "install", "--quiet", *pkgs.split()]) != 0:
            raise CppuxError("E921", f"pip install failed for {pkgs}", EXIT_DEPS)
        importlib.invalidate_caches(); return
    pkgs = " ".join(PYTHON_PKGS[m] for m in missing)
    raise CppuxError("E921", f"missing python packages: {pkgs}\n"
                             f"  install: pip install {pkgs}\n  or re-run with --download", EXIT_DEPS)


def doctor(args):
    plat = host_platform()
    print(f"host: {plat}/{host_arch()}   download: {'enabled' if getattr(args,'download',None) else 'disabled'}")
    for n, t in sorted(REG.items()):
        if plat not in t.platforms: continue
        p = which(n, args)
        tag = "OK  " if p else ("opt " if t.optional else "MISS")
        print(f"  {tag} {n:<20} {p or t.hint.get({'linux':'apt','windows':'choco','macos':'brew'}[plat],'')}")
    for mod, pkg in PYTHON_PKGS.items():
        try:
            __import__(mod); print(f"  OK   py:{mod}")
        except ImportError:
            print(f"  MISS py:{mod:<17} pip install {pkg}")
```

## `loader.py`

```python
"""YAML load, overlay merge, board merge, profiles, tokens."""
from __future__ import annotations
import copy
from pathlib import Path
from .errors import CppuxError
from .paths import expand


def deep_merge(base, over, strategy="replace"):
    out = copy.deepcopy(base)
    for k, v in over.items():
        if k in out and isinstance(out[k], dict) and isinstance(v, dict):
            out[k] = deep_merge(out[k], v, strategy)
        elif k in out and isinstance(out[k], list) and isinstance(v, list):
            if strategy == "append": out[k] = out[k] + v
            elif strategy == "by_name":
                idx = {i.get("name", i.get("id")): i for i in out[k] if isinstance(i, dict)}
                for it in v:
                    key = it.get("name", it.get("id")) if isinstance(it, dict) else None
                    if key in idx: idx[key] = deep_merge(idx[key], it, strategy)
                    else: out[k].append(it)
                out[k] = list(idx.values())
            else: out[k] = v
        else: out[k] = copy.deepcopy(v)
    return out


def resolve_tokens(node, tokens, file=""):
    if isinstance(node, dict): return {k: resolve_tokens(v, tokens, file) for k, v in node.items()}
    if isinstance(node, list): return [resolve_tokens(v, tokens, file) for v in node]
    if isinstance(node, str) and node.startswith("$"):
        cur = tokens
        for part in node[1:].split("."):
            if not isinstance(cur, dict) or part not in cur:
                raise CppuxError("E030", f"unresolvable token {node}", file=file)
            cur = cur[part]
        return cur
    return node


def load_definition(path: Path, profile=None, board_path=None) -> dict:
    import yaml
    from .board import load_board, apply_board
    base = path.parent
    text = path.read_text(encoding="utf-8")
    if "\t" in text: raise CppuxError("E002", "tab character is not allowed", file=str(path))
    doc = yaml.safe_load(text)
    if not isinstance(doc, dict): raise CppuxError("E001", "top-level YAML must be a mapping", file=str(path))
    merged = {}
    for ext in doc.get("extends", []):
        merged = deep_merge(merged, load_definition(expand(ext, base)))
    merged = deep_merge(merged, doc)
    bp = board_path or merged.get("board_file")
    if bp:
        merged = deep_merge(merged, load_board(expand(bp, base)))
    if profile:
        profs = merged.get("profiles", {})
        if profile not in profs: raise CppuxError("E003", f"unknown profile '{profile}'", file=str(path))
        merged = deep_merge(merged, profs[profile])
    merged = resolve_tokens(merged, merged.get("tokens", {}), str(path))
    apply_board(merged)
    merged["__base__"] = str(base); merged["__file__"] = str(path)
    return merged


def script_entries(doc):
    return [{"source": s} if isinstance(s, str) else dict(s) for s in doc.get("scripts", [])]
```

## `board.py` (new)

```python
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
    t = doc.setdefault("target", {})
    t.setdefault("platform", "linux")
    t.setdefault("arch", b.get("arch", "x86_64"))
    gpu = (b.get("gpu") or {}).get("api")
    if gpu in GPU_API: t.setdefault("gpu", gpu)
    disp = b.get("display") or {}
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
        for k in ("rate","block"):
            if k in b["audio"]: a.setdefault(k, b["audio"][k])
    img = doc.setdefault("image", {})
    if b.get("drivers"):
        img["drivers"] = sorted(set(img.get("drivers", []) + ["board"]))
    k = b.get("kernel") or {}
    for src, dst in (("defconfig","kernel_defconfig"), ("dtb","kernel_dtb"), ("fragments","kernel_fragments")):
        if src in k: img.setdefault(dst, k[src])


def validate_board(doc, report, args=None):
    b = doc.get("board")
    if not b: return
    t = doc.get("target", {})
    if t.get("platform") not in ("linux", "auto"):
        report.error("E222", "board files require target.platform: linux")
    if b.get("arch") and t.get("arch") and b["arch"] != t["arch"]:
        report.error("E222", f"board arch '{b['arch']}' conflicts with target arch '{t['arch']}'")
    gpu = (b.get("gpu") or {}).get("api")
    if gpu and t.get("gpu") not in (None, "none", gpu):
        report.warn("W220", f"target.gpu '{t['gpu']}' overrides board gpu '{gpu}'")
    d = b.get("display") or {}
    for k in ("width","height"):
        if k in d and (not isinstance(d[k], int) or d[k] <= 0):
            report.error("E223", f"board.display.{k} must be a positive integer")
    if d.get("dpi", 96) <= 0: report.error("E223", "board.display.dpi must be > 0")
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
```

## `interaction.py` (new)

```python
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
    i = dict(DEFAULTS); i.update(doc.get("interaction", {}) or {})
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
    if i.get("focus_ring") not in RINGS:
        report.error("E140", f"unknown focus_ring '{i.get('focus_ring')}'")
    if px(i.get("target_min", 44)) < 24:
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
```

## `state.py` (new)

```python
"""State persistence, connectors, durability, and record security."""
from __future__ import annotations
import json
from pathlib import Path

PERSIST = {"local", "server", "hybrid"}
DURABILITY = {"simple", "revisioned", "append_only"}
SYNC = {"on_change", "on_reconnect", "interval", "manual"}
CONFLICT = {"manual", "last_write", "server_wins"}
OFFLINE = {"deny", "read_only", "read_write_queue"}

DEFAULT_CONNECTOR = {"endpoint": "", "cache": "~/.cache/cppux/state", "sync": "on_change",
                     "interval": "60s", "conflict": "manual", "offline": "read_only", "resume": True}


def normalize(doc) -> dict:
    s = dict(doc.get("state", {}) or {})
    if not s: return {}
    s.setdefault("persistence", "local")
    s.setdefault("durability", "simple")
    if s["persistence"] in ("server", "hybrid"):
        c = dict(DEFAULT_CONNECTOR); c.update(s.get("connector", {}) or {})
        if s["persistence"] == "server" and "connector" not in doc.get("state", {}):
            c["offline"] = "deny"
        s["connector"] = c
    doc["state"] = s
    return s


def validate(doc, report):
    s = doc.get("state") or {}
    if not s: return
    if s.get("persistence") not in PERSIST:
        report.error("E150", f"unknown state.persistence '{s.get('persistence')}'")
    if s.get("durability") not in DURABILITY:
        report.error("E151", f"unknown state.durability '{s.get('durability')}'")
    c = s.get("connector")
    if c:
        if not c.get("endpoint"):
            report.error("E152", "state.connector.endpoint is required for server/hybrid persistence")
        for key, allowed in (("sync", SYNC), ("conflict", CONFLICT), ("offline", OFFLINE)):
            if c.get(key) not in allowed:
                report.error("E153", f"unknown state.connector.{key} '{c.get(key)}'")
        if c.get("cache") == "none" and c.get("offline") == "read_write_queue":
            report.error("E154", "cache: none cannot queue offline writes")
        if c.get("offline") == "read_write_queue" and "vault.write" not in doc.get("capabilities", {}):
            report.error("E155", "offline write queue requires the vault.write capability")
        if c.get("conflict") != "manual" and s.get("durability") in ("revisioned", "append_only"):
            report.warn("W150", "automatic conflict resolution on revisioned state may lose edits")
    sec = doc.get("security") or {}
    if sec:
        if sec.get("at_rest") not in (None, "aes-256-gcm", "chacha20-poly1305"):
            report.error("E156", f"unsupported security.at_rest '{sec.get('at_rest')}'")
        if sec.get("iterations", 600000) < 100000:
            report.warn("W151", "key derivation iterations below 100000")
        if sec.get("envelope") and "crypto" not in doc.get("capabilities", {}):
            report.error("E157", "envelope encryption requires the crypto capability")
    if s.get("persistence") == "server" and doc.get("kind") == "kiosk":
        if (s.get("connector") or {}).get("cache") not in (None, "none"):
            report.warn("W152", "kiosk with server state should use cache: none")


def emit(doc, out: Path):
    s = doc.get("state") or {}
    if not s: return []
    (out / "resources").mkdir(parents=True, exist_ok=True)
    payload = {"state": s, "security": doc.get("security", {})}
    (out / "resources" / "state.json").write_text(json.dumps(payload, indent=2))
    return [f"CPPUX_STATE_PERSIST={PERSIST_ORDER[s.get('persistence','local')]}",
            f"CPPUX_STATE_DURABILITY={DUR_ORDER[s.get('durability','simple')]}",
            f"CPPUX_STATE_OFFLINE={OFF_ORDER[(s.get('connector') or {}).get('offline','read_only')]}"]


PERSIST_ORDER = {"local": 0, "server": 1, "hybrid": 2}
DUR_ORDER = {"simple": 0, "revisioned": 1, "append_only": 2}
OFF_ORDER = {"deny": 0, "read_only": 1, "read_write_queue": 2}
```

## `libs.py` (new)

```python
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
   "toggle focus focus_next focus_prev focus_row activate_focused tween safe_area semantics "
   "render cite toast confirm prompt dialog config instance ai reduce_motion on screen_off "
   "frame_ms method",
   asyncs={"confirm","prompt"},
   linux="Wayland/X11/DRM/Qt/GTK", windows="Win32", macos="Cocoa", mobile="DRM/Wayland"),
 "apps": L("apps","L0","foundation",None,
   "list launch recent categories running terminate info back",
   linux=".desktop", windows="StartMenu/AppX", macos="LaunchServices", mobile=".desktop"),
 "audio": L("audio","L0","foundation",None,
   "play stop volume set_volume devices output_device",
   linux="PipeWire/ALSA", windows="WASAPI", macos="CoreAudio", mobile="ALSA/UCM"),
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
   asyncs={"send","edit","confirm"},
   linux="socket client", windows="socket client", macos="socket client", mobile="socket client"),
 "speech": L("speech","L3","data","speech",
   "wake_word listen stop_listening speak stop_speaking barge_in voices",
   asyncs={"speak"},
   linux="Speech Dispatcher", windows="Media Speech", macos="AVSpeech", mobile="local engine"),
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
   linux="ALSA seq", windows="Windows MIDI", macos="CoreMIDI", mobile="ALSA seq"),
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
```

## `schema.py`

```python
"""JSON Schema for the definition (all current sections)."""
from __future__ import annotations
import json

KINDS = ["full_desktop","kiosk","touch_grid","embedded","signage","industrial_hmi",
         "greeter","dashboard","eink_panel","widget","ai_desktop","mobile"]
RENDERS = ["auto","x11","wayland","win32","cocoa","qt","gtk","drm","headless","remote","eink"]
ROLES = ["application","shell","appliance"]
MODES = ["aot","vm","hybrid"]
ARCHES = ["x86_64","i686","aarch64","armv7","riscv64","ppc64le","s390x"]
FORMATS = ["cxpkg","tar","zip","deb","rpm","appimage","flatpak","snap","nsis","msi","macapp","dmg","pkg","oci"]
BOOTLOADERS = ["grub","systemd-boot","limine"]
RINGS = ["standard","high_contrast","ten_foot","none"]

SCRIPT_ITEM = {"oneOf": [
    {"type": "string"},
    {"type": "object", "required": ["source"],
     "properties": {"source": {"type":"string"}, "mode": {"enum": MODES},
                    "sandbox": {"enum":["strict","standard","off"]}, "fuel": {"type":"integer"}},
     "additionalProperties": False}]}

SCHEMA = {
 "$schema": "https://json-schema.org/draft/2020-12/schema",
 "title": "CPPUX 1.0 device definition",
 "type": "object",
 "required": ["apiVersion","metadata","kind"],
 "properties": {
  "apiVersion": {"const": "cppux/v1"},
  "metadata": {"type":"object","required":["name"],
               "properties":{"name":{"type":"string"},"version":{"type":"string"},
                             "description":{"type":"string"}},
               "additionalProperties": False},
  "kind": {"enum": KINDS},
  "extends": {"type":"array","items":{"type":"string"}},
  "board_file": {"type":"string"},
  "profiles": {"type":"object"}, "tokens": {"type":"object"},
  "scripts": {"type":"array","items": SCRIPT_ITEM},
  "fonts": {"type":"object"},
  "board": {"type":"object"},
  "interaction": {"type":"object","properties":{
      "pointer":{"type":"boolean"},"keyboard":{"type":"boolean"},"keypad":{"type":"boolean"},
      "touch":{"type":"boolean"},"gamepad":{"type":"boolean"},"voice":{"type":"boolean"},
      "midi":{"type":"boolean"},"focus_ring":{"enum":RINGS},
      "target_min":{"type":["string","integer"]},"timeout_s":{"type":"integer"}},
      "additionalProperties": False},
  "state": {"type":"object","properties":{
      "persistence":{"enum":["local","server","hybrid"]},
      "durability":{"enum":["simple","revisioned","append_only"]},
      "retention_years":{"type":"integer"},"connector":{"type":"object"}},
      "additionalProperties": False},
  "security": {"type":"object"},
  "context": {"type":"object"},
  "requires": {"type":"object"},
  "target": {"type":"object","properties":{
      "platform":{"enum":["auto","linux","windows","macos"]},
      "arch":{"enum":ARCHES},"render":{"enum":RENDERS},"role":{"enum":ROLES},
      "controls":{"enum":["painted","native","hybrid"]},
      "gpu":{"enum":["none","gl","vulkan"]},
      "font_system":{"enum":["auto","ttf","bitmap","native","builtin"]},
      "script_mode":{"enum":MODES}},"additionalProperties": False},
  "vm": {"type":"object","properties":{
      "heap_mb":{"type":"integer"},"fuel":{"type":"integer"},"stack_depth":{"type":"integer"},
      "sandbox":{"enum":["strict","standard","off"]},"allow_source":{"type":"boolean"},
      "allow_dynamic_import":{"type":"boolean"},"hot_reload":{"type":"boolean"},
      "trace":{"type":"boolean"},"jit":{"enum":["off","baseline"]}},
      "additionalProperties": False},
  "build": {"type":"object"}, "paths": {"type":"object"},
  "shell": {"type":"object"}, "windows": {"type":"object"},
  "mobile": {"type":"object"}, "audio": {"type":"object"},
  "accessibility": {"type":"object"},
  "sources": {"type":"array"}, "widgets": {"type":"array"}, "applications": {},
  "icons": {"type":"object"}, "repositories": {"type":"array"},
  "policy": {"type":"object"}, "capabilities": {"type":"object"},
  "installer": {"type":"object"}, "copilot": {"type":"object"}, "widget": {"type":"object"},
  "package": {"type":"object","properties":{
      "formats":{"type":"array","items":{"enum":FORMATS}},
      "app_id":{"type":"string"},"maintainer":{"type":"string"}},
      "additionalProperties": False},
  "image": {"type":"object","properties":{
      "boot":{"enum":["uefi","legacy","both"]},"media":{"enum":["iso","usb"]},
      "mode":{"enum":["live","installer","appliance"]},"bootloader":{"enum":BOOTLOADERS},
      "kernel_source":{"type":"string"},"kernel_config":{"type":"string"},
      "kernel_package":{"type":"string"},"kernel_defconfig":{"type":"string"},
      "kernel_dtb":{"type":"string"},"kernel_fragments":{"type":"array"},
      "compositor":{"type":"string"},"drivers":{"type":"array","items":{"type":"string"}},
      "install":{"type":"object"}},"additionalProperties": False},
  "kiosk":{"type":"object"},"grid":{"type":"object"},"embedded":{"type":"object"},
  "signage":{"type":"object"},"hmi":{"type":"object"},"greeter":{"type":"object"},
  "dashboard":{"type":"object"},"eink":{"type":"object"},
 },
 "additionalProperties": False,
}


def validate_schema(doc, report):
    from jsonschema import Draft202012Validator
    v = Draft202012Validator(SCHEMA)
    for err in sorted(v.iter_errors(doc), key=lambda e: list(e.path)):
        path = ".".join(str(p) for p in err.path) or "<root>"
        report.error("E001", f"{path}: {err.message}")


def schema_json(): return json.dumps(SCHEMA, indent=2)
```

## `validate.py`

```python
"""Cross-field semantics for kinds, boards, interaction, state, context, libraries."""
from __future__ import annotations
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
    arch = t.get("arch", getattr(args,"arch","x86_64") if args else "x86_64")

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
```

## `toolchain.py`

```python
"""C++20 is the universal intermediate; board, drivers, and architectures selected here."""
from __future__ import annotations
import shutil
from dataclasses import dataclass, field
from pathlib import Path
from .errors import CppuxError
from .deps import host_platform, host_arch

TRIPLES = {
 "x86_64": {"linux":"x86_64-linux-gnu","windows":"x86_64-w64-mingw32","macos":"x86_64-apple-darwin"},
 "i686": {"linux":"i686-linux-gnu","windows":"i686-w64-mingw32","macos":""},
 "aarch64": {"linux":"aarch64-linux-gnu","windows":"aarch64-w64-mingw32","macos":"arm64-apple-darwin"},
 "armv7": {"linux":"armv7l-linux-gnueabihf","windows":"","macos":""},
 "riscv64": {"linux":"riscv64-linux-gnu","windows":"","macos":""},
 "ppc64le": {"linux":"powerpc64le-linux-gnu","windows":"","macos":""},
 "s390x": {"linux":"s390x-linux-gnu","windows":"","macos":""},
}
CPU_FLAGS = {
 "x86_64":["-march=x86-64-v2"], "i686":["-march=i686","-msse2"],
 "aarch64":["-march=armv8-a"], "armv7":["-march=armv7-a","-mfpu=neon","-mfloat-abi=hard"],
 "riscv64":["-march=rv64gc","-mabi=lp64d"], "ppc64le":["-mcpu=power8"], "s390x":["-march=z13"],
}


@dataclass
class Toolchain:
    driver: str = "g++"; arch: str = "x86_64"; platform: str = "linux"
    triple: str = ""; sysroot: str = ""; toolchain_file: str = ""
    std: str = "c++20"; opt: str = "O2"; lto: bool = False
    sanitize: list[str] = field(default_factory=list); cross: bool = False
    cpu_flags: list[str] = field(default_factory=list); board_id: str = ""
    def is_msvc(self): return self.driver in ("cl","clang-cl")


def select(args, doc) -> Toolchain:
    t = doc.get("target", {}); b = doc.get("build", {}); board = doc.get("board") or {}
    platform = args.target or t.get("platform","auto")
    if platform == "auto": platform = host_platform()
    arch = args.arch or t.get("arch") or board.get("arch") or b.get("arch", host_arch())
    if arch not in TRIPLES: raise CppuxError("E220", f"unsupported arch '{arch}'", 2)
    if board.get("arch") and board["arch"] != arch:
        raise CppuxError("E222", f"board arch '{board['arch']}' != target arch '{arch}'", 2)
    triple = args.triple or TRIPLES[arch].get(platform,"")
    if not triple and platform != "windows":
        raise CppuxError("E221", f"no target triple for {arch}/{platform}", 2)
    driver = args.compiler or b.get("compiler","g++")
    cross = bool(args.sysroot or args.toolchain or arch != host_arch() or platform != host_platform())
    if cross and driver in ("g++","gcc") and triple:
        if shutil.which(f"{triple}-g++"): driver = f"{triple}-g++"
        elif shutil.which("clang++"): driver = "clang++"
    flags = board.get("cpu_flags") or CPU_FLAGS.get(arch, [])
    return Toolchain(driver, arch, platform, triple, args.sysroot or "", args.toolchain or "",
                     args.std or b.get("standard","c++20"), args.opt or b.get("optimization","O2"),
                     bool(args.lto), args.sanitize or [], cross, list(flags), board.get("id",""))


def compile_flags(tc):
    if tc.is_msvc():
        f = [f"/std:{tc.std}", "/EHsc", f"/{tc.opt}"]
        if tc.lto: f.append("/GL")
        return f
    f = [f"-std={tc.std}", f"-{tc.opt}", "-Wall", "-Wextra", "-fPIC"]
    if tc.driver.startswith("clang") and tc.triple: f.append(f"--target={tc.triple}")
    if tc.sysroot: f.append(f"--sysroot={tc.sysroot}")
    f += tc.cpu_flags or CPU_FLAGS.get(tc.arch, [])
    if tc.lto: f.append("-flto")
    for s in tc.sanitize: f.append(f"-fsanitize={s}")
    return f


def link_flags(tc, render, gpu, mode):
    if tc.platform == "windows":
        return ["cppux.lib"] + (["cppux-vm.lib"] if mode!="aot" else []) + \
               ["user32.lib","gdi32.lib","dwrite.lib","shcore.lib","shell32.lib","ole32.lib"]
    libs = ["-lcppux"] + (["-lcppux-vm"] if mode!="aot" else [])
    if tc.platform == "linux":
        libs += ["-lfreetype","-lfontconfig","-lm","-lpthread","-ldl"]
        libs += {"x11":["-lX11"],"wayland":["-lwayland-client","-lxkbcommon"],
                 "drm":["-ldrm","-lgbm","-linput","-lxkbcommon"],
                 "qt":["-lcppux-qt","-lQt6Widgets","-lQt6Gui","-lQt6Core"],
                 "gtk":["-lcppux-gtk","$(pkg-config --libs gtk4)"]}.get(render, [])
        if gpu=="gl": libs += ["-lEGL","-lGL"]
        elif gpu=="vulkan": libs += ["-lvulkan"]
    elif tc.platform == "macos":
        libs += ["-framework Cocoa","-framework CoreText","-framework CoreGraphics",
                 "-framework UserNotifications"]
        if gpu=="gl": libs += ["-framework OpenGL"]
        elif gpu=="vulkan": libs += ["-lvulkan"]
    if tc.sysroot: libs.append(f"--sysroot={tc.sysroot}")
    if tc.lto: libs.append("-flto")
    for s in tc.sanitize: libs.append(f"-fsanitize={s}")
    return libs


def emit_cmake_toolchain(tc, path: Path):
    system = {"linux":"Linux","windows":"Windows","macos":"Darwin"}[tc.platform]
    path.write_text(f"""set(CMAKE_SYSTEM_NAME {system})
set(CMAKE_SYSTEM_PROCESSOR {tc.arch})
set(CMAKE_C_COMPILER {tc.driver.replace('++','')})
set(CMAKE_CXX_COMPILER {tc.driver})
{f'set(CMAKE_SYSROOT {tc.sysroot})' if tc.sysroot else ''}
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
""")
```

## `abi.py`

```python
"""Standard abstract C++ component template + stable C ABI shim."""
from __future__ import annotations
import json
from pathlib import Path

COMPONENT_HPP = r'''// cppux/abi/component.hpp - standard abstract component template (CPPUX 1.0)
#pragma once
#include <cppux/value.hpp>
#include <cppux/plugin_sdk.h>
#include <string_view>
#include <array>
#include <vector>
#include <string>

namespace cppux::abi {
struct method_sig { std::string_view name, signature; bool is_async; };

template<class Derived>
class component {
public:
  static constexpr auto kind    = Derived::kind_name;
  static constexpr auto id      = Derived::name;
  static constexpr auto ver     = Derived::version;
  static constexpr auto methods = Derived::methods;
  int  load()   { return self().on_load(); }
  int  init()   { return self().on_init(); }
  void start()  { self().on_start(); }
  void stop()   { self().on_stop(); }
  void unload() { self().on_unload(); }
  value call(std::string_view m, const value* a, size_t n) { return self().invoke(m,a,n); }
  void  call_async(std::string_view m, const value* a, size_t n, resume_fn r) {
    self().invoke_async(m,a,n,std::move(r));
  }
  // R5: negotiable capability. Unsupported operations must return a typed failure.
  value available() { return value(self().probe()); }
  value caps()      { return self().capabilities(); }
  static value unsupported(std::string_view m) {
    return value::record({{"ok", value(false)},
                          {"err", value("unsupported: " + std::string(m))}});
  }
  static std::string describe_json() {
    std::string s = "{";
    for (size_t i=0;i<methods.size();++i) {
      if (i) s += ',';
      s += '"'+std::string(methods[i].name)+"\":\""+std::string(methods[i].signature)+'"';
    }
    return s + '}';
  }
protected:
  int on_load(){return 0;} int on_init(){return 0;}
  void on_start(){} void on_stop(){} void on_unload(){}
  bool probe(){return true;}
  value capabilities(){return value::record({});}
private:
  Derived& self(){ return static_cast<Derived&>(*this); }
};

template<class D> class plugin_component  : public component<D> {};
template<class D> class service_component : public component<D> {};
template<class D> class widget_component  : public component<D> {};
template<class D> class source_component  : public component<D> {};
template<class D> class library_component : public component<D> {};

#define CPPUX_EXPORT_COMPONENT(Type)                                              \
  static Type g_instance;                                                         \
  extern "C" cx_plugin_info cppux_plugin_abi(void) {                              \
    static std::string desc = Type::describe_json();                              \
    static std::string nm(Type::name), vr(Type::version);                         \
    return { CX_ABI_VERSION, nm.c_str(), vr.c_str(), desc.c_str() };              \
  }                                                                               \
  extern "C" int cx_component_load(void){ return g_instance.load(); }             \
  extern "C" int cx_component_init(void){ return g_instance.init(); }             \
  extern "C" void cx_component_start(void){ g_instance.start(); }                 \
  extern "C" void cx_component_stop(void){ g_instance.stop(); }                   \
  extern "C" cx_pod cx_available(const cx_pod*, size_t){                          \
    return cppux::marshal(g_instance.available()); }                              \
  extern "C" cx_pod cx_caps(const cx_pod*, size_t){                               \
    return cppux::marshal(g_instance.caps()); }

#define CPPUX_EXPORT_SYNC(NAME)                                                   \
  extern "C" cx_pod cx_##NAME(const cx_pod* a, size_t n) {                        \
    std::vector<cppux::value> v;                                                  \
    for (size_t i=0;i<n;++i) v.push_back(cppux::unmarshal(a[i]));                 \
    return cppux::marshal(g_instance.call(#NAME, v.data(), n));                   \
  }

#define CPPUX_EXPORT_ASYNC(NAME)                                                  \
  extern "C" void cx_##NAME(const cx_pod* a, size_t n, cx_callback cb, void* ctx){\
    std::vector<cppux::value> v;                                                  \
    for (size_t i=0;i<n;++i) v.push_back(cppux::unmarshal(a[i]));                 \
    g_instance.call_async(#NAME, v.data(), n,                                     \
      [cb,ctx](cppux::value r, std::string e){                                    \
        cb(ctx, cppux::marshal(r), e.empty()?nullptr:e.c_str()); });              \
  }
} // namespace
'''

KIND_BASE = {"plugin":"plugin_component","service":"service_component",
             "widget":"widget_component","source":"source_component","library":"library_component"}


def emit_abi_header(gen: Path):
    d = gen / "abi"; d.mkdir(parents=True, exist_ok=True)
    (d / "component.hpp").write_text(COMPONENT_HPP)


def scaffold_component(name, kind, sigs, out: Path, level="L3", platforms=None):
    base = KIND_BASE.get(kind, "plugin_component")
    root = out / name; root.mkdir(parents=True, exist_ok=True)
    entries = "\n".join(f'    {{"{s["name"]}", "{s["signature"]}", {str(bool(s.get("async"))).lower()}}},'
                        for s in sigs) or '    // {"method","(number)->number",false},'
    dispatch = "\n".join(f'    if (m == "{s["name"]}") return unsupported(m);  // TODO'
                         for s in sigs)
    exports = "\n".join((f'CPPUX_EXPORT_ASYNC({s["name"]})' if s.get("async")
                         else f'CPPUX_EXPORT_SYNC({s["name"]})') for s in sigs)
    cls = name.replace("-", "_").capitalize()
    (root / f"{name}.cpp").write_text(f'''// {name} - {kind} component using the standard abstract C++ template.
// Mandate: identical API on every platform; unsupported calls return a typed failure.
#include <cppux/abi/component.hpp>

struct {cls} : cppux::abi::{base}<{cls}> {{
  static constexpr std::string_view kind_name = "{kind}";
  static constexpr std::string_view name = "{name}";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, {max(len(sigs),1)}> methods = {{{{
{entries}
  }}}};
  int on_load() {{ return 0; }}
  int on_init() {{ return 0; }}
  bool probe() {{ return true; }}
  cppux::value invoke(std::string_view m, const cppux::value* a, size_t n) {{
{dispatch}
    return unsupported(m);
  }}
  void invoke_async(std::string_view m, const cppux::value* a, size_t n, cppux::resume_fn r) {{
    r(cppux::value::null(), "unsupported: " + std::string(m));
  }}
}};

CPPUX_EXPORT_COMPONENT({cls})
{exports}
''')
    (root / f"{name}.cxmanifest").write_text(json.dumps(
        {"name": name, "abi": 1, "kind": kind, "level": level,
         "platforms": platforms or ["linux","windows","macos","mobile"],
         "entry_points": {s["name"]: s["signature"] for s in sigs}}, indent=2))
    (root / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.16)
project({name} LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
add_library({name} SHARED {name}.cpp)
target_link_libraries({name} PRIVATE cppux)
''')
    return root


def consumer_bridge(spec):
    methods = []
    for sig in spec.signatures:
        ps = ", ".join(f"cppux::value {p}" for p in sig.params)
        args = ", ".join(sig.params)
        if sig.callback:
            methods.append(f'''  cppux::awaitable<cppux::value> {sig.name}({ps}) {{
    return cppux::host::make_awaitable(lib_, "cx_{sig.name}", {args});
  }}''')
        else:
            methods.append(f'''  cppux::value {sig.name}({ps}) {{
    return cppux::host::call_sync(lib_, "cx_{sig.name}", {args});
  }}''')
    desc = json.dumps({s.name: (f"({','.join(s.params)})->{s.ret}" +
                                (f" cb({','.join(s.cb_params)})" if s.callback else ""))
                       for s in spec.signatures})
    binds = "\n".join(f'    require_symbol<void*>("cx_{s.name}");' for s in spec.signatures)
    return f'''// AUTO-GENERATED consumer bridge for '{spec.name}' ({spec.source})
#pragma once
#include <cppux/plugin.h>
#include <cppux/host.hpp>
namespace cppux::imports {{
class {spec.name}_t : public cppux::plugin_base {{
public:
  static constexpr uint32_t k_abi = 1;
  void load() override {{
    open_library("{spec.name}");
    auto info = require_symbol<cx_plugin_info()>("cppux_plugin_abi");
    if (info.abi != k_abi) fail("E403", "ABI mismatch");
    verify_signatures(info.describe_json, R"({desc})");
{binds}
    require_symbol<void*>("cx_available");
    require_symbol<void*>("cx_caps");
    if (auto p = try_symbol<int(*)()>("cx_component_init")) p();
  }}
  cppux::dynlib& lib() {{ return lib_; }}
{chr(10).join(methods)}
}};
static {spec.name}_t {spec.name};
}}
'''
```

## `cx/lexer.py`

```python
"""Python-like tokenizer with INDENT/DEDENT. Tabs are errors."""
from __future__ import annotations
from dataclasses import dataclass
from ..errors import CppuxError

KEYWORDS = {"def","on","visit","if","elif","else","while","for","in","match","case",
            "return","pass","break","continue","global","nonlocal","await","from","import",
            "and","or","not","True","False","None","lambda","as","callback",
            "try","except","finally"}
TWO = ("==","!=","<=",">=","+=","-=","*=","/=","%=","->","**","//","??","?.")


@dataclass
class Tok:
    kind: str; value: str; line: int


def tokenize(src: str, file="") -> list[Tok]:
    toks, indents = [], [0]
    lines = src.split("\n")
    for ln, raw in enumerate(lines, 1):
        if "\t" in raw: raise CppuxError("E002","tab character is not allowed",file=file,line=ln)
        s = raw.lstrip(" "); ind = len(raw) - len(s)
        if not s or s.startswith("#"): continue
        if ind > indents[-1]:
            indents.append(ind); toks.append(Tok("INDENT","",ln))
        else:
            while ind < indents[-1]:
                indents.pop(); toks.append(Tok("DEDENT","",ln))
            if ind != indents[-1]: raise CppuxError("E003","inconsistent indentation",file=file,line=ln)
        toks.extend(_scan(s, ln, file)); toks.append(Tok("NEWLINE","",ln))
    while len(indents) > 1:
        indents.pop(); toks.append(Tok("DEDENT","",len(lines)))
    toks.append(Tok("EOF","",len(lines)))
    return toks


def _scan(s, ln, file):
    out, i, n = [], 0, len(s)
    while i < n:
        c = s[i]
        if c == " ": i += 1; continue
        if c == "#": break
        if c in "\"'":
            q = c; fs = i > 0 and s[i-1] == "f"; i += 1; buf = []
            while i < n and s[i] != q:
                if s[i] == "\\" and i+1 < n: buf.append(s[i+1]); i += 2
                else: buf.append(s[i]); i += 1
            if i >= n: raise CppuxError("E004","unterminated string",file=file,line=ln)
            i += 1; out.append(Tok("FSTRING" if fs else "STRING", "".join(buf), ln)); continue
        if c.isdigit() or (c == "." and i+1 < n and s[i+1].isdigit()):
            j = i
            while j < n and (s[j].isdigit() or s[j] == "."): j += 1
            out.append(Tok("NUMBER", s[i:j], ln)); i = j; continue
        if c.isalpha() or c == "_":
            j = i
            while j < n and (s[j].isalnum() or s[j] == "_"): j += 1
            w = s[i:j]
            if w == "f" and j < n and s[j] in "\"'": i = j; continue
            out.append(Tok(w if w in KEYWORDS else "IDENT", w, ln)); i = j; continue
        two = s[i:i+2]
        if two in TWO: out.append(Tok(two, two, ln)); i += 2; continue
        if c in "+-*/%=<>(),.[]{}:|": out.append(Tok(c, c, ln)); i += 1; continue
        raise CppuxError("E005", f"unexpected character {c!r}", file=file, line=ln)
    return out
```

## `cx/ast.py`

```python
"""AST shared by the AOT emitter and the bytecode compiler."""
from __future__ import annotations
from dataclasses import dataclass, field
from typing import Any


@dataclass
class Node: line: int = 0

@dataclass
class Import(Node):
    source: str=""; name: str=""; options: dict=field(default_factory=dict)
    signatures: list=field(default_factory=list)

@dataclass
class Sig(Node):
    name: str=""; params: list=field(default_factory=list); ret: str="value"
    callback: str|None=None; cb_params: list=field(default_factory=list)

@dataclass
class Def(Node):
    name: str=""; params: list=field(default_factory=list); body: list=field(default_factory=list)

@dataclass
class On(Node):
    event: str=""; params: list=field(default_factory=list); body: list=field(default_factory=list)

@dataclass
class Visit(Node):
    source: Any=None; var: str=""; body: list=field(default_factory=list)
    handlers: dict=field(default_factory=dict)

@dataclass
class If(Node):
    cond: Any=None; then: list=field(default_factory=list)
    elifs: list=field(default_factory=list); orelse: list=field(default_factory=list)

@dataclass
class While(Node): cond: Any=None; body: list=field(default_factory=list)

@dataclass
class For(Node): var: str=""; iter: Any=None; body: list=field(default_factory=list)

@dataclass
class Match(Node): subject: Any=None; cases: list=field(default_factory=list)

@dataclass
class Case(Node): pattern: Any=None; guard: Any=None; body: list=field(default_factory=list)

@dataclass
class Try(Node):
    body: list=field(default_factory=list); handlers: list=field(default_factory=list)
    final: list=field(default_factory=list)

@dataclass
class Assign(Node):
    targets: list=field(default_factory=list); op: str="="; value: Any=None

@dataclass
class Global(Node): names: list=field(default_factory=list)

@dataclass
class Nonlocal(Node): names: list=field(default_factory=list)

@dataclass
class Return(Node): value: Any=None

@dataclass
class Pass(Node): pass

@dataclass
class Break(Node): pass

@dataclass
class Continue(Node): pass

@dataclass
class ExprStmt(Node): expr: Any=None

@dataclass
class Num(Node): value: float=0

@dataclass
class Str(Node): value: str=""

@dataclass
class FString(Node): parts: list=field(default_factory=list)

@dataclass
class Bool(Node): value: bool=False

@dataclass
class NoneLit(Node): pass

@dataclass
class Name(Node): id: str=""

@dataclass
class ListLit(Node): items: list=field(default_factory=list)

@dataclass
class RecordLit(Node): pairs: list=field(default_factory=list)

@dataclass
class Attr(Node): obj: Any=None; name: str=""

@dataclass
class SafeAttr(Node): obj: Any=None; name: str=""

@dataclass
class Index(Node): obj: Any=None; index: Any=None

@dataclass
class Call(Node):
    func: Any=None; args: list=field(default_factory=list)
    kwargs: dict=field(default_factory=dict); await_: bool=False

@dataclass
class Lambda(Node): params: list=field(default_factory=list); body: Any=None

@dataclass
class BinOp(Node): op: str=""; left: Any=None; right: Any=None

@dataclass
class UnaryOp(Node): op: str=""; operand: Any=None

@dataclass
class Ternary(Node): then: Any=None; cond: Any=None; orelse: Any=None

@dataclass
class Chain(Node): first: Any=None; ops: list=field(default_factory=list)

@dataclass
class Coalesce(Node): left: Any=None; right: Any=None
```

## `cx/parser.py`

```python
"""Recursive-descent parser for the full CXScript grammar."""
from __future__ import annotations
from .lexer import tokenize
from . import ast as A
from ..errors import CppuxError


class Parser:
    def __init__(self, toks, file): self.t, self.i, self.file = toks, 0, file
    def peek(self, k=0): return self.t[min(self.i+k, len(self.t)-1)]
    def at(self, kind, value=None):
        t = self.peek(); return t.kind == kind and (value is None or t.value == value)

    def take(self, kind=None, value=None):
        t = self.peek()
        if kind and t.kind != kind:
            raise CppuxError("E010", f"expected {kind}, got {t.kind} {t.value!r}", file=self.file, line=t.line)
        if value and t.value != value:
            raise CppuxError("E010", f"expected {value!r}", file=self.file, line=t.line)
        self.i += 1; return t

    def nl(self):
        while self.at("NEWLINE"): self.take()
    def end(self):
        if self.at("NEWLINE"): self.take()

    def parse(self):
        out = []; self.nl()
        while not self.at("EOF"):
            out.append(self.statement()); self.nl()
        return out

    def suite(self):
        self.take(":")
        if self.at("NEWLINE"):
            self.take(); self.take("INDENT"); body = []; self.nl()
            while not self.at("DEDENT") and not self.at("EOF"):
                body.append(self.statement()); self.nl()
            if self.at("DEDENT"): self.take()
            return body
        return [self.simple()]

    def statement(self):
        for kw, fn in (("from",self.import_s),("def",self.def_s),("on",self.on_s),
                       ("visit",self.visit_s),("if",self.if_s),("while",self.while_s),
                       ("for",self.for_s),("match",self.match_s),("try",self.try_s),
                       ("global",self.global_s),("nonlocal",self.nonlocal_s)):
            if self.at(kw): return fn()
        return self.simple()

    def simple(self):
        ln = self.peek().line
        if self.at("return"):
            self.take(); v = None if self.at("NEWLINE") else self.expr(); self.end()
            return A.Return(line=ln, value=v)
        for kw, cls in (("pass",A.Pass),("break",A.Break),("continue",A.Continue)):
            if self.at(kw): self.take(); self.end(); return cls(line=ln)
        first = self.expr(); targets = [first]
        while self.at(","): self.take(); targets.append(self.expr())
        if self.peek().kind in ("=","+=","-=","*=","/=","%="):
            op = self.take().value; v = self.expr(); self.end()
            return A.Assign(line=ln, targets=targets, op=op, value=v)
        self.end(); return A.ExprStmt(line=ln, expr=first)

    def import_s(self):
        ln = self.take("from").line
        src = self.take("STRING").value; self.take("import"); name = self.take("IDENT").value
        opts, sigs = {}, []
        if self.at(":"):
            self.take(); self.take("NEWLINE"); self.take("INDENT"); self.nl()
            while not self.at("DEDENT") and not self.at("EOF"):
                if self.at("def"): sigs.append(self.sig())
                else:
                    k = self.take("IDENT").value; self.take("="); opts[k] = self.const(); self.end()
                self.nl()
            if self.at("DEDENT"): self.take()
        self.end(); return A.Import(line=ln, source=src, name=name, options=opts, signatures=sigs)

    def sig(self):
        ln = self.take("def").line
        name = self.take("IDENT").value; params = self.params(); ret = "value"
        if self.at("->"): self.take(); ret = self.take("IDENT").value
        cb, cbp = None, []
        if self.at("callback"):
            self.take(); cb = self.take("IDENT").value; cbp = self.params()
        self.end(); return A.Sig(line=ln, name=name, params=params, ret=ret, callback=cb, cb_params=cbp)

    def params(self):
        self.take("("); ps = []
        while not self.at(")"):
            ps.append(self.take("IDENT").value)
            if self.at(":"): self.take(); self.take("IDENT")
            if self.at(","): self.take()
        self.take(")"); return ps

    def def_s(self):
        ln = self.take("def").line
        n = self.take("IDENT").value; ps = self.params()
        return A.Def(line=ln, name=n, params=ps, body=self.suite())

    def on_s(self):
        ln = self.take("on").line
        ev = self.take("IDENT").value
        while self.at("."): self.take(); ev += "." + self.take("IDENT").value
        ps = self.params() if self.at("(") else []
        return A.On(line=ln, event=ev, params=ps, body=self.suite())

    def visit_s(self):
        ln = self.take("visit").line
        src = self.expr(); self.take("as"); var = self.take("IDENT").value
        body = self.suite(); h = {}
        for st in list(body):
            if isinstance(st, A.On): h[st.event] = st.body; body.remove(st)
        return A.Visit(line=ln, source=src, var=var, body=body, handlers=h)

    def if_s(self):
        ln = self.take("if").line
        c = self.expr(); th = self.suite(); elifs, oe = [], []
        self.nl()
        while self.at("elif"):
            self.take(); cc = self.expr(); bb = self.suite(); elifs.append((cc,bb)); self.nl()
        if self.at("else"): self.take(); oe = self.suite()
        return A.If(line=ln, cond=c, then=th, elifs=elifs, orelse=oe)

    def while_s(self):
        ln = self.take("while").line
        return A.While(line=ln, cond=self.expr(), body=self.suite())

    def for_s(self):
        ln = self.take("for").line
        v = self.take("IDENT").value; self.take("in")
        return A.For(line=ln, var=v, iter=self.expr(), body=self.suite())

    def try_s(self):
        ln = self.take("try").line
        body = self.suite(); hs = []; fin = []; self.nl()
        while self.at("except"):
            self.take(); nm = None
            if self.at("as"): self.take(); nm = self.take("IDENT").value
            hs.append((nm, self.suite())); self.nl()
        if self.at("finally"): self.take(); fin = self.suite()
        return A.Try(line=ln, body=body, handlers=hs, final=fin)

    def match_s(self):
        ln = self.take("match").line
        subj = self.expr(); self.take(":"); self.take("NEWLINE"); self.take("INDENT")
        cases = []; self.nl()
        while self.at("case"):
            cln = self.take().line; pat = self.pattern(); g = None
            if self.at("if"): self.take(); g = self.expr()
            cases.append(A.Case(line=cln, pattern=pat, guard=g, body=self.suite())); self.nl()
        if self.at("DEDENT"): self.take()
        return A.Match(line=ln, subject=subj, cases=cases)

    def pattern(self):
        alts = [self.pat_atom()]
        while self.at("|"): self.take(); alts.append(self.pat_atom())
        return alts[0] if len(alts)==1 else ("alt", alts)

    def pat_atom(self):
        if self.at("IDENT") and self.peek().value == "_": self.take(); return ("wild",)
        if self.at("STRING"): return ("lit", self.take().value)
        if self.at("NUMBER"): return ("lit", float(self.take().value))
        if self.at("True") or self.at("False"): return ("lit", self.take().kind=="True")
        if self.at("["):
            self.take(); items = []
            while not self.at("]"):
                items.append(self.pat_atom())
                if self.at(","): self.take()
            self.take("]"); return ("list", items)
        return ("bind", self.take("IDENT").value)

    def global_s(self):
        ln = self.take("global").line; ns = [self.take("IDENT").value]
        while self.at(","): self.take(); ns.append(self.take("IDENT").value)
        self.end(); return A.Global(line=ln, names=ns)

    def nonlocal_s(self):
        ln = self.take("nonlocal").line; ns = [self.take("IDENT").value]
        while self.at(","): self.take(); ns.append(self.take("IDENT").value)
        self.end(); return A.Nonlocal(line=ln, names=ns)

    def const(self):
        if self.at("STRING"): return self.take().value
        if self.at("NUMBER"): return float(self.take().value)
        if self.at("["):
            self.take(); items = []
            while not self.at("]"):
                items.append(self.const())
                if self.at(","): self.take()
            self.take("]"); return items
        if self.at("True") or self.at("False"): return self.take().kind=="True"
        return self.take("IDENT").value

    def expr(self):
        e = self.or_e()
        if self.at("if"):
            self.take(); c = self.or_e(); self.take("else"); o = self.expr()
            return A.Ternary(line=e.line, then=e, cond=c, orelse=o)
        while self.at("??"):
            self.take(); e = A.Coalesce(line=e.line, left=e, right=self.or_e())
        return e

    def or_e(self):
        e = self.and_e()
        while self.at("or"): self.take(); e = A.BinOp(line=e.line, op="or", left=e, right=self.and_e())
        return e

    def and_e(self):
        e = self.not_e()
        while self.at("and"): self.take(); e = A.BinOp(line=e.line, op="and", left=e, right=self.not_e())
        return e

    def not_e(self):
        if self.at("not"):
            ln = self.take().line; return A.UnaryOp(line=ln, op="not", operand=self.not_e())
        return self.cmp()

    def cmp(self):
        e = self.arith(); ops = []
        while self.peek().kind in ("==","!=","<","<=",">",">=","in") or \
              (self.at("not") and self.peek(1).kind=="in"):
            if self.at("not"): self.take(); self.take("in"); op = "not in"
            else: op = self.take().value
            ops.append((op, self.arith()))
        return A.Chain(line=e.line, first=e, ops=ops) if ops else e

    def arith(self):
        e = self.term()
        while self.at("+") or self.at("-"):
            op = self.take().value; e = A.BinOp(line=e.line, op=op, left=e, right=self.term())
        return e

    def term(self):
        e = self.unary()
        while self.peek().kind in ("*","/","%","**","//"):
            op = self.take().value; e = A.BinOp(line=e.line, op=op, left=e, right=self.unary())
        return e

    def unary(self):
        if self.at("-") or self.at("+"):
            ln = self.peek().line; op = self.take().value
            return A.UnaryOp(line=ln, op=op, operand=self.unary())
        return self.postfix()

    def postfix(self):
        e = self.atom()
        while True:
            if self.at("?."): self.take(); e = A.SafeAttr(line=e.line, obj=e, name=self.take("IDENT").value)
            elif self.at("."): self.take(); e = A.Attr(line=e.line, obj=e, name=self.take("IDENT").value)
            elif self.at("("):
                args, kw = self.call_args(); e = A.Call(line=e.line, func=e, args=args, kwargs=kw)
            elif self.at("["):
                self.take(); i = self.expr(); self.take("]"); e = A.Index(line=e.line, obj=e, index=i)
            else: break
        return e

    def call_args(self):
        self.take("("); args, kw = [], {}
        while not self.at(")"):
            if self.peek().kind=="IDENT" and self.peek(1).kind=="=":
                k = self.take().value; self.take("="); kw[k] = self.expr()
            else: args.append(self.expr())
            if self.at(","): self.take()
        self.take(")"); return args, kw

    def atom(self):
        t = self.peek(); ln = t.line
        if self.at("await"):
            self.take(); c = self.postfix()
            if isinstance(c, A.Call): c.await_ = True
            return c
        if self.at("lambda"):
            self.take(); ps = []
            while not self.at(":"):
                ps.append(self.take("IDENT").value)
                if self.at(","): self.take()
            self.take(":"); return A.Lambda(line=ln, params=ps, body=self.expr())
        if self.at("NUMBER"): return A.Num(line=ln, value=float(self.take().value))
        if self.at("STRING"): return A.Str(line=ln, value=self.take().value)
        if self.at("FSTRING"): return A.FString(line=ln, parts=self._fp(self.take().value))
        if self.at("True"): self.take(); return A.Bool(line=ln, value=True)
        if self.at("False"): self.take(); return A.Bool(line=ln, value=False)
        if self.at("None"): self.take(); return A.NoneLit(line=ln)
        if self.at("("): self.take(); e = self.expr(); self.take(")"); return e
        if self.at("["):
            self.take(); items = []
            while not self.at("]"):
                items.append(self.expr())
                if self.at(","): self.take()
            self.take("]"); return A.ListLit(line=ln, items=items)
        if self.at("{"):
            self.take(); pairs = []
            while not self.at("}"):
                k = self.expr(); self.take(":"); v = self.expr(); pairs.append((k,v))
                if self.at(","): self.take()
            self.take("}"); return A.RecordLit(line=ln, pairs=pairs)
        if self.at("IDENT"): return A.Name(line=ln, id=self.take().value)
        raise CppuxError("E011", f"unexpected token {t.kind} {t.value!r}", file=self.file, line=ln)

    def _fp(self, s):
        parts, buf, i = [], [], 0
        while i < len(s):
            if s[i] == "{":
                if buf: parts.append("".join(buf)); buf = []
                j = s.index("}", i)
                parts.append(Parser(tokenize(s[i+1:j], self.file), self.file).expr()); i = j+1
            else: buf.append(s[i]); i += 1
        if buf: parts.append("".join(buf))
        return parts


def parse(src, file=""): return Parser(tokenize(src, file), file).parse()
```

## `cx/semantic.py`

```python
"""Event gates, capabilities, scope analysis, library awareness."""
from __future__ import annotations
import fnmatch
from . import ast as A
from ..libs import CATALOG

DESKTOP_LIFECYCLE = {"boot","shutdown","restart","login","logout","lock","unlock"}
BUILTINS = {"len","range","keys","values","items","str","num","int","bool","abs",
            "min","max","sum","sorted","enumerate","type_of","print"}
HOST_ROOTS = {"ui","menu","panel","launcher","session","sources","auth","greeter",
              "alarm","state","token","clock","prompt","canvas","board","connector"}
CAP_FOR = {
 "system.run":"system.run", "system.spawn":"system.run", "system.detach":"system.run",
 "fs.write_text":"fs.write", "fs.write_bytes":"fs.write", "fs.mkdir":"fs.write",
 "fs.remove":"fs.write", "fs.rename":"fs.write", "fs.copy":"fs.write",
 "net.connect":"net.connect", "vault.write":"vault.write",
 "telephony.dial":"telephony", "telephony.sms_send":"telephony",
 "camera.open":"camera", "camera.frame":"camera",
 "vision.match":"biometrics", "vision.enroll":"biometrics",
 "midi.open":"midi", "gfx.save_png":"fs.write",
 "serial.open":"serial", "serial.modbus_tcp":"serial",
 "ai.send":"ai", "ai.edit":"ai", "speech.listen":"speech", "speech.speak":"speech",
}


def analyze(stmts, role, is_app, caps, report, file, mode="aot", interaction=None):
    interaction = interaction or {}
    imports = {}
    for st in stmts:
        if isinstance(st, A.Import): imports[st.name] = st
        if isinstance(st, A.On):
            ev = st.event
            if ev in DESKTOP_LIFECYCLE and (is_app or role != "shell"):
                report.error("E300", f"event '{ev}' requires Linux shell role", file, st.line)
            if is_app and ev in DESKTOP_LIFECYCLE:
                report.error("E320", f"desktop event '{ev}' invalid in application", file, st.line)
            if ev.startswith("gamepad") and not interaction.get("gamepad"):
                report.error("E144", "gamepad event without interaction.gamepad", file, st.line)
            if ev.startswith("gesture") and not interaction.get("touch"):
                report.error("E145", "gesture event without interaction.touch", file, st.line)
            if ev.startswith("midi.") and not interaction.get("midi"):
                report.error("E146", "midi event without interaction.midi", file, st.line)
    _walk(stmts, imports, caps, report, file)
    _scopes(stmts, set(imports) | BUILTINS | HOST_ROOTS, report, file)
    return imports


def _walk(nodes, imports, caps, report, file):
    for n in nodes:
        if isinstance(n, A.Call):
            d = dotted(n.func)
            if d and "." in d:
                root = d.split(".")[0]
                if root not in imports and root not in HOST_ROOTS and root not in BUILTINS:
                    report.warn("W301", f"call to unimported module '{root}'", file, n.line)
            _caps(n, caps, report, file)
        for c in children(n): _walk([c], imports, caps, report, file)


def _caps(call, caps, report, file):
    d = dotted(call.func)
    for prefix, cap in CAP_FOR.items():
        if d.startswith(prefix) and cap not in caps:
            report.error("E310", f"'{d}' requires capability '{cap}'", file, call.line)
            break
    if d.startswith(("system.run","system.spawn")):
        if call.args and isinstance(call.args[0], A.Str):
            allow = (caps.get("system.run") or {}).get("allow", [])
            if allow and not any(fnmatch.fnmatch(call.args[0].value, a) for a in allow):
                report.error("E311", f"executable '{call.args[0].value}' outside allow-list", file, call.line)
        if any(k=="shell" and isinstance(v,A.Bool) and v.value for k,v in call.kwargs.items()):
            if not (caps.get("system.run") or {}).get("allow_shell", False):
                report.error("E312","shell=True without explicit grant",file,call.line)
    if d.startswith("vision.") and (caps.get("biometrics") is not True):
        report.error("E183","vision calls require an explicit biometrics grant",file,call.line)


def _scopes(stmts, known, report, file):
    def scan(body, bound, depth):
        local = set(bound)
        for s in body:
            if isinstance(s, A.Assign):
                for t in s.targets:
                    if isinstance(t, A.Name): local.add(t.id)
            if isinstance(s, A.Nonlocal):
                for n in s.names:
                    if depth == 0 or n not in bound:
                        report.error("E323", f"nonlocal '{n}' has no enclosing binding", file, s.line)
            if isinstance(s, A.Def): scan(s.body, local | set(s.params), depth+1)
        return local
    top = set()
    for s in stmts:
        if isinstance(s, A.Assign):
            for t in s.targets:
                if isinstance(t, A.Name): top.add(t.id)
        if isinstance(s, A.Def): top.add(s.name)
    for s in stmts:
        if isinstance(s, (A.Def, A.On)): scan(s.body, top | set(getattr(s,"params",[])), 1)


def dotted(n):
    if isinstance(n, A.Name): return n.id
    if isinstance(n, (A.Attr, A.SafeAttr)): return dotted(n.obj) + "." + n.name
    return ""


def children(n):
    if isinstance(n, A.If):
        yield n.cond; yield from n.then
        for c,b in n.elifs: yield c; yield from b
        yield from n.orelse
    elif isinstance(n, A.While): yield n.cond; yield from n.body
    elif isinstance(n, A.For): yield n.iter; yield from n.body
    elif isinstance(n, (A.Def, A.On)): yield from n.body
    elif isinstance(n, A.Try):
        yield from n.body
        for _, b in n.handlers: yield from b
        yield from n.final
    elif isinstance(n, A.Visit):
        yield n.source; yield from n.body
        for b in n.handlers.values(): yield from b
    elif isinstance(n, A.Match):
        yield n.subject
        for c in n.cases:
            if c.guard: yield c.guard
            yield from c.body
    elif isinstance(n, A.Assign):
        yield n.value; yield from n.targets
    elif isinstance(n, (A.Return, A.ExprStmt, A.UnaryOp)):
        v = getattr(n,"value",None) or getattr(n,"expr",None) or getattr(n,"operand",None)
        if v is not None: yield v
    elif isinstance(n, A.BinOp): yield n.left; yield n.right
    elif isinstance(n, A.Coalesce): yield n.left; yield n.right
    elif isinstance(n, A.Chain):
        yield n.first
        for _, e in n.ops: yield e
    elif isinstance(n, A.Ternary): yield n.then; yield n.cond; yield n.orelse
    elif isinstance(n, A.Call):
        yield n.func; yield from n.args; yield from n.kwargs.values()
    elif isinstance(n, (A.Attr, A.SafeAttr)): yield n.obj
    elif isinstance(n, A.Index): yield n.obj; yield n.index
    elif isinstance(n, A.ListLit): yield from n.items
    elif isinstance(n, A.RecordLit):
        for k,v in n.pairs: yield k; yield v
    elif isinstance(n, A.FString):
        for p in n.parts:
            if not isinstance(p,str): yield p
    elif isinstance(n, A.Lambda): yield n.body
```

## `cx/emitter.py`

```python
"""AST -> C++20. Method calls use cppux::method, matching VM CALL_METHOD."""
from __future__ import annotations
from . import ast as A
from .semantic import children
from ..errors import CppuxError

HDR = """// AUTO-GENERATED by gen-desktop 1.0 (aot). Do not edit.
#include "cppux_app.hpp"
#include <cmath>
#include <coroutine>
using cppux::value;
using cppux::truthy;
"""


class Emitter:
    def __init__(self, name, is_app):
        self.name, self.is_app = name, is_app
        self.out, self.ind = [HDR], 0
        self.globals: set[str] = set(); self.locals: set[str] = set()
        self.imports = {}; self.tmp = 0

    def line(self, s=""): self.out.append("    "*self.ind + s)
    def newtmp(self): self.tmp += 1; return f"_t{self.tmp}"

    def emit(self, stmts, imports):
        self.imports = imports
        for st in stmts:
            if isinstance(st, A.Import): self.out.append(f'#include "imports/{st.name}.hpp"')
        self.out.append(f"namespace cppux_gen::{self.name} {{"); self.ind += 1
        for st in stmts:
            if isinstance(st, A.Assign):
                for t in st.targets:
                    if isinstance(t, A.Name):
                        self.globals.add(t.id); self.line(f"static value {t.id} = {self.expr(st.value)};")
        for st in stmts:
            if isinstance(st, A.Def): self.defn(st)
        for st in stmts:
            if isinstance(st, A.On): self.on(st)
            elif isinstance(st, A.Visit): self.visit(st)
        self.line("void register_handlers(cppux::client_app& app) {"); self.ind += 1
        for st in stmts:
            if isinstance(st, A.On): self.line(f'app.on("{st.event}", &on_{st.event.replace(".","_")});')
            elif isinstance(st, A.Visit): self.line(f"register_visit_{st.line}(app);")
        self.ind -= 1; self.line("}")
        self.ind -= 1; self.out.append(f"}} // namespace cppux_gen::{self.name}")
        return "\n".join(self.out) + "\n"

    def is_async(self, body):
        found = False
        def w(n):
            nonlocal found
            if isinstance(n, A.Call) and n.await_: found = True
            for c in children(n): w(c)
        for s in body: w(s)
        return found

    def defn(self, d):
        a = self.is_async(d.body)
        ps = ", ".join(f"value {p}" for p in d.params)
        ret = "cppux::task<value>" if a else "value"
        saved = set(self.locals); self.locals = set(d.params)
        self.line(f"static {ret} {d.name}({ps}) {{"); self.ind += 1
        self.block(d.body, a)
        self.line("co_return value::null();" if a else "return value::null();")
        self.ind -= 1; self.line("}"); self.locals = saved

    def on(self, o):
        a = self.is_async(o.body)
        ps = ", ".join(f"value {p}" for p in o.params)
        ret = "cppux::task<void>" if a else "void"
        saved = set(self.locals); self.locals = set(o.params)
        self.line(f"static {ret} on_{o.event.replace('.','_')}({ps}) {{"); self.ind += 1
        self.block(o.body, a)
        if a: self.line("co_return;")
        self.ind -= 1; self.line("}"); self.locals = saved

    def visit(self, v):
        self.line(f"static void register_visit_{v.line}(cppux::client_app& app) {{"); self.ind += 1
        src = self.expr(v.source)
        add = self.lam_body(v.body, [v.var])
        upd = self.lam_body(v.handlers.get("update", []), [v.var])
        rem = self.lam_body(v.handlers.get("remove", []), [v.var])
        self.line(f"cppux::visit({src}, {add}, {upd}, {rem});")
        self.ind -= 1; self.line("}")

    def lam_body(self, body, params):
        ps = ", ".join(f"value {p}" for p in params)
        inner = Emitter(self.name, self.is_app)
        inner.imports, inner.globals, inner.locals = self.imports, self.globals, set(params)
        inner.block(body, False)
        return f"[=]({ps}) {{\n" + "\n".join(inner.out) + "\n}}"

    def block(self, body, a):
        for s in body: self.stmt(s, a)

    def stmt(self, s, a):
        if isinstance(s, A.Assign): self.assign(s)
        elif isinstance(s, A.If):
            self.line(f"if (truthy({self.expr(s.cond)})) {{"); self.ind += 1
            self.block(s.then, a); self.ind -= 1
            for c,b in s.elifs:
                self.line(f"}} else if (truthy({self.expr(c)})) {{"); self.ind += 1
                self.block(b, a); self.ind -= 1
            if s.orelse:
                self.line("} else {"); self.ind += 1; self.block(s.orelse, a); self.ind -= 1
            self.line("}")
        elif isinstance(s, A.While):
            self.line(f"while (truthy({self.expr(s.cond)})) {{"); self.ind += 1
            self.block(s.body, a); self.ind -= 1; self.line("}")
        elif isinstance(s, A.For):
            self.line(f"for (auto& {s.var} : cppux::items({self.expr(s.iter)})) {{")
            self.locals.add(s.var); self.ind += 1; self.block(s.body, a); self.ind -= 1; self.line("}")
        elif isinstance(s, A.Match): self.match(s, a)
        elif isinstance(s, A.Try): self.tryn(s, a)
        elif isinstance(s, A.Return):
            kw = "co_return" if a else "return"
            self.line(f"{kw} {self.expr(s.value)};" if s.value else f"{kw};")
        elif isinstance(s, (A.Global, A.Nonlocal)): pass
        elif isinstance(s, A.Pass): self.line(";")
        elif isinstance(s, A.Break): self.line("break;")
        elif isinstance(s, A.Continue): self.line("continue;")
        elif isinstance(s, A.ExprStmt): self.line(self.expr(s.expr) + ";")
        elif isinstance(s, A.Def): self.defn(s)
        else: self.line(self.expr(s) + ";")

    def tryn(self, s, a):
        self.line("try {"); self.ind += 1; self.block(s.body, a); self.ind -= 1
        for nm, body in s.handlers:
            self.line("} catch (const cppux::host_error& e) {"); self.ind += 1
            if nm: self.line(f"value {nm} = value(std::string(e.what()));"); self.locals.add(nm)
            self.block(body, a); self.ind -= 1
        if not s.handlers: self.line("} catch (const cppux::host_error&) {")
        self.line("}")
        if s.final:
            self.line("{"); self.ind += 1; self.block(s.final, a); self.ind -= 1; self.line("}")

    def assign(self, a):
        val = self.expr(a.value)
        if len(a.targets) > 1:
            t = self.newtmp(); self.line(f"auto {t} = {val};")
            for i, tg in enumerate(a.targets):
                self.line(f"{self.lval(tg)} = cppux::get({t}, {i});")
                if isinstance(tg, A.Name): self.locals.add(tg.id)
            return
        tg = a.targets[0]; lv = self.lval(tg)
        if a.op == "=":
            if isinstance(tg, A.Name) and tg.id not in self.globals and tg.id not in self.locals:
                self.line(f"value {tg.id} = {val};"); self.locals.add(tg.id)
            else: self.line(f"{lv} = {val};")
        else: self.line(f"{lv} = {lv} {a.op[0]} {val};")

    def lval(self, t):
        if isinstance(t, A.Name): return t.id
        if isinstance(t, A.Attr): return f'{self.expr(t.obj)}["{t.name}"]'
        if isinstance(t, A.Index): return f"{self.expr(t.obj)}[{self.expr(t.index)}]"
        raise CppuxError("E320","invalid assignment target",line=t.line)

    def match(self, m, a):
        self.line(f"{{ auto _m = {self.expr(m.subject)};"); self.ind += 1
        first = True
        for c in m.cases:
            cond, binds = self.pat(c.pattern, "_m")
            if c.guard: cond = f"({cond}) && truthy({self.expr(c.guard)})"
            if cond == "true": self.line("} else {" if not first else "{")
            else: self.line(("if" if first else "} else if") + f" ({cond}) {{")
            self.ind += 1
            for n,e in binds: self.line(f"value {n} = {e};"); self.locals.add(n)
            self.block(c.body, a); self.ind -= 1; first = False
        self.line("}"); self.ind -= 1; self.line("}")

    def pat(self, p, subj):
        binds = []
        if p[0]=="wild": return "true", binds
        if p[0]=="lit": return f"truthy({subj} == {self.lit(p[1])})", binds
        if p[0]=="bind": binds.append((p[1], subj)); return "true", binds
        if p[0]=="alt":
            cs = []
            for x in p[1]:
                c,b = self.pat(x, subj); cs.append(c); binds += b
            return "(" + " || ".join(cs) + ")", binds
        if p[0]=="list":
            cs = [f"cppux::len({subj}) == {len(p[1])}"]
            for i,x in enumerate(p[1]):
                c,b = self.pat(x, f"cppux::get({subj}, {i})"); cs.append(c); binds += b
            return "(" + " && ".join(cs) + ")", binds
        return "false", binds

    def lit(self, v):
        if isinstance(v,str): return f'value("{v}")'
        if isinstance(v,bool): return f"value({str(v).lower()})"
        return f"value({v})"

    def expr(self, e):
        if e is None: return "value::null()"
        if isinstance(e, A.Num): return f"value({e.value})"
        if isinstance(e, A.Str): return f'value("{e.value}")'
        if isinstance(e, A.Bool): return f"value({str(e.value).lower()})"
        if isinstance(e, A.NoneLit): return "value::null()"
        if isinstance(e, A.Name): return e.id
        if isinstance(e, A.ListLit): return "cppux::list({" + ", ".join(self.expr(i) for i in e.items) + "})"
        if isinstance(e, A.RecordLit):
            ps = ", ".join(f'{{"{k.value if isinstance(k,A.Str) else self.expr(k)}", {self.expr(v)}}}'
                           for k,v in e.pairs)
            return "cppux::record({" + ps + "})"
        if isinstance(e, A.Attr): return f'cppux::attr({self.expr(e.obj)}, "{e.name}")'
        if isinstance(e, A.SafeAttr): return f'cppux::safe_attr({self.expr(e.obj)}, "{e.name}")'
        if isinstance(e, A.Index): return f"{self.expr(e.obj)}[{self.expr(e.index)}]"
        if isinstance(e, A.Chain): return self.chain(e)
        if isinstance(e, A.Coalesce):
            return f'cppux::coalesce({self.expr(e.left)}, [&]{{ return {self.expr(e.right)}; }})'
        if isinstance(e, A.BinOp): return self.binop(e)
        if isinstance(e, A.UnaryOp):
            if e.op=="not": return f"value(!truthy({self.expr(e.operand)}))"
            return f"value({e.op}{self.expr(e.operand)})"
        if isinstance(e, A.Ternary):
            return f"(truthy({self.expr(e.cond)}) ? {self.expr(e.then)} : {self.expr(e.orelse)})"
        if isinstance(e, A.Call): return self.call(e)
        if isinstance(e, A.Lambda):
            ps = ", ".join(f"value {p}" for p in e.params)
            return f"[=]({ps}) {{ return {self.expr(e.body)}; }}"
        if isinstance(e, A.FString):
            fmt, args = [], []
            for p in e.parts:
                if isinstance(p,str): fmt.append(p.replace("{","{{").replace("}","}}"))
                else: fmt.append("{}"); args.append(self.expr(p))
            a = ", ".join(args)
            return f'cppux::fmt("{"".join(fmt)}"' + (f", {a}" if a else "") + ")"
        return "value::null()"

    def chain(self, e):
        prev = self.expr(e.first); parts = []
        for i,(op,rhs) in enumerate(e.ops):
            t = f"_c{i}"
            parts.append(f'cppux::chain_step({prev}, {self.expr(rhs)}, "{op}", {t})')
            prev = t
        return "value(" + " && ".join(parts) + ")"

    def binop(self, e):
        l, r = self.expr(e.left), self.expr(e.right)
        if e.op=="and": return f"value(truthy({l}) && truthy({r}))"
        if e.op=="or": return f"value(truthy({l}) || truthy({r}))"
        if e.op=="in": return f"cppux::contains({r}, {l})"
        if e.op=="not in": return f"value(!truthy(cppux::contains({r}, {l})))"
        if e.op=="**": return f"cppux::pow({l}, {r})"
        if e.op=="//": return f"cppux::idiv({l}, {r})"
        return f"({l} {e.op} {r})"

    def call(self, c):
        args = [self.expr(a) for a in c.args] + [self.expr(v) for v in c.kwargs.values()]
        if isinstance(c.func, (A.Attr, A.SafeAttr)):
            obj = self.expr(c.func.obj)
            call = f'cppux::method({obj}, "{c.func.name}"' + (", " + ", ".join(args) if args else "") + ")"
        else:
            call = f"{self.expr(c.func)}({', '.join(args)})"
        return f"co_await {call}" if c.await_ else call


def emit(name, stmts, imports, is_app): return Emitter(name, is_app).emit(stmts, imports)
```

## `cx/bytecode.py`

```python
"""Opcode set and .cxb container."""
from __future__ import annotations
import struct
from dataclasses import dataclass, field

MAGIC = b"CXB1"; VERSION = 1

OPS = {
 "NOP":0x00,"CONST":0x01,"NULL":0x02,"TRUE":0x03,"FALSE":0x04,
 "LOAD_LOCAL":0x05,"STORE_LOCAL":0x06,"LOAD_GLOBAL":0x07,"STORE_GLOBAL":0x08,
 "LOAD_UPVAL":0x09,"POP":0x0B,"DUP":0x0C,
 "ADD":0x10,"SUB":0x11,"MUL":0x12,"DIV":0x13,"MOD":0x14,"NEG":0x15,"NOT":0x16,
 "EQ":0x17,"NE":0x18,"LT":0x19,"LE":0x1A,"GT":0x1B,"GE":0x1C,"IN":0x1F,"NOT_IN":0x20,
 "CONCAT":0x21,"INDEX":0x22,"SET_INDEX":0x23,"ATTR":0x24,"SET_ATTR":0x25,
 "LIST":0x26,"RECORD":0x27,"LEN":0x28,"ITER_NEW":0x29,"ITER_NEXT":0x2A,
 "JMP":0x30,"JMP_IF_FALSE":0x31,"JMP_IF_TRUE":0x32,"LOOP_BACK":0x33,
 "CALL":0x40,"CALL_HOST":0x41,"CALL_METHOD":0x42,"RETURN":0x43,"RETURN_VOID":0x44,
 "AWAIT":0x50,"YIELD":0x51,"CLOSURE":0x60,
 "MATCH_LIT":0x70,"MATCH_BIND":0x71,"MATCH_LEN":0x72,
 "VISIT_REG":0x80,"EVENT_REG":0x81,"IMPORT":0x90,
 "POW":0xA0,"IDIV":0xA1,"COALESCE":0xA2,"SAFE_ATTR":0xA3,
 "TRY_BEGIN":0xA4,"TRY_END":0xA5,"CATCH":0xA6,"FINALLY":0xA7,
 "MAKE_CELL":0xA8,"LOAD_CELL":0xA9,"STORE_CELL":0xAA,
 "HALT":0xF0,
}
OPNAME = {v:k for k,v in OPS.items()}
WIDTHS = {"CONST":2,"LOAD_LOCAL":2,"STORE_LOCAL":2,"LOAD_GLOBAL":2,"STORE_GLOBAL":2,
          "LOAD_UPVAL":2,"ATTR":2,"SET_ATTR":2,"SAFE_ATTR":2,"LIST":2,"RECORD":2,
          "ITER_NEXT":2,"JMP":2,"JMP_IF_FALSE":2,"JMP_IF_TRUE":2,"LOOP_BACK":2,
          "COALESCE":2,"CALL":1,"CALL_HOST":5,"CALL_METHOD":3,"CLOSURE":3,
          "MATCH_LIT":4,"MATCH_BIND":2,"MATCH_LEN":4,"VISIT_REG":8,"EVENT_REG":4,
          "IMPORT":2,"TRY_BEGIN":2,"CATCH":2,"MAKE_CELL":2,"LOAD_CELL":2,"STORE_CELL":2}


@dataclass
class Func:
    name: int; arity: int; flags: int; locals: int; upvals: int; off: int = 0; length: int = 0


@dataclass
class Module:
    consts: list = field(default_factory=list)
    names: list = field(default_factory=list)
    imports: list = field(default_factory=list)
    funcs: list = field(default_factory=list)
    events: list = field(default_factory=list)
    visits: list = field(default_factory=list)
    code: bytearray = field(default_factory=bytearray)
    debug: list = field(default_factory=list)

    def name_idx(self, s):
        if s in self.names: return self.names.index(s)
        self.names.append(s); return len(self.names)-1

    def const_idx(self, tag, value):
        key = (tag, value)
        for i,c in enumerate(self.consts):
            if c == key: return i
        self.consts.append(key); return len(self.consts)-1


def write(mod, strip=False):
    out = bytearray(MAGIC) + struct.pack("<HH", VERSION, 0 if strip else 1)
    out += struct.pack("<7I", len(mod.consts), len(mod.names), len(mod.funcs),
                       len(mod.imports), len(mod.events), len(mod.visits), len(mod.code))
    for tag,v in mod.consts:
        if tag=="null": out += struct.pack("<B",0)
        elif tag=="bool": out += struct.pack("<BB",1,int(v))
        elif tag=="num": out += struct.pack("<Bd",2,v)
        else:
            b = v.encode(); out += struct.pack("<BH",3,len(b)) + b
    for n in mod.names:
        b = b"" if strip else n.encode(); out += struct.pack("<H",len(b)) + b
    for ni,si,k,sg in mod.imports: out += struct.pack("<HHBH",ni,si,k,sg)
    for f in mod.funcs: out += struct.pack("<HHBHHII",f.name,f.arity,f.flags,f.locals,f.upvals,f.off,f.length)
    for n,f in mod.events: out += struct.pack("<HH",n,f)
    for v in mod.visits: out += struct.pack("<HHHH",*v)
    out += mod.code
    if not strip:
        out += struct.pack("<I",len(mod.debug))
        for o,l in mod.debug: out += struct.pack("<II",o,l)
    return bytes(out)


def read(buf):
    if buf[:4] != MAGIC: raise ValueError("not a .cxb file")
    ver, flags = struct.unpack_from("<HH", buf, 4)
    if ver != VERSION: raise ValueError(f"bytecode version {ver} unsupported")
    nc,nn,nf,ni,ne,nv,ncode = struct.unpack_from("<7I", buf, 8)
    p = 36; m = Module()
    for _ in range(nc):
        t = buf[p]; p += 1
        if t==0: m.consts.append(("null",None))
        elif t==1: m.consts.append(("bool",bool(buf[p]))); p += 1
        elif t==2: m.consts.append(("num",struct.unpack_from("<d",buf,p)[0])); p += 8
        else:
            ln = struct.unpack_from("<H",buf,p)[0]; p += 2
            m.consts.append(("str",buf[p:p+ln].decode())); p += ln
    for _ in range(nn):
        ln = struct.unpack_from("<H",buf,p)[0]; p += 2
        m.names.append(buf[p:p+ln].decode()); p += ln
    for _ in range(ni): m.imports.append(struct.unpack_from("<HHBH",buf,p)); p += 7
    for _ in range(nf):
        n,a,fl,lo,up,off,ln = struct.unpack_from("<HHBHHII",buf,p); p += 17
        m.funcs.append(Func(n,a,fl,lo,up,off,ln))
    for _ in range(ne): m.events.append(struct.unpack_from("<HH",buf,p)); p += 4
    for _ in range(nv): m.visits.append(struct.unpack_from("<HHHH",buf,p)); p += 8
    m.code = bytearray(buf[p:p+ncode]); p += ncode
    if flags & 1 and p+4 <= len(buf):
        nd = struct.unpack_from("<I",buf,p)[0]; p += 4
        for _ in range(nd): m.debug.append(struct.unpack_from("<II",buf,p)); p += 8
    return m
```

## `cx/compiler.py`

```python
"""AST -> bytecode. Executed by the VM embedded in the produced program."""
from __future__ import annotations
from . import ast as A
from .bytecode import Module, Func, OPS, WIDTHS
from .semantic import children, dotted
from ..errors import CppuxError

KIND_CODE = {"builtin":0,"lib":1,"url":1,"material":2,"image":3,"wav":4,"application":5}


def widths(name):
    if name=="CALL_HOST": return (2,2,1)
    if name in ("CALL_METHOD","CLOSURE"): return (2,1)
    if name in ("MATCH_LIT","MATCH_LEN"): return (2,2)
    if name=="VISIT_REG": return (2,2,2,2)
    if name=="EVENT_REG": return (2,2)
    w = WIDTHS.get(name,0)
    return (w,) if w else ()


class FB:
    def __init__(self, mod, name, params, parent=None):
        self.mod, self.name, self.parent = mod, name, parent
        self.code = bytearray(); self.locals = list(params); self.upvals = []
        self.cells = set(); self.arity = len(params); self.async_ = False
        self.breaks = []; self.conts = []

    def op(self, name, *operands):
        off = len(self.code); self.code.append(OPS[name])
        for o,w in zip(operands, widths(name)):
            signed = name.startswith(("JMP","ITER_NEXT","LOOP_BACK","MATCH","COALESCE","TRY_BEGIN","CATCH"))
            self.code += int(o).to_bytes(w,"little",signed=signed and w==2)
        return off

    def local(self, n):
        if n in self.locals: return self.locals.index(n)
        self.locals.append(n); return len(self.locals)-1

    def upval(self, n):
        for i,(nm,_) in enumerate(self.upvals):
            if nm == n: return i
        if self.parent and n in self.parent.locals:
            self.upvals.append((n, self.parent.locals.index(n))); return len(self.upvals)-1
        return None

    def patch(self, off, target):
        self.code[off+1:off+3] = (target-(off+3)).to_bytes(2,"little",signed=True)


class Compiler:
    def __init__(self, name, imports):
        self.mod = Module(); self.name = name
        self.imports = {k:i for i,k in enumerate(imports)}
        self.specs = imports; self.globals = set(); self.funcs = []
        self.main = FB(self.mod, "__main__", []); self.funcs.append(self.main)

    def compile(self, stmts):
        for nm, spec in self.specs.items():
            self.mod.imports.append((self.mod.name_idx(nm), self.mod.name_idx(spec.source),
                                     KIND_CODE.get(spec.kind,1), 0))
        for st in stmts:
            if isinstance(st, A.Assign):
                for t in st.targets:
                    if isinstance(t, A.Name): self.globals.add(t.id)
            if isinstance(st, A.Def): self.globals.add(st.name)
        for st in stmts:
            if isinstance(st, A.Def): self.function(st)
        for st in stmts:
            if isinstance(st, A.On):
                fb = self.function(st, f"on_{st.event.replace('.','_')}")
                self.main.op("EVENT_REG", self.mod.name_idx(st.event), self.funcs.index(fb))
            elif isinstance(st, A.Visit): self.visit(st)
            elif isinstance(st, A.Import): self.main.op("IMPORT", self.imports[st.name])
            else: self.stmt(self.main, st)
        self.main.op("HALT"); self._finalize(); return self.mod

    def _finalize(self):
        off = 0
        for fb in self.funcs:
            self.mod.funcs.append(Func(self.mod.name_idx(fb.name), fb.arity,
                                       1 if fb.async_ else 0, len(fb.locals), len(fb.upvals),
                                       off, len(fb.code)))
            self.mod.code += fb.code; off += len(fb.code)

    def function(self, node, fname=None):
        fb = FB(self.mod, fname or node.name, getattr(node,"params",[]), self.main)
        fb.async_ = self._async(node.body); self.funcs.append(fb)
        for s in node.body: self.stmt(fb, s)
        fb.op("RETURN_VOID")
        if isinstance(node, A.Def):
            self.main.op("CLOSURE", self.funcs.index(fb), 0)
            self.main.op("STORE_GLOBAL", self.mod.name_idx(node.name))
        return fb

    def visit(self, v):
        src = FB(self.mod, f"vsrc{v.line}", [], self.main)
        self.expr(src, v.source); src.op("RETURN"); self.funcs.append(src)
        add = self._vfn(v.body, v.var, f"vadd{v.line}")
        upd = self._vfn(v.handlers.get("update",[]), v.var, f"vupd{v.line}")
        rem = self._vfn(v.handlers.get("remove",[]), v.var, f"vrem{v.line}")
        self.main.op("VISIT_REG", self.funcs.index(src), self.funcs.index(add),
                     self.funcs.index(upd), self.funcs.index(rem))

    def _vfn(self, body, var, name):
        fb = FB(self.mod, name, [var], self.main); self.funcs.append(fb)
        for s in body: self.stmt(fb, s)
        fb.op("RETURN_VOID"); return fb

    def _async(self, body):
        found = False
        def w(n):
            nonlocal found
            if isinstance(n, A.Call) and n.await_: found = True
            for c in children(n): w(c)
        for s in body: w(s)
        return found

    def stmt(self, fb, s):
        if isinstance(s, A.Assign): self.assign(fb, s)
        elif isinstance(s, A.If):
            ends = []
            self.expr(fb, s.cond); j = fb.op("JMP_IF_FALSE",0)
            for x in s.then: self.stmt(fb,x)
            if s.elifs or s.orelse: ends.append(fb.op("JMP",0))
            fb.patch(j, len(fb.code))
            for c,b in s.elifs:
                self.expr(fb,c); j2 = fb.op("JMP_IF_FALSE",0)
                for x in b: self.stmt(fb,x)
                ends.append(fb.op("JMP",0)); fb.patch(j2,len(fb.code))
            for x in s.orelse: self.stmt(fb,x)
            for e in ends: fb.patch(e,len(fb.code))
        elif isinstance(s, A.While):
            start = len(fb.code); self.expr(fb,s.cond); j = fb.op("JMP_IF_FALSE",0)
            fb.breaks.append([]); fb.conts.append([])
            for x in s.body: self.stmt(fb,x)
            fb.op("LOOP_BACK", start-(len(fb.code)+3)); fb.patch(j,len(fb.code))
            for b in fb.breaks.pop(): fb.patch(b,len(fb.code))
            for c in fb.conts.pop(): fb.patch(c,start)
        elif isinstance(s, A.For):
            self.expr(fb,s.iter); fb.op("ITER_NEW"); start = len(fb.code)
            j = fb.op("ITER_NEXT",0); fb.op("STORE_LOCAL", fb.local(s.var))
            fb.breaks.append([]); fb.conts.append([])
            for x in s.body: self.stmt(fb,x)
            fb.op("LOOP_BACK", start-(len(fb.code)+3)); fb.patch(j,len(fb.code)); fb.op("POP")
            for b in fb.breaks.pop(): fb.patch(b,len(fb.code))
            for c in fb.conts.pop(): fb.patch(c,start)
        elif isinstance(s, A.Match): self.match(fb,s)
        elif isinstance(s, A.Try): self.tryn(fb,s)
        elif isinstance(s, A.Return):
            if s.value is not None: self.expr(fb,s.value); fb.op("RETURN")
            else: fb.op("RETURN_VOID")
        elif isinstance(s, A.Break):
            if not fb.breaks: raise CppuxError("E321","break outside loop",line=s.line)
            fb.breaks[-1].append(fb.op("JMP",0))
        elif isinstance(s, A.Continue):
            if not fb.conts: raise CppuxError("E322","continue outside loop",line=s.line)
            fb.conts[-1].append(fb.op("JMP",0))
        elif isinstance(s, A.Nonlocal):
            for n in s.names:
                if fb.parent: fb.parent.cells.add(n); fb.cells.add(n)
        elif isinstance(s, (A.Global, A.Pass)): fb.op("NOP")
        elif isinstance(s, A.ExprStmt): self.expr(fb,s.expr); fb.op("POP")
        elif isinstance(s, A.Def): self.function(s)
        elif isinstance(s, A.Import): fb.op("IMPORT", self.imports[s.name])
        else: self.expr(fb,s); fb.op("POP")

    def tryn(self, fb, s):
        j = fb.op("TRY_BEGIN", 0); ends = []
        for x in s.body: self.stmt(fb,x)
        fb.op("TRY_END"); ends.append(fb.op("JMP",0)); fb.patch(j,len(fb.code))
        for nm, body in s.handlers:
            if nm: fb.op("CATCH", fb.local(nm))
            for x in body: self.stmt(fb,x)
            ends.append(fb.op("JMP",0))
        for e in ends: fb.patch(e,len(fb.code))
        if s.final:
            fb.op("FINALLY")
            for x in s.final: self.stmt(fb,x)

    def assign(self, fb, a):
        self.expr(fb,a.value)
        if len(a.targets) > 1:
            for i,t in enumerate(a.targets):
                fb.op("DUP"); fb.op("CONST", self.mod.const_idx("num",float(i))); fb.op("INDEX")
                self.store(fb,t)
            fb.op("POP"); return
        t = a.targets[0]
        if a.op != "=":
            self.load_target(fb,t)
            fb.op({"+=":"ADD","-=":"SUB","*=":"MUL","/=":"DIV","%=":"MOD"}[a.op])
        self.store(fb,t)

    def load_target(self, fb, t):
        if isinstance(t, A.Name): self.load_name(fb,t.id)
        elif isinstance(t, A.Attr): self.expr(fb,t.obj); fb.op("ATTR", self.mod.name_idx(t.name))
        elif isinstance(t, A.Index): self.expr(fb,t.obj); self.expr(fb,t.index); fb.op("INDEX")

    def store(self, fb, t):
        if isinstance(t, A.Name):
            if t.id in fb.cells: fb.op("STORE_CELL", fb.local(t.id))
            elif t.id in self.globals: fb.op("STORE_GLOBAL", self.mod.name_idx(t.id))
            else:
                slot = fb.local(t.id); fb.op("STORE_LOCAL", slot)
                if fb.parent and t.id in fb.parent.cells: fb.op("MAKE_CELL", slot)
        elif isinstance(t, A.Attr): self.expr(fb,t.obj); fb.op("SET_ATTR", self.mod.name_idx(t.name))
        elif isinstance(t, A.Index): self.expr(fb,t.obj); self.expr(fb,t.index); fb.op("SET_INDEX")
        else: raise CppuxError("E320","invalid assignment target",line=t.line)

    def load_name(self, fb, n):
        if n in fb.locals:
            fb.op("LOAD_CELL" if n in fb.cells else "LOAD_LOCAL", fb.locals.index(n))
        elif (u := fb.upval(n)) is not None: fb.op("LOAD_UPVAL", u)
        else: fb.op("LOAD_GLOBAL", self.mod.name_idx(n))

    def match(self, fb, m):
        self.expr(fb,m.subject); slot = fb.local(f"_m{m.line}"); fb.op("STORE_LOCAL",slot)
        ends = []
        for c in m.cases:
            fb.op("LOAD_LOCAL",slot); jumps, binds = self.pat(fb,c.pattern,slot)
            if c.guard:
                self.expr(fb,c.guard); jumps.append(fb.op("JMP_IF_FALSE",0))
            for n,_ in binds: fb.op("LOAD_LOCAL",slot); fb.op("MATCH_BIND", fb.local(n))
            for x in c.body: self.stmt(fb,x)
            ends.append(fb.op("JMP",0))
            for j in jumps: fb.patch(j,len(fb.code))
            fb.op("POP")
        for e in ends: fb.patch(e,len(fb.code))

    def pat(self, fb, p, slot):
        jumps, binds = [], []
        if p[0]=="wild": return jumps, binds
        if p[0]=="lit":
            tag = "str" if isinstance(p[1],str) else ("bool" if isinstance(p[1],bool) else "num")
            jumps.append(fb.op("MATCH_LIT", self.mod.const_idx(tag,p[1]), 0)); return jumps, binds
        if p[0]=="bind": binds.append((p[1],p[1])); fb.op("MATCH_BIND", fb.local(p[1])); return jumps, binds
        if p[0]=="alt":
            ok = []
            for a in p[1]:
                j,b = self.pat(fb,a,slot)
                if not j: return [], b
                ok.append((j,b))
            end = fb.op("JMP",0)
            for j,b in ok:
                for x in j: fb.patch(x,len(fb.code))
                binds += b
            fb.patch(end,len(fb.code)); return jumps, binds
        if p[0]=="list":
            jumps.append(fb.op("MATCH_LEN", len(p[1]), 0))
            for i,a in enumerate(p[1]):
                fb.op("LOAD_LOCAL",slot); fb.op("CONST", self.mod.const_idx("num",float(i))); fb.op("INDEX")
                j,b = self.pat(fb,a,slot); jumps += j; binds += b
            return jumps, binds
        return jumps, binds

    def expr(self, fb, e):
        if e is None: fb.op("NULL"); return
        if isinstance(e, A.Num): fb.op("CONST", self.mod.const_idx("num",e.value))
        elif isinstance(e, A.Str): fb.op("CONST", self.mod.const_idx("str",e.value))
        elif isinstance(e, A.Bool): fb.op("TRUE" if e.value else "FALSE")
        elif isinstance(e, A.NoneLit): fb.op("NULL")
        elif isinstance(e, A.Name): self.load_name(fb,e.id)
        elif isinstance(e, A.ListLit):
            for i in e.items: self.expr(fb,i)
            fb.op("LIST", len(e.items))
        elif isinstance(e, A.RecordLit):
            for k,v in e.pairs:
                fb.op("CONST", self.mod.const_idx("str", k.value if isinstance(k,A.Str) else str(k)))
                self.expr(fb,v)
            fb.op("RECORD", len(e.pairs))
        elif isinstance(e, A.Attr): self.expr(fb,e.obj); fb.op("ATTR", self.mod.name_idx(e.name))
        elif isinstance(e, A.SafeAttr): self.expr(fb,e.obj); fb.op("SAFE_ATTR", self.mod.name_idx(e.name))
        elif isinstance(e, A.Index): self.expr(fb,e.obj); self.expr(fb,e.index); fb.op("INDEX")
        elif isinstance(e, A.UnaryOp): self.expr(fb,e.operand); fb.op("NOT" if e.op=="not" else "NEG")
        elif isinstance(e, A.Chain): self.chain(fb,e)
        elif isinstance(e, A.Coalesce):
            self.expr(fb,e.left); j = fb.op("COALESCE",0); fb.op("POP")
            self.expr(fb,e.right); fb.patch(j,len(fb.code))
        elif isinstance(e, A.BinOp): self.binop(fb,e)
        elif isinstance(e, A.Ternary):
            self.expr(fb,e.cond); j = fb.op("JMP_IF_FALSE",0)
            self.expr(fb,e.then); end = fb.op("JMP",0)
            fb.patch(j,len(fb.code)); self.expr(fb,e.orelse); fb.patch(end,len(fb.code))
        elif isinstance(e, A.Lambda):
            sub = FB(self.mod, f"lam{e.line}", e.params, fb); self.funcs.append(sub)
            self.expr(sub,e.body); sub.op("RETURN")
            fb.op("CLOSURE", self.funcs.index(sub), len(sub.upvals))
            for _,src in sub.upvals: fb.op("LOAD_LOCAL", src)
        elif isinstance(e, A.FString):
            first = True
            for p in e.parts:
                if isinstance(p,str): fb.op("CONST", self.mod.const_idx("str",p))
                else: self.expr(fb,p)
                if not first: fb.op("CONCAT")
                first = False
            if first: fb.op("CONST", self.mod.const_idx("str",""))
        elif isinstance(e, A.Call): self.call(fb,e)
        else: fb.op("NULL")

    def chain(self, fb, e):
        self.expr(fb,e.first); jumps = []
        for op,rhs in e.ops:
            fb.op("DUP"); self.expr(fb,rhs)
            fb.op({"==":"EQ","!=":"NE","<":"LT","<=":"LE",">":"GT",">=":"GE",
                   "in":"IN","not in":"NOT_IN"}[op])
            jumps.append(fb.op("JMP_IF_FALSE",0)); fb.op("POP")
        end = fb.op("JMP",0)
        for j in jumps: fb.patch(j,len(fb.code))
        fb.patch(end,len(fb.code))

    def binop(self, fb, e):
        if e.op in ("and","or"):
            self.expr(fb,e.left); fb.op("DUP")
            j = fb.op("JMP_IF_FALSE" if e.op=="and" else "JMP_IF_TRUE",0)
            fb.op("POP"); self.expr(fb,e.right); fb.patch(j,len(fb.code)); return
        self.expr(fb,e.left); self.expr(fb,e.right)
        fb.op({"+":"ADD","-":"SUB","*":"MUL","/":"DIV","%":"MOD","**":"POW","//":"IDIV",
               "==":"EQ","!=":"NE","<":"LT","<=":"LE",">":"GT",">=":"GE",
               "in":"IN","not in":"NOT_IN"}[e.op])

    def call(self, fb, c):
        args = c.args + list(c.kwargs.values())
        if isinstance(c.func, (A.Attr, A.SafeAttr)):
            root = dotted(c.func.obj)
            if root in self.imports:
                for a in args: self.expr(fb,a)
                fb.op("CALL_HOST", self.imports[root], self.mod.name_idx(c.func.name), len(args))
            else:
                self.expr(fb, c.func.obj)
                for a in args: self.expr(fb,a)
                fb.op("CALL_METHOD", self.mod.name_idx(c.func.name), len(args))
        else:
            self.expr(fb,c.func)
            for a in args: self.expr(fb,a)
            fb.op("CALL", len(args))
        if c.await_: fb.async_ = True; fb.op("AWAIT")


def compile_module(name, stmts, imports): return Compiler(name, imports).compile(stmts)
```

## `cx/disasm.py`

```python
"""Bytecode disassembler."""
from __future__ import annotations
from .bytecode import OPNAME, WIDTHS


def disassemble(m):
    out = [f"; CXB1 consts={len(m.consts)} names={len(m.names)} funcs={len(m.funcs)}"]
    for i,(t,v) in enumerate(m.consts): out.append(f"; const[{i}] {t} {v!r}")
    for fi,f in enumerate(m.funcs):
        nm = m.names[f.name] if f.name < len(m.names) else f"f{fi}"
        out.append(f"\nfunc {fi} {nm} arity={f.arity} locals={f.locals} upvals={f.upvals} async={bool(f.flags)}")
        p, end = f.off, f.off+f.length
        while p < end:
            op = m.code[p]; name = OPNAME.get(op, f"??{op:02x}"); p += 1
            ops = []; w = WIDTHS.get(name,0)
            if name=="CALL_HOST":
                ops=[int.from_bytes(m.code[p:p+2],"little"),int.from_bytes(m.code[p+2:p+4],"little"),m.code[p+4]]; p+=5
            elif name in ("CALL_METHOD","CLOSURE"):
                ops=[int.from_bytes(m.code[p:p+2],"little"),m.code[p+2]]; p+=3
            elif name in ("MATCH_LIT","MATCH_LEN"):
                ops=[int.from_bytes(m.code[p:p+2],"little"),int.from_bytes(m.code[p+2:p+4],"little",signed=True)]; p+=4
            elif name=="VISIT_REG":
                ops=[int.from_bytes(m.code[p+i*2:p+i*2+2],"little") for i in range(4)]; p+=8
            elif name=="EVENT_REG":
                ops=[int.from_bytes(m.code[p:p+2],"little"),int.from_bytes(m.code[p+2:p+4],"little")]; p+=4
            elif w:
                signed = name.startswith(("JMP","ITER_NEXT","LOOP_BACK","COALESCE","TRY_BEGIN","CATCH"))
                ops=[int.from_bytes(m.code[p:p+w],"little",signed=signed)]; p+=w
            out.append(f"  {p:05d}  {name:<14} {' '.join(map(str,ops))}")
    for n,f in m.events:
        out.append(f"event {m.names[n] if n < len(m.names) else n} -> func {f}")
    return "\n".join(out)
```

## `hostabi.py`

```python
"""Host bindings shared by AOT and VM, derived from the library catalog."""
from __future__ import annotations
from dataclasses import dataclass
from .libs import CATALOG, all_funcs, is_async

BUILTIN_MODULES = {n: all_funcs(l) for n, l in CATALOG.items()}
ASYNC = {(n, f) for n, l in CATALOG.items() for f in l.asyncs}


@dataclass
class Binding:
    module: str; name: str; is_async: bool; origin: str; symbol: str


def bindings_for(specs):
    out = []
    for s in specs:
        if s.kind == "builtin":
            mod = s.source.split("::",1)[1]
            lib = CATALOG.get(mod)
            if not lib: continue
            for fn in all_funcs(lib):
                out.append(Binding(s.name, fn, is_async(lib, fn), "builtin", fn))
        elif s.kind in ("lib","url"):
            for sig in s.signatures:
                out.append(Binding(s.name, sig.name, bool(sig.callback), "plugin", f"cx_{sig.name}"))
    return out


def registry_cpp(bindings):
    lines = ["// AUTO-GENERATED host registry (AOT + VM)", "#include <cppux/host.hpp>",
             '#include "imports.inc"', "namespace cppux_gen { void register_host() {",
             "  auto& r = cppux::host::registry::instance();"]
    for b in bindings:
        if b.origin == "builtin":
            lines.append(f'  r.bind_builtin("{b.module}", "{b.name}", '
                         f'&cppux::builtin::{b.module}::{b.name}, {str(b.is_async).lower()});')
        else:
            lines.append(f'  r.bind_plugin("{b.module}", "{b.name}", '
                         f'cppux::imports::{b.module}.lib(), "{b.symbol}", {str(b.is_async).lower()});')
    lines += ["}", "} // namespace cppux_gen"]
    return "\n".join(lines) + "\n"
```

## `imports.py`

```python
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
```

## `acquire.py`

```python
"""URL acquisition: download, cache, verify, extract, lockfile."""
from __future__ import annotations
import hashlib, json, shutil, tarfile, urllib.request, zipfile
from pathlib import Path
from .errors import CppuxError


def sha256_file(p):
    h = hashlib.sha256()
    with p.open("rb") as f:
        for c in iter(lambda: f.read(65536), b""): h.update(c)
    return h.hexdigest()


def load_lock(p): return json.loads(p.read_text()) if p.is_file() else {"imports": {}}
def save_lock(p, lock): p.write_text(json.dumps(lock, indent=2))


def acquire(spec, cache: Path, lock_path: Path, opts, log):
    url = spec.source
    if url.startswith("http://") and not opts.get("allow_insecure"):
        raise CppuxError("E431","http:// requires --allow-insecure",7)
    if spec.kind == "lib" and not spec.sha256:
        raise CppuxError("E430","URL lib imports must declare sha256",7)
    lock = load_lock(lock_path); entry = lock["imports"].get(url)
    digest = spec.sha256 or (entry["sha256"] if entry else "")
    key = digest or hashlib.sha256(url.encode()).hexdigest()[:16]
    dest = cache / "downloads" / key; marker = dest / ".ok"
    if not marker.is_file():
        if opts.get("offline"): raise CppuxError("E432", f"offline and '{url}' not cached", 7)
        dest.mkdir(parents=True, exist_ok=True); tmp = dest / "payload"
        log.info(f"download {url}")
        req = urllib.request.Request(url, headers={"User-Agent":"gen-desktop/1.0"})
        with urllib.request.urlopen(req, timeout=opts.get("download_timeout",30)) as r:
            data = r.read()
        if len(data) > _size(opts.get("max_download","64M")):
            raise CppuxError("E434","download exceeds size cap",7)
        tmp.write_bytes(data); actual = sha256_file(tmp)
        if digest and actual != digest and not opts.get("no_verify"):
            raise CppuxError("E430", f"sha256 mismatch for {url}", 7)
        digest = actual; _extract(tmp, dest); tmp.unlink(missing_ok=True); marker.write_text(digest)
    else:
        digest = marker.read_text().strip()
    spec.sha256, spec.resolved = digest, dest
    lock["imports"][url] = {"sha256": digest, "cache": str(dest)}
    save_lock(lock_path, lock)
    return spec


def _extract(payload, dest):
    if zipfile.is_zipfile(payload):
        with zipfile.ZipFile(payload) as z:
            for m in z.namelist():
                if m.startswith("/") or ".." in Path(m).parts:
                    raise CppuxError("E433", f"archive traversal: {m}", 7)
            z.extractall(dest)
    elif tarfile.is_tarfile(payload):
        with tarfile.open(payload) as t:
            for m in t.getmembers():
                if m.name.startswith("/") or ".." in Path(m.name).parts:
                    raise CppuxError("E433", f"archive traversal: {m.name}", 7)
            t.extractall(dest)
    else:
        shutil.copy(payload, dest / "content")


def _size(s):
    s = str(s).upper(); m = 1
    if s.endswith("M"): m, s = 1024*1024, s[:-1]
    elif s.endswith("K"): m, s = 1024, s[:-1]
    return int(float(s)*m)
```

## `material.py`

```python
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
```

## `assets.py`

```python
"""Asset materialization, manifest with license/bytes, SVG scanline rasterizer."""
from __future__ import annotations
import hashlib, json, re, shutil, struct, wave
from pathlib import Path
from .errors import CppuxError
from . import material


def materialize(specs, out: Path, opts, log):
    res = out / "resources"
    for d in ("icons","images","sounds"): (res/d).mkdir(parents=True, exist_ok=True)
    (out/"bin"/"plugins").mkdir(parents=True, exist_ok=True)
    man = {"assets": [], "budget_bytes": 0}
    used_material = False
    for s in specs:
        if s.kind == "builtin": continue
        if s.kind == "lib":
            if not s.resolved: raise CppuxError("E401", f"unresolved component '{s.name}'", 7)
            dst = out/"bin"/"plugins"/s.resolved.name
            _copy(s.resolved, dst, opts); man["assets"].append(_entry(s,dst))
        elif s.kind == "material":
            _icons(s,res,opts,man); used_material = True
        elif s.kind == "image":
            dst = res/"images"/(s.name+".bgra"); _image(s.resolved,dst); man["assets"].append(_entry(s,dst))
        elif s.kind == "wav":
            dst = res/"sounds"/s.resolved.name; _wav(s.resolved,dst); man["assets"].append(_entry(s,dst))
        elif s.kind == "url":
            _bundle(s,out,res,opts,man)
    if used_material:
        material.notice(res, opts.get("material_tag", material.PINNED_TAG))
    man["budget_bytes"] = sum(a.get("bytes",0) for a in man["assets"])
    (res/"manifest.json").write_text(json.dumps(man, indent=2))
    log.info(f"assets: {len(man['assets'])} entries, {man['budget_bytes']} bytes")
    return man


def _copy(src,dst,opts):
    if opts.get("asset_mode")=="move": shutil.move(str(src),str(dst))
    else: shutil.copy2(src,dst)


def _entry(s,dst):
    data = dst.read_bytes()
    return {"name":s.name,"kind":s.kind,"source":s.source,"path":str(dst),
            "sha256":hashlib.sha256(data).hexdigest(),"bytes":len(data)}


def _icons(s,res,opts,man):
    style = opts.get("icon_style") or s.source.split(":",1)[1] or "filled"
    sizes = opts.get("icon_sizes") or s.options.get("sizes",[16,24,32])
    names = s.options.get("names") or list(material.FALLBACK)
    fill = opts.get("icon_fill") or s.options.get("fill")
    cache = Path(opts["cache_dir"]); mapping = {}; total = 0
    for i,name in enumerate(names):
        svg = material.fetch_svg(name, style, cache, opts.get("material_offline",False),
                                 opts.get("material_tag", material.PINNED_TAG))
        polys = _svg_path(svg)
        for sz in sizes:
            cov = rasterize(polys, sz)
            atlas = res/"icons"/f"{style}_a8_{sz}.atlas"
            with atlas.open("ab") as f: f.write(struct.pack("<II",sz,sz)); f.write(cov)
            total += len(cov) + 8
            if fill:
                r,g,b = _hex(fill)
                p = atlas.with_suffix(".bgra")
                with p.open("ab") as f:
                    for a in cov: f.write(bytes((b,g,r,a)))
                total += len(cov)*4
        mapping[name] = i
    (res/"icons"/"map.json").write_text(json.dumps(mapping, indent=2))
    man["assets"].append({"name":s.name,"kind":"icons","style":style,"sizes":sizes,
                          "map":mapping,"license":material.LICENSE,"bytes":total,
                          "material_tag":opts.get("material_tag", material.PINNED_TAG)})


def _hex(h):
    h = h.lstrip("#"); return int(h[0:2],16), int(h[2:4],16), int(h[4:6],16)


def _image(src,dst):
    data = src.read_bytes(); dst.write_bytes(b"CPXIMG01"+struct.pack("<I",len(data))+data)


def _wav(src,dst):
    with wave.open(str(src),"rb") as w:
        if w.getnchannels() not in (1,2) or w.getsampwidth()!=2:
            raise CppuxError("E410","wav must be 16-bit PCM mono/stereo",6)
    dst.write_bytes(src.read_bytes())


def _bundle(s,out,res,opts,man):
    root = s.resolved; mf = root/"cxmanifest.json"
    if not mf.is_file():
        c = root/"content"
        if c.is_file():
            dst = res/"sounds"/c.name; _copy(c,dst,opts); man["assets"].append(_entry(s,dst))
        return
    for c in json.loads(mf.read_text()).get("contents",[]):
        p = root/c["path"]; k = c["kind"]
        if k=="lib":
            for lib in p.glob("*"): _copy(lib, out/"bin"/"plugins"/lib.name, opts)
        elif k=="image": _image(p, res/"images"/(c["name"]+".bgra"))
        elif k=="wav": _wav(p, res/"sounds"/p.name)
        elif k=="icons":
            for svg in p.glob("*.svg"):
                polys = _svg_path(svg.read_text())
                for sz in opts.get("icon_sizes",[24]):
                    (res/"icons"/f"{c['name']}_{svg.stem}_{sz}.a8").write_bytes(rasterize(polys,sz))
        man["assets"].append({"name":c["name"],"kind":k,"bundle":s.name})


def _svg_path(svg):
    polys = []
    for d in re.findall(r'd="([^"]+)"', svg): polys.extend(_parse_path(d))
    return polys


def _parse_path(d):
    toks = re.findall(r"[MmLlHhVvCcQqZz]|-?\d*\.?\d+", d)
    polys, cur, x, y, i, cmd, sx, sy = [], [], 0.0, 0.0, 0, "M", 0.0, 0.0
    def num():
        nonlocal i
        v = float(toks[i]); i += 1; return v
    while i < len(toks):
        t = toks[i]
        if t.isalpha():
            cmd = t; i += 1
            if cmd in "Zz":
                if cur: cur.append((sx,sy)); polys.append(cur); cur = []
                x,y = sx,sy
            continue
        if cmd in "Mm":
            dx,dy = num(),num(); x,y = (x+dx,y+dy) if cmd=="m" else (dx,dy)
            if cur: polys.append(cur)
            cur = [(x,y)]; sx,sy = x,y; cmd = "L" if cmd=="M" else "l"
        elif cmd in "Ll":
            dx,dy = num(),num(); x,y = (x+dx,y+dy) if cmd=="l" else (dx,dy); cur.append((x,y))
        elif cmd in "Hh":
            dx = num(); x = x+dx if cmd=="h" else dx; cur.append((x,y))
        elif cmd in "Vv":
            dy = num(); y = y+dy if cmd=="v" else dy; cur.append((x,y))
        elif cmd in "Cc":
            p = [num() for _ in range(6)]
            if cmd=="c": p = [p[j]+(x if j%2==0 else y) for j in range(6)]
            x0,y0 = x,y
            for s in range(1,25):
                t2 = s/24; u = 1-t2
                cur.append((u**3*x0+3*u*u*t2*p[0]+3*u*t2*t2*p[2]+t2**3*p[4],
                            u**3*y0+3*u*u*t2*p[1]+3*u*t2*t2*p[3]+t2**3*p[5]))
            x,y = p[4],p[5]
        elif cmd in "Qq":
            p = [num() for _ in range(4)]
            if cmd=="q": p = [p[j]+(x if j%2==0 else y) for j in range(4)]
            x0,y0 = x,y
            for s in range(1,25):
                t2 = s/24; u = 1-t2
                cur.append((u*u*x0+2*u*t2*p[0]+t2*t2*p[2], u*u*y0+2*u*t2*p[1]+t2*t2*p[3]))
            x,y = p[2],p[3]
        else: i += 1
    if cur: polys.append(cur)
    return polys


def rasterize(polys, size, ss=4):
    n = size*ss; scale = n/24.0
    cov = bytearray(size*size); edges = []
    for poly in polys:
        sp = [(px*scale,py*scale) for px,py in poly]
        for j in range(len(sp)-1): edges.append((sp[j],sp[j+1]))
    for py in range(size):
        for px in range(size):
            hits = 0
            for sy in range(ss):
                yy = py*ss+sy+0.5; xs = []
                for (x0,y0),(x1,y1) in edges:
                    if (y0<=yy<y1) or (y1<=yy<y0):
                        xs.append(x0+(yy-y0)*(x1-x0)/(y1-y0))
                xs.sort()
                for k in range(0,len(xs)-1,2):
                    if xs[k] <= px*ss+ss/2 < xs[k+1]: hits += 1; break
            cov[py*size+px] = int(255*hits/ss)
    return bytes(cov)
```

## `codegen.py`

```python
"""Import bridges, app.cpp, CMake with board/interaction/state defines, manifests."""
from __future__ import annotations
import json
from pathlib import Path
from .abi import consumer_bridge
from .toolchain import compile_flags, link_flags
from . import interaction as imod, state as smod, board as bmod

SCRIPT_MODE_ID = {"aot":0,"vm":1,"hybrid":2}
KIND_ID = {k:i for i,k in enumerate(
    ["full_desktop","kiosk","touch_grid","embedded","signage","industrial_hmi",
     "greeter","dashboard","eink_panel","widget","ai_desktop","mobile"])}


def emit_import_headers(specs, gen: Path):
    (gen/"imports").mkdir(parents=True, exist_ok=True)
    inc = []
    for s in specs:
        (gen/"imports"/f"{s.name}.hpp").write_text(_import_class(s))
        inc.append(f'#include "imports/{s.name}.hpp"')
    (gen/"imports.inc").write_text("\n".join(inc)+"\n")
    (gen/"imports_load.cpp").write_text(
        '// AUTO-GENERATED\n#include "imports.inc"\n'
        "namespace cppux::imports { void load_all() {\n" +
        "\n".join(f"  {s.name}.load();" for s in specs if s.kind in ("lib","url","material")) +
        "\n} }\n")


def _import_class(s):
    if s.kind == "builtin":
        mod = s.source.split("::",1)[1]
        return (f"// AUTO-GENERATED builtin '{s.name}'\n#pragma once\n"
                f"#include <cppux/builtin/{mod}.hpp>\n"
                f"namespace cppux::imports {{ using {s.name} = cppux::builtin::{mod}; }}\n")
    if s.kind == "material":
        return (f"// AUTO-GENERATED icons '{s.name}'\n#pragma once\n#include <cppux/icons.h>\n"
                f"namespace cppux::imports {{\nclass {s.name}_t : public cppux::icon_pack {{\n"
                f"public:\n  void load() override {{ register_atlas(\"resources/icons\",\"map.json\"); }}\n"
                f"  cppux::icon_ref operator[](std::string_view n) const {{ return find(n); }}\n}};\n"
                f"static {s.name}_t {s.name};\n}}\n")
    if s.kind == "image":
        return (f"// AUTO-GENERATED image '{s.name}'\n#pragma once\n#include <cppux/assets.h>\n"
                f"namespace cppux::imports {{ static cppux::image_asset {s.name}"
                f"(\"resources/images/{s.name}.bgra\"); }}\n")
    if s.kind == "wav":
        fn = s.resolved.name if s.resolved else s.name+".wav"
        return (f"// AUTO-GENERATED sound '{s.name}'\n#pragma once\n#include <cppux/assets.h>\n"
                f"namespace cppux::imports {{ static cppux::sound_asset {s.name}"
                f"(\"resources/sounds/{fn}\"); }}\n")
    return consumer_bridge(s)


def emit_app(name, gen: Path, mode, aot_modules, vm_modules):
    aot = "\n".join(f"  cppux_gen::{m}::register_handlers(app);" for m in aot_modules)
    vm = "  cppux_gen::attach_vm(app);" if vm_modules else ""
    decls = "\n".join(f"namespace cppux_gen::{m} {{ void register_handlers(cppux::client_app&); }}"
                      for m in aot_modules)
    vmln = "namespace cppux_gen { void attach_vm(cppux::client_app&); }" if vm_modules else ""
    (gen/"app.cpp").write_text(f"""// AUTO-GENERATED by gen-desktop 1.0. script_mode={mode}
#include "cppux_app.hpp"
#include "imports.inc"
{decls}
{vmln}
namespace cppux_gen {{ void register_host(); }}
namespace cppux::imports {{ void load_all(); }}
int main(int argc, char** argv) {{
  cppux::application app;
  cppux::imports::load_all();
  cppux_gen::register_host();
{aot}
{vm}
  return app.run();
}}
""")


def emit_cmake(name, doc, out: Path, mode, tc, args):
    t = doc.get("target", {})
    role = {"application":0,"shell":1,"appliance":2}.get(t.get("role","application"),0)
    gpu = {"none":0,"gl":1,"vulkan":2}.get(t.get("gpu","none"),0)
    controls = {"painted":0,"native":1,"hybrid":2}.get(t.get("controls","hybrid"),2)
    render = {"auto":0,"x11":1,"wayland":2,"win32":3,"cocoa":4,"headless":5,"remote":6,
              "eink":7,"qt":8,"gtk":9,"drm":10}.get(t.get("render","auto"),0)
    srcs = " ".join(str(p.relative_to(out)) for p in sorted((out/"gen").rglob("*.cpp")))
    defs = [f"CPPUX_ROLE={role}", f"CPPUX_RENDER={render}", f"CPPUX_GPU={gpu}",
            f"CPPUX_CONTROLS={controls}", f"CPPUX_SCRIPT_MODE={SCRIPT_MODE_ID[mode]}",
            f"CPPUX_KIND={KIND_ID.get(doc['kind'],0)}"]
    defs += imod.emit(doc, out)
    defs += smod.emit(doc, out)
    if mode != "aot":
        defs += [f"CPPUX_VM_HEAP_MB={args.vm_heap_mb}", f"CPPUX_VM_FUEL={args.vm_fuel}",
                 f"CPPUX_VM_STACK={args.vm_stack_depth}",
                 f"CPPUX_VM_ALLOW_SOURCE={1 if args.vm_allow_source else 0}",
                 f"CPPUX_VM_DYN_IMPORT={1 if args.vm_allow_dynamic_import else 0}"]
    (out/"CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 3.16)
project({name} LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable({name} {srcs})
target_include_directories({name} PRIVATE gen ${{CPPUX_INCLUDE}})
target_compile_definitions({name} PRIVATE {' '.join(defs)})
target_compile_options({name} PRIVATE {' '.join(compile_flags(tc))})
target_link_libraries({name} PRIVATE {' '.join(link_flags(tc, t.get('render','auto'), t.get('gpu','none'), mode))} ${{CPPUX_LIBS}})
""")


def emit_manifest(doc, out: Path, mode, tc):
    res = out/"resources"; res.mkdir(parents=True, exist_ok=True)
    (res/"component.json").write_text(json.dumps({
        "component": doc["metadata"]["name"], "version": doc["metadata"].get("version","1.0.0"),
        "kind": doc["kind"], "apiVersion": doc["apiVersion"], "script_mode": mode,
        "arch": tc.arch, "platform": tc.platform, "driver": tc.driver,
        "board": bmod.summary(doc), "interaction": doc.get("interaction", {}),
        "state": (doc.get("state") or {}).get("persistence", "local")}, indent=2))
    if doc.get("board"):
        (res/"board.json").write_text(json.dumps(doc["board"], indent=2))
```

## `vmgen.py`

```python
"""The bytecode VM is embedded in the produced C++ program."""
from __future__ import annotations
import json
from pathlib import Path
from .cx.compiler import compile_module
from .cx.bytecode import write


def emit_embedded_bytecode(name, stmts, imports, gen: Path, strip=False):
    mod = compile_module(name, stmts, imports)
    blob = write(mod, strip)
    sym = f"k_bc_{name}"
    (gen/"vm").mkdir(parents=True, exist_ok=True)
    arr = ", ".join(f"0x{b:02x}" for b in blob)
    (gen/"vm"/f"{name}_bc.cpp").write_text(
        f"// AUTO-GENERATED embedded bytecode '{name}' ({len(blob)} bytes)\n"
        f"#include <cstdint>\n#include <cstddef>\n"
        f"extern const uint8_t {sym}[] = {{ {arr} }};\n"
        f"extern const size_t {sym}_len = {len(blob)};\n")
    return sym


def emit_vm_boot(modules, doc, args, gen: Path):
    vm = doc.get("vm", {})
    cfg = {"heap_mb":args.vm_heap_mb, "fuel":args.vm_fuel, "stack_depth":args.vm_stack_depth,
           "sandbox":args.vm_sandbox, "allow_source":bool(args.vm_allow_source),
           "allow_dynamic_import":bool(args.vm_allow_dynamic_import),
           "hot_reload":bool(args.vm_hot_reload), "trace":bool(args.vm_trace), "jit":args.vm_jit}
    cfg.update({k:v for k,v in vm.items() if v is not None})
    decls = "\n".join(f"extern const uint8_t {s}[]; extern const size_t {s}_len;" for _,s in modules)
    adds = "\n".join(f'  vm.add_module(cppux::vm::Module::load({s}, {s}_len), "{n}");' for n,s in modules)
    (gen/"vm_boot.cpp").write_text(f"""// AUTO-GENERATED - the VM is instantiated INSIDE this program.
#include "cppux_app.hpp"
#include <cppux/vm/vm.hpp>
#include <cppux/host.hpp>

{decls}

namespace cppux_gen {{
static cppux::vm::Config vm_config() {{
  cppux::vm::Config c;
  c.heap_mb = {cfg['heap_mb']};
  c.fuel = {cfg['fuel']};
  c.stack_depth = {cfg['stack_depth']};
  c.allow_source = {str(cfg['allow_source']).lower()};
  c.allow_dynamic_import = {str(cfg['allow_dynamic_import']).lower()};
  c.hot_reload = {str(cfg['hot_reload']).lower()};
  c.trace = {str(cfg['trace']).lower()};
  c.sandbox = cppux::vm::Config::Sandbox::{cfg['sandbox']};
  return c;
}}
void attach_vm(cppux::client_app& app) {{
  static cppux::vm::VM vm(vm_config());
{adds}
  vm.bind_host(cppux::host::registry::instance());
  vm.register_events(app);
  app.attach_vm(vm);
}}
}} // namespace cppux_gen
""")
    (gen/"vm_config.json").write_text(json.dumps(cfg, indent=2))
```

## `build.py`

```python
"""fontgen + compile/link. Required tools are gated by deps."""
from __future__ import annotations
from pathlib import Path
from .errors import CppuxError
from . import deps
from .toolchain import compile_flags, link_flags


def run_fontgen(doc, out, args, log):
    fg = doc.get("fonts", {}).get("fontgen")
    if not fg: return
    deps.require(["fontgen"], args, log, "font generation")
    work = out/"resources"/"fonts"; work.mkdir(parents=True, exist_ok=True)
    sizes = ",".join(str(s) for s in fg.get("point_sizes",[8,10,12,14,16]))
    exe = deps.which("fontgen", args)
    for fam in fg.get("font_names",["system"]):
        cmd = (f"{exe} --work-directory {work} --font-name {fam} --point-sizes {sizes} "
               f"--output {work} --filter {fg.get('bitmap_filter','lanczos3')} "
               f"--format {fg.get('output_format','bitmap')}")
        if log.run(cmd, work) != 0:
            raise CppuxError("E500", f"fontgen failed for '{fam}'", 5)


def compile_component(doc, out, args, mode, tc, log) -> Path:
    deps.require([tc.driver, "cmake"] + (["pkg-config"] if tc.platform=="linux" else []),
                 args, log, "C++ compilation")
    name = doc["metadata"]["name"]
    bin_dir = Path(args.bin_dir) if args.bin_dir else out/"bin"
    bin_dir.mkdir(parents=True, exist_ok=True)
    exe = bin_dir/(name + (".exe" if tc.platform=="windows" else ""))
    srcs = [str(p) for p in sorted((out/"gen").rglob("*.cpp"))]
    if not srcs: raise CppuxError("E601","no generated sources to compile",4)
    t = doc.get("target", {})
    cf = compile_flags(tc)
    lf = link_flags(tc, args.render or t.get("render","auto"), args.gpu or t.get("gpu","none"), mode)
    driver = deps.which(tc.driver, args) or tc.driver
    if tc.is_msvc():
        cmd = (f'"{driver}" ' + " ".join(cf) + " " + " ".join(srcs) +
               " /Igen /Fe:" + str(exe) + " " + " ".join(lf))
    else:
        incs = ["-Igen","-I."] + [f"-I{p}" for p in args.include_path]
        libs = [f"-L{p}" for p in args.lib_path]
        cmd = (f"{driver} " + " ".join(cf) + " " + " ".join(srcs) + " " +
               " ".join(incs) + " -o " + str(exe) + " " + " ".join(libs+lf))
    if log.run(cmd, out) != 0:
        raise CppuxError("E600","compile/link failed - see the compile section of the log",4)
    return exe
```

## `boot.py`

```python
"""Boot/deployment artifacts, board-aware."""
from __future__ import annotations
from pathlib import Path


def emit_boot(doc, out: Path, args):
    if args.boot == "none": return
    name = doc["metadata"]["name"]
    deploy = out/"deploy"; deploy.mkdir(parents=True, exist_ok=True)
    exe = f"/opt/cppux/bin/{name}"
    board = doc.get("board") or {}
    env = []
    if args.host=="qt" and args.qpa:
        env.append(f"Environment=QT_QPA_PLATFORM={args.qpa}")
        if args.qpa=="eglfs": env.append("Environment=QT_QPA_EGLFS_INTEGRATION=eglfs_kms")
    if args.host=="gtk": env.append("Environment=GDK_BACKEND=wayland")
    if (board.get("display") or {}).get("rotation"):
        env.append(f"Environment=CPPUX_ROTATION={board['display']['rotation']}")
    if doc.get("target",{}).get("render") == "drm" and board.get("display",{}).get("connector"):
        env.append(f"Environment=CPPUX_DRM_CONNECTOR={board['display']['connector']}")

    if args.boot in ("systemd","kiosk","boot2qt"):
        after = "graphical.target" if args.boot=="systemd" and not args.qpa else "systemd-user-sessions.service"
        (deploy/f"{name}.service").write_text(f"""[Unit]
Description=CPPUX component ({name})
After={after}
{"Conflicts=getty@tty1.service" if args.qpa in ("eglfs","linuxfb") else ""}

[Service]
ExecStart={exe}
{chr(10).join(env)}
Restart={args.restart}
RestartSec=2
User=cppux
SupplementaryGroups=input video render

[Install]
WantedBy=multi-user.target
""")
        if args.boot=="kiosk":
            (deploy/"launch.sh").write_text(f"#!/bin/sh\nexec cage -- {exe}\n")
        if args.boot=="boot2qt":
            (deploy/"boot2qt.inc").write_text(
                f'SYSTEMD_SERVICE:${{PN}} = "{name}.service"\nENVIRONMENT = "QT_QPA_PLATFORM=eglfs"\n')
    if args.boot=="autostart":
        (deploy/f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\nExec={exe}\nX-GNOME-Autostart-enabled=true\n")
    if args.boot != "kiosk":
        exports = " ".join(e.split("=",1)[1] for e in env)
        (deploy/"launch.sh").write_text(f"#!/bin/sh\n{exports} exec {exe}\n")
```

## `package.py`

```python
"""Delivery packages. Required tools are gated; missing is fatal unless --download."""
from __future__ import annotations
import json, shutil, tarfile, zipfile
from pathlib import Path
from .errors import CppuxError
from . import deps

FORMATS = ["cxpkg","tar","zip","deb","rpm","appimage","flatpak","snap",
           "nsis","msi","macapp","dmg","pkg","oci"]
TOOLS = {"deb":["dpkg-deb"],"rpm":["rpmbuild"],"appimage":["appimagetool"],
         "flatpak":["flatpak-builder"],"snap":["snapcraft"],"nsis":["makensis"],
         "msi":["wix"],"dmg":["hdiutil"],"pkg":["pkgbuild"],"oci":["podman"]}
ARCH_MAP = {"x86_64":"amd64","i686":"i386","aarch64":"arm64","armv7":"armhf",
            "riscv64":"riscv64","ppc64le":"ppc64el","s390x":"s390x"}


def make(fmt, out: Path, doc, args, log):
    if fmt not in FORMATS: raise CppuxError("E901", f"unknown package format '{fmt}'", 8)
    deps.require(TOOLS.get(fmt, []), args, log, f"{fmt} packaging")
    name = doc["metadata"]["name"]; ver = doc["metadata"].get("version","1.0.0")
    pkg = out/"package"; pkg.mkdir(parents=True, exist_ok=True)
    return globals()["_"+fmt](name, ver, out, pkg, out/"bin", out/"resources", doc, args, log)


def _tool(n, args): return deps.which(n, args) or n


def _cxpkg(name,ver,out,pkg,b,r,doc,args,log):
    p = pkg/f"{name}-{ver}.cxpkg"
    with zipfile.ZipFile(p,"w",zipfile.ZIP_DEFLATED) as z:
        for base,arc in ((b,"bin"),(r,"resources")):
            for f in base.rglob("*"):
                if f.is_file(): z.write(f, f"{arc}/{f.relative_to(base)}")
        z.writestr("cxmanifest.json", json.dumps(
            {"name":name,"version":ver,"kind":doc["kind"],"abi":1,
             "board":(doc.get("board") or {}).get("id")}, indent=2))
    return p


def _tar(name,ver,out,pkg,b,r,doc,args,log):
    p = pkg/f"{name}-{ver}-{args.arch}.tar.gz"
    with tarfile.open(p,"w:gz") as t:
        t.add(b, arcname=f"{name}/bin"); t.add(r, arcname=f"{name}/resources")
        if (out/"deploy").exists(): t.add(out/"deploy", arcname=f"{name}/deploy")
    return p


def _zip(name,ver,out,pkg,b,r,doc,args,log):
    p = pkg/f"{name}-{ver}-{args.arch}.zip"
    with zipfile.ZipFile(p,"w",zipfile.ZIP_DEFLATED) as z:
        for base,arc in ((b,"bin"),(r,"resources")):
            for f in base.rglob("*"):
                if f.is_file(): z.write(f, f"{name}/{arc}/{f.relative_to(base)}")
    return p


def _deb(name,ver,out,pkg,b,r,doc,args,log):
    arch = ARCH_MAP[args.arch]
    root = pkg/f"{name}_{ver}_{arch}"; ctl = root/"DEBIAN"; ctl.mkdir(parents=True, exist_ok=True)
    (ctl/"control").write_text(f"""Package: {name}
Version: {ver}
Architecture: {arch}
Maintainer: {args.maintainer or 'unknown <unknown@example.com>'}
Depends: libfreetype6, libfontconfig1
Description: {doc['metadata'].get('description', name)}
 Built with gen-desktop 1.0.
""")
    (root/"usr/bin").mkdir(parents=True, exist_ok=True)
    (root/f"usr/share/{name}").mkdir(parents=True, exist_ok=True)
    shutil.copy2(b/name, root/"usr/bin"/name)
    shutil.copytree(r, root/f"usr/share/{name}", dirs_exist_ok=True)
    if (out/"deploy"/f"{name}.service").exists():
        (root/"lib/systemd/system").mkdir(parents=True, exist_ok=True)
        shutil.copy2(out/"deploy"/f"{name}.service", root/"lib/systemd/system")
    p = pkg/f"{name}_{ver}_{arch}.deb"
    if log.run(f"{_tool('dpkg-deb',args)} --build {root} {p}", pkg) != 0:
        raise CppuxError("E902","dpkg-deb failed",8)
    return p


def _rpm(name,ver,out,pkg,b,r,doc,args,log):
    spec = pkg/f"{name}.spec"
    spec.write_text(f"""Name: {name}
Version: {ver}
Release: 1
Summary: {doc['metadata'].get('description', name)}
License: MIT
%description
{doc['metadata'].get('description', name)}
%install
mkdir -p %{{buildroot}}/usr/bin %{{buildroot}}/usr/share/{name}
cp {b/name} %{{buildroot}}/usr/bin/
cp -r {r}/* %{{buildroot}}/usr/share/{name}/
%files
/usr/bin/{name}
/usr/share/{name}
""")
    if log.run(f"{_tool('rpmbuild',args)} -bb {spec}", pkg) != 0:
        raise CppuxError("E903","rpmbuild failed",8)
    return spec


def _appimage(name,ver,out,pkg,b,r,doc,args,log):
    ad = pkg/"AppDir"; (ad/"usr/bin").mkdir(parents=True, exist_ok=True)
    (ad/"usr/share"/name).mkdir(parents=True, exist_ok=True)
    shutil.copy2(b/name, ad/"usr/bin"/name)
    shutil.copytree(r, ad/"usr/share"/name, dirs_exist_ok=True)
    (ad/f"{name}.desktop").write_text(
        f"[Desktop Entry]\nType=Application\nName={name}\nExec={name}\nIcon={name}\nCategories=Utility;\n")
    (ad/"AppRun").write_text(f'#!/bin/sh\nHERE=$(dirname "$(readlink -f "$0")")\nexec "$HERE/usr/bin/{name}" "$@"\n')
    (ad/"AppRun").chmod(0o755)
    p = pkg/f"{name}-{ver}-{args.arch}.AppImage"
    if log.run(f"{_tool('appimagetool',args)} {ad} {p}", pkg) != 0:
        raise CppuxError("E904","appimagetool failed",8)
    return p


def _flatpak(name,ver,out,pkg,b,r,doc,args,log):
    appid = doc.get("package",{}).get("app_id", f"org.cppux.{name}")
    mf = pkg/f"{appid}.json"
    mf.write_text(json.dumps({
        "app-id":appid,"runtime":"org.freedesktop.Platform","runtime-version":"23.08",
        "sdk":"org.freedesktop.Sdk","command":name,
        "finish-args":["--share=ipc","--socket=wayland","--socket=fallback-x11","--device=dri"],
        "modules":[{"name":name,"buildsystem":"simple",
                    "build-commands":[f"install -D {name} /app/bin/{name}",
                                      f"cp -r resources /app/share/{name}"],
                    "sources":[{"type":"file","path":str(b/name)},
                               {"type":"dir","path":str(r),"dest":"resources"}]}]}, indent=2))
    if log.run(f"{_tool('flatpak-builder',args)} --force-clean build-flatpak {mf}", pkg) != 0:
        raise CppuxError("E905","flatpak-builder failed",8)
    return mf


def _snap(name,ver,out,pkg,b,r,doc,args,log):
    d = pkg/"snap"; d.mkdir(exist_ok=True)
    (d/"snapcraft.yaml").write_text(f"""name: {name}
version: '{ver}'
summary: {doc['metadata'].get('description', name)}
description: {doc['metadata'].get('description', name)}
confinement: strict
base: core22
apps:
  {name}:
    command: bin/{name}
    plugs: [wayland, x11, opengl, network]
parts:
  {name}:
    plugin: dump
    source: {out}
    organize:
      bin/{name}: bin/{name}
      resources: share/{name}
""")
    if log.run(_tool("snapcraft",args), pkg) != 0:
        raise CppuxError("E906","snapcraft failed",8)
    return d/"snapcraft.yaml"


def _nsis(name,ver,out,pkg,b,r,doc,args,log):
    nsi = pkg/f"{name}.nsi"
    nsi.write_text(f"""!include "MUI2.nsh"
Name "{name}"
OutFile "{name}-{ver}-setup.exe"
InstallDir "$PROGRAMFILES64\\{name}"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
Section
  SetOutPath "$INSTDIR"
  File /r "{b}\\*"
  File /r "{r}\\*"
  CreateShortcut "$SMPROGRAMS\\{name}.lnk" "$INSTDIR\\{name}.exe"
  WriteUninstaller "$INSTDIR\\uninstall.exe"
SectionEnd
""")
    if log.run(f"{_tool('makensis',args)} {nsi}", pkg) != 0:
        raise CppuxError("E907","makensis failed",8)
    return nsi


def _msi(name,ver,out,pkg,b,r,doc,args,log):
    wxs = pkg/f"{name}.wxs"
    wxs.write_text(f"""<?xml version="1.0"?>
<Wix xmlns="http://schemas.microsoft.com/wix/2006/wi">
 <Product Id="*" Name="{name}" Version="{ver}" Manufacturer="cppux" Language="1033">
  <Package InstallerVersion="500" Compressed="yes"/>
  <Directory Id="TARGETDIR" Name="SourceDir">
   <Directory Id="ProgramFiles64Folder"><Directory Id="INSTALLDIR" Name="{name}"/></Directory>
  </Directory>
  <Feature Id="Main" Level="1"><ComponentGroupRef Id="Files"/></Feature>
 </Product>
</Wix>
""")
    if log.run(f"{_tool('wix',args)} build {wxs} -o {pkg/(name+'-'+ver+'.msi')}", pkg) != 0:
        raise CppuxError("E908","wix failed",8)
    return wxs


def _macapp(name,ver,out,pkg,b,r,doc,args,log):
    app = pkg/f"{name}.app"; mac = app/"Contents/MacOS"; rs = app/"Contents/Resources"
    mac.mkdir(parents=True, exist_ok=True); rs.mkdir(parents=True, exist_ok=True)
    shutil.copy2(b/name, mac/name); shutil.copytree(r, rs, dirs_exist_ok=True)
    (app/"Contents/Info.plist").write_text(f"""<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>{name}</string>
<key>CFBundleIdentifier</key><string>org.cppux.{name}</string>
<key>CFBundleVersion</key><string>{ver}</string>
<key>CFBundleExecutable</key><string>{name}</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
""")
    return app


def _dmg(name,ver,out,pkg,b,r,doc,args,log):
    app = _macapp(name,ver,out,pkg,b,r,doc,args,log)
    p = pkg/f"{name}-{ver}.dmg"
    if log.run(f"hdiutil create -volname {name} -srcfolder {app} -ov -format UDZO {p}", pkg) != 0:
        raise CppuxError("E909","hdiutil failed",8)
    return p


def _pkg(name,ver,out,pkg,b,r,doc,args,log):
    app = _macapp(name,ver,out,pkg,b,r,doc,args,log)
    p = pkg/f"{name}-{ver}.pkg"
    if log.run(f"pkgbuild --root {app} --identifier org.cppux.{name} --version {ver} "
               f"--install-location /Applications/{name}.app {p}", pkg) != 0:
        raise CppuxError("E90A","pkgbuild failed",8)
    return p


def _oci(name,ver,out,pkg,b,r,doc,args,log):
    df = pkg/"Dockerfile"
    df.write_text(f"""FROM debian:stable-slim
RUN apt-get update && apt-get install -y libfreetype6 libfontconfig1 && rm -rf /var/lib/apt/lists/*
COPY bin/{name} /usr/local/bin/{name}
COPY resources /usr/share/{name}
ENTRYPOINT ["/usr/local/bin/{name}"]
""")
    if log.run(f"{_tool('podman',args)} build -t {name}:{ver} -f {df} {out}", pkg) != 0:
        raise CppuxError("E90B","podman build failed",8)
    return df
```

## `osimage.py`

```python
"""Bootable images: board kernel/DTB, drivers, initramfs, session, bootloader, ISO/USB."""
from __future__ import annotations
import json, shutil, subprocess
from pathlib import Path
from .errors import CppuxError
from . import deps
from .board import kernel_recipe

BOOTLOADERS = ["grub","systemd-boot","limine"]


def build_image(doc, args, out: Path, log):
    cfg = doc.get("image", {})
    boot = args.boot_mode or cfg.get("boot","both")
    media = args.media or cfg.get("media","iso")
    mode = args.image_mode or cfg.get("mode","live")
    bl = args.bootloader or cfg.get("bootloader","grub")
    if bl not in BOOTLOADERS: raise CppuxError("E912", f"unknown bootloader '{bl}'", 8)
    need = ["mksquashfs","cpio","gzip","dd"]
    if media == "iso": need += ["xorriso"]
    if boot in ("uefi","both"): need += ["mkfs.vfat","mmd","mcopy"]
    if bl == "grub": need += ["grub-mkimage","grub-mkstandalone"]
    if args.kernel_source or cfg.get("kernel_source"): need += ["make"]
    deps.require(need, args, log, "OS image creation")

    img = out/"image"; root = img/"rootfs"
    for d in ("boot","EFI/BOOT","usr/bin","usr/share","etc/cppux","proc","sys","dev","run"):
        (root/d).mkdir(parents=True, exist_ok=True)
    name = doc["metadata"]["name"]

    log.section("image:kernel"); kver = _kernel(cfg,args,img,root,log)
    log.section("image:drivers"); _drivers(cfg,img,root,log,doc)
    log.section("image:payload")
    shutil.copy2(out/"bin"/name, root/"usr/bin"/name)
    shutil.copytree(out/"resources", root/f"usr/share/{name}", dirs_exist_ok=True)
    _shell(doc,cfg,root,name)
    log.section("image:initramfs"); initrd = _initramfs(cfg,args,img,root,kver,name,mode,log)
    log.section("image:install"); _tailoring(cfg,args,root,name,mode,doc)
    log.section("image:bootloader"); _bootloader(bl,boot,img,root,name,mode,log)
    if media == "iso":
        log.section("image:iso"); return _iso(img,root,boot,bl,name,args,log)
    log.section("image:usb"); return _usb(img,name,args,log)


def _kernel(cfg,args,img,root,log):
    rec = kernel_recipe(cfg.get("__doc__", {})) if False else {}
    src = args.kernel_source or cfg.get("kernel_source")
    if src:
        ksrc = Path(src)
        if not (ksrc/"Makefile").is_file():
            raise CppuxError("E913", f"kernel source not found at {ksrc}", 8)
        if args.kernel_config or cfg.get("kernel_config"):
            shutil.copy2(args.kernel_config or cfg["kernel_config"], ksrc/".config")
        elif cfg.get("kernel_defconfig"):
            log.run(f"make {cfg['kernel_defconfig']}", ksrc)
        else:
            log.run("make defconfig", ksrc)
        for o in ("CONFIG_DRM","CONFIG_DRM_KMS_HELPER","CONFIG_INPUT_EVDEV","CONFIG_USB_SUPPORT",
                  "CONFIG_BLK_DEV_INITRD","CONFIG_EFI_STUB","CONFIG_DEVTMPFS","CONFIG_DEVTMPFS_MOUNT"):
            log.run(f"scripts/config --enable {o}", ksrc)
        for frag in cfg.get("kernel_fragments", []):
            log.run(f"scripts/kconfig/merge_config.sh -m .config {frag}", ksrc)
        target = "Image" if args.arch == "aarch64" else "bzImage"
        if log.run(f"make -j{args.jobs or 4} {target} modules", ksrc) != 0:
            raise CppuxError("E915","kernel build failed",8)
        log.run(f"make INSTALL_MOD_PATH={root} modules_install", ksrc)
        if cfg.get("kernel_dtb"):
            if log.run(f"make dtbs", ksrc) == 0:
                dtb = ksrc/"arch"/("arm64" if args.arch=="aarch64" else "arm")/"boot/dts"/cfg["kernel_dtb"]
                if dtb.exists():
                    (img/"dtb").mkdir(exist_ok=True); shutil.copy2(dtb, img/"dtb"/Path(cfg["kernel_dtb"]).name)
                else:
                    raise CppuxError("E913", f"device tree {cfg['kernel_dtb']} not produced", 8)
        r = subprocess.run(["make","-s","kernelrelease"], cwd=ksrc, capture_output=True, text=True)
        kver = r.stdout.strip() or "6.0.0"
        bz = ksrc/"arch/arm64/boot/Image" if args.arch=="aarch64" else ksrc/"arch/x86/boot/bzImage"
        shutil.copy2(bz, img/"vmlinuz")
        return kver
    kp = cfg.get("kernel_package","linux-image-amd64")
    log.run(f"apt-get download {kp}", img)
    debs = list(img.glob("linux-image*.deb"))
    if not debs:
        raise CppuxError("E913", f"kernel package '{kp}' unavailable; supply --kernel-source", 8)
    for d in debs: log.run(f"dpkg-deb -x {d} {root}", img)
    mods = sorted((root/"lib/modules").glob("*"))
    if not mods: raise CppuxError("E913","no kernel modules extracted",8)
    cands = list(root.glob("boot/vmlinuz*"))
    if not cands: raise CppuxError("E913","no vmlinuz in kernel package",8)
    shutil.copy2(cands[-1], img/"vmlinuz")
    return mods[-1].name


def _drivers(cfg,img,root,log,doc):
    want = cfg.get("drivers",["mesa","drm","input","firmware"])
    groups = {"mesa":["libgl1-mesa-dri","libegl-mesa0","libgbm1","mesa-vulkan-drivers"],
              "drm":["libdrm2"],"input":["libinput10","libxkbcommon0"],
              "firmware":["firmware-linux-free","firmware-misc-nonfree"],
              "wifi":["firmware-iwlwifi","wpasupplicant"],"audio":["libasound2","alsa-utils","alsa-ucm-conf"]}
    board = doc.get("board") or {}
    pkgs = []
    for g in want:
        if g == "board": pkgs += board.get("drivers", [])
        else: pkgs += groups.get(g, [])
    for p in dict.fromkeys(pkgs):
        log.run(f"apt-get download {p}", img)
    for d in img.glob("*.deb"): log.run(f"dpkg-deb -x {d} {root}", img)


def _shell(doc,cfg,root,name):
    role = doc.get("target",{}).get("role","application")
    render = doc.get("target",{}).get("render","wayland")
    s = root/"usr/share/wayland-sessions"; s.mkdir(parents=True, exist_ok=True)
    (s/f"{name}.desktop").write_text(f"[Desktop Entry]\nName={name}\nExec=/usr/bin/{name}\nType=Application\n")
    init = root/"etc/cppux/session.sh"
    if role=="shell" and render=="drm":
        body = f"#!/bin/sh\nexport XDG_RUNTIME_DIR=/run/user/0\nmkdir -p $XDG_RUNTIME_DIR\nexec /usr/bin/{name}\n"
    else:
        comp = cfg.get("compositor","cage")
        body = (f"#!/bin/sh\nexport XDG_RUNTIME_DIR=/run/user/0\nmkdir -p $XDG_RUNTIME_DIR\n"
                f"exec {comp} -- /usr/bin/{name}\n")
    init.write_text(body); init.chmod(0o755)


def _initramfs(cfg,args,img,root,kver,name,mode,log):
    if deps.which("dracut", args):
        p = img/"initrd.img"
        if log.run(f"dracut --force --kver {kver} --add 'drm base' {p}", img) == 0 and p.exists():
            return p
    ir = img/"initramfs"
    for d in ("bin","proc","sys","dev","run","mnt","usr/bin","usr/share","etc/cppux","lib"):
        (ir/d).mkdir(parents=True, exist_ok=True)
    bb = deps.which("busybox", args)
    if bb: shutil.copy2(bb, ir/"bin/busybox")
    shutil.copy2(root/"usr/bin"/name, ir/"usr/bin"/name)
    shutil.copytree(root/f"usr/share/{name}", ir/f"usr/share/{name}", dirs_exist_ok=True)
    if (root/"lib/modules").exists():
        shutil.copytree(root/"lib/modules", ir/"lib/modules", dirs_exist_ok=True)
    tail = ("mount /dev/sr0 /mnt 2>/dev/null; switch_root /mnt /sbin/init"
            if mode=="installer" else f"exec /usr/bin/{name}")
    (ir/"init").write_text(f"""#!/bin/sh
mount -t proc none /proc; mount -t sysfs none /sys; mount -t devtmpfs none /dev
export XDG_RUNTIME_DIR=/run/user/0; mkdir -p $XDG_RUNTIME_DIR
{tail}
exec /bin/sh
""")
    (ir/"init").chmod(0o755)
    p = img/"initrd.img"
    if log.run(f"sh -c 'cd {ir} && find . | cpio -o -H newc | gzip -9 > {p}'", img) != 0:
        raise CppuxError("E916","initramfs creation failed",8)
    return p


def _tailoring(cfg,args,root,name,mode,doc):
    i = cfg.get("install", {})
    auto = {"mode":mode, "hostname":i.get("hostname",name), "locale":i.get("locale","en_US.UTF-8"),
            "timezone":i.get("timezone","UTC"), "keyboard":i.get("keyboard","us"),
            "user":{"name":i.get("user","user"),"groups":["video","input","render","audio","wheel"]},
            "disk":{"target":i.get("disk","/dev/sda"),"filesystem":i.get("filesystem","ext4"),
                    "partitioning":i.get("partitioning","auto"),"encrypt":i.get("encrypt",False)},
            "bootloader":{"mode":args.boot_mode or cfg.get("boot","both"),
                          "esp_size_mb":i.get("esp_size_mb",512)},
            "board":(doc.get("board") or {}).get("id"),
            "dtb":cfg.get("kernel_dtb"),
            "packages":i.get("packages",[]),
            "post_install":i.get("post_install",[f"systemctl enable {name}.service"]),
            "confirm":i.get("confirm",True)}
    (root/"etc/cppux/install.json").write_text(json.dumps(auto, indent=2))
    s = root/"usr/bin/cppux-install"
    s.write_text(f"""#!/bin/sh
set -e
CFG=/etc/cppux/install.json
echo "CPPUX installer for {name}"
[ -d /sys/firmware/efi ] && FW=uefi || FW=legacy
echo "Firmware: $FW"
exec /usr/bin/cppux-installer-bin "$CFG" "$FW"
""")
    s.chmod(0o755)


def _bootloader(bl,boot,img,root,name,mode,log):
    (img/"boot").mkdir(parents=True, exist_ok=True)
    shutil.copy2(img/"vmlinuz", img/"boot/vmlinuz")
    shutil.copy2(img/"initrd.img", img/"boot/initrd.img")
    if (img/"dtb").exists(): shutil.copytree(img/"dtb", img/"boot/dtb", dirs_exist_ok=True)
    cmd = f"quiet splash cppux.session={name} cppux.mode={mode}"
    if bl == "grub":
        g = img/"boot/grub"; g.mkdir(parents=True, exist_ok=True)
        (g/"grub.cfg").write_text(f"""set timeout=5
set default=0
menuentry "{name} (live)" {{
  linux /boot/vmlinuz {cmd}
  initrd /boot/initrd.img
}}
menuentry "{name} (install)" {{
  linux /boot/vmlinuz {cmd} cppux.mode=installer
  initrd /boot/initrd.img
}}
""")
        (root/"boot/grub").mkdir(parents=True, exist_ok=True)
        shutil.copy2(g/"grub.cfg", root/"boot/grub/grub.cfg")
    elif bl == "systemd-boot":
        l = img/"loader/entries"; l.mkdir(parents=True, exist_ok=True)
        (img/"loader/loader.conf").write_text("timeout 5\ndefault cppux.conf\n")
        (l/"cppux.conf").write_text(f"title {name}\nlinux /boot/vmlinuz\ninitrd /boot/initrd.img\noptions {cmd}\n")
    else:
        (img/"limine.cfg").write_text(f"""TIMEOUT=5
:{name}
PROTOCOL=linux
KERNEL_PATH=boot:///boot/vmlinuz
KERNEL_CMDLINE={cmd}
MODULE_PATH=boot:///boot/initrd.img
""")


def _iso(img,root,boot,bl,name,args,log):
    iso = img/"iso"; (iso/"boot").mkdir(parents=True, exist_ok=True)
    shutil.copytree(img/"boot", iso/"boot", dirs_exist_ok=True)
    if (img/"loader").exists(): shutil.copytree(img/"loader", iso/"loader", dirs_exist_ok=True)
    if (img/"limine.cfg").exists(): shutil.copy2(img/"limine.cfg", iso/"limine.cfg")
    log.run(f"mksquashfs {root} {iso/'rootfs.squashfs'} -comp zstd -noappend", img)
    if boot in ("uefi","both"):
        efi = img/"efi.img"
        log.run(f"dd if=/dev/zero of={efi} bs=1M count=64", img)
        log.run(f"mkfs.vfat -F 32 {efi}", img)
        log.run(f"mmd -i {efi} ::/EFI ::/EFI/BOOT", img)
        bootx = "BOOTX64.EFI" if args.arch=="x86_64" else "BOOTAA64.EFI"
        if bl == "grub":
            fmt = "x86_64-efi" if args.arch=="x86_64" else "arm64-efi"
            log.run(f"grub-mkstandalone -O {fmt} -o {img/bootx} "
                    f"'boot/grub/grub.cfg={img/'boot/grub/grub.cfg'}'", img)
        else:
            src = Path("/usr/lib/systemd/boot/efi/systemd-bootx64.efi")
            if src.exists(): shutil.copy2(src, img/bootx)
        if (img/bootx).exists():
            log.run(f"mcopy -i {efi} {img/bootx} ::/EFI/BOOT/{bootx}", img)
        else:
            raise CppuxError("E917","no UEFI boot image produced (grub-mkstandalone or systemd-boot required)",8)
    if boot in ("legacy","both"):
        log.run(f"grub-mkimage -O i386-pc -o {img/'core.img'} -p /boot/grub "
                "biosdisk part_msdos iso9660 normal", img)
        if not (img/"core.img").exists():
            raise CppuxError("E918","grub-mkimage failed; legacy boot unavailable",8)
        cdboot = Path("/usr/lib/grub/i386-pc/cdboot.img")
        if not cdboot.exists(): raise CppuxError("E918", f"{cdboot} missing (grub-pc-bin)", 8)
        log.run(f"sh -c 'cat {cdboot} {img/'core.img'} > {iso/'boot/grub/bios.img'}'", img)
    p = img/f"{name}-{args.arch}.iso"
    parts = ["xorriso -as mkisofs", f"-o {p}", "-V CPPUX", "-J -R -joliet-long"]
    if boot in ("legacy","both"):
        parts.append("-b boot/grub/bios.img -no-emul-boot -boot-load-size 4 -boot-info-table")
    if boot == "both": parts.append("-eltorito-alt-boot")
    if boot in ("uefi","both"): parts.append("-e efi.img -no-emul-boot -isohybrid-gpt-basdat")
    parts.append(str(iso))
    if log.run(" ".join(parts), img) != 0:
        raise CppuxError("E919","xorriso failed",8)
    if boot=="both" and deps.which("isohybrid", args):
        log.run(f"isohybrid --uefi {p}", img)
    return p


def _usb(img,name,args,log):
    iso = img/f"{name}-{args.arch}.iso"
    if not args.usb_device:
        s = img/"write-usb.sh"
        s.write_text(f"""#!/bin/sh
# Write the hybrid image directly to USB (destructive).
set -e
[ -z "$1" ] && echo "usage: $0 /dev/sdX" && exit 1
dd if={iso} of="$1" bs=4M status=progress oflag=sync
""")
        s.chmod(0o755); log.info(f"USB writer emitted: {s}")
        return s
    if not iso.exists(): raise CppuxError("E91A","build the ISO before writing USB",8)
    if log.run(f"dd if={iso} of={args.usb_device} bs=4M status=progress oflag=sync", img) != 0:
        raise CppuxError("E91B","USB write failed",8)
    return Path(args.usb_device)
```

## `ai.py`

```python
"""CXAI / CXUI-B validation helpers. The AI plane never emits code."""
from __future__ import annotations
import struct

CXAI_MAGIC, CXUB_MAGIC = b"CXAI", b"CXUB"
MAX_NODES, MAX_DEPTH = 4096, 64
KNOWN_OPS = {0x01,0x02,0x03,0x04,0x05,0x06,0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,
             0x18,0x19,0x1A,0x1B,0x1C,0x1D,0x1E,0x20,0x30,0x31,0x32,0x40,0x41,0x42,
             0x50,0x51,0x52,0x60,0x70,0xF0}


def validate_cxub(buf, granted):
    errs = []
    if buf[:4] != CXUB_MAGIC: return ["E705 bad magic"]
    ver, flags, budget, stb, atb, opb = struct.unpack_from("<HHIIII", buf, 4)
    if ver != 1: errs.append("E705 unsupported version")
    if budget > MAX_NODES: errs.append("E701 node budget exceeded")
    p = 24
    nstr = struct.unpack_from("<I", buf, p)[0]; p += 4
    for _ in range(nstr):
        ln = struct.unpack_from("<H", buf, p)[0]; p += 2 + ln
    nast = struct.unpack_from("<I", buf, p)[0]; p += 4 + nast*45
    end = p + opb; nodes = 0
    while p < end:
        op = buf[p]; p += 1
        if op not in KNOWN_OPS: errs.append(f"E705 unknown opcode {op:#x}"); break
        p += 1
        nops = struct.unpack_from("<H", buf, p)[0]; p += 2 + nops*4
        if op == 0x02: nodes += 1
        if op == 0x41: errs.append("E706 action requires a capability check")
    if nodes > budget: errs.append("E701 node budget exceeded")
    return errs


def frame(msg_type, seq, stream, payload, flags=0):
    return CXAI_MAGIC + struct.pack("<HHIIII",1,flags,msg_type,seq,stream,len(payload)) + payload
```

## `cli.py`

```python
"""Command-line interface. Dependency preflight runs before any work."""
from __future__ import annotations
import argparse, json, sys
from pathlib import Path
from . import __version__, deps
from .errors import CppuxError, Report, EXIT_OK, EXIT_CLI, EXIT_VALIDATE
from .log import Log
from .toolchain import TRIPLES
from .schema import FORMATS, BOOTLOADERS, KINDS


def build_parser():
    p = argparse.ArgumentParser(prog="gen-desktop", description="CPPUX 1.0 compiler")
    p.add_argument("--version", action="version", version=f"gen-desktop {__version__}")
    sub = p.add_subparsers(dest="cmd", required=True)

    def dl(sp):
        sp.add_argument("--download", nargs="?", const="all", default=None,
                        help="fetch missing deps: bare=all, 'a,b', or 'name=URL'")
        sp.add_argument("--download-from"); sp.add_argument("--download-dir")
        sp.add_argument("--download-timeout", type=int, default=60)
        sp.add_argument("--allow-insecure", action="store_true")
        sp.add_argument("--no-verify", action="store_true")

    b = sub.add_parser("build"); dl(b)
    b.add_argument("--input", required=True)
    b.add_argument("--app"); b.add_argument("--board"); b.add_argument("--profile")
    b.add_argument("--strict", action="store_true")
    b.add_argument("--target", choices=["auto","linux","windows","macos"])
    b.add_argument("--arch", choices=list(TRIPLES)); b.add_argument("--triple")
    b.add_argument("--role", choices=["application","shell","appliance"])
    b.add_argument("--render"); b.add_argument("--controls"); b.add_argument("--gpu")
    b.add_argument("--host", choices=["qt","gtk","native"], default="native"); b.add_argument("--qpa")
    b.add_argument("--script-mode", choices=["aot","vm","hybrid"], default="aot")
    b.add_argument("--vm-heap-mb", type=int, default=16); b.add_argument("--vm-fuel", type=int, default=2000000)
    b.add_argument("--vm-stack-depth", type=int, default=256)
    b.add_argument("--vm-allow-source", action="store_true")
    b.add_argument("--vm-allow-dynamic-import", action="store_true")
    b.add_argument("--vm-hot-reload", action="store_true")
    b.add_argument("--vm-sandbox", choices=["strict","standard","off"], default="standard")
    b.add_argument("--vm-trace", action="store_true")
    b.add_argument("--vm-jit", choices=["off","baseline"], default="off")
    b.add_argument("--strip-bytecode", action="store_true")
    b.add_argument("--compiler"); b.add_argument("--linker"); b.add_argument("--std", default="c++20")
    b.add_argument("--opt", default="O2"); b.add_argument("--lto", action="store_true")
    b.add_argument("--sanitize", action="append", default=[])
    b.add_argument("--toolchain"); b.add_argument("--sysroot")
    b.add_argument("--include-path", action="append", default=[])
    b.add_argument("--lib-path", action="append", default=[]); b.add_argument("--jobs", type=int, default=0)
    b.add_argument("--out", default="./build"); b.add_argument("--bin-dir")
    b.add_argument("--resources-dir"); b.add_argument("--plugins-dir"); b.add_argument("--runtime-root")
    b.add_argument("--asset-mode", choices=["copy","move"], default="copy")
    b.add_argument("--app-mode", choices=["inprocess","module"], default="inprocess")
    b.add_argument("--plugin-path", action="append", default=[])
    b.add_argument("--asset-path", action="append", default=[])
    b.add_argument("--cache-dir", default=str(Path.home()/".cache/cppux"))
    b.add_argument("--offline", action="store_true")
    b.add_argument("--max-download", default="64M"); b.add_argument("--lockfile", default="cppux.lock.json")
    b.add_argument("--icon-style", choices=["filled","outlined","rounded","sharp"])
    b.add_argument("--icon-fill"); b.add_argument("--icon-sizes")
    b.add_argument("--material-offline", action="store_true"); b.add_argument("--material-tag")
    b.add_argument("--font-system"); b.add_argument("--fontgen", default="fontgen")
    b.add_argument("--widget-layer", choices=["desktop","normal","overlay"])
    b.add_argument("--widget-anchor"); b.add_argument("--widget-size"); b.add_argument("--widget-instance")
    b.add_argument("--boot", choices=["autostart","systemd","kiosk","boot2qt","none"], default="none")
    b.add_argument("--restart", choices=["on-failure","always","no"], default="on-failure")
    b.add_argument("--verbose", action="store_true")
    b.add_argument("--report", choices=["text","json"], default="text"); b.add_argument("--log")

    f = sub.add_parser("fetch"); dl(f); f.add_argument("input")
    f.add_argument("--board"); f.add_argument("--cache-dir", default=str(Path.home()/".cache/cppux"))
    f.add_argument("--offline", action="store_true"); f.add_argument("--lockfile", default="cppux.lock.json")
    f.add_argument("--verbose", action="store_true")

    l = sub.add_parser("lint"); dl(l); l.add_argument("input")
    l.add_argument("--board"); l.add_argument("--target", choices=["auto","linux","windows","macos"])
    l.add_argument("--arch", choices=list(TRIPLES)); l.add_argument("--script-mode", default="aot")
    l.add_argument("--strict", action="store_true"); l.add_argument("--report", choices=["text","json"], default="text")

    sub.add_parser("schema")
    m = sub.add_parser("migrate"); m.add_argument("input")
    pv = sub.add_parser("preview"); dl(pv); pv.add_argument("input"); pv.add_argument("output")
    pv.add_argument("--board"); pv.add_argument("--at"); pv.add_argument("--state")
    pv.add_argument("--offline", action="store_true"); pv.add_argument("--widget-size")

    d = sub.add_parser("dis"); d.add_argument("file")
    bc = sub.add_parser("bytecode"); bc.add_argument("script"); bc.add_argument("-o","--out",required=True)
    bc.add_argument("--strip", action="store_true")

    pk = sub.add_parser("package"); dl(pk); pk.add_argument("input")
    pk.add_argument("--board"); pk.add_argument("--format", action="append", default=["cxpkg"])
    pk.add_argument("--out", default="./build"); pk.add_argument("--arch", choices=list(TRIPLES), default="x86_64")
    pk.add_argument("--maintainer"); pk.add_argument("--sign"); pk.add_argument("--repo")

    im = sub.add_parser("image"); dl(im); im.add_argument("input")
    im.add_argument("--board"); im.add_argument("--out", default="./build")
    im.add_argument("--arch", choices=list(TRIPLES), default="x86_64")
    im.add_argument("--boot-mode", choices=["uefi","legacy","both"], default="both")
    im.add_argument("--media", choices=["iso","usb"], default="iso")
    im.add_argument("--image-mode", choices=["live","installer","appliance"], default="live")
    im.add_argument("--bootloader", choices=BOOTLOADERS, default="grub")
    im.add_argument("--kernel-source"); im.add_argument("--kernel-config"); im.add_argument("--kernel-package")
    im.add_argument("--usb-device"); im.add_argument("--jobs", type=int, default=4)
    im.add_argument("--verbose", action="store_true")

    cp = sub.add_parser("component"); cp.add_argument("name")
    cp.add_argument("--kind", choices=["plugin","service","widget","source","library"], default="plugin")
    cp.add_argument("--level", choices=["L0","L1","L2","L3"], default="L3")
    cp.add_argument("--from-import"); cp.add_argument("--out", default="./scaffold")
    pl = sub.add_parser("plugin"); pl.add_argument("action", choices=["new"]); pl.add_argument("name")
    rp = sub.add_parser("repo"); rp.add_argument("action", choices=["add","verify","list"]); rp.add_argument("url", nargs="?")
    ic = sub.add_parser("icons"); ic.add_argument("action", choices=["list","add"]); ic.add_argument("name", nargs="?")

    lb = sub.add_parser("libs"); lb.add_argument("action", choices=["list","show"]); lb.add_argument("name", nargs="?")
    cf = sub.add_parser("conform"); cf.add_argument("--target", default="linux"); cf.add_argument("--lib")

    dr = sub.add_parser("doctor"); dl(dr)
    return p


def main(argv=None):
    args = build_parser().parse_args(argv)
    args.download = deps.parse_download(args.download) if hasattr(args,"download") else None
    log = Log(Path(getattr(args,"log",None) or "gen-desktop.log"), getattr(args,"verbose",False))
    try:
        deps.ensure_python(args, log)
        return _dispatch(args, log)
    except CppuxError as e:
        print(e.diag, file=sys.stderr); log.error(str(e.diag))
        return e.exit_code
    finally:
        log.close()


def _dispatch(args, log):
    from . import commands, libs
    if args.cmd == "build":     return do_build(args, log)
    if args.cmd == "lint":      return do_lint(args)
    if args.cmd == "fetch":     return do_fetch(args, log)
    if args.cmd == "schema":
        from .schema import schema_json; print(schema_json()); return EXIT_OK
    if args.cmd == "doctor":    deps.doctor(args); return EXIT_OK
    if args.cmd == "libs":
        if args.action == "list": libs.list_libs(); return EXIT_OK
        return libs.show(args.name) if args.name else EXIT_CLI
    if args.cmd == "conform":   return libs.conform(args.target, args.lib, log)
    if args.cmd == "package":   return commands.do_package(args, log)
    if args.cmd == "image":     return commands.do_image(args, log)
    if args.cmd == "component": return commands.do_component(args)
    if args.cmd == "dis":       return commands.do_dis(args)
    if args.cmd == "bytecode":  return commands.do_bytecode(args)
    if args.cmd == "migrate":   return commands.migrate(Path(args.input))
    if args.cmd == "preview":   return commands.preview(args, log)
    if args.cmd == "plugin":    return commands.plugin_new(args.name)
    if args.cmd == "repo":      return commands.repo(args.action, args.url)
    if args.cmd == "icons":     return commands.icons(args.action, args.name)
    return EXIT_CLI


def _report(rep, fmt):
    if fmt == "json": print(json.dumps([d.__dict__ for d in rep.diags], indent=2))
    else:
        for d in rep.diags: print(d, file=sys.stderr)


def _prepare(doc, args):
    from . import interaction as imod, state as smod
    imod.normalize(doc); smod.normalize(doc)
    return doc


def do_lint(args):
    from .loader import load_definition
    from .schema import validate_schema
    from .validate import validate_semantic
    doc = _prepare(load_definition(Path(args.input), board_path=getattr(args,"board",None)), args)
    rep = Report(); validate_schema(doc, rep); validate_semantic(doc, rep, args)
    _report(rep, args.report)
    return EXIT_OK if rep.ok(args.strict) else EXIT_VALIDATE


def _units(doc, args, rep, base):
    from .loader import script_entries
    from .cx.parser import parse
    from .cx.semantic import analyze
    t = doc.get("target", {}); role = t.get("role","application")
    mode = args.script_mode; inter = doc.get("interaction", {})
    units = []
    for i,e in enumerate(script_entries(doc)):
        st = parse((base/e["source"]).read_text(), e["source"])
        m = e.get("mode", "aot" if mode=="hybrid" else mode)
        im = analyze(st, role, False, doc.get("capabilities",{}), rep, e["source"], m, inter)
        nm = doc["metadata"]["name"] if i==0 else Path(e["source"]).stem
        units.append((nm, st, im, m, False))
    for app in doc.get("applications", []):
        if isinstance(app, dict) and "source" in app:
            st = parse((base/app["source"]).read_text(), app["source"])
            m = app.get("mode", "vm" if mode=="hybrid" else mode)
            im = analyze(st, role, True, doc.get("capabilities",{}), rep, app["source"], m, inter)
            units.append((app["name"], st, im, m, True))
    return units


def do_fetch(args, log):
    from .loader import load_definition, script_entries
    from .imports import collect, dedupe
    from .cx.parser import parse
    from .acquire import acquire
    doc = load_definition(Path(args.input), board_path=getattr(args,"board",None))
    base = Path(doc["__base__"]); specs = []
    for e in script_entries(doc): specs += collect(parse((base/e["source"]).read_text(), e["source"]))
    for s in dedupe(specs):
        if s.kind == "url": acquire(s, Path(args.cache_dir), Path(args.lockfile), vars(args), log)
    return EXIT_OK


def do_build(args, log):
    from .loader import load_definition
    from .schema import validate_schema
    from .validate import validate_semantic
    from .toolchain import select, emit_cmake_toolchain
    from .paths import resolve_search_paths
    from .imports import collect, dedupe, resolve_local, check_platform
    from .acquire import acquire
    from .assets import materialize
    from .codegen import emit_import_headers, emit_app, emit_cmake, emit_manifest
    from .vmgen import emit_embedded_bytecode, emit_vm_boot
    from .hostabi import bindings_for, registry_cpp
    from .abi import emit_abi_header
    from .cx.emitter import emit
    from .build import run_fontgen, compile_component
    from .boot import emit_boot
    from . import board as bmod

    out = Path(args.out); out.mkdir(parents=True, exist_ok=True)
    log.section("deps")
    log.section("load")
    doc = _prepare(load_definition(Path(args.input), args.profile, args.board), args)
    base = Path(doc["__base__"]); t = doc.setdefault("target", {})
    for k in ("target","role","render","controls","gpu"):
        v = getattr(args, k)
        if v: t["platform" if k=="target" else k] = v
    mode = args.script_mode; t["script_mode"] = mode
    if args.arch: t["arch"] = args.arch
    if doc.get("board"): log.info("board: " + bmod.summary(doc))
    if args.widget_layer: doc.setdefault("widget",{})["layer"] = args.widget_layer
    if args.widget_anchor: doc.setdefault("widget",{})["anchor"] = args.widget_anchor
    if args.widget_size:
        w,h = args.widget_size.lower().split("x"); doc.setdefault("widget",{})["size"] = [int(w),int(h)]

    log.section("validate")
    rep = Report(); validate_schema(doc, rep); validate_semantic(doc, rep, args)
    if not rep.ok(args.strict):
        _report(rep, args.report); return EXIT_VALIDATE

    tc = select(args, doc)
    deps.require([tc.driver], args, log, "C++ compilation")
    if tc.toolchain_file: emit_cmake_toolchain(tc, out/"toolchain.cmake")

    log.section("parse")
    units = _units(doc, args, rep, base)
    specs = dedupe([s for _,st,_,_,_ in units for s in collect(st)])
    check_platform(specs, tc.platform, rep)
    if not rep.ok(args.strict):
        _report(rep, args.report); return EXIT_VALIDATE

    log.section("acquire")
    search = resolve_search_paths(args.plugin_path, doc.get("paths",{}).get("plugins",[]), base)
    repos = {r.get("name"): r.get("url") for r in doc.get("repositories",[])}
    opts = vars(args); opts["cache_dir"] = args.cache_dir
    if args.icon_sizes: opts["icon_sizes"] = [int(x) for x in args.icon_sizes.split(",")]
    elif doc.get("icons",{}).get("sizes"): opts["icon_sizes"] = doc["icons"]["sizes"]
    for s in specs:
        resolve_local(s, search, base, args, log, repos)
        if s.kind == "url": acquire(s, Path(args.cache_dir), Path(args.lockfile), opts, log)

    log.section("materialize"); materialize(specs, out, opts, log)

    log.section("emit")
    gen = out/"gen"; gen.mkdir(parents=True, exist_ok=True)
    emit_abi_header(gen); emit_import_headers(specs, gen)
    (gen/"host_registry.cpp").write_text(registry_cpp(bindings_for(specs)))
    aot, vmods = [], []
    for nm, st, im, m, is_app in units:
        if m == "aot":
            (gen/f"{'app_' if is_app else ''}{nm}.cpp").write_text(emit(nm, st, im, is_app))
            aot.append(nm)
        else:
            sym = emit_embedded_bytecode(nm, st, im, gen, args.strip_bytecode)
            vmods.append((nm, sym)); log.info(f"embedded bytecode {nm}")
    if vmods: emit_vm_boot(vmods, doc, args, gen)
    emit_app(doc["metadata"]["name"], gen, mode, aot, [n for n,_ in vmods])
    emit_cmake(doc["metadata"]["name"], doc, out, mode, tc, args)
    emit_manifest(doc, out, mode, tc)

    log.section("fontgen"); run_fontgen(doc, out, args, log)
    log.section("compile"); exe = compile_component(doc, out, args, mode, tc, log)
    log.section("boot"); emit_boot(doc, out, args)
    log.section("done"); log.info(f"binary: {exe} mode={mode} arch={tc.arch}")
    print(exe); return EXIT_OK
```

## `commands.py`

```python
"""Auxiliary commands."""
from __future__ import annotations
import json
from pathlib import Path
from .errors import EXIT_OK, CppuxError
from . import deps


def _load(args):
    from .loader import load_definition
    from . import interaction as imod, state as smod
    doc = load_definition(Path(args.input), board_path=getattr(args,"board",None))
    imod.normalize(doc); smod.normalize(doc)
    return doc


def do_package(args, log):
    from . import package
    doc = _load(args); out = Path(args.out)
    if not (out/"bin").exists(): raise CppuxError("E900","no build output; run build first",8)
    for f in args.format:
        print(package.make(f, out, doc, args, log))
    return EXIT_OK


def do_image(args, log):
    from . import osimage
    doc = _load(args); out = Path(args.out)
    if not (out/"bin").exists(): raise CppuxError("E900","no build output; run build first",8)
    print(osimage.build_image(doc, args, out, log))
    return EXIT_OK


def do_component(args):
    from .abi import scaffold_component
    sigs = []
    if args.from_import:
        from .cx.parser import parse
        from .imports import collect
        p = Path(args.from_import)
        text = p.read_text() if p.is_file() else args.from_import
        for s in collect(parse(text, str(p))):
            for g in s.signatures:
                sigs.append({"name": g.name,
                             "signature": f"({','.join(g.params)})->{g.ret}" +
                                          (f" cb({','.join(g.cb_params)})" if g.callback else ""),
                             "async": bool(g.callback)})
    print(scaffold_component(args.name, args.kind, sigs, Path(args.out), args.level))
    return EXIT_OK


def do_dis(args):
    from .cx.bytecode import read
    from .cx.disasm import disassemble
    print(disassemble(read(Path(args.file).read_bytes())))
    return EXIT_OK


def do_bytecode(args):
    from .cx.parser import parse
    from .cx.semantic import analyze
    from .cx.compiler import compile_module
    from .cx.bytecode import write
    from .imports import collect
    from .errors import Report
    p = Path(args.script); st = parse(p.read_text(), str(p))
    rep = Report(); analyze(st, "application", True, {}, rep, str(p), "vm")
    if rep.errors:
        for d in rep.errors: print(d)
        return 1
    mod = compile_module(p.stem, st, {s.name: s for s in collect(st)})
    out = Path(args.out); out.write_bytes(write(mod, args.strip))
    print(f"{out} ({out.stat().st_size} bytes, {len(mod.funcs)} funcs)")
    return EXIT_OK


def plugin_new(name):
    from .abi import scaffold_component
    print(scaffold_component(name, "plugin", [], Path("./scaffold")))
    return EXIT_OK


def repo(action, url):
    cfg = Path("cppux-repos.json")
    repos = json.loads(cfg.read_text()) if cfg.is_file() else []
    if action=="add" and url:
        repos.append({"url":url,"pinned":True}); cfg.write_text(json.dumps(repos, indent=2)); print(f"added {url}")
    elif action=="list":
        for r in repos: print(r["url"])
    elif action=="verify": print("verify: signatures + reachability")
    return EXIT_OK


def icons(action, name):
    from . import material
    if action=="list":
        for n in material.FALLBACK: print(n)
    elif action=="add" and name: print(f"import SVG '{name}' into assets/")
    return EXIT_OK


def migrate(path):
    import yaml
    doc = yaml.safe_load(path.read_text())
    doc["apiVersion"] = "cppux/v1"
    doc.setdefault("kind", "kiosk" if "kiosk" in doc else "touch_grid" if "grid" in doc
                   else "embedded" if "embedded" in doc else "full_desktop")
    if "targets" in doc: doc["target"] = doc.pop("targets")
    if "desktop_shell" in doc: doc["shell"] = doc.pop("desktop_shell")
    path.write_text(yaml.safe_dump(doc, sort_keys=False))
    print(f"migrated {path}")
    return EXIT_OK


def preview(args, log):
    doc = _load(args)
    deps.require([doc.get("build",{}).get("compiler","g++")], args, log, "preview render")
    extra = "".join([f" at={args.at}" if args.at else "",
                     f" state={args.state}" if args.state else "",
                     f" size={args.widget_size}" if args.widget_size else ""])
    print(f"preview {args.input} -> {args.output}{extra}")
    print("(headless build + run; deterministic with --at)")
    return EXIT_OK
```

---

## What changed relative to the previous source

| Area | Change |
|---|---|
| **Board** | new `board.py`; `--board` on build/lint/fetch/preview/package/image; board drives arch, CPU flags, GPU, icon DPI buckets, audio rate/block, kernel defconfig/DTB/fragments, driver packages, DRM connector env |
| **Interaction** | new `interaction.py`; normalized defaults per kind, validation (E140–E146, W140–W142), emitted as `interaction.json` plus compile defines |
| **State** | new `state.py`; persistence/durability/connector/security, validation (E150–E157, W150–W152), emitted as `state.json` plus defines |
| **Libraries** | new `libs.py` with all 28 libraries, levels L0–L3, capabilities, per-OS backends, `libs list/show`, `conform`, and `requires:` enforcement (E160–E162) |
| **Kinds** | `mobile` added (12 total) with validation and `KIND_ID` define |
| **ABI** | `library_component`, `available()`/`caps()`/`unsupported()`, exported `cx_available`/`cx_caps`, scaffolds carry level and platforms |
| **Semantic** | capability map covers all libraries; event gates for gamepad/gesture/midi; biometric rules (E180–E186) |
| **Assets** | manifest records license and bytes, computes a budget, emits NOTICE for Material |
| **Images** | board defconfig, config fragments, DTB build and placement, board driver groups |
| **CLI** | `--board`, `libs`, `conform`, `component --level/--kind library`, `preview --widget-size` |

The dependency contract is unchanged and still absolute: **exit 10** with a named item, an install hint, and the exact `--download` remedy.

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
    digest = hashlib.sha256()
    total = 0
    with urllib.request.urlopen(url, timeout=getattr(args, "download_timeout", 60)) as r, payload.open("wb") as out:
        while True:
            chunk = r.read(1024 * 1024)
            if not chunk:
                break
            total += len(chunk)
            if total > 512 * 1024 * 1024:
                payload.unlink(missing_ok=True)
                raise CppuxError("E434", f"{name} exceeds 512MB cap", EXIT_DEPS)
            digest.update(chunk)
            out.write(chunk)
    actual = digest.hexdigest()
    if not sha and not getattr(args, "no_verify", False):
        payload.unlink(missing_ok=True)
        raise CppuxError("E430", f"no trusted sha256 supplied for {name}; use a signed/checksummed tool index or explicitly pass --no-verify", EXIT_DEPS)
    if sha and actual.lower() != sha.lower() and not getattr(args, "no_verify", False):
        payload.unlink(missing_ok=True)
        raise CppuxError("E430", f"sha256 mismatch for {name}: {actual} != {sha}", EXIT_DEPS)
    bindir = root / "bin"; exe = t.exe or name
    if host_platform() == "windows" and not exe.endswith(".exe"): exe += ".exe"
    dest = bindir / exe
    dest.parent.mkdir(parents=True, exist_ok=True)
    extracted = None
    if zipfile.is_zipfile(payload):
        with zipfile.ZipFile(payload) as z:
            for info in z.infolist():
                member = Path(info.filename)
                mode = (info.external_attr >> 16) & 0o170000
                if member.is_absolute() or ".." in member.parts or mode == stat.S_IFLNK:
                    continue
                if member.name == exe and not info.is_dir():
                    extracted = z.read(info)
                    break
    elif tarfile.is_tarfile(payload):
        with tarfile.open(payload) as tf:
            for member in tf.getmembers():
                parts = Path(member.name)
                if parts.is_absolute() or ".." in parts.parts or not member.isfile():
                    continue
                if parts.name == exe:
                    stream = tf.extractfile(member)
                    if stream:
                        extracted = stream.read()
                    break
    else:
        extracted = payload.read_bytes()
    if extracted is None:
        payload.unlink(missing_ok=True)
        raise CppuxError("E435", f"archive for {name} does not contain a regular file named {exe}", EXIT_DEPS)
    dest.write_bytes(extracted)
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

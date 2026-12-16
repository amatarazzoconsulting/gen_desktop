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
        limit = _size(opts.get("max_download", "64M"))
        total = 0
        h = hashlib.sha256()
        with urllib.request.urlopen(req, timeout=opts.get("download_timeout",30)) as r, tmp.open("wb") as out:
            while True:
                chunk = r.read(1024 * 1024)
                if not chunk:
                    break
                total += len(chunk)
                if total > limit:
                    tmp.unlink(missing_ok=True)
                    raise CppuxError("E434", "download exceeds size cap", 7)
                h.update(chunk)
                out.write(chunk)
        actual = h.hexdigest()
        if digest and actual != digest and not opts.get("no_verify"):
            tmp.unlink(missing_ok=True)
            raise CppuxError("E430", f"sha256 mismatch for {url}", 7)
        digest = actual
        _extract(tmp, dest)
        tmp.unlink(missing_ok=True)
        marker.write_text(digest)
    else:
        digest = marker.read_text().strip()
    spec.sha256, spec.resolved = digest, dest
    lock["imports"][url] = {"sha256": digest, "cache": str(dest)}
    save_lock(lock_path, lock)
    return spec


def _safe_target(dest: Path, member: str) -> Path:
    from pathlib import PurePosixPath
    path = PurePosixPath(member)
    if "\\" in member or (path.parts and ":" in path.parts[0]) or path.is_absolute() or any(part in ("..", "") for part in path.parts):
        raise CppuxError("E433", f"archive traversal: {member}", 7)
    target = dest.joinpath(*path.parts)
    # Resolve the parent to prevent pre-existing symlink escape.
    parent = target.parent.resolve()
    root = dest.resolve()
    if parent != root and root not in parent.parents:
        raise CppuxError("E433", f"archive path escapes destination: {member}", 7)
    return target


def _extract(payload, dest):
    dest.mkdir(parents=True, exist_ok=True)
    if zipfile.is_zipfile(payload):
        with zipfile.ZipFile(payload) as z:
            for info in z.infolist():
                target = _safe_target(dest, info.filename)
                mode = (info.external_attr >> 16) & 0o170000
                if mode == 0o120000:
                    raise CppuxError("E433", f"archive symlink rejected: {info.filename}", 7)
                if target.is_symlink():
                    raise CppuxError("E433", f"archive overwrites symlink: {info.filename}", 7)
                if info.is_dir():
                    target.mkdir(parents=True, exist_ok=True)
                    continue
                target.parent.mkdir(parents=True, exist_ok=True)
                with z.open(info) as src, target.open("wb") as out:
                    shutil.copyfileobj(src, out)
    elif tarfile.is_tarfile(payload):
        with tarfile.open(payload) as archive:
            for member in archive.getmembers():
                target = _safe_target(dest, member.name)
                if target.is_symlink():
                    raise CppuxError("E433", f"archive overwrites symlink: {member.name}", 7)
                if member.isdir():
                    target.mkdir(parents=True, exist_ok=True)
                    continue
                if not member.isfile():
                    raise CppuxError("E433", f"archive link/special file rejected: {member.name}", 7)
                target.parent.mkdir(parents=True, exist_ok=True)
                src = archive.extractfile(member)
                if src is None:
                    raise CppuxError("E433", f"cannot read archive member: {member.name}", 7)
                with src, target.open("wb") as out:
                    shutil.copyfileobj(src, out)
    else:
        shutil.copy(payload, dest / "content")


def _size(s):
    s = str(s).upper(); m = 1
    if s.endswith("M"): m, s = 1024*1024, s[:-1]
    elif s.endswith("K"): m, s = 1024, s[:-1]
    return int(float(s)*m)

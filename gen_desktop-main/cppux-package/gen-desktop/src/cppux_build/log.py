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

    def run(self, cmd, cwd: Path) -> int:
        # Sequence commands are always executed without a shell. String commands
        # remain temporarily supported for legacy packaging/image recipes.
        display = cmd if isinstance(cmd, str) else subprocess.list2cmdline(list(cmd))
        self.command(str(cwd), display, 0)
        if isinstance(cmd, str):
            p = subprocess.Popen(cmd, cwd=str(cwd), shell=True, stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, text=True)
        else:
            p = subprocess.Popen(list(cmd), cwd=str(cwd), shell=False, stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, text=True)
        assert p.stdout
        for line in p.stdout:
            self.fh.write(line)
            if self.verbose: sys.stderr.write(line)
        code = p.wait(); self.command(str(cwd), display, code); self.fh.flush()
        return code

    def close(self):
        if self.fh: self.fh.close(); self.fh = None

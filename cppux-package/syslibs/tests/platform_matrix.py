#!/usr/bin/env python3
"""Build every catalog plugin independently and record its ABI smoke result.

One broken platform backend must not hide the other 27 results. A false
availability probe is an honest unsupported result, not a failed ABI smoke.
The exit code still fails CI for any build failure, missing library or bad ABI.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys


def run(command: list[str]) -> subprocess.CompletedProcess:
    print("+ " + " ".join(command), flush=True)
    result = subprocess.run(command, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, errors="replace")
    print(result.stdout, end="", flush=True)
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--config", default="Release")
    parser.add_argument("--output", type=Path, default=Path("platform-matrix"))
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[1]
    build = args.build.resolve()
    plugins = sorted(p.parent.name for p in (source / "plugins").glob("*/*.cxmanifest"))
    rows = []
    for name in plugins:
        compiled = run(["cmake", "--build", str(build), "--config", args.config,
                        "--target", "cx_" + name, "--parallel", "2"])
        # The wrapper's add_subdirectory(plugins) puts each target here, with
        # Release/ below it for multi-configuration generators (Visual Studio).
        directory = build / "plugins" / name
        if compiled.returncode:
            smoke = "not run"
        else:
            tested = run([sys.executable, str(source / "tests" / "smoke.py"),
                          str(directory)])
            if tested.returncode:
                smoke = "fail"
            elif "available=False" in tested.stdout:
                smoke = "unsupported (ABI pass)"
            else:
                smoke = "pass"
        rows.append({"plugin": name, "build": "yes" if compiled.returncode == 0 else "FAIL",
                     "smoke": smoke})
        print(f"PLATFORM_RESULT {json.dumps(rows[-1])}", flush=True)
    system = os.environ.get("RUNNER_OS", sys.platform)
    lines = [f"## Syslibs — {system}", "",
             "ABI smoke only; unsupported means available=false, not full functional coverage.",
             "", "| Plugin | Builds? | Smoke |", "| --- | --- | --- |"]
    lines.extend(f"| {r['plugin']} | {r['build']} | {r['smoke']} |" for r in rows)
    args.output.with_suffix(".json").write_text(json.dumps(rows, indent=2) + "\n", encoding="utf-8")
    args.output.with_suffix(".md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return int(not rows or any(r["build"] != "yes" or r["smoke"] in ("fail", "not run")
                              for r in rows))


if __name__ == "__main__":
    raise SystemExit(main())

"""Shell-free convenience hook; actual conversion lives in the C++ gen_font tool."""
from __future__ import annotations
import subprocess
from .errors import CppuxError


def convert(args):
    command = [args.converter]
    if args.info:
        command += ["--info", args.info]
    else:
        if not args.input or not args.output:
            raise CppuxError("E500", "fonts requires input and --output (or --info)", 2)
        command += [args.input, "--output", args.output, "--sizes", args.sizes,
                    "--ranges", args.ranges, "--charset", args.charset]
    try:
        return subprocess.run(command, check=False).returncode
    except OSError as exc:
        raise CppuxError("E500", f"cannot run {args.converter}: {exc}; build cppux with "
                         "CPPUX_BUILD_TOOLS=ON or set --converter", 5) from exc

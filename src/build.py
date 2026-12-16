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
        cmd = [exe, "--work-directory", str(work), "--font-name", str(fam),
               "--point-sizes", sizes, "--output", str(work), "--filter",
               str(fg.get("bitmap_filter", "lanczos3")), "--format",
               str(fg.get("output_format", "bitmap"))]
        if log.run(cmd, work) != 0:
            raise CppuxError("E500", f"fontgen failed for '{fam}'", 5)


def compile_component(doc, out, args, mode, tc, log) -> Path:
    deps.require([tc.driver], args, log, "C++ compilation")
    from .codegen import cpp_identifier
    name = cpp_identifier(doc["metadata"]["name"])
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
        cmd = [driver, *cf, *srcs, "/Igen", "/I.", *[f"/I{p}" for p in args.include_path],
               f"/Fe:{exe}", *lf]
    else:
        incs = ["-Igen", "-I."] + [f"-I{p}" for p in args.include_path]
        libs = [f"-L{p}" for p in args.lib_path]
        cmd = [driver, *cf, *srcs, *incs, "-o", str(exe), *(libs + lf)]
    if log.run(cmd, out) != 0:
        raise CppuxError("E600","compile/link failed - see the compile section of the log",4)
    return exe

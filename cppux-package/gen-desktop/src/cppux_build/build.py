"""fontgen + compile/link. Required tools are gated by deps."""
from __future__ import annotations
from pathlib import Path
import shutil
from .errors import CppuxError
from . import deps
from .toolchain import compile_flags, link_flags

# Runtime contract headers that generated applications include. They ship with
# the libcppux runtime distribution, not the bundled native tree, so a build
# needs them on the include path (supplied via --runtime-root or the caller's
# --include-path).
_AOT_RUNTIME_HEADERS = ("cppux_app.hpp", "cppux/host.hpp")
_VM_RUNTIME_HEADERS = _AOT_RUNTIME_HEADERS + ("cppux/vm/vm.hpp",)


def apply_runtime_root(args) -> None:
    """Wire --runtime-root into the include and library search paths.

    A libcppux runtime distribution keeps headers under <root>/include and
    libraries under <root>/lib; a flat tree is accepted by probing the root
    itself. This is what supplies the contract headers that generated code
    targets (cppux_app.hpp, cppux/host.hpp, cppux/vm/vm.hpp).
    """
    root = getattr(args, "runtime_root", None)
    if not root:
        return
    rootp = Path(root).expanduser()
    if not rootp.is_dir():
        raise CppuxError("E605", f"--runtime-root '{root}' is not a directory", 4)
    inc = rootp / "include"
    lib = rootp / "lib"
    inc_dir = inc if inc.is_dir() else rootp
    lib_dir = lib if lib.is_dir() else rootp
    if str(inc_dir) not in args.include_path:
        args.include_path.append(str(inc_dir))
    if str(lib_dir) not in args.lib_path:
        args.lib_path.append(str(lib_dir))


def missing_runtime_headers(include_dirs, mode: str = "aot") -> list[str]:
    wanted = _VM_RUNTIME_HEADERS if mode != "aot" else _AOT_RUNTIME_HEADERS
    return [h for h in wanted
            if not any((Path(d) / h).is_file() for d in include_dirs)]


def check_runtime(args, mode: str = "aot") -> None:
    """Fail fast with an actionable diagnostic when the runtime is absent."""
    dirs = ["gen", "."] + list(getattr(args, "include_path", []))
    missing = missing_runtime_headers(dirs, mode)
    if missing:
        raise CppuxError(
            "E602",
            "missing CPPUX runtime contract header(s): " + ", ".join(missing) +
            ". Generated code targets the libcppux runtime distribution; supply it "
            "with --runtime-root DIR (or --cppux-source for the bundled native tree). "
            "See docs/gen_desktop.md (runtime contract).",
            4)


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


def _find_cppux_library(build_dir: Path, platform: str) -> Path | None:
    names = (["cppux.lib"] if platform == "windows" else
             ["libcppux.a", "libcppux.so", "libcppux.dylib"])
    for name in names:
        for candidate in build_dir.rglob(name):
            if candidate.is_file():
                return candidate
    return None


def build_cppux_source(out, args, tc, log):
    """Build the native CPPUX library (and optionally its VM plugin) from source."""
    source = getattr(args, "cppux_source", None)
    if not source:
        return
    cmake = shutil.which("cmake")
    if not cmake:
        raise CppuxError("E604", "CMake is required to build --cppux-source", 4)
    source_dir = Path(source).resolve()
    build_dir = Path(out) / "cppux-native-build"
    cmd = [cmake, "-S", str(source_dir), "-B", str(build_dir),
           "-DCPPUX_BUILD_EXAMPLES=OFF", "-DCPPUX_BUILD_TESTS=OFF",
           f"-DCPPUX_BUILD_VM_PLUGIN={'ON' if getattr(args, 'build_cppux_plugin', False) else 'OFF'}",
           f"-DCMAKE_CXX_COMPILER={tc.driver}"]
    if tc.toolchain_file:
        cmd.append(f"-DCMAKE_TOOLCHAIN_FILE={tc.toolchain_file}")
    if log.run(cmd, out) != 0:
        raise CppuxError("E604", "CPPUX CMake configuration failed", 4)
    targets = ["cppux"] + (["cppux_vm_plugin"] if getattr(args, "build_cppux_plugin", False) else [])
    cmd = [cmake, "--build", str(build_dir), "--config", "Release", "--parallel"]
    if getattr(args, "jobs", 0):
        cmd += [str(args.jobs)]
    cmd += ["--target", *targets]
    if log.run(cmd, out) != 0:
        raise CppuxError("E604", "native CPPUX build failed", 4)
    include_dir = str(source_dir / "include")
    if include_dir not in args.include_path:
        args.include_path.append(include_dir)

    # Multi-config generators (notably Visual Studio and Xcode) place the
    # archive/import library below Release/. Resolve the actual artifact
    # rather than assuming it lives at the build root.
    cppux_lib = _find_cppux_library(build_dir, tc.platform)
    if cppux_lib is None:
        raise CppuxError("E604", "native CPPUX build produced no linkable cppux library", 4)
    args.cppux_library = str(cppux_lib.resolve())
    lib_dir = str(cppux_lib.parent.resolve())
    if lib_dir not in args.lib_path:
        args.lib_path.append(lib_dir)
    if getattr(args, "build_cppux_plugin", False):
        if tc.platform == "windows":
            plugin = build_dir / "cppux_vm_plugin.lib"
        elif tc.platform == "macos":
            plugin = build_dir / "cppux_vm_plugin.dylib"
        else:
            plugin = build_dir / "cppux_vm_plugin.so"
        if not plugin.is_file():
            # Multi-config generators place artifacts under the selected configuration.
            candidates = list(build_dir.glob(f"**/{plugin.name}"))
            if candidates:
                plugin = candidates[0]
        if not plugin.is_file():
            raise CppuxError("E604", f"CPPUX plugin build did not produce {plugin.name}", 4)
        args.cppux_vm_plugin = str(plugin.resolve())


def linker_flags(args, tc) -> list[str]:
    """Translate --linker into a driver flag.

    GCC and Clang select the linker with ``-fuse-ld=``; the value may be a
    linker name (``lld``, ``gold``, ``bfd``) or an absolute path. MSVC's cl.exe
    has no equivalent switch, so asking for a specific linker there is a
    configuration error rather than a silently ignored option.
    """
    linker = getattr(args, "linker", None)
    if not linker:
        return []
    if tc.is_msvc():
        raise CppuxError(
            "E606",
            "--linker is not supported with the MSVC driver; cl.exe always "
            "invokes link.exe", 4)
    return [f"-fuse-ld={linker}"]


def compile_component(doc, out, args, mode, tc, log) -> Path:
    deps.require([tc.driver], args, log, "C++ compilation")
    apply_runtime_root(args)
    build_cppux_source(out, args, tc, log)
    from .codegen import cpp_identifier
    name = cpp_identifier(doc["metadata"]["name"])
    bin_dir = Path(args.bin_dir) if args.bin_dir else out/"bin"
    bin_dir.mkdir(parents=True, exist_ok=True)
    exe = bin_dir/(name + (".exe" if tc.platform=="windows" else ""))
    srcs = [str(p) for p in sorted((out/"gen").rglob("*.cpp"))]
    if not srcs: raise CppuxError("E601","no generated sources to compile",4)
    check_runtime(args, mode)
    t = doc.get("target", {})
    cf = compile_flags(tc)
    lf = link_flags(tc, args.render or t.get("render","auto"), args.gpu or t.get("gpu","none"), mode)
    driver = deps.which(tc.driver, args) or tc.driver
    if tc.is_msvc():
        libpaths = [f"/LIBPATH:{p}" for p in args.lib_path]
        cmd = [driver, *cf, *srcs, "/Igen", "/I.", *[f"/I{p}" for p in args.include_path],
               f"/Fe:{exe}", *libpaths]
        if getattr(args, "cppux_vm_plugin", None): cmd.append(args.cppux_vm_plugin)
        cmd.extend(lf)
    else:
        incs = ["-Igen", "-I."] + [f"-I{p}" for p in args.include_path]
        libs = [f"-L{p}" for p in args.lib_path]
        cmd = [driver, *cf, *srcs, *incs, "-o", str(exe),
               *(libs + lf), *linker_flags(args, tc)]
        if getattr(args, "cppux_vm_plugin", None): cmd.append(args.cppux_vm_plugin)
    if log.run(cmd, out) != 0:
        raise CppuxError("E600","compile/link failed - see the compile section of the log",4)
    return exe

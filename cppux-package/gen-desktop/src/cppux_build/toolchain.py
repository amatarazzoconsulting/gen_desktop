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

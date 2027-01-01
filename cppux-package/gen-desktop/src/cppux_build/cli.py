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
    b.add_argument("--cppux-source", metavar="DIR", help="build and link the native CPPUX component from this source tree")
    b.add_argument("--build-cppux-plugin", action="store_true", help="build cppux_vm_plugin from --cppux-source and attach it to the VM")
    b.add_argument("--cppux-vm-plugin", metavar="LIBRARY", help="link an existing CPPUX native canvas VM plugin (shared library or import library)")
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

    fonts = sub.add_parser("fonts", help="convert TTF/OTF with the native C++ gen_font program")
    fonts.add_argument("input", nargs="?")
    fonts.add_argument("--output", "-o")
    fonts.add_argument("--sizes", default="12,16,24,32")
    fonts.add_argument("--ranges", default="U+0020-007E")
    fonts.add_argument("--charset", default="")
    fonts.add_argument("--info", metavar="FONT.cxf")
    fonts.add_argument("--converter", default="gen_font", help="path to built/installed gen_font")

    sub.add_parser("schema")
    m = sub.add_parser("migrate"); m.add_argument("input")
    pv = sub.add_parser("preview"); dl(pv); pv.add_argument("input"); pv.add_argument("output")
    pv.add_argument("--board"); pv.add_argument("--at"); pv.add_argument("--state")
    pv.add_argument("--offline", action="store_true"); pv.add_argument("--widget-size")

    d = sub.add_parser("dis"); d.add_argument("file")
    bc = sub.add_parser("bytecode"); bc.add_argument("script"); bc.add_argument("-o","--out",required=True)
    bc.add_argument("--strip", action="store_true")
    bc.add_argument("--role", choices=["application","shell","appliance"], default="shell")
    bc.add_argument("--app", action="store_true", help="treat the script as an application (rejects desktop lifecycle events)")

    pk = sub.add_parser("package"); dl(pk); pk.add_argument("input")
    pk.add_argument("--board"); pk.add_argument("--format", action="append", default=None)
    pk.add_argument("--out", default="./build"); pk.add_argument("--arch", choices=list(TRIPLES), default="x86_64")
    pk.add_argument("--maintainer"); pk.add_argument("--sign"); pk.add_argument("--repo")

    im = sub.add_parser("image"); dl(im); im.add_argument("input")
    im.add_argument("--board"); im.add_argument("--out", default="./build")
    im.add_argument("--arch", choices=list(TRIPLES), default="x86_64")
    im.add_argument("--boot-mode", choices=["uefi","legacy","both"], default=None)
    im.add_argument("--media", choices=["iso","usb"], default=None)
    im.add_argument("--image-mode", choices=["live","installer","appliance"], default=None)
    im.add_argument("--bootloader", choices=BOOTLOADERS, default=None)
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
    ic.add_argument("--style", choices=["filled","outlined","rounded","sharp"], default="filled")
    ic.add_argument("--assets-dir", default="assets")
    ic.add_argument("--cache-dir", default=str(Path.home()/".cache/cppux"))
    ic.add_argument("--offline", action="store_true"); ic.add_argument("--tag")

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
    if args.cmd == "fonts":
        from .fonts import convert
        return convert(args)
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
    if args.cmd == "icons":     return commands.icons(args.action, args.name, args.style,
                                                      args.assets_dir, args.cache_dir,
                                                      args.offline, args.tag)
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
    if args.cppux_source:
        cppux_source = Path(args.cppux_source).expanduser().resolve()
        if not (cppux_source / "CMakeLists.txt").is_file() or not (cppux_source / "include" / "cppux.h").is_file():
            raise CppuxError("E604", f"--cppux-source is not a CPPUX source tree: {cppux_source}", 4)
        args.cppux_source = str(cppux_source)
    if args.build_cppux_plugin and not args.cppux_source:
        raise CppuxError("E604", "--build-cppux-plugin requires --cppux-source", 4)
    if args.cppux_vm_plugin or args.build_cppux_plugin:
        if mode == "aot":
            raise CppuxError("E604", "CPPUX VM plugin requires --script-mode vm or hybrid", 4)
        if args.build_cppux_plugin:
            ext = {"linux":".so", "macos":".dylib", "windows":".lib"}.get(args.target or t.get("platform") or "linux", ".so")
            args.cppux_vm_plugin = str((Path(args.out).expanduser().resolve() / "cppux-native-build" / ("cppux_vm_plugin" + ext)))
        else:
            plugin_lib = Path(args.cppux_vm_plugin).expanduser().resolve()
            if not plugin_lib.is_file():
                raise CppuxError("E604", f"CPPUX VM plugin library not found: {plugin_lib}", 4)
            args.cppux_vm_plugin = str(plugin_lib)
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
            specs_by_name = {s.name: s for s in collect(st)}
            sym = emit_embedded_bytecode(nm, st, specs_by_name, gen, args.strip_bytecode)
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

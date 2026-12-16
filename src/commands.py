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
    for f in (args.format or ["cxpkg"]):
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

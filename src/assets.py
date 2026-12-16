"""Asset materialization, manifest with license/bytes, SVG scanline rasterizer."""
from __future__ import annotations
import hashlib, json, re, shutil, struct, wave
from pathlib import Path
from .errors import CppuxError
from . import material


def materialize(specs, out: Path, opts, log):
    res = out / "resources"
    for d in ("icons","images","sounds"): (res/d).mkdir(parents=True, exist_ok=True)
    (out/"bin"/"plugins").mkdir(parents=True, exist_ok=True)
    man = {"assets": [], "budget_bytes": 0}
    used_material = False
    for s in specs:
        if s.kind == "builtin": continue
        if s.kind == "lib":
            if not s.resolved: raise CppuxError("E401", f"unresolved component '{s.name}'", 7)
            dst = out/"bin"/"plugins"/s.resolved.name
            _copy(s.resolved, dst, opts); man["assets"].append(_entry(s,dst))
        elif s.kind == "material":
            _icons(s,res,opts,man); used_material = True
        elif s.kind == "image":
            dst = res/"images"/(s.name+".bgra"); _image(s.resolved,dst); man["assets"].append(_entry(s,dst))
        elif s.kind == "wav":
            dst = res/"sounds"/s.resolved.name; _wav(s.resolved,dst); man["assets"].append(_entry(s,dst))
        elif s.kind == "url":
            _bundle(s,out,res,opts,man)
    if used_material:
        material.notice(res, opts.get("material_tag", material.PINNED_TAG))
    man["budget_bytes"] = sum(a.get("bytes",0) for a in man["assets"])
    (res/"manifest.json").write_text(json.dumps(man, indent=2))
    log.info(f"assets: {len(man['assets'])} entries, {man['budget_bytes']} bytes")
    return man


def _copy(src,dst,opts):
    if opts.get("asset_mode")=="move": shutil.move(str(src),str(dst))
    else: shutil.copy2(src,dst)


def _entry(s,dst):
    data = dst.read_bytes()
    return {"name":s.name,"kind":s.kind,"source":s.source,"path":str(dst),
            "sha256":hashlib.sha256(data).hexdigest(),"bytes":len(data)}


def _icons(s,res,opts,man):
    style = opts.get("icon_style") or s.source.split(":",1)[1] or "filled"
    sizes = opts.get("icon_sizes") or s.options.get("sizes",[16,24,32])
    names = s.options.get("names") or list(material.FALLBACK)
    fill = opts.get("icon_fill") or s.options.get("fill")
    cache = Path(opts["cache_dir"]); mapping = {}; total = 0
    for i,name in enumerate(names):
        svg = material.fetch_svg(name, style, cache, opts.get("material_offline",False),
                                 opts.get("material_tag", material.PINNED_TAG))
        polys = _svg_path(svg)
        for sz in sizes:
            cov = rasterize(polys, sz)
            atlas = res/"icons"/f"{style}_a8_{sz}.atlas"
            with atlas.open("ab") as f: f.write(struct.pack("<II",sz,sz)); f.write(cov)
            total += len(cov) + 8
            if fill:
                r,g,b = _hex(fill)
                p = atlas.with_suffix(".bgra")
                with p.open("ab") as f:
                    for a in cov: f.write(bytes((b,g,r,a)))
                total += len(cov)*4
        mapping[name] = i
    (res/"icons"/"map.json").write_text(json.dumps(mapping, indent=2))
    man["assets"].append({"name":s.name,"kind":"icons","style":style,"sizes":sizes,
                          "map":mapping,"license":material.LICENSE,"bytes":total,
                          "material_tag":opts.get("material_tag", material.PINNED_TAG)})


def _hex(h):
    h = h.lstrip("#"); return int(h[0:2],16), int(h[2:4],16), int(h[4:6],16)


def _image(src,dst):
    data = src.read_bytes(); dst.write_bytes(b"CPXIMG01"+struct.pack("<I",len(data))+data)


def _wav(src,dst):
    with wave.open(str(src),"rb") as w:
        if w.getnchannels() not in (1,2) or w.getsampwidth()!=2:
            raise CppuxError("E410","wav must be 16-bit PCM mono/stereo",6)
    dst.write_bytes(src.read_bytes())


def _bundle(s,out,res,opts,man):
    root = s.resolved; mf = root/"cxmanifest.json"
    if not mf.is_file():
        c = root/"content"
        if c.is_file():
            dst = res/"sounds"/c.name; _copy(c,dst,opts); man["assets"].append(_entry(s,dst))
        return
    for c in json.loads(mf.read_text()).get("contents",[]):
        p = root/c["path"]; k = c["kind"]
        if k=="lib":
            for lib in p.glob("*"): _copy(lib, out/"bin"/"plugins"/lib.name, opts)
        elif k=="image": _image(p, res/"images"/(c["name"]+".bgra"))
        elif k=="wav": _wav(p, res/"sounds"/p.name)
        elif k=="icons":
            for svg in p.glob("*.svg"):
                polys = _svg_path(svg.read_text())
                for sz in opts.get("icon_sizes",[24]):
                    (res/"icons"/f"{c['name']}_{svg.stem}_{sz}.a8").write_bytes(rasterize(polys,sz))
        man["assets"].append({"name":c["name"],"kind":k,"bundle":s.name})


def _svg_path(svg):
    polys = []
    for d in re.findall(r'd="([^"]+)"', svg): polys.extend(_parse_path(d))
    return polys


def _parse_path(d):
    toks = re.findall(r"[MmLlHhVvCcQqZz]|-?\d*\.?\d+", d)
    polys, cur, x, y, i, cmd, sx, sy = [], [], 0.0, 0.0, 0, "M", 0.0, 0.0
    def num():
        nonlocal i
        v = float(toks[i]); i += 1; return v
    while i < len(toks):
        t = toks[i]
        if t.isalpha():
            cmd = t; i += 1
            if cmd in "Zz":
                if cur: cur.append((sx,sy)); polys.append(cur); cur = []
                x,y = sx,sy
            continue
        if cmd in "Mm":
            dx,dy = num(),num(); x,y = (x+dx,y+dy) if cmd=="m" else (dx,dy)
            if cur: polys.append(cur)
            cur = [(x,y)]; sx,sy = x,y; cmd = "L" if cmd=="M" else "l"
        elif cmd in "Ll":
            dx,dy = num(),num(); x,y = (x+dx,y+dy) if cmd=="l" else (dx,dy); cur.append((x,y))
        elif cmd in "Hh":
            dx = num(); x = x+dx if cmd=="h" else dx; cur.append((x,y))
        elif cmd in "Vv":
            dy = num(); y = y+dy if cmd=="v" else dy; cur.append((x,y))
        elif cmd in "Cc":
            p = [num() for _ in range(6)]
            if cmd=="c": p = [p[j]+(x if j%2==0 else y) for j in range(6)]
            x0,y0 = x,y
            for s in range(1,25):
                t2 = s/24; u = 1-t2
                cur.append((u**3*x0+3*u*u*t2*p[0]+3*u*t2*t2*p[2]+t2**3*p[4],
                            u**3*y0+3*u*u*t2*p[1]+3*u*t2*t2*p[3]+t2**3*p[5]))
            x,y = p[4],p[5]
        elif cmd in "Qq":
            p = [num() for _ in range(4)]
            if cmd=="q": p = [p[j]+(x if j%2==0 else y) for j in range(4)]
            x0,y0 = x,y
            for s in range(1,25):
                t2 = s/24; u = 1-t2
                cur.append((u*u*x0+2*u*t2*p[0]+t2*t2*p[2], u*u*y0+2*u*t2*p[1]+t2*t2*p[3]))
            x,y = p[2],p[3]
        else: i += 1
    if cur: polys.append(cur)
    return polys


def rasterize(polys, size, ss=4):
    n = size*ss; scale = n/24.0
    cov = bytearray(size*size); edges = []
    for poly in polys:
        sp = [(px*scale,py*scale) for px,py in poly]
        for j in range(len(sp)-1): edges.append((sp[j],sp[j+1]))
    for py in range(size):
        for px in range(size):
            hits = 0
            for sy in range(ss):
                yy = py*ss+sy+0.5; xs = []
                for (x0,y0),(x1,y1) in edges:
                    if (y0<=yy<y1) or (y1<=yy<y0):
                        xs.append(x0+(yy-y0)*(x1-x0)/(y1-y0))
                xs.sort()
                for k in range(0,len(xs)-1,2):
                    if xs[k] <= px*ss+ss/2 < xs[k+1]: hits += 1; break
            cov[py*size+px] = int(255*hits/ss)
    return bytes(cov)

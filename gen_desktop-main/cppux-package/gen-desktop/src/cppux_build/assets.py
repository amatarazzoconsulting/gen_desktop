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
        material.notice(res, opts.get("material_tag") or material.PINNED_TAG)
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
    raw_sizes = opts.get("icon_sizes") or s.options.get("sizes") or [16,24,32]
    sizes = sorted({int(round(float(sz))) for sz in raw_sizes})
    if not sizes or min(sizes) < 1 or max(sizes) > 512:
        raise CppuxError("E401", f"icon sizes out of range for '{s.source}': {raw_sizes}", 7)
    names = s.options.get("names") or list(material.FALLBACK)
    fill = opts.get("icon_fill") or s.options.get("fill")
    cache = Path(opts["cache_dir"]); mapping = {}; total = 0
    for sz in sizes:
        for stale in (res/"icons"/f"{style}_a8_{sz}.atlas", res/"icons"/f"{style}_a8_{sz}.bgra"):
            if stale.exists():
                stale.unlink()
    for i,name in enumerate(names):
        svg = material.fetch_svg(name, style, cache, opts.get("material_offline",False),
                                 opts.get("material_tag") or material.PINNED_TAG)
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
                          "material_tag":opts.get("material_tag") or material.PINNED_TAG})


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


_PATH_TOKEN = re.compile(r"[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?")


def _arc_points(x0, y0, rx, ry, rot, large, sweep, x1, y1):
    """Flatten an SVG elliptical arc into line segments (endpoint form)."""
    import math
    if (x0, y0) == (x1, y1):
        return []
    rx, ry = abs(rx), abs(ry)
    if rx == 0.0 or ry == 0.0:
        return [(x1, y1)]
    phi = math.radians(rot % 360.0)
    cos_phi, sin_phi = math.cos(phi), math.sin(phi)
    dx2, dy2 = (x0 - x1) / 2.0, (y0 - y1) / 2.0
    x1p = cos_phi * dx2 + sin_phi * dy2
    y1p = -sin_phi * dx2 + cos_phi * dy2
    lam = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry)
    if lam > 1.0:
        scale = math.sqrt(lam)
        rx, ry = rx * scale, ry * scale
    num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p
    den = rx * rx * y1p * y1p + ry * ry * x1p * x1p
    coef = 0.0 if den == 0.0 else math.sqrt(max(0.0, num / den))
    if large == sweep:
        coef = -coef
    cxp = coef * rx * y1p / ry
    cyp = -coef * ry * x1p / rx
    cx = cos_phi * cxp - sin_phi * cyp + (x0 + x1) / 2.0
    cy = sin_phi * cxp + cos_phi * cyp + (y0 + y1) / 2.0

    def angle(ux, uy, vx, vy):
        dot = ux * vx + uy * vy
        n = math.hypot(ux, uy) * math.hypot(vx, vy)
        a = math.acos(max(-1.0, min(1.0, dot / n))) if n else 0.0
        return -a if ux * vy - uy * vx < 0 else a

    ux, uy = (x1p - cxp) / rx, (y1p - cyp) / ry
    vx, vy = (-x1p - cxp) / rx, (-y1p - cyp) / ry
    theta1 = angle(1.0, 0.0, ux, uy)
    dtheta = angle(ux, uy, vx, vy) % (2.0 * math.pi)
    if not sweep and dtheta > 0:
        dtheta -= 2.0 * math.pi
    elif sweep and dtheta < 0:
        dtheta += 2.0 * math.pi
    steps = max(1, int(math.ceil(abs(dtheta) / (math.pi / 12.0))))
    pts = []
    for k in range(1, steps + 1):
        t = theta1 + dtheta * k / steps
        cos_t, sin_t = math.cos(t), math.sin(t)
        pts.append((cx + cos_phi * rx * cos_t - sin_phi * ry * sin_t,
                    cy + sin_phi * rx * cos_t + cos_phi * ry * sin_t))
    return pts


def _parse_path(d):
    """Parse an SVG path into closed/open polylines.

    Supports M/L/H/V/C/S/Q/T/A/Z in absolute and relative form, including
    implicit command repetition. Curves and arcs are flattened to segments.
    """
    toks = _PATH_TOKEN.findall(d)
    polys, cur = [], []
    x = y = sx = sy = 0.0
    prev_ctrl = None          # last cubic control point (for S/s)
    prev_qctrl = None         # last quadratic control point (for T/t)
    cmd = None
    i = 0

    def is_num(t):
        return bool(t) and (t[0].isdigit() or t in "+-." or t[0] in "+-.")

    def nums(n):
        nonlocal i
        vals = []
        for _ in range(n):
            if i >= len(toks) or not is_num(toks[i]):
                raise ValueError(f"malformed path near {toks[i:i+2]!r}")
            vals.append(float(toks[i])); i += 1
        return vals

    while i < len(toks):
        t = toks[i]
        if t.isalpha():
            cmd = t
            i += 1
            if cmd in "Zz":
                if cur:
                    cur.append((sx, sy)); polys.append(cur); cur = []
                x, y = sx, sy
                prev_ctrl = prev_qctrl = None
            continue
        if cmd is None:
            i += 1; continue
        rel = cmd.islower()
        c = cmd.upper()
        if c == "M":
            px, py = nums(2)
            x, y = (x + px, y + py) if rel else (px, py)
            if cur:
                polys.append(cur)
            cur = [(x, y)]; sx, sy = x, y
            cmd = "l" if rel else "L"       # subsequent pairs are lineto
            prev_ctrl = prev_qctrl = None
        elif c == "L":
            px, py = nums(2)
            x, y = (x + px, y + py) if rel else (px, py)
            cur.append((x, y)); prev_ctrl = prev_qctrl = None
        elif c == "H":
            px = nums(1)[0]
            x = x + px if rel else px
            cur.append((x, y)); prev_ctrl = prev_qctrl = None
        elif c == "V":
            py = nums(1)[0]
            y = y + py if rel else py
            cur.append((x, y)); prev_ctrl = prev_qctrl = None
        elif c in "CS":
            if c == "C":
                p = nums(6)
            else:
                p = nums(4)
                if prev_ctrl is not None:
                    p = [2 * x - prev_ctrl[0], 2 * y - prev_ctrl[1]] + p
                else:
                    p = [x, y] + p
            if rel:
                p = [p[j] + (x if j % 2 == 0 else y) for j in range(6)]
            x0, y0 = x, y
            for s in range(1, 25):
                t2 = s / 24.0; u = 1 - t2
                cur.append((u**3*x0 + 3*u*u*t2*p[0] + 3*u*t2*t2*p[2] + t2**3*p[4],
                            u**3*y0 + 3*u*u*t2*p[1] + 3*u*t2*t2*p[3] + t2**3*p[5]))
            prev_ctrl = (p[2], p[3]); prev_qctrl = None
            x, y = p[4], p[5]
        elif c in "QT":
            if c == "Q":
                p = nums(4)
            else:
                p = nums(2)
                if prev_qctrl is not None:
                    p = [2 * x - prev_qctrl[0], 2 * y - prev_qctrl[1]] + p
                else:
                    p = [x, y] + p
            if rel:
                p = [p[j] + (x if j % 2 == 0 else y) for j in range(4)]
            x0, y0 = x, y
            for s in range(1, 25):
                t2 = s / 24.0; u = 1 - t2
                cur.append((u*u*x0 + 2*u*t2*p[0] + t2*t2*p[2],
                            u*u*y0 + 2*u*t2*p[1] + t2*t2*p[3]))
            prev_qctrl = (p[0], p[1]); prev_ctrl = None
            x, y = p[2], p[3]
        elif c == "A":
            rx, ry, rot, large, sweep, ex, ey = nums(7)
            ex, ey = (x + ex, y + ey) if rel else (ex, ey)
            for pt in _arc_points(x, y, rx, ry, rot, bool(large), bool(sweep), ex, ey):
                cur.append(pt)
            x, y = ex, ey
            prev_ctrl = prev_qctrl = None
        else:
            i += 1
    if cur:
        polys.append(cur)
    return polys


def rasterize(polys, size, ss=4):
    size = int(round(size))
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

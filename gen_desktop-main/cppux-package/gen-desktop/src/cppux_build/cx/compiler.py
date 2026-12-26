"""AST -> bytecode. Executed by the VM embedded in the produced program."""
from __future__ import annotations
from . import ast as A
from .bytecode import Module, Func, OPS, WIDTHS
from .semantic import children, dotted
from ..errors import CppuxError

KIND_CODE = {"builtin":0,"lib":1,"url":1,"material":2,"image":3,"wav":4,"application":5}


def widths(name):
    if name=="CALL_HOST": return (2,2,1)
    if name in ("CALL_METHOD","CLOSURE"): return (2,1)
    if name in ("MATCH_LIT","MATCH_LEN"): return (2,2)
    if name=="VISIT_REG": return (2,2,2,2)
    if name=="EVENT_REG": return (2,2)
    w = WIDTHS.get(name,0)
    return (w,) if w else ()


class FB:
    def __init__(self, mod, name, params, parent=None):
        self.mod, self.name, self.parent = mod, name, parent
        self.code = bytearray(); self.locals = list(params); self.upvals = []
        self.cells = set(); self.arity = len(params); self.async_ = False
        self.breaks = []; self.conts = []

    def op(self, name, *operands):
        off = len(self.code); self.code.append(OPS[name])
        for o,w in zip(operands, widths(name)):
            signed = name.startswith(("JMP","ITER_NEXT","LOOP_BACK","MATCH","COALESCE","TRY_BEGIN","CATCH"))
            self.code += int(o).to_bytes(w,"little",signed=signed and w==2)
        return off

    def local(self, n):
        if n in self.locals: return self.locals.index(n)
        self.locals.append(n); return len(self.locals)-1

    def upval(self, n):
        for i,(nm,_) in enumerate(self.upvals):
            if nm == n: return i
        if self.parent and n in self.parent.locals:
            self.upvals.append((n, self.parent.locals.index(n))); return len(self.upvals)-1
        return None

    def patch(self, off, target):
        self.code[off+1:off+3] = (target-(off+3)).to_bytes(2,"little",signed=True)


class Compiler:
    def __init__(self, name, imports):
        self.mod = Module(); self.name = name
        self.imports = {k:i for i,k in enumerate(imports)}
        self.specs = imports; self.globals = set(); self.funcs = []
        self.main = FB(self.mod, "__main__", []); self.funcs.append(self.main)

    def compile(self, stmts):
        for nm, spec in self.specs.items():
            self.mod.imports.append((self.mod.name_idx(nm), self.mod.name_idx(spec.source),
                                     KIND_CODE.get(spec.kind,1), 0))
        for st in stmts:
            if isinstance(st, A.Assign):
                for t in st.targets:
                    if isinstance(t, A.Name): self.globals.add(t.id)
            if isinstance(st, A.Def): self.globals.add(st.name)
        for st in stmts:
            if isinstance(st, A.Def): self.function(st)
        for st in stmts:
            if isinstance(st, A.On):
                fb = self.function(st, f"on_{st.event.replace('.','_')}")
                self.main.op("EVENT_REG", self.mod.name_idx(st.event), self.funcs.index(fb))
            elif isinstance(st, A.Visit): self.visit(st)
            elif isinstance(st, A.Import): self.main.op("IMPORT", self.imports[st.name])
            else: self.stmt(self.main, st)
        self.main.op("HALT"); self._finalize(); return self.mod

    def _finalize(self):
        off = 0
        for fb in self.funcs:
            self.mod.funcs.append(Func(self.mod.name_idx(fb.name), fb.arity,
                                       1 if fb.async_ else 0, len(fb.locals), len(fb.upvals),
                                       off, len(fb.code)))
            self.mod.code += fb.code; off += len(fb.code)

    def function(self, node, fname=None):
        fb = FB(self.mod, fname or node.name, getattr(node,"params",[]), self.main)
        fb.async_ = self._async(node.body); self.funcs.append(fb)
        for s in node.body: self.stmt(fb, s)
        fb.op("RETURN_VOID")
        if isinstance(node, A.Def):
            self.main.op("CLOSURE", self.funcs.index(fb), 0)
            self.main.op("STORE_GLOBAL", self.mod.name_idx(node.name))
        return fb

    def visit(self, v):
        src = FB(self.mod, f"vsrc{v.line}", [], self.main)
        self.expr(src, v.source); src.op("RETURN"); self.funcs.append(src)
        add = self._vfn(v.body, v.var, f"vadd{v.line}")
        upd = self._vfn(v.handlers.get("update",[]), v.var, f"vupd{v.line}")
        rem = self._vfn(v.handlers.get("remove",[]), v.var, f"vrem{v.line}")
        self.main.op("VISIT_REG", self.funcs.index(src), self.funcs.index(add),
                     self.funcs.index(upd), self.funcs.index(rem))

    def _vfn(self, body, var, name):
        fb = FB(self.mod, name, [var], self.main); self.funcs.append(fb)
        for s in body: self.stmt(fb, s)
        fb.op("RETURN_VOID"); return fb

    def _async(self, body):
        found = False
        def w(n):
            nonlocal found
            if isinstance(n, A.Call) and n.await_: found = True
            for c in children(n): w(c)
        for s in body: w(s)
        return found

    def stmt(self, fb, s):
        if isinstance(s, A.Assign): self.assign(fb, s)
        elif isinstance(s, A.If):
            ends = []
            self.expr(fb, s.cond); j = fb.op("JMP_IF_FALSE",0)
            for x in s.then: self.stmt(fb,x)
            if s.elifs or s.orelse: ends.append(fb.op("JMP",0))
            fb.patch(j, len(fb.code))
            for c,b in s.elifs:
                self.expr(fb,c); j2 = fb.op("JMP_IF_FALSE",0)
                for x in b: self.stmt(fb,x)
                ends.append(fb.op("JMP",0)); fb.patch(j2,len(fb.code))
            for x in s.orelse: self.stmt(fb,x)
            for e in ends: fb.patch(e,len(fb.code))
        elif isinstance(s, A.While):
            start = len(fb.code); self.expr(fb,s.cond); j = fb.op("JMP_IF_FALSE",0)
            fb.breaks.append([]); fb.conts.append([])
            for x in s.body: self.stmt(fb,x)
            fb.op("LOOP_BACK", start-(len(fb.code)+3)); fb.patch(j,len(fb.code))
            for b in fb.breaks.pop(): fb.patch(b,len(fb.code))
            for c in fb.conts.pop(): fb.patch(c,start)
        elif isinstance(s, A.For):
            self.expr(fb,s.iter); fb.op("ITER_NEW"); start = len(fb.code)
            j = fb.op("ITER_NEXT",0); fb.op("STORE_LOCAL", fb.local(s.var))
            fb.breaks.append([]); fb.conts.append([])
            for x in s.body: self.stmt(fb,x)
            fb.op("LOOP_BACK", start-(len(fb.code)+3)); fb.patch(j,len(fb.code)); fb.op("POP")
            for b in fb.breaks.pop(): fb.patch(b,len(fb.code))
            for c in fb.conts.pop(): fb.patch(c,start)
        elif isinstance(s, A.Match): self.match(fb,s)
        elif isinstance(s, A.Try): self.tryn(fb,s)
        elif isinstance(s, A.Return):
            if s.value is not None: self.expr(fb,s.value); fb.op("RETURN")
            else: fb.op("RETURN_VOID")
        elif isinstance(s, A.Break):
            if not fb.breaks: raise CppuxError("E321","break outside loop",line=s.line)
            fb.breaks[-1].append(fb.op("JMP",0))
        elif isinstance(s, A.Continue):
            if not fb.conts: raise CppuxError("E322","continue outside loop",line=s.line)
            fb.conts[-1].append(fb.op("JMP",0))
        elif isinstance(s, A.Nonlocal):
            for n in s.names:
                if fb.parent: fb.parent.cells.add(n); fb.cells.add(n)
        elif isinstance(s, (A.Global, A.Pass)): fb.op("NOP")
        elif isinstance(s, A.ExprStmt): self.expr(fb,s.expr); fb.op("POP")
        elif isinstance(s, A.Def): self.function(s)
        elif isinstance(s, A.Import): fb.op("IMPORT", self.imports[s.name])
        else: self.expr(fb,s); fb.op("POP")

    def tryn(self, fb, s):
        j = fb.op("TRY_BEGIN", 0); ends = []
        for x in s.body: self.stmt(fb,x)
        fb.op("TRY_END"); ends.append(fb.op("JMP",0)); fb.patch(j,len(fb.code))
        for nm, body in s.handlers:
            if nm: fb.op("CATCH", fb.local(nm))
            for x in body: self.stmt(fb,x)
            ends.append(fb.op("JMP",0))
        for e in ends: fb.patch(e,len(fb.code))
        if s.final:
            fb.op("FINALLY")
            for x in s.final: self.stmt(fb,x)

    def assign(self, fb, a):
        self.expr(fb,a.value)
        if len(a.targets) > 1:
            for i,t in enumerate(a.targets):
                fb.op("DUP"); fb.op("CONST", self.mod.const_idx("num",float(i))); fb.op("INDEX")
                self.store(fb,t)
            fb.op("POP"); return
        t = a.targets[0]
        if a.op != "=":
            self.load_target(fb,t)
            fb.op({"+=":"ADD","-=":"SUB","*=":"MUL","/=":"DIV","%=":"MOD"}[a.op])
        self.store(fb,t)

    def load_target(self, fb, t):
        if isinstance(t, A.Name): self.load_name(fb,t.id)
        elif isinstance(t, A.Attr): self.expr(fb,t.obj); fb.op("ATTR", self.mod.name_idx(t.name))
        elif isinstance(t, A.Index): self.expr(fb,t.obj); self.expr(fb,t.index); fb.op("INDEX")

    def store(self, fb, t):
        if isinstance(t, A.Name):
            if t.id in fb.cells: fb.op("STORE_CELL", fb.local(t.id))
            elif t.id in self.globals: fb.op("STORE_GLOBAL", self.mod.name_idx(t.id))
            else:
                slot = fb.local(t.id); fb.op("STORE_LOCAL", slot)
                if fb.parent and t.id in fb.parent.cells: fb.op("MAKE_CELL", slot)
        elif isinstance(t, A.Attr): self.expr(fb,t.obj); fb.op("SET_ATTR", self.mod.name_idx(t.name))
        elif isinstance(t, A.Index): self.expr(fb,t.obj); self.expr(fb,t.index); fb.op("SET_INDEX")
        else: raise CppuxError("E320","invalid assignment target",line=t.line)

    def load_name(self, fb, n):
        if n in fb.locals:
            fb.op("LOAD_CELL" if n in fb.cells else "LOAD_LOCAL", fb.locals.index(n))
        elif (u := fb.upval(n)) is not None: fb.op("LOAD_UPVAL", u)
        else: fb.op("LOAD_GLOBAL", self.mod.name_idx(n))

    def match(self, fb, m):
        self.expr(fb,m.subject); slot = fb.local(f"_m{m.line}"); fb.op("STORE_LOCAL",slot)
        ends = []
        for c in m.cases:
            fb.op("LOAD_LOCAL",slot); jumps, binds = self.pat(fb,c.pattern,slot)
            if c.guard:
                self.expr(fb,c.guard); jumps.append(fb.op("JMP_IF_FALSE",0))
            for n,_ in binds: fb.op("LOAD_LOCAL",slot); fb.op("MATCH_BIND", fb.local(n))
            for x in c.body: self.stmt(fb,x)
            ends.append(fb.op("JMP",0))
            for j in jumps: fb.patch(j,len(fb.code))
            fb.op("POP")
        for e in ends: fb.patch(e,len(fb.code))

    def pat(self, fb, p, slot):
        jumps, binds = [], []
        if p[0]=="wild": return jumps, binds
        if p[0]=="lit":
            tag = "str" if isinstance(p[1],str) else ("bool" if isinstance(p[1],bool) else "num")
            jumps.append(fb.op("MATCH_LIT", self.mod.const_idx(tag,p[1]), 0)); return jumps, binds
        if p[0]=="bind": binds.append((p[1],p[1])); fb.op("MATCH_BIND", fb.local(p[1])); return jumps, binds
        if p[0]=="alt":
            ok = []
            for a in p[1]:
                j,b = self.pat(fb,a,slot)
                if not j: return [], b
                ok.append((j,b))
            end = fb.op("JMP",0)
            for j,b in ok:
                for x in j: fb.patch(x,len(fb.code))
                binds += b
            fb.patch(end,len(fb.code)); return jumps, binds
        if p[0]=="list":
            jumps.append(fb.op("MATCH_LEN", len(p[1]), 0))
            for i,a in enumerate(p[1]):
                fb.op("LOAD_LOCAL",slot); fb.op("CONST", self.mod.const_idx("num",float(i))); fb.op("INDEX")
                j,b = self.pat(fb,a,slot); jumps += j; binds += b
            return jumps, binds
        return jumps, binds

    def expr(self, fb, e):
        if e is None: fb.op("NULL"); return
        if isinstance(e, A.Num): fb.op("CONST", self.mod.const_idx("num",e.value))
        elif isinstance(e, A.Str): fb.op("CONST", self.mod.const_idx("str",e.value))
        elif isinstance(e, A.Bool): fb.op("TRUE" if e.value else "FALSE")
        elif isinstance(e, A.NoneLit): fb.op("NULL")
        elif isinstance(e, A.Name): self.load_name(fb,e.id)
        elif isinstance(e, A.ListLit):
            for i in e.items: self.expr(fb,i)
            fb.op("LIST", len(e.items))
        elif isinstance(e, A.RecordLit):
            for k,v in e.pairs:
                fb.op("CONST", self.mod.const_idx("str", k.value if isinstance(k,A.Str) else str(k)))
                self.expr(fb,v)
            fb.op("RECORD", len(e.pairs))
        elif isinstance(e, A.Attr): self.expr(fb,e.obj); fb.op("ATTR", self.mod.name_idx(e.name))
        elif isinstance(e, A.SafeAttr): self.expr(fb,e.obj); fb.op("SAFE_ATTR", self.mod.name_idx(e.name))
        elif isinstance(e, A.Index): self.expr(fb,e.obj); self.expr(fb,e.index); fb.op("INDEX")
        elif isinstance(e, A.UnaryOp): self.expr(fb,e.operand); fb.op("NOT" if e.op=="not" else "NEG")
        elif isinstance(e, A.Chain): self.chain(fb,e)
        elif isinstance(e, A.Coalesce):
            self.expr(fb,e.left); j = fb.op("COALESCE",0); fb.op("POP")
            self.expr(fb,e.right); fb.patch(j,len(fb.code))
        elif isinstance(e, A.BinOp): self.binop(fb,e)
        elif isinstance(e, A.Ternary):
            self.expr(fb,e.cond); j = fb.op("JMP_IF_FALSE",0)
            self.expr(fb,e.then); end = fb.op("JMP",0)
            fb.patch(j,len(fb.code)); self.expr(fb,e.orelse); fb.patch(end,len(fb.code))
        elif isinstance(e, A.Lambda):
            sub = FB(self.mod, f"lam{e.line}", e.params, fb); self.funcs.append(sub)
            self.expr(sub,e.body); sub.op("RETURN")
            fb.op("CLOSURE", self.funcs.index(sub), len(sub.upvals))
            for _,src in sub.upvals: fb.op("LOAD_LOCAL", src)
        elif isinstance(e, A.FString):
            first = True
            for p in e.parts:
                if isinstance(p,str): fb.op("CONST", self.mod.const_idx("str",p))
                else: self.expr(fb,p)
                if not first: fb.op("CONCAT")
                first = False
            if first: fb.op("CONST", self.mod.const_idx("str",""))
        elif isinstance(e, A.Call): self.call(fb,e)
        else: fb.op("NULL")

    def chain(self, fb, e):
        self.expr(fb,e.first); jumps = []
        for op,rhs in e.ops:
            fb.op("DUP"); self.expr(fb,rhs)
            fb.op({"==":"EQ","!=":"NE","<":"LT","<=":"LE",">":"GT",">=":"GE",
                   "in":"IN","not in":"NOT_IN"}[op])
            jumps.append(fb.op("JMP_IF_FALSE",0)); fb.op("POP")
        end = fb.op("JMP",0)
        for j in jumps: fb.patch(j,len(fb.code))
        fb.patch(end,len(fb.code))

    def binop(self, fb, e):
        if e.op in ("and","or"):
            self.expr(fb,e.left); fb.op("DUP")
            j = fb.op("JMP_IF_FALSE" if e.op=="and" else "JMP_IF_TRUE",0)
            fb.op("POP"); self.expr(fb,e.right); fb.patch(j,len(fb.code)); return
        self.expr(fb,e.left); self.expr(fb,e.right)
        fb.op({"+":"ADD","-":"SUB","*":"MUL","/":"DIV","%":"MOD","**":"POW","//":"IDIV",
               "==":"EQ","!=":"NE","<":"LT","<=":"LE",">":"GT",">=":"GE",
               "in":"IN","not in":"NOT_IN"}[e.op])

    def call(self, fb, c):
        args = c.args + list(c.kwargs.values())
        if isinstance(c.func, (A.Attr, A.SafeAttr)):
            root = dotted(c.func.obj)
            if root in self.imports:
                for a in args: self.expr(fb,a)
                fb.op("CALL_HOST", self.imports[root], self.mod.name_idx(c.func.name), len(args))
            else:
                self.expr(fb, c.func.obj)
                for a in args: self.expr(fb,a)
                fb.op("CALL_METHOD", self.mod.name_idx(c.func.name), len(args))
        else:
            self.expr(fb,c.func)
            for a in args: self.expr(fb,a)
            fb.op("CALL", len(args))
        if c.await_: fb.async_ = True; fb.op("AWAIT")


def compile_module(name, stmts, imports): return Compiler(name, imports).compile(stmts)

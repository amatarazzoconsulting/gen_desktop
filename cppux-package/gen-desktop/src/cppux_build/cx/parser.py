"""Recursive-descent parser for the full CXScript grammar."""
from __future__ import annotations
from .lexer import tokenize
from . import ast as A
from ..errors import CppuxError


class Parser:
    def __init__(self, toks, file): self.t, self.i, self.file = toks, 0, file
    def peek(self, k=0): return self.t[min(self.i+k, len(self.t)-1)]
    def at(self, kind, value=None):
        t = self.peek(); return t.kind == kind and (value is None or t.value == value)

    def take(self, kind=None, value=None):
        t = self.peek()
        if kind and t.kind != kind:
            raise CppuxError("E010", f"expected {kind}, got {t.kind} {t.value!r}", file=self.file, line=t.line)
        if value and t.value != value:
            raise CppuxError("E010", f"expected {value!r}", file=self.file, line=t.line)
        self.i += 1; return t

    def nl(self):
        while self.at("NEWLINE"): self.take()
    def end(self):
        if self.at("NEWLINE"): self.take()

    def parse(self):
        out = []; self.nl()
        while not self.at("EOF"):
            out.append(self.statement()); self.nl()
        return out

    def suite(self):
        self.take(":")
        if self.at("NEWLINE"):
            self.take(); self.take("INDENT"); body = []; self.nl()
            while not self.at("DEDENT") and not self.at("EOF"):
                body.append(self.statement()); self.nl()
            if self.at("DEDENT"): self.take()
            return body
        return [self.simple()]

    def statement(self):
        for kw, fn in (("from",self.import_s),("def",self.def_s),("on",self.on_s),
                       ("visit",self.visit_s),("if",self.if_s),("while",self.while_s),
                       ("for",self.for_s),("match",self.match_s),("try",self.try_s),
                       ("global",self.global_s),("nonlocal",self.nonlocal_s)):
            if self.at(kw): return fn()
        return self.simple()

    def simple(self):
        ln = self.peek().line
        if self.at("return"):
            self.take(); v = None if self.at("NEWLINE") else self.expr(); self.end()
            return A.Return(line=ln, value=v)
        for kw, cls in (("pass",A.Pass),("break",A.Break),("continue",A.Continue)):
            if self.at(kw): self.take(); self.end(); return cls(line=ln)
        first = self.expr(); targets = [first]
        while self.at(","): self.take(); targets.append(self.expr())
        if self.peek().kind in ("=","+=","-=","*=","/=","%="):
            op = self.take().value; v = self.expr(); self.end()
            return A.Assign(line=ln, targets=targets, op=op, value=v)
        self.end(); return A.ExprStmt(line=ln, expr=first)

    def import_s(self):
        ln = self.take("from").line
        src = self.take("STRING").value; self.take("import"); name = self.take("IDENT").value
        opts, sigs = {}, []
        if self.at(":"):
            self.take(); self.take("NEWLINE"); self.take("INDENT"); self.nl()
            while not self.at("DEDENT") and not self.at("EOF"):
                if self.at("def"): sigs.append(self.sig())
                else:
                    k = self.take("IDENT").value; self.take("="); opts[k] = self.const(); self.end()
                self.nl()
            if self.at("DEDENT"): self.take()
        self.end(); return A.Import(line=ln, source=src, name=name, options=opts, signatures=sigs)

    def sig(self):
        ln = self.take("def").line
        name = self.take("IDENT").value; params = self.params(); ret = "value"
        if self.at("->"): self.take(); ret = self.take("IDENT").value
        cb, cbp = None, []
        if self.at("callback"):
            self.take(); cb = self.take("IDENT").value; cbp = self.params()
        self.end(); return A.Sig(line=ln, name=name, params=params, ret=ret, callback=cb, cb_params=cbp)

    def params(self):
        self.take("("); ps = []
        while not self.at(")"):
            ps.append(self.take("IDENT").value)
            if self.at(":"): self.take(); self.take("IDENT")
            if self.at(","): self.take()
        self.take(")"); return ps

    def def_s(self):
        ln = self.take("def").line
        n = self.take("IDENT").value; ps = self.params()
        return A.Def(line=ln, name=n, params=ps, body=self.suite())

    def on_s(self):
        ln = self.take("on").line
        ev = self.take("IDENT").value
        while self.at("."): self.take(); ev += "." + self.take("IDENT").value
        ps = self.params() if self.at("(") else []
        return A.On(line=ln, event=ev, params=ps, body=self.suite())

    def visit_s(self):
        ln = self.take("visit").line
        src = self.expr(); self.take("as"); var = self.take("IDENT").value
        body = self.suite(); h = {}
        for st in list(body):
            if isinstance(st, A.On): h[st.event] = st.body; body.remove(st)
        return A.Visit(line=ln, source=src, var=var, body=body, handlers=h)

    def if_s(self):
        ln = self.take("if").line
        c = self.expr(); th = self.suite(); elifs, oe = [], []
        self.nl()
        while self.at("elif"):
            self.take(); cc = self.expr(); bb = self.suite(); elifs.append((cc,bb)); self.nl()
        if self.at("else"): self.take(); oe = self.suite()
        return A.If(line=ln, cond=c, then=th, elifs=elifs, orelse=oe)

    def while_s(self):
        ln = self.take("while").line
        return A.While(line=ln, cond=self.expr(), body=self.suite())

    def for_s(self):
        ln = self.take("for").line
        v = self.take("IDENT").value; self.take("in")
        return A.For(line=ln, var=v, iter=self.expr(), body=self.suite())

    def try_s(self):
        ln = self.take("try").line
        body = self.suite(); hs = []; fin = []; self.nl()
        while self.at("except"):
            self.take(); nm = None
            if self.at("as"): self.take(); nm = self.take("IDENT").value
            hs.append((nm, self.suite())); self.nl()
        if self.at("finally"): self.take(); fin = self.suite()
        return A.Try(line=ln, body=body, handlers=hs, final=fin)

    def match_s(self):
        ln = self.take("match").line
        subj = self.expr(); self.take(":"); self.take("NEWLINE"); self.take("INDENT")
        cases = []; self.nl()
        while self.at("case"):
            cln = self.take().line; pat = self.pattern(); g = None
            if self.at("if"): self.take(); g = self.expr()
            cases.append(A.Case(line=cln, pattern=pat, guard=g, body=self.suite())); self.nl()
        if self.at("DEDENT"): self.take()
        return A.Match(line=ln, subject=subj, cases=cases)

    def pattern(self):
        alts = [self.pat_atom()]
        while self.at("|"): self.take(); alts.append(self.pat_atom())
        return alts[0] if len(alts)==1 else ("alt", alts)

    def pat_atom(self):
        if self.at("IDENT") and self.peek().value == "_": self.take(); return ("wild",)
        if self.at("STRING"): return ("lit", self.take().value)
        if self.at("NUMBER"): return ("lit", float(self.take().value))
        if self.at("True") or self.at("False"): return ("lit", self.take().kind=="True")
        if self.at("["):
            self.take(); items = []
            while not self.at("]"):
                items.append(self.pat_atom())
                if self.at(","): self.take()
            self.take("]"); return ("list", items)
        return ("bind", self.take("IDENT").value)

    def global_s(self):
        ln = self.take("global").line; ns = [self.take("IDENT").value]
        while self.at(","): self.take(); ns.append(self.take("IDENT").value)
        self.end(); return A.Global(line=ln, names=ns)

    def nonlocal_s(self):
        ln = self.take("nonlocal").line; ns = [self.take("IDENT").value]
        while self.at(","): self.take(); ns.append(self.take("IDENT").value)
        self.end(); return A.Nonlocal(line=ln, names=ns)

    def const(self):
        if self.at("STRING"): return self.take().value
        if self.at("NUMBER"): return float(self.take().value)
        if self.at("["):
            self.take(); items = []
            while not self.at("]"):
                items.append(self.const())
                if self.at(","): self.take()
            self.take("]"); return items
        if self.at("True") or self.at("False"): return self.take().kind=="True"
        return self.take("IDENT").value

    def expr(self):
        e = self.or_e()
        if self.at("if"):
            self.take(); c = self.or_e(); self.take("else"); o = self.expr()
            return A.Ternary(line=e.line, then=e, cond=c, orelse=o)
        while self.at("??"):
            self.take(); e = A.Coalesce(line=e.line, left=e, right=self.or_e())
        return e

    def or_e(self):
        e = self.and_e()
        while self.at("or"): self.take(); e = A.BinOp(line=e.line, op="or", left=e, right=self.and_e())
        return e

    def and_e(self):
        e = self.not_e()
        while self.at("and"): self.take(); e = A.BinOp(line=e.line, op="and", left=e, right=self.not_e())
        return e

    def not_e(self):
        if self.at("not"):
            ln = self.take().line; return A.UnaryOp(line=ln, op="not", operand=self.not_e())
        return self.cmp()

    def cmp(self):
        e = self.arith(); ops = []
        while self.peek().kind in ("==","!=","<","<=",">",">=","in") or \
              (self.at("not") and self.peek(1).kind=="in"):
            if self.at("not"): self.take(); self.take("in"); op = "not in"
            else: op = self.take().value
            ops.append((op, self.arith()))
        return A.Chain(line=e.line, first=e, ops=ops) if ops else e

    def arith(self):
        e = self.term()
        while self.at("+") or self.at("-"):
            op = self.take().value; e = A.BinOp(line=e.line, op=op, left=e, right=self.term())
        return e

    def term(self):
        e = self.unary()
        while self.peek().kind in ("*","/","%","**","//"):
            op = self.take().value; e = A.BinOp(line=e.line, op=op, left=e, right=self.unary())
        return e

    def unary(self):
        if self.at("-") or self.at("+"):
            ln = self.peek().line; op = self.take().value
            return A.UnaryOp(line=ln, op=op, operand=self.unary())
        return self.postfix()

    def postfix(self):
        e = self.atom()
        while True:
            if self.at("?."): self.take(); e = A.SafeAttr(line=e.line, obj=e, name=self.take("IDENT").value)
            elif self.at("."): self.take(); e = A.Attr(line=e.line, obj=e, name=self.take("IDENT").value)
            elif self.at("("):
                args, kw = self.call_args(); e = A.Call(line=e.line, func=e, args=args, kwargs=kw)
            elif self.at("["):
                self.take(); i = self.expr(); self.take("]"); e = A.Index(line=e.line, obj=e, index=i)
            else: break
        return e

    def call_args(self):
        self.take("("); args, kw = [], {}
        while not self.at(")"):
            if self.peek().kind=="IDENT" and self.peek(1).kind=="=":
                k = self.take().value; self.take("="); kw[k] = self.expr()
            else: args.append(self.expr())
            if self.at(","): self.take()
        self.take(")"); return args, kw

    def atom(self):
        t = self.peek(); ln = t.line
        if self.at("await"):
            self.take(); c = self.postfix()
            if isinstance(c, A.Call): c.await_ = True
            return c
        if self.at("lambda"):
            self.take(); ps = []
            while not self.at(":"):
                ps.append(self.take("IDENT").value)
                if self.at(","): self.take()
            self.take(":"); return A.Lambda(line=ln, params=ps, body=self.expr())
        if self.at("NUMBER"): return A.Num(line=ln, value=float(self.take().value))
        if self.at("STRING"): return A.Str(line=ln, value=self.take().value)
        if self.at("FSTRING"): return A.FString(line=ln, parts=self._fp(self.take().value))
        if self.at("True"): self.take(); return A.Bool(line=ln, value=True)
        if self.at("False"): self.take(); return A.Bool(line=ln, value=False)
        if self.at("None"): self.take(); return A.NoneLit(line=ln)
        if self.at("("): self.take(); e = self.expr(); self.take(")"); return e
        if self.at("["):
            self.take(); items = []
            while not self.at("]"):
                items.append(self.expr())
                if self.at(","): self.take()
            self.take("]"); return A.ListLit(line=ln, items=items)
        if self.at("{"):
            self.take(); pairs = []
            while not self.at("}"):
                k = self.expr(); self.take(":"); v = self.expr(); pairs.append((k,v))
                if self.at(","): self.take()
            self.take("}"); return A.RecordLit(line=ln, pairs=pairs)
        if self.at("IDENT"): return A.Name(line=ln, id=self.take().value)
        raise CppuxError("E011", f"unexpected token {t.kind} {t.value!r}", file=self.file, line=ln)

    def _fp(self, s):
        parts, buf, i = [], [], 0
        while i < len(s):
            if s[i] == "{":
                if buf: parts.append("".join(buf)); buf = []
                j = s.index("}", i)
                parts.append(Parser(tokenize(s[i+1:j], self.file), self.file).expr()); i = j+1
            else: buf.append(s[i]); i += 1
        if buf: parts.append("".join(buf))
        return parts


def parse(src, file=""): return Parser(tokenize(src, file), file).parse()

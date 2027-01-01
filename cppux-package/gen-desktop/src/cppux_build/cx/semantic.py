"""Event gates, capabilities, scope analysis, library awareness."""
from __future__ import annotations
import fnmatch
from . import ast as A
from ..libs import CATALOG

DESKTOP_LIFECYCLE = {"boot","shutdown","restart","login","logout","lock","unlock"}
BUILTINS = {"len","range","keys","values","items","str","num","int","bool","abs",
            "min","max","sum","sorted","enumerate","type_of","print"}
HOST_ROOTS = {"ui","menu","panel","launcher","session","sources","auth","greeter",
              "alarm","state","token","clock","prompt","canvas","board","connector"}
CAP_FOR = {
 "system.run":"system.run", "system.spawn":"system.run", "system.detach":"system.run",
 "fs.write_text":"fs.write", "fs.write_bytes":"fs.write", "fs.mkdir":"fs.write",
 "fs.remove":"fs.write", "fs.rename":"fs.write", "fs.copy":"fs.write",
 "net.connect":"net.connect", "vault.write":"vault.write",
 "telephony.dial":"telephony", "telephony.sms_send":"telephony",
 "camera.open":"camera", "camera.frame":"camera",
 "vision.match":"biometrics", "vision.enroll":"biometrics",
 "midi.open":"midi", "gfx.save_png":"fs.write",
 "serial.open":"serial", "serial.modbus_tcp":"serial",
 "ai.send":"ai", "ai.edit":"ai", "speech.listen":"speech", "speech.speak":"speech",
}


def analyze(stmts, role, is_app, caps, report, file, mode="aot", interaction=None):
    interaction = interaction or {}
    imports = {}
    for st in stmts:
        if isinstance(st, A.Import): imports[st.name] = st
        if isinstance(st, A.On):
            ev = st.event
            if ev in DESKTOP_LIFECYCLE and (is_app or role != "shell"):
                report.error("E300", f"event '{ev}' requires Linux shell role", file, st.line)
            if is_app and ev in DESKTOP_LIFECYCLE:
                report.error("E320", f"desktop event '{ev}' invalid in application", file, st.line)
            if ev.startswith("gamepad") and not interaction.get("gamepad"):
                report.error("E144", "gamepad event without interaction.gamepad", file, st.line)
            if ev.startswith("gesture") and not interaction.get("touch"):
                report.error("E145", "gesture event without interaction.touch", file, st.line)
            if ev.startswith("midi.") and not interaction.get("midi"):
                report.error("E146", "midi event without interaction.midi", file, st.line)
    _walk(stmts, imports, caps, report, file)
    _scopes(stmts, set(imports) | BUILTINS | HOST_ROOTS, report, file)
    return imports


def _walk(nodes, imports, caps, report, file):
    for n in nodes:
        if isinstance(n, A.Call):
            d = dotted(n.func)
            if d and "." in d:
                root = d.split(".")[0]
                if root not in imports and root not in HOST_ROOTS and root not in BUILTINS:
                    report.warn("W301", f"call to unimported module '{root}'", file, n.line)
            _caps(n, caps, report, file)
        for c in children(n): _walk([c], imports, caps, report, file)


def _caps(call, caps, report, file):
    d = dotted(call.func)
    for prefix, cap in CAP_FOR.items():
        if d.startswith(prefix) and cap not in caps:
            report.error("E310", f"'{d}' requires capability '{cap}'", file, call.line)
            break
    if d.startswith(("system.run","system.spawn")):
        if call.args and isinstance(call.args[0], A.Str):
            allow = (caps.get("system.run") or {}).get("allow", [])
            if allow and not any(fnmatch.fnmatch(call.args[0].value, a) for a in allow):
                report.error("E311", f"executable '{call.args[0].value}' outside allow-list", file, call.line)
        if any(k=="shell" and isinstance(v,A.Bool) and v.value for k,v in call.kwargs.items()):
            if not (caps.get("system.run") or {}).get("allow_shell", False):
                report.error("E312","shell=True without explicit grant",file,call.line)
    if d.startswith("vision.") and (caps.get("biometrics") is not True):
        report.error("E183","vision calls require an explicit biometrics grant",file,call.line)


def _scopes(stmts, known, report, file):
    def scan(body, bound, depth):
        local = set(bound)
        for s in body:
            if isinstance(s, A.Assign):
                for t in s.targets:
                    if isinstance(t, A.Name): local.add(t.id)
            if isinstance(s, A.Nonlocal):
                for n in s.names:
                    if depth == 0 or n not in bound:
                        report.error("E323", f"nonlocal '{n}' has no enclosing binding", file, s.line)
            if isinstance(s, A.Def): scan(s.body, local | set(s.params), depth+1)
        return local
    top = set()
    for s in stmts:
        if isinstance(s, A.Assign):
            for t in s.targets:
                if isinstance(t, A.Name): top.add(t.id)
        if isinstance(s, A.Def): top.add(s.name)
    for s in stmts:
        if isinstance(s, (A.Def, A.On)): scan(s.body, top | set(getattr(s,"params",[])), 1)


def dotted(n):
    if isinstance(n, A.Name): return n.id
    if isinstance(n, (A.Attr, A.SafeAttr)): return dotted(n.obj) + "." + n.name
    return ""


def children(n):
    if isinstance(n, A.If):
        yield n.cond; yield from n.then
        for c,b in n.elifs: yield c; yield from b
        yield from n.orelse
    elif isinstance(n, A.While): yield n.cond; yield from n.body
    elif isinstance(n, A.For): yield n.iter; yield from n.body
    elif isinstance(n, (A.Def, A.On)): yield from n.body
    elif isinstance(n, A.Try):
        yield from n.body
        for _, b in n.handlers: yield from b
        yield from n.final
    elif isinstance(n, A.Visit):
        yield n.source; yield from n.body
        for b in n.handlers.values(): yield from b
    elif isinstance(n, A.Match):
        yield n.subject
        for c in n.cases:
            if c.guard: yield c.guard
            yield from c.body
    elif isinstance(n, A.Assign):
        yield n.value; yield from n.targets
    elif isinstance(n, (A.Return, A.ExprStmt, A.UnaryOp)):
        v = getattr(n,"value",None) or getattr(n,"expr",None) or getattr(n,"operand",None)
        if v is not None: yield v
    elif isinstance(n, A.BinOp): yield n.left; yield n.right
    elif isinstance(n, A.Coalesce): yield n.left; yield n.right
    elif isinstance(n, A.Chain):
        yield n.first
        for _, e in n.ops: yield e
    elif isinstance(n, A.Ternary): yield n.then; yield n.cond; yield n.orelse
    elif isinstance(n, A.Call):
        yield n.func; yield from n.args; yield from n.kwargs.values()
    elif isinstance(n, (A.Attr, A.SafeAttr)): yield n.obj
    elif isinstance(n, A.Index): yield n.obj; yield n.index
    elif isinstance(n, A.ListLit): yield from n.items
    elif isinstance(n, A.RecordLit):
        for k,v in n.pairs: yield k; yield v
    elif isinstance(n, A.FString):
        for p in n.parts:
            if not isinstance(p,str): yield p
    elif isinstance(n, A.Lambda): yield n.body

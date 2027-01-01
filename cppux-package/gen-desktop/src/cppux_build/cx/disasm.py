"""Bytecode disassembler."""
from __future__ import annotations
from .bytecode import OPNAME, WIDTHS


def disassemble(m):
    out = [f"; CXB1 consts={len(m.consts)} names={len(m.names)} funcs={len(m.funcs)}"]
    for i,(t,v) in enumerate(m.consts): out.append(f"; const[{i}] {t} {v!r}")
    for fi,f in enumerate(m.funcs):
        nm = m.names[f.name] if f.name < len(m.names) else f"f{fi}"
        out.append(f"\nfunc {fi} {nm} arity={f.arity} locals={f.locals} upvals={f.upvals} async={bool(f.flags)}")
        p, end = f.off, f.off+f.length
        while p < end:
            op = m.code[p]; name = OPNAME.get(op, f"??{op:02x}"); p += 1
            ops = []; w = WIDTHS.get(name,0)
            if name=="CALL_HOST":
                ops=[int.from_bytes(m.code[p:p+2],"little"),int.from_bytes(m.code[p+2:p+4],"little"),m.code[p+4]]; p+=5
            elif name in ("CALL_METHOD","CLOSURE"):
                ops=[int.from_bytes(m.code[p:p+2],"little"),m.code[p+2]]; p+=3
            elif name in ("MATCH_LIT","MATCH_LEN"):
                ops=[int.from_bytes(m.code[p:p+2],"little"),int.from_bytes(m.code[p+2:p+4],"little",signed=True)]; p+=4
            elif name=="VISIT_REG":
                ops=[int.from_bytes(m.code[p+i*2:p+i*2+2],"little") for i in range(4)]; p+=8
            elif name=="EVENT_REG":
                ops=[int.from_bytes(m.code[p:p+2],"little"),int.from_bytes(m.code[p+2:p+4],"little")]; p+=4
            elif w:
                signed = name.startswith(("JMP","ITER_NEXT","LOOP_BACK","COALESCE","TRY_BEGIN","CATCH"))
                ops=[int.from_bytes(m.code[p:p+w],"little",signed=signed)]; p+=w
            out.append(f"  {p:05d}  {name:<14} {' '.join(map(str,ops))}")
    for n,f in m.events:
        out.append(f"event {m.names[n] if n < len(m.names) else n} -> func {f}")
    return "\n".join(out)

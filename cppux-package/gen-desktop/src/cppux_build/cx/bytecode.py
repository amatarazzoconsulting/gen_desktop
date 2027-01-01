"""Opcode set and .cxb container."""
from __future__ import annotations
import struct
from dataclasses import dataclass, field

MAGIC = b"CXB1"; VERSION = 1

OPS = {
 "NOP":0x00,"CONST":0x01,"NULL":0x02,"TRUE":0x03,"FALSE":0x04,
 "LOAD_LOCAL":0x05,"STORE_LOCAL":0x06,"LOAD_GLOBAL":0x07,"STORE_GLOBAL":0x08,
 "LOAD_UPVAL":0x09,"POP":0x0B,"DUP":0x0C,
 "ADD":0x10,"SUB":0x11,"MUL":0x12,"DIV":0x13,"MOD":0x14,"NEG":0x15,"NOT":0x16,
 "EQ":0x17,"NE":0x18,"LT":0x19,"LE":0x1A,"GT":0x1B,"GE":0x1C,"IN":0x1F,"NOT_IN":0x20,
 "CONCAT":0x21,"INDEX":0x22,"SET_INDEX":0x23,"ATTR":0x24,"SET_ATTR":0x25,
 "LIST":0x26,"RECORD":0x27,"LEN":0x28,"ITER_NEW":0x29,"ITER_NEXT":0x2A,
 "JMP":0x30,"JMP_IF_FALSE":0x31,"JMP_IF_TRUE":0x32,"LOOP_BACK":0x33,
 "CALL":0x40,"CALL_HOST":0x41,"CALL_METHOD":0x42,"RETURN":0x43,"RETURN_VOID":0x44,
 "AWAIT":0x50,"YIELD":0x51,"CLOSURE":0x60,
 "MATCH_LIT":0x70,"MATCH_BIND":0x71,"MATCH_LEN":0x72,
 "VISIT_REG":0x80,"EVENT_REG":0x81,"IMPORT":0x90,
 "POW":0xA0,"IDIV":0xA1,"COALESCE":0xA2,"SAFE_ATTR":0xA3,
 "TRY_BEGIN":0xA4,"TRY_END":0xA5,"CATCH":0xA6,"FINALLY":0xA7,
 "MAKE_CELL":0xA8,"LOAD_CELL":0xA9,"STORE_CELL":0xAA,
 "HALT":0xF0,
}
OPNAME = {v:k for k,v in OPS.items()}
WIDTHS = {"CONST":2,"LOAD_LOCAL":2,"STORE_LOCAL":2,"LOAD_GLOBAL":2,"STORE_GLOBAL":2,
          "LOAD_UPVAL":2,"ATTR":2,"SET_ATTR":2,"SAFE_ATTR":2,"LIST":2,"RECORD":2,
          "ITER_NEXT":2,"JMP":2,"JMP_IF_FALSE":2,"JMP_IF_TRUE":2,"LOOP_BACK":2,
          "COALESCE":2,"CALL":1,"CALL_HOST":5,"CALL_METHOD":3,"CLOSURE":3,
          "MATCH_LIT":4,"MATCH_BIND":2,"MATCH_LEN":4,"VISIT_REG":8,"EVENT_REG":4,
          "IMPORT":2,"TRY_BEGIN":2,"CATCH":2,"MAKE_CELL":2,"LOAD_CELL":2,"STORE_CELL":2}


@dataclass
class Func:
    name: int; arity: int; flags: int; locals: int; upvals: int; off: int = 0; length: int = 0


@dataclass
class Module:
    consts: list = field(default_factory=list)
    names: list = field(default_factory=list)
    imports: list = field(default_factory=list)
    funcs: list = field(default_factory=list)
    events: list = field(default_factory=list)
    visits: list = field(default_factory=list)
    code: bytearray = field(default_factory=bytearray)
    debug: list = field(default_factory=list)

    def name_idx(self, s):
        if s in self.names: return self.names.index(s)
        self.names.append(s); return len(self.names)-1

    def const_idx(self, tag, value):
        key = (tag, value)
        for i,c in enumerate(self.consts):
            if c == key: return i
        self.consts.append(key); return len(self.consts)-1


def write(mod, strip=False):
    out = bytearray(MAGIC) + struct.pack("<HH", VERSION, 0 if strip else 1)
    out += struct.pack("<7I", len(mod.consts), len(mod.names), len(mod.funcs),
                       len(mod.imports), len(mod.events), len(mod.visits), len(mod.code))
    for tag,v in mod.consts:
        if tag=="null": out += struct.pack("<B",0)
        elif tag=="bool": out += struct.pack("<BB",1,int(v))
        elif tag=="num": out += struct.pack("<Bd",2,v)
        else:
            b = v.encode(); out += struct.pack("<BH",3,len(b)) + b
    for n in mod.names:
        b = b"" if strip else n.encode(); out += struct.pack("<H",len(b)) + b
    for ni,si,k,sg in mod.imports: out += struct.pack("<HHBH",ni,si,k,sg)
    for f in mod.funcs: out += struct.pack("<HHBHHII",f.name,f.arity,f.flags,f.locals,f.upvals,f.off,f.length)
    for n,f in mod.events: out += struct.pack("<HH",n,f)
    for v in mod.visits: out += struct.pack("<HHHH",*v)
    out += mod.code
    if not strip:
        out += struct.pack("<I",len(mod.debug))
        for o,l in mod.debug: out += struct.pack("<II",o,l)
    return bytes(out)


def read(buf):
    if buf[:4] != MAGIC: raise ValueError("not a .cxb file")
    ver, flags = struct.unpack_from("<HH", buf, 4)
    if ver != VERSION: raise ValueError(f"bytecode version {ver} unsupported")
    nc,nn,nf,ni,ne,nv,ncode = struct.unpack_from("<7I", buf, 8)
    p = 36; m = Module()
    for _ in range(nc):
        t = buf[p]; p += 1
        if t==0: m.consts.append(("null",None))
        elif t==1: m.consts.append(("bool",bool(buf[p]))); p += 1
        elif t==2: m.consts.append(("num",struct.unpack_from("<d",buf,p)[0])); p += 8
        else:
            ln = struct.unpack_from("<H",buf,p)[0]; p += 2
            m.consts.append(("str",buf[p:p+ln].decode())); p += ln
    for _ in range(nn):
        ln = struct.unpack_from("<H",buf,p)[0]; p += 2
        m.names.append(buf[p:p+ln].decode()); p += ln
    for _ in range(ni): m.imports.append(struct.unpack_from("<HHBH",buf,p)); p += 7
    for _ in range(nf):
        n,a,fl,lo,up,off,ln = struct.unpack_from("<HHBHHII",buf,p); p += 17
        m.funcs.append(Func(n,a,fl,lo,up,off,ln))
    for _ in range(ne): m.events.append(struct.unpack_from("<HH",buf,p)); p += 4
    for _ in range(nv): m.visits.append(struct.unpack_from("<HHHH",buf,p)); p += 8
    m.code = bytearray(buf[p:p+ncode]); p += ncode
    if flags & 1 and p+4 <= len(buf):
        nd = struct.unpack_from("<I",buf,p)[0]; p += 4
        for _ in range(nd): m.debug.append(struct.unpack_from("<II",buf,p)); p += 8
    return m

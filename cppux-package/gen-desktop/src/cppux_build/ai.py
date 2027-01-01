"""CXAI / CXUI-B validation helpers. The AI plane never emits code."""
from __future__ import annotations
import struct

CXAI_MAGIC, CXUB_MAGIC = b"CXAI", b"CXUB"
MAX_NODES, MAX_DEPTH = 4096, 64
KNOWN_OPS = {0x01,0x02,0x03,0x04,0x05,0x06,0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,
             0x18,0x19,0x1A,0x1B,0x1C,0x1D,0x1E,0x20,0x30,0x31,0x32,0x40,0x41,0x42,
             0x50,0x51,0x52,0x60,0x70,0xF0}


def validate_cxub(buf, granted):
    errs = []
    if buf[:4] != CXUB_MAGIC: return ["E705 bad magic"]
    ver, flags, budget, stb, atb, opb = struct.unpack_from("<HHIIII", buf, 4)
    if ver != 1: errs.append("E705 unsupported version")
    if budget > MAX_NODES: errs.append("E701 node budget exceeded")
    p = 24
    nstr = struct.unpack_from("<I", buf, p)[0]; p += 4
    for _ in range(nstr):
        ln = struct.unpack_from("<H", buf, p)[0]; p += 2 + ln
    nast = struct.unpack_from("<I", buf, p)[0]; p += 4 + nast*45
    end = p + opb; nodes = 0
    while p < end:
        op = buf[p]; p += 1
        if op not in KNOWN_OPS: errs.append(f"E705 unknown opcode {op:#x}"); break
        p += 1
        nops = struct.unpack_from("<H", buf, p)[0]; p += 2 + nops*4
        if op == 0x02: nodes += 1
        if op == 0x41: errs.append("E706 action requires a capability check")
    if nodes > budget: errs.append("E701 node budget exceeded")
    return errs


def frame(msg_type, seq, stream, payload, flags=0):
    return CXAI_MAGIC + struct.pack("<HHIIII",1,flags,msg_type,seq,stream,len(payload)) + payload

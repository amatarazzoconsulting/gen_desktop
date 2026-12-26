"""Python-like tokenizer with INDENT/DEDENT. Tabs are errors."""
from __future__ import annotations
from dataclasses import dataclass
from ..errors import CppuxError

KEYWORDS = {"def","on","visit","if","elif","else","while","for","in","match","case",
            "return","pass","break","continue","global","nonlocal","await","from","import",
            "and","or","not","True","False","None","lambda","as","callback",
            "try","except","finally"}
TWO = ("==","!=","<=",">=","+=","-=","*=","/=","%=","->","**","//","??","?.")


@dataclass
class Tok:
    kind: str; value: str; line: int


def tokenize(src: str, file="") -> list[Tok]:
    toks, indents = [], [0]
    lines = src.split("\n")
    for ln, raw in enumerate(lines, 1):
        if "\t" in raw: raise CppuxError("E002","tab character is not allowed",file=file,line=ln)
        s = raw.lstrip(" "); ind = len(raw) - len(s)
        if not s or s.startswith("#"): continue
        if ind > indents[-1]:
            indents.append(ind); toks.append(Tok("INDENT","",ln))
        else:
            while ind < indents[-1]:
                indents.pop(); toks.append(Tok("DEDENT","",ln))
            if ind != indents[-1]: raise CppuxError("E003","inconsistent indentation",file=file,line=ln)
        toks.extend(_scan(s, ln, file)); toks.append(Tok("NEWLINE","",ln))
    while len(indents) > 1:
        indents.pop(); toks.append(Tok("DEDENT","",len(lines)))
    toks.append(Tok("EOF","",len(lines)))
    return toks


def _scan(s, ln, file):
    out, i, n = [], 0, len(s)
    while i < n:
        c = s[i]
        if c == " ": i += 1; continue
        if c == "#": break
        if c in "\"'":
            q = c; fs = i > 0 and s[i-1] == "f"; i += 1; buf = []
            while i < n and s[i] != q:
                if s[i] == "\\" and i+1 < n: buf.append(s[i+1]); i += 2
                else: buf.append(s[i]); i += 1
            if i >= n: raise CppuxError("E004","unterminated string",file=file,line=ln)
            i += 1; out.append(Tok("FSTRING" if fs else "STRING", "".join(buf), ln)); continue
        if c.isdigit() or (c == "." and i+1 < n and s[i+1].isdigit()):
            j = i
            while j < n and (s[j].isdigit() or s[j] == "."): j += 1
            out.append(Tok("NUMBER", s[i:j], ln)); i = j; continue
        if c.isalpha() or c == "_":
            j = i
            while j < n and (s[j].isalnum() or s[j] == "_"): j += 1
            w = s[i:j]
            if w == "f" and j < n and s[j] in "\"'": i = j; continue
            out.append(Tok(w if w in KEYWORDS else "IDENT", w, ln)); i = j; continue
        two = s[i:i+2]
        if two in TWO: out.append(Tok(two, two, ln)); i += 2; continue
        if c in "+-*/%=<>(),.[]{}:|": out.append(Tok(c, c, ln)); i += 1; continue
        raise CppuxError("E005", f"unexpected character {c!r}", file=file, line=ln)
    return out

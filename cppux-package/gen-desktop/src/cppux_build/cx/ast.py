"""AST shared by the AOT emitter and the bytecode compiler."""
from __future__ import annotations
from dataclasses import dataclass, field
from typing import Any


@dataclass
class Node: line: int = 0

@dataclass
class Import(Node):
    source: str=""; name: str=""; options: dict=field(default_factory=dict)
    signatures: list=field(default_factory=list)

@dataclass
class Sig(Node):
    name: str=""; params: list=field(default_factory=list); ret: str="value"
    callback: str|None=None; cb_params: list=field(default_factory=list)

@dataclass
class Def(Node):
    name: str=""; params: list=field(default_factory=list); body: list=field(default_factory=list)

@dataclass
class On(Node):
    event: str=""; params: list=field(default_factory=list); body: list=field(default_factory=list)

@dataclass
class Visit(Node):
    source: Any=None; var: str=""; body: list=field(default_factory=list)
    handlers: dict=field(default_factory=dict)

@dataclass
class If(Node):
    cond: Any=None; then: list=field(default_factory=list)
    elifs: list=field(default_factory=list); orelse: list=field(default_factory=list)

@dataclass
class While(Node): cond: Any=None; body: list=field(default_factory=list)

@dataclass
class For(Node): var: str=""; iter: Any=None; body: list=field(default_factory=list)

@dataclass
class Match(Node): subject: Any=None; cases: list=field(default_factory=list)

@dataclass
class Case(Node): pattern: Any=None; guard: Any=None; body: list=field(default_factory=list)

@dataclass
class Try(Node):
    body: list=field(default_factory=list); handlers: list=field(default_factory=list)
    final: list=field(default_factory=list)

@dataclass
class Assign(Node):
    targets: list=field(default_factory=list); op: str="="; value: Any=None

@dataclass
class Global(Node): names: list=field(default_factory=list)

@dataclass
class Nonlocal(Node): names: list=field(default_factory=list)

@dataclass
class Return(Node): value: Any=None

@dataclass
class Pass(Node): pass

@dataclass
class Break(Node): pass

@dataclass
class Continue(Node): pass

@dataclass
class ExprStmt(Node): expr: Any=None

@dataclass
class Num(Node): value: float=0

@dataclass
class Str(Node): value: str=""

@dataclass
class FString(Node): parts: list=field(default_factory=list)

@dataclass
class Bool(Node): value: bool=False

@dataclass
class NoneLit(Node): pass

@dataclass
class Name(Node): id: str=""

@dataclass
class ListLit(Node): items: list=field(default_factory=list)

@dataclass
class RecordLit(Node): pairs: list=field(default_factory=list)

@dataclass
class Attr(Node): obj: Any=None; name: str=""

@dataclass
class SafeAttr(Node): obj: Any=None; name: str=""

@dataclass
class Index(Node): obj: Any=None; index: Any=None

@dataclass
class Call(Node):
    func: Any=None; args: list=field(default_factory=list)
    kwargs: dict=field(default_factory=dict); await_: bool=False

@dataclass
class Lambda(Node): params: list=field(default_factory=list); body: Any=None

@dataclass
class BinOp(Node): op: str=""; left: Any=None; right: Any=None

@dataclass
class UnaryOp(Node): op: str=""; operand: Any=None

@dataclass
class Ternary(Node): then: Any=None; cond: Any=None; orelse: Any=None

@dataclass
class Chain(Node): first: Any=None; ops: list=field(default_factory=list)

@dataclass
class Coalesce(Node): left: Any=None; right: Any=None

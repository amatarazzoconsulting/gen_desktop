"""Diagnostics and exit codes."""
from __future__ import annotations
from dataclasses import dataclass, field

EXIT_OK, EXIT_VALIDATE, EXIT_CLI = 0, 1, 2
EXIT_COMPILE, EXIT_FONTGEN, EXIT_ASSET, EXIT_ACQUIRE, EXIT_POLICY = 4, 5, 6, 7, 8
EXIT_VM, EXIT_DEPS = 9, 10


@dataclass
class Diag:
    code: str; msg: str; file: str = ""; line: int = 0; severity: str = "error"
    def __str__(self):
        loc = f"{self.file}:{self.line}: " if self.file else ""
        return f"{loc}{self.severity} {self.code}: {self.msg}"


class CppuxError(Exception):
    def __init__(self, code, msg, exit_code=EXIT_VALIDATE, file="", line=0):
        super().__init__(msg)
        self.diag = Diag(code, msg, file, line)
        self.exit_code = exit_code


@dataclass
class Report:
    diags: list[Diag] = field(default_factory=list)
    def error(self, code, msg, file="", line=0): self.diags.append(Diag(code, msg, file, line))
    def warn(self, code, msg, file="", line=0): self.diags.append(Diag(code, msg, file, line, "warning"))
    @property
    def errors(self): return [d for d in self.diags if d.severity == "error"]
    @property
    def warnings(self): return [d for d in self.diags if d.severity == "warning"]
    def ok(self, strict=False): return not self.errors and not (strict and self.warnings)

"""Host bindings shared by AOT and VM, derived from the library catalog."""
from __future__ import annotations
from dataclasses import dataclass
from .libs import CATALOG, all_funcs, is_async

BUILTIN_MODULES = {n: all_funcs(l) for n, l in CATALOG.items()}
ASYNC = {(n, f) for n, l in CATALOG.items() for f in l.asyncs}


@dataclass
class Binding:
    module: str; name: str; is_async: bool; origin: str; symbol: str


def bindings_for(specs):
    out = []
    for s in specs:
        if s.kind == "builtin":
            mod = s.source.split("::",1)[1]
            lib = CATALOG.get(mod)
            if not lib: continue
            for fn in all_funcs(lib):
                out.append(Binding(s.name, fn, is_async(lib, fn), "builtin", fn))
        elif s.kind in ("lib","url"):
            for sig in s.signatures:
                out.append(Binding(s.name, sig.name, bool(sig.callback), "plugin", f"cx_{sig.name}"))
    return out


def registry_cpp(bindings):
    lines = ["// AUTO-GENERATED host registry (AOT + VM)", "#include <cppux/host.hpp>",
             '#include "imports.inc"', "namespace cppux_gen { void register_host() {",
             "  auto& r = cppux::host::registry::instance();"]
    for b in bindings:
        if b.origin == "builtin":
            lines.append(f'  r.bind_builtin("{b.module}", "{b.name}", '
                         f'&cppux::builtin::{b.module}::{b.name}, {str(b.is_async).lower()});')
        else:
            lines.append(f'  r.bind_plugin("{b.module}", "{b.name}", '
                         f'cppux::imports::{b.module}.lib(), "{b.symbol}", {str(b.is_async).lower()});')
    lines += ["}", "} // namespace cppux_gen"]
    return "\n".join(lines) + "\n"

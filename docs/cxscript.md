<!-- docs/cxscript.md -->
# CXScript — Language Reference

CXScript is the small Python-like language of the CPPUX contract. One dynamic value type, indentation structure, and two lowering paths that share one semantic analysis: **AOT** (C++20 with coroutines) and **VM** (CXB1 bytecode executed inside the produced program). This document describes the language exactly as implemented by `cppux_build/cx/` (lexer, parser, semantic, emitter, compiler) plus the event/capability contract enforced around it.

## 1. Lexical rules

- **Spaces only.** A tab anywhere in a source file is `E002`; inconsistent dedent is `E003`.
- Comments start with `#` and run to end of line. Blank lines are ignored.
- Strings: single or double quotes, backslash escapes; unterminated is `E004`. `f"…{expr}…"` is an f-string; interpolations are full expressions.
- Numbers: decimal with optional fraction (one numeric type, IEEE double).
- Keywords: `def on visit if elif else while for in match case return pass break continue global nonlocal await from import and or not True False None lambda as callback try except finally`.
- Two-character operators: `== != <= >= += -= *= /= %= -> ** // ?? ?.`.

## 2. Statements

| Statement | Form |
|---|---|
| Import | `from "source" import name:` + indented option assignments and `def` signatures (§5) |
| Function | `def name(a, b):` suite |
| Event handler | `on event:` or `on event(arg):` suite; dotted names allowed (`on midi.note`) |
| Live visit | `visit expr as item:` suite, with nested `on update:` / `on remove:` handlers |
| Conditional | `if / elif / else` |
| Loops | `while cond:` · `for x in expr:` (`break`/`continue`; misuse is `E321`/`E322` in VM compilation) |
| Match | `match subject:` with `case pattern [if guard]:` (§4) |
| Exceptions | `try:` / `except as e:` / `finally:` — catches host errors |
| Assignment | `a = expr`, tuple unpack `ok, err = expr`, augmented `+= -= *= /= %=`, attribute/index targets |
| Scoping | `global x`, `nonlocal x` (`nonlocal` without an enclosing binding is `E323`) |
| Simple | `return [expr]`, `pass`, expression statements |

Suites are `:` + indented block, or a single simple statement on the same line.

## 3. Expressions

Precedence (low→high): ternary `a if c else b` and `??` coalescing → `or` → `and` → `not` → chained comparisons (`== != < <= > >= in`, `not in`) → `+ -` → `* / % ** //` → unary `- +` → postfix (`.attr`, `?.attr` safe access, calls with positional/keyword args, `index`) → atoms (literals, names, lists `[…]`, records `{k: v, …}`, parenthesized, `lambda x, y: expr`, `await call(...)`).

`await` marks the enclosing function/handler asynchronous. `?.` yields null instead of failing on a missing attribute; `??` evaluates its right side only when the left is null.

## 4. Match patterns

Patterns: literal (`"ok"`, `3`, `True`), binding (`name` binds the subject), wildcard `_`, alternation `p1 | p2`, and list patterns `[a, b, _]` (length-checked, element-wise). Guards: `case n if n > 3:`. AOT lowers matches to guarded `if` chains with bindings; the VM uses `MATCH_LIT/MATCH_BIND/MATCH_LEN`.

## 5. Imports and signatures

```python
from "lib::ui" import ui                       # built-in system library
from "material:rounded" import icons:          # icon set with options
    sizes = [16, 24, 32]
    names = ["check", "wifi", "warning"]
    fill = "#0078D4"
from "https://example.com/brand.cxpkg" import brand:
    sha256 = "…"                               # required for URL libraries
from "lib:cppux-netinfo" import netinfo:        # native plugin contract
    def networks() -> array
    def connect(ssid: str, key: str) -> bool callback done(ok, err)
```

Option values are constants (string/number/bool/list/identifier). A `def` inside an import is a **signature**, not code: parameter type annotations are accepted and checked syntactically; `callback name(params)` marks the method asynchronous and names its completion. Signatures drive the generated consumer bridge, the C-ABI symbol checks (`cx_<name>`), and the shared host registry — the same declaration serves AOT and VM. Schemes and resolution: manual §19; producer side: [plugin_build.md](plugin_build.md).

## 6. Events and capability gates (semantic pass)

**Event gates**

| Event class | Rule |
|---|---|
| `boot shutdown restart login logout lock unlock` | Linux **shell** role only (`E300`); never inside applications (`E320`). |
| `gamepad.*` | requires `interaction.gamepad` (`E144`) |
| `gesture.*` | requires `interaction.touch` (`E145`) |
| `midi.*` | requires `interaction.midi` (`E146`) |
| Application/ambient (`create close resize activate deactivate suspend resume key drop show hide theme.change idle tick net.change device.add device.remove power.low connector.*`) | everywhere (runtime contract) |

**Capability gates** — calls with these prefixes require the grant under `capabilities:` (`E310`):

| Call prefix | Capability |
|---|---|
| `system.run` / `system.spawn` / `system.detach` | `system.run` |
| `fs.write_text write_bytes mkdir remove rename copy` | `fs.write` |
| `net.connect` | `net.connect` |
| `vault.write` | `vault.write` |
| `telephony.dial` / `telephony.sms_send` | `telephony` |
| `camera.open` / `camera.frame` | `camera` |
| `vision.match` / `vision.enroll` (and any `vision.*`) | `biometrics` (explicit `true`, `E183`) |
| `midi.open` | `midi` |
| `gfx.save_png` | `fs.write` |
| `serial.open` / `serial.modbus_tcp` | `serial` |
| `ai.send` / `ai.edit` | `ai` |
| `speech.listen` / `speech.speak` | `speech` |

`system.run("…")` with a literal first argument is checked against `capabilities.system.run.allow` glob patterns (`E311`); `shell=True` requires `allow_shell: true` (`E312`). Calls rooted at an unknown module warn (`W301`). Known roots without import: the host objects `ui menu panel launcher session sources auth greeter alarm state token clock prompt canvas board connector` and builtins `len range keys values items str num int bool abs min max sum sorted enumerate type_of print`.

## 7. Diagnostics quick list (scripts)

`E002` tab · `E003` indentation · `E004` string · `E005` character · `E010/E011` parse · `E144–E146` interaction gates · `E183` vision grant · `E300/E320` event role · `E310–E312` capabilities · `E321/E322` break/continue · `E323` nonlocal · `W301` unimported module. Full catalog: [gen_desktop.md §6](gen_desktop.md).

## 8. AOT lowering (C++20)

Each module becomes `gen/<name>.cpp` in `namespace cppux_gen::<name>`:

- Module-level assignments → `static cx::value` globals; functions → `static value f(value…)`; handlers → `on_<event>` registered by `register_handlers(app)`.
- Any `await` in a body makes it a coroutine: `cx::task<value>` / `cx::task<void>` with `co_await`/`co_return`.
- Attribute calls `obj.m(args)` → `cx::method(obj, "m", args…)` — deliberately identical dispatch to the VM's `CALL_METHOD`, so behavior matches across backends.
- Operators map to `cx::` helpers (`truthy, items, get, len, attr, safe_attr, coalesce, contains, pow, idiv, fmt, chain_step, list, record`); `try/except` catches `cx::host_error`; `visit` registers add/update/remove lambdas via `cx::visit`.
- Imports include `gen/imports/<name>.hpp`; `app.cpp` calls `imports::load_all()`, `register_host()`, each module's `register_handlers`, then `attach_vm` when present, then `app.run()`.

These helpers live in the `cx` scripting namespace, provided by the runtime contract headers (`cppux_app.hpp`, `cx/value.hpp`, `cppux/host.hpp`) supplied by the `libcppux` distribution. The native UI library keeps its own CSS-style `cppux::value`, so the two never collide.

## 9. VM lowering — the CXB1 container

`gen/vm/<module>_bc.cpp` embeds the module as `const uint8_t k_bc_<module>[]` + length. Container layout (little-endian):

```
"CXB1" | u16 version=1 | u16 flags(bit0: debug present)
u32 ×7: consts, names, funcs, imports, events, visits, code_size
consts: tag(0 null,1 bool,2 num f64,3 str u16-len bytes)
names:  u16-len bytes (empty when stripped)
imports: u16 name_idx, u16 source_idx, u8 kind, u16 sig   (kind: builtin=0 lib/url=1 material=2 image=3 wav=4 application=5)
funcs:  u16 name, u16 arity, u8 flags(async), u16 locals, u16 upvals, u32 off, u32 len
events: u16 name, u16 func     visits: u16 src, u16 add, u16 upd, u16 rem
code bytes
debug (if flag): u32 count, then (u32 offset, u32 line)…
```

**Opcode set** (`cx/bytecode.py`): `NOP 00 CONST 01 NULL 02 TRUE 03 FALSE 04 LOAD_LOCAL 05 STORE_LOCAL 06 LOAD_GLOBAL 07 STORE_GLOBAL 08 LOAD_UPVAL 09 POP 0B DUP 0C · ADD 10 SUB 11 MUL 12 DIV 13 MOD 14 NEG 15 NOT 16 EQ 17 NE 18 LT 19 LE 1A GT 1B GE 1C IN 1F NOT_IN 20 CONCAT 21 INDEX 22 SET_INDEX 23 ATTR 24 SET_ATTR 25 LIST 26 RECORD 27 LEN 28 ITER_NEW 29 ITER_NEXT 2A · JMP 30 JMP_IF_FALSE 31 JMP_IF_TRUE 32 LOOP_BACK 33 · CALL 40 CALL_HOST 41 CALL_METHOD 42 RETURN 43 RETURN_VOID 44 · AWAIT 50 YIELD 51 CLOSURE 60 · MATCH_LIT 70 MATCH_BIND 71 MATCH_LEN 72 · VISIT_REG 80 EVENT_REG 81 IMPORT 90 · POW A0 IDIV A1 COALESCE A2 SAFE_ATTR A3 TRY_BEGIN A4 TRY_END A5 CATCH A6 FINALLY A7 MAKE_CELL A8 LOAD_CELL A9 STORE_CELL AA · HALT F0` (hex). Jumps are relative signed 16-bit; `CALL_HOST` carries module/name indices + argc; closures capture via cells (`nonlocal`).

Execution budgets and sandboxing are set by the `vm:` block / CLI (manual §6.3, §18). `gen-desktop bytecode file.ps -o file.cxb` and `gen-desktop dis file.cxb` compile and inspect modules standalone.

## 10. Worked example

```python
from "lib::ui" import ui
from "lib:cppux-netinfo" import netinfo:
    def networks() -> array
    def connect(ssid: str, key: str) -> bool callback done(ok, err)

def signal(p):
    return "full" if p > 66 else ("medium" if p > 33 else "low")

visit netinfo.networks() as net:
    ui.menu.item(net.ssid, badge=signal(net.quality))
    on update: ui.menu.refresh(net.ssid)
    on remove: ui.menu.remove(net.ssid)

on create:
    try:
        ok, err = await netinfo.connect("Cafe", key)
        ui.toast("Connected" if ok else err)
    except as e:
        ui.toast(f"Network error: {e}")
    finally:
        ui.set("#busy", value=False)
```

AOT: `signal` is a plain function, `on_create` a coroutine, the visit three lambdas. VM: the same shapes become functions with `flags.async`, `VISIT_REG`, `EVENT_REG`, and `AWAIT` on the `CALL_HOST` result — one contract, two engines.

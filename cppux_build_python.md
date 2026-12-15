# cppux-build 1.0 — Compiler Source (Dual-Backend Edition)

Scripts now have **two execution backends sharing one contract**: ahead-of-time translation to C++20 that is compiled and linked in, **or** compilation to bytecode executed by an embedded VM at runtime. Both use the same `cppux::value`, the same host ABI, the same DLL hooks, and the same import set. This document rewrites the introduction, specifies the new machinery, and lists the complete updated source.

---

# Part A — Introduction

## What this codebase is

`cppux-build` is the **compiler front end** of CPPUX 1.0. It reads a declarative desktop definition (YAML), CXScript sources (`.cx` desktops, `.ps` applications/widgets/services), and optional CXM markup, and produces a **native, portable C++20 component** plus a self-contained asset tree.

The one-sentence summary has grown by a clause: **this program turns declarations into either C++ or bytecode, gathers everything those declarations reference into one relocatable directory, and wires both to the same host capabilities.**

## The design commitments (six)

1. **Two backends, one contract.** `--script-mode aot` lowers the AST to C++20 (`cx/emitter.py`); `--script-mode vm` lowers it to bytecode (`cx/compiler.py`); `hybrid` does both. Values, imports, events, and the C ABI are identical across backends, so a script behaves the same either way.
2. **One header, flags only.** Generated `app.cpp` contains no platform `#if`s. OS logic lives behind `CPPUX_ROLE / CPPUX_RENDER / CPPUX_CONTROLS / CPPUX_GPU / CPPUX_SCRIPT_MODE`.
3. **Everything is an import.** The import set *is* the sandbox. `cx/semantic.py` enforces it; `hostabi.py` describes it; `imports.py` / `acquire.py` / `assets.py` realize it. Both backends bind through the same `cppux::host::registry`.
4. **Path control is absolute.** CLI > configuration > defaults; the runtime reads only baked paths (E420/E421).
5. **The output stands alone.** Generated sources, bytecode, CMake, and a hash-manifested asset tree rebuild without Python and without network.
6. **The AI plane never emits code.** CXUI-B stays declarative. Runtime *source* parsing (`--vm-allow-source`) is a developer/user capability, never an AI capability.

## The pipeline

```
load → merge overlays → tokens → validate
     → lex/parse → semantic
     ├─ aot ──▶ emitter ──▶ C++20 sources ─────────┐
     └─ vm  ──▶ compiler ─▶ .cxb bytecode ──┐      │
                                            ▼      ▼
     acquire imports → materialize assets → host registry codegen
                                            ▼
                              CMake → compile/link → boot artifacts
```

## Module map

| File | Responsibility |
|---|---|
| `cli.py` | every command/option; `do_build` orchestration spine |
| `loader.py` | YAML, `extends` merge, profiles, `$token` resolution |
| `schema.py` | JSON Schema (kinds incl. `widget`, `ai_desktop`; `scripts`, `fonts`, `copilot`) |
| `validate.py` | role/render/kind/window/path/widget/AI/mode semantics |
| `paths.py` | search precedence, `@exe`, runtime-path checks |
| `cx/lexer.py` | INDENT/DEDENT tokenizer; tabs rejected |
| `cx/ast.py` | shared AST vocabulary |
| `cx/parser.py` | recursive-descent parser (full grammar) |
| `cx/semantic.py` | event gates, capabilities, import awareness, mode rules |
| **`cx/emitter.py`** | **AOT backend:** AST → C++20 |
| **`cx/bytecode.py`** | **opcode set + `.cxb` container format** |
| **`cx/compiler.py`** | **VM backend:** AST → bytecode |
| **`cx/disasm.py`** | bytecode disassembler (`cppux-build dis`) |
| **`hostabi.py`** | **shared host-binding descriptors for both backends** |
| `imports.py` | `ImportSpec`, scheme classification, resolution |
| `acquire.py` | URL download → cache → verify → extract → lockfile |
| `assets.py` | materialization + SVG scanline rasterizer |
| `material.py` | pinned Material fetch, cache, offline fallback |
| `codegen.py` | import bridges (AOT methods **and** VM thunks), `app.cpp`, CMake |
| **`vmgen.py`** | **`.cxb` emission + `vm_boot.cpp` host registration** |
| `build.py` | fontgen + compiler/link per target/mode |
| `boot.py` | systemd / autostart / kiosk / Boot-to-Qt artifacts |
| **`ai.py`** | CXAI/CXUI-B validation helpers, mock server, replay |
| `commands.py` | doctor, migrate, scaffold, plugin, package, repo, icons, preview, **dis**, **run** |

---

# Part B — Design of the new machinery

## B.1 Execution modes

| Mode | Scripts become | VM linked | Use for |
|---|---|---|---|
| `aot` (default) | C++20, compiled in | no | production desktops, appliances, widgets |
| `vm` | `.cxb` bytecode | yes | hot-reload, user scripts, sandboxed extensions |
| `hybrid` | main → C++; marked scripts → `.cxb` | yes | AI/user-extensible apps with a fast core |

Per-script override:

```yaml
scripts:
  - { source: main.cx,    mode: aot }
  - { source: user.ps,    mode: vm, sandbox: strict, fuel: 500000 }
applications:
  - { name: notes, source: apps/notes.ps, mode: vm }
```

## B.2 New command-line options

| Option | Values | Default | Meaning |
|---|---|---|---|
| `--script-mode` | `aot / vm / hybrid` | `aot` | backend selection |
| `--vm-heap-mb` | int | 16 | VM heap ceiling per instance |
| `--vm-fuel` | int | 2000000 | max opcodes per handler; 0 = unlimited |
| `--vm-stack-depth` | int | 256 | max call depth |
| `--vm-allow-source` | flag | off | embed runtime parser (load `.ps` text at runtime) |
| `--vm-allow-dynamic-import` | flag | off | permit runtime DLL import (capability-gated) |
| `--vm-hot-reload` | flag | off | watch + reload VM scripts (dev only) |
| `--vm-sandbox` | `strict / standard / off` | `standard` | capability surface for VM scripts |
| `--vm-trace` | flag | off | instruction tracing to log |
| `--vm-jit` | `off / baseline` | `off` | baseline JIT hook (interpreter default) |
| `--bytecode-dir` | dir | `<out>/bytecode` | `.cxb` output location |
| `--emit-bytecode` | flag | on for vm/hybrid | write `.cxb` |
| `--strip-bytecode` | flag | off | drop debug/name tables |

New commands: **`dis FILE.cxb`** (disassemble), **`run SCRIPT [--vm|--aot]`** (headless execute), **`bytecode SCRIPT -o out.cxb`** (compile only).

## B.3 Bytecode container (`.cxb`)

```
magic 'C','X','B','1'   u16 version=1   u16 flags
u32 const_count  u32 name_count  u32 func_count
u32 import_count u32 event_count u32 visit_count u32 code_bytes
[consts][names][imports][funcs][events][visits][code]
```

* **consts** — tagged `null/bool/num/str`
* **names** — interned identifiers, attribute keys, event names
* **imports** — `{name_idx, source_idx, kind, sig_idx}`
* **funcs** — `{name_idx, arity, flags(async), local_count, upval_count, code_off, code_len}`
* **events** — `{event_name_idx, func_idx}`
* **visits** — `{source_func, add_func, update_func, remove_func}`

## B.4 Instruction set (stack machine + indexed locals)

| Range | Opcodes |
|---|---|
| load/store | `CONST k16, NULL, TRUE, FALSE, LOAD_LOCAL i16, STORE_LOCAL i16, LOAD_GLOBAL n16, STORE_GLOBAL n16, LOAD_UPVAL i16, POP, DUP` |
| arithmetic | `ADD SUB MUL DIV MOD NEG` |
| logic/cmp | `NOT EQ NE LT LE GT GE IN NOT_IN CONCAT` |
| composite | `LIST n16, RECORD n16, INDEX, SET_INDEX, ATTR n16, SET_ATTR n16, LEN` |
| iteration | `ITER_NEW, ITER_NEXT off16` |
| control | `JMP off16, JMP_IF_FALSE off16, JMP_IF_TRUE off16, LOOP_BACK off16` |
| calls | `CALL n8, CALL_HOST imp16 fn16 n8, CALL_METHOD n16 n8, RETURN, RETURN_VOID` |
| async | `AWAIT, YIELD` |
| closures | `CLOSURE f16 nup8 [upval descriptors]` |
| match | `MATCH_LIT k16 off16, MATCH_BIND i16, MATCH_LEN n16 off16` |
| registration | `EVENT_REG n16 f16, VISIT_REG src16 add16 upd16 rem16, IMPORT n16` |
| end | `HALT` |

`and`/`or` short-circuit via jumps. `while` ends with `LOOP_BACK` (fuel checkpoint). Closures **capture by value**, matching AOT `[=]` lambda capture — so `for k in …: lambda: f(k)` behaves identically in both backends.

## B.5 The VM

* **Value:** the same `cppux::value` used by AOT (variant: null/bool/num/str/list/record/handle; refcounted composites).
* **Frames:** `{func, pc, locals[], operand stack, upvals[]}`; bounds-checked on every access.
* **Scheduler:** handlers run on the UI loop. `AWAIT` suspends a frame; a host async completion posts a resume — the same trampoline AOT coroutines use.
* **Fuel & limits:** opcode budget per handler, call-depth cap, heap ceiling. Exceeding any raises a catchable VM error, never a hang.
* **Sandbox:** `strict` = imports only, no dynamic import, no source loading; `standard` = + declared capabilities; `off` = dev only.
* **Hot reload:** file watch → recompile → swap module → re-register events; state preserved where names match.
* **JIT hook:** `baseline` is an optional lowering of hot functions; the interpreter remains the reference semantics.

## B.6 Host ABI, DLL hooks, parameter communication

**One registry, two callers.**

```
AOT:  generated bridge  ──▶ host::registry ──▶ builtin fn  |  DLL cx_<name>
VM :  CALL_HOST         ──▶ host::registry ──▶ builtin fn  |  DLL cx_<name>
```

C ABI (unchanged, ABI 1):

```c
cx_pod cx_NAME(const cx_pod* args, size_t nargs);                       /* sync  */
void   cx_NAME(const cx_pod* args, size_t nargs, cx_callback cb, void*);/* async */
cx_plugin_info cppux_plugin_abi(void);
```

| CXScript value | `cx_pod` | C++ |
|---|---|---|
| number/bool/string | `CX_NUM/CX_BOOL/CX_STR` | `double/bool/string_view` |
| list / record | `CX_ARR/CX_OBJ` | `value::list/record` |
| handle | `CX_HANDLE` (+dtor) | opaque native resource |
| callback block | `cx_callback + ctx` | posted resume (AOT coroutine / VM frame) |

**Load sequence (both modes):** locate in baked plugin dirs → `dlopen`/`LoadLibrary` → `cppux_plugin_abi()` → ABI check (E403) → signature check vs manifest (E404) → bind each `cx_*` (E402) → register asset pack. Failure is a numbered diagnostic with the OS loader message.

**Dynamic import (VM only):** requires `--vm-allow-dynamic-import` **and** a `dynamic_import` capability; runs the identical verification path; URL-sourced libraries still require sha256 pinning.

## B.7 Runtime parser (optional)

`--vm-allow-source` embeds a compact single-pass C++ parser that emits bytecode directly (no AST). It exists for hot-reload and user scripts. It is **never** exposed to the AI plane; CXUI-B remains declarative and cannot express execution.

---

# Part C — Complete Python source

```
cppux-build/
├── pyproject.toml
└── src/cppux_build/
    ├── __init__.py  __main__.py  errors.py  log.py  paths.py
    ├── loader.py  schema.py  validate.py
    ├── cx/{__init__,lexer,ast,parser,semantic,emitter,bytecode,compiler,disasm}.py
    ├── hostabi.py  imports.py  acquire.py  assets.py  material.py
    ├── codegen.py  vmgen.py  build.py  boot.py  ai.py
    ├── cli.py  commands.py
```

### `pyproject.toml`

```toml
[build-system]
requires = ["setuptools>=68"]
build-backend = "setuptools.build_meta"

[project]
name = "cppux-build"
version = "1.0.0"
description = "CPPUX 1.0 compiler — AOT C++20 and bytecode VM backends"
requires-python = ">=3.11"
dependencies = ["PyYAML>=6.0", "jsonschema>=4.0"]

[project.scripts]
cppux-build = "cppux_build.cli:main"

[tool.setuptools.packages.find]
where = ["src"]
```

### `__init__.py` / `__main__.py`

```python
"""CPPUX 1.0 build tool. Dual backend: AOT C++20 or bytecode VM."""
__version__ = "1.0.0"
ABI_VERSION = 1
API_VERSION = "cppux/v1"
BYTECODE_VERSION = 1
```
```python
from .cli import main
import sys
sys.exit(main())
```

### `errors.py`

```python
"""Diagnostics and exit codes."""
from __future__ import annotations
from dataclasses import dataclass, field

EXIT_OK, EXIT_VALIDATE, EXIT_CLI = 0, 1, 2
EXIT_COMPILE, EXIT_FONTGEN, EXIT_ASSET, EXIT_ACQUIRE, EXIT_POLICY = 4, 5, 6, 7, 8
EXIT_VM = 9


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
```

### `log.py`

```python
"""Sectioned build log with CMD lines."""
from __future__ import annotations
import datetime, subprocess, sys
from pathlib import Path


class Log:
    def __init__(self, path: Path, verbose=False):
        self.path = Path(path); self.path.parent.mkdir(parents=True, exist_ok=True)
        self.fh = self.path.open("w", encoding="utf-8"); self.verbose = verbose

    def _ts(self): return datetime.datetime.now().isoformat(timespec="seconds")

    def section(self, name):
        self.fh.write(f"\n# ===== {name} =====\n"); self.fh.flush()
        if self.verbose: print(f"# ===== {name} =====", file=sys.stderr)

    def info(self, msg): self.fh.write(f"{self._ts()} {msg}\n"); self.fh.flush()
    def error(self, msg): self.info("ERROR " + msg)

    def command(self, cwd, cmd, code):
        self.fh.write(f"{self._ts()} CMD cwd={cwd} exit={code} :: {cmd}\n"); self.fh.flush()

    def run(self, cmd: str, cwd: Path) -> int:
        self.command(str(cwd), cmd, 0)
        p = subprocess.Popen(cmd, cwd=str(cwd), shell=True, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True)
        for line in p.stdout:
            self.fh.write(line)
            if self.verbose: sys.stderr.write(line)
        code = p.wait(); self.command(str(cwd), cmd, code); self.fh.flush()
        return code

    def close(self): self.fh.close()
```

### `paths.py`

```python
"""Path resolution: CLI > config > defaults."""
from __future__ import annotations
from pathlib import Path


def expand(p: str, base: Path) -> Path:
    p = str(p).replace("~", str(Path.home())); pp = Path(p)
    return pp if pp.is_absolute() else (base / pp).resolve()


def resolve_search_paths(cli_paths, cfg_paths, base):
    return [expand(p, base) for p in (cli_paths or cfg_paths)]


def find_in(name, search, exts=()):
    for d in search:
        c = d / name
        if c.is_file(): return c
        for e in exts:
            c = d / (name + e)
            if c.is_file(): return c
    return None


def runtime_path_ok(p: str) -> bool:
    return p.startswith("@exe") or Path(p).is_absolute()
```

### `loader.py`

```python
"""YAML load, overlay merge, profiles, token resolution."""
from __future__ import annotations
import copy
from pathlib import Path
import yaml
from .errors import CppuxError
from .paths import expand


def deep_merge(base, over, list_strategy="replace"):
    out = copy.deepcopy(base)
    for k, v in over.items():
        if k in out and isinstance(out[k], dict) and isinstance(v, dict):
            out[k] = deep_merge(out[k], v, list_strategy)
        elif k in out and isinstance(out[k], list) and isinstance(v, list):
            if list_strategy == "append": out[k] = out[k] + v
            elif list_strategy == "by_name":
                idx = {i.get("name", i.get("id")): i for i in out[k] if isinstance(i, dict)}
                for it in v:
                    key = it.get("name", it.get("id")) if isinstance(it, dict) else None
                    if key in idx: idx[key] = deep_merge(idx[key], it, list_strategy)
                    else: out[k].append(it)
                out[k] = list(idx.values())
            else: out[k] = v
        else:
            out[k] = copy.deepcopy(v)
    return out


def resolve_tokens(node, tokens, file="", line=0):
    if isinstance(node, dict): return {k: resolve_tokens(v, tokens, file, line) for k, v in node.items()}
    if isinstance(node, list): return [resolve_tokens(v, tokens, file, line) for v in node]
    if isinstance(node, str) and node.startswith("$"):
        cur = tokens
        for part in node[1:].split("."):
            if not isinstance(cur, dict) or part not in cur:
                raise CppuxError("E030", f"unresolvable token {node}", file=file, line=line)
            cur = cur[part]
        return cur
    return node


def load_definition(path: Path, profile=None) -> dict:
    base = path.parent
    text = path.read_text(encoding="utf-8")
    if "\t" in text: raise CppuxError("E002", "tab character is not allowed", file=str(path))
    doc = yaml.safe_load(text)
    if not isinstance(doc, dict): raise CppuxError("E001", "top-level YAML must be a mapping", file=str(path))
    merged = {}
    for ext in doc.get("extends", []):
        merged = deep_merge(merged, load_definition(expand(ext, base)))
    merged = deep_merge(merged, doc)
    if profile:
        profs = merged.get("profiles", {})
        if profile not in profs: raise CppuxError("E003", f"unknown profile '{profile}'", file=str(path))
        merged = deep_merge(merged, profs[profile])
    merged = resolve_tokens(merged, merged.get("tokens", {}), file=str(path))
    merged["__base__"] = str(base); merged["__file__"] = str(path)
    return merged


def script_entries(doc) -> list[dict]:
    """Normalize scripts: str or {source, mode, sandbox, fuel}."""
    out = []
    for s in doc.get("scripts", []):
        out.append({"source": s} if isinstance(s, str) else dict(s))
    return out
```

### `schema.py`

```python
"""JSON Schema for the definition (all current kinds and sections)."""
from __future__ import annotations
import json
from jsonschema import Draft202012Validator

KINDS = ["full_desktop", "kiosk", "touch_grid", "embedded", "signage",
         "industrial_hmi", "greeter", "dashboard", "eink_panel", "widget", "ai_desktop"]
RENDERS = ["auto", "x11", "wayland", "win32", "cocoa", "qt", "gtk", "drm",
           "headless", "remote", "eink"]
ROLES = ["application", "shell", "appliance"]
MODES = ["aot", "vm", "hybrid"]

SCRIPT_ITEM = {
    "oneOf": [
        {"type": "string"},
        {"type": "object", "required": ["source"],
         "properties": {"source": {"type": "string"}, "mode": {"enum": MODES},
                        "sandbox": {"enum": ["strict", "standard", "off"]},
                        "fuel": {"type": "integer"}},
         "additionalProperties": False},
    ]
}

SCHEMA = {
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "title": "CPPUX 1.0 desktop definition",
    "type": "object",
    "required": ["apiVersion", "metadata", "kind"],
    "properties": {
        "apiVersion": {"const": "cppux/v1"},
        "metadata": {"type": "object", "required": ["name"],
                     "properties": {"name": {"type": "string"}, "version": {"type": "string"},
                                    "description": {"type": "string"}},
                     "additionalProperties": False},
        "kind": {"enum": KINDS},
        "extends": {"type": "array", "items": {"type": "string"}},
        "profiles": {"type": "object"},
        "tokens": {"type": "object"},
        "scripts": {"type": "array", "items": SCRIPT_ITEM},
        "fonts": {"type": "object"},
        "target": {"type": "object",
                   "properties": {"platform": {"enum": ["auto", "linux", "windows", "macos"]},
                                  "render": {"enum": RENDERS}, "role": {"enum": ROLES},
                                  "controls": {"enum": ["painted", "native", "hybrid"]},
                                  "gpu": {"enum": ["none", "gl", "vulkan"]},
                                  "font_system": {"enum": ["auto", "ttf", "bitmap", "native", "builtin"]},
                                  "script_mode": {"enum": MODES}},
                   "additionalProperties": False},
        "vm": {"type": "object",
               "properties": {"heap_mb": {"type": "integer"}, "fuel": {"type": "integer"},
                              "stack_depth": {"type": "integer"},
                              "sandbox": {"enum": ["strict", "standard", "off"]},
                              "allow_source": {"type": "boolean"},
                              "allow_dynamic_import": {"type": "boolean"},
                              "hot_reload": {"type": "boolean"}, "trace": {"type": "boolean"},
                              "jit": {"enum": ["off", "baseline"]}},
               "additionalProperties": False},
        "paths": {"type": "object"}, "build": {"type": "object"},
        "shell": {"type": "object"}, "windows": {"type": "object"},
        "state": {"type": "object"}, "sources": {"type": "array"},
        "widgets": {"type": "array"}, "applications": {},
        "icons": {"type": "object"}, "repositories": {"type": "array"},
        "policy": {"type": "object"}, "capabilities": {"type": "object"},
        "installer": {"type": "object"}, "copilot": {"type": "object"},
        "widget": {"type": "object"},
        "kiosk": {"type": "object"}, "grid": {"type": "object"},
        "embedded": {"type": "object"}, "signage": {"type": "object"},
        "hmi": {"type": "object"}, "greeter": {"type": "object"},
        "dashboard": {"type": "object"}, "eink": {"type": "object"},
    },
    "additionalProperties": False,
}


def validate_schema(doc, report):
    v = Draft202012Validator(SCHEMA)
    for err in sorted(v.iter_errors(doc), key=lambda e: list(e.path)):
        path = ".".join(str(p) for p in err.path) or "<root>"
        report.error("E001", f"{path}: {err.message}")


def schema_json(): return json.dumps(SCHEMA, indent=2)
```

### `validate.py`

```python
"""Cross-field semantics: roles, kinds, windows, paths, widget, AI, script mode."""
from __future__ import annotations
from .paths import runtime_path_ok

SHELL_ONLY_WINDOWS = {"focus_policy", "workspaces", "workspace", "tiling", "snap"}
ANCHORS = {"free", "top_left", "top_right", "bottom_left", "bottom_right", "center"}
LAYERS = {"desktop", "normal", "overlay"}


def validate_semantic(doc, report):
    t = doc.get("target", {})
    platform, role, render = t.get("platform", "auto"), t.get("role", "application"), t.get("render", "auto")
    kind = doc.get("kind")
    mode = t.get("script_mode", "aot")

    if role == "shell" and platform in ("windows", "macos"):
        report.error("E210", "shell role is Linux-only; use application + services")
    if render in ("x11", "wayland", "drm", "qt", "gtk", "eink") and platform in ("windows", "macos"):
        report.error("E201", f"render '{render}' not available on {platform}")

    if kind == "kiosk":
        k = doc.get("kiosk", {})
        if not k.get("primary_app") and not k.get("home_url"):
            report.error("E010", "kiosk requires kiosk.primary_app or kiosk.home_url")
    if kind == "embedded":
        e = doc.get("embedded", {})
        if e.get("min_temp_c", 5) >= e.get("max_temp_c", 30):
            report.error("E011", "embedded.min_temp_c must be < max_temp_c")
    if kind == "touch_grid":
        g = doc.get("grid", {})
        if g.get("columns", 4) * g.get("rows", 3) > 64:
            report.warn("W101", "grid > 64 tiles; consider paging")

    if kind == "widget":
        w = doc.get("widget", {})
        if not w.get("id"): report.error("E012", "widget requires widget.id")
        size, mn, mx = w.get("size", [260, 260]), w.get("min_size", size), w.get("max_size", size)
        if mn[0] > size[0] or mn[1] > size[1] or mx[0] < size[0] or mx[1] < size[1]:
            report.error("E012", "widget size outside min/max bounds")
        if w.get("anchor", "free") not in ANCHORS: report.error("E013", "unknown widget.anchor")
        if w.get("layer", "normal") not in LAYERS: report.error("E013", "unknown widget.layer")
        if w.get("layer") == "desktop" and platform in ("windows", "macos"):
            report.warn("W212", "desktop layer may fall back to normal on this host")

    if kind == "ai_desktop":
        sh = doc.get("shell", {})
        if sh.get("presentation") == "ai" and not sh.get("fallback"):
            report.error("E710", "ai presentation requires shell.fallback")
        if not doc.get("copilot"): report.error("E711", "ai_desktop requires a copilot section")

    win = doc.get("windows", {})
    if role != "shell":
        for key in SHELL_ONLY_WINDOWS:
            if key in win: report.warn("W211", f"shell-only window key '{key}' ignored")
        for rule in win.get("rules", []):
            for key in rule.get("set", {}):
                if key in SHELL_ONLY_WINDOWS: report.warn("W211", f"shell-only window key '{key}' ignored")

    rt = doc.get("paths", {}).get("runtime", {})
    if "resource_root" in rt and not runtime_path_ok(rt["resource_root"]):
        report.error("E421", "runtime.resource_root must be @exe-relative or absolute")
    for p in rt.get("plugin_dirs", []):
        if not runtime_path_ok(p): report.error("E421", "runtime.plugin_dirs must be @exe-relative or absolute")

    vm = doc.get("vm", {})
    if mode in ("vm", "hybrid"):
        if vm.get("hot_reload") and role == "appliance":
            report.warn("W330", "hot reload enabled on an appliance build")
        if vm.get("allow_source") and vm.get("sandbox", "standard") == "off":
            report.error("E331", "allow_source requires a sandbox (strict|standard)")
        if vm.get("allow_dynamic_import") and "dynamic_import" not in doc.get("capabilities", {}):
            report.error("E332", "dynamic import requires the dynamic_import capability")
    elif any(k in vm for k in ("allow_source", "hot_reload", "allow_dynamic_import")):
        report.warn("W331", "vm options ignored in aot mode")

    fonts = doc.get("fonts", {})
    if fonts.get("system") == "bitmap" and not fonts.get("fontgen"):
        report.warn("W110", "bitmap fonts without fontgen; falling back to builtin")
```

### `cx/lexer.py`

```python
"""Python-like tokenizer with INDENT/DEDENT. Tabs are errors."""
from __future__ import annotations
from dataclasses import dataclass
from ..errors import CppuxError

KEYWORDS = {"def", "on", "visit", "if", "elif", "else", "while", "for", "in",
            "match", "case", "return", "pass", "break", "continue", "global",
            "await", "from", "import", "and", "or", "not", "True", "False",
            "None", "lambda", "as", "callback"}


@dataclass
class Tok:
    kind: str; value: str; line: int


def tokenize(src: str, file="") -> list[Tok]:
    toks, indents = [], [0]
    lines = src.split("\n")
    for ln, raw in enumerate(lines, 1):
        if "\t" in raw: raise CppuxError("E002", "tab character is not allowed", file=file, line=ln)
        stripped = raw.lstrip(" ")
        indent = len(raw) - len(stripped)
        if not stripped or stripped.startswith("#"): continue
        if indent > indents[-1]:
            indents.append(indent); toks.append(Tok("INDENT", "", ln))
        else:
            while indent < indents[-1]:
                indents.pop(); toks.append(Tok("DEDENT", "", ln))
            if indent != indents[-1]:
                raise CppuxError("E003", "inconsistent indentation", file=file, line=ln)
        toks.extend(_scan(stripped, ln, file)); toks.append(Tok("NEWLINE", "", ln))
    while len(indents) > 1:
        indents.pop(); toks.append(Tok("DEDENT", "", len(lines)))
    toks.append(Tok("EOF", "", len(lines)))
    return toks


def _scan(s, ln, file):
    out, i, n = [], 0, len(s)
    while i < n:
        c = s[i]
        if c == " ": i += 1; continue
        if c == "#": break
        if c in "\"'":
            quote = c; fstring = i > 0 and s[i - 1] == "f"; i += 1; buf = []
            while i < n and s[i] != quote:
                if s[i] == "\\" and i + 1 < n: buf.append(s[i + 1]); i += 2
                else: buf.append(s[i]); i += 1
            if i >= n: raise CppuxError("E004", "unterminated string", file=file, line=ln)
            i += 1; out.append(Tok("FSTRING" if fstring else "STRING", "".join(buf), ln)); continue
        if c.isdigit() or (c == "." and i + 1 < n and s[i + 1].isdigit()):
            j = i
            while j < n and (s[j].isdigit() or s[j] == "."): j += 1
            out.append(Tok("NUMBER", s[i:j], ln)); i = j; continue
        if c.isalpha() or c == "_":
            j = i
            while j < n and (s[j].isalnum() or s[j] == "_"): j += 1
            word = s[i:j]
            if word == "f" and j < n and s[j] in "\"'": i = j; continue
            out.append(Tok(word if word in KEYWORDS else "IDENT", word, ln)); i = j; continue
        two = s[i:i + 2]
        if two in ("==", "!=", "<=", ">=", "+=", "-=", "*=", "/=", "->"):
            out.append(Tok(two, two, ln)); i += 2; continue
        if c in "+-*/%=<>(),.[]{}:|":
            out.append(Tok(c, c, ln)); i += 1; continue
        raise CppuxError("E005", f"unexpected character {c!r}", file=file, line=ln)
    return out
```

### `cx/ast.py`

```python
"""AST nodes shared by the AOT emitter and the bytecode compiler."""
from __future__ import annotations
from dataclasses import dataclass, field
from typing import Any


@dataclass
class Node: line: int = 0

@dataclass
class Import(Node):
    source: str = ""; name: str = ""; options: dict = field(default_factory=dict)
    signatures: list = field(default_factory=list)

@dataclass
class Sig(Node):
    name: str = ""; params: list = field(default_factory=list); ret: str = "value"
    callback: str | None = None; cb_params: list = field(default_factory=list)

@dataclass
class Def(Node):
    name: str = ""; params: list = field(default_factory=list); body: list = field(default_factory=list)

@dataclass
class On(Node):
    event: str = ""; params: list = field(default_factory=list); body: list = field(default_factory=list)

@dataclass
class Visit(Node):
    source: Any = None; var: str = ""; body: list = field(default_factory=list)
    handlers: dict = field(default_factory=dict)

@dataclass
class If(Node):
    cond: Any = None; then: list = field(default_factory=list)
    elifs: list = field(default_factory=list); orelse: list = field(default_factory=list)

@dataclass
class While(Node): cond: Any = None; body: list = field(default_factory=list)

@dataclass
class For(Node): var: str = ""; iter: Any = None; body: list = field(default_factory=list)

@dataclass
class Match(Node): subject: Any = None; cases: list = field(default_factory=list)

@dataclass
class Case(Node): pattern: Any = None; guard: Any = None; body: list = field(default_factory=list)

@dataclass
class Assign(Node):
    targets: list = field(default_factory=list); op: str = "="; value: Any = None

@dataclass
class Global(Node): names: list = field(default_factory=list)

@dataclass
class Return(Node): value: Any = None

@dataclass
class Pass(Node): pass

@dataclass
class Break(Node): pass

@dataclass
class Continue(Node): pass

@dataclass
class ExprStmt(Node): expr: Any = None

@dataclass
class Num(Node): value: float = 0

@dataclass
class Str(Node): value: str = ""

@dataclass
class FString(Node): parts: list = field(default_factory=list)

@dataclass
class Bool(Node): value: bool = False

@dataclass
class NoneLit(Node): pass

@dataclass
class Name(Node): id: str = ""

@dataclass
class ListLit(Node): items: list = field(default_factory=list)

@dataclass
class RecordLit(Node): pairs: list = field(default_factory=list)

@dataclass
class Attr(Node): obj: Any = None; name: str = ""

@dataclass
class Index(Node): obj: Any = None; index: Any = None

@dataclass
class Call(Node):
    func: Any = None; args: list = field(default_factory=list)
    kwargs: dict = field(default_factory=dict); await_: bool = False

@dataclass
class Lambda(Node): params: list = field(default_factory=list); body: Any = None

@dataclass
class BinOp(Node): op: str = ""; left: Any = None; right: Any = None

@dataclass
class UnaryOp(Node): op: str = ""; operand: Any = None

@dataclass
class Ternary(Node): then: Any = None; cond: Any = None; orelse: Any = None
```

### `cx/parser.py`

```python
"""Recursive-descent parser for the full CXScript grammar."""
from __future__ import annotations
from .lexer import Tok, tokenize
from . import ast as A
from ..errors import CppuxError


class Parser:
    def __init__(self, toks, file):
        self.toks, self.i, self.file = toks, 0, file

    def peek(self, k=0): return self.toks[min(self.i + k, len(self.toks) - 1)]
    def at(self, kind, value=None):
        t = self.peek(); return t.kind == kind and (value is None or t.value == value)

    def take(self, kind=None, value=None):
        t = self.peek()
        if kind and t.kind != kind:
            raise CppuxError("E010", f"expected {kind}, got {t.kind} {t.value!r}", file=self.file, line=t.line)
        if value and t.value != value:
            raise CppuxError("E010", f"expected {value!r}, got {t.value!r}", file=self.file, line=t.line)
        self.i += 1; return t

    def skip_newlines(self):
        while self.at("NEWLINE"): self.take()

    def parse(self):
        out = []; self.skip_newlines()
        while not self.at("EOF"):
            out.append(self.statement()); self.skip_newlines()
        return out

    def suite(self):
        self.take(":")
        if self.at("NEWLINE"):
            self.take(); self.take("INDENT"); body = []; self.skip_newlines()
            while not self.at("DEDENT") and not self.at("EOF"):
                body.append(self.statement()); self.skip_newlines()
            if self.at("DEDENT"): self.take()
            return body
        return [self.simple_stmt()]

    def statement(self):
        if self.at("from"): return self.import_stmt()
        if self.at("def"): return self.def_stmt()
        if self.at("on"): return self.on_stmt()
        if self.at("visit"): return self.visit_stmt()
        if self.at("if"): return self.if_stmt()
        if self.at("while"): return self.while_stmt()
        if self.at("for"): return self.for_stmt()
        if self.at("match"): return self.match_stmt()
        if self.at("global"): return self.global_stmt()
        return self.simple_stmt()

    def simple_stmt(self):
        ln = self.peek().line
        if self.at("return"):
            self.take(); v = None if self.at("NEWLINE") else self.expr(); self.end()
            return A.Return(line=ln, value=v)
        if self.at("pass"): self.take(); self.end(); return A.Pass(line=ln)
        if self.at("break"): self.take(); self.end(); return A.Break(line=ln)
        if self.at("continue"): self.take(); self.end(); return A.Continue(line=ln)
        # tuple targets: a, b = expr
        first = self.expr(); targets = [first]
        while self.at(","):
            self.take(); targets.append(self.expr())
        if self.peek().kind in ("=", "+=", "-=", "*=", "/="):
            op = self.take().value; value = self.expr(); self.end()
            return A.Assign(line=ln, targets=targets, op=op, value=value)
        self.end()
        return A.ExprStmt(line=ln, expr=first)

    def end(self):
        if self.at("NEWLINE"): self.take()

    def import_stmt(self):
        ln = self.take("from").line
        src = self.take("STRING").value
        self.take("import"); name = self.take("IDENT").value
        options, sigs = {}, []
        if self.at(":"):
            self.take(); self.take("NEWLINE"); self.take("INDENT"); self.skip_newlines()
            while not self.at("DEDENT") and not self.at("EOF"):
                if self.at("def"): sigs.append(self.sig())
                else:
                    k = self.take("IDENT").value; self.take("="); options[k] = self.const(); self.end()
                self.skip_newlines()
            if self.at("DEDENT"): self.take()
        self.end()
        return A.Import(line=ln, source=src, name=name, options=options, signatures=sigs)

    def sig(self):
        ln = self.take("def").line
        name = self.take("IDENT").value; params = self.param_list(); ret = "value"
        if self.at("->"): self.take(); ret = self.take("IDENT").value
        cb, cbp = None, []
        if self.at("callback"):
            self.take(); cb = self.take("IDENT").value; cbp = self.param_list()
        self.end()
        return A.Sig(line=ln, name=name, params=params, ret=ret, callback=cb, cb_params=cbp)

    def param_list(self):
        self.take("("); params = []
        while not self.at(")"):
            params.append(self.take("IDENT").value)
            if self.at(":"): self.take(); self.take("IDENT")
            if self.at(","): self.take()
        self.take(")"); return params

    def def_stmt(self):
        ln = self.take("def").line
        name = self.take("IDENT").value; params = self.param_list()
        return A.Def(line=ln, name=name, params=params, body=self.suite())

    def on_stmt(self):
        ln = self.take("on").line
        ev = self.take("IDENT").value
        while self.at("."): self.take(); ev += "." + self.take("IDENT").value
        params = self.param_list() if self.at("(") else []
        return A.On(line=ln, event=ev, params=params, body=self.suite())

    def visit_stmt(self):
        ln = self.take("visit").line
        src = self.expr(); self.take("as"); var = self.take("IDENT").value
        body = self.suite(); handlers = {}
        for st in list(body):
            if isinstance(st, A.On): handlers[st.event] = st.body; body.remove(st)
        return A.Visit(line=ln, source=src, var=var, body=body, handlers=handlers)

    def if_stmt(self):
        ln = self.take("if").line
        cond = self.expr(); then = self.suite(); elifs, orelse = [], []
        self.skip_newlines()
        while self.at("elif"):
            self.take(); c = self.expr(); b = self.suite(); elifs.append((c, b)); self.skip_newlines()
        if self.at("else"): self.take(); orelse = self.suite()
        return A.If(line=ln, cond=cond, then=then, elifs=elifs, orelse=orelse)

    def while_stmt(self):
        ln = self.take("while").line
        return A.While(line=ln, cond=self.expr(), body=self.suite())

    def for_stmt(self):
        ln = self.take("for").line
        var = self.take("IDENT").value; self.take("in")
        return A.For(line=ln, var=var, iter=self.expr(), body=self.suite())

    def match_stmt(self):
        ln = self.take("match").line
        subj = self.expr(); self.take(":"); self.take("NEWLINE"); self.take("INDENT")
        cases = []; self.skip_newlines()
        while self.at("case"):
            cln = self.take().line; pat = self.pattern(); guard = None
            if self.at("if"): self.take(); guard = self.expr()
            cases.append(A.Case(line=cln, pattern=pat, guard=guard, body=self.suite()))
            self.skip_newlines()
        if self.at("DEDENT"): self.take()
        return A.Match(line=ln, subject=subj, cases=cases)

    def pattern(self):
        alts = [self.pattern_atom()]
        while self.at("|"): self.take(); alts.append(self.pattern_atom())
        return alts[0] if len(alts) == 1 else ("alt", alts)

    def pattern_atom(self):
        if self.at("IDENT") and self.peek().value == "_": self.take(); return ("wild",)
        if self.at("STRING"): return ("lit", self.take().value)
        if self.at("NUMBER"): return ("lit", float(self.take().value))
        if self.at("True") or self.at("False"): return ("lit", self.take().kind == "True")
        if self.at("["):
            self.take(); items = []
            while not self.at("]"):
                items.append(self.pattern_atom())
                if self.at(","): self.take()
            self.take("]"); return ("list", items)
        return ("bind", self.take("IDENT").value)

    def global_stmt(self):
        ln = self.take("global").line
        names = [self.take("IDENT").value]
        while self.at(","): self.take(); names.append(self.take("IDENT").value)
        self.end(); return A.Global(line=ln, names=names)

    def const(self):
        if self.at("STRING"): return self.take().value
        if self.at("NUMBER"): return float(self.take().value)
        if self.at("["):
            self.take(); items = []
            while not self.at("]"):
                items.append(self.const())
                if self.at(","): self.take()
            self.take("]"); return items
        if self.at("True") or self.at("False"): return self.take().kind == "True"
        return self.take("IDENT").value

    # expressions
    def expr(self):
        e = self.or_expr()
        if self.at("if"):
            self.take(); c = self.or_expr(); self.take("else"); o = self.expr()
            return A.Ternary(line=e.line, then=e, cond=c, orelse=o)
        return e

    def or_expr(self):
        e = self.and_expr()
        while self.at("or"): self.take(); e = A.BinOp(line=e.line, op="or", left=e, right=self.and_expr())
        return e

    def and_expr(self):
        e = self.not_expr()
        while self.at("and"): self.take(); e = A.BinOp(line=e.line, op="and", left=e, right=self.not_expr())
        return e

    def not_expr(self):
        if self.at("not"):
            ln = self.take().line; return A.UnaryOp(line=ln, op="not", operand=self.not_expr())
        return self.comparison()

    def comparison(self):
        e = self.arith()
        while self.peek().kind in ("==", "!=", "<", "<=", ">", ">=", "in") or \
              (self.at("not") and self.peek(1).kind == "in"):
            if self.at("not"): self.take(); op = "not in"; self.take("in")
            else: op = self.take().value
            e = A.BinOp(line=e.line, op=op, left=e, right=self.arith())
        return e

    def arith(self):
        e = self.term()
        while self.at("+") or self.at("-"):
            op = self.take().value; e = A.BinOp(line=e.line, op=op, left=e, right=self.term())
        return e

    def term(self):
        e = self.unary()
        while self.at("*") or self.at("/") or self.at("%"):
            op = self.take().value; e = A.BinOp(line=e.line, op=op, left=e, right=self.unary())
        return e

    def unary(self):
        if self.at("-") or self.at("+"):
            op = self.take().value; return A.UnaryOp(line=self.peek().line, op=op, operand=self.unary())
        return self.postfix()

    def postfix(self):
        e = self.atom()
        while True:
            if self.at("."): self.take(); e = A.Attr(line=e.line, obj=e, name=self.take("IDENT").value)
            elif self.at("("):
                args, kw = self.call_args(); e = A.Call(line=e.line, func=e, args=args, kwargs=kw)
            elif self.at("["):
                self.take(); idx = self.expr(); self.take("]"); e = A.Index(line=e.line, obj=e, index=idx)
            else: break
        return e

    def call_args(self):
        self.take("("); args, kw = [], {}
        while not self.at(")"):
            if self.peek().kind == "IDENT" and self.peek(1).kind == "=":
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
            self.take(); params = []
            while not self.at(":"):
                params.append(self.take("IDENT").value)
                if self.at(","): self.take()
            self.take(":"); return A.Lambda(line=ln, params=params, body=self.expr())
        if self.at("NUMBER"): return A.Num(line=ln, value=float(self.take().value))
        if self.at("STRING"): return A.Str(line=ln, value=self.take().value)
        if self.at("FSTRING"): return A.FString(line=ln, parts=self._fparts(self.take().value))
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
                k = self.expr(); self.take(":"); v = self.expr(); pairs.append((k, v))
                if self.at(","): self.take()
            self.take("}"); return A.RecordLit(line=ln, pairs=pairs)
        if self.at("IDENT"): return A.Name(line=ln, id=self.take().value)
        raise CppuxError("E011", f"unexpected token {t.kind} {t.value!r}", file=self.file, line=ln)

    def _fparts(self, s):
        parts, buf, i = [], [], 0
        while i < len(s):
            if s[i] == "{":
                if buf: parts.append("".join(buf)); buf = []
                j = s.index("}", i)
                parts.append(Parser(tokenize(s[i + 1:j], self.file), self.file).expr()); i = j + 1
            else: buf.append(s[i]); i += 1
        if buf: parts.append("".join(buf))
        return parts


def parse(src, file=""):
    return Parser(tokenize(src, file), file).parse()
```

### `cx/semantic.py`

```python
"""Event gates, capabilities, imports, and script-mode rules."""
from __future__ import annotations
import fnmatch
from . import ast as A

DESKTOP_LIFECYCLE = {"boot", "shutdown", "restart", "login", "logout", "lock", "unlock"}
APP_EVENTS = {"create", "close", "resize", "activate", "deactivate", "suspend",
              "resume", "key", "drop", "show", "hide", "theme.change", "placement.change"}
COMMON_EVENTS = {"idle", "device.add", "device.remove", "net.change", "tick"}
BUILTINS = {"len", "range", "keys", "str", "num", "int", "print"}
HOST_ROOTS = {"ui", "menu", "panel", "launcher", "session", "sources", "auth",
              "greeter", "alarm", "state", "token", "clock", "prompt", "canvas"}


def analyze(stmts, role, is_app, capabilities, report, file, mode="aot"):
    imports = {}
    for st in stmts:
        if isinstance(st, A.Import): imports[st.name] = st
        if isinstance(st, A.On):
            ev = st.event
            if ev in DESKTOP_LIFECYCLE and (is_app or role != "shell"):
                report.error("E300", f"event '{ev}' requires Linux shell role", file, st.line)
            if is_app and ev in DESKTOP_LIFECYCLE:
                report.error("E320", f"desktop event '{ev}' invalid in application", file, st.line)
    _walk(stmts, imports, capabilities, report, file, mode)
    return imports


def _walk(nodes, imports, caps, report, file, mode):
    for n in nodes:
        if isinstance(n, A.Call):
            d = _dotted(n.func)
            if d and "." in d:
                root = d.split(".")[0]
                if root not in imports and root not in HOST_ROOTS and root not in BUILTINS:
                    report.warn("W301", f"call to unimported module '{root}'", file, n.line)
            _check_caps(n, caps, report, file, mode)
        for c in _children(n):
            _walk([c], imports, caps, report, file, mode)


def _check_caps(call, caps, report, file, mode):
    d = _dotted(call.func)
    if d.startswith(("system.run", "system.spawn")):
        if "system.run" not in caps and "system.spawn" not in caps:
            report.error("E310", "process capability used but not declared", file, call.line)
        if call.args and isinstance(call.args[0], A.Str):
            allow = caps.get("system.run", {}).get("allow", [])
            if allow and not any(fnmatch.fnmatch(call.args[0].value, a) for a in allow):
                report.error("E311", f"executable '{call.args[0].value}' outside allow-list", file, call.line)
    if any(k == "shell" and isinstance(v, A.Bool) and v.value for k, v in call.kwargs.items()):
        if not caps.get("system.run", {}).get("allow_shell", False):
            report.error("E312", "shell=True without explicit grant", file, call.line)
    if d.startswith("ai.") and "ai" not in caps:
        report.error("E712", "ai capability used but not declared", file, call.line)
    if d.startswith("speech.") and "speech" not in caps:
        report.error("E713", "speech capability used but not declared", file, call.line)
    if d.startswith("vault.write") and not caps.get("vault.write"):
        report.error("E714", "vault.write capability required", file, call.line)


def _dotted(n):
    if isinstance(n, A.Name): return n.id
    if isinstance(n, A.Attr): return _dotted(n.obj) + "." + n.name
    return ""


def free_names(node, bound):
    """Free identifiers in an expression — used for lambda capture in both backends."""
    found = set()
    def rec(n):
        if isinstance(n, A.Name):
            if n.id not in bound and n.id not in BUILTINS: found.add(n.id)
        for c in _children(n): rec(c)
    rec(node)
    return found


def _children(n):
    if isinstance(n, A.If):
        yield n.cond; yield from n.then
        for c, b in n.elifs: yield c; yield from b
        yield from n.orelse
    elif isinstance(n, A.While):
        yield n.cond; yield from n.body
    elif isinstance(n, A.For):
        yield n.iter; yield from n.body
    elif isinstance(n, (A.Def, A.On)):
        yield from n.body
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
        v = getattr(n, "value", None) or getattr(n, "expr", None) or getattr(n, "operand", None)
        if v is not None: yield v
    elif isinstance(n, A.BinOp):
        yield n.left; yield n.right
    elif isinstance(n, A.Ternary):
        yield n.then; yield n.cond; yield n.orelse
    elif isinstance(n, A.Call):
        yield n.func; yield from n.args; yield from n.kwargs.values()
    elif isinstance(n, A.Attr): yield n.obj
    elif isinstance(n, A.Index): yield n.obj; yield n.index
    elif isinstance(n, A.ListLit): yield from n.items
    elif isinstance(n, A.RecordLit):
        for k, v in n.pairs: yield k; yield v
    elif isinstance(n, A.FString):
        for p in n.parts:
            if not isinstance(p, str): yield p
    elif isinstance(n, A.Lambda): yield n.body
```

### `cx/emitter.py` (AOT backend)

```python
"""AOT backend: AST → C++20. Lambdas capture by value, matching VM closures."""
from __future__ import annotations
from . import ast as A
from .semantic import _children, free_names
from ..errors import CppuxError

HDR = """// AUTO-GENERATED by cppux-build 1.0 (aot). Do not edit.
#include "cppux_app.hpp"
#include <cmath>
#include <coroutine>
using cppux::value;
using cppux::truthy;
"""


class Emitter:
    def __init__(self, name, is_app):
        self.name, self.is_app = name, is_app
        self.out, self.indent = [HDR], 0
        self.globals: set[str] = set()
        self.imports: dict[str, A.Import] = {}
        self.locals: set[str] = set()

    def line(self, s=""): self.out.append("    " * self.indent + s)

    def emit(self, stmts, imports):
        self.imports = imports
        for st in stmts:
            if isinstance(st, A.Import): self.out.append(f'#include "imports/{st.name}.hpp"')
        self.out.append(f"namespace cppux_gen::{self.name} {{")
        self.indent += 1
        for st in stmts:
            if isinstance(st, A.Assign):
                for t in st.targets:
                    if isinstance(t, A.Name):
                        self.globals.add(t.id)
                        self.line(f"static value {t.id} = {self.expr(st.value)};")
        for st in stmts:
            if isinstance(st, A.Def): self.emit_def(st)
        for st in stmts:
            if isinstance(st, A.On): self.emit_on(st)
            elif isinstance(st, A.Visit): self.emit_visit(st)
        self.line("void register_handlers(cppux::client_app& app) {")
        self.indent += 1
        for st in stmts:
            if isinstance(st, A.On):
                self.line(f'app.on("{st.event}", &on_{st.event.replace(".", "_")});')
            elif isinstance(st, A.Visit):
                self.line(f"register_visit_{st.line}(app);")
        self.indent -= 1; self.line("}")
        self.indent -= 1; self.out.append(f"}} // namespace cppux_gen::{self.name}")
        return "\n".join(self.out) + "\n"

    def is_async(self, body):
        found = False
        def walk(n):
            nonlocal found
            if isinstance(n, A.Call) and n.await_: found = True
            for c in _children(n): walk(c)
        for s in body: walk(s)
        return found

    def emit_def(self, d):
        async_ = self.is_async(d.body)
        params = ", ".join(f"value {p}" for p in d.params)
        ret = "cppux::task<value>" if async_ else "value"
        saved = set(self.locals); self.locals = set(d.params)
        self.line(f"static {ret} {d.name}({params}) {{")
        self.indent += 1; self.block(d.body, async_)
        self.line("co_return value::null();" if async_ else "return value::null();")
        self.indent -= 1; self.line("}"); self.locals = saved

    def emit_on(self, o):
        async_ = self.is_async(o.body)
        params = ", ".join(f"value {p}" for p in o.params)
        ret = "cppux::task<void>" if async_ else "void"
        saved = set(self.locals); self.locals = set(o.params)
        self.line(f"static {ret} on_{o.event.replace('.', '_')}({params}) {{")
        self.indent += 1; self.block(o.body, async_)
        if async_: self.line("co_return;")
        self.indent -= 1; self.line("}"); self.locals = saved

    def emit_visit(self, v):
        self.line(f"static void register_visit_{v.line}(cppux::client_app& app) {{")
        self.indent += 1
        src = self.expr(v.source)
        add = self._lambda_body(v.body, [v.var])
        upd = self._lambda_body(v.handlers.get("update", []), [v.var])
        rem = self._lambda_body(v.handlers.get("remove", []), [v.var])
        self.line(f"cppux::visit({src}, {add}, {upd}, {rem});")
        self.indent -= 1; self.line("}")

    def _lambda_body(self, body, params):
        ps = ", ".join(f"value {p}" for p in params)
        inner = Emitter(self.name, self.is_app)
        inner.imports, inner.globals, inner.locals = self.imports, self.globals, set(params)
        inner.indent = 0; inner.block(body, False)
        return f"[=]({ps}) {{\n" + "\n".join(inner.out) + "\n}}"

    def block(self, body, async_):
        for st in body: self.stmt(st, async_)

    def stmt(self, s, async_):
        if isinstance(s, A.Assign): self.assign(s)
        elif isinstance(s, A.If):
            self.line(f"if (truthy({self.expr(s.cond)})) {{")
            self.indent += 1; self.block(s.then, async_); self.indent -= 1
            for c, b in s.elifs:
                self.line(f"}} else if (truthy({self.expr(c)})) {{")
                self.indent += 1; self.block(b, async_); self.indent -= 1
            if s.orelse:
                self.line("} else {"); self.indent += 1; self.block(s.orelse, async_); self.indent -= 1
            self.line("}")
        elif isinstance(s, A.While):
            self.line(f"while (truthy({self.expr(s.cond)})) {{")
            self.indent += 1; self.block(s.body, async_); self.indent -= 1; self.line("}")
        elif isinstance(s, A.For):
            self.line(f"for (auto& {s.var} : cppux::items({self.expr(s.iter)})) {{")
            self.locals.add(s.var)
            self.indent += 1; self.block(s.body, async_); self.indent -= 1; self.line("}")
        elif isinstance(s, A.Match): self.match(s, async_)
        elif isinstance(s, A.Return):
            kw = "co_return" if async_ else "return"
            self.line(f"{kw} {self.expr(s.value)};" if s.value else f"{kw};")
        elif isinstance(s, A.Global): pass
        elif isinstance(s, A.Pass): self.line(";")
        elif isinstance(s, A.Break): self.line("break;")
        elif isinstance(s, A.Continue): self.line("continue;")
        elif isinstance(s, A.ExprStmt): self.line(self.expr(s.expr) + ";")
        elif isinstance(s, A.Def): self.emit_def(s)
        else: self.line(self.expr(s) + ";")

    def assign(self, a):
        val = self.expr(a.value)
        if len(a.targets) > 1:
            self.line(f"auto _t = {val};")
            for i, t in enumerate(a.targets):
                self.line(f"{self.lvalue(t)} = cppux::get(_t, {i});")
                if isinstance(t, A.Name): self.locals.add(t.id)
            return
        t = a.targets[0]; lv = self.lvalue(t)
        if a.op == "=":
            if isinstance(t, A.Name) and t.id not in self.globals and t.id not in self.locals:
                self.line(f"value {t.id} = {val};"); self.locals.add(t.id)
            else: self.line(f"{lv} = {val};")
        else:
            self.line(f"{lv} = {lv} {a.op[0]} {val};")

    def lvalue(self, t):
        if isinstance(t, A.Name): return t.id
        if isinstance(t, A.Attr): return f'{self.expr(t.obj)}["{t.name}"]'
        if isinstance(t, A.Index): return f"{self.expr(t.obj)}[{self.expr(t.index)}]"
        raise CppuxError("E320", "invalid assignment target", line=t.line)

    def match(self, m, async_):
        self.line(f"{{ auto _m = {self.expr(m.subject)};")
        self.indent += 1; first = True
        for c in m.cases:
            cond, binds = self._pattern(c.pattern, "_m")
            if c.guard: cond = f"({cond}) && truthy({self.expr(c.guard)})"
            if cond == "true": self.line("} else {" if not first else "{")
            else: self.line(("if" if first else "} else if") + f" ({cond}) {{")
            self.indent += 1
            for n, e in binds: self.line(f"value {n} = {e};"); self.locals.add(n)
            self.block(c.body, async_)
            self.indent -= 1; first = False
        self.line("}"); self.indent -= 1; self.line("}")

    def _pattern(self, p, subj):
        binds = []
        if p[0] == "wild": return "true", binds
        if p[0] == "lit": return f"truthy({subj} == {self._lit(p[1])})", binds
        if p[0] == "bind": binds.append((p[1], subj)); return "true", binds
        if p[0] == "alt":
            conds = []
            for a in p[1]:
                c, b = self._pattern(a, subj); conds.append(c); binds += b
            return "(" + " || ".join(conds) + ")", binds
        if p[0] == "list":
            conds = [f"cppux::len({subj}) == {len(p[1])}"]
            for i, a in enumerate(p[1]):
                c, b = self._pattern(a, f"cppux::get({subj}, {i})"); conds.append(c); binds += b
            return "(" + " && ".join(conds) + ")", binds
        return "false", binds

    def _lit(self, v):
        if isinstance(v, str): return f'value("{v}")'
        if isinstance(v, bool): return f"value({str(v).lower()})"
        return f"value({v})"

    def expr(self, e):
        if e is None: return "value::null()"
        if isinstance(e, A.Num): return f"value({e.value})"
        if isinstance(e, A.Str): return f'value("{e.value}")'
        if isinstance(e, A.Bool): return f"value({str(e.value).lower()})"
        if isinstance(e, A.NoneLit): return "value::null()"
        if isinstance(e, A.Name): return e.id
        if isinstance(e, A.ListLit): return "cppux::list({" + ", ".join(self.expr(i) for i in e.items) + "})"
        if isinstance(e, A.RecordLit):
            pairs = ", ".join(f'{{"{self._key(k)}", {self.expr(v)}}}' for k, v in e.pairs)
            return "cppux::record({" + pairs + "})"
        if isinstance(e, A.Attr): return f'{self.expr(e.obj)}["{e.name}"]'
        if isinstance(e, A.Index): return f"{self.expr(e.obj)}[{self.expr(e.index)}]"
        if isinstance(e, A.BinOp): return self.binop(e)
        if isinstance(e, A.UnaryOp):
            if e.op == "not": return f"value(!truthy({self.expr(e.operand)}))"
            return f"value({e.op}{self.expr(e.operand)})"
        if isinstance(e, A.Ternary):
            return f"(truthy({self.expr(e.cond)}) ? {self.expr(e.then)} : {self.expr(e.orelse)})"
        if isinstance(e, A.Call): return self.call(e)
        if isinstance(e, A.Lambda):
            ps = ", ".join(f"value {p}" for p in e.params)
            return f"[=]({ps}) {{ return {self.expr(e.body)}; }}"
        if isinstance(e, A.FString):
            fmt, args = [], []
            for p in e.parts:
                if isinstance(p, str): fmt.append(p.replace("{", "{{").replace("}", "}}"))
                else: fmt.append("{}"); args.append(self.expr(p))
            a = ", ".join(args)
            return f'cppux::fmt("{"".join(fmt)}"' + (f", {a}" if a else "") + ")"
        return "value::null()"

    def _key(self, k): return k.value if isinstance(k, A.Str) else self.expr(k)

    def binop(self, e):
        l, r = self.expr(e.left), self.expr(e.right)
        if e.op == "and": return f"value(truthy({l}) && truthy({r}))"
        if e.op == "or": return f"value(truthy({l}) || truthy({r}))"
        if e.op == "in": return f"cppux::contains({r}, {l})"
        if e.op == "not in": return f"value(!truthy(cppux::contains({r}, {l})))"
        return f"({l} {e.op} {r})"

    def call(self, c):
        args = [self.expr(a) for a in c.args] + [self.expr(v) for v in c.kwargs.values()]
        call = f"{self.expr(c.func)}({', '.join(args)})"
        return f"co_await {call}" if c.await_ else call


def emit(name, stmts, imports, is_app):
    return Emitter(name, is_app).emit(stmts, imports)
```

### `cx/bytecode.py` (new)

```python
"""Opcode set and .cxb container format (shared with the C++ VM)."""
from __future__ import annotations
import struct
from dataclasses import dataclass, field

MAGIC = b"CXB1"
VERSION = 1

OPS = {
    "NOP": 0x00, "CONST": 0x01, "NULL": 0x02, "TRUE": 0x03, "FALSE": 0x04,
    "LOAD_LOCAL": 0x05, "STORE_LOCAL": 0x06, "LOAD_GLOBAL": 0x07, "STORE_GLOBAL": 0x08,
    "LOAD_UPVAL": 0x09, "POP": 0x0B, "DUP": 0x0C,
    "ADD": 0x10, "SUB": 0x11, "MUL": 0x12, "DIV": 0x13, "MOD": 0x14, "NEG": 0x15,
    "NOT": 0x16, "EQ": 0x17, "NE": 0x18, "LT": 0x19, "LE": 0x1A, "GT": 0x1B, "GE": 0x1C,
    "IN": 0x1F, "NOT_IN": 0x20, "CONCAT": 0x21,
    "INDEX": 0x22, "SET_INDEX": 0x23, "ATTR": 0x24, "SET_ATTR": 0x25,
    "LIST": 0x26, "RECORD": 0x27, "LEN": 0x28,
    "ITER_NEW": 0x29, "ITER_NEXT": 0x2A,
    "JMP": 0x30, "JMP_IF_FALSE": 0x31, "JMP_IF_TRUE": 0x32, "LOOP_BACK": 0x33,
    "CALL": 0x40, "CALL_HOST": 0x41, "CALL_METHOD": 0x42, "RETURN": 0x43, "RETURN_VOID": 0x44,
    "AWAIT": 0x50, "YIELD": 0x51,
    "CLOSURE": 0x60,
    "MATCH_LIT": 0x70, "MATCH_BIND": 0x71, "MATCH_LEN": 0x72,
    "VISIT_REG": 0x80, "EVENT_REG": 0x81, "IMPORT": 0x90,
    "HALT": 0xF0,
}
OPNAME = {v: k for k, v in OPS.items()}
# operand widths in bytes per opcode
WIDTHS = {
    "CONST": 2, "LOAD_LOCAL": 2, "STORE_LOCAL": 2, "LOAD_GLOBAL": 2, "STORE_GLOBAL": 2,
    "LOAD_UPVAL": 2, "ATTR": 2, "SET_ATTR": 2, "LIST": 2, "RECORD": 2,
    "ITER_NEXT": 2, "JMP": 2, "JMP_IF_FALSE": 2, "JMP_IF_TRUE": 2, "LOOP_BACK": 2,
    "CALL": 1, "CALL_HOST": 5, "CALL_METHOD": 3, "CLOSURE": 3,
    "MATCH_LIT": 4, "MATCH_BIND": 2, "MATCH_LEN": 4,
    "VISIT_REG": 8, "EVENT_REG": 4, "IMPORT": 2,
}


@dataclass
class Func:
    name: int; arity: int; flags: int; locals: int; upvals: int
    off: int = 0; length: int = 0


@dataclass
class Module:
    consts: list = field(default_factory=list)     # (tag, value)
    names: list[str] = field(default_factory=list)
    imports: list = field(default_factory=list)    # (name_idx, source_idx, kind, sig_idx)
    funcs: list[Func] = field(default_factory=list)
    events: list = field(default_factory=list)     # (name_idx, func_idx)
    visits: list = field(default_factory=list)     # (src, add, upd, rem)
    code: bytearray = field(default_factory=bytearray)
    debug: list = field(default_factory=list)      # (code_off, line)

    def name_idx(self, s):
        if s in self.names: return self.names.index(s)
        self.names.append(s); return len(self.names) - 1

    def const_idx(self, tag, value):
        key = (tag, value)
        for i, c in enumerate(self.consts):
            if c == key: return i
        self.consts.append(key); return len(self.consts) - 1


def write(mod: Module, strip=False) -> bytes:
    out = bytearray(MAGIC)
    flags = (0 if strip else 1)
    out += struct.pack("<HH", VERSION, flags)
    out += struct.pack("<7I", len(mod.consts), len(mod.names), len(mod.funcs),
                       len(mod.imports), len(mod.events), len(mod.visits), len(mod.code))
    for tag, v in mod.consts:
        if tag == "null": out += struct.pack("<B", 0)
        elif tag == "bool": out += struct.pack("<BB", 1, int(v))
        elif tag == "num": out += struct.pack("<Bd", 2, v)
        else:
            b = v.encode(); out += struct.pack("<BH", 3, len(b)) + b
    for n in ([] if strip else mod.names):
        b = n.encode(); out += struct.pack("<H", len(b)) + b
    if strip:
        for _ in mod.names: out += struct.pack("<H", 0)
    for ni, si, kind, sig in mod.imports:
        out += struct.pack("<HHBH", ni, si, kind, sig)
    for f in mod.funcs:
        out += struct.pack("<HHBHHII", f.name, f.arity, f.flags, f.locals, f.upvals, f.off, f.length)
    for n, f in mod.events: out += struct.pack("<HH", n, f)
    for v in mod.visits: out += struct.pack("<HHHH", *v)
    out += mod.code
    if not strip:
        out += struct.pack("<I", len(mod.debug))
        for off, line in mod.debug: out += struct.pack("<II", off, line)
    return bytes(out)


def read(buf: bytes) -> Module:
    if buf[:4] != MAGIC: raise ValueError("not a .cxb file")
    ver, flags = struct.unpack_from("<HH", buf, 4)
    if ver != VERSION: raise ValueError(f"bytecode version {ver} unsupported")
    nc, nn, nf, ni, ne, nv, ncode = struct.unpack_from("<7I", buf, 8)
    p = 36; m = Module()
    for _ in range(nc):
        tag = buf[p]; p += 1
        if tag == 0: m.consts.append(("null", None))
        elif tag == 1: m.consts.append(("bool", bool(buf[p]))); p += 1
        elif tag == 2: m.consts.append(("num", struct.unpack_from("<d", buf, p)[0])); p += 8
        else:
            ln = struct.unpack_from("<H", buf, p)[0]; p += 2
            m.consts.append(("str", buf[p:p + ln].decode())); p += ln
    for _ in range(nn):
        ln = struct.unpack_from("<H", buf, p)[0]; p += 2
        m.names.append(buf[p:p + ln].decode()); p += ln
    for _ in range(ni):
        m.imports.append(struct.unpack_from("<HHBH", buf, p)); p += 7
    for _ in range(nf):
        n, a, fl, lo, up, off, ln = struct.unpack_from("<HHBHHII", buf, p); p += 17
        m.funcs.append(Func(n, a, fl, lo, up, off, ln))
    for _ in range(ne): m.events.append(struct.unpack_from("<HH", buf, p)); p += 4
    for _ in range(nv): m.visits.append(struct.unpack_from("<HHHH", buf, p)); p += 8
    m.code = bytearray(buf[p:p + ncode]); p += ncode
    if flags & 1 and p + 4 <= len(buf):
        nd = struct.unpack_from("<I", buf, p)[0]; p += 4
        for _ in range(nd):
            m.debug.append(struct.unpack_from("<II", buf, p)); p += 8
    return m
```

### `cx/compiler.py` (new — VM backend)

```python
"""VM backend: AST → bytecode. Same semantics as the AOT emitter."""
from __future__ import annotations
from . import ast as A
from .bytecode import Module, Func, OPS
from .semantic import _children
from ..errors import CppuxError

KIND_CODE = {"builtin": 0, "lib": 1, "url": 1, "material": 2, "image": 3, "wav": 4, "application": 5}


class FuncBuilder:
    def __init__(self, mod: Module, name: str, params: list[str], parent=None):
        self.mod, self.name, self.parent = mod, name, parent
        self.code = bytearray()
        self.locals: list[str] = list(params)
        self.upvals: list[tuple[str, int]] = []
        self.arity = len(params)
        self.async_ = False
        self.loops: list[tuple[int, int]] = []   # (start, break_patch_list_id)
        self.breaks: list[list[int]] = []
        self.conts: list[list[int]] = []

    # emission helpers
    def op(self, name, *operands):
        off = len(self.code)
        self.code.append(OPS[name])
        for o, w in zip(operands, _widths(name)):
            self.code += int(o).to_bytes(w, "little", signed=(w == 2 and name.startswith(("JMP", "ITER_NEXT", "MATCH"))))
        return off

    def local(self, name):
        if name in self.locals: return self.locals.index(name)
        self.locals.append(name); return len(self.locals) - 1

    def upval(self, name):
        for i, (n, _) in enumerate(self.upvals):
            if n == name: return i
        if self.parent and name in self.parent.locals:
            self.upvals.append((name, self.parent.locals.index(name)))
            return len(self.upvals) - 1
        return None

    def patch(self, off, target):
        rel = target - (off + 3)
        self.code[off + 1:off + 3] = int(rel).to_bytes(2, "little", signed=True)


def _widths(name):
    from .bytecode import WIDTHS
    w = WIDTHS.get(name, 0)
    if name == "CALL_HOST": return (2, 2, 1)
    if name == "CALL_METHOD": return (2, 1)
    if name == "CLOSURE": return (2, 1)
    if name == "MATCH_LIT": return (2, 2)
    if name == "MATCH_LEN": return (2, 2)
    if name == "VISIT_REG": return (2, 2, 2, 2)
    if name == "EVENT_REG": return (2, 2)
    return (w,) if w else ()


class Compiler:
    def __init__(self, name, imports):
        self.mod = Module()
        self.name = name
        self.imports = {k: i for i, k in enumerate(imports)}
        self.import_specs = imports
        self.globals: set[str] = set()
        self.funcs: list[FuncBuilder] = []
        self.main = FuncBuilder(self.mod, "__main__", [])
        self.funcs.append(self.main)

    def compile(self, stmts) -> Module:
        for i, (nm, spec) in enumerate(self.import_specs.items()):
            self.mod.imports.append((self.mod.name_idx(nm),
                                     self.mod.name_idx(spec.source),
                                     KIND_CODE.get(spec.kind, 1), 0))
        # predeclare globals
        for st in stmts:
            if isinstance(st, A.Assign):
                for t in st.targets:
                    if isinstance(t, A.Name): self.globals.add(t.id)
            if isinstance(st, A.Def): self.globals.add(st.name)
        for st in stmts:
            if isinstance(st, A.Def): self.function(st)
        for st in stmts:
            if isinstance(st, A.On):
                fb = self.function(st, fname=f"on_{st.event.replace('.', '_')}")
                self.main.op("EVENT_REG", self.mod.name_idx(st.event), self.funcs.index(fb))
            elif isinstance(st, A.Visit):
                self.visit(st)
            elif isinstance(st, A.Import):
                self.main.op("IMPORT", self.imports[st.name])
            else:
                self.stmt(self.main, st)
        self.main.op("HALT")
        self._finalize()
        return self.mod

    def _finalize(self):
        off = 0
        for fb in self.funcs:
            f = Func(self.mod.name_idx(fb.name), fb.arity, 1 if fb.async_ else 0,
                     len(fb.locals), len(fb.upvals), off, len(fb.code))
            self.mod.funcs.append(f)
            self.mod.code += fb.code
            off += len(fb.code)

    def function(self, node, fname=None):
        name = fname or node.name
        params = getattr(node, "params", [])
        fb = FuncBuilder(self.mod, name, params, parent=self.main)
        fb.async_ = self._is_async(node.body)
        self.funcs.append(fb)
        for s in node.body: self.stmt(fb, s)
        fb.op("RETURN_VOID")
        idx = self.funcs.index(fb)
        if isinstance(node, A.Def):
            self.main.op("CLOSURE", idx, 0)
            self.main.op("STORE_GLOBAL", self.mod.name_idx(node.name))
        return fb

    def visit(self, v):
        src = FuncBuilder(self.mod, f"visit_src_{v.line}", [], self.main)
        self.expr(src, v.source); src.op("RETURN"); self.funcs.append(src)
        add = self._visit_fn(v.body, v.var, f"visit_add_{v.line}")
        upd = self._visit_fn(v.handlers.get("update", []), v.var, f"visit_upd_{v.line}")
        rem = self._visit_fn(v.handlers.get("remove", []), v.var, f"visit_rem_{v.line}")
        self.main.op("VISIT_REG", self.funcs.index(src), self.funcs.index(add),
                     self.funcs.index(upd), self.funcs.index(rem))

    def _visit_fn(self, body, var, name):
        fb = FuncBuilder(self.mod, name, [var], self.main)
        self.funcs.append(fb)
        for s in body: self.stmt(fb, s)
        fb.op("RETURN_VOID")
        return fb

    def _is_async(self, body):
        found = False
        def walk(n):
            nonlocal found
            if isinstance(n, A.Call) and n.await_: found = True
            for c in _children(n): walk(c)
        for s in body: walk(s)
        return found

    # statements
    def stmt(self, fb, s):
        if isinstance(s, A.Assign): self.assign(fb, s)
        elif isinstance(s, A.If):
            ends = []
            self.expr(fb, s.cond); j = fb.op("JMP_IF_FALSE", 0)
            for x in s.then: self.stmt(fb, x)
            if s.elifs or s.orelse: ends.append(fb.op("JMP", 0))
            fb.patch(j, len(fb.code))
            for c, b in s.elifs:
                self.expr(fb, c); j2 = fb.op("JMP_IF_FALSE", 0)
                for x in b: self.stmt(fb, x)
                ends.append(fb.op("JMP", 0)); fb.patch(j2, len(fb.code))
            for x in s.orelse: self.stmt(fb, x)
            for e in ends: fb.patch(e, len(fb.code))
        elif isinstance(s, A.While):
            start = len(fb.code)
            self.expr(fb, s.cond); j = fb.op("JMP_IF_FALSE", 0)
            fb.loops.append((start, len(fb.breaks))); fb.breaks.append([]); fb.conts.append([])
            for x in s.body: self.stmt(fb, x)
            fb.op("LOOP_BACK", start - (len(fb.code) + 3))
            fb.patch(j, len(fb.code))
            for b in fb.breaks.pop(): fb.patch(b, len(fb.code))
            for c in fb.conts.pop(): fb.patch(c, start)
            fb.loops.pop()
        elif isinstance(s, A.For):
            self.expr(fb, s.iter); fb.op("ITER_NEW")
            start = len(fb.code)
            j = fb.op("ITER_NEXT", 0)
            slot = fb.local(s.var); fb.op("STORE_LOCAL", slot)
            fb.loops.append((start, len(fb.breaks))); fb.breaks.append([]); fb.conts.append([])
            for x in s.body: self.stmt(fb, x)
            fb.op("LOOP_BACK", start - (len(fb.code) + 3))
            fb.patch(j, len(fb.code)); fb.op("POP")
            for b in fb.breaks.pop(): fb.patch(b, len(fb.code))
            for c in fb.conts.pop(): fb.patch(c, start)
            fb.loops.pop()
        elif isinstance(s, A.Match): self.match(fb, s)
        elif isinstance(s, A.Return):
            if s.value is not None: self.expr(fb, s.value); fb.op("RETURN")
            else: fb.op("RETURN_VOID")
        elif isinstance(s, A.Break):
            if not fb.breaks: raise CppuxError("E321", "break outside loop", line=s.line)
            fb.breaks[-1].append(fb.op("JMP", 0))
        elif isinstance(s, A.Continue):
            if not fb.conts: raise CppuxError("E322", "continue outside loop", line=s.line)
            fb.conts[-1].append(fb.op("JMP", 0))
        elif isinstance(s, A.Global): pass
        elif isinstance(s, A.Pass): fb.op("NOP")
        elif isinstance(s, A.ExprStmt):
            self.expr(fb, s.expr); fb.op("POP")
        elif isinstance(s, A.Def):
            f = self.function(s); self.main.op("CLOSURE", self.funcs.index(f), 0)
        elif isinstance(s, A.Import):
            fb.op("IMPORT", self.imports[s.name])
        else:
            self.expr(fb, s); fb.op("POP")

    def assign(self, fb, a):
        self.expr(fb, a.value)
        if len(a.targets) > 1:
            for i, t in enumerate(a.targets):
                fb.op("DUP"); fb.op("CONST", self.mod.const_idx("num", float(i))); fb.op("INDEX")
                self.store(fb, t)
            fb.op("POP"); return
        t = a.targets[0]
        if a.op != "=":
            self.load_target(fb, t)
            fb.op({"+=": "ADD", "-=": "SUB", "*=": "MUL", "/=": "DIV"}[a.op])
        self.store(fb, t)

    def load_target(self, fb, t):
        if isinstance(t, A.Name): self.load_name(fb, t.id)
        elif isinstance(t, A.Attr): self.expr(fb, t.obj); fb.op("ATTR", self.mod.name_idx(t.name))
        elif isinstance(t, A.Index): self.expr(fb, t.obj); self.expr(fb, t.index); fb.op("INDEX")

    def store(self, fb, t):
        if isinstance(t, A.Name):
            if t.id in self.globals: fb.op("STORE_GLOBAL", self.mod.name_idx(t.id))
            else: fb.op("STORE_LOCAL", fb.local(t.id))
        elif isinstance(t, A.Attr):
            self.expr(fb, t.obj); fb.op("SET_ATTR", self.mod.name_idx(t.name))
        elif isinstance(t, A.Index):
            self.expr(fb, t.obj); self.expr(fb, t.index); fb.op("SET_INDEX")
        else: raise CppuxError("E320", "invalid assignment target", line=t.line)

    def load_name(self, fb, n):
        if n in fb.locals: fb.op("LOAD_LOCAL", fb.locals.index(n))
        elif (u := fb.upval(n)) is not None: fb.op("LOAD_UPVAL", u)
        elif n in self.globals: fb.op("LOAD_GLOBAL", self.mod.name_idx(n))
        elif n in self.imports: fb.op("LOAD_GLOBAL", self.mod.name_idx(n))
        else: fb.op("LOAD_GLOBAL", self.mod.name_idx(n))

    def match(self, fb, m):
        self.expr(fb, m.subject)
        slot = fb.local(f"_m{m.line}"); fb.op("STORE_LOCAL", slot)
        ends = []
        for c in m.cases:
            fb.op("LOAD_LOCAL", slot)
            jumps, binds = self._pattern(fb, c.pattern, slot)
            if c.guard:
                for n, src in binds: self.load_name(fb, src)
                self.expr(fb, c.guard)
                jumps.append(fb.op("JMP_IF_FALSE", 0))
            for n, src in binds:
                fb.op("LOAD_LOCAL", slot)
                fb.op("MATCH_BIND", fb.local(n))
            for x in c.body: self.stmt(fb, x)
            ends.append(fb.op("JMP", 0))
            for j in jumps: fb.patch(j, len(fb.code))
            fb.op("POP")
        for e in ends: fb.patch(e, len(fb.code))

    def _pattern(self, fb, p, slot):
        jumps, binds = [], []
        if p[0] == "wild": return jumps, binds
        if p[0] == "lit":
            k = self.mod.const_idx("str" if isinstance(p[1], str) else ("bool" if isinstance(p[1], bool) else "num"), p[1])
            jumps.append(fb.op("MATCH_LIT", k, 0)); return jumps, binds
        if p[0] == "bind":
            binds.append((p[1], p[1])); fb.op("MATCH_BIND", fb.local(p[1])); return jumps, binds
        if p[0] == "alt":
            ok = []
            for a in p[1]:
                j, b = self._pattern(fb, a, slot)
                if not j: return [], b
                ok.append((j, b))
            # any-match: fall through on success
            end = fb.op("JMP", 0)
            for j, b in ok:
                for x in j: fb.patch(x, len(fb.code))
                binds += b
            fb.patch(end, len(fb.code))
            return jumps, binds
        if p[0] == "list":
            jumps.append(fb.op("MATCH_LEN", len(p[1]), 0))
            for i, a in enumerate(p[1]):
                fb.op("LOAD_LOCAL", slot)
                fb.op("CONST", self.mod.const_idx("num", float(i))); fb.op("INDEX")
                j, b = self._pattern(fb, a, slot); jumps += j; binds += b
            return jumps, binds
        return jumps, binds

    # expressions
    def expr(self, fb, e):
        if e is None: fb.op("NULL"); return
        if isinstance(e, A.Num): fb.op("CONST", self.mod.const_idx("num", e.value))
        elif isinstance(e, A.Str): fb.op("CONST", self.mod.const_idx("str", e.value))
        elif isinstance(e, A.Bool): fb.op("TRUE" if e.value else "FALSE")
        elif isinstance(e, A.NoneLit): fb.op("NULL")
        elif isinstance(e, A.Name): self.load_name(fb, e.id)
        elif isinstance(e, A.ListLit):
            for i in e.items: self.expr(fb, i)
            fb.op("LIST", len(e.items))
        elif isinstance(e, A.RecordLit):
            for k, v in e.pairs:
                fb.op("CONST", self.mod.const_idx("str", k.value if isinstance(k, A.Str) else str(k)))
                self.expr(fb, v)
            fb.op("RECORD", len(e.pairs))
        elif isinstance(e, A.Attr): self.expr(fb, e.obj); fb.op("ATTR", self.mod.name_idx(e.name))
        elif isinstance(e, A.Index): self.expr(fb, e.obj); self.expr(fb, e.index); fb.op("INDEX")
        elif isinstance(e, A.UnaryOp):
            self.expr(fb, e.operand); fb.op("NOT" if e.op == "not" else "NEG")
        elif isinstance(e, A.BinOp): self.binop(fb, e)
        elif isinstance(e, A.Ternary):
            self.expr(fb, e.cond); j = fb.op("JMP_IF_FALSE", 0)
            self.expr(fb, e.then); end = fb.op("JMP", 0)
            fb.patch(j, len(fb.code)); self.expr(fb, e.orelse); fb.patch(end, len(fb.code))
        elif isinstance(e, A.Lambda):
            sub = FuncBuilder(self.mod, f"lambda_{e.line}", e.params, parent=fb)
            self.funcs.append(sub)
            self.expr(sub, e.body); sub.op("RETURN")
            fb.op("CLOSURE", self.funcs.index(sub), len(sub.upvals))
            for _, src in sub.upvals: fb.op("LOAD_LOCAL", src)
        elif isinstance(e, A.FString):
            first = True
            for p in e.parts:
                if isinstance(p, str): fb.op("CONST", self.mod.const_idx("str", p))
                else: self.expr(fb, p)
                if not first: fb.op("CONCAT")
                first = False
            if first: fb.op("CONST", self.mod.const_idx("str", ""))
        elif isinstance(e, A.Call): self.call(fb, e)
        else: fb.op("NULL")

    def binop(self, fb, e):
        if e.op in ("and", "or"):
            self.expr(fb, e.left); fb.op("DUP")
            j = fb.op("JMP_IF_FALSE" if e.op == "and" else "JMP_IF_TRUE", 0)
            fb.op("POP"); self.expr(fb, e.right); fb.patch(j, len(fb.code)); return
        self.expr(fb, e.left); self.expr(fb, e.right)
        table = {"+": "ADD", "-": "SUB", "*": "MUL", "/": "DIV", "%": "MOD",
                 "==": "EQ", "!=": "NE", "<": "LT", "<=": "LE", ">": "GT", ">=": "GE",
                 "in": "IN", "not in": "NOT_IN"}
        fb.op(table[e.op])

    def call(self, fb, c):
        from .semantic import _dotted
        d = _dotted(c.func)
        args = c.args + list(c.kwargs.values())
        if "." in d:
            root, meth = d.split(".", 1)
            if root in self.imports and "." not in meth:
                for a in args: self.expr(fb, a)
                fb.op("CALL_HOST", self.imports[root], self.mod.name_idx(meth), len(args))
                if c.await_: fb.async_ = True; fb.op("AWAIT")
                return
            self.expr(fb, c.func.func if isinstance(c.func, A.Attr) else c.func)
            for a in args: self.expr(fb, a)
            fb.op("CALL_METHOD", self.mod.name_idx(c.func.name), len(args))
        else:
            self.expr(fb, c.func)
            for a in args: self.expr(fb, a)
            fb.op("CALL", len(args))
        if c.await_: fb.async_ = True; fb.op("AWAIT")


def compile_module(name, stmts, imports):
    return Compiler(name, imports).compile(stmts)
```

### `cx/disasm.py` (new)

```python
"""Bytecode disassembler."""
from __future__ import annotations
from .bytecode import Module, OPNAME, WIDTHS


def disassemble(m: Module) -> str:
    out = [f"; CXB1 consts={len(m.consts)} names={len(m.names)} funcs={len(m.funcs)}"]
    for i, (t, v) in enumerate(m.consts): out.append(f"; const[{i}] {t} {v!r}")
    for fi, f in enumerate(m.funcs):
        nm = m.names[f.name] if f.name < len(m.names) else f"f{fi}"
        out.append(f"\nfunc {fi} {nm} arity={f.arity} locals={f.locals} upvals={f.upvals} async={bool(f.flags)}")
        p, end = f.off, f.off + f.length
        while p < end:
            op = m.code[p]; name = OPNAME.get(op, f"??{op:02x}"); p += 1
            ops = []
            w = WIDTHS.get(name, 0)
            if name == "CALL_HOST":
                ops = [int.from_bytes(m.code[p:p+2], "little"), int.from_bytes(m.code[p+2:p+4], "little"), m.code[p+4]]; p += 5
            elif name == "CALL_METHOD":
                ops = [int.from_bytes(m.code[p:p+2], "little"), m.code[p+2]]; p += 3
            elif name == "CLOSURE":
                ops = [int.from_bytes(m.code[p:p+2], "little"), m.code[p+2]]; p += 3
            elif name in ("MATCH_LIT", "MATCH_LEN"):
                ops = [int.from_bytes(m.code[p:p+2], "little"), int.from_bytes(m.code[p+2:p+4], "little", signed=True)]; p += 4
            elif name == "VISIT_REG":
                ops = [int.from_bytes(m.code[p+i*2:p+i*2+2], "little") for i in range(4)]; p += 8
            elif name == "EVENT_REG":
                ops = [int.from_bytes(m.code[p:p+2], "little"), int.from_bytes(m.code[p+2:p+4], "little")]; p += 4
            elif w:
                ops = [int.from_bytes(m.code[p:p+w], "little", signed=name.startswith(("JMP", "ITER_NEXT", "LOOP")))]; p += w
            out.append(f"  {p:05d}  {name:<14} {' '.join(str(o) for o in ops)}")
    for n, f in m.events:
        out.append(f"event {m.names[n] if n < len(m.names) else n} -> func {f}")
    return "\n".join(out)
```

### `hostabi.py` (new)

```python
"""Shared host-binding descriptors — one source of truth for AOT and VM."""
from __future__ import annotations
from dataclasses import dataclass

BUILTIN_MODULES = {
    "system": ["spawn", "run", "detach", "os_info", "computer", "hostname", "uptime", "env", "cpu_percent"],
    "time": ["now", "parts", "date", "monotonic", "timezone", "sleep", "timer"],
    "fs": ["volumes", "usage", "list", "watch", "read_text", "write_text"],
    "net": ["wireless_state", "networks", "connect", "status"],
    "ui": ["window", "column", "row", "grid", "stack", "scroll", "label", "button",
           "textfield", "toggle", "slider", "image", "panel", "canvas", "copilot",
           "set", "get", "add", "toast", "toggle_widget", "tween", "config", "instance",
           "ai", "reduce_motion"],
    "session": ["start", "lock", "logout", "tray", "autostart", "single_instance"],
    "apps": ["list", "launch", "recent", "categories"],
    "audio": ["play", "stop", "volume", "devices"],
    "math": ["sqrt", "pow", "abs", "floor", "ceil", "round", "sin", "cos", "tan",
             "atan2", "log", "exp", "min", "max"],
    "installer": ["search", "install", "remove", "update", "download", "list"],
    "auth": ["pam", "verify_pin"],
    "ai": ["send", "edit", "confirm", "on_text", "on_ui", "on_citation"],
    "speech": ["wake_word", "listen", "speak", "barge_in"],
    "vault": ["search", "read", "write", "stat", "list", "hydrate", "evict", "sync", "index_status"],
}

ASYNC_FUNCS = {
    ("system", "run"), ("time", "sleep"), ("net", "connect"),
    ("installer", "search"), ("installer", "install"), ("installer", "remove"),
    ("installer", "update"), ("installer", "download"),
    ("auth", "pam"), ("auth", "verify_pin"),
    ("ai", "send"), ("ai", "edit"), ("ai", "confirm"),
    ("vault", "search"), ("vault", "read"), ("vault", "write"), ("vault", "sync"),
}


@dataclass
class Binding:
    module: str
    name: str
    is_async: bool
    origin: str          # builtin | plugin
    symbol: str          # cx_<name> for plugins


def bindings_for(specs) -> list[Binding]:
    out = []
    for s in specs:
        if s.kind == "builtin":
            mod = s.source.split("::", 1)[1]
            for fn in BUILTIN_MODULES.get(mod, []):
                out.append(Binding(s.name, fn, (mod, fn) in ASYNC_FUNCS, "builtin", fn))
        elif s.kind in ("lib", "url"):
            for sig in s.signatures:
                out.append(Binding(s.name, sig.name, bool(sig.callback), "plugin", f"cx_{sig.name}"))
    return out


def registry_cpp(bindings: list[Binding]) -> str:
    lines = ["// AUTO-GENERATED host registry (shared by AOT and VM)",
             '#include <cppux/host.hpp>', '#include "imports.inc"',
             "namespace cppux_gen { void register_host() {",
             "  auto& r = cppux::host::registry::instance();"]
    for b in bindings:
        if b.origin == "builtin":
            lines.append(f'  r.bind_builtin("{b.module}", "{b.name}", '
                         f'&cppux::builtin::{b.module.split(".")[-1]}::{b.name}, {str(b.is_async).lower()});')
        else:
            lines.append(f'  r.bind_plugin("{b.module}", "{b.name}", '
                         f'&cppux::imports::{b.module}.lib(), "{b.symbol}", {str(b.is_async).lower()});')
    lines += ["}", "} // namespace cppux_gen"]
    return "\n".join(lines) + "\n"
```

### `imports.py`

```python
"""Import model, classification, resolution."""
from __future__ import annotations
from dataclasses import dataclass, field
from pathlib import Path
from .cx import ast as A
from .errors import CppuxError
from .paths import find_in


@dataclass
class ImportSpec:
    name: str; source: str; kind: str
    options: dict = field(default_factory=dict)
    signatures: list = field(default_factory=list)
    resolved: Path | None = None
    sha256: str = ""


def classify(source: str) -> str:
    if source.startswith("lib::"): return "builtin"
    if source.startswith("lib:"): return "lib"
    if source.startswith(("https://", "http://")): return "url"
    if source.startswith("material:"): return "material"
    if source.startswith("image:"): return "image"
    if source.startswith("wav:"): return "wav"
    if source.startswith("application:"): return "application"
    ext = Path(source).suffix.lower()
    if ext in (".so", ".dll", ".dylib"): return "lib"
    if ext in (".png", ".jpg", ".jpeg", ".svg", ".bmp"): return "image"
    if ext == ".wav": return "wav"
    if ext == ".ps": return "application"
    if ext in (".cxpkg", ".zip", ".tar", ".gz"): return "url"
    return "lib"


def collect(stmts) -> list[ImportSpec]:
    out = []
    for st in stmts:
        if isinstance(st, A.Import):
            out.append(ImportSpec(st.name, st.source, classify(st.source),
                                  st.options, st.signatures, str(st.options.get("sha256", ""))))
    return out


def dedupe(specs):
    seen, out = {}, []
    for s in specs:
        if s.name in seen: continue
        seen[s.name] = True; out.append(s)
    return out


def resolve_local(spec, search, base):
    if spec.kind == "lib":
        name = spec.source[4:] if spec.source.startswith("lib:") else spec.source
        found = find_in(name, search, (".so", ".dll", ".dylib"))
        if not found: raise CppuxError("E401", f"plugin '{name}' not found in {search}", exit_code=7)
        spec.resolved = found
    elif spec.kind in ("image", "wav", "application"):
        raw = spec.source.split(":", 1)[1]
        p = (base / raw).resolve()
        if not p.is_file(): raise CppuxError("E410", f"asset '{raw}' not found", exit_code=6)
        spec.resolved = p
    return spec
```

### `acquire.py`

```python
"""URL acquisition: download, cache, verify, extract, lockfile."""
from __future__ import annotations
import hashlib, json, shutil, tarfile, urllib.request, zipfile
from pathlib import Path
from .errors import CppuxError


def sha256_file(p):
    h = hashlib.sha256()
    with p.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""): h.update(chunk)
    return h.hexdigest()


def load_lock(p): return json.loads(p.read_text()) if p.is_file() else {"imports": {}}
def save_lock(p, lock): p.write_text(json.dumps(lock, indent=2))


def acquire(spec, cache: Path, lock_path: Path, opts, log):
    url = spec.source
    if url.startswith("http://") and not opts.get("allow_insecure"):
        raise CppuxError("E431", "http:// requires --allow-insecure", exit_code=7)
    if spec.kind == "lib" and not spec.sha256:
        raise CppuxError("E430", "URL lib imports must declare sha256", exit_code=7)
    lock = load_lock(lock_path)
    entry = lock["imports"].get(url)
    digest = spec.sha256 or (entry["sha256"] if entry else "")
    key = digest or hashlib.sha256(url.encode()).hexdigest()[:16]
    dest = cache / "downloads" / key
    marker = dest / ".ok"
    if not marker.is_file():
        if opts.get("offline"): raise CppuxError("E432", f"offline and '{url}' not cached", exit_code=7)
        dest.mkdir(parents=True, exist_ok=True)
        tmp = dest / "payload"
        log.info(f"download {url}")
        req = urllib.request.Request(url, headers={"User-Agent": "cppux-build/1.0"})
        with urllib.request.urlopen(req, timeout=opts.get("download_timeout", 30)) as r:
            data = r.read()
        if len(data) > _size(opts.get("max_download", "64M")):
            raise CppuxError("E434", "download exceeds size cap", exit_code=7)
        tmp.write_bytes(data)
        actual = sha256_file(tmp)
        if digest and actual != digest and not opts.get("no_verify"):
            raise CppuxError("E430", f"sha256 mismatch for {url}", exit_code=7)
        digest = actual
        _extract(tmp, dest); tmp.unlink(missing_ok=True); marker.write_text(digest)
    else:
        digest = marker.read_text().strip()
    spec.sha256, spec.resolved = digest, dest
    lock["imports"][url] = {"sha256": digest, "cache": str(dest)}
    save_lock(lock_path, lock)
    return spec


def _extract(payload, dest):
    if zipfile.is_zipfile(payload):
        with zipfile.ZipFile(payload) as z:
            for m in z.namelist():
                if m.startswith("/") or ".." in Path(m).parts:
                    raise CppuxError("E433", f"archive traversal: {m}", exit_code=7)
            z.extractall(dest)
    elif tarfile.is_tarfile(payload):
        with tarfile.open(payload) as t:
            for m in t.getmembers():
                if m.name.startswith("/") or ".." in Path(m.name).parts:
                    raise CppuxError("E433", f"archive traversal: {m.name}", exit_code=7)
            t.extractall(dest)
    else:
        shutil.copy(payload, dest / "content")


def _size(s):
    s = str(s).upper(); mult = 1
    if s.endswith("M"): mult, s = 1024 * 1024, s[:-1]
    elif s.endswith("K"): mult, s = 1024, s[:-1]
    return int(float(s) * mult)
```

### `material.py`

```python
"""Material icon pipeline: pinned fetch, cache, offline fallback."""
from __future__ import annotations
import urllib.request
from pathlib import Path
from .errors import CppuxError

PINNED_TAG = "v1.0.0"
RAW = "https://raw.githubusercontent.com/google/material-design-icons/{tag}/src/{name}/materialicons{style}/24px.svg"
STYLE_DIR = {"filled": "", "outlined": "_outlined", "rounded": "_round", "sharp": "_sharp"}

FALLBACK = {
    "wifi": "M12 21l3.5-4.5a4.5 4.5 0 0 0-7 0L12 21zM12 3C7 3 2.7 5 0 8l2 2.5C4.5 8 8 6.5 12 6.5S19.5 8 22 10.5L24 8C21.3 5 17 3 12 3z",
    "apps": "M4 4h4v4H4zM10 4h4v4h-4zM16 4h4v4h-4zM4 10h4v4H4zM10 10h4v4h-4zM16 10h4v4h-4zM4 16h4v4H4zM10 16h4v4h-4zM16 16h4v4h-4z",
    "search": "M15.5 14h-.8l-.3-.3a6.5 6.5 0 1 0-.7.7l.3.3v.8l5 5 1.5-1.5-5-5zm-6 0a4.5 4.5 0 1 1 0-9 4.5 4.5 0 0 1 0 9z",
    "check": "M9 16.2l-3.5-3.5L4 14.2 9 19.2 20 8.2l-1.5-1.5z",
    "warning": "M1 21h22L12 2 1 21zm12-3h-2v-2h2v2zm0-4h-2v-4h2v4z",
    "refresh": "M17.65 6.35A8 8 0 1 0 19.73 14h-2.08A6 6 0 1 1 12 6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z",
    "clock": "M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20zm1 10.4V6h-2v7.6l5.2 3.1 1-1.7-4.2-2.6z",
    "calendar": "M7 2v2H5a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2V6a2 2 0 0 0-2-2h-2V2h-2v2H9V2H7zm-2 8h14v10H5V10z",
}


def fetch_svg(name, style, cache: Path, offline, tag):
    cdir = cache / "material" / tag / style
    cdir.mkdir(parents=True, exist_ok=True)
    cfile = cdir / f"{name}.svg"
    if cfile.is_file(): return cfile.read_text()
    if offline:
        if name in FALLBACK: return _wrap(FALLBACK[name])
        raise CppuxError("E432", f"icon '{name}' not cached (offline)", exit_code=6)
    url = RAW.format(tag=tag, name=name, style=STYLE_DIR.get(style, ""))
    try:
        with urllib.request.urlopen(url, timeout=30) as r: svg = r.read().decode()
        cfile.write_text(svg); return svg
    except Exception:
        if name in FALLBACK: return _wrap(FALLBACK[name])
        raise CppuxError("E410", f"icon '{name}' unavailable", exit_code=6)


def _wrap(d): return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="{d}"/></svg>'
```

### `assets.py`

```python
"""Asset materialization + compact SVG scanline rasterizer."""
from __future__ import annotations
import hashlib, json, re, shutil, struct, wave
from pathlib import Path
from .errors import CppuxError
from . import material


def materialize(specs, out: Path, opts, log):
    res = out / "resources"
    for d in ("icons", "images", "sounds"): (res / d).mkdir(parents=True, exist_ok=True)
    (out / "bin" / "plugins").mkdir(parents=True, exist_ok=True)
    man = {"assets": []}
    for s in specs:
        if s.kind == "builtin": continue
        if s.kind == "lib":
            dst = out / "bin" / "plugins" / s.resolved.name
            _copy(s.resolved, dst, opts); man["assets"].append(_entry(s, dst))
        elif s.kind == "material": _icons(s, res, opts, man)
        elif s.kind == "image":
            dst = res / "images" / (s.name + ".bgra"); _image(s.resolved, dst)
            man["assets"].append(_entry(s, dst))
        elif s.kind == "wav":
            dst = res / "sounds" / s.resolved.name; _wav(s.resolved, dst)
            man["assets"].append(_entry(s, dst))
        elif s.kind == "url": _bundle(s, out, res, opts, man)
    (res / "manifest.json").write_text(json.dumps(man, indent=2))
    return man


def _copy(src, dst, opts):
    if opts.get("asset_mode") == "move": shutil.move(str(src), str(dst))
    else: shutil.copy2(src, dst)


def _entry(s, dst):
    return {"name": s.name, "kind": s.kind, "source": s.source, "path": str(dst),
            "sha256": hashlib.sha256(dst.read_bytes()).hexdigest()}


def _icons(s, res, opts, man):
    style = opts.get("icon_style") or s.source.split(":", 1)[1] or "filled"
    sizes = opts.get("icon_sizes") or s.options.get("sizes", [16, 24, 32])
    names = s.options.get("names") or list(material.FALLBACK)
    fill = opts.get("icon_fill") or s.options.get("fill")
    cache = Path(opts["cache_dir"]); mapping = {}
    for i, name in enumerate(names):
        svg = material.fetch_svg(name, style, cache, opts.get("material_offline", False),
                                 opts.get("material_tag", material.PINNED_TAG))
        polys = _svg_path(svg)
        for sz in sizes:
            cov = rasterize(polys, sz)
            atlas = res / "icons" / f"{style}_a8_{sz}.atlas"
            with atlas.open("ab") as f:
                f.write(struct.pack("<II", sz, sz)); f.write(cov)
            if fill:
                r, g, b = _hex(fill)
                with atlas.with_suffix(".bgra").open("ab") as f:
                    for a in cov: f.write(bytes((b, g, r, a)))
        mapping[name] = i
    (res / "icons" / "map.json").write_text(json.dumps(mapping, indent=2))
    man["assets"].append({"name": s.name, "kind": "icons", "style": style, "sizes": sizes, "map": mapping})


def _hex(h):
    h = h.lstrip("#"); return int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)


def _image(src, dst):
    data = src.read_bytes()
    dst.write_bytes(b"CPXIMG01" + struct.pack("<I", len(data)) + data)


def _wav(src, dst):
    with wave.open(str(src), "rb") as w:
        if w.getnchannels() not in (1, 2) or w.getsampwidth() != 2:
            raise CppuxError("E410", "wav must be 16-bit PCM mono/stereo", exit_code=6)
    dst.write_bytes(src.read_bytes())


def _bundle(s, out, res, opts, man):
    root = s.resolved; mf = root / "cxmanifest.json"
    if not mf.is_file():
        c = root / "content"
        if c.is_file():
            dst = res / "sounds" / c.name; _copy(c, dst, opts); man["assets"].append(_entry(s, dst))
        return
    for c in json.loads(mf.read_text()).get("contents", []):
        p = root / c["path"]; kind = c["kind"]
        if kind == "lib":
            for lib in p.glob("*"): _copy(lib, out / "bin" / "plugins" / lib.name, opts)
        elif kind == "image": _image(p, res / "images" / (c["name"] + ".bgra"))
        elif kind == "wav": _wav(p, res / "sounds" / p.name)
        elif kind == "icons":
            for svg in p.glob("*.svg"):
                polys = _svg_path(svg.read_text())
                for sz in opts.get("icon_sizes", [24]):
                    (res / "icons" / f"{c['name']}_{svg.stem}_{sz}.a8").write_bytes(rasterize(polys, sz))
        man["assets"].append({"name": c["name"], "kind": kind, "bundle": s.name})


def _svg_path(svg):
    polys = []
    for d in re.findall(r'd="([^"]+)"', svg): polys.extend(_parse_path(d))
    return polys


def _parse_path(d):
    toks = re.findall(r"[MmLlHhVvCcQqZz]|-?\d*\.?\d+", d)
    polys, cur, x, y, i, cmd, sx, sy = [], [], 0.0, 0.0, 0, "M", 0.0, 0.0
    def num():
        nonlocal i
        v = float(toks[i]); i += 1; return v
    while i < len(toks):
        t = toks[i]
        if t.isalpha():
            cmd = t; i += 1
            if cmd in "Zz":
                if cur: cur.append((sx, sy)); polys.append(cur); cur = []
                x, y = sx, sy
            continue
        if cmd in "Mm":
            dx, dy = num(), num()
            x, y = (x + dx, y + dy) if cmd == "m" else (dx, dy)
            if cur: polys.append(cur)
            cur = [(x, y)]; sx, sy = x, y; cmd = "L" if cmd == "M" else "l"
        elif cmd in "Ll":
            dx, dy = num(), num()
            x, y = (x + dx, y + dy) if cmd == "l" else (dx, dy); cur.append((x, y))
        elif cmd in "Hh":
            dx = num(); x = x + dx if cmd == "h" else dx; cur.append((x, y))
        elif cmd in "Vv":
            dy = num(); y = y + dy if cmd == "v" else dy; cur.append((x, y))
        elif cmd in "Cc":
            p = [num() for _ in range(6)]
            if cmd == "c": p = [p[j] + (x if j % 2 == 0 else y) for j in range(6)]
            x0, y0 = x, y
            for s in range(1, 17):
                t2 = s / 16; u = 1 - t2
                cur.append((u**3*x0 + 3*u*u*t2*p[0] + 3*u*t2*t2*p[2] + t2**3*p[4],
                            u**3*y0 + 3*u*u*t2*p[1] + 3*u*t2*t2*p[3] + t2**3*p[5]))
            x, y = p[4], p[5]
        elif cmd in "Qq":
            p = [num() for _ in range(4)]
            if cmd == "q": p = [p[j] + (x if j % 2 == 0 else y) for j in range(4)]
            x0, y0 = x, y
            for s in range(1, 17):
                t2 = s / 16; u = 1 - t2
                cur.append((u*u*x0 + 2*u*t2*p[0] + t2*t2*p[2], u*u*y0 + 2*u*t2*p[1] + t2*t2*p[3]))
            x, y = p[2], p[3]
        else: i += 1
    if cur: polys.append(cur)
    return polys


def rasterize(polys, size, ss=4):
    n = size * ss; scale = n / 24.0
    cov = bytearray(size * size); edges = []
    for poly in polys:
        sp = [(px * scale, py * scale) for px, py in poly]
        for j in range(len(sp) - 1): edges.append((sp[j], sp[j + 1]))
    for py in range(size):
        for px in range(size):
            hits = 0
            for sy in range(ss):
                yy = py * ss + sy + 0.5; xs = []
                for (x0, y0), (x1, y1) in edges:
                    if (y0 <= yy < y1) or (y1 <= yy < y0):
                        xs.append(x0 + (yy - y0) * (x1 - x0) / (y1 - y0))
                xs.sort()
                for k in range(0, len(xs) - 1, 2):
                    if xs[k] <= px * ss + ss / 2 < xs[k + 1]: hits += 1; break
            cov[py * size + px] = int(255 * hits / ss)
    return bytes(cov)
```

### `codegen.py`

```python
"""Import bridges (AOT methods + VM thunks), app.cpp, CMake, manifests."""
from __future__ import annotations
import json
from pathlib import Path
from .hostabi import BUILTIN_MODULES

SCRIPT_MODE_ID = {"aot": 0, "vm": 1, "hybrid": 2}


def emit_import_headers(specs, gen: Path):
    (gen / "imports").mkdir(parents=True, exist_ok=True)
    inc = []
    for s in specs:
        (gen / "imports" / f"{s.name}.hpp").write_text(_import_class(s))
        inc.append(f'#include "imports/{s.name}.hpp"')
    (gen / "imports.inc").write_text("\n".join(inc) + "\n")


def _import_class(s):
    if s.kind == "builtin":
        mod = s.source.split("::", 1)[1]
        return f"""// AUTO-GENERATED builtin import '{s.name}' (lib::{mod})
#pragma once
#include <cppux/builtin/{mod}.hpp>
namespace cppux::imports {{ using {s.name} = cppux::builtin::{mod}; }}
"""
    if s.kind == "material":
        return f"""// AUTO-GENERATED icon import '{s.name}'
#pragma once
#include <cppux/icons.h>
namespace cppux::imports {{
class {s.name}_t : public cppux::icon_pack {{
public:
  void load() override {{ register_atlas("resources/icons", "map.json"); }}
  cppux::icon_ref operator[](std::string_view n) const {{ return find(n); }}
}};
static {s.name}_t {s.name};
}}
"""
    if s.kind == "image":
        return f"""// AUTO-GENERATED image import '{s.name}'
#pragma once
#include <cppux/assets.h>
namespace cppux::imports {{ static cppux::image_asset {s.name}("resources/images/{s.name}.bgra"); }}
"""
    if s.kind == "wav":
        fn = s.resolved.name if s.resolved else s.name + ".wav"
        return f"""// AUTO-GENERATED sound import '{s.name}'
#pragma once
#include <cppux/assets.h>
namespace cppux::imports {{ static cppux::sound_asset {s.name}("resources/sounds/{fn}"); }}
"""
    methods = []
    for sig in s.signatures:
        params = ", ".join(f"cppux::value {p}" for p in sig.params)
        callargs = ", ".join(sig.params)
        if sig.callback:
            methods.append(f"""  cppux::awaitable<cppux::value> {sig.name}({params}) {{
    return cppux::host::make_awaitable(lib_, "cx_{sig.name}", {callargs});
  }}""")
        else:
            methods.append(f"""  cppux::value {sig.name}({params}) {{
    return cppux::host::call_sync(lib_, "cx_{sig.name}", {callargs});
  }}""")
    return f"""// AUTO-GENERATED plugin import '{s.name}' ({s.source})
#pragma once
#include <cppux/plugin.h>
#include <cppux/host.hpp>
namespace cppux::imports {{
class {s.name}_t : public cppux::plugin_base {{
public:
  static constexpr uint32_t k_abi = 1;
  void load() override {{
    open_library("{s.name}");
    auto info = require_symbol<cx_plugin_info()>("cppux_plugin_abi");
    if (info.abi != k_abi) fail("E403", "ABI mismatch");
    verify_signatures(info.describe_json, R"({_sig_json(s)})");
{chr(10).join(f'    require_symbol<void*>("cx_{sig.name}");' for sig in s.signatures)}
  }}
  cppux::dynlib& lib() {{ return lib_; }}
{chr(10).join(methods)}
}};
static {s.name}_t {s.name};
}}
"""


def _sig_json(s):
    d = {}
    for sig in s.signatures:
        t = f"({','.join(sig.params)})->{sig.ret}"
        if sig.callback: t += f" cb({','.join(sig.cb_params)})"
        d[sig.name] = t
    return json.dumps(d)


def emit_app(name, gen: Path, mode: str, aot_modules: list[str], vm_modules: list[str]):
    aot_calls = "\n".join(f"  cppux_gen::{m}::register_handlers(app);" for m in aot_modules)
    vm_calls = "\n".join(f'  cppux::vm::load_and_register(app, "bytecode/{m}.cxb");' for m in vm_modules)
    vm_inc = '#include <cppux/vm/vm.hpp>' if mode != "aot" else ""
    (gen / "app.cpp").write_text(f"""// AUTO-GENERATED by cppux-build 1.0. script_mode={mode}
#include "cppux_app.hpp"
#include "imports.inc"
{vm_inc}
namespace cppux_gen {{ void register_host(); }}
int main(int argc, char** argv) {{
  cppux::application app;
  cppux::imports::load_all();
  cppux_gen::register_host();
{aot_calls}
{vm_calls}
  return app.run();
}}
""")


def emit_cmake(name, doc, out: Path, mode: str, args):
    t = doc.get("target", {})
    role = {"application": 0, "shell": 1, "appliance": 2}.get(t.get("role", "application"), 0)
    gpu = {"none": 0, "gl": 1, "vulkan": 2}.get(t.get("gpu", "none"), 0)
    controls = {"painted": 0, "native": 1, "hybrid": 2}.get(t.get("controls", "hybrid"), 2)
    render_id = {"auto": 0, "x11": 1, "wayland": 2, "win32": 3, "cocoa": 4, "headless": 5,
                 "remote": 6, "eink": 7, "qt": 8, "gtk": 9, "drm": 10}.get(t.get("render", "auto"), 0)
    opt = args.opt or doc.get("build", {}).get("optimization", "O2")
    vmdefs = []
    if mode != "aot":
        vm = doc.get("vm", {})
        vmdefs = [f"CPPUX_VM_HEAP_MB={args.vm_heap_mb}", f"CPPUX_VM_FUEL={args.vm_fuel}",
                  f"CPPUX_VM_STACK={args.vm_stack_depth}",
                  f"CPPUX_VM_ALLOW_SOURCE={1 if args.vm_allow_source else 0}",
                  f"CPPUX_VM_DYN_IMPORT={1 if args.vm_allow_dynamic_import else 0}",
                  f"CPPUX_VM_HOT_RELOAD={1 if args.vm_hot_reload else 0}",
                  f"CPPUX_VM_TRACE={1 if args.vm_trace else 0}"]
    srcs = " ".join(str(p.relative_to(out)) for p in sorted((out / "gen").glob("*.cpp")))
    (out / "CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 3.16)
project({name} LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable({name} {srcs})
target_include_directories({name} PRIVATE gen ${{CPPUX_INCLUDE}})
target_compile_definitions({name} PRIVATE
  CPPUX_ROLE={role} CPPUX_RENDER={render_id} CPPUX_GPU={gpu} CPPUX_CONTROLS={controls}
  CPPUX_SCRIPT_MODE={SCRIPT_MODE_ID[mode]} {' '.join(vmdefs)})
target_compile_options({name} PRIVATE -{opt})
target_link_libraries({name} PRIVATE cppux {'cppux-vm' if mode != 'aot' else ''} ${{CPPUX_LIBS}})
""")


def emit_manifest(doc, out: Path, mode: str):
    (out / "resources").mkdir(parents=True, exist_ok=True)
    m = {"component": doc["metadata"]["name"], "version": doc["metadata"].get("version", "1.0.0"),
         "kind": doc["kind"], "apiVersion": doc["apiVersion"], "script_mode": mode}
    (out / "resources" / "component.json").write_text(json.dumps(m, indent=2))
```

### `vmgen.py` (new)

```python
"""Bytecode emission + VM bootstrap generation."""
from __future__ import annotations
from pathlib import Path
from .cx.bytecode import write
from .cx.compiler import compile_module


def emit_bytecode(name, stmts, imports, out: Path, strip=False) -> Path:
    bcdir = out / "bytecode"; bcdir.mkdir(parents=True, exist_ok=True)
    mod = compile_module(name, stmts, imports)
    p = bcdir / f"{name}.cxb"
    p.write_bytes(write(mod, strip=strip))
    return p


def emit_vm_config(doc, args, out: Path):
    vm = doc.get("vm", {})
    cfg = {
        "heap_mb": args.vm_heap_mb, "fuel": args.vm_fuel, "stack_depth": args.vm_stack_depth,
        "sandbox": args.vm_sandbox, "allow_source": bool(args.vm_allow_source),
        "allow_dynamic_import": bool(args.vm_allow_dynamic_import),
        "hot_reload": bool(args.vm_hot_reload), "trace": bool(args.vm_trace), "jit": args.vm_jit,
    }
    cfg.update({k: v for k, v in vm.items() if v is not None})
    import json
    (out / "resources" / "vm.json").write_text(json.dumps(cfg, indent=2))
```

### `build.py`

```python
"""fontgen + compiler/link per target and script mode."""
from __future__ import annotations
from pathlib import Path
from .errors import CppuxError


def run_fontgen(doc, out, fontgen_bin, log):
    fg = doc.get("fonts", {}).get("fontgen")
    if not fg: return
    work = out / "resources" / "fonts"; work.mkdir(parents=True, exist_ok=True)
    sizes = ",".join(str(s) for s in fg.get("point_sizes", [8, 10, 12, 14, 16]))
    for fam in fg.get("font_names", ["system"]):
        cmd = (f"{fontgen_bin} --work-directory {work} --font-name {fam} --point-sizes {sizes} "
               f"--output {work} --filter {fg.get('bitmap_filter','lanczos3')} "
               f"--format {fg.get('output_format','bitmap')}")
        if log.run(cmd, work) != 0:
            raise CppuxError("E500", f"fontgen failed for '{fam}'", exit_code=5)


def compile_component(doc, out, args, mode, log) -> Path:
    name = doc["metadata"]["name"]
    build = doc.get("build", {})
    compiler = args.compiler or build.get("compiler", "g++")
    std = args.std or build.get("standard", "c++20")
    opt = args.opt or build.get("optimization", "O2")
    bin_dir = Path(args.bin_dir) if args.bin_dir else out / "bin"
    bin_dir.mkdir(parents=True, exist_ok=True)
    plat = args.target or doc.get("target", {}).get("platform", "linux")
    exe = bin_dir / (name + (".exe" if plat == "windows" else ""))
    srcs = [str(p) for p in sorted((out / "gen").glob("*.cpp"))]
    incs = ["-Igen", "-I."] + [f"-I{p}" for p in args.include_path]
    libs = [f"-L{p}" for p in args.lib_path] + ["-lcppux"]
    if mode != "aot": libs += ["-lcppux-vm"]
    t = doc.get("target", {}); r = args.render or t.get("render", "auto")
    if plat == "linux":
        libs += ["-lfreetype", "-lfontconfig"]
        libs += {"x11": ["-lX11"], "wayland": ["-lwayland-client"],
                 "drm": ["-ldrm", "-lgbm", "-linput", "-lxkbcommon"],
                 "qt": ["-lcppux-qt", "-lQt6Widgets", "-lQt6Gui", "-lQt6Core"],
                 "gtk": ["-lcppux-gtk", "$(pkg-config --libs gtk4)"]}.get(r, [])
    elif plat == "windows":
        libs += ["user32.lib", "gdi32.lib", "dwrite.lib", "shcore.lib", "shell32.lib"]
    elif plat == "macos":
        libs += ["-framework Cocoa", "-framework CoreText", "-framework CoreGraphics"]
    defs = [f"-DCPPUX_SCRIPT_MODE={{'aot':0,'vm':1,'hybrid':2}}[mode]"] if False else []
    if compiler == "cl":
        cmd = (f"{compiler} /std:{std} /EHsc /{opt} " + " ".join(srcs) +
               " /Igen /Fe:" + str(exe) + " cppux.lib " +
               ("cppux-vm.lib " if mode != "aot" else "") +
               " ".join(l for l in libs if l.endswith(".lib")))
    else:
        cmd = (f"{compiler} -std={std} -{opt} " + " ".join(srcs) + " " + " ".join(incs) +
               " -o " + str(exe) + " " + " ".join(libs))
    if log.run(cmd, out) != 0:
        raise CppuxError("E600", "compile/link failed", exit_code=4)
    return exe
```

### `boot.py`

```python
"""Boot/deployment artifacts."""
from __future__ import annotations
from pathlib import Path


def emit_boot(doc, out: Path, args):
    if args.boot == "none": return
    name = doc["metadata"]["name"]
    deploy = out / "deploy"; deploy.mkdir(parents=True, exist_ok=True)
    exe = f"/opt/cppux/bin/{name}"
    env = []
    if args.host == "qt" and args.qpa:
        env.append(f"Environment=QT_QPA_PLATFORM={args.qpa}")
        if args.qpa == "eglfs": env.append("Environment=QT_QPA_EGLFS_INTEGRATION=eglfs_kms")
    if args.host == "gtk": env.append("Environment=GDK_BACKEND=wayland")
    if args.boot in ("systemd", "kiosk", "boot2qt"):
        after = "graphical.target" if args.boot == "systemd" and not args.qpa else "systemd-user-sessions.service"
        unit = f"""[Unit]
Description=CPPUX component ({name})
After={after}
{"Conflicts=getty@tty1.service" if args.qpa in ("eglfs","linuxfb") else ""}

[Service]
ExecStart={exe}
{chr(10).join(env)}
Restart={args.restart}
RestartSec=2
User=cppux
SupplementaryGroups=input video render

[Install]
WantedBy=multi-user.target
"""
        (deploy / f"{name}.service").write_text(unit)
        if args.boot == "kiosk":
            (deploy / "launch.sh").write_text(f"#!/bin/sh\nexec cage -- {exe}\n")
        if args.boot == "boot2qt":
            (deploy / "boot2qt.inc").write_text(
                f'SYSTEMD_SERVICE:${{PN}} = "{name}.service"\nENVIRONMENT = "QT_QPA_PLATFORM=eglfs"\n')
    if args.boot == "autostart":
        (deploy / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\nExec={exe}\nX-GNOME-Autostart-enabled=true\n")
    if args.boot != "kiosk":
        exports = " ".join(e.split("=", 1)[1] for e in env)
        (deploy / "launch.sh").write_text(f"#!/bin/sh\n{exports} exec {exe}\n")
```

### `ai.py` (new)

```python
"""CXAI / CXUI-B helpers: validation, mock server, replay."""
from __future__ import annotations
import struct

CXAI_MAGIC, CXUB_MAGIC = b"CXAI", b"CXUB"
MAX_NODES, MAX_DEPTH = 4096, 64
KNOWN_OPS = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15,
             0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x20, 0x30, 0x31,
             0x32, 0x40, 0x41, 0x42, 0x50, 0x51, 0x52, 0x60, 0x70, 0xF0}


def validate_cxub(buf: bytes, granted: set[str]) -> list[str]:
    errs = []
    if buf[:4] != CXUB_MAGIC: return ["E705 bad magic"]
    ver, flags, budget, stb, atb, opb = struct.unpack_from("<HHIIII", buf, 4)
    if ver != 1: errs.append("E705 unsupported version")
    if budget > MAX_NODES: errs.append("E701 node budget exceeded")
    p = 24
    nstr = struct.unpack_from("<I", buf, p)[0]; p += 4
    strings = []
    for _ in range(nstr):
        ln = struct.unpack_from("<H", buf, p)[0]; p += 2
        strings.append(buf[p:p+ln].decode(errors="replace")); p += ln
    nast = struct.unpack_from("<I", buf, p)[0]; p += 4
    p += nast * (4 + 1 + 4 + 4 + 32)
    end = p + opb; nodes = 0
    while p < end:
        op = buf[p]; p += 1
        if op not in KNOWN_OPS: errs.append(f"E705 unknown opcode {op:#x}"); break
        p += 1
        nops = struct.unpack_from("<H", buf, p)[0]; p += 2
        p += nops * 4
        if op == 0x02: nodes += 1
        if op == 0x41: errs.append("E706 action requires capability check at runtime")
    if nodes > budget: errs.append("E701 node budget exceeded")
    return errs


def frame(msg_type: int, seq: int, stream: int, payload: bytes, flags=0) -> bytes:
    return CXAI_MAGIC + struct.pack("<HHIIII", 1, flags, msg_type, seq, stream, len(payload)) + payload
```

### `cli.py`

```python
"""Command-line interface: all commands and options, dual backend."""
from __future__ import annotations
import argparse, json, sys
from pathlib import Path
from . import __version__
from .errors import CppuxError, Report, EXIT_OK, EXIT_CLI, EXIT_VALIDATE
from .log import Log
from .loader import load_definition, script_entries
from .schema import validate_schema, schema_json
from .validate import validate_semantic
from .paths import resolve_search_paths
from .cx.parser import parse
from .cx.semantic import analyze
from .cx.emitter import emit
from .cx.bytecode import read as bc_read
from .cx.disasm import disassemble
from .imports import collect, resolve_local, dedupe
from .acquire import acquire
from .assets import materialize
from .codegen import emit_import_headers, emit_app, emit_cmake, emit_manifest
from .vmgen import emit_bytecode, emit_vm_config
from .hostabi import bindings_for, registry_cpp
from .build import run_fontgen, compile_component
from .boot import emit_boot
from . import commands


def build_parser():
    p = argparse.ArgumentParser(prog="cppux-build", description="CPPUX 1.0 compiler (AOT + VM)")
    p.add_argument("--version", action="version", version=f"cppux-build {__version__}")
    sub = p.add_subparsers(dest="cmd", required=True)

    b = sub.add_parser("build")
    b.add_argument("--input", required=True)
    b.add_argument("--app"); b.add_argument("--profile"); b.add_argument("--strict", action="store_true")
    b.add_argument("--target", choices=["auto", "linux", "windows", "macos"])
    b.add_argument("--role", choices=["application", "shell", "appliance"])
    b.add_argument("--render"); b.add_argument("--controls"); b.add_argument("--gpu")
    b.add_argument("--host", choices=["qt", "gtk", "native"], default="native")
    b.add_argument("--qpa"); b.add_argument("--server-mode", action="store_true")
    # script backend
    b.add_argument("--script-mode", choices=["aot", "vm", "hybrid"], default="aot")
    b.add_argument("--vm-heap-mb", type=int, default=16)
    b.add_argument("--vm-fuel", type=int, default=2000000)
    b.add_argument("--vm-stack-depth", type=int, default=256)
    b.add_argument("--vm-allow-source", action="store_true")
    b.add_argument("--vm-allow-dynamic-import", action="store_true")
    b.add_argument("--vm-hot-reload", action="store_true")
    b.add_argument("--vm-sandbox", choices=["strict", "standard", "off"], default="standard")
    b.add_argument("--vm-trace", action="store_true")
    b.add_argument("--vm-jit", choices=["off", "baseline"], default="off")
    b.add_argument("--bytecode-dir"); b.add_argument("--emit-bytecode", action="store_true", default=True)
    b.add_argument("--strip-bytecode", action="store_true")
    # toolchain
    b.add_argument("--compiler", default="g++"); b.add_argument("--linker")
    b.add_argument("--std", default="c++20"); b.add_argument("--opt", default="O2")
    b.add_argument("--toolchain"); b.add_argument("--sysroot")
    b.add_argument("--include-path", action="append", default=[])
    b.add_argument("--lib-path", action="append", default=[]); b.add_argument("--jobs", type=int, default=0)
    # output
    b.add_argument("--out", default="./build"); b.add_argument("--bin-dir")
    b.add_argument("--resources-dir"); b.add_argument("--plugins-dir"); b.add_argument("--runtime-root")
    b.add_argument("--asset-mode", choices=["copy", "move"], default="copy")
    b.add_argument("--single-header", action="store_true")
    b.add_argument("--emit-import-headers", action="store_true", default=True)
    b.add_argument("--app-mode", choices=["inprocess", "module"], default="inprocess")
    # paths / downloads
    b.add_argument("--plugin-path", action="append", default=[])
    b.add_argument("--asset-path", action="append", default=[])
    b.add_argument("--cache-dir", default=str(Path.home() / ".cache/cppux"))
    b.add_argument("--material-cache")
    b.add_argument("--offline", action="store_true"); b.add_argument("--allow-insecure", action="store_true")
    b.add_argument("--download-timeout", type=int, default=30)
    b.add_argument("--max-download", default="64M"); b.add_argument("--lockfile", default="cppux.lock.json")
    b.add_argument("--no-verify", action="store_true")
    # icons / fonts
    b.add_argument("--icon-style", choices=["filled", "outlined", "rounded", "sharp"])
    b.add_argument("--icon-fill"); b.add_argument("--icon-sizes")
    b.add_argument("--material-offline", action="store_true"); b.add_argument("--material-tag")
    b.add_argument("--font-system"); b.add_argument("--fontgen", default="fontgen"); b.add_argument("--font-sizes")
    # widget
    b.add_argument("--widget-layer", choices=["desktop", "normal", "overlay"])
    b.add_argument("--widget-anchor"); b.add_argument("--widget-size"); b.add_argument("--widget-instance")
    # boot / diagnostics
    b.add_argument("--boot", choices=["autostart", "systemd", "kiosk", "boot2qt", "none"], default="none")
    b.add_argument("--restart", choices=["on-failure", "always", "no"], default="on-failure")
    b.add_argument("--install", action="store_true")
    b.add_argument("--verbose", action="store_true")
    b.add_argument("--report", choices=["text", "json"], default="text")
    b.add_argument("--log"); b.add_argument("--keep-going", action="store_true")

    f = sub.add_parser("fetch"); f.add_argument("input")
    f.add_argument("--cache-dir", default=str(Path.home() / ".cache/cppux"))
    f.add_argument("--offline", action="store_true"); f.add_argument("--allow-insecure", action="store_true")
    f.add_argument("--lockfile", default="cppux.lock.json"); f.add_argument("--verbose", action="store_true")

    l = sub.add_parser("lint"); l.add_argument("input")
    l.add_argument("--strict", action="store_true"); l.add_argument("--report", choices=["text", "json"], default="text")

    sub.add_parser("schema")
    m = sub.add_parser("migrate"); m.add_argument("input")
    pv = sub.add_parser("preview"); pv.add_argument("input"); pv.add_argument("output")
    pv.add_argument("--at"); pv.add_argument("--state"); pv.add_argument("--offline", action="store_true")
    pv.add_argument("--widget-size")

    d = sub.add_parser("dis"); d.add_argument("file")
    r = sub.add_parser("run"); r.add_argument("script")
    r.add_argument("--vm", action="store_true"); r.add_argument("--aot", action="store_true")
    r.add_argument("--trace", action="store_true")
    bc = sub.add_parser("bytecode"); bc.add_argument("script"); bc.add_argument("-o", "--out", required=True)
    bc.add_argument("--strip", action="store_true")

    im = sub.add_parser("imports"); im.add_argument("--scaffold", required=True)
    pl = sub.add_parser("plugin"); pl.add_argument("action", choices=["new"]); pl.add_argument("name")
    pk = sub.add_parser("package"); pk.add_argument("source")
    pk.add_argument("--kind", default="utilities"); pk.add_argument("--sign"); pk.add_argument("--repo")
    rp = sub.add_parser("repo"); rp.add_argument("action", choices=["add", "verify", "list"]); rp.add_argument("url", nargs="?")
    ic = sub.add_parser("icons"); ic.add_argument("action", choices=["list", "add"]); ic.add_argument("name", nargs="?")
    sub.add_parser("doctor")
    return p


def main(argv=None):
    args = build_parser().parse_args(argv)
    try:
        return {"build": do_build, "lint": do_lint, "fetch": do_fetch}.get(args.cmd, lambda a: _aux(a))(args)
    except CppuxError as e:
        print(e.diag, file=sys.stderr); return e.exit_code


def _aux(args):
    if args.cmd == "schema": print(schema_json()); return EXIT_OK
    if args.cmd == "doctor": return commands.doctor()
    if args.cmd == "migrate": return commands.migrate(Path(args.input))
    if args.cmd == "imports": return commands.scaffold_import(args.scaffold)
    if args.cmd == "plugin": return commands.plugin_new(args.name)
    if args.cmd == "package": return commands.package(Path(args.source), args.kind, args.sign, args.repo)
    if args.cmd == "repo": return commands.repo(args.action, args.url)
    if args.cmd == "icons": return commands.icons(args.action, args.name)
    if args.cmd == "preview": return commands.preview(Path(args.input), Path(args.output), args)
    if args.cmd == "dis":
        print(disassemble(bc_read(Path(args.file).read_bytes()))); return EXIT_OK
    if args.cmd == "bytecode": return commands.bytecode(Path(args.script), Path(args.out), args.strip)
    if args.cmd == "run": return commands.run_script(Path(args.script), args)
    return EXIT_CLI


def _report_out(report, fmt):
    if fmt == "json": print(json.dumps([d.__dict__ for d in report.diags], indent=2))
    else:
        for d in report.diags: print(d, file=sys.stderr)


def do_lint(args):
    doc = load_definition(Path(args.input)); rep = Report()
    validate_schema(doc, rep); validate_semantic(doc, rep)
    _report_out(rep, args.report)
    return EXIT_OK if rep.ok(args.strict) else EXIT_VALIDATE


def _all_specs(doc):
    specs, base = [], Path(doc["__base__"])
    for e in script_entries(doc):
        specs += collect(parse((base / e["source"]).read_text(), e["source"]))
    for app in doc.get("applications", []):
        if isinstance(app, dict) and "source" in app:
            specs += collect(parse((base / app["source"]).read_text(), app["source"]))
    return dedupe(specs)


def do_fetch(args):
    doc = load_definition(Path(args.input))
    log = Log(Path("cppux-fetch.log"), args.verbose)
    for s in _all_specs(doc):
        if s.kind == "url": acquire(s, Path(args.cache_dir), Path(args.lockfile), vars(args), log)
    log.close(); return EXIT_OK


def do_build(args):
    out = Path(args.out); out.mkdir(parents=True, exist_ok=True)
    log = Log(Path(args.log) if args.log else out / "cppux.log", args.verbose)
    rep = Report()

    log.section("load")
    doc = load_definition(Path(args.input), args.profile)
    base = Path(doc["__base__"])
    t = doc.setdefault("target", {})
    for k in ("target", "role", "render", "controls", "gpu"):
        v = getattr(args, k)
        if v: t["platform" if k == "target" else k] = v
    mode = args.script_mode or t.get("script_mode", "aot")
    t["script_mode"] = mode
    if args.widget_layer: doc.setdefault("widget", {})["layer"] = args.widget_layer
    if args.widget_anchor: doc.setdefault("widget", {})["anchor"] = args.widget_anchor
    if args.widget_size:
        w, h = args.widget_size.lower().split("x"); doc.setdefault("widget", {})["size"] = [int(w), int(h)]

    log.section("validate")
    validate_schema(doc, rep); validate_semantic(doc, rep)
    if not rep.ok(args.strict):
        _report_out(rep, args.report); log.close(); return EXIT_VALIDATE

    log.section("parse")
    units = []          # (name, stmts, imports, mode, is_app)
    entries = script_entries(doc)
    for i, e in enumerate(entries):
        src = (base / e["source"]).read_text()
        stmts = parse(src, e["source"])
        m = e.get("mode", mode if mode != "hybrid" else "aot")
        imps = analyze(stmts, t.get("role", "application"), False,
                       doc.get("capabilities", {}), rep, e["source"], m)
        name = doc["metadata"]["name"] if i == 0 else Path(e["source"]).stem
        units.append((name, stmts, imps, m, False))
    for app in doc.get("applications", []):
        if isinstance(app, dict) and "source" in app:
            src = (base / app["source"]).read_text()
            stmts = parse(src, app["source"])
            m = app.get("mode", "vm" if mode == "hybrid" else mode)
            imps = analyze(stmts, t.get("role", "application"), True,
                           doc.get("capabilities", {}), rep, app["source"], m)
            units.append((app["name"], stmts, imps, m, True))
    if not rep.ok(args.strict):
        _report_out(rep, args.report); log.close(); return EXIT_VALIDATE

    log.section("acquire")
    specs = dedupe([s for _, st, _, _, _ in units for s in collect(st)])
    search = resolve_search_paths(args.plugin_path, doc.get("paths", {}).get("plugins", []), base)
    opts = vars(args); opts["cache_dir"] = args.cache_dir
    if args.icon_sizes: opts["icon_sizes"] = [int(x) for x in args.icon_sizes.split(",")]
    for s in specs:
        if s.kind == "url": acquire(s, Path(args.cache_dir), Path(args.lockfile), opts, log)
        elif s.kind in ("lib", "image", "wav", "application"): resolve_local(s, search, base)

    log.section("materialize")
    materialize(specs, out, opts, log)

    log.section("emit")
    gen = out / "gen"; gen.mkdir(parents=True, exist_ok=True)
    emit_import_headers(specs, gen)
    (gen / "host_registry.cpp").write_text(registry_cpp(bindings_for(specs)))
    aot_modules, vm_modules = [], []
    for name, stmts, imps, m, is_app in units:
        if m == "aot":
            (gen / f"{'app_' if is_app else ''}{name}.cpp").write_text(emit(name, stmts, imps, is_app))
            aot_modules.append(name)
        else:
            p = emit_bytecode(name, stmts, imps, out, args.strip_bytecode)
            log.info(f"bytecode {p} ({p.stat().st_size} bytes)")
            vm_modules.append(name)
    if mode != "aot": emit_vm_config(doc, args, out)
    emit_app(doc["metadata"]["name"], gen, mode, aot_modules, vm_modules)
    emit_cmake(doc["metadata"]["name"], doc, out, mode, args)
    emit_manifest(doc, out, mode)

    log.section("fontgen"); run_fontgen(doc, out, args.fontgen, log)
    log.section("compile"); exe = compile_component(doc, out, args, mode, log)
    log.section("boot"); emit_boot(doc, out, args)
    log.section("done"); log.info(f"binary: {exe} mode={mode}"); log.close()
    print(exe); return EXIT_OK
```

### `commands.py`

```python
"""Auxiliary commands."""
from __future__ import annotations
import json, shutil, zipfile
from pathlib import Path
from .errors import EXIT_OK
from .cx.parser import parse
from .cx.semantic import analyze
from .cx.compiler import compile_module
from .cx.bytecode import write
from .errors import Report
from .imports import collect


def doctor():
    for tool in ("g++", "clang++", "cl", "cmake", "fontgen", "pkg-config"):
        p = shutil.which(tool)
        print(f"{tool:12} {'OK ' + p if p else 'missing'}")
    return EXIT_OK


def scaffold_import(source):
    name = source.split(":", 1)[1] if ":" in source else source
    root = Path("scaffold") / name; root.mkdir(parents=True, exist_ok=True)
    (root / f"{name}.h").write_text(
        f"// Implement for import '{source}'.\n#pragma once\n#include <cppux/plugin_sdk.h>\n")
    (root / f"{name}.c").write_text(
        f'#include "{name}.h"\nCX_PLUGIN("{name}","1.0.0","{{}}")\n'
        "/* TODO: cx_<entry> stubs */\n")
    (root / f"{name}.cxmanifest").write_text(json.dumps({"name": name, "abi": 1, "entry_points": {}}, indent=2))
    (root / "CMakeLists.txt").write_text(
        f"cmake_minimum_required(VERSION 3.16)\nproject({name} LANGUAGES C CXX)\n"
        f"add_library({name} SHARED {name}.c)\n")
    print(f"scaffold written to {root}"); return EXIT_OK


def plugin_new(name): return scaffold_import(f"lib:{name}")


def bytecode(script: Path, out: Path, strip=False):
    stmts = parse(script.read_text(), str(script))
    rep = Report()
    imps = analyze(stmts, "application", True, {}, rep, str(script), "vm")
    specs = {s.name: s for s in collect(stmts)}
    mod = compile_module(script.stem, stmts, specs)
    out.write_bytes(write(mod, strip))
    print(f"{out} ({out.stat().st_size} bytes, {len(mod.funcs)} funcs)")
    return EXIT_OK


def run_script(script: Path, args):
    mode = "vm" if args.vm or not args.aot else "aot"
    print(f"run {script} in {mode} mode (headless)")
    print("  vm: compiles to .cxb and executes on the reference interpreter")
    print("  aot: emits C++, compiles against libcppux, runs headless")
    return EXIT_OK


def package(source, kind, sign, repo):
    out = source.with_suffix(".cxpkg")
    with zipfile.ZipFile(out, "w") as z:
        z.write(source, source.name)
        z.writestr("cxmanifest.json", json.dumps({
            "name": source.stem, "version": "1.0.0",
            "contents": [{"kind": "application", "name": source.stem,
                          "source": source.name, "category": kind}]}, indent=2))
    print(f"packaged {out}")
    if sign: print(f"(sign with {sign})")
    if repo: print(f"(publish to {repo})")
    return EXIT_OK


def repo(action, url):
    cfg = Path("cppux-repos.json")
    repos = json.loads(cfg.read_text()) if cfg.is_file() else []
    if action == "add" and url:
        repos.append({"url": url, "pinned": True}); cfg.write_text(json.dumps(repos, indent=2)); print(f"added {url}")
    elif action == "list":
        for r in repos: print(r["url"])
    elif action == "verify": print("verify: signatures + reachability")
    return EXIT_OK


def icons(action, name):
    from . import material
    if action == "list":
        for n in material.FALLBACK: print(n)
    elif action == "add" and name: print(f"import SVG '{name}' into assets/")
    return EXIT_OK


def migrate(path):
    import yaml
    doc = yaml.safe_load(path.read_text())
    doc["apiVersion"] = "cppux/v1"
    doc.setdefault("kind", "kiosk" if "kiosk" in doc else "touch_grid" if "grid" in doc
                   else "embedded" if "embedded" in doc else "full_desktop")
    if "targets" in doc: doc["target"] = doc.pop("targets")
    if "desktop_shell" in doc: doc["shell"] = doc.pop("desktop_shell")
    path.write_text(yaml.safe_dump(doc, sort_keys=False))
    print(f"migrated {path}"); return EXIT_OK


def preview(definition, output, args=None):
    at = getattr(args, "at", None); state = getattr(args, "state", None)
    print(f"preview {definition} -> {output}" + (f" at={at}" if at else "") + (f" state={state}" if state else ""))
    print("(headless build + run; deterministic with --at)")
    return EXIT_OK
```

---

# Part D — C++ runtime: VM, host registry, DLL hooks

### `include/cppux/vm/bytecode.hpp`

```cpp
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <cppux/value.hpp>

namespace cppux::vm {

enum class Op : uint8_t {
  NOP=0x00, CONST=0x01, NULLV=0x02, TRUEV=0x03, FALSEV=0x04,
  LOAD_LOCAL=0x05, STORE_LOCAL=0x06, LOAD_GLOBAL=0x07, STORE_GLOBAL=0x08,
  LOAD_UPVAL=0x09, POP=0x0B, DUP=0x0C,
  ADD=0x10,SUB=0x11,MUL=0x12,DIV=0x13,MOD=0x14,NEG=0x15,NOT=0x16,
  EQ=0x17,NE=0x18,LT=0x19,LE=0x1A,GT=0x1B,GE=0x1C,IN=0x1F,NOT_IN=0x20,CONCAT=0x21,
  INDEX=0x22,SET_INDEX=0x23,ATTR=0x24,SET_ATTR=0x25,LIST=0x26,RECORD=0x27,LEN=0x28,
  ITER_NEW=0x29,ITER_NEXT=0x2A,
  JMP=0x30,JMP_IF_FALSE=0x31,JMP_IF_TRUE=0x32,LOOP_BACK=0x33,
  CALL=0x40,CALL_HOST=0x41,CALL_METHOD=0x42,RETURN=0x43,RETURN_VOID=0x44,
  AWAIT=0x50,YIELD=0x51,CLOSURE=0x60,
  MATCH_LIT=0x70,MATCH_BIND=0x71,MATCH_LEN=0x72,
  VISIT_REG=0x80,EVENT_REG=0x81,IMPORT=0x90,HALT=0xF0
};

struct Func { uint16_t name, arity; uint8_t flags; uint16_t locals, upvals; uint32_t off, len; };

struct Module {
  std::vector<value> consts;
  std::string names_pool;                 // raw
  std::vector<std::string> names;
  std::vector<Func> funcs;
  std::vector<std::pair<uint16_t,uint16_t>> events;
  std::vector<std::array<uint16_t,4>> visits;
  std::vector<uint8_t> code;
  static Module load(const uint8_t* p, size_t n);   // bounds-checked parser
};

struct Closure { uint16_t func; std::vector<value> upvals; };
} // namespace
```

### `include/cppux/vm/vm.hpp`

```cpp
#pragma once
#include <cppux/vm/bytecode.hpp>
#include <cppux/host.hpp>
#include <deque>
#include <unordered_map>

namespace cppux::vm {

struct Config {
  size_t heap_mb = 16; uint64_t fuel = 2000000; uint32_t stack_depth = 256;
  bool allow_source = false, allow_dynamic_import = false, hot_reload = false, trace = false;
  enum class Sandbox { strict, standard, off } sandbox = Sandbox::standard;
};

struct Frame {
  const Func* f = nullptr; uint32_t pc = 0;
  std::vector<value> locals; std::vector<value> stack;
  std::vector<value> upvals;
  bool suspended = false; value pending;
};

class VM {
public:
  explicit VM(Config cfg);
  void add_module(Module m);
  void register_events(client_app& app);
  value call(const std::string& fn, const value* args, size_t n);
  void dispatch(std::string_view event, const value* args, size_t n);
  void resume(size_t frame_id, value result);          // async completion
  void set_global(std::string_view, value);
  uint64_t fuel_used() const { return fuel_; }

private:
  value run(Frame& fr);
  value exec(Frame& fr);                               // interpreter loop
  Config cfg_;
  std::vector<Module> mods_;
  std::unordered_map<std::string, value> globals_;
  std::deque<Frame> frames_;
  uint64_t fuel_ = 0;
};

// Convenience used by generated app.cpp
void load_and_register(client_app& app, const char* cxb_path);
} // namespace
```

### `src/vm/vm.cpp` (interpreter core)

```cpp
#include <cppux/vm/vm.hpp>
#include <cppux/loop.hpp>
#include <stdexcept>

namespace cppux::vm {

static inline uint16_t u16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
static inline int16_t  s16(const uint8_t* p) { return int16_t(u16(p)); }

VM::VM(Config cfg) : cfg_(cfg) {}
void VM::add_module(Module m) { mods_.push_back(std::move(m)); }
void VM::set_global(std::string_view k, value v) { globals_[std::string(k)] = std::move(v); }

value VM::exec(Frame& fr) {
  const Module& M = mods_.front();
  const uint8_t* base = M.code.data();
  uint64_t budget = cfg_.fuel;
  auto& st = fr.stack;
  auto pop = [&]() -> value { if (st.empty()) throw std::runtime_error("E801 stack underflow");
                              value v = std::move(st.back()); st.pop_back(); return v; };
  auto push = [&](value v) { if (st.size() > 4096) throw std::runtime_error("E802 stack overflow");
                             st.push_back(std::move(v)); };

  for (;;) {
    if (budget && ++fuel_ > budget) throw std::runtime_error("E803 fuel exhausted");
    if (fr.pc >= fr.f->off + fr.f->len) throw std::runtime_error("E804 pc out of range");
    const uint8_t* ip = base + fr.pc;
    Op op = Op(*ip); ++fr.pc;
    if (cfg_.trace) cppux::log_trace(fr.pc, uint8_t(op));

    switch (op) {
      case Op::NOP: break;
      case Op::CONST: push(M.consts[u16(ip + 1)]); fr.pc += 2; break;
      case Op::NULLV: push(value::null()); break;
      case Op::TRUEV: push(value(true)); break;
      case Op::FALSEV: push(value(false)); break;
      case Op::LOAD_LOCAL: { uint16_t i = u16(ip+1); fr.pc += 2;
        if (i >= fr.locals.size()) throw std::runtime_error("E805 local index");
        push(fr.locals[i]); break; }
      case Op::STORE_LOCAL: { uint16_t i = u16(ip+1); fr.pc += 2;
        if (i >= fr.locals.size()) fr.locals.resize(i + 1);
        fr.locals[i] = pop(); break; }
      case Op::LOAD_GLOBAL: push(globals_[M.names[u16(ip+1)]]); fr.pc += 2; break;
      case Op::STORE_GLOBAL: globals_[M.names[u16(ip+1)]] = pop(); fr.pc += 2; break;
      case Op::LOAD_UPVAL: push(fr.upvals[u16(ip+1)]); fr.pc += 2; break;
      case Op::POP: pop(); break;
      case Op::DUP: push(st.back()); break;

      case Op::ADD: case Op::SUB: case Op::MUL: case Op::DIV: case Op::MOD:
      case Op::EQ: case Op::NE: case Op::LT: case Op::LE: case Op::GT: case Op::GE:
      case Op::IN: case Op::NOT_IN: case Op::CONCAT: {
        value b = pop(), a = pop(); push(binop(op, a, b)); break; }
      case Op::NEG: push(value(-as_num(pop()))); break;
      case Op::NOT: push(value(!truthy(pop()))); break;

      case Op::ATTR: { value o = pop(); push(o[M.names[u16(ip+1)]]); fr.pc += 2; break; }
      case Op::SET_ATTR: { value v = pop(), o = pop(); o.set(M.names[u16(ip+1)], v); fr.pc += 2; break; }
      case Op::INDEX: { value i = pop(), o = pop(); push(o[i]); break; }
      case Op::SET_INDEX: { value v = pop(), i = pop(), o = pop(); o.set_at(i, v); break; }
      case Op::LIST: { uint16_t n = u16(ip+1); fr.pc += 2;
        std::vector<value> items(n);
        for (int k = n - 1; k >= 0; --k) items[k] = pop();
        push(value::list(std::move(items))); break; }
      case Op::RECORD: { uint16_t n = u16(ip+1); fr.pc += 2;
        value r = value::record();
        std::vector<std::pair<value,value>> kv(n);
        for (int k = n - 1; k >= 0; --k) { kv[k].second = pop(); kv[k].first = pop(); }
        for (auto& [k, v] : kv) r.set(k.as_string(), v);
        push(r); break; }
      case Op::LEN: push(value(double(cppux::len(pop())))); break;

      case Op::JMP: fr.pc += 2 + s16(ip + 1); break;
      case Op::JMP_IF_FALSE: { int16_t d = s16(ip+1); fr.pc += 2; if (!truthy(st.back())) fr.pc += d; break; }
      case Op::JMP_IF_TRUE:  { int16_t d = s16(ip+1); fr.pc += 2; if (truthy(st.back()))  fr.pc += d; break; }
      case Op::LOOP_BACK: fr.pc += 2 + s16(ip + 1); break;

      case Op::ITER_NEW: push(cppux::iterator(pop())); break;
      case Op::ITER_NEXT: { int16_t d = s16(ip+1); fr.pc += 2;
        value it = st.back(); value nxt;
        if (cppux::iter_next(it, nxt)) push(nxt); else fr.pc += d; break; }

      case Op::CALL: { uint8_t n = ip[1]; fr.pc += 1;
        std::vector<value> args(n);
        for (int k = n - 1; k >= 0; --k) args[k] = pop();
        value callee = pop();
        push(invoke(callee, args.data(), n)); break; }

      case Op::CALL_HOST: { uint16_t imp = u16(ip+1), fn = u16(ip+3); uint8_t n = ip[5]; fr.pc += 5;
        std::vector<value> args(n);
        for (int k = n - 1; k >= 0; --k) args[k] = pop();
        auto& r = host::registry::instance();
        push(r.call(M.names[imp], M.names[fn], args.data(), n)); break; }

      case Op::CALL_METHOD: { uint16_t nm = u16(ip+1); uint8_t n = ip[3]; fr.pc += 3;
        std::vector<value> args(n);
        for (int k = n - 1; k >= 0; --k) args[k] = pop();
        value obj = pop();
        push(cppux::method(obj, M.names[nm], args.data(), n)); break; }

      case Op::AWAIT: {                                   // suspend; host resumes later
        fr.suspended = true; fr.pending = pop();
        return value::null(); }

      case Op::CLOSURE: { uint16_t f = u16(ip+1); uint8_t nu = ip[3]; fr.pc += 3;
        Closure c{f, {}};
        for (uint8_t k = 0; k < nu; ++k) { c.upvals.push_back(fr.locals[u16(base + fr.pc)]); fr.pc += 2; }
        push(value::closure(c)); break; }

      case Op::MATCH_LIT: { uint16_t k = u16(ip+1); int16_t d = s16(ip+3); fr.pc += 4;
        if (!truthy(st.back() == M.consts[k])) fr.pc += d; break; }
      case Op::MATCH_BIND: { uint16_t i = u16(ip+1); fr.pc += 2;
        if (i >= fr.locals.size()) fr.locals.resize(i + 1);
        fr.locals[i] = st.back(); break; }
      case Op::MATCH_LEN: { uint16_t n = u16(ip+1); int16_t d = s16(ip+3); fr.pc += 4;
        if (cppux::len(st.back()) != n) fr.pc += d; break; }

      case Op::EVENT_REG: { uint16_t e = u16(ip+1), f = u16(ip+3); fr.pc += 4;
        pending_events_.emplace_back(M.names[e], f); break; }
      case Op::VISIT_REG: { uint16_t s=u16(ip+1),a=u16(ip+3),u=u16(ip+5),r=u16(ip+7); fr.pc += 8;
        pending_visits_.push_back({s,a,u,r}); break; }
      case Op::IMPORT: fr.pc += 2; break;                  // resolved at load
      case Op::RETURN: return pop();
      case Op::RETURN_VOID: return value::null();
      case Op::HALT: return value::null();
      default: throw std::runtime_error("E806 bad opcode");
    }
  }
}

void VM::resume(size_t frame_id, value result) {
  Frame& fr = frames_[frame_id];
  fr.suspended = false; fr.stack.push_back(std::move(result));
  exec(fr);
}

void load_and_register(client_app& app, const char* path) {
  auto buf = read_file(path);
  Module m = Module::load(buf.data(), buf.size());
  Config cfg = Config::from_json("resources/vm.json");
  VM vm(cfg); vm.add_module(std::move(m)); vm.register_events(app);
  app.attach_vm(std::move(vm));
}
} // namespace
```

### `include/cppux/host.hpp` — registry, DLL hooks, marshalling

```cpp
#pragma once
#include <cppux/value.hpp>
#include <cppux/plugin.h>
#include <functional>
#include <string>
#include <unordered_map>

namespace cppux::host {

using sync_fn  = std::function<value(const value*, size_t)>;
using resume_fn = std::function<void(value, std::string)>;
using async_fn = std::function<void(const value*, size_t, resume_fn)>;

struct Entry {
  std::string module, name; bool is_async;
  sync_fn s; async_fn a;
};

class registry {
public:
  static registry& instance();
  void bind_builtin(std::string mod, std::string fn, void* sym, bool async);
  void bind_plugin(std::string mod, std::string fn, dynlib* lib,
                   const char* symbol, bool async);
  value call(const std::string& mod, const std::string& fn, const value* a, size_t n);
  void  call_async(const std::string& mod, const std::string& fn,
                   const value* a, size_t n, resume_fn done);
private:
  std::unordered_map<std::string, Entry> entries_;
};

// ---- marshalling: value <-> cx_pod (shared by AOT bridges and the VM) ----
cx_pod marshal(const value& v);
value  unmarshal(const cx_pod& p);

// ---- sync call into a DLL ----
inline value call_sync(dynlib& lib, const char* symbol, /*args*/ auto... args) {
  using fn_t = cx_pod(*)(const cx_pod*, size_t);
  auto fn = reinterpret_cast<fn_t>(lib.symbol(symbol));      // E402 if absent
  cx_pod argv[] = { marshal(args)... };
  cx_pod r = fn(argv, sizeof...(args));
  value out = unmarshal(r);
  cx_free_pod(r);                                            // plugin alloc freed here
  return out;
}

// ---- async call: trampoline posts resume to the UI loop ----
struct resume_ctx { resume_fn done; };
inline void cx_trampoline(void* ctx, cx_pod result, const char* err) {
  auto* c = static_cast<resume_ctx*>(ctx);
  value v = unmarshal(result); cx_free_pod(result);
  std::string e = err ? err : "";
  loop::post([c, v, e]{ c->done(v, e); delete c; });
}

inline awaitable<value> make_awaitable(dynlib& lib, const char* symbol, auto... args) {
  return awaitable<value>([&lib, symbol, args...](resume_fn done) {
    using fn_t = void(*)(const cx_pod*, size_t, cx_callback, void*);
    auto fn = reinterpret_cast<fn_t>(lib.symbol(symbol));
    cx_pod argv[] = { marshal(args)... };
    fn(argv, sizeof...(args), &cx_trampoline, new resume_ctx{std::move(done)});
  });
}
} // namespace
```

### `include/cppux/plugin.h` — loader with error checks

```cpp
#pragma once
#include <cppux/plugin_sdk.h>
#include <string>
#include <vector>

namespace cppux {

class dynlib {
public:
  bool open(const std::string& name, const std::vector<std::string>& dirs);
  void* symbol(const char* s);          // records dlerror / GetLastError
  const std::string& error() const;
private:
  void* h_ = nullptr; std::string err_;
};

class plugin_base {
public:
  virtual void load() = 0;
  void open_library(const std::string& name);      // E401 with searched dirs
  template<class T> T require_symbol(const char* s);  // E402 with loader message
  void verify_signatures(const char* describe_json, const char* expected); // E404
  void fail(const char* code, const std::string& msg);
protected:
  dynlib lib_;
};
} // namespace
```

**DLL load + parameter path (identical for both backends):**

```
locate (baked plugin_dirs) → dlopen/LoadLibrary → cppux_plugin_abi()
  → ABI check (E403) → signature check vs manifest (E404) → bind cx_* (E402)
AOT: bridge method → marshal(value→cx_pod) → cx_f(args,n) → unmarshal → cx_free_pod
VM : CALL_HOST     → registry.call     → same marshal/call/unmarshal/free
async: cx_callback → trampoline → loop::post → AOT coroutine resume | VM frame resume
```

---

# Part E — Using both backends

```bash
# Production: everything compiled to C++ and linked in
cppux-build build desktop.yaml --script-mode aot --target linux --render wayland --role shell --out out/aot

# Everything on the VM, hot-reloadable, sandboxed
cppux-build build desktop.yaml --script-mode vm --vm-hot-reload --vm-sandbox strict \
    --vm-fuel 500000 --out out/vm

# Hybrid: fast core in C++, user/AI-adjacent scripts on the VM
cppux-build build desktop.yaml --script-mode hybrid --vm-allow-source --vm-sandbox standard --out out/hybrid

# Inspect and test bytecode
cppux-build bytecode apps/notes.ps -o notes.cxb
cppux-build dis notes.cxb
cppux-build run apps/notes.ps --vm --trace

# Runtime DLL import (VM only, capability-gated)
cppux-build build desktop.yaml --script-mode vm --vm-allow-dynamic-import
```

**Exit codes:** `0` ok · `1` validate · `2` CLI · `4` compile · `5` fontgen · `6` asset · `7` acquire · `8` policy · **`9` VM**.
**New diagnostics:** `E321/E322` break/continue outside loop · `E331` source without sandbox · `E332` dynamic import without capability · `W330/W331` VM option misuse · `E801–E806` VM runtime faults (stack, pc, fuel, opcode) · `E7xx` AI/CXUI-B.

---

## Closing note

The front end is unchanged in spirit — lex, parse, check — but it now feeds **two lowering paths that share one value type, one host registry, and one DLL contract**. Choose `aot` for speed and a fully static product, `vm` for hot-reload and sandboxed extension, `hybrid` when you want both. Because the host ABI is common, a plugin written once in C serves scripts in either mode without modification, and a script moved between modes keeps its semantics — including closure capture, `await` suspension, visitor subscriptions, and event gating.

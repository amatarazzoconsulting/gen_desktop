<!-- docs/gen_desktop.md -->
# gen-desktop 1.0 — Compiler Architecture & Source Guide

This document replaces the former "Complete Source" listing. The authoritative source is `cppux-package/gen-desktop/src/cppux_build/`; this guide explains how the modules fit together, what a build emits, and the complete diagnostic surface. Usage documentation: [gen_desktop_manual.md](gen_desktop_manual.md).

## 1. Pipeline

```
cli.main
 ├─ deps.ensure_python                 (E921 gate before anything)
 └─ do_build
     ├─ loader.load_definition         extends → board → profile → tokens
     ├─ interaction/state.normalize    kind-aware defaults
     ├─ schema.validate_schema         Draft 2020-12, closed top level
     ├─ validate.validate_semantic     kinds, boards, interaction, state,
     │                                 context/biometrics, libs, VM, paths
     ├─ toolchain.select               driver/triple/CPU flags/cross detection
     ├─ cx.parser.parse + semantic.analyze   per script & application
     ├─ imports.collect/dedupe/check_platform/resolve_local
     ├─ acquire.acquire                URL imports: cache/lock/verify/extract
     ├─ assets.materialize             icons/images/sounds/bundles + manifest
     ├─ abi.emit_abi_header · codegen.emit_import_headers/app/cmake/manifest
     │   hostabi.registry_cpp · cx.emitter.emit (AOT)
     │   vmgen.emit_embedded_bytecode/emit_vm_boot (VM/hybrid)
     ├─ build.run_fontgen              (fonts.fontgen; gated on `fontgen`)
     ├─ build.compile_component        (+ build_cppux_source when --cppux-source)
     └─ boot.emit_boot                 deploy artifacts
```

## 2. Module map

| Module | Responsibility |
|---|---|
| `cli.py` | Argument surface for all 17 commands; dispatch; the `do_build` pipeline; CLI→target overrides; CPPUX option validation (`E604`). |
| `commands.py` | Auxiliary commands: package/image entry checks (`E900`), component scaffolding from imports, bytecode/dis, migrate, preview plan, plugin/repo/icons. |
| `errors.py` | `Diag`, `Report` (errors/warnings, `ok(strict)`), `CppuxError` with exit code; the exit-code constants. |
| `log.py` | Sectioned log; `CMD` lines; argv execution (shell-free) for compile/fontgen; legacy string commands still shell-executed for some package/image recipes. |
| `paths.py` | `expand` (leading-`~` only), search-path resolution, `find_in` with platform extensions, `@exe`/absolute runtime-path check. |
| `deps.py` | Tool registry (31 entries) with hints/URLs; `doctor`; `require` gate (`E920`, exit 10); `--download` parsing; streamed, capped, SHA-256-verified tool acquisition; safe single-executable extraction; Python-package gate. |
| `loader.py` | YAML load (tab ban), `extends` recursion, `deep_merge` (replace/append/by_name), profiles, token resolution (`$a.b.c`), board merge, `__base__` metadata. |
| `schema.py` | The closed JSON Schema: 12 kinds, 11 renders, 3 roles, 3 modes, 7 arches, 14 formats, 3 bootloaders, 4 focus rings; `schema_json()`; validation excluding loader-private keys. |
| `validate.py` | All cross-field semantics (manual §§13–17); shell-only window keys; runtime paths; VM safety; biometrics gates; image platform gate. |
| `board.py` | Board load/validate/apply: field whitelist, defaults into target/icons/tokens/audio/image/kernel; `kernel_recipe`; `summary`. |
| `interaction.py` | Defaults, kind normalization (mobile/kiosk/signage), validation, `interaction.json`, `CPPUX_INPUT_*` defines. |
| `state.py` | Persistence/durability/connector defaults + validation; security validation; `state.json`, `CPPUX_STATE_*` defines. |
| `libs.py` | The 28-library catalog (levels, groups, capabilities, functions, async sets, platforms, backends); `list/show`; `check_requirements`; catalog `conform`. |
| `toolchain.py` | Triples and CPU flags per arch; driver selection incl. cross fallbacks; MSVC vs. GCC/Clang flag sets; render/GPU link libraries; CMake toolchain emission. |
| `abi.py` | The abstract C++ component template (`component.hpp`), export macros, `scaffold_component` (cpp + cxmanifest + CMake), and the error-checked consumer bridge generator. |
| `imports.py` | Import classification by scheme/extension, dedupe, platform checks (`E161`), local resolution (`E401/E410`), repository/`--download` promotion to URL. |
| `acquire.py` | URL acquisition: lockfile, digest-keyed cache, size caps, `http` gate, traversal/symlink/hardlink rejection, zip/tar/raw extraction. |
| `assets.py` | Materialization: plugin copies, icon atlases (A8 + optional BGRA), `CPXIMG01` image wrapper, WAV validation, bundle expansion, `manifest.json` with budget; the pure-Python SVG path parser and 4×-supersampled scanline rasterizer. |
| `material.py` | Pinned Material fetch (`v1.0.0`, style→directory map), cache, 12-icon offline fallback, Apache-2.0 NOTICE. |
| `hostabi.py` | Host bindings derived from the catalog + import signatures; `host_registry.cpp` emission (`bind_builtin` / `bind_plugin`). |
| `codegen.py` | `imports/*.hpp`, `imports.inc`, `imports_load.cpp`, `app.cpp`, `CMakeLists.txt` (defines, CPPUX subdir/plugin linking), `component.json`/`board.json`; identifier sanitization; kind/render/role/gpu/controls/mode id maps. |
| `vmgen.py` | Embedded bytecode arrays, `vm_boot.cpp` (config, module load, plugin attach, host bind, event registration), `vm_config.json`. |
| `build.py` | fontgen invocation; native CPPUX CMake configure/build with multi-config artifact resolution; direct compile/link (argv, MSVC/GCC paths, plugin link). |
| `boot.py` | systemd units, autostart entries, kiosk `cage` launcher, boot2qt fragment, environment from host/QPA/board. |
| `package.py` | 14 format recipes with tool gates and arch mapping. |
| `osimage.py` | Kernel/drivers/payload/session/initramfs/install-tailoring/bootloader/ISO/USB pipeline. |
| `ai.py` | CXAI frame builder and CXUI-B validator (magic, version, node budget 4096, depth 64, known opcodes, action gating). See [ai_copilot_desktop.md](ai_copilot_desktop.md). |
| `cx/` | `lexer` (INDENT/DEDENT), `ast`, `parser` (full grammar), `semantic` (gates/scopes), `emitter` (AOT C++20), `compiler` (bytecode), `bytecode` (CXB1 read/write), `disasm`. See [cxscript.md](cxscript.md). |

## 3. Generated C++ surface

`app.cpp` (identical across OSes):

```cpp
#include "cppux_app.hpp"
#include "imports.inc"
namespace cppux_gen { void register_host(); }
namespace cppux::imports { void load_all(); }
int main(int argc, char** argv) {
  cppux::application app;
  cppux::imports::load_all();
  cppux_gen::register_host();
  cppux_gen::<module>::register_handlers(app);   // per AOT module
  cppux_gen::attach_vm(app);                     // when VM modules exist
  return app.run();
}
```

Compile-definition encodings (`codegen.py`): `CPPUX_ROLE` application=0 shell=1 appliance=2 · `CPPUX_RENDER` auto=0 x11=1 wayland=2 win32=3 cocoa=4 headless=5 remote=6 eink=7 qt=8 gtk=9 drm=10 · `CPPUX_GPU` none=0 gl=1 vulkan=2 · `CPPUX_CONTROLS` painted=0 native=1 hybrid=2 · `CPPUX_SCRIPT_MODE` aot=0 vm=1 hybrid=2 · `CPPUX_KIND` = kind index (manual §13) · interaction/state/VM defines as documented in the manual.

The runtime facade (`cppux::application`, `cppux::client_app`, `cppux::host`, `cppux::vm`, and the scripting layer `cx::value` with its helpers) is a **contract**: those headers ship with the `libcppux` runtime distribution, not this repository. The bundled native library ([cppux.md](cppux.md)) provides the UI/rendering implementation and is linked via `--cppux-source`.

## 4. Security hardening (current tree)

Implemented and regression-tested: leading-only `~` expansion; `by_name` merge retains new entries; loader-private keys excluded from schema; default-arch resolution; defensive validation of malformed interaction/state/board/security (diagnostics, not tracebacks); sanitized C++ identifiers and quoted VM module labels; shell-free argv for compilation/fontgen; streamed dependency downloads with 512 MB caps and mandatory trusted SHA-256 (unless explicit `--no-verify`); single-regular-file extraction for tools; asset acquisition caps plus traversal/symlink/hardlink/special-file rejection.

Known remaining work (from `PATCH_NOTES.md`, tracked honestly): some package/image recipes still run shell strings; `--resources-dir/--plugins-dir/--asset-path/--app-mode/--widget-instance/--font-system/--fontgen/--app/--sign/--repo` are accepted but not fully wired; `--linker` is wired (`-fuse-ld=` for GCC/Clang, `E606` for MSVC), and `--runtime-root` adds `<root>/include` and `<root>/lib` to the search paths and is preflighted via `E602`; `--jobs` doesn't apply to direct compilation; `preview`/`conform` are plan/catalog-level. Do not treat package/image builds as safe for untrusted YAML until the shell recipes are migrated.

## 5. Tests

- **Python regression suite** (`tests/test_regressions.py`, run with `python -m unittest discover -s tests -v`): by-name merge, tilde expansion, schema metadata exclusion, default arch, malformed security values, CLI defaults, generated identifiers, archive traversal/symlink rejection, and the CPPUX source-build integration paths (11 tests in the validated run).
- **Native suite** (separate tree): `cppux-tests` (32 tests), `cppux-vm-plugin-tests` (all 46 natives through the C ABI, rollback/shutdown/re-entrancy), `cppux-vm-adapter-tests` (mock C++20 VM). Regular, built-in-only, and ASan/UBSan configurations passed on Linux x86_64; see `cppux-package/cppux/BUILD_AND_TEST_REPORT.md`.

## 6. Diagnostic reference

Exit codes: `0` OK · `1` validation · `2` CLI · `4` compile/link · `5` fontgen · `6` assets · `7` acquisition · `8` package/image/policy · `9` VM fault · `10` dependencies.

Codes are stable within a major version. A few numerals are reused across phases (noted); the phase is always clear from the message and log section.

### Errors

| Code | Phase | Meaning |
|---|---|---|
| E001 | load/schema | Top-level YAML not a mapping; any schema violation (reported per path). |
| E002 | load/lex | Tab character. |
| E003 | load / lex | Unknown profile (loader) · inconsistent indentation (lexer). |
| E004 / E005 | lex | Unterminated string · unexpected character. |
| E010 | parse / validate | Expected token (parser) · kiosk missing `primary_app`/`home_url` (validate). |
| E011 | parse / validate | Unexpected token · embedded temperature range inverted. |
| E012 / E013 | validate | Widget id/size bounds · widget anchor/layer unknown. |
| E030 | load | Unresolvable `$token`. |
| E140 / E141 | interaction | Bad mapping/focus ring · bad `target_min` / gamepad without focus ring. |
| E142 / E143 | interaction | Voice without `speech` · midi without `midi` capability. |
| E144 / E145 / E146 | scripts | Gamepad/gesture/midi event without the interaction flag. |
| E150–E155 | state | Persistence/durability/connector enums, endpoint required, cache-none queue conflict, offline queue without `vault.write`. |
| E156 / E157 | security | Bad cipher/iterations · envelope without `crypto`. |
| E160 / E161 / E162 | libs | Unknown required library · no backend on platform · interaction implies missing capability. |
| E170 / E171 | mobile | Role must be shell · bad navigation mode. |
| E180–E186 | biometrics | Capability, on-device processing, no frame retention, no sensitive inference (also enforced for `vision.*` calls), enrollment required, opt-out visible, notice required. |
| E201 / E210 | target | Render unavailable on platform · shell role off Linux. |
| E220 / E221 / E222 | target/board | Unsupported arch · no triple for arch/platform · board structure/conflicts. |
| E223 / E224 | board | Display geometry invalid · mobile without display geometry. |
| E300 / E320 | scripts | Desktop lifecycle outside Linux shell / inside application · invalid assignment target (emitter). |
| E310 / E311 / E312 | scripts | Capability required · executable outside allow-list · `shell=True` without grant. |
| E321 / E322 / E323 | scripts | `break`/`continue` outside loop · `nonlocal` without binding. |
| E331 / E332 | VM | `allow_source` without sandbox · dynamic import without capability. |
| E401 / E402 / E403 / E404 | imports/load | Component not found · symbol missing · ABI mismatch · signature mismatch (bridge). |
| E410 | assets | Asset/icon unavailable · WAV not 16-bit PCM mono/stereo. |
| E421 | paths | Runtime resource/plugin paths not `@exe`-relative or absolute. |
| E430 / E431 / E432 | acquire | SHA-256 required/mismatch · `http://` without `--allow-insecure` · offline cache miss. |
| E433 / E434 / E435 | acquire | Archive traversal/symlink/link rejected · size cap exceeded · tool archive lacks the executable. |
| E500 | fontgen | fontgen failed for a family. |
| E600 / E601 / E602 / E604 / E605 / E606 | compile | Compile/link failed · no generated sources · missing runtime contract header · CPPUX source/plugin option or build failure · bad `--runtime-root` · `--linker` with the MSVC driver. |
| E701 / E705 / E706 | AI | CXUI-B node budget · bad magic/version/opcode · action without capability check. |
| E710 / E711 | ai_desktop | AI presentation without fallback · missing copilot section. |
| E900 / E901 | package/image | No prior build output · unknown format. |
| E902–E90B | package | dpkg-deb/rpmbuild/appimagetool/flatpak-builder/snapcraft/makensis/wix/hdiutil/pkgbuild/podman failure. |
| E912–E91B | image | Bootloader · kernel source/package/DTB · image platform · kernel build · initramfs · UEFI image · legacy boot · xorriso · USB prerequisites/write. |
| E920 / E921 / E924 / E925 | deps | Missing tools (exit 10) · Python packages · tool index fetch · no download source. |

### Warnings

`W101` grid >64 tiles · `W110` bitmap fonts without fontgen · `W140` target sizes · `W141` display-only device · `W142` timeout on non-appliance · `W150` auto-conflict on revisioned state · `W151` low KDF iterations · `W152` kiosk server cache · `W160` library level mismatch · `W170` mobile without board · `W180` biometrics without legal review · `W211` shell-only window key ignored · `W220` target GPU overrides board · `W221` modem without telephony grant · `W301` unimported module call · `W330` hot reload on appliance.

`--report json` serializes diagnostics as `{code, msg, file, line, severity}` records.

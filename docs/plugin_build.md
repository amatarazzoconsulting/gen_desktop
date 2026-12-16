<!-- docs/plugin_build.md -->
# Writing Native Components for `import`

Capabilities enter a CPPUX program only through `import`. System libraries are plugins; your application components are plugins too — same ABI, same load sequence, same conformance rules. This guide covers the mandate, the C ABI SDK, the abstract C++ template, scaffolding, marshalling, and a complete tour from empty directory to running device.

## 1. The plugin mandate (normative)

- **R1** Every library/component is a plugin; no privileged code path.
- **R2** Identical script-facing API on every platform.
- **R3** OS-independent facade over registered backends.
- **R4** Unsupported operations return a **typed failure** (`{ok: false, err: "unsupported: …"}`), never a silent no-op or fake success.
- **R5** Capability is negotiable: `available()`/`caps()` probe honestly; definitions can `requires:` a library and fail at build time.

Both sides are verified against the same `.cxmanifest` at load: ABI version, function signatures, symbol presence, declared contract. Marshalling is generated, never hand-written.

## 2. The C ABI (`cppux_plugin_sdk.h`, contract)

`CX_ABI_VERSION 1`. Values cross the boundary as `cx_pod` tagged unions: `CX_NULL, CX_BOOL, CX_NUM, CX_STR, CX_ARR, CX_OBJ, CX_HANDLE`. Handles are boxes `{void* ptr; dtor}` — the bridge releases them when the script value dies. Returned strings/composites are `cx_alloc`'d; the bridge frees them after conversion (`cx_free_pod`). Helpers: `cx_null/bool/num/str/arr/obj/handle`, `cx_as_*`, `cx_fail(err)`, `cx_unsupported(method)`.

Every plugin exports:

| Symbol | Purpose |
|---|---|
| `cppux_plugin_abi()` → `cx_plugin_info{abi, name, version, describe_json}` | Identity + method map (`describe_json` maps name → signature). |
| `cx_component_load / init / start / stop` | Lifecycle (load/init return int status). |
| `cx_available(args, n)` / `cx_caps(args, n)` | R5 probe + feature record. |
| `cx_<method>(const cx_pod* a, size_t n)` | Sync entry point. |
| `cx_<method>(const cx_pod* a, size_t n, cx_callback cb, void* ctx)` | Async entry point (same name, callback form). |

`CX_PLUGIN(NAME, VER, DESC)` / `CX_PLUGIN_PROBE(...)` emit the required symbols with safe defaults. The SDK header ships with the runtime distribution; the scaffolded CMake project links `cppux`.

## 3. The abstract C++ template (`cppux/abi/component.hpp`)

Emitted into every build at `gen/abi/component.hpp` and used by scaffolds. CRTP base `cppux::abi::component<Derived>` with kind aliases `plugin_component / service_component / widget_component / source_component / library_component`:

```cpp
struct Netinfo : cppux::abi::service_component<Netinfo> {
  static constexpr std::string_view kind_name = "service";
  static constexpr std::string_view name = "netinfo";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 2> methods = {{
    {"networks", "()->array", false},
    {"connect", "(string,string)->bool cb(bool,string)", true},
  }};
  int on_load() { return 0; }
  int on_init() { return 0; }
  bool probe() { return wifi_backend_present(); }
  cppux::value invoke(std::string_view m, const cppux::value* a, size_t n) {
    if (m == "networks") return scan();
    return unsupported(m);                    // R4: typed failure
  }
  void invoke_async(std::string_view m, const cppux::value* a, size_t n,
                    cppux::resume_fn r) {
    if (m == "connect") { worker_connect(a, n, std::move(r)); return; }
    r(cppux::value::null(), "unsupported: " + std::string(m));
  }
};
CPPUX_EXPORT_COMPONENT(Netinfo)               // abi/lifecycle/available/caps
CPPUX_EXPORT_SYNC(networks)
CPPUX_EXPORT_ASYNC(connect)
```

Lifecycle hooks (`on_load/on_init/on_start/on_stop/on_unload`), `probe()`, `capabilities()`, and `describe_json()` are provided; the export macros generate the C shim including marshalling.

## 4. Two-way header emission

```sh
# Producer side: scaffold from the import declaration (before the plugin exists)
gen-desktop component netinfo --kind service --from-import main.cx --out ./scaffold

# Consumer side: every build emits
#   gen/imports/netinfo.hpp      error-checked loader + marshalling methods
#   gen/host_registry.cpp        bindings shared by AOT and VM
```

The generated bridge checks, in order: library opens (`E401`), `cppux_plugin_abi` present, `abi == 1` (`E403`), `describe_json` matches the declared signatures (`E404`), every `cx_<method>` symbol present (`E402`), `cx_available`/`cx_caps` present, then optional `cx_component_init`. Sync calls go through `cppux::host::call_sync`; async calls return `cppux::awaitable<value>` via `make_awaitable`.

## 5. How parameters travel

One host registry serves both backends:

```
AOT: script call → generated bridge → host::call_sync → cx_f(args, n)
VM : CALL_HOST  → host::registry  → host::call_sync → cx_f(args, n)
```

Async path for `ok, err = await weather.current("Paris")`: marshal `value → cx_pod` → `cx_current(args, cb, ctx)` → plugin worker thread → `cb(ctx, result, err)` → trampoline unmarshals, `cx_free_pod`s, posts to the UI loop → resumes the AOT coroutine or VM frame. **Copy arguments before threading; never block the UI loop; no allocation/locking/I/O in real-time audio callbacks.**

## 6. Guided tour: empty directory → running device

```sh
gen-desktop doctor                                   # 0. environment
mkdir hello-device && cd hello-device                # 1. project
```

```yaml
# 2. device.yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: demo, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, role: shell }
paths: { plugins: [./plugins] }
```

```python
# 3. main.cx — declare the import before the plugin exists
from "lib::ui" import ui
from "lib:greet" import greet:
    def hello(name: str) -> str

on boot:
    ui.toast(greet.hello("world"))
```

```sh
gen-desktop lint device.yaml --strict                          # 4. validate
gen-desktop component greet --from-import main.cx --out ./scaffold   # 5. scaffold
# 6. implement invoke() in scaffold/greet/greet.cpp (C++ template or plain C)
cmake -S scaffold/greet -B scaffold/greet/build && cmake --build scaffold/greet/build
mkdir -p plugins && cp scaffold/greet/build/libgreet.so plugins/     # 7. place
gen-desktop build --input device.yaml --script-mode aot --out out    # 8. AOT
gen-desktop build --input device.yaml --script-mode vm  --out out-vm # 9. VM
gen-desktop preview device.yaml out/preview.png                      # 10. preview plan
gen-desktop conform --target linux                                   # 11. catalog conformance
gen-desktop package device.yaml --format cxpkg --out out             # 12. deliver
mv plugins/libgreet.so /tmp && gen-desktop build --input device.yaml --out out2
# 13. E401 — the contract is enforced; nothing silently degrades
```

## 7. Five components, easy → hard

1. **`greet`** — synchronous scalars: one `cx_hello`, string in/out; the "hello world" of the ABI.
2. **`stats`** — arrays in, records out: `cx_arr`/`cx_obj` construction and ownership discipline.
3. **`filedigest`** — file I/O with error-as-value: `{ok, err}` records, `io:`/`notfound:` prefixes, OpenSSL EVP digest.
4. **`weather`** — async HTTP: worker thread + libcurl, JSON → record, trampoline completion, `timeout:` handling.
5. **`crypto`** — async AES-256-GCM with opaque handles: `cx_handle` boxes with destructors, key material lifetime, `denied:` on missing capability.

Each teaches one marshalling/lifetime lesson; the ABI never changes.

## 8. Placement, loading, degradation

Search order: `--plugin-path` (repeatable) → `paths.plugins` → repositories/`--download name=URL`. Materialized plugins land in `out/bin/plugins/`. At runtime, `paths.runtime.plugin_dirs` must be `@exe`-relative or absolute (`E421`). Degradation is typed: a machine without a modem returns `ok=false, err="unsupported: dial"` — callers decide how to present it; `requires:` in the definition turns it into a build-time failure instead when the capability is essential.

## 9. Troubleshooting

| Symptom | Meaning |
|---|---|
| `E401` | Library not found on the search path — place it or authorize download. |
| `E402` | A declared `cx_<method>` symbol is missing — export it (`CPPUX_EXPORT_SYNC/ASYNC`). |
| `E403` | ABI mismatch — rebuild against the current SDK (`CX_ABI_VERSION 1`). |
| `E404` | Signature drift between import declaration and `describe_json` — regenerate one side from the other. |
| Crash on free | Ownership violation: returned composites must be `cx_alloc`'d; handles need destructors; don't free caller memory. |
| Hang on async | Blocking the UI loop or never invoking the callback — complete on a worker, always call `cb` exactly once. |

The CPPUX canvas VM plugin ([vector_graphics_usage.md](vector_graphics_usage.md)) follows this same model at ABI 2 for VM natives: registered functions in the host registry, implementation in a separately compiled native library.

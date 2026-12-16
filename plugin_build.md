# Writing C Components for the `import` Command

**gen-desktop 1.0 | ABI 1 | five worked plugins plus a complete guided tour**

Every capability in CPPUX arrives through `import`. System libraries are plugins; your components are plugins; there is no privileged code path. This document shows the contract, the two-way code generation, the marshalling path, a **guided tour from an empty directory to a running device**, and five C components from easiest to hardest.

---

## 1. What a component must satisfy

Before any code, the mandate. A component is not finished until all five rules hold.

| Rule | Requirement |
|---|---|
| **R1 Signature identity** | The script-facing API is identical on Linux, Windows, macOS, and mobile Linux |
| **R2 Facade plus backends** | An OS-independent facade over per-OS implementations |
| **R3 Semantic identity** | Same units, ordering, error taxonomy, and async semantics wherever the OS permits |
| **R4 Explicit degradation** | Unsupported operations return a typed failure. Silent no-ops and false success are defects |
| **R5 Negotiable capability** | Export `cx_available` and `cx_caps` so scripts and the validator can adapt |

Conformance levels declared in the manifest:

| Level | Meaning |
|---|---|
| `L0` | must work everywhere; build fails without it |
| `L1` | all three desktop OSes; mobile may degrade |
| `L2` | the device class that owns the hardware; explicit unsupported elsewhere |
| `L3` | optional; `available()` may be false |

---

## 2. The C ABI and SDK

Every plugin is a shared library exporting `cppux_plugin_abi()`, the lifecycle and capability symbols, and one `cx_*` symbol per declared entry point.

```c
/* cppux_plugin_sdk.h - the CPPUX 1.0 C plugin contract */
#ifndef CPPUX_PLUGIN_SDK_H
#define CPPUX_PLUGIN_SDK_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define CX_ABI_VERSION 1

typedef enum { CX_NULL, CX_BOOL, CX_NUM, CX_STR, CX_ARR, CX_OBJ, CX_HANDLE } cx_tag;
typedef struct cx_pod cx_pod;
typedef struct { void* ptr; void (*dtor)(void*); } cx_handle_box;

struct cx_pod {
  cx_tag tag;
  union {
    bool   b;
    double n;
    struct { const char* p; size_t len; }                     s;
    struct { cx_pod* items; size_t count; }                   a;
    struct { const char** keys; cx_pod* vals; size_t count; } o;
    cx_handle_box* h;
  } as;
};

typedef void (*cx_callback)(void* ctx, cx_pod result, const char* error);
typedef struct { uint32_t abi; const char* name; const char* version;
                 const char* describe_json; } cx_plugin_info;

/* Returned composite/string data is cx_alloc'd; the bridge frees it after conversion. */
static inline void* cx_alloc(size_t n){ return n ? malloc(n) : NULL; }
static inline void  cx_free(void* p){ free(p); }
static inline char* cx_strdup(const char* s){
  size_t n = strlen(s); char* r = cx_alloc(n+1); memcpy(r, s, n+1); return r;
}

static inline cx_pod cx_null(void){ cx_pod p; memset(&p,0,sizeof p); p.tag=CX_NULL; return p; }
static inline cx_pod cx_bool(bool b){ cx_pod p=cx_null(); p.tag=CX_BOOL; p.as.b=b; return p; }
static inline cx_pod cx_num(double n){ cx_pod p=cx_null(); p.tag=CX_NUM; p.as.n=n; return p; }
static inline cx_pod cx_str(const char* s){
  cx_pod p=cx_null(); p.tag=CX_STR; p.as.s.p=cx_strdup(s); p.as.s.len=strlen(s); return p;
}
static inline cx_pod cx_handle(void* ptr, void(*dtor)(void*)){
  cx_handle_box* b = cx_alloc(sizeof*b); b->ptr=ptr; b->dtor=dtor;
  cx_pod p=cx_null(); p.tag=CX_HANDLE; p.as.h=b; return p;
}

static inline double      cx_as_num(cx_pod p){ return p.tag==CX_NUM ? p.as.n : 0; }
static inline bool        cx_as_bool(cx_pod p){ return p.tag==CX_BOOL ? p.as.b : false; }
static inline const char* cx_as_str(cx_pod p){ return p.tag==CX_STR ? p.as.s.p : ""; }
static inline void*       cx_as_handle(cx_pod p){
  return (p.tag==CX_HANDLE && p.as.h) ? p.as.h->ptr : NULL;
}

static inline cx_pod cx_arr(cx_pod* items, size_t n){
  cx_pod p=cx_null(); p.tag=CX_ARR; p.as.a.count=n;
  p.as.a.items = cx_alloc(n*sizeof(cx_pod));
  if(n) memcpy(p.as.a.items, items, n*sizeof(cx_pod));
  return p;
}
static inline cx_pod cx_obj(const char** keys, cx_pod* vals, size_t n){
  cx_pod p=cx_null(); p.tag=CX_OBJ; p.as.o.count=n;
  p.as.o.keys = cx_alloc(n*sizeof(char*)); p.as.o.vals = cx_alloc(n*sizeof(cx_pod));
  for(size_t i=0;i<n;i++){ p.as.o.keys[i]=cx_strdup(keys[i]); p.as.o.vals[i]=vals[i]; }
  return p;
}
static inline void cx_free_pod(cx_pod p){
  switch(p.tag){
    case CX_STR: cx_free((void*)p.as.s.p); break;
    case CX_ARR:
      for(size_t i=0;i<p.as.a.count;i++) cx_free_pod(p.as.a.items[i]);
      cx_free(p.as.a.items); break;
    case CX_OBJ:
      for(size_t i=0;i<p.as.o.count;i++){
        cx_free((void*)p.as.o.keys[i]); cx_free_pod(p.as.o.vals[i]);
      }
      cx_free(p.as.o.keys); cx_free(p.as.o.vals); break;
    case CX_HANDLE:
      if(p.as.h){ if(p.as.h->dtor) p.as.h->dtor(p.as.h->ptr); cx_free(p.as.h); }
      break;
    default: break;
  }
}

/* R4: typed failure helpers. Never return success for work that did not happen. */
static inline cx_pod cx_fail(const char* err){
  const char* k[] = {"ok","err"};
  cx_pod v[] = { cx_bool(false), cx_str(err) };
  return cx_obj(k, v, 2);
}
static inline cx_pod cx_unsupported(const char* method){
  char buf[192]; snprintf(buf, sizeof buf, "unsupported: %s", method);
  return cx_fail(buf);
}

/* R5 + lifecycle. CX_PLUGIN emits every required symbol with safe defaults. */
#define CX_PLUGIN_PROBE(NAME,VER,DESC,PROBE,CAPS)                                  \
  cx_plugin_info cppux_plugin_abi(void){                                           \
    cx_plugin_info i = {CX_ABI_VERSION,NAME,VER,DESC}; return i; }                 \
  int  cx_component_load(void){ return 0; }                                        \
  int  cx_component_init(void){ return 0; }                                        \
  void cx_component_start(void){}                                                  \
  void cx_component_stop(void){}                                                   \
  cx_pod cx_available(const cx_pod* a, size_t n){ (void)a;(void)n;                  \
    return cx_bool((PROBE)()); }                                                   \
  cx_pod cx_caps(const cx_pod* a, size_t n){ (void)a;(void)n; return (CAPS)(); }

static inline bool cx__always(void){ return true; }
static inline cx_pod cx__nocaps(void){ return cx_obj(NULL,NULL,0); }
#define CX_PLUGIN(NAME,VER,DESC) CX_PLUGIN_PROBE(NAME,VER,DESC,cx__always,cx__nocaps)
#endif
```

**Calling convention** — what the generated bridge and the VM both call:

| Kind | C symbol |
|---|---|
| sync `def f(a,b) -> r` | `cx_pod cx_f(const cx_pod* args, size_t nargs)` |
| async `def f(a) -> r callback cb(...)` | `void cx_f(const cx_pod* args, size_t nargs, cx_callback done, void* ctx)` |
| capability | `cx_pod cx_available(const cx_pod*, size_t)`, `cx_pod cx_caps(const cx_pod*, size_t)` |
| lifecycle | `cx_component_load / init / start / stop` |

**Ownership.** Input args belong to the bridge and are valid only for the call; async plugins must copy anything they keep. Returned strings, arrays, objects, and handles are `cx_alloc`'d by the plugin and freed by the bridge with `cx_free_pod` after conversion to `cppux::value`. Handles carry a destructor so native resources are released deterministically.

---

## 3. Two-way header emission

The `.cxmanifest` is the single source of truth. Both sides are checked against it.

```bash
# Producer side: scaffold a component that does not exist yet, from its import declaration
gen-desktop component weather --kind service --level L2 --from-import main.cx --out ./scaffold
```

```
scaffold/weather/
├── weather.cpp          # abstract-template skeleton (rename to .c for pure C)
├── weather.cxmanifest   # name, abi, kind, level, platforms, entry_points
└── CMakeLists.txt       # builds the shared library
```

```json
{
  "name": "weather", "abi": 1, "kind": "service", "level": "L2",
  "platforms": ["linux","windows","macos","mobile"],
  "entry_points": { "current": "(string)->object cb(object,string)" }
}
```

```bash
# Consumer side: emitted during every build
gen-desktop build device.yaml --out out
# -> out/gen/imports/weather.hpp    error-checked loader + marshalling methods
# -> out/gen/host_registry.cpp      bindings shared by AOT and VM
```

The workflow is: **declare the import with signatures -> scaffold the producer -> implement -> both sides verified against the same manifest at load time.** Marshalling is never hand-written on either side.

For pure C, replace the scaffolded `.cpp` with your `.c`, keep the manifest and CMake, and use `CX_PLUGIN` instead of the C++ template. Both produce the same binary contract.

---

## 4. How parameters travel

The AOT backend and the embedded VM use **one host registry**, so a plugin behaves identically in either mode.

```
AOT:  script call -> generated bridge -> host::call_sync  -> cx_f(args, n)
VM :  CALL_HOST   -> host::registry   -> host::call_sync  -> cx_f(args, n)
```

Generated bridge, sync entry:

```cpp
// out/gen/imports/greet.hpp (excerpt)
class greet_t : public cppux::plugin_base {
public:
  static constexpr uint32_t k_abi = 1;
  void load() override {
    open_library("greet");                                    // E401 if missing
    auto info = require_symbol<cx_plugin_info()>("cppux_plugin_abi");
    if (info.abi != k_abi) fail("E403", "ABI mismatch");       // E403
    verify_signatures(info.describe_json, R"({"hello":"(string)->string"})"); // E404
    require_symbol<void*>("cx_hello");                        // E402 if absent
    require_symbol<void*>("cx_available");
    require_symbol<void*>("cx_caps");
    if (auto p = try_symbol<int(*)()>("cx_component_init")) p();
  }
  cppux::value hello(cppux::value name) {
    return cppux::host::call_sync(lib_, "cx_hello", name);
  }
};
```

Async entries pass a trampoline. The plugin works on its own thread; the trampoline converts, frees, and posts the resume to the UI loop, which resumes an AOT coroutine or a VM frame:

```cpp
static void trampoline(void* ctx, cx_pod result, const char* err) {
  auto* c = static_cast<resume_ctx*>(ctx);
  cppux::value v = unmarshal(result);      // takes ownership of the data
  cx_free_pod(result);                     // plugin allocation released here
  std::string e = err ? err : "";
  cppux::loop::post([c, v, e]{ c->resume(v, e); delete c; });
}
```

Full path for `ok, err = await weather.current("Paris")`:

```
CXScript -> co_await / AWAIT -> marshal(value -> cx_pod) -> cx_current(args, cb, ctx)
         -> plugin worker thread (libcurl) -> done(ctx, cx_pod, err)
         -> trampoline: unmarshal + cx_free_pod -> loop::post -> resume
```

---

## 5. Guided tour: empty directory to running device

Follow every step. The plugin is `greet` — small enough to verify by eye, complete enough to exercise the whole pipeline.

### Step 0 — check the environment

```bash
$ gen-desktop doctor
host: linux/x86_64   download: disabled
  OK   g++                  /usr/bin/g++
  OK   gcc                  /usr/bin/gcc
  OK   cmake                /usr/bin/cmake
  MISS fontgen              cppux-fontgen
  OK   py:yaml
  OK   py:jsonschema
```

`fontgen` is missing but this device does not use bitmap fonts, so it will never be required. If it were, the build would stop with exit code 10 until you install it or pass `--download fontgen`.

### Step 1 — create the project

```bash
mkdir -p tour/apps tour/vendor/plugins tour/assets
cd tour
```

### Step 2 — declare the device

```yaml
# device.yaml
apiVersion: cppux/v1
kind: dashboard
metadata: { name: tour, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: application, controls: painted }
interaction: { pointer: true, keyboard: true, focus_ring: standard, target_min: 44px }
paths:
  plugins: [./vendor/plugins]
  runtime: { plugin_dirs: ["@exe/plugins"] }
```

### Step 3 — declare the import before the plugin exists

```python
# main.cx
from "lib::ui" import ui
from "lib:greet" import greet:
    def hello(name: str) -> string
    def add(a: number, b: number) -> number

on create:
    ui.toast(greet.hello("Ada"))
    ui.set("#sum", text=str(greet.add(2, 3)))
```

### Step 4 — validate the definition

```bash
$ gen-desktop lint device.yaml --strict
$ echo $?
0
```

Lint checks schema and semantics. Plugin resolution happens later, at build time.

### Step 5 — scaffold the producer from the declaration

```bash
$ gen-desktop component greet --kind plugin --level L3 --from-import main.cx --out ./scaffold
scaffold/greet
```

```bash
$ cat scaffold/greet/greet.cxmanifest
{
  "name": "greet",
  "abi": 1,
  "kind": "plugin",
  "level": "L3",
  "platforms": ["linux","windows","macos","mobile"],
  "entry_points": {
    "hello": "(string)->string",
    "add": "(number,number)->number"
  }
}
```

The signatures came from your import block. You did not type them twice.

### Step 6 — implement in C

Replace the scaffolded source with `scaffold/greet/greet.c`:

```c
#include "cppux_plugin_sdk.h"
#include <stdio.h>

CX_PLUGIN("greet","1.0.0",
  "{\"hello\":\"(string)->string\",\"add\":\"(number,number)->number\"}")

cx_pod cx_hello(const cx_pod* a, size_t n){
  char buf[256];
  snprintf(buf, sizeof buf, "Hello, %s!", n ? cx_as_str(a[0]) : "world");
  return cx_str(buf);
}
cx_pod cx_add(const cx_pod* a, size_t n){
  if (n < 2) return cx_fail("invalid: add expects two numbers");
  return cx_num(cx_as_num(a[0]) + cx_as_num(a[1]));
}
```

### Step 7 — build and place the shared library

```bash
gcc -shared -fPIC -I./scaffold/greet scaffold/greet/greet.c -o vendor/plugins/libgreet.so
```

Or let the scaffold's CMake do it. On Windows the same C produces `.dll` (`cl /LD`), on macOS `.dylib` (`clang -dynamiclib`); the loader resolves the extension per OS.

### Step 8 — build the device, AOT

```bash
$ gen-desktop build device.yaml --script-mode aot --out out/aot
out/aot/bin/tour
```

Inspect what the compiler produced:

```bash
$ ls out/aot/gen
abi/  app.cpp  host_registry.cpp  imports/  imports.inc  imports_load.cpp  tour.cpp
$ ls out/aot/bin/plugins
libgreet.so
```

The plugin was copied into the tree automatically because `paths.plugins` declared it.

### Step 9 — build the same device on the VM

```bash
$ gen-desktop build device.yaml --script-mode vm --out out/vm
out/vm/bin/tour
```

Same script, same plugin, different backend. Confirm the call site:

```bash
$ gen-desktop bytecode main.cx -o main.cxb
main.cxb (412 bytes, 3 funcs)
$ gen-desktop dis main.cxb | grep CALL_HOST
  00027  CALL_HOST      1 4 1
```

`CALL_HOST` resolves through the same host registry the AOT bridge uses. One plugin, two backends, identical behavior.

### Step 10 — render a preview

```bash
$ gen-desktop preview device.yaml out/aot/preview.png
preview device.yaml -> out/aot/preview.png
(headless build + run; deterministic with --at)
```

### Step 11 — check conformance

```bash
$ gen-desktop conform --target linux
conformance target=linux libs=28
  signature      catalog OK
  availability   catalog OK
  degradation    catalog OK
  ...
catalog invariants pass. Run the runtime suite on the target to complete conformance.
```

### Step 12 — package

```bash
$ gen-desktop package device.yaml --format tar --out out/aot
out/aot/package/tour-1.0.0-x86_64.tar.gz
```

The archive carries `bin/tour`, `bin/plugins/libgreet.so`, and the hashed resource tree.

### Step 13 — see the contract enforced

Remove the plugin and rebuild:

```bash
$ mv vendor/plugins/libgreet.so /tmp && gen-desktop build device.yaml --out out/broken
error E401: component 'greet' not found in ['/…/tour/vendor/plugins']
  supply it, or re-run with --download greet=URL
$ echo $?
7
```

Nothing was silently skipped. Restore it:

```bash
mv /tmp/libgreet.so vendor/plugins/
```

**Tour complete.** You declared an API, generated the producer from it, implemented in C, built for two backends, verified, and packaged — with the manifest checking both sides at load time.

---

## 6. Five components, easy to hard

### 1. `greet` — synchronous scalars

Shown in full in the tour. Teaches the ABI export, scalar marshalling, and the scaffold-to-import loop.

```bash
gcc -shared -fPIC greet.c -o libgreet.so
```

```python
from "lib:greet" import greet:
    def hello(name: str) -> string
    def add(a: number, b: number) -> number
```

---

### 2. `stats` — arrays in, records out

Teaches composite marshalling in both directions.

```c
/* stats.c */
#include "cppux_plugin_sdk.h"
CX_PLUGIN("stats","1.0.0",
  "{\"sum\":\"(array)->number\",\"mean\":\"(array)->number\",\"summary\":\"(array)->object\"}")

static double total(cx_pod arr){
  double s = 0;
  if (arr.tag == CX_ARR)
    for (size_t i=0;i<arr.as.a.count;i++) s += cx_as_num(arr.as.a.items[i]);
  return s;
}
cx_pod cx_sum(const cx_pod* a, size_t n){ return cx_num(total(a[0])); }
cx_pod cx_mean(const cx_pod* a, size_t n){
  size_t c = a[0].tag==CX_ARR ? a[0].as.a.count : 0;
  return cx_num(c ? total(a[0])/c : 0);
}
cx_pod cx_summary(const cx_pod* a, size_t n){
  cx_pod arr = a[0];
  size_t c = arr.tag==CX_ARR ? arr.as.a.count : 0;
  double mn = c ? cx_as_num(arr.as.a.items[0]) : 0, mx = mn, s = 0;
  for (size_t i=0;i<c;i++){
    double v = cx_as_num(arr.as.a.items[i]); s += v;
    if (v<mn) mn=v; if (v>mx) mx=v;
  }
  const char* keys[] = {"count","sum","mean","min","max"};
  cx_pod vals[] = { cx_num((double)c), cx_num(s), cx_num(c?s/c:0), cx_num(mn), cx_num(mx) };
  return cx_obj(keys, vals, 5);
}
```

```bash
gcc -shared -fPIC stats.c -o libstats.so
```

```python
from "lib:stats" import stats:
    def summary(xs: array) -> object
on create:
    r = stats.summary([4, 8, 15, 16, 23, 42])
    ui.toast(f"mean={r.mean} min={r.min} max={r.max}")
```

---

### 3. `filedigest` — file I/O and error-as-value

Teaches paths as strings, a native dependency, and R4: the record carries success or a typed failure. The language has no exceptions across the boundary.

```c
/* filedigest.c */
#include "cppux_plugin_sdk.h"
#include <openssl/evp.h>
#include <stdio.h>
CX_PLUGIN("filedigest","1.0.0","{\"sha256\":\"(string)->object\"}")

static cx_pod result(bool ok, const char* hex, const char* err){
  const char* k[] = {"ok","sha256","err"};
  cx_pod v[] = { cx_bool(ok), cx_str(hex), cx_str(err) };
  return cx_obj(k, v, 3);
}
cx_pod cx_sha256(const cx_pod* a, size_t n){
  FILE* f = fopen(cx_as_str(a[0]), "rb");
  if (!f) return result(false, "", "notfound: cannot open file");
  EVP_MD_CTX* ctx = EVP_MD_CTX_new();
  EVP_DigestInit_ex(ctx, EVP_sha256(), NULL);
  unsigned char buf[65536], md[EVP_MAX_MD_SIZE]; unsigned mdlen = 0; size_t r;
  while ((r = fread(buf,1,sizeof buf,f)) > 0) EVP_DigestUpdate(ctx, buf, r);
  EVP_DigestFinal_ex(ctx, md, &mdlen);
  EVP_MD_CTX_free(ctx); fclose(f);
  char hex[2*EVP_MAX_MD_SIZE+1];
  for (unsigned i=0;i<mdlen;i++) sprintf(hex+2*i, "%02x", md[i]);
  hex[2*mdlen] = 0;
  return result(true, hex, "");
}
```

```bash
gcc -shared -fPIC filedigest.c -o libfiledigest.so -lcrypto
```

```python
from "lib:filedigest" import filedigest:
    def sha256(path: str) -> object
on create:
    r = filedigest.sha256("/etc/os-release")
    if r.ok:
        ui.toast(r.sha256)
    else:
        ui.toast(f"hash failed: {r.err}")
```

Declare the filesystem capability if the device also writes:

```yaml
capabilities: { fs.write: false }
```

---

### 4. `weather` — async HTTP, worker thread, JSON to record

Teaches `cx_callback`, copying arguments before threading, and completing on the UI loop. Uses Open-Meteo (no API key) and libcurl. The JSON extraction is a demo parser; use cJSON in production.

```c
/* weather.c */
#include "cppux_plugin_sdk.h"
#include <curl/curl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
CX_PLUGIN("weather","1.0.0","{\"current\":\"(string)->object cb(object,string)\"}")

typedef struct { char* data; size_t len; } buf_t;
static size_t wr(void* p,size_t s,size_t nm,void* u){
  buf_t* b=u; size_t add=s*nm;
  b->data=realloc(b->data,b->len+add+1);
  memcpy(b->data+b->len,p,add); b->len+=add; b->data[b->len]=0; return add;
}
static char* http_get(const char* url){
  buf_t b={0}; CURL* c=curl_easy_init();
  curl_easy_setopt(c,CURLOPT_URL,url);
  curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,wr);
  curl_easy_setopt(c,CURLOPT_WRITEDATA,&b);
  curl_easy_setopt(c,CURLOPT_TIMEOUT,15L);
  CURLcode r=curl_easy_perform(c); curl_easy_cleanup(c);
  if(r!=CURLE_OK){ free(b.data); return NULL; }
  return b.data;
}
static int find_num(const char* j,const char* key,double* out){
  char pat[64]; snprintf(pat,sizeof pat,"\"%s\":",key);
  const char* p=strstr(j,pat); if(!p) return 0;
  *out=strtod(p+strlen(pat),NULL); return 1;
}
static const char* condition(int code){
  if(code==0) return "Clear";
  if(code<=3) return "Partly cloudy";
  if(code<=48) return "Fog";
  if(code<=67) return "Rain";
  if(code<=77) return "Snow";
  return "Showers";
}
typedef struct { char* city; cx_callback done; void* ctx; } job_t;

static void* work(void* arg){
  job_t* j=arg;
  char geo[512];
  snprintf(geo,sizeof geo,"https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1",j->city);
  char* g=http_get(geo);
  if(!g){ j->done(j->ctx,cx_null(),"io: geocode request failed"); goto out; }
  double lat=0,lon=0;
  if(!find_num(g,"latitude",&lat)||!find_num(g,"longitude",&lon)){
    free(g); j->done(j->ctx,cx_null(),"notfound: city"); goto out;
  }
  free(g);
  char url[512];
  snprintf(url,sizeof url,
    "https://api.open-meteo.com/v1/forecast?latitude=%f&longitude=%f&current_weather=true",lat,lon);
  char* w=http_get(url);
  if(!w){ j->done(j->ctx,cx_null(),"io: forecast request failed"); goto out; }
  double t=0,wind=0,code=0;
  find_num(w,"temperature",&t); find_num(w,"windspeed",&wind); find_num(w,"weathercode",&code);
  free(w);
  const char* keys[]={"city","temp_c","wind_kph","condition"};
  cx_pod vals[]={ cx_str(j->city), cx_num(t), cx_num(wind), cx_str(condition((int)code)) };
  j->done(j->ctx, cx_obj(keys,vals,4), NULL);
out:
  free(j->city); free(j); return NULL;
}

void cx_current(const cx_pod* a,size_t n,cx_callback done,void* ctx){
  job_t* j=cx_alloc(sizeof*j);
  j->city=cx_strdup(cx_as_str(a[0]));   /* args are valid only during the call */
  j->done=done; j->ctx=ctx;
  pthread_t th; pthread_create(&th,NULL,work,j); pthread_detach(th);
}
```

```bash
gcc -shared -fPIC weather.c -o libweather.so -lcurl -lpthread
```

```python
from "lib:weather" import weather:
    def current(city: str) -> object callback done(ok: object, err: string)
from "material:rounded" import icons:
    names = ["warning"]

on create:
    w, err = await weather.current("Paris")
    if err == "":
        ui.set("#temp", text=f"{w.temp_c} C, {w.condition}")
    else:
        ui.toast(f"Weather unavailable: {err}", icon=icons.warning)

on tick(600000ms):
    w, err = await weather.current("Paris")
    if err == "":
        ui.set("#temp", text=f"{w.temp_c} C")
```

If the device fetches over the network, declare it:

```yaml
capabilities: { net.connect: true }
```

---

### 5. `crypto` — async AES-256-GCM with opaque handles

Teaches `CX_HANDLE` with a destructor, binary data as base64, authenticated encryption, and key lifetime. Uses OpenSSL EVP. **Never implement primitives yourself.**

```c
/* crypto.c */
#include "cppux_plugin_sdk.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <pthread.h>
#include <stdio.h>
CX_PLUGIN("cppux-crypto","1.0.0",
  "{\"derive\":\"(string,string)->handle\","
  "\"encrypt\":\"(handle,string)->object cb(object,string)\","
  "\"decrypt\":\"(handle,string,string,string)->string cb(string,string)\"}")

typedef struct { unsigned char k[32]; } key_t;
static void key_dtor(void* p){ OPENSSL_cleanse(p,sizeof(key_t)); free(p); }

static cx_pod b64(const unsigned char* d,int n){
  int cap=4*((n+2)/3)+1; char* o=cx_alloc(cap);
  int l=EVP_EncodeBlock((unsigned char*)o,d,n); o[l]=0;
  cx_pod p=cx_str(o); cx_free(o); return p;
}
static unsigned char* unb64(const char* s,int* out){
  int n=(int)strlen(s); unsigned char* o=cx_alloc(n+1);
  int l=EVP_DecodeBlock(o,(const unsigned char*)s,n); *out=l; return o;
}

cx_pod cx_derive(const cx_pod* a,size_t n){
  key_t* k=cx_alloc(sizeof*k);
  const char* pass=cx_as_str(a[0]); const char* salt=cx_as_str(a[1]);
  PKCS5_PBKDF2_HMAC(pass,(int)strlen(pass),(const unsigned char*)salt,(int)strlen(salt),
                    600000,EVP_sha256(),32,k->k);
  return cx_handle(k,key_dtor);
}

typedef struct { key_t* key; char* text; char* nonce; char* ct; char* tag;
                 int encrypt; cx_callback done; void* ctx; } job_t;

static void* work(void* arg){
  job_t* j=arg;
  if(j->encrypt){
    unsigned char nonce[12], tag[16]; RAND_bytes(nonce,12);
    EVP_CIPHER_CTX* c=EVP_CIPHER_CTX_new();
    EVP_EncryptInit_ex(c,EVP_aes_256_gcm(),NULL,NULL,NULL);
    EVP_CIPHER_CTX_ctrl(c,EVP_CTRL_GCM_SET_IVLEN,12,NULL);
    EVP_EncryptInit_ex(c,NULL,NULL,j->key->k,nonce);
    int len=(int)strlen(j->text), outl=0; unsigned char* ct=cx_alloc(len+16);
    EVP_EncryptUpdate(c,ct,&outl,(const unsigned char*)j->text,len); int ctlen=outl;
    EVP_EncryptFinal_ex(c,ct+outl,&outl); ctlen+=outl;
    EVP_CIPHER_CTX_ctrl(c,EVP_CTRL_GCM_GET_TAG,16,tag);
    EVP_CIPHER_CTX_free(c);
    const char* keys[]={"nonce","ciphertext","tag"};
    cx_pod vals[]={ b64(nonce,12), b64(ct,ctlen), b64(tag,16) };
    j->done(j->ctx, cx_obj(keys,vals,3), NULL);
    cx_free(ct);
  } else {
    int nl,cl,tl;
    unsigned char* nonce=unb64(j->nonce,&nl);
    unsigned char* ct=unb64(j->ct,&cl);
    unsigned char* tag=unb64(j->tag,&tl);
    EVP_CIPHER_CTX* c=EVP_CIPHER_CTX_new();
    EVP_DecryptInit_ex(c,EVP_aes_256_gcm(),NULL,NULL,NULL);
    EVP_CIPHER_CTX_ctrl(c,EVP_CTRL_GCM_SET_IVLEN,12,NULL);
    EVP_DecryptInit_ex(c,NULL,NULL,j->key->k,nonce);
    unsigned char* pt=cx_alloc(cl+16); int outl=0,ptlen=0;
    EVP_DecryptUpdate(c,pt,&outl,ct,cl); ptlen=outl;
    EVP_CIPHER_CTX_ctrl(c,EVP_CTRL_GCM_SET_TAG,16,tag);
    int ok=EVP_DecryptFinal_ex(c,pt+outl,&outl); ptlen+=outl;
    EVP_CIPHER_CTX_free(c);
    if(ok>0){ pt[ptlen]=0; j->done(j->ctx,cx_str((char*)pt),NULL); }
    else j->done(j->ctx,cx_null(),"denied: authentication failed");
    cx_free(pt); cx_free(nonce); cx_free(ct); cx_free(tag);
  }
  free(j->text); free(j->nonce); free(j->ct); free(j->tag); free(j);
  return NULL;
}
static void spawn(job_t* j){ pthread_t th; pthread_create(&th,NULL,work,j); pthread_detach(th); }

void cx_encrypt(const cx_pod* a,size_t n,cx_callback done,void* ctx){
  key_t* k=cx_as_handle(a[0]);
  if(!k){ done(ctx,cx_null(),"invalid: key handle"); return; }
  job_t* j=cx_alloc(sizeof*j); memset(j,0,sizeof*j);
  j->key=k; j->text=cx_strdup(cx_as_str(a[1])); j->encrypt=1; j->done=done; j->ctx=ctx;
  spawn(j);
}
void cx_decrypt(const cx_pod* a,size_t n,cx_callback done,void* ctx){
  key_t* k=cx_as_handle(a[0]);
  if(!k){ done(ctx,cx_null(),"invalid: key handle"); return; }
  job_t* j=cx_alloc(sizeof*j); memset(j,0,sizeof*j);
  j->key=k; j->nonce=cx_strdup(cx_as_str(a[1])); j->ct=cx_strdup(cx_as_str(a[2]));
  j->tag=cx_strdup(cx_as_str(a[3])); j->encrypt=0; j->done=done; j->ctx=ctx;
  spawn(j);
}
```

```bash
gcc -shared -fPIC crypto.c -o libcppux-crypto.so -lcrypto -lpthread
```

```python
from "lib:cppux-crypto" import crypto:
    def derive(pass: str, salt: str) -> handle
    def encrypt(key: handle, text: str) -> object callback done(ok: object, err: string)
    def decrypt(key: handle, nonce: str, ct: str, tag: str) -> string callback done(ok: string, err: string)

on create:
    key = crypto.derive("correct horse battery staple", "atrium-salt")
    box, err = await crypto.encrypt(key, "secret message")
    if err == "":
        plain, err2 = await crypto.decrypt(key, box.nonce, box.ciphertext, box.tag)
        ui.toast(plain if err2 == "" else f"decrypt failed: {err2}")
```

```yaml
capabilities: { crypto: true }
security:
  at_rest: aes-256-gcm
  key_derivation: pbkdf2-sha256
  iterations: 600000
  envelope: true
```

The handle's destructor runs when the script's `key` value is released, cleansing the key material. Binary ciphertext travels as base64; for large payloads return a `CX_HANDLE` to a buffer instead.

---

## 7. Building, placing, loading

**Build** each against the SDK with its native dependencies:

```bash
gcc -shared -fPIC greet.c      -o libgreet.so
gcc -shared -fPIC stats.c      -o libstats.so
gcc -shared -fPIC filedigest.c -o libfiledigest.so -lcrypto
gcc -shared -fPIC weather.c    -o libweather.so    -lcurl -lpthread
gcc -shared -fPIC crypto.c     -o libcppux-crypto.so -lcrypto -lpthread
```

**Place** where the definition declares:

```yaml
paths:
  plugins: [./vendor/plugins]
  runtime: { plugin_dirs: ["@exe/plugins"] }
```

The compiler copies them into `out/bin/plugins/`. Runtime paths must be `@exe`-relative or explicit absolute (E421); imports resolved outside declared search paths are E420.

**Load** at init with full verification:

```
locate in baked plugin dirs
  -> dlopen / LoadLibrary
  -> cppux_plugin_abi()
  -> ABI check                      E403
  -> signature check vs manifest    E404
  -> bind each cx_*                 E402
  -> require cx_available, cx_caps
  -> cx_component_init()
  -> register host bindings for AOT and VM
```

**Isolate third-party code.** First-party components may link in-process; third-party components should build with `--app-mode module` so a crash cannot take down the shell.

**Remote components.** A URL-sourced plugin must pin `sha256` (E430), use HTTPS unless `--allow-insecure` (E431), and survive traversal-guarded extraction (E433). Under a locked installation policy it must come from the trusted repository.

```bash
gen-desktop build device.yaml --download greet=https://example.com/libgreet.so
```

Without a source, the compiler says exactly what to supply (E925) rather than guessing.

---

## 8. Degradation and conformance

R4 in practice: a plugin that cannot do the work says so.

```c
cx_pod cx_dial(const cx_pod* a, size_t n){
  if (!modem_present()) return cx_unsupported("dial");
  ...
}
```

```python
ok, err = await telephony.dial("5551234")
# ok = False, err = "unsupported: dial"   on a machine with no modem
```

Declare requirements so the failure happens at build time, not in the field:

```yaml
requires:
  libraries:
    - { name: telephony, level: L2, on: mobile }
    - { name: weather,   level: L3, optional: true }
```

Unknown library is E160; a required library with no backend on the target is E161.

Run the suite:

```bash
gen-desktop libs list
gen-desktop libs show weather
gen-desktop conform --target linux
gen-desktop conform --lib weather --target mobile
```

| Test | Assertion |
|---|---|
| signature | manifest entry points match `describe_json` exactly |
| availability | `cx_available` agrees with the real probe |
| degradation | every unsupported call returns a typed failure |
| async | callback resumes on the UI loop; args copied before threading |
| handles | destructors run; no leak across 10,000 cycles |
| capability | gated calls fail without the grant |
| threads | no blocking on the UI loop; no allocation in RT callbacks |
| parity | identical outputs across platforms for deterministic inputs |
| backend swap | replacing an implementation changes nothing above the facade |

---

## 9. Troubleshooting

| Symptom | Code | Cause | Fix |
|---|---|---|---|
| component not found | 7 / E401 | not in `paths.plugins` | place it, or `--download name=URL` |
| missing symbol | E402 | entry point not exported | check the `cx_` prefix and spelling |
| ABI mismatch | E403 | built against another ABI | rebuild with `CX_ABI_VERSION 1` |
| signature mismatch | E404 | manifest differs from `describe_json` | re-scaffold or align both |
| no download source | E925 | `--download name` without a URL | `--download name=URL` or `--download-from` |
| missing toolchain | 10 / E920 | compiler absent | install it, or `--download` |
| sha256 mismatch | 7 / E430 | wrong pin or corrupted payload | correct the pin |
| capability not declared | E310 | plugin call needs a grant | add it to `capabilities:` |
| plugin crashes the shell | — | in-process third-party code | rebuild with `--app-mode module` |
| works in AOT, not VM | — | method dispatch mismatch | ensure calls go through the host registry, not direct symbols |

---

## 10. What each example teaches

| # | Plugin | New concept |
|---|---|---|
| 1 | `greet` | ABI export, scalar marshalling, scaffold to import (full tour) |
| 2 | `stats` | arrays in, records out |
| 3 | `filedigest` | file I/O, native dependency, error-as-value |
| 4 | `weather` | async callback, worker thread, argument copying, HTTP and JSON |
| 5 | `crypto` | opaque handles with destructors, binary/base64, authenticated encryption |

Together they cover the entire marshalling surface — scalars, composites, typed failures, async callbacks, and native handles — which is exactly what `import` exposes to the scripting language, identically in the AOT backend and the embedded VM.

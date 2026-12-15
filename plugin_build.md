# Writing C Components for the `import` Command

Five worked plugins, easiest to hardest, all in **C** against the CPPUX 1.0 plugin ABI. They extend CXScript with new capabilities; the compiler turns script calls into C++ that marshals arguments across the C boundary and back. One is encryption, one fetches weather.

Before the examples, three things make them possible: the **C ABI/SDK**, the **two-way header emission**, and the **marshalling path** from script to C.

---

## 1. The C ABI and SDK

Every plugin is a shared library exporting `cppux_plugin_abi()` plus one C symbol per declared entry point. The bridge and the plugin share this header:

```c
/* cppux_plugin_sdk.h — the CPPUX 1.0 C plugin contract */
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
    struct { const char* p; size_t len; }        s;
    struct { cx_pod* items; size_t count; }      a;
    struct { const char** keys; cx_pod* vals; size_t count; } o;
    cx_handle_box* h;
  } as;
};

typedef void (*cx_callback)(void* ctx, cx_pod result, const char* error);
typedef struct { uint32_t abi; const char* name; const char* version;
                 const char* describe_json; } cx_plugin_info;

/* returned composite/string data is cx_alloc'd; the bridge frees it after conversion */
static inline void* cx_alloc(size_t n){ return malloc(n); }
static inline void  cx_free(void* p){ free(p); }
static inline char* cx_strdup(const char* s){ size_t n=strlen(s); char* r=cx_alloc(n+1); memcpy(r,s,n+1); return r; }

static inline cx_pod cx_null(void){ cx_pod p; p.tag=CX_NULL; return p; }
static inline cx_pod cx_bool(bool b){ cx_pod p; p.tag=CX_BOOL; p.as.b=b; return p; }
static inline cx_pod cx_num(double n){ cx_pod p; p.tag=CX_NUM; p.as.n=n; return p; }
static inline cx_pod cx_str(const char* s){ cx_pod p; p.tag=CX_STR; p.as.s.p=cx_strdup(s); p.as.s.len=strlen(s); return p; }
static inline cx_pod cx_handle(void* ptr,void(*dtor)(void*)){ cx_handle_box* b=cx_alloc(sizeof*b); b->ptr=ptr; b->dtor=dtor; cx_pod p; p.tag=CX_HANDLE; p.as.h=b; return p; }

static inline double      cx_as_num(cx_pod p){ return p.tag==CX_NUM ? p.as.n : 0; }
static inline const char* cx_as_str(cx_pod p){ return p.tag==CX_STR ? p.as.s.p : ""; }

static inline cx_pod cx_arr(cx_pod* items,size_t n){ cx_pod p; p.tag=CX_ARR; p.as.a.items=cx_alloc(n*sizeof(cx_pod)); memcpy(p.as.a.items,items,n*sizeof(cx_pod)); p.as.a.count=n; return p; }
static inline cx_pod cx_obj(const char** keys,cx_pod* vals,size_t n){
  cx_pod p; p.tag=CX_OBJ; p.as.o.keys=cx_alloc(n*sizeof(char*)); p.as.o.vals=cx_alloc(n*sizeof(cx_pod));
  for(size_t i=0;i<n;i++){ p.as.o.keys[i]=cx_strdup(keys[i]); p.as.o.vals[i]=vals[i]; }
  p.as.o.count=n; return p;
}
static inline void cx_free_pod(cx_pod p){
  switch(p.tag){
    case CX_STR: cx_free((void*)p.as.s.p); break;
    case CX_ARR: for(size_t i=0;i<p.as.a.count;i++) cx_free_pod(p.as.a.items[i]); cx_free(p.as.a.items); break;
    case CX_OBJ: for(size_t i=0;i<p.as.o.count;i++){ cx_free((void*)p.as.o.keys[i]); cx_free_pod(p.as.o.vals[i]); } cx_free(p.as.o.keys); cx_free(p.as.o.vals); break;
    case CX_HANDLE: if(p.as.h){ if(p.as.h->dtor) p.as.h->dtor(p.as.h->ptr); cx_free(p.as.h); } break;
    default: break;
  }
}

#define CX_PLUGIN(NAME,VER,DESC) \
  cx_plugin_info cppux_plugin_abi(void){ cx_plugin_info i={CX_ABI_VERSION,NAME,VER,DESC}; return i; }
#endif
```

**Calling convention** (what the generated C++ bridge calls):

| Kind | C symbol signature |
|---|---|
| sync `fn f(a,b)->r` | `cx_pod cx_f(const cx_pod* args, size_t nargs)` |
| async `fn f(a)->r callback cb(...)` | `void cx_f(const cx_pod* args, size_t nargs, cx_callback done, void* ctx)` |

**Ownership rules:** input args belong to the bridge and are valid only for the call (async plugins must copy what they keep). Returned strings/arrays/objects/handles are `cx_alloc`'d by the plugin and freed by the bridge via `cx_free_pod` after conversion to `cppux::value`. Handles carry a destructor so native resources are released deterministically.

---

## 2. How the tool emits headers for the API

Codegen runs in **both directions**, and the `.cxmanifest` is the single source of truth both sides are checked against.

```bash
# Producer side: scaffold a component that doesn't exist yet, from its import signature
cppux-build imports --scaffold lib:weather
```
```
scaffold/weather/
├── weather.h            ← header class to implement (one method per entry point)
├── weather.c            ← cppux_plugin_abi + cx_* stubs returning CX_NULL + TODO markers
├── weather.cxmanifest   ← signature manifest (verified at load time)
└── CMakeLists.txt       ← builds the shared library against cppux_plugin_sdk.h
```

The scaffolded manifest for weather:
```json
{ "name": "weather", "abi": 1,
  "entry_points": { "current": "(string)->object cb(object,string)" } }
```

```bash
# Consumer side: during build, the compiler emits the C++ bridge for every import
cppux-build build desktop.yaml --out out
# → out/gen/imports/weather.hpp   (error-checked loader + marshalling methods)
```

So the workflow is: **declare the import with signatures → `--scaffold` emits the C header/stubs you implement → the desktop's generated C++ bridge and your C plugin are verified against the same manifest at load time.** Marshalling code is never hand-written on either side.

---

## 3. How parameters travel: script → C++ → C

When you write `greet.hello("Ada")` in CXScript, the emitter produces C++ that calls the generated bridge. The bridge marshals `cppux::value` → `cx_pod`, calls the C symbol, and unmarshals the result:

```cpp
// generated out/gen/imports/greet.hpp (excerpt)
class greet_t : public cppux::plugin_base {
public:
  void load() override {
    open_library("greet");                                   // E401 if missing
    auto info = require_symbol<cx_plugin_info()>("cppux_plugin_abi");
    if (info.abi != 1) fail("E403", "ABI mismatch");          // E403
    verify_signatures(info.describe_json, manifest_);         // E404
    bind<cx_hello_fn>("cx_hello");                            // E402 if absent
  }
  cppux::value hello(cppux::value name) {
    cx_pod args[1] = { marshal(name) };                       // value → cx_pod
    cx_pod r = cx_hello(args, 1);                             // call C
    cppux::value out = unmarshal(r);                          // cx_pod → value
    cx_free_pod(r);                                           // plugin alloc freed here
    return out;
  }
};
```

For an **async** entry (weather, crypto), the bridge passes a trampoline; the plugin does work on its own thread and calls `done`, which converts the result and resumes the awaiting C++20 coroutine on the UI loop:

```cpp
cppux::awaitable<cppux::value> current(cppux::value city) {
  return cppux::make_awaitable([this, city](cppux::resume_fn resume) {
    cx_pod args[1] = { marshal(city) };
    cx_current(args, 1, &trampoline, new resume_ctx{resume});  // returns immediately
  });
}
static void trampoline(void* ctx, cx_pod result, const char* err) {
  auto* c = static_cast<resume_ctx*>(ctx);
  cppux::value v = unmarshal(result);                          // owns the data
  cx_free_pod(result);
  std::string e = err ? err : "";
  cppux::loop::post([c, v, e]{ c->resume(v, e); delete c; });  // back on UI thread
}
```

The full path for `ok, err = await weather.current("Paris")`:

```
CXScript  →  C++ co_await  →  marshal(value→cx_pod)  →  cx_current(args, cb, ctx)
   →  plugin worker thread (libcurl)  →  done(ctx, cx_pod, err)
   →  trampoline unmarshal + cx_free_pod  →  loop::post  →  coroutine resumes
```

---

## 4. Five components, easy → hard

### ① `greet` — synchronous scalars (easy)

Teaches: the ABI export, string/number marshalling, scaffold → build → import.

```c
/* greet.c */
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
  return cx_num(cx_as_num(a[0]) + cx_as_num(a[1]));
}
```
```bash
gcc -shared -fPIC greet.c -o libgreet.so
```
```python
from "lib:greet" import greet:
    def hello(name: str) -> string
    def add(a: number, b: number) -> number
on create:
    ui.toast(greet.hello("Ada"))          # "Hello, Ada!"
    ui.set("#sum", text=str(greet.add(2, 3)))
```

---

### ② `stats` — arrays and records (easy–medium)

Teaches: composite marshalling — read a script list, return a script record.

```c
/* stats.c */
#include "cppux_plugin_sdk.h"
CX_PLUGIN("stats","1.0.0",
  "{\"sum\":\"(array)->number\",\"mean\":\"(array)->number\",\"summary\":\"(array)->object\"}")

static double total(cx_pod arr){ double s=0; if(arr.tag==CX_ARR) for(size_t i=0;i<arr.as.a.count;i++) s+=cx_as_num(arr.as.a.items[i]); return s; }

cx_pod cx_sum(const cx_pod* a, size_t n){ return cx_num(total(a[0])); }
cx_pod cx_mean(const cx_pod* a, size_t n){
  size_t c = a[0].tag==CX_ARR ? a[0].as.a.count : 0;
  return cx_num(c ? total(a[0])/c : 0);
}
cx_pod cx_summary(const cx_pod* a, size_t n){
  cx_pod arr=a[0]; size_t c=arr.tag==CX_ARR?arr.as.a.count:0;
  double mn=c?cx_as_num(arr.as.a.items[0]):0, mx=mn, s=0;
  for(size_t i=0;i<c;i++){ double v=cx_as_num(arr.as.a.items[i]); s+=v; if(v<mn)mn=v; if(v>mx)mx=v; }
  const char* keys[]={"count","sum","mean","min","max"};
  cx_pod vals[]={ cx_num((double)c), cx_num(s), cx_num(c?s/c:0), cx_num(mn), cx_num(mx) };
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

### ③ `filedigest` — file I/O + error-as-value (medium)

Teaches: paths as strings, OpenSSL, returning a record that carries success/error (no exceptions in the language).

```c
/* filedigest.c */
#include "cppux_plugin_sdk.h"
#include <openssl/evp.h>
#include <stdio.h>
CX_PLUGIN("filedigest","1.0.0","{\"sha256\":\"(string)->object\"}")

static cx_pod result(bool ok, const char* hex, const char* err){
  const char* k[]={"ok","sha256","err"};
  cx_pod v[]={ cx_bool(ok), cx_str(hex), cx_str(err) };
  return cx_obj(k, v, 3);
}
cx_pod cx_sha256(const cx_pod* a, size_t n){
  FILE* f = fopen(cx_as_str(a[0]), "rb");
  if(!f) return result(false, "", "cannot open file");
  EVP_MD_CTX* ctx = EVP_MD_CTX_new();
  EVP_DigestInit_ex(ctx, EVP_sha256(), NULL);
  unsigned char buf[65536], md[EVP_MAX_MD_SIZE]; unsigned mdlen=0; size_t r;
  while((r=fread(buf,1,sizeof buf,f))>0) EVP_DigestUpdate(ctx, buf, r);
  EVP_DigestFinal_ex(ctx, md, &mdlen);
  EVP_MD_CTX_free(ctx); fclose(f);
  char hex[2*EVP_MAX_MD_SIZE+1];
  for(unsigned i=0;i<mdlen;i++) sprintf(hex+2*i, "%02x", md[i]);
  hex[2*mdlen]=0;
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
    if r.ok: ui.toast(r.sha256)
    else: ui.toast(f"hash failed: {r.err}")
```

---

### ④ `weather` — async HTTP + JSON (medium–hard)

Teaches: `cx_callback`, a worker thread, network I/O, and building a record from JSON. Uses Open-Meteo (no API key) and libcurl. The JSON extraction is a small demo parser; use cJSON in production.

```c
/* weather.c */
#include "cppux_plugin_sdk.h"
#include <curl/curl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
CX_PLUGIN("weather","1.0.0","{\"current\":\"(string)->object cb(object,string)\"}")

typedef struct { char* data; size_t len; } buf_t;
static size_t wr(void* p,size_t s,size_t nm,void* u){ buf_t* b=u; size_t add=s*nm; b->data=realloc(b->data,b->len+add+1); memcpy(b->data+b->len,p,add); b->len+=add; b->data[b->len]=0; return add; }
static char* http_get(const char* url){ buf_t b={0}; CURL* c=curl_easy_init(); curl_easy_setopt(c,CURLOPT_URL,url); curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,wr); curl_easy_setopt(c,CURLOPT_WRITEDATA,&b); curl_easy_setopt(c,CURLOPT_TIMEOUT,15L); CURLcode r=curl_easy_perform(c); curl_easy_cleanup(c); return r==CURLE_OK?b.data:(free(b.data),NULL); }
static int find_num(const char* j,const char* key,double* out){ char pat[64]; snprintf(pat,sizeof pat,"\"%s\":",key); const char* p=strstr(j,pat); if(!p)return 0; *out=strtod(p+strlen(pat),NULL); return 1; }

static const char* condition(int code){
  if(code==0)return "Clear"; if(code<=3)return "Partly cloudy";
  if(code<=48)return "Fog"; if(code<=67)return "Rain"; if(code<=77)return "Snow"; return "Showers";
}
typedef struct { char* city; cx_callback done; void* ctx; } job_t;
static void* work(void* arg){
  job_t* j=arg;
  char geo[512]; snprintf(geo,sizeof geo,"https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1",j->city);
  char* g=http_get(geo);
  if(!g){ j->done(j->ctx,cx_null(),"geocode request failed"); goto out; }
  double lat=0,lon=0;
  if(!find_num(g,"latitude",&lat)||!find_num(g,"longitude",&lon)){ free(g); j->done(j->ctx,cx_null(),"city not found"); goto out; }
  free(g);
  char url[512]; snprintf(url,sizeof url,"https://api.open-meteo.com/v1/forecast?latitude=%f&longitude=%f&current_weather=true",lat,lon);
  char* w=http_get(url);
  if(!w){ j->done(j->ctx,cx_null(),"forecast request failed"); goto out; }
  double t=0,wind=0,code=0; find_num(w,"temperature",&t); find_num(w,"windspeed",&wind); find_num(w,"weathercode",&code); free(w);
  const char* keys[]={"city","temp_c","wind_kph","condition"};
  cx_pod vals[]={ cx_str(j->city), cx_num(t), cx_num(wind), cx_str(condition((int)code)) };
  j->done(j->ctx, cx_obj(keys,vals,4), NULL);
out:
  free(j->city); free(j); return NULL;
}
void cx_current(const cx_pod* a,size_t n,cx_callback done,void* ctx){
  job_t* j=cx_alloc(sizeof*j);
  j->city=cx_strdup(cx_as_str(a[0])); j->done=done; j->ctx=ctx;   /* copy args before threading */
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
    names = ["wifi", "warning"]
on create:
    w, err = await weather.current("Paris")
    if err == "":
        ui.set("#temp", text=f"{w.temp_c}°C · {w.condition}")
        ui.set("#wind", text=f"wind {w.wind_kph} km/h")
    else:
        ui.toast(f"Weather unavailable: {err}", icon=icons.warning)
on tick(600000ms):
    w, err = await weather.current("Paris")
    if err == "": ui.set("#temp", text=f"{w.temp_c}°C")
```

---

### ⑤ `crypto` — async AES-256-GCM + opaque handles (hard)

Teaches: `CX_HANDLE` with a destructor, binary data (base64), authenticated encryption, key management, and async. Uses OpenSSL EVP — **never roll your own crypto**. The key lives in a handle whose destructor cleanses memory.

```c
/* crypto.c */
#include "cppux_plugin_sdk.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <pthread.h>
#include <stdio.h>
CX_PLUGIN("crypto","1.0.0",
  "{\"derive\":\"(string,string)->handle\",\"encrypt\":\"(handle,string)->object cb(object,string)\",\"decrypt\":\"(handle,string,string,string)->string cb(string,string)\"}")

typedef struct { unsigned char k[32]; } key_t;
static void key_dtor(void* p){ OPENSSL_cleanse(p,sizeof(key_t)); free(p); }

/* base64 helpers */
static cx_pod b64(const unsigned char* d,int n){ int cap=4*((n+2)/3)+1; char* o=cx_alloc(cap); int l=EVP_EncodeBlock((unsigned char*)o,d,n); o[l]=0; cx_pod p=cx_str(o); cx_free(o); return p; }
static unsigned char* unb64(const char* s,int* out){ int n=(int)strlen(s); unsigned char* o=cx_alloc(n); int l=EVP_DecodeBlock(o,(const unsigned char*)s,n); *out=l; return o; }

cx_pod cx_derive(const cx_pod* a,size_t n){
  key_t* k=cx_alloc(sizeof*k);
  const char* pass=cx_as_str(a[0]); const char* salt=cx_as_str(a[1]);
  PKCS5_PBKDF2_HMAC(pass,(int)strlen(pass),(const unsigned char*)salt,(int)strlen(salt),
                    200000,EVP_sha256(),32,k->k);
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
    int nl,cl,tl; unsigned char* nonce=unb64(j->nonce,&nl); unsigned char* ct=unb64(j->ct,&cl); unsigned char* tag=unb64(j->tag,&tl);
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
    else j->done(j->ctx,cx_null(),"authentication failed");
    cx_free(pt); cx_free(nonce); cx_free(ct); cx_free(tag);
  }
  EVP_CIPHER_CTX* leak=NULL; (void)leak;
  free(j->text); free(j->nonce); free(j->ct); free(j->tag); free(j);
  return NULL;
}
static void spawn(job_t* j){ pthread_t th; pthread_create(&th,NULL,work,j); pthread_detach(th); }

void cx_encrypt(const cx_pod* a,size_t n,cx_callback done,void* ctx){
  job_t* j=cx_alloc(sizeof*j); memset(j,0,sizeof*j);
  j->key=a[0].as.h->ptr; j->text=cx_strdup(cx_as_str(a[1])); j->encrypt=1; j->done=done; j->ctx=ctx; spawn(j);
}
void cx_decrypt(const cx_pod* a,size_t n,cx_callback done,void* ctx){
  job_t* j=cx_alloc(sizeof*j); memset(j,0,sizeof*j);
  j->key=a[0].as.h->ptr; j->nonce=cx_strdup(cx_as_str(a[1])); j->ct=cx_strdup(cx_as_str(a[2])); j->tag=cx_strdup(cx_as_str(a[3])); j->encrypt=0; j->done=done; j->ctx=ctx; spawn(j);
}
```
```bash
gcc -shared -fPIC crypto.c -o libcrypto_plugin.so -lcrypto -lpthread
```
```python
from "lib:crypto_plugin" import crypto:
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

> Note: the handle's destructor runs when the script's `key` value is released, cleansing the key material. Binary ciphertext travels as base64 strings; for large payloads you would return a `CX_HANDLE` to a buffer instead.

---

## 5. Building, placing, and loading the plugins

**Build** each as a shared library against the SDK, with its native deps:

```bash
gcc -shared -fPIC greet.c      -o libgreet.so
gcc -shared -fPIC stats.c      -o libstats.so
gcc -shared -fPIC filedigest.c -o libfiledigest.so -lcrypto
gcc -shared -fPIC weather.c    -o libweather.so    -lcurl -lpthread
gcc -shared -fPIC crypto.c     -o libcrypto_plugin.so -lcrypto -lpthread
```

Or let the scaffold's CMake do it (`cppux-build imports --scaffold lib:weather` emits a `CMakeLists.txt` that builds the shared lib). On Windows the same C compiles to `.dll` (`cl /LD`), on macOS to `.dylib` (`clang -dynamiclib`); the loader resolves the extension per OS.

**Place** them where the definition's `paths.plugins` (or `--plugin-path`) points; the compiler copies them into `out/bin/plugins/`:

```yaml
paths:
  plugins: [./vendor/plugins]
  runtime: { plugin_dirs: ["@exe/plugins"] }
```

**Load** at init, in order, with full verification: locate → `cppux_plugin_abi()` → ABI check (E403) → signature check against the manifest (E404) → bind each `cx_*` symbol (E402). Only then are the script's imported names bound. Because these are native components, URL-sourced plugins must be sha256-pinned (E430) and, under a locked installation policy, come only from the trusted repository (E501/E504).

### What each example teaches

| # | Plugin | New concept |
|---|---|---|
| 1 | `greet` | ABI export, scalar marshalling, scaffold→build→import |
| 2 | `stats` | arrays in, records out |
| 3 | `filedigest` | file I/O, OpenSSL, error-as-value record |
| 4 | `weather` | async callback, worker thread, HTTP+JSON → record |
| 5 | `crypto` | opaque handles with destructors, binary/base64, authenticated encryption, async |

Together they cover the whole marshalling surface — scalars, composites, errors, async callbacks, and native handles — which is exactly what the `import` command exposes to the scripting language.

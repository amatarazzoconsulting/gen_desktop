/* cppux/plugin_sdk.h - CPPUX system-library plugin C ABI (docs/plugin_build.md §2).
 * CX_ABI_VERSION 1. cx_pod tagged unions; no exceptions cross the boundary.
 * Returned strings/composites are cx_alloc'd; the bridge frees via cx_free_pod.
 * Handles are boxes {ptr,dtor}; the bridge releases them when the script value dies. MIT. */
#ifndef CPPUX_PLUGIN_SDK_H
#define CPPUX_PLUGIN_SDK_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
#define CX_ABI_VERSION 1u
#if defined(_WIN32)
#  define CX_API __declspec(dllexport)
#else
#  define CX_API __attribute__((visibility("default")))
#endif
typedef enum cx_type { CX_NULL=0,CX_BOOL,CX_NUM,CX_STR,CX_ARR,CX_OBJ,CX_HANDLE } cx_type;
enum { CX_F_ALLOC=1u };
typedef struct cx_pod cx_pod; typedef struct cx_pair cx_pair;
struct cx_pod { uint32_t type,flags; union { int b; double num;
  struct{const char* ptr;size_t len;}str; struct{const cx_pod* items;size_t count;}arr;
  struct{const cx_pair* fields;size_t count;}obj; struct{void* ptr;void(*dtor)(void*);}handle; } as; };
struct cx_pair { const char* key; cx_pod val; };
typedef void (*cx_callback)(void* ctx,cx_pod result,const char* err);
typedef struct cx_plugin_info { uint32_t abi; const char* name; const char* version; const char* describe_json; } cx_plugin_info;
static inline void* cx_alloc(size_t n){return malloc(n?n:1);} static inline void cx_free(void* p){free(p);}
static inline cx_pod cx_null(void){cx_pod p;memset(&p,0,sizeof p);return p;}
static inline cx_pod cx_bool(int v){cx_pod p=cx_null();p.type=CX_BOOL;p.as.b=v?1:0;return p;}
static inline cx_pod cx_num(double v){cx_pod p=cx_null();p.type=CX_NUM;p.as.num=v;return p;}
static inline cx_pod cx_strn(const char* s,size_t n){cx_pod p=cx_null();p.type=CX_STR;p.flags=CX_F_ALLOC;
  char* d=(char*)cx_alloc(n+1);if(s&&n)memcpy(d,s,n);d[n]=0;p.as.str.ptr=d;p.as.str.len=n;return p;}
static inline cx_pod cx_str(const char* s){return cx_strn(s?s:"",s?strlen(s):0);}
static inline cx_pod cx_arr(const cx_pod* it,size_t n){cx_pod p=cx_null();p.type=CX_ARR;p.flags=CX_F_ALLOC;
  cx_pod* d=(cx_pod*)cx_alloc(n*sizeof(cx_pod));for(size_t i=0;i<n;++i)d[i]=it[i];p.as.arr.items=d;p.as.arr.count=n;return p;}
static inline cx_pod cx_obj(const cx_pair* f,size_t n){cx_pod p=cx_null();p.type=CX_OBJ;p.flags=CX_F_ALLOC;
  cx_pair* d=(cx_pair*)cx_alloc(n*sizeof(cx_pair));for(size_t i=0;i<n;++i){size_t k=strlen(f[i].key);
  char* kk=(char*)cx_alloc(k+1);memcpy(kk,f[i].key,k+1);d[i].key=kk;d[i].val=f[i].val;}p.as.obj.fields=d;p.as.obj.count=n;return p;}
static inline cx_pod cx_handle(void* ptr,void(*dtor)(void*)){cx_pod p=cx_null();p.type=CX_HANDLE;p.as.handle.ptr=ptr;p.as.handle.dtor=dtor;return p;}
static inline void cx_free_pod(cx_pod p){switch(p.type){
  case CX_STR: if(p.flags&CX_F_ALLOC)cx_free((void*)p.as.str.ptr); break;
  case CX_ARR: for(size_t i=0;i<p.as.arr.count;++i)cx_free_pod(p.as.arr.items[i]);
    if(p.flags&CX_F_ALLOC)cx_free((void*)p.as.arr.items); break;
  case CX_OBJ: for(size_t i=0;i<p.as.obj.count;++i){cx_free((void*)p.as.obj.fields[i].key);cx_free_pod(p.as.obj.fields[i].val);}
    if(p.flags&CX_F_ALLOC)cx_free((void*)p.as.obj.fields); break;
  default: break;}}
static inline double cx_as_num(cx_pod p,double d){return p.type==CX_NUM?p.as.num:(p.type==CX_BOOL?(double)p.as.b:d);}
static inline int cx_as_bool(cx_pod p,int d){if(p.type==CX_BOOL)return p.as.b;if(p.type==CX_NUM)return p.as.num!=0.0;return d;}
static inline const char* cx_as_str(cx_pod p){return p.type==CX_STR?p.as.str.ptr:NULL;}
static inline cx_pod cx_obj_get(cx_pod p,const char* k){if(p.type==CX_OBJ)for(size_t i=0;i<p.as.obj.count;++i)
  if(strcmp(p.as.obj.fields[i].key,k)==0)return p.as.obj.fields[i].val;return cx_null();}
static inline cx_pod cx_fail(const char* e){cx_pair f[2];f[0].key="ok";f[0].val=cx_bool(0);f[1].key="err";f[1].val=cx_str(e);return cx_obj(f,2);}
static inline cx_pod cx_ok(void){cx_pair f[1];f[0].key="ok";f[0].val=cx_bool(1);return cx_obj(f,1);}
static inline cx_pod cx_unsupported(const char* m){char b[256];snprintf(b,sizeof b,"unsupported: %s",m?m:"?");return cx_fail(b);}
#define CX_PLUGIN(NAME,VER,DESC) \
  CX_API cx_plugin_info cppux_plugin_abi(void){cx_plugin_info i;i.abi=CX_ABI_VERSION;i.name=NAME;i.version=VER;i.describe_json=DESC;return i;} \
  CX_API int cx_component_load(void){return 0;} CX_API int cx_component_init(void){return 0;} \
  CX_API void cx_component_start(void){} CX_API void cx_component_stop(void){}
#define CX_PLUGIN_PROBE(A,C) \
  CX_API cx_pod cx_available(const cx_pod* a,size_t n){(void)a;(void)n;return cx_bool(A);} \
  CX_API cx_pod cx_caps(const cx_pod* a,size_t n){(void)a;(void)n;return (C);}
#ifdef __cplusplus
}
#endif
#endif

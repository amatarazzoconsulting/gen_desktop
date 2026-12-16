#ifndef CPPUX_PLUGIN_H
#define CPPUX_PLUGIN_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define CPPUX_VM_PLUGIN_ABI 2u
#define CPPUX_VM_VALUE_NULL 0u
#define CPPUX_VM_VALUE_NUMBER 1u
#define CPPUX_VM_VALUE_STRING 2u
#define CPPUX_VM_VALUE_HANDLE 3u
typedef struct cppux_vm_value_v1 {
  uint32_t type;
  union { double number; const char* string; void* handle; } as;
} cppux_vm_value_v1;
typedef int (*cppux_vm_native_fn_v1)(void* plugin_state,const cppux_vm_value_v1* args,size_t argc,cppux_vm_value_v1* result);
typedef struct cppux_vm_host_api_v1 {
  uint32_t abi_version;
  void* user;
  int (*register_native)(void* user,const char* module,const char* name,cppux_vm_native_fn_v1 fn,void* plugin_state);
  int (*unregister_native)(void* user,const char* module,const char* name);
  int (*publish_surface)(void* user,void* surface_handle,int width,int height,const uint8_t* rgba,size_t stride);
  void (*log)(void* user,int level,const char* message);
} cppux_vm_host_api_v1;
typedef struct cppux_plugin_info_v1 { uint32_t abi_version; const char* name; const char* version; } cppux_plugin_info_v1;
const cppux_plugin_info_v1* cppux_vm_plugin_info(void);
int cppux_vm_plugin_init(const cppux_vm_host_api_v1* host);
void cppux_vm_plugin_shutdown(void* host_user);
#ifdef __cplusplus
}
#endif
#endif

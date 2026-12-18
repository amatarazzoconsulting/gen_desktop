// ui backends. Catalog: linux=Wayland/X11/DRM/Qt/GTK, windows=Win32, macos=Cocoa, mobile=DRM/Wayland.
// Backend pending: nothing registered -> available()=false, every call is a typed
// `unsupported:` failure (R4/R5 honest status). Wire the OS API here and
// fx.add({id,probe,call,...}); keep the script API byte-identical.
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_ui(cppux::sys::facade& fx) { (void)fx; }

// net backends. Catalog: linux=NetworkManager, windows=WlanAPI, macos=CoreWLAN, mobile=ModemManager/NM.
// Backend pending: nothing registered -> available()=false, every call is a typed
// `unsupported:` failure (R4/R5 honest status). Wire the OS API here and
// fx.add({id,probe,call,...}); keep the script API byte-identical.
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_net(cppux::sys::facade& fx) { (void)fx; }

// device_remote.cpp — the PDF's shared-memory client, exposed as a *device*.
#include "cppux/backend/device.h"
#ifdef CPPUX_HAS_POSIX_SHM
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#endif
#include <cstring>

namespace cppux {
namespace {
/// True when a CPPUX desktop manager has published its rendezvous segment.
bool desktop_present() {
#ifdef CPPUX_HAS_POSIX_SHM
  int fd = shm_open("/cppux_desktop", O_RDONLY, 0);
  if (fd < 0) return false;
  close(fd); return true;
#else
  return false;   // Windows without a desktop manager → local Win32 device is used
#endif
}
} // anon
void register_backend_remote_device() {
  device_registry::instance().add({
    "cppux-remote", 100, []{ return desktop_present(); },
    []()->std::unique_ptr<device_backend>{ return nullptr; },  // supplied by cppux_desktop lib
    "Shared-memory transport to a running CPPUX desktop manager"
  });
}
} // namespace cppux

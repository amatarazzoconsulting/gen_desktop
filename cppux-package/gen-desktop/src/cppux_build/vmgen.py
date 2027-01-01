"""The bytecode VM is embedded in the produced C++ program."""
from __future__ import annotations
import json
import re
from pathlib import Path
from .cx.compiler import compile_module
from .cx.bytecode import write


def _cpp_identifier(value: str) -> str:
    ident = re.sub(r"[^A-Za-z0-9_]", "_", str(value))
    return "_" + ident if not ident or ident[0].isdigit() else ident


def emit_embedded_bytecode(name, stmts, imports, gen: Path, strip=False):
    mod = compile_module(name, stmts, imports)
    blob = write(mod, strip)
    ident = _cpp_identifier(name)
    sym = f"k_bc_{ident}"
    (gen/"vm").mkdir(parents=True, exist_ok=True)
    arr = ", ".join(f"0x{b:02x}" for b in blob)
    (gen/"vm"/f"{ident}_bc.cpp").write_text(
        f"// AUTO-GENERATED embedded bytecode '{name}' ({len(blob)} bytes)\n"
        f"#include <cstdint>\n#include <cstddef>\n"
        f"extern const uint8_t {sym}[] = {{ {arr} }};\n"
        f"extern const size_t {sym}_len = {len(blob)};\n")
    return sym


def emit_vm_boot(modules, doc, args, gen: Path):
    vm = doc.get("vm", {})
    cfg = {"heap_mb":args.vm_heap_mb, "fuel":args.vm_fuel, "stack_depth":args.vm_stack_depth,
           "sandbox":args.vm_sandbox, "allow_source":bool(args.vm_allow_source),
           "allow_dynamic_import":bool(args.vm_allow_dynamic_import),
           "hot_reload":bool(args.vm_hot_reload), "trace":bool(args.vm_trace), "jit":args.vm_jit}
    cfg.update({k:v for k,v in vm.items() if v is not None})
    cfg["cppux_native_canvas_plugin"] = bool(getattr(args, "cppux_vm_plugin", None))
    decls = "\n".join(f"extern const uint8_t {s}[]; extern const size_t {s}_len;" for _,s in modules)
    adds = "\\n".join(
        f"  vm.add_module(cppux::vm::Module::load({s}, {s}_len), {json.dumps(str(n))});"
        for n, s in modules
    )
    plugin_include = "#include <cppux/vm_adapter.hpp>\n#include <stdexcept>" if cfg["cppux_native_canvas_plugin"] else ""
    plugin_attach = (
        '  if (!cppux::vm_plugin::attach(vm))\n'
        '    throw std::runtime_error("CPPUX VM plugin: VM must implement register_native(module,name,fn,state), unregister_native(module,name), and publish_surface(handle,w,h,rgba,stride)");'
        if cfg["cppux_native_canvas_plugin"] else ""
    )
    (gen/"vm_boot.cpp").write_text(f"""// AUTO-GENERATED - the VM is instantiated INSIDE this program.
#include "cppux_app.hpp"
#include <cppux/vm/vm.hpp>
#include <cppux/host.hpp>
{plugin_include}

{decls}

namespace cppux_gen {{
static cppux::vm::Config vm_config() {{
  cppux::vm::Config c;
  c.heap_mb = {cfg['heap_mb']};
  c.fuel = {cfg['fuel']};
  c.stack_depth = {cfg['stack_depth']};
  c.allow_source = {str(cfg['allow_source']).lower()};
  c.allow_dynamic_import = {str(cfg['allow_dynamic_import']).lower()};
  c.hot_reload = {str(cfg['hot_reload']).lower()};
  c.trace = {str(cfg['trace']).lower()};
  c.sandbox = cppux::vm::Config::Sandbox::{cfg['sandbox']};
  return c;
}}
void attach_vm(cppux::client_app& app) {{
  static cppux::vm::VM vm(vm_config());
{adds}
{plugin_attach}
  vm.bind_host(cppux::host::registry::instance());
  vm.register_events(app);
  app.attach_vm(vm);
}}
}} // namespace cppux_gen
""")
    (gen/"vm_config.json").write_text(json.dumps(cfg, indent=2))

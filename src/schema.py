"""JSON Schema for the definition (all current sections)."""
from __future__ import annotations
import json

KINDS = ["full_desktop","kiosk","touch_grid","embedded","signage","industrial_hmi",
         "greeter","dashboard","eink_panel","widget","ai_desktop","mobile"]
RENDERS = ["auto","x11","wayland","win32","cocoa","qt","gtk","drm","headless","remote","eink"]
ROLES = ["application","shell","appliance"]
MODES = ["aot","vm","hybrid"]
ARCHES = ["x86_64","i686","aarch64","armv7","riscv64","ppc64le","s390x"]
FORMATS = ["cxpkg","tar","zip","deb","rpm","appimage","flatpak","snap","nsis","msi","macapp","dmg","pkg","oci"]
BOOTLOADERS = ["grub","systemd-boot","limine"]
RINGS = ["standard","high_contrast","ten_foot","none"]

SCRIPT_ITEM = {"oneOf": [
    {"type": "string"},
    {"type": "object", "required": ["source"],
     "properties": {"source": {"type":"string"}, "mode": {"enum": MODES},
                    "sandbox": {"enum":["strict","standard","off"]}, "fuel": {"type":"integer"}},
     "additionalProperties": False}]}

SCHEMA = {
 "$schema": "https://json-schema.org/draft/2020-12/schema",
 "title": "CPPUX 1.0 device definition",
 "type": "object",
 "required": ["apiVersion","metadata","kind"],
 "properties": {
  "apiVersion": {"const": "cppux/v1"},
  "metadata": {"type":"object","required":["name"],
               "properties":{"name":{"type":"string"},"version":{"type":"string"},
                             "description":{"type":"string"}},
               "additionalProperties": False},
  "kind": {"enum": KINDS},
  "extends": {"type":"array","items":{"type":"string"}},
  "board_file": {"type":"string"},
  "profiles": {"type":"object"}, "tokens": {"type":"object"},
  "scripts": {"type":"array","items": SCRIPT_ITEM},
  "fonts": {"type":"object"},
  "board": {"type":"object"},
  "interaction": {"type":"object","properties":{
      "pointer":{"type":"boolean"},"keyboard":{"type":"boolean"},"keypad":{"type":"boolean"},
      "touch":{"type":"boolean"},"gamepad":{"type":"boolean"},"voice":{"type":"boolean"},
      "midi":{"type":"boolean"},"focus_ring":{"enum":RINGS},
      "target_min":{"type":["string","integer"]},"timeout_s":{"type":"integer"}},
      "additionalProperties": False},
  "state": {"type":"object","properties":{
      "persistence":{"enum":["local","server","hybrid"]},
      "durability":{"enum":["simple","revisioned","append_only"]},
      "retention_years":{"type":"integer"},"connector":{"type":"object"}},
      "additionalProperties": False},
  "security": {"type":"object"},
  "context": {"type":"object"},
  "requires": {"type":"object"},
  "target": {"type":"object","properties":{
      "platform":{"enum":["auto","linux","windows","macos"]},
      "arch":{"enum":ARCHES},"render":{"enum":RENDERS},"role":{"enum":ROLES},
      "controls":{"enum":["painted","native","hybrid"]},
      "gpu":{"enum":["none","gl","vulkan"]},
      "font_system":{"enum":["auto","ttf","bitmap","native","builtin"]},
      "script_mode":{"enum":MODES}},"additionalProperties": False},
  "vm": {"type":"object","properties":{
      "heap_mb":{"type":"integer"},"fuel":{"type":"integer"},"stack_depth":{"type":"integer"},
      "sandbox":{"enum":["strict","standard","off"]},"allow_source":{"type":"boolean"},
      "allow_dynamic_import":{"type":"boolean"},"hot_reload":{"type":"boolean"},
      "trace":{"type":"boolean"},"jit":{"enum":["off","baseline"]}},
      "additionalProperties": False},
  "build": {"type":"object"}, "paths": {"type":"object"},
  "shell": {"type":"object"}, "windows": {"type":"object"},
  "mobile": {"type":"object"}, "audio": {"type":"object"},
  "accessibility": {"type":"object"},
  "sources": {"type":"array"}, "widgets": {"type":"array"}, "applications": {},
  "icons": {"type":"object"}, "repositories": {"type":"array"},
  "policy": {"type":"object"}, "capabilities": {"type":"object"},
  "installer": {"type":"object"}, "copilot": {"type":"object"}, "widget": {"type":"object"},
  "package": {"type":"object","properties":{
      "formats":{"type":"array","items":{"enum":FORMATS}},
      "app_id":{"type":"string"},"maintainer":{"type":"string"}},
      "additionalProperties": False},
  "image": {"type":"object","properties":{
      "boot":{"enum":["uefi","legacy","both"]},"media":{"enum":["iso","usb"]},
      "mode":{"enum":["live","installer","appliance"]},"bootloader":{"enum":BOOTLOADERS},
      "kernel_source":{"type":"string"},"kernel_config":{"type":"string"},
      "kernel_package":{"type":"string"},"kernel_defconfig":{"type":"string"},
      "kernel_dtb":{"type":"string"},"kernel_fragments":{"type":"array"},
      "compositor":{"type":"string"},"drivers":{"type":"array","items":{"type":"string"}},
      "install":{"type":"object"}},"additionalProperties": False},
  "kiosk":{"type":"object"},"grid":{"type":"object"},"embedded":{"type":"object"},
  "signage":{"type":"object"},"hmi":{"type":"object"},"greeter":{"type":"object"},
  "dashboard":{"type":"object"},"eink":{"type":"object"},
 },
 "additionalProperties": False,
}


def validate_schema(doc, report):
    from jsonschema import Draft202012Validator
    v = Draft202012Validator(SCHEMA)
    # Loader-only metadata is deliberately kept out of the public schema.
    private_keys = {"__base__", "__file__", "__board_file__"}
    user_doc = {k: value for k, value in doc.items() if k not in private_keys}
    for err in sorted(v.iter_errors(user_doc), key=lambda e: list(e.path)):
        path = ".".join(str(p) for p in err.path) or "<root>"
        report.error("E001", f"{path}: {err.message}")


def schema_json(): return json.dumps(SCHEMA, indent=2)

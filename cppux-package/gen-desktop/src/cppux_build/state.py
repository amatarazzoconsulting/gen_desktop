"""State persistence, connectors, durability, and record security."""
from __future__ import annotations
import json
from pathlib import Path

PERSIST = {"local", "server", "hybrid"}
DURABILITY = {"simple", "revisioned", "append_only"}
SYNC = {"on_change", "on_reconnect", "interval", "manual"}
CONFLICT = {"manual", "last_write", "server_wins"}
OFFLINE = {"deny", "read_only", "read_write_queue"}

DEFAULT_CONNECTOR = {"endpoint": "", "cache": "~/.cache/cppux/state", "sync": "on_change",
                     "interval": "60s", "conflict": "manual", "offline": "read_only", "resume": True}


def normalize(doc) -> dict:
    raw = doc.get("state", {})
    if raw is not None and not isinstance(raw, dict):
        return {}  # Preserve malformed input for schema diagnostics.
    s = dict(raw or {})
    if not s: return {}
    s.setdefault("persistence", "local")
    s.setdefault("durability", "simple")
    if s["persistence"] in ("server", "hybrid"):
        c = dict(DEFAULT_CONNECTOR); c.update(s.get("connector", {}) or {})
        if s["persistence"] == "server" and "connector" not in doc.get("state", {}):
            c["offline"] = "deny"
        s["connector"] = c
    doc["state"] = s
    return s


def validate(doc, report):
    s = doc.get("state") or {}
    if not isinstance(s, dict):
        report.error("E150", "state must be a mapping")
        s = {}
    if s:
        if s.get("persistence") not in PERSIST:
            report.error("E150", f"unknown state.persistence '{s.get('persistence')}'")
        if s.get("durability") not in DURABILITY:
            report.error("E151", f"unknown state.durability '{s.get('durability')}'")
        c = s.get("connector")
        if c:
            if not isinstance(c, dict):
                report.error("E153", "state.connector must be a mapping")
                c = {}
            if not c.get("endpoint"):
                report.error("E152", "state.connector.endpoint is required for server/hybrid persistence")
            for key, allowed in (("sync", SYNC), ("conflict", CONFLICT), ("offline", OFFLINE)):
                if c.get(key) not in allowed:
                    report.error("E153", f"unknown state.connector.{key} '{c.get(key)}'")
            if c.get("cache") == "none" and c.get("offline") == "read_write_queue":
                report.error("E154", "cache: none cannot queue offline writes")
            if c.get("offline") == "read_write_queue" and "vault.write" not in doc.get("capabilities", {}):
                report.error("E155", "offline write queue requires the vault.write capability")
            if c.get("conflict") != "manual" and s.get("durability") in ("revisioned", "append_only"):
                report.warn("W150", "automatic conflict resolution on revisioned state may lose edits")
    sec = doc.get("security") or {}
    if sec:
        if not isinstance(sec, dict):
            report.error("E156", "security must be a mapping")
            return
        if sec.get("at_rest") not in (None, "aes-256-gcm", "chacha20-poly1305"):
            report.error("E156", f"unsupported security.at_rest '{sec.get('at_rest')}'")
        iterations = sec.get("iterations", 600000)
        if not isinstance(iterations, int) or isinstance(iterations, bool):
            report.error("E156", "security.iterations must be an integer")
        elif iterations < 100000:
            report.warn("W151", "key derivation iterations below 100000")
        if sec.get("envelope") and "crypto" not in doc.get("capabilities", {}):
            report.error("E157", "envelope encryption requires the crypto capability")
    if s.get("persistence") == "server" and doc.get("kind") == "kiosk":
        if (s.get("connector") or {}).get("cache") not in (None, "none"):
            report.warn("W152", "kiosk with server state should use cache: none")


def emit(doc, out: Path):
    s = doc.get("state") or {}
    if not s: return []
    (out / "resources").mkdir(parents=True, exist_ok=True)
    payload = {"state": s, "security": doc.get("security", {})}
    (out / "resources" / "state.json").write_text(json.dumps(payload, indent=2))
    return [f"CPPUX_STATE_PERSIST={PERSIST_ORDER[s.get('persistence','local')]}",
            f"CPPUX_STATE_DURABILITY={DUR_ORDER[s.get('durability','simple')]}",
            f"CPPUX_STATE_OFFLINE={OFF_ORDER[(s.get('connector') or {}).get('offline','read_only')]}"]


PERSIST_ORDER = {"local": 0, "server": 1, "hybrid": 2}
DUR_ORDER = {"simple": 0, "revisioned": 1, "append_only": 2}
OFF_ORDER = {"deny": 0, "read_only": 1, "read_write_queue": 2}

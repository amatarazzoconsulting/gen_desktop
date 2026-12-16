"""YAML load, overlay merge, board merge, profiles, tokens."""
from __future__ import annotations
import copy
from pathlib import Path
from .errors import CppuxError
from .paths import expand


def deep_merge(base, over, strategy="replace"):
    out = copy.deepcopy(base)
    for k, v in over.items():
        if k in out and isinstance(out[k], dict) and isinstance(v, dict):
            out[k] = deep_merge(out[k], v, strategy)
        elif k in out and isinstance(out[k], list) and isinstance(v, list):
            if strategy == "append": out[k] = out[k] + v
            elif strategy == "by_name":
                merged = copy.deepcopy(out[k])
                positions = {}
                for pos, item in enumerate(merged):
                    if isinstance(item, dict):
                        key = item.get("name", item.get("id"))
                        if key is not None:
                            positions[key] = pos
                for item in v:
                    key = item.get("name", item.get("id")) if isinstance(item, dict) else None
                    if key is not None and key in positions:
                        pos = positions[key]
                        merged[pos] = deep_merge(merged[pos], item, strategy)
                    else:
                        merged.append(copy.deepcopy(item))
                        if key is not None:
                            positions[key] = len(merged) - 1
                out[k] = merged
            else: out[k] = v
        else: out[k] = copy.deepcopy(v)
    return out


def resolve_tokens(node, tokens, file=""):
    if isinstance(node, dict): return {k: resolve_tokens(v, tokens, file) for k, v in node.items()}
    if isinstance(node, list): return [resolve_tokens(v, tokens, file) for v in node]
    if isinstance(node, str) and node.startswith("$"):
        cur = tokens
        for part in node[1:].split("."):
            if not isinstance(cur, dict) or part not in cur:
                raise CppuxError("E030", f"unresolvable token {node}", file=file)
            cur = cur[part]
        return cur
    return node


def load_definition(path: Path, profile=None, board_path=None) -> dict:
    import yaml
    from .board import load_board, apply_board
    base = path.parent
    text = path.read_text(encoding="utf-8")
    if "\t" in text: raise CppuxError("E002", "tab character is not allowed", file=str(path))
    doc = yaml.safe_load(text)
    if not isinstance(doc, dict): raise CppuxError("E001", "top-level YAML must be a mapping", file=str(path))
    merged = {}
    for ext in doc.get("extends", []):
        merged = deep_merge(merged, load_definition(expand(ext, base)))
    merged = deep_merge(merged, doc)
    bp = board_path or merged.get("board_file")
    if bp:
        merged = deep_merge(merged, load_board(expand(bp, base)))
    if profile:
        profs = merged.get("profiles", {})
        if profile not in profs: raise CppuxError("E003", f"unknown profile '{profile}'", file=str(path))
        merged = deep_merge(merged, profs[profile])
    merged = resolve_tokens(merged, merged.get("tokens", {}), str(path))
    apply_board(merged)
    merged["__base__"] = str(base); merged["__file__"] = str(path)
    return merged


def script_entries(doc):
    return [{"source": s} if isinstance(s, str) else dict(s) for s in doc.get("scripts", [])]

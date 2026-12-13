"""One trusted Python command per process. No partial result on exception."""
from __future__ import annotations

import argparse
import importlib.util
import json
import os
from pathlib import Path
import sys
import tempfile
from typing import Any

from . import CommandContext


def execute(entry: Path, function: str, data: dict[str, Any]) -> dict[str, Any]:
    ctx = CommandContext.from_snapshot(data)
    spec = importlib.util.spec_from_file_location("_labelqt_command", entry)
    if not spec or not spec.loader:
        raise ImportError("Invalid command module")
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    sys.path.insert(0, str(entry.parent))
    try:
        # Execute the verified source, never a stale timestamp-based .pyc of the entry.
        exec(compile(entry.read_bytes(), str(entry), "exec", dont_inherit=True), module.__dict__)
        if getattr(module, function)(ctx) is not None:
            raise TypeError("Commands must return None; use ctx.edit or ctx.report")
    finally:
        sys.path.remove(str(entry.parent))
        sys.modules.pop(spec.name, None)
    structure = ctx.edit._structure()
    count = sum(map(len, structure.values())) + sum(len(row["labels"]) for row in structure.get("labelOrders", []))
    if count + len(ctx.edit._changes) + len(ctx.report._rows) > 10000:
        raise ValueError("Too many results; reduce the target scope")
    return {"apiVersion": 3, "taskId": data["taskId"], "sessionId": data["sessionId"],
            "changes": ctx.edit._changes, "diagnostics": ctx.report._rows,
            **({"structure": structure} if structure else {})}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("entry", type=Path)
    parser.add_argument("function")
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    result = execute(args.entry, args.function, json.loads(args.input.read_bytes()))
    encoded = json.dumps(result, ensure_ascii=False, allow_nan=False, separators=(",", ":")).encode()
    if len(encoded) > 16 * 1024 * 1024:
        raise ValueError("Result exceeds 16 MiB")
    with tempfile.NamedTemporaryFile(dir=args.output.parent, delete=False) as stream:
        stream.write(encoded)
    os.replace(stream.name, args.output)

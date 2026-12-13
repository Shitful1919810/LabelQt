"""Static package validation and trusted, offline fixture runs."""
from __future__ import annotations

import argparse
import ast
import json
from pathlib import Path
import re
from typing import Any
import unicodedata
from uuid import uuid4

from .runner import execute


def require(condition: object, message: str) -> None:
    if not condition:
        raise ValueError(message)


def identifier(value: Any) -> bool:
    return isinstance(value, str) and bool(re.fullmatch(r"[A-Za-z][A-Za-z0-9_]{0,63}", value))


def plain(path: Path) -> bool:
    return not path.is_symlink() and not (hasattr(path, "is_junction") and path.is_junction())


def check_params(params: Any) -> None:
    require(isinstance(params, list) and len(params) <= 32, "invalid parameters")
    keys: set[str] = set()
    for item in params:
        require(isinstance(item, dict), "expected a parameter object")
        key = item.get("key")
        require(identifier(key) and key not in keys, "duplicate or invalid parameter key")
        keys.add(key)
        kind, initial = item.get("type"), item.get("default")
        allowed = {"key", "type", "label"}
        label = item.get("label", key)
        require(isinstance(label, str) and label.strip(), "empty parameter label")
        if kind != "group":
            allowed.add("default")
        if kind == "integer":
            allowed.update({"min", "max"})
            require(all(type(item.get(k)) is int for k in ("min", "max", "default"))
                    and -1000000 <= item["min"] <= initial <= item["max"] <= 1000000, "integer range")
        elif kind == "enum":
            allowed.add("options")
            options = item.get("options")
            require(isinstance(options, list) and all(isinstance(s, str) and s.strip() for s in options)
                    and len(options) == len(set(options)) and initial in options, "enum options")
        elif kind == "boolean":
            require(type(initial) is bool, "boolean default")
        elif kind == "text":
            require(isinstance(item.get("default", ""), str), "text default")
        else:
            require(kind == "group", "unsupported parameter type")
        require(item.keys() <= allowed, "unknown parameter field")


STRUCTURE = {"createGroups": "group.create", "renameGroups": "group.rename", "removeGroups": "group.remove",
             "groupOrder": "group.reorder", "labelOrders": "label.reorder"}


def validate(package: Path) -> dict[str, dict[str, Any]]:
    path = package / "script.json"
    require(plain(package) and plain(path) and path.is_file() and path.stat().st_size <= 1024**2, "invalid package")
    deps = package / "requirements.txt"
    require(plain(deps) and (not deps.exists() or deps.is_file() and deps.stat().st_size <= 1024**2),
            "invalid requirements.txt")
    manifest = json.loads(path.read_bytes())
    require(isinstance(manifest, dict) and manifest.get("apiVersion") == 3, "expected apiVersion 3")
    require(manifest.keys() <= {"apiVersion", "id", "name", "version", "commands", "runtime"}, "unknown package key")
    require(re.fullmatch(r"[a-z][a-z0-9-]*(?:\.[a-z][a-z0-9-]*)+", manifest["id"]), "invalid package ID")
    require(re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", manifest["version"]), "invalid version")
    for value in (manifest["name"], package.absolute().name):
        require(isinstance(value, str) and value and value == value.strip()
                and not any(unicodedata.category(c) == "Cc" for c in value), "invalid package name")
    require(not set(package.absolute().name).intersection(":/\\"), "invalid directory name")
    require("runtime" not in manifest or manifest["runtime"] == {"kind": "python", "requires": ">=3.10"},
            "unsupported runtime")
    commands = manifest["commands"]
    require(isinstance(commands, list) and 0 < len(commands) <= 64, "invalid commands")
    result = {}
    remaining = 64 * 1024**2
    for cmd in commands:
        require(isinstance(cmd, dict) and cmd.keys() <= {"id", "title", "description", "targets", "entry", "read",
                "propose", "when", "parameters"}, "invalid command fields")
        key = cmd["id"]
        require(identifier(key) and key not in result, "invalid or duplicate command ID")
        require(isinstance(cmd["title"], str) and cmd["title"].strip(), "missing title")
        require(isinstance(cmd.get("description", ""), str), "invalid description")
        require(cmd.get("when", ["hasProject"]) == ["hasProject"], "unsupported activation")
        fields = {"label.text", "label.position", "label.group"}
        for name, allowed in (("targets", {"selectedLabels", "currentPage", "pageRange", "project"}),
                              ("read", fields), ("propose", fields | {"label.create", "label.delete", *STRUCTURE.values()})):
            items = cmd[name]
            require(isinstance(items, list) and len(items) == len(set(items)) and set(items) <= allowed, name)
        require(cmd["targets"] and not ("selectedLabels" in cmd["targets"] and "label.create" in cmd["propose"]),
                "invalid target")
        check_params(cmd.get("parameters", []))
        module, function = cmd["entry"].split(":")
        require(identifier(module) and identifier(function), "expected module:function")
        entry = package / (module + ".py")
        require(plain(entry) and entry.is_file(), "not a regular entry file")
        size = entry.stat().st_size
        remaining -= size + (deps.stat().st_size if deps.exists() else 0)
        require(remaining >= 0 and size <= 16 * 1024**2, "entry size limit")
        source = entry.read_bytes()
        tree = ast.parse(source, filename=str(entry))
        compile(tree, str(entry), "exec")
        functions = [node for node in tree.body if isinstance(node, ast.FunctionDef) and node.name == function]
        require(len(functions) == 1, f"expected one synchronous function: {function}")
        args = functions[0].args
        require(len(args.posonlyargs + args.args) == 1 and not args.kwonlyargs
                and not args.vararg and not args.kwarg, f"expected {function}(ctx)")
        result[key] = cmd
    return result


def test_command(package: Path, cmd: dict[str, Any], fixture: dict[str, Any]) -> dict[str, Any]:
    groups = {name: str(uuid4()) for name in fixture.get("groups", [])}
    labels = []
    pages = []
    for page in fixture["pages"]:
        page_id = str(uuid4())
        pages.append({"id": page_id})
        for label in page["labels"]:
            group = groups.setdefault(label["group"], str(uuid4()))
            row: dict[str, Any] = {"pageId": page_id, "id": str(uuid4())}
            if "label.text" in cmd["read"]:
                row["text"] = label["text"]
            if "label.group" in cmd["read"]:
                row["groupId"] = group
            if "label.position" in cmd["read"]:
                x, y = label["position"]
                row["position"] = {"x": x, "y": y}
            labels.append(row)
    params = {}
    group_keys = []
    for param in cmd.get("parameters", []):
        key = param["key"]
        value = fixture.get("parameters", {}).get(key, param.get("default", ""))
        kind = param["type"]
        if kind == "group":
            group_keys.append(key)
            require(groups, "fixture needs a group")
            value = groups[value] if value else next(iter(groups.values()))
        elif kind == "integer":
            require(type(value) is int and param["min"] <= value <= param["max"], key)
        elif kind == "boolean":
            require(type(value) is bool, key)
        elif kind == "enum":
            require(value in param["options"], key)
        else:
            require(isinstance(value, str), key)
        params[key] = value
    show_groups = (group_keys or {"label.group", "label.create"}.intersection(cmd["read"] + cmd["propose"])
                   or any(key.startswith("group.") for key in cmd["propose"]))
    directory = {v: k for k, v in groups.items()} if show_groups else {}
    snapshot = {"apiVersion": 3, "taskId": str(uuid4()), "sessionId": str(uuid4()), "pages": pages,
                "labels": labels, "groups": directory, "groupOrder": list(directory), "targetGroups": list(directory),
                "parameters": params, "groupParameters": group_keys}
    module, function = cmd["entry"].split(":")
    result = execute(package / (module + ".py"), function, snapshot)
    target_ids = {(row["pageId"], row["id"]) for row in labels}
    page_ids = {row["id"] for row in pages}
    for diagnostic in result["diagnostics"]:
        require((diagnostic["pageId"], diagnostic["labelId"]) in target_ids, "unknown diagnostic target")
    structure = result.get("structure", {})
    for field in structure:
        require(STRUCTURE[field] in cmd["propose"], f"unauthorized operation: {field}")
    destinations = set(directory) | {g["ref"] for g in structure.get("createGroups", [])}
    destinations.difference_update(g["id"] for g in structure.get("removeGroups", []))
    for change in result["changes"]:
        if "groupId" in change:
            require(change["groupId"] in destinations, "unknown group")
        if "labelId" not in change:
            require("label.create" in cmd["propose"] and change["pageId"] in page_ids, "unauthorized creation")
        else:
            require((change["pageId"], change["labelId"]) in target_ids, "unknown label")
            for field, capability in (("text", "text"), ("position", "position"), ("groupId", "group"),
                                      ("deleted", "delete")):
                if field in change:
                    require("label." + capability in cmd["propose"], f"unauthorized change: {field}")
    return result


def main() -> None:
    parser = argparse.ArgumentParser(prog="labelqt-ext")
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("validate").add_argument("package", type=Path)
    test = commands.add_parser("test", help="Execute trusted code on a fixture, not a live document")
    test.add_argument("package", type=Path)
    test.add_argument("command")
    test.add_argument("--fixture", type=Path, required=True)
    args = parser.parse_args()
    try:
        entries = validate(args.package)
        if args.action == "validate":
            print("Valid commands:", ", ".join(entries))
        else:
            result = test_command(args.package.absolute(), entries[args.command], json.loads(args.fixture.read_bytes()))
            print(json.dumps(result, indent=2, ensure_ascii=False))
    except (OSError, KeyError, TypeError, ValueError, SyntaxError, AttributeError, RecursionError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()

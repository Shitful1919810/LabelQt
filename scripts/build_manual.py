#!/usr/bin/env python3
"""Build the desktop and Android LabelQt handbooks with Typst."""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
from pathlib import Path


def repo_root() -> Path:
    return Path(__file__).resolve().parents[1]


def referenced_screenshots(typst: str, source: Path) -> list[str]:
    result = subprocess.run(
        [typst, "query", "--root", str(repo_root()), "--input", "screenshot-files=[]", str(source), "<manual-screenshot>", "--field", "value"],
        check=True, stdout=subprocess.PIPE, text=True,
    )
    files = json.loads(result.stdout)
    if not isinstance(files, list) or any(
        not isinstance(file, str) or not file or Path(file).name != file for file in files
    ):
        raise ValueError("Screenshot metadata must contain asset file names.")
    return list(dict.fromkeys(files))


def partition_screenshots(files: list[str], assets: Path) -> tuple[list[str], list[str]]:
    available, missing = [], []
    for file in files:
        (available if (assets / file).is_file() else missing).append(file)
    return available, missing


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sources = {"desktop": "main.typ", "mobile": "mobile.typ"}
    parser.add_argument("--edition", choices=sources, help="Build one book instead of both.")
    parser.add_argument("--output", type=Path, help="Custom PDF path for a single book (default: desktop).")
    parser.add_argument(
        "--typst",
        default="typst",
        help="Typst executable or command name.",
    )
    parser.add_argument(
        "--with-screenshots",
        action="store_true",
        help="Embed available screenshots from manual/assets; keep placeholders for missing files.",
    )
    parser.add_argument(
        "--require-screenshots", action="store_true",
        help="Embed screenshots and fail before building if any referenced image is missing.",
    )
    parser.add_argument(
        "--list-missing-screenshots", action="store_true",
        help="List missing screenshot file names without building a PDF.",
    )
    args = parser.parse_args()

    typst = shutil.which(args.typst)
    if typst is None:
        print(
            "Typst was not found. Install Typst 0.14 or newer, or pass --typst /path/to/typst.",
            file=sys.stderr,
        )
        return 1

    root = repo_root()
    editions = [args.edition or "desktop"] if args.edition or args.output else list(sources)
    jobs = []
    incomplete = False
    for edition in editions:
        source = root / "manual" / sources[edition]
        output = root / (args.output or f"dist/LabelQt-{edition}-zh_CN.pdf")
        available, missing = partition_screenshots(
            referenced_screenshots(typst, source), root / "manual" / "assets"
        )
        print(f"{edition}: {len(available)} available, {len(missing)} missing.")
        for file in missing:
            print(f"  manual/assets/{file}")
        incomplete |= bool(missing)
        jobs.append((source, output, available))

    if incomplete and (args.require_screenshots or not (args.with_screenshots or args.list_missing_screenshots)):
        print("Required screenshots are missing; no PDFs changed.", file=sys.stderr)
        return 1
    if args.list_missing_screenshots:
        return 0

    for source, output, available in jobs:
        output.parent.mkdir(parents=True, exist_ok=True)
        command = [typst, "compile", "--root", str(root)]
        if args.with_screenshots:
            command.extend(["--input", "screenshot-files=" + json.dumps(available)])
        subprocess.run([*command, str(source), str(output)], cwd=root, check=True)
        print(f"Built {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

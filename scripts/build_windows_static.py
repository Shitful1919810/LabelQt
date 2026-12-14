"""Build the standalone Windows executable and its matching redistribution materials."""

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

from package_windows_release import create_zip
from release_packaging import (
    copy_native_dependency_licenses,
    copy_release_notices,
    copy_static_relinking_document,
    write_qt_source_offer,
    write_static_linking_notice,
)

TRIPLET = "x64-windows-static"
PROJECT = "https://github.com/Shitful1919810/LabelQt"


def collect_sources(vcpkg: Path, downloads: Path, destination: Path) -> str:
    share = vcpkg / "installed" / TRIPLET / "share"
    ports = vcpkg / "ports"
    hashes = (ports / "qtbase/cmake/qt_port_data.cmake").read_text(encoding="utf-8")
    destination.mkdir(parents=True)
    shutil.copy2(vcpkg / "triplets" / f"{TRIPLET}.cmake", destination)
    versions = set()
    for module in ("qtbase", "qtsvg"):
        manifest = json.loads((share / module / "vcpkg.spdx.json").read_text(encoding="utf-8"))
        version = next(p["versionInfo"] for p in manifest["packages"] if p["name"] == module).split("#")[0]
        versions.add(version)
        name = f"{module}-everywhere-src-{version}.tar.xz"
        archive = downloads / name
        expected = re.search(rf'set\({module}_HASH\s+"([0-9a-f]{{128}})"', hashes)
        if not archive.is_file() or not expected or hashlib.sha512(archive.read_bytes()).hexdigest() != expected[1]:
            raise SystemExit(f"Missing or mismatched {archive}; check the Qt port and source archive.")
        shutil.copy2(archive, destination)
    if len(versions) != 1:
        raise SystemExit("Qt modules must use the same release.")
    for port in ("qtbase", "qtsvg", "qtkeychain-qt6", "libarchive"):
        shutil.copytree(ports / port, destination / "ports" / port)
    return versions.pop()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vcpkg", required=True, type=Path, help="Classic vcpkg checkout")
    parser.add_argument("--downloads", type=Path, help="Qt archives (default: vcpkg/downloads)")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    vcpkg = args.vcpkg.resolve()
    share = vcpkg / "installed" / TRIPLET / "share"
    preset = "windows-vs-static-release"
    build = root / "build/windows-vs/static-release"
    git = ["git", "-C", str(vcpkg)]
    revision = subprocess.check_output([*git, "rev-parse", "HEAD"], text=True).strip()
    if subprocess.check_output([*git, "status", "--porcelain", "--", "ports", "triplets"]):
        raise SystemExit("Use an unmodified vcpkg ports/triplets tree.")
    subprocess.run([vcpkg / "vcpkg.exe", "install", "qtbase", "qttools[linguist]:x64-windows", "qtsvg",
                    "qtkeychain-qt6", "zlib", "libarchive", "--triplet", TRIPLET], cwd=vcpkg, check=True)
    subprocess.run(["cmake", "--fresh", "--preset", preset,
                    f"-DCMAKE_TOOLCHAIN_FILE={vcpkg / 'scripts/buildsystems/vcpkg.cmake'}",
                    f"-DVCPKG_TARGET_TRIPLET={TRIPLET}"], cwd=root, check=True)
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    version = re.search(r"^CMAKE_PROJECT_VERSION:STATIC=(\d+\.\d+\.\d+)$", cache, re.M)[1]
    tag = f"v{version}"
    output = root / "dist" / tag
    name = f"LabelQt-{tag}-windows-static-compliance"
    url = f"{PROJECT}/releases/download/{tag}/{name}.zip"
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work) / name
        qt = collect_sources(vcpkg, args.downloads or vcpkg / "downloads", folder / "corresponding-source")
        copy_release_notices(root, folder)
        copy_native_dependency_licenses(share, folder)
        copy_static_relinking_document(root, folder)
        write_qt_source_offer(folder, qt_version=qt, qt_source_url=url)
        write_static_linking_notice(folder, qt_version=qt, qt_source_url=url,
                                    relinking_instructions_url=f"{PROJECT}/tree/{tag}")
        listing = subprocess.check_output([vcpkg / "vcpkg.exe", "list"], cwd=vcpkg, text=True, encoding="utf-8")
        packages = [line.split()[0:2] for line in listing.splitlines() if f":{TRIPLET} " in line]
        if not packages:
            raise SystemExit("Could not identify static packages.")
        subprocess.run(["cmake", "--build", "--preset", preset], cwd=root, check=True)
        exe = build / "src/Release/labelqt-static.exe"
        imports = subprocess.check_output(["dumpbin", "/dependents", exe], text=True, errors="replace")
        if re.search(r"(?im)^\s*(?:qt6|qtkeychain|msvcp|vcruntime|libarchive|archive|zlib)\S*\.dll", imports):
            raise SystemExit("Unexpected dynamic dependency:\n" + imports)
        metadata = {"version": version, "preset": preset, "vcpkg": revision, "triplet": TRIPLET,
                    "installed": packages, "sha256": hashlib.sha256(exe.read_bytes()).hexdigest()}
        (folder / "build.json").write_text(json.dumps(metadata, indent=2), encoding="utf-8")
        output.mkdir(parents=True, exist_ok=True)
        create_zip(folder, output / f"{name}.zip", Path(name))
        shutil.copy2(exe, output / f"LabelQt-{tag}-windows-x64-static.exe")
        print(imports, output)


if __name__ == "__main__":
    main()

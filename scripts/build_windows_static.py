"""Build the standalone Windows executable and its matching redistribution materials."""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import tempfile
import urllib.request
import zipfile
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


def qt_source(downloads: Path, module: str, version: str, ports: Path, *, fetch: bool) -> Path:
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise ValueError(f"Unexpected Qt version: {version}")
    manifest = ports / module / "port.data.cmake"
    if not manifest.exists():  # Older vcpkg baselines used one file for all Qt modules.
        manifest = ports / "qtbase/cmake/qt_port_data.cmake"
    hashes = manifest.read_text(encoding="utf-8")
    expected = re.search(rf'set\({module}_HASH\s+"([0-9a-f]{{128}})"', hashes)
    if not expected:
        raise ValueError(f"No SHA-512 for {module} in the pinned vcpkg port")
    archive = downloads / f"{module}-everywhere-src-{version}.tar.xz"
    if not archive.exists() and fetch:
        # A vcpkg binary cache hit can skip downloading the source archive.
        minor = version.rsplit(".", 1)[0]
        url = f"https://download.qt.io/archive/qt/{minor}/{version}/submodules/{archive.name}"
        with tempfile.TemporaryDirectory(dir=downloads) as work:
            candidate = Path(work) / archive.name
            with urllib.request.urlopen(url, timeout=90) as response, candidate.open("wb") as target:
                shutil.copyfileobj(response, target)
            if hashlib.sha512(candidate.read_bytes()).hexdigest() != expected[1]:
                raise ValueError(f"SHA-512 mismatch: {url}")
            candidate.replace(archive)
    elif not archive.is_file() or hashlib.sha512(archive.read_bytes()).hexdigest() != expected[1]:
        raise ValueError(f"Missing or mismatched {archive}; check the Qt port and source archive.")
    return archive


def collect_sources(vcpkg: Path, downloads: Path, destination: Path, *, fetch: bool = False) -> str:
    share = vcpkg / "installed" / TRIPLET / "share"
    ports = vcpkg / "ports"
    destination.mkdir(parents=True)
    shutil.copy2(vcpkg / "triplets" / f"{TRIPLET}.cmake", destination)
    versions = set()
    for module in ("qtbase", "qtsvg"):
        manifest = json.loads((share / module / "vcpkg.spdx.json").read_text(encoding="utf-8"))
        version = next(p["versionInfo"] for p in manifest["packages"] if p["name"] == module).split("#")[0]
        versions.add(version)
        archive = qt_source(downloads, module, version, ports, fetch=fetch)
        shutil.copy2(archive, destination)
    if len(versions) != 1:
        raise SystemExit("Qt modules must use the same release.")
    for port in ("qtbase", "qtsvg", "qtkeychain-qt6", "libarchive"):
        shutil.copytree(ports / port, destination / "ports" / port)
    return versions.pop()


def check_startup(exe: Path, version: str) -> None:
    # Test the isolated executable, not the build tree with its deployed DLLs.
    env = dict(os.environ, QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES="1", QT_QPA_PLATFORM="windows")
    env.pop("QT_PLUGIN_PATH", None)
    env.pop("QT_QPA_PLATFORM_PLUGIN_PATH", None)
    result = subprocess.run([exe, "--version"], env=env, cwd=exe.parent, check=True,
                            stdout=subprocess.PIPE, text=True, timeout=45)
    if result.stdout.strip() != f"LabelQt {version}":
        raise RuntimeError(f"Unexpected version output: {result.stdout!r}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vcpkg", required=True, type=Path, help="Classic vcpkg checkout")
    parser.add_argument("--downloads", type=Path, help="Qt archives (default: vcpkg/downloads)")
    parser.add_argument("--ci", action="store_true", help="Clean temporary builds, fetch missing sources and test startup")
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
    install = [vcpkg / "vcpkg.exe", "install", "qtbase", "qttools[linguist]:x64-windows", "qtsvg",
               "qtkeychain-qt6", "zlib", "libarchive", "--triplet", TRIPLET]
    if args.ci:
        install.extend(["--clean-buildtrees-after-build", "--clean-packages-after-build"])
    subprocess.run(install, cwd=vcpkg, check=True)
    subprocess.run(["cmake", "--fresh", "--preset", preset,
                    f"-DCMAKE_TOOLCHAIN_FILE={vcpkg / 'scripts/buildsystems/vcpkg.cmake'}",
                    f"-DVCPKG_TARGET_TRIPLET={TRIPLET}", "-DCMAKE_REQUIRE_FIND_PACKAGE_LibArchive=ON"],
                   cwd=root, check=True)
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    version = re.search(r"^CMAKE_PROJECT_VERSION:STATIC=(\d+\.\d+\.\d+)$", cache, re.M)[1]
    tag = f"v{version}"
    output = root / "dist" / tag
    name = f"LabelQt-{tag}-windows-static-compliance"
    url = f"{PROJECT}/releases/download/{tag}/{name}.zip"
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work) / name
        qt = collect_sources(vcpkg, args.downloads or vcpkg / "downloads", folder / "corresponding-source",
                             fetch=args.ci)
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
        commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip()
        metadata = {"version": version, "commit": commit, "preset": preset, "vcpkg": revision, "triplet": TRIPLET,
                    "installed": packages, "sha256": hashlib.sha256(exe.read_bytes()).hexdigest()}
        (folder / "build.json").write_text(json.dumps(metadata, indent=2), encoding="utf-8")
        output.mkdir(parents=True, exist_ok=True)
        standalone = output / f"LabelQt-{tag}-windows-x64-static.exe"
        archive = output / f"{name}.zip"
        shutil.copy2(exe, standalone)
        if args.ci:
            check_startup(standalone, version)
        create_zip(folder, archive, Path(name))
        with zipfile.ZipFile(archive) as bundle:
            if bundle.testzip() is not None:
                raise RuntimeError("Corrupt Windows redistribution archive")
        (output / "SHA256SUMS.windows").write_text(
            "".join(f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.name}\n"
                    for path in (standalone, archive)), encoding="utf-8", newline="\n")
        print(imports, output)


if __name__ == "__main__":
    main()

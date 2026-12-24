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
from pathlib import Path, PurePosixPath

from package_windows_release import create_zip
from windows_dependencies import STATIC_QT_FEATURES, WindowsDependencies
from release_packaging import (
    QT_NOTICES,
    copy_native_dependency_licenses,
    copy_release_notices,
    copy_static_relinking_document,
    write_qt_source_offer,
    write_static_linking_notice,
)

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


def collect_sources(deps: WindowsDependencies, downloads: Path, destination: Path, *, fetch: bool = False) -> str:
    ports = deps.root / "ports"
    destination.mkdir(parents=True)
    deps.copy_triplets(destination)
    versions = set()
    for module in ("qtbase", "qtsvg"):
        manifest = json.loads((deps.share / module / "vcpkg.spdx.json").read_text(encoding="utf-8"))
        version = next(p["versionInfo"] for p in manifest["packages"] if p["name"] == module).split("#")[0]
        versions.add(version)
        archive = qt_source(downloads, module, version, ports, fetch=fetch)
        shutil.copy2(archive, destination)
    if len(versions) != 1:
        raise SystemExit("Qt modules must use the same release.")
    for port in ("qtbase", "qtsvg", "qtkeychain-qt6", "libarchive"):
        shutil.copytree(ports / port, destination / "ports" / port)
    return versions.pop()


def release_executable(build: Path, target: str = "LabelQt") -> Path:
    manifest = build / f"{target}-Release.path"
    exe = Path(manifest.read_text(encoding="utf-8").strip())
    if not exe.is_absolute() or not exe.is_file():
        raise FileNotFoundError(f"Missing {target} Release executable from {manifest}: {exe}")
    return exe


def check_static_binary(binary: bytes, imports: str, *, release_only: bool) -> None:
    # Legacy triplets may use the Windows SDK codecs, but never a versioned ICU runtime.
    external = r"(?:qt6|qtkeychain|msvcp|vcruntime|concrt|libarchive|archive|zlib|icu(?:dt|uc|in|io)\d|libssl|libcrypto)"
    if re.search(rf"(?im)^\s*{external}\S*\.dll\s*$", imports):
        raise RuntimeError("Unexpected dynamic dependency:\n" + imports)
    if not release_only:
        return
    if re.search(r"(?im)^\s*icu\S*\.dll\s*$", imports):
        raise RuntimeError("Unexpected ICU dependency. Rebuild qtbase with FEATURE_winsdkicu=OFF.")
    if re.search(rb"icudt[0-9]+[lb]/root\.res\x00", binary):
        raise RuntimeError("Embedded ICU data found. Check qtbase features and use a clean vcpkg installation.")


def check_startup(exe: Path, version: str, materials: Path) -> None:
    # Test the isolated executable, not the build tree with its deployed DLLs.
    env = dict(os.environ, QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES="1", QT_QPA_PLATFORM="windows")
    env.pop("QT_PLUGIN_PATH", None)
    env.pop("QT_QPA_PLATFORM_PLUGIN_PATH", None)
    result = subprocess.run([exe, "--version"], env=env, cwd=exe.parent, check=True,
                            stdout=subprocess.PIPE, text=True, timeout=45)
    if result.stdout.strip() != f"LabelQt {version}":
        raise RuntimeError(f"Unexpected version output: {result.stdout!r}")
    output = subprocess.run([exe, "--licenses"], env=env, cwd=exe.parent, check=True,
                            stdout=subprocess.PIPE, timeout=45).stdout.replace(b"\r", b"")
    for path in [materials / "LICENSE.txt", materials / "THIRD_PARTY_NOTICES.md",
                 *(materials / "licenses").rglob("*")]:
        if path.is_dir():
            continue
        body = path.read_bytes().replace(b"\r", b"")
        if not body or body not in output:
            raise RuntimeError(f"Missing embedded notice: {path.relative_to(materials)}")


def package_standalone(exe: Path, materials: Path) -> Path:
    """Keep the executable and notices together, without duplicating the Qt source archives."""
    portable = exe.with_suffix(".zip")
    if exe.suffix.lower() != ".exe" or portable.resolve() == materials.resolve():
        raise ValueError("Expected an EXE and a separate compliance ZIP")
    prefix = materials.stem + "/"
    with zipfile.ZipFile(materials) as source:
        metadata = json.loads(source.read(prefix + "build.json"))
        if hashlib.sha256(exe.read_bytes()).hexdigest() != metadata["sha256"]:
            raise ValueError("Executable does not match the redistribution materials")
        documents = ("LICENSE.txt", "THIRD_PARTY_NOTICES.md", "QT_SOURCE_OFFER.txt",
                     "STATIC_LINKING_NOTICE.txt", "RELINKING.md", "build.json")
        with tempfile.TemporaryDirectory(dir=portable.parent) as work:
            candidate = Path(work) / portable.name
            with zipfile.ZipFile(candidate, "w", zipfile.ZIP_DEFLATED) as out:
                out.write(exe, "labelqt.exe")
                for name in documents:
                    out.writestr(name, source.read(prefix + name))
                for entry in source.namelist():
                    if not entry.startswith(prefix + "licenses/") or entry.endswith("/"):
                        continue
                    relative = entry.removeprefix(prefix)
                    if ".." in PurePosixPath(relative).parts or "\\" in relative:
                        raise ValueError(f"Invalid license path: {entry}")
                    if not relative.startswith("licenses/Qt/"):
                        out.writestr(relative, source.read(entry))
                # Earlier Actions artifacts lack the dedicated Qt license directory.
                for name in QT_NOTICES:
                    out.write(Path(__file__).resolve().parents[1] / "LICENSES/Qt" / name, f"licenses/Qt/{name}")
            candidate.replace(portable)
    return portable


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    inputs = parser.add_mutually_exclusive_group(required=True)
    inputs.add_argument("--vcpkg", type=Path, help="Classic vcpkg checkout")
    inputs.add_argument("--repackage", type=Path, nargs=2, metavar=("EXE", "COMPLIANCE_ZIP"),
                        help="Package a previously built executable with its notices without rebuilding")
    parser.add_argument("--downloads", type=Path, help="Qt archives (default: vcpkg/downloads)")
    parser.add_argument("--ci", action="store_true", help="Clean temporary builds, fetch missing sources and test startup")
    parser.add_argument("--release-only", action="store_true", help="Build only Release dependencies and host tools")
    parser.add_argument("--phase", choices=("all", "dependencies", "package"), default="all",
                        help="Split CI at the dependency cache boundary")
    args = parser.parse_args()
    if args.repackage:
        print(package_standalone(*args.repackage))
        return
    root = Path(__file__).resolve().parents[1]
    vcpkg = args.vcpkg.resolve()
    deps = WindowsDependencies(vcpkg, args.release_only)
    preset = "windows-vs-static-release"
    build = root / "build/windows-vs/static-release"
    git = ["git", "-C", str(vcpkg)]
    revision = subprocess.check_output([*git, "rev-parse", "HEAD"], text=True).strip()
    if subprocess.check_output([*git, "status", "--porcelain", "--", "ports", "triplets"]):
        raise SystemExit("Use an unmodified vcpkg ports/triplets tree.")
    if args.phase != "package":
        install = deps.install_command()
        if args.ci:
            install.extend(["--clean-buildtrees-after-build", "--clean-packages-after-build"])
        subprocess.run(install, cwd=vcpkg, check=True)
    if args.phase == "dependencies":
        return
    # Keep a stable resource directory for incremental Visual Studio builds.
    inputs_dir = build / "release-inputs"
    native_dir = inputs_dir / "licenses/native"
    if native_dir.exists():
        shutil.rmtree(native_dir)
    copy_native_dependency_licenses(deps.share, inputs_dir)
    subprocess.run(["cmake", "--fresh", "--preset", preset, *deps.cmake_args(),
                    f"-DLABELQT_NATIVE_NOTICES_DIR={native_dir.as_posix()}",
                    "-DCMAKE_REQUIRE_FIND_PACKAGE_LibArchive=ON"],
                   cwd=root, check=True)
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    version = json.loads((root / "version.json").read_text(encoding="utf-8"))["version"]
    if version.split("-")[0] != re.search(r"^CMAKE_PROJECT_VERSION:STATIC=(.+)$", cache, re.M)[1]:
        raise RuntimeError("CMake version does not match version.json")
    tag = f"v{version}"
    output = root / "dist" / tag
    name = f"LabelQt-{tag}-windows-static-compliance"
    url = f"{PROJECT}/releases/download/{tag}/{name}.zip"
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work) / name
        qt = collect_sources(deps, args.downloads or vcpkg / "downloads", folder / "corresponding-source",
                             fetch=args.ci)
        copy_release_notices(root, folder)
        shutil.copytree(native_dir, folder / "licenses/native")
        copy_static_relinking_document(root, folder)
        write_qt_source_offer(folder, qt_version=qt, qt_source_url=url)
        write_static_linking_notice(folder, qt_version=qt, qt_source_url=url,
                                    relinking_instructions_url=f"{PROJECT}/tree/{tag}")
        listing = subprocess.check_output([vcpkg / "vcpkg.exe", "list", "--x-json"], cwd=vcpkg)
        packages = deps.target_packages(json.loads(listing))
        build_args = ["cmake", "--build", "--preset", preset]
        if args.ci:
            build_args.extend(["--target", "LabelQt", "StaticQtSmoke"])
        subprocess.run(build_args, cwd=root, check=True)
        if args.ci:
            subprocess.run([release_executable(build, "StaticQtSmoke")], cwd=work, check=True, timeout=45)
        exe = release_executable(build)
        imports = subprocess.check_output(["dumpbin", "/dependents", exe], text=True, errors="replace")
        binary = exe.read_bytes()
        check_static_binary(binary, imports, release_only=args.release_only)
        commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip()
        metadata = {"version": version, "commit": commit, "preset": preset, "vcpkg": revision,
                    "triplet": deps.target, "host_triplet": deps.host,
                    "installed": packages, "exe_bytes": len(binary), "sha256": hashlib.sha256(binary).hexdigest()}
        if args.release_only:
            metadata["requested_qtbase_features"] = STATIC_QT_FEATURES
        (folder / "build.json").write_text(json.dumps(metadata, indent=2), encoding="utf-8")
        output.mkdir(parents=True, exist_ok=True)
        standalone = output / f"LabelQt-{tag}-windows-x64-static.exe"
        archive = output / f"{name}.zip"
        shutil.copy2(exe, standalone)
        if args.ci:
            check_startup(standalone, version, folder)
        create_zip(folder, archive, Path(name))
        with zipfile.ZipFile(archive) as bundle:
            if bundle.testzip() is not None:
                raise RuntimeError("Corrupt Windows redistribution archive")
        portable = package_standalone(standalone, archive)
        sizes = f"LabelQt Windows x64 | EXE {len(binary):,} bytes | ZIP {portable.stat().st_size:,} bytes"
        print(sizes)
        if summary := os.environ.get("GITHUB_STEP_SUMMARY"):
            with open(summary, "a", encoding="utf-8") as report:
                print(sizes, file=report)
        (output / "SHA256SUMS.windows").write_text(
            "".join(f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.name}\n"
                    for path in (standalone, portable, archive)), encoding="utf-8", newline="\n")
        print(imports, output)


if __name__ == "__main__":
    main()

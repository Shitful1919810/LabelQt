"""Verify the Android release and assemble its matching source and licence archive."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tarfile
import tempfile
import zipfile

from devtool import android_environment
from package_windows_release import create_zip
from release_packaging import QT_NOTICES, copy_release_notices

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build/android/arm64-release"
DEPLOY = BUILD / "src/mobile/android-build"
QT = "6.10.2"
QT_SOURCES = {
    "qtbase": "aeb78d29291a2b5fd53cb55950f8f5065b4978c25fb1d77f627d695ab9adf21e",
    "qtdeclarative": "a249914ff66cdcdbf0df8b5ffad997a2ee6dce01cc17d43c6cc56fdc1d0f4b0f",
    "qtimageformats": "8b8f9c718638081e7b3c000e7f31910140b1202a98e98df5d1b496fe6f639d67",
    "qtsvg": "f07ff80f38caf235187200345392ca7479445ddf49a36c3694cd52a735dad6e1",
}
CERT = "e5de819ab3e9a1723cc44e9e5c0d2d3f8d365e5105403e9ee992bbe0e972e164"


def verify_apk(apk, tools, config, signed):
    subprocess.run([tools / "zipalign", "-c", "-P", "16", "4", apk], check=True)
    metadata = subprocess.check_output([tools / "aapt", "dump", "badging", apk], text=True)
    for field in ("name='org.labelqt.mobile'", f"versionName='{config['version']}'",
                  f"versionCode='{config['androidVersionCode']}'", "native-code: 'arm64-v8a'",
                  "sdkVersion:'28'", "targetSdkVersion:'36'"):
        if field not in metadata or "application-debuggable" in metadata:
            raise ValueError(f"Unexpected APK metadata: {field}")
    if signed:
        certs = subprocess.check_output([tools / "apksigner", "verify", "--print-certs", apk], text=True)
        if re.findall(r"Signer #\d+ certificate SHA-256 digest: (\w+)", certs) != [CERT]:
            raise ValueError("Unexpected signing certificate")
    with zipfile.ZipFile(apk) as bundle:
        for name in QT_NOTICES:
            if not bundle.read("assets/licenses/Qt/" + name):
                raise ValueError(name)
        libs = sorted(n for n in bundle.namelist() if n.startswith("lib/") and n.endswith(".so"))
        if "lib/arm64-v8a/libLabelQtMobile_arm64-v8a.so" not in libs:
            raise ValueError("Missing native application")
        for name in libs:
            with bundle.open(name) as elf:
                header = elf.read(65536)
            offset = struct.unpack_from("<Q", header, 32)[0]
            size, count = struct.unpack_from("<HH", header, 54)
            for i in range(count):
                kind, _, pos, addr, _, _, _, align = struct.unpack_from("<IIQQQQQQ", header, offset + i * size)
                if kind == 1 and (align < 16384 or (addr - pos) % 16384):
                    raise ValueError(f"ELF segment not 16 KiB aligned: {name}")
    return libs


def collect_sources(folder, qt, cache):
    cache.mkdir(parents=True, exist_ok=True)
    sources = folder / "source"
    sources.mkdir()
    sbom = folder / "sbom"
    sbom.mkdir()
    archives = {}
    for module, digest in QT_SOURCES.items():
        path = cache / f"{module}-everywhere-src-{QT}.tar.xz"
        if not path.exists():
            url = f"https://download.qt.io/archive/qt/6.10/{QT}/submodules/{path.name}"
            subprocess.run(["curl", "-fLsS", "--retry", "4", "--remove-on-error", "-o", path, url], check=True)
        archives[module] = path, digest
        reports = list((qt / "sbom").glob(f"{module}-{QT}.*"))
        if not reports:
            raise FileNotFoundError(f"Missing SBOM for {module}")
        for report in reports:
            shutil.copy2(report, sbom)
    # Use the exact tarballs that CMake fetched and verified for this build.
    cmake = (ROOT / "src/mobile/CMakeLists.txt").read_text()
    for module in ("labelqt_xz", "labelqt_archive"):
        url, digest = re.search(r"FetchContent_Declare\(" + module + r"\s+URL (\S+)\s+URL_HASH SHA256=(\w+)", cmake).groups()
        path = next((BUILD / "_deps").rglob(Path(url).name))
        archives[path.name.removesuffix(".tar.xz")] = path, digest
    for module, (path, digest) in archives.items():
        if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
            raise ValueError(f"Source digest mismatch: {path.name}")
        shutil.copy2(path, sources)
        (sources / (path.name + ".sha256")).write_text(f"{digest}  {path.name}\n")
        with tarfile.open(path) as tar:
            for entry in tar:
                rel = Path(*Path(entry.name).parts[1:])
                if not entry.isfile() or ".." in rel.parts:
                    continue
                if "LICENSES" not in rel.parts and not re.match(
                        r"(?i)^(copying|licen[cs]e|notice|copyright)", rel.name):
                    continue
                target = folder / "licenses" / module / rel
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(tar.extractfile(entry).read())


def package(out, config, libs, env, cache):
    tag = "v" + config["version"]
    name = f"LabelQt-{tag}-android-compliance"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work) / name
        folder.mkdir()
        copy_release_notices(ROOT, folder)
        collect_sources(folder, Path(env["QT_ANDROID_DIR"]), cache)
        ndk = folder / "licenses/ndk"
        ndk.mkdir()
        for notice in ("NOTICE", "NOTICE.toolchain"):
            shutil.copy2(Path(env["ANDROID_NDK_ROOT"]) / notice, ndk)
        sdk = DEPLOY / "build/outputs/sdk-dependencies/release/sdkDependencies.txt"
        shutil.copy2(sdk, folder)
        modules = Path(env["GRADLE_USER_HOME"]) / "caches/modules-2/files-2.1"
        for group, artifact, version in re.findall(
                r'groupId: "([^"]+)"\s+artifactId: "([^"]+)"\s+version: "([^"]+)"', sdk.read_text()):
            for jar in (modules / group / artifact / version).glob("*/*"):
                if jar.suffix in (".jar", ".aar"):
                    with zipfile.ZipFile(jar) as bundle:
                        for item in bundle.namelist():
                            if re.search(r"(?i)(^|/)(license|notice|copying)(\.\w+)?$", item):
                                bundle.extract(item, folder / "licenses/maven" / group / artifact)
        shutil.copy2(ROOT / "README.md", folder)
        shutil.copy2(ROOT / "docs/android-build.md", folder / "REBUILD.md")
        (folder / "native-libraries.txt").write_text("\n".join(libs) + "\n")
        commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
        (folder / "SOURCE.txt").write_text(f"""LabelQt {tag} Android ARM64
git clone https://github.com/Shitful1919810/LabelQt.git
cd LabelQt
git checkout {commit}
git submodule update --init --recursive
Follow REBUILD.md for toolchain setup, building and signing with your own key.
See source/ for Qt {QT}, libarchive and XZ sources, sbom/ and licenses/ for notices.
Use QT_ANDROID_DIR with your rebuilt shared Qt and a clean build directory.
Reverse engineering to debug modifications to LGPL components is permitted.
Back up workspaces before changing signing identities.
""")
        create_zip(folder, out / (name + ".zip"), Path(name))
    shutil.copy2(DEPLOY / "LabelQtMobile.apk", out / f"LabelQt-{tag}-android-arm64-unsigned.apk")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--verify-signed", type=Path)
    parser.add_argument("--cache", type=Path, default=ROOT / "build/qt-source")
    args = parser.parse_args()
    config = json.loads((ROOT / "version.json").read_text())
    if args.verify_signed:
        verify_apk(args.verify_signed, Path(os.environ["ANDROID_SDK_ROOT"]) / "build-tools/36.0.0", config, True)
    else:
        env = android_environment(ROOT)
        libs = verify_apk(DEPLOY / "LabelQtMobile.apk", Path(env["ANDROID_SDK_ROOT"]) / "build-tools/36.0.0", config, False)
        package(ROOT / "build/release/android", config, libs, env, args.cache)

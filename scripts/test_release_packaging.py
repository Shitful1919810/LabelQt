#!/usr/bin/env python3
"""Focused tests for release tree filtering and static compliance files."""

import hashlib
import io
import json
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

from build_windows_static import check_startup, check_static_binary, package_standalone, qt_source, release_executable
from release_packaging import (
    QT_NOTICES,
    copy_native_dependency_licenses,
    prepare_windows_release_tree,
    write_qt_source_offer,
    write_static_linking_notice,
)
from package_windows_msi import msi_version
from windows_dependencies import WindowsDependencies


class ReleasePackagingTests(unittest.TestCase):
    def test_static_qt_features_and_legacy_install(self) -> None:
        install = WindowsDependencies(Path("vcpkg"), release_only=True).install_command()
        spec, = [arg for arg in install if arg.startswith("qtbase")]
        features = set(spec.removeprefix("qtbase[").removesuffix("]").split(","))
        self.assertTrue({"core", "widgets", "gui", "concurrent", "png", "jpeg",
                         "harfbuzz", "freetype", "pcre2", "zstd"} <= features)
        self.assertTrue(features.isdisjoint({"icu", "sql", "openssl", "opengl", "network"}))
        self.assertIn("qtbase", WindowsDependencies(Path("vcpkg")).install_command())

    def test_static_binary_rejects_runtime_dependencies_and_icu_data(self) -> None:
        imports = "    KERNEL32.dll\n    USER32.dll\n"
        check_static_binary(b"MZ", imports, release_only=True)
        for dll in ("icu.dll", "ICUUC.DLL", "icuin.dll"):
            with self.subTest(dll=dll):
                check_static_binary(b"MZ", imports + dll, release_only=False)
                with self.assertRaisesRegex(RuntimeError, "ICU dependency"):
                    check_static_binary(b"MZ", imports + dll, release_only=True)
        for dll in ("Qt6Core.dll", "VCRUNTIME140_1.dll", "MSVCP140.dll", "icuuc78.dll", "libcrypto-3-x64.dll"):
            with self.subTest(dll=dll), self.assertRaisesRegex(RuntimeError, "dynamic dependency"):
                check_static_binary(b"MZ", imports + "    " + dll, release_only=True)
        old = b"MZ\x00icudt78l/root.res\x00"
        check_static_binary(old, imports, release_only=False)
        with self.assertRaisesRegex(RuntimeError, "Embedded ICU"):
            check_static_binary(old, imports, release_only=True)

    def test_portable_zip_carries_qt_notices_with_the_matching_exe(self) -> None:
        with tempfile.TemporaryDirectory() as work:
            exe = Path(work) / "LabelQt-static.exe"
            exe.write_bytes(b"static")
            materials = Path(work) / "compliance.zip"
            with zipfile.ZipFile(materials, "w") as archive:
                digest = hashlib.sha256(exe.read_bytes()).hexdigest()
                archive.writestr("compliance/build.json", json.dumps({"sha256": digest}))
                for name in ("LICENSE.txt", "THIRD_PARTY_NOTICES.md", "QT_SOURCE_OFFER.txt",
                             "STATIC_LINKING_NOTICE.txt", "RELINKING.md", "licenses/native/qtbase/copyright",
                             "corresponding-source/qtbase.tar.xz"):
                    archive.writestr("compliance/" + name, b"example")

            with zipfile.ZipFile(package_standalone(exe, materials)) as portable:
                self.assertEqual(portable.read("labelqt.exe"), b"static")
                self.assertIn("licenses/native/qtbase/copyright", portable.namelist())
                self.assertNotIn("corresponding-source/qtbase.tar.xz", portable.namelist())
                for name in QT_NOTICES:
                    original = Path(__file__).resolve().parents[1] / "LICENSES/Qt" / name
                    self.assertEqual(portable.read("licenses/Qt/" + name), original.read_bytes())
            exe.write_bytes(b"other")
            with self.assertRaisesRegex(ValueError, "does not match"):
                package_standalone(exe, materials)

    def test_release_executable_uses_cmake_target_not_stale_output(self) -> None:
        with tempfile.TemporaryDirectory() as work:
            build = Path(work).resolve() / "VS build"
            stale = build / "src/Release/labelqt-static.exe"
            stale.parent.mkdir(parents=True)
            stale.write_bytes(b"old")
            exe = build / "Release/labelqt-static.exe"
            manifest = build / "LabelQt-Release.path"
            manifest.write_text(f"{exe.as_posix()}\n", encoding="utf-8")
            with self.assertRaisesRegex(FileNotFoundError, "Missing LabelQt Release executable"):
                release_executable(build)
            exe.parent.mkdir()
            exe.write_bytes(b"new")
            self.assertEqual(release_executable(build), exe)

    def test_release_triplets_match_install_configure_and_redistribution(self) -> None:
        with tempfile.TemporaryDirectory() as work:
            deps = WindowsDependencies(Path(work), release_only=True)
            install = deps.install_command()
            configure = deps.cmake_args()
            self.assertEqual(install[install.index("--triplet") + 1], deps.target)
            self.assertEqual(install[install.index("--host-triplet") + 1], deps.host)
            self.assertIn(f"qttools[linguist]:{deps.host}", install)
            self.assertIn(f"--overlay-triplets={deps.triplets}", install)
            self.assertIn(f"-DVCPKG_OVERLAY_TRIPLETS={deps.triplets}", configure)
            self.assertIn(f"-DVCPKG_HOST_TRIPLET={deps.host}", configure)
            self.assertIn(f"-DVCPKG_TARGET_TRIPLET={deps.target}", configure)
            self.assertIn("-DCMAKE_CONFIGURATION_TYPES=Release", configure)
            self.assertIn("-DCMAKE_TRY_COMPILE_CONFIGURATION=Release", configure)
            host_share = deps.root / "installed" / deps.host / "share"
            self.assertIn(f"-DQt6LinguistTools_DIR={host_share / 'Qt6LinguistTools'}", configure)
            self.assertEqual(deps.share, Path(work) / "installed" / deps.target / "share")
            deps.copy_triplets(Path(work))
            for name, linkage in [(deps.target, "static"), (deps.host, "dynamic")]:
                config = (Path(work) / f"{name}.cmake").read_text()
                self.assertIn("set(VCPKG_BUILD_TYPE release)", config)
                self.assertIn(f"set(VCPKG_CRT_LINKAGE {linkage})", config)
                self.assertIn(f"set(VCPKG_LIBRARY_LINKAGE {linkage})", config)

    def test_static_package_list_excludes_host_and_preserves_versions(self) -> None:
        deps = WindowsDependencies(Path("vcpkg"), release_only=True)
        spec = f"vcpkg-cmake-config-with-a-long-name:{deps.target}"
        listing = {
            spec: {"triplet": deps.target, "version": "2026-10-16", "port_version": 2},
            f"qtbase:{deps.target}": {"triplet": deps.target, "version": "6.11.2", "port_version": 0},
            f"qtbase:{deps.host}": {"triplet": deps.host, "version": "6.11.2", "port_version": 0},
        }
        self.assertEqual(deps.target_packages(listing),
                         [[f"qtbase:{deps.target}", "6.11.2"], [spec, "2026-10-16#2"]])
        with self.assertRaises(ValueError):
            deps.target_packages({})

    def test_existing_local_windows_install_is_reused_by_default(self) -> None:
        deps = WindowsDependencies(Path("vcpkg"))
        self.assertEqual(deps.target, "x64-windows-static")
        self.assertEqual(deps.host, "x64-windows")
        self.assertEqual(deps.triplets, deps.root / "triplets")
        self.assertFalse(any("overlay" in arg.lower() for arg in deps.install_command() + deps.cmake_args()))

    def test_static_source_is_verified_on_download_and_cache_hit(self) -> None:
        source = b"qt source archive"
        hashes = f'set(qtbase_HASH "{hashlib.sha512(source).hexdigest()}")'
        with tempfile.TemporaryDirectory() as work, patch("urllib.request.urlopen") as request:
            downloads = Path(work) / "downloads"
            downloads.mkdir()
            port = Path(work) / "ports/qtbase"
            (port / "cmake").mkdir(parents=True)
            (port / "port.data.cmake").write_text(hashes)
            args = downloads, "qtbase", "6.8.3", port.parent
            with self.assertRaises(ValueError):
                qt_source(*args, fetch=False)
            request.assert_not_called()
            request.return_value = io.BytesIO(b"corrupt")
            with self.assertRaisesRegex(ValueError, "SHA-512"):
                qt_source(*args, fetch=True)
            self.assertEqual(list(downloads.iterdir()), [])
            request.return_value = io.BytesIO(source)
            archive = qt_source(*args, fetch=True)
            self.assertEqual(archive.read_bytes(), source)
            request.reset_mock()
            (port / "port.data.cmake").rename(port / "cmake/qt_port_data.cmake")
            self.assertEqual(qt_source(*args, fetch=True), archive)
            archive.write_bytes(b"corrupt")
            with self.assertRaises(ValueError):
                qt_source(*args, fetch=True)
            request.assert_not_called()

    @patch("build_windows_static.subprocess.run")
    def test_static_startup_requires_expected_version_and_embedded_notices(self, run) -> None:
        from subprocess import CompletedProcess
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            (root / "licenses/Qt").mkdir(parents=True)
            (root / "LICENSE.txt").write_bytes(b"MIT")
            (root / "THIRD_PARTY_NOTICES.md").write_bytes(b"Notices")
            (root / "licenses/Qt/NOTICE.txt").write_bytes(b"Qt\r\nLGPL")
            version = CompletedProcess([], 0, "LabelQt 1.0.0\n")
            notices = CompletedProcess([], 0, b"MIT\nNotices\nQt\nLGPL")
            run.side_effect = [version, notices, version, version, notices]
            check_startup(Path("example.exe"), "1.0.0", root)
            self.assertEqual(run.call_args.kwargs["env"]["QT_QPA_PLATFORM"], "windows")
            self.assertEqual(run.call_args.args[0][-1], "--licenses")
            with self.assertRaisesRegex(RuntimeError, "Unexpected version"):
                check_startup(Path("example.exe"), "2.0.0", root)
            (root / "licenses/native").mkdir()
            (root / "licenses/native/copyright").write_bytes(b"missing")
            with self.assertRaisesRegex(RuntimeError, "Missing embedded notice"):
                check_startup(Path("example.exe"), "1.0.0", root)

    def create_source_tree(self, root: Path) -> Path:
        source = root / "source"
        (source / "scripts" / "official" / "test").mkdir(parents=True)
        (source / "scripts" / "official" / "ocr_preview").mkdir(parents=True)
        (source / "labelqt.exe").write_bytes(b"shared")
        (source / "labelqt-static.exe").write_bytes(b"static")
        (source / "DiffMatchPatch.lib").write_bytes(b"development artifact")
        (source / "scripts" / "official" / "test" / "script.json").write_text("{}", encoding="utf-8")
        (source / "scripts" / "official" / "ocr_preview" / "script.json").write_text("{}", encoding="utf-8")
        return source

    def test_shared_tree_excludes_static_and_development_files(self) -> None:
        with tempfile.TemporaryDirectory() as temporary_directory:
            root = Path(temporary_directory)
            destination = root / "destination"
            prepare_windows_release_tree(self.create_source_tree(root), destination, "shared")

            self.assertEqual((destination / "labelqt.exe").read_bytes(), b"shared")
            self.assertFalse((destination / "labelqt-static.exe").exists())
            self.assertFalse((destination / "DiffMatchPatch.lib").exists())
            self.assertFalse((destination / "scripts" / "official" / "test").exists())
            self.assertTrue((destination / "scripts" / "official" / "ocr_preview" / "script.json").is_file())

    def test_static_tree_uses_stable_executable_name(self) -> None:
        with tempfile.TemporaryDirectory() as temporary_directory:
            root = Path(temporary_directory)
            destination = root / "destination"
            prepare_windows_release_tree(self.create_source_tree(root), destination, "static")

            self.assertEqual((destination / "labelqt.exe").read_bytes(), b"static")
            self.assertFalse((destination / "labelqt-static.exe").exists())

    def test_release_tree_can_exclude_all_automation_scripts(self) -> None:
        with tempfile.TemporaryDirectory() as temporary_directory:
            root = Path(temporary_directory)
            destination = root / "destination"
            prepare_windows_release_tree(
                self.create_source_tree(root),
                destination,
                "shared",
                include_automation_scripts=False,
            )

            self.assertFalse((destination / "scripts").exists())

    def test_dependency_licenses_and_static_notice_are_written(self) -> None:
        with tempfile.TemporaryDirectory() as temporary_directory:
            root = Path(temporary_directory)
            license_root = root / "share"
            destination = root / "destination"
            (license_root / "qtbase").mkdir(parents=True)
            (license_root / "qtkeychain").mkdir(parents=True)
            (license_root / "qtbase" / "copyright").write_text("Qt license", encoding="utf-8")
            (license_root / "qtkeychain" / "copyright").write_text("QtKeychain license", encoding="utf-8")
            (license_root / "ignored.txt").write_text("not a license", encoding="utf-8")

            self.assertEqual(copy_native_dependency_licenses(license_root, destination), 2)
            self.assertTrue((destination / "licenses" / "native" / "qtbase" / "copyright").is_file())
            self.assertTrue((destination / "licenses" / "native" / "qtkeychain" / "copyright").is_file())
            self.assertFalse((destination / "licenses" / "native" / "ignored.txt").exists())

            write_qt_source_offer(
                destination,
                qt_version="6.8.3",
                qt_source_url="https://example.invalid/qt-source.tar.xz",
            )
            source_offer = (destination / "QT_SOURCE_OFFER.txt").read_text(encoding="utf-8")
            self.assertIn("Qt 6.8.3", source_offer)

            write_static_linking_notice(
                destination,
                qt_version="6.8.3",
                qt_source_url="https://example.invalid/qt-source.tar.xz",
                relinking_instructions_url="https://example.invalid/relinking",
            )
            notice = (destination / "STATIC_LINKING_NOTICE.txt").read_text(encoding="utf-8")
            self.assertIn("Qt 6.8.3", notice)
            self.assertIn("qt-source.tar.xz", notice)

    def test_vcpkg_qt6_license_directory(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for package in ("qtbase", "qtkeychain-qt6"):
                folder = root / "share" / package
                folder.mkdir(parents=True)
                (folder / "copyright").write_text("License", encoding="utf-8")
            self.assertEqual(copy_native_dependency_licenses(root / "share", root / "dest"), 2)

    def test_dependency_license_copy_rejects_missing_required_package(self) -> None:
        with tempfile.TemporaryDirectory() as temporary_directory:
            root = Path(temporary_directory)
            license_root = root / "share"
            destination = root / "destination"
            (license_root / "qtbase").mkdir(parents=True)
            (license_root / "qtbase" / "copyright").write_text("Qt license", encoding="utf-8")

            with self.assertRaisesRegex(FileNotFoundError, "qtkeychain"):
                copy_native_dependency_licenses(license_root, destination)

    def test_msi_versions_preserve_prerelease_order(self) -> None:
        versions = [
            msi_version("v0.1.0-alpha.2"),
            msi_version("v0.1.0-beta.1"),
            msi_version("v0.1.0-rc.1"),
            msi_version("v0.1.0"),
            msi_version("v0.1.1-alpha.1"),
        ]
        numeric_versions = [tuple(int(part) for part in version.split(".")) for version in versions]
        self.assertEqual(numeric_versions, sorted(numeric_versions))
        self.assertEqual(len(numeric_versions), len(set(numeric_versions)))


if __name__ == "__main__":
    unittest.main()

"""Shared vcpkg configuration for the static Windows release and its host tools."""

import shutil
from dataclasses import dataclass
from pathlib import Path


# Explicit core suppresses vcpkg defaults (including the full ICU data set).
# Retain shaping, font rendering, image codecs and resource compression.
STATIC_QT_FEATURES = (
    "core", "async-io", "concurrent", "doubleconversion", "freetype", "gui",
    "harfbuzz", "jpeg", "pcre2", "png", "sessionmanager", "thread", "widgets", "zstd",
)


@dataclass(frozen=True)
class WindowsDependencies:
    root: Path
    release_only: bool = False

    @property
    def target(self) -> str:
        return "x64-windows-static-release" if self.release_only else "x64-windows-static"

    @property
    def host(self) -> str:
        return "x64-windows-release" if self.release_only else "x64-windows"

    @property
    def triplets(self) -> Path:
        if self.release_only:
            return Path(__file__).resolve().parents[1] / "cmake/triplets"
        return self.root / "triplets"

    @property
    def share(self) -> Path:
        return self.root / "installed" / self.target / "share"

    def install_command(self) -> list[str]:
        # Linguist runs on the build host; do not link its dynamic Qt into LabelQt.
        command = [
            str(self.root / "vcpkg.exe"), "install",
            f"qtbase[{','.join(STATIC_QT_FEATURES)}]" if self.release_only else "qtbase",
            f"qttools[linguist]:{self.host}",
            "qtsvg", "qtkeychain-qt6", "zlib", "libarchive",
            "--triplet", self.target, "--host-triplet", self.host,
        ]
        if self.release_only:
            command.append(f"--overlay-triplets={self.triplets}")
        return command

    def cmake_args(self) -> list[str]:
        args = [
            f"-DCMAKE_TOOLCHAIN_FILE={self.root / 'scripts/buildsystems/vcpkg.cmake'}",
            f"-DVCPKG_TARGET_TRIPLET={self.target}",
            f"-DVCPKG_HOST_TRIPLET={self.host}",
        ]
        if self.release_only:
            args.extend([
                f"-DVCPKG_OVERLAY_TRIPLETS={self.triplets}",
                "-DCMAKE_CONFIGURATION_TYPES=Release",
                "-DCMAKE_TRY_COMPILE_CONFIGURATION=Release",
                f"-DQt6LinguistTools_DIR={self.root / 'installed' / self.host / 'share/Qt6LinguistTools'}",
            ])
        return args

    def target_packages(self, listing: dict) -> list[list[str]]:
        # Use vcpkg's JSON output: display columns truncate long triplets and versions.
        packages = []
        for spec, package in sorted(listing.items()):
            if package["triplet"] != self.target:
                continue
            version = package["version"]
            if package["port_version"]:
                version += f"#{package['port_version']}"
            packages.append([spec, version])
        if not packages:
            raise ValueError(f"No packages installed for {self.target}")
        return packages

    def copy_triplets(self, destination: Path) -> None:
        for name in (self.target, self.host):
            shutil.copy2(self.triplets / f"{name}.cmake", destination)

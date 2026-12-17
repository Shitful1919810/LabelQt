"""Validate the release ref and stage only the intended assets from this run."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import zipfile

from release_packaging import QT_NOTICES

ROOT = Path(__file__).resolve().parents[1]


def validate(config, tag=""):
    version = config["version"]
    code = config["androidVersionCode"]
    number = r"(?:0|[1-9][0-9]*)"
    if not re.fullmatch(rf"{number}\.{number}\.{number}(?:-(?:alpha|beta|rc)\.{number})?", version):
        raise ValueError(f"Invalid version {version}")
    if type(code) is not int or not 1 <= code <= 2100000000:
        raise ValueError("Invalid Android versionCode")
    if tag and tag != "v" + version:
        raise ValueError(f"{tag} does not match version.json")
    return version


def asset_names(version, signed):
    base, _, suffix = version.partition("-")
    prefix = f"LabelQt-v{version}"
    revision = f"0.{suffix}.1" if suffix else "1"
    deb = version.replace("-", "~")
    return [
        f"{prefix}-windows-x64-static.exe", f"{prefix}-windows-x64-static.zip",
        f"{prefix}-windows-static-compliance.zip", f"labelqt-{base}-{revision}.fc45.x86_64.rpm",
        f"labelqt_{deb}-1_amd64.deb", f"{prefix}-android-arm64{'' if signed else '-unsigned'}.apk",
        f"{prefix}-android-compliance.zip", f"{prefix}-desktop-zh_CN.pdf", f"{prefix}-mobile-zh_CN.pdf",
    ]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def stage(source, dest, version, commit, signed):
    names = asset_names(version, signed)
    assets = {}
    for name in names:
        found = list(source.rglob(name))
        if len(found) != 1 or not found[0].is_file() or not found[0].stat().st_size:
            raise ValueError(f"Expected one non-empty asset: {name}")
        assets[name] = found[0]

    prefix = f"LabelQt-v{version}"
    exe_hash = digest(assets[names[0]])
    for name, file in assets.items():
        if file.suffix not in (".zip", ".apk"):
            continue
        with zipfile.ZipFile(file) as data:
            if data.testzip():
                raise ValueError(f"Corrupt archive: {name}")
            folder = "assets/" if file.suffix == ".apk" else ""
            if "compliance" in name:
                folder = file.stem + "/"
            for notice in QT_NOTICES:
                if not data.read(folder + "licenses/Qt/" + notice):
                    raise ValueError(f"Missing Qt notice in {name}")
            if "windows" in name:
                build = json.loads(data.read(folder + "build.json"))
                if (build["version"], build["commit"], build["sha256"]) != (version, commit, exe_hash):
                    raise ValueError("Windows build metadata mismatch")
                if not folder and hashlib.sha256(data.read("labelqt.exe")).hexdigest() != exe_hash:
                    raise ValueError("Portable executable mismatch")
            elif name == f"{prefix}-android-compliance.zip":
                if f"git checkout {commit}\n" not in data.read(folder + "SOURCE.txt").decode():
                    raise ValueError("Android source commit mismatch")

    dest.mkdir(parents=True, exist_ok=False)
    for name, path in assets.items():
        shutil.copyfile(path, dest / name)
    (dest / "SHA256SUMS").write_text("".join(f"{digest(dest / n)}  {n}\n" for n in sorted(names)))


def notes(tag, commit, repo):
    text = (ROOT / "releases" / f"{tag}.md").read_text(encoding="utf-8").strip()
    if not text:
        raise ValueError("Empty release notes")
    base = f"https://github.com/{repo}"
    url = f"{base}/releases/download/{tag}/LabelQt-{tag}"
    return f"""{text}

## 下载与许可

- Windows x64 可下载独立 EXE 或便携 ZIP。Fedora 45 使用 RPM，Ubuntu 26.04 使用 amd64 DEB。
- Android 9 及以上 ARM64 设备可试用技术预览版 APK，升级前请备份工程。两端中文手册见 PDF 附件。
- 附件可用 SHA256SUMS 校验。[本版源码]({base}/tree/{commit})
- 使用 Qt 6（LGPLv3）。许可位于 Windows ZIP 的 `licenses/Qt`、Linux 的
  `/usr/share/doc/labelqt/licenses/Qt` 和 APK 的 `assets/licenses/Qt`。
- 对应源码与重建说明见 [Windows 配套材料]({url}-windows-static-compliance.zip)
  和 [Android 配套材料]({url}-android-compliance.zip)。
"""


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--tag", default="")
    parser.add_argument("--commit")
    parser.add_argument("--repository")
    parser.add_argument("--artifacts", type=Path)
    args = parser.parse_args()
    version = validate(json.loads((ROOT / "version.json").read_text()), args.tag)
    if args.tag:
        Path("RELEASE_NOTES.md").write_text(notes(args.tag, args.commit, args.repository), encoding="utf-8")
    if args.artifacts:
        stage(args.artifacts, Path("bundle"), version, args.commit, bool(args.tag))
    print(version)

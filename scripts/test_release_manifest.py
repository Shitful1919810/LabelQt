import hashlib
import json
from pathlib import Path
import tempfile
import unittest
import zipfile

from release_manifest import QT_NOTICES, asset_names, stage, validate


class ManifestTests(unittest.TestCase):
    def test_ref_and_versions(self):
        config = {"version": "1.3.0-beta.2", "androidVersionCode": 10201}
        self.assertEqual(validate(config, "v1.3.0-beta.2"), config["version"])
        with self.assertRaises(ValueError):
            validate(config, "v1.3.0")
        for version in ["1.0", "v1.0.0", "../1.0.0", "1.0.0-alpha", "1.0.0-alpha.01"]:
            with self.assertRaises(ValueError):
                validate(dict(config, version=version))
        with self.assertRaises(ValueError):
            validate(dict(config, androidVersionCode=0))
        assets = asset_names(config["version"], True)
        self.assertIn("labelqt_1.3.0~beta.2-1_amd64.deb", assets)
        self.assertIn("labelqt-1.3.0-0.beta.2.1.fc45.x86_64.rpm", assets)

    def test_complete_rehearsal_and_failure_gates(self):
        version = "1.2.0"
        names = asset_names(version, False)
        exe = b"standalone"
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "input"
            source.mkdir()
            for name in names:
                file = source / name
                if file.suffix not in (".apk", ".zip"):
                    file.write_bytes(exe)
                    continue
                prefix = "assets/" if file.suffix == ".apk" else ""
                if "compliance" in name:
                    prefix = file.stem + "/"
                with zipfile.ZipFile(file, "w") as archive:
                    for notice in QT_NOTICES:
                        archive.writestr(prefix + "licenses/Qt/" + notice, "licence")
                    if "windows" in name:
                        archive.writestr(prefix + "build.json", json.dumps({
                            "version": version, "commit": "abc", "sha256": hashlib.sha256(exe).hexdigest(),
                        }))
                        archive.writestr("labelqt.exe", exe)
                    elif "compliance" in name:
                        archive.writestr(prefix + "SOURCE.txt", "git checkout abc\n")
            stage(source, root / "bundle", version, "abc", False)
            self.assertEqual(len((root / "bundle/SHA256SUMS").read_text().splitlines()), 9)
            with self.assertRaisesRegex(ValueError, "apk"):
                stage(source, root / "public", version, "abc", True)
            # Model the signed job output separately; the signing job checks the real certificate.
            signed_apk = next(n for n in asset_names(version, True) if n.endswith(".apk"))
            (source / signed_apk).write_bytes(next(source.glob("*-unsigned.apk")).read_bytes())
            stage(source, root / "draft", version, "abc", True)
            self.assertEqual(list((root / "draft").glob("*.apk")), [root / "draft" / signed_apk])
            with self.assertRaisesRegex(ValueError, "metadata"):
                stage(source, root / "bad", version, "other", False)
            (source / "labelqt_1.2.0-1_amd64.deb").unlink()
            with self.assertRaisesRegex(ValueError, "deb"):
                stage(source, root / "incomplete", version, "abc", False)


if __name__ == "__main__":
    unittest.main()

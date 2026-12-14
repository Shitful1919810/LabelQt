import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import call, patch

import devtool


class AndroidBuildTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.repo = Path(directory.name).resolve()
        self.tools = self.repo / "build/android-tools"
        for path in ("qt/6.10.2/android_arm64_v8a", "qt/6.10.2/gcc_64", "jdk-17.0.21+9", "sdk/ndk/27.2.12479018"):
            (self.tools / path).mkdir(parents=True)

    @patch.dict(os.environ, {"PATH": "original"}, clear=True)
    def test_local_defaults_are_scoped_to_build(self):
        env = devtool.android_environment(self.repo)
        self.assertEqual(env["GRADLE_USER_HOME"], str(self.tools / "gradle"))
        self.assertEqual(env["PATH"], str(self.tools / "jdk-17.0.21+9/bin") + os.pathsep + "original")
        self.assertEqual(dict(os.environ), {"PATH": "original"})

    @patch.dict(os.environ, clear=True)
    def test_external_sdk_supplies_default_ndk(self):
        sdk = self.repo / "external sdk"
        (sdk / "ndk/27.2.12479018").mkdir(parents=True)
        os.environ["ANDROID_SDK_ROOT"] = str(sdk)
        env = devtool.android_environment(self.repo)
        self.assertEqual(env["ANDROID_NDK_ROOT"], str(sdk / "ndk/27.2.12479018"))
        os.environ["ANDROID_NDK_ROOT"] = str(self.repo / "missing")
        with self.assertRaisesRegex(SystemExit, "ANDROID_NDK_ROOT"):
            devtool.android_environment(self.repo)

    @patch.dict(os.environ, clear=True)
    def test_presets_and_failure_with_old_apk(self):
        parser = devtool.build_parser()
        env = devtool.android_environment(self.repo)
        for preset in ("arm64-debug", "arm64-relwithdebinfo", "arm64-release"):
            args = parser.parse_args(["build-android", "--preset", preset])
            apk = self.repo / "build/android" / preset / "src/mobile/android-build/LabelQtMobile.apk"
            with self.subTest(preset=preset), patch("devtool.repo_root", return_value=self.repo), patch("devtool.run") as run:
                with self.assertRaisesRegex(SystemExit, "Expected APK"):
                    args.func(args)
                self.assertEqual(run.call_args_list, [
                    call(["cmake", "--preset", f"android-{preset}"], self.repo, env=env),
                    call(["cmake", "--build", "--preset", f"android-{preset}"], self.repo, env=env),
                ])
                apk.parent.mkdir(parents=True)
                apk.touch()
                run.reset_mock()
                run.side_effect = subprocess.CalledProcessError(2, "cmake")
                self.assertEqual(args.func(args), 2)
                run.assert_called_once()


if __name__ == "__main__":
    unittest.main()

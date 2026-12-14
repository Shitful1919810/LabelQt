#!/usr/bin/env python3
"""Offline tests for the Android frame benchmark; no device or SDK required."""

import unittest
from unittest.mock import Mock, call, patch

import android_benchmark as benchmark


SAMPLE = """layerName = SurfaceView[org.labelqt.mobile/org.labelqt.mobile.LabelQtActivity]@0(BLAST)#42
averageFPS = 120.000
present2present histogram is as below:
0ms=0 8ms=90 9ms=10
acquire2present histogram is as below:
10ms=88
"""


class AndroidBenchmarkTests(unittest.TestCase):
    def setUp(self):
        printer = patch("android_benchmark.print")
        printer.start()
        self.addCleanup(printer.stop)

    def test_only_app_surfaces_and_present_intervals_are_counted(self):
        dump = (SAMPLE.replace("org.labelqt.mobile", "org.labelqt.mobile.demo")
                + SAMPLE.replace("SurfaceView", "ActivityRecord")
                + SAMPLE.replace("org.labelqt.mobile", "other.org.labelqt.mobile")
                + SAMPLE)
        stats = benchmark.frame_stats(dump)
        self.assertEqual(stats["histogram_ms"], {8: 90, 9: 10})
        self.assertEqual(stats["intervals"], 100)
        self.assertEqual(stats["estimated_fps"], 123.5)
        self.assertEqual(stats["p50_ms"], 8)
        self.assertEqual(stats["p95_ms"], 9)

    def test_variable_refresh_records_weighted_by_interval_count(self):
        dump = SAMPLE + """layerName = SurfaceView - org.labelqt.mobile/.LabelQtActivity
presentToPresent histogram:
8ms=1 16ms=3
17ms=4 54ms=2
"""
        stats = benchmark.frame_stats(dump)
        self.assertEqual(stats["intervals"], 110)
        self.assertEqual(stats["histogram_ms"][8], 91)
        self.assertEqual(stats["p95_ms"], 17)
        self.assertEqual(stats["p99_ms"], 54)

    def test_unsupported_or_empty_dumps_do_not_report_zero_fps(self):
        for dump in ("Permission Denial", SAMPLE.replace("present2present", "post2present"),
                     SAMPLE.replace("8ms=90 9ms=10", "0ms=0")):
            with self.subTest(dump=dump), self.assertRaises(ValueError):
                benchmark.frame_stats(dump)

    @patch("android_benchmark.time.sleep")
    def test_collects_only_policy_and_statistics(self, sleep):
        adb = Mock(side_effect=["42", "", SAMPLE * 6, "", "42", "Phone", "36",
                                "policy=system requestedHz=0.0 reportedHz=60.0\n"
                                "policy=auto requestedHz=120.0 reportedHz=119.88"])
        stats = benchmark.capture(adb, 5)
        self.assertEqual(stats["last_refresh_hint"],
                         {"policy": "auto", "requested_hz": 120.0, "reported_hz": 119.88})
        self.assertNotIn("layerName", str(stats))
        self.assertIn(call(*benchmark.TIMESTATS, "-disable"), adb.call_args_list)

    @patch("android_benchmark.time.sleep")
    def test_partial_or_restarted_captures_are_rejected(self, sleep):
        with self.assertRaisesRegex(ValueError, "continuous movement"):
            benchmark.capture(Mock(side_effect=["42", "", SAMPLE, "", "42"]), 5)
        with self.assertRaisesRegex(RuntimeError, "restarted"):
            benchmark.capture(Mock(side_effect=["42", "", SAMPLE * 6, "", "43"]), 5)

    @patch("android_benchmark.time.sleep", side_effect=[None, KeyboardInterrupt])
    def test_interrupt_still_disables_timestats(self, sleep):
        adb = Mock(side_effect=["42", "", ""])
        with self.assertRaises(KeyboardInterrupt):
            benchmark.capture(adb, 5)
        self.assertEqual(adb.call_args, call(*benchmark.TIMESTATS, "-disable"))


if __name__ == "__main__":
    unittest.main()

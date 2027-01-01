from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

HIL_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HIL_DIR / "python"))

import hil
import report


class TestCoverage(unittest.TestCase):
    def test_hil_tracefile_is_captured(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            build = root / "build"
            output = root / "reports"
            calls = []

            def fake_run(cmd):
                calls.append(cmd)
                if cmd[1] in ("--capture", "--extract"):
                    Path(cmd[cmd.index("--output-file") + 1]).write_text("hil")
                if cmd[1] == "--summary":
                    return subprocess.CompletedProcess(
                        cmd, 0, "lines......: 50.0% (1 of 2 lines)\n", ""
                    )
                return subprocess.CompletedProcess(cmd, 0, "", "")

            with patch.object(report, "_run", side_effect=fake_run):
                result = report.collect_coverage(build, output)
            self.assertEqual(result["hil"]["line_percent"], 50.0)
            self.assertNotIn("combined", result)
            capture = next(call for call in calls if "--capture" in call)
            self.assertIn(str(build), capture)
            self.assertIn(str(output / "hil.all.info"), capture)
            extract = next(call for call in calls if "--extract" in call)
            self.assertIn(report.RADROLIB_SOURCE_PATTERN, extract)
            self.assertFalse((output / "hil.all.info").exists())
            generate = next(call for call in calls if call[0] == "genhtml")
            self.assertIn(str(output / "hil.info"), generate)

    def test_stale_coverage_data_is_removed(self):
        with tempfile.TemporaryDirectory() as directory:
            build = Path(directory) / "build"
            stale = build / "RadioLib" / "stale.gcda"
            stale.parent.mkdir(parents=True)
            stale.write_bytes(b"stale")
            keep = build / "RadioLib" / "keep.txt"
            keep.write_text("keep")
            hil._remove_coverage_data(build)
            self.assertFalse(stale.exists())
            self.assertTrue(keep.exists())


if __name__ == "__main__":
    unittest.main()

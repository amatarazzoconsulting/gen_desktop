"""Hardware-free regression tests for the CI evidence collector."""
import contextlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import platform_matrix


class PlatformMatrixTests(unittest.TestCase):
    def collect(self, build_code=0, smoke_code=0, output="available=True"):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            plugin = root / "plugins" / "example"
            plugin.mkdir(parents=True)
            (plugin / "example.cxmanifest").write_text("{}")
            prefix = root / "result"
            results = [subprocess.CompletedProcess([], build_code, "build output\n"),
                       subprocess.CompletedProcess([], smoke_code, output)]
            with patch.object(platform_matrix, "__file__", str(root / "tests" / "platform_matrix.py")), \
                 patch.object(sys, "argv", ["platform_matrix.py", str(root / "build"),
                                          "--output", str(prefix)]), \
                 patch.object(platform_matrix.subprocess, "run", side_effect=results) as run, \
                 contextlib.redirect_stdout(io.StringIO()):
                code = platform_matrix.main()
            return code, json.loads(prefix.with_suffix(".json").read_text()), run.call_count

    def test_pass(self):
        code, rows, calls = self.collect()
        self.assertEqual((code, rows[0]["build"], rows[0]["smoke"], calls),
                         (0, "yes", "pass", 2))

    def test_unsupported_is_successful_abi(self):
        code, rows, _ = self.collect(output="available=False")
        self.assertEqual((code, rows[0]["smoke"]), (0, "unsupported (ABI pass)"))

    def test_failed_build_does_not_try_stale_library(self):
        code, rows, calls = self.collect(build_code=1)
        self.assertEqual((code, rows[0]["build"], rows[0]["smoke"], calls),
                         (1, "FAIL", "not run", 1))

    def test_bad_or_missing_library_fails(self):
        code, rows, _ = self.collect(smoke_code=2, output="no shared libraries")
        self.assertEqual((code, rows[0]["smoke"]), (1, "fail"))


if __name__ == "__main__":
    unittest.main()

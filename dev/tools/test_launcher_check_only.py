"""Execute only the read-only launcher function with synthetic prerequisites."""
from pathlib import Path
import shutil
import subprocess
import unittest


TOOLS = Path(__file__).resolve().parent
POWERSHELL = shutil.which("pwsh") or shutil.which("powershell")


class LauncherCheckOnlyTests(unittest.TestCase):
    @unittest.skipUnless(POWERSHELL, "PowerShell is required for launcher checks")
    def test_check_only_with_synthetic_paths(self):
        completed = subprocess.run(
            [POWERSHELL, "-NoProfile", "-NonInteractive", "-File",
             str(TOOLS / "test_launcher_check_only.ps1"),
             "-ScriptPath", str(TOOLS / "dayz-test.ps1")],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            encoding="utf-8", errors="replace", timeout=20,
        )
        self.assertEqual(completed.returncode, 0, completed.stdout)
        self.assertIn("CHECK_ONLY_OK", completed.stdout)

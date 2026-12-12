"""Run the retail engine pair checks from Windows unittest discovery."""
import re
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

SCRIPT_NAME = "test_retail_engine_pair.ps1"
RECEIPT_RE = re.compile(
    r"^Retail engine pair tests: (\d+) comparisons and (\d+) CLI controls "
    r"and (\d+) resource-adapter controls passed\.$"
)


@unittest.skipUnless(sys.platform == "win32", "Retail engine pair checks require Windows")
class RetailEnginePairTest(unittest.TestCase):
    def test_retail_engine_pair_script(self):
        pwsh = shutil.which("pwsh")
        if pwsh is None:
            self.skipTest("pwsh not found on PATH; skipping retail engine pair tests")

        script = Path(__file__).resolve().parent / SCRIPT_NAME
        self.assertTrue(script.is_file(), f"missing sibling script: {script}")

        try:
            proc = subprocess.run(
                [pwsh, "-NoLogo", "-NoProfile", "-NonInteractive", "-File", str(script)],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                timeout=30,
                check=False,
            )
        except subprocess.TimeoutExpired:
            self.fail(f"timed out after 30s running {script.name}")
        except OSError as exc:
            self.fail(f"could not launch pwsh for {script.name}: {exc}")

        output = (proc.stdout or b"").decode("utf-8", errors="replace")
        lines = [line.strip() for line in output.splitlines() if line.strip()]

        self.assertEqual(
            proc.returncode,
            0,
            f"{script.name} exited with {proc.returncode}; output:\n{output}",
        )

        matches = [m for m in (RECEIPT_RE.match(line) for line in lines) if m]
        self.assertEqual(
            len(matches),
            1,
            f"expected exactly one receipt line, found {len(matches)}; output:\n{output}",
        )

        comparisons, cli_controls, resource_adapter_controls = matches[0].groups()
        self.assertGreater(int(comparisons), 0, f"comparisons not positive; output:\n{output}")
        self.assertGreater(int(cli_controls), 0, f"CLI controls not positive; output:\n{output}")
        self.assertGreater(
            int(resource_adapter_controls), 0,
            f"resource-adapter controls not positive; output:\n{output}",
        )

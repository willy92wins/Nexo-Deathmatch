"""Offline regression checks for the spawn-point report helper."""
from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
import runpy
import sys
import tempfile
import unittest
from unittest.mock import patch


SCRIPT = Path(__file__).with_name("cp_spawns.py")
VANILLA_MAP = (
    r"C:\Program Files (x86)\Steam\steamapps\common\DayZServer"
    r"\mpmissions\dayzOffline.chernarusplus\mapgrouppos.xml"
)


class SpawnToolTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmpdir = Path(tmp.name)
        self.roads = self.tmpdir / "roads.json"
        self.dest = self.tmpdir / "report.json"
        self.dest.write_bytes(b"previous output")

    def run_tool(self, objects):
        self.roads.write_text(json.dumps({"objects": objects}), encoding="utf-8")
        real_open = open
        allowed = {str(self.roads), str(self.dest)}

        def sandbox_open(path, *args, **kwargs):
            if path == VANILLA_MAP:
                return io.StringIO("")
            p = os.path.abspath(str(path))
            if p not in allowed:
                raise AssertionError(f"Unexpected data file: {path}")
            return real_open(path, *args, **kwargs)

        stdout = io.StringIO()
        with (
            patch("builtins.open", sandbox_open),
            patch.object(sys, "argv", [str(SCRIPT), str(self.roads), str(self.dest)]),
            redirect_stdout(stdout),
        ):
            try:
                runpy.run_path(str(SCRIPT), run_name="__main__")
            except SystemExit as exc:
                return exc.code, stdout.getvalue()
        return 0, stdout.getvalue()

    def fixture_objects(self):
        points = [(35, 0), (0, 40), (-45, 0), (0, -50), (64, 0), (0, 65)]
        return [
            {"pos": [12170 + dx, 0, 3458 + dz], "is_bridge": False, "p3d": "road"}
            for dx, dz in points
        ]

    def test_empty_zones_dont_discard_other_zones(self):
        status, report = self.run_tool(self.fixture_objects())
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual([zone["Name"] for zone in data], ["Kamyshovo"])
        for name in ("Vybor", "Pavlovo_Militar", "Grishino"):
            self.assertIn(f"== {name}: no candidates", report.splitlines())
        self.assertEqual(len(data[0]["SpawnGroups"]), 3)
        self.assertEqual(sum(len(group["Points"]) for group in data[0]["SpawnGroups"]), 6)

    def test_sparse_zone_emits_only_nonempty_groups(self):
        roads = [
            {"pos": [12205, 0, 3458], "is_bridge": False, "p3d": "road"}
        ]
        status, report = self.run_tool(roads)
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual([zone["Name"] for zone in data], ["Kamyshovo"])
        groups = data[0]["SpawnGroups"]
        self.assertEqual(len(groups), 1)
        self.assertEqual(groups[0]["Name"], "Kamyshovo_1")
        self.assertEqual(groups[0]["Points"], ["12205.0,0.0,3458.0"])
        self.assertIn(
            "group 1 (1):", report
        )

    def test_no_candidates_preserves_previous_destination(self):
        status, report = self.run_tool([])
        self.assertIn("no spawn candidates in any zone", str(status))
        self.assertEqual(report.count(": no candidates"), 4)
        self.assertEqual(self.dest.read_bytes(), b"previous output")

    def test_partial_write_preserves_previous_destination(self):
        old = b"previous output"
        self.assertEqual(self.dest.read_bytes(), old)
        prefix = '[{"Name": "Kamy'

        def fake_dump(obj, fp, **kwargs):
            fp.write(prefix)
            fp.flush()
            raise OSError("simulated disk failure")

        with patch("json.dump", fake_dump):
            with self.assertRaisesRegex(OSError, "simulated disk failure"):
                self.run_tool(self.fixture_objects())
        self.assertEqual(self.dest.read_bytes(), old)
        self.assertEqual(sorted(p.name for p in self.tmpdir.iterdir()), ["report.json", "roads.json"])

    def test_replace_failure_preserves_previous_destination(self):
        old = b"previous output"
        with patch("os.replace", side_effect=OSError("replace failed")) as replace_mock:
            with self.assertRaisesRegex(OSError, "replace failed"):
                self.run_tool(self.fixture_objects())
        replace_mock.assert_called_once()
        self.assertEqual(self.dest.read_bytes(), old)
        self.assertEqual(sorted(p.name for p in self.tmpdir.iterdir()), ["report.json", "roads.json"])

    def test_success_writes_exact_output(self):
        roads = [{"pos": [12205, 0, 3458], "is_bridge": False, "p3d": "road"}]
        status, _ = self.run_tool(roads)
        self.assertEqual(status, 0)
        expected = [{
            "Name": "Kamyshovo",
            "World": "ChernarusPlus",
            "SpawnRadius": 3,
            "SpawnGroups": [{"Name": "Kamyshovo_1", "Points": ["12205.0,0.0,3458.0"]}],
        }]
        expected_bytes = json.dumps(expected, indent=2).replace("\n", os.linesep).encode("utf-8")
        self.assertEqual(self.dest.read_bytes(), expected_bytes)
        self.assertEqual(sorted(p.name for p in self.tmpdir.iterdir()), ["report.json", "roads.json"])

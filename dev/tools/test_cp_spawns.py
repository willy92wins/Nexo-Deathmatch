"""Offline regression checks for the spawn-point report helper."""
from contextlib import redirect_stdout
import io
import json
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
        self.roads = Path(tmp.name) / "roads.json"
        self.dest = Path(tmp.name) / "report.json"
        self.dest.write_bytes(b"previous output")

    def run_tool(self, objects):
        self.roads.write_text(json.dumps({"objects": objects}), encoding="utf-8")
        real_open = open

        def sandbox_open(path, *args, **kwargs):
            if path == VANILLA_MAP:
                return io.StringIO("")
            if str(path) not in {str(self.roads), str(self.dest)}:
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

    def test_empty_zones_dont_discard_other_zones(self):
        points = [(35, 0), (0, 40), (-45, 0), (0, -50), (64, 0), (0, 65)]
        roads = [
            {"pos": [12170 + dx, 0, 3458 + dz], "is_bridge": False, "p3d": "road"}
            for dx, dz in points
        ]
        status, report = self.run_tool(roads)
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

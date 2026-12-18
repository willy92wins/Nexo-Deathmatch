"""Offline regression checks for the spawn-point report helper."""
import ast
from bisect import bisect_left
from contextlib import redirect_stdout
import io
import json
import math
import os
from pathlib import Path
import random
import runpy
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from unittest.mock import patch


SCRIPT = Path(__file__).with_name("cp_spawns.py")
VANILLA_MAP = (
    r"C:\Program Files (x86)\Steam\steamapps\common\DayZServer"
    r"\mpmissions\dayzOffline.chernarusplus\mapgrouppos.xml"
)


def xml_map(groups):
    """Build a well-formed <map> document from group attribute strings."""
    body = "".join("\n  <group %s />" % attrs for attrs in groups)
    return "<map>%s\n</map>\n" % body


# A valid record far from every zone (> R_MAX+40 from all zone centres).
# Kept in the fixture so normal runs exercise the parser with real data.
FAR_GROUP = 'name="Land_Far_Inland" pos="8000.000 12.500 8000.000"'


def normal_map_xml():
    return xml_map([FAR_GROUP])


class PairSpacingTests(unittest.TestCase):
    def test_rounding_still_matters_near_the_spacing_limit(self):
        tree = ast.parse(SCRIPT.read_text(encoding="utf-8"))
        # Exercise the actual pick predicate without starting the exporter.
        node = next(n for n in ast.walk(tree) if isinstance(n, ast.Call)
                    and isinstance(n.func, ast.Name) and n.func.id == "all"
                    and len(n.args) == 1 and isinstance(n.args[0], ast.GeneratorExp)
                    and isinstance(n.args[0].generators[0].iter, ast.Name)
                    and n.args[0].generators[0].iter.id == "pick")
        predicate = compile(ast.Expression(body=node), str(SCRIPT), "eval")

        def point(x, z):
            fx, fz = (float("%.1f" % a) for a in (x, z))
            return x, 0, z, 0, None, fx, fz

        a = point(12169.951, 3507.951)
        for coords, selected, calls in (
            ((12179.949, 3508.249), False, 2),  # Raw passes; rounded fails.
            ((12180.000, 3507.951), True, 2),   # Rounded equals the limit.
            ((12179.949, 3507.951), False, 1),  # Raw below the limit.
            ((12182.000, 3507.951), True, 1),   # Short-circuit only when safe.
        ):
            with self.subTest(coords=coords):
                with patch.object(math, "hypot", wraps=math.hypot) as measure:
                    chosen = eval(predicate, {"math": math, "SPREAD": 10.0,
                                              "c": point(*coords), "pick": [a]})
                self.assertIs(chosen, selected)
                self.assertEqual(measure.call_count, calls)


class RoadStripTests(unittest.TestCase):
    def test_inclusive_shared_tangent_preserves_order_and_duplicates(self):
        tree = ast.parse(SCRIPT.read_text(encoding="utf-8"))
        node = next(n for n in tree.body if isinstance(n, ast.FunctionDef)
                    and n.name == "load_roads")
        zones = [("A", 0.0, 0.0, ""), ("B", 220.0, 0.0, ""),
                 ("C", 600.0, 300.0, "")]
        scope = {"json": json, "math": math, "R_MIN": 20.0, "R_MAX": 110.0,
                 "ZONES": zones, "die": sys.exit}
        exec(compile(ast.Module(body=[node], type_ignores=[]), str(SCRIPT), "exec"), scope)
        rows = [(110.0, 0.0, "touch"), (math.nextafter(110.0, 0.0), 0.0, "left"),
                (110.0, 0.0, "touch"), (math.nextafter(110.0, math.inf), 0.0, "right"),
                (-110.0, 0.0, "left tangent"), (5000.0, 0.0, "outside"),
                (0.0, math.nextafter(20.0, 0.0), "below inner"),
                (0.0, -20.0, "inner"), (0.0, 110.0, "outer"),
                (0.0, math.nextafter(110.0, math.inf), "above outer"),
                (600.0, 330.0, "different centre"), (600.0, 30.0, "wrong centre")]
        with tempfile.TemporaryDirectory() as work:
            source = Path(work) / "roads.json"
            source.write_text(json.dumps({"objects": [
                {"p3d": name, "pos": [x, 0, z], "is_bridge": False}
                for x, z, name in rows]}), encoding="utf-8")
            got = scope["load_roads"](source)
        self.assertEqual([[r[3] for r in strip] for strip in got],
                         [["touch", "left", "touch", "left tangent", "inner", "outer"],
                          ["touch", "touch", "right"], ["different centre"]])


class BuildingClearanceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tree = ast.parse(SCRIPT.read_text(encoding="utf-8"))
        node = next(n for n in tree.body if isinstance(n, ast.FunctionDef)
                    and n.name == "nearest_building")
        scope = {"bisect_left": bisect_left, "math": math}
        exec(compile(ast.Module(body=[node], type_ignores=[]), str(SCRIPT), "exec"), scope)
        cls.nearest = staticmethod(scope["nearest_building"])

    def compare(self, rows, x, z):
        expected = min((math.hypot(b[1] - x, b[2] - z) for b in rows), default=99)
        ordered = sorted(rows, key=lambda b: b[1])
        xs = [b[1] for b in ordered]
        self.assertEqual(self.nearest(rows, None, x, z), expected)
        if rows:
            self.assertEqual(self.nearest(ordered, xs, x, z), expected)

    def test_distance_boundaries_and_extreme_numbers(self):
        for rows, x, z in [
            ([], 0.0, 0.0),
            ([("far", 101.5, 0)], 0, 0),
            ([("a", -3, 4), ("b", 3, 4), ("dup", 3, 4)], 0, 0),
            ([("a", 9.0, 0)], 0, 0),
            ([("a", math.nextafter(9.0, 0.0), 0)], 0, 0),
            ([("a", math.nextafter(9.0, math.inf), 0)], 0, 0),
            ([("a", -1e308, 0)], 1e308, 0),
            ([("a", -1e308, 0), ("b", 0.0, 0)], 1e308, 0),
            ([("a", float(2**54), 0), ("b", float(2**54 + 4), 1)],
             2**54 + 1, 0),
        ]:
            with self.subTest(rows=rows, x=x):
                self.compare(rows, x, z)

    def test_matches_reference_with_random_x_ties_and_mixed_queries(self):
        rng = random.Random(69034)
        for size in (1, 5, 16, 64, 420):
            rows = [(str(i), float(rng.randrange(-40, 40)), rng.uniform(-90, 90))
                    for i in range(size)]
            for _ in range(70):
                self.compare(rows, rng.uniform(-120, 120), rng.uniform(-120, 120))
                self.compare(rows, rng.randrange(-40, 40), rng.randrange(-90, 90))


class SpawnToolTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmpdir = Path(tmp.name)
        self.roads = self.tmpdir / "roads.json"
        self.dest = self.tmpdir / "report.json"
        self.dest.write_bytes(b"previous output")

    def run_tool(self, objects, map_xml=None, full_maps=False):
        self.roads.write_text(json.dumps({"objects": objects}), encoding="utf-8")
        data_xml = normal_map_xml() if map_xml is None else map_xml
        argv = [str(SCRIPT), str(self.roads), str(self.dest)]
        if full_maps:
            argv.append("--full-maps")
        real_open = open
        allowed = {str(self.roads), str(self.dest)}

        def sandbox_open(path, *args, **kwargs):
            if path == VANILLA_MAP:
                return io.StringIO(data_xml)
            p = os.path.abspath(str(path))
            if p not in allowed:
                raise AssertionError(f"Unexpected data file: {path}")
            return real_open(path, *args, **kwargs)

        stdout = io.StringIO()
        with (
            patch("builtins.open", sandbox_open),
            patch.object(sys, "argv", argv),
            redirect_stdout(stdout),
        ):
            try:
                runpy.run_path(str(SCRIPT), run_name="__main__")
            except SystemExit as exc:
                return exc.code, stdout.getvalue()
        return 0, stdout.getvalue()

    def test_building_snapshot_keeps_zone_bounds_and_document_order(self):
        tree = ast.parse(SCRIPT.read_text(encoding="utf-8"))
        node = next(n for n in tree.body if isinstance(n, ast.FunctionDef)
                    and n.name == "load_buildings")
        zones = [("first", 0.0, 0.0, ""), ("second", 100.0, 0.0, "")]
        scope = {"ZONES": zones, "R_MAX": 110.0, "math": math,
                 "ET": ET}
        exec(compile(ast.Module(body=[node], type_ignores=[]), str(SCRIPT), "exec"), scope)
        rows = [
            ("inside", math.nextafter(150.0, 0.0), 0.0),
            ("edge", 150.0, 0.0),
            ("outside", math.nextafter(150.0, math.inf), 0.0),
            ("same-x", 149.0, 1.0),
            ("hypot-rejects", 120.0, 120.0),
            ("reverse", 17.0, 0.0),
            ("same-x-again", 149.0, -1.0),
            ("far", 9000.0, -9000.0),
        ]
        map_path = self.tmpdir / "map.xml"
        map_path.write_text(xml_map(
            [f'name="{name}" pos="{x} 12.5 {z}"' for name, x, z in rows]
        ), encoding="utf-8")
        expect = [[row for row in rows
                   if math.hypot(row[1] - cx, row[2] - cz) < 150.0]
                  for _, cx, cz, _ in zones]
        self.assertEqual(scope["load_buildings"](map_path), expect)

    def test_map_counts_only_direct_groups_and_namespaces(self):
        map_xml = (
            '<map><wrapper><group/></wrapper>'
            '<group xmlns="urn:other" />'
            '<group name="Land_Far_Inland" pos="8000 12 8000"><group/></group></map>'
        )
        self.assertEqual(self.run_tool(self.fixture_objects(), map_xml)[0], 0)
        self.assertNotEqual(self.dest.read_bytes(), b"previous output")
        self.dest.write_bytes(b"previous output")
        status, _ = self.run_tool(self.fixture_objects(), "<map><wrapper><group/></wrapper></map>")
        self.assertEqual(status, "mapgrouppos.xml has no <group> elements under <map>")
        self.assertEqual(self.dest.read_bytes(), b"previous output")

    def test_map_parse_error_wins_over_early_semantic_errors(self):
        for map_xml in ("<map><group/><unfinished", "<wrong><unfinished"):
            with self.subTest(map_xml=map_xml):
                status, printed = self.run_tool(self.fixture_objects(), map_xml)
                self.assertTrue(str(status).startswith("mapgrouppos.xml is malformed/truncated: "))
                self.assertEqual(printed, "")
                self.assertEqual(self.dest.read_bytes(), b"previous output")

    def test_map_wrong_root_wins_over_group_validation(self):
        status, printed = self.run_tool(self.fixture_objects(), "<wrong><group/></wrong>")
        self.assertEqual(status, "mapgrouppos.xml root element is <wrong>, expected <map>")
        self.assertEqual(printed, "")
        self.assertEqual(self.dest.read_bytes(), b"previous output")

    def test_spawn_report_keeps_rounded_coordinates_clearance_and_model(self):
        map_xml = xml_map(['name="nearby" pos="12240 0 3458"'])
        objects = [{"pos": [12220.125, 4.25, 3458.25], "is_bridge": False,
                    "p3d": r"dz\roads\asphalt.p3d"}]
        status, report = self.run_tool(objects, map_xml)
        self.assertEqual(status, 0)
        self.assertIn("Y 4.2-4.2", report)
        self.assertIn(
            "  group 1 (1): ['12220.1,4.2,3458.2'] clear [19.9] p3d ['asphalt.p3d']",
            report.splitlines(),
        )
        self.assertEqual(json.loads(self.dest.read_text(encoding="utf-8"))[0]["SpawnGroups"], [
            {"Name": "Kamyshovo_1", "Points": ["12220.1,4.2,3458.2"]},
        ])

    def test_seed_and_bucket_ties_keep_first_order(self):
        points = {
            "A": [12205, 0, 3458],
            "B": [12135, 0, 3458],
            "C": [12170, 0, 3493],
            "D": [12170, 0, 3423],
        }
        formatted = {
            "A": "12205.0,0.0,3458.0",
            "B": "12135.0,0.0,3458.0",
            "C": "12170.0,0.0,3493.0",
            "D": "12170.0,0.0,3423.0",
        }
        for first, last in (("C", "D"), ("D", "C")):
            with self.subTest(first=first):
                objects = [
                    {"pos": points[k], "is_bridge": False, "p3d": "road"}
                    for k in ("A", "A", "B", first, last)
                ]
                status, _ = self.run_tool(objects)
                self.assertEqual(status, 0)
                data = json.loads(self.dest.read_text(encoding="utf-8"))
                self.assertEqual(data[0]["SpawnGroups"], [
                    {"Name": "Kamyshovo_1", "Points": [formatted["A"], formatted[last]]},
                    {"Name": "Kamyshovo_2", "Points": [formatted["B"]]},
                    {"Name": "Kamyshovo_3", "Points": [formatted[first]]},
                ])


    def fixture_objects(self):
        points = [(35, 0), (0, 40), (-45, 0), (0, -50), (64, 0), (0, 65)]
        return [
            {"pos": [12170 + dx, 0, 3458 + dz], "is_bridge": False, "p3d": "road"}
            for dx, dz in points
        ]

    def roads_with_good_row(self, bad_pos, p3d="road_bad"):
        return [
            {"pos": bad_pos, "is_bridge": False, "p3d": p3d},
            {"pos": [12205, 0, 3458], "is_bridge": False, "p3d": "road_good"},
        ]

    def assert_failed_closed(self, status, report):
        self.assertNotEqual(status, 0)
        self.assertEqual(report, "")
        self.assertEqual(self.dest.read_bytes(), b"previous output")
        self.assertEqual(
            sorted(p.name for p in self.tmpdir.iterdir()), ["report.json", "roads.json"]
        )

    # ---- malformed / unsupported input-data handling ---------------------

    def test_truncated_document_fails_closed(self):
        # Valid prefix group followed by a cut-off one, exactly the regression
        # shape: '<map> newline <group name="Land_Test"' with no close.
        truncated = xml_map([
            FAR_GROUP,
            'name="Land_Kamyshovo_House" pos="12250.000 3.250 3460.000"',
        ]).rsplit("  <group", 1)[0] + '  <group name="Land_Test"'
        status, report = self.run_tool(self.fixture_objects(), map_xml=truncated)
        self.assert_failed_closed(status, report)
        self.assertIn("malformed", str(status))

    def test_wrong_root_element_fails_closed(self):
        status, report = self.run_tool(
            self.fixture_objects(), map_xml="<notmap><group %s /></notmap>" % FAR_GROUP
        )
        self.assert_failed_closed(status, report)
        self.assertIn("root element", str(status))

    def test_empty_document_fails_closed(self):
        status, report = self.run_tool(self.fixture_objects(), map_xml="<map></map>")
        self.assert_failed_closed(status, report)
        self.assertIn("no <group> elements", str(status))

    def test_group_missing_pos_fails_closed(self):
        status, report = self.run_tool(
            self.fixture_objects(), map_xml=xml_map([FAR_GROUP, 'name="Land_Bad"'])
        )
        self.assert_failed_closed(status, report)
        self.assertIn("missing pos", str(status))

    def test_group_bad_positional_data_fails_closed(self):
        status, report = self.run_tool(
            self.fixture_objects(),
            map_xml=xml_map([FAR_GROUP, 'name="Land_Bad" pos="12.0 nope 34.0"']),
        )
        self.assert_failed_closed(status, report)
        self.assertIn("non-numeric", str(status))

    def test_group_nonfinite_vertical_position_fails_closed(self):
        status, report = self.run_tool(
            self.fixture_objects(),
            map_xml=xml_map([FAR_GROUP, 'name="Land_Bad" pos="12.0 nan 34.0"']),
        )
        self.assert_failed_closed(status, report)
        self.assertIn("non-finite", str(status))

    # ---- non-finite road coordinates fail closed -------------------------

    def test_road_y_nan_fails_closed_with_good_row(self):
        status, report = self.run_tool(
            self.roads_with_good_row([12205.0, float("nan"), 3458.0])
        )
        self.assert_failed_closed(status, report)
        self.assertIn("non-finite", str(status))
        self.assertIn("pos[1]=nan", str(status))
        self.assertIn("road_bad", str(status))

    def test_road_axis_infinity_fails_closed(self):
        for comp, bad in ((0, float("inf")), (0, float("-inf")),
                          (2, float("inf")), (2, float("-inf"))):
            with self.subTest(comp=comp, value=bad):
                pos = [12205.0, 0.0, 3458.0]
                pos[comp] = bad
                status, report = self.run_tool(self.roads_with_good_row(pos))
                self.assert_failed_closed(status, report)
                self.assertIn("non-finite", str(status))

    def test_road_projection_preserves_report_with_extra_fields_and_bare_bridge(self):
        clean = [
            {"pos": [12205, 2.5, 3458], "is_bridge": False, "p3d": r"p\road_a"},
            {"pos": [12207.5, -0.0, 3462], "is_bridge": False, "p3d": r"p\road_b"},
        ]
        status, stdout = self.run_tool(clean)
        self.assertEqual(status, 0)
        expected = self.dest.read_bytes()
        rich = [dict(clean[0], ignored={"colors": [1, 2, 3]}),
                {"is_bridge": True}, dict(clean[1], extra="unused")]
        status, rich_stdout = self.run_tool(rich)
        self.assertEqual(status, 0)
        self.assertEqual(rich_stdout, stdout)
        self.assertEqual(self.dest.read_bytes(), expected)

    def test_bridge_with_invalid_pos_stays_filtered(self):
        roads = [
            {"pos": [12205.0, float("nan"), 3458.0], "is_bridge": True, "p3d": "bridge_bad"},
            {"pos": [12205, 0, 3458], "is_bridge": False, "p3d": "road_good"},
        ]
        status, _ = self.run_tool(roads)
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual(
            [p for g in data[0]["SpawnGroups"] for p in g["Points"]],
            ["12205.0,0.0,3458.0"],
        )

    # ---- clearance behaviour -------------------------------------------

    def test_positive_clearance_keeps_unblocked_and_drops_blocked_road(self):
        # Two valid roads in Kamyshovo: one at the same position as a building
        # (inside CLEAR_BLD=9), one with no building within range.
        # Reordered attributes on the first record also exercise the parser.
        cleared = 'pos="12205.000 0.000 3458.000" name="Land_Kamyshovo_Block"'
        map_xml = xml_map([FAR_GROUP, cleared])
        roads = [
            {"pos": [12205, 0, 3458], "is_bridge": False, "p3d": "road_blocked"},
            {"pos": [12170, 0, 3520], "is_bridge": False, "p3d": "road_clear"},
        ]
        status, report = self.run_tool(roads, map_xml=map_xml)
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual([z["Name"] for z in data], ["Kamyshovo"])
        points = [p for g in data[0]["SpawnGroups"] for p in g["Points"]]
        self.assertEqual(points, ["12170.0,0.0,3520.0"])
        self.assertIn("buildings=1 candidates=1", report)

    def test_multiline_reordered_attributes_parse_same_way(self):
        spaced = (
            '<map>\n'
            '  <group\n      pos="12205.000 0.000 3458.000"\n      name="Land_Kamyshovo_Block" />\n'
            '  <group\n      name="Land_Far_Inland"\n      pos="8000.000 12.500 8000.000" />\n'
            '</map>\n'
        )
        roads = [
            {"pos": [12205, 0, 3458], "is_bridge": False, "p3d": "road_blocked"},
            {"pos": [12205, 0, 3500], "is_bridge": False, "p3d": "road_clear"},
        ]
        status, report = self.run_tool(roads, map_xml=spaced)
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        points = [p for g in data[0]["SpawnGroups"] for p in g["Points"]]
        self.assertIn("12205.0,0.0,3500.0", points)
        self.assertNotIn("12205.0,0.0,3458.0", points)

    # ---- existing coverage --------------------------------------------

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
            status, _ = self.run_tool(self.fixture_objects())
        self.assertEqual(status, "could not write spawn report %s: simulated disk failure" % self.dest)
        self.assertEqual(self.dest.read_bytes(), old)
        self.assertEqual(sorted(p.name for p in self.tmpdir.iterdir()), ["report.json", "roads.json"])

    def test_replace_failure_preserves_previous_destination(self):
        old = b"previous output"
        with patch("os.replace", side_effect=OSError("replace failed")) as replace_mock:
            status, _ = self.run_tool(self.fixture_objects())
        self.assertEqual(status, "could not write spawn report %s: replace failed" % self.dest)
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

    def test_radius_uses_reported_coordinates(self):
        roads = [
            {"pos": [12184.136, 0, 3472.149], "is_bridge": False, "p3d": "road_min"},
            {"pos": [12170, 0, 3520], "is_bridge": False, "p3d": "road_control"},
        ]
        status, _ = self.run_tool(roads)
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual([p for g in data[0]["SpawnGroups"] for p in g["Points"]],
                         ["12170.0,0.0,3520.0"])

    def test_diagonal_rounding_crosses_building_clearance(self):
        # Raw clearance ~= 9.05945 m; rounded clearance ~= 8.99016 m.
        # Each axis moves only 0.049 m, so a max-axis bound would be unsafe.
        roads = [
            {"pos": [12190.049, 0, 3458.049], "is_bridge": False, "p3d": "diagonal"},
            {"pos": [12225.06, 0, 3458], "is_bridge": False, "p3d": "safe"},
        ]
        corner = 'name="Land_Corner" pos="12183.643 0 3451.643"'
        decoys = [
            f'name="Land_Decoy_{i}" pos="{12035 + i} 0 3458"'
            for i in range(16)
        ]
        for map_groups in ([corner], [corner, *decoys]):
            with self.subTest(indexed=len(map_groups) > 1):
                status, stdout = self.run_tool(roads, xml_map(map_groups))
                self.assertEqual(status, 0)
                self.assertIn("candidates=1", stdout)
                self.assertEqual(json.loads(self.dest.read_bytes())[0]["SpawnGroups"],
                                 [{"Name": "Kamyshovo_1", "Points": ["12225.1,0.0,3458.0"]}])

    def test_building_clearance_uses_reported_coordinates(self):
        map_xml = xml_map([FAR_GROUP, 'name="Land_Test" pos="12181.03 0 3458"'])
        roads = [
            {"pos": [12190.04, 0, 3458], "is_bridge": False, "p3d": "road_rounding"},
            {"pos": [12170, 0, 3520], "is_bridge": False, "p3d": "road_control"},
        ]
        status, _ = self.run_tool(roads, map_xml)
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual([p for g in data[0]["SpawnGroups"] for p in g["Points"]],
                         ["12170.0,0.0,3520.0"])

    def test_group_spacing_uses_reported_coordinates(self):
        points = [(12220.051, 3458.051), (12228.015, 3464.099),
                  (12080, 3458), (12170, 3368)]
        roads = [{"pos": [x, 0, z], "is_bridge": False, "p3d": "road"} for x, z in points]
        status, _ = self.run_tool(roads)
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual([g["Points"] for g in data[0]["SpawnGroups"]], [
            ["12220.1,0.0,3458.1"], ["12080.0,0.0,3458.0"], ["12170.0,0.0,3368.0"],
        ])

    def test_outer_radius_rejects_both_reported_and_raw_violation(self):
        roads = [
            {"pos": [12279.990815, 0, 3459.382257], "is_bridge": False, "p3d": "rounded_outside"},
            {"pos": [12280.03, 0, 3458], "is_bridge": False, "p3d": "raw_outside"},
            {"pos": [12170, 0, 3520], "is_bridge": False, "p3d": "road_control"},
        ]
        status, _ = self.run_tool(roads)
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual([p for g in data[0]["SpawnGroups"] for p in g["Points"]],
                         ["12170.0,0.0,3520.0"])

    def test_outer_radius_prefilter_keeps_both_x_tangents(self):
        points = [
            (math.nextafter(12060.0, -math.inf), 1.0, 3458.0),
            (math.nextafter(12280.0, math.inf), 2.0, 3458.0),
            (12060.0, 3.0, 3458.0),
            (12280.0, 4.0, 3458.0),
            (12279.0, 5.0, 3478.0),
        ]
        roads = [
            {"pos": list(point), "is_bridge": False, "p3d": "road"} for point in points
        ]
        status, _ = self.run_tool(roads)
        self.assertEqual(status, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual(
            [point for group in data[0]["SpawnGroups"] for point in group["Points"]],
            ["12060.0,3.0,3458.0", "12280.0,4.0,3458.0"],
        )

    def test_invalid_bridge_flag_does_not_replace_report(self):
        good = {"pos": [12170, 0, 3520], "is_bridge": False, "p3d": "road"}
        for flag in ("false", "true", 1, None):
            with self.subTest(flag=flag):
                self.dest.write_bytes(b"previous output")
                bad = {"pos": [12190.5, 0, 3458], "is_bridge": flag, "p3d": "road"}
                code, _ = self.run_tool([good, bad])
                self.assertIn("roads.json object #1 has invalid is_bridge", str(code))
                self.assertEqual(self.dest.read_bytes(), b"previous output")

    def test_malformed_nonbridge_rows_have_indexed_diagnostics(self):
        good = {"pos": [12170, 0, 3520], "is_bridge": False, "p3d": "road"}
        for changes, diagnostic in (
            ({"pos": [12170, 0]}, "invalid pos"),
            ({"pos": [12170, True, 3520]}, "invalid pos[1]"),
            ({"pos": [12170, 10**500, 3520]}, "non-finite pos[1]"),
            ({"p3d": ""}, "invalid p3d"),
            ({"p3d": None}, "invalid p3d"),
            ({"p3d": " \t "}, "invalid p3d"),
        ):
            with self.subTest(changes=changes):
                self.dest.write_bytes(b"previous output")
                code, _ = self.run_tool([good, {**good, **changes}])
                self.assertIn("roads.json object #1", str(code))
                self.assertIn(diagnostic, str(code))
                self.assertEqual(self.dest.read_bytes(), b"previous output")

    def test_road_model_validation_does_not_trim_nonblank_models_or_check_bridges(self):
        roads = [
            {"pos": [12205, 0, 3458], "is_bridge": False, "p3d": " road "},
            {"is_bridge": True, "p3d": " \t "},
        ]
        status, report = self.run_tool(roads)
        self.assertEqual(status, 0)
        self.assertIn("p3d [' road ']", report)
        self.assertNotEqual(self.dest.read_bytes(), b"previous output")

    def test_blank_road_model_outside_all_strips_still_fails_closed(self):
        roads = [
            {"pos": [12205, 0, 3458], "is_bridge": False, "p3d": "road"},
            {"pos": [0, 0, 0], "is_bridge": False, "p3d": "   "},
        ]
        status, report = self.run_tool(roads)
        self.assert_failed_closed(status, report)
        self.assertIn("roads.json object #1 has invalid p3d", str(status))

    def test_malformed_road_outside_all_strips_still_fails_closed(self):
        good = {"pos": [12170, 0, 3520], "is_bridge": False, "p3d": "road"}
        far_bad = {"pos": [0, True, 0], "is_bridge": False, "p3d": "far"}
        code, _ = self.run_tool([good, far_bad])
        self.assertEqual(str(code), "roads.json object #1 p3d='far' has invalid pos[1]=True (must be a number)")
        self.assertEqual(self.dest.read_bytes(), b"previous output")


    def test_road_export_requires_object_array(self):
        status, _ = self.run_tool({"1": {}})
        self.assertIn("roads.json: 'objects' must be a list", str(status))
        self.assertEqual(self.dest.read_bytes(), b"previous output")

    def test_full_maps_preserves_destination_on_partial_coverage(self):
        road = {"pos": [12190, 5, 3458], "is_bridge": False, "p3d": "road"}
        with patch("tempfile.NamedTemporaryFile", side_effect=AssertionError("partial report writes temp")):
            code, _ = self.run_tool([road], full_maps=True)
        self.assertIn("missing zones: Vybor, Pavlovo_Militar, Grishino;", str(code))
        self.assertNotEqual(code, 0)
        self.assertEqual(self.dest.read_bytes(), b"previous output")
        self.assertEqual(sorted(p.name for p in self.tmpdir.iterdir()), ["report.json", "roads.json"])

    def test_full_maps_reports_all_zones_on_empty_coverage(self):
        code, _ = self.run_tool([], full_maps=True)
        self.assertIn("missing zones: Kamyshovo, Vybor, Pavlovo_Militar, Grishino;", str(code))
        self.assertNotEqual(code, 0)
        self.assertEqual(self.dest.read_bytes(), b"previous output")

    def test_full_maps_writes_canonical_keys_and_exact_points(self):
        inputs = [(12195, 0, 3458), (3934.8311, 0, 9019.6143), (2041, 0, 3408), (6005, 0, 10257)]
        roads = [{"pos": p, "is_bridge": False, "p3d": "road"} for p in inputs]
        code, _ = self.run_tool(roads, full_maps=True)
        self.assertEqual(code, 0)
        data = json.loads(self.dest.read_text(encoding="utf-8"))
        zones = ["Kamyshovo", "Vybor", "Pavlovo_Militar", "Grishino"]
        points = ["12195.0,0.0,3458.0", "3934.8,0.0,9019.6",
                  "2041.0,0.0,3408.0", "6005.0,0.0,10257.0"]
        self.assertEqual(data, [
            {"Name": name, "WorldName": "ChernarusPlus", "SpawnRadius": 3,
             "SpawnGroups": [{"Name": name + "_1", "Points": [point]}]}
            for name, point in zip(zones, points)
        ])

    def test_typo_does_not_fall_back_to_a_partial_export(self):
        argv = [str(SCRIPT), str(self.roads), str(self.dest), "--full-map"]
        with patch.object(sys, "argv", argv), self.assertRaises(SystemExit) as stopped:
            runpy.run_path(str(SCRIPT), run_name="__main__")
        self.assertIn("[--full-maps]", str(stopped.exception.code))
        self.assertEqual(self.dest.read_bytes(), b"previous output")
        self.assertFalse(self.roads.exists())

    def test_legacy_partial_output_exact_bytes(self):
        code, stdout = self.run_tool([{"pos": [12190, 5, 3458], "is_bridge": False, "p3d": "road"}])
        self.assertEqual(code, 0)
        self.assertIn("== Vybor: no candidates", stdout)
        self.assertIn("== Pavlovo_Militar: no candidates", stdout)
        self.assertIn("== Grishino: no candidates", stdout)
        expected = (
            '[\n  {\n    "Name": "Kamyshovo",\n    "World": "ChernarusPlus",\n'
            '    "SpawnRadius": 3,\n    "SpawnGroups": [\n      {\n        "Name": "Kamyshovo_1",\n'
            '        "Points": [\n          "12190.0,5.0,3458.0"\n        ]\n      }\n    ]\n  }\n]'
        )
        self.assertEqual(self.dest.read_bytes(), expected.replace("\n", os.linesep).encode("utf-8"))


class ExplicitMapSubprocessTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="nexo map source ")
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.roads = root / "road export.json"
        self.map = root / "vanilla mapgrouppos.xml"
        self.dest = root / "rotation maps.json"
        self.dest.write_bytes(b"previous output")
        self.roads.write_text(json.dumps({"objects": [
            {"pos": [x + 35, 0, z], "is_bridge": False, "p3d": "road"}
            for x, z in [(12170, 3458), (3909.8311, 9019.6143),
                         (2016, 3408), (5980, 10257)]
        ]}), encoding="utf-8")
        self.map.write_text(normal_map_xml(), encoding="utf-8")

    def invoke(self, *args, output=None, source=None):
        source = self.roads if source is None else source
        return subprocess.run(
            [sys.executable, str(SCRIPT), str(source), str(self.dest if output is None else output), *args],
            cwd=self.roads.parent, capture_output=True, text=True, timeout=30,
        )

    def assert_rejected(self, result, detail):
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(detail, result.stderr)
        self.assertEqual(self.dest.read_bytes(), b"previous output")
        self.assertEqual(set(self.roads.parent.iterdir()), {self.roads, self.map, self.dest})

    def test_output_write_failures_report_cleanly(self):
        root = self.dest.parent
        missing = root / "missing" / "report.json"
        directory = root / "output directory"
        directory.mkdir()
        control = directory / "keep.txt"
        control.write_bytes(b"keep")
        files = (self.roads, self.map, self.dest, control)
        before = {path: path.read_bytes() for path in files}
        for output in (missing, directory):
            with self.subTest(output=output):
                result = self.invoke("--mapgrouppos", str(self.map), output=output)
                self.assertEqual(result.returncode, 1, result)
                self.assertIn("could not write spawn report", result.stderr)
                self.assertIn(str(output), result.stderr)
                self.assertNotIn("Traceback", result.stderr)
                self.assertEqual({path: path.read_bytes() for path in files}, before)
                self.assertEqual(set(root.rglob("*")), set(files) | {directory})

    def test_cli_will_not_overwrite_either_input(self):
        before = {p: p.read_bytes() for p in (self.roads, self.map, self.dest)}
        for output, label in [(self.roads.name, "roads.json"), (self.map, "mapgrouppos.xml")]:
            with self.subTest(output=output):
                result = self.invoke("--full-maps", "--mapgrouppos", str(self.map), output=output)
                try:
                    self.assert_rejected(result, label)
                    self.assertEqual(result.stdout, "")
                    self.assertEqual({p: p.read_bytes() for p in before}, before)
                finally:
                    # Restore only these test-owned fixture bytes between subtests
                    # so that both fail independently on the original revision.
                    for path, data in before.items():
                        path.write_bytes(data)

    def test_cli_will_not_replace_an_existing_hard_link_to_input(self):
        before = self.roads.read_bytes()
        alias = self.roads.with_name("export hard link.json")
        os.link(self.roads, alias)
        result = self.invoke("--mapgrouppos", str(self.map), output=alias)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("roads.json", result.stderr)
        self.assertEqual(result.stdout, "")
        self.assertTrue(os.path.samefile(self.roads, alias))
        self.assertEqual(self.roads.read_bytes(), before)
        self.assertEqual(set(self.roads.parent.iterdir()), {self.roads, self.map, self.dest, alias})

    def test_blank_building_names_leave_previous_report_intact(self):
        for name in ("   ", " \t\n ", "&#9;&#10;"):
            with self.subTest(name=name):
                self.dest.write_bytes(b"previous output")
                self.map.write_text(xml_map([
                    'name="Land_Far" pos="8000 0 8000"',
                    f'name="{name}" pos="9000 0 9000"',
                ]), encoding="utf-8")
                result = self.invoke("--mapgrouppos", str(self.map))
                self.assert_rejected(result, "mapgrouppos.xml group #1 blank name attribute")
                self.assertEqual(result.stdout, "")

    def test_nonblank_building_name_keeps_surrounding_spaces_usable(self):
        self.map.write_text(xml_map([
            'name=" Land Far " pos="8000 0 8000"',
        ]), encoding="utf-8")
        result = self.invoke("--mapgrouppos", str(self.map))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(len(json.loads(self.dest.read_bytes())), 4)

    def test_legacy_stdout_cannot_abort_a_valid_spawn_export(self):
        road = {"pos": [12170, 0, 3508], "is_bridge": False,
                "p3d": "caf\u00e9-\u751f.p3d"}
        self.roads.write_text(json.dumps({"objects": [road]}), encoding="utf-8")
        reports = {}
        for encoding in ("utf-8", "cp1252"):
            with self.subTest(encoding=encoding):
                self.dest.write_bytes(b"previous output")
                result = subprocess.run(
                    [sys.executable, "-B", str(SCRIPT), str(self.roads), str(self.dest),
                     "--mapgrouppos", str(self.map)],
                    cwd=self.roads.parent, capture_output=True, timeout=30,
                    env={**os.environ, "PYTHONIOENCODING": encoding + ":strict"},
                )
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stderr, b"")
                self.assertIn("caf\u00e9-", result.stdout.decode(encoding))
                if encoding == "utf-8":
                    self.assertIn("\u751f.p3d", result.stdout.decode(encoding))
                else:
                    self.assertIn(r"\u751f.p3d", result.stdout.decode(encoding))
                reports[encoding] = self.dest.read_bytes()
                self.assertEqual(json.loads(reports[encoding])[0]["SpawnGroups"][0]["Points"],
                                 ["12170.0,0.0,3508.0"])
        if len(reports) == 2:
            self.assertEqual(reports["utf-8"], reports["cp1252"])

    def test_explicit_map_with_spaces_both_flag_orders(self):
        option = ("--mapgrouppos", str(self.map))
        self.assertEqual(self.invoke(*option).returncode, 0)
        legacy = json.loads(self.dest.read_text(encoding="utf-8"))
        self.assertEqual(len(legacy), 4)
        self.assertTrue(all(entry["World"] == "ChernarusPlus" for entry in legacy))
        expected_full = []
        for entry in legacy:
            entry = dict(entry)
            entry["WorldName"] = entry.pop("World")
            expected_full.append(entry)
        first = self.invoke("--full-maps", *option)
        self.assertEqual(first.returncode, 0, first.stderr)
        output = self.dest.read_bytes()
        self.assertEqual(json.loads(output), expected_full)
        second = self.invoke(*option, "--full-maps")
        self.assertEqual(second.returncode, 0, second.stderr)
        self.assertEqual(self.dest.read_bytes(), output)
        self.assertEqual(second.stdout, first.stdout)

    def test_rejects_duplicate_road_export_keys_before_replacing_report(self):
        valid = '{"pos":[12170,0,3508],"is_bridge":false,"p3d":"road"}'
        cases = (
            ('{"objects":null,"objects":[' + valid + ']}', "objects"),
            (r'{"objects":[{"pos":[12170,true,3508],"\u0070os":[12170,0,3508],'
             r'"is_bridge":false,"p3d":"road"}]}', "pos"),
            ('{"objects":[{"is_bridge":false,"is_bridge":true},' + valid + ']}',
             "is_bridge"),
        )
        for export, key in cases:
            with self.subTest(key=key):
                self.dest.write_bytes(b"previous output")
                self.roads.write_text(export, encoding="utf-8")
                result = self.invoke("--mapgrouppos", str(self.map))
                self.assert_rejected(result, f"duplicate JSON key {key!r}")
                self.assertEqual(result.stdout, "")

    def test_repeated_road_rows_and_unique_extra_keys_still_work(self):
        row = ('{"pos":[12170,0,3508],"is_bridge":false,"p3d":"road",'
               '"meta":{"source":"local","tile":1}}')
        self.roads.write_text('{"objects":[' + row + ',' + row + ']}',
                              encoding="utf-8")
        result = self.invoke("--mapgrouppos", str(self.map))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("candidates=2", result.stdout)
        self.assertEqual(json.loads(self.dest.read_bytes())[0]["SpawnGroups"],
                         [{"Name": "Kamyshovo_1", "Points": ["12170.0,0.0,3508.0"]}])

    def test_unavailable_road_export_leaves_report_untouched(self):
        missing = self.roads.with_name("missing road export.json")
        directory = self.roads.with_name("road export folder")
        directory.mkdir()
        entries = set(self.roads.parent.iterdir())
        for roads, diagnostic in ((missing, "roads.json not found"), (directory, "roads.json unreadable")):
            with self.subTest(roads=roads):
                result = self.invoke("--mapgrouppos", str(self.map), source=roads)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(diagnostic, result.stderr)
                self.assertIn(str(roads), result.stderr)
                self.assertNotIn("Traceback", result.stderr)
                self.assertEqual(result.stdout, "")
                self.assertEqual(self.dest.read_bytes(), b"previous output")
                self.assertEqual(set(self.roads.parent.iterdir()), entries)

    def test_unsupported_map_encoding_preserves_previous_report(self):
        for encoding in ("not-a-codepage", "UTF-32"):
            with self.subTest(encoding=encoding):
                xml = '<?xml version="1.0" encoding="%s"?><map/>' % encoding
                self.map.write_bytes(xml.encode("ascii"))
                result = self.invoke("--mapgrouppos", str(self.map))
                self.assert_rejected(result, "mapgrouppos.xml has an unsupported XML encoding")
                self.assertEqual(result.stdout, "")
                self.assertNotIn("Traceback", result.stderr)

    def test_utf16_map_produces_the_same_report(self):
        xml = self.map.read_text(encoding="utf-8")
        option = ("--mapgrouppos", str(self.map))
        first = self.invoke(*option)
        self.assertEqual(first.returncode, 0, first.stderr)
        expected = self.dest.read_bytes()
        self.map.write_bytes(
            ('<?xml version="1.0" encoding="UTF-16"?>' + xml).encode("utf-16")
        )
        result = self.invoke(*option)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.dest.read_bytes(), expected)

    def test_missing_or_malformed_override_does_not_replace_destination(self):
        absent = str(self.map.with_name("absent.xml"))
        self.assert_rejected(self.invoke("--mapgrouppos", absent), absent)
        self.map.write_text("<map><group", encoding="utf-8")
        self.assert_rejected(self.invoke("--mapgrouppos", str(self.map)), "malformed/truncated")

    def test_rejects_bad_options_before_opening_inputs(self):
        self.roads.write_text("invalid json", encoding="utf-8")
        option = ("--mapgrouppos", str(self.map))
        for args in [("--mapgrouppos",), ("--mapgrouppos", "--full-maps"),
                     ("--mapgrouppos", "--full-map"), ("--mapgrouppos", ""),
                     ("--full-maps", "--full-maps"), (*option, *option),
                     (*option, "--full-map"), (*option, "trailing")]:
            with self.subTest(args=args):
                self.assert_rejected(self.invoke(*args), "usage:")

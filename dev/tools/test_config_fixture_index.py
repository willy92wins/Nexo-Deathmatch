"""Offline catalogue checks for the Nexo Deathmatch config fixtures (pin 60dc190).

Verifies, without running the game or the engine:
  - EXPECTED.md exists and carries a readable Fixture table;
  - every table row names a legal backticked *.json basename in its first cell;
  - every indexed fixture exists, exactly once;
  - no unlisted .json fixture is present;
  - every fixture parses to a JSON object root.

The index is the first column of the Fixture table only. Backticked names in
prose, log lines or later columns are not index entries.
"""

from __future__ import annotations

import json
import math
import re
import tempfile
import unittest
from pathlib import Path

FIXTURE_DIR = Path(__file__).resolve().parent / "fixtures" / "configs"

TABLE_ROW = re.compile(r"^\s*\|(.+)\|\s*$")
BACKTICK_TOKEN = re.compile(r"`([^`]+)`")
INDEX_NAME = re.compile(r"^[A-Za-z0-9_.-]+\.json$")


class CatalogueError(AssertionError):
    """Raised when the fixture catalogue is inconsistent."""


def _first_cell_name(raw: str) -> str:
    match = TABLE_ROW.match(raw)
    if match is None:
        raise CatalogueError(f"not a table row: {raw!r}")
    cell = match.group(1).split("|")[0].strip()
    tokens = [t for t in BACKTICK_TOKEN.findall(cell) if INDEX_NAME.match(t)]
    if len(tokens) != 1:
        raise CatalogueError(
            f"row must name exactly one backticked *.json basename in its first cell: {raw!r}"
        )
    return tokens[0]


def _fixture_rows(index_path: Path) -> list[tuple[str, str]]:
    """Return indexed fixture names paired with their source table rows.

    Fails loudly when the file is absent, when no Fixture header is found,
    when the table has no data rows, or when any table row is malformed.
    """
    if not index_path.is_file():
        raise CatalogueError(f"index file not found: {index_path}")
    lines = index_path.read_text(encoding="utf-8").splitlines()

    rows: list[tuple[str, str]] = []
    in_table = False
    need_separator = True
    for raw in lines:
        if not in_table:
            if TABLE_ROW.match(raw) is None:
                continue
            cells = [c.strip() for c in raw.strip().strip("|").split("|")]
            if cells and cells[0] == "Fixture":
                in_table = True
            continue
        if TABLE_ROW.match(raw) is None:
            break  # table ended at end of target table
        cells = [c.strip() for c in raw.strip().strip("|").split("|")]
        if need_separator:
            if not cells or not re.fullmatch(r":?-{3,}:?", cells[0]):
                raise CatalogueError(f"missing Fixture table separator in {index_path}")
            need_separator = False
            continue
        rows.append((_first_cell_name(raw), raw))

    if not in_table:
        raise CatalogueError(f"no 'Fixture' table header in {index_path}")
    if not rows:
        raise CatalogueError(f"Fixture table in {index_path} has no data rows")
    return rows


def parse_index(index_path: Path) -> list[str]:
    """Return fixture names from the first column of the Fixture table."""
    return [name for name, _ in _fixture_rows(index_path)]


def check_rejection_log_columns(index_path: Path) -> None:
    """Cross-check three rejection rows against their 3_Game log literals."""
    rows = _fixture_rows(index_path)
    for fixture, rule, field in (
        ("invalid_E_CFG_ROUND_KILLS.json", "E_CFG_ROUND", "KillsToWin"),
        ("invalid_E_CFG_MAX_PLAYERS_INVALID.json", "E_CFG_MAX_PLAYERS_INVALID", "MaxPlayers"),
        ("invalid_E_CFG_PRESET_LOADOUTS.json", "E_CFG_PRESET", "Loadouts"),
    ):
        matches = [raw for name, raw in rows if name == fixture]
        if len(matches) != 1:
            raise CatalogueError(f"{fixture}: expected one catalogue row, found {len(matches)}")
        cells = matches[0].strip()[1:-1].split("|", 3)
        fields = tuple(cell.strip() for cell in cells[1:3])
        expected = (f"`{rule}`", f"`{field}`")
        if fields != expected:
            raise CatalogueError(f"{fixture}: expected log columns {expected!r}, found {fields!r}")


def json_fixture_names(fixture_dir: Path) -> set[str]:
    return {p.name for p in fixture_dir.glob("*.json") if p.is_file()}


def _catalogue_reject_constant(name):
    raise ValueError(f"non-standard JSON constant {name!r}")


def _catalogue_finite_float(literal: str) -> float:
    value = float(literal)
    if not math.isfinite(value):
        raise ValueError(f"non-finite JSON number {literal!r}")
    return value


def _catalogue_object_pairs(pairs):
    seen = {}
    for key, value in pairs:
        if key in seen:
            raise ValueError(f"duplicate object key {key!r}")
        seen[key] = value
    return seen


def _catalogue_load_object(path: Path) -> dict:
    """Load a fixture without silently discarding repeated keys."""
    try:
        data = json.loads(
            path.read_text(encoding="utf-8"),
            object_pairs_hook=_catalogue_object_pairs,
            parse_constant=_catalogue_reject_constant,
            parse_float=_catalogue_finite_float,
        )
    except json.JSONDecodeError as exc:
        raise CatalogueError(f"{path.name}: invalid JSON: {exc}") from exc
    except ValueError as exc:
        raise CatalogueError(f"{path.name}: {exc}") from exc
    if not isinstance(data, dict):
        raise CatalogueError(
            f"{path.name} root must be a JSON object, got {type(data).__name__}"
        )
    return data


def check_catalogue(fixture_dir: Path) -> None:
    """Validate the whole catalogue under fixture_dir. Raises CatalogueError.

    Shared by the real-directory positive tests and every temporary-tree
    negative test, so a drift mode is only "detected" if this same helper
    refuses it.
    """
    indexed = parse_index(fixture_dir / "EXPECTED.md")
    present = json_fixture_names(fixture_dir)

    duplicates = sorted({n for n in indexed if indexed.count(n) > 1})
    if duplicates:
        raise CatalogueError(f"fixtures indexed more than once: {duplicates}")

    missing = sorted(n for n in indexed if n not in present)
    if missing:
        raise CatalogueError(f"indexed fixtures missing on disk: {missing}")

    stray = sorted(present - set(indexed))
    if stray:
        raise CatalogueError(f"json fixtures absent from the index: {stray}")

    for name in sorted(present):
        _catalogue_load_object(fixture_dir / name)



def make_tree(dest: Path, index_text: str | None, files: dict[str, str]) -> None:
    dest.mkdir(parents=True, exist_ok=True)
    if index_text is not None:
        (dest / "EXPECTED.md").write_text(index_text, encoding="utf-8")
    for name, body in files.items():
        (dest / name).write_text(body, encoding="utf-8")


TABLE = "| Fixture | Regla |\n|---|---|\n"


class TemporaryCatalogueTest(unittest.TestCase):
    """Negative and acceptance cases on throwaway trees."""

    def assert_tree_fails(self, index_text: str | None, files: dict[str, str]) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            make_tree(root, index_text, files)
            with self.assertRaises(CatalogueError):
                check_catalogue(root)

    def assert_tree_passes(self, index_text: str | None, files: dict[str, str]) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            make_tree(root, index_text, files)
            check_catalogue(root)
            self.assertEqual(sorted(parse_index(root / "EXPECTED.md")), sorted(files))

    def test_absent_index_file_fails(self) -> None:
        self.assert_tree_fails(None, {"a.json": "{}"})

    def test_empty_catalogue_fails(self) -> None:
        self.assert_tree_fails(TABLE, {})

    def test_prose_without_table_fails(self) -> None:
        self.assert_tree_fails("Solo prosa `a.json`.\n", {"a.json": "{}"})

    def test_row_missing_filename_fails(self) -> None:
        self.assert_tree_fails(
            TABLE + "| `a.json` | - |\n| - | sin nombre |\n",
            {"a.json": "{}"},
        )

    def test_row_with_illegal_filename_fails(self) -> None:
        self.assert_tree_fails(
            TABLE + "| `a.txt` | no json |\n",
            {"a.txt": "{}"},
        )

    def test_missing_indexed_file_fails(self) -> None:
        self.assert_tree_fails(TABLE + "| `a.json` | — |\n| `b.json` | — |\n",
                               {"a.json": "{}"})  # b.json absent

    def test_duplicate_index_entry_fails(self) -> None:
        self.assert_tree_fails(TABLE + "| `a.json` | — |\n| `a.json` | — |\n",
                               {"a.json": "{}"})

    def test_stray_unindexed_file_fails(self) -> None:
        self.assert_tree_fails(TABLE + "| `a.json` | — |\n",
                               {"a.json": "{}", "stray.json": "{}"})

    def test_non_object_root_fails(self) -> None:
        self.assert_tree_fails(TABLE + "| `a.json` | — |\n", {"a.json": "[1, 2, 3]\n"})

    def test_inline_mention_is_not_an_index_entry(self) -> None:
        self.assert_tree_passes(
            "Prosa: `inline.json` no cuenta.\n\n" + TABLE + "| `a.json` | — |\n",
            {"a.json": "{}"},
        )

    def test_valid_added_fixture_passes(self) -> None:
        self.assert_tree_passes(
            TABLE + "| `a.json` | — |\n| `new_one.json` | — |\n",
            {"a.json": "{}", "new_one.json": '{"version": 1}'},
        )


    def test_strict_json_rejects_ambiguous_fixtures(self):
        cases = (
            ('{"version":2,"version":1}', "duplicate object key 'version'"),
            ('{"Maps":[{"name":"a","name":"b"}]}', "duplicate object key 'name'"),
            (r'{"K\u0065y":1,"Key":2}', "duplicate object key 'Key'"),
            ('{"limit":NaN}', "non-standard JSON constant 'NaN'"),
            ('{"limit":Infinity}', "non-standard JSON constant 'Infinity'"),
            ('{"limit":-Infinity}', "non-standard JSON constant '-Infinity'"),
            ('{\n  "version":\n}', "line 3 column 1"),
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for body, reason in cases:
                with self.subTest(body=body):
                    make_tree(root, TABLE + "| `case.json` | — |\n", {"case.json": body})
                    with self.assertRaises(CatalogueError) as raised:
                        check_catalogue(root)
                    self.assertTrue(str(raised.exception).startswith("case.json: "))
                    self.assertIn(reason, str(raised.exception))

    def test_strict_json_rejects_float_overflow_in_nested_values(self):
        for literal in ("1e309", "-1e309"):
            with self.subTest(literal=literal):
                with tempfile.TemporaryDirectory() as tmp:
                    root = Path(tmp)
                    make_tree(root, TABLE + "| `case.json` | - |\n",
                              {"case.json": '{"nested":[{"limit":' + literal + '}]}'})
                    with self.assertRaises(CatalogueError) as raised:
                        check_catalogue(root)
                    self.assertEqual(str(raised.exception),
                                     f"case.json: non-finite JSON number {literal!r}")

    def test_strict_json_keeps_representable_exponents(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            make_tree(
                root, TABLE + "| `case.json` | - |\n",
                {"case.json": '{"large":1.79e308,"signed":-0.0,"integer":3,"text":"1e309"}'},
            )
            check_catalogue(root)
            value = _catalogue_load_object(root / "case.json")
            self.assertEqual(value["large"], 1.79e308)
            self.assertEqual(math.copysign(1, value["signed"]), -1)
            self.assertIs(type(value["integer"]), int)
            self.assertEqual(value["text"], "1e309")

    def test_strict_json_keeps_normal_keys_strings_and_numbers(self):
        self.assert_tree_passes(
            TABLE + "| `case.json` | — |\n",
            {"case.json": r'{"items":[{"x":1e9},{"x":-0.0}],"x":"NaN","K\u0065y":1,"key":2}'},
        )


class RealCatalogueTest(unittest.TestCase):
    """Positive: the checked-in catalogue must be consistent."""

    def test_catalogue_is_consistent(self) -> None:
        check_catalogue(FIXTURE_DIR)

    def test_rejection_log_columns_match_source(self) -> None:
        check_rejection_log_columns(FIXTURE_DIR / "EXPECTED.md")

    def test_rejection_log_columns_reject_wrong_rule_or_field(self) -> None:
        original = (FIXTURE_DIR / "EXPECTED.md").read_text(encoding="utf-8")
        target = "| `invalid_E_CFG_ROUND_KILLS.json` | `E_CFG_ROUND` | `KillsToWin` |"
        self.assertEqual(original.count(target), 1)
        with tempfile.TemporaryDirectory() as tmp:
            index_path = Path(tmp) / "EXPECTED.md"
            for old, wrong in (("`E_CFG_ROUND`", "`E_CFG_VERSION`"),
                               ("`KillsToWin`", "`RoundDuration`")):
                with self.subTest(wrong=wrong):
                    changed = original.replace(target, target.replace(old, wrong))
                    index_path.write_text(changed, encoding="utf-8")
                    self.assertIn("invalid_E_CFG_ROUND_KILLS.json", parse_index(index_path))
                    with self.assertRaises(CatalogueError) as raised:
                        check_rejection_log_columns(index_path)
                    self.assertIn("invalid_E_CFG_ROUND_KILLS.json", str(raised.exception))
                    self.assertIn(wrong, str(raised.exception))


class ConfigFixtureIsolationTest(unittest.TestCase):
    """Each shipped negative fixture must isolate its documented changes."""

    _MISSING = object()

    def _load(self, name):
        return _catalogue_load_object(FIXTURE_DIR / name)

    def _assert_isolated(self, fixture_name, expected):
        import copy
        base = self._load('ok_config.json')
        mutated = copy.deepcopy(base)
        for path, value in expected:
            parent = mutated
            for key in path[:-1]:
                parent = parent[key]
            leaf = path[-1]
            current = parent.get(leaf, self._MISSING) if isinstance(parent, dict) else parent[leaf]
            if current is not self._MISSING:
                self.assertNotEqual(
                    json.dumps(current, sort_keys=True),
                    json.dumps(value, sort_keys=True),
                    msg='%s: expected assignment at %r is vacuous' % (fixture_name, path),
                )
            parent[leaf] = value
        actual = self._load(fixture_name)
        self.assertEqual(
            json.dumps(mutated, sort_keys=True),
            json.dumps(actual, sort_keys=True),
            msg='%s does not isolate its documented changes' % fixture_name,
        )

    def test_invalid_E_CFG_MAPS(self):
        self._assert_isolated('invalid_E_CFG_MAPS.json', [
            (('Maps', 0, 'WorldName'), 'sakhal'),
            (('Maps', 1, 'WorldName'), 'sakhal'),
        ])

    def test_invalid_E_CFG_MIN_PLAYERS(self):
        self._assert_isolated('invalid_E_CFG_MIN_PLAYERS.json', [
            (('MinPlayersToScore',), 0),
        ])

    def test_invalid_E_CFG_PRESET(self):
        self._assert_isolated('invalid_E_CFG_PRESET.json', [
            (('ClothingPreset',), ''),
        ])

    def test_invalid_E_CFG_RESPAWN_DELAY(self):
        self._assert_isolated('invalid_E_CFG_RESPAWN_DELAY.json', [
            (('RespawnDelay',), 31),
        ])

    def test_invalid_E_CFG_ROUND(self):
        self._assert_isolated('invalid_E_CFG_ROUND.json', [
            (('RoundDuration',), 0),
        ])

    def test_invalid_E_CFG_SPAWN(self):
        self._assert_isolated('invalid_E_CFG_SPAWN.json', [
            (('Maps', 0, 'SpawnGroups', 0, 'Points', 0), 'no-es-xyz'),
            (('Maps', 1, 'SpawnGroups', 0, 'Points', 0), 'no-es-xyz'),
        ])

    def test_invalid_E_CFG_VERSION(self):
        self._assert_isolated('invalid_E_CFG_VERSION.json', [
            (('version',), 2),
        ])

    def test_kills_to_win_zero_invalid(self):
        self._assert_isolated('invalid_E_CFG_ROUND_KILLS.json', [
            (('KillsToWin',), 0),
        ])

    def test_max_players_one_invalid(self):
        self._assert_isolated('invalid_E_CFG_MAX_PLAYERS_INVALID.json', [
            (('MaxPlayers',), 1),
        ])

    def test_loadouts_empty_list_invalid(self):
        self._assert_isolated('invalid_E_CFG_PRESET_LOADOUTS.json', [
            (('Loadouts',), []),
        ])

    def test_warn_W_CFG_ZONE(self):
        self._assert_isolated('warn_W_CFG_ZONE.json', [
            (('Maps', 0, 'ZoneCenter'), 'no-es-xyz'),
            (('Maps', 0, 'ZoneRadius'), 10),
            (('Maps', 1, 'ZoneCenter'), ''),
            (('Maps', 1, 'ZoneRadius'), 0),
        ])


if __name__ == "__main__":
    unittest.main()

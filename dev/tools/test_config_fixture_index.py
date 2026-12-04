"""Offline catalogue checks for the Nexo Deathmatch config fixtures (pin 60dc190).

Verifies, without running the game or the engine:
  - every fixture named in EXPECTED.md's table exists as a .json file;
  - each indexed fixture is indexed exactly once;
  - no unlisted .json fixture is present;
  - every fixture parses to a JSON object root.

Index = first column of the markdown table in EXPECTED.md. Backticked names
elsewhere (prose, log lines) are not treated as index entries.
"""

from __future__ import annotations

import json
import re
import tempfile
import unittest
from pathlib import Path

# dev/tools/test_config_fixture_index.py -> repo root is two levels up.
FIXTURE_DIR = Path(__file__).resolve().parent / "fixtures" / "configs"
INDEX_FILE = FIXTURE_DIR / "EXPECTED.md"

TABLE_ROW = re.compile(r"^\s*\|(.+?)\|\s*$")
BACKTICK_TOKEN = re.compile(r"`([^`]+)`")
INDEX_NAME = re.compile(r"^[A-Za-z0-9_.-]+\.json$")


def parse_index(index_path: Path) -> list[str]:
    """Return fixture names from the first column of the markdown table.

    Only the data rows of the first table (the one whose header names a
    'Fixture' column) contribute. Non-first columns and inline mentions are
    ignored.
    """
    names: list[str] = []
    in_table = False
    seen_header = False
    for raw in index_path.read_text(encoding="utf-8").splitlines():
        match = TABLE_ROW.match(raw)
        if match is None:
            if in_table and seen_header:
                break  # table ended
            continue
        cells = [cell.strip() for cell in raw.strip().strip("|").split("|")]
        if not cells:
            continue
        if not seen_header:
            if cells[0] != "Fixture":
                continue
            in_table = True
            seen_header = True
            continue
        if set(cells[0]) <= set("-: "):  # separator row
            continue
        for token in BACKTICK_TOKEN.findall(cells[0]):
            if INDEX_NAME.match(token):
                names.append(token)
    return names


def json_fixture_names(fixture_dir: Path) -> set[str]:
    return {p.name for p in fixture_dir.glob("*.json") if p.is_file()}


def make_tree(dest: Path, index_text: str, files: dict[str, str]) -> None:
    dest.mkdir(parents=True, exist_ok=True)
    (dest / "EXPECTED.md").write_text(index_text, encoding="utf-8")
    for name, body in files.items():
        (dest / name).write_text(body, encoding="utf-8")


class ConfigFixtureIndexTest(unittest.TestCase):

    # -- positive: real repository files -----------------------------------

    def test_every_indexed_fixture_exists(self) -> None:
        names = parse_index(INDEX_FILE)
        self.assertTrue(names, "no config fixtures indexed")
        missing = [n for n in names if not (FIXTURE_DIR / n).is_file()]
        self.assertEqual(missing, [], f"indexed fixtures missing on disk: {missing}")

    def test_each_fixture_indexed_once(self) -> None:
        names = parse_index(INDEX_FILE)
        duplicates = sorted({n for n in names if names.count(n) > 1})
        self.assertEqual(duplicates, [], f"fixtures indexed more than once: {duplicates}")

    def test_no_unlisted_json_fixture(self) -> None:
        listed = set(parse_index(INDEX_FILE))
        unlisted = sorted(json_fixture_names(FIXTURE_DIR) - listed)
        self.assertEqual(unlisted, [], f"json fixtures absent from the index: {unlisted}")

    def test_every_fixture_parses_to_object_root(self) -> None:
        for name in sorted(json_fixture_names(FIXTURE_DIR)):
            with self.subTest(fixture=name):
                data = json.loads((FIXTURE_DIR / name).read_text(encoding="utf-8"))
                self.assertIsInstance(
                    data, dict, f"{name} root must be a JSON object, got {type(data).__name__}"
                )

    # -- drift modes: one focused temporary-fixture negative each -----------

    def test_missing_indexed_fixture_is_detected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            make_tree(
                root,
                "| Fixture | Regla |\n|---|---|\n| `a.json` | — |\n| `b.json` | — |\n",
                {"a.json": "{}"},  # b.json intentionally absent
            )
            indexed = parse_index(root / "EXPECTED.md")
            present = json_fixture_names(root)
            self.assertEqual([n for n in indexed if n not in present], ["b.json"])

    def test_duplicate_index_entry_is_detected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            make_tree(
                root,
                "| Fixture | Regla |\n|---|---|\n| `a.json` | — |\n| `a.json` | — |\n",
                {"a.json": "{}"},
            )
            names = parse_index(root / "EXPECTED.md")
            self.assertEqual([n for n in set(names) if names.count(n) > 1], ["a.json"])

    def test_unlisted_extra_fixture_is_detected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            make_tree(
                root,
                "| Fixture | Regla |\n|---|---|\n| `a.json` | — |\n",
                {"a.json": "{}", "stray.json": "{}"},
            )
            unlisted = json_fixture_names(root) - set(parse_index(root / "EXPECTED.md"))
            self.assertEqual(unlisted, {"stray.json"})

    def test_non_object_root_is_detected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            make_tree(
                root,
                "| Fixture | Regla |\n|---|---|\n| `a.json` | — |\n",
                {"a.json": "[1, 2, 3]\n"},
            )
            data = json.loads((root / "a.json").read_text(encoding="utf-8"))
            self.assertNotIsInstance(data, dict)

    def test_inline_mention_is_not_an_index_entry(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            make_tree(
                root,
                "Prosa: `inline.json` no cuenta.\n\n"
                "| Fixture | Regla |\n|---|---|\n| `a.json` | — |\n",
                {"a.json": "{}"},
            )
            self.assertEqual(parse_index(root / "EXPECTED.md"), ["a.json"])

    # -- legitimate additions are accepted ---------------------------------

    def test_new_fixture_passes_when_indexed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            make_tree(
                root,
                "| Fixture | Regla |\n|---|---|\n| `a.json` | — |\n| `new_one.json` | — |\n",
                {"a.json": "{}", "new_one.json": '{"version": 1}'},
            )
            indexed = parse_index(root / "EXPECTED.md")
            present = json_fixture_names(root)
            self.assertEqual(sorted(indexed), sorted(present))
            self.assertEqual([n for n in indexed if indexed.count(n) > 1], [])
            for name in present:
                self.assertIsInstance(
                    json.loads((root / name).read_text(encoding="utf-8")), dict
                )


if __name__ == "__main__":
    unittest.main()

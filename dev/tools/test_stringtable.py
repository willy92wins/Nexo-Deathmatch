#!/usr/bin/env python3
"""Quality guard for NexoDM/stringtable.csv (Nexo Deathmatch 8b8d0c4a6211a04f0f838e63353c08d05b8c975d).

Offline, stdlib-only, no game/UI APIs. Verifies the real file's structural
integrity and proves the checker rejects malformed fixtures.

Run: python3 dev/tools/test_stringtable.py
"""

import collections
import csv
import io
import os
import pathlib
import re
import unittest
import xml.etree.ElementTree as ET

CSV_REL_PATH = os.path.join("NexoDM", "stringtable.csv")
EXPECTED_HEADER = [
    "Language", "original", "english", "czech", "german", "russian",
    "polish", "hungarian", "italian", "spanish", "french", "chinese",
    "japanese", "portuguese", "chinesesimp",
]
KEY_COLUMN = 0  # Engine key in the "Language" column.
EXPECTED_WIDTH = len(EXPECTED_HEADER)  # 15
ENCODING = "utf-8-sig"
ENGLISH_COLUMN = EXPECTED_HEADER.index("english")  # 2
LANGUAGE_COLUMNS = [c for c, name in enumerate(EXPECTED_HEADER) if name != "Language"]

_PLACEHOLDER_RE = re.compile(r"(?<!%)%([1-9])(?!\d)")


def extract_numbered_placeholders(text):
    """Standalone ASCII %1..%9 tokens as a multiset (order-insensitive)."""
    return collections.Counter(
        "%" + m.group(1) for m in _PLACEHOLDER_RE.finditer(text or "")
    )


def compare_placeholders(canonical, target):
    """Return a set of discrepancies between two placeholder multisets."""
    problems = set()
    problems.update("%s missing" % p for p in (canonical - target))
    problems.update("%s added" % p for p in (target - canonical))
    return problems


def check_input_locs(inputs_xml_text, csv_keys):
    """Check exact CSV keys for static Nexo locs on declared actions only."""
    errors = []
    root = ET.fromstring(inputs_xml_text)
    declared = root.findall("inputs/actions/input")
    if root.tag != "modded_inputs" or not declared:
        return ["expected <modded_inputs> with declarations at inputs/actions/input"]
    folded_keys = {key.casefold() for key in csv_keys}
    for action in declared:
        loc = action.get("loc", "")
        if not loc.casefold().startswith("#str_nexodm_"):
            continue
        name = action.get("name", "?")
        key = loc[1:]
        if key in csv_keys:
            continue
        if key.casefold() in folded_keys:
            errors.append(
                f"action {name!r} [{loc}]: key {key!r} resolved only "
                f"case-insensitively; CSV key must match exactly"
            )
        else:
            errors.append(
                f"action {name!r} [{loc}]: missing CSV key {key!r}"
            )
    return errors


_LAYOUT_TEXT_RE = re.compile(r'^\s*text\s+"([^"]*)"')
# Static own loc literal: exact "#str_nexodm_..." captured from quotes.
_OWN_LOC_RE = re.compile(r'#str_nexodm_[a-z0-9_]+', re.IGNORECASE | re.ASCII)

def _iter_layout_lines(path):
    """Yield physical lines with comments outside quoted values masked."""
    in_block = False
    with open(path, 'r', encoding='utf-8-sig') as f:
        for lineno, raw in enumerate(f, 1):
            if not in_block and '/*' not in raw and '//' not in raw:
                yield lineno, raw
                continue
            line = raw
            out = []
            i = 0
            n = len(line)
            in_string = False
            while i < n:
                ch = line[i]
                if in_block:
                    if ch == '*' and i + 1 < n and line[i + 1] == '/':
                        in_block = False
                        out.append('  ')
                        i += 2
                    else:
                        out.append('\t' if ch == '\t' else ' ')
                        i += 1
                    continue
                if in_string:
                    if ch == '\\' and i + 1 < n:
                        out.append(ch)
                        out.append(line[i + 1])
                        i += 2
                        continue
                    out.append(ch)
                    if ch == '"':
                        in_string = False
                    i += 1
                    continue
                if ch == '"':
                    in_string = True
                    out.append(ch)
                    i += 1
                    continue
                if ch == '/' and i + 1 < n:
                    nxt = line[i + 1]
                    if nxt == '/':
                        out.append('  ')
                        i = n
                        continue
                    if nxt == '*':
                        in_block = True
                        out.append('  ')
                        i += 2
                        continue
                out.append(ch)
                i += 1
            yield lineno, ''.join(out)

def check_layout_locs(layout_files, csv_keys):
    """Exact CSV keys for static own text literals in .layout files.

    layout_files: iterable of absolute paths. Comments outside quoted values, unlocalized
    text (no #str_ prefix), and unrelated prefixes are ignored.
    """
    errors = []
    folded = {key.casefold() for key in csv_keys}
    for path in layout_files:
        for lineno, line in _iter_layout_lines(path):
            stripped = line.lstrip()
            if not stripped or stripped.startswith("//"):
                continue
            m = _LAYOUT_TEXT_RE.match(line)
            if not m:
                continue
            literal = m.group(1)
            if not _OWN_LOC_RE.fullmatch(literal):
                continue
            key = literal[1:]
            if key in csv_keys:
                continue
            where = f"{os.path.basename(path)}:{lineno}"
            if key.casefold() in folded:
                errors.append(
                    f"{where}: {literal} resolved only case-insensitively; "
                    f"CSV key must match exactly")
            else:
                errors.append(f"{where}: missing CSV key {key!r}")
    return errors


def check_translate_string_literals(text, location, csv_keys):
    """Check direct own-key literal calls; do not evaluate Enforce expressions."""
    # Six call tokens plus the preceding token, if any.
    tokens = collections.deque(maxlen=7)
    found = []
    casefolded = {k.casefold() for k in csv_keys}
    for m in re.finditer(
        r'(//[^\n]*)|(/\*.*?\*/)|("(?:\\.|[^"\\])*")|([A-Za-z_][A-Za-z0-9_]*)|(\S)',
        text,
        re.S,
    ):
        if m.group(1) or m.group(2):
            continue
        spelling = m.group(0)
        tokens.append((spelling, m.start()))
        if spelling != ")" or len(tokens) < 6 or tokens[-6][0] != "Widget":
            continue
        if len(tokens) == 7 and tokens[0][0] == ".":
            continue
        if tokens[-5][0] != "." or tokens[-4][0] != "TranslateString" or tokens[-3][0] != "(":
            continue
        literal = tokens[-2][0]
        if len(literal) < 2 or not literal.startswith('"') or not literal.endswith('"'):
            continue
        value = literal[1:-1]
        if not _OWN_LOC_RE.fullmatch(value):
            continue
        key = value[1:]
        if key in csv_keys:
            continue
        line = text.count('\n', 0, tokens[-6][1]) + 1
        if key.casefold() in casefolded:
            problem = 'resolved only case-insensitively; CSV key must match exactly'
        else:
            problem = 'missing CSV key'
        found.append(f"{location}:{line}: {key!r}: {problem}")
    return found


def _layout_files():
    base = os.path.join(_repo_root(), "NexoDM", "gui", "layouts")
    return sorted(
        os.path.join(base, n) for n in os.listdir(base)
        if n.endswith(".layout"))

def _repo_root():
    """dev/tools/ -> repo root (two levels up)."""
    return os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def _csv_path():
    return os.path.join(_repo_root(), CSV_REL_PATH)


def read_rows(stream):
    """Parse CSV text. csv.reader with strict=True and newline handling."""
    reader = csv.reader(stream, strict=True)
    return list(reader)


def iter_records(path):
    """Yield (line_no, row) pairs from a file; raises csv.Error with context."""
    with open(path, "r", encoding=ENCODING, newline="") as fh:
        reader = csv.reader(fh, strict=True)
        try:
            for row in reader:
                yield reader.line_num, row
        except csv.Error as exc:
            raise csv.Error(f"{path}:{getattr(reader, 'line_num', '?')}: {exc}") from exc


def check_stringtable(rows):
    """Return list of error strings. Empty means the table passes."""
    errors = []
    if not rows:
        return ["empty file: no header row"]

    header = rows[0]
    if header != EXPECTED_HEADER:
        errors.append(
            f"line 1: header mismatch: expected {EXPECTED_HEADER!r}, got {header!r}"
        )

    seen = {}
    for idx, row in enumerate(rows[1:], start=2):
        key = row[KEY_COLUMN] if len(row) > KEY_COLUMN else ""
        label = key or f"line {idx}"
        if len(row) != EXPECTED_WIDTH:
            errors.append(
                f"line {idx} [{label}]: expected {EXPECTED_WIDTH} columns, got {len(row)}"
            )
            continue
        if not key.strip():
            errors.append(f"line {idx}: blank language key")
            continue
        folded = key.casefold()
        if folded in seen:
            errors.append(
                f"line {idx} [{label}]: duplicate key (case-insensitive), "
                f"first seen on line {seen[folded]}"
            )
        else:
            seen[folded] = idx
        canonical = extract_numbered_placeholders(row[ENGLISH_COLUMN])
        for col in LANGUAGE_COLUMNS:
            problems = compare_placeholders(
                canonical, extract_numbered_placeholders(row[col])
            )
            if problems:
                errors.append(
                    f"line {idx} [{label}] column {EXPECTED_HEADER[col]!r}: "
                    f"placeholder mismatch: {', '.join(sorted(problems))}"
                )
    return errors


class StringTableRealFileTest(unittest.TestCase):
    """Structural checks against the real committed file."""

    @classmethod
    def setUpClass(cls):
        cls.path = _csv_path()
        cls.rows = read_rows(io.StringIO(cls._text()))

    @classmethod
    def _text(cls):
        with open(cls.path, "r", encoding=ENCODING, newline="") as fh:
            return fh.read()

    def test_opens_as_utf8_sig(self):
        with open(self.path, "rb") as fh:
            raw = fh.read()
        if raw.startswith(b"\xef\xbb\xbf"):
            raw = raw[3:]
        raw.decode(ENCODING)  # raises UnicodeDecodeError if invalid

    def test_strict_csv_parses_without_error(self):
        rows = list(iter_records(self.path))
        self.assertGreaterEqual(len(rows), 2, "expected header plus at least one row")

    def test_header_is_exact(self):
        self.assertEqual(self.rows[0], EXPECTED_HEADER)

    def test_all_rows_full_width(self):
        bad = [
            f"line {i} [{r[KEY_COLUMN] if len(r) > KEY_COLUMN else '?'}]: width {len(r)}"
            for i, r in enumerate(self.rows[1:], start=2)
            if len(r) != EXPECTED_WIDTH
        ]
        self.assertEqual(bad, [], "rows with wrong column count:\n" + "\n".join(bad))

    def test_quality_guard_accepts_real_file(self):
        self.assertEqual(check_stringtable(self.rows), [])

    def test_quoted_fields_do_not_split(self):
        # Any row containing a comma or quote in a field must stay one field.
        for line_no, row in iter_records(self.path):
            self.assertEqual(
                len(row), EXPECTED_WIDTH,
                f"line {line_no}: quoted comma/quote split a field ({len(row)} cols)",
            )


    def test_declared_input_locs_resolve_to_exact_csv_keys(self):
        csv_keys = {row[KEY_COLUMN] for row in self.rows[1:] if row}
        path = os.path.join(_repo_root(), "NexoDM", "inputs.xml")
        with open(path, encoding="utf-8-sig") as fh:
            self.assertEqual(check_input_locs(fh.read(), csv_keys), [])

    def test_layout_static_locs_resolve_to_exact_csv_keys(self):
        csv_keys = {row[KEY_COLUMN] for row in self.rows[1:] if row}
        paths = _layout_files()
        self.assertTrue(paths, "expected packaged Nexo .layout files")
        self.assertEqual(check_layout_locs(paths, csv_keys), [])

    def test_script_translate_locs_resolve_to_exact_csv_keys(self):
        csv_keys = {row[KEY_COLUMN] for row in self.rows[1:] if row}
        root = pathlib.Path(_repo_root())
        paths = sorted((root / "NexoDM" / "scripts").rglob("*.c"))
        self.assertTrue(paths, "expected packaged Nexo scripts")
        bad = []
        for path in paths:
            bad.extend(check_translate_string_literals(
                path.read_text(encoding="utf-8-sig"),
                path.relative_to(root).as_posix(), csv_keys,
            ))
        self.assertEqual(bad, [], "\n".join(bad))


class StringTableFixtureTest(unittest.TestCase):
    """Prove the checker rejects malformed tables (fixtures stay in memory)."""

    def test_check_translate_string_literals(self):
        text = (
            'Widget.TranslateString("#STR_NEXODM_EXAMPLE");\n'
            'Widget.TranslateString("#STR_NEXODM_GOOD");\n'
            'Widget.TranslateString("#STR_NEXODM_CASE");\n'
            '// Widget.TranslateString("#STR_NEXODM_EXAMPLE");\n'
            'foo.Widget.TranslateString("#STR_NEXODM_EXAMPLE");\n'
            'x = "Widget.TranslateString(\\"#STR_NEXODM_EXAMPLE\\")";\n'
            'Widget.TranslateString(dynamic);\n'
        )
        csv_keys = {'STR_NEXODM_GOOD', 'str_nexodm_case'}
        result = check_translate_string_literals(text, 'x.c', csv_keys)
        self.assertEqual(result, [
            "x.c:1: 'STR_NEXODM_EXAMPLE': missing CSV key",
            "x.c:3: 'STR_NEXODM_CASE': resolved only case-insensitively; CSV key must match exactly",
        ])

    def test_translate_literals_across_lines_but_not_comments_or_expressions(self):
        text = (
            '/* Widget.TranslateString("#STR_NEXODM_A"); */\n'
            'Widget . /* gap */\n'
            'TranslateString(\n "#str_nexodm_b" );\n'
            'Widget.TranslateString("#STR_NEXODM_A" + suffix);\n'
            'Widget.TranslateString("#STR_OTHER_B");\n'
        )
        self.assertEqual(check_translate_string_literals(text, "y.c", set()), [
            "y.c:2: 'str_nexodm_b': missing CSV key",
        ])

    def test_literal_window_includes_start_and_end_of_file(self):
        text = (
            'Widget . TranslateString("#STR_NEXODM_FIRST")\n'
            'object . /* comment */ Widget.TranslateString("#STR_NEXODM_IGNORED")\n'
            'Widget.TranslateString("#STR_NEXODM_LAST")'
        )
        self.assertEqual(check_translate_string_literals(text, "span.c", set()), [
            "span.c:1: 'STR_NEXODM_FIRST': missing CSV key",
            "span.c:3: 'STR_NEXODM_LAST': missing CSV key",
        ])

    def test_literal_window_does_not_consume_a_failed_outer_call(self):
        text = (
            'Widget.TranslateString(\n'
            '  Widget . /* gap */ TranslateString("#STR_NEXODM_INNER")\n'
            '); // Widget.TranslateString("#STR_NEXODM_IGNORED")\n'
            'Widget.TranslateString("#STR_NEXODM_INNER")'
        )
        self.assertEqual(check_translate_string_literals(text, "nest.c", set()), [
            "nest.c:2: 'STR_NEXODM_INNER': missing CSV key",
            "nest.c:4: 'STR_NEXODM_INNER': missing CSV key",
        ])

    def test_layout_loc_fixture_case_and_ignored_rows(self):
        import tempfile
        csv_keys = {"STR_NEXODM_VOTE_TITLE"}
        body = (
            '  // full-line comment "text \\"#str_nexodm_missing\\""\n'
            '  text "plain unlocalized"\n'
            '  text "#STR_otherdomain_thing"\n'
            '  text "#str_nexodm_vote_title"\n'      # wrong case on line 4
            '  text "#str_nexodm_absent"\n'          # missing on line 5
            '  text "#STR_NEXODM_VOTE_TITLE"\n'      # ok
        )
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "fixture.layout")
            with open(p, "w", encoding="utf-8") as fh:
                fh.write(body)
            errs = check_layout_locs([p], csv_keys)
        self.assertEqual(len(errs), 2, errs)
        self.assertIn("fixture.layout:4", errs[0])
        self.assertIn("case-insensitively", errs[0])
        self.assertIn("fixture.layout:5", errs[1])
        self.assertIn("missing CSV key", errs[1])

    def test_layout_loc_ignores_comments_but_keeps_physical_locations(self):
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            first = pathlib.Path(d) / "first.layout"
            first.write_text(
                '  /* disabled old controls\n'
                '  text "#str_nexodm_disabled"\n'
                '  */ text "#str_nexodm_active" // ordinary trailing comment\n'
                '  text "URL https://example.test/ /* marker \\"quoted\\""\n'
                '  text "#str_nexodm_after_url"\n'
                '  /* quote " inside a real comment */\n'
                '  text "#STR_NEXODM_KNOWN"\n'
                '  /* open at end of file\n',
                encoding="utf-8-sig",
            )
            second = pathlib.Path(d) / "second.layout"
            second.write_text('text "#str_nexodm_nextfile"\n', encoding="utf-8")
            self.assertEqual(check_layout_locs([first, second], {"STR_NEXODM_KNOWN"}), [
                "first.layout:3: missing CSV key 'str_nexodm_active'",
                "first.layout:5: missing CSV key 'str_nexodm_after_url'",
                "second.layout:1: missing CSV key 'str_nexodm_nextfile'",
            ])

    def _parse(self, text):
        return read_rows(io.StringIO(text))

    def test_good_fixture_passes(self):
        stream = io.StringIO(newline="")
        writer = csv.writer(stream)
        writer.writerow(EXPECTED_HEADER)
        writer.writerow(["key_a", 'Kills, "deaths"', "Kills, deaths"] + ["x"] * 12)
        rows = self._parse(stream.getvalue())
        self.assertEqual(rows[1][1], 'Kills, "deaths"')
        self.assertEqual(check_stringtable(rows), [])

    def test_short_fixture_rejected(self):
        rows = self._parse(
            ",".join(EXPECTED_HEADER) + "\n"
            "key_a,Frame rate,x\n"
        )
        errors = check_stringtable(rows)
        self.assertTrue(errors)
        self.assertIn("line 2 [key_a]", errors[0])
        self.assertIn("expected 15 columns, got 3", errors[0])

    def test_blank_key_rejected(self):
        row = ["", "Frame rate"] + ["x"] * 12 + [""]
        self.assertEqual(check_stringtable([EXPECTED_HEADER, row]), ["line 2: blank language key"])

    def test_duplicate_key_casefold_rejected(self):
        header = ",".join(EXPECTED_HEADER)
        rows = self._parse(
            header + "\n"
            "key_a,Frame rate," + ",".join(["x"] * 13) + "\n"
            "KEY_A,Frame rate," + ",".join(["x"] * 13) + "\n"
        )
        errors = check_stringtable(rows)
        self.assertTrue(errors)
        self.assertIn("line 3 [KEY_A]", errors[0])
        self.assertIn("first seen on line 2", errors[0])

    def test_header_mismatch_rejected(self):
        rows = self._parse("Language,original,bogus\nkey_a,x,x\n")
        errors = check_stringtable(rows)
        self.assertTrue(errors)
        self.assertIn("line 1: header mismatch", errors[0])

    def test_unterminated_quote_raises_located_csv_error(self):
        text = ",".join(EXPECTED_HEADER) + "\nkey_a,\"unterminated,x\n"
        with self.assertRaises(csv.Error):
            self._parse(text)

    def test_legitimate_added_row_accepted(self):
        base = [EXPECTED_HEADER]
        for i in range(5):
            base.append(["key_%d" % i, "Text %d" % i] + ["t"] * 13)
        self.assertEqual(check_stringtable(base), [])
        base.append(["key_new", "New text"] + ["n"] * 13)
        self.assertEqual(check_stringtable(base), [], "added rows must be allowed")

    def _real_goal_row(self):
        """Synthetic in-memory copy modelled on the real STR_NEXODM_HUD_GOAL row."""
        return ["STR_NEXODM_HUD_GOAL", "First to %1 kills"] + ["First to %1 kills"] * 13

    def test_placeholder_removed_rejected(self):
        row = self._real_goal_row()
        self.assertEqual(check_stringtable([EXPECTED_HEADER, row]), [])
        row[EXPECTED_HEADER.index("russian")] = "First to kills"
        errors = check_stringtable([EXPECTED_HEADER, row])
        self.assertTrue(errors, "removed %1 must be rejected")
        self.assertIn("line 2 [STR_NEXODM_HUD_GOAL]", errors[0])
        self.assertIn("'russian'", errors[0])
        self.assertIn("%1 missing", errors[0])

    def test_placeholder_reordered_accepted(self):
        row = ["key_pair", "Kill %1 with %2"] + ["Kill %2 with %1"] * 13
        self.assertEqual(check_stringtable([EXPECTED_HEADER, row]), [])

    def test_placeholder_added_or_duplicated_rejected(self):
        row = ["key_dup", "First to %1 kills"] + ["First to %1 kills"] * 13
        row[EXPECTED_HEADER.index("german")] = "First to %1 and %1 kills"
        errors = check_stringtable([EXPECTED_HEADER, row])
        self.assertTrue(errors)
        self.assertIn("'german'", errors[0])
        self.assertIn("%1 added", errors[0])
        row[EXPECTED_HEADER.index("german")] = "First to %1 kills %2"
        errors = check_stringtable([EXPECTED_HEADER, row])
        self.assertTrue(errors)
        self.assertIn("%2 added", errors[0])

    def test_literal_percent_is_text(self):
        row = ["key_pct", "100% done"] + ["100% done"] * 13
        self.assertEqual(check_stringtable([EXPECTED_HEADER, row]), [])
        row[EXPECTED_HEADER.index("french")] = "50% fait"
        self.assertEqual(
            check_stringtable([EXPECTED_HEADER, row]),
            [],
            "differing literal percentages must not be a placeholder error",
        )
        row[EXPECTED_HEADER.index("french")] = "100% fait %1"
        errors = check_stringtable([EXPECTED_HEADER, row])
        self.assertTrue(errors)
        self.assertIn("%1 added", errors[0])
        self.assertNotIn("%1 missing", errors[0])

    def test_placeholder_extraction_boundaries(self):
        self.assertEqual(
            extract_numbered_placeholders("%1 %9"),
            collections.Counter({"%1": 1, "%9": 1}),
        )
        extracted = extract_numbered_placeholders("%10 %%1 100%")
        self.assertEqual(
            extracted,
            collections.Counter(),
            "%%1, %10 and bare percentages must not be extracted",
        )

    def test_placeholder_equal_multiplicity_accepted(self):
        row = ["key_repeat", "%1 and %1 and %2"] + ["%2, %1, %1"] * 13
        self.assertEqual(check_stringtable([EXPECTED_HEADER, row]), [])

    def test_input_loc_rejects_missing_or_unrecognized_action_structure(self):
        for xml in (
            '<modded_inputs><preset><input name="OnlyPreset" '
            'loc="#STR_NEXODM_PRESET_ONLY"/></preset></modded_inputs>',
            '<modded_inputs><inputs><actions/></inputs></modded_inputs>',
            '<other><inputs><actions><input name="Misplaced"/>'
            '</actions></inputs></other>',
        ):
            with self.subTest(xml=xml):
                self.assertEqual(check_input_locs(xml, set()), [
                    "expected <modded_inputs> with declarations at inputs/actions/input"
                ])

    def test_input_loc_accepts_declared_non_nexo_actions(self):
        xml = (
            '<modded_inputs><inputs><actions>'
            '<input name="UAEngineThing" loc="#STR_ENGINE_ACTION"/>'
            '</actions></inputs></modded_inputs>'
        )
        self.assertEqual(check_input_locs(xml, set()), [])

    def test_input_loc_missing_key_rejected(self):
        xml = (
            '<modded_inputs><inputs><actions>'
            '<input name="UANexoDMScoreboard" loc="#STR_NEXODM_INPUT_SCOREBOARD"/>'
            '</actions></inputs></modded_inputs>'
        )
        errors = check_input_locs(xml, {"STR_NEXODM_HUD_GOAL"})
        self.assertTrue(errors)
        self.assertIn("action 'UANexoDMScoreboard'", errors[0])
        self.assertIn("#STR_NEXODM_INPUT_SCOREBOARD", errors[0])
        self.assertIn("missing CSV key 'STR_NEXODM_INPUT_SCOREBOARD'", errors[0])

    def test_input_loc_case_mismatch_flagged_distinctly(self):
        xml = (
            '<modded_inputs><inputs><actions>'
            '<input name="UANexoDMTop5" loc="#STR_NEXODM_INPUT_TOP5"/>'
            '</actions></inputs></modded_inputs>'
        )
        errors = check_input_locs(xml, {"STR_NEXODM_INPUT_top5"})
        self.assertTrue(errors)
        self.assertIn("action 'UANexoDMTop5'", errors[0])
        self.assertIn("case-insensitively", errors[0])
        self.assertNotIn("missing CSV key", errors[0])

    def test_input_loc_ignores_normal_and_non_nexo_locs(self):
        xml = (
            '<modded_inputs><inputs><actions>'
            '<input name="UANexoDMScoreboard" loc="#STR_NEXODM_INPUT_SCOREBOARD"/>'
            '<input name="UAPlainAction" button="kR"/>'
            '<input name="UAEngineThing" loc="#STR_ENGINE_ACTION"/>'
            '</actions></inputs>'
            '<preset><input name="UAPreset" loc="#STR_NEXODM_PRESET_ONLY"><btn name="kL"/></input></preset>'
            '</modded_inputs>'
        )
        # Ignore non-Nexo locs, presets, and actions without loc.
        self.assertEqual(check_input_locs(xml, {"STR_NEXODM_INPUT_SCOREBOARD"}), [])


    def test_input_loc_case_mismatch_with_lowercase_prefix_rejected(self):
        xml = (
            '<modded_inputs><inputs><actions>'
            '<input name="UANexoDMTop5" loc="#str_nexodm_input_top5"/>'
            '</actions></inputs></modded_inputs>'
        )
        errors = check_input_locs(xml, {"STR_NEXODM_INPUT_TOP5"})
        self.assertEqual(len(errors), 1)
        self.assertIn("case-insensitively", errors[0])


if __name__ == "__main__":
    unittest.main(verbosity=2)

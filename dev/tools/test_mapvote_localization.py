import csv
from pathlib import Path
import unittest


STRINGTABLE = Path(__file__).resolve().parents[2] / "NexoDM" / "stringtable.csv"

SINGULAR_KEY = "STR_NEXODM_VOTE_VOTE"
PLURAL_KEY = "STR_NEXODM_VOTE_VOTES"

EXPECTED = {
    ("english", SINGULAR_KEY): "%1 vote",
    ("english", PLURAL_KEY): "%1 votes",
    ("spanish", SINGULAR_KEY): "%1 voto",
    ("spanish", PLURAL_KEY): "%1 votos",
    ("russian", SINGULAR_KEY): "Голосов: %1",
    ("russian", PLURAL_KEY): "Голосов: %1",
}

COUNTS = [0, 1, 2, 5, 11, 21, 22, 25]


def load_table(path):
    with open(path, encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        rows = {}
        for row in reader:
            key = row["Language"]
            rows[key] = row
        return rows


def render(template, n):
    return template.replace("%1", str(n))


class MapVoteLocalizationTest(unittest.TestCase):

    def setUp(self):
        self.rows = load_table(STRINGTABLE)

    def test_keys_present(self):
        self.assertIn(SINGULAR_KEY, self.rows)
        self.assertIn(PLURAL_KEY, self.rows)

    def test_expected_literal_templates(self):
        for (column, key), expected in EXPECTED.items():
            row = self.rows[key]
            self.assertIn(column, row, f"column {column} missing from {key}")
            self.assertEqual(row[column], expected, f"{key}.{column}")

    def test_placeholder_appears_once(self):
        for key in (SINGULAR_KEY, PLURAL_KEY):
            for column in ("english", "spanish", "russian"):
                value = self.rows[key][column]
                self.assertEqual(value.count("%1"), 1, f"{key}.{column} {value!r}")

    def test_selected_template_singular_only_at_one(self):
        for column in ("english", "spanish", "russian"):
            singular = self.rows[SINGULAR_KEY][column]
            plural = self.rows[PLURAL_KEY][column]
            for n in COUNTS:
                used = singular if n == 1 else plural
                out = render(used, n)
                self.assertIn(str(n), out, f"{column} n={n} -> {out!r}")

    def test_literal_rendered_counts_en(self):
        singular = self.rows[SINGULAR_KEY]["english"]
        plural = self.rows[PLURAL_KEY]["english"]
        got = {n: render(singular if n == 1 else plural, n) for n in COUNTS}
        self.assertEqual(got[0], "0 votes")
        self.assertEqual(got[1], "1 vote")
        self.assertEqual(got[2], "2 votes")
        self.assertEqual(got[5], "5 votes")
        self.assertEqual(got[11], "11 votes")
        self.assertEqual(got[21], "21 votes")
        self.assertEqual(got[22], "22 votes")
        self.assertEqual(got[25], "25 votes")

    def test_literal_rendered_counts_es(self):
        singular = self.rows[SINGULAR_KEY]["spanish"]
        plural = self.rows[PLURAL_KEY]["spanish"]
        got = {n: render(singular if n == 1 else plural, n) for n in COUNTS}
        self.assertEqual(got[0], "0 votos")
        self.assertEqual(got[1], "1 voto")
        self.assertEqual(got[2], "2 votos")
        self.assertEqual(got[5], "5 votos")
        self.assertEqual(got[11], "11 votos")
        self.assertEqual(got[21], "21 votos")
        self.assertEqual(got[22], "22 votos")
        self.assertEqual(got[25], "25 votos")

    def test_literal_rendered_counts_ru(self):
        singular = self.rows[SINGULAR_KEY]["russian"]
        plural = self.rows[PLURAL_KEY]["russian"]
        got = {n: render(singular if n == 1 else plural, n) for n in COUNTS}
        self.assertEqual(got[0], "Голосов: 0")
        self.assertEqual(got[1], "Голосов: 1")
        self.assertEqual(got[2], "Голосов: 2")
        self.assertEqual(got[5], "Голосов: 5")
        self.assertEqual(got[11], "Голосов: 11")
        self.assertEqual(got[21], "Голосов: 21")
        self.assertEqual(got[22], "Голосов: 22")
        self.assertEqual(got[25], "Голосов: 25")


if __name__ == "__main__":
    unittest.main()

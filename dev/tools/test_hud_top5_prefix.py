from pathlib import Path
import random
import re
import unittest

SOURCE = Path(__file__).resolve().parents[2] / "NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c"


def rank(rows, limit=0):
    rows = [r for r in rows if r[4] and r[5]]
    count = 0

    def key(r):
        return (-r[1], r[2], not r[3], r[3])

    for i in range(min(limit, len(rows)) if limit else len(rows)):
        best = i
        for j in range(i + 1, len(rows)):
            count += 1
            if key(rows[j]) < key(rows[best]):
                best = j
        rows[i], rows[best] = rows[best], rows[i]
    return [r[0] for r in rows][:limit or None], count


class HudTop5PrefixTests(unittest.TestCase):
    def test_only_top5_callers_use_bounded_sort(self):
        src = SOURCE.read_text(encoding="utf-8")
        self.assertEqual(len(re.findall(r"CollectRankedParticipants\(5\)", src)), 3)
        for method in ("BroadcastHudTop5", "SendHudTop5To", "RequestHudTop5"):
            body = src.split(f"protected void {method}(", 1)[1].split("\n    }", 1)[0]
            self.assertIn("CollectRankedParticipants(5);", body)
            self.assertIn("if (rowCount > 5)", body)
        self.assertEqual(src.count("= CollectRankedParticipants();"), 2)
        method = src.split("CollectRankedParticipants(int keep = 0)", 1)[1]
        method = method.split("protected bool IsBetterByTiebreak", 1)[0]
        self.assertIn("counted.role == NexoDM_Role.PARTICIPANT && IsEntryOnline(counted)", method)
        self.assertIn("keep > 0 && keep < sortCount", method)
        self.assertIn("a < sortCount", method)
        self.assertIn("b < ranked.Count()", method)

    def test_exact_ties_displaced_by_selection_swap(self):
        rows = [("a", 0, 0, 0, True, True), ("b", 0, 0, 0, True, True),
                ("winner", 1, 0, 0, True, True)]
        self.assertEqual(rank(rows, 5)[0], ["winner", "b", "a"])

    def test_six_exact_ties_cutoff_omits_displaced_a(self):
        rows = [(name, 0, 0, 0, True, True) for name in "abcdef"]
        rows.append(("winner", 1, 0, 0, True, True))
        expected = ["winner", "b", "c", "d", "e"]
        self.assertEqual(rank(rows)[0][:5], expected)
        self.assertEqual(rank(rows, 5)[0], expected)

    def test_generated_eligibility_and_ties_preserve_prefix(self):
        rng = random.Random(172)
        for n in (0, 1, 4, 5, 6, 12, 40, 64):
            for _ in range(25):
                rows = [(i, rng.randrange(3), rng.randrange(3), rng.randrange(4),
                         rng.random() > .2, rng.random() > .2) for i in range(n)]
                self.assertEqual(rank(rows, 5)[0], rank(rows)[0][:5])

    def test_comparison_counts(self):
        for n, full, prefix in ((5, 10, 10), (40, 780, 185), (64, 2016, 305)):
            rows = [(i, 0, 0, 0, True, True) for i in range(n)]
            self.assertEqual(rank(rows)[1], full)
            self.assertEqual(rank(rows, 5)[1], prefix)


if __name__ == "__main__":
    unittest.main()

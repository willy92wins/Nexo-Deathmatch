"""Offline contract of the vote-thumbnail fit; not a MapWidget engine test."""
from pathlib import Path
import unittest


SOURCE = (Path(__file__).resolve().parents[2] /
          "NexoDM/scripts/5_Mission/NexoDM/NexoDM_MapVote.c")


class Model:
    def __init__(self, row):
        self.row = row
        self.key = None
        self.projections = 0

    def update(self, key, *, projected=True, active=True, needs_scale=False):
        if not active or min(key[2:4]) <= 1:
            self.key = None
            return
        same = self.key == key
        if same:
            self.left -= 1
            if self.left > 0:
                return
        self.key = None
        self.projections += 2
        if projected and not needs_scale:
            self.key = key
            self.left = 15 if same else 8 + self.row


class MapVoteFitContract(unittest.TestCase):
    key = ((100.0, 100.0), (50.0, 40.0), 80.0, 44.0, 0.125)

    def test_eight_stable_rows_recheck_at_distinct_phases(self):
        rows = [Model(i) for i in range(8)]
        bursts = []
        for tick in range(1_200):
            before = sum(r.projections for r in rows)
            for row in rows:
                row.update(self.key)
            bursts.append(sum(r.projections for r in rows) - before)
        self.assertEqual(bursts[0], 16)
        self.assertEqual(max(bursts[1:]), 2)
        # Seven first phases fit 80 probes and phase 15 fits 79, after the initial burst.
        self.assertEqual(sum(bursts), (7 * 80 + 79 + 8) * 2)
        self.assertEqual(1_200 * 8 * 2, 19_200)

    def test_each_key_change_remeasures_immediately(self):
        for i, changed in enumerate(((110.0, 100.0), (75.0, 40.0), 64.0, 36.0, 0.13)):
            with self.subTest(field=i):
                row = Model(0)
                row.update(self.key)
                row.update(self.key)
                self.assertEqual(row.projections, 2)
                key = self.key[:i] + (changed,) + self.key[i+1:]
                row.update(key)
                self.assertEqual(row.projections, 4)

    def test_transient_and_clamped_frames_do_not_poison_cache(self):
        row = Model(0)
        row.update(self.key)
        row.update(self.key, active=False)
        row.update(self.key[:2] + (0.0,) + self.key[3:])
        self.assertEqual(row.projections, 2)
        for _ in range(32):
            row.update(self.key, projected=False)
            row.update(self.key, needs_scale=True)
        self.assertEqual(row.projections, 130)
        row.update(self.key)
        row.update(self.key)
        self.assertEqual(row.projections, 132)

    def test_production_projects_only_after_cache_gate(self):
        source = SOURCE.read_text(encoding="utf-8-sig")
        fit = source.split("protected void FitRowMap", 1)[1].split(
            "protected string FormatVotes", 1)[0]
        self.assertEqual(fit.count("= rowMap.MapToScreen("), 2)
        self.assertLess(fit.index("rowMap.SetMapPos"), fit.index("if (sameGeometry"))
        self.assertLess(fit.index("if (sameGeometry"), fit.index("= rowMap.MapToScreen("))
        self.assertLess(fit.index("rowMap.SetScale(targetScale)"),
                        fit.index("else if (targetScale > 0 && scale > 0)"))
        self.assertIn("fit.framesLeft = 15;", fit)
        self.assertIn("fit.framesLeft = 8 + index;", fit)

    def test_production_invalidates_on_lifecycle_transitions(self):
        source = SOURCE.read_text(encoding="utf-8-sig")
        self.assertIn("InvalidateMapFit(index);\n        super.OnHide();", source)
        self.assertIn("InvalidateMapFit(resetIndex);", source)
        self.assertIn("if (!activeRow)\n            {\n                InvalidateMapFit(index);", source)
        self.assertIn("InvalidateMapFit(index);\n            nameText.SetPos", source)

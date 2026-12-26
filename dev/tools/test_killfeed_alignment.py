"""Offline geometry-key model and source-bound checks; not an Enforce test."""
from pathlib import Path
import unittest


def apply_key(cache, slot, measured, widgets, writes):
    if min(measured) <= 0 or any(widget is None for widget in widgets[:3]):
        cache.pop(slot, None)
        return
    key = (*measured, *widgets)
    if cache.get(slot) == key:
        return
    writes.extend(widget for widget in widgets[1:] if widget is not None)
    cache[slot] = key


class KillfeedAlignmentTests(unittest.TestCase):
    def setUp(self):
        self.cache, self.writes = {}, []
        self.widgets = [object() for _ in range(6)]
        self.measured = (400.0, 25.0, 31)

    def layout(self, measured=None):
        apply_key(self.cache, 0, measured or self.measured, self.widgets, self.writes)

    def test_stable_frame_skips_only_repeat_writes(self):
        self.layout()
        self.layout()
        self.assertEqual(self.writes, self.widgets[1:])

    def test_changed_text_measurement_and_row_size_realigns(self):
        self.layout()
        for measured in ((400.0, 25.0, 32), (500.0, 25.0, 32), (500.0, 26.0, 32)):
            before = len(self.writes)
            self.layout(measured)
            self.assertEqual(self.writes[before:], self.widgets[1:])

    def test_replacement_at_same_measurements_receives_position(self):
        self.layout()
        old_preview = self.widgets[3]
        self.widgets[3] = object()
        self.layout()
        self.assertIn(self.widgets[3], self.writes[5:])
        self.assertNotIn(old_preview, self.writes[5:])

    def test_invalid_frame_writes_nothing_and_next_valid_frame_realigns(self):
        self.layout()
        self.layout((400.0, 25.0, 0))
        self.assertEqual(len(self.writes), 5)
        self.layout()
        self.assertEqual(len(self.writes), 10)

    def test_hidden_and_reset_rows_realign_independently(self):
        self.layout()
        apply_key(self.cache, 1, self.measured, self.widgets, self.writes)
        self.cache.pop(0)
        self.layout()
        apply_key(self.cache, 1, self.measured, self.widgets, self.writes)
        self.assertEqual(len(self.writes), 15)
        self.cache.clear()
        self.layout()
        self.assertEqual(len(self.writes), 20)

    def test_source_leaves_expiry_bindings_and_measurement_before_skip(self):
        root = Path(__file__).resolve().parents[2]
        hud = (root / "NexoDM/scripts/4_World/NexoDM/NexoDM_HUD.c").read_text(
            encoding="utf-8"
        )
        feed = hud.split("protected void UpdateKillfeed()", 1)[1].split(
            "protected void AlignKillRow", 1
        )[0]
        self.assertLess(feed.index("m_HudTime - born > KILL_FEED_SECONDS"),
                        feed.index("AlignKillRow(slot,"))
        # Writing the full name before the skip would undo the shortened one on every refresh.
        self.assertNotIn("killerWidget.SetText(", feed)
        self.assertNotIn("victimWidget.SetText(", feed)
        self.assertIn("if (!showRow)\n            {\n                m_KillAlignment.Set(slot, null);", feed)
        align = hud.split("protected void AlignKillRow", 1)[1].split(
            "protected void UpdateTop5", 1
        )[0]
        skip = "if (KillAlignmentUnchanged(last, rowW, rowH, victimW, killerTextW, killerName, victimName, row, killer, victim, preview, fallback, weaponText))"
        self.assertLess(align.index("victim.GetTextSize("), align.index(skip))
        self.assertLess(align.index("row.GetScreenSize("), align.index(skip))
        self.assertLess(align.index("killer.GetTextSize("), align.index(skip))
        measured = align.split("NexoDM_KillAlignmentKey last", 1)[0]
        self.assertEqual(measured.count("SetText("), 4)
        self.assertEqual(measured.count("m_KillAlignment.Set(slot, null);"), 2)
        fit_victim = "FitKillText(victim, victimName, KILL_VICTIM_MAX * rowW)"
        fit_killer = "FitKillText(killer, killerName, killerW * rowW);"
        self.assertLess(align.index(skip), align.index(fit_victim))
        self.assertLess(align.index(fit_victim), align.index(fit_killer))
        self.assertLess(align.index(fit_killer), align.index("last.TextWidth = victimW;"))
        self.assertLess(align.index("killer.SetPos("), align.index("last.TextWidth = victimW;"))
        # One comparison per statement: chained conditions over objects broke DayZ before (#85).
        same = hud.split("protected bool KillAlignmentUnchanged(", 1)[1].split(
            "protected void AlignKillRow", 1
        )[0]
        self.assertNotIn("&&", same)
        self.assertIn("if (!last)\n            return false;", same)
        for key, value in (("RowWidth", "rowW"), ("RowHeight", "rowH"), ("TextWidth", "victimW"),
                           ("KillerTextWidth", "killerW"), ("KillerName", "killerName"), ("VictimName", "victimName"),
                           ("Row", "row"), ("Killer", "killer"), ("Victim", "victim"),
                           ("Preview", "preview"), ("Fallback", "fallback"), ("Label", "weaponText")):
            with self.subTest(key=key):
                self.assertIn(f"if (last.{key} != {value})\n            return false;", same)
        self.assertIn("protected void ClearKillPreviews()\n    {\n        InvalidateKillAlignment();", hud)

"""Offline contracts for the killfeed reset; not a DayZ runtime test."""
from pathlib import Path
import re
import unittest


WORLD = (Path(__file__).resolve().parents[2] /
         "NexoDM/scripts/4_World/NexoDM")


def body(source, signature):
    start = source.index("{", source.index(signature))
    depth = 1
    for end in range(start + 1, len(source)):
        ch = source[end]
        depth += (ch == "{") - (ch == "}")
        if depth == 0:
            return source[start + 1:end]
    raise AssertionError(f"unclosed method: {signature}")


class HudClock:
    def __init__(self):
        self.generation = 0
        self.seen = 0
        self.times = []

    def observe(self, now, generation, count):
        if generation != self.generation or count < self.seen:
            self.generation = generation
            self.seen = 0
            self.times.clear()
        self.times.extend([now] * (count - self.seen))
        self.seen = count
        return [(born, now - born <= 6) for born in reversed(self.times[-4:])]


class KillfeedResetTests(unittest.TestCase):
    def test_equal_or_higher_count_after_reset(self):
        for new_count in (1, 2):
            with self.subTest(count=new_count):
                hud = HudClock()
                hud.observe(0, 0, 1)
                self.assertEqual(hud.observe(7, 1, new_count), [(7, True)] * new_count)

    def test_append_and_expiry_boundary(self):
        hud = HudClock()
        hud.observe(0, 0, 1)
        self.assertEqual(hud.observe(6, 0, 2), [(6, True), (0, True)])
        self.assertEqual(hud.observe(6.01, 0, 2), [(6, True), (0, False)])

    def test_empty_reset_and_new_hud(self):
        hud = HudClock()
        hud.observe(0, 0, 1)
        self.assertEqual(hud.observe(7, 1, 0), [])
        self.assertEqual(hud.observe(8, 1, 1), [(8, True)])
        self.assertEqual(HudClock().observe(9, 2, 1), [(9, True)])

    def test_unexpected_count_decrease_retains_recovery(self):
        hud = HudClock()
        hud.observe(0, 0, 2)
        self.assertEqual(hud.observe(7, 0, 1), [(7, True)])

    def test_enforce_feeds_reset_into_clock_before_timestamping(self):
        data = (WORLD / "NexoDM_HudData.c").read_text(encoding="utf-8-sig")
        hud = (WORLD / "NexoDM_HUD.c").read_text(encoding="utf-8-sig")
        for signature in ("void Reset()", "protected void ClearMatchStats()"):
            method = body(data, signature)
            self.assertEqual(method.count("ClearKillFeed();"), 1)
        helper = body(data, "protected void ClearKillFeed()")
        self.assertIn("m_KillsFeed.Clear();", helper)
        self.assertIn("m_KillFeedGeneration = m_KillFeedGeneration + 1;", helper)
        self.assertIn("return m_KillFeedGeneration;", body(data, "int GetKillFeedGeneration()"))
        refresh = body(hud, "protected void UpdateKillfeed()")
        guard = re.search(
            r"int generation = data\.GetKillFeedGeneration\(\);"
            r"\s*if \(generation != m_KillFeedGenerationSeen \|\| total < m_KillSeenCount\)\s*"
            r"\{\s*m_KillFeedGenerationSeen = generation;\s*"
            r"m_KillSeenCount = 0;\s*m_KillTimes\.Clear\(\);\s*"
            r"InvalidateKillAlignment\(\);\s*\}", refresh)
        self.assertIsNotNone(guard)
        self.assertLess(guard.end(), refresh.index("m_KillTimes.Insert(m_HudTime);"))
        self.assertIn("m_HudTime - born > KILL_FEED_SECONDS", refresh)

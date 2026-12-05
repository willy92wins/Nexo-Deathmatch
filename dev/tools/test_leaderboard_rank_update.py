"""Offline equivalence model for the global leaderboard, not an engine test."""
from pathlib import Path
import random
import unittest


SOURCE = (Path(__file__).resolve().parents[2] /
          "NexoDM/scripts/3_Game/NexoDM/NexoDM_Leaderboard.c")


def selection_sort(rows):
    for i in range(len(rows)):
        best = i
        for j in range(i + 1, len(rows)):
            if rows[j][1:3] > rows[best][1:3]:
                best = j
        rows[i], rows[best] = rows[best], rows[i]


def apply_round(board, name_id, points, kills, name, fast=False):
    j = next((i for i, row in enumerate(board) if row[0] == name_id), len(board))
    new = j == len(board)
    if new:
        board.append((name_id, 0, 0, "", 0))
    _, before_p, before_k, before_name, rounds = board[j]
    board[j] = (name_id, points, kills, name or before_name, rounds + 1)
    if not fast or (not new and (points, kills) < (before_p, before_k)):
        selection_sort(board)
    elif new or (points, kills) > (before_p, before_k):
        for i in range(j):
            if board[j][1:3] > board[i][1:3]:
                board[i], board[j] = board[j], board[i]


def ids(board):
    return [row[0] for row in board]


class LeaderboardUpdateTests(unittest.TestCase):
    def test_equal_keys_repeat_historical_selection_swaps(self):
        board = [("a", 9, 2, "A", 4), ("b", 9, 2, "B", 3), ("c", 2, 0, "C", 1)]
        updated = board[:]
        apply_round(board, "c", 10, 0, "", fast=False)
        apply_round(updated, "c", 10, 0, "", fast=True)
        self.assertEqual(ids(updated), ["c", "b", "a"])
        self.assertEqual(updated, board)

    def test_existing_ties_after_each_round_not_after_batch(self):
        initial = [("a", 0, 0, "", 0), ("b", 0, 0, "", 0)]
        board = initial[:]
        for name_id in ["b", "a"]:
            apply_round(board, name_id, 1, 0, "", fast=True)
        self.assertEqual(ids(board), ["b", "a"])
        self.assertEqual(ids([(x[0], 1, 0, "", 1) for x in initial]), ["a", "b"])

    def test_signed_decrease_old_sort_and_unchanged_scores(self):
        board = [("a", (1 << 31) - 1, 4, "A", 7), ("b", 9, 4, "B", 2)]
        base = board[:]
        # Feed actual post-update values; a signed wrap is one way these can decrease.
        for change in [("a", -(1 << 31), 10, ""), ("b", 9, 4, "New")]:
            apply_round(base, *change, fast=False)
            apply_round(board, *change, fast=True)
            self.assertEqual(board, base)
        self.assertEqual(board[0], ("b", 9, 4, "New", 3))

    def test_seeded_sequences_match_every_row_after_every_update(self):
        rng = random.Random(396615)
        for _ in range(50):
            base, board = [], []
            for _ in range(64):
                change = (str(rng.randrange(16)), rng.randrange(-8, 24),
                          rng.randrange(-3, 10), rng.choice(["", "New"]))
                apply_round(base, *change, fast=False)
                apply_round(board, *change, fast=True)
                self.assertEqual(board, base, change)

    def test_model_comparisons_are_linear_for_a_single_improvement(self):
        n = 5000
        self.assertEqual(sum(range(n)), 12_497_500)
        rows = [(i, n-i, 0) for i in range(n)]
        rows[-1] = (n-1, n+1, 0)
        visits = 0
        for i in range(n-1):
            visits += 1
            if rows[-1][1:3] > rows[i][1:3]:
                rows[i], rows[-1] = rows[-1], rows[i]
        self.assertEqual(visits, 4999)
        self.assertEqual([row[0] for row in rows], [n-1, *range(n-1)])

    def test_source_has_guarded_fast_path_and_strict_fixed_index_swap(self):
        src = SOURCE.read_text(encoding="utf-8-sig")
        add = src.split("void AddRound(", 1)[1].split("int GetCount()", 1)[0]
        self.assertIn("FindEntryIndex(steamId)", add)
        self.assertIn("row.points < oldPoints", add)
        # Tie on points, fewer kills: written as nested statements (a split one-line condition
        # did not compile in DayZ).
        self.assertIn("if (row.points == oldPoints)", add)
        self.assertIn("if (row.kills < oldKills)", add)
        self.assertIn("if (!added && decreased)", add)
        self.assertEqual(add.count("SortEntries();"), 1)
        self.assertIn("RestoreRankAfterIncrease(index);", add)
        helper = src.split("void RestoreRankAfterIncrease(", 1)[1]
        helper = helper.split("protected void SortEntries()", 1)[0]
        self.assertIn("IsBetterGlobal(m_Entries.Get(index), m_Entries.Get(i))", helper)
        self.assertIn("m_Entries.Set(index, swap);", helper)

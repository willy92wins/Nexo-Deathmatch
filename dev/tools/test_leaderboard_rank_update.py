"""Offline equivalence model for the global leaderboard, not an engine test."""
import json
from pathlib import Path
import re
import tempfile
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


def accept_rows(rows, fast=False, log_rejects=True):
    """Model AcceptEntries in isolation, using non-player fixture identities."""
    accepted, logs, seen = [], [], set()
    counts = {"id_checks": 0, "rank_checks": 0, "slow_sort": False}
    ordered = True
    for row in rows:
        if row is None:
            continue
        sid, points, kills, _name, rounds = row
        reason = None
        if not sid:
            reason = "empty"
        elif min(points, kills, rounds) < 0:
            reason = "negative"
        else:
            if fast:
                counts["id_checks"] += 1
                duplicate = sid in seen
            else:
                duplicate = False
                for other in accepted:
                    counts["id_checks"] += 1
                    if other[0] == sid:
                        duplicate = True
                        break
            if duplicate:
                reason = "duplicate"
        if reason is not None:
            if log_rejects:
                logs.append((reason, sid))
            continue
        if fast and ordered and accepted:
            counts["rank_checks"] += 1
            ordered = row[1:3] <= accepted[-1][1:3]
        seen.add(sid)
        accepted.append(row)
    if not fast or not ordered:
        counts["slow_sort"] = True
        counts["rank_checks"] += len(accepted) * (len(accepted) - 1) // 2
        selection_sort(accepted)
    return accepted, logs, counts


class LeaderboardLoadTests(unittest.TestCase):
    def test_reload_preserves_rejections_first_valid_row_and_old_tie_swaps(self):
        rows = [None, ("", 1, 0, "Empty", 0), ("a", -1, 3, "Bad", 1),
                ("a", 9, 2, "First valid A", 1), ("b", 9, 2, "B", 2),
                ("b", 75, 4, "Duplicate B", 4), ("c", 30, 0, "C", 2)]
        old, old_logs, _ = accept_rows(rows)
        new, new_logs, counts = accept_rows(rows, fast=True)
        self.assertEqual((new, new_logs), (old, old_logs))
        self.assertEqual(ids(new), ["c", "b", "a"])
        self.assertEqual(new[-1][3], "First valid A")
        self.assertEqual(new_logs, [("empty", ""), ("negative", "a"), ("duplicate", "b")])
        self.assertTrue(counts["slow_sort"])
        self.assertEqual(accept_rows(rows, fast=True, log_rejects=False)[1], [])

    def test_seeded_reload_sequences_match_all_fields_and_log_order(self):
        rng = random.Random(57061)
        for _ in range(2500):
            rows = [
                None if rng.randrange(7) == 0 else
                (rng.choice(["", "a", "b", "c", "D", "d"]), rng.randrange(-1, 6),
                 rng.randrange(-1, 5), f"name-{i}", rng.randrange(-1, 5))
                for i in range(rng.randrange(20))
            ]
            self.assertEqual(accept_rows(rows)[:2], accept_rows(rows, fast=True)[:2], rows)

    def test_ordered_thousand_row_reload_operation_counts(self):
        rows = [(str(i), (999-i)//2, 0, "synthetic", 4) for i in range(1000)]
        old, _, slow = accept_rows(rows)
        new, _, fast = accept_rows(rows, fast=True)
        self.assertEqual(old, rows)
        self.assertEqual(new, rows)
        self.assertEqual(slow, {"id_checks": 499500, "rank_checks": 499500, "slow_sort": True})
        self.assertEqual(fast, {"id_checks": 1000, "rank_checks": 999, "slow_sort": False})

    def test_source_has_local_seen_index_and_strict_order_check(self):
        src = SOURCE.read_text(encoding="utf-8-sig")
        block = src.split("protected void AcceptEntries(", 1)[1].split(
            "protected void InstallRecovered(", 1)[0]
        self.assertNotIn("FindEntry(row.steamId)", block)
        self.assertIn("seen.Contains(row.steamId)", block)
        self.assertIn("seen.Insert(row.steamId, 0);", block)
        self.assertIn("IsBetterGlobal(row, previous)", block)
        self.assertRegex(block, r"if \(!ordered\)\s+SortEntries\(\);")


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

    def test_persisted_sorted_tie_retains_identity_across_two_reloads(self):
        """Python JSON/selection-sort reference, not a DayZ engine test."""
        board = [
            ("c", 30, 5, "Center", 9),
            ("b", 20, 4, "Zulu", 7),
            ("a", 20, 4, "Alpha", 6),
            ("d", 10, 1, "Delta", 3),
        ]
        names = ("steamId", "points", "kills", "name", "rounds")

        def save_and_load(path, rows):
            doc = {"entries": [dict(zip(names, row)) for row in rows]}
            path.write_text(json.dumps(doc), encoding="utf-8")
            reread = json.loads(path.read_text(encoding="utf-8"))
            loaded = [tuple(entry[key] for key in names) for entry in reread["entries"]]
            selection_sort(loaded)
            return loaded

        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "leaderboard.json"
            first = save_and_load(path, board)
            second = save_and_load(path, first)
            reversed_ties = save_and_load(path, [board[0], board[2], board[1], board[3]])
        self.assertEqual(ids(first), ["c", "b", "a", "d"])
        self.assertEqual(first, board)
        self.assertEqual(second, board)
        self.assertEqual(ids(reversed_ties), ["c", "a", "b", "d"])

    def test_persistence_source_copies_in_order_and_compares_exact_ties_strictly(self):
        """Static source contracts for the two copies and load-time sort."""
        src = SOURCE.read_text(encoding="utf-8-sig")
        save = src.split("bool SaveSafe()", 1)[1].split("protected void EnsureLoaded()", 1)[0]
        self.assertRegex(
            save, r"for\s*\(index\s*=\s*0;\s*index\s*<\s*m_Entries\.Count\(\);"
            r"\s*index\s*=\s*index\s*\+\s*1\)\s*"
            r"document\.entries\.Insert\(m_Entries\.Get\(index\)\);"
        )
        self.assertLess(save.index("document.entries.Insert("), save.index(".SaveFile("))
        take = src.split("protected bool TryTakeFile(", 1)[1].split("protected void AcceptEntries(", 1)[0]
        self.assertIn("AcceptEntries(document, logRejects);", take)
        accept = src.split("protected void AcceptEntries(", 1)[1].split("protected void InstallRecovered(", 1)[0]
        self.assertRegex(
            accept, r"for\s*\(index\s*=\s*0;\s*index\s*<\s*document\.entries\.Count\(\);"
            r"\s*index\s*=\s*index\s*\+\s*1\)\s*\{\s*"
            r"NexoDM_LeaderboardEntry row\s*=\s*document\.entries\.Get\(index\);"
        )
        self.assertRegex(accept, r"m_Entries\.Insert\(row\);\s*\}\s*(?://[^\n]*\n\s*)?if \(!ordered\)\s+SortEntries\(\);")
        sort = src.split("protected void SortEntries()", 1)[1].split("protected bool IsBetterGlobal(", 1)[0]
        self.assertIn("if (IsBetterGlobal(m_Entries.Get(b), m_Entries.Get(best)))", sort)
        compare = src.split("protected bool IsBetterGlobal(", 1)[1].split("protected void LogBoard(", 1)[0]
        compare = re.sub(r"(?m)//[^\n]*", "", compare)
        self.assertRegex(
            compare, r"if\s*\(candidate\.points\s*!=\s*current\.points\)\s*"
            r"return\s+candidate\.points\s*>\s*current\.points;\s*"
            r"if\s*\(candidate\.kills\s*!=\s*current\.kills\)\s*"
            r"return\s+candidate\.kills\s*>\s*current\.kills;\s*return\s+false;\s*\}\s*\Z"
        )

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

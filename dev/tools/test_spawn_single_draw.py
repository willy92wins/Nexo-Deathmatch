"""Offline contract: one spawn draw per birth, and a random pick among tied points.

Live server log 2026-12-08, start of round 2 with 10 players: OnClientPrepareEvent drew a spawn for
each player ("fresh char forced") and OnClientNewEvent drew a second one. The first draws blocked 9
of the 10 points as recent spawns nobody stood on, so the real draws found every point at 0 m and the
fallback took the first point of the list: 8 players were born at point 0.

Fix: the prepare draw is reserved for that SteamID and OnClientNewEvent reuses it; when no point
passes the draw, the pick is random among the points farthest from everybody that were handed out
the fewest times.

Not an engine test: a Python model of the round-start sequence plus source checks on the Enforce code.
"""
from collections import Counter
from pathlib import Path
import random
import re
import unittest


ROOT = Path(__file__).resolve().parents[2]
ROUND_MANAGER = ROOT / "NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c"
MISSION_SERVER = ROOT / "NexoDM/scripts/5_Mission/NexoDM/NexoDM_MissionServer.c"

FAR_FRACTION = 0.75
SAFE_M = 40.0
NO_BLOCKER_SQ = 999999999.0

# Ten points spread over a 200 m arena, like the test maps (10-15 points, 130-210 m).
POINTS = [(0, 0), (60, 10), (120, 0), (180, 15), (20, 70), (90, 80), (160, 70), (30, 150), (100, 160), (170, 140)]


def read(path):
    return path.read_text(encoding="utf-8-sig")


def body(src, signature):
    after = src.split(signature, 1)[1]
    return after.split("\n    }\n", 1)[0]


class Drawer:
    """Model of PickRandomSpawn with the recent-spawn memory (everyone is dead at round start)."""

    def __init__(self, points, tie_random, seed):
        self.points = points
        self.tie_random = tie_random
        self.rng = random.Random(seed)
        self.recent = []
        self.last_used = -1

    def pick(self):
        def nearest_sq(p):
            if not self.recent:
                return NO_BLOCKER_SQ
            return min((p[0] - b[0]) ** 2 + (p[1] - b[1]) ** 2 for b in self.recent)

        dist_sq = [nearest_sq(p) for p in self.points]
        best_sq = max(dist_sq)
        best = dist_sq.index(best_sq)
        far_sq = max(best_sq * FAR_FRACTION * FAR_FRACTION, SAFE_M * SAFE_M)
        free = [i for i in range(len(self.points)) if i != self.last_used and dist_sq[i] >= far_sq]
        if free:
            chosen = self.rng.choice(free)
        elif self.tie_random:
            tied = [i for i in range(len(self.points)) if dist_sq[i] >= best_sq]
            # Among those, the points handed out the fewest times (blockers within 1 m).
            on_point = {i: sum(1 for b in self.recent if (self.points[i][0] - b[0]) ** 2 + (self.points[i][1] - b[1]) ** 2 < 1.0) for i in tied}
            fewest = min(on_point.values())
            tied = [i for i in tied if on_point[i] == fewest]
            if len(tied) > 1 and self.last_used in tied:
                tied.remove(self.last_used)
            chosen = self.rng.choice(tied)
        else:
            chosen = best
        self.last_used = chosen
        self.recent.append(self.points[chosen])
        return chosen


def round_start(players, double_draw, tie_random, seed=7):
    """Births in the order the log shows: every prepare first, then every new-character event."""
    drawer = Drawer(POINTS, tie_random, seed)
    reserved = [drawer.pick() for _ in range(players)]
    if not double_draw:
        return reserved
    return [drawer.pick() for _ in range(players)]


class RoundStartModelTests(unittest.TestCase):
    def test_old_flow_reproduces_the_log(self):
        born = round_start(10, double_draw=True, tie_random=False)
        # The log: the real draws after the 10 prepare draws all landed on point 0.
        self.assertGreaterEqual(Counter(born)[0], 8)

    def test_one_draw_per_birth_spreads_ten_players_over_ten_points(self):
        for seed in range(20):
            born = round_start(10, double_draw=False, tie_random=True, seed=seed)
            self.assertEqual(len(set(born)), 10, seed)

    def test_more_players_than_points_share_evenly(self):
        for seed in range(20):
            born = round_start(16, double_draw=False, tie_random=True, seed=seed)
            self.assertLessEqual(max(Counter(born).values()), 2, seed)

    def test_twenty_players_two_per_point(self):
        for seed in range(20):
            born = round_start(20, double_draw=False, tie_random=True, seed=seed)
            self.assertEqual(max(Counter(born).values()), 2, seed)

    def test_tie_break_alone_already_avoids_the_pile_up(self):
        for seed in range(20):
            born = round_start(10, double_draw=True, tie_random=True, seed=seed)
            self.assertLessEqual(max(Counter(born).values()), 3, seed)


class SingleDrawSourceTests(unittest.TestCase):
    def setUp(self):
        self.rm = read(ROUND_MANAGER)
        self.ms = read(MISSION_SERVER)

    def test_prepare_reserves_and_new_reuses(self):
        prepare = body(self.ms, "override void OnClientPrepareEvent(")
        self.assertIn("ResolveParticipantBirthSpawn(steamId, spawn, true)", prepare)
        new = body(self.ms, "override PlayerBase OnClientNewEvent(")
        self.assertIn("ResolveParticipantBirthSpawn(identity.GetPlainId(), ggSpawn))", new)

    def test_resolve_draws_once(self):
        resolve = body(self.rm, "bool ResolveParticipantBirthSpawn(string steamId, out vector spawn, bool reserve = false)")
        reserve = resolve.index("if (reserve)")
        self.assertLess(reserve, resolve.index("ReserveBirthSpawn(steamId, spawn);"))
        take = resolve.index("if (TakeBirthSpawn(steamId, spawn))")
        self.assertLess(take, resolve.rindex("spawn = PickRandomSpawn();"))
        self.assertEqual(resolve.count("PickRandomSpawn()"), 2)

    def test_reservation_outlives_a_slow_client(self):
        # DayZDiag 2026-12-08 19:12: prepare at :09.897, new-character event at :26.514 (16.6 s).
        consts = read(ROOT / "NexoDM/scripts/3_Game/NexoDM/NexoDM_Constants.c")
        match = re.search(r"static const int BIRTH_SPAWN_RESERVE_MS = (\d+);", consts)
        self.assertIsNotNone(match)
        self.assertGreater(int(match.group(1)), 16600)
        take = body(self.rm, "protected bool TakeBirthSpawn(string steamId, out vector spawn)")
        self.assertIn("m_BirthSpawnPos.Remove(steamId);", take)
        self.assertIn("if (ageMs > NexoDM_Constants.BIRTH_SPAWN_RESERVE_MS)", take)
        self.assertNotIn("SPAWN_RECENT_MS", take)
        self.assertLess(take.index("m_BirthSpawnPos.Remove(steamId);"), take.index("spawn = reserved;"))
        # The real birth blocks the point again for SPAWN_RECENT_MS.
        self.assertLess(take.index("spawn = reserved;"), take.index("RememberSpawn(game, reserved);"))

    def test_pending_reservations_block_other_draws(self):
        collect = body(self.rm, "protected void CollectSpawnBlockers(DayZGame game, PlayerBase ignorePlayer, array<vector> blockers)")
        reserve = collect.split("m_BirthSpawnPos.Count()", 1)[1]
        # Younger ones are already recent spawns: not counted twice.
        self.assertIn("if (reserveAgeMs <= NexoDM_Constants.SPAWN_RECENT_MS)\n                continue;", reserve)
        self.assertIn("if (reserveAgeMs > NexoDM_Constants.BIRTH_SPAWN_RESERVE_MS)\n                continue;", reserve)
        self.assertIn("blockers.Insert(m_BirthSpawnPos.GetElement(reserveIndex));", reserve)

    def test_reservations_cleared_between_rounds(self):
        begin = body(self.rm, "void BeginRound()")
        self.assertIn("ClearBirthSpawnReservations();", begin)
        end = body(self.rm, "void EndRound(string reason, string winnerSteamId)")
        self.assertIn("ClearBirthSpawnReservations();", end)

    def test_free_draw_uses_ordered_indices_and_same_snapshot_score(self):
        pick = body(self.rm, "protected vector PickRandomSpawn(PlayerBase ignorePlayer = null)")
        expected = (
            "if (flatIndex == m_SpawnRoundRobinIdx)",
            "if (allDistSq.Get(flatIndex) < farSq)",
            "freeFlat.Insert(flatIndex);",
            "int freeChoice = Math.RandomInt(0, freeFlat.Count());",
            "pickedFlat = freeFlat.Get(freeChoice);",
            "base = allPoints.Get(pickedFlat);",
            "pickedDistSq = allDistSq.Get(pickedFlat);",
        )
        offsets = [pick.index(line) for line in expected]
        self.assertEqual(offsets, sorted(offsets))
        self.assertEqual(pick.count("NearestBlockerDistSq("), 1)
        self.assertIn('spawnMsg + " far=" + freeFlat.Count().ToString()', pick)
        self.assertNotIn("freePoints", pick)

    def test_fallback_is_random_among_the_farthest(self):
        pick = body(self.rm, "protected vector PickRandomSpawn(PlayerBase ignorePlayer = null)")
        fallback = pick.split("else\n        {", 1)[1]
        self.assertIn("if (allDistSq.Get(flatIndex) < bestDistSq)", fallback)
        self.assertIn("int onPoint = CountBlockersOnPoint(allPoints.Get(flatIndex), blockers);", fallback)
        self.assertIn("if (onPoint > fewestOnPoint)", fallback)
        self.assertIn("Math.RandomInt(0, tiedFlat.Count())", fallback)
        self.assertIn("base = allPoints.Get(pickedFlat);", fallback)


if __name__ == "__main__":
    unittest.main()

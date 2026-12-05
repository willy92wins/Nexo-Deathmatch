"""Offline contract: lootable corpses and the spawn distance floor.

Corpses: a death in an ACTIVE round keeps its weapons, mags and ammo until the body is deleted
(CORPSE_LOOT_SECONDS); EndRound strips the corpses still lying there; any other death is stripped
at once, as before.
Spawns: the draw never takes a point closer than SPAWN_SAFE_DISTANCE_M to a living player or recent
spawn while some point is that far; otherwise the farthest point.

Not an engine test: a Python model of the spawn draw plus source-order checks on the Enforce code.
"""
from pathlib import Path
import math
import re
import unittest


ROOT = Path(__file__).resolve().parents[2]
ROUND_MANAGER = ROOT / "NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c"
CONSTANTS = ROOT / "NexoDM/scripts/3_Game/NexoDM/NexoDM_Constants.c"

FAR_FRACTION = 0.75
SAFE_M = 40.0


def read(path):
    return path.read_text(encoding="utf-8-sig")


def body(src, signature):
    after = src.split(signature, 1)[1]
    return after.split("\n    }\n", 1)[0]


# Model of PickRandomSpawn: the draw set, and the point used when the draw set is empty.
def draw(points, blockers, last_used=-1):
    def nearest_sq(p):
        if not blockers:
            return 999999999.0
        return min((p[0] - b[0]) ** 2 + (p[1] - b[1]) ** 2 for b in blockers)

    dist_sq = [nearest_sq(p) for p in points]
    best = max(range(len(points)), key=lambda i: dist_sq[i])
    far_sq = dist_sq[best] * FAR_FRACTION * FAR_FRACTION
    far_sq = max(far_sq, SAFE_M * SAFE_M)
    free = [i for i in range(len(points)) if i != last_used and dist_sq[i] >= far_sq]
    return free, best


class SpawnDrawModelTests(unittest.TestCase):
    def test_no_drawn_point_is_closer_than_the_floor(self):
        # Best point 60 m away: the 75 % rule alone would accept 45 m; the floor keeps that, and
        # rejects the 30 m point.
        points = [(0, 0), (0, 30), (0, 45), (0, 60)]
        blockers = [(0, 0.0)]
        free, _ = draw(points, blockers)
        self.assertEqual(free, [2, 3])

    def test_floor_beats_the_fraction_when_the_best_is_close(self):
        # Best point 50 m away: 75 % would accept 37.5 m; the floor rejects it.
        points = [(0, 38), (0, 50)]
        free, _ = draw(points, [(0, 0)])
        self.assertEqual(free, [1])

    def test_nothing_that_far_uses_the_farthest_point(self):
        points = [(0, 10), (0, 25), (0, 35)]
        free, best = draw(points, [(0, 0)])
        self.assertEqual(free, [])
        self.assertEqual(best, 2)

    def test_nobody_alive_draws_over_the_whole_map(self):
        points = [(0, 0), (0, 5), (0, 10)]
        free, _ = draw(points, [])
        self.assertEqual(free, [0, 1, 2])
        self.assertTrue(math.isfinite(SAFE_M))


class SpawnSourceContractTests(unittest.TestCase):
    def setUp(self):
        self.src = read(ROUND_MANAGER)
        self.consts = read(CONSTANTS)

    def test_constant_value(self):
        self.assertRegex(self.consts, r"static const float SPAWN_SAFE_DISTANCE_M = 40\.0;")

    def test_floor_applied_before_the_draw(self):
        pick = body(self.src, "protected vector PickRandomSpawn(PlayerBase ignorePlayer = null)")
        far = pick.index("float farSq = bestDistSq")
        floor = pick.index("if (farSq < safeSq)")
        loop = pick.index("if (allDistSq.Get(flatIndex) < farSq)")
        self.assertLess(far, floor)
        self.assertLess(floor, loop)
        self.assertIn("NexoDM_Constants.SPAWN_SAFE_DISTANCE_M * NexoDM_Constants.SPAWN_SAFE_DISTANCE_M", pick)


class LootableCorpseSourceContractTests(unittest.TestCase):
    def setUp(self):
        self.src = read(ROUND_MANAGER)
        self.consts = read(CONSTANTS)

    def test_constant_value(self):
        self.assertRegex(self.consts, r"static const int CORPSE_LOOT_SECONDS = 30;")

    def test_only_a_non_lootable_corpse_is_stripped_at_death(self):
        sched = body(self.src, "protected void ScheduleCorpseAntiLoot(PlayerBase victim, bool lootable)")
        branch = sched.index("if (lootable)")
        other = sched.index("else", branch)
        self.assertLess(sched.index("TrackLootableCorpse(victim);"), other)
        self.assertLess(sched.index("holdSeconds = NexoDM_Constants.CORPSE_LOOT_SECONDS;"), other)
        # #89: the strip waits 1 s, never in the death tick.
        self.assertGreater(sched.index("CallLater(WipeCorpseWeapons, 1000, false, victim);"), other)
        self.assertGreater(sched.index("CallLater(CleanupDeathSite, 2000"), other)
        self.assertNotIn("WipeWeaponsOnly(", sched)
        self.assertEqual(sched.count("CallLater(WipeCorpseWeapons"), 1)
        # Body deletion still waits for the killer camera.
        self.assertIn("m_Config.GetRespawnDelay() + 5", sched)
        self.assertIn("CallLater(CleanupDeathFinal, delayMs", sched)

    def test_callers_pass_the_round_state(self):
        calls = re.findall(r"ScheduleCorpseAntiLoot\((\w+), (\w+)\);", self.src)
        self.assertEqual(sorted(c[1] for c in calls), ["corpseLootable", "resetCorpseLootable"])
        self.assertIn("bool resetCorpseLootable = false;", self.src)
        lootable = self.src.index("bool corpseLootable = false;")
        active = self.src.index("if (m_State == NexoDM_State.ACTIVE)\n            corpseLootable = true;")
        self.assertLess(lootable, active)
        # The round-ending kill schedules its corpse before EndRound strips the lootable ones.
        call = self.src.index("ScheduleCorpseAntiLoot(victim, corpseLootable);")
        self.assertLess(call, self.src.index("EndRound(killsReason, winningKillerId);", call))

    def test_end_round_strips_lootable_corpses(self):
        wipe = self.src.index("WipeWeaponsOnly(wipePlayer);")
        strip = self.src.index("StripLootableCorpses();")
        roles = self.src.index("// Drop the synced participant role")
        self.assertLess(wipe, strip)
        self.assertLess(strip, roles)
        strip_body = body(self.src, "protected void StripLootableCorpses()")
        # The round-ending kill strips its own corpse here, in its death tick: 1 s delay as in #89.
        self.assertIn("CallLater(WipeCorpseWeapons, 1000, false, corpse);", strip_body)
        self.assertIn("CallLater(CleanupDeathSite, 2000, false, corpsePos);", strip_body)
        self.assertNotIn("WipeWeaponsOnly(", strip_body)
        self.assertIn("m_LootableCorpses.Clear();", strip_body)

    def test_deleted_corpse_leaves_the_list(self):
        final = body(self.src, "void CleanupDeathFinal(PlayerBase corpse, vector deathPos)")
        self.assertLess(final.index("ForgetLootableCorpse(corpse);"),
                        final.index("DeleteWeaponLoadoutEntityTree(corpse, game);"))


if __name__ == "__main__":
    unittest.main()

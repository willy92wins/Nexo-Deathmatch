"""Offline contract for the server's advertised vote prefix (not a DayZ run)."""
from pathlib import Path
import unittest


SOURCE = (
    Path(__file__).resolve().parents[2]
    / "NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c"
)


def prefix_matches(advertised, current):
    if not advertised or current is None or len(current) < len(advertised):
        return False
    seen = set()
    for before, after in zip(advertised, current):
        if before is None or before in seen or before != after:
            return False
        seen.add(before)
    return True


def method(source, name):
    start = source.index(" " + name + "(")
    start = source.index("{", start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


class MapVoteReloadContractTests(unittest.TestCase):
    def setUp(self):
        self.a = ("North", "ChernarusPlus", 1, 2, 75, 85)
        self.b = ("South", "ChernarusPlus", 5, 6, 90, 75)

    def test_equal_length_reorder_does_not_reinterpret_an_index(self):
        self.assertFalse(prefix_matches([self.a, self.b], [self.b, self.a]))

    def test_same_name_changed_view_or_world_is_stale(self):
        for field in range(1, len(self.b)):
            changed = list(self.b)
            changed[field] = "Livonia" if field == 1 else changed[field] + 1
            with self.subTest(field=field):
                self.assertFalse(prefix_matches([self.a, self.b],
                                                [self.a, tuple(changed)]))

    def test_unchanged_prefix_still_allows_late_resend(self):
        self.assertTrue(prefix_matches([self.a, self.b], [self.a, self.b]))
        self.assertTrue(prefix_matches([self.a], [self.a, self.b]))

    def test_rejected_reload_with_cleared_or_partial_cache(self):
        for live_maps in (None, [], [self.a], [self.a, None]):
            with self.subTest(live_maps=live_maps):
                self.assertFalse(prefix_matches([self.a, self.b], live_maps))

    def test_duplicate_advertised_slots_are_ambiguous(self):
        self.assertFalse(prefix_matches([self.a, self.a], [self.a, self.a]))

    def test_both_server_read_paths_guard_before_using_slots(self):
        source = SOURCE.read_text(encoding="utf-8")
        resend = method(source, "void SendMapVoteIfOpen")
        apply = method(source, "void ApplyMapVoteResult")
        opening = method(source, "void OpenMapVote")
        self.assertLess(resend.index("if (!VoteSlotsMatch(lateMaps))"),
                        resend.index("SendMapVoteOptionsTo"))
        self.assertLess(apply.index("if (!VoteSlotsMatch(validMaps))"),
                        apply.index("PickVotedMapIndex"))
        self.assertLess(apply.index("PickVotedMapIndex"),
                        apply.index("m_VoteSlots = null;"))
        self.assertLess(opening.index("m_VoteSlots.Insert(entry)"),
                        opening.index("SendMapVoteOptionsTo"))
        self.assertLess(opening.index("if (!VoteSlotsMatch(validMaps))"),
                        opening.index("SendMapVoteOptionsTo"))
        display = method(source, "bool MatchesDisplay")
        for field in ("Name", "ViewX", "ViewZ", "ViewHalfX", "ViewHalfZ"):
            self.assertIn(f"if ({field} !=", display)
        self.assertNotIn("WorldName", display)
        matcher = method(source, "bool MatchesArena")
        for field in ("WorldName", "SpawnRadius", "ZoneRadius", "ZoneX", "ZoneZ"):
            self.assertIn(f"if ({field} !=", matcher)
        for axis in range(3):
            self.assertIn(f"if (frozenPoint[{axis}] != livePoint[{axis}])", matcher)
        snapshot = method(source, "void NexoDM_VoteSlot")
        self.assertIn("frozen.Points.Insert(group.Points.Get(pointIndex))", snapshot)
        self.assertNotIn("SpawnGroups = mapOption.SpawnGroups", snapshot)
        gate = method(source, "bool VoteSlotsMatch")
        self.assertIn("candidate < maps.Count()", gate)
        self.assertIn("announced.MatchesDisplay(maps.Get(candidate))", gate)
        self.assertIn("announced.MatchesArena(mapOption)", gate)
        for part in (display, matcher, snapshot, gate):
            self.assertNotIn("&&", part)

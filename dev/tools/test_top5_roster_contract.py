"""Offline recipient contract for the Top 5 roster snapshot, not an engine test."""
from pathlib import Path
import unittest


SOURCE = (Path(__file__).resolve().parents[2] /
          "NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c")


def old_recipients(entries, roster):
    result = []
    calls = visits = 0
    for target, role in entries:
        if role != "participant" or not target:
            continue
        calls += 1
        for row in roster:
            visits += 1
            if row and row[0] == target:
                result.append(row[1])
                break
    return result, calls, visits


def snapshot_recipients(entries, roster, changed=True, current=None):
    if not changed:
        return [], 0, 0
    index = {}
    for row in roster:
        if row and row[0]:
            index.setdefault(row[0], row[1])
    result = []
    for target, role in entries:
        player = index.get(target) if role == "participant" else None
        if player is not None and (current is None or current.get(player) == target):
            result.append(player)
    return result, 1, len(roster)


class Top5RosterTests(unittest.TestCase):
    def test_existing_recipient_order_and_first_match(self):
        entries = [("B", "participant"), ("observer", "observer"),
                   ("A", "participant"), ("missing", "participant"),
                   ("", "participant"), ("a", "participant")]
        roster = [None, ("A", "first"), ("A", "duplicate"), ("", "placeholder"),
                  ("observer", "spectator"), ("B", "second"), ("a", "case-sensitive")]
        self.assertEqual(old_recipients(entries, roster)[0], ["second", "first", "case-sensitive"])
        self.assertEqual(snapshot_recipients(entries, roster)[0],
                         ["second", "first", "case-sensitive"])

    def test_new_roster_for_next_send_and_no_stale_recipient(self):
        entries = [("A", "participant"), ("B", "participant")]
        self.assertEqual(snapshot_recipients(entries, [("A", "old"), ("B", "one")])[0],
                         ["old", "one"])
        self.assertEqual(snapshot_recipients(entries, [("A", "new")])[0], ["new"])
        self.assertEqual(snapshot_recipients(entries, [("A", "old"), ("B", "one")],
                                             current={"old": "C", "one": "B"})[0], ["one"])

    def test_forty_recipients_one_roster_query_and_no_query_if_unchanged(self):
        ids = [str(n) for n in range(40)]
        entries = [(id_, "participant") for id_ in ids]
        roster = [(id_, id_) for id_ in reversed(ids)]
        self.assertEqual(old_recipients(entries, roster), (ids, 40, 820))
        self.assertEqual(snapshot_recipients(entries, roster), (ids, 1, 40))
        self.assertEqual(snapshot_recipients(entries, roster, changed=False), ([], 0, 0))

    def test_single_live_roster_is_built_after_unchanged_guard(self):
        src = SOURCE.read_text(encoding="utf-8-sig")
        relevant = src.split("protected void BroadcastHudTop5()", 1)[1]
        relevant = relevant.split("protected void SendHudTop5To(", 1)[0]
        self.assertNotIn("FindPlayerBySteamId", relevant)
        self.assertEqual(relevant.count("game.GetPlayers(players);"), 1)
        self.assertEqual(relevant.count("BuildParticipantRosterByIdentity(game);"), 1)
        self.assertLess(relevant.index("if (HudTop5Unchanged("),
                        relevant.index("BuildParticipantRosterByIdentity(game);"))
        self.assertLess(relevant.index("identity.GetPlainId() != entry.steamId"),
                        relevant.index("SendRankedHudTop5To(player, identity, ranked, rowCount)"))

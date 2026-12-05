"""Offline typed-payload/rank-call reference; does not execute Enforce or ScriptRPC."""
import unittest
from dataclasses import dataclass, replace


@dataclass(frozen=True)
class Entry:
    steam: str
    name: str
    points: int
    kills: int = 0
    deaths: int = 0
    assists: int = 0
    last: int = 1
    online: bool = True
    participant: bool = True


class Reference:
    def __init__(self, reuse):
        self.reuse = reuse
        self.sort_calls = 0
        self.remembered = None

    def ranked(self, entries):
        self.sort_calls += 1
        rows = [e for e in entries if e.online and e.participant]
        def key(e):
            return -e.points, e.deaths, e.last == 0, e.last
        # Match the existing selection sort, including swaps on exact ties.
        for start in range(len(rows)):
            best = min(range(start, len(rows)), key=lambda i: key(rows[i]))
            rows[start], rows[best] = rows[best], rows[start]
        return rows[:5]

    @staticmethod
    def payload(rows, receiver):
        return (len(rows), *(tuple((e.name or "?", e.points, e.kills,
                                   e.deaths, e.assists, e.steam == receiver))
                             for e in rows))

    def direct(self, entries, receiver):
        if receiver is None:
            return None
        return self.payload(self.ranked(entries), receiver)

    def push(self, entries):
        ranked = self.ranked(entries)
        if self.remembered == ranked:
            return {}
        self.remembered = ranked
        return {
            e.steam: self.payload(ranked, e.steam) if self.reuse
            else self.direct(entries, e.steam)
            for e in entries if e.participant and e.online
        }


class HudTop5ReferenceTests(unittest.TestCase):
    def test_all_live_receive_same_content_with_single_sort(self):
        entries = [Entry(str(i), str(i), 100-i) for i in range(40)]
        old, new = Reference(False), Reference(True)
        self.assertEqual(old.push(entries), new.push(entries))
        self.assertEqual((old.sort_calls, new.sort_calls), (41, 1))

    def test_literal_ties_disconnect_and_receiver_marker(self):
        entries = [
            Entry("a", "Alpha", 2),
            Entry("b", "Beta", 7, deaths=1, last=3),
            Entry("c", "", 7, deaths=1, last=3),
            Entry("d", "Delta", 7, deaths=1, last=0),
            Entry("e", "Echo", 7, deaths=1, last=1),
            Entry("z", "Offline", 200, online=False),
            Entry("s", "Spectator", 300, participant=False),
        ]
        old, new = Reference(False), Reference(True)
        packets = new.push(entries)
        self.assertEqual(packets, old.push(entries))
        self.assertEqual(set(packets), {"a", "b", "c", "d", "e"})
        self.assertEqual(packets["c"], (5,
            ("Echo", 7, 0, 1, 0, False),
            ("Beta", 7, 0, 1, 0, False),
            ("?", 7, 0, 1, 0, True),
            ("Delta", 7, 0, 1, 0, False),
            ("Alpha", 2, 0, 0, 0, False),
        ))
        self.assertEqual(new.push(entries), {})
        changed = [replace(e, points=500) if e.steam == "b" else e for e in entries]
        self.assertEqual(new.direct(changed, "b")[1], ("Beta", 500, 0, 1, 0, True))
        self.assertIsNone(new.direct(changed, None))

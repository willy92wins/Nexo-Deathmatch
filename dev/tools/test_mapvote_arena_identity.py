"""Offline fixtures for ambiguous and changed vote slots; not an engine test."""
from dataclasses import dataclass, replace
import unittest

@dataclass(frozen=True)
class Arena:
    name: str
    groups: tuple
    world: str = 'chernarusplus'
    spawn_radius: float = 10
    zone: tuple = (120, 120, 80)

def display(a):
    # NexoDM_Config.GetVoteView at eee6755, for these non-empty groups.
    points = [p for _, group in a.groups for p in group]
    xs, zs = [p[0] for p in points], [p[2] for p in points]
    def frame(axis):
        lo, hi = min(axis), max(axis)
        return (lo + hi) * 0.5, max(75.0, (hi - lo) * 0.5 * 1.25 + a.spawn_radius + 30.0)
    cx, hx = frame(xs)
    cz, hz = frame(zs)
    return (a.name, a.world, cx, cz, hx, hz)

def old(opened, current):
    announced = [display(a) for a in opened[:8]]
    return bool(announced) and len(announced) == len(set(announced)) and announced == [display(a) for a in current[:len(announced)]]

def oracle(opened, current):
    # This models a fail-closed identity contract. Values are immutable snapshots.
    announced = opened[:8]
    if not old(opened, current) or current[:len(announced)] != announced:
        return False
    keys = [display(a) for a in announced]
    return all(sum(display(a) == key for a in seq) == 1 for seq in (opened, current) for key in keys)

A = Arena('Sawmill', (('north', ((100, 8, 100), (121, 8, 118), (140, 8, 140))),))
FILL = tuple(replace(A, name=f'Arena {i}') for i in range(7))
FIRST = (A,) + FILL
OTHER = replace(A, name='Unrelated')
SUBSTITUTE = replace(A, groups=(('north', ((100, 8, 100), (123, 8, 119), (140, 8, 140))),))

class VoteIdentity(unittest.TestCase):
    def test_real_framing_keeps_interior_point_and_clamped_radius_invisible(self):
        self.assertEqual(display(A), ("Sawmill", "chernarusplus", 120.0, 120.0, 75.0, 75.0))
        self.assertEqual(display(A), display(SUBSTITUTE))
        self.assertEqual(display(A), display(replace(A, spawn_radius=11)))
        self.assertNotEqual(display(A), display(replace(A, spawn_radius=30)))

    def test_requirements(self):
        for label, opened, current, previous, expected in (
            ('old ambiguity off-list before reorder', FIRST + (SUBSTITUTE,), (SUBSTITUTE,) + FILL, True, False),
            ('unique interior spawn replaced', FIRST, (SUBSTITUTE,) + FILL, True, False),
            ('group name changed', FIRST, (replace(A, groups=(('south', A.groups[0][1]),)),) + FILL, True, False),
            ('spawn radius changed', FIRST, (replace(A, spawn_radius=11),) + FILL, True, False),
            ('zone changed with same framing', FIRST, (replace(A, zone=(120, 120, 81)),) + FILL, True, False),
            ('new ambiguity off-list', FIRST, FIRST + (SUBSTITUTE,), True, False),
            ('unrelated append', FIRST, FIRST + (OTHER,), True, True),
            ('unchanged but re-parsed', FIRST, tuple(replace(a) for a in FIRST), True, True),
            ('reordered visible', FIRST, tuple(reversed(FIRST)), False, False),
        ):
            with self.subTest(label=label):
                self.assertEqual(old(opened, current), previous)
                self.assertEqual(oracle(opened, current), expected)

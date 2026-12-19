"""Offline endpoint/call model, not an Enforce or terrain simulation."""
import math
from pathlib import Path
import struct
import unittest

WALL = Path(__file__).resolve().parents[2] / "NexoDM/scripts/4_World/NexoDM/NexoDM_ZoneWall.c"


def f32(n):
    return struct.unpack("<f", struct.pack("<f", n))[0]


def samples(cx, cz, radius, height, reuse):
    cx, cz, radius = map(f32, (cx, cz, radius))
    turn = f32(2 * math.pi)
    count = max(8, math.ceil(f32(f32(turn * radius) / 20)))
    step = f32(turn / count)
    calls = []

    def point(index):
        a = f32(step * index)
        x = f32(cx + f32(radius * f32(math.cos(a))))
        z = f32(cz + f32(radius * f32(math.sin(a))))
        calls.append((x, z))
        return x, f32(height(x, z)), z

    chords = []
    left = point(0) if reuse else None
    for i in range(count):
        if not reuse:
            left = point(i)
        right = point(i + 1)
        low = min(left[1], right[1])
        mid_x = f32(f32(left[0] + right[0]) * 0.5)
        mid_z = f32(f32(left[2] + right[2]) * 0.5)
        chords.append((left, right, mid_x, mid_z, low))
        left = right
    return chords, calls


class ZoneWallEndpoints(unittest.TestCase):
    def test_float32_model_and_call_order(self):
        for cx, cz in [(0, 0), (4110, 6127), (-81, 92)]:
            for radius in (1, 25.46, 25.47, 100, 200, 501.9):
                for height in (lambda x, z: 17, lambda x, z: x*.03 - z*.1):
                    with self.subTest(center=(cx, cz), radius=radius):
                        old, old_calls = samples(cx, cz, radius, height, False)
                        new, new_calls = samples(cx, cz, radius, height, True)
                        self.assertEqual(new, old)
                        self.assertEqual(new_calls, old_calls[:1] + old_calls[1::2])
                        self.assertEqual(len(old_calls), 2 * len(old))
                        self.assertEqual(len(new_calls), len(new) + 1)

    def test_final_endpoint_is_calculated(self):
        old, calls = samples(0, 0, 200, lambda x,z: 0, False)
        new, new_calls = samples(0, 0, 200, lambda x,z: 0, True)
        self.assertNotEqual(calls[-1], calls[0])
        self.assertEqual(new_calls[-1], calls[-1])
        self.assertEqual(new[-1], old[-1])

    def test_source_single_surface_sample_per_chord(self):
        text = WALL.read_text(encoding="utf-8")
        build = text.split("protected void Build()", 1)[1].split("protected void AddCollider", 1)[0]
        before, loop = build.split("for (index", 1)
        self.assertEqual(before.count("game.SurfaceY("), 1)
        self.assertEqual(loop.count("game.SurfaceY("), 1)
        self.assertIn("step * (index + 1)", loop)
        self.assertIn("#endif\n\n            x0 = x1;\n            z0 = z1;\n            y0 = y1;", loop)


if __name__ == "__main__":
    unittest.main()

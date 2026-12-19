"""Offline row placement parity; DayZ lifecycle and layout still need a native smoke."""
from pathlib import Path
import unittest

SOURCE = (Path(__file__).resolve().parents[2] /
          "NexoDM/scripts/5_Mission/NexoDM/NexoDM_MapVote.c")


def geometry(index, compact):
    pitch, row_h, width, height = (44.5, 44., 64., 36.) if compact else (60., 56., 80., 44.)
    return (0., (79. + pitch * index) / 472., 1., row_h / 472.,
            16. / 460., ((row_h - height) * .5) / row_h, width / 460., height / row_h)


class LayoutModel:
    def __init__(self, cached):
        self.cached = cached
        self.mode = [None] * 8
        self.values = [None] * 8
        self.serial = None

    def frame(self, count, serial, *, reopen=False, maps=True):
        if reopen or serial != self.serial:
            self.mode = [None] * 8
        self.serial = serial
        compact = count > 6
        writes = 0
        for row in range(8):
            if row >= count:
                self.mode[row] = None
                continue
            if self.cached and self.mode[row] == compact:
                continue
            self.values[row] = geometry(row, compact)[:8 if maps else 4]
            self.mode[row] = compact
            writes += 4 if maps else 2
        return tuple(self.values[:count]), writes


class RowGeometryTests(unittest.TestCase):
    def test_stable_frames_match_with_fewer_setters(self):
        for maps in (True, False):
            with self.subTest(maps=maps):
                baseline, candidate = LayoutModel(False), LayoutModel(True)
                previous = proposed = 0
                for _ in range(60):
                    old, a = baseline.frame(8, 1, maps=maps)
                    new, b = candidate.frame(8, 1, maps=maps)
                    self.assertEqual(old, new)
                    previous += a
                    proposed += b
                setters = 32 if maps else 16
                self.assertEqual((previous, proposed), (60 * setters, setters))

    def test_layout_boundary_serial_reactivation_and_reopen(self):
        baseline, candidate = LayoutModel(False), LayoutModel(True)
        frames = [(8, 1, False), (6, 1, False), (5, 1, False), (6, 1, False),
                  (7, 1, False), (8, 1, False), (8, 2, False), (8, 2, True)]
        count = [32, 24, 0, 4, 28, 4, 32, 32]
        for (rows, serial, reopen), writes in zip(frames, count):
            with self.subTest(rows=rows, serial=serial, reopen=reopen):
                old, _ = baseline.frame(rows, serial, reopen=reopen)
                new, calls = candidate.frame(rows, serial, reopen=reopen)
                self.assertEqual(old, new)
                self.assertEqual(calls, writes)

    def test_production_cache_only_gates_geometry_and_is_invalidated(self):
        src = SOURCE.read_text(encoding="utf-8-sig")
        place = src.split("protected void PlaceRow", 1)[1].split(
            "protected void InvalidateMapFit", 1)[0]
        self.assertIn("if (m_RowLayoutMode.Get(index) == layoutMode)", place)
        self.assertLess(place.index("return;"), place.index("rowButton.SetPos("))
        self.assertLess(place.index("rowMap.SetSize("),
                        place.index("m_RowLayoutMode.Set(index, layoutMode);"))
        rows = src.split("protected void RefreshRows", 1)[1].split("protected void PlaceRow", 1)[0]
        self.assertLess(rows.index("PlaceRow(index,"), rows.index("UpdateRowMap(data, index,"))
        self.assertIn("InvalidateMapFit(index);\n                m_RowLayoutMode.Set(index, 0);", rows)
        self.assertIn("InvalidateMapFit(resetIndex);\n                m_RowLayoutMode.Set(resetIndex, 0);", rows)
        init = src.split("override Widget Init", 1)[1].split("override void Update", 1)[0]
        hide = src.split("override void OnHide", 1)[1].split("override bool OnKeyDown", 1)[0]
        self.assertIn("m_RowLayoutMode.Set(index, 0);", init)
        self.assertIn("m_RowLayoutMode.Set(index, 0);", hide)
        invalidate = src.split("protected void InvalidateMapFit", 1)[1].split(
            "protected void UpdateRowMap", 1)[0]
        self.assertNotIn("m_RowLayoutMode", invalidate)


if __name__ == "__main__":
    unittest.main()

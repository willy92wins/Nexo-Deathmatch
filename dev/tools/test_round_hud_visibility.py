"""Offline contracts for round-panel visibility, not a DayZ runtime test."""
from itertools import product
from pathlib import Path
import re
import unittest


HUD = (Path(__file__).resolve().parents[2] /
       "NexoDM/scripts/5_Mission/NexoDM/NexoDM_IngameHud.c")
PANELS = ("Thirsty", "Hungry", "Temperature", "NotifierDivider", "Presence")


class RoundHudVisibilityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = re.sub(r"//[^\n]*", "", HUD.read_text(encoding="utf-8-sig"))
        body = source.split("void NexoDM_ApplyRoundHudVisibility()", 1)[1]
        cls.active, cls.restore = body.split("m_NexoRoundHudHidden = true;", 1)

    def test_hide_only_locally_visible_widgets(self):
        # Extract the hide targets, including their matching null and local
        # visibility guards. An ancestor being hidden must not mask a child.
        targets = re.findall(
            r"if\s*\(m_Nexo(\w+)\s*&&\s*m_Nexo\1\.IsVisible\(\)\)\s*"
            r"m_Nexo\1\.Show\(false\);", self.active)
        self.assertEqual(targets, list(PANELS))
        self.assertEqual(self.active.count(".Show("), len(PANELS))
        self.assertNotIn("return;", self.active)  # No cached skip on a second call.

        # None = missing. Compare against unconditional hides, then simulate
        # vanilla re-showing PresencePanel during a same-frame HUD repair.
        for initial in product((None, False, True), repeat=len(PANELS)):
            state = dict(zip(PANELS, initial))
            expected = [None if v is None else False for v in initial]
            for step in ("enter", "steady", "repair"):
                if step == "repair" and state["Presence"] is not None:
                    state["Presence"] = True
                writes = [p for p in targets if state[p]]
                for p in writes:
                    state[p] = False
                self.assertEqual(list(state.values()), expected)
                if step == "steady":
                    self.assertEqual(writes, [])
                if step == "repair":
                    self.assertEqual(writes, [] if initial[-1] is None else ["Presence"])

    def test_exit_restores_once_under_vanilla_presence_rules(self):
        restore = " ".join(self.restore.split())
        self.assertIn("if (!m_NexoRoundHudHidden) return;", restore)
        for panel in PANELS[:-1]:
            self.assertIn(f"if (m_Nexo{panel}) m_Nexo{panel}.Show(true);", restore)
        self.assertIn("m_NexoPresence.Show(NexoDM_VanillaPresenceVisible());", restore)
        self.assertIn("m_NexoRoundHudHidden = false;", restore)


if __name__ == "__main__":
    unittest.main()

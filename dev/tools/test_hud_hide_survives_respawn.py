"""#148: the player's hold-to-hide HUD choice must survive a respawn.

IngameHud.OnPlayerLoaded runs on every new character, which in deathmatch means every respawn.
It may reset the quickbar tap (QUICKBAR_HIDE) but must not clear HUD_HIDE.
"""

import unittest
from pathlib import Path

SRC = Path(__file__).resolve().parents[2] / "NexoDM" / "scripts" / "5_Mission" / "NexoDM" / "NexoDM_IngameHud.c"


def on_player_loaded():
    text = SRC.read_text(encoding="utf-8")
    body = text.split("override void OnPlayerLoaded()", 1)[1]
    return body.split("\n    }\n", 1)[0]


def code_lines(body):
    return [line.split("//", 1)[0] for line in body.splitlines()]


class HudHideSurvivesRespawnTest(unittest.TestCase):
    def test_respawn_does_not_clear_hud_hide(self):
        code = "\n".join(code_lines(on_player_loaded()))
        self.assertNotIn("ShowHudPlayer(", code)
        self.assertNotIn("SetContextFlag(EHudContextFlags.HUD_HIDE", code)
        self.assertNotIn("ShowHud(", code)

    def test_respawn_still_resets_quickbar_tap(self):
        code = "\n".join(code_lines(on_player_loaded()))
        self.assertIn("IsContextFlagActive(EHudContextFlags.QUICKBAR_HIDE)", code)
        self.assertIn("ShowQuickbarPlayer(true);", code)

    def test_watchdog_never_clears_hud_hide(self):
        text = SRC.read_text(encoding="utf-8")
        watchdog = text.split("protected void NexoDM_ReleaseStuckHudFlags(float timeslice)", 1)[1]
        watchdog = watchdog.split("\n    }\n", 1)[0]
        # stuckHideHud is the only guard on ShowHudPlayer(true) there and must stay false.
        self.assertIn("bool stuckHideHud = false;", watchdog)
        self.assertNotIn("stuckHideHud = true", watchdog)


if __name__ == "__main__":
    unittest.main()

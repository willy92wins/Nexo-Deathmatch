"""Offline contract: the round-reset kill ends the end-of-round control lock on the client.

Round start kills every living participant (ResetKillForNewRound) and BeginRound sends HUD_ROUND only
to living players, so the new character learned that the round was active only from the HUD_ROUND of
its own respawn. Until then IsEndLockActive could still hold the new character without input (vote
window or Autostart delay plus END_LOCK_GRACE_MS). The reset kill now marks its KILLER_CAM payload
with KILLER_CAM_ROUND_RESET and the client drops the lock when it reads it.

Not an engine test: source checks on the Enforce code.
"""
from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "NexoDM/scripts"
CONSTANTS = SCRIPTS / "3_Game/NexoDM/NexoDM_Constants.c"
ROUND_MANAGER = SCRIPTS / "4_World/NexoDM/NexoDM_RoundManager.c"
PLAYER_BASE = SCRIPTS / "4_World/NexoDM/NexoDM_PlayerBase.c"
HUD_DATA = SCRIPTS / "4_World/NexoDM/NexoDM_HudData.c"


def read(path):
    return path.read_text(encoding="utf-8-sig")


def body(src, signature):
    after = src.split(signature, 1)[1]
    return after.split("\n    }\n", 1)[0]


class RoundResetEndLockTests(unittest.TestCase):
    def test_marker_value_is_neither_camera_flag(self):
        match = re.search(r"static const int KILLER_CAM_ROUND_RESET = (\d+);", read(CONSTANTS))
        self.assertIsNotNone(match)
        self.assertNotIn(int(match.group(1)), (0, 1))

    def test_reset_kill_sends_the_marker(self):
        reset = body(read(ROUND_MANAGER), "protected void ResetKillForNewRound(PlayerBase player, string steamId)")
        send = reset.index("SendKillerCamPayload(player, 0, 0, 0, NexoDM_Constants.KILLER_CAM_ROUND_RESET);")
        self.assertLess(send, reset.index('player.SetHealth("", "", 0);'))

    def test_only_the_reset_kill_sends_it(self):
        src = read(ROUND_MANAGER)
        self.assertEqual(src.count("KILLER_CAM_ROUND_RESET"), 1)

    def test_client_drops_the_lock_before_starting_the_camera(self):
        handler = body(read(PLAYER_BASE), "protected void NexoDM_HandleKillerCamRPC(ParamsReadContext ctx)")
        check = handler.index("if (payload.param4 == NexoDM_Constants.KILLER_CAM_ROUND_RESET)")
        self.assertLess(handler.index("if (!ctx.Read(payload))"), check)
        self.assertLess(check, handler.index("resetData.EndLockForRoundReset();"))
        self.assertLess(handler.index("resetData.EndLockForRoundReset();"), handler.index("cam.Start("))
        # The marker is not 1, so the reset kill still shows no camera.
        self.assertIn("payload.param4 == 1);", handler)

    def test_end_lock_for_round_reset_clears_the_lock(self):
        hud = read(HUD_DATA)
        clear = body(hud, "void EndLockForRoundReset()")
        self.assertIn("m_EndLockMs = 0;", clear)
        active = body(hud, "bool IsEndLockActive()")
        self.assertIn("if (m_EndLockMs <= 0)\n            return false;", active)


if __name__ == "__main__":
    unittest.main()

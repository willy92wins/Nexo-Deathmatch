"""Offline contract: a knocked-out player keeps the weapon in hands.

Vanilla PlayerBase.OnUnconsciousStart drops the item in hands on the client when CanDropEntity
allows it; the death-site anti-loot sweep then deletes that loose firearm if anyone dies within
5 m. NexoDM keeps the item in hands for exactly the duration of the vanilla call.

Not an engine test: a Python model of the gate plus source-order checks on the Enforce code.
"""
from pathlib import Path
import unittest


PLAYER_BASE = (Path(__file__).resolve().parents[2]
               / "NexoDM/scripts/4_World/NexoDM/NexoDM_PlayerBase.c")


def read(path):
    return path.read_text(encoding="utf-8-sig")


def body(src, signature):
    after = src.split(signature, 1)[1]
    return after.split("\n    }\n", 1)[0]


# Model of the override: vanilla answer unless the KO gate is on and the item is the one in hands.
def can_drop(keep_hands, item, in_hands, vanilla=True):
    if keep_hands and item is in_hands:
        return False
    return vanilla


class KoDropModelTests(unittest.TestCase):
    def test_item_in_hands_stays_during_ko(self):
        weapon = object()
        self.assertFalse(can_drop(True, weapon, weapon))

    def test_other_items_and_normal_drops_keep_vanilla(self):
        weapon = object()
        other = object()
        self.assertTrue(can_drop(True, other, weapon))
        self.assertTrue(can_drop(False, weapon, weapon))
        self.assertFalse(can_drop(False, weapon, weapon, vanilla=False))


class KoDropSourceContractTests(unittest.TestCase):
    def setUp(self):
        self.src = read(PLAYER_BASE)

    def test_gate_wraps_only_the_vanilla_call(self):
        start = body(self.src, "override void OnUnconsciousStart()")
        on = start.index("m_NexoDM_KoKeepHands = true;")
        call = start.index("super.OnUnconsciousStart();")
        off = start.index("m_NexoDM_KoKeepHands = false;")
        self.assertLess(on, call)
        self.assertLess(call, off)
        # Set and cleared outside #ifdef SERVER: the vanilla drop runs on the client.
        self.assertNotIn("#ifdef SERVER", start[:off])
        self.assertEqual(start.count("m_NexoDM_KoKeepHands = true;"), 1)

    def test_override_blocks_only_the_item_in_hands(self):
        drop = body(self.src, "override bool CanDropEntity(notnull EntityAI item)")
        self.assertLess(drop.index("if (m_NexoDM_KoKeepHands)"),
                        drop.index("if (koHandsItem == item)"))
        self.assertIn("return super.CanDropEntity(item);", drop)
        self.assertNotIn("#ifdef", drop)

    def test_gate_starts_off(self):
        self.assertIn("m_NexoDM_KoKeepHands = false;", body(self.src, "void PlayerBase()"))


if __name__ == "__main__":
    unittest.main()

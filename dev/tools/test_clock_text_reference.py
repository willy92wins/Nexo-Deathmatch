from pathlib import Path
import re
import unittest

HUD = Path(__file__).resolve().parents[2] / "NexoDM/scripts/4_World/NexoDM/NexoDM_HUD.c"


def text(left):
    minutes, seconds = divmod(left, 60)
    return f"{minutes:02d}:{seconds:02d}"


def display(samples):
    last = None
    visible, writes = [], []
    for left in samples:
        if left is None:  # widget rebound
            last = None
            continue
        if last != left:
            writes.append(text(left))
            last = left
        visible.append(writes[-1])
    return visible, writes


class ClockTextTest(unittest.TestCase):
    def test_integer_samples_and_rebind(self):
        samples = [0, 0, 60, 60, 59, 9, 0, 0, None, 0, 125, 125]
        shown, writes = display(samples)
        self.assertEqual(shown, [text(n) for n in samples if n is not None])
        self.assertEqual(writes, ["00:00", "01:00", "00:59", "00:09", "00:00", "00:00", "02:05"])

    def test_repeated_values(self):
        self.assertEqual(display([125] * 20), (["02:05"] * 20, ["02:05"]))

    def test_guard_does_not_skip_other_updates(self):
        source = HUD.read_text(encoding="utf-8")
        self.assertTrue("m_ClockTime = null;\n        m_ClockTextValid = false;" in source)
        self.assertIn(
            'm_ClockTime = TextWidget.Cast(m_Root.FindAnyWidget("ClockTime"));\n'
            "        m_ClockTextValid = false;", source,
        )
        pattern = (
            r'(?s)int secondsLeft = data.GetRoundSecondsLeft\(\);\s*'
            r'if \(m_ClockTime\)\s*{\s*if \(!m_ClockTextValid \|\| secondsLeft != m_LastClockSeconds\)\s*{'
            r'(?:(?!}).)*m_ClockTime.SetText\(minText \+ ":" \+ secText\);\s*'
            r'm_LastClockSeconds = secondsLeft;\s*m_ClockTextValid = true;\s*}\s*}\s*'
            r'int killsToWin = data.GetKillsToWin\(\);'
        )
        self.assertIsNotNone(re.search(pattern, source))
        self.assertEqual(source.count("m_ClockTime.SetText("), 1)


if __name__ == "__main__":
    unittest.main()

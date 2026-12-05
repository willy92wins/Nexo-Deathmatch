"""Offline indexed widget name contract for the Deathmatch HUD and map vote."""
from collections import Counter
import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
LAYOUT = REPO / "NexoDM" / "gui" / "layouts" / "nexodm_hud.layout"
MAPVOTE_LAYOUT = REPO / "NexoDM" / "gui" / "layouts" / "nexodm_mapvote.layout"
HUD_SCRIPT = REPO / "NexoDM" / "scripts" / "4_World" / "NexoDM" / "NexoDM_HUD.c"
MAPVOTE_SCRIPT = REPO / "NexoDM" / "scripts" / "5_Mission" / "NexoDM" / "NexoDM_MapVote.c"


_NOISE = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', re.S)


def strip_noise(text):
    """Mask comments and quoted values in one pass so they cannot mask code."""
    return _NOISE.sub(lambda m: re.sub(r"[^\n]", " ", m.group()), text)


def widget_names(text):
    return re.findall(
        r"^[ \t]*\w*WidgetClass[ \t]+([A-Za-z_]\w*)[ \t]*\{",
        strip_noise(text),
        re.M,
    )


def const_int(text, name):
    clean = strip_noise(text)
    m = re.search(r'\bconst\s+int\s+' + re.escape(name) + r'\s*=\s*(\d+)\s*;', clean)
    return int(m.group(1)) if m else None


def check_contract(names, prefixes, count, layout_label):
    """Only referenced indices must appear exactly once in their layout."""
    have = Counter(names)
    errors = []
    for prefix in prefixes:
        for i in range(count):
            name = f"{prefix}{i}"
            if not have[name]:
                errors.append(f"{layout_label}: missing {name}")
            elif have[name] > 1:
                errors.append(f"{layout_label}: duplicate {name}")
    return errors


CONTRACTS_HUD = [
    ("KILL_ROWS", ["KillRow", "KillKiller", "KillPreview", "KillFallback", "KillWeaponText", "KillVictim"]),
    ("TOP_ROWS", ["TopRow", "TopRowBg", "TopRank", "TopName", "TopKills", "TopDeaths", "TopAssists"]),
    ("ROUND_ROWS", ["RoundRow", "RoundRowBg", "RoundRank", "RoundName", "RoundKills", "RoundDeaths", "RoundAssists"]),
    ("GLOBAL_ROWS", ["GlobalRow", "GlobalRowBg", "GlobalRank", "GlobalName", "GlobalPoints", "GlobalKills"]),
]

CONTRACTS_MAPVOTE = [
    ("MAX_ROWS", ["MapVoteBtn", "MapVoteRowBg", "MapVoteMap", "MapVoteName", "MapVoteCount"]),
]


class FixtureTest(unittest.TestCase):
    def test_contract_helper_range_and_dupes(self):
        names = ["X0", "X0", "X3", "X3", "Y1", "X01"]
        self.assertEqual(check_contract(names, ["X"], 2, "fx"), [
            "fx: duplicate X0",
            "fx: missing X1",
        ])
        self.assertEqual(check_contract(["X0", "X1", "X9"], ["X"], 2, "fx"), [])

    def test_comments_and_strings_are_not_declarations(self):
        text = (
            '// WidgetClass Fake0 {\n'
            '/* WidgetClass Fake1 {}\nImageWidgetClass Fake2 {} */\n'
            'ImageWidgetClass Real0 {\n'
            '    text "URL https://example.test/ /* WidgetClass Fake3 {}"\n'
            'WidgetClass Real1 {\n'
        )
        self.assertEqual(widget_names(text), ["Real0", "Real1"])


class IntegrationTest(unittest.TestCase):
    def _check_file(self, layout_path, script_path, contracts):
        layout_text = layout_path.read_text(encoding="utf-8-sig")
        script_text = script_path.read_text(encoding="utf-8-sig")
        names = widget_names(layout_text)
        errors = []
        for const_name, prefixes in contracts:
            declared = const_int(script_text, const_name)
            self.assertTrue(declared and declared > 0, f"{script_path.name}: invalid {const_name}")
            errors.extend(check_contract(names, prefixes, declared, layout_path.name))
        if errors:
            self.fail("layout contract violations:\n" + "\n".join(errors))

    def test_hud_layout_contracts(self):
        self._check_file(LAYOUT, HUD_SCRIPT, CONTRACTS_HUD)

    def test_mapvote_layout_contracts(self):
        self._check_file(MAPVOTE_LAYOUT, MAPVOTE_SCRIPT, CONTRACTS_MAPVOTE)


if __name__ == "__main__":
    unittest.main()

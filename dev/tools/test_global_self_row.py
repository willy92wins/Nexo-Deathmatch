"""Contract for the receiver's own row under the global top 10.

The server appends one trailing block to HUD_GLOBAL_TOP10: 0 when the receiver is inside the sent
rows (or has no board row), otherwise rank, name, points, kills, deaths. The client reads it after
the rows and the HUD draws it in GlobalSelfRow, which sits below GlobalRow9 inside the panel.
Global deaths are a new board field: older leaderboard.json rows load with 0.

Run: python dev/tools/test_global_self_row.py
"""

import csv
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "NexoDM" / "scripts"
LAYOUT = ROOT / "NexoDM" / "gui" / "layouts" / "nexodm_hud.layout"
STRINGTABLE = ROOT / "NexoDM" / "stringtable.csv"
SELF_WIDGETS = ["GlobalSelfRow", "GlobalSelfRowBg", "GlobalSelfText", "GlobalSelfPoints"]


def read(rel):
    return (SCRIPTS / rel).read_text(encoding="utf-8")


def method(src, signature):
    body = src.split(signature, 1)[1]
    return body.split("\n    }\n", 1)[0]


def frame_geometry(layout, name):
    m = re.search(r"FrameWidgetClass %s \{\s*(?:visible 0\s*)?position 0 ([0-9.]+)\s*size 1 ([0-9.]+)" % name, layout)
    assert m, name
    return float(m.group(1)), float(m.group(2))


class GlobalSelfRowTest(unittest.TestCase):
    def test_board_keeps_deaths_without_reordering(self):
        src = read("3_Game/NexoDM/NexoDM_Leaderboard.c")
        entry = src.split("class NexoDM_LeaderboardEntry", 1)[1].split("}", 1)[0]
        self.assertIn("int deaths;", entry)
        add = src.split("void AddRound(", 1)[1].split("int GetCount()", 1)[0]
        self.assertIn("int gainedDeaths = 0)", add)
        self.assertIn("row.deaths = row.deaths + gainedDeaths;", add)
        # Deaths must not enter the score comparison that decides re-sorting.
        self.assertNotIn("oldDeaths", add)
        self.assertIn("return FindEntryIndex(steamId);", method(src, "int GetRankIndex(string steamId)"))
        accept = method(src, "protected void AcceptEntries(NexoDM_LeaderboardFile document, bool logRejects)")
        self.assertIn("if (row.deaths < 0)\n                row.deaths = 0;", accept)
        self.assertIn("if (row.points < 0 || row.kills < 0 || row.rounds < 0)", accept)

    def test_round_end_passes_round_deaths(self):
        src = read("4_World/NexoDM/NexoDM_RoundManager.c")
        self.assertIn("board.AddRound(entry.steamId, playerName, gained, entry.kills, entry.deaths);", src)

    def test_server_writes_trailing_block_in_client_read_order(self):
        body = method(read("4_World/NexoDM/NexoDM_RoundManager.c"),
                      "protected void SendGlobalTop10To(PlayerBase player, NexoDM_Leaderboard board)")
        tail = body.split("rpc.Write(isReceiver);", 1)[1]
        self.assertIn("selfIndex = board.GetRankIndex(receiverId);", tail)
        self.assertIn("if (selfIndex >= rowCount)", tail)
        self.assertIn("rpc.Write(0);", tail)
        order = [tail.index(s) for s in ("rpc.Write(selfIndex + 1);", "rpc.Write(selfName);",
                                          "rpc.Write(selfRow.points);", "rpc.Write(selfRow.kills);",
                                          "rpc.Write(selfRow.deaths);",
                                          "rpc.Send(player, NexoDM_RPC.HUD_GLOBAL_TOP10")]
        self.assertEqual(order, sorted(order))

    def test_client_reads_block_after_rows_and_keeps_rows_if_missing(self):
        body = method(read("4_World/NexoDM/NexoDM_PlayerBase.c"),
                      "protected void NexoDM_HandleHudGlobalTop10RPC(ParamsReadContext ctx)")
        tail = body.split("rows.Insert(row);", 1)[1]
        order = [tail.index(s) for s in ("ctx.Read(selfRank)", "ctx.Read(selfName)", "ctx.Read(selfPoints)",
                                          "ctx.Read(selfKills)", "ctx.Read(selfDeaths)",
                                          "data.SetGlobal(rows, selfRow);")]
        self.assertEqual(order, sorted(order))
        # A missing or bad trailing block must not drop the top rows: no early return after the rows.
        self.assertNotIn("return;", tail.split("NexoDM_HudData data = NexoDM_HudData.Get();", 1)[0])
        self.assertIn("if (selfRank > count)", tail)

    def test_hud_data_keeps_self_row_through_body_reset(self):
        src = read("4_World/NexoDM/NexoDM_HudData.c")
        keep = method(src, "void ResetExceptGlobal()")
        self.assertIn("NexoDM_HudGlobalRow keptSelf = m_GlobalSelf;", keep)
        self.assertIn("m_GlobalSelf = keptSelf;", keep)
        self.assertIn("m_GlobalSelf = selfRow;", method(src, "void SetGlobal("))
        self.assertIn("m_GlobalSelf = null;", method(src, "void Reset()"))

    def test_hud_binds_every_self_widget_and_builds_the_line(self):
        src = read("4_World/NexoDM/NexoDM_HUD.c")
        for name in SELF_WIDGETS:
            self.assertIn('FindAnyWidget("%s")' % name, src)
        self.assertIn("FillGlobalSelfRow(data);", method(src, "protected void FillGlobalPanel(NexoDM_HudData data)"))
        fill = method(src, "protected void FillGlobalSelfRow(NexoDM_HudData data)")
        for key in ("#STR_NEXODM_HUD_GLOBAL_PLACE", "#STR_NEXODM_HUD_KILLS", "#STR_NEXODM_HUD_DEATHS"):
            self.assertIn(key, fill)
        for getter in ("GetGlobalSelfRank()", "GetGlobalSelfKills()", "GetGlobalSelfDeaths()", "GetGlobalSelfPoints()"):
            self.assertIn(getter, fill)

    def test_layout_self_row_below_last_row_and_inside_panel(self):
        layout = LAYOUT.read_text(encoding="utf-8")
        for name in SELF_WIDGETS:
            self.assertEqual(layout.count("Class %s {" % name), 1, name)
        self.assertIn("FrameWidgetClass GlobalSelfRow {\n         visible 0", layout)
        prev_end = None
        for i in range(10):
            y, h = frame_geometry(layout, "GlobalRow%d" % i)
            if prev_end is not None:
                self.assertGreaterEqual(y + 1e-6, prev_end)
            prev_end = y + h
        self_y, self_h = frame_geometry(layout, "GlobalSelfRow")
        self.assertGreater(self_y, prev_end)
        self.assertLessEqual(self_y + self_h, 0.975)
        # The self row lives in the global group, after GlobalRow9 and before EndTabs.
        group = layout.index("FrameWidgetClass GlobalTopGroup {")
        self.assertLess(group, layout.index("FrameWidgetClass GlobalRow9 {"))
        self.assertLess(layout.index("FrameWidgetClass GlobalRow9 {"), layout.index("FrameWidgetClass GlobalSelfRow {"))
        self.assertLess(layout.index("FrameWidgetClass GlobalSelfRow {"), layout.index("FrameWidgetClass EndTabs {"))

    def test_place_label_is_translated(self):
        with STRINGTABLE.open(encoding="utf-8-sig", newline="") as f:
            rows = {r[0]: r for r in csv.reader(f)}
        row = rows["STR_NEXODM_HUD_GLOBAL_PLACE"]
        self.assertEqual(len(row), 15)
        self.assertTrue(all(cell.strip() for cell in row[1:]))
        self.assertEqual(row[9], "Tu puesto:")


if __name__ == "__main__":
    unittest.main()

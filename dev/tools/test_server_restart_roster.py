"""Offline contract for the scheduled restart, the perf log and the broadcast roster scope.

Not an engine test: a Python model of the decisions plus source-order checks on the Enforce code.
"""
from pathlib import Path
import csv
import re
import unittest


MOD = Path(__file__).resolve().parents[2] / "NexoDM"
ROOT = MOD / "scripts"
ROUND_MANAGER = ROOT / "4_World/NexoDM/NexoDM_RoundManager.c"
CONFIG = ROOT / "3_Game/NexoDM/NexoDM_Config.c"
CONSTANTS = ROOT / "3_Game/NexoDM/NexoDM_Constants.c"
MISSION_SERVER = ROOT / "5_Mission/NexoDM/NexoDM_MissionServer.c"
PLAYER_BASE = ROOT / "4_World/NexoDM/NexoDM_PlayerBase.c"
HUD_DATA = ROOT / "4_World/NexoDM/NexoDM_HudData.c"
HUD = ROOT / "4_World/NexoDM/NexoDM_HUD.c"
HUD_LAYOUT = MOD / "gui/layouts/nexodm_hud.layout"
STRINGTABLE = MOD / "stringtable.csv"


def read(path):
    return path.read_text(encoding="utf-8-sig")


def body(src, signature):
    """Text of one method: from its signature to the first closing brace at method indent."""
    after = src.split(signature, 1)[1]
    return after.split("\n    }\n", 1)[0]


# Model of NexoDM_Config.GetRestartAfterHours + NexoDM_RoundManager.IsRestartDue.
def restart_after_hours(value):
    return value if value > 0 else 0


def is_restart_due(config_hours, uptime_ms, extra_seconds=0.0):
    limit = restart_after_hours(config_hours)
    if limit <= 0:
        return False
    uptime_hours = uptime_ms / 3600000.0 + extra_seconds / 3600.0
    return uptime_hours >= limit


# Model of FindPlayerBySteamId (live scan) and of the snapshot BuildParticipantRosterByIdentity.
def find_live(players, steam_id):
    if not steam_id:
        return None
    for row in players:
        if row is None or row[0] is None:
            continue
        if row[0] == steam_id:
            return row[1]
    return None


def find_snapshot(players, steam_id):
    if not steam_id:
        return None
    roster = {}
    for row in players:
        if row is None or row[0] is None or row[0] == "":
            continue
        roster.setdefault(row[0], row[1])
    return roster.get(steam_id)


class RestartDecisionTests(unittest.TestCase):
    def test_off_when_missing_zero_or_negative(self):
        day = 24 * 3600000
        for hours in (0, -1, -0.5):
            self.assertFalse(is_restart_due(hours, day))

    def test_due_exactly_at_the_limit_not_before(self):
        six_hours = 6 * 3600000
        self.assertFalse(is_restart_due(6, six_hours - 1))
        self.assertTrue(is_restart_due(6, six_hours))
        self.assertTrue(is_restart_due(6, six_hours + 1))

    def test_end_of_round_warning_projects_the_autostart_delay(self):
        # EndRound warns when the autostart check (delay seconds later) will be due.
        uptime = 6 * 3600000 - 15000
        self.assertFalse(is_restart_due(6, uptime))
        self.assertTrue(is_restart_due(6, uptime, extra_seconds=20))
        self.assertFalse(is_restart_due(6, uptime, extra_seconds=10))


class LastRoundDecisionTests(unittest.TestCase):
    # MarkLastRoundIfRestartDue at StartGame: due by the latest moment this round can end.
    ROUND = 1200
    DELAY = 20

    def is_last_round(self, hours, uptime_ms):
        return is_restart_due(hours, uptime_ms, extra_seconds=self.ROUND + self.DELAY)

    def test_round_that_can_cross_the_limit_is_the_last(self):
        limit_ms = 6 * 3600000
        self.assertTrue(self.is_last_round(6, limit_ms - (self.ROUND + self.DELAY) * 1000))
        self.assertFalse(self.is_last_round(6, limit_ms - (self.ROUND + self.DELAY) * 1000 - 1))

    def test_no_round_ever_runs_past_the_limit_by_more_than_one_round(self):
        # Rounds of full length back to back: the restart lands in [limit - round, limit + delay].
        limit_ms = 6 * 3600000
        uptime = 0
        while not self.is_last_round(6, uptime):
            uptime += (self.ROUND + self.DELAY) * 1000
        restart_at = uptime + (self.ROUND + self.DELAY) * 1000
        self.assertGreaterEqual(restart_at, limit_ms)
        self.assertLessEqual(restart_at, limit_ms + (self.ROUND + self.DELAY) * 1000)

    def test_off_never_marks_a_last_round(self):
        self.assertFalse(self.is_last_round(0, 10 * 24 * 3600000))


class RosterSnapshotTests(unittest.TestCase):
    def test_snapshot_answers_like_the_live_scan(self):
        players = [None, ("A", "first"), ("A", "duplicate"), ("", "placeholder"),
                   (None, "no-identity"), ("B", "second"), ("a", "case-sensitive")]
        for steam_id in ("A", "B", "a", "", "missing"):
            self.assertEqual(find_snapshot(players, steam_id), find_live(players, steam_id),
                             steam_id)


class RestartSourceContractTests(unittest.TestCase):
    def setUp(self):
        self.src = read(ROUND_MANAGER)

    def test_restart_is_decided_between_rounds_before_start(self):
        timer = body(self.src, "void OnAutostartTimer()")
        self.assertLess(timer.index("if (!m_Config.GetAutostart())"),
                        timer.index("bool restartNow = m_RestartAfterThisRound;"))
        self.assertLess(timer.index("bool restartNow = m_RestartAfterThisRound;"),
                        timer.index("restartNow = IsRestartDue(0);"))
        self.assertLess(timer.index("BeginScheduledRestart();"), timer.index("StartGame();"))

    def test_start_is_refused_while_restarting_and_next_map_is_applied_first(self):
        start = body(self.src, "void StartGame()")
        self.assertLess(start.index("if (m_RestartRequested)"),
                        start.index("NexoDM_Config.Load();"))
        self.assertLess(start.index("ConsumeNextMapFile();"), start.index("ApplyMapVoteResult();"))
        self.assertLess(start.index("ApplyMapVoteResult();"), start.index("BeginRound();"))

    def test_restart_keeps_the_vote_announces_and_exits_later(self):
        restart = body(self.src, "protected void BeginScheduledRestart()")
        order = ["m_RestartRequested = true;", "ApplyMapVoteResult();", "SaveNextMapFile();",
                 "NexoDM_Constants.MSG_RESTART_NOW", "m_RestartTimer.Run(exitDelay"]
        positions = [restart.index(token) for token in order]
        self.assertEqual(positions, sorted(positions))
        self.assertNotIn("RequestExit", restart)
        self.assertIn("GetGame().RequestExit(0);", body(self.src, "void OnRestartExitTimer()"))

    def test_end_of_round_warning_after_the_vote_opens(self):
        end = body(self.src, "void EndRound(string reason, string winnerSteamId)")
        self.assertLess(end.index("OpenMapVote();"), end.index("AnnounceRestartAfterVoteIfDue();"))
        warn = body(self.src, "protected void AnnounceRestartAfterVoteIfDue()")
        self.assertIn("if (!m_Config.GetAutostart())", warn)
        self.assertIn("IsRestartDue(delaySeconds)", warn)

    def test_next_map_file_is_read_once_and_deleted(self):
        consume = body(self.src, "protected void ConsumeNextMapFile()")
        self.assertLess(consume.index("if (m_NextMapChecked)"), consume.index("FileExist("))
        self.assertLess(consume.index("LoadFile(NexoDM_Constants.NEXT_MAP_PATH"),
                        consume.index("DeleteFile(NexoDM_Constants.NEXT_MAP_PATH);"))
        self.assertLess(consume.index("DeleteFile(NexoDM_Constants.NEXT_MAP_PATH);"),
                        consume.index("if (!loaded)"))

    def test_config_default_only_in_new_files(self):
        config = read(CONFIG)
        constructor = body(config, "void NexoDM_Config()")
        self.assertNotIn("RestartAfterHours", constructor)
        self.assertIn("config.RestartAfterHours = NexoDM_Constants.DEFAULT_RESTART_AFTER_HOURS;",
                      body(config, "static NexoDM_Config CreateDefaults()"))
        getter = body(config, "float GetRestartAfterHours()")
        self.assertIn("if (RestartAfterHours > 0)", getter)
        self.assertIn("return 0;", getter)
        constants = read(CONSTANTS)
        hours = re.search(r"DEFAULT_RESTART_AFTER_HOURS = ([0-9.]+);", constants)
        self.assertGreaterEqual(float(hours.group(1)), 3.0)

    def test_perf_log_hooked_on_server_update(self):
        mission = body(read(MISSION_SERVER), "override void OnUpdate(float timeslice)")
        self.assertLess(mission.index("super.OnUpdate(timeslice);"),
                        mission.index("manager.OnServerUpdate(timeslice);"))
        update = body(self.src, "void OnServerUpdate(float timeslice)")
        self.assertIn("if (m_PerfSeconds < NexoDM_Constants.PERF_LOG_INTERVAL_SEC)", update)
        self.assertLess(update.index("LogServerPerf();"), update.index("m_PerfSeconds = 0;"))


class LastRoundNoticeSourceContractTests(unittest.TestCase):
    def setUp(self):
        self.src = read(ROUND_MANAGER)

    def test_last_round_is_marked_before_the_round_packets(self):
        start = body(self.src, "void StartGame()")
        self.assertLess(start.index("ApplyMapVoteResult();"),
                        start.index("MarkLastRoundIfRestartDue();"))
        self.assertLess(start.index("MarkLastRoundIfRestartDue();"), start.index("BeginRound();"))
        mark = body(self.src, "protected void MarkLastRoundIfRestartDue()")
        self.assertIn("if (!m_Config.GetAutostart())", mark)
        self.assertIn("IsRestartDue(roundSeconds + delaySeconds)", mark)
        self.assertLess(mark.index("m_RestartAfterThisRound = true;"),
                        mark.index("NexoDM_Constants.MSG_RESTART_LAST_ROUND"))
        self.assertIn("MSG_RESTART_LAST_ROUND = ", read(CONSTANTS))

    def test_a_marked_round_always_restarts_and_warns_after_the_vote(self):
        timer = body(self.src, "void OnAutostartTimer()")
        self.assertIn("bool restartNow = m_RestartAfterThisRound;", timer)
        warn = body(self.src, "protected void AnnounceRestartAfterVoteIfDue()")
        self.assertLess(warn.index("bool restartAfterVote = m_RestartAfterThisRound;"),
                        warn.index("IsRestartDue(delaySeconds)"))

    def test_hud_round_packet_carries_the_flag_end_to_end(self):
        send = body(self.src, "void SendHudRoundTo(")
        self.assertIn("if (m_RestartAfterThisRound)", send)
        self.assertIn("new Param4<int, int, int, int>(HudRoundSecondsLeft(), HudKillsToWin(), "
                      "activeFlag, restartFlag);", send)
        handler = body(read(PLAYER_BASE), "protected void NexoDM_HandleHudRoundRPC(ParamsReadContext ctx)")
        self.assertIn("Param4<int, int, int, int> payload", handler)
        self.assertNotIn("Param3", handler)
        self.assertLess(handler.index("if (payload.param4 != 0 && payload.param4 != 1)"),
                        handler.index("data.SetRound("))
        self.assertIn("data.SetRound(payload.param1, payload.param2, active, restartAfterRound);",
                      handler)

    def test_client_store_clears_the_flag(self):
        data = read(HUD_DATA)
        self.assertIn("m_RestartAfterRound = false;", body(data, "void NexoDM_HudData()"))
        self.assertIn("m_RestartAfterRound = false;", body(data, "void Reset()"))
        set_round = body(data, "void SetRound(int secondsLeft, int killsToWin, bool active, "
                               "bool restartAfterRound)")
        self.assertIn("m_RestartAfterRound = restartAfterRound;", set_round)

    def test_hud_shows_the_notice_with_the_clock_and_hides_it_with_the_hud(self):
        hud = read(HUD)
        self.assertIn('FindAnyWidget("RestartGroup")', hud)
        self.assertIn('Widget.TranslateString("#STR_NEXODM_HUD_RESTART_NOTICE")', hud)
        self.assertIn("m_RestartGroup.Show(false);", body(hud, "protected void HideHudGroups()"))
        update = body(hud, "protected void UpdateHud(float timeslice)")
        self.assertLess(update.index("m_ClockGroup.Show(true);"), update.index("UpdateRestartNotice();"))
        notice = body(hud, "protected void UpdateRestartNotice()")
        self.assertIn("noticeData.IsRestartAfterRound()", notice)

    def test_layout_and_every_language_have_the_notice(self):
        layout = read(HUD_LAYOUT)
        self.assertIn("FrameWidgetClass RestartGroup {", layout)
        self.assertIn("TextWidgetClass RestartNotice {", layout)
        with STRINGTABLE.open(encoding="utf-8-sig", newline="") as handle:
            rows = list(csv.reader(handle))
        header = rows[0]
        notice = [row for row in rows if row and row[0] == "STR_NEXODM_HUD_RESTART_NOTICE"]
        self.assertEqual(len(notice), 1)
        self.assertEqual(len(notice[0]), len(header))
        for column, value in zip(header[1:], notice[0][1:]):
            self.assertTrue(value.strip(), column)


class RosterScopeSourceContractTests(unittest.TestCase):
    SCOPED = [
        "protected void PublishKillHud(",
        "void OnParticipantDisconnected(string steamId)",
        "void FlushHudTop5()",
        "void EndRound(string reason, string winnerSteamId)",
    ]

    def setUp(self):
        self.src = read(ROUND_MANAGER)

    def test_each_scope_is_closed_with_no_return_inside(self):
        for signature in self.SCOPED:
            text = body(self.src, signature)
            self.assertEqual(text.count("BeginRosterScope();"), 1, signature)
            self.assertEqual(text.count("EndRosterScope();"), 1, signature)
            inside = text.split("BeginRosterScope();", 1)[1].split("EndRosterScope();", 1)[0]
            self.assertNotRegex(inside, r"\breturn\b", signature)

    def test_lookup_uses_the_snapshot_only_inside_a_scope(self):
        find = body(self.src, "protected PlayerBase FindPlayerBySteamId(string steamId)")
        self.assertLess(find.index("if (steamId == string.Empty)"), find.index("if (m_RosterCache)"))
        self.assertLess(find.index("if (m_RosterCache)"), find.index("game.GetPlayers(players);"))
        end = body(self.src, "protected void EndRosterScope()")
        self.assertIn("m_RosterCache = null;", end)
        begin = body(self.src, "protected void BeginRosterScope()")
        self.assertIn("if (m_RosterDepth == 0)", begin)


if __name__ == "__main__":
    unittest.main()

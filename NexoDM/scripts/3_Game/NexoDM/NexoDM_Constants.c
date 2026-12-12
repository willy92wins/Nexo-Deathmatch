enum NexoDM_State
{
    IDLE = 0,
    ACTIVE = 2,
    ENDED = 3
}

enum NexoDM_Role
{
    NONE = 0,
    PARTICIPANT = 1
}

class NexoDM_Constants
{
    static const string PROFILE_DIR = "$profile:NexoDM";
    static const string CONFIG_PATH = "$profile:NexoDM\\config.json";
    static const string LEADERBOARD_PATH = "$profile:NexoDM\\leaderboard.json";
    static const string LEADERBOARD_TMP_PATH = "$profile:NexoDM\\leaderboard.json.tmp";
    static const string LEADERBOARD_BAK_PATH = "$profile:NexoDM\\leaderboard.json.bak";
    static const string LEADERBOARD_BROKEN_PATH = "$profile:NexoDM\\leaderboard.json.broken";
    // Map won by the last vote before a scheduled restart. Read once by the first round after the
    // restart and deleted; when it is missing the server starts on the first map, as before.
    static const string NEXT_MAP_PATH = "$profile:NexoDM\\next_map.json";

    static const int DEFAULT_VERSION = 1;
    static const string DEFAULT_ADMIN = "CAMBIAR_STEAMID64";
    static const string DEFAULT_CLOTHING_PRESET = "CAMBIAR_Ropa";
    static const string DEFAULT_LOADOUT_1 = "CAMBIAR_Loadout1";
    static const string DEFAULT_LOADOUT_2 = "CAMBIAR_Loadout2";
    static const string DEFAULT_KNIFE = "HuntingKnife";
    static const int DEFAULT_ROUND_DURATION_VALUE = 1200;
    static const int DEFAULT_KILLS_TO_WIN = 30;
    static const int DEFAULT_RESPAWN_DELAY = 5;
    static const int RESPAWN_DELAY_MAX = 30;
    static const int DEFAULT_MAX_PLAYERS_VALUE = 15;
    static const int DEFAULT_MIN_PLAYERS_TO_SCORE = 20;
    static const int GLOBAL_TOP_ROWS = 10;
    static const int GLOBAL_TOP_SHOW_SEC = 10;
    static const int PLACE_BONUS_FIRST = 10;
    static const int DEFAULT_AUTOSTART_DELAY_VALUE = 20;
    // Scheduled restart: written into a newly created config.json only. A config without the key
    // keeps 0 (off), so updating the mod never starts shutting a server down on its own.
    static const float DEFAULT_RESTART_AFTER_HOURS = 6.0;
    // Time between the "restarting" chat message and RequestExit, so clients receive the message.
    static const float RESTART_EXIT_DELAY_SEC = 5.0;
    // Server performance line in the script log (average server FPS, uptime, players), used to
    // choose RestartAfterHours from data. Seconds between lines.
    static const float PERF_LOG_INTERVAL_SEC = 600.0;
    static const float DEFAULT_SPAWN_RADIUS = 3.0;
    // Spawn choice: every point is scored by its distance to the nearest living player or spawn
    // handed out in the last SPAWN_RECENT_MS, and the new spawn is drawn among the points that reach
    // this fraction of the best score - as far from everybody as the map allows, without always
    // being the same point. It never blocks a spawn. Code-only: no config key.
    static const float SPAWN_FAR_FRACTION = 0.75;
    static const int SPAWN_RECENT_MS = 5000;
    // A birth spawn drawn in OnClientPrepareEvent is kept for the OnClientNewEvent of the same
    // SteamID this long: the client loads the area in between (measured 0.4-1 s on the live server,
    // 16.6 s on a local DayZDiag client). While it waits, the point counts as taken for everybody
    // else's draw. ms. Code-only: no config key.
    static const int BIRTH_SPAWN_RESERVE_MS = 60000;
    // Floor for that draw: no point closer than this to a living player or recent spawn, as long as
    // some point of the map is that far; when none is, the farthest point. Metres. Code-only.
    static const float SPAWN_SAFE_DISTANCE_M = 40.0;
    // Grenade kill credit: an explosion damage or a death with no clear killer goes to whoever
    // pulled the pin of a grenade that blew up this close (metres) this recently (ms). Code-only.
    static const float GRENADE_BLAST_RADIUS_M = 20.0;
    static const int GRENADE_BLAST_WINDOW_MS = 1500;
    // A corpse from a death in an ACTIVE round keeps its weapons, mags and ammo and can be looted until
    // it is deleted this many seconds after the death (never before RespawnDelay + 5 s, the killer
    // camera). Code-only: no config key.
    static const int CORPSE_LOOT_SECONDS = 30;
    // Fresh-character routing (connect/respawn) runs one tick after creation, off the creation tick,
    // with no perceptible wait. GG-01v5: a participant respawn character is born at the gungame spawn
    // (pos override in OnClientNewEvent) and equipped during creation (StartingEquipSetup), so this
    // routing only does post-birth stat reset + HUD sync, not teleport/equip. ms.
    static const int FRESH_CHAR_ROUTE_DELAY_MS = 0;

    // F9: a map vote is only accepted for this long after OpenMapVote. The client uses the same
    // window to close the vote menu. Code-only constant: no config key.
    static const int MAP_VOTE_WINDOW_MS = 20000;
    // End-of-round control lock: the client leaves the character without input from the vote
    // opening until the next round is due (Autostart delay, never less than the vote window)
    // plus this margin for the round packet to arrive. ms. Code-only: no config key.
    static const int END_LOCK_GRACE_MS = 3000;
    // Last field of the KILLER_CAM payload: 0 no camera, 1 camera, ROUND_RESET the round-reset kill
    // (no camera). The new round has started, so the client drops the end-of-round lock at once
    // instead of keeping it on the new character until the round packet arrives.
    static const int KILLER_CAM_ROUND_RESET = 2;

    // F12 (D12): each vote row shows the game map around the arena. The server frames the bounding
    // box of every spawn point: half-extents scaled by MAP_VOTE_VIEW_SCALE, plus the spawn radius and
    // MAP_VOTE_VIEW_PAD_M, never below MAP_VOTE_VIEW_MIN_HALF_M. Metres. Code-only: no config key.
    // The client then zooms out by MAP_VOTE_VIEW_ZOOM_OUT: the one knob for how much map shows.
    // Roads at that distance need the MapDefaults values in NexoDM/config.cpp.
    static const float MAP_VOTE_VIEW_SCALE = 1.25;
    static const float MAP_VOTE_VIEW_PAD_M = 30.0;
    static const float MAP_VOTE_VIEW_MIN_HALF_M = 75.0;
    static const float MAP_VOTE_VIEW_ZOOM_OUT = 3.0;

    // Fixed play area (red wall). Auto radius = farthest spawn + SpawnRadius + ZONE_AUTO_PAD_M, at
    // least ZONE_MIN_RADIUS_M. The barrier is collision: invisible ZONE_COLLIDER_P3D boxes along the
    // circle, created locally with the same geometry on the server and on every client. Every
    // ZONE_CHECK_SEC the server syncs those boxes with the round and, only as a rescue for someone
    // who got through by a glitch, puts a participant found more than ZONE_RESCUE_MARGIN_M outside
    // back ZONE_PUSHBACK_M inside. Visual panels are ZONE_PANEL_WIDTH_M wide (the model's width) and
    // sunk ZONE_PANEL_SINK_M. Code-only: per-map overrides are ZoneCenter/ZoneRadius in config.json.
    static const float ZONE_AUTO_PAD_M = 40.0;
    static const float ZONE_MIN_RADIUS_M = 50.0;
    static const float ZONE_CHECK_SEC = 1.0;
    static const float ZONE_RESCUE_MARGIN_M = 5.0;
    static const float ZONE_PUSHBACK_M = 1.5;
    static const float ZONE_PANEL_WIDTH_M = 20.0;
    static const float ZONE_PANEL_SINK_M = 2.0;
    static const int ZONE_PANEL_MIN_COUNT = 8;
    static const string ZONE_WALL_P3D = "NexoDM\\data\\zonewall.p3d";
    // Collider: geometry-only box, 20.5 m wide (covers every chord, which is at most 20 m), 1 m thick,
    // 60 m tall, origin at the bottom centre. Its base goes ZONE_COLLIDER_SINK_M under the lower end
    // of its chord so no slope leaves a gap under it or a top low enough to jump.
    static const string ZONE_COLLIDER_P3D = "NexoDM\\data\\zonewall_col.p3d";
    static const float ZONE_COLLIDER_SINK_M = 20.0;
    static const float ZONE_COLLIDER_HALF_THICK_M = 0.5;

    // F7 short KO: on the server, this long after unconsciousness starts the shock is raised to
    // max so vanilla wakes the player (vanilla still enforces its own ~2 s minimum). Code-only
    // constant: no config key.
    // 30-nov: 5 s (was 1 s) - players were getting up too fast.
    static const int KO_WAKE_DELAY_MS = 5000;
    // F7 correction 1: while still unconscious, re-raise shock to max this often after the first
    // raise (a later hit can drop shock again before vanilla wakes the player), but never past
    // KO_WAKE_MAX_MS from the unconsciousness start, so the loop always terminates. Code-only.
    static const int KO_WAKE_REPEAT_MS = 500;
    static const int KO_WAKE_MAX_MS = 10000;

    static const string KEY_VERSION = "version";
    static const string KEY_CLOTHING_PRESET = "ClothingPreset";
    static const string KEY_LOADOUTS = "Loadouts";
    static const string KEY_ROUND_DURATION = "RoundDuration";
    static const string KEY_KILLS_TO_WIN = "KillsToWin";
    static const string KEY_RESPAWN_DELAY = "RespawnDelay";
    static const string KEY_MAX_PLAYERS = "MaxPlayers";
    static const string KEY_MIN_PLAYERS = "MinPlayersToScore";
    static const string KEY_MAPS = "Maps";
    static const string KEY_SPAWN_GROUPS = "SpawnGroups";
    static const string KEY_POINTS = "Points";
    static const string KEY_ZONE_CENTER = "ZoneCenter";
    static const string KEY_ZONE_RADIUS = "ZoneRadius";

    static const string CFG_VEHICLES = "CfgVehicles ";
    static const string COORD_SEPARATOR = ",";
    static const string DIGITS = "0123456789";
    static const string MINUS = "-";
    static const string DOT = ".";
    static const string LOG_PREFIX = "[NexoDM][Config] ";
    static const int LOG_RULE_INTERVAL_MS = 30000;

    static const string RULE_LOAD_FAILED = "E_CFG_LOAD_FAILED";
    static const string RULE_SAVE_FAILED = "E_CFG_SAVE_FAILED";
    static const string RULE_DIR_CREATE_FAILED = "E_CFG_DIR_CREATE_FAILED";
    static const string RULE_VERSION = "E_CFG_VERSION";
    static const string RULE_ROUND = "E_CFG_ROUND";
    static const string RULE_RESPAWN_DELAY = "E_CFG_RESPAWN_DELAY";
    static const string RULE_MAPS = "E_CFG_MAPS";
    static const string RULE_MAP_OTHER_WORLD = "W_CFG_MAP_OTHER_WORLD";
    static const string RULE_SPAWN = "E_CFG_SPAWN";
    static const string RULE_ZONE = "W_CFG_ZONE";
    static const string RULE_ZONE_SPAWN_OUTSIDE = "W_CFG_ZONE_SPAWN_OUTSIDE";
    static const string RULE_PRESET = "E_CFG_PRESET";
    static const string RULE_KNIFE_INVALID = "E_CFG_KNIFE_INVALID";
    static const string RULE_MAX_PLAYERS_INVALID = "E_CFG_MAX_PLAYERS_INVALID";
    static const string RULE_MIN_PLAYERS = "E_CFG_MIN_PLAYERS";
    static const string RULE_AUTOSTART_DELAY_INVALID = "E_CFG_AUTOSTART_DELAY_INVALID";
    static const string RULE_KILL_RECORDED = "KILL_RECORDED";
    static const string RULE_DEATH_RECORDED = "DEATH_RECORDED";
    static const string RULE_ASSIST_RECORDED = "ASSIST_RECORDED";
    static const string RULE_RESPAWN_EQUIPPED = "RESPAWN_EQUIPPED";
    static const string RULE_TIMEOUT_RECORDED = "TIMEOUT_RECORDED";

    static const string MSG_WINNER_PREFIX = "Ganador del Juego de Armas / Winner: ";
    static const string MSG_NO_WINNER = "Juego de Armas terminado sin ganador. / Match over, no winner.";
    static const string MSG_ROUND_STARTED = "Juego de Armas iniciado. / Match started.";
    static const string MSG_ROUND_STOPPED = "Juego de Armas detenido. / Match stopped.";
    static const string MSG_ROUND_START_REJECTED = "Ronda no iniciada: el config no es válido. Revisa el log del servidor. / Round not started: invalid config. Check the server log.";
    static const string MSG_ROUND_NEXT = "Siguiente mapa. / Next map.";
    static const string MSG_RESTART_LAST_ROUND = "Última ronda: el servidor se reinicia al terminar. / Last round: the server restarts when it ends.";
    static const string MSG_RESTART_AFTER_VOTE = "El servidor se reinicia al terminar la votación de mapa. / The server restarts when the map vote ends.";
    static const string MSG_RESTART_NOW = "Reiniciando el servidor. Vuelve a entrar en un par de minutos. / Restarting the server. Reconnect in a couple of minutes.";

    // F3 p1: chat commands (renamed from gungame/gungamestop).
    static const string CHAT_CMD_START = "nexodm";
    static const string CHAT_CMD_STOP = "nexodmstop";
    static const string CHAT_CMD_NEXT = "nexodmnext";

    // F3 p5: scoring.
    static const int POINTS_PER_KILL = 100;
    static const int POINTS_PER_ASSIST = 50;
}

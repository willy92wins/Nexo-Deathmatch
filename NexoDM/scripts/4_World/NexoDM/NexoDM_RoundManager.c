class NexoDM_PlayerEntry : Managed
{
    string steamId;
    int role;
    int kills;
    int assists;
    int deaths;
    int points;
    int lastPointsChangeMs;
    ref set<string> damagedBy;
    bool lastDamageWasKnife;
    int lastKnifeHitTimeMs;     // S5.5 KB1-B obs
    string lastKnifeKillerId;   // E2 kill-credit fallback (scripted knife death -> EEKilled killer=null)
    string lastAttackerId;      // Option A: last participant who damaged this player (any weapon); credits the "downer" when the death reports no killer (respawn-suicide while KO / bleed-out)
    int lastAttackerTimeMs;     // GetTime() of the lastAttackerId hit (kept for diagnosis; the credit has no time limit)
    string lastAttackerWeapon;  // class of what lastAttackerId hit with (weapon, grenade, melee item); empty for bare hands
    string playerName;

    void NexoDM_PlayerEntry()
    {
        steamId = string.Empty;
        role = NexoDM_Role.NONE;
        kills = 0;
        assists = 0;
        deaths = 0;
        points = 0;
        lastPointsChangeMs = 0;
        damagedBy = new set<string>();
        lastDamageWasKnife = false;
        lastKnifeHitTimeMs = 0;     // S5.5 KB1-B obs
        lastKnifeKillerId = string.Empty;
        lastAttackerId = string.Empty;
        lastAttackerTimeMs = 0;
        lastAttackerWeapon = string.Empty;
        playerName = string.Empty;
    }
}

// next_map.json (NexoDM_Constants.NEXT_MAP_PATH): the map the last vote before a scheduled restart
// picked. Written right before RequestExit, read and deleted by the first round after the restart.
class NexoDM_NextMapFile
{
    string MapName;
}

class NexoDM_VoteSlot : Managed
{
    string Name;
    string WorldName;
    float ViewX;
    float ViewZ;
    float ViewHalfX;
    float ViewHalfZ;
    float SpawnRadius;
    float ZoneX;
    float ZoneZ;
    float ZoneRadius;
    ref array<ref NexoDM_ParsedSpawnGroup> SpawnGroups;

    void NexoDM_VoteSlot(NexoDM_ParsedMap mapOption)
    {
        Name = mapOption.Name;
        WorldName = mapOption.WorldName;
        if (!mapOption.SpawnGroups)
            return;
        mapOption.GetVoteView(ViewX, ViewZ, ViewHalfX, ViewHalfZ);
        SpawnRadius = mapOption.SpawnRadius;
        ZoneX = mapOption.ZoneCenter[0];
        ZoneZ = mapOption.ZoneCenter[2];
        ZoneRadius = mapOption.ZoneRadius;

        SpawnGroups = new array<ref NexoDM_ParsedSpawnGroup>();
        for (int groupIndex = 0; groupIndex < mapOption.SpawnGroups.Count(); groupIndex = groupIndex + 1)
        {
            NexoDM_ParsedSpawnGroup group = mapOption.SpawnGroups.Get(groupIndex);
            if (!group)
            {
                SpawnGroups = null;
                return;
            }
            if (!group.Points)
            {
                SpawnGroups = null;
                return;
            }

            NexoDM_ParsedSpawnGroup frozen = new NexoDM_ParsedSpawnGroup();
            frozen.Name = group.Name;
            for (int pointIndex = 0; pointIndex < group.Points.Count(); pointIndex = pointIndex + 1)
                frozen.Points.Insert(group.Points.Get(pointIndex));
            SpawnGroups.Insert(frozen);
        }
    }

    // Snapshot the parsed arena; Validate replaces the cache and no live arrays may be retained.
    bool MatchesArena(NexoDM_ParsedMap mapOption)
    {
        if (!MatchesDisplay(mapOption))
            return false;
        // World is part of parsed identity, but is not sent in the vote options RPC.
        if (WorldName != mapOption.WorldName)
            return false;
        if (!SpawnGroups)
            return false;
        if (SpawnRadius != mapOption.SpawnRadius)
            return false;
        if (ZoneRadius != mapOption.ZoneRadius)
            return false;
        if (ZoneX != mapOption.ZoneCenter[0])
            return false;
        if (ZoneZ != mapOption.ZoneCenter[2])
            return false;
        if (SpawnGroups.Count() != mapOption.SpawnGroups.Count())
            return false;

        for (int groupIndex = 0; groupIndex < SpawnGroups.Count(); groupIndex = groupIndex + 1)
        {
            NexoDM_ParsedSpawnGroup frozen = SpawnGroups.Get(groupIndex);
            NexoDM_ParsedSpawnGroup live = mapOption.SpawnGroups.Get(groupIndex);
            if (!live)
                return false;
            if (!live.Points)
                return false;
            if (frozen.Name != live.Name)
                return false;
            if (frozen.Points.Count() != live.Points.Count())
                return false;
            for (int pointIndex = 0; pointIndex < frozen.Points.Count(); pointIndex = pointIndex + 1)
            {
                vector frozenPoint = frozen.Points.Get(pointIndex);
                vector livePoint = live.Points.Get(pointIndex);
                if (frozenPoint[0] != livePoint[0])
                    return false;
                if (frozenPoint[1] != livePoint[1])
                    return false;
                if (frozenPoint[2] != livePoint[2])
                    return false;
            }
        }
        return true;
    }

    bool MatchesDisplay(NexoDM_ParsedMap mapOption)
    {
        if (!mapOption)
            return false;
        if (!mapOption.SpawnGroups)
            return false;
        if (Name != mapOption.Name)
            return false;

        float x = 0;
        float z = 0;
        float halfX = 0;
        float halfZ = 0;
        mapOption.GetVoteView(x, z, halfX, halfZ);
        if (ViewX != x)
            return false;
        if (ViewZ != z)
            return false;
        if (ViewHalfX != halfX)
            return false;
        if (ViewHalfZ != halfZ)
            return false;
        return true;
    }
}

/*
Round flow:
IDLE | admin start or autostart with valid config | ACTIVE | every connected player becomes a participant, BeginRound.
IDLE | start with invalid config | IDLE | fail closed.
ACTIVE | connect or reconnect without entry | ACTIVE | role PARTICIPANT.
ACTIVE | timeout or admin stop | ENDED | then IDLE.
*/
class NexoDM_RoundManager : Managed
{
    protected static ref NexoDM_RoundManager s_Instance;

    protected int m_State;
    protected ref NexoDM_Config m_Config;
    protected ref Timer m_RoundTimer;
    protected ref Timer m_EndStateTimer;
    protected ref Timer m_FreezeTimer;
    protected ref Timer m_AutostartTimer;
    // Fixed play area: repeating check that keeps participants inside the active map's circle.
    protected ref Timer m_ZoneTimer;
    protected ref map<string, ref NexoDM_PlayerEntry> m_PlayerEntries;
    protected ref map<string, int> m_WarnLog;
    // GG-01v5: steamIds whose fresh respawn character was equipped DURING creation
    // (StartingEquipSetup -> EquipParticipantAtBirth). OnPlayerRespawn consumes this to skip the
    // post-creation teleport+wipe+equip path that desynced the loadout to observers.
    protected ref set<string> m_GG_BirthEquipped;
    // F10 D11: SteamIDs killed by the round reset in BeginRound. Their next death is consumed by
    // OnPlayerKilled without scoring (no death, kill, assist, leaderboard, killfeed or killer cam);
    // the new character arrives through the normal respawn path. Server only.
    protected ref set<string> m_RoundResetSteamIds;
    protected int m_SpawnRoundRobinIdx;
    // Spawns handed out in the last SPAWN_RECENT_MS (position + GetTime), see PickRandomSpawn.
    protected ref array<vector> m_RecentSpawnPos;
    protected ref array<int> m_RecentSpawnMs;
    // Birth spawn drawn in OnClientPrepareEvent, kept per SteamID so OnClientNewEvent creates the
    // character there instead of drawing a second time: one draw per birth. A second draw used to
    // block the first point as a recent spawn nobody stood on, and at round start the real spawns
    // ran out of free points. Kept while the point is still protected (SPAWN_RECENT_MS); cleared
    // when a round begins or ends.
    protected ref map<string, vector> m_BirthSpawnPos;
    protected ref map<string, int> m_BirthSpawnMs;
    // Grenade explosions of the last GRENADE_BLAST_WINDOW_MS: position, GetTime and the steam id of
    // whoever pulled the pin (OnGrenadeExplosion, read by RecentGrenadeUnpinnerNear).
    protected ref array<vector> m_GrenadeBlastPos;
    protected ref array<int> m_GrenadeBlastMs;
    protected ref array<string> m_GrenadeBlastIds;
    // Corpses of this round that still hold their weapons (see ScheduleCorpseAntiLoot); EndRound strips them.
    protected ref array<PlayerBase> m_LootableCorpses;
    protected int m_ActiveMapIndex;
    protected int m_PreviousMapIndex;
    protected bool m_FreezeActive;
    protected bool m_VoteOpen;
    protected int m_VoteSerial;
    protected int m_VoteOptionCount;
    protected ref array<ref NexoDM_VoteSlot> m_VoteSlots;
    protected int m_VoteOpenedMs;
    protected ref map<string, int> m_MapVotes;
    protected int m_RoundEndsAtMs;
    protected int m_HudTop5LastSendMs;
    protected int m_HudTop5Count;
    protected bool m_HudTop5Pending;
    protected ref array<string> m_HudTop5Ids;
    protected ref array<int> m_HudTop5Points;
    protected ref array<int> m_HudTop5Kills;
    protected ref array<int> m_HudTop5Deaths;
    protected ref array<int> m_HudTop5Assists;
    // Scheduled restart (config RestartAfterHours): mission time when the server booted (this
    // manager is created at MissionServer.OnInit), the shutdown latch and the exit timer.
    protected int m_BootMs;
    protected bool m_RestartRequested;
    // Set when a round starts that may end past RestartAfterHours: the server restarts after it,
    // whenever it ends, and its players see the notice on the HUD from the start.
    protected bool m_RestartAfterThisRound;
    protected ref Timer m_RestartTimer;
    // next_map.json is read by the first round of this process only.
    protected bool m_NextMapChecked;
    // Server performance line (PERF_LOG_INTERVAL_SEC): frames and seconds since the last line, and
    // the slowest frame in that window.
    protected int m_PerfFrames;
    protected float m_PerfSeconds;
    protected float m_PerfWorstFrameSec;
    // One GetPlayers snapshot shared by FindPlayerBySteamId inside a broadcast (BeginRosterScope /
    // EndRosterScope). Null outside a scope, so every other caller reads the live list as before.
    protected ref map<string, PlayerBase> m_RosterCache;
    protected int m_RosterDepth;

    void NexoDM_RoundManager()
    {
#ifdef SERVER
        m_State = NexoDM_State.IDLE;
        m_RoundTimer = new Timer();
        m_EndStateTimer = new Timer();
        m_FreezeTimer = new Timer();
        m_AutostartTimer = new Timer();
        m_ZoneTimer = new Timer();
        m_PlayerEntries = new map<string, ref NexoDM_PlayerEntry>;
        m_WarnLog = new map<string, int>;
        m_GG_BirthEquipped = new set<string>();
        m_RoundResetSteamIds = new set<string>();
        m_SpawnRoundRobinIdx = -1;
        m_ActiveMapIndex = 0;
        m_GrenadeBlastPos = new array<vector>();
        m_GrenadeBlastMs = new array<int>();
        m_GrenadeBlastIds = new array<string>();
        m_PreviousMapIndex = -1;
        m_FreezeActive = false;
        m_VoteOpen = false;
        m_VoteSerial = 0;
        m_VoteOptionCount = 0;
        m_VoteOpenedMs = 0;
        m_MapVotes = new map<string, int>;
        m_RoundEndsAtMs = 0;
        m_HudTop5LastSendMs = 0;
        m_HudTop5Count = -1;
        m_HudTop5Pending = false;
        m_HudTop5Ids = new array<string>;
        m_HudTop5Points = new array<int>;
        m_HudTop5Kills = new array<int>;
        m_HudTop5Deaths = new array<int>;
        m_HudTop5Assists = new array<int>;
        m_BootMs = 0;
        // R2: GetGame() in scripts/3_game/gameplay.c:636; CGame.GetTime() in scripts/3_game/global/game.c:1535.
        if (GetGame())
            m_BootMs = GetGame().GetTime();
        m_RestartRequested = false;
        m_RestartAfterThisRound = false;
        m_RestartTimer = new Timer();
        m_NextMapChecked = false;
        m_PerfFrames = 0;
        m_PerfSeconds = 0;
        m_PerfWorstFrameSec = 0;
        m_RosterCache = null;
        m_RosterDepth = 0;
#endif
    }

    static NexoDM_RoundManager GetInstance()
    {
#ifdef SERVER
        // R2: GetGame() in scripts/3_game/gameplay.c:636; DayZGame.IsDedicatedServer() in scripts/3_game/global/game.c:1127.
        DayZGame game = GetGame();
        if (!game)
            return null;

        if (!game.IsDedicatedServer())
            return null;

        if (!s_Instance)
        {
            s_Instance = new NexoDM_RoundManager();
            s_Instance.Init();
        }

        return s_Instance;
#else
        return null;
#endif
    }

    void Init()
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        EnsureCollections();
        EnsureTimers();
        // R2: Timer.Run(float,Managed,string,Param,bool) in scripts/3_game/tools/tools.c:595.
        m_ZoneTimer.Run(NexoDM_Constants.ZONE_CHECK_SEC, this, "TickZone", NULL, true);
#endif
    }

    // Fixed play area (server). The barrier is the collider ring NexoDM_ZoneWall builds here and on
    // every client from the same circle; this keeps the server ring in step with the round (active
    // map while ACTIVE, none otherwise). Rescue only: a living participant found more than
    // ZONE_RESCUE_MARGIN_M outside (a glitch through the wall) is put back ZONE_PUSHBACK_M inside,
    // on the same radial line, on the terrain.
    void TickZone()
    {
#ifdef SERVER
        NexoDM_ZoneWall wall = NexoDM_ZoneWall.Get();
        NexoDM_ParsedMap zoneMap = null;
        if (m_State == NexoDM_State.ACTIVE)
            zoneMap = GetActiveMap();
        if (!zoneMap || zoneMap.ZoneRadius <= 0)
        {
            if (wall)
                wall.SetZone(0, 0, 0);
            return;
        }
        if (wall)
            wall.SetZone(zoneMap.ZoneCenter[0], zoneMap.ZoneCenter[2], zoneMap.ZoneRadius);
        DayZGame game = GetGame();
        if (!game)
            return;

        float radius = zoneMap.ZoneRadius;
        float rescueRadius = radius + NexoDM_Constants.ZONE_RESCUE_MARGIN_M;
        float centerX = zoneMap.ZoneCenter[0];
        float centerZ = zoneMap.ZoneCenter[2];
        // One player list per tick; the role is the synced field ApplyRoleToPlayer sets.
        array<Man> players = new array<Man>();
        // R2: DayZGame.GetPlayers(out array<Man>) in scripts/3_game/global/game.c:945.
        game.GetPlayers(players);
        int index = 0;
        for (index = 0; index < players.Count(); index = index + 1)
        {
            PlayerBase player = PlayerBase.Cast(players.Get(index));
            if (!player || player.m_GG_Role != NexoDM_Role.PARTICIPANT)
                continue;
            // R2: Object.IsAlive() in scripts/3_game/entities/object.c:517.
            if (!player.IsAlive())
                continue;

            // R2: Object.GetPosition() in scripts/3_game/entities/object.c:287.
            vector pos = player.GetPosition();
            float dx = pos[0] - centerX;
            float dz = pos[2] - centerZ;
            float distSq = dx * dx + dz * dz;
            if (distSq <= rescueRadius * rescueRadius)
                continue;

            // R2: Math.Sqrt(float) in scripts/1_core/proto/enmath.c:305.
            float dist = Math.Sqrt(distSq);
            float inside = (radius - NexoDM_Constants.ZONE_PUSHBACK_M) / dist;
            float backX = centerX + dx * inside;
            float backZ = centerZ + dz * inside;
            // R2: CGame.SurfaceY(float,float) in scripts/3_game/global/game.c:1176.
            float backY = game.SurfaceY(backX, backZ);
            // R2: Vector(float,float,float) in scripts/1_core/proto/enmath3d.c:18;
            // Object.SetPosition(vector) in scripts/3_game/entities/object.c:294.
            player.SetPosition(Vector(backX, backY, backZ));
            string rescueMessage = "zone rescue: participant outside the wall by ";
            float outsideBy = dist - radius;
            rescueMessage = rescueMessage + outsideBy.ToString();
            rescueMessage = rescueMessage + " m";
            LogRound(rescueMessage);
        }
#endif
    }

    void StartGame()
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (m_State != NexoDM_State.IDLE)
        {
            string ignoredMessage = "start ignored: round is not idle";
            LogRound(ignoredMessage);
            return;
        }

        // A scheduled restart is shutting the server down: no round starts in the last seconds.
        if (m_RestartRequested)
        {
            string restartingMessage = "start ignored: server restart in progress";
            LogRound(restartingMessage);
            return;
        }

        StopTimer(m_EndStateTimer);
        // A start (manual or automatic) consumes any armed autostart attempt; ReturnToIdle
        // re-arms the unsupervised loop when the round is over.
        StopTimer(m_AutostartTimer);

        // F3 p1: load into a local so a failed Load() does not clobber a previously loaded
        // config; ScheduleAutostartIfEnabled below still needs GetAutostart() to re-arm.
        // R2: NexoDM_Config.Load() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:80.
        NexoDM_Config loadedConfig = NexoDM_Config.Load();
        if (!loadedConfig)
        {
            string loadMessage = "start rejected: config load failed";
            LogRound(loadMessage);
            m_State = NexoDM_State.IDLE;
            ScheduleAutostartIfEnabled("retry after rejected start");
            return;
        }
        m_Config = loadedConfig;

        // R2: NexoDM_Config.Validate() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:150.
        if (!m_Config.Validate())
        {
            string validateMessage = "start rejected: config validation failed";
            LogRound(validateMessage);
            m_State = NexoDM_State.IDLE;
            ScheduleAutostartIfEnabled("retry after rejected start");
            return;
        }

        // 4_World half of E_CFG_PRESET: 3_Game only checks non-empty names. CAMBIAR_* defaults do not resolve.
        if (!LoadoutPresetsExist())
        {
            string presetMessage = "start rejected: config preset missing";
            LogRound(presetMessage);
            m_State = NexoDM_State.IDLE;
            ScheduleAutostartIfEnabled("retry after rejected start");
            return;
        }

        // Placeholder names (CAMBIAR_*) in the RPT at round start.
        m_Config.LogPlaceholderWarnings();

        ResetStats();
        EnsureCollections();
        m_RoundResetSteamIds.Clear();
        // No previous spawn point this round. -1 so the first pick is not treated as a repeat of index 0.
        m_SpawnRoundRobinIdx = -1;
        EnrollConnectedParticipants();
        m_State = NexoDM_State.ACTIVE;
        // First round after a scheduled restart: the map the last vote picked. Before the vote
        // result, which is empty on a fresh server anyway.
        ConsumeNextMapFile();
        ApplyMapVoteResult();
        // Before BeginRound, so the round packets it sends already carry the restart notice.
        MarkLastRoundIfRestartDue();
        BeginRound();
        string startedMessage = "round entered active";
        LogRound(startedMessage);
#endif
    }

    void EndRound(string reason, string winnerSteamId)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (m_State == NexoDM_State.IDLE)
        {
            string idleMessage = "end ignored: already idle";
            LogRound(idleMessage);
            return;
        }

        if (m_State == NexoDM_State.ENDED)
        {
            string endedMessage = "end ignored: already ended";
            LogRound(endedMessage);
            return;
        }

        // Capture state before flipping to ENDED: only a round that reached ACTIVE announces a winner.
        bool wasActive = (m_State == NexoDM_State.ACTIVE);
        // Map index rotates below; the result screen names the map that just finished.
        string finishedMapName = string.Empty;
        if (wasActive)
        {
            NexoDM_ParsedMap finishedMap = GetActiveMap();
            if (finishedMap)
                finishedMapName = finishedMap.Name;
        }

        StopTimer(m_RoundTimer);
        StopTimer(m_EndStateTimer);
        StopTimer(m_FreezeTimer);

        m_State = NexoDM_State.ENDED;
        m_FreezeActive = false;
        RevertFreezeIfApplied();

        // F3 p6: choose the next round's active map now; BeginRound of the next round
        // teleports/equips everyone on m_ActiveMapIndex.
        if (wasActive && m_Config)
        {
            // R2: NexoDM_Config.GetValidMaps() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:327.
            array<ref NexoDM_ParsedMap> validMaps = m_Config.GetValidMaps();
            if (validMaps && validMaps.Count() > 0)
            {
                int mapCount = validMaps.Count();
                int finishedMapIndex = m_ActiveMapIndex;
                int oldPreviousIndex = m_PreviousMapIndex;
                m_ActiveMapIndex = PickNextMapIndex(mapCount, finishedMapIndex, oldPreviousIndex);
                m_PreviousMapIndex = finishedMapIndex;
            }
        }

        // One player list for the end-of-round broadcasts and the two per-participant loops below.
        BeginRosterScope();
        if (wasActive)
        {
            // Winner announce must run while entries still exist; ReturnToIdle
            // clears them 0.1s after ScheduleIdleReset below.
            AnnounceWinner(reason, winnerSteamId);
            // Drop the deferred flush before sending the final table, so it cannot fire in the next round.
            CancelHudTop5Flush();
            FlushHudTop5();
            // Round is already ENDED: remaining 0, active no. Participants still have their role.
            BroadcastHudRound();
            // Fichas still exist. Below MinPlayersToScore the file is left untouched.
            ApplyRoundToLeaderboard();
            BroadcastRoundResult(finishedMapName, winnerSteamId, reason);
            BroadcastGlobalTop10();
            OpenMapVote();
            AnnounceRestartAfterVoteIfDue();
        }

        // #6: strip weapons/mags/ammo from every connected participant now, so
        // nothing is kept through IDLE (BeginRound ground cleanup stays as-is).
        EnsureCollections();
        int wipeIndex = 0;
        for (wipeIndex = 0; wipeIndex < m_PlayerEntries.Count(); wipeIndex = wipeIndex + 1)
        {
            NexoDM_PlayerEntry wipeEntry = m_PlayerEntries.GetElement(wipeIndex);
            if (!wipeEntry || wipeEntry.role != NexoDM_Role.PARTICIPANT)
                continue;
            string wipeSteamId = m_PlayerEntries.GetKey(wipeIndex);
            PlayerBase wipePlayer = FindPlayerBySteamId(wipeSteamId);
            if (wipePlayer)
                WipeWeaponsOnly(wipePlayer);
        }
        // Same for the corpses of this round that can still be looted.
        StripLootableCorpses();
        // A birth spawn reserved in this arena must not be used in the next one.
        ClearBirthSpawnReservations();

        // Drop the synced participant role so the scoreboard gate closes with the round.
        EnsureCollections();
        int roleIndex = 0;
        for (roleIndex = 0; roleIndex < m_PlayerEntries.Count(); roleIndex = roleIndex + 1)
        {
            NexoDM_PlayerEntry roleEntry = m_PlayerEntries.GetElement(roleIndex);
            if (roleEntry && roleEntry.role != NexoDM_Role.NONE)
            {
                string roleSteamId = m_PlayerEntries.GetKey(roleIndex);
                ApplyRoleToOnlinePlayer(roleSteamId, NexoDM_Role.NONE);
            }
        }
        EndRosterScope();

        string safeReason = reason;
        if (safeReason == string.Empty)
            safeReason = "unknown";

        string message = "round ended: ";
        message = message + safeReason;
        LogRound(message);
        ScheduleIdleReset();
#endif
    }

    // Vote intake from a client MAP_VOTE_CAST. Every guard returns before storing anything.
    void OnMapVoteCast(PlayerIdentity sender, int serial, int index)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (!m_VoteOpen)
            return;

        if (!sender)
            return;

        // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
        string steamId = sender.GetPlainId();
        if (steamId == string.Empty)
            return;

        if (serial != m_VoteSerial)
            return;

        if (index < 0 || index >= m_VoteOptionCount)
            return;

        DayZGame voteGame = GetGame();
        if (!voteGame)
            return;
        // R2: DayZGame.GetTime() in scripts/3_game/global/game.c:1510.
        int nowMs = voteGame.GetTime();
        if (nowMs - m_VoteOpenedMs > NexoDM_Constants.MAP_VOTE_WINDOW_MS)
            return;

        EnsureCollections();
        // Same vote again: nothing changes, so no recount is broadcast.
        if (m_MapVotes.Contains(steamId) && m_MapVotes.Get(steamId) == index)
            return;

        // R2: map.Set(TKey,TValue) in scripts/1_core/proto/enscript.c:883.
        m_MapVotes.Set(steamId, index);
        BroadcastMapVoteCounts();
#endif
    }

    // Respawn request (MissionServer.OnClientRespawnEvent, after vanilla). Vanilla kills the body
    // only if it is unconscious or restrained when the server handles the request
    // (missionserver.c:635-641). With the short KO the player can wake up in between: the body
    // stays alive, nothing dies and whoever downed them gets no kill. A participant who asks for
    // Respawn during a round leaves no living body: it dies here and OnPlayerKilled scores it,
    // crediting the last attacker.
    void OnRespawnRequested(PlayerIdentity identity, PlayerBase player)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (m_State != NexoDM_State.ACTIVE)
            return;

        if (!identity || !player)
            return;

        // R2: Object.IsAlive() in scripts/3_game/entities/object.c:517.
        if (!player.IsAlive())
            return;

        // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
        string steamId = identity.GetPlainId();
        if (steamId == string.Empty)
            return;

        NexoDM_PlayerEntry entry = GetEntry(steamId);
        if (!entry || entry.role != NexoDM_Role.PARTICIPANT)
            return;

        // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
        Print("[NexoDM][RESPAWN] body still alive after the respawn request, killed: " + steamId);
        // R2: the vanilla respawn kill, player.SetHealth("", "", 0.0) in scripts/5_mission/mission/missionserver.c:641.
        player.SetHealth("", "", 0.0);
#endif
    }

    int GetState()
    {
        return m_State;
    }

    array<string> GetParticipantIds()
    {
        array<string> ids = new array<string>();
#ifdef SERVER
        EnsureCollections();
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (entry && entry.role == NexoDM_Role.PARTICIPANT)
            {
                string steamId = m_PlayerEntries.GetKey(index);
                ids.Insert(steamId);
            }
        }
#endif
        return ids;
    }

    // F-01: an entry only counts while its player is actually connected. A disconnected
    // participant's entry persists (entries are purged only on round reset), so liveness must be
    // checked at read time to avoid ghost slots / leaders / winners. O(players) per call; the
    // round is capped at MaxPlayers so the O(P^2) in the read loops below is trivial (P2-4 accepted).
    protected bool IsEntryOnline(NexoDM_PlayerEntry e)
    {
#ifdef SERVER
        if (!e)
            return false;
        if (e.steamId == string.Empty)
            return false;
        PlayerBase online = FindPlayerBySteamId(e.steamId);
        if (!online)
            return false;
        // R2: PlayerBase.IsPlayerDisconnected() in scripts/4_world/entities/manbase/playerbase.c:2638.
        if (online.IsPlayerDisconnected())
            return false;
        return true;
#else
        return false;
#endif
    }

    int CountParticipants()
    {
        int count = 0;
#ifdef SERVER
        EnsureCollections();
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (entry && entry.role == NexoDM_Role.PARTICIPANT && IsEntryOnline(entry))
                count = count + 1;
        }
#endif
        return count;
    }

    bool IsAdminSteamId(string steamId)
    {
#ifdef SERVER
        if (steamId == string.Empty)
            return false;

        if (!EnsureConfig())
            return false;

        // R2: NexoDM_Config.GetAdmins() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:253.
        array<string> admins = m_Config.GetAdmins();
        if (!admins)
            return false;

        int adminIndex = 0;
        for (adminIndex = 0; adminIndex < admins.Count(); adminIndex = adminIndex + 1)
        {
            string adminId = admins.Get(adminIndex);
            if (adminId == steamId)
                return true;
        }
#endif
        return false;
    }

    void ResetStats()
    {
#ifdef SERVER
        EnsureCollections();
        m_PlayerEntries.Clear();
        if (m_GG_BirthEquipped)
            m_GG_BirthEquipped.Clear();
#endif
    }

    void BeginRound()
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (m_State != NexoDM_State.ACTIVE)
            return;

        if (!EnsureConfig())
        {
            string noConfigMessage = "begin round rejected: config unavailable";
            LogRound(noConfigMessage);
            return;
        }

        EnsureTimers();
        EnsureCollections();
        StopTimer(m_FreezeTimer);

        // F3 p7: no weapon from the previous round survives on the ground of its arena.
        CleanupPreviousMapGroundWeapons();
        // The arena may have changed since a birth spawn was reserved.
        ClearBirthSpawnReservations();

        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (!entry)
                continue;

            if (entry.role == NexoDM_Role.NONE)
                continue;

            PlayerBase player = FindPlayerBySteamId(entry.steamId);
            if (!player)
            {
                string missingMessage = "begin skipped disconnected player ";
                missingMessage = missingMessage + entry.steamId;
                LogRound(missingMessage);
                continue;
            }

            // GG-04: never teleport/equip/freeze a corpse. The NEW character is routed into the
            // round by the OnClientNewEvent respawn path (GG-01).
            // R2: Object.IsAlive() in scripts/3_game/entities/object.c:523.
            if (!player.IsAlive())
            {
                string deadMessage = "begin skipped dead player ";
                deadMessage = deadMessage + entry.steamId;
                LogRound(deadMessage);
                continue;
            }

            // F10 D11: a player still alive from the previous round is killed so the new round starts
            // from a fresh character (full health, new weapon, default 1/2/3 shortcuts) through the
            // normal respawn path (OnClientNewEvent -> birth at the round spawn -> round equipment).
            // OnPlayerKilled consumes this death without scoring it.
            ResetKillForNewRound(player, entry.steamId);
        }

        // D1: no initial freeze or countdown; participants spawn free to move and shoot.
        m_FreezeActive = false;

        // I2: start the round-duration countdown; OnRoundTimeout ends the round by tiebreak.
        int roundDuration = m_Config.GetRoundDuration();
        float roundSeconds = roundDuration;
        string timeoutCallback = "OnRoundTimeout";
        m_RoundTimer.Run(roundSeconds, this, timeoutCallback, NULL, false);
        int nowMs = 0;
        if (GetGame())
            nowMs = GetGame().GetTime();
        m_RoundEndsAtMs = nowMs + (roundDuration * 1000);
        CancelHudTop5Flush();
        m_HudTop5Count = -1;
        m_HudTop5LastSendMs = nowMs - 1000;

        int hudIndex = 0;
        for (hudIndex = 0; hudIndex < m_PlayerEntries.Count(); hudIndex = hudIndex + 1)
        {
            NexoDM_PlayerEntry hudEntry = m_PlayerEntries.GetElement(hudIndex);
            if (!hudEntry || hudEntry.role != NexoDM_Role.PARTICIPANT)
                continue;
            PlayerBase hudPlayer = FindPlayerBySteamId(hudEntry.steamId);
            if (!hudPlayer || !hudPlayer.IsAlive())
                continue;
            hudPlayer.NexoDM_ResetVitalsSent();
            SendHudJoinState(hudPlayer, hudEntry);
        }
        BroadcastHudSelf();
#endif
    }

    void OnPlayerDamaged(PlayerBase victim, EntityAI source, int damageType)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (m_State != NexoDM_State.ACTIVE)
            return;

        if (!victim)
            return;

        PlayerIdentity victimIdentity = victim.GetIdentity();
        if (!victimIdentity)
            return;

        // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
        string victimId = victimIdentity.GetPlainId();
        if (victimId == string.Empty)
            return;

        NexoDM_PlayerEntry victimEntry = GetEntry(victimId);
        if (!victimEntry)
            return;

        if (victimEntry.role != NexoDM_Role.PARTICIPANT)
            return;

        if (!victimEntry.damagedBy)
            victimEntry.damagedBy = new set<string>();

        string knifeAttackerId = string.Empty;
        bool attackerIsParticipant = false;
        PlayerBase attacker = ResolveSourcePlayer(source);
        // Explosion damage whose source names nobody: whoever pulled the pin of a grenade that just
        // blew up next to the victim. R2: DamageType.EXPLOSION in scripts/3_game/damagesystem.c:14.
        if (!attacker && damageType == DamageType.EXPLOSION)
        {
            string blastAttackerId = RecentGrenadeUnpinnerNear(victim.GetPosition());
            if (blastAttackerId != string.Empty)
                attacker = FindPlayerBySteamId(blastAttackerId);
        }
        if (attacker)
        {
            PlayerIdentity attackerIdentity = attacker.GetIdentity();
            if (attackerIdentity)
            {
                string attackerId = attackerIdentity.GetPlainId();
                if (attackerId != string.Empty && attackerId != victimId)
                {
                    NexoDM_PlayerEntry attackerEntry = GetEntry(attackerId);
                    if (attackerEntry && attackerEntry.role == NexoDM_Role.PARTICIPANT)
                    {
                        attackerIsParticipant = true;
                        knifeAttackerId = attackerId;
                        // R2: set.Find/Insert in scripts/1_core/proto/enscript.c:730/:739.
                        if (victimEntry.damagedBy.Find(attackerId) < 0)
                            victimEntry.damagedBy.Insert(attackerId);
                    }
                }
            }
        }

        bool isKnife = false;
        if (attackerIsParticipant && EnsureConfig())
        {
            // R2: NexoDM_Config.GetKnife() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:270.
            string knife = m_Config.GetKnife();
            // R2: Object.IsKindOf(string) in scripts/3_game/entities/object.c:517.
            if (source && knife != string.Empty && source.IsKindOf(knife))
                isKnife = true;
        }

        victimEntry.lastDamageWasKnife = isKnife;
        if (isKnife)
        {
            // S5.5 KB1-B obs: marca de tiempo del ultimo cuchillazo (R2: DayZGame.GetTime() game.c:1510).
            victimEntry.lastKnifeHitTimeMs = GetGame().GetTime();
            // E2 kill-credit fallback: a scripted SetHealth(0) death yields EEKilled(killer=null),
            // so remember the knife attacker to re-credit the kill in OnPlayerKilled.
            victimEntry.lastKnifeKillerId = knifeAttackerId;
        }

        // Last-attacker credit: remember the last participant who damaged this player in this life
        // (ANY weapon) and what they hit with, to credit the kill in OnPlayerKilled when the death has
        // no clear killer - an unconscious player choosing Respawn (OnClientRespawnEvent ->
        // SetHealth(0), missionserver.c:641), a bleed-out, a fall. A real finisher is a valid killer,
        // so the fallback never overrides them. Self-damage and non-participants never land here.
        // R2: DayZGame.GetTime() in scripts/3_game/global/game.c:1510.
        if (attackerIsParticipant && knifeAttackerId != string.Empty)
        {
            victimEntry.lastAttackerId = knifeAttackerId;
            victimEntry.lastAttackerTimeMs = GetGame().GetTime();
            // EEHitBy source is the weapon / grenade / melee item, or the attacker's body for bare
            // hands (pluginadminlog.c:157-163 reads it the same way).
            victimEntry.lastAttackerWeapon = string.Empty;
            if (source && !PlayerBase.Cast(source))
                victimEntry.lastAttackerWeapon = source.GetType();
        }

        // E2 [verify in-game]: one-hit knife. Force the victim's health to 0 so any knife hit is
        // lethal when KnifeOneHit is set. SetHealth("","",0) reliably kills; the kill is re-credited
        // to the attacker in OnPlayerKilled via lastKnifeKillerId when EEKilled gives killer=null.
        // R2: EntityAI.SetHealth("","",0) in scripts/4_world/entities/explosivesbase/plastic_explosive.c:247.
        if (isKnife && m_Config.GetKnifeOneHit())
            victim.SetHealth("", "", 0);
#endif
    }

    void OnPlayerKilled(PlayerBase victim, Object killer)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (m_State != NexoDM_State.ACTIVE)
            return;

        if (!victim)
            return;

        // A logout death can arrive with GetIdentity() == null (killed during the logout timer, or
        // vanilla killing an unconscious player who disconnects). The steam id cached at equip still
        // identifies the participant, so the death is scored and the killer credited as usual.
        // Only the killer cam needs the live identity (SendKillerCam skips it).
        PlayerIdentity victimIdentity = victim.GetIdentity();
        string victimId = string.Empty;
        if (victimIdentity)
        {
            // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
            victimId = victimIdentity.GetPlainId();
        }

        // F10 D11: a death caused by the round reset is not scored and shows no killfeed or killer
        // cam; only the corpse anti-loot runs.
        if (ConsumeRoundResetDeath(victim, victimId))
        {
            bool resetCorpseLootable = false;
            ScheduleCorpseAntiLoot(victim, resetCorpseLootable);
            return;
        }

        bool scoreThisDeath = false;
        NexoDM_PlayerEntry victimEntry = null;
        if (victimIdentity && victimId != string.Empty)
        {
            victimEntry = GetEntry(victimId);
            if (!victimEntry)
                return;

            if (victimEntry.role != NexoDM_Role.PARTICIPANT)
                return;

            scoreThisDeath = true;
        }
        else
        {
            bool deadParticipant = false;
            if (victim.m_GG_Role == NexoDM_Role.PARTICIPANT)
                deadParticipant = true;

            if (victim.m_GG_SteamId != string.Empty)
            {
                NexoDM_PlayerEntry cachedEntry = GetEntry(victim.m_GG_SteamId);
                if (cachedEntry && cachedEntry.role == NexoDM_Role.PARTICIPANT)
                {
                    deadParticipant = true;
                    victimId = victim.m_GG_SteamId;
                    victimEntry = cachedEntry;
                    scoreThisDeath = true;
                }
            }

            if (!deadParticipant)
            {
                // TestMode=1: an AI survivor/dummy (no identity, never equipped as a participant)
                // killed by a participant counts as that participant's kill.
                if (!victimIdentity && victim.m_GG_SteamId == string.Empty && EnsureConfig() && m_Config.IsTestMode())
                    CreditTestModeKill(victim, killer);
                return;
            }
        }

        bool roundEndsByKills = false;
        string winningKillerId = string.Empty;
        if (scoreThisDeath)
        {
        victimEntry.deaths = victimEntry.deaths + 1;
        string deathDetail = "participant death recorded";
        LogRule(NexoDM_Constants.RULE_DEATH_RECORDED, deathDetail);

        PlayerBase killerPlayer = ResolveObjectPlayer(killer);
        string killerId = string.Empty;
        if (killerPlayer)
        {
            PlayerIdentity killerIdentity = killerPlayer.GetIdentity();
            if (killerIdentity)
                killerId = killerIdentity.GetPlainId();
        }

        // Grenade: the killer object is the grenade, with no owner. Whoever pulled the pin gets
        // the kill, by id, so it also counts when that player has no body online any more.
        if (killerId == string.Empty)
            killerId = GrenadeUnpinnerId(killer);

        // E2 fallback: a one-hit knife death (scripted SetHealth 0) reports EEKilled killer as
        // null OR as the victim itself (self-attributed scripted death), so both cases recover
        // the recorded knife attacker to credit the kill (kills counter).
        if ((killerId == string.Empty || killerId == victimId) && victimEntry.lastDamageWasKnife && victimEntry.lastKnifeKillerId != string.Empty)
        {
            killerId = victimEntry.lastKnifeKillerId;
            killerPlayer = FindPlayerBySteamId(killerId);
        }

        // Grenade blast: the killer is nobody or the victim, and a grenade blew up next to the
        // victim just now. Its unpinner gets the kill before the last-attacker credit below can
        // hand it to whoever hit the victim earlier (EEKilled may arrive before the lethal
        // EEHitBy, so lastAttackerId does not name the grenade yet). The victim's own grenade
        // leaves the death without a clear killer, as before.
        string blastKillerId = string.Empty;
        if ((killerId == string.Empty || killerId == victimId) && !victimEntry.lastDamageWasKnife)
        {
            blastKillerId = RecentGrenadeUnpinnerNear(victim.GetPosition());
            if (blastKillerId != string.Empty)
            {
                killerId = blastKillerId;
                killerPlayer = FindPlayerBySteamId(killerId);
            }
        }

        // Last-attacker credit: a death with no clear killer - the killer is nobody, the victim
        // itself or somebody who is not playing the round - goes to the last participant who damaged
        // the victim in this life, however long ago. Covers an unconscious player choosing Respawn
        // (OnClientRespawnEvent SetHealth(0)), a disconnect while unconscious, a bleed-out, a fall, the
        // victim's own grenade. A real finisher (participant killer) is never overridden.
        bool clearKiller = false;
        if (killerId != string.Empty && killerId != victimId)
        {
            NexoDM_PlayerEntry reportedEntry = GetEntry(killerId);
            if (reportedEntry && reportedEntry.role == NexoDM_Role.PARTICIPANT)
                clearKiller = true;
        }

        if (!clearKiller && victimEntry.lastAttackerId != string.Empty)
        {
            killerId = victimEntry.lastAttackerId;
            killerPlayer = FindPlayerBySteamId(killerId);
        }

        // One line per scored death on the server RPT: what the engine reported and who got it.
        // R2: Object.GetDebugName(Object) in scripts/3_game/entities/object.c:833.
        string killDiag = "[NexoDM][KILL] victim=" + victimId + " killer_obj=" + Object.GetDebugName(killer);
        killDiag = killDiag + " credited=" + killerId + " last_attacker=" + victimEntry.lastAttackerId;
        killDiag = killDiag + " last_weapon=" + victimEntry.lastAttackerWeapon;
        killDiag = killDiag + " grenade_blast=" + blastKillerId;
        // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
        Print(killDiag);

        // The killer may already be offline (left while the victim bled out or lay KO): the kill
        // still counts on their entry; only the killer cam needs the live body (creditedKiller).
        PlayerBase creditedKiller = null;
        if (killerId != string.Empty && killerId != victimId)
        {
            NexoDM_PlayerEntry killerEntry = GetEntry(killerId);
            if (killerEntry && killerEntry.role == NexoDM_Role.PARTICIPANT)
            {
                killerEntry.kills = killerEntry.kills + 1;
                AddPoints(killerEntry, NexoDM_Constants.POINTS_PER_KILL);
                creditedKiller = killerPlayer;
                winningKillerId = killerId;
                string killDetail = "participant kill recorded";
                LogRule(NexoDM_Constants.RULE_KILL_RECORDED, killDetail);
                AwardAssists(victimEntry, killerId);

                // F3 p4: first to KillsToWin ends the round at once.
                if (EnsureConfig() && killerEntry.kills >= m_Config.GetKillsToWin())
                    roundEndsByKills = true;
            }
        }

        // F3 p3: tell the victim who killed them (credited killer, incl. fallbacks above;
        // null/self -> 0,0 on the wire). Skipped on the round-ending kill: no respawn follows.
        if (!roundEndsByKills)
            SendKillerCam(victim, creditedKiller);

        PublishKillHud(victim, victimEntry, creditedKiller, winningKillerId, killer);

        // S5.5 KB1-A: consume-once - evita un credito stale entre kill y respawn (P2-2).
        victimEntry.lastDamageWasKnife = false;
        victimEntry.lastKnifeKillerId = string.Empty;
        // Consume the last-attacker credit too, so it is not reused on a later death.
        victimEntry.lastAttackerId = string.Empty;
        victimEntry.lastAttackerTimeMs = 0;
        victimEntry.lastAttackerWeapon = string.Empty;
        // F-15: clear the assist set at death too (it ran AwardAssists above). The set was only
        // cleared on respawn; a death not followed by a respawn-clear (round end / disconnect)
        // would otherwise re-award stale assists on the entry's next death.
        if (victimEntry.damagedBy)
            victimEntry.damagedBy.Clear();
        }

        // Corpse: a death in an ACTIVE round leaves a lootable body until it is deleted; any other
        // death is stripped of firearms/mags/ammo 1 s after death (the knife is kept, see
        // ShouldDeleteWeaponLoadoutItem). Also runs when identity is already gone (logout death).
        bool corpseLootable = false;
        if (m_State == NexoDM_State.ACTIVE)
            corpseLootable = true;
        ScheduleCorpseAntiLoot(victim, corpseLootable);

        // F3 p4: deferred to the end so death cleanup above is already scheduled.
        if (roundEndsByKills)
        {
            string killsReason = "kills_to_win";
            EndRound(killsReason, winningKillerId);
        }
#endif
    }

    // TestMode only: credit a participant for killing a non-player body. No death, assists,
    // killer cam or anti-loot for the AI; it does count toward KillsToWin.
    protected void CreditTestModeKill(PlayerBase victim, Object killer)
    {
#ifdef SERVER
        PlayerBase killerPlayer = ResolveObjectPlayer(killer);
        if (!killerPlayer || killerPlayer == victim)
            return;

        PlayerIdentity killerIdentity = killerPlayer.GetIdentity();
        if (!killerIdentity)
            return;

        // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
        string killerId = killerIdentity.GetPlainId();
        NexoDM_PlayerEntry killerEntry = GetEntry(killerId);
        if (!killerEntry || killerEntry.role != NexoDM_Role.PARTICIPANT)
            return;

        killerEntry.kills = killerEntry.kills + 1;
        AddPoints(killerEntry, NexoDM_Constants.POINTS_PER_KILL);
        string killDetail = "test mode kill recorded (AI victim)";
        LogRule(NexoDM_Constants.RULE_KILL_RECORDED, killDetail);

        string victimName = victim.GetDisplayName();
        string weaponClass = HudWeaponClass(killer, killerPlayer, null, string.Empty);
        BroadcastHudKill(killerIdentity.GetName(), victimName, weaponClass);
        BroadcastHudSelf();
        RequestHudTop5();

        if (EnsureConfig() && killerEntry.kills >= m_Config.GetKillsToWin())
        {
            string killsReason = "kills_to_win";
            EndRound(killsReason, killerId);
        }
#endif
    }

    // lootable: the corpse keeps its weapons, mags and ammo (and so does the ground around it) until
    // the body is deleted at max(CORPSE_LOOT_SECONDS, RespawnDelay + 5 s); EndRound strips it earlier
    // if the round ends first. Otherwise strip the corpse at 1 s, sweep the ground at 2 s, and delete
    // the body only after the killer camera can finish: max(10 s, RespawnDelay + 5 s).
    // A strip waits 1 s: deleting the weapons in the death tick races hand/weapon events the
    // victim's client (and remote clients) still have in flight for those items. Client crash
    // 2026-12-05 00:47 (HandEventTake.CanPerformEventEx, scripts/3_game/systems/inventory/hand_events.c:240,
    // null item 25 ms after death) and the remote "OnEventForRemoteWeapon - no entity in hands" errors.
    protected void ScheduleCorpseAntiLoot(PlayerBase victim, bool lootable)
    {
#ifdef SERVER
        if (!victim)
            return;

        vector deathPos = victim.GetPosition();
        int holdSeconds = 10;
        if (lootable)
        {
            holdSeconds = NexoDM_Constants.CORPSE_LOOT_SECONDS;
            TrackLootableCorpse(victim);
        }
        else
        {
            // R2: ScriptCallQueue.CallLater(func,int,bool,...) pattern in scripts/2_gamelib/tools.c:46.
            GetGame().GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(WipeCorpseWeapons, 1000, false, victim);
            GetGame().GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(CleanupDeathSite, 2000, false, deathPos);
        }

        if (m_Config)
        {
            // R2: NexoDM_Config.GetRespawnDelay() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:298.
            int camSeconds = m_Config.GetRespawnDelay() + 5;
            if (camSeconds > holdSeconds)
                holdSeconds = camSeconds;
        }
        int delayMs = holdSeconds * 1000;
        GetGame().GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(CleanupDeathFinal, delayMs, false, victim, deathPos);
#endif
    }

    protected void TrackLootableCorpse(PlayerBase corpse)
    {
#ifdef SERVER
        if (!corpse)
            return;
        if (!m_LootableCorpses)
            m_LootableCorpses = new array<PlayerBase>();

        // Bodies deleted meanwhile leave null entries behind.
        int pruneIndex = m_LootableCorpses.Count() - 1;
        while (pruneIndex >= 0)
        {
            if (!m_LootableCorpses.Get(pruneIndex))
            {
                // R2: array.Remove(int) in scripts/1_core/proto/enscript.c:463.
                m_LootableCorpses.Remove(pruneIndex);
            }
            pruneIndex = pruneIndex - 1;
        }

        // R2: array.Find(T) / array.Insert(T) in scripts/1_core/proto/enscript.c:394 / :407.
        if (m_LootableCorpses.Find(corpse) < 0)
            m_LootableCorpses.Insert(corpse);
#endif
    }

    protected void ForgetLootableCorpse(PlayerBase corpse)
    {
#ifdef SERVER
        if (!corpse)
            return;
        if (!m_LootableCorpses)
            return;
        int corpseSlot = m_LootableCorpses.Find(corpse);
        if (corpseSlot >= 0)
            m_LootableCorpses.Remove(corpseSlot);
#endif
    }

    // EndRound: the corpses of the round that can still be looted lose their firearms/mags/ammo at
    // 1 s and the ground around them is swept at 2 s, so nothing of this round is looted in the next
    // one. The delay is the one ScheduleCorpseAntiLoot uses: the round-ending kill calls this in its
    // own death tick. Each body is still deleted by its scheduled CleanupDeathFinal.
    protected void StripLootableCorpses()
    {
#ifdef SERVER
        if (!m_LootableCorpses)
            return;

        int corpseIndex = 0;
        for (corpseIndex = 0; corpseIndex < m_LootableCorpses.Count(); corpseIndex = corpseIndex + 1)
        {
            PlayerBase corpse = m_LootableCorpses.Get(corpseIndex);
            if (!corpse)
                continue;
            // R2: Object.IsAlive() in scripts/3_game/entities/object.c:523.
            if (corpse.IsAlive())
                continue;
            vector corpsePos = corpse.GetPosition();
            // R2: ScriptCallQueue.CallLater(func,int,bool,...) pattern in scripts/2_gamelib/tools.c:46.
            GetGame().GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(WipeCorpseWeapons, 1000, false, corpse);
            GetGame().GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(CleanupDeathSite, 2000, false, corpsePos);
        }
        // R2: array.Clear() in scripts/1_core/proto/enscript.c:385.
        m_LootableCorpses.Clear();
#endif
    }

    // F3 p7: delete loose firearms/mags/ammo on the ground of the PREVIOUS round's arena.
    // Zone = bounding box of that map's spawn points + 50 m, queried as centre + radius
    // (half the box diagonal + 50) through the same vanilla query the death sweep uses.
    void CleanupPreviousMapGroundWeapons()
    {
#ifdef SERVER
        if (!m_Config)
            return;

        if (m_PreviousMapIndex < 0)
            return;

        // R2: NexoDM_Config.GetValidMaps() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:327.
        array<ref NexoDM_ParsedMap> maps = m_Config.GetValidMaps();
        if (!maps || m_PreviousMapIndex >= maps.Count())
            return;

        NexoDM_ParsedMap prevMap = maps.Get(m_PreviousMapIndex);
        if (!prevMap || !prevMap.SpawnGroups)
            return;

        float minX = 0.0;
        float maxX = 0.0;
        float minZ = 0.0;
        float maxZ = 0.0;
        float sumY = 0.0;
        int pointTotal = 0;
        int gIdx = 0;
        for (gIdx = 0; gIdx < prevMap.SpawnGroups.Count(); gIdx = gIdx + 1)
        {
            NexoDM_ParsedSpawnGroup grp = prevMap.SpawnGroups.Get(gIdx);
            if (!grp || !grp.Points)
                continue;
            int pIdx = 0;
            for (pIdx = 0; pIdx < grp.Points.Count(); pIdx = pIdx + 1)
            {
                vector pt = grp.Points.Get(pIdx);
                if (pointTotal == 0)
                {
                    minX = pt[0];
                    maxX = pt[0];
                    minZ = pt[2];
                    maxZ = pt[2];
                }
                else
                {
                    if (pt[0] < minX)
                        minX = pt[0];
                    if (pt[0] > maxX)
                        maxX = pt[0];
                    if (pt[2] < minZ)
                        minZ = pt[2];
                    if (pt[2] > maxZ)
                        maxZ = pt[2];
                }
                sumY = sumY + pt[1];
                pointTotal = pointTotal + 1;
            }
        }

        if (pointTotal == 0)
            return;

        float centerX = (minX + maxX) * 0.5;
        float centerZ = (minZ + maxZ) * 0.5;
        float centerY = sumY / pointTotal;
        // R2: Math.Sqrt(float) in scripts/1_core/proto/enmath.c:305.
        float halfDiag = Math.Sqrt(((maxX - minX) * (maxX - minX)) + ((maxZ - minZ) * (maxZ - minZ))) * 0.5;
        float radius = halfDiag + 50.0;
        // R2: Vector(float,float,float) in scripts/1_core/proto/enmath3d.c:18.
        vector center = Vector(centerX, centerY, centerZ);

        DayZGame game = GetGame();
        if (!game)
            return;

        array<Object> objects = new array<Object>();
        array<CargoBase> proxyCargos = new array<CargoBase>();
        // R2: CGame.GetObjectsAtPosition3D(vector,float,out array<Object>,out array<CargoBase>) in scripts/3_game/global/game.c:930.
        game.GetObjectsAtPosition3D(center, radius, objects, proxyCargos);

        int objIndex = 0;
        for (objIndex = 0; objIndex < objects.Count(); objIndex = objIndex + 1)
        {
            ItemBase item = ItemBase.Cast(objects.Get(objIndex));
            // R2: EntityAI.GetHierarchyRootPlayer() in scripts/3_game/entities/entityai.c:877.
            if (item && !item.GetHierarchyRootPlayer() && ShouldDeleteWeaponLoadoutItem(item))
            {
                // R2: CGame.ObjectDelete(Object) in scripts/3_game/global/game.c:705.
                game.ObjectDelete(item);
            }
        }
#endif
    }

    // Death-site sweep: delete loose firearms/mags/ammo dropped on the ground near the death
    // (the knife and non-weapon loot are kept). Called ~2s after a participant death so a
    // weapon released from the hands has settled. Radius 5 m (in-game test 2026-06-11).
    void CleanupDeathSite(vector pos)
    {
#ifdef SERVER
        DayZGame game = GetGame();
        if (!game)
            return;

        array<Object> objects = new array<Object>();
        array<CargoBase> proxyCargos = new array<CargoBase>();
        // R2: CGame.GetObjectsAtPosition3D(vector,float,out array<Object>,out array<CargoBase>) in scripts/5_mission/gui/inventorynew/vicinityitemmanager.c:245.
        game.GetObjectsAtPosition3D(pos, 5.0, objects, proxyCargos);

        int objIndex = 0;
        for (objIndex = 0; objIndex < objects.Count(); objIndex = objIndex + 1)
        {
            ItemBase item = ItemBase.Cast(objects.Get(objIndex));
            // Loose ground weapon only: no owning player, and a firearm/mag/ammo (not the knife).
            // R2: EntityAI.GetHierarchyRootPlayer() in scripts/4_world/plugins/pluginbase/pluginrecipesmanager.c:407.
            if (item && !item.GetHierarchyRootPlayer() && ShouldDeleteWeaponLoadoutItem(item))
            {
                // R2: CGame.ObjectDelete(Object) in scripts/3_game/global/game.c:704.
                game.ObjectDelete(item);
            }
        }
#endif
    }

    // Final death cleanup (+10s): deletes the corpse (clothes and knife go with it) and sweeps
    // stray firearms/mags/ammo once more around the body's settled position - a ragdolled body
    // and its flung weapon can end up far from where the kill registered. Intentionally has no
    // round-state guard: a corpse from a round that just ended still gets removed.
    // Delayed anti-loot strip of a corpse (ScheduleCorpseAntiLoot). The corpse may be gone already.
    void WipeCorpseWeapons(PlayerBase corpse)
    {
#ifdef SERVER
        if (!corpse)
            return;

        // Never strip a living character (paranoia guard; the ref is captured at kill time).
        // R2: Object.IsAlive() in scripts/3_game/entities/object.c:523.
        if (corpse.IsAlive())
            return;

        WipeWeaponsOnly(corpse);
        NexoDM_Debug.Log("corpse weapons wiped 1s after death");
#endif
    }

    void CleanupDeathFinal(PlayerBase corpse, vector deathPos)
    {
#ifdef SERVER
        DayZGame game = GetGame();
        if (!game)
            return;

        vector sweepPos = deathPos;
        if (corpse)
        {
            // Never delete a living character (paranoia guard; the ref is captured at kill time).
            // R2: Object.IsAlive() in scripts/3_game/entities/object.c:523.
            if (corpse.IsAlive())
                return;

            sweepPos = corpse.GetPosition();
            ForgetLootableCorpse(corpse);
            // Recursive delete (attachments/cargo first, then the body) - same helper the
            // weapon wipe uses, valid for any entity tree.
            DeleteWeaponLoadoutEntityTree(corpse, game);
        }

        CleanupDeathSite(sweepPos);
        // R2: vector.Distance(vector,vector) in scripts/1_core/proto/enconvert.c:196.
        if (vector.Distance(sweepPos, deathPos) > 2.0)
            CleanupDeathSite(deathPos);
#endif
    }

    void AwardAssists(NexoDM_PlayerEntry victimEntry, string killerId)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (!victimEntry)
            return;

        if (!victimEntry.damagedBy)
            return;

        int index = 0;
        for (index = 0; index < victimEntry.damagedBy.Count(); index = index + 1)
        {
            // R2: set.Count/Get in scripts/1_core/proto/enscript.c:724/:731.
            string attackerId = victimEntry.damagedBy.Get(index);
            if (attackerId == killerId)
                continue;

            NexoDM_PlayerEntry attackerEntry = GetEntry(attackerId);
            if (attackerEntry && attackerEntry.role == NexoDM_Role.PARTICIPANT)
            {
                attackerEntry.assists = attackerEntry.assists + 1;
                AddPoints(attackerEntry, NexoDM_Constants.POINTS_PER_ASSIST);
                string assistDetail = "participant assist recorded";
                LogRule(NexoDM_Constants.RULE_ASSIST_RECORDED, assistDetail);
            }
        }
#endif
    }

    void OnPlayerRespawn(PlayerIdentity identity, PlayerBase player)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (!identity || !player)
            return;

        // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
        string steamId = identity.GetPlainId();
        if (steamId == string.Empty)
            return;

        SendMapVoteIfOpen(identity, player);

        // F10 D11: the new character has arrived; a reset death that never reached OnPlayerKilled must
        // not swallow a later real death.
        if (m_RoundResetSteamIds)
        {
            int resetIdx = m_RoundResetSteamIds.Find(steamId);
            if (resetIdx >= 0)
                m_RoundResetSteamIds.Remove(resetIdx);
        }

        NexoDM_PlayerEntry entry = GetEntry(steamId);
        if (!entry)
            return;

        RememberPlayerName(entry, identity);

        if (entry.role != NexoDM_Role.PARTICIPANT)
            return;

        if (m_State != NexoDM_State.ACTIVE)
            return;

        if (!EnsureConfig())
            return;

        // GG-01v5: a participant fresh character is born at the gungame spawn (pos override in
        // MissionServer.OnClientNewEvent) and equipped DURING creation (StartingEquipSetup ->
        // EquipParticipantAtBirth), so observers receive it already dressed. If that birth-equip ran,
        // skip the post-creation teleport+wipe+equip here (that was the GG-01..v4 path that desynced)
        // and only sync the HUD + reset death stats. Fallback (birth-equip did not run, e.g. a server
        // with custom spawn gear that bypasses StartingEquipSetup): equip here the old way.
        bool bornEquipped = false;
        if (m_GG_BirthEquipped)
        {
            int beIdx = m_GG_BirthEquipped.Find(steamId);
            if (beIdx >= 0)
            {
                m_GG_BirthEquipped.Remove(beIdx);
                bornEquipped = true;
            }
        }

        if (!bornEquipped)
        {
            vector spawn = PickRandomSpawn(player);
            // R2: Object.SetPosition(vector) in scripts/3_game/entities/object.c:300.
            player.SetPosition(spawn);
            // F4: wipe lives inside EquipPlayer, after both presets resolve.
            EquipPlayer(player, entry.role);
        }

        if (!entry.damagedBy)
            entry.damagedBy = new set<string>();

        // R2: set.Clear in scripts/1_core/proto/enscript.c:725.
        entry.damagedBy.Clear();
        entry.lastDamageWasKnife = false;
        entry.lastKnifeKillerId = string.Empty;
        entry.lastAttackerId = string.Empty;
        entry.lastAttackerTimeMs = 0;
        entry.lastAttackerWeapon = string.Empty;

        // F3 p8: a fresh character born during the freeze window stays frozen until EndFreeze.
        ApplyFreezeToPlayer(player);
        player.NexoDM_ResetVitalsSent();
        SendHudJoinState(player, entry);

        string respawnDetail = "participant respawn equipped";
        LogRule(NexoDM_Constants.RULE_RESPAWN_EQUIPPED, respawnDetail);
#endif
    }

    // Makes the freshly-spawned weapon ready: chamber (or fully load an EMPTY internal magazine for
    // shotguns/Mosin) + hotbar bind, DEFERRED one tick (GG_ReadyWeapon). Doing it synchronously right
    // after SpawnPreset is unsafe twice over: (1) on a participant birth-equip MakeWeaponReady runs
    // inside MissionServer.StartingEquipSetup (character creation), where a sync quickbar write broke
    // the gungame birth-spawn; (2) on a LIVE kill the just-swapped weapon's FSM is transient and the
    // chamber sometimes did not take ("some weapons unchambered" on knife kills). Re-fetching next tick
    // gives a stable weapon. (Full-auto force removed: raw SetMuzzleMode on both sides bypassed the FSM
    // sync path and desynced multi-mode weapons.) Server-only.
    protected void MakeWeaponReady(PlayerBase player)
    {
#ifdef SERVER
        if (!player)
            return;

        // R2: ScriptCallQueue.CallLater(func,int,bool,...) in scripts/2_gamelib/tools.c:61.
        GetGame().GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(GG_ReadyWeapon, 0, false, player);
#endif
    }

    // Next-tick equip callbacks bail out if the player is gone, pending delete, disconnected,
    // without identity, or the round already left ACTIVE.
    protected bool GG_DeferredEquipStillActive(PlayerBase player)
    {
        if (!player)
            return false;

        // R2: Object.IsAlive() in scripts/3_game/entities/object.c:523.
        if (!player.IsAlive())
            return false;

        // R2: EntityAI.IsSetForDeletion() in scripts/3_game/entities/entityai.c:812.
        if (player.IsSetForDeletion())
            return false;

        // R2: PlayerBase.IsPlayerDisconnected() in scripts/4_world/entities/manbase/playerbase.c:2638.
        if (player.IsPlayerDisconnected())
            return false;

        if (!player.GetIdentity())
            return false;

        if (m_State != NexoDM_State.ACTIVE)
            return false;

        return true;
    }

    // Deferred target of MakeWeaponReady (next tick = stable FSM): chamber the in-hands weapon (or
    // fully load an EMPTY internal magazine + chamber with one consistent ammo type) and bind it to
    // hotbar slot 1. Server-only.
    void GG_ReadyWeapon(PlayerBase player)
    {
#ifdef SERVER
        if (!GG_DeferredEquipStillActive(player))
            return;

        // The weapon usually spawns in hands, but LBmaster may have placed it in the inventory.
        // Fall back to scanning
        // the player for the (single, post-wipe) Weapon_Base so it is chambered + hotbar-bound wherever
        // it landed. R2: Man.GetEntityInHands() in scripts/3_game/entities/man.c:81.
        Weapon_Base wpn = Weapon_Base.Cast(player.GetEntityInHands());
        if (!wpn)
            wpn = FindPlayerWeapon(player);
        if (!wpn)
            return;

        // F4 r1 #2: a weapon found only by FindPlayerWeapon goes to the hands when they are empty, so the
        // participant spawns holding it. R2: Man.ServerTakeEntityToHands(EntityAI) in
        // scripts/3_game/entities/man.c:197.
        if (!player.GetEntityInHands() && wpn.GetHierarchyRootPlayer() == player)
            player.ServerTakeEntityToHands(wpn);
        int muzzle = wpn.GetCurrentMuzzle();
        // R2: Weapon.HasInternalMagazine/GetInternalMagazineCartridgeCount in
        // scripts/4_world/entities/core/inherited/weapon.c:106/111. Only fill an EMPTY internal mag:
        // FillInnerMagazine pushes max cartridges and would overfill a partially-loaded one.
        if (wpn.HasInternalMagazine(muzzle) && wpn.GetInternalMagazineCartridgeCount(muzzle) == 0)
        {
            // Pick a LETHAL chamberable ammo. FillInnerMagazine("") picks a RANDOM entry from the weapon's
            // chamberableFrom, and a shotgun's pool includes Ammo_12gaRubberSlug (non-lethal) - players
            // could not kill with it. GG_PickLethalChamberAmmo returns the first non-rubber entry, or ""
            // (let the engine randomize) for weapons whose pool has no rubber.
            string lethalAmmo = GG_PickLethalChamberAmmo(wpn);
            // R2: Weapon_Base.FillInnerMagazine(string,int) in weapon_base.c:839 — the given (lethal) ammo
            // fills the inner mag AND the chamber (WeaponWithAmmoFlags.CHAMBER, weapon_base.c:16).
            wpn.FillInnerMagazine(lethalAmmo, WeaponWithAmmoFlags.CHAMBER);
        }
        else
        {
            // R2: Weapon_Base.FillChamber(string ammoType = "", ...) in scripts/4_world/entities/firearms/weapon_base.c:921.
            // Same lethal pick as the internal-mag branch so "" cannot roll Ammo_12gaRubberSlug.
            string chamberAmmo = GG_PickLethalChamberAmmo(wpn);
            wpn.FillChamber(chamberAmmo);
        }

        // R2: Weapon.Synchronize() in scripts/4_world/entities/core/inherited/weapon.c:11.
        wpn.Synchronize();

        // R2: PlayerBase.SetQuickBarEntityShortcut(EntityAI,int,bool) in scripts/4_world/entities/manbase/playerbase.c:2232.
        player.SetQuickBarEntityShortcut(wpn, 0, true);
#endif
    }

    // Picks a LETHAL chamberable ammo class for the weapon, avoiding non-lethal rounds. The engine's
    // random pick (FillInnerMagazine/FillChamber with "") draws from the weapon's chamberableFrom, and a
    // shotgun's pool includes Ammo_12gaRubberSlug (non-lethal). Returns the first chamberableFrom entry
    // whose class name does not contain "Rubber", or "" (let the engine randomize) when the config is
    // empty or every entry is filtered out. Server-only.
    protected string GG_PickLethalChamberAmmo(Weapon_Base wpn)
    {
#ifdef SERVER
        if (!wpn)
            return "";

        // R2: CGame.ConfigGetTextArray(string,out TStringArray) in scripts/3_game/global/game.c:557;
        // chamberableFrom holds the weapon's compatible cartridge classes (dayzgame.c:3794).
        TStringArray chamberable = new TStringArray();
        string cfgPath = "CfgWeapons " + wpn.GetType() + " chamberableFrom";
        GetGame().ConfigGetTextArray(cfgPath, chamberable);

        int i = 0;
        for (i = 0; i < chamberable.Count(); i = i + 1)
        {
            string ammoName = chamberable.Get(i);
            // R2: string.Contains(string) in scripts/1_core/proto/enstring.c:286.
            if (ammoName != string.Empty && !ammoName.Contains("Rubber"))
                return ammoName;
        }
#endif
        return "";
    }

    // Returns the first Weapon_Base carried by the player (hands, attachments or cargo). After
    // WipeWeaponsOnly the only firearm on a participant is the freshly spawned weapon, so this
    // reliably locates it even when LBmaster placed it in the inventory instead of the hands
    // (knife-kill: the knife occupied the hands). Server-only.
    protected Weapon_Base FindPlayerWeapon(PlayerBase player)
    {
#ifdef SERVER
        if (!player)
            return null;

        // R2: EntityAI.GetInventory() in scripts/3_game/entities/entityai.c:1834.
        GameInventory inv = player.GetInventory();
        if (!inv)
            return null;

        array<EntityAI> items = new array<EntityAI>();
        // R2: GameInventory.EnumerateInventory(InventoryTraversalType,out array<EntityAI>) in scripts/3_game/systems/inventory/inventory.c:127; InventoryTraversalType.PREORDER in scripts/3_game/gameplay.c:7.
        inv.EnumerateInventory(InventoryTraversalType.PREORDER, items);
        int i = 0;
        for (i = 0; i < items.Count(); i = i + 1)
        {
            Weapon_Base w = Weapon_Base.Cast(items.Get(i));
            if (w)
                return w;
        }
#endif
        return null;
    }

    void OnPlayerReady(PlayerIdentity identity, PlayerBase player)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (!identity || !player)
            return;

        // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
        string steamId = identity.GetPlainId();
        if (steamId == string.Empty)
            return;

        SendMapVoteIfOpen(identity, player);

        if (m_State == NexoDM_State.IDLE || m_State == NexoDM_State.ENDED)
            return;

        if (m_State == NexoDM_State.ACTIVE)
        {
            NexoDM_PlayerEntry activeEntry = GetEntry(steamId);
            if (activeEntry)
                RememberPlayerName(activeEntry, identity);
            if (!activeEntry)
            {
                activeEntry = GetOrCreateEntry(steamId);
                activeEntry.role = NexoDM_Role.PARTICIPANT;
                RememberPlayerName(activeEntry, identity);
                if (player.IsAlive() && EnsureConfig())
                {
                    vector spawn = PickRandomSpawn(player);
                    player.SetPosition(spawn);
                    // F4: wipe lives inside EquipPlayer, after both presets resolve.
                    EquipPlayer(player, activeEntry.role);
                }
            }

            ApplyRoleToPlayer(player, activeEntry.role);
            // F3 p8: late join during the freeze window freezes like everyone else.
            if (activeEntry.role == NexoDM_Role.PARTICIPANT)
            {
                ApplyFreezeToPlayer(player);
                player.NexoDM_ResetVitalsSent();
                SendHudJoinState(player, activeEntry);
                BroadcastHudSelf();
            }
        }
#endif
    }

    void OnPlayerReconnect(PlayerIdentity identity, PlayerBase player)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (!identity || !player)
            return;

        SendMapVoteIfOpen(identity, player);

        // #9: a player frozen at disconnect stays frozen in the reconnect cache;
        // if no freeze is active now, thaw them (freeze paths below re-freeze if needed).
        if (!m_FreezeActive)
        {
            // R2: Entity.DisableSimulation(bool) in scripts/3_game/entities/entity.c:3.
            player.DisableSimulation(false);
            // R2: Object.SetAllowDamage(bool) in scripts/3_game/entities/object.c:1192.
            player.SetAllowDamage(true);
        }

        // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
        string steamId = identity.GetPlainId();
        if (steamId == string.Empty)
            return;

        NexoDM_PlayerEntry entry = GetEntry(steamId);
        if (entry)
        {
            RememberPlayerName(entry, identity);
            // F3 p8: reconnect in the EndRound->ReturnToIdle window (state ENDED, entries
            // not yet cleared) must end with role NONE, not the stale PARTICIPANT.
            if (m_State == NexoDM_State.ENDED || m_State == NexoDM_State.IDLE)
            {
                entry.role = NexoDM_Role.NONE;
                ApplyRoleToPlayer(player, NexoDM_Role.NONE);
                return;
            }

            ApplyRoleToPlayer(player, entry.role);
            if (entry.role == NexoDM_Role.PARTICIPANT && m_State == NexoDM_State.ACTIVE)
            {
                // F-07: re-equip so the reconnected participant's inventory matches the round loadout.
                if (EnsureConfig() && player.IsAlive())
                {
                    // F4: wipe lives inside EquipPlayer, after both presets resolve.
                    // R2: Object.IsAlive() in scripts/3_game/entities/object.c:523.
                    EquipPlayer(player, entry.role);
                }
                // F3 p8: reconnect during the freeze window freezes like everyone else.
                ApplyFreezeToPlayer(player);
                player.NexoDM_ResetVitalsSent();
                SendHudJoinState(player, entry);
                BroadcastHudSelf();
            }
            return;
        }

        if (m_State == NexoDM_State.ACTIVE)
        {
            entry = GetOrCreateEntry(steamId);
            entry.role = NexoDM_Role.PARTICIPANT;
            // F6 r2 #3: remember the name here too, so a reconnect-only participant who leaves before
            // EndRound still enters the leaderboard with a name.
            RememberPlayerName(entry, identity);
            if (player.IsAlive() && EnsureConfig())
            {
                vector spawn = PickRandomSpawn(player);
                player.SetPosition(spawn);
                // F4: wipe lives inside EquipPlayer, after both presets resolve.
                EquipPlayer(player, entry.role);
            }
            ApplyRoleToPlayer(player, entry.role);
            // F3 p8: new participant via reconnect during the freeze window freezes too.
            ApplyFreezeToPlayer(player);
            player.NexoDM_ResetVitalsSent();
            SendHudJoinState(player, entry);
            BroadcastHudSelf();
            return;
        }

        // F1 (was m_PendingPublicCleanup, GG-07/F-22): a participant who logged out during a round and
        // reconnects after it ended gets the same PlayerBase back with its synced role still PARTICIPANT;
        // reset it so the client does not keep the scoreboard open and polling while IDLE.
        ApplyRoleToPlayer(player, NexoDM_Role.NONE);
#endif
    }

    protected void AnnounceWinner(string reason, string winnerSteamId)
    {
#ifdef SERVER
        string adminStop = "admin_stop";
        string adminNext = "admin_next";
        if (reason == adminStop || reason == adminNext)
            return;

        string winnerName = GetPlayerName(winnerSteamId);
        string message;
        if (winnerName == string.Empty)
        {
            message = NexoDM_Constants.MSG_NO_WINNER;
        }
        else
        {
            message = NexoDM_Constants.MSG_WINNER_PREFIX;
            message = message + winnerName;
        }

        // 3_Game bus -> 5_Mission listener -> LBChatHandler.SendSimpleChatMessage (broadcast).
        NexoDM_AnnounceBus.Raise(null, message, true);
#endif
    }

    // G3-G5: answer a client's SCOREBOARD_REQ with the participant table (server-authoritative).
    // Serialized as count + per-row [name, kills, assists, deaths, points, isMe]; the client
    // reads the same order in NexoDM_PlayerBase.NexoDM_HandleScoreboardDataRPC.
    void OnScoreboardRequest(PlayerIdentity sender)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (!sender)
            return;

        // R2: PlayerIdentity.GetPlayer() in scripts/3_game/gameplay.c:374-375.
        map<string, PlayerBase> rosterByIdentity = null;
        PlayerBase target = PlayerBase.Cast(sender.GetPlayer());
        if (!target)
        {
            // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
            string steamId = sender.GetPlainId();
            if (steamId != string.Empty)
            {
                rosterByIdentity = BuildParticipantRosterByIdentity(GetGame());
                rosterByIdentity.Find(steamId, target);
            }
        }

        if (!target)
            return;

        EnsureCollections();

        // G5/access gate: only serve the participant table during an active round, and only to a
        // participant (blocks the empty-board-refresh-forever when idle).
        if (m_State != NexoDM_State.ACTIVE)
            return;

        NexoDM_PlayerEntry senderEntry = GetEntry(sender.GetPlainId());
        if (!senderEntry || senderEntry.role != NexoDM_Role.PARTICIPANT)
            return;

        // Collect participants then rank them by the tiebreak (kills>assists>deaths) so the
        // scoreboard Rank column is meaningful. Selection sort, best first (count <= MaxPlayers).
        array<NexoDM_PlayerEntry> ranked = new array<NexoDM_PlayerEntry>;
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry counted = m_PlayerEntries.GetElement(index);
            // F-01: only rank participants whose player is connected (no ghost rows).
            if (!counted || counted.role != NexoDM_Role.PARTICIPANT)
                continue;
            if (counted.steamId == string.Empty)
                continue;
            if (!rosterByIdentity)
                rosterByIdentity = BuildParticipantRosterByIdentity(GetGame());
            PlayerBase matched = null;
            if (!rosterByIdentity.Find(counted.steamId, matched))
                continue;
            if (!matched || matched.IsPlayerDisconnected())
                continue;
            ranked.Insert(counted);
        }

        int a = 0;
        int b = 0;
        for (a = 0; a < ranked.Count(); a = a + 1)
        {
            int best = a;
            for (b = a + 1; b < ranked.Count(); b = b + 1)
            {
                if (IsBetterByTiebreak(ranked.Get(b), ranked.Get(best)))
                    best = b;
            }
            if (best != a)
            {
                NexoDM_PlayerEntry swap = ranked.Get(a);
                ranked.Set(a, ranked.Get(best));
                ranked.Set(best, swap);
            }
        }

        ScriptRPC rpc = new ScriptRPC();
        int count = ranked.Count();
        // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57 (raw primitives/strings).
        rpc.Write(count);

        string senderSteamId = sender.GetPlainId();

        for (a = 0; a < count; a = a + 1)
        {
            NexoDM_PlayerEntry entry = ranked.Get(a);
            string name = string.Empty;
            PlayerBase namedPlayer = null;
            rosterByIdentity.Find(entry.steamId, namedPlayer);
            if (namedPlayer)
            {
                PlayerIdentity namedIdentity = namedPlayer.GetIdentity();
                if (namedIdentity)
                    name = namedIdentity.GetName();
            }
            int rKills = entry.kills;
            int rAssists = entry.assists;
            int rDeaths = entry.deaths;
            int rPoints = entry.points;
            int isMe = 0;
            if (entry.steamId == senderSteamId)
                isMe = 1;

            rpc.Write(name);
            rpc.Write(rKills);
            rpc.Write(rAssists);
            rpc.Write(rDeaths);
            rpc.Write(rPoints);
            rpc.Write(isMe);
        }

        // R2: ScriptRPC.Send(Object,int,bool,PlayerIdentity) in scripts/3_game/gameplay.c:117.
        rpc.Send(target, NexoDM_RPC.SCOREBOARD_DATA, true, sender);
#endif
    }

    // F3 p6: pure map rotation. Depends only on its arguments and Math.RandomInt.
    // count>=3: random index that is neither current nor previous; count==2: the other;
    // count<=1: the same (0). Out-of-range current (first round) picks any index.
    int PickNextMapIndex(int count, int current, int previous)
    {
        if (count <= 1)
            return 0;

        if (current < 0 || current >= count)
        {
            // R2: Math.RandomInt(int,int) max-exclusive in scripts/1_core/proto/enmath.c:38.
            return Math.RandomInt(0, count);
        }

        if (count == 2)
        {
            if (current == 0)
                return 1;
            return 0;
        }

        int picked = current;
        int guard = 0;
        while (guard < 64)
        {
            // R2: Math.RandomInt(int,int) max-exclusive in scripts/1_core/proto/enmath.c:38.
            picked = Math.RandomInt(0, count);
            if (picked != current && picked != previous)
                return picked;
            guard = guard + 1;
        }
        // #7: deterministic fallback - first index distinct from current and previous.
        int fallback = 0;
        for (fallback = 0; fallback < count; fallback = fallback + 1)
        {
            if (fallback != current && fallback != previous)
                return fallback;
        }
        return picked;
    }

    // D5: pure vote tally. Unknown/empty input falls back to the rotation pick. Ties are broken
    // randomly among the tied indices; no votes also falls back.
    int PickVotedMapIndex(array<int> counts, int fallback)
    {
        if (!counts || counts.Count() == 0)
            return fallback;

        int maxVotes = 0;
        int index = 0;
        for (index = 0; index < counts.Count(); index = index + 1)
        {
            int value = counts.Get(index);
            if (value > maxVotes)
                maxVotes = value;
        }

        if (maxVotes <= 0)
            return fallback;

        array<int> tied = new array<int>();
        for (index = 0; index < counts.Count(); index = index + 1)
        {
            if (counts.Get(index) == maxVotes)
                tied.Insert(index);
        }

        if (tied.Count() == 0)
            return fallback;

        if (tied.Count() == 1)
            return tied.Get(0);

        // R2: Math.RandomInt(int,int) max-exclusive in scripts/1_core/proto/enmath.c:38.
        int choice = Math.RandomInt(0, tied.Count());
        return tied.Get(choice);
    }

    // D5/D8: count the stored votes into one bucket per option. Shared by the result pick
    // (ApplyMapVoteResult) and the live broadcast (BroadcastMapVoteCounts) so both agree.
    protected array<int> BuildMapVoteCounts()
    {
        array<int> counts = new array<int>();
#ifdef SERVER
        int optionIndex = 0;
        for (optionIndex = 0; optionIndex < m_VoteOptionCount; optionIndex = optionIndex + 1)
            counts.Insert(0);

        int keyIndex = 0;
        for (keyIndex = 0; keyIndex < m_MapVotes.Count(); keyIndex = keyIndex + 1)
        {
            int votedIndex = m_MapVotes.GetElement(keyIndex);
            if (votedIndex < 0 || votedIndex >= counts.Count())
                continue;
            int current = counts.Get(votedIndex);
            counts.Set(votedIndex, current + 1);
        }
#endif
        return counts;
    }

    // D5: consume the vote tally right before BeginRound. Runs only on the path that reaches
    // BeginRound (StartGame already rejected every other start). The rotation fallback was set in EndRound.
    // Check the advertised slots by value: Validate() replaces the live map cache.
    protected bool VoteSlotsMatch(array<ref NexoDM_ParsedMap> maps)
    {
        // One comparison per statement (#67 -> #85).
        if (!maps)
            return false;
        if (!m_VoteSlots)
            return false;
        if (m_VoteOptionCount <= 0)
            return false;
        if (m_VoteSlots.Count() != m_VoteOptionCount)
            return false;
        if (maps.Count() < m_VoteOptionCount)
            return false;

        int i = 0;
        for (i = 0; i < m_VoteOptionCount; i = i + 1)
        {
            NexoDM_ParsedMap mapOption = maps.Get(i);
            if (!mapOption)
                return false;
            NexoDM_VoteSlot announced = m_VoteSlots.Get(i);
            if (!announced)
                return false;

            if (!announced.MatchesArena(mapOption))
                return false;

            // Include maps outside the advertised prefix: promoting a lookalike is unsafe.
            for (int candidate = 0; candidate < maps.Count(); candidate = candidate + 1)
            {
                if (candidate == i)
                    continue;
                if (announced.MatchesDisplay(maps.Get(candidate)))
                    return false;
            }
        }
        return true;
    }

    protected void ApplyMapVoteResult()
    {
#ifdef SERVER
        if (!m_VoteOpen)
            return;

        EnsureCollections();

        array<int> counts = BuildMapVoteCounts();
        int voteCount = 0;
        int countIndex = 0;
        for (countIndex = 0; countIndex < counts.Count(); countIndex = countIndex + 1)
            voteCount = voteCount + counts.Get(countIndex);

        array<ref NexoDM_ParsedMap> validMaps = null;
        if (m_Config)
            validMaps = m_Config.GetValidMaps();

        if (!VoteSlotsMatch(validMaps))
        {
            string staleMessage = "vote ignored: advertised map options changed or are ambiguous";
            LogRule("W_VOTE_STALE", staleMessage);
        }
        else
        {
            int fallback = m_ActiveMapIndex;
            int picked = PickVotedMapIndex(counts, fallback);
            m_ActiveMapIndex = picked;
            string resultMessage = "index ";
            resultMessage = resultMessage + picked.ToString();
            resultMessage = resultMessage + " votes ";
            resultMessage = resultMessage + voteCount.ToString();
            LogRule("VOTE_RESULT", resultMessage);
        }

        m_VoteOpen = false;
        m_MapVotes.Clear();
        m_VoteOptionCount = 0;
        m_VoteSlots = null;
#endif
    }

    protected NexoDM_ParsedMap GetActiveMap()
    {
        if (!m_Config)
            return null;

        // R2: NexoDM_Config.GetValidMaps() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:327.
        array<ref NexoDM_ParsedMap> maps = m_Config.GetValidMaps();
        if (!maps || maps.Count() == 0)
            return null;

        int idx = m_ActiveMapIndex;
        if (idx < 0 || idx >= maps.Count())
            idx = 0;
        return maps.Get(idx);
    }

    // Spawn choice (see SPAWN_FAR_FRACTION). Distances are measured to every living
    // player and from every spawn handed out in the last SPAWN_RECENT_MS (a character being created
    // is not in GetPlayers yet, and at round start everybody is placed within the same second).
    // Picks at random among the far points (never closer than SPAWN_SAFE_DISTANCE_M), leaving out the
    // one used last; if that leaves none, one of the points farthest from everybody, at random. ignorePlayer: the living
    // character being moved, if any.
    protected vector PickRandomSpawn(PlayerBase ignorePlayer = null)
    {
        DayZGame game = GetGame();
        if (!game)
        {
            // R2: Vector(float,float,float) in scripts/1_core/proto/enmath3d.c:18.
            return Vector(0, 0, 0);
        }

        // F3 p6: the active arena is m_ActiveMapIndex (rotated in EndRound). GetActiveMap is null
        // without a config or without valid maps.
        NexoDM_ParsedMap activeMap = GetActiveMap();
        if (!activeMap || !activeMap.SpawnGroups || activeMap.SpawnGroups.Count() == 0)
        {
            // R2: CGame.SurfaceY(float,float) in scripts/3_game/global/game.c:1162.
            float emptyY = game.SurfaceY(0, 0);
            return Vector(0, emptyY, 0);
        }

        array<vector> blockers = new array<vector>();
        CollectSpawnBlockers(game, ignorePlayer, blockers);

        array<vector> allPoints = new array<vector>();
        array<float> allDistSq = new array<float>();
        array<int> freeFlat = new array<int>();
        bool haveBest = false;
        float bestDistSq = 0;
        int bestFlat = -1;
        vector bestPoint = vector.Zero;
        int totalPoints = 0;
        int groupIndex = 0;
        for (groupIndex = 0; groupIndex < activeMap.SpawnGroups.Count(); groupIndex = groupIndex + 1)
        {
            NexoDM_ParsedSpawnGroup group = activeMap.SpawnGroups.Get(groupIndex);
            if (!group || !group.Points)
                continue;

            int pointIndex = 0;
            for (pointIndex = 0; pointIndex < group.Points.Count(); pointIndex = pointIndex + 1)
            {
                vector candidate = group.Points.Get(pointIndex);
                float candidateDistSq = NearestBlockerDistSq(candidate, blockers);
                if (!haveBest || candidateDistSq > bestDistSq)
                {
                    haveBest = true;
                    bestDistSq = candidateDistSq;
                    bestFlat = totalPoints;
                    bestPoint = candidate;
                }
                allPoints.Insert(candidate);
                allDistSq.Insert(candidateDistSq);
                totalPoints = totalPoints + 1;
            }
        }

        if (!haveBest)
        {
            float groupY = game.SurfaceY(0, 0);
            return Vector(0, groupY, 0);
        }

        // The draw is among the far points only: those at least SPAWN_FAR_FRACTION of the best
        // distance away from everybody, never the point used last. With nobody alive every point
        // ties, so the draw is over the whole map.
        float farSq = bestDistSq * NexoDM_Constants.SPAWN_FAR_FRACTION * NexoDM_Constants.SPAWN_FAR_FRACTION;
        // Never closer than SPAWN_SAFE_DISTANCE_M while some point is that far. When none is, no point
        // passes the draw and the farthest one is used below.
        float safeSq = NexoDM_Constants.SPAWN_SAFE_DISTANCE_M * NexoDM_Constants.SPAWN_SAFE_DISTANCE_M;
        if (farSq < safeSq)
            farSq = safeSq;
        int flatIndex = 0;
        for (flatIndex = 0; flatIndex < totalPoints; flatIndex = flatIndex + 1)
        {
            if (flatIndex == m_SpawnRoundRobinIdx)
                continue;
            if (allDistSq.Get(flatIndex) < farSq)
                continue;
            freeFlat.Insert(flatIndex);
        }

        vector base = bestPoint;
        int pickedFlat = bestFlat;
        float pickedDistSq = bestDistSq;
        if (freeFlat.Count() > 0)
        {
            // R2: Math.RandomInt(int,int) max-exclusive in scripts/1_core/proto/enmath.c:38.
            int freeChoice = Math.RandomInt(0, freeFlat.Count());
            pickedFlat = freeFlat.Get(freeChoice);
            base = allPoints.Get(pickedFlat);
            // Same blocker snapshot used to score every candidate above.
            pickedDistSq = allDistSq.Get(pickedFlat);
        }
        else
        {
            // No point passes the draw: among the points farthest from everybody, the ones handed out
            // the fewest times, at random. When the round start hands out more spawns than the arena
            // has points they are all at 0 m, and taking the first of them sent everyone left to
            // that same point.
            array<int> tiedFlat = new array<int>();
            int fewestOnPoint = -1;
            for (flatIndex = 0; flatIndex < totalPoints; flatIndex = flatIndex + 1)
            {
                if (allDistSq.Get(flatIndex) < bestDistSq)
                    continue;
                int onPoint = CountBlockersOnPoint(allPoints.Get(flatIndex), blockers);
                bool fewerOnPoint = false;
                if (fewestOnPoint < 0)
                    fewerOnPoint = true;
                if (onPoint < fewestOnPoint)
                    fewerOnPoint = true;
                if (fewerOnPoint)
                {
                    // R2: array.Clear() in scripts/1_core/proto/enscript.c:385.
                    tiedFlat.Clear();
                    fewestOnPoint = onPoint;
                }
                if (onPoint > fewestOnPoint)
                    continue;
                tiedFlat.Insert(flatIndex);
            }
            if (tiedFlat.Count() > 1)
            {
                // R2: array.Find(T) in scripts/1_core/proto/enscript.c:394.
                int lastTied = tiedFlat.Find(m_SpawnRoundRobinIdx);
                // R2: array.Remove(int) in scripts/1_core/proto/enscript.c:463.
                if (lastTied >= 0)
                    tiedFlat.Remove(lastTied);
            }
            int tiedChoice = Math.RandomInt(0, tiedFlat.Count());
            pickedFlat = tiedFlat.Get(tiedChoice);
            base = allPoints.Get(pickedFlat);
        }
        m_SpawnRoundRobinIdx = pickedFlat;
        RememberSpawn(game, base);

        string spawnMsg = "[NexoDM][SPAWN] point " + pickedFlat.ToString() + "/" + totalPoints.ToString();
        spawnMsg = spawnMsg + " far=" + freeFlat.Count().ToString();
        spawnMsg = spawnMsg + " blockers=" + blockers.Count().ToString();
        if (blockers.Count() > 0)
        {
            // R2: Math.Sqrt(float) in scripts/1_core/proto/enmath.c:172.
            float pickedDist = Math.Sqrt(pickedDistSq);
            spawnMsg = spawnMsg + " nearest_m=" + pickedDist.ToString();
        }
        // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
        Print(spawnMsg);

        float radius = activeMap.SpawnRadius;
        float minRadius = 0.0 - radius;
        // R2: Math.RandomFloat(float,float) in scripts/1_core/proto/enmath.c:91.
        float dx = Math.RandomFloat(minRadius, radius);
        float dz = Math.RandomFloat(minRadius, radius);
        float x = base[0] + dx;
        float z = base[2] + dz;
        // Y stays the configured point. SurfaceY would drop players under the road mesh.
        float y = base[1];
        // R2: Vector(float,float,float) in scripts/1_core/proto/enmath3d.c:18.
        return Vector(x, y, z);
    }

    // Positions a new spawn should stay away from: every living player (dead bodies and the
    // character being moved do not count) and the spawns handed out in the last SPAWN_RECENT_MS.
    protected void CollectSpawnBlockers(DayZGame game, PlayerBase ignorePlayer, array<vector> blockers)
    {
        if (!game || !blockers)
            return;

        array<Man> players = new array<Man>();
        // R2: DayZGame.GetPlayers(out array<Man>) in scripts/3_game/global/game.c:947.
        game.GetPlayers(players);
        int playerIndex = 0;
        for (playerIndex = 0; playerIndex < players.Count(); playerIndex = playerIndex + 1)
        {
            Man man = players.Get(playerIndex);
            if (!man)
                continue;
            if (ignorePlayer && man == ignorePlayer)
                continue;
            // R2: Object.IsAlive() in scripts/3_game/entities/object.c:517.
            if (!man.IsAlive())
                continue;
            // R2: Object.GetPosition() in scripts/3_game/entities/object.c:287.
            blockers.Insert(man.GetPosition());
        }

        if (!m_RecentSpawnPos || !m_RecentSpawnMs)
            return;
        // R2: DayZGame.GetTime() in scripts/3_game/global/game.c:1510.
        int nowMs = game.GetTime();
        int recentIndex = m_RecentSpawnPos.Count() - 1;
        while (recentIndex >= 0)
        {
            int ageMs = nowMs - m_RecentSpawnMs.Get(recentIndex);
            if (ageMs < 0 || ageMs > NexoDM_Constants.SPAWN_RECENT_MS)
            {
                // R2: array.RemoveOrdered(int) in scripts/1_core/proto/enscript.c:470.
                m_RecentSpawnPos.RemoveOrdered(recentIndex);
                m_RecentSpawnMs.RemoveOrdered(recentIndex);
            }
            else
            {
                blockers.Insert(m_RecentSpawnPos.Get(recentIndex));
            }
            recentIndex = recentIndex - 1;
        }

        // Birth spawns reserved and not yet used: their character is still loading. A younger
        // reservation is already among the recent spawns above, so only the older ones are added.
        if (!m_BirthSpawnPos || !m_BirthSpawnMs)
            return;
        int reserveIndex = 0;
        // R2: map.Count() :852, map.GetKey(int) :897 in scripts/1_core/proto/enscript.c.
        for (reserveIndex = 0; reserveIndex < m_BirthSpawnPos.Count(); reserveIndex = reserveIndex + 1)
        {
            string reserveId = m_BirthSpawnPos.GetKey(reserveIndex);
            int reserveMs = 0;
            if (!m_BirthSpawnMs.Find(reserveId, reserveMs))
                continue;
            int reserveAgeMs = nowMs - reserveMs;
            if (reserveAgeMs <= NexoDM_Constants.SPAWN_RECENT_MS)
                continue;
            if (reserveAgeMs > NexoDM_Constants.BIRTH_SPAWN_RESERVE_MS)
                continue;
            // R2: map.GetElement(int) in scripts/1_core/proto/enscript.c:887.
            blockers.Insert(m_BirthSpawnPos.GetElement(reserveIndex));
        }
    }

    protected void RememberSpawn(DayZGame game, vector spawnPoint)
    {
        if (!game)
            return;
        if (!m_RecentSpawnPos)
            m_RecentSpawnPos = new array<vector>();
        if (!m_RecentSpawnMs)
            m_RecentSpawnMs = new array<int>();
        m_RecentSpawnPos.Insert(spawnPoint);
        m_RecentSpawnMs.Insert(game.GetTime());
    }

    // Blockers standing on the point itself (within 1 m): a recent spawn is stored as the exact point,
    // so this counts how many times the point was handed out in the last SPAWN_RECENT_MS.
    protected int CountBlockersOnPoint(vector point, array<vector> blockers)
    {
        int onPoint = 0;
        if (!blockers)
            return onPoint;
        int blockerIndex = 0;
        for (blockerIndex = 0; blockerIndex < blockers.Count(); blockerIndex = blockerIndex + 1)
        {
            float blockerSq = vector.DistanceSq(point, blockers.Get(blockerIndex));
            if (blockerSq < 1.0)
                onPoint = onPoint + 1;
        }
        return onPoint;
    }

    // Squared distance from a point to the nearest blocker; with no blockers, farther than any map.
    protected float NearestBlockerDistSq(vector point, array<vector> blockers)
    {
        float nearestSq = 999999999.0;
        if (!blockers)
            return nearestSq;
        int blockerIndex = 0;
        for (blockerIndex = 0; blockerIndex < blockers.Count(); blockerIndex = blockerIndex + 1)
        {
            // R2: vector.DistanceSq(vector,vector) in scripts/1_core/proto/enconvert.c:210.
            float blockerSq = vector.DistanceSq(point, blockers.Get(blockerIndex));
            if (blockerSq < nearestSq)
                nearestSq = blockerSq;
        }
        return nearestSq;
    }

    // E_CFG_PRESET in 4_World. 3_Game has already rejected empty names. A missing LBmaster preset rejects the round.
    protected bool LoadoutPresetsExist()
    {
        if (!m_Config)
            return false;

        // No Trim here: look up the exact string EquipPlayer will spawn, so a name that only resolves after
        // trimming fails closed instead of passing validation and spawning players without the preset.
        string clothing = m_Config.GetClothingPreset();
        array<string> loadouts = m_Config.GetLoadouts();
        bool resolved = true;

        if (!LB_PresetLoader.Get)
        {
            LogMissingPreset(NexoDM_Constants.KEY_CLOTHING_PRESET, clothing);
            if (loadouts)
            {
                int missingIndex = 0;
                for (missingIndex = 0; missingIndex < loadouts.Count(); missingIndex = missingIndex + 1)
                    LogMissingPreset(NexoDM_Constants.KEY_LOADOUTS, loadouts.Get(missingIndex));
            }
            return false;
        }

        // R2: LB_PresetLoader.GetPreset(string) in LBmaster_Core/scripts/4_World/LBmaster_Core/Config/LB_PresetLoader.c:146.
        LB_PresetBase clothingPreset = LB_PresetLoader.Get.GetPreset(clothing);
        if (!clothingPreset)
        {
            LogMissingPreset(NexoDM_Constants.KEY_CLOTHING_PRESET, clothing);
            resolved = false;
        }

        if (loadouts)
        {
            int nameIndex = 0;
            for (nameIndex = 0; nameIndex < loadouts.Count(); nameIndex = nameIndex + 1)
            {
                string loadoutName = loadouts.Get(nameIndex);
                LB_PresetBase loadoutPreset = LB_PresetLoader.Get.GetPreset(loadoutName);
                if (!loadoutPreset)
                {
                    LogMissingPreset(NexoDM_Constants.KEY_LOADOUTS, loadoutName);
                    resolved = false;
                }
            }
        }

        return resolved;
    }

    // One line per missing preset. Prefix is the config log, not RoundManager, and it is not rate-limited.
    protected void LogMissingPreset(string fieldName, string presetName)
    {
        string trimmedName = presetName.Trim();
        string message = NexoDM_Constants.LOG_PREFIX;
        message = message + NexoDM_Constants.RULE_PRESET;
        message = message + " ";
        message = message + fieldName;
        message = message + " ";
        message = message + trimmedName;
        // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
        Print(message);
    }

    protected void WipeInventory(PlayerBase player)
    {
        if (!player)
            return;

        DayZGame game = GetGame();
        if (!game)
            return;

        // HM prior art: hands to attachments to cargo wipe in _recovered/HM_Core_Module/Scripts/HM_Battle_Royale/MissionServer.c:1158-1193.
        // R2: Man.GetHumanInventory() in scripts/3_game/entities/man.c:79.
        HumanInventory humanInventory = player.GetHumanInventory();
        if (humanInventory)
        {
            // R2: HumanInventory.GetEntityInHands() in scripts/3_game/systems/inventory/humaninventory.c:16.
            EntityAI handItem = humanInventory.GetEntityInHands();
            if (handItem)
            {
                // R2: CGame.ObjectDelete(Object) in scripts/3_game/global/game.c:704.
                game.ObjectDelete(handItem);
            }
        }

        // R2: EntityAI.GetInventory() in scripts/3_game/entities/entityai.c:1834.
        GameInventory inventory = player.GetInventory();
        if (!inventory)
            return;

        // R2: GameInventory.AttachmentCount() in scripts/3_game/systems/inventory/inventory.c:205.
        int attachmentCount = inventory.AttachmentCount();
        int attachmentIndex = 0;
        for (attachmentIndex = attachmentCount - 1; attachmentIndex >= 0; attachmentIndex = attachmentIndex - 1)
        {
            // R2: GameInventory.GetAttachmentFromIndex(int) in scripts/3_game/systems/inventory/inventory.c:220.
            EntityAI attachment = inventory.GetAttachmentFromIndex(attachmentIndex);
            if (attachment)
            {
                WipeEntityCargo(attachment);
                // R2: CGame.ObjectDelete(Object) in scripts/3_game/global/game.c:704.
                game.ObjectDelete(attachment);
            }
        }

        WipeEntityCargo(player);
    }

    void WipeWeaponsOnly(PlayerBase player)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (!player)
            return;

        if (!m_Config)
            return;

        DayZGame game = GetGame();
        if (!game)
            return;

        // R2: Man.GetHumanInventory() in scripts/3_game/entities/man.c:79.
        HumanInventory humanInventory = player.GetHumanInventory();
        if (humanInventory)
        {
            // R2: HumanInventory.GetEntityInHands() in scripts/3_game/systems/inventory/humaninventory.c:16.
            EntityAI handItem = humanInventory.GetEntityInHands();
            if (ShouldDeleteWeaponLoadoutItem(handItem))
            {
                DeleteWeaponLoadoutEntityTree(handItem, game);
            }
            else
            {
                WipeWeaponLoadoutChildren(handItem, game);
            }
        }

        WipeWeaponLoadoutChildren(player, game);
#endif
    }

    protected void WipeEntityCargo(EntityAI container)
    {
        if (!container)
            return;

        DayZGame game = GetGame();
        if (!game)
            return;

        // R2: EntityAI.GetInventory() in scripts/3_game/entities/entityai.c:1834.
        GameInventory inventory = container.GetInventory();
        if (!inventory)
            return;

        // R2: GameInventory.GetCargo() in scripts/3_game/systems/inventory/inventory.c:138.
        CargoBase cargo = inventory.GetCargo();
        if (!cargo)
            return;

        // R2: CargoBase.GetItemCount() in scripts/3_game/systems/inventory/cargo.c:28.
        int cargoCount = cargo.GetItemCount();
        int cargoIndex = 0;
        for (cargoIndex = cargoCount - 1; cargoIndex >= 0; cargoIndex = cargoIndex - 1)
        {
            // R2: CargoBase.GetItem(int) in scripts/3_game/systems/inventory/cargo.c:32.
            EntityAI cargoItem = cargo.GetItem(cargoIndex);
            if (cargoItem)
            {
                // R2: CGame.ObjectDelete(Object) in scripts/3_game/global/game.c:704.
                game.ObjectDelete(cargoItem);
            }
        }
    }

    protected void WipeWeaponLoadoutChildren(EntityAI container, DayZGame game)
    {
        if (!container)
            return;

        if (!game)
            return;

        // R2: EntityAI.GetInventory() in scripts/3_game/entities/entityai.c:1834.
        GameInventory inventory = container.GetInventory();
        if (!inventory)
            return;

        // R2: GameInventory.AttachmentCount() in scripts/3_game/systems/inventory/inventory.c:205.
        int attachmentCount = inventory.AttachmentCount();
        int attachmentIndex = 0;
        for (attachmentIndex = attachmentCount - 1; attachmentIndex >= 0; attachmentIndex = attachmentIndex - 1)
        {
            // R2: GameInventory.GetAttachmentFromIndex(int) in scripts/3_game/systems/inventory/inventory.c:220.
            EntityAI attachment = inventory.GetAttachmentFromIndex(attachmentIndex);
            if (!attachment)
                continue;

            if (ShouldDeleteWeaponLoadoutItem(attachment))
            {
                DeleteWeaponLoadoutEntityTree(attachment, game);
            }
            else
            {
                WipeWeaponLoadoutChildren(attachment, game);
            }
        }

        // R2: GameInventory.GetCargo() in scripts/3_game/systems/inventory/inventory.c:138.
        CargoBase cargo = inventory.GetCargo();
        if (!cargo)
            return;

        // R2: CargoBase.GetItemCount() in scripts/3_game/systems/inventory/cargo.c:28.
        int cargoCount = cargo.GetItemCount();
        int cargoIndex = 0;
        for (cargoIndex = cargoCount - 1; cargoIndex >= 0; cargoIndex = cargoIndex - 1)
        {
            // R2: CargoBase.GetItem(int) in scripts/3_game/systems/inventory/cargo.c:32.
            EntityAI cargoItem = cargo.GetItem(cargoIndex);
            if (!cargoItem)
                continue;

            if (ShouldDeleteWeaponLoadoutItem(cargoItem))
            {
                DeleteWeaponLoadoutEntityTree(cargoItem, game);
            }
            else
            {
                WipeWeaponLoadoutChildren(cargoItem, game);
            }
        }
    }

    protected void DeleteWeaponLoadoutEntityTree(EntityAI item, DayZGame game)
    {
        if (!item)
            return;

        if (!game)
            return;

        // ObjectDelete is native and does not document script-visible cascade for inventory children,
        // so S4 deletes weapon children explicitly before deleting the parent.
        // R2: EntityAI.GetInventory() in scripts/3_game/entities/entityai.c:1834.
        GameInventory inventory = item.GetInventory();
        if (inventory)
        {
            // R2: GameInventory.AttachmentCount() in scripts/3_game/systems/inventory/inventory.c:205.
            int attachmentCount = inventory.AttachmentCount();
            int attachmentIndex = 0;
            for (attachmentIndex = attachmentCount - 1; attachmentIndex >= 0; attachmentIndex = attachmentIndex - 1)
            {
                // R2: GameInventory.GetAttachmentFromIndex(int) in scripts/3_game/systems/inventory/inventory.c:220.
                EntityAI attachment = inventory.GetAttachmentFromIndex(attachmentIndex);
                DeleteWeaponLoadoutEntityTree(attachment, game);
            }

            // R2: GameInventory.GetCargo() in scripts/3_game/systems/inventory/inventory.c:138.
            CargoBase cargo = inventory.GetCargo();
            if (cargo)
            {
                // R2: CargoBase.GetItemCount() in scripts/3_game/systems/inventory/cargo.c:28.
                int cargoCount = cargo.GetItemCount();
                int cargoIndex = 0;
                for (cargoIndex = cargoCount - 1; cargoIndex >= 0; cargoIndex = cargoIndex - 1)
                {
                    // R2: CargoBase.GetItem(int) in scripts/3_game/systems/inventory/cargo.c:32.
                    EntityAI cargoItem = cargo.GetItem(cargoIndex);
                    DeleteWeaponLoadoutEntityTree(cargoItem, game);
                }
            }
        }

        // R2: CGame.ObjectDelete(Object) in scripts/3_game/global/game.c:704.
        game.ObjectDelete(item);
    }

    protected bool ShouldDeleteWeaponLoadoutItem(EntityAI item)
    {
        if (!item)
            return false;

        if (m_Config)
        {
            // R2: NexoDM_Config.GetKnife() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:270.
            string knife = m_Config.GetKnife();
            // R2: Object.IsKindOf(string) in scripts/3_game/entities/object.c:517.
            if (knife != string.Empty && item.IsKindOf(knife))
                return false;
        }

        string weaponBase = "Weapon_Base";
        // R2: Weapon_Base bound to config class in scripts/4_world/entities/firearms/weapon_base.c:36-38.
        if (item.IsKindOf(weaponBase))
            return true;

        string magazineBase = "Magazine_Base";
        // R2: Magazine_Base typedef in scripts/4_world/entities/itembase/magazine/magazine.c:1.
        if (item.IsKindOf(magazineBase))
            return true;

        string ammunitionBase = "Ammunition_Base";
        // R2: Ammunition_Base extends Magazine_Base in scripts/4_world/entities/itembase/magazine/ammunitionpiles.c:2.
        if (item.IsKindOf(ammunitionBase))
            return true;

        string ammoBox = "Box_Base";
        // R2: Box_Base (ammo boxes) in scripts/4_world/entities/itembase/ammoboxes.c:1-16.
        if (item.IsKindOf(ammoBox))
            return true;

        return false;
    }

    protected bool EquipPlayer(PlayerBase player, int role)
    {
        if (!player)
            return false;

        if (!m_Config)
            return false;

        if (role != NexoDM_Role.PARTICIPANT)
            return false;

        // F4: resolve clothing and one random loadout BEFORE wiping. A miss logs and leaves the
        // inventory untouched (SpawnPreset only adds).
        // R2: NexoDM_Config.GetClothingPreset() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:265.
        string clothing = m_Config.GetClothingPreset();
        // R2: NexoDM_Config.GetLoadouts() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:270.
        array<string> guns = m_Config.GetLoadouts();
        if (clothing == string.Empty)
        {
            LogRule("PRESET_RESOLVE_FAILED_CLOTHING", clothing);
            return false;
        }

        if (!guns || guns.Count() <= 0)
        {
            LogRule("PRESET_RESOLVE_FAILED_GUN", "");
            return false;
        }

        // R2: Math.RandomInt(int,int) max-exclusive in scripts/1_core/proto/enmath.c:38.
        int gunIndex = Math.RandomInt(0, guns.Count());
        string gunName = guns.Get(gunIndex);

        if (!LB_PresetLoader.Get)
        {
            LogRule("PRESET_LOADER_UNAVAILABLE_CLOTHING", clothing);
            LogRule("PRESET_LOADER_UNAVAILABLE_GUN", gunName);
            return false;
        }

        // R2: LB_PresetLoader.GetPreset(string) in LBmaster_Core/scripts/4_World/LBmaster_Core/Config/LB_PresetLoader.c:146.
        LB_PresetBase clothingPreset = LB_PresetLoader.Get.GetPreset(clothing);
        if (!clothingPreset)
        {
            LogRule("PRESET_RESOLVE_FAILED_CLOTHING", clothing);
            return false;
        }

        LB_PresetBase gunPreset = LB_PresetLoader.Get.GetPreset(gunName);
        if (!gunPreset)
        {
            LogRule("PRESET_RESOLVE_FAILED_GUN", gunName);
            return false;
        }

        WipeInventory(player);
        // R2: LB_PresetBase.SpawnPreset(PlayerBase,EntityAI) in LBmaster_Core/scripts/4_World/LBmaster_Core/Struct/LB_PresetBase.c:138.
        clothingPreset.SpawnPreset(player, player);
        gunPreset.SpawnPreset(player, player);
        // Chamber + load the freshly spawned weapon and bind it to the hotbar.
        MakeWeaponReady(player);

        // Knife (hotbar slot 2) + bandage (hotbar slot 3) are inventory items - NOT visible to other
        // clients - so both their CREATION and their bind are DEFERRED off this frame (3a). On a
        // participant birth EquipPlayer runs inside character creation; spawning them synchronously
        // there added to the server-frame stall every respawn (all clients hitched ~1s). Only the
        // visible loadout (clothing + weapon-in-hands) stays synchronous for the GG-01v5/v6 appearance.
        // R2: ScriptCallQueue.CallLater(func,int,bool,...) in scripts/2_gamelib/tools.c:61.
        GetGame().GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(GG_GiveKnifeAndBandage, 0, false, player);

        PlayerIdentity equippedIdentity = player.GetIdentity();
        if (equippedIdentity)
        {
            // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
            player.m_GG_SteamId = equippedIdentity.GetPlainId();
        }
        return true;
    }

    // Deferred (next tick) creation + hotbar bind of the knife (slot 2) and bandage (slot 3). These are
    // inventory items, invisible to other clients, so deferring their CREATION off the character-creation
    // frame is desync-safe and trims the birth-frame server stall (3a). Bind is inline here: by next tick
    // the FSM is stable and the character is released, so the sync-quickbar-during-birth hazard that
    // originally forced the bind to be deferred does not apply. Server-only.
    void GG_GiveKnifeAndBandage(PlayerBase player)
    {
#ifdef SERVER
        if (!GG_DeferredEquipStillActive(player))
            return;

        if (!m_Config)
            return;

        // R2: EntityAI.GetInventory() in scripts/3_game/entities/entityai.c:1834.
        GameInventory inventory = player.GetInventory();
        if (!inventory)
            return;

        // R2: NexoDM_Config.GetKnife() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:276.
        string knife = m_Config.GetKnife();
        if (knife != string.Empty)
        {
            // F4: reuse the preset knife when one is already on the player; do not spawn a second.
            EntityAI knifeItem = GG_TakeSingleOfType(player, knife);
            if (!knifeItem)
            {
                // R2: GameInventory.CreateInInventory(string) in scripts/3_game/systems/inventory/inventory.c:876.
                knifeItem = inventory.CreateInInventory(knife);
            }
            // R2: PlayerBase.SetQuickBarEntityShortcut(EntityAI,int,bool) in scripts/4_world/entities/manbase/playerbase.c:2232.
            if (knifeItem)
                player.SetQuickBarEntityShortcut(knifeItem, 1, true);
        }

        // Bandage on hotbar slot 3 (index 2). Independent of the Knife config (m1). Scope recorded in
        // product-spec Changelog 2026-06-14 (C3/F2 amended). F4: a BandageDressing already spawned by
        // the preset is bound instead of creating another; the preset's extra bandages are kept.
        string bandageType = "BandageDressing";
        EntityAI bandageItem = GG_TakeSingleOfType(player, bandageType, false);
        if (!bandageItem)
        {
            // R2: GameInventory.CreateInInventory(string) in scripts/3_game/systems/inventory/inventory.c:876.
            bandageItem = inventory.CreateInInventory(bandageType);
        }
        if (bandageItem)
            player.SetQuickBarEntityShortcut(bandageItem, 2, true);
#endif
    }

    // F4: first carried item of typeName stays; any further match is deleted so the hotbar slot
    // binds a single object (deleteExtras false: the extras stay). Returns null when the player has none. Server-only.
    protected EntityAI GG_TakeSingleOfType(PlayerBase player, string typeName, bool deleteExtras = true)
    {
#ifdef SERVER
        if (!player)
            return null;

        if (typeName == string.Empty)
            return null;

        // R2: EntityAI.GetInventory() in scripts/3_game/entities/entityai.c:1834.
        GameInventory inv = player.GetInventory();
        if (!inv)
            return null;

        array<EntityAI> items = new array<EntityAI>();
        // R2: GameInventory.EnumerateInventory(InventoryTraversalType,out array<EntityAI>) in scripts/3_game/systems/inventory/inventory.c:127; InventoryTraversalType.PREORDER in scripts/3_game/gameplay.c:7.
        inv.EnumerateInventory(InventoryTraversalType.PREORDER, items);

        array<EntityAI> matches = new array<EntityAI>();
        int scanIndex = 0;
        for (scanIndex = 0; scanIndex < items.Count(); scanIndex = scanIndex + 1)
        {
            EntityAI candidate = items.Get(scanIndex);
            // R2: Object.IsKindOf(string) in scripts/3_game/entities/object.c:517.
            if (candidate && candidate != player && candidate.IsKindOf(typeName))
                matches.Insert(candidate);
        }

        if (matches.Count() == 0)
            return null;

        EntityAI kept = matches.Get(0);
        if (!deleteExtras)
            return kept;

        DayZGame game = GetGame();
        int extraIndex = 1;
        for (extraIndex = 1; extraIndex < matches.Count(); extraIndex = extraIndex + 1)
        {
            EntityAI extraItem = matches.Get(extraIndex);
            if (!extraItem || !game)
                continue;

            // A duplicate sitting inside another duplicate goes with that parent's tree delete.
            bool underOtherMatch = false;
            int priorIndex = 1;
            for (priorIndex = 1; priorIndex < extraIndex; priorIndex = priorIndex + 1)
            {
                if (GG_EntityIsUnder(extraItem, matches.Get(priorIndex)))
                    underOtherMatch = true;
            }
            if (underOtherMatch)
                continue;

            DeleteWeaponLoadoutEntityTree(extraItem, game);
        }

        return kept;
#else
        return null;
#endif
    }

    // True when item hangs under ancestor (attachment or cargo). Used so a nested duplicate is not
    // deleted twice. Server-only.
    protected bool GG_EntityIsUnder(EntityAI item, EntityAI ancestor)
    {
        if (!item || !ancestor)
            return false;

        // R2: EntityAI.GetHierarchyParent() in scripts/3_game/entities/entityai.c (same file as GetHierarchyRootPlayer, cited at :877 above).
        EntityAI above = item.GetHierarchyParent();
        int guard = 0;
        while (above && guard < 32)
        {
            if (above == ancestor)
                return true;
            above = above.GetHierarchyParent();
            guard = guard + 1;
        }
        return false;
    }

    // GG-01v5 birth-equip resolution: decide whether a fresh character about to be created belongs to a
    // participant in an ACTIVE round, and if so return the gungame spawn so MissionServer can
    // create the character AT that spawn (no double-load lag) and equip it during creation. Only mutation:
    // enrolling a player with no entry as participant (F1); PickRandomSpawn's random pick is consumed once by the caller (OnPlayerRespawn
    // skips its own PickRandomSpawn for this player via the bornEquipped guard).
    // reserve: OnClientPrepareEvent passes true. The spawn drawn then is kept for this SteamID and the
    // OnClientNewEvent call that follows (reserve false) creates the character there, without a
    // second draw. Without a live reservation (no prepare, or older than SPAWN_RECENT_MS) it draws.
    bool ResolveParticipantBirthSpawn(string steamId, out vector spawn, bool reserve = false)
    {
        spawn = vector.Zero;
#ifdef SERVER
        if (!CanMutateState())
            return false;

        if (steamId == string.Empty)
            return false;

        if (m_State != NexoDM_State.ACTIVE)
            return false;

        // F1: with no public role, a player joining an ACTIVE round is a participant from birth, so
        // enroll them here and they are born at the arena already equipped (GG-01v5), instead of being
        // born at a vanilla spawn and teleported + re-equipped on the next tick by OnPlayerReady.
        NexoDM_PlayerEntry entry = GetEntry(steamId);
        if (!entry)
        {
            entry = GetOrCreateEntry(steamId);
            entry.role = NexoDM_Role.PARTICIPANT;
        }

        if (entry.role != NexoDM_Role.PARTICIPANT)
            return false;

        if (!EnsureConfig())
            return false;

        if (reserve)
        {
            spawn = PickRandomSpawn();
            ReserveBirthSpawn(steamId, spawn);
            return true;
        }

        if (TakeBirthSpawn(steamId, spawn))
            return true;

        spawn = PickRandomSpawn();
        return true;
#else
        return false;
#endif
    }

    protected void ReserveBirthSpawn(string steamId, vector spawn)
    {
        DayZGame game = GetGame();
        if (!game)
            return;
        if (!m_BirthSpawnPos)
            m_BirthSpawnPos = new map<string, vector>();
        if (!m_BirthSpawnMs)
            m_BirthSpawnMs = new map<string, int>();
        // R2: map.Set(TKey,TValue) in scripts/1_core/proto/enscript.c:902.
        m_BirthSpawnPos.Set(steamId, spawn);
        // R2: DayZGame.GetTime() in scripts/3_game/global/game.c:1510.
        m_BirthSpawnMs.Set(steamId, game.GetTime());
    }

    // Consumes this SteamID's reservation. True only within BIRTH_SPAWN_RESERVE_MS; an older one is
    // dropped so the caller draws a fresh point. The point taken is remembered again as a recent
    // spawn, so it stays blocked for SPAWN_RECENT_MS from the real birth.
    protected bool TakeBirthSpawn(string steamId, out vector spawn)
    {
        spawn = vector.Zero;
        if (!m_BirthSpawnPos || !m_BirthSpawnMs)
            return false;

        vector reserved = vector.Zero;
        // R2: map.Find(TKey,out TValue) in scripts/1_core/proto/enscript.c:877.
        if (!m_BirthSpawnPos.Find(steamId, reserved))
            return false;
        int reservedMs = 0;
        bool haveMs = m_BirthSpawnMs.Find(steamId, reservedMs);
        // R2: map.Remove(TKey) in scripts/1_core/proto/enscript.c:906.
        m_BirthSpawnPos.Remove(steamId);
        m_BirthSpawnMs.Remove(steamId);
        if (!haveMs)
            return false;

        DayZGame game = GetGame();
        if (!game)
            return false;
        int ageMs = game.GetTime() - reservedMs;
        if (ageMs < 0)
            return false;
        if (ageMs > NexoDM_Constants.BIRTH_SPAWN_RESERVE_MS)
            return false;

        spawn = reserved;
        RememberSpawn(game, reserved);
        return true;
    }

    protected void ClearBirthSpawnReservations()
    {
        // R2: map.Clear() in scripts/1_core/proto/enscript.c:857.
        if (m_BirthSpawnPos)
            m_BirthSpawnPos.Clear();
        if (m_BirthSpawnMs)
            m_BirthSpawnMs.Clear();
    }

    // GG-01v5: equip a participant DURING character creation (called from MissionServer.StartingEquipSetup,
    // before the engine releases the character to the network), so observers receive it already dressed.
    // Wipes the vanilla default loadout EquipCharacter just applied, then equips the gun preset. Marks
    // the steamId so the post-birth OnPlayerRespawn skips the (desyncing) teleport+wipe+equip path.
    void EquipParticipantAtBirth(PlayerBase player, string steamId)
    {
#ifdef SERVER
        if (!player)
            return;

        // F4: wipe lives inside EquipPlayer, after both presets resolve.
        bool equipped = EquipPlayer(player, NexoDM_Role.PARTICIPANT);
        if (!equipped)
            return;

        // Role in the birth snapshot: OnPlayerReady applies it one tick later,
        // and until that netsync delta arrives the client HUD hides itself
        // (HiddenReason role check), sometimes for seconds under load.
        ApplyRoleToPlayer(player, NexoDM_Role.PARTICIPANT);

        if (!m_GG_BirthEquipped)
            m_GG_BirthEquipped = new set<string>();
        if (steamId != string.Empty && m_GG_BirthEquipped.Find(steamId) < 0)
            m_GG_BirthEquipped.Insert(steamId);
#endif
    }

    protected void BroadcastCountdown(PlayerIdentity recipient, int seconds)
    {
#ifdef SERVER
        if (!recipient)
            return;

        if (seconds <= 0)
            return;

        // R2: PlayerIdentity.GetPlayer() in scripts/3_game/gameplay.c:374-375.
        PlayerBase targetPlayer = PlayerBase.Cast(recipient.GetPlayer());
        if (!targetPlayer)
        {
            // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
            string steamId = recipient.GetPlainId();
            targetPlayer = FindPlayerBySteamId(steamId);
        }

        if (!targetPlayer)
        {
            LogRule("COUNTDOWN_NO_TARGET", "target player not found");
            return;
        }

        ScriptRPC rpc = new ScriptRPC();
        Param1<int> payload = new Param1<int>(seconds);
        // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57.
        rpc.Write(payload);
        // R2: ScriptRPC.Send(Object,int,bool,PlayerIdentity) in scripts/3_game/gameplay.c:117.
        rpc.Send(targetPlayer, NexoDM_RPC.COUNTDOWN, true, recipient);
#endif
    }

    void EndFreeze()
    {
#ifdef SERVER
        m_FreezeActive = false;
        SetFreezeForEntries(false);
        string message = "round freeze ended; entering live combat";
        LogRound(message);
#endif
    }

    // F3 p8: a participant joining during the initial freeze is frozen/immune like the rest.
    protected void ApplyFreezeToPlayer(PlayerBase player)
    {
#ifdef SERVER
        if (!player)
            return;
        if (!m_FreezeActive)
            return;
        if (m_State != NexoDM_State.ACTIVE)
            return;
        // R2: Entity.DisableSimulation(bool) in scripts/3_game/entities/entity.c:3.
        player.DisableSimulation(true);
        // R2: Object.SetAllowDamage(bool) in scripts/3_game/entities/object.c:1192.
        player.SetAllowDamage(false);
#endif
    }

    protected void SetFreezeForEntries(bool frozen)
    {
#ifdef SERVER
        EnsureCollections();

        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (!entry)
                continue;

            // Only participants are ever frozen (BeginRound gates the freeze on PARTICIPANT).
            if (entry.role != NexoDM_Role.PARTICIPANT)
                continue;

            PlayerBase player = FindPlayerBySteamId(entry.steamId);
            if (!player)
                continue;

            // R2: Entity.DisableSimulation(bool) in scripts/3_game/entities/entity.c:3.
            player.DisableSimulation(frozen);

            if (frozen)
            {
                // R2: Object.SetAllowDamage(bool) in scripts/3_game/entities/object.c:1192.
                player.SetAllowDamage(false);
            }
            else
            {
                // R2: Object.SetAllowDamage(bool) in scripts/3_game/entities/object.c:1192.
                player.SetAllowDamage(true);
            }
        }
#endif
    }

    protected void ScheduleIdleReset()
    {
#ifdef SERVER
        EnsureTimers();
        StopTimer(m_EndStateTimer);
        float resetSeconds = 0.1;
        string callbackName = "ReturnToIdle";
        // R2: Timer.Run(float,Managed,string,Param,bool) in scripts/3_game/tools/tools.c:595.
        m_EndStateTimer.Run(resetSeconds, this, callbackName);
#endif
    }

    void ReturnToIdle()
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (m_State == NexoDM_State.ENDED)
        {
            // BUG-001 (vault bug-ledger): stats survive ENDED so S7 can compute winner/scoreboard before IDLE clears.
            ResetStats();
            m_State = NexoDM_State.IDLE;
            string idleMessage = "round returned to idle";
            LogRound(idleMessage);

            // Unsupervised 24/7 loop: every transition back to idle re-arms the next round.
            ScheduleAutostartIfEnabled("round ended");
        }
#endif
    }

    // Unsupervised 24/7 mode (config Autostart + AutostartDelaySeconds): arms a StartGame attempt
    // after server boot (MissionServer.OnInit) and after each round returns to idle. StartGame's
    // own IDLE/config gates stay authoritative; this only schedules the attempt.
    void ScheduleAutostartIfEnabled(string reasonTag)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (m_State != NexoDM_State.IDLE)
            return;

        EnsureTimers();
        StopTimer(m_AutostartTimer);

        // F3 p1: config never loaded (Load() failed): arm a default-delay retry anyway.
        // OnAutostartTimer re-checks GetAutostart() once a config loads, so this cannot
        // start a round while Autostart is disabled.
        if (!EnsureConfig())
        {
            float fallbackDelay = NexoDM_Constants.DEFAULT_AUTOSTART_DELAY_VALUE;
            string fallbackCallback = "OnAutostartTimer";
            // R2: Timer.Run(float,Managed,string,Param,bool) in scripts/3_game/tools/tools.c:595.
            m_AutostartTimer.Run(fallbackDelay, this, fallbackCallback, NULL, false);
            string fallbackMessage = "autostart armed with default delay (config unavailable) (";
            fallbackMessage = fallbackMessage + reasonTag;
            fallbackMessage = fallbackMessage + ")";
            LogRound(fallbackMessage);
            return;
        }

        if (!m_Config.GetAutostart())
            return;

        int delaySeconds = m_Config.GetAutostartDelaySeconds();
        float delay = delaySeconds;
        string callbackName = "OnAutostartTimer";
        // R2: Timer.Run(float,Managed,string,Param,bool) in scripts/3_game/tools/tools.c:595.
        m_AutostartTimer.Run(delay, this, callbackName, NULL, false);

        string armedMessage = "autostart armed +";
        armedMessage = armedMessage + delaySeconds.ToString();
        armedMessage = armedMessage + "s (";
        armedMessage = armedMessage + reasonTag;
        armedMessage = armedMessage + ")";
        LogRound(armedMessage);
#endif
    }

    void OnAutostartTimer()
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        if (m_State != NexoDM_State.IDLE)
        {
            // A manually started round is in progress; its ReturnToIdle re-arms the loop.
            string busyMessage = "autostart skipped: round in progress";
            LogRound(busyMessage);
            return;
        }

        // F3 p1: a default-delay retry armed while the config was unloadable must not
        // start a round once a config loads with Autostart disabled.
        if (!EnsureConfig())
        {
            ScheduleAutostartIfEnabled("retry after rejected start");
            return;
        }
        if (!m_Config.GetAutostart())
        {
            string disabledMessage = "autostart skipped: disabled in config";
            LogRound(disabledMessage);
            return;
        }

        // Scheduled restart: decided here, between rounds (results and map vote are over), so a
        // round is never cut. The host tool starts the server again after it exits.
        bool restartNow = m_RestartAfterThisRound;
        if (!restartNow)
            restartNow = IsRestartDue(0);
        if (restartNow)
        {
            BeginScheduledRestart();
            return;
        }

        string firingMessage = "autostart firing";
        LogRound(firingMessage);
        StartGame();

        // A rejected start (config load/validate failure) leaves the state IDLE: re-arm so a
        // live config fix resumes the unsupervised loop without waiting for the next restart.
        if (m_State == NexoDM_State.IDLE)
            ScheduleAutostartIfEnabled("retry after rejected start");
#endif
    }

    // Hours since the server booted (mission time).
    protected float GetUptimeHours()
    {
        DayZGame game = GetGame();
        if (!game)
            return 0;

        // R2: CGame.GetTime() in scripts/3_game/global/game.c:1535.
        int elapsedMs = game.GetTime() - m_BootMs;
        float hours = elapsedMs;
        hours = hours / 3600000.0;
        return hours;
    }

    // True when RestartAfterHours is on and the uptime reaches it within extraSeconds.
    protected bool IsRestartDue(float extraSeconds)
    {
        if (!m_Config)
            return false;

        float limitHours = m_Config.GetRestartAfterHours();
        if (limitHours <= 0)
            return false;

        float extraHours = extraSeconds / 3600.0;
        float uptimeHours = GetUptimeHours() + extraHours;
        if (uptimeHours < limitHours)
            return false;

        return true;
    }

    // EndRound of a finished round: tell the players the server goes down when this vote ends.
    // Same moment OnAutostartTimer will check (Autostart delay after the round returns to idle).
    protected void AnnounceRestartAfterVoteIfDue()
    {
#ifdef SERVER
        if (!m_Config)
            return;

        if (!m_Config.GetAutostart())
            return;

        bool restartAfterVote = m_RestartAfterThisRound;
        if (!restartAfterVote)
        {
            float delaySeconds = m_Config.GetAutostartDelaySeconds();
            restartAfterVote = IsRestartDue(delaySeconds);
        }
        if (!restartAfterVote)
            return;

        NexoDM_AnnounceBus.Raise(null, NexoDM_Constants.MSG_RESTART_AFTER_VOTE, true);
        string warnMessage = "scheduled restart after this map vote";
        LogRound(warnMessage);
#endif
    }

    // StartGame: the round starting now is the last one when it may end (full RoundDuration plus
    // the Autostart delay) at or past RestartAfterHours. Then the server restarts after it whatever
    // way it ends (time or kills), so the notice is never wrong; the restart can come up to one
    // round before RestartAfterHours.
    protected void MarkLastRoundIfRestartDue()
    {
#ifdef SERVER
        if (m_RestartAfterThisRound)
            return;
        if (!m_Config)
            return;
        if (!m_Config.GetAutostart())
            return;

        float roundSeconds = m_Config.GetRoundDuration();
        float delaySeconds = m_Config.GetAutostartDelaySeconds();
        if (!IsRestartDue(roundSeconds + delaySeconds))
            return;

        m_RestartAfterThisRound = true;
        NexoDM_AnnounceBus.Raise(null, NexoDM_Constants.MSG_RESTART_LAST_ROUND, true);
        string lastRoundMessage = "scheduled restart after this round";
        LogRound(lastRoundMessage);
#endif
    }

    // Between rounds only (OnAutostartTimer). Keeps the voted map for the next boot, tells the
    // players and exits after RESTART_EXIT_DELAY_SEC so the chat message reaches them.
    protected void BeginScheduledRestart()
    {
#ifdef SERVER
        if (m_RestartRequested)
            return;

        m_RestartRequested = true;
        // The vote that just closed picks the map the server starts on after the restart.
        ApplyMapVoteResult();
        SaveNextMapFile();

        float uptimeHours = GetUptimeHours();
        float exitDelay = NexoDM_Constants.RESTART_EXIT_DELAY_SEC;
        string restartMessage = "scheduled restart: uptime ";
        restartMessage = restartMessage + uptimeHours.ToString();
        restartMessage = restartMessage + " h, exit in ";
        restartMessage = restartMessage + exitDelay.ToString();
        restartMessage = restartMessage + " s";
        LogRound(restartMessage);

        NexoDM_AnnounceBus.Raise(null, NexoDM_Constants.MSG_RESTART_NOW, true);

        EnsureTimers();
        StopTimer(m_RestartTimer);
        string exitCallback = "OnRestartExitTimer";
        // R2: Timer.Run(float,Managed,string,Param,bool) in scripts/3_game/tools/tools.c:595.
        m_RestartTimer.Run(exitDelay, this, exitCallback, NULL, false);
#endif
    }

    void OnRestartExitTimer()
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        string exitMessage = "scheduled restart: RequestExit";
        LogRound(exitMessage);
        // R2: CGame.RequestExit(int) in scripts/3_game/global/game.c:218.
        GetGame().RequestExit(0);
#endif
    }

    protected void SaveNextMapFile()
    {
#ifdef SERVER
        NexoDM_ParsedMap nextMap = GetActiveMap();
        if (!nextMap)
            return;

        NexoDM_NextMapFile document = new NexoDM_NextMapFile();
        document.MapName = nextMap.Name;
        string errorMessage;
        // R2: JsonFileLoader<T>.SaveFile(string,T,out string) in scripts/3_game/tools/jsonfileloader.c:42.
        if (!JsonFileLoader<NexoDM_NextMapFile>.SaveFile(NexoDM_Constants.NEXT_MAP_PATH, document, errorMessage))
        {
            LogRule("W_NEXT_MAP_SAVE", errorMessage);
            return;
        }

        string savedMessage = "next map saved for the restart: ";
        savedMessage = savedMessage + nextMap.Name;
        LogRound(savedMessage);
#endif
    }

    // First round of this process: start on the map saved by a scheduled restart. The file is
    // deleted once read, so a later crash restart starts on the first map, as before.
    protected void ConsumeNextMapFile()
    {
#ifdef SERVER
        if (m_NextMapChecked)
            return;

        m_NextMapChecked = true;
        // R2: FileExist(string) in scripts/1_core/proto/ensystem.c:397.
        if (!FileExist(NexoDM_Constants.NEXT_MAP_PATH))
            return;

        NexoDM_NextMapFile document = new NexoDM_NextMapFile();
        string errorMessage;
        // R2: JsonFileLoader<T>.LoadFile(string,out T,out string) in scripts/3_game/tools/jsonfileloader.c:7.
        bool loaded = JsonFileLoader<NexoDM_NextMapFile>.LoadFile(NexoDM_Constants.NEXT_MAP_PATH, document, errorMessage);
        // R2: DeleteFile(string) in scripts/1_core/proto/ensystem.c:528.
        DeleteFile(NexoDM_Constants.NEXT_MAP_PATH);
        if (!loaded)
        {
            LogRule("W_NEXT_MAP_UNREADABLE", errorMessage);
            return;
        }
        if (!document)
            return;
        if (!m_Config)
            return;

        // R2: NexoDM_Config.GetValidMaps() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:327.
        array<ref NexoDM_ParsedMap> maps = m_Config.GetValidMaps();
        if (!maps)
            return;

        int index = 0;
        for (index = 0; index < maps.Count(); index = index + 1)
        {
            NexoDM_ParsedMap candidate = maps.Get(index);
            if (!candidate)
                continue;
            if (candidate.Name != document.MapName)
                continue;

            m_ActiveMapIndex = index;
            string restoredMessage = "next map after restart: ";
            restoredMessage = restoredMessage + candidate.Name;
            LogRound(restoredMessage);
            return;
        }

        string missingMessage = "saved map is not in the config: ";
        missingMessage = missingMessage + document.MapName;
        LogRule("W_NEXT_MAP_MISSING", missingMessage);
#endif
    }

    // Every server frame (MissionServer.OnUpdate). Counts frames and writes one performance line
    // every PERF_LOG_INTERVAL_SEC, the data for choosing RestartAfterHours.
    void OnServerUpdate(float timeslice)
    {
#ifdef SERVER
        m_PerfFrames = m_PerfFrames + 1;
        m_PerfSeconds = m_PerfSeconds + timeslice;
        if (timeslice > m_PerfWorstFrameSec)
            m_PerfWorstFrameSec = timeslice;

        if (m_PerfSeconds < NexoDM_Constants.PERF_LOG_INTERVAL_SEC)
            return;

        LogServerPerf();
        m_PerfFrames = 0;
        m_PerfSeconds = 0;
        m_PerfWorstFrameSec = 0;
#endif
    }

    protected void LogServerPerf()
    {
#ifdef SERVER
        float averageFps = 0;
        if (m_PerfSeconds > 0)
        {
            averageFps = m_PerfFrames;
            averageFps = averageFps / m_PerfSeconds;
        }
        float worstFrameMs = m_PerfWorstFrameSec * 1000.0;
        float uptimeHours = GetUptimeHours();

        int playerCount = 0;
        DayZGame game = GetGame();
        if (game)
        {
            array<Man> players = new array<Man>();
            // R2: DayZGame.GetPlayers(out array<Man>) in scripts/3_game/global/game.c:947.
            game.GetPlayers(players);
            playerCount = players.Count();
        }

        string line = "perf: avg server fps ";
        line = line + averageFps.ToString();
        line = line + ", worst frame ms ";
        line = line + worstFrameMs.ToString();
        line = line + ", uptime h ";
        line = line + uptimeHours.ToString();
        line = line + ", players ";
        line = line + playerCount.ToString();
        LogRound(line);
#endif
    }

    void OnRoundTimeout()
    {
#ifdef SERVER
        if (!CanMutateState())
            return;

        // Fail-closed: only an ACTIVE round can time out. Also guards the victory/timeout race
        // (a victory already moved state to ENDED, so this becomes a no-op).
        if (m_State != NexoDM_State.ACTIVE)
            return;

        string winnerId = ComputeWinnerByTiebreak();
        string detail = "round timed out";
        LogRule(NexoDM_Constants.RULE_TIMEOUT_RECORDED, detail);

        string timeoutReason = "timeout";
        EndRound(timeoutReason, winnerId);
#endif
    }

    protected string ComputeWinnerByTiebreak()
    {
#ifdef SERVER
        EnsureCollections();

        string bestId = string.Empty;
        NexoDM_PlayerEntry best = null;
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (!entry)
                continue;

            if (entry.role != NexoDM_Role.PARTICIPANT)
                continue;

            // F-01: a disconnected participant must not win the tiebreak (ghost winner).
            if (!IsEntryOnline(entry))
                continue;

            if (!best || IsBetterByTiebreak(entry, best))
            {
                best = entry;
                bestId = m_PlayerEntries.GetKey(index);
            }
        }

        return bestId;
#else
        return string.Empty;
#endif
    }

    // F3 p5: the instant of the last points change drives the final tiebreak (earlier wins).
    protected void AddPoints(NexoDM_PlayerEntry entry, int amount)
    {
#ifdef SERVER
        if (!entry)
            return;
        entry.points = entry.points + amount;
        // R2: DayZGame.GetTime() in scripts/3_game/global/game.c:1510.
        if (GetGame())
            entry.lastPointsChangeMs = GetGame().GetTime();
#endif
    }

    // F10 D11: kills a participant still alive when a new round begins. The SteamID is recorded
    // first, so OnPlayerKilled skips scoring whether EEKilled runs inside SetHealth or later. The
    // client gets the respawn RPC with no killer, delay 0 and no camera: it respawns at once.
    protected void ResetKillForNewRound(PlayerBase player, string steamId)
    {
#ifdef SERVER
        if (!player || steamId == string.Empty)
            return;

        EnsureCollections();
        if (m_RoundResetSteamIds.Find(steamId) < 0)
            m_RoundResetSteamIds.Insert(steamId);

        SendKillerCamPayload(player, 0, 0, 0, NexoDM_Constants.KILLER_CAM_ROUND_RESET);

        string resetMessage = "round reset kill ";
        resetMessage = resetMessage + steamId;
        LogRound(resetMessage);

        // R2: EntityAI.SetHealth("","",0) in scripts/4_world/entities/explosivesbase/plastic_explosive.c:247.
        player.SetHealth("", "", 0);
#endif
    }

    // F10 D11: true (and forgets the SteamID) when this death is the round-reset kill.
    protected bool ConsumeRoundResetDeath(PlayerBase victim, string victimId)
    {
        if (!m_RoundResetSteamIds || m_RoundResetSteamIds.Count() <= 0)
            return false;

        string resetId = victimId;
        if (resetId == string.Empty && victim)
            resetId = victim.m_GG_SteamId;
        if (resetId == string.Empty)
            return false;

        int resetIdx = m_RoundResetSteamIds.Find(resetId);
        if (resetIdx < 0)
            return false;

        m_RoundResetSteamIds.Remove(resetIdx);
        string resetDeathMessage = "round reset death not scored ";
        resetDeathMessage = resetDeathMessage + resetId;
        LogRound(resetDeathMessage);
        return true;
    }

    // F3 p3 (server): send the victim the credited killer's NetworkID + RespawnDelay + EnableDeathcam.
    // No credited killer (or self-kill) goes out as 0,0: the client films its own corpse.
    protected void SendKillerCam(PlayerBase victim, PlayerBase killerPlayer)
    {
#ifdef SERVER
        if (!victim)
            return;

        if (!EnsureConfig())
            return;

        PlayerIdentity victimIdentity = victim.GetIdentity();
        if (!victimIdentity)
            return;

        int lo = 0;
        int hi = 0;
        if (killerPlayer && killerPlayer != victim)
        {
            // R2: Object.GetNetworkID(out int,out int) in scripts/3_game/entities/object.c:819.
            killerPlayer.GetNetworkID(lo, hi);
        }

        int respawnDelay = m_Config.GetRespawnDelay();
        int showCamera = 0;
        if (m_Config.IsDeathcamEnabled())
            showCamera = 1;
        SendKillerCamPayload(victim, lo, hi, respawnDelay, showCamera);
#endif
    }

    protected void SendKillerCamPayload(PlayerBase victim, int lo, int hi, int respawnDelay, int showCamera)
    {
#ifdef SERVER
        if (!victim)
            return;

        PlayerIdentity victimIdentity = victim.GetIdentity();
        if (!victimIdentity)
            return;

        ScriptRPC rpc = new ScriptRPC();
        Param4<int, int, int, int> payload = new Param4<int, int, int, int>(lo, hi, respawnDelay, showCamera);
        // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57.
        rpc.Write(payload);
        // R2: ScriptRPC.Send(Object,int,bool,PlayerIdentity) in scripts/3_game/gameplay.c:117.
        rpc.Send(victim, NexoDM_RPC.KILLER_CAM, true, victimIdentity);
#endif
    }

    protected void SendHudJoinState(PlayerBase player, NexoDM_PlayerEntry entry)
    {
#ifdef SERVER
        if (!player || !entry)
            return;
        SendHudRoundTo(player);
        SendHudSelf(player, entry);
        SendHudTop5To(player);
        RequestHudTop5();
#endif
    }

    protected int HudRoundSecondsLeft()
    {
#ifdef SERVER
        if (m_State != NexoDM_State.ACTIVE)
            return 0;
        DayZGame game = GetGame();
        if (!game)
            return 0;
        int leftMs = m_RoundEndsAtMs - game.GetTime();
        if (leftMs <= 0)
            return 0;
        return leftMs / 1000;
#else
        return 0;
#endif
    }

    protected int HudKillsToWin()
    {
#ifdef SERVER
        if (!m_Config)
            return 0;
        return m_Config.GetKillsToWin();
#else
        return 0;
#endif
    }

    protected void SendHudRoundTo(PlayerBase player)
    {
#ifdef SERVER
        if (!player)
            return;
        PlayerIdentity identity = player.GetIdentity();
        if (!identity)
            return;

        int activeFlag = 0;
        if (m_State == NexoDM_State.ACTIVE)
            activeFlag = 1;
        // 1 = the server restarts after this round: the HUD shows the notice under the clock.
        int restartFlag = 0;
        if (m_RestartAfterThisRound)
            restartFlag = 1;
        Param4<int, int, int, int> payload = new Param4<int, int, int, int>(HudRoundSecondsLeft(), HudKillsToWin(), activeFlag, restartFlag);
        ScriptRPC rpc = new ScriptRPC();
        // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57.
        rpc.Write(payload);
        // R2: ScriptRPC.Send(Object,int,bool,PlayerIdentity) in scripts/3_game/gameplay.c:117.
        rpc.Send(player, NexoDM_RPC.HUD_ROUND, true, identity);

        // Fixed play area for the red wall: x, z, radius of the active map; radius 0 = no wall
        // (round not active), so the client removes it.
        float zoneX = 0;
        float zoneZ = 0;
        float zoneRadius = 0;
        NexoDM_ParsedMap zoneMap = null;
        if (activeFlag == 1)
            zoneMap = GetActiveMap();
        if (zoneMap)
        {
            zoneX = zoneMap.ZoneCenter[0];
            zoneZ = zoneMap.ZoneCenter[2];
            zoneRadius = zoneMap.ZoneRadius;
        }
        Param3<float, float, float> zonePayload = new Param3<float, float, float>(zoneX, zoneZ, zoneRadius);
        ScriptRPC zoneRpc = new ScriptRPC();
        // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57.
        zoneRpc.Write(zonePayload);
        // R2: ScriptRPC.Send(Object,int,bool,PlayerIdentity) in scripts/3_game/gameplay.c:117.
        zoneRpc.Send(player, NexoDM_RPC.ZONE, true, identity);
#endif
    }

    protected void BroadcastHudRound()
    {
#ifdef SERVER
        EnsureCollections();
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (!entry || entry.role != NexoDM_Role.PARTICIPANT)
                continue;
            SendHudRoundTo(FindPlayerBySteamId(entry.steamId));
        }
#endif
    }

    protected void SendHudSelf(PlayerBase player, NexoDM_PlayerEntry entry, int rank = -1)
    {
#ifdef SERVER
        if (!player || !entry)
            return;
        PlayerIdentity identity = player.GetIdentity();
        if (!identity)
            return;

        if (rank < 0)
        {
            array<NexoDM_PlayerEntry> ranked = CollectRankedParticipants();
            rank = 0;
            int index = 0;
            for (index = 0; index < ranked.Count(); index = index + 1)
            {
                NexoDM_PlayerEntry row = ranked.Get(index);
                if (row && row.steamId == entry.steamId)
                {
                    rank = index + 1;
                    break;
                }
            }
        }

        ScriptRPC rpc = new ScriptRPC();
        // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57.
        rpc.Write(entry.points);
        rpc.Write(entry.kills);
        rpc.Write(entry.deaths);
        rpc.Write(entry.assists);
        rpc.Write(rank);
        rpc.Send(player, NexoDM_RPC.HUD_SELF, true, identity);
#endif
    }

    void OnParticipantDisconnected(string steamId)
    {
#ifdef SERVER
        if (!CanMutateState())
            return;
        if (m_State != NexoDM_State.ACTIVE)
            return;
        if (steamId == string.Empty)
            return;

        NexoDM_PlayerEntry entry = GetEntry(steamId);
        if (!entry || entry.role != NexoDM_Role.PARTICIPANT)
            return;

        // IsEntryOnline now skips IsPlayerDisconnected, so top 5 and ranks drop this player.
        BeginRosterScope();
        RequestHudTop5();
        BroadcastHudSelf();
        EndRosterScope();
#endif
    }

    protected void CancelHudTop5Flush()
    {
#ifdef SERVER
        m_HudTop5Pending = false;
        DayZGame game = GetGame();
        if (!game)
            return;
        // R2: ScriptCallQueue.Remove(func) in scripts/2_gamelib/tools.c:65.
        game.GetCallQueue(CALL_CATEGORY_GAMEPLAY).Remove(FlushHudTop5);
#endif
    }

    protected void BroadcastHudSelf()
    {
#ifdef SERVER
        EnsureCollections();
        map<string, int> rankBySteamId = null;
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (!entry || entry.role != NexoDM_Role.PARTICIPANT)
                continue;
            if (!IsEntryOnline(entry))
                continue;
            PlayerBase player = FindPlayerBySteamId(entry.steamId);
            if (!player || !player.GetIdentity())
                continue;
            // Keep the ranking and membership snapshot local to this broadcast.
            if (!rankBySteamId)
            {
                rankBySteamId = new map<string, int>;
                array<NexoDM_PlayerEntry> ranked = CollectRankedParticipants();
                int rankIndex = 0;
                for (rankIndex = 0; rankIndex < ranked.Count(); rankIndex = rankIndex + 1)
                {
                    NexoDM_PlayerEntry rankedEntry = ranked.Get(rankIndex);
                    if (rankedEntry && !rankBySteamId.Contains(rankedEntry.steamId))
                        rankBySteamId.Set(rankedEntry.steamId, rankIndex + 1);
                }
            }

            int rank = 0;
            if (rankBySteamId.Contains(entry.steamId))
                rank = rankBySteamId.Get(entry.steamId);
            SendHudSelf(player, entry, rank);
        }
#endif
    }

    protected void PublishKillHud(PlayerBase victim, NexoDM_PlayerEntry victimEntry, PlayerBase creditedKiller, string killerId, Object killerObject)
    {
#ifdef SERVER
        if (!victimEntry)
            return;

        string killerName = string.Empty;
        if (creditedKiller)
        {
            PlayerIdentity killerIdentity = creditedKiller.GetIdentity();
            if (killerIdentity)
                killerName = killerIdentity.GetName();
        }

        // killerId is the credited killer's steam id (empty if nobody was credited). An offline
        // killer has no body to read the name from: use the name stored on their entry.
        if (killerName == string.Empty && killerId != string.Empty)
        {
            NexoDM_PlayerEntry killerEntry = GetEntry(killerId);
            if (killerEntry)
                killerName = killerEntry.playerName;
        }

        string victimName = string.Empty;
        if (victim)
        {
            PlayerIdentity victimIdentity = victim.GetIdentity();
            if (victimIdentity)
                victimName = victimIdentity.GetName();
        }

        // Logout death: no identity left, use the name stored on the entry.
        if (victimName == string.Empty)
            victimName = victimEntry.playerName;

        string weaponClass = HudWeaponClass(killerObject, creditedKiller, victimEntry, killerId);
        // One player list for the three broadcasts of this kill.
        BeginRosterScope();
        BroadcastHudKill(killerName, victimName, weaponClass);
        // Points changed: every participant's rank may have moved.
        BroadcastHudSelf();
        RequestHudTop5();
        EndRosterScope();
#endif
    }

    protected string HudWeaponClass(Object killerObject, PlayerBase creditedKiller, NexoDM_PlayerEntry victimEntry, string killerId)
    {
#ifdef SERVER
        if (victimEntry && victimEntry.lastDamageWasKnife && m_Config)
        {
            string knife = m_Config.GetKnife();
            if (knife != string.Empty)
                return knife;
        }

        EntityAI entity = EntityAI.Cast(killerObject);
        if (entity && !PlayerBase.Cast(entity))
        {
            // R2: Object.GetType() in scripts/3_game/entities/object.c:467.
            string typed = entity.GetType();
            if (typed != string.Empty)
                return typed;
        }

        // No killer object to read (respawn while unconscious, bleed-out, fall): show what the
        // credited player last hit the victim with, not whatever they hold now.
        if (victimEntry && killerId != string.Empty && victimEntry.lastAttackerId == killerId && victimEntry.lastAttackerWeapon != string.Empty)
            return victimEntry.lastAttackerWeapon;

        if (creditedKiller)
        {
            // R2: Man.GetEntityInHands() in scripts/3_game/entities/man.c:81.
            EntityAI inHands = creditedKiller.GetEntityInHands();
            if (inHands)
                return inHands.GetType();
        }
#endif
        return string.Empty;
    }

    protected void BroadcastHudKill(string killerName, string victimName, string weaponClass)
    {
#ifdef SERVER
        EnsureCollections();
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (!entry || entry.role != NexoDM_Role.PARTICIPANT)
                continue;
            PlayerBase player = FindPlayerBySteamId(entry.steamId);
            if (!player)
                continue;
            PlayerIdentity identity = player.GetIdentity();
            if (!identity)
                continue;
            ScriptRPC rpc = new ScriptRPC();
            rpc.Write(killerName);
            rpc.Write(victimName);
            rpc.Write(weaponClass);
            rpc.Send(player, NexoDM_RPC.HUD_KILL, true, identity);
        }
#endif
    }

    protected void RequestHudTop5()
    {
#ifdef SERVER
        array<NexoDM_PlayerEntry> ranked = CollectRankedParticipants();
        int rowCount = ranked.Count();
        if (rowCount > 5)
            rowCount = 5;
        if (HudTop5Unchanged(ranked, rowCount))
            return;

        DayZGame game = GetGame();
        int nowMs = 0;
        if (game)
            nowMs = game.GetTime();
        if (nowMs - m_HudTop5LastSendMs >= 1000)
        {
            BroadcastHudTop5();
            return;
        }

        if (m_HudTop5Pending)
            return;
        m_HudTop5Pending = true;
        int waitMs = 1000 - (nowMs - m_HudTop5LastSendMs);
        if (waitMs < 1)
            waitMs = 1;
        if (!game)
            return;
        // R2: ScriptCallQueue.CallLater(func,int,bool,...) in scripts/2_gamelib/tools.c:46.
        game.GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(FlushHudTop5, waitMs, false);
#endif
    }

    void FlushHudTop5()
    {
#ifdef SERVER
        m_HudTop5Pending = false;
        if (m_State != NexoDM_State.ACTIVE && m_State != NexoDM_State.ENDED)
            return;
        BeginRosterScope();
        BroadcastHudTop5();
        EndRosterScope();
#endif
    }

    protected void BroadcastHudTop5()
    {
#ifdef SERVER
        array<NexoDM_PlayerEntry> ranked = CollectRankedParticipants();
        int rowCount = ranked.Count();
        if (rowCount > 5)
            rowCount = 5;
        if (HudTop5Unchanged(ranked, rowCount))
            return;

        RememberHudTop5(ranked, rowCount);
        DayZGame game = GetGame();
        if (game)
            m_HudTop5LastSendMs = game.GetTime();

        EnsureCollections();
        map<string, PlayerBase> rosterByIdentity = BuildParticipantRosterByIdentity(game);
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (!entry || entry.role != NexoDM_Role.PARTICIPANT)
                continue;
            if (entry.steamId == string.Empty)
                continue;
            PlayerBase player = null;
            if (!rosterByIdentity.Find(entry.steamId, player))
                continue;
            if (!player)
                continue;
            PlayerIdentity identity = player.GetIdentity();
            if (!identity)
                continue;
            if (identity.GetPlainId() != entry.steamId)
                continue;
            SendRankedHudTop5To(player, identity, ranked, rowCount);
        }
#endif
    }

    // Builds a plain identity -> PlayerBase map from one GetPlayers snapshot.
    // First valid nonempty identity per roster order wins; later duplicates are ignored.
    protected map<string, PlayerBase> BuildParticipantRosterByIdentity(DayZGame game)
    {
        map<string, PlayerBase> roster = new map<string, PlayerBase>();
#ifdef SERVER
        if (!game)
            return roster;

        array<Man> players = new array<Man>();
        // R2: DayZGame.GetPlayers(out array<Man>) in scripts/3_game/global/game.c:947.
        game.GetPlayers(players);

        int index = 0;
        for (index = 0; index < players.Count(); index = index + 1)
        {
            PlayerBase candidate = PlayerBase.Cast(players.Get(index));
            if (!candidate)
                continue;

            PlayerIdentity candidateIdentity = candidate.GetIdentity();
            if (!candidateIdentity)
                continue;

            string candidateId = candidateIdentity.GetPlainId();
            if (candidateId == string.Empty)
                continue;

            PlayerBase existing = null;
            if (roster.Find(candidateId, existing))
                continue;

            roster.Insert(candidateId, candidate);
        }
#endif
        return roster;
    }

    protected void SendHudTop5To(PlayerBase player)
    {
#ifdef SERVER
        if (!player)
            return;
        PlayerIdentity identity = player.GetIdentity();
        if (!identity)
            return;

        array<NexoDM_PlayerEntry> ranked = CollectRankedParticipants();
        int rowCount = ranked.Count();
        if (rowCount > 5)
            rowCount = 5;

        SendRankedHudTop5To(player, identity, ranked, rowCount);
#endif
    }

    protected void SendRankedHudTop5To(PlayerBase player, PlayerIdentity identity, array<NexoDM_PlayerEntry> ranked, int rowCount)
    {
#ifdef SERVER
        ScriptRPC rpc = new ScriptRPC();
        rpc.Write(rowCount);
        int index = 0;
        for (index = 0; index < rowCount; index = index + 1)
        {
            NexoDM_PlayerEntry entry = ranked.Get(index);
            string name = string.Empty;
            int points = 0;
            int kills = 0;
            int deaths = 0;
            int assists = 0;
            bool isReceiver = false;
            if (entry)
            {
                name = HudDisplayName(entry);
                points = entry.points;
                kills = entry.kills;
                deaths = entry.deaths;
                assists = entry.assists;
                // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
                if (entry.steamId == identity.GetPlainId())
                    isReceiver = true;
            }
            if (name == string.Empty)
                name = "?";
            rpc.Write(name);
            rpc.Write(points);
            rpc.Write(kills);
            rpc.Write(deaths);
            rpc.Write(assists);
            // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57.
            rpc.Write(isReceiver);
        }
        rpc.Send(player, NexoDM_RPC.HUD_TOP5, true, identity);
#endif
    }

    protected bool HudTop5Unchanged(array<NexoDM_PlayerEntry> ranked, int rowCount)
    {
        if (m_HudTop5Count < 0)
            return false;
        if (m_HudTop5Count != rowCount)
            return false;
        int index = 0;
        for (index = 0; index < rowCount; index = index + 1)
        {
            NexoDM_PlayerEntry entry = ranked.Get(index);
            if (!entry)
                return false;
            if (m_HudTop5Ids.Get(index) != entry.steamId)
                return false;
            if (m_HudTop5Points.Get(index) != entry.points)
                return false;
            if (m_HudTop5Kills.Get(index) != entry.kills)
                return false;
            if (m_HudTop5Deaths.Get(index) != entry.deaths)
                return false;
            if (m_HudTop5Assists.Get(index) != entry.assists)
                return false;
        }
        return true;
    }

    protected void RememberHudTop5(array<NexoDM_PlayerEntry> ranked, int rowCount)
    {
        m_HudTop5Count = rowCount;
        m_HudTop5Ids.Clear();
        m_HudTop5Points.Clear();
        m_HudTop5Kills.Clear();
        m_HudTop5Deaths.Clear();
        m_HudTop5Assists.Clear();
        int index = 0;
        for (index = 0; index < rowCount; index = index + 1)
        {
            NexoDM_PlayerEntry entry = ranked.Get(index);
            string steamId = string.Empty;
            int points = 0;
            int kills = 0;
            int deaths = 0;
            int assists = 0;
            if (entry)
            {
                steamId = entry.steamId;
                points = entry.points;
                kills = entry.kills;
                deaths = entry.deaths;
                assists = entry.assists;
            }
            m_HudTop5Ids.Insert(steamId);
            m_HudTop5Points.Insert(points);
            m_HudTop5Kills.Insert(kills);
            m_HudTop5Deaths.Insert(deaths);
            m_HudTop5Assists.Insert(assists);
        }
    }

    protected void ApplyRoundToLeaderboard()
    {
#ifdef SERVER
        int minimum = NexoDM_Constants.DEFAULT_MIN_PLAYERS_TO_SCORE;
        if (m_Config)
            minimum = m_Config.GetMinPlayersToScore();

        array<NexoDM_PlayerEntry> ranked = CollectRoundFichas();
        int count = ranked.Count();
        if (count < minimum)
        {
            string skipMessage = "no puntúa (";
            skipMessage = skipMessage + count.ToString();
            skipMessage = skipMessage + " < ";
            skipMessage = skipMessage + minimum.ToString();
            skipMessage = skipMessage + ")";
            LogRound(skipMessage);
            return;
        }

        NexoDM_Leaderboard board = NexoDM_Leaderboard.Get();
        if (!board)
            return;

        int place = 0;
        for (place = 0; place < count; place = place + 1)
        {
            NexoDM_PlayerEntry entry = ranked.Get(place);
            if (!entry)
                continue;
            if (entry.steamId == string.Empty)
                continue;

            int bonus = 0;
            if (place < NexoDM_Constants.GLOBAL_TOP_ROWS)
                bonus = NexoDM_Constants.PLACE_BONUS_FIRST - place;

            int gained = entry.kills + bonus;
            string playerName = entry.playerName;
            string liveName = GetPlayerName(entry.steamId);
            if (liveName != string.Empty)
            {
                playerName = liveName;
                entry.playerName = liveName;
            }
            board.AddRound(entry.steamId, playerName, gained, entry.kills, entry.deaths);
        }

        if (!board.SaveSafe())
            LogRound("leaderboard no guardado");
#endif
    }

    // D7: open the vote for the next map. Options are the first up-to-8 valid maps; every
    // connected player (not only participants) receives the option list.
    protected void OpenMapVote()
    {
#ifdef SERVER
        if (!m_Config)
            return;

        // R2: NexoDM_Config.GetValidMaps() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:327.
        array<ref NexoDM_ParsedMap> validMaps = m_Config.GetValidMaps();
        if (!validMaps || validMaps.Count() == 0)
        {
            m_VoteOpen = false;
            return;
        }

        int availableCount = validMaps.Count();
        int optionCount = availableCount;
        if (optionCount > 8)
        {
            optionCount = 8;
            string truncatedMessage = "valid maps exceed vote slots: ";
            truncatedMessage = truncatedMessage + availableCount.ToString();
            LogRule("W_VOTE_MAPS_TRUNCATED", truncatedMessage);
        }

        if (optionCount <= 0)
        {
            m_VoteOpen = false;
            return;
        }

        EnsureCollections();
        m_VoteOpen = false;
        m_MapVotes.Clear();
        m_VoteOptionCount = optionCount;
        m_VoteSlots = new array<ref NexoDM_VoteSlot>();
        for (int slot = 0; slot < optionCount; slot++)
        {
            NexoDM_ParsedMap mapOption = validMaps.Get(slot);
            NexoDM_VoteSlot entry = null;
            if (mapOption)
                entry = new NexoDM_VoteSlot(mapOption);
            m_VoteSlots.Insert(entry);
        }

        if (!VoteSlotsMatch(validMaps))
        {
            LogRule("W_VOTE_STALE", "vote not opened: advertised map options are ambiguous or invalid");
            m_VoteSlots = null;
            m_VoteOptionCount = 0;
            return;
        }

        DayZGame game = GetGame();
        if (!game)
            return;
        m_VoteOpen = true;
        m_VoteSerial = m_VoteSerial + 1;
        // F9: the vote window is bounded from this instant (server-side deadline in OnMapVoteCast).
        m_VoteOpenedMs = game.GetTime();

        array<Man> players = new array<Man>();
        // R2: DayZGame.GetPlayers(out array<Man>) in scripts/3_game/global/game.c:947.
        game.GetPlayers(players);

        int index = 0;
        for (index = 0; index < players.Count(); index = index + 1)
        {
            PlayerBase player = PlayerBase.Cast(players.Get(index));
            if (!player)
                continue;
            PlayerIdentity identity = player.GetIdentity();
            if (!identity)
                continue;
            SendMapVoteOptionsTo(player, identity, validMaps, optionCount);
        }
#endif
    }

    // OpenMapVote only reaches the characters that exist in that instant. A player who was dead,
    // respawning or still connecting gets the list when their character arrives, while the
    // window is still open. The client drops a copy of the vote it already holds.
    protected void SendMapVoteIfOpen(PlayerIdentity identity, PlayerBase player)
    {
#ifdef SERVER
        if (!m_VoteOpen || !m_Config)
            return;
        if (!identity || !player)
            return;

        DayZGame lateGame = GetGame();
        if (!lateGame)
            return;
        if (lateGame.GetTime() - m_VoteOpenedMs >= NexoDM_Constants.MAP_VOTE_WINDOW_MS)
            return;

        // R2: NexoDM_Config.GetValidMaps() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:327.
        array<ref NexoDM_ParsedMap> lateMaps = m_Config.GetValidMaps();
        // A late join must not get different options under the same vote serial.
        if (!VoteSlotsMatch(lateMaps))
            return;

        SendMapVoteOptionsTo(player, identity, lateMaps, m_VoteOptionCount);
#endif
    }

    protected void SendMapVoteOptionsTo(PlayerBase player, PlayerIdentity identity, array<ref NexoDM_ParsedMap> maps, int optionCount)
    {
#ifdef SERVER
        if (!player || !identity || !maps)
            return;

        ScriptRPC rpc = new ScriptRPC();
        int serial = m_VoteSerial;
        int count = optionCount;
        // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57.
        rpc.Write(serial);
        rpc.Write(count);
        // Time already gone from the vote window, so a list sent late (SendMapVoteIfOpen)
        // shows the real time left instead of a fresh 20 s.
        int elapsedMs = 0;
        DayZGame elapsedGame = GetGame();
        if (elapsedGame)
            elapsedMs = elapsedGame.GetTime() - m_VoteOpenedMs;
        if (elapsedMs < 0)
            elapsedMs = 0;
        rpc.Write(elapsedMs);
        // How long the client keeps the character without input, counted from the vote opening:
        // until the next round is due when Autostart is on, never less than the vote window.
        int lockMs = NexoDM_Constants.MAP_VOTE_WINDOW_MS;
        if (m_Config && m_Config.GetAutostart())
        {
            int autostartMs = m_Config.GetAutostartDelaySeconds() * 1000;
            if (autostartMs > lockMs)
                lockMs = autostartMs;
        }
        lockMs = lockMs + NexoDM_Constants.END_LOCK_GRACE_MS;
        rpc.Write(lockMs);
        int index = 0;
        for (index = 0; index < count; index = index + 1)
        {
            NexoDM_ParsedMap optionMap = maps.Get(index);
            string optionName = string.Empty;
            // F12 (D12): the thumbnail is the game map around the arena, framed from the spawn points.
            float viewX = 0;
            float viewZ = 0;
            float viewHalfX = NexoDM_Constants.MAP_VOTE_VIEW_MIN_HALF_M;
            float viewHalfZ = NexoDM_Constants.MAP_VOTE_VIEW_MIN_HALF_M;
            if (optionMap)
            {
                optionName = optionMap.Name;
                optionMap.GetVoteView(viewX, viewZ, viewHalfX, viewHalfZ);
            }
            rpc.Write(optionName);
            rpc.Write(viewX);
            rpc.Write(viewZ);
            rpc.Write(viewHalfX);
            rpc.Write(viewHalfZ);
        }
        // R2: ScriptRPC.Send(Object,int,bool,PlayerIdentity) in scripts/3_game/gameplay.c:117.
        rpc.Send(player, NexoDM_RPC.MAP_VOTE_OPTIONS, true, identity);
#endif
    }

    // D8: push the live tally to every connected player after an accepted vote, same traversal as
    // OpenMapVote. Payload: serial, option count, then one vote count per option.
    protected void BroadcastMapVoteCounts()
    {
#ifdef SERVER
        if (!m_VoteOpen)
            return;

        EnsureCollections();
        array<int> counts = BuildMapVoteCounts();

        DayZGame game = GetGame();
        if (!game)
            return;

        array<Man> players = new array<Man>();
        // R2: DayZGame.GetPlayers(out array<Man>) in scripts/3_game/global/game.c:947.
        game.GetPlayers(players);

        int index = 0;
        for (index = 0; index < players.Count(); index = index + 1)
        {
            PlayerBase player = PlayerBase.Cast(players.Get(index));
            if (!player)
                continue;
            PlayerIdentity identity = player.GetIdentity();
            if (!identity)
                continue;

            ScriptRPC rpc = new ScriptRPC();
            int serial = m_VoteSerial;
            int count = m_VoteOptionCount;
            // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57.
            rpc.Write(serial);
            rpc.Write(count);
            int optionIndex = 0;
            for (optionIndex = 0; optionIndex < count; optionIndex = optionIndex + 1)
            {
                int votes = 0;
                if (optionIndex < counts.Count())
                    votes = counts.Get(optionIndex);
                rpc.Write(votes);
            }
            // R2: ScriptRPC.Send(Object,int,bool,PlayerIdentity) in scripts/3_game/gameplay.c:117.
            rpc.Send(player, NexoDM_RPC.MAP_VOTE_COUNTS, true, identity);
        }
#endif
    }

    protected void BroadcastRoundResult(string mapName, string winnerSteamId, string reason)
    {
#ifdef SERVER
        string winnerName = string.Empty;
        string adminStop = "admin_stop";
        string adminNext = "admin_next";
        if (reason != adminStop && reason != adminNext && winnerSteamId != string.Empty)
        {
            winnerName = GetPlayerName(winnerSteamId);
            if (winnerName == string.Empty)
            {
                NexoDM_PlayerEntry winnerEntry = GetEntry(winnerSteamId);
                if (winnerEntry)
                    winnerName = winnerEntry.playerName;
            }
        }

        array<NexoDM_PlayerEntry> ranked = CollectRoundFichas();
        int rowCount = 0;
        if (ranked)
            rowCount = ranked.Count();
        if (rowCount > 64)
            rowCount = 64;

        EnsureCollections();
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (!entry || entry.role != NexoDM_Role.PARTICIPANT)
                continue;
            SendRoundResultTo(FindPlayerBySteamId(entry.steamId), mapName, winnerName, ranked, rowCount);
        }
#endif
    }

    protected void SendRoundResultTo(PlayerBase player, string mapName, string winnerName, array<NexoDM_PlayerEntry> ranked, int rowCount)
    {
#ifdef SERVER
        if (!player)
            return;
        PlayerIdentity identity = player.GetIdentity();
        if (!identity)
            return;

        // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
        string receiverId = identity.GetPlainId();
        ScriptRPC rpc = new ScriptRPC();
        // R2: Serializer.Write(void) in scripts/1_core/proto/serializer.c:57.
        rpc.Write(winnerName);
        rpc.Write(mapName);
        rpc.Write(HudKillsToWin());
        rpc.Write(rowCount);
        int index = 0;
        for (index = 0; index < rowCount; index = index + 1)
        {
            NexoDM_PlayerEntry entry = null;
            if (ranked)
                entry = ranked.Get(index);

            string rowName = string.Empty;
            int kills = 0;
            int deaths = 0;
            int assists = 0;
            int isReceiver = 0;
            if (entry)
            {
                rowName = HudDisplayName(entry);
                kills = entry.kills;
                deaths = entry.deaths;
                assists = entry.assists;
                if (entry.steamId == receiverId)
                    isReceiver = 1;
            }
            if (rowName == string.Empty)
                rowName = "?";
            rpc.Write(rowName);
            rpc.Write(kills);
            rpc.Write(deaths);
            rpc.Write(assists);
            rpc.Write(isReceiver);
        }
        // R2: ScriptRPC.Send(Object,int,bool,PlayerIdentity) in scripts/3_game/gameplay.c:117.
        rpc.Send(player, NexoDM_RPC.HUD_ROUND_RESULT, true, identity);
#endif
    }

    protected void BroadcastGlobalTop10()
    {
#ifdef SERVER
        NexoDM_Leaderboard board = NexoDM_Leaderboard.Get();
        EnsureCollections();
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry entry = m_PlayerEntries.GetElement(index);
            if (!entry || entry.role != NexoDM_Role.PARTICIPANT)
                continue;
            SendGlobalTop10To(FindPlayerBySteamId(entry.steamId), board);
        }
#endif
    }

    protected void SendGlobalTop10To(PlayerBase player, NexoDM_Leaderboard board)
    {
#ifdef SERVER
        if (!player)
            return;
        PlayerIdentity identity = player.GetIdentity();
        if (!identity)
            return;

        string receiverId = identity.GetPlainId();
        int rowCount = 0;
        if (board)
            rowCount = board.GetCount();
        if (rowCount > NexoDM_Constants.GLOBAL_TOP_ROWS)
            rowCount = NexoDM_Constants.GLOBAL_TOP_ROWS;

        ScriptRPC rpc = new ScriptRPC();
        rpc.Write(rowCount);
        int index = 0;
        for (index = 0; index < rowCount; index = index + 1)
        {
            NexoDM_LeaderboardEntry row = null;
            if (board)
                row = board.GetEntry(index);

            string rowName = string.Empty;
            int rowPoints = 0;
            int rowKills = 0;
            int isReceiver = 0;
            if (row)
            {
                rowName = row.name;
                if (rowName == string.Empty)
                {
                    NexoDM_PlayerEntry ficha = GetEntry(row.steamId);
                    if (ficha)
                        rowName = ficha.playerName;
                }
                if (rowName == string.Empty)
                    rowName = "?";
                rowPoints = row.points;
                rowKills = row.kills;
                if (row.steamId == receiverId)
                    isReceiver = 1;
            }
            if (rowName == string.Empty)
                rowName = "?";
            rpc.Write(rowName);
            rpc.Write(rowPoints);
            rpc.Write(rowKills);
            rpc.Write(isReceiver);
        }

        // Receiver below the top rows: their own place goes under the last row. 0 = no extra row.
        int selfIndex = -1;
        if (board)
            selfIndex = board.GetRankIndex(receiverId);
        NexoDM_LeaderboardEntry selfRow = null;
        if (selfIndex >= rowCount)
            selfRow = board.GetEntry(selfIndex);
        if (!selfRow)
        {
            rpc.Write(0);
        }
        else
        {
            string selfName = selfRow.name;
            if (selfName == string.Empty)
                selfName = identity.GetName();
            if (selfName == string.Empty)
                selfName = "?";
            rpc.Write(selfIndex + 1);
            rpc.Write(selfName);
            rpc.Write(selfRow.points);
            rpc.Write(selfRow.kills);
            rpc.Write(selfRow.deaths);
        }
        rpc.Send(player, NexoDM_RPC.HUD_GLOBAL_TOP10, true, identity);
#endif
    }

    // Every participant ficha of this round, online or not. Same comparator as the round table.
    protected array<NexoDM_PlayerEntry> CollectRoundFichas()
    {
        array<NexoDM_PlayerEntry> ranked = new array<NexoDM_PlayerEntry>;
#ifdef SERVER
        EnsureCollections();
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry counted = m_PlayerEntries.GetElement(index);
            if (counted && counted.role == NexoDM_Role.PARTICIPANT)
                ranked.Insert(counted);
        }

        int a = 0;
        int b = 0;
        for (a = 0; a < ranked.Count(); a = a + 1)
        {
            int best = a;
            for (b = a + 1; b < ranked.Count(); b = b + 1)
            {
                if (IsBetterByTiebreak(ranked.Get(b), ranked.Get(best)))
                    best = b;
            }
            if (best != a)
            {
                NexoDM_PlayerEntry swap = ranked.Get(a);
                ranked.Set(a, ranked.Get(best));
                ranked.Set(best, swap);
            }
        }
#endif
        return ranked;
    }

    // Same order as OnScoreboardRequest: online participants, IsBetterByTiebreak, best first.
    protected array<NexoDM_PlayerEntry> CollectRankedParticipants()
    {
        array<NexoDM_PlayerEntry> ranked = new array<NexoDM_PlayerEntry>;
#ifdef SERVER
        EnsureCollections();
        int index = 0;
        for (index = 0; index < m_PlayerEntries.Count(); index = index + 1)
        {
            NexoDM_PlayerEntry counted = m_PlayerEntries.GetElement(index);
            if (counted && counted.role == NexoDM_Role.PARTICIPANT && IsEntryOnline(counted))
                ranked.Insert(counted);
        }

        int a = 0;
        int b = 0;
        for (a = 0; a < ranked.Count(); a = a + 1)
        {
            int best = a;
            for (b = a + 1; b < ranked.Count(); b = b + 1)
            {
                if (IsBetterByTiebreak(ranked.Get(b), ranked.Get(best)))
                    best = b;
            }
            if (best != a)
            {
                NexoDM_PlayerEntry swap = ranked.Get(a);
                ranked.Set(a, ranked.Get(best));
                ranked.Set(best, swap);
            }
        }
#endif
        return ranked;
    }

    protected bool IsBetterByTiebreak(NexoDM_PlayerEntry candidate, NexoDM_PlayerEntry current)
    {
        // F3 p5: points desc, then fewer deaths, then earlier last points change.
        if (candidate.points != current.points)
            return candidate.points > current.points;

        if (candidate.deaths != current.deaths)
            return candidate.deaths < current.deaths;

        int candidateTime = candidate.lastPointsChangeMs;
        int currentTime = current.lastPointsChangeMs;
        if (candidateTime == currentTime)
            return false;
        // 0 means "never scored": it loses to any real timestamp.
        if (candidateTime == 0)
            return false;
        if (currentTime == 0)
            return true;
        return candidateTime < currentTime;
    }

    protected string HudDisplayName(NexoDM_PlayerEntry entry)
    {
        if (!entry)
            return "?";
        string name = GetPlayerName(entry.steamId);
        if (name == string.Empty)
            name = entry.playerName;
        if (name == string.Empty)
            name = "?";
        return name;
    }

    protected string GetPlayerName(string steamId)
    {
#ifdef SERVER
        if (steamId == string.Empty)
            return string.Empty;

        PlayerBase player = FindPlayerBySteamId(steamId);
        if (!player)
            return string.Empty;

        PlayerIdentity identity = player.GetIdentity();
        if (!identity)
            return string.Empty;

        // R2: PlayerIdentity.GetName() in scripts/3_game/gameplay.c:362 (PlayerIdentityBase).
        return identity.GetName();
#else
        return string.Empty;
#endif
    }

    protected void EnrollConnectedParticipants()
    {
#ifdef SERVER
        DayZGame game = GetGame();
        if (!game)
            return;

        array<Man> players = new array<Man>();
        // R2: DayZGame.GetPlayers(out array<Man>) in scripts/3_game/global/game.c:947.
        game.GetPlayers(players);

        int index = 0;
        for (index = 0; index < players.Count(); index = index + 1)
        {
            PlayerBase player = PlayerBase.Cast(players.Get(index));
            if (!player)
                continue;

            PlayerIdentity identity = player.GetIdentity();
            if (!identity)
                continue;

            string steamId = identity.GetPlainId();
            if (steamId == string.Empty)
                continue;

            NexoDM_PlayerEntry entry = GetOrCreateEntry(steamId);
            entry.role = NexoDM_Role.PARTICIPANT;
            RememberPlayerName(entry, identity);
            ApplyRoleToPlayer(player, entry.role);
        }
#endif
    }

    protected void RememberPlayerName(NexoDM_PlayerEntry entry, PlayerIdentity identity)
    {
        if (!entry || !identity)
            return;
        // R2: PlayerIdentity.GetName() in scripts/3_game/gameplay.c:362.
        string seenName = identity.GetName();
        if (seenName == string.Empty)
            return;
        entry.playerName = seenName;
    }

    protected NexoDM_PlayerEntry GetOrCreateEntry(string steamId)
    {
        EnsureCollections();
        NexoDM_PlayerEntry entry = GetEntry(steamId);
        if (entry)
            return entry;

        entry = new NexoDM_PlayerEntry();
        entry.steamId = steamId;
        m_PlayerEntries.Set(steamId, entry);
        return entry;
    }

    protected NexoDM_PlayerEntry GetEntry(string steamId)
    {
        EnsureCollections();
        if (steamId == string.Empty)
            return null;

        if (!m_PlayerEntries.Contains(steamId))
            return null;

        return m_PlayerEntries.Get(steamId);
    }

    protected bool EnsureConfig()
    {
#ifdef SERVER
        if (m_Config)
            return true;

        // R2: NexoDM_Config.Load() in NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c:80.
        m_Config = NexoDM_Config.Load();
        if (m_Config)
            return true;
#endif
        return false;
    }

    // Broadcast scope: every FindPlayerBySteamId until the matching EndRosterScope reads one
    // GetPlayers snapshot. Only around synchronous code that sends data and creates or deletes no
    // player. Nested scopes reuse the outer snapshot.
    protected void BeginRosterScope()
    {
#ifdef SERVER
        if (m_RosterDepth == 0)
            m_RosterCache = BuildParticipantRosterByIdentity(GetGame());
        m_RosterDepth = m_RosterDepth + 1;
#endif
    }

    protected void EndRosterScope()
    {
#ifdef SERVER
        if (m_RosterDepth > 0)
            m_RosterDepth = m_RosterDepth - 1;
        if (m_RosterDepth == 0)
            m_RosterCache = null;
#endif
    }

    protected PlayerBase FindPlayerBySteamId(string steamId)
    {
#ifdef SERVER
        if (steamId == string.Empty)
            return null;

        // Inside a broadcast: same answer from the snapshot (first player with this id in
        // GetPlayers order, see BuildParticipantRosterByIdentity) without a new GetPlayers.
        if (m_RosterCache)
        {
            PlayerBase cached = null;
            if (m_RosterCache.Find(steamId, cached))
                return cached;
            return null;
        }

        DayZGame game = GetGame();
        if (!game)
            return null;

        array<Man> players = new array<Man>();
        // R2: DayZGame.GetPlayers(out array<Man>) in scripts/3_game/global/game.c:947.
        game.GetPlayers(players);

        int index = 0;
        for (index = 0; index < players.Count(); index = index + 1)
        {
            PlayerBase player = PlayerBase.Cast(players.Get(index));
            if (!player)
                continue;

            PlayerIdentity identity = player.GetIdentity();
            if (!identity)
                continue;

            string playerSteamId = identity.GetPlainId();
            if (playerSteamId == steamId)
                return player;
        }
#endif
        return null;
    }

    protected PlayerBase ResolveObjectPlayer(Object obj)
    {
        if (!obj)
            return null;

        PlayerBase directPlayer = PlayerBase.Cast(obj);
        if (directPlayer)
            return directPlayer;

        EntityAI entity = EntityAI.Cast(obj);
        if (!entity)
            return null;

        // R2: EntityAI.GetHierarchyRootPlayer() in scripts/3_game/entities/entityai.c:877.
        Man rootMan = entity.GetHierarchyRootPlayer();
        PlayerBase rootPlayer = PlayerBase.Cast(rootMan);
        if (!rootPlayer)
            rootPlayer = GrenadeUnpinnerPlayer(entity);
        return rootPlayer;
    }

    // Server: a grenade with a known unpinner blew up at pos (NexoDM_GrenadeBase.c InitiateExplosion,
    // called before its damage is dealt).
    void OnGrenadeExplosion(vector pos, string unpinnerId)
    {
#ifdef SERVER
        if (unpinnerId == string.Empty)
            return;
        DayZGame game = GetGame();
        if (!game)
            return;
        PruneGrenadeBlasts(game.GetTime());
        m_GrenadeBlastPos.Insert(pos);
        m_GrenadeBlastMs.Insert(game.GetTime());
        m_GrenadeBlastIds.Insert(unpinnerId);
#endif
    }

    protected void PruneGrenadeBlasts(int nowMs)
    {
        int blastIndex = m_GrenadeBlastMs.Count() - 1;
        while (blastIndex >= 0)
        {
            if (nowMs - m_GrenadeBlastMs.Get(blastIndex) > NexoDM_Constants.GRENADE_BLAST_WINDOW_MS)
            {
                // R2: array.RemoveOrdered(int) in scripts/1_core/proto/enscript.c:470.
                m_GrenadeBlastPos.RemoveOrdered(blastIndex);
                m_GrenadeBlastMs.RemoveOrdered(blastIndex);
                m_GrenadeBlastIds.RemoveOrdered(blastIndex);
            }
            blastIndex = blastIndex - 1;
        }
    }

    // Unpinner of the most recent grenade that blew up within GRENADE_BLAST_RADIUS_M of pos in the
    // last GRENADE_BLAST_WINDOW_MS; "" when none did.
    protected string RecentGrenadeUnpinnerNear(vector pos)
    {
        DayZGame game = GetGame();
        if (!game || !m_GrenadeBlastPos)
            return string.Empty;
        PruneGrenadeBlasts(game.GetTime());
        float radiusSq = NexoDM_Constants.GRENADE_BLAST_RADIUS_M * NexoDM_Constants.GRENADE_BLAST_RADIUS_M;
        int blastIndex = m_GrenadeBlastPos.Count() - 1;
        while (blastIndex >= 0)
        {
            // R2: vector.DistanceSq(vector,vector) in scripts/1_core/proto/enconvert.c:210.
            if (vector.DistanceSq(pos, m_GrenadeBlastPos.Get(blastIndex)) <= radiusSq)
                return m_GrenadeBlastIds.Get(blastIndex);
            blastIndex = blastIndex - 1;
        }
        return string.Empty;
    }

    // Steam id of whoever pulled the pin of obj, if obj is a grenade (NexoDM_GrenadeBase.c).
    protected string GrenadeUnpinnerId(Object obj)
    {
        Grenade_Base grenade = Grenade_Base.Cast(obj);
        if (!grenade)
            return string.Empty;
        return grenade.NexoDM_GetUnpinnerId();
    }

    // Current body of that player; null when they are offline.
    protected PlayerBase GrenadeUnpinnerPlayer(Object obj)
    {
        string unpinnerId = GrenadeUnpinnerId(obj);
        if (unpinnerId == string.Empty)
            return null;
        return FindPlayerBySteamId(unpinnerId);
    }

    protected PlayerBase ResolveSourcePlayer(EntityAI source)
    {
        if (!source)
            return null;

        PlayerBase directPlayer = PlayerBase.Cast(source);
        if (directPlayer)
            return directPlayer;

        // R2: EntityAI.GetHierarchyRootPlayer() in scripts/3_game/entities/entityai.c:877.
        Man rootMan = source.GetHierarchyRootPlayer();
        PlayerBase rootPlayer = PlayerBase.Cast(rootMan);
        if (!rootPlayer)
            rootPlayer = GrenadeUnpinnerPlayer(source);
        return rootPlayer;
    }

    protected void ApplyRoleToOnlinePlayer(string steamId, int role)
    {
#ifdef SERVER
        PlayerBase player = FindPlayerBySteamId(steamId);
        if (player)
            ApplyRoleToPlayer(player, role);
#endif
    }

    protected void ApplyRoleToPlayer(PlayerBase player, int role)
    {
#ifdef SERVER
        if (!player)
            return;

        player.m_GG_Role = role;
        // R2: EntityAI.SetSynchDirty() in scripts/3_game/entities/entityai.c:3069.
        player.SetSynchDirty();
#endif
    }

    protected void RevertFreezeIfApplied()
    {
#ifdef SERVER
        StopTimer(m_FreezeTimer);
        SetFreezeForEntries(false);
#endif
    }

    protected bool CanMutateState()
    {
#ifdef SERVER
        // R2: GetGame() in scripts/3_game/gameplay.c:636; DayZGame.IsDedicatedServer() in scripts/3_game/global/game.c:1127.
        DayZGame game = GetGame();
        if (!game)
            return false;

        if (!game.IsDedicatedServer())
            return false;

        return true;
#else
        return false;
#endif
    }

    protected void EnsureCollections()
    {
        if (!m_PlayerEntries)
            m_PlayerEntries = new map<string, ref NexoDM_PlayerEntry>;
        if (!m_WarnLog)
            m_WarnLog = new map<string, int>;
        if (!m_MapVotes)
            m_MapVotes = new map<string, int>;
        if (!m_RoundResetSteamIds)
            m_RoundResetSteamIds = new set<string>();
    }

    protected void EnsureTimers()
    {
        if (!m_RoundTimer)
            m_RoundTimer = new Timer();
        if (!m_EndStateTimer)
            m_EndStateTimer = new Timer();
        if (!m_FreezeTimer)
            m_FreezeTimer = new Timer();
        if (!m_AutostartTimer)
            m_AutostartTimer = new Timer();
        if (!m_ZoneTimer)
            m_ZoneTimer = new Timer();
        if (!m_RestartTimer)
            m_RestartTimer = new Timer();
    }

    protected void StopTimer(Timer timer)
    {
        if (!timer)
            return;

        // R2: Timer.IsRunning() in scripts/3_game/tools/tools.c:264; Timer.Stop() in scripts/3_game/tools/tools.c:617.
        if (timer.IsRunning())
            timer.Stop();
    }

    protected void LogRound(string detail)
    {
        string message = "[NexoDM] ";
        message = message + detail;
        // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
        Print(message);
    }

    protected void LogRule(string ruleId, string detail)
    {
        EnsureCollections();

        int now = 0;
        // R2: GetGame() in scripts/3_game/gameplay.c:636; DayZGame.GetTime() in scripts/3_game/global/game.c:1510.
        if (GetGame())
            now = GetGame().GetTime();

        // Same gate as NexoDM_Config.LogRule: config validation lines are not rate-limited.
        bool unguarded = false;
        if (ruleId == NexoDM_Constants.RULE_MAP_OTHER_WORLD)
            unguarded = true;
        // R2: string.IndexOf(string) in scripts/1_core/proto/enstring.c:240.
        if (ruleId.IndexOf("E_CFG_") == 0)
            unguarded = true;

        if (!unguarded)
        {
            int last = 0;
            // R2: map.Find(TKey,out TValue) in scripts/1_core/proto/enscript.c:858.
            if (m_WarnLog.Find(ruleId, last))
            {
                int elapsed = now - last;
                if (elapsed >= 0 && elapsed < NexoDM_Constants.LOG_RULE_INTERVAL_MS)
                    return;
            }

            // R2: map.Set(TKey,TValue) in scripts/1_core/proto/enscript.c:883.
            m_WarnLog.Set(ruleId, now);
        }

        string message = "[NexoDM][RoundManager] ";
        message = message + ruleId;
        message = message + " ";
        message = message + detail;
        // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
        Print(message);
    }
}

// JSON shape of one spawn group inside a map. Points stay strings ("x,y,z") until Validate parses them.
class NexoDM_SpawnGroupConfig
{
    string Name;
    ref array<string> Points;

    void NexoDM_SpawnGroupConfig()
    {
        Points = new array<string>();
    }
}

// JSON shape of one arena. WorldName is compared to GetGame().GetWorldName() (case-insensitive).
class NexoDM_MapConfig
{
    string Name;
    string WorldName;
    float SpawnRadius;
    // Fixed play-area circle (red wall, players cannot leave). Optional: "x,y,z" (y ignored) and metres.
    // Missing, empty or <= 0 = computed from the spawn points (see NexoDM_ParsedMap.ComputeAutoZone).
    string ZoneCenter;
    float ZoneRadius;
    ref array<ref NexoDM_SpawnGroupConfig> SpawnGroups;

    void NexoDM_MapConfig()
    {
        SpawnGroups = new array<ref NexoDM_SpawnGroupConfig>();
    }
}

// Runtime copy of a group: Points are vectors. Not a JSON field of NexoDM_Config (that class is what JsonFileLoader writes).
class NexoDM_ParsedSpawnGroup
{
    string Name;
    ref array<vector> Points;

    void NexoDM_ParsedSpawnGroup()
    {
        Points = new array<vector>();
    }
}

// Runtime copy of a map that belongs to the loaded world and passed the spawn rules.
class NexoDM_ParsedMap
{
    string Name;
    string WorldName;
    float SpawnRadius;
    // Play-area circle on the ground plane: ZoneCenter[0] = x, ZoneCenter[2] = z (y unused).
    vector ZoneCenter;
    float ZoneRadius;
    ref array<ref NexoDM_ParsedSpawnGroup> SpawnGroups;

    void NexoDM_ParsedMap()
    {
        SpawnGroups = new array<ref NexoDM_ParsedSpawnGroup>();
    }

    // F12 (D12): area the vote thumbnail shows. Centre of the bounding box of every spawn point
    // (world x, z) and half-extents in metres with the margin from NexoDM_Constants.
    void GetVoteView(out float centerX, out float centerZ, out float halfX, out float halfZ)
    {
        float minX = 0;
        float maxX = 0;
        float minZ = 0;
        float maxZ = 0;
        bool hasPoint = false;
        int groupIndex = 0;
        for (groupIndex = 0; groupIndex < SpawnGroups.Count(); groupIndex = groupIndex + 1)
        {
            NexoDM_ParsedSpawnGroup group = SpawnGroups.Get(groupIndex);
            if (!group || !group.Points)
                continue;
            int pointIndex = 0;
            for (pointIndex = 0; pointIndex < group.Points.Count(); pointIndex = pointIndex + 1)
            {
                vector point = group.Points.Get(pointIndex);
                float px = point[0];
                float pz = point[2];
                if (!hasPoint || px < minX)
                    minX = px;
                if (!hasPoint || px > maxX)
                    maxX = px;
                if (!hasPoint || pz < minZ)
                    minZ = pz;
                if (!hasPoint || pz > maxZ)
                    maxZ = pz;
                hasPoint = true;
            }
        }

        centerX = (minX + maxX) * 0.5;
        centerZ = (minZ + maxZ) * 0.5;
        float pad = SpawnRadius + NexoDM_Constants.MAP_VOTE_VIEW_PAD_M;
        halfX = (maxX - minX) * 0.5 * NexoDM_Constants.MAP_VOTE_VIEW_SCALE + pad;
        halfZ = (maxZ - minZ) * 0.5 * NexoDM_Constants.MAP_VOTE_VIEW_SCALE + pad;
        if (halfX < NexoDM_Constants.MAP_VOTE_VIEW_MIN_HALF_M)
            halfX = NexoDM_Constants.MAP_VOTE_VIEW_MIN_HALF_M;
        if (halfZ < NexoDM_Constants.MAP_VOTE_VIEW_MIN_HALF_M)
            halfZ = NexoDM_Constants.MAP_VOTE_VIEW_MIN_HALF_M;
    }

    // Farthest spawn point from (centerX, centerZ) on the ground plane, in metres.
    float GetMaxSpawnDistance(float centerX, float centerZ)
    {
        float maxDist = 0;
        int groupIndex = 0;
        for (groupIndex = 0; groupIndex < SpawnGroups.Count(); groupIndex = groupIndex + 1)
        {
            NexoDM_ParsedSpawnGroup group = SpawnGroups.Get(groupIndex);
            if (!group || !group.Points)
                continue;
            int pointIndex = 0;
            for (pointIndex = 0; pointIndex < group.Points.Count(); pointIndex = pointIndex + 1)
            {
                vector point = group.Points.Get(pointIndex);
                float dx = point[0] - centerX;
                float dz = point[2] - centerZ;
                // R2: Math.Sqrt(float) in scripts/1_core/proto/enmath.c:305.
                float dist = Math.Sqrt(dx * dx + dz * dz);
                if (dist > maxDist)
                    maxDist = dist;
            }
        }
        return maxDist;
    }

    // Default play area: centre of the spawn bounding box, radius = farthest spawn + SpawnRadius
    // + NexoDM_Constants.ZONE_AUTO_PAD_M, never below ZONE_MIN_RADIUS_M.
    void ComputeAutoZone(out vector center, out float radius)
    {
        float centerX = 0;
        float centerZ = 0;
        float halfX = 0;
        float halfZ = 0;
        GetVoteView(centerX, centerZ, halfX, halfZ);
        // R2: Vector(float,float,float) in scripts/1_core/proto/enmath3d.c:18.
        center = Vector(centerX, 0, centerZ);
        radius = GetMaxSpawnDistance(centerX, centerZ) + SpawnRadius + NexoDM_Constants.ZONE_AUTO_PAD_M;
        if (radius < NexoDM_Constants.ZONE_MIN_RADIUS_M)
            radius = NexoDM_Constants.ZONE_MIN_RADIUS_M;
    }
}

class NexoDM_Config
{
    int version;
    ref array<string> Admin;
    int RoundDuration;
    int KillsToWin;
    int RespawnDelay;
    int MaxPlayers;
    int MinPlayersToScore;
    string Knife;
    bool KnifeOneHit;
    bool Autostart;
    int AutostartDelaySeconds;
    // Scheduled server shutdown, in hours since the server started. Checked when the next round would
    // start (after the results and the map vote), so a round is never cut. 0 = off, also when the key
    // is missing. Needs Autostart; the host tool starts the server again after it exits.
    float RestartAfterHours;
    // Testing only. 1 = kills of AI survivors/dummies (no player behind them) count for the participant
    // who kills them. 0 (default, also when the key is missing) = only participant deaths count.
    int TestMode;
    // 1 (default, also when the key is missing: set in the constructor, JsonFileLoader only
    // overwrites keys present in the file) = after a death, film the killer (or the corpse)
    // during RespawnDelay. 0 = no camera: the vanilla death screen stays for RespawnDelay.
    int EnableDeathcam;
    string ClothingPreset;
    ref array<string> Loadouts;
    ref array<ref NexoDM_MapConfig> Maps;

    // Instance fields are written by JsonFileLoader. The parsed-map cache stays static so Save() does not emit it.
    protected static ref array<ref NexoDM_ParsedMap> s_ValidMaps;
    protected static ref map<string, int> s_LastRuleLog = new map<string, int>();

    void NexoDM_Config()
    {
        Admin = new array<string>();
        Loadouts = new array<string>();
        Maps = new array<ref NexoDM_MapConfig>();
        EnableDeathcam = 1;
    }

    static NexoDM_Config Load()
    {
        s_ValidMaps = new array<ref NexoDM_ParsedMap>();

        if (!EnsureProfileDirectory())
            return null;

        // R2: FileExist(string) in scripts/1_core/proto/ensystem.c:397.
        if (!FileExist(NexoDM_Constants.CONFIG_PATH))
        {
            NexoDM_Config defaultsConfig = NexoDM_Config.CreateDefaults();
            if (!defaultsConfig.Save())
                return null;
            // A fresh file is all placeholders. No round can start until Admin, ClothingPreset and Loadouts are real names.
            string createdMsg = NexoDM_Constants.LOG_PREFIX;
            createdMsg = createdMsg + "created config.json with PLACEHOLDER defaults; edit $profile:NexoDM\\config.json (Admin/ClothingPreset/Loadouts) before use";
            // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
            Print(createdMsg);
        }

        NexoDM_Config config = new NexoDM_Config();
        string errorMessage;
        // R2: JsonFileLoader<T>.LoadFile(string,out T,out string) in scripts/3_game/tools/jsonfileloader.c:7.
        if (!JsonFileLoader<NexoDM_Config>.LoadFile(NexoDM_Constants.CONFIG_PATH, config, errorMessage))
        {
            LogRule(NexoDM_Constants.RULE_LOAD_FAILED, errorMessage);
            return null;
        }

        if (!config)
        {
            LogRule(NexoDM_Constants.RULE_LOAD_FAILED, errorMessage);
            return null;
        }

        config.EnsureArrays();
        return config;
    }

    static NexoDM_Config CreateDefaults()
    {
        NexoDM_Config config = new NexoDM_Config();
        config.version = NexoDM_Constants.DEFAULT_VERSION;
        config.Admin.Insert(NexoDM_Constants.DEFAULT_ADMIN);
        config.RoundDuration = NexoDM_Constants.DEFAULT_ROUND_DURATION_VALUE;
        config.KillsToWin = NexoDM_Constants.DEFAULT_KILLS_TO_WIN;
        config.RespawnDelay = NexoDM_Constants.DEFAULT_RESPAWN_DELAY;
        config.MaxPlayers = NexoDM_Constants.DEFAULT_MAX_PLAYERS_VALUE;
        config.MinPlayersToScore = NexoDM_Constants.DEFAULT_MIN_PLAYERS_TO_SCORE;
        config.Knife = NexoDM_Constants.DEFAULT_KNIFE;
        config.KnifeOneHit = true;
        config.Autostart = true;
        config.AutostartDelaySeconds = NexoDM_Constants.DEFAULT_AUTOSTART_DELAY_VALUE;
        config.RestartAfterHours = NexoDM_Constants.DEFAULT_RESTART_AFTER_HOURS;
        config.TestMode = 0;
        config.EnableDeathcam = 1;
        config.ClothingPreset = NexoDM_Constants.DEFAULT_CLOTHING_PRESET;
        config.Loadouts.Insert(NexoDM_Constants.DEFAULT_LOADOUT_1);
        config.Loadouts.Insert(NexoDM_Constants.DEFAULT_LOADOUT_2);
        // Literal Maps block from dev/F0-discovery.md section 2. No migration of the old coordinate list.
        AddDefaultMaps(config);
        return config;
    }

    bool Save()
    {
        if (!EnsureProfileDirectory())
            return false;

        string errorMessage;
        // R2: JsonFileLoader<T>.SaveFile(string,T,out string) in scripts/3_game/tools/jsonfileloader.c:42.
        if (!JsonFileLoader<NexoDM_Config>.SaveFile(NexoDM_Constants.CONFIG_PATH, this, errorMessage))
        {
            LogRule(NexoDM_Constants.RULE_SAVE_FAILED, errorMessage);
            return false;
        }

        return true;
    }

    bool Validate()
    {
        EnsureArrays();
        s_ValidMaps = new array<ref NexoDM_ParsedMap>();

        bool valid = true;

        if (version != NexoDM_Constants.DEFAULT_VERSION)
        {
            LogRule(NexoDM_Constants.RULE_VERSION, NexoDM_Constants.KEY_VERSION);
            valid = false;
        }

        string roundDetail = string.Empty;
        if (RoundDuration <= 0)
            roundDetail = NexoDM_Constants.KEY_ROUND_DURATION;
        if (KillsToWin <= 0)
        {
            if (roundDetail != string.Empty)
                roundDetail = roundDetail + " ";
            roundDetail = roundDetail + NexoDM_Constants.KEY_KILLS_TO_WIN;
        }
        if (roundDetail != string.Empty)
        {
            LogRule(NexoDM_Constants.RULE_ROUND, roundDetail);
            valid = false;
        }

        if (RespawnDelay < 0 || RespawnDelay > NexoDM_Constants.RESPAWN_DELAY_MAX)
        {
            LogRule(NexoDM_Constants.RULE_RESPAWN_DELAY, NexoDM_Constants.KEY_RESPAWN_DELAY);
            valid = false;
        }

        if (MaxPlayers < 2)
        {
            LogRule(NexoDM_Constants.RULE_MAX_PLAYERS_INVALID, NexoDM_Constants.KEY_MAX_PLAYERS);
            valid = false;
        }

        if (MinPlayersToScore < 1)
        {
            LogRule(NexoDM_Constants.RULE_MIN_PLAYERS, NexoDM_Constants.KEY_MIN_PLAYERS);
            valid = false;
        }
        // No comparison with MaxPlayers: it no longer caps the round (dev/memory/bug-ledger.md NDM-01).

        if (!ValidateKnife())
            valid = false;

        if (!ValidatePresetField(ClothingPreset, NexoDM_Constants.KEY_CLOTHING_PRESET))
            valid = false;

        if (!Loadouts || Loadouts.Count() == 0)
        {
            LogRule(NexoDM_Constants.RULE_PRESET, NexoDM_Constants.KEY_LOADOUTS);
            valid = false;
        }
        else
        {
            int loadoutIndex = 0;
            for (loadoutIndex = 0; loadoutIndex < Loadouts.Count(); loadoutIndex = loadoutIndex + 1)
            {
                string loadoutName = Loadouts.Get(loadoutIndex);
                if (!ValidatePresetField(loadoutName, NexoDM_Constants.KEY_LOADOUTS))
                    valid = false;
            }
        }

        if (!ValidateMaps())
            valid = false;

        return valid;
    }

    // Placeholder names (CAMBIAR_*) are logged at round start. Non-blocking: the 4_World preset resolve is what rejects the round.
    void LogPlaceholderWarnings()
    {
        EnsureArrays();

        int i = 0;
        for (i = 0; i < Admin.Count(); i = i + 1)
        {
            string adminId = Admin.Get(i);
            if (adminId == NexoDM_Constants.DEFAULT_ADMIN)
                LogPlaceholder("admin id", adminId);
        }

        if (ClothingPreset == NexoDM_Constants.DEFAULT_CLOTHING_PRESET)
            LogPlaceholder("ClothingPreset", ClothingPreset);

        for (i = 0; i < Loadouts.Count(); i = i + 1)
        {
            string loadoutName = Loadouts.Get(i);
            if (loadoutName == NexoDM_Constants.DEFAULT_LOADOUT_1 || loadoutName == NexoDM_Constants.DEFAULT_LOADOUT_2)
                LogPlaceholder("Loadout", loadoutName);
        }
    }

    protected void LogPlaceholder(string fieldName, string value)
    {
        string message = NexoDM_Constants.LOG_PREFIX;
        message = message + "PLACEHOLDER ";
        message = message + fieldName;
        message = message + " (edit config.json before use): ";
        message = message + value;
        // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
        Print(message);
    }

    array<string> GetAdmins()
    {
        EnsureArrays();
        return Admin;
    }

    string GetClothingPreset()
    {
        return ClothingPreset;
    }

    array<string> GetLoadouts()
    {
        EnsureArrays();
        return Loadouts;
    }

    string GetKnife()
    {
        return Knife;
    }

    bool GetKnifeOneHit()
    {
        return KnifeOneHit;
    }

    int GetRoundDuration()
    {
        if (RoundDuration > 0)
            return RoundDuration;
        return NexoDM_Constants.DEFAULT_ROUND_DURATION_VALUE;
    }

    int GetKillsToWin()
    {
        return KillsToWin;
    }

    int GetRespawnDelay()
    {
        return RespawnDelay;
    }

    int GetMaxPlayers()
    {
        if (MaxPlayers >= 2)
            return MaxPlayers;
        return NexoDM_Constants.DEFAULT_MAX_PLAYERS_VALUE;
    }

    int GetMinPlayersToScore()
    {
        if (MinPlayersToScore >= 1)
            return MinPlayersToScore;
        return NexoDM_Constants.DEFAULT_MIN_PLAYERS_TO_SCORE;
    }

    bool IsTestMode()
    {
        return TestMode == 1;
    }

    bool IsDeathcamEnabled()
    {
        return EnableDeathcam != 0;
    }

    bool GetAutostart()
    {
        return Autostart;
    }

    // Soft-fallback: a non-positive delay logs and uses the default. It does not fail Validate().
    // Only consulted while GetAutostart() is true. F3 owns the timer.
    int GetAutostartDelaySeconds()
    {
        if (AutostartDelaySeconds > 0)
            return AutostartDelaySeconds;

        LogRule(NexoDM_Constants.RULE_AUTOSTART_DELAY_INVALID, AutostartDelaySeconds.ToString());
        return NexoDM_Constants.DEFAULT_AUTOSTART_DELAY_VALUE;
    }

    // Negative values count as 0 (off).
    float GetRestartAfterHours()
    {
        if (RestartAfterHours > 0)
            return RestartAfterHours;
        return 0;
    }

    // Maps of the loaded world, filled by Validate(). Groups carry array<vector>, not the raw strings.
    array<ref NexoDM_ParsedMap> GetValidMaps()
    {
        if (!s_ValidMaps)
            s_ValidMaps = new array<ref NexoDM_ParsedMap>();
        return s_ValidMaps;
    }

    protected void EnsureArrays()
    {
        if (!Admin)
            Admin = new array<string>();
        if (!Loadouts)
            Loadouts = new array<string>();
        if (!Maps)
            Maps = new array<ref NexoDM_MapConfig>();

        int mapIndex = 0;
        for (mapIndex = 0; mapIndex < Maps.Count(); mapIndex = mapIndex + 1)
        {
            NexoDM_MapConfig mapCfg = Maps.Get(mapIndex);
            if (!mapCfg)
                continue;
            if (!mapCfg.SpawnGroups)
                mapCfg.SpawnGroups = new array<ref NexoDM_SpawnGroupConfig>();

            int groupIndex = 0;
            for (groupIndex = 0; groupIndex < mapCfg.SpawnGroups.Count(); groupIndex = groupIndex + 1)
            {
                NexoDM_SpawnGroupConfig group = mapCfg.SpawnGroups.Get(groupIndex);
                if (!group)
                    continue;
                if (!group.Points)
                    group.Points = new array<string>();
            }
        }
    }

    protected static bool EnsureProfileDirectory()
    {
        // R2: FileExist(string) in scripts/1_core/proto/ensystem.c:397; local mods use it for profile dirs before MakeDirectory.
        if (FileExist(NexoDM_Constants.PROFILE_DIR))
            return true;

        // R2: MakeDirectory(string) in scripts/1_core/proto/ensystem.c:525.
        if (!MakeDirectory(NexoDM_Constants.PROFILE_DIR))
        {
            LogRule(NexoDM_Constants.RULE_DIR_CREATE_FAILED, NexoDM_Constants.PROFILE_DIR);
            return false;
        }

        return true;
    }

    protected bool ValidatePresetField(string presetName, string fieldName)
    {
        // R2: string.Trim() in scripts/1_core/proto/enstring.c:304.
        string trimmedName = presetName.Trim();
        if (trimmedName == string.Empty)
        {
            LogRule(NexoDM_Constants.RULE_PRESET, fieldName);
            return false;
        }

        // R2: LB_PresetLoader lives in 4_World and is invisible from this Game module.
        // StartGame (NexoDM_RoundManager) resolves ClothingPreset and every Loadouts entry
        // with LB_PresetLoader.Get.GetPreset after this method returns.
        return true;
    }

    protected bool ValidateKnife()
    {
        // R2: string.Trim() in scripts/1_core/proto/enstring.c:304.
        string knifeName = Knife.Trim();
        if (knifeName == string.Empty)
        {
            LogRule(NexoDM_Constants.RULE_KNIFE_INVALID, Knife);
            return false;
        }

        string cfgPath = NexoDM_Constants.CFG_VEHICLES;
        cfgPath = cfgPath + knifeName;
        // R2: GetGame() in scripts/3_game/gameplay.c:636.
        DayZGame game = GetGame();
        if (!game)
        {
            LogRule(NexoDM_Constants.RULE_KNIFE_INVALID, knifeName);
            return false;
        }

        // R2: DayZGame.ConfigIsExisting(string) in scripts/3_game/global/game.c:611.
        if (!game.ConfigIsExisting(cfgPath))
        {
            LogRule(NexoDM_Constants.RULE_KNIFE_INVALID, knifeName);
            return false;
        }

        return true;
    }

    protected bool ValidateMaps()
    {
        if (!Maps || Maps.Count() == 0)
        {
            LogRule(NexoDM_Constants.RULE_MAPS, NexoDM_Constants.KEY_MAPS);
            return false;
        }

        bool spawnOk = true;
        int mapIndex = 0;
        for (mapIndex = 0; mapIndex < Maps.Count(); mapIndex = mapIndex + 1)
        {
            NexoDM_MapConfig mapCfg = Maps.Get(mapIndex);
            if (!mapCfg)
            {
                LogRule(NexoDM_Constants.RULE_SPAWN, NexoDM_Constants.KEY_MAPS);
                spawnOk = false;
                continue;
            }

            if (!WorldMatches(mapCfg.WorldName))
            {
                LogRule(NexoDM_Constants.RULE_MAP_OTHER_WORLD, mapCfg.Name);
                continue;
            }

            NexoDM_ParsedMap parsed = ParseMap(mapCfg);
            if (!parsed)
                spawnOk = false;
            else
                s_ValidMaps.Insert(parsed);
        }

        if (!spawnOk)
            return false;

        if (!s_ValidMaps || s_ValidMaps.Count() == 0)
        {
            LogRule(NexoDM_Constants.RULE_MAPS, NexoDM_Constants.KEY_MAPS);
            return false;
        }

        return true;
    }

    protected bool WorldMatches(string mapWorld)
    {
        // R2: GetGame() in scripts/3_game/gameplay.c:636.
        DayZGame game = GetGame();
        if (!game)
            return false;

        // R2: CGame.GetWorldName() in scripts/3_game/global/game.c:934.
        string loaded = game.GetWorldName();
        string wanted = mapWorld;
        // R2: string.ToLower() in scripts/1_core/proto/enstring.c:171. Mutates the receiver, so both are copies.
        loaded.ToLower();
        wanted.ToLower();
        if (loaded == string.Empty)
            return false;
        return loaded == wanted;
    }

    protected NexoDM_ParsedMap ParseMap(NexoDM_MapConfig mapCfg)
    {
        if (!mapCfg.SpawnGroups || mapCfg.SpawnGroups.Count() == 0)
        {
            string emptyGroups = NexoDM_Constants.KEY_SPAWN_GROUPS;
            emptyGroups = emptyGroups + " ";
            emptyGroups = emptyGroups + mapCfg.Name;
            LogRule(NexoDM_Constants.RULE_SPAWN, emptyGroups);
            return null;
        }

        NexoDM_ParsedMap parsed = new NexoDM_ParsedMap();
        parsed.Name = mapCfg.Name;
        parsed.WorldName = mapCfg.WorldName;
        parsed.SpawnRadius = mapCfg.SpawnRadius;

        bool pointsOk = true;
        int groupIndex = 0;
        for (groupIndex = 0; groupIndex < mapCfg.SpawnGroups.Count(); groupIndex = groupIndex + 1)
        {
            NexoDM_SpawnGroupConfig group = mapCfg.SpawnGroups.Get(groupIndex);
            if (!group || !group.Points || group.Points.Count() == 0)
            {
                string emptyPoints = NexoDM_Constants.KEY_POINTS;
                emptyPoints = emptyPoints + " ";
                emptyPoints = emptyPoints + mapCfg.Name;
                LogRule(NexoDM_Constants.RULE_SPAWN, emptyPoints);
                pointsOk = false;
                continue;
            }

            NexoDM_ParsedSpawnGroup parsedGroup = new NexoDM_ParsedSpawnGroup();
            parsedGroup.Name = group.Name;

            int pointIndex = 0;
            for (pointIndex = 0; pointIndex < group.Points.Count(); pointIndex = pointIndex + 1)
            {
                vector parsedPoint = vector.Zero;
                string rawPoint = group.Points.Get(pointIndex);
                if (!TryParseCoord(rawPoint, parsedPoint))
                {
                    string badPoint = NexoDM_Constants.KEY_POINTS;
                    badPoint = badPoint + " ";
                    badPoint = badPoint + rawPoint;
                    LogRule(NexoDM_Constants.RULE_SPAWN, badPoint);
                    pointsOk = false;
                }
                else
                {
                    parsedGroup.Points.Insert(parsedPoint);
                }
            }

            if (parsedGroup.Points.Count() > 0)
                parsed.SpawnGroups.Insert(parsedGroup);
        }

        if (!pointsOk)
            return null;
        if (parsed.SpawnGroups.Count() == 0)
            return null;
        ParseZone(mapCfg, parsed);
        return parsed;
    }

    // Fixed play area. A bad or missing ZoneCenter/ZoneRadius falls back to the automatic value
    // (logged) instead of rejecting the map: the arena still plays, only the wall moves.
    protected void ParseZone(NexoDM_MapConfig mapCfg, NexoDM_ParsedMap parsed)
    {
        vector autoCenter = vector.Zero;
        float autoRadius = 0;
        parsed.ComputeAutoZone(autoCenter, autoRadius);
        parsed.ZoneCenter = autoCenter;
        parsed.ZoneRadius = autoRadius;

        // R2: string.Trim() in scripts/1_core/proto/enstring.c:304.
        string rawCenter = mapCfg.ZoneCenter.Trim();
        if (rawCenter != string.Empty)
        {
            vector customCenter = vector.Zero;
            if (TryParseCoord(rawCenter, customCenter))
            {
                customCenter[1] = 0;
                parsed.ZoneCenter = customCenter;
            }
            else
            {
                string badCenter = NexoDM_Constants.KEY_ZONE_CENTER;
                badCenter = badCenter + " ";
                badCenter = badCenter + mapCfg.Name;
                LogRule(NexoDM_Constants.RULE_ZONE, badCenter);
            }
        }

        if (mapCfg.ZoneRadius > 0)
            parsed.ZoneRadius = mapCfg.ZoneRadius;
        else if (rawCenter != string.Empty)
            parsed.ZoneRadius = parsed.GetMaxSpawnDistance(parsed.ZoneCenter[0], parsed.ZoneCenter[2]) + parsed.SpawnRadius + NexoDM_Constants.ZONE_AUTO_PAD_M;

        // A spawn outside the circle would be pushed back in the moment the player appears.
        float farthest = parsed.GetMaxSpawnDistance(parsed.ZoneCenter[0], parsed.ZoneCenter[2]);
        if (farthest > parsed.ZoneRadius)
        {
            string outside = NexoDM_Constants.KEY_ZONE_RADIUS;
            outside = outside + " ";
            outside = outside + mapCfg.Name;
            outside = outside + " < ";
            outside = outside + farthest.ToString();
            LogRule(NexoDM_Constants.RULE_ZONE_SPAWN_OUTSIDE, outside);
        }
    }

    protected bool TryParseCoord(string raw, out vector parsed)
    {
        parsed = vector.Zero;
        // R2: string.Trim() in scripts/1_core/proto/enstring.c:304.
        string value = raw.Trim();
        TStringArray parts = new TStringArray();
        // R2: string.Split(string,out array<string>) in scripts/1_core/proto/enstring.c:396.
        value.Split(NexoDM_Constants.COORD_SEPARATOR, parts);

        if (parts.Count() != 3)
            return false;

        float x = 0.0;
        float y = 0.0;
        float z = 0.0;
        // R2: string.Trim() in scripts/1_core/proto/enstring.c:304.
        string partX = parts.Get(0).Trim();
        string partY = parts.Get(1).Trim();
        string partZ = parts.Get(2).Trim();

        if (!TryParseFloat(partX, x))
            return false;
        if (!TryParseFloat(partY, y))
            return false;
        if (!TryParseFloat(partZ, z))
            return false;

        // R2: Vector(float,float,float) in scripts/1_core/proto/enmath3d.c:18.
        parsed = Vector(x, y, z);
        return true;
    }

    protected bool TryParseFloat(string raw, out float parsed)
    {
        parsed = 0.0;
        // R2: string.Trim() in scripts/1_core/proto/enstring.c:304.
        string value = raw.Trim();
        if (!IsFloatString(value))
            return false;

        // R2: string.ToFloat() in scripts/1_core/proto/enstring.c:46.
        parsed = value.ToFloat();
        return true;
    }

    protected bool IsFloatString(string value)
    {
        if (value == string.Empty)
            return false;

        int dotCount = 0;
        int digitCount = 0;
        int valueIndex = 0;
        // R2: string.Length()/Substring()/IndexOf() in scripts/1_core/proto/enstring.c:199/:113/:240.
        for (valueIndex = 0; valueIndex < value.Length(); valueIndex = valueIndex + 1)
        {
            string current = value.Substring(valueIndex, 1);
            if (current == NexoDM_Constants.MINUS)
            {
                if (valueIndex != 0)
                    return false;
            }
            else if (current == NexoDM_Constants.DOT)
            {
                dotCount = dotCount + 1;
                if (dotCount > 1)
                    return false;
            }
            else if (NexoDM_Constants.DIGITS.IndexOf(current) == -1)
            {
                return false;
            }
            else
            {
                digitCount = digitCount + 1;
            }
        }

        return digitCount > 0;
    }

    protected static void AddDefaultMaps(NexoDM_Config config)
    {
        NexoDM_MapConfig kamyshovo = AddMap(config, "Kamyshovo", "ChernarusPlus");
        NexoDM_SpawnGroupConfig kamyshovoEste = AddGroup(kamyshovo, "Este");
        kamyshovoEste.Points.Insert("12252.5,5.7,3513.9");
        kamyshovoEste.Points.Insert("12239.5,5.4,3539.2");
        kamyshovoEste.Points.Insert("12227.7,5.7,3510.7");
        kamyshovoEste.Points.Insert("12247.7,5.4,3529.5");
        kamyshovoEste.Points.Insert("12210.9,5.5,3545.2");
        kamyshovoEste.Points.Insert("12240.1,6.0,3512.3");
        kamyshovoEste.Points.Insert("12215.4,6.1,3509.1");
        kamyshovoEste.Points.Insert("12231.9,5.7,3541.8");
        kamyshovoEste.Points.Insert("12250.5,5.6,3521.0");
        NexoDM_SpawnGroupConfig kamyshovoCentro = AddGroup(kamyshovo, "Centro");
        kamyshovoCentro.Points.Insert("12198.4,5.5,3544.4");
        kamyshovoCentro.Points.Insert("12153.4,6.1,3501.2");
        kamyshovoCentro.Points.Insert("12178.2,6.1,3504.4");
        kamyshovoCentro.Points.Insert("12127.8,6.0,3548.5");
        kamyshovoCentro.Points.Insert("12156.1,5.8,3545.5");
        kamyshovoCentro.Points.Insert("12071.2,6.4,3490.7");
        kamyshovoCentro.Points.Insert("12116.2,6.6,3496.4");
        kamyshovoCentro.Points.Insert("12091.4,6.5,3493.2");
        kamyshovoCentro.Points.Insert("12173.6,5.7,3544.6");
        kamyshovoCentro.Points.Insert("12140.7,5.9,3546.4");
        kamyshovoCentro.Points.Insert("12115.6,6.3,3551.8");
        kamyshovoCentro.Points.Insert("12103.8,6.3,3494.8");
        kamyshovoCentro.Points.Insert("12165.8,6.4,3502.8");
        kamyshovoCentro.Points.Insert("12128.6,6.3,3498.0");
        kamyshovoCentro.Points.Insert("12141.0,6.5,3499.6");
        kamyshovoCentro.Points.Insert("12190.6,6.3,3505.9");
        kamyshovoCentro.Points.Insert("12186.0,5.9,3544.5");
        kamyshovoCentro.Points.Insert("12164.8,6.1,3545.1");
        kamyshovoCentro.Points.Insert("12079.0,6.2,3491.7");

        NexoDM_MapConfig vybor = AddMap(config, "Vybor", "ChernarusPlus");
        NexoDM_SpawnGroupConfig vyborSureste = AddGroup(vybor, "Sureste");
        vyborSureste.Points.Insert("3980.4,321.2,8938.5");
        vyborSureste.Points.Insert("3968.8,320.8,8935.0");
        vyborSureste.Points.Insert("3946.4,317.3,8943.9");
        vyborSureste.Points.Insert("3935.6,315.8,8947.4");
        vyborSureste.Points.Insert("3919.2,313.5,8960.0");
        vyborSureste.Points.Insert("3960.2,319.6,8938.7");
        vyborSureste.Points.Insert("3928.1,315.1,8952.1");
        NexoDM_SpawnGroupConfig vyborNoroeste = AddGroup(vybor, "Noroeste");
        vyborNoroeste.Points.Insert("3829.8,313.4,9084.7");
        vyborNoroeste.Points.Insert("3826.7,313.0,9067.5");
        vyborNoroeste.Points.Insert("3854.1,311.9,9027.2");
        vyborNoroeste.Points.Insert("3844.1,312.7,9049.2");
        vyborNoroeste.Points.Insert("3819.2,312.9,9060.7");
        vyborNoroeste.Points.Insert("3807.4,313.3,9055.9");
        vyborNoroeste.Points.Insert("3835.4,313.1,9058.3");
        vyborNoroeste.Points.Insert("3846.1,312.5,9037.2");
        vyborNoroeste.Points.Insert("3860.3,312.0,9014.3");
        vyborNoroeste.Points.Insert("3828.3,313.5,9076.1");
        vyborNoroeste.Points.Insert("3853.8,312.3,9034.8");
        NexoDM_SpawnGroupConfig vyborSuroeste = AddGroup(vybor, "Suroeste");
        vyborSuroeste.Points.Insert("3907.7,312.2,8965.3");
        vyborSuroeste.Points.Insert("3855.0,311.1,8980.3");
        vyborSuroeste.Points.Insert("3850.3,311.0,8932.0");
        vyborSuroeste.Points.Insert("3852.7,311.1,8969.0");
        vyborSuroeste.Points.Insert("3871.9,310.8,8974.5");
        vyborSuroeste.Points.Insert("3889.8,311.4,8927.9");
        vyborSuroeste.Points.Insert("3836.2,311.2,8952.6");
        vyborSuroeste.Points.Insert("3861.6,311.9,9002.4");
        vyborSuroeste.Points.Insert("3894.7,311.7,8950.2");
        vyborSuroeste.Points.Insert("3872.6,311.3,8925.0");
        vyborSuroeste.Points.Insert("3886.5,311.4,8965.9");
        vyborSuroeste.Points.Insert("3850.8,311.0,8953.9");
        vyborSuroeste.Points.Insert("3836.2,311.2,8938.4");
        vyborSuroeste.Points.Insert("3869.5,311.0,8960.6");
        vyborSuroeste.Points.Insert("3894.7,311.6,8938.3");
        vyborSuroeste.Points.Insert("3842.4,311.0,8965.1");
        vyborSuroeste.Points.Insert("3845.4,311.2,8943.6");
        vyborSuroeste.Points.Insert("3896.8,312.0,8964.8");
        vyborSuroeste.Points.Insert("3862.2,311.4,8970.4");
        vyborSuroeste.Points.Insert("3858.2,311.6,8988.8");
        vyborSuroeste.Points.Insert("3865.2,311.0,8980.5");
        vyborSuroeste.Points.Insert("3882.2,311.3,8923.7");
        vyborSuroeste.Points.Insert("3858.5,311.3,8929.2");
        vyborSuroeste.Points.Insert("3901.8,312.2,8954.9");
        vyborSuroeste.Points.Insert("3878.9,311.2,8969.5");
        vyborSuroeste.Points.Insert("3854.3,311.0,8961.1");
        vyborSuroeste.Points.Insert("3843.8,311.3,8954.2");

        NexoDM_MapConfig pavlovo = AddMap(config, "Pavlovo_Militar", "ChernarusPlus");
        NexoDM_SpawnGroupConfig pavlovoSur = AddGroup(pavlovo, "Sur");
        pavlovoSur.Points.Insert("2004.8,107.4,3320.4");
        pavlovoSur.Points.Insert("1994.2,110.0,3333.1");
        pavlovoSur.Points.Insert("2014.9,104.7,3312.1");
        pavlovoSur.Points.Insert("1978.5,113.6,3352.5");
        pavlovoSur.Points.Insert("2030.7,99.8,3302.9");
        pavlovoSur.Points.Insert("1910.5,126.2,3431.6");
        pavlovoSur.Points.Insert("1947.1,119.6,3391.4");
        pavlovoSur.Points.Insert("1931.4,122.7,3410.9");
        pavlovoSur.Points.Insert("1962.8,116.4,3372.0");
        pavlovoSur.Points.Insert("1920.8,124.3,3423.5");
        NexoDM_SpawnGroupConfig pavlovoEste = AddGroup(pavlovo, "Este");
        pavlovoEste.Points.Insert("2102.5,103.3,3446.8");
        pavlovoEste.Points.Insert("2109.8,99.6,3428.9");
        pavlovoEste.Points.Insert("2112.8,96.6,3416.2");
        pavlovoEste.Points.Insert("2092.5,107.5,3469.6");
        pavlovoEste.Points.Insert("2112.8,92.8,3390.7");
        pavlovoEste.Points.Insert("2109.4,91.9,3359.7");
        pavlovoEste.Points.Insert("2082.4,109.5,3492.5");
        pavlovoEste.Points.Insert("2112.8,92.1,3378.1");
        pavlovoEste.Points.Insert("2113.6,94.3,3403.2");
        pavlovoEste.Points.Insert("2121.4,92.6,3383.5");

        NexoDM_MapConfig grishino = AddMap(config, "Grishino", "ChernarusPlus");
        NexoDM_SpawnGroupConfig grishinoNoreste = AddGroup(grishino, "Noreste");
        grishinoNoreste.Points.Insert("6068.6,271.9,10314.3");
        grishinoNoreste.Points.Insert("6048.4,270.2,10318.6");
        grishinoNoreste.Points.Insert("6036.3,269.2,10321.4");
        grishinoNoreste.Points.Insert("6021.5,268.0,10326.4");
        grishinoNoreste.Points.Insert("6010.9,267.8,10330.5");
        grishinoNoreste.Points.Insert("6028.9,268.9,10323.9");
        NexoDM_SpawnGroupConfig grishinoSuroeste = AddGroup(grishino, "Suroeste");
        grishinoSuroeste.Points.Insert("5907.7,270.6,10239.9");
        grishinoSuroeste.Points.Insert("5915.6,274.2,10209.9");
        grishinoSuroeste.Points.Insert("5926.5,276.2,10202.8");
        grishinoSuroeste.Points.Insert("5896.9,271.7,10224.5");
        grishinoSuroeste.Points.Insert("5905.6,272.6,10217.5");
        grishinoSuroeste.Points.Insert("5886.5,272.1,10213.7");
        grishinoSuroeste.Points.Insert("5934.5,277.5,10197.9");
        grishinoSuroeste.Points.Insert("5929.1,269.0,10266.8");
        NexoDM_SpawnGroupConfig grishinoNorte = AddGroup(grishino, "Norte");
        grishinoNorte.Points.Insert("5923.4,269.1,10259.4");
        grishinoNorte.Points.Insert("5982.7,266.9,10345.0");
        grishinoNorte.Points.Insert("5934.9,268.4,10274.2");
        grishinoNorte.Points.Insert("6000.4,267.0,10334.7");
        grishinoNorte.Points.Insert("5974.7,267.0,10335.3");
        grishinoNorte.Points.Insert("5952.8,267.7,10302.0");
        grishinoNorte.Points.Insert("5991.9,267.0,10361.4");
        grishinoNorte.Points.Insert("5964.4,267.2,10319.7");
        grishinoNorte.Points.Insert("5943.4,268.0,10287.2");
        grishinoNorte.Points.Insert("5990.7,267.2,10351.0");
        grishinoNorte.Points.Insert("5969.5,267.4,10327.5");
        grishinoNorte.Points.Insert("5948.1,268.2,10294.6");
        grishinoNorte.Points.Insert("5989.4,266.9,10340.6");
        grishinoNorte.Points.Insert("5939.1,268.5,10280.7");
        grishinoNorte.Points.Insert("5982.1,267.2,10338.0");
    }

    protected static NexoDM_MapConfig AddMap(NexoDM_Config config, string name, string world)
    {
        NexoDM_MapConfig mapCfg = new NexoDM_MapConfig();
        mapCfg.Name = name;
        mapCfg.WorldName = world;
        mapCfg.SpawnRadius = NexoDM_Constants.DEFAULT_SPAWN_RADIUS;
        config.Maps.Insert(mapCfg);
        return mapCfg;
    }

    protected static NexoDM_SpawnGroupConfig AddGroup(NexoDM_MapConfig mapCfg, string name)
    {
        NexoDM_SpawnGroupConfig group = new NexoDM_SpawnGroupConfig();
        group.Name = name;
        mapCfg.SpawnGroups.Insert(group);
        return group;
    }

    protected static bool IsUnguardedConfigRule(string ruleId)
    {
        if (ruleId == NexoDM_Constants.RULE_MAP_OTHER_WORLD)
            return true;
        // Zone warnings name a map each: a second map's warning must not be gated by the first's.
        if (ruleId == NexoDM_Constants.RULE_ZONE || ruleId == NexoDM_Constants.RULE_ZONE_SPAWN_OUTSIDE)
            return true;
        // R2: string.IndexOf(string) in scripts/1_core/proto/enstring.c:240.
        if (ruleId.IndexOf("E_CFG_") == 0)
            return true;
        return false;
    }

    protected static void LogRule(string ruleId, string detail)
    {
        if (!s_LastRuleLog)
            s_LastRuleLog = new map<string, int>();

        int now = 0;
        // R2: GetGame() in scripts/3_game/gameplay.c:636; DayZGame.GetTime() in scripts/3_game/global/game.c:1510.
        if (GetGame())
            now = GetGame().GetTime();

        // E_CFG_* and W_CFG_MAP_OTHER_WORLD always print. The 30 s gate hid a second other-world map
        // and a retry of StartGame inside that window.
        if (!IsUnguardedConfigRule(ruleId))
        {
            int last = 0;
            // R2: map.Find(TKey,out TValue) in scripts/1_core/proto/enscript.c:858.
            if (s_LastRuleLog.Find(ruleId, last))
            {
                int elapsed = now - last;
                if (elapsed >= 0 && elapsed < NexoDM_Constants.LOG_RULE_INTERVAL_MS)
                    return;
            }

            // R2: map.Set(TKey,TValue) in scripts/1_core/proto/enscript.c:883.
            s_LastRuleLog.Set(ruleId, now);
        }

        string message = NexoDM_Constants.LOG_PREFIX;
        message = message + ruleId;
        message = message + " ";
        message = message + detail;
        // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
        Print(message);
    }
}

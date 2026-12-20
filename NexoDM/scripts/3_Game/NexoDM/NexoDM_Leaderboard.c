class NexoDM_LeaderboardEntry
{
    string steamId;
    string name;
    int points;
    int kills;
    int rounds;
    // Added after the first boards were written: rows from older files load as 0.
    int deaths;
}

// JSON document. Kept off NexoDM_Leaderboard so SaveFile does not write the static cache.
class NexoDM_LeaderboardFile
{
    ref array<ref NexoDM_LeaderboardEntry> entries;

    void NexoDM_LeaderboardFile()
    {
        entries = new array<ref NexoDM_LeaderboardEntry>();
    }
}

// Server global board. Load on first use. One row per SteamID.
class NexoDM_Leaderboard
{
    protected static ref NexoDM_Leaderboard s_Instance;

    protected bool m_Loaded;
    protected ref array<ref NexoDM_LeaderboardEntry> m_Entries;

    void NexoDM_Leaderboard()
    {
        m_Loaded = false;
        m_Entries = new array<ref NexoDM_LeaderboardEntry>();
    }

    static NexoDM_Leaderboard Get()
    {
#ifdef SERVER
        if (!s_Instance)
            s_Instance = new NexoDM_Leaderboard();
        s_Instance.EnsureLoaded();
        return s_Instance;
#else
        return null;
#endif
    }

    void AddRound(string steamId, string playerName, int gainedPoints, int gainedKills, int gainedDeaths = 0)
    {
        if (steamId == string.Empty)
            return;

        int index = FindEntryIndex(steamId);
        NexoDM_LeaderboardEntry row = null;
        if (index >= 0)
            row = m_Entries.Get(index);

        bool added = !row;
        if (added)
        {
            row = new NexoDM_LeaderboardEntry();
            row.steamId = steamId;
            row.name = string.Empty;
            row.points = 0;
            row.kills = 0;
            row.rounds = 0;
            row.deaths = 0;
            m_Entries.Insert(row);
            index = m_Entries.Count() - 1;
        }

        int oldPoints = row.points;
        int oldKills = row.kills;

        row.points = row.points + gainedPoints;
        row.kills = row.kills + gainedKills;
        row.rounds = row.rounds + 1;
        // Deaths do not change the order, so they never move the row.
        if (gainedDeaths > 0)
            row.deaths = row.deaths + gainedDeaths;
        if (playerName != string.Empty)
            row.name = playerName;

        bool scoreUnchanged = (row.points == oldPoints) && (row.kills == oldKills);
        if (!added && scoreUnchanged)
            return;

        // One comparison per statement: the engine rejected this condition as a syntax error when
        // it was a single expression split over two lines.
        bool decreased = false;
        if (row.points < oldPoints)
            decreased = true;
        if (row.points == oldPoints)
        {
            if (row.kills < oldKills)
                decreased = true;
        }
        if (!added && decreased)
        {
            SortEntries();
            return;
        }

        RestoreRankAfterIncrease(index);
    }

    int GetCount()
    {
        if (!m_Entries)
            return 0;
        return m_Entries.Count();
    }

    // Position of steamId in the sorted board (0 = first), or -1 when it has no row.
    int GetRankIndex(string steamId)
    {
        if (steamId == string.Empty)
            return -1;
        if (!m_Entries)
            return -1;
        return FindEntryIndex(steamId);
    }

    NexoDM_LeaderboardEntry GetEntry(int index)
    {
        if (!m_Entries)
            return null;
        if (index < 0 || index >= m_Entries.Count())
            return null;
        return m_Entries.Get(index);
    }

    // Read-only probe: the same JsonFileLoader.LoadFile + entries check SaveSafe already applied to
    // leaderboard.json. Performs no writes, deletes or copies.
    protected bool IsBoardFileReadable(string path, out string errorMessage)
    {
        errorMessage = "";
        NexoDM_LeaderboardFile probe = new NexoDM_LeaderboardFile();
        // R2: JsonFileLoader<T>.LoadFile(string,out T,out string) in scripts/3_game/tools/jsonfileloader.c:7.
        if (!JsonFileLoader<NexoDM_LeaderboardFile>.LoadFile(path, probe, errorMessage))
            return false;
        if (!probe || !probe.entries)
        {
            errorMessage = "sin entradas";
            return false;
        }
        return true;
    }

    bool SaveSafe()
    {
        // F7: fail closed BEFORE writing or cleaning .tmp. R2 startup may intentionally leave an
        // unreadable, unarchived leaderboard.json (no quarantine slot/copy) while a valid backup was
        // loaded into memory. Persisting now would later delete that primary, so defer: no disk writes
        // or deletes of any kind. Absent or readable primary: behavior unchanged.
        // R2: FileExist(string) in scripts/1_core/proto/ensystem.c:397.
        if (FileExist(NexoDM_Constants.LEADERBOARD_PATH))
        {
            string precheckError;
            if (!IsBoardFileReadable(NexoDM_Constants.LEADERBOARD_PATH, precheckError))
            {
                LogBoard("guardado aplazado: leaderboard.json ilegible; el ranking en memoria no se guarda; no se toca el principal, .tmp ni .bak " + precheckError);
                return false;
            }
        }

        NexoDM_LeaderboardFile document = new NexoDM_LeaderboardFile();
        int index = 0;
        for (index = 0; index < m_Entries.Count(); index = index + 1)
            document.entries.Insert(m_Entries.Get(index));

        string errorMessage;
        // R2: JsonFileLoader<T>.SaveFile(string,T,out string) in scripts/3_game/tools/jsonfileloader.c:42.
        if (!JsonFileLoader<NexoDM_LeaderboardFile>.SaveFile(NexoDM_Constants.LEADERBOARD_TMP_PATH, document, errorMessage))
        {
            LogBoard("guardado fallido: no se pudo escribir leaderboard.json.tmp " + errorMessage);
            DeleteFile(NexoDM_Constants.LEADERBOARD_TMP_PATH);
            return false;
        }

        NexoDM_LeaderboardFile reread = new NexoDM_LeaderboardFile();
        string rereadError;
        // R2: JsonFileLoader<T>.LoadFile(string,out T,out string) in scripts/3_game/tools/jsonfileloader.c:7.
        if (!JsonFileLoader<NexoDM_LeaderboardFile>.LoadFile(NexoDM_Constants.LEADERBOARD_TMP_PATH, reread, rereadError))
        {
            LogBoard("guardado fallido: leaderboard.json.tmp no se relee " + rereadError);
            DeleteFile(NexoDM_Constants.LEADERBOARD_TMP_PATH);
            return false;
        }
        if (!reread || !reread.entries)
        {
            LogBoard("guardado fallido: leaderboard.json.tmp sin entradas");
            DeleteFile(NexoDM_Constants.LEADERBOARD_TMP_PATH);
            return false;
        }

        // R2: FileExist(string) in scripts/1_core/proto/ensystem.c:397.
        if (FileExist(NexoDM_Constants.LEADERBOARD_PATH))
        {
            // F6 r2 / F7: only a readable leaderboard.json may replace the .bak or be removed. If it became
            // unreadable after the precheck, fail closed: keep the primary, keep .bak, keep the verified .tmp.
            // This narrows the window; it is not a concurrency guarantee.
            string liveError;
            if (!IsBoardFileReadable(NexoDM_Constants.LEADERBOARD_PATH, liveError))
            {
                LogBoard("guardado aplazado: leaderboard.json se volvio ilegible tras la comprobacion previa; no se borra el principal ni se toca .bak; se conserva leaderboard.json.tmp verificado " + liveError);
                return false;
            }

            if (FileExist(NexoDM_Constants.LEADERBOARD_BAK_PATH))
            {
                // R2: DeleteFile(string) in scripts/1_core/proto/ensystem.c:528.
                if (!DeleteFile(NexoDM_Constants.LEADERBOARD_BAK_PATH))
                {
                    LogBoard("guardado fallido: no se pudo renovar leaderboard.json.bak; leaderboard.json queda intacto");
                    DeleteFile(NexoDM_Constants.LEADERBOARD_TMP_PATH);
                    return false;
                }
            }

            // R2: CopyFile(string,string) in scripts/1_core/proto/ensystem.c:531.
            if (!CopyFile(NexoDM_Constants.LEADERBOARD_PATH, NexoDM_Constants.LEADERBOARD_BAK_PATH))
            {
                LogBoard("guardado fallido: no se pudo copiar leaderboard.json a leaderboard.json.bak; leaderboard.json queda intacto");
                DeleteFile(NexoDM_Constants.LEADERBOARD_TMP_PATH);
                return false;
            }

            if (!DeleteFile(NexoDM_Constants.LEADERBOARD_PATH))
            {
                LogBoard("guardado fallido: no se pudo quitar leaderboard.json; el principal queda intacto");
                DeleteFile(NexoDM_Constants.LEADERBOARD_TMP_PATH);
                return false;
            }
        }

        if (!CopyFile(NexoDM_Constants.LEADERBOARD_TMP_PATH, NexoDM_Constants.LEADERBOARD_PATH))
        {
            LogBoard("guardado fallido: no se pudo copiar leaderboard.json.tmp al principal; se borra el destino parcial");
            if (FileExist(NexoDM_Constants.LEADERBOARD_PATH))
                DeleteFile(NexoDM_Constants.LEADERBOARD_PATH);
            return false;
        }

        DeleteFile(NexoDM_Constants.LEADERBOARD_TMP_PATH);
        return true;
    }

    protected void EnsureLoaded()
    {
        if (m_Loaded)
            return;
        m_Loaded = true;
        m_Entries = new array<ref NexoDM_LeaderboardEntry>();

        if (!FileExist(NexoDM_Constants.PROFILE_DIR))
        {
            // R2: MakeDirectory(string) in scripts/1_core/proto/ensystem.c:525.
            MakeDirectory(NexoDM_Constants.PROFILE_DIR);
        }

        bool liveOk = false;
        if (FileExist(NexoDM_Constants.LEADERBOARD_PATH))
            liveOk = TryTakeFile(NexoDM_Constants.LEADERBOARD_PATH, true);

        if (liveOk)
            return;

        bool liveMissing = true;
        if (FileExist(NexoDM_Constants.LEADERBOARD_PATH))
            liveMissing = false;

        if (!liveMissing)
            QuarantineBroken("leaderboard.json ilegible");

        if (FileExist(NexoDM_Constants.LEADERBOARD_TMP_PATH))
        {
            if (TryTakeFile(NexoDM_Constants.LEADERBOARD_TMP_PATH, true))
            {
                LogBoard("leaderboard recuperado desde leaderboard.json.tmp");
                InstallRecovered(NexoDM_Constants.LEADERBOARD_TMP_PATH);
                return;
            }
        }

        if (FileExist(NexoDM_Constants.LEADERBOARD_BAK_PATH))
        {
            if (TryTakeFile(NexoDM_Constants.LEADERBOARD_BAK_PATH, true))
            {
                LogBoard("leaderboard recuperado desde leaderboard.json.bak");
                InstallRecovered(NexoDM_Constants.LEADERBOARD_BAK_PATH);
                return;
            }
        }

        LogBoard("leaderboard vacio: ni principal ni .tmp ni .bak legibles");
    }

    protected bool TryTakeFile(string path, bool logRejects)
    {
        NexoDM_LeaderboardFile document = new NexoDM_LeaderboardFile();
        string errorMessage;
        if (!JsonFileLoader<NexoDM_LeaderboardFile>.LoadFile(path, document, errorMessage))
            return false;
        if (!document || !document.entries)
            return false;
        AcceptEntries(document, logRejects);
        return true;
    }

    protected void AcceptEntries(NexoDM_LeaderboardFile document, bool logRejects)
    {
        m_Entries = new array<ref NexoDM_LeaderboardEntry>();
        int index = 0;
        for (index = 0; index < document.entries.Count(); index = index + 1)
        {
            NexoDM_LeaderboardEntry row = document.entries.Get(index);
            if (!row)
                continue;
            if (row.steamId == string.Empty)
            {
                if (logRejects)
                    LogBoard("entrada descartada: steamId vacio");
                continue;
            }
            if (row.points < 0 || row.kills < 0 || row.rounds < 0)
            {
                if (logRejects)
                    LogBoard("entrada descartada: numeros negativos " + row.steamId);
                continue;
            }
            // Deaths are display only: a bad value is cleared instead of dropping the row.
            if (row.deaths < 0)
                row.deaths = 0;
            if (FindEntry(row.steamId))
            {
                if (logRejects)
                    LogBoard("entrada descartada: steamId duplicado " + row.steamId);
                continue;
            }
            m_Entries.Insert(row);
        }
        SortEntries();
    }

    // Copies a recovered file onto the live path. Never deletes or overwrites .bak.
    protected void InstallRecovered(string sourcePath)
    {
        if (sourcePath == NexoDM_Constants.LEADERBOARD_PATH)
            return;
        if (FileExist(NexoDM_Constants.LEADERBOARD_PATH))
            return;
        if (!CopyFile(sourcePath, NexoDM_Constants.LEADERBOARD_PATH))
        {
            // F6 r2: keep the source (it is the only good copy) and drop any partial destination.
            LogBoard("recuperado en memoria, no se pudo copiar al principal; se conserva el origen");
            if (FileExist(NexoDM_Constants.LEADERBOARD_PATH))
                DeleteFile(NexoDM_Constants.LEADERBOARD_PATH);
            return;
        }
        if (sourcePath == NexoDM_Constants.LEADERBOARD_TMP_PATH)
            DeleteFile(NexoDM_Constants.LEADERBOARD_TMP_PATH);
    }

    protected void QuarantineBroken(string errorMessage)
    {
        bool copied = false;
        bool removed = false;
        if (FileExist(NexoDM_Constants.LEADERBOARD_PATH))
        {
            if (FileExist(NexoDM_Constants.LEADERBOARD_BROKEN_PATH))
                DeleteFile(NexoDM_Constants.LEADERBOARD_BROKEN_PATH);

            copied = CopyFile(NexoDM_Constants.LEADERBOARD_PATH, NexoDM_Constants.LEADERBOARD_BROKEN_PATH);
            removed = DeleteFile(NexoDM_Constants.LEADERBOARD_PATH);
        }

        string detail = "leaderboard.json ilegible, apartado sin tocar leaderboard.json.bak";
        if (!copied)
            detail = "leaderboard.json ilegible, no se pudo copiar a .broken; .bak intacto";
        if (!removed)
            detail = detail + "; no se pudo retirar el principal (SaveSafe no lo copiará a .bak)";
        if (errorMessage != string.Empty)
            detail = detail + " " + errorMessage;
        LogBoard(detail);
        m_Entries = new array<ref NexoDM_LeaderboardEntry>();
    }

    protected int FindEntryIndex(string steamId)
    {
        int index = 0;
        for (index = 0; index < m_Entries.Count(); index = index + 1)
        {
            NexoDM_LeaderboardEntry row = m_Entries.Get(index);
            if (row && row.steamId == steamId)
                return index;
        }
        return -1;
    }

    protected NexoDM_LeaderboardEntry FindEntry(string steamId)
    {
        int index = FindEntryIndex(steamId);
        if (index < 0)
            return null;
        return m_Entries.Get(index);
    }

    // The original slot stays fixed: each strict win swaps the displaced row back into it.
    // This reproduces selection sort's tie order, unlike moving the changed row by insertion.
    protected void RestoreRankAfterIncrease(int index)
    {
        int i = 0;
        for (i = 0; i < index; i = i + 1)
        {
            if (IsBetterGlobal(m_Entries.Get(index), m_Entries.Get(i)))
            {
                NexoDM_LeaderboardEntry swap = m_Entries.Get(i);
                m_Entries.Set(i, m_Entries.Get(index));
                m_Entries.Set(index, swap);
            }
        }
    }

    protected void SortEntries()
    {
        int a = 0;
        for (a = 0; a < m_Entries.Count(); a = a + 1)
        {
            int best = a;
            int b = a + 1;
            for (b = a + 1; b < m_Entries.Count(); b = b + 1)
            {
                if (IsBetterGlobal(m_Entries.Get(b), m_Entries.Get(best)))
                    best = b;
            }
            if (best != a)
            {
                NexoDM_LeaderboardEntry swap = m_Entries.Get(a);
                m_Entries.Set(a, m_Entries.Get(best));
                m_Entries.Set(best, swap);
            }
        }
    }

    protected bool IsBetterGlobal(NexoDM_LeaderboardEntry candidate, NexoDM_LeaderboardEntry current)
    {
        if (!candidate)
            return false;
        if (!current)
            return true;
        if (candidate.points != current.points)
            return candidate.points > current.points;
        if (candidate.kills != current.kills)
            return candidate.kills > current.kills;
        return false;
    }

    protected void LogBoard(string detail)
    {
        string message = "[NexoDM] ";
        message = message + detail;
        // R2: Print(void) in scripts/1_core/proto/endebug.c:96.
        Print(message);
    }
}

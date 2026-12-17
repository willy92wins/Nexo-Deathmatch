// Scoreboard (G3-G5): toggled with the UANexoDMScoreboard input (default L, rebindable).
// Participants only. Data is server-authoritative: the menu asks via SCOREBOARD_REQ and the
// server answers with SCOREBOARD_DATA (parsed in NexoDM_PlayerBase.OnRPC, which calls
// SetData), refreshed every 1.5s while the board is open.

class NexoDM_ScoreRow : Managed
{
    string name;
    int kills;
    int assists;
    int deaths;
    int points;
    bool isMe;
}

class NexoDM_Scoreboard extends UIScriptedMenu
{
    protected static ref NexoDM_Scoreboard s_Instance;

    protected Widget m_RowsContainer;
    // nexodm_scoreboard_row.layout: Row is 0.05326 of RowsContainer (34 of its 638 units). The
    // WrapSpacer adds ROW_GAP (2 units) before the first row and after each one (measured in
    // game: row pitch 35.98 units), so 17 rows fit: 2 + 17 * 35.98 = 613.7 of 638.
    protected const float ROW_H = 0.05326;
    protected const int ROW_FIT = 17;
    protected const float ROW_GAP = 0.003135;
    protected const float ROW_MIN_H = 0.0314;
    protected ref array<Widget> m_Rows;
    protected ref Timer m_RefreshTimer;
    protected ref array<ref NexoDM_ScoreRow> m_LastSnapshot;

    void NexoDM_Scoreboard()
    {
        m_Rows = new array<Widget>;
        m_RefreshTimer = new Timer();
    }

    void ~NexoDM_Scoreboard()
    {
        StopRefresh();
        if (s_Instance == this)
            s_Instance = null;
    }

    static NexoDM_Scoreboard GetInstance()
    {
        return s_Instance;
    }

    // External close (scoreboard toggle key) — wraps the inherited UIScriptedMenu.Close().
    void CloseBoard()
    {
        Close();
    }

    // Passive overlay [verify in-game]: don't capture mouse/keyboard so the player keeps moving and
    // the rebindable toggle key (handled in MissionGameplay) closes it. A captured menu would freeze
    // the player while the board is up and eat the toggle key. R2: UIScriptedMenu.UseMouse/UseKeyboard
    // in scripts/3_game/tools/uiscriptedmenu.c:33/41 (overridden in vanilla sceneeditormenu.c:345/353).
    override bool UseMouse()
    {
        return false;
    }

    override bool UseKeyboard()
    {
        return false;
    }

    override Widget Init()
    {
        InvalidateCache();
        DayZGame game = GetGame();
        if (!game)
            return null;

        // R2: DayZGame.GetWorkspace() in scripts/3_game/global/game.c:84.
        WorkspaceWidget workspace = game.GetWorkspace();
        if (!workspace)
            return null;

        string layoutPath = "NexoDM/gui/layouts/nexodm_scoreboard.layout";
        // R2: WorkspaceWidget.CreateWidgets(string,Widget,bool) in scripts/1_core/proto/enwidgets.c:181.
        layoutRoot = workspace.CreateWidgets(layoutPath);
        if (!layoutRoot)
            return null;

        s_Instance = this;

        string rowsContainerName = "RowsContainer";
        // R2: Widget.FindAnyWidget(string) in scripts/1_core/proto/enwidgets.c:169.
        m_RowsContainer = layoutRoot.FindAnyWidget(rowsContainerName);

        RequestData();
        StartRefresh();
        return layoutRoot;
    }

    override void OnHide()
    {
        StopRefresh();
        if (s_Instance == this)
            s_Instance = null;

        super.OnHide();
    }

    override bool OnKeyDown(Widget w, int x, int y, int key)
    {
        if (key == KeyCode.KC_ESCAPE)
        {
            Close();
            return true;
        }

        return super.OnKeyDown(w, x, y, key);
    }

    // Called from NexoDM_PlayerBase.OnRPC on the client when SCOREBOARD_DATA arrives.
    void SetData(array<ref NexoDM_ScoreRow> rows)
    {
        if (!m_RowsContainer)
        {
            InvalidateCache();
            return;
        }

        if (SnapshotEquals(rows))
            return;
        if (TryRefreshRows(rows))
        {
            CommitSnapshot(rows);
            return;
        }

        ClearRows();

        if (!rows)
            return;

        string rowLayout = "NexoDM/gui/layouts/nexodm_scoreboard_row.layout";
        string rowBgName = "RowBg";
        string rankName = "RankText";
        string nameName = "NameText";
        string kName = "KText";
        string aName = "AText";
        string dName = "DText";
        string pName = "PText";
        int ownBgColor = ARGB(230, 0, 0, 0);
        int ownTextColor = ARGB(255, 255, 0, 0);

        bool bIncomplete = false;

        // The layout row is ROW_H of the container (ROW_FIT rows fit). With more players the rows
        // shrink so that the gaps and the rows fill it exactly, down to ROW_MIN_H (28 rows: 20
        // units for the 17-unit text); beyond that the container clips the tail.
        float rowH = ROW_H;
        int rowCount = rows.Count();
        if (rowCount > ROW_FIT)
        {
            float rowCountF = rowCount;
            rowH = (1.0 - ROW_GAP) / rowCountF - ROW_GAP;
            if (rowH < ROW_MIN_H)
                rowH = ROW_MIN_H;
        }

        // Rows arrive ranked best-first (points, then fewer deaths, then earlier score).
        int index = 0;
        for (index = 0; index < rows.Count(); index = index + 1)
        {
            NexoDM_ScoreRow data = rows.Get(index);
            if (!data)
                continue;

            Widget row = GetGame().GetWorkspace().CreateWidgets(rowLayout, m_RowsContainer);
            if (!row)
            {
                bIncomplete = true;
                continue;
            }
            if (rowCount > ROW_FIT)
                row.SetSize(1, rowH);

            int rank = index + 1;
            string rankStr = rank.ToString();
            SetRowText(row, rankName, rankStr);
            SetRowText(row, nameName, data.name);

            string kStr = data.kills.ToString();
            SetRowText(row, kName, kStr);
            string aStr = data.assists.ToString();
            SetRowText(row, aName, aStr);
            string dStr = data.deaths.ToString();
            SetRowText(row, dName, dStr);
            string pStr = data.points.ToString();
            SetRowText(row, pName, pStr);

            if (data.isMe)
            {
                SetRowColor(row, rowBgName, ownBgColor);
                SetRowColor(row, rankName, ownTextColor);
                SetRowColor(row, nameName, ownTextColor);
                SetRowColor(row, kName, ownTextColor);
                SetRowColor(row, aName, ownTextColor);
                SetRowColor(row, dName, ownTextColor);
                SetRowColor(row, pName, ownTextColor);
            }

            m_Rows.Insert(row);
        }

        if (!bIncomplete)
            CommitSnapshot(rows);
    }

    // Keep geometry and highlight only when every existing row still belongs
    // to the current container and the new snapshot has the same row shape.
    protected bool TryRefreshRows(array<ref NexoDM_ScoreRow> rows)
    {
        if (!rows || !m_LastSnapshot || !m_Rows || !m_RowsContainer)
            return false;
        int count = rows.Count();
        if (m_LastSnapshot.Count() != count)
            return false;

        int rowIndex = 0;
        int index = 0;
        for (index = 0; index < count; index = index + 1)
        {
            NexoDM_ScoreRow before = m_LastSnapshot.Get(index);
            NexoDM_ScoreRow after = rows.Get(index);
            if (!before && !after)
                continue;
            if (!before || !after)
                return false;
            if (before.isMe != after.isMe || rowIndex >= m_Rows.Count())
                return false;
            Widget widget = m_Rows.Get(rowIndex);
            if (!widget || widget.GetParent() != m_RowsContainer)
                return false;
            rowIndex = rowIndex + 1;
        }
        if (rowIndex != m_Rows.Count())
            return false;

        // Validate the entire compact widget list before changing any text.
        int nextWidget = 0;
        int updateIndex = 0;
        for (updateIndex = 0; updateIndex < count; updateIndex = updateIndex + 1)
        {
            NexoDM_ScoreRow oldData = m_LastSnapshot.Get(updateIndex);
            NexoDM_ScoreRow newData = rows.Get(updateIndex);
            if (!newData)
                continue;
            Widget row = m_Rows.Get(nextWidget);
            nextWidget = nextWidget + 1;

            if (oldData.name != newData.name)
                SetRowText(row, "NameText", newData.name);
            if (oldData.kills != newData.kills)
                SetRowText(row, "KText", newData.kills.ToString());
            if (oldData.assists != newData.assists)
                SetRowText(row, "AText", newData.assists.ToString());
            if (oldData.deaths != newData.deaths)
                SetRowText(row, "DText", newData.deaths.ToString());
            if (oldData.points != newData.points)
                SetRowText(row, "PText", newData.points.ToString());
        }
        return true;
    }

    protected void ClearRows()
    {
        InvalidateCache();
        if (!m_Rows)
        {
            m_Rows = new array<Widget>;
            return;
        }

        int index = 0;
        for (index = 0; index < m_Rows.Count(); index = index + 1)
        {
            Widget old = m_Rows.Get(index);
            if (old)
            {
                // R2: Widget.Unlink() in scripts/1_core/proto/enwidgets.c:173.
                old.Unlink();
            }
        }
        m_Rows.Clear();
    }

    protected void InvalidateCache()
    {
        m_LastSnapshot = null;
    }

    // Identity by every visible field in order, holes (null rows) included as holes.
    // A null candidate never matches (a null input must always go through the clear path).
    protected bool SnapshotEquals(array<ref NexoDM_ScoreRow> rows)
    {
        if (!rows)
            return false;
        if (!m_LastSnapshot)
            return false;

        int count = rows.Count();
        if (m_LastSnapshot.Count() != count)
            return false;

        int index = 0;
        for (index = 0; index < count; index = index + 1)
        {
            NexoDM_ScoreRow a = m_LastSnapshot.Get(index);
            NexoDM_ScoreRow b = rows.Get(index);
            if (!a && !b)
                continue;
            if (!a || !b)
                return false;
            if (a.name != b.name) return false;
            if (a.kills != b.kills) return false;
            if (a.assists != b.assists) return false;
            if (a.deaths != b.deaths) return false;
            if (a.points != b.points) return false;
            if (a.isMe != b.isMe) return false;
        }

        return true;
    }

    protected void CommitSnapshot(array<ref NexoDM_ScoreRow> rows)
    {
        array<ref NexoDM_ScoreRow> copy = new array<ref NexoDM_ScoreRow>;
        int index = 0;
        for (index = 0; index < rows.Count(); index = index + 1)
        {
            NexoDM_ScoreRow src = rows.Get(index);
            if (!src)
            {
                copy.Insert(null);
                continue;
            }
            NexoDM_ScoreRow dst = new NexoDM_ScoreRow();
            dst.name = src.name;
            dst.kills = src.kills;
            dst.assists = src.assists;
            dst.deaths = src.deaths;
            dst.points = src.points;
            dst.isMe = src.isMe;
            copy.Insert(dst);
        }
        m_LastSnapshot = copy;
    }


    protected void SetRowText(Widget root, string widgetName, string value)
    {
        if (!root)
            return;

        // R2: Class.Cast in scripts/1_core/proto/enscript.c:94; TextWidget.SetText in enwidgets.c:195.
        TextWidget t = TextWidget.Cast(root.FindAnyWidget(widgetName));
        if (t)
            t.SetText(value);
    }

    protected void SetRowColor(Widget root, string widgetName, int color)
    {
        if (!root)
            return;

        // R2: Widget.FindAnyWidget(string) in scripts/1_core/proto/enwidgets.c:169; Widget.SetColor(int) in enwidgets.c:144; ARGB in scripts/1_core/proto/proto.c:322.
        Widget w = root.FindAnyWidget(widgetName);
        if (w)
            w.SetColor(color);
    }

    void RequestData()
    {
        DayZGame game = GetGame();
        if (!game)
            return;

        // R2: DayZGame.IsDedicatedServer() in scripts/3_game/global/game.c:1127.
        if (game.IsDedicatedServer())
            return;

        // R2: CGame.GetPlayer() in scripts/3_game/global/game.c:1090.
        PlayerBase player = PlayerBase.Cast(game.GetPlayer());
        if (!player)
            return;

        // F-22: stop pinging once the local player is no longer a participant (round ended).
        // The server already rejects the request; this also closes the now-stale board and
        // stops the 1.5s refresh instead of spinning RPCs forever. m_GG_Role is synced from the server.
        if (player.m_GG_Role != NexoDM_Role.PARTICIPANT)
        {
            StopRefresh();
            Close();
            return;
        }

        ScriptRPC rpc = new ScriptRPC();
        // R2: ScriptRPC.Send(Object,int,bool,PlayerIdentity) in scripts/3_game/gameplay.c:117.
        rpc.Send(player, NexoDM_RPC.SCOREBOARD_REQ, true, null);
    }

    protected void StartRefresh()
    {
        if (!m_RefreshTimer)
            m_RefreshTimer = new Timer();

        StopRefresh();

        float refreshSeconds = 1.5;
        string callbackName = "RequestData";
        // R2: Timer.Run(float,Managed,string,Param,bool) in scripts/3_game/tools/tools.c:595.
        m_RefreshTimer.Run(refreshSeconds, this, callbackName, null, true);
    }

    protected void StopRefresh()
    {
        if (!m_RefreshTimer)
            return;

        // R2: TimerBase.IsRunning() in scripts/3_game/tools/tools.c:264; Timer.Stop() in scripts/3_game/tools/tools.c:617.
        if (m_RefreshTimer.IsRunning())
            m_RefreshTimer.Stop();
    }
}

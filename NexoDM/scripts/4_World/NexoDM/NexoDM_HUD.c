class NexoDM_KillAlignmentKey
{
    float RowWidth;
    float RowHeight;
    int TextWidth;
    int KillerTextWidth;
    string KillerName;
    string VictimName;
    Widget Row;
    TextWidget Killer;
    TextWidget Victim;
    Widget Preview;
    Widget Fallback;
    Widget Label;
}

class NexoDM_HUD : Managed
{
    protected static NexoDM_HUD s_Instance;
    // The player's vanilla hide key (HUD_HIDE), copied every frame by IngameHud.Update (5_Mission).
    protected static bool s_PlayerHideKey;

    protected Widget m_Root;
    protected Widget m_CountGroup;
    protected TextWidget m_CountLabel;
    protected TextWidget m_CountNumber;
    protected ImageWidget m_CountBar;
    protected TextWidget m_RoundTag;
    protected float m_TimeLeft;
    protected int m_LastShown;
    protected float m_CountTotal;
    protected float m_BarBaseW;
    protected float m_BarBaseH;
    protected bool m_CountdownActive;

    // F8b groups (all names must exist in nexodm_hud.layout).
    protected Widget m_KdaGroup;
    protected TextWidget m_KdaKills;
    protected TextWidget m_KdaDeaths;
    protected TextWidget m_KdaAssists;
    protected Widget m_ClockGroup;
    // "Server restart after this round", under the clock, while the last round before a restart runs.
    protected Widget m_RestartGroup;
    protected TextWidget m_ClockTime;
    protected TextWidget m_ClockGoal;
    protected ImageWidget m_ClockFillMe;
    protected ImageWidget m_ClockMarkLead;
    protected float m_ClockTrackW;
    protected float m_ClockTrackH;
    protected float m_ClockMarkY;
    protected Widget m_KillGroup;
    protected ref array<Widget> m_KillRows;
    protected ref array<TextWidget> m_KillKillers;
    protected ref array<ItemPreviewWidget> m_KillPreviews;
    protected ref array<ImageWidget> m_KillFallbacks;
    protected ref array<TextWidget> m_KillWeaponTexts;
    protected ref array<TextWidget> m_KillVictims;
    protected ref map<string, EntityAI> m_KillIconCache;
    protected ref array<string> m_KillIconOrder;
    protected ref array<string> m_KillIconFailed;
    protected Widget m_TopGroup;
    protected ref array<Widget> m_TopRows;
    protected ref array<ImageWidget> m_TopRowBgs;
    protected ref array<TextWidget> m_TopRanks;
    protected ref array<TextWidget> m_TopNames;
    protected ref array<TextWidget> m_TopKills;
    protected ref array<TextWidget> m_TopDeaths;
    protected ref array<TextWidget> m_TopAssists;
    protected bool m_Top5Held;
    protected Widget m_RoundGroup;
    protected TextWidget m_RoundTitle;
    protected TextWidget m_RoundSub;
    protected ref array<Widget> m_RoundRows;
    protected ref array<Widget> m_RoundRowBgs;
    protected ref array<TextWidget> m_RoundRanks;
    protected ref array<TextWidget> m_RoundNames;
    protected ref array<TextWidget> m_RoundKills;
    protected ref array<TextWidget> m_RoundDeaths;
    protected ref array<TextWidget> m_RoundAssists;
    protected int m_RoundSerialSeen;
    protected float m_RoundHideAt;
    protected Widget m_GlobalGroup;
    protected TextWidget m_GlobalEmpty;
    protected Widget m_EndTabs;
    protected Widget m_EndFrame;
    protected Widget m_EndTabRoundBg;
    protected TextWidget m_EndTabRoundText;
    protected Widget m_EndTabGlobalBg;
    protected TextWidget m_EndTabGlobalText;
    protected ref array<Widget> m_GlobalRows;
    protected ref array<Widget> m_GlobalRowBgs;
    protected ref array<TextWidget> m_GlobalRanks;
    protected ref array<TextWidget> m_GlobalNames;
    protected ref array<TextWidget> m_GlobalPoints;
    protected ref array<TextWidget> m_GlobalKills;
    protected int m_GlobalSerialSeen;
    protected float m_GlobalHideAt;
    protected bool m_GlobalPending;
    protected float m_GlobalStartAt;
    protected float m_GlobalArrivalAt;
    protected float m_HudTime;
    protected float m_RefreshAcc;
    protected int m_KillSeenCount;
    protected int m_KillFeedGenerationSeen;
    protected ref array<float> m_KillTimes;
    protected ref array<ref NexoDM_KillAlignmentKey> m_KillAlignment;
    protected bool m_HudVisible;
    // Killer camera: only the killfeed is drawn (the rest of the HUD stays hidden).
    protected bool m_SpectateFeed;
    protected TextWidget m_RespawnHint;
    protected bool m_RespawnHintShown;
    protected string m_LastHiddenReason;

    protected const int KILL_ROWS = 4;
    protected const int TOP_ROWS = 5;
    // F10: the end tables are 472 px tall like the vote list (Neon mock), so they hold 10 rows.
    protected const int ROUND_ROWS = 10;
    protected const int GLOBAL_ROWS = 10;
    protected const int KILL_ICON_CACHE_MAX = 16;
    protected const float END_PANEL_SECONDS = 10.0;
    protected const float KILL_FEED_SECONDS = 6.0;
    // EndArea is the 1184x472 exact box centred on screen (table 640 + gap 84 + vote list 460). EndFrame
    // holds the tables and the tabs and moves inside it in fractions of EndArea: centred alone
    // ((1184 - 640) / 2 / 1184), at its left edge beside the vote list. A script SetPos on an exact
    // widget takes screen pixels, not the layout's 1/1080 units, so only proportional x is set here.
    protected const float END_FRAME_X_NORMAL = 0.22973;
    protected const float END_FRAME_X_VOTE = 0;
    // Killfeed pegado al borde derecho como en el mock: víctima al final, icono y asesino a su izquierda.
    protected const float KILL_GAP_PX = 10.0;
    // KillRow height at 1080p: KillGroup is 106 units tall and a row takes 0.25 of it.
    protected const float KILL_ROW_REF_PX = 26.5;
    protected const float KILL_ICON_SLOT = 0.10;
    protected const float KILL_KILLER_W = 0.38;
    // Widest victim name, as a fraction of the row (the KillVictim box in nexodm_hud.layout). A
    // longer name is shortened with KILL_ELLIPSIS; the killer gets the room left of the icon.
    protected const float KILL_VICTIM_MAX = 0.475;
    protected const string KILL_ELLIPSIS = "...";

    void NexoDM_HUD()
    {
        m_TimeLeft = -1;
        m_LastShown = -1;
        m_CountTotal = 0;
        m_BarBaseW = 0;
        m_BarBaseH = 0;
        m_CountdownActive = false;
        m_ClockTrackW = 0;
        m_ClockTrackH = 0;
        m_ClockMarkY = 0.48;
        m_Top5Held = false;
        m_RoundSerialSeen = 0;
        m_RoundHideAt = 0;
        m_GlobalSerialSeen = 0;
        m_GlobalHideAt = 0;
        m_GlobalPending = false;
        m_GlobalStartAt = 0;
        m_GlobalArrivalAt = 0;
        m_HudTime = 0;
        m_RefreshAcc = 0;
        m_KillSeenCount = 0;
        m_KillFeedGenerationSeen = 0;
        m_HudVisible = false;
        m_SpectateFeed = false;
        m_RespawnHintShown = false;
        m_KillRows = new array<Widget>;
        m_KillKillers = new array<TextWidget>;
        m_KillPreviews = new array<ItemPreviewWidget>;
        m_KillFallbacks = new array<ImageWidget>;
        m_KillWeaponTexts = new array<TextWidget>;
        m_KillVictims = new array<TextWidget>;
        m_KillIconCache = new map<string, EntityAI>;
        m_KillIconOrder = new array<string>;
        m_KillIconFailed = new array<string>;
        m_TopRows = new array<Widget>;
        m_TopRowBgs = new array<ImageWidget>;
        m_TopRanks = new array<TextWidget>;
        m_TopNames = new array<TextWidget>;
        m_TopKills = new array<TextWidget>;
        m_TopDeaths = new array<TextWidget>;
        m_TopAssists = new array<TextWidget>;
        m_RoundRows = new array<Widget>;
        m_RoundRowBgs = new array<Widget>;
        m_RoundRanks = new array<TextWidget>;
        m_RoundNames = new array<TextWidget>;
        m_RoundKills = new array<TextWidget>;
        m_RoundDeaths = new array<TextWidget>;
        m_RoundAssists = new array<TextWidget>;
        m_GlobalRows = new array<Widget>;
        m_GlobalRowBgs = new array<Widget>;
        m_GlobalRanks = new array<TextWidget>;
        m_GlobalNames = new array<TextWidget>;
        m_GlobalPoints = new array<TextWidget>;
        m_GlobalKills = new array<TextWidget>;
        m_KillTimes = new array<float>;
        m_KillAlignment = new array<ref NexoDM_KillAlignmentKey>;
        for (int alignSlot = 0; alignSlot < KILL_ROWS; alignSlot = alignSlot + 1)
            m_KillAlignment.Insert(null);

        DayZGame game = GetGame();
        if (!game)
            return;
        WorkspaceWidget workspace = game.GetWorkspace();
        if (!workspace)
            return;
        string layoutPath = "NexoDM/gui/layouts/nexodm_hud.layout";
        m_Root = workspace.CreateWidgets(layoutPath);
        if (!m_Root)
            return;
        CacheWidgets();
        HideCountdown();
        HideHudGroups();
        s_Instance = this;
    }

    void ~NexoDM_HUD()
    {
        Destroy();
    }

    static NexoDM_HUD Get()
    {
        return s_Instance;
    }

    static void SetPlayerHideKey(bool hidden)
    {
        s_PlayerHideKey = hidden;
    }

    void Destroy()
    {
        if (s_Instance == this)
            s_Instance = null;
        if (m_CountdownActive)
        {
            m_CountdownActive = false;
            SetVanillaHudVisible(true);
        }
        ClearKillPreviews();
        ClearKillIconCache();
        if (m_Root)
            m_Root.Unlink();
        m_Root = null;
        m_CountGroup = null;
        m_CountLabel = null;
        m_CountNumber = null;
        m_CountBar = null;
        m_RoundTag = null;
        m_RespawnHint = null;
        m_RespawnHintShown = false;
        m_SpectateFeed = false;
        m_KdaGroup = null;
        m_KdaKills = null;
        m_KdaDeaths = null;
        m_KdaAssists = null;
        m_ClockGroup = null;
        m_ClockTime = null;
        m_ClockGoal = null;
        m_ClockFillMe = null;
        m_ClockMarkLead = null;
        m_KillGroup = null;
        m_TopGroup = null;
        m_RoundGroup = null;
        m_RoundTitle = null;
        m_RoundSub = null;
        m_GlobalGroup = null;
        m_GlobalEmpty = null;
        m_EndTabs = null;
        m_EndFrame = null;
        m_EndTabRoundBg = null;
        m_EndTabRoundText = null;
        m_EndTabGlobalBg = null;
        m_EndTabGlobalText = null;
        if (m_KillRows)
            m_KillRows.Clear();
        m_KillRows = null;
        if (m_KillKillers)
            m_KillKillers.Clear();
        m_KillKillers = null;
        if (m_KillPreviews)
            m_KillPreviews.Clear();
        m_KillPreviews = null;
        if (m_KillFallbacks)
            m_KillFallbacks.Clear();
        m_KillFallbacks = null;
        if (m_KillWeaponTexts)
            m_KillWeaponTexts.Clear();
        m_KillWeaponTexts = null;
        if (m_KillVictims)
            m_KillVictims.Clear();
        m_KillVictims = null;
        if (m_KillIconCache)
            m_KillIconCache.Clear();
        m_KillIconCache = null;
        if (m_KillIconOrder)
            m_KillIconOrder.Clear();
        m_KillIconOrder = null;
        if (m_KillIconFailed)
            m_KillIconFailed.Clear();
        m_KillIconFailed = null;
        if (m_TopRows)
            m_TopRows.Clear();
        m_TopRows = null;
        if (m_TopRowBgs)
            m_TopRowBgs.Clear();
        m_TopRowBgs = null;
        if (m_TopRanks)
            m_TopRanks.Clear();
        m_TopRanks = null;
        if (m_TopNames)
            m_TopNames.Clear();
        m_TopNames = null;
        if (m_TopKills)
            m_TopKills.Clear();
        m_TopKills = null;
        if (m_TopDeaths)
            m_TopDeaths.Clear();
        m_TopDeaths = null;
        if (m_TopAssists)
            m_TopAssists.Clear();
        m_TopAssists = null;
        if (m_RoundRows)
            m_RoundRows.Clear();
        m_RoundRows = null;
        if (m_RoundRowBgs)
            m_RoundRowBgs.Clear();
        m_RoundRowBgs = null;
        if (m_RoundRanks)
            m_RoundRanks.Clear();
        m_RoundRanks = null;
        if (m_RoundNames)
            m_RoundNames.Clear();
        m_RoundNames = null;
        if (m_RoundKills)
            m_RoundKills.Clear();
        m_RoundKills = null;
        if (m_RoundDeaths)
            m_RoundDeaths.Clear();
        m_RoundDeaths = null;
        if (m_RoundAssists)
            m_RoundAssists.Clear();
        m_RoundAssists = null;
        if (m_GlobalRows)
            m_GlobalRows.Clear();
        m_GlobalRows = null;
        if (m_GlobalRowBgs)
            m_GlobalRowBgs.Clear();
        m_GlobalRowBgs = null;
        if (m_GlobalRanks)
            m_GlobalRanks.Clear();
        m_GlobalRanks = null;
        if (m_GlobalNames)
            m_GlobalNames.Clear();
        m_GlobalNames = null;
        if (m_GlobalPoints)
            m_GlobalPoints.Clear();
        m_GlobalPoints = null;
        if (m_GlobalKills)
            m_GlobalKills.Clear();
        m_GlobalKills = null;
        if (m_KillTimes)
            m_KillTimes.Clear();
        m_KillTimes = null;
        m_Top5Held = false;
        m_RoundSerialSeen = 0;
        m_RoundHideAt = 0;
        m_GlobalSerialSeen = 0;
        m_GlobalHideAt = 0;
        m_GlobalPending = false;
        m_GlobalStartAt = 0;
        m_GlobalArrivalAt = 0;
        m_HudVisible = false;
        m_TimeLeft = -1;
        m_CountTotal = 0;
    }

    void Show(bool show)
    {
        if (!m_Root)
            return;
        m_Root.Show(show);
    }

    void SetTop5Visible(bool held)
    {
        m_Top5Held = held;
        if (!m_TopGroup)
            return;
        if (held && CanShowHud())
        {
            m_TopGroup.Show(true);
            UpdateTop5();
        }
        else
        {
            m_TopGroup.Show(false);
        }
    }

    bool IsCountdownActive()
    {
        return m_CountdownActive;
    }

    void StartCountdown(int seconds)
    {
        if (seconds <= 0)
        {
            HideCountdown();
            return;
        }
        m_TimeLeft = seconds;
        m_CountTotal = seconds;
        m_LastShown = -1;
        m_CountdownActive = true;
        SetVanillaHudVisible(false);
        if (m_CountGroup)
            m_CountGroup.Show(true);
        if (m_RoundTag)
            m_RoundTag.Show(true);
        if (m_CountBar)
            m_CountBar.SetSize(m_BarBaseW, m_BarBaseH);
        UpdateCountdownNumber(seconds);
    }

    void OnUpdate(float timeslice)
    {
        UpdateCountdown(timeslice);
        UpdateHud(timeslice);
        UpdateEndPanels();
        UpdateRespawnHint();
    }

    protected void UpdateCountdown(float timeslice)
    {
        if (m_TimeLeft < 0)
            return;
        m_TimeLeft = m_TimeLeft - timeslice;
        if (m_TimeLeft < 0)
            m_TimeLeft = 0;
        int secs = Math.Ceil(m_TimeLeft);
        if (secs != m_LastShown)
            UpdateCountdownNumber(secs);
        if (m_CountBar && m_CountTotal > 0)
        {
            float frac = m_TimeLeft / m_CountTotal;
            if (frac < 0)
                frac = 0;
            if (frac > 1)
                frac = 1;
            m_CountBar.SetSize(m_BarBaseW * frac, m_BarBaseH);
        }
        if (m_TimeLeft <= 0)
        {
            HideCountdown();
            m_TimeLeft = -1;
        }
    }

    protected void CacheWidgets()
    {
        if (!m_Root)
            return;
        m_CountGroup = m_Root.FindAnyWidget("CountGroup");
        m_CountNumber = TextWidget.Cast(m_Root.FindAnyWidget("CountNumber"));
        m_CountBar = ImageWidget.Cast(m_Root.FindAnyWidget("CountBar"));
        m_RoundTag = TextWidget.Cast(m_Root.FindAnyWidget("RoundTag"));
        m_CountLabel = TextWidget.Cast(m_Root.FindAnyWidget("CountLabel"));
        if (m_RoundTag)
            m_RoundTag.SetText(Widget.TranslateString("#STR_NEXODM_HUD_ROUND_TAG"));
        if (m_CountLabel)
            m_CountLabel.SetText(Widget.TranslateString("#STR_NEXODM_HUD_STARTING"));
        m_RespawnHint = TextWidget.Cast(m_Root.FindAnyWidget("RespawnHint"));
        if (m_RespawnHint)
        {
            m_RespawnHint.SetText(Widget.TranslateString("#STR_NEXODM_HUD_RESPAWN_HINT"));
            m_RespawnHint.Show(false);
        }
        if (m_CountBar)
            m_CountBar.GetSize(m_BarBaseW, m_BarBaseH);
        m_KdaGroup = m_Root.FindAnyWidget("KdaGroup");
        m_KdaKills = TextWidget.Cast(m_Root.FindAnyWidget("KdaKills"));
        m_KdaDeaths = TextWidget.Cast(m_Root.FindAnyWidget("KdaDeaths"));
        m_KdaAssists = TextWidget.Cast(m_Root.FindAnyWidget("KdaAssists"));
        TextWidget kdaKillsLabel = TextWidget.Cast(m_Root.FindAnyWidget("KdaKillsLabel"));
        if (kdaKillsLabel)
            kdaKillsLabel.SetText(Widget.TranslateString("#STR_NEXODM_HUD_KILLS"));
        TextWidget kdaDeathsLabel = TextWidget.Cast(m_Root.FindAnyWidget("KdaDeathsLabel"));
        if (kdaDeathsLabel)
            kdaDeathsLabel.SetText(Widget.TranslateString("#STR_NEXODM_HUD_DEATHS"));
        TextWidget kdaAssistsLabel = TextWidget.Cast(m_Root.FindAnyWidget("KdaAssistsLabel"));
        if (kdaAssistsLabel)
            kdaAssistsLabel.SetText(Widget.TranslateString("#STR_NEXODM_HUD_ASSISTS"));
        m_ClockGroup = m_Root.FindAnyWidget("ClockGroup");
        m_ClockTime = TextWidget.Cast(m_Root.FindAnyWidget("ClockTime"));
        m_ClockGoal = TextWidget.Cast(m_Root.FindAnyWidget("ClockGoal"));
        m_ClockFillMe = ImageWidget.Cast(m_Root.FindAnyWidget("ClockFillMe"));
        m_ClockMarkLead = ImageWidget.Cast(m_Root.FindAnyWidget("ClockMarkLead"));
        Widget clockTrack = m_Root.FindAnyWidget("ClockTrack");
        if (clockTrack)
            clockTrack.GetSize(m_ClockTrackW, m_ClockTrackH);
        if (m_ClockMarkLead)
        {
            float markX = 0;
            float markY = 0;
            m_ClockMarkLead.GetPos(markX, markY);
            m_ClockMarkY = markY;
        }
        m_RestartGroup = m_Root.FindAnyWidget("RestartGroup");
        TextWidget restartNotice = TextWidget.Cast(m_Root.FindAnyWidget("RestartNotice"));
        if (restartNotice)
            restartNotice.SetText(Widget.TranslateString("#STR_NEXODM_HUD_RESTART_NOTICE"));
        if (m_RestartGroup)
            m_RestartGroup.Show(false);
        m_KillGroup = m_Root.FindAnyWidget("KillGroup");
        int killIndex = 0;
        for (killIndex = 0; killIndex < KILL_ROWS; killIndex = killIndex + 1)
        {
            string killSuffix = killIndex.ToString();
            m_KillRows.Insert(m_Root.FindAnyWidget("KillRow" + killSuffix));
            m_KillKillers.Insert(TextWidget.Cast(m_Root.FindAnyWidget("KillKiller" + killSuffix)));
            m_KillPreviews.Insert(ItemPreviewWidget.Cast(m_Root.FindAnyWidget("KillPreview" + killSuffix)));
            m_KillFallbacks.Insert(ImageWidget.Cast(m_Root.FindAnyWidget("KillFallback" + killSuffix)));
            m_KillWeaponTexts.Insert(TextWidget.Cast(m_Root.FindAnyWidget("KillWeaponText" + killSuffix)));
            m_KillVictims.Insert(TextWidget.Cast(m_Root.FindAnyWidget("KillVictim" + killSuffix)));
        }
        m_TopGroup = m_Root.FindAnyWidget("TopGroup");
        TextWidget topTitle = TextWidget.Cast(m_Root.FindAnyWidget("TopTitle"));
        if (topTitle)
            topTitle.SetText(Widget.TranslateString("#STR_NEXODM_HUD_TOP5"));
        TextWidget topKillsHead = TextWidget.Cast(m_Root.FindAnyWidget("TopKillsHead"));
        if (topKillsHead)
            topKillsHead.SetText(Widget.TranslateString("#STR_NEXODM_HUD_KILLS"));
        TextWidget topDeathsHead = TextWidget.Cast(m_Root.FindAnyWidget("TopDeathsHead"));
        if (topDeathsHead)
            topDeathsHead.SetText(Widget.TranslateString("#STR_NEXODM_HUD_DEATHS"));
        TextWidget topAssistsHead = TextWidget.Cast(m_Root.FindAnyWidget("TopAssistsHead"));
        if (topAssistsHead)
            topAssistsHead.SetText(Widget.TranslateString("#STR_NEXODM_HUD_ASSISTS"));
        int rowIndex = 0;
        for (rowIndex = 0; rowIndex < TOP_ROWS; rowIndex = rowIndex + 1)
        {
            string suffix = rowIndex.ToString();
            m_TopRows.Insert(m_Root.FindAnyWidget("TopRow" + suffix));
            m_TopRowBgs.Insert(ImageWidget.Cast(m_Root.FindAnyWidget("TopRowBg" + suffix)));
            m_TopRanks.Insert(TextWidget.Cast(m_Root.FindAnyWidget("TopRank" + suffix)));
            m_TopNames.Insert(TextWidget.Cast(m_Root.FindAnyWidget("TopName" + suffix)));
            m_TopKills.Insert(TextWidget.Cast(m_Root.FindAnyWidget("TopKills" + suffix)));
            m_TopDeaths.Insert(TextWidget.Cast(m_Root.FindAnyWidget("TopDeaths" + suffix)));
            m_TopAssists.Insert(TextWidget.Cast(m_Root.FindAnyWidget("TopAssists" + suffix)));
        }
        m_RoundGroup = m_Root.FindAnyWidget("RoundGroup");
        m_RoundTitle = TextWidget.Cast(m_Root.FindAnyWidget("RoundTitle"));
        m_RoundSub = TextWidget.Cast(m_Root.FindAnyWidget("RoundSub"));
        TextWidget roundHeadTitle = TextWidget.Cast(m_Root.FindAnyWidget("RoundHeadTitle"));
        if (roundHeadTitle)
            roundHeadTitle.SetText(Widget.TranslateString("#STR_NEXODM_SCOREBOARD_TITLE"));
        TextWidget roundKillsHead = TextWidget.Cast(m_Root.FindAnyWidget("RoundKillsHead"));
        if (roundKillsHead)
            roundKillsHead.SetText(Widget.TranslateString("#STR_NEXODM_HUD_KILLS"));
        TextWidget roundDeathsHead = TextWidget.Cast(m_Root.FindAnyWidget("RoundDeathsHead"));
        if (roundDeathsHead)
            roundDeathsHead.SetText(Widget.TranslateString("#STR_NEXODM_HUD_DEATHS"));
        TextWidget roundAssistsHead = TextWidget.Cast(m_Root.FindAnyWidget("RoundAssistsHead"));
        if (roundAssistsHead)
            roundAssistsHead.SetText(Widget.TranslateString("#STR_NEXODM_HUD_ASSISTS"));
        int roundIndex = 0;
        for (roundIndex = 0; roundIndex < ROUND_ROWS; roundIndex = roundIndex + 1)
        {
            string roundSuffix = roundIndex.ToString();
            m_RoundRows.Insert(m_Root.FindAnyWidget("RoundRow" + roundSuffix));
            m_RoundRowBgs.Insert(m_Root.FindAnyWidget("RoundRowBg" + roundSuffix));
            m_RoundRanks.Insert(TextWidget.Cast(m_Root.FindAnyWidget("RoundRank" + roundSuffix)));
            m_RoundNames.Insert(TextWidget.Cast(m_Root.FindAnyWidget("RoundName" + roundSuffix)));
            m_RoundKills.Insert(TextWidget.Cast(m_Root.FindAnyWidget("RoundKills" + roundSuffix)));
            m_RoundDeaths.Insert(TextWidget.Cast(m_Root.FindAnyWidget("RoundDeaths" + roundSuffix)));
            m_RoundAssists.Insert(TextWidget.Cast(m_Root.FindAnyWidget("RoundAssists" + roundSuffix)));
        }
        if (m_RoundGroup)
            m_RoundGroup.Show(false);
        m_GlobalGroup = m_Root.FindAnyWidget("GlobalTopGroup");
        m_GlobalEmpty = TextWidget.Cast(m_Root.FindAnyWidget("GlobalEmpty"));
        if (m_GlobalEmpty)
        {
            m_GlobalEmpty.SetText(Widget.TranslateString("#STR_NEXODM_HUD_GLOBAL_EMPTY"));
            m_GlobalEmpty.Show(false);
        }
        TextWidget globalTitle = TextWidget.Cast(m_Root.FindAnyWidget("GlobalTitle"));
        if (globalTitle)
            globalTitle.SetText(Widget.TranslateString("#STR_NEXODM_HUD_GLOBAL_TOP"));
        TextWidget globalPointsHead = TextWidget.Cast(m_Root.FindAnyWidget("GlobalPointsHead"));
        if (globalPointsHead)
            globalPointsHead.SetText(Widget.TranslateString("#STR_NEXODM_HUD_POINTS"));
        TextWidget globalKillsHead = TextWidget.Cast(m_Root.FindAnyWidget("GlobalKillsHead"));
        if (globalKillsHead)
            globalKillsHead.SetText(Widget.TranslateString("#STR_NEXODM_HUD_KILLS"));
        int globalIndex = 0;
        for (globalIndex = 0; globalIndex < GLOBAL_ROWS; globalIndex = globalIndex + 1)
        {
            string globalSuffix = globalIndex.ToString();
            m_GlobalRows.Insert(m_Root.FindAnyWidget("GlobalRow" + globalSuffix));
            m_GlobalRowBgs.Insert(m_Root.FindAnyWidget("GlobalRowBg" + globalSuffix));
            m_GlobalRanks.Insert(TextWidget.Cast(m_Root.FindAnyWidget("GlobalRank" + globalSuffix)));
            m_GlobalNames.Insert(TextWidget.Cast(m_Root.FindAnyWidget("GlobalName" + globalSuffix)));
            m_GlobalPoints.Insert(TextWidget.Cast(m_Root.FindAnyWidget("GlobalPoints" + globalSuffix)));
            m_GlobalKills.Insert(TextWidget.Cast(m_Root.FindAnyWidget("GlobalKills" + globalSuffix)));
        }
        if (m_GlobalGroup)
            m_GlobalGroup.Show(false);
        m_EndTabs = m_Root.FindAnyWidget("EndTabs");
        m_EndFrame = m_Root.FindAnyWidget("EndFrame");
        m_EndTabRoundBg = m_Root.FindAnyWidget("EndTabRoundBg");
        m_EndTabRoundText = TextWidget.Cast(m_Root.FindAnyWidget("EndTabRoundText"));
        m_EndTabGlobalBg = m_Root.FindAnyWidget("EndTabGlobalBg");
        m_EndTabGlobalText = TextWidget.Cast(m_Root.FindAnyWidget("EndTabGlobalText"));
        // HUD widgets come from workspace.CreateWidgets, where baked #STR_ keys do not resolve.
        if (m_EndTabRoundText)
            m_EndTabRoundText.SetText(Widget.TranslateString("#STR_NEXODM_END_TAB_ROUND"));
        if (m_EndTabGlobalText)
            m_EndTabGlobalText.SetText(Widget.TranslateString("#STR_NEXODM_END_TAB_GLOBAL"));
        if (m_EndTabs)
            m_EndTabs.Show(false);
    }

    protected void HideHudGroups()
    {
        if (m_KdaGroup)
            m_KdaGroup.Show(false);
        if (m_ClockGroup)
            m_ClockGroup.Show(false);
        if (m_RestartGroup)
            m_RestartGroup.Show(false);
        if (m_KillGroup)
            m_KillGroup.Show(false);
        if (m_TopGroup)
            m_TopGroup.Show(false);
        ClearKillPreviews();
        m_Top5Held = false;
        m_HudVisible = false;
        m_SpectateFeed = false;
    }

    protected bool CanShowHud()
    {
        return HiddenReason() == "";
    }

    // "" = our HUD may show; otherwise why it is hidden (logged on change
    // so an in-game test shows which rule hides it).
    protected string HiddenReason()
    {
        DayZGame game = GetGame();
        if (!game)
            return "!game";
        if (game.IsDedicatedServer())
            return "game.IsDedicatedServer()";
        NexoDM_HudData data = NexoDM_HudData.Get();
        if (!data)
            return "!data";
        if (!data.IsRoundActive())
            return "!data.IsRoundActive()";
        if (m_CountdownActive)
            return "m_CountdownActive";
        PlayerBase player = PlayerBase.Cast(game.GetPlayer());
        if (!player)
            return "!player";
        if (player.m_GG_Role != NexoDM_Role.PARTICIPANT)
            return "player.m_GG_Role != NexoDM_Role.PARTICIPANT";
        if (!player.IsAlive())
            return "!player.IsAlive()";
        if (player.IsUnconscious())
            return "player.IsUnconscious()";
        NexoDM_KillerCam cam = NexoDM_KillerCam.Get();
        if (cam && cam.IsActive())
            return "cam && cam.IsActive()";
        if (cam && cam.IsSuppressingDeathScreen())
            return "cam && cam.IsSuppressingDeathScreen()";
        Mission mission = game.GetMission();
        if (mission && mission.IsPlayerRespawning())
            return "mission && mission.IsPlayerRespawning()";
        UIManager ui = game.GetUIManager();
        if (IsVisibleMenuOpen(ui))
            return "menu " + ui.GetMenu().ClassName();
        // KDA, clock, killfeed and top 5 hide with the vanilla HUD; the countdown, the respawn
        // hint and the round results do not.
        if (s_PlayerHideKey)
            return "hide key";
        return "";
    }

    // LBmaster persistent menus (Groups map, SavePersistentState true) close
    // with UIManager.HideScriptedMenu (LBmaster_Core LBMenuBase.c CloseMe), so
    // GetMenu() can still return the hidden menu and our HUD never came back.
    // R2: UIManager.GetMenu() scripts/3_game/tools/uimanager.c:59;
    // UIMenuPanel.IsVisible() scripts/3_game/tools/uiscriptedmenu.c:16.
    protected bool IsVisibleMenuOpen(UIManager ui)
    {
        if (!ui)
            return false;
        UIScriptedMenu menu = ui.GetMenu();
        if (!menu)
            return false;
        return menu.IsVisible();
    }

    protected void UpdateHud(float timeslice)
    {
        m_HudTime = m_HudTime + timeslice;
        string hiddenReason = HiddenReason();
        if (hiddenReason != m_LastHiddenReason)
        {
            NexoDM_Debug.Log("HUD hidden reason: '" + m_LastHiddenReason + "' -> '" + hiddenReason + "'");
            m_LastHiddenReason = hiddenReason;
        }
        if (hiddenReason != "")
        {
            // Killer camera: the killfeed keeps running, everything else stays hidden.
            bool spectateFeed = CanShowSpectateFeed();
            if (m_HudVisible)
                HideHudGroups();
            if (m_SpectateFeed && !spectateFeed)
                HideHudGroups();
            if (!spectateFeed)
                return;
            m_RefreshAcc = m_RefreshAcc + timeslice;
            if (m_RefreshAcc < 0.25)
                return;
            m_RefreshAcc = 0;
            m_SpectateFeed = true;
            if (m_Root && !m_Root.IsVisible())
            {
                InvalidateKillAlignment();
                m_Root.Show(true);
            }
            // UpdateKillfeed shows KillGroup and refills the rows HideHudGroups cleared.
            UpdateKillfeed();
            return;
        }
        m_SpectateFeed = false;
        m_RefreshAcc = m_RefreshAcc + timeslice;
        if (m_RefreshAcc < 0.25)
            return;
        m_RefreshAcc = 0;
        m_HudVisible = true;
        // Self-heal: if anything outside this class hid our root (only
        // MissionGameplay.OnInit shows it), bring it back.
        if (m_Root && !m_Root.IsVisible())
        {
            NexoDM_Debug.Log("HUD root was hidden externally; showing it again");
            InvalidateKillAlignment();
            m_Root.Show(true);
        }
        if (m_KdaGroup)
            m_KdaGroup.Show(true);
        if (m_ClockGroup)
            m_ClockGroup.Show(true);
        UpdateRestartNotice();
        UpdateKdaAndClock();
        UpdateKillfeed();
        UpdateTop5();
    }

    // The server marks the last round before a scheduled restart in HUD_ROUND; the notice stays
    // under the clock for the whole round.
    protected void UpdateRestartNotice()
    {
        if (!m_RestartGroup)
            return;
        bool showNotice = false;
        NexoDM_HudData noticeData = NexoDM_HudData.Get();
        if (noticeData)
            showNotice = noticeData.IsRestartAfterRound();
        if (m_RestartGroup.IsVisible() != showNotice)
            m_RestartGroup.Show(showNotice);
    }

    // Killfeed-only mode: round running and the killer camera filming. Not during the
    // plain respawn wait (EnableDeathcam 0: the death screen covers it), a menu or the countdown.
    protected bool CanShowSpectateFeed()
    {
        DayZGame feedGame = GetGame();
        if (!feedGame)
            return false;
        if (feedGame.IsDedicatedServer())
            return false;
        NexoDM_HudData feedData = NexoDM_HudData.Get();
        if (!feedData)
            return false;
        if (!feedData.IsRoundActive())
            return false;
        if (m_CountdownActive)
            return false;
        NexoDM_KillerCam feedCam = NexoDM_KillerCam.Get();
        if (!feedCam)
            return false;
        if (!feedCam.IsActive())
            return false;
        if (IsVisibleMenuOpen(feedGame.GetUIManager()))
            return false;
        if (s_PlayerHideKey)
            return false;
        return true;
    }

    // "Space: respawn now" while NexoDM_KillerCam accepts the skip (camera or plain wait).
    protected void UpdateRespawnHint()
    {
        if (!m_RespawnHint)
            return;
        bool showHint = false;
        NexoDM_KillerCam hintCam = NexoDM_KillerCam.Get();
        if (hintCam && hintCam.CanSkip())
        {
            showHint = true;
            DayZGame hintGame = GetGame();
            if (hintGame && IsVisibleMenuOpen(hintGame.GetUIManager()))
                showHint = false;
        }
        if (showHint == m_RespawnHintShown)
            return;
        m_RespawnHintShown = showHint;
        m_RespawnHint.Show(showHint);
        if (showHint && m_Root && !m_Root.IsVisible())
            m_Root.Show(true);
    }

    protected void UpdateKdaAndClock()
    {
        NexoDM_HudData data = NexoDM_HudData.Get();
        if (!data)
            return;
        if (data.HasSelf())
        {
            if (m_KdaKills)
                m_KdaKills.SetText(data.GetKills().ToString());
            if (m_KdaDeaths)
                m_KdaDeaths.SetText(data.GetDeaths().ToString());
            if (m_KdaAssists)
                m_KdaAssists.SetText(data.GetAssists().ToString());
        }
        int secondsLeft = data.GetRoundSecondsLeft();
        int minutes = secondsLeft / 60;
        int seconds = secondsLeft - (minutes * 60);
        string secText = seconds.ToString();
        if (seconds < 10)
            secText = "0" + secText;
        string minText = minutes.ToString();
        if (minutes < 10)
            minText = "0" + minText;
        if (m_ClockTime)
            m_ClockTime.SetText(minText + ":" + secText);
        int killsToWin = data.GetKillsToWin();
        if (m_ClockGoal)
        {
            string goalText = "";
            if (killsToWin > 0)
            {
                string localizedTemplate = Widget.TranslateString("#STR_NEXODM_HUD_KILLS_VALUE");
                string value = data.GetKills().ToString() + " / " + killsToWin.ToString();
                goalText = string.Format(localizedTemplate, value);
            }
            m_ClockGoal.SetText(goalText);
        }
        if (m_ClockFillMe)
        {
            if (killsToWin > 0 && m_ClockTrackW > 0)
            {
                float fracMe = 0;
                if (data.HasSelf())
                    fracMe = (data.GetKills() * 1.0) / killsToWin;
                if (fracMe < 0)
                    fracMe = 0;
                if (fracMe > 1)
                    fracMe = 1;
                m_ClockFillMe.SetSize(m_ClockTrackW * fracMe, m_ClockTrackH);
                m_ClockFillMe.Show(true);
            }
            else
            {
                m_ClockFillMe.Show(false);
            }
        }
        if (m_ClockMarkLead)
        {
            if (killsToWin > 0 && m_ClockTrackW > 0)
            {
                int leadKills = 0;
                if (data.GetTopCount() > 0)
                    leadKills = data.GetTopKills(0);
                float fracLead = (leadKills * 1.0) / killsToWin;
                if (fracLead < 0)
                    fracLead = 0;
                if (fracLead > 1)
                    fracLead = 1;
                m_ClockMarkLead.SetPos(m_ClockTrackW * fracLead, m_ClockMarkY, true);
                m_ClockMarkLead.Show(true);
            }
            else
            {
                m_ClockMarkLead.Show(false);
            }
        }
    }

    protected void InvalidateKillAlignment()
    {
        if (!m_KillAlignment)
            return;
        for (int alignSlot = 0; alignSlot < m_KillAlignment.Count(); alignSlot = alignSlot + 1)
            m_KillAlignment.Set(alignSlot, null);
    }

    protected void ClearKillPreviews()
    {
        InvalidateKillAlignment();
        if (!m_KillPreviews)
            return;
        int index = 0;
        for (index = 0; index < m_KillPreviews.Count(); index = index + 1)
        {
            ItemPreviewWidget preview = m_KillPreviews.Get(index);
            if (preview)
                preview.SetItem(null);
        }
    }

    protected void ClearKillIconCache()
    {
        DayZGame game = GetGame();
        if (m_KillIconOrder && m_KillIconCache)
        {
            int index = 0;
            for (index = 0; index < m_KillIconOrder.Count(); index = index + 1)
            {
                string className = m_KillIconOrder.Get(index);
                EntityAI entity = null;
                if (m_KillIconCache.Contains(className))
                    entity = m_KillIconCache.Get(className);
                if (entity && game)
                    game.ObjectDelete(entity);
            }
        }
        if (m_KillIconCache)
            m_KillIconCache.Clear();
        if (m_KillIconOrder)
            m_KillIconOrder.Clear();
        if (m_KillIconFailed)
            m_KillIconFailed.Clear();
    }

    protected void EvictKillIcons()
    {
        DayZGame game = GetGame();
        while (m_KillIconOrder && m_KillIconOrder.Count() > KILL_ICON_CACHE_MAX)
        {
            string oldest = m_KillIconOrder.Get(0);
            m_KillIconOrder.Remove(0);
            EntityAI entity = null;
            if (m_KillIconCache && m_KillIconCache.Contains(oldest))
                entity = m_KillIconCache.Get(oldest);
            if (m_KillIconCache)
                m_KillIconCache.Remove(oldest);
            if (!entity)
                continue;
            if (m_KillPreviews)
            {
                int index = 0;
                for (index = 0; index < m_KillPreviews.Count(); index = index + 1)
                {
                    ItemPreviewWidget preview = m_KillPreviews.Get(index);
                    if (preview && preview.GetItem() == entity)
                        preview.SetItem(null);
                }
            }
            if (game)
                game.ObjectDelete(entity);
        }
    }

    // Local preview entity per weapon classname (F8-weapon-icon.md). Firearms and hand items
    // (knife, grenade: any Inventory_Base) spawn; anything else returns null and the caller
    // uses the fallback, so a vehicle or an infected named as the killer is never created here.
    protected EntityAI GetKillIcon(string weaponClass)
    {
        if (weaponClass == string.Empty)
            return null;
        if (!m_KillIconCache || !m_KillIconOrder || !m_KillIconFailed)
            return null;
        if (m_KillIconFailed.Find(weaponClass) >= 0)
            return null;
        if (m_KillIconCache.Contains(weaponClass))
        {
            EntityAI cached = m_KillIconCache.Get(weaponClass);
            if (cached)
            {
                int orderIndex = m_KillIconOrder.Find(weaponClass);
                if (orderIndex >= 0)
                    m_KillIconOrder.Remove(orderIndex);
                m_KillIconOrder.Insert(weaponClass);
                return cached;
            }
            // R1 #7: cached entity became null externally. Remove the key
            // from BOTH structures, otherwise the Insert below duplicates
            // it in m_KillIconOrder and EvictKillIcons later deletes the
            // freshly created (live) entity when it pops the stale copy.
            m_KillIconCache.Remove(weaponClass);
            int staleIndex = m_KillIconOrder.Find(weaponClass);
            if (staleIndex >= 0)
                m_KillIconOrder.Remove(staleIndex);
        }
        DayZGame game = GetGame();
        if (!game)
            return null;
        // R2: CGame.IsKindOf(string,string) in scripts/3_game/global/game.c:1437 (walks CfgVehicles,
        // CfgAmmo, CfgMagazines, cfgWeapons).
        bool iconKnown = false;
        if (game.IsKindOf(weaponClass, "Weapon_Base"))
        {
            if (game.ConfigIsExisting("CfgWeapons " + weaponClass))
                iconKnown = true;
        }
        else if (game.ConfigIsExisting("CfgVehicles " + weaponClass))
        {
            if (game.IsKindOf(weaponClass, "Inventory_Base"))
                iconKnown = true;
        }
        if (!iconKnown)
        {
            m_KillIconFailed.Insert(weaponClass);
            return null;
        }
        EntityAI created = EntityAI.Cast(game.CreateObjectEx(weaponClass, "0 0 0", ECE_LOCAL | ECE_CREATEPHYSICS | ECE_TRACE));
        if (!created)
        {
            m_KillIconFailed.Insert(weaponClass);
            return null;
        }
        dBodyDestroy(created);
        created.DisableSimulation(true);
        created.SetAllowDamage(false);
        m_KillIconCache.Set(weaponClass, created);
        // R1 #7: never duplicate the key in the LRU order.
        int existingIndex = m_KillIconOrder.Find(weaponClass);
        if (existingIndex >= 0)
            m_KillIconOrder.Remove(existingIndex);
        m_KillIconOrder.Insert(weaponClass);
        EvictKillIcons();
        return created;
    }

    protected string GetKillWeaponName(string weaponClass)
    {
        DayZGame game = GetGame();
        if (!game)
            return weaponClass;
        string displayName = "";
        if (game.ConfigGetText("CfgWeapons " + weaponClass + " displayName", displayName) && displayName != string.Empty)
            return displayName;
        displayName = "";
        if (game.ConfigGetText("CfgVehicles " + weaponClass + " displayName", displayName) && displayName != string.Empty)
            return displayName;
        displayName = "";
        if (game.ConfigGetText("CfgMagazines " + weaponClass + " displayName", displayName) && displayName != string.Empty)
            return displayName;
        return weaponClass;
    }

    protected void UpdateKillfeed()
    {
        NexoDM_HudData data = NexoDM_HudData.Get();
        if (!data)
            return;
        int total = data.GetKillFeedCount();
        // Clear and refill can happen between refreshes without lowering the count.
        int generation = data.GetKillFeedGeneration();
        if (generation != m_KillFeedGenerationSeen || total < m_KillSeenCount)
        {
            m_KillFeedGenerationSeen = generation;
            m_KillSeenCount = 0;
            m_KillTimes.Clear();
            InvalidateKillAlignment();
        }
        int added = total - m_KillSeenCount;
        int addIndex = 0;
        for (addIndex = 0; addIndex < added; addIndex = addIndex + 1)
            m_KillTimes.Insert(m_HudTime);
        m_KillSeenCount = total;
        if (m_KillGroup)
        {
            if (total == 0)
                m_KillGroup.Show(false);
            else
                m_KillGroup.Show(true);
        }
        DayZGame game = GetGame();
        int slot = 0;
        for (slot = 0; slot < KILL_ROWS; slot = slot + 1)
        {
            Widget row = null;
            if (slot < m_KillRows.Count())
                row = m_KillRows.Get(slot);
            ItemPreviewWidget preview = null;
            if (slot < m_KillPreviews.Count())
                preview = m_KillPreviews.Get(slot);
            ImageWidget fallback = null;
            if (slot < m_KillFallbacks.Count())
                fallback = m_KillFallbacks.Get(slot);
            TextWidget weaponText = null;
            if (slot < m_KillWeaponTexts.Count())
                weaponText = m_KillWeaponTexts.Get(slot);
            int feedIndex = total - 1 - slot;
            bool showRow = true;
            if (feedIndex < 0)
                showRow = false;
            float born = 0;
            if (showRow && feedIndex < m_KillTimes.Count())
                born = m_KillTimes.Get(feedIndex);
            if (showRow && m_HudTime - born > KILL_FEED_SECONDS)
                showRow = false;
            if (!showRow)
            {
                m_KillAlignment.Set(slot, null);
                if (row)
                    row.Show(false);
                if (preview)
                    preview.SetItem(null);
                continue;
            }
            if (row)
                row.Show(true);
            string killerName = data.GetKillKiller(feedIndex);
            string victimName = data.GetKillVictim(feedIndex);
            TextWidget killerWidget = null;
            if (slot < m_KillKillers.Count())
                killerWidget = m_KillKillers.Get(slot);
            TextWidget victimWidget = null;
            if (slot < m_KillVictims.Count())
                victimWidget = m_KillVictims.Get(slot);
            // AlignKillRow also writes both names, shortened when they do not fit.
            AlignKillRow(slot, row, killerWidget, victimWidget, killerName, victimName, preview, fallback, weaponText);
            string weaponClass = data.GetKillWeapon(feedIndex);
            if (weaponClass == string.Empty)
            {
                if (preview)
                {
                    preview.SetItem(null);
                    preview.Show(false);
                }
                if (fallback)
                    fallback.Show(false);
                if (weaponText)
                    weaponText.Show(false);
                continue;
            }
            EntityAI icon = GetKillIcon(weaponClass);
            if (icon)
            {
                if (preview)
                {
                    if (preview.GetItem() != icon)
                    {
                        preview.SetItem(icon);
                        preview.SetModelOrientation("0 0 0");
                        preview.SetView(icon.GetViewIndex());
                    }
                    preview.Show(true);
                }
                if (fallback)
                    fallback.Show(false);
                if (weaponText)
                    weaponText.Show(false);
                continue;
            }
            if (preview)
            {
                preview.SetItem(null);
                preview.Show(false);
            }
            bool isWeapon = false;
            if (game && game.IsKindOf(weaponClass, "Weapon_Base"))
                isWeapon = true;
            if (isWeapon)
            {
                if (fallback)
                {
                    string category = "shoulderright";
                    if (game.IsKindOf(weaponClass, "Pistol_Base"))
                        category = "pistol";
                    fallback.LoadImageFile(0, "set:dayz_inventory image:" + category);
                    fallback.Show(true);
                }
                if (weaponText)
                    weaponText.Show(false);
            }
            else
            {
                if (fallback)
                    fallback.Show(false);
                if (weaponText)
                {
                    weaponText.SetText(GetKillWeaponName(weaponClass));
                    weaponText.Show(true);
                }
            }
        }
    }

    // One comparison per statement: chained conditions over objects did not compile or
    // evaluated wrong in DayZ (#85).
    protected bool KillAlignmentUnchanged(NexoDM_KillAlignmentKey last, float rowW, float rowH, int victimW, int killerW, string killerName, string victimName, Widget row, TextWidget killer, TextWidget victim, Widget preview, Widget fallback, Widget weaponText)
    {
        if (!last)
            return false;
        if (last.RowWidth != rowW)
            return false;
        if (last.RowHeight != rowH)
            return false;
        if (last.TextWidth != victimW)
            return false;
        if (last.KillerTextWidth != killerW)
            return false;
        if (last.KillerName != killerName)
            return false;
        if (last.VictimName != victimName)
            return false;
        if (last.Row != row)
            return false;
        if (last.Killer != killer)
            return false;
        if (last.Victim != victim)
            return false;
        if (last.Preview != preview)
            return false;
        if (last.Fallback != fallback)
            return false;
        if (last.Label != weaponText)
            return false;
        return true;
    }

    // Victim flush right, icon left of it, killer left of the icon. A long name never runs into
    // the icon: the victim is shortened to KILL_VICTIM_MAX of the row, and the killer box ends a
    // gap before the icon, shortening the killer's name when it does not fit.
    protected void AlignKillRow(int slot, Widget row, TextWidget killer, TextWidget victim, string killerName, string victimName, Widget preview, Widget fallback, Widget weaponText)
    {
        if (!row || !killer || !victim)
        {
            if (killer)
                killer.SetText(killerName);
            if (victim)
                victim.SetText(victimName);
            m_KillAlignment.Set(slot, null);
            return;
        }
        float rowW = 0;
        float rowH = 0;
        row.GetScreenSize(rowW, rowH);
        // Sin medidas (primer frame) se queda la colocación del layout.
        if (rowW <= 0 || rowH <= 0)
        {
            killer.SetText(killerName);
            victim.SetText(victimName);
            m_KillAlignment.Set(slot, null);
            return;
        }
        int victimW = 0;
        int killerTextW = 0;
        int textH = 0;
        victim.GetTextSize(victimW, textH);
        killer.GetTextSize(killerTextW, textH);

        // The widgets still hold the names as last shown, maybe shortened. Text can measure
        // differently without changing the displayed string.
        NexoDM_KillAlignmentKey last = m_KillAlignment.Get(slot);
        if (KillAlignmentUnchanged(last, rowW, rowH, victimW, killerTextW, killerName, victimName, row, killer, victim, preview, fallback, weaponText))
            return;

        killer.SetText(killerName);
        // KILL_GAP_PX is the gap at 1080p, where a row is KILL_ROW_REF_PX tall; the row scales
        // with the screen height, so the gap follows it.
        float gap = KILL_GAP_PX * rowH / KILL_ROW_REF_PX / rowW;
        float victimWf = FitKillText(victim, victimName, KILL_VICTIM_MAX * rowW);
        if (victimWf <= 0)
        {
            m_KillAlignment.Set(slot, null);
            return;
        }
        float victimX = 1 - victimWf / rowW;
        float iconX = victimX - gap - KILL_ICON_SLOT;
        victim.SetPos(victimX, 0);
        if (preview)
            preview.SetPos(iconX, 0.2);
        if (fallback)
            fallback.SetPos(iconX, 0.2);
        if (weaponText)
            weaponText.SetPos(iconX, 0);
        // The killer box is right-aligned text: it ends a gap before the icon and is at most
        // KILL_KILLER_W wide, never starting left of the row.
        float killerEnd = iconX - gap;
        if (killerEnd < 0)
            killerEnd = 0;
        float killerW = KILL_KILLER_W;
        if (killerW > killerEnd)
            killerW = killerEnd;
        float killerX = killerEnd - killerW;
        // R2: Widget.SetSize(float,float,bool) in scripts/1_core/proto/enwidgets.c:141.
        killer.SetSize(killerW, 1);
        killer.SetPos(killerX, 0);
        FitKillText(killer, killerName, killerW * rowW);

        // A replaced widget still gets positioned even when the coordinates match.
        if (!last)
        {
            last = new NexoDM_KillAlignmentKey;
            m_KillAlignment.Set(slot, last);
        }
        victim.GetTextSize(victimW, textH);
        killer.GetTextSize(killerTextW, textH);
        last.RowWidth = rowW;
        last.RowHeight = rowH;
        last.TextWidth = victimW;
        last.KillerTextWidth = killerTextW;
        last.KillerName = killerName;
        last.VictimName = victimName;
        last.Row = row;
        last.Killer = killer;
        last.Victim = victim;
        last.Preview = preview;
        last.Fallback = fallback;
        last.Label = weaponText;
    }

    // Puts text in the widget, shortened with KILL_ELLIPSIS until it is at most maxPx wide, and
    // returns the width it ends up with in pixels (0 if the engine gave no measure).
    // R2: TextWidget.GetTextSize(out int,out int) "text size in pixels" in
    // scripts/1_core/proto/enwidgets.c:210; Widget.Update() in :164, called before measuring as in
    // scripts/5_mission/gui/newui/tabberprefab/tabberui.c:126-127; string.LengthUtf8() and
    // SubstringUtf8(int,int) in scripts/1_core/proto/enstring.c:212 and :137, so a cut never
    // splits a multi-byte character of a name.
    protected float FitKillText(TextWidget widget, string text, float maxPx)
    {
        int fitW = 0;
        int fitH = 0;
        widget.SetText(text);
        widget.Update();
        widget.GetTextSize(fitW, fitH);
        float fitWf = fitW;
        if (fitWf <= maxPx)
            return fitWf;

        // Longest prefix that fits with the ellipsis after it (binary search on characters).
        int low = 0;
        int high = text.LengthUtf8() - 1;
        int best = 0;
        int mid = 0;
        string cut;
        while (low <= high)
        {
            mid = (low + high) / 2;
            cut = text.SubstringUtf8(0, mid) + KILL_ELLIPSIS;
            widget.SetText(cut);
            widget.Update();
            widget.GetTextSize(fitW, fitH);
            fitWf = fitW;
            if (fitWf <= maxPx)
            {
                best = mid;
                low = mid + 1;
            }
            else
            {
                high = mid - 1;
            }
        }
        cut = text.SubstringUtf8(0, best) + KILL_ELLIPSIS;
        widget.SetText(cut);
        widget.Update();
        widget.GetTextSize(fitW, fitH);
        fitWf = fitW;
        return fitWf;
    }

    protected void UpdateTop5()
    {
        if (m_TopGroup)
        {
            if (m_Top5Held)
                m_TopGroup.Show(true);
            else
                m_TopGroup.Show(false);
        }
        if (!m_Top5Held)
            return;
        NexoDM_HudData data = NexoDM_HudData.Get();
        if (!data)
            return;
        int rowIndex = 0;
        for (rowIndex = 0; rowIndex < TOP_ROWS; rowIndex = rowIndex + 1)
        {
            Widget row = null;
            if (rowIndex < m_TopRows.Count())
                row = m_TopRows.Get(rowIndex);
            if (rowIndex >= data.GetTopCount())
            {
                if (row)
                    row.Show(false);
                continue;
            }
            if (row)
                row.Show(true);
            string name = data.GetTopName(rowIndex);
            // R1 #3: own row only by the per-row receiver flag from
            // HUD_TOP5 (NexoDM_HudData.GetTopIsReceiver), never by name:
            // repeated names (e.g. "Survivor") highlighted foreign rows.
            bool isMe = data.GetTopIsReceiver(rowIndex);
            ImageWidget bg = null;
            if (rowIndex < m_TopRowBgs.Count())
                bg = m_TopRowBgs.Get(rowIndex);
            if (bg)
            {
                if (isMe)
                    bg.SetColor(ARGB(230, 0, 0, 0));
                else
                    bg.SetColor(ARGB(0, 0, 0, 0));
            }
            int textColor = ARGB(255, 255, 255, 255);
            int dimColor = ARGB(200, 255, 255, 255);
            if (isMe)
            {
                textColor = ARGB(255, 255, 0, 0);
                dimColor = ARGB(255, 255, 0, 0);
            }
            TextWidget rankWidget = null;
            if (rowIndex < m_TopRanks.Count())
                rankWidget = m_TopRanks.Get(rowIndex);
            if (rankWidget)
            {
                rankWidget.SetText((rowIndex + 1).ToString());
                rankWidget.SetColor(dimColor);
            }
            TextWidget nameWidget = null;
            if (rowIndex < m_TopNames.Count())
                nameWidget = m_TopNames.Get(rowIndex);
            if (nameWidget)
            {
                nameWidget.SetText(name);
                nameWidget.SetColor(textColor);
            }
            TextWidget killsWidget = null;
            if (rowIndex < m_TopKills.Count())
                killsWidget = m_TopKills.Get(rowIndex);
            if (killsWidget)
            {
                killsWidget.SetText(data.GetTopKills(rowIndex).ToString());
                killsWidget.SetColor(textColor);
            }
            TextWidget deathsWidget = null;
            if (rowIndex < m_TopDeaths.Count())
                deathsWidget = m_TopDeaths.Get(rowIndex);
            if (deathsWidget)
            {
                deathsWidget.SetText(data.GetTopDeaths(rowIndex).ToString());
                deathsWidget.SetColor(textColor);
            }
            TextWidget assistsWidget = null;
            if (rowIndex < m_TopAssists.Count())
                assistsWidget = m_TopAssists.Get(rowIndex);
            if (assistsWidget)
            {
                assistsWidget.SetText(data.GetTopAssists(rowIndex).ToString());
                assistsWidget.SetColor(textColor);
            }
        }
    }

    // End of round, in order: round classification (10 s), then global top 10 (10 s).
    // R1 #5: neither panel shows over countdown, a menu, the killer camera,
    // death or respawn. R1 #5/#11: the global window is anchored to its start
    // (end of the round classification, or its arrival if there is none), not
    // to the first unblocked frame: m_HudTime keeps advancing while blocked
    // (UpdateHud), so a pause that outlives the window expires it instead of
    // firing it late. Killer camera: NexoDM_KillerCam.IsActive /
    // IsSuppressingDeathScreen; respawn: Mission.IsPlayerRespawning in
    // P:\scripts\3_game\gameplay.c:827.
    protected void UpdateEndPanels()
    {
        if (!m_RoundGroup || !m_GlobalGroup)
            return;
        NexoDM_HudData data = NexoDM_HudData.Get();
        bool blocked = false;
        if (m_CountdownActive)
            blocked = true;
        DayZGame game = GetGame();
        if (game)
        {
            UIManager ui = game.GetUIManager();
            if (IsVisibleMenuOpen(ui) && ui.GetMenu().GetID() != NexoDM_MenuIDs.MAP_VOTE)
                blocked = true;
            NexoDM_KillerCam cam = NexoDM_KillerCam.Get();
            if (cam && cam.IsActive())
                blocked = true;
            if (cam && cam.IsSuppressingDeathScreen())
                blocked = true;
            PlayerBase endPlayer = PlayerBase.Cast(game.GetPlayer());
            // R2 #5: no local player (corpse deleted, respawn gap), dead or
            // unconscious -> never draw over death/KO screens.
            // R2: Man.IsUnconscious() in scripts/3_game/entities/man.c:63,
            // PlayerBase override scripts/4_world/entities/manbase/playerbase.c:3925.
            if (!endPlayer || !endPlayer.IsAlive() || endPlayer.IsUnconscious())
                blocked = true;
            Mission mission = game.GetMission();
            if (mission && mission.IsPlayerRespawning())
                blocked = true;
        }
        int roundSerial = 0;
        if (data)
            roundSerial = data.GetRoundResultSerial();
        if (roundSerial != m_RoundSerialSeen)
        {
            m_RoundSerialSeen = roundSerial;
            if (roundSerial > 0)
            {
                m_RoundHideAt = m_HudTime + END_PANEL_SECONDS;
                // R1 #11: global already arrived before the round result:
                // its window starts when this classification ends.
                if (m_GlobalPending)
                {
                    m_GlobalStartAt = m_RoundHideAt;
                    m_GlobalHideAt = m_GlobalStartAt + NexoDM_Constants.GLOBAL_TOP_SHOW_SEC;
                }
            }
        }
        if (data && data.IsRoundActive())
            m_RoundHideAt = m_HudTime;
        bool showRound = false;
        if (roundSerial > 0 && m_HudTime < m_RoundHideAt && !blocked)
            showRound = true;
        m_RoundGroup.Show(showRound);
        if (showRound && data)
            FillRoundPanel(data);
        int globalSerial = 0;
        if (data)
            globalSerial = data.GetGlobalSerial();
        if (globalSerial != m_GlobalSerialSeen)
        {
            m_GlobalSerialSeen = globalSerial;
            if (globalSerial > 0)
            {
                m_GlobalPending = true;
                m_GlobalHideAt = 0;
                m_GlobalStartAt = 0;
                m_GlobalArrivalAt = m_HudTime;
            }
        }
        if (data && data.IsRoundActive())
        {
            m_GlobalHideAt = 0;
            m_GlobalStartAt = 0;
            m_GlobalArrivalAt = 0;
            m_GlobalPending = false;
        }
        // Anchor the global window even while blocked or behind the round
        // panel, so it can expire on time instead of starting late.
        if (m_GlobalPending && m_GlobalHideAt <= 0)
        {
            float globalStart = m_GlobalArrivalAt;
            if (roundSerial > 0 && m_RoundHideAt > globalStart)
                globalStart = m_RoundHideAt;
            m_GlobalStartAt = globalStart;
            m_GlobalHideAt = globalStart + NexoDM_Constants.GLOBAL_TOP_SHOW_SEC;
        }
        if (m_GlobalPending && m_GlobalHideAt > 0 && m_HudTime >= m_GlobalHideAt)
        {
            m_GlobalPending = false;
            m_GlobalHideAt = 0;
            m_GlobalStartAt = 0;
            m_GlobalArrivalAt = 0;
        }
        bool showGlobal = false;
        if (m_GlobalPending && !showRound && !blocked && m_GlobalHideAt > 0 && m_HudTime >= m_GlobalStartAt && m_HudTime < m_GlobalHideAt)
            showGlobal = true;
        m_GlobalGroup.Show(showGlobal);
        if (showGlobal && data)
            FillGlobalPanel(data);
        UpdateEndTabs(showRound, showGlobal, data);
    }

    // F9: the phase tabs sit directly above the visible end table. While the map vote is open the
    // round table, the global table and the tabs shift left so table (640) + gap (84) + vote list
    // (460) are centered on the 1920 px screen; otherwise they return to their usual x.
    protected void UpdateEndTabs(bool showRound, bool showGlobal, NexoDM_HudData data)
    {
        if (!m_EndTabs || !m_RoundGroup || !m_GlobalGroup)
            return;

        // Shift only while the vote menu itself is on screen: after Esc the vote stays open server
        // side but the list is gone, so the table returns to the centre.
        bool voteOpen = false;
        if (data && data.IsMapVoteOpen())
        {
            DayZGame voteGame = GetGame();
            if (voteGame)
            {
                UIManager voteUi = voteGame.GetUIManager();
                if (IsVisibleMenuOpen(voteUi) && voteUi.GetMenu().GetID() == NexoDM_MenuIDs.MAP_VOTE)
                    voteOpen = true;
            }
        }

        float targetX = END_FRAME_X_NORMAL;
        if (voteOpen)
            targetX = END_FRAME_X_VOTE;

        if (m_EndFrame)
        {
            float posX = 0;
            float posY = 0;
            // R2: Widget.GetPos/SetPos in scripts/1_core/proto/enwidgets.c:140,152.
            m_EndFrame.GetPos(posX, posY);
            float diff = posX - targetX;
            if (diff < -0.0001 || diff > 0.0001)
                m_EndFrame.SetPos(targetX, 0);
        }

        bool showTabs = false;
        if (showRound || showGlobal)
            showTabs = true;
        m_EndTabs.Show(showTabs);
        if (!showTabs)
            return;

        ApplyEndTabState(showRound);
    }

    protected void ApplyEndTabState(bool roundPhase)
    {
        // Neon mock 0.90 active / 0.32 idle, compensated for linear blending (NexoDM_UIConst).
        int activeBg = NexoDM_UIConst.COL_END_SELECTED;
        int idleBg = NexoDM_UIConst.COL_END_TAB_IDLE;
        int activeText = NexoDM_UIConst.COL_DANGER;
        int idleText = NexoDM_UIConst.COL_MUTED;

        if (m_EndTabRoundBg)
            m_EndTabRoundBg.SetColor(idleBg);
        if (m_EndTabGlobalBg)
            m_EndTabGlobalBg.SetColor(idleBg);
        if (m_EndTabRoundText)
            m_EndTabRoundText.SetColor(idleText);
        if (m_EndTabGlobalText)
            m_EndTabGlobalText.SetColor(idleText);

        if (roundPhase)
        {
            if (m_EndTabRoundBg)
                m_EndTabRoundBg.SetColor(activeBg);
            if (m_EndTabRoundText)
                m_EndTabRoundText.SetColor(activeText);
        }
        else
        {
            if (m_EndTabGlobalBg)
                m_EndTabGlobalBg.SetColor(activeBg);
            if (m_EndTabGlobalText)
                m_EndTabGlobalText.SetColor(activeText);
        }
    }

    protected void FillRoundPanel(NexoDM_HudData data)
    {
        if (m_RoundTitle)
        {
            string winner = data.GetRoundResultWinner();
            string titleText = "";
            if (winner != string.Empty)
                titleText = Widget.TranslateString("#STR_NEXODM_HUD_END_TITLE") + " " + winner;
            else
                titleText = Widget.TranslateString("#STR_NEXODM_HUD_END_NO_WINNER");
            m_RoundTitle.SetText(titleText);
        }
        if (m_RoundSub)
        {
            string mapName = data.GetRoundResultMap();
            int killsToWin = data.GetRoundResultKillsToWin();
            string subText = mapName;
            if (killsToWin > 0)
            {
                string localizedTemplate = Widget.TranslateString("#STR_NEXODM_HUD_KILLS_VALUE");
                string localizedText = string.Format(localizedTemplate, killsToWin.ToString());
                if (mapName != string.Empty)
                    subText = mapName + " · " + localizedText;
                else
                    subText = localizedText;
            }
            m_RoundSub.SetText(subText);
        }
        int total = data.GetRoundResultCount();
        int count = total;
        if (count > ROUND_ROWS)
            count = ROUND_ROWS;
        // F10: the table shows the top 10. A receiver ranked below that takes the last row with their
        // real rank, so every player still finds their own line.
        int receiverIndex = -1;
        int scanIndex = 0;
        for (scanIndex = 0; scanIndex < total; scanIndex = scanIndex + 1)
        {
            if (data.GetRoundResultIsReceiver(scanIndex) != 0)
            {
                receiverIndex = scanIndex;
                break;
            }
        }
        int rowIndex = 0;
        for (rowIndex = 0; rowIndex < ROUND_ROWS; rowIndex = rowIndex + 1)
        {
            int dataIndex = rowIndex;
            if (rowIndex == ROUND_ROWS - 1 && receiverIndex >= ROUND_ROWS)
                dataIndex = receiverIndex;
            Widget row = null;
            if (rowIndex < m_RoundRows.Count())
                row = m_RoundRows.Get(rowIndex);
            if (rowIndex >= count)
            {
                if (row)
                    row.Show(false);
                continue;
            }
            if (row)
                row.Show(true);
            bool isMe = false;
            if (data.GetRoundResultIsReceiver(dataIndex) != 0)
                isMe = true;
            Widget bg = null;
            if (rowIndex < m_RoundRowBgs.Count())
                bg = m_RoundRowBgs.Get(rowIndex);
            if (bg)
            {
                if (isMe)
                    bg.SetColor(NexoDM_UIConst.COL_END_SELECTED);
                else
                    bg.SetColor(ARGB(0, 0, 0, 0));
            }
            int textColor = ARGB(255, 255, 255, 255);
            int dimColor = NexoDM_UIConst.COL_END_TEXT_DIM;
            if (isMe)
            {
                textColor = NexoDM_UIConst.COL_DANGER;
                dimColor = NexoDM_UIConst.COL_DANGER;
            }
            TextWidget rankWidget = null;
            if (rowIndex < m_RoundRanks.Count())
                rankWidget = m_RoundRanks.Get(rowIndex);
            if (rankWidget)
            {
                rankWidget.SetText((dataIndex + 1).ToString());
                rankWidget.SetColor(dimColor);
            }
            TextWidget nameWidget = null;
            if (rowIndex < m_RoundNames.Count())
                nameWidget = m_RoundNames.Get(rowIndex);
            if (nameWidget)
            {
                nameWidget.SetText(data.GetRoundResultName(dataIndex));
                nameWidget.SetColor(textColor);
            }
            TextWidget killsWidget = null;
            if (rowIndex < m_RoundKills.Count())
                killsWidget = m_RoundKills.Get(rowIndex);
            if (killsWidget)
            {
                killsWidget.SetText(data.GetRoundResultKills(dataIndex).ToString());
                killsWidget.SetColor(textColor);
            }
            TextWidget deathsWidget = null;
            if (rowIndex < m_RoundDeaths.Count())
                deathsWidget = m_RoundDeaths.Get(rowIndex);
            if (deathsWidget)
            {
                deathsWidget.SetText(data.GetRoundResultDeaths(dataIndex).ToString());
                deathsWidget.SetColor(textColor);
            }
            TextWidget assistsWidget = null;
            if (rowIndex < m_RoundAssists.Count())
                assistsWidget = m_RoundAssists.Get(rowIndex);
            if (assistsWidget)
            {
                assistsWidget.SetText(data.GetRoundResultAssists(dataIndex).ToString());
                assistsWidget.SetColor(textColor);
            }
        }
    }

    protected void FillGlobalPanel(NexoDM_HudData data)
    {
        // F10: with no scored rounds yet (MinPlayersToScore) the board has no rows; say so instead
        // of showing an empty table.
        if (m_GlobalEmpty)
            m_GlobalEmpty.Show(data.GetGlobalCount() <= 0);
        int rowIndex = 0;
        for (rowIndex = 0; rowIndex < GLOBAL_ROWS; rowIndex = rowIndex + 1)
        {
            Widget row = null;
            if (rowIndex < m_GlobalRows.Count())
                row = m_GlobalRows.Get(rowIndex);
            if (rowIndex >= data.GetGlobalCount())
            {
                if (row)
                    row.Show(false);
                continue;
            }
            if (row)
                row.Show(true);
            bool isMe = false;
            if (data.GetGlobalIsReceiver(rowIndex) != 0)
                isMe = true;
            Widget bg = null;
            if (rowIndex < m_GlobalRowBgs.Count())
                bg = m_GlobalRowBgs.Get(rowIndex);
            if (bg)
            {
                if (isMe)
                    bg.SetColor(NexoDM_UIConst.COL_END_SELECTED);
                else
                    bg.SetColor(ARGB(0, 0, 0, 0));
            }
            int textColor = ARGB(255, 255, 255, 255);
            int dimColor = NexoDM_UIConst.COL_END_TEXT_DIM;
            if (isMe)
            {
                textColor = NexoDM_UIConst.COL_DANGER;
                dimColor = NexoDM_UIConst.COL_DANGER;
            }
            TextWidget rankWidget = null;
            if (rowIndex < m_GlobalRanks.Count())
                rankWidget = m_GlobalRanks.Get(rowIndex);
            if (rankWidget)
            {
                rankWidget.SetText((rowIndex + 1).ToString());
                rankWidget.SetColor(dimColor);
            }
            TextWidget nameWidget = null;
            if (rowIndex < m_GlobalNames.Count())
                nameWidget = m_GlobalNames.Get(rowIndex);
            if (nameWidget)
            {
                nameWidget.SetText(data.GetGlobalName(rowIndex));
                nameWidget.SetColor(textColor);
            }
            TextWidget pointsWidget = null;
            if (rowIndex < m_GlobalPoints.Count())
                pointsWidget = m_GlobalPoints.Get(rowIndex);
            if (pointsWidget)
            {
                pointsWidget.SetText(data.GetGlobalPoints(rowIndex).ToString());
                pointsWidget.SetColor(textColor);
            }
            TextWidget killsWidget = null;
            if (rowIndex < m_GlobalKills.Count())
                killsWidget = m_GlobalKills.Get(rowIndex);
            if (killsWidget)
            {
                killsWidget.SetText(data.GetGlobalKills(rowIndex).ToString());
                killsWidget.SetColor(textColor);
            }
        }
    }

    protected void UpdateCountdownNumber(int secs)
    {
        m_LastShown = secs;
        if (!m_CountNumber)
            return;
        string text = secs.ToString();
        m_CountNumber.SetText(text);
        if (secs <= 3)
            m_CountNumber.SetColor(NexoDM_UIConst.COL_DANGER);
        else
            m_CountNumber.SetColor(NexoDM_UIConst.COL_TEXT);
    }

    protected void HideCountdown()
    {
        if (m_CountGroup)
            m_CountGroup.Show(false);
        if (m_RoundTag)
            m_RoundTag.Show(false);
        if (m_CountdownActive)
        {
            m_CountdownActive = false;
            SetVanillaHudVisible(true);
        }
    }

    protected void SetVanillaHudVisible(bool show)
    {
        DayZGame game = GetGame();
        if (!game)
            return;
        Mission mission = game.GetMission();
        if (!mission)
            return;
        Hud hud = mission.GetHud();
        if (!hud)
            return;
        hud.ShowQuickbarPlayer(show);
        hud.ShowHudPlayer(show);
    }
}

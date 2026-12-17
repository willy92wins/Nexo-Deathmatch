// Map vote menu (F9): cursor-driven list of the next-map options shown during the 20 s end screen.
// It reads everything from NexoDM_HudData, casts a vote through CastMapVote and closes itself when
// the vote window ends or the round restarts (checked in Update). Esc also closes it.

class NexoDM_VoteMapFitState
{
    bool valid;
    vector center;
    vector halfExtents;
    float widthPx;
    float heightPx;
    float scale;
    int framesLeft;
}

class NexoDM_MapVote extends UIScriptedMenu
{
    protected const int MAX_ROWS = 8;
    // Row geometry of the 460x472 list, as in the Neon mock: up to 6 options take 56 px rows every
    // 60 px from y 79 with an 80x44 thumbnail; 7 or 8 options (F9 D7) share the same 356 px band
    // in 44 px rows with a 64x36 thumbnail.
    protected const int ROOMY_ROWS = 6;
    protected const float LIST_TOP = 79.0;
    protected const float GROUP_W = 460.0;
    protected const float GROUP_H = 472.0;

    protected TextWidget m_Timer;
    protected ImageWidget m_BarFill;
    protected float m_BarHeight;
    protected ref array<ButtonWidget> m_RowButtons;
    protected ref array<Widget> m_RowBgs;
    protected ref array<MapWidget> m_RowMaps;
    protected ref array<TextWidget> m_RowNames;
    protected ref array<TextWidget> m_RowCounts;
    // F12 (D12): 1 once the row map is framed and logged for the current option list.
    protected ref array<int> m_MapFramed;
    protected ref array<ref NexoDM_VoteMapFitState> m_MapFits;
    protected int m_FramedSerial;
    protected int m_HoverIndex;
    protected ref array<int> m_RowLayoutMode;

    void NexoDM_MapVote()
    {
        m_BarHeight = 0.005068;
        m_HoverIndex = -1;
        m_RowButtons = new array<ButtonWidget>;
        m_RowBgs = new array<Widget>;
        m_RowMaps = new array<MapWidget>;
        m_RowNames = new array<TextWidget>;
        m_RowCounts = new array<TextWidget>;
        m_MapFramed = new array<int>;
        m_RowLayoutMode = new array<int>;
        m_MapFits = new array<ref NexoDM_VoteMapFitState>;
        m_FramedSerial = -1;

        int index = 0;
        for (index = 0; index < MAX_ROWS; index = index + 1)
        {
            m_MapFramed.Insert(0);
            m_RowLayoutMode.Insert(0);
            NexoDM_VoteMapFitState fit = new NexoDM_VoteMapFitState();
            m_MapFits.Insert(fit);
        }
    }

    // The player votes with the cursor. Keyboard stays ungrabbed like the scoreboard, so the menu
    // never receives OnKeyDown; Esc is polled in Update (same pattern as the scoreboard).
    // R2: UIScriptedMenu.UseMouse/UseKeyboard in scripts/3_game/tools/uiscriptedmenu.c:33/41.
    override bool UseMouse()
    {
        return true;
    }

    override bool UseKeyboard()
    {
        return false;
    }

    override Widget Init()
    {
        DayZGame game = GetGame();
        if (!game)
            return null;

        // R2: DayZGame.GetWorkspace() in scripts/3_game/global/game.c:84.
        WorkspaceWidget workspace = game.GetWorkspace();
        if (!workspace)
            return null;

        string layoutPath = "NexoDM/gui/layouts/nexodm_mapvote.layout";
        // R2: WorkspaceWidget.CreateWidgets(string,Widget,bool) in scripts/1_core/proto/enwidgets.c:181.
        layoutRoot = workspace.CreateWidgets(layoutPath);
        if (!layoutRoot)
            return null;

        SetID(NexoDM_MenuIDs.MAP_VOTE);

        // R2: Widget.TranslateString(string) in scripts/1_core/proto/enwidgets.c:112.
        TextWidget titleText = TextWidget.Cast(layoutRoot.FindAnyWidget("MapVoteTitle"));
        if (titleText)
            titleText.SetText(Widget.TranslateString("#STR_NEXODM_VOTE_TITLE"));
        TextWidget escText = TextWidget.Cast(layoutRoot.FindAnyWidget("MapVoteEscHint"));
        if (escText)
            escText.SetText(Widget.TranslateString("#STR_NEXODM_VOTE_ESC"));

        string timerName = "MapVoteTimer";
        // R2: Widget.FindAnyWidget(string) in scripts/1_core/proto/enwidgets.c:169.
        m_Timer = TextWidget.Cast(layoutRoot.FindAnyWidget(timerName));
        string fillName = "MapVoteBarFill";
        m_BarFill = ImageWidget.Cast(layoutRoot.FindAnyWidget(fillName));
        string trackName = "MapVoteBarTrack";
        Widget barTrack = layoutRoot.FindAnyWidget(trackName);
        if (barTrack)
        {
            float trackWidth = 0;
            float trackHeight = 0;
            // R2: Widget.GetSize(out float,out float) in scripts/1_core/proto/enwidgets.c:152.
            barTrack.GetSize(trackWidth, trackHeight);
            m_BarHeight = trackHeight;
        }

        int index = 0;
        for (index = 0; index < MAX_ROWS; index = index + 1)
        {
            m_RowLayoutMode.Set(index, 0);
            string suffix = index.ToString();
            m_RowButtons.Insert(ButtonWidget.Cast(layoutRoot.FindAnyWidget("MapVoteBtn" + suffix)));
            m_RowBgs.Insert(layoutRoot.FindAnyWidget("MapVoteRowBg" + suffix));
            m_RowMaps.Insert(MapWidget.Cast(layoutRoot.FindAnyWidget("MapVoteMap" + suffix)));
            m_RowNames.Insert(TextWidget.Cast(layoutRoot.FindAnyWidget("MapVoteName" + suffix)));
            m_RowCounts.Insert(TextWidget.Cast(layoutRoot.FindAnyWidget("MapVoteCount" + suffix)));
        }

        NexoDM_HudData data = NexoDM_HudData.Get();
        if (data)
            RefreshContent(data);

        return layoutRoot;
    }

    override void Update(float timeslice)
    {
        super.Update(timeslice);

        // UseKeyboard() is false (scoreboard pattern): pick up Esc from the input API.
        // R2: GetUApi() in scripts/3_game/inputapi/uainput.c:239; GetInputByID(UAUIMenu/UAUIBack)
        // use in scripts/5_mission/mission/missiongameplay.c:691/677.
        UAInputAPI escApi = GetUApi();
        if (escApi)
        {
            bool closePressed = false;
            UAInput menuInput = escApi.GetInputByID(UAUIMenu);
            if (menuInput && menuInput.LocalPress())
                closePressed = true;
            UAInput backInput = escApi.GetInputByID(UAUIBack);
            if (backInput && backInput.LocalPress())
                closePressed = true;
            if (closePressed)
            {
                Close();
                return;
            }
        }

        NexoDM_HudData data = NexoDM_HudData.Get();
        if (!data || !data.IsMapVoteOpen())
        {
            Close();
            return;
        }

        RefreshContent(data);
    }

    override void OnHide()
    {
        m_HoverIndex = -1;
        int index = 0;
        for (index = 0; index < MAX_ROWS; index = index + 1)
            m_RowLayoutMode.Set(index, 0);
        for (index = 0; index < MAX_ROWS; index = index + 1)
            InvalidateMapFit(index);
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

    override bool OnClick(Widget w, int x, int y, int button)
    {
        int rowIndex = FindRowIndex(w);
        if (rowIndex >= 0)
        {
            NexoDM_HudData data = NexoDM_HudData.Get();
            if (data)
                data.CastMapVote(rowIndex);
            return true;
        }

        return super.OnClick(w, x, y, button);
    }

    override bool OnMouseEnter(Widget w, int x, int y)
    {
        int rowIndex = FindRowIndex(w);
        if (rowIndex >= 0)
            m_HoverIndex = rowIndex;

        return super.OnMouseEnter(w, x, y);
    }

    override bool OnMouseLeave(Widget w, Widget enterW, int x, int y)
    {
        int rowIndex = FindRowIndex(w);
        if (rowIndex >= 0 && rowIndex == m_HoverIndex)
            m_HoverIndex = -1;

        return super.OnMouseLeave(w, enterW, x, y);
    }

    protected int FindRowIndex(Widget w)
    {
        if (!w || !m_RowButtons)
            return -1;

        int index = 0;
        for (index = 0; index < MAX_ROWS; index = index + 1)
        {
            Widget rowButton = m_RowButtons.Get(index);
            if (!rowButton)
                continue;
            if (w == rowButton)
                return index;
            Widget parent = w.GetParent();
            if (parent == rowButton)
                return index;
        }

        return -1;
    }

    protected void RefreshContent(NexoDM_HudData data)
    {
        int secondsLeft = data.GetMapVoteSecondsLeft();
        if (m_Timer)
            m_Timer.SetText(secondsLeft.ToString() + " s");

        if (m_BarFill)
        {
            int totalSeconds = NexoDM_Constants.MAP_VOTE_WINDOW_MS / 1000;
            float frac = 0;
            if (totalSeconds > 0)
                frac = (secondsLeft * 1.0) / totalSeconds;
            if (frac < 0)
                frac = 0;
            if (frac > 1)
                frac = 1;
            // R2: Widget.SetSize(float,float,bool) in scripts/1_core/proto/enwidgets.c:141.
            m_BarFill.SetSize(frac, m_BarHeight);
        }

        RefreshRows(data);
    }

    protected void RefreshRows(NexoDM_HudData data)
    {
        if (!m_RowButtons)
            return;

        int count = data.GetMapVoteCount();
        int selected = data.GetMapVoteSelected();

        // A new option list (new vote) frames every row map again.
        int serial = data.GetMapVoteSerial();
        if (serial != m_FramedSerial)
        {
            m_FramedSerial = serial;
            int resetIndex = 0;
            for (resetIndex = 0; resetIndex < MAX_ROWS; resetIndex = resetIndex + 1)
            {
                m_MapFramed.Set(resetIndex, 0);
                InvalidateMapFit(resetIndex);
                m_RowLayoutMode.Set(resetIndex, 0);
            }
        }

        int index = 0;
        for (index = 0; index < MAX_ROWS; index = index + 1)
        {
            ButtonWidget rowButton = m_RowButtons.Get(index);
            if (!rowButton)
                continue;

            bool activeRow = false;
            if (index < count)
                activeRow = true;
            rowButton.Show(activeRow);
            if (!activeRow)
            {
                InvalidateMapFit(index);
                m_RowLayoutMode.Set(index, 0);
                continue;
            }

            Widget rowBg = m_RowBgs.Get(index);
            MapWidget rowMap = m_RowMaps.Get(index);
            TextWidget nameText = m_RowNames.Get(index);
            TextWidget countText = m_RowCounts.Get(index);

            if (nameText)
                nameText.SetText(data.GetMapVoteName(index));

            int votes = data.GetMapVoteVotes(index);
            if (countText)
                countText.SetText(FormatVotes(votes));

            PlaceRow(index, count, rowButton, rowMap);
            UpdateRowMap(data, index, rowMap, nameText, count);

            bool isSelected = false;
            if (index == selected)
                isSelected = true;
            bool isHover = false;
            if (index == m_HoverIndex && !isSelected)
                isHover = true;

            int bgColor = ARGB(0, 0, 0, 0);
            if (isSelected)
                bgColor = NexoDM_UIConst.COL_END_SELECTED;
            else if (isHover)
                bgColor = NexoDM_UIConst.COL_END_HOVER;
            if (rowBg)
                rowBg.SetColor(bgColor);

            int nameColor = NexoDM_UIConst.COL_TEXT;
            int countColor = NexoDM_UIConst.COL_MUTED;
            if (isSelected)
            {
                nameColor = NexoDM_UIConst.COL_DANGER;
                countColor = NexoDM_UIConst.COL_DANGER;
            }
            if (nameText)
                nameText.SetColor(nameColor);
            if (countText)
                countText.SetColor(countColor);
        }
    }

    // Row geometry. With a map view the thumbnail sits at x 16 and the name follows it
    // (UpdateRowMap); without one the thumbnail stays hidden and the name starts at the left margin.
    protected void PlaceRow(int index, int count, ButtonWidget rowButton, MapWidget rowMap)
    {
        // 0 is dirty; 1 and 2 are the two proportional layout modes.
        int layoutMode = 1;
        if (count > ROOMY_ROWS)
            layoutMode = 2;
        if (m_RowLayoutMode.Get(index) == layoutMode)
            return;

        float pitch = 60.0;
        float rowH = 56.0;
        float thumbW = 80.0;
        float thumbH = 44.0;
        if (count > ROOMY_ROWS)
        {
            pitch = 44.5;
            rowH = 44.0;
            thumbW = 64.0;
            thumbH = 36.0;
        }
        float rowY = LIST_TOP + pitch * index;
        // R2: Widget.SetPos/SetSize(float,float,bool) in scripts/1_core/proto/enwidgets.c:140/141.
        // Every widget here is proportional, so the values are fractions of the parent.
        rowButton.SetPos(0, rowY / GROUP_H);
        rowButton.SetSize(1, rowH / GROUP_H);
        if (rowMap)
        {
            rowMap.SetPos(16.0 / GROUP_W, ((rowH - thumbH) * 0.5) / rowH);
            rowMap.SetSize(thumbW / GROUP_W, thumbH / rowH);
        }
        m_RowLayoutMode.Set(index, layoutMode);
    }

    protected void InvalidateMapFit(int index)
    {
        NexoDM_VoteMapFitState fit = m_MapFits.Get(index);
        fit.valid = false;
    }

    // F12 (D12): the thumbnail is the game map (as on M) centred on the arena. The server sends the
    // centre and half-extents of the spawn area; the scale is fitted from the widget's own
    // projection, so it holds at any resolution and row size. Position is applied every frame;
    // a stable scale only needs periodic projection measurements. The widget ignores the pointer.
    protected void UpdateRowMap(NexoDM_HudData data, int index, MapWidget rowMap, TextWidget nameText, int count)
    {
        if (!rowMap || !nameText)
        {
            InvalidateMapFit(index);
            return;
        }

        vector center;
        vector halfExtents;
        bool hasView = data.GetMapVoteView(index, center, halfExtents);
        rowMap.Show(hasView);

        if (hasView)
        {
            FitRowMap(index, rowMap, center, halfExtents);

            // R2: Widget.SetPos/SetSize in scripts/1_core/proto/enwidgets.c:140/141.
            // Name 14 px after the thumbnail, up to the vote count at x 366.
            float nameX = 110.0;
            if (count > ROOMY_ROWS)
                nameX = 94.0;
            nameText.SetPos(nameX / GROUP_W, 0, true);
            nameText.SetSize((366.0 - nameX) / GROUP_W, 1, true);
        }
        else
        {
            InvalidateMapFit(index);
            nameText.SetPos(0.034783, 0, true);
            nameText.SetSize(0.76087, 1, true);
        }
    }

    // Measures the current projection (pixels per metre along x, from MapToScreen of two points
    // 100 m apart) and rescales so the whole spawn area fits: metres per pixel = the larger of
    // width and depth over the widget size. The MapWidget scale is proportional to metres per pixel
    // (a smaller scale zooms in), so one measure gives the scale that fits.
    // Until the widget has a size on screen the measure is 0 and the fit waits for the next frame.
    protected void FitRowMap(int index, MapWidget rowMap, vector center, vector halfExtents)
    {
        vector mapPos = Vector(center[0], 0, center[2]);
        // R2: MapWidget.SetMapPos(vector)/GetScale()/SetScale(float)/MapToScreen(vector) in
        // scripts/3_game/gameplay.c:327-332.
        rowMap.SetMapPos(mapPos);

        NexoDM_VoteMapFitState fit = m_MapFits.Get(index);
        float widthPx = 0;
        float heightPx = 0;
        // R2: Widget.GetScreenSize(out float,out float) in scripts/1_core/proto/enwidgets.c:154.
        rowMap.GetScreenSize(widthPx, heightPx);
        if (widthPx <= 1 || heightPx <= 1)
        {
            fit.valid = false;
            return;
        }

        float metresPerPx = (halfExtents[0] * 2.0) / widthPx;
        float depthPerPx = (halfExtents[2] * 2.0) / heightPx;
        if (depthPerPx > metresPerPx)
            metresPerPx = depthPerPx;
        if (metresPerPx <= 0)
        {
            fit.valid = false;
            return;
        }

        float scale = rowMap.GetScale();
        // One comparison per statement (vector compares included), not one chained expression.
        bool sameGeometry = false;
        if (fit.valid)
        {
            if (fit.center == mapPos)
            {
                if (fit.halfExtents == halfExtents)
                    sameGeometry = true;
            }
        }
        bool sameSizeAndScale = false;
        if (fit.widthPx == widthPx)
        {
            if (fit.heightPx == heightPx)
            {
                if (fit.scale == scale)
                    sameSizeAndScale = true;
            }
        }
        if (sameGeometry && sameSizeAndScale)
        {
            fit.framesLeft = fit.framesLeft - 1;
            if (fit.framesLeft > 0)
                return;
        }
        fit.valid = false;

        vector screenA = rowMap.MapToScreen(mapPos);
        vector screenB = rowMap.MapToScreen(Vector(center[0] + 100.0, 0, center[2]));
        float measuredPxPerM = Math.AbsFloat(screenB[0] - screenA[0]) / 100.0;
        if (measuredPxPerM <= 0)
            return;

        // Read after projection just as the uncached fit does.
        scale = rowMap.GetScale();
        // fitScale just frames the spawn area; the view then zooms out from it.
        float fitScale = scale * measuredPxPerM * metresPerPx;
        float targetScale = fitScale * NexoDM_Constants.MAP_VOTE_VIEW_ZOOM_OUT;
        if (Math.AbsFloat(targetScale - scale) > targetScale * 0.01)
        {
            // The engine may clamp the scale: when it no longer moves, this is the widest view it gives.
            rowMap.SetScale(targetScale);
            float appliedScale = rowMap.GetScale();
            if (Math.AbsFloat(appliedScale - scale) > targetScale * 0.01)
                return;
        }
        else if (targetScale > 0 && scale > 0)
        {
            fit.center = mapPos;
            fit.halfExtents = halfExtents;
            fit.widthPx = widthPx;
            fit.heightPx = heightPx;
            fit.scale = scale;
            // Keep rechecking for delayed projection changes without a new size or scale.
            // Stagger the first recheck for each fresh key; subsequent refreshes stay 15 apart.
            fit.framesLeft = 15;
            if (!sameGeometry || !sameSizeAndScale)
                fit.framesLeft = 8 + index;
            fit.valid = true;
        }

        if (m_MapFramed.Get(index) == 1)
            return;
        m_MapFramed.Set(index, 1);
        string detail = "vote map row " + index.ToString();
        detail = detail + " center " + center[0].ToString() + "," + center[2].ToString();
        detail = detail + " half " + halfExtents[0].ToString() + "," + halfExtents[2].ToString();
        detail = detail + " px " + widthPx.ToString() + "x" + heightPx.ToString();
        detail = detail + " fit " + fitScale.ToString() + " scale " + scale.ToString();
        NexoDM_Debug.Log(detail);
    }

    protected string FormatVotes(int n)
    {
        string key = "#STR_NEXODM_VOTE_VOTES";
        if (n == 1)
            key = "#STR_NEXODM_VOTE_VOTE";

        // R2: Widget.TranslateString(string) in scripts/1_core/proto/enwidgets.c:112.
        string localizedTemplate = Widget.TranslateString(key);
        string result = string.Format(localizedTemplate, n.ToString());
        return result;
    }
}

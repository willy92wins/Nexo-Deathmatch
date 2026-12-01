// Map vote menu (F9): cursor-driven list of the next-map options shown during the 20 s end screen.
// It reads everything from NexoDM_HudData, casts a vote through CastMapVote and closes itself when
// the vote window ends or the round restarts (checked in Update). Esc also closes it.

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
    protected ref array<ImageWidget> m_RowImages;
    protected ref array<TextWidget> m_RowNames;
    protected ref array<TextWidget> m_RowCounts;
    protected ref array<string> m_ImageLoaded;
    protected ref array<int> m_HasImage;
    protected int m_HoverIndex;

    void NexoDM_MapVote()
    {
        m_BarHeight = 0.005068;
        m_HoverIndex = -1;
        m_RowButtons = new array<ButtonWidget>;
        m_RowBgs = new array<Widget>;
        m_RowImages = new array<ImageWidget>;
        m_RowNames = new array<TextWidget>;
        m_RowCounts = new array<TextWidget>;
        m_ImageLoaded = new array<string>;
        m_HasImage = new array<int>;

        int index = 0;
        for (index = 0; index < MAX_ROWS; index = index + 1)
        {
            m_ImageLoaded.Insert(string.Empty);
            m_HasImage.Insert(-1);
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
            string suffix = index.ToString();
            m_RowButtons.Insert(ButtonWidget.Cast(layoutRoot.FindAnyWidget("MapVoteBtn" + suffix)));
            m_RowBgs.Insert(layoutRoot.FindAnyWidget("MapVoteRowBg" + suffix));
            m_RowImages.Insert(ImageWidget.Cast(layoutRoot.FindAnyWidget("MapVoteImg" + suffix)));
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
                continue;

            Widget rowBg = m_RowBgs.Get(index);
            ImageWidget rowImage = m_RowImages.Get(index);
            TextWidget nameText = m_RowNames.Get(index);
            TextWidget countText = m_RowCounts.Get(index);

            if (nameText)
                nameText.SetText(data.GetMapVoteName(index));

            int votes = data.GetMapVoteVotes(index);
            if (countText)
                countText.SetText(FormatVotes(votes));

            PlaceRow(index, count, rowButton, rowImage);
            UpdateRowImage(data, index, rowImage, nameText, count);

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

    // Loads the thumbnail once per option path. The thumbnail is shown only after LoadImageFile
    // succeeds; an empty or unloadable path keeps it hidden and the name starts at the left margin.
    // With a thumbnail the name follows it (PlaceRow sets the thumbnail size).
    protected void PlaceRow(int index, int count, ButtonWidget rowButton, ImageWidget rowImage)
    {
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
        if (rowImage)
        {
            rowImage.SetPos(16.0 / GROUP_W, ((rowH - thumbH) * 0.5) / rowH);
            rowImage.SetSize(thumbW / GROUP_W, thumbH / rowH);
        }
    }

    protected void UpdateRowImage(NexoDM_HudData data, int index, ImageWidget rowImage, TextWidget nameText, int count)
    {
        if (!rowImage || !nameText)
            return;

        string imagePath = data.GetMapVoteImage(index);
        string loadedPath = string.Empty;
        if (m_ImageLoaded)
            loadedPath = m_ImageLoaded.Get(index);

        bool firstPass = false;
        if (m_HasImage && m_HasImage.Get(index) < 0)
            firstPass = true;

        int hasImage = 0;
        if (firstPass || imagePath != loadedPath)
        {
            if (m_ImageLoaded)
                m_ImageLoaded.Set(index, imagePath);

            if (imagePath != string.Empty)
            {
                // R2: ImageWidget.LoadImageFile(int,string,bool) in scripts/1_core/proto/enwidgets.c:257.
                bool loaded = rowImage.LoadImageFile(0, imagePath);
                if (loaded)
                {
                    // R2: ImageWidget.SetImage(int) in scripts/1_core/proto/enwidgets.c:267.
                    rowImage.SetImage(0);
                    hasImage = 1;
                }
            }

            if (m_HasImage)
                m_HasImage.Set(index, hasImage);
        }
        else
        {
            if (m_HasImage)
                hasImage = m_HasImage.Get(index);
        }

        rowImage.Show(hasImage == 1);

        if (hasImage == 1)
        {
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
            nameText.SetPos(0.034783, 0, true);
            nameText.SetSize(0.76087, 1, true);
        }
    }

    protected string FormatVotes(int n)
    {
        string result = string.Empty;
        if (n == 1)
        {
            // R2: Widget.TranslateString(string) in scripts/1_core/proto/enwidgets.c:112.
            result = "1 " + Widget.TranslateString("#STR_NEXODM_VOTE_VOTE");
            return result;
        }
        result = n.ToString() + " " + Widget.TranslateString("#STR_NEXODM_VOTE_VOTES");
        return result;
    }
}

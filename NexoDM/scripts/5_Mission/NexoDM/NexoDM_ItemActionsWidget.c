// The vanilla hands panel (weapon name, ammo, fire mode, zeroing) is only drawn while
// UIManager.GetMenu() is null (scripts/5_mission/gui/itemactionswidget.c:213). LBmaster's
// persistent menus (Groups) close with UIManager.HideScriptedMenu (LBmaster_Core LBMenuBase.c
// CloseMe), which can leave the hidden menu as GetMenu() - the same cause as
// NexoDM_HUD.IsVisibleMenuOpen - so the panel stayed off after opening and closing one of them.
// Here a menu that is not on screen counts as no menu; every other vanilla rule is kept.
modded class ItemActionsWidget
{
    protected string m_NexoDM_HiddenMenuLogged;

    // R2: ItemActionsWidget.Update() in scripts/5_mission/gui/itemactionswidget.c:189, run from
    // the GUI update queue (:60).
    override protected void Update()
    {
        super.Update();

        if (!m_Root || !m_Hud || !g_Game)
            return;
        UIManager panelUi = g_Game.GetUIManager();
        if (!panelUi)
            return;
        // R2: UIManager.GetMenu() in scripts/3_game/tools/uimanager.c:59;
        // UIMenuPanel.IsVisible() in scripts/3_game/tools/uiscriptedmenu.c:16.
        UIScriptedMenu panelMenu = panelUi.GetMenu();
        if (!panelMenu)
        {
            m_NexoDM_HiddenMenuLogged = string.Empty;
            return;
        }
        if (panelMenu.IsVisible())
            return;
        // LogoutMenu hides itself on purpose while it cancels (logoutmenu.c:92-96).
        if (LogoutMenu.Cast(panelMenu))
            return;
        // Never over a corpse, the killer cam, a dialog or a respawn: the same "nothing should be
        // hiding the HUD" test as the watchdog (alive, conscious, no dialog, no killer cam).
        if (!m_Hud.NexoDM_HudShouldBeFree())
            return;

        // Same gates as vanilla Update (:192 and :213), minus the menu one.
        IngameHudVisibility panelVis = m_Hud.GetHudVisibility();
        if (!panelVis)
            return;
        if (panelVis.IsContextFlagActive(IngameHudVisibility.HUD_HIDE_FLAGS))
            return;
        if (!m_EntityInHands && m_Hidden)
            return;

        string hiddenMenuClass = panelMenu.ClassName();
        if (m_NexoDM_HiddenMenuLogged != hiddenMenuClass)
        {
            m_NexoDM_HiddenMenuLogged = hiddenMenuClass;
            NexoDM_Debug.Log("vanilla hands panel kept visible under hidden menu " + hiddenMenuClass);
        }

        // Vanilla show branch, :215-218 and :223.
        CheckForActionWidgetOverrides();
        BuildCursor();
        CheckRefresherFlagVisibility();
        m_Root.Show(true);
        m_MaxWidthChild = 200;
    }
}

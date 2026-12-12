// F8b points 4/2, corrected R1 #1/#2: vanilla water/food/temperature (plus
// their NotifierDivider) and the left PresencePanel are hidden
// ONLY while the local player is a participant of an active round. Outside
// the round the vanilla HUD is restored as-is.
// Vanilla never re-shows those panels itself: DisplayNotifier
// (P:\scripts\5_mission\gui\ingamehud.c:447-484), DisplayTendencyTemp
// (:520-582) and IngameHudHeatBuffer.Update only touch children (Icon*,
// *Arrow*, TemperatureValue*, HeatBuffer1..3), and IngameHudVisibility
// (P:\scripts\5_mission\gui\ingamehudvisibility.c:63) only toggles the
// parent NotifiersPanel. So Show(false) on the panel hides icon+arrows and
// Show(true) restores them.
// Panel names/geometry: Temperature P:\gui\layouts\day_z_hud.layout:1144,
// Hungry :1387, Thirsty :1553, NotifierDivider :1132, Blood :938, Health
// :768 (both kept). Left side: PresencePanel :3513; ItemActions :3862
// (weapon name/ammo/fire mode) stays vanilla and is never touched here;
// StancePanel :3614 and StaminaBar :3832 already sit bottom-left in
// vanilla, so they are not moved and never hidden here.
modded class IngameHud
{
    protected Widget m_NexoThirsty;
    protected Widget m_NexoHungry;
    protected Widget m_NexoTemperature;
    protected Widget m_NexoNotifierDivider;
    protected Widget m_NexoPresence;
    protected bool m_NexoRoundHudHidden;
    // Seconds a hide flag has outlived its cause before the watchdog acts.
    protected const float NEXO_STUCK_SEC = 0.5;
    protected float m_NexoStuckSec;
    protected bool m_NexoHideLogged;
    protected const float NEXO_REPAIR_WAIT_SEC = 2.0;
    protected float m_NexoRepairWaitSec;
    protected float m_NexoKoStandSec;
    protected bool m_NexoKoStandLogged;

    // R2: IngameHud.Init(Widget) in P:\scripts\5_mission\gui\ingamehud.c:143.
    override void Init(Widget hud_panel_widget)
    {
        super.Init(hud_panel_widget);

        m_NexoRoundHudHidden = false;
        if (!hud_panel_widget)
            return;

        m_NexoThirsty = hud_panel_widget.FindAnyWidget("Thirsty");
        m_NexoHungry = hud_panel_widget.FindAnyWidget("Hungry");
        m_NexoTemperature = hud_panel_widget.FindAnyWidget("Temperature");
        m_NexoNotifierDivider = hud_panel_widget.FindAnyWidget("NotifierDivider");
        m_NexoPresence = hud_panel_widget.FindAnyWidget("PresencePanel");
        NexoDM_ApplyRoundHudVisibility();
    }

    // R2: IngameHud.Update(float) in P:\scripts\5_mission\gui\ingamehud.c:1141;
    // super.Update calls DisplayPresence (:1146, :776-810) which only shows
    // Presence0..4 children, never PresencePanel itself.
    override void Update(float timeslice)
    {
        super.Update(timeslice);
        NexoDM_ApplyRoundHudVisibility();
        // The deathmatch overlay follows the vanilla hide key (hold the HUD key, º on a Spanish
        // keyboard): HUD_HIDE hides both. R2: IngameHudVisibility.IsContextFlagActive in
        // scripts/5_mission/gui/ingamehudvisibility.c:120; set by ShowHudPlayer (ingamehud.c:903-906)
        // from missiongameplay.c:542-548.
        IngameHudVisibility keyVis = GetHudVisibility();
        if (keyVis)
            NexoDM_HUD.SetPlayerHideKey(keyVis.IsContextFlagActive(EHudContextFlags.HUD_HIDE));
        NexoDM_ReleaseStuckHudFlags(timeslice);
    }

    // Watchdog for the vanilla HUD. It goes by state, not by event: while the local player is
    // alive, conscious, not respawning and has no visible menu or dialog for NEXO_STUCK_SEC in a
    // row, nothing may be hiding the quickbar, the left panel or the health/blood panel.
    //  1. Flags that outlived their owner are cleared and logged:
    //     - UNCONSCIOUS: only IngameHud.OnUnconsciousStop (ingamehud.c:367-370) clears it, and a
    //       player who dies unconscious never fires it (playerbase.c:3443-3451 needs IsAlive);
    //     - MENU_OPEN / QUICKBAR_DISABLE: set by the KO start/update (playerbase.c:3770, :3899),
    //       gestures (missiongameplay.c:477), item inspection (layoutholder.c:214, restored only
    //       in ~InspectMenuNew, inspectmenunew.c:17-27) and menus, cleared by the matching close.
    //  2. A panel hidden with no flag asking for it (IngameHudVisibility.UpdateVisibility,
    //     ingamehudvisibility.c:177-198, only touches a widget when a flag changes) is shown
    //     again by re-applying the vanilla rules, and so is HudPanel itself (Hud.Show(false) from
    //     an admin tool menu that was closed without its own restore).
    //  3. HUD_HIDE / QUICKBAR_HIDE (the player's own hide key, in a round too: the deathmatch
    //     overlay hides with it) and an options mismatch are only logged here; HUD_HIDE survives
    //     respawns, QUICKBAR_HIDE is reset on every new character in OnPlayerLoaded (#148).
    // Every action logs the full flag set, so a test log names the cause.
    protected void NexoDM_ReleaseStuckHudFlags(float timeslice)
    {
        if (!g_Game)
            return;
        // R2: IngameHud.GetHudVisibility() in scripts/5_mission/gui/ingamehud.c:876.
        IngameHudVisibility stuckVis = GetHudVisibility();
        if (!stuckVis)
            return;

        NexoDM_LogStandingUnconscious(timeslice, stuckVis);

        if (!NexoDM_HudShouldBeFree())
        {
            m_NexoStuckSec = 0;
            m_NexoHideLogged = false;
            m_NexoRepairWaitSec = 0;
            return;
        }

        bool optionHud = g_Game.GetProfileOption(EDayZProfilesOptions.HUD);
        bool optionQuickbar = g_Game.GetProfileOption(EDayZProfilesOptions.QUICKBAR);

        // R2: IngameHudVisibility.IsContextFlagActive in scripts/5_mission/gui/ingamehudvisibility.c:120.
        bool stuckUncon = stuckVis.IsContextFlagActive(EHudContextFlags.UNCONSCIOUS);
        // With the option off, IngameMenu.HudShow (ingamemenu.c:143-144) leaves the flag set on purpose.
        bool stuckMenu = false;
        if (optionHud)
            stuckMenu = stuckVis.IsContextFlagActive(EHudContextFlags.MENU_OPEN);
        bool stuckQuickbar = false;
        if (optionQuickbar)
            stuckQuickbar = stuckVis.IsContextFlagActive(EHudContextFlags.QUICKBAR_DISABLE);

        // The player's hide key (missiongameplay.c:542-558: hold toggles HUD_HIDE, tap toggles
        // QUICKBAR_HIDE) is the player's choice, in a round or not: logged once, left as it is
        // (the deathmatch overlay hides with HUD_HIDE). HUD_HIDE survives respawns; a new
        // character starts with the quickbar shown (OnPlayerLoaded, #148).
        bool hideHud = stuckVis.IsContextFlagActive(EHudContextFlags.HUD_HIDE);
        bool hideQuickbar = stuckVis.IsContextFlagActive(EHudContextFlags.QUICKBAR_HIDE);
        bool stuckHideHud = false;
        bool stuckHideQuickbar = false;
        bool watchOnly = false;
        if (hideHud || hideQuickbar)
            watchOnly = true;
        // A disable flag that contradicts the options has no owner while nothing is open
        // (ConnectionDialogue, connectiondialogue.c:146-182, is a visible menu while it holds them).
        bool stuckDisableHud = false;
        if (optionHud)
            stuckDisableHud = stuckVis.IsContextFlagActive(EHudContextFlags.HUD_DISABLE);
        bool stuckGlobalQuickbar = false;
        if (optionQuickbar)
            stuckGlobalQuickbar = stuckVis.IsContextFlagActive(EHudContextFlags.QUICKBAR_GLOBAL);

        // Panels hidden although no flag hides them. Same masks as IngameHudVisibility.UpdateElement
        // (ingamehudvisibility.c:128-166). R2: IsElementVisible in ingamehudvisibility.c:110.
        bool lostPanel = false;
        if (m_HudPanelWidget && !m_HudPanelWidget.IsVisible())
            lostPanel = true;
        bool lostRight = false;
        if (!stuckVis.IsContextFlagActive(IngameHudVisibility.HUD_HIDE_FLAGS))
        {
            if (!stuckVis.IsElementVisible(EHudElement.RHUD_NOTIFIERS))
                lostRight = true;
        }
        bool lostLeft = false;
        if (!stuckVis.IsContextFlagActive(IngameHudVisibility.HUD_HIDE_FLAGS | EHudContextFlags.VEHICLE))
        {
            if (!stuckVis.IsElementVisible(EHudElement.LHUD_PLAYER))
                lostLeft = true;
        }
        bool lostQuickbar = false;
        if (!stuckVis.IsContextFlagActive(EHudContextFlags.QUICKBAR_HIDE | EHudContextFlags.QUICKBAR_DISABLE | EHudContextFlags.QUICKBAR_GLOBAL))
        {
            if (!stuckVis.IsElementVisible(EHudElement.QUICKBAR))
                lostQuickbar = true;
        }

        bool stuckFlag = false;
        if (stuckUncon || stuckMenu || stuckQuickbar)
            stuckFlag = true;
        if (stuckHideHud || stuckHideQuickbar || stuckDisableHud || stuckGlobalQuickbar)
            stuckFlag = true;
        bool lostWidget = false;
        if (lostPanel || lostRight || lostLeft || lostQuickbar)
            lostWidget = true;
        // After a repair, wait before repairing again: if something hides a panel every frame it
        // comes back every NEXO_REPAIR_WAIT_SEC (and is logged each time) instead of being fought
        // frame by frame.
        if (m_NexoRepairWaitSec > 0)
        {
            m_NexoRepairWaitSec = m_NexoRepairWaitSec - timeslice;
            lostWidget = false;
        }

        // Log-only state. Kept apart from the timer below so it never shortens the wait of a
        // flag that does get released.
        if (watchOnly && !m_NexoHideLogged)
        {
            m_NexoHideLogged = true;
            NexoDM_Debug.Log("vanilla HUD hidden by the hide key, left as is: " + NexoDM_HudStateText(stuckVis));
        }
        if (!watchOnly)
            m_NexoHideLogged = false;

        if (!stuckFlag && !lostWidget)
        {
            m_NexoStuckSec = 0;
            return;
        }

        m_NexoStuckSec = m_NexoStuckSec + timeslice;
        if (m_NexoStuckSec < NEXO_STUCK_SEC)
            return;
        m_NexoStuckSec = 0;

        if (stuckFlag)
        {
            string stuckMsg = "vanilla HUD flags released: unconscious=" + NexoDM_Bit(stuckUncon);
            stuckMsg = stuckMsg + " menu_open=" + NexoDM_Bit(stuckMenu);
            stuckMsg = stuckMsg + " quickbar_disable=" + NexoDM_Bit(stuckQuickbar);
            stuckMsg = stuckMsg + " hide_key_hud=" + NexoDM_Bit(stuckHideHud);
            stuckMsg = stuckMsg + " hide_key_quickbar=" + NexoDM_Bit(stuckHideQuickbar);
            stuckMsg = stuckMsg + " hud_disable=" + NexoDM_Bit(stuckDisableHud);
            stuckMsg = stuckMsg + " quickbar_global=" + NexoDM_Bit(stuckGlobalQuickbar);
            stuckMsg = stuckMsg + " | " + NexoDM_HudStateText(stuckVis);
            NexoDM_Debug.Log(stuckMsg);
            // R2: IngameHudVisibility.SetContextFlag(EHudContextFlags,bool) in ingamehudvisibility.c:104.
            if (stuckUncon)
                stuckVis.SetContextFlag(EHudContextFlags.UNCONSCIOUS, false);
            if (stuckMenu)
                ShowHudUI(true);
            if (stuckQuickbar)
                ShowQuickbarUI(true);
            // R2: IngameHud.ShowHudPlayer / ShowQuickbarPlayer / ShowQuickBar in scripts/5_mission/gui/ingamehud.c:903 / :897 / :921.
            if (stuckHideHud)
                ShowHudPlayer(true);
            if (stuckHideQuickbar)
                ShowQuickbarPlayer(true);
            // Not ShowHud(true) (ingamehud.c:927): it would also undo the hide key outside a round.
            if (stuckDisableHud)
                stuckVis.SetContextFlag(EHudContextFlags.HUD_DISABLE, false);
            if (stuckGlobalQuickbar)
                ShowQuickBar(true);
            // Releasing a flag makes vanilla show PresencePanel again (ingamehudvisibility.c:72-86):
            // hide it at once instead of one frame later.
            NexoDM_ApplyRoundHudVisibility();
            // The panels are judged again from scratch, with the flags gone, after a new wait.
            return;
        }

        if (lostWidget)
        {
            m_NexoRepairWaitSec = NEXO_REPAIR_WAIT_SEC;
            string lostMsg = "vanilla HUD panel hidden with no flag: hud_panel=" + NexoDM_Bit(lostPanel);
            lostMsg = lostMsg + " notifiers=" + NexoDM_Bit(lostRight);
            lostMsg = lostMsg + " player_panel=" + NexoDM_Bit(lostLeft);
            lostMsg = lostMsg + " quickbar=" + NexoDM_Bit(lostQuickbar);
            lostMsg = lostMsg + " | " + NexoDM_HudStateText(stuckVis);
            NexoDM_Debug.Log(lostMsg);
            if (lostPanel)
                m_HudPanelWidget.Show(true);
            // Writing a flag with its current value and ignoreWidgetVisiblityState makes vanilla
            // re-evaluate every panel linked to it (SetContextFlag(flag,state,ignore) in
            // ingamehudvisibility.c:90-102). Neither flag is active in these branches.
            if (lostRight || lostLeft)
                stuckVis.SetContextFlag(EHudContextFlags.MENU_OPEN, false, true);
            if (lostQuickbar)
                stuckVis.SetContextFlag(EHudContextFlags.QUICKBAR_DISABLE, false, true);
            // The re-evaluation also shows PresencePanel; keep it hidden in round.
            NexoDM_ApplyRoundHudVisibility();
        }
    }

    // Diagnosis only. PlayerBase.IsUnconscious() (playerbase.c:3930) is true while m_IsUnconscious
    // is set even with no unconscious command; in that state vanilla keeps hiding the HUD
    // (OnUnconsciousUpdate, playerbase.c:3373, :3899) on a player who is up and moving.
    protected void NexoDM_LogStandingUnconscious(float timeslice, IngameHudVisibility koVis)
    {
        bool koStanding = false;
        PlayerBase koPlayer = PlayerBase.Cast(g_Game.GetPlayer());
        if (koPlayer && koPlayer.IsAlive() && koPlayer.IsUnconscious())
        {
            // R2: Human.GetCommand_Unconscious() in scripts/3_game/human.c:1549.
            if (!koPlayer.GetCommand_Unconscious())
                koStanding = true;
        }
        if (!koStanding)
        {
            m_NexoKoStandSec = 0;
            m_NexoKoStandLogged = false;
            return;
        }
        m_NexoKoStandSec = m_NexoKoStandSec + timeslice;
        if (m_NexoKoStandSec < 1.0 || m_NexoKoStandLogged)
            return;
        m_NexoKoStandLogged = true;
        NexoDM_Debug.Log("player flagged unconscious with no unconscious command for 1 s: " + NexoDM_HudStateText(koVis));
    }

    protected string NexoDM_Bit(bool value)
    {
        if (value)
            return "1";
        return "0";
    }

    // Active vanilla flags, the panels they drive and the current menu, on one line.
    protected string NexoDM_HudStateText(IngameHudVisibility stateVis)
    {
        string stateText = "flags=";
        if (stateVis.IsContextFlagActive(EHudContextFlags.HUD_DISABLE))
            stateText = stateText + "HUD_DISABLE ";
        if (stateVis.IsContextFlagActive(EHudContextFlags.HUD_HIDE))
            stateText = stateText + "HUD_HIDE ";
        if (stateVis.IsContextFlagActive(EHudContextFlags.MENU_OPEN))
            stateText = stateText + "MENU_OPEN ";
        if (stateVis.IsContextFlagActive(EHudContextFlags.UNCONSCIOUS))
            stateText = stateText + "UNCONSCIOUS ";
        if (stateVis.IsContextFlagActive(EHudContextFlags.VEHICLE))
            stateText = stateText + "VEHICLE ";
        if (stateVis.IsContextFlagActive(EHudContextFlags.INVENTORY_OPEN))
            stateText = stateText + "INVENTORY_OPEN ";
        if (stateVis.IsContextFlagActive(EHudContextFlags.QUICKBAR_DISABLE))
            stateText = stateText + "QUICKBAR_DISABLE ";
        if (stateVis.IsContextFlagActive(EHudContextFlags.QUICKBAR_HIDE))
            stateText = stateText + "QUICKBAR_HIDE ";
        if (stateVis.IsContextFlagActive(EHudContextFlags.QUICKBAR_GLOBAL))
            stateText = stateText + "QUICKBAR_GLOBAL ";

        bool statePanel = false;
        if (m_HudPanelWidget && m_HudPanelWidget.IsVisible())
            statePanel = true;
        stateText = stateText + "| hud_panel=" + NexoDM_Bit(statePanel);
        stateText = stateText + " notifiers=" + NexoDM_Bit(stateVis.IsElementVisible(EHudElement.RHUD_NOTIFIERS));
        stateText = stateText + " player_panel=" + NexoDM_Bit(stateVis.IsElementVisible(EHudElement.LHUD_PLAYER));
        stateText = stateText + " quickbar=" + NexoDM_Bit(stateVis.IsElementVisible(EHudElement.QUICKBAR));

        string stateMenu = "none";
        UIManager stateUi = g_Game.GetUIManager();
        if (stateUi)
        {
            UIScriptedMenu stateTop = stateUi.GetMenu();
            if (stateTop)
            {
                stateMenu = stateTop.ClassName();
                if (!stateTop.IsVisible())
                    stateMenu = stateMenu + "(hidden)";
            }
        }
        stateText = stateText + " menu=" + stateMenu;
        return stateText;
    }

    // True when nothing should be hiding the vanilla HUD right now.
    bool NexoDM_HudShouldBeFree()
    {
        if (!g_Game)
            return false;
        // Pattern: PlayerBase.Cast(g_Game.GetPlayer()) in ingamehud.c:780.
        PlayerBase freePlayer = PlayerBase.Cast(g_Game.GetPlayer());
        if (!freePlayer)
            return false;
        if (!freePlayer.IsAlive())
            return false;
        // R2: PlayerBase.IsUnconscious() in scripts/4_world/entities/manbase/playerbase.c:3930.
        if (freePlayer.IsUnconscious())
            return false;
        Mission freeMission = g_Game.GetMission();
        if (freeMission && freeMission.IsPlayerRespawning())
            return false;
        UIManager freeUi = g_Game.GetUIManager();
        if (freeUi)
        {
            UIScriptedMenu freeMenu = freeUi.GetMenu();
            if (freeMenu && freeMenu.IsVisible())
                return false;
            // R2: UIManager.IsDialogVisible() / IsModalVisible() in scripts/3_game/tools/uimanager.c:13 / :16.
            if (freeUi.IsDialogVisible())
                return false;
            if (freeUi.IsModalVisible())
                return false;
        }
        // Same guards as NexoDM_HUD.HiddenReason: the killer cam can start before the client sees
        // its own death.
        NexoDM_KillerCam freeCam = NexoDM_KillerCam.Get();
        if (freeCam)
        {
            // CanSkip() = camera running or the plain respawn wait (EnableDeathcam = 0), NexoDM_KillerCam.c:66.
            if (freeCam.CanSkip())
                return false;
            if (freeCam.IsSuppressingDeathScreen())
                return false;
        }
        NexoDM_HUD freeHud = NexoDM_HUD.Get();
        if (freeHud && freeHud.IsCountdownActive())
            return false;
        return true;
    }

    // Vanilla only clears MENU_OPEN / QUICKBAR_DISABLE when the in-game menu
    // closes (IngameMenu.HudShow, scripts/5_mission/gui/ingamemenu.c:135-146),
    // which is how the vanilla respawn button runs. Our killer-cam respawn
    // never opens that menu, so a flag left set before death (KO ShowHudUI(false)
    // playerbase.c:3770, an LBmaster menu, inventory...) kept the vanilla HUD
    // hidden on the new character. Restore it the same way on every new
    // character. R2: IngameHud.OnPlayerLoaded() ingamehud.c:349, called for
    // the new controlled character in playerbase.c:2606.
    override void OnPlayerLoaded()
    {
        super.OnPlayerLoaded();

        if (!g_Game)
            return;

        // The vanilla hide key (missiongameplay.c:542-558) toggles HUD_HIDE on hold and
        // QUICKBAR_HIDE on tap. A hold is deliberate: HUD_HIDE stays across respawns, or the
        // hidden HUD came back seconds later on every death (#148). A tap is the easy slip next
        // to the weapon keys, so QUICKBAR_HIDE still starts shown on every new character.
        // R2: ShowQuickbarPlayer in ingamehud.c:897.
        IngameHudVisibility loadedVis = GetHudVisibility();
        if (loadedVis)
        {
            bool keyQuickbar = loadedVis.IsContextFlagActive(EHudContextFlags.QUICKBAR_HIDE);
            if (keyQuickbar)
            {
                NexoDM_Debug.Log("vanilla quickbar hide key reset on respawn; hud_hide kept=" + NexoDM_Bit(loadedVis.IsContextFlagActive(EHudContextFlags.HUD_HIDE)));
                ShowQuickbarPlayer(true);
            }
        }

        UIManager ui = g_Game.GetUIManager();
        if (ui)
        {
            UIScriptedMenu menu = ui.GetMenu();
            if (menu && menu.IsVisible())
                return;
        }
        ShowHudUI(g_Game.GetProfileOption(EDayZProfilesOptions.HUD));
        ShowQuickbarUI(g_Game.GetProfileOption(EDayZProfilesOptions.QUICKBAR));
    }

    protected bool NexoDM_IsLocalRoundParticipant()
    {
        NexoDM_HudData data = NexoDM_HudData.Get();
        if (!data)
            return false;
        if (!data.IsRoundActive())
            return false;

        // Pattern: PlayerBase.Cast(g_Game.GetPlayer()) in ingamehud.c:780.
        if (!g_Game)
            return false;
        PlayerBase player = PlayerBase.Cast(g_Game.GetPlayer());
        if (!player)
            return false;
        if (player.m_GG_Role != NexoDM_Role.PARTICIPANT)
            return false;
        return true;
    }

    protected void NexoDM_ApplyRoundHudVisibility()
    {
        if (NexoDM_IsLocalRoundParticipant())
        {
            // As in IngameHudVisibility.UpdateVisibility, check the widget itself,
            // not its ancestors. Vanilla can re-show PresencePanel even in the
            // same frame, so check every time rather than caching the first hide.
            if (m_NexoThirsty && m_NexoThirsty.IsVisible())
                m_NexoThirsty.Show(false);
            if (m_NexoHungry && m_NexoHungry.IsVisible())
                m_NexoHungry.Show(false);
            if (m_NexoTemperature && m_NexoTemperature.IsVisible())
                m_NexoTemperature.Show(false);
            if (m_NexoNotifierDivider && m_NexoNotifierDivider.IsVisible())
                m_NexoNotifierDivider.Show(false);
            if (m_NexoPresence && m_NexoPresence.IsVisible())
                m_NexoPresence.Show(false);
            m_NexoRoundHudHidden = true;
            return;
        }

        if (!m_NexoRoundHudHidden)
            return;

        // Restore once on leaving the round; afterwards vanilla/widget
        // scripts own these widgets again. PresencePanel follows the
        // vanilla LHUD rule (ingamehudvisibility.c:135-141), so it stays
        // hidden with the HUD disabled/hidden, a menu open, unconscious or in
        // a vehicle, unless the inventory is open.
        if (m_NexoThirsty)
            m_NexoThirsty.Show(true);
        if (m_NexoHungry)
            m_NexoHungry.Show(true);
        if (m_NexoTemperature)
            m_NexoTemperature.Show(true);
        if (m_NexoNotifierDivider)
            m_NexoNotifierDivider.Show(true);
        if (m_NexoPresence)
            m_NexoPresence.Show(NexoDM_VanillaPresenceVisible());
        m_NexoRoundHudHidden = false;
    }

    // Mirrors IngameHudVisibility.UpdateElement for LHUD_PRESENCE
    // (P:\scripts\5_mission\gui\ingamehudvisibility.c:135-141) through the
    // public IsContextFlagActive (:120) and HUD_HIDE_FLAGS (:43).
    protected bool NexoDM_VanillaPresenceVisible()
    {
        IngameHudVisibility vis = GetHudVisibility();
        if (!vis)
            return true;
        if (vis.IsContextFlagActive(EHudContextFlags.INVENTORY_OPEN))
            return true;
        if (vis.IsContextFlagActive(IngameHudVisibility.HUD_HIDE_FLAGS | EHudContextFlags.VEHICLE))
            return false;
        return true;
    }
}

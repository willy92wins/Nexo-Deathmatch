// Kill credit for grenades. A grenade that kills is reported as the killer object itself, lying
// on the ground with no owner, so nobody got the kill and the killfeed had no name. The server
// remembers who pulled the pin; NexoDM_RoundManager reads it when the grenade damages or kills.
modded class Grenade_Base
{
    // Server only: steam id of the player holding the grenade when the pin came out.
    protected string m_NexoDM_UnpinnerId;

    // R2: Grenade_Base.OnUnpin() in scripts/4_world/entities/itembase/grenade_base.c:188, reached
    // from ActionUnpin with the grenade in hands (actionunpin.c:44-47).
    override protected void OnUnpin()
    {
        super.OnUnpin();

        if (!g_Game || !g_Game.IsServer())
            return;
        // R2: EntityAI.GetHierarchyRootPlayer() in scripts/3_game/entities/entityai.c:877.
        PlayerBase holder = PlayerBase.Cast(GetHierarchyRootPlayer());
        if (!holder)
            return;
        string holderId = string.Empty;
        PlayerIdentity holderIdentity = holder.GetIdentity();
        if (holderIdentity)
        {
            // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
            holderId = holderIdentity.GetPlainId();
        }
        // Cached at equip; covers a holder whose identity is already gone.
        if (holderId == string.Empty)
            holderId = holder.m_GG_SteamId;
        if (holderId != string.Empty)
            m_NexoDM_UnpinnerId = holderId;
    }

    string NexoDM_GetUnpinnerId()
    {
        return m_NexoDM_UnpinnerId;
    }
}

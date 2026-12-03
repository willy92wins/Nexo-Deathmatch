// A: attribute an ExplosivesBase death/damage to the player who had it in hands. Vanilla reports
// the explosive itself as killer/source (Grenade_Base.InitiateExplosion -> Explode, and the
// grenade lands on the ground before detonating), so after the throw GetHierarchyRootPlayer() is
// null in NexoDM_RoundManager's Resolve*Player helpers. The thrower's steam id is captured when
// the item leaves the player hierarchy and read back in OnPlayerDamaged / OnPlayerKilled.
// R2: ExplosivesBase : ItemBase in scripts/4_world/entities/explosivesbase.c:19.
modded class ExplosivesBase
{
    // Server-only cache of the last player who carried the item (plain steam id, "" = unknown).
    string m_NexoDM_OwnerId;

    // R2: ExplosivesBase() in scripts/4_world/entities/explosivesbase.c:45.
    void ExplosivesBase()
    {
        m_NexoDM_OwnerId = string.Empty;
    }

    // R2: EntityAI.EEItemLocationChanged(notnull InventoryLocation,notnull InventoryLocation) in
    // scripts/3_game/entities/entityai.c:976; Grenade_Base already hooks it in
    // scripts/4_world/entities/itembase/grenade_base.c:273 to arm on release, so it runs on the
    // server when the explosive leaves the hands (newLoc parent null, oldLoc parent = the player).
    override void EEItemLocationChanged(notnull InventoryLocation oldLoc, notnull InventoryLocation newLoc)
    {
        super.EEItemLocationChanged(oldLoc, newLoc);

#ifdef SERVER
        bool ownerFound = false;

        if (newLoc.GetParent())
            ownerFound = TryAssignOwner(newLoc.GetParent());

        if (!ownerFound && oldLoc.GetParent())
            TryAssignOwner(oldLoc.GetParent());
#endif
    }

    string NexoDM_GetOwnerId()
    {
        return m_NexoDM_OwnerId;
    }

#ifdef SERVER
    // Returns true when the parent could be walked up to a player with an identity. Otherwise the
    // previous owner is kept (e.g. dropped on the ground / on a corpse / into a container).
    protected bool TryAssignOwner(EntityAI parent)
    {
        // R2: EntityAI.GetHierarchyRootPlayer() in scripts/3_game/entities/entityai.c:877.
        Man rootMan = parent.GetHierarchyRootPlayer();
        PlayerBase rootPlayer = PlayerBase.Cast(rootMan);
        if (!rootPlayer)
            return false;

        PlayerIdentity identity = rootPlayer.GetIdentity();
        if (!identity)
            return false;

        // R2: PlayerIdentity.GetPlainId() in scripts/3_game/gameplay.c:370.
        string ownerId = identity.GetPlainId();
        if (ownerId == string.Empty)
            return false;

        m_NexoDM_OwnerId = ownerId;
        return true;
    }
#endif
}

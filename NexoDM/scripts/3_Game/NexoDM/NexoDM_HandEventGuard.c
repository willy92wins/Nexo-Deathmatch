// Client crash on death (crash_2026-12-05_00-14-05.log, 00:47:15): access violation inside
// HandEventTake.CanPerformEventEx (scripts/3_game/systems/inventory/hand_events.c:240), reached from
// DayZPlayerInventory.HandleHandEvent (scripts/4_world/systems/inventory/dayzplayerinventory.c:4629)
// for the queued hand move, in the same instant the local player went from unconscious to dead.
// A hand move waits one frame in a queue and vanilla then re-validates it with a native call that
// takes the item for granted; the death anti-loot deletes the dead player's weapons at that moment,
// so the queued move can point at an item that no longer exists. These guards answer "cannot
// perform" before the native call when the item is gone, and for a take into the hands of a dead
// player on a client. The logged line tells whether a guard fired.
// DayZPlayerInventory itself is an engine class and cannot be modded, hence the event side.
class NexoDM_HandEventGuard
{
    // True when the event refers to an item that has been deleted meanwhile.
    static bool ItemGone(HandEventBase handEvent)
    {
        if (!handEvent)
            return true;

        // R2: HandEventBase.GetSrc() / GetSecondSrc() in scripts/3_game/systems/inventory/hand_events.c:80 / :81.
        // Every guarded event moves an existing item: no source location, or one with no item
        // (inventorylocation.c:57: null only for an item about to be created), is invalid.
        InventoryLocation src = handEvent.GetSrc();
        if (!src)
            return true;
        if (!src.GetItem())
            return true;

        InventoryLocation secondSrc = handEvent.GetSecondSrc();
        if (secondSrc && !secondSrc.GetItem())
            return true;

        return false;
    }

    // Swaps only: the second item must exist too (HandEventSwap.GetSecondSrc(), hand_events.c).
    static bool SecondItemGone(HandEventBase handEvent)
    {
        if (!handEvent)
            return true;

        InventoryLocation swapSrc = handEvent.GetSecondSrc();
        if (!swapSrc)
            return true;
        if (!swapSrc.GetItem())
            return true;

        return false;
    }

    // Client only: the server still moves items of a dead body (death drop), a client never
    // takes anything into dead hands.
    static bool OwnerDeadOnClient(HandEventBase handEvent)
    {
        if (!handEvent)
            return false;

        // R2: GetGame() in scripts/3_game/global/game.c; CGame.IsDedicatedServer() in scripts/3_game/global/game.c:1127.
        if (!GetGame() || GetGame().IsDedicatedServer())
            return false;

        // R2: HandEventBase.m_Player in scripts/3_game/systems/inventory/hand_events.c:42.
        if (!handEvent.m_Player)
            return true;

        return !handEvent.m_Player.IsAlive();
    }

    static void LogBlocked(string eventName, bool itemGone, bool ownerDead)
    {
        string blockedMsg = "hand move blocked before the engine ran it: " + eventName + " item_gone=";
        if (itemGone)
            blockedMsg = blockedMsg + "1";
        else
            blockedMsg = blockedMsg + "0";
        blockedMsg = blockedMsg + " owner_dead=";
        if (ownerDead)
            blockedMsg = blockedMsg + "1";
        else
            blockedMsg = blockedMsg + "0";
        NexoDM_Debug.Log(blockedMsg);
    }
}

modded class HandEventTake
{
    // R2: HandEventTake.CanPerformEventEx(InventoryValidation) in scripts/3_game/systems/inventory/hand_events.c:238.
    override bool CanPerformEventEx(InventoryValidation validation)
    {
        bool itemGone = NexoDM_HandEventGuard.ItemGone(this);
        bool ownerDead = NexoDM_HandEventGuard.OwnerDeadOnClient(this);
        // HandEventTake.GetDst() passes m_Player as notnull (hand_events.c:218), on any side.
        if (!m_Player)
            ownerDead = true;
        if (itemGone || ownerDead)
        {
            NexoDM_HandEventGuard.LogBlocked("take", itemGone, ownerDead);
            return false;
        }

        return super.CanPerformEventEx(validation);
    }
}

modded class HandEventMoveTo
{
    // R2: HandEventMoveTo.CanPerformEvent() in scripts/3_game/systems/inventory/hand_events.c:306.
    override bool CanPerformEvent()
    {
        if (NexoDM_HandEventGuard.ItemGone(this))
        {
            NexoDM_HandEventGuard.LogBlocked("move", true, false);
            return false;
        }

        return super.CanPerformEvent();
    }
}

modded class HandEventRemove
{
    // R2: HandEventRemove.CanPerformEvent() in scripts/3_game/systems/inventory/hand_events.c:371.
    override bool CanPerformEvent()
    {
        if (NexoDM_HandEventGuard.ItemGone(this))
        {
            NexoDM_HandEventGuard.LogBlocked("remove", true, false);
            return false;
        }

        return super.CanPerformEvent();
    }
}

modded class HandEventDrop
{
    // R2: HandEventDrop.CanPerformEventEx(InventoryValidation) in scripts/3_game/systems/inventory/hand_events.c:473.
    override bool CanPerformEventEx(InventoryValidation validation)
    {
        if (NexoDM_HandEventGuard.ItemGone(this))
        {
            NexoDM_HandEventGuard.LogBlocked("drop", true, false);
            return false;
        }

        return super.CanPerformEventEx(validation);
    }
}

modded class HandEventSwap
{
    // R2: HandEventSwap.CanPerformEvent() in scripts/3_game/systems/inventory/hand_events.c:664.
    override bool CanPerformEvent()
    {
        if (NexoDM_HandEventGuard.ItemGone(this) || NexoDM_HandEventGuard.SecondItemGone(this))
        {
            NexoDM_HandEventGuard.LogBlocked("swap", true, false);
            return false;
        }

        return super.CanPerformEvent();
    }
}

modded class HandEventForceSwap
{
    // R2: HandEventForceSwap.CanPerformEvent() in scripts/3_game/systems/inventory/hand_events.c:759.
    override bool CanPerformEvent()
    {
        if (NexoDM_HandEventGuard.ItemGone(this) || NexoDM_HandEventGuard.SecondItemGone(this))
        {
            NexoDM_HandEventGuard.LogBlocked("force swap", true, false);
            return false;
        }

        return super.CanPerformEvent();
    }
}

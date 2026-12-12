// Default fire mode: a firearm with full auto or burst starts on its fastest mode instead of the
// first one in its config. Order: full auto > burst (3 or more) > single > double (2 shots, Blaze /
// BK-43): a double-shot weapon starts on single, its double mode is one key press away.
// The mode index is kept by each side on its own and both advance it on the same weapon event
// (scripts/4_world/entities/firearms/weapon_base.c:300-303), so server and client pick the same
// default here, each when it creates the weapon. The player still changes it with the usual key.
modded class Weapon_Base
{
    // R2: Weapon_Base.EEInit() in scripts/4_world/entities/firearms/weapon_base.c:135.
    override void EEInit()
    {
        super.EEInit();
        NexoDM_ApplyDefaultFireMode();
    }

    void NexoDM_ApplyDefaultFireMode()
    {
        // R2: Weapon.GetMuzzleCount() use in scripts/4_world/entities/firearms/doublebarrel_base.c:333.
        int muzzleCount = GetMuzzleCount();
        int muzzleIndex = 0;
        for (muzzleIndex = 0; muzzleIndex < muzzleCount; muzzleIndex = muzzleIndex + 1)
        {
            // R2: Weapon.GetMuzzleModeCount(int) in scripts/4_world/entities/core/inherited/weapon.c:43.
            int modeCount = GetMuzzleModeCount(muzzleIndex);
            if (modeCount < 2)
                continue;

            // R2: Weapon.GetCurrentMode(int) in weapon.c:48.
            int bestMode = GetCurrentMode(muzzleIndex);
            int bestRank = 0;
            int modeIndex = 0;
            for (modeIndex = 0; modeIndex < modeCount; modeIndex = modeIndex + 1)
            {
                // The engine only describes the selected mode, so each one is selected to read it.
                // R2: Weapon.SetCurrentMode(int,int) in weapon.c:49 (vanilla use in weapon_base.c:549).
                SetCurrentMode(muzzleIndex, modeIndex);
                int modeRank = NexoDM_CurrentFireModeRank(muzzleIndex);
                if (modeRank > bestRank)
                {
                    bestRank = modeRank;
                    bestMode = modeIndex;
                }
            }
            SetCurrentMode(muzzleIndex, bestMode);
        }
    }

    // 4 full auto, 3 burst, 2 single, 1 double. A burst is told by its size first, so a burst
    // mode that also carries autoFire still ranks below full auto.
    protected int NexoDM_CurrentFireModeRank(int muzzleIndex)
    {
        // R2: Weapon.GetCurrentModeBurstSize(int) in weapon.c:46; GetCurrentModeAutoFire(int) in :47
        // (read together in scripts/4_world/entities/dayzplayerimplement.c:1164-1165).
        int burstSize = GetCurrentModeBurstSize(muzzleIndex);
        // The engine reports a double-barrel "Double" mode as burst 3, the same as a real burst
        // (measured in DayZDiag 1.30 on 2026-12-08: B95 and Izh43Shotgun read burst=3), so the class
        // tells it apart. R2: B95_base, Izh43Shotgun_Base and Derringer_Base extend DoubleBarrel_Base
        // (scripts/4_world/entities/firearms/doublebarrel_base.c:119).
        DoubleBarrel_Base doubleBarrel = DoubleBarrel_Base.Cast(this);
        if (doubleBarrel)
        {
            if (burstSize > 1)
                return 1;
        }
        if (burstSize > 2)
            return 3;
        if (burstSize == 2)
            return 1;
        if (GetCurrentModeAutoFire(muzzleIndex))
            return 4;
        return 2;
    }
}

// ============================================================================
// NexoDM - config.cpp
// Mod de GunGame para DayZ. Activado por comando de chat LBmaster "!gungame".
// Contrato de producto: ../NexoDM_dev/product-spec.md
// ----------------------------------------------------------------------------
// Declara el addon (CfgPatches::requiredAddons) y carga los 3 modulos de
// script (CfgMods: 3_Game / 4_World / 5_Mission). La logica de juego vive en
// scripts/; este archivo solo declara el addon y engancha los modulos.
// ============================================================================

class CfgPatches
{
    class NexoDM
    {
        units[] = {};
        weapons[] = {};
        requiredVersion = 0.1;
        // Verificados contra el source montado (R2):
        //   LBmaster_Core/config/config.cpp:3   -> class LBmaster_Core
        //   LBmaster_Groups/config.cpp:2        -> class LBmaster_Groups
        //   SimpleGroup/config.cpp:79-88        -> requiredAddons incluye JM_CF_Scripts
        requiredAddons[] =
        {
            "DZ_Data",
            "DZ_Scripts",
            "LBmaster_Core",
            "LBmaster_Groups",
            "JM_CF_Scripts"
        };
    };
};

// ----------------------------------------------------------------------------
// Mapa del juego - la miniatura de la votacion se aleja mas de lo que el motor
// permite por defecto: para en escala 1 y deja de dibujar caminos hacia 0.8
// (DZ/data/config.cpp:1724-1726). Medido en el juego a 1080p: las filas usan
// hasta 1.75 (2.14 con 7 u 8 mapas). MapDefaults es comun a todos los mapas del
// juego, asi que otros mapas 2D tambien pueden alejarse hasta scaleMax.
// ----------------------------------------------------------------------------
class MapDefaults
{
    ptsPerSquareFor = 2;
    ptsPerSquareRoad = 1;
    scaleMax = 2.2;
};

// ----------------------------------------------------------------------------
// CfgMods - carga de los 3 modulos de script (patron estandar mod de scripts)
// ----------------------------------------------------------------------------
class CfgMods
{
    class NexoDM
    {
        type = "mod";
        dir = "NexoDM";
        inputs = "NexoDM/inputs.xml";
        dependencies[] = { "Game", "World", "Mission" };

        class defs
        {
            class gameScriptModule
            {
                value = "";
                files[] = { "NexoDM/scripts/3_Game" };
            };
            class worldScriptModule
            {
                value = "";
                files[] = { "NexoDM/scripts/4_World" };
            };
            class missionScriptModule
            {
                value = "";
                files[] = { "NexoDM/scripts/5_Mission" };
            };
        };
    };
};

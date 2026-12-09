# Fixtures de config F2

`ok_config.json` pasa `NexoDM_Config.Validate()` en 3_Game cuando el mundo cargado es `ChernarusPlus` o `enoch`. El otro mapa solo avisa `W_CFG_MAP_OTHER_WORLD`. La existencia del preset en LBmaster no se puede ver en el JSON: la rechaza `StartGame` en 4_World.

En un mundo que no es el del mapa, `Validate` también escribe el aviso `W_CFG_MAP_OTHER_WORLD` más el nombre del mapa. Eso no es un fallo de regla. En 3_Game, `LogRule` no aplica la deduplicación de 30 s a los errores `E_CFG_*` ni a `W_CFG_MAP_OTHER_WORLD`, `W_CFG_ZONE` y `W_CFG_ZONE_SPAWN_OUTSIDE`; el resto de reglas sí se limita por identificador.

| Fixture | Regla | Clave en el log | Qué rompe |
|---|---|---|---|
| `ok_config.json` | — | — | Nada en 3_Game. |
| `invalid_E_CFG_VERSION.json` | `E_CFG_VERSION` | `version` | `version` es 2. |
| `invalid_E_CFG_ROUND.json` | `E_CFG_ROUND` | `RoundDuration` | `RoundDuration` es 0. `KillsToWin` sigue en 30. |
| `invalid_E_CFG_RESPAWN_DELAY.json` | `E_CFG_RESPAWN_DELAY` | `RespawnDelay` | `RespawnDelay` es 31 (fuera de 0..30). |
| `invalid_E_CFG_MAPS.json` | `E_CFG_MAPS` | `Maps` | Los dos `WorldName` son `sakhal`. Falla si el mundo cargado no es `sakhal`. En `sakhal` este fixture pasaría la regla de mapas. |
| `invalid_E_CFG_SPAWN.json` | `E_CFG_SPAWN` | `Points` | El primer punto de cada mapa es `no-es-xyz`. Así falla tanto en `ChernarusPlus` como en `enoch`. |
| `invalid_E_CFG_PRESET.json` | `E_CFG_PRESET` | `ClothingPreset` | `ClothingPreset` está vacío. `Loadouts` sigue con nombres. La mitad 4_World (preset inexistente en LBmaster) no tiene fixture. |
| `warn_W_CFG_ZONE.json` | `W_CFG_ZONE` y `W_CFG_ZONE_SPAWN_OUTSIDE` | `ZoneCenter Kamyshovo` y `ZoneRadius Kamyshovo < <metros>` | Avisos, no fallos: `Validate` pasa. Kamyshovo lleva `ZoneCenter` `no-es-xyz` (vuelve al centro automático) y `ZoneRadius` 10 (deja spawns fuera). Topolin lleva los valores vacíos: zona automática, sin aviso. |
| `invalid_E_CFG_MIN_PLAYERS.json` | `E_CFG_MIN_PLAYERS` | `MinPlayersToScore` | `MinPlayersToScore` es 0. El resto copia `ok_config.json`. |
| `invalid_E_CFG_ROUND_KILLS.json` | `E_CFG_ROUND` | `KillsToWin` | `KillsToWin` es 0 y `RoundDuration` sigue en 1200. |
| `invalid_E_CFG_MAX_PLAYERS_INVALID.json` | `E_CFG_MAX_PLAYERS_INVALID` | `MaxPlayers` | `MaxPlayers` es 1, por debajo de 2; no se compara con `MinPlayersToScore`. |
| `invalid_E_CFG_PRESET_LOADOUTS.json` | `E_CFG_PRESET` | `Loadouts` | `Loadouts` es una lista vacía. `ClothingPreset` no cambia. |

`ok_config.json` lleva `MinPlayersToScore` 20. No se compara con `MaxPlayers`, que ya no limita la ronda (`dev/memory/bug-ledger.md` NDM-01). El resto de fixtures inválidos también llevan 20 para no sumar `E_CFG_MIN_PLAYERS` a su regla.

Línea de log esperada, prefijo incluido: `[NexoDM][Config] <REGLA> <CLAVE>`.

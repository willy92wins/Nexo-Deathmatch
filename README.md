# Nexo-Deathmatch

Deathmatch por arenas para el servidor DayZ Nexo, basado en LFGungame.

Estado: punto de partida. `LFGungame/` es el código de LFGungame importado sin cambios; la versión 1.0 (NexoDM) se construye encima por fases, cada una en su PR.

## Dependencias
- [Community Framework](https://steamcommunity.com/sharedfiles/filedetails/?id=1559212036) (`JM_CF_Scripts`)
- LBmaster Core y LBmaster Groups (de pago, no incluidos): los loadouts se leen de los presets de LBmaster en `$profile\LBmaster\Config\Common\ItemPresets.json`.

## serverDZ.cfg
- `respawnTime = 0;`: el mod ya respawnea solo al acabar la cámara del asesino (`RespawnDelay`). La espera vanilla de `respawnTime` la aplica el motor después y no se puede cambiar desde script (`CGame.RespawnPlayer`/`CanRespawnPlayer` son nativos y la cuenta atrás llega como `RespawnEventTypeID`), así que se quita aquí.
- `disableRespawnDialog = 1;`: personaje aleatorio, sin el diálogo de elegir personaje.

## Miniatura de mapa en la votación
- Cada fila de la votación muestra el mapa del juego (el de la tecla M) centrado en la arena: el centro de todos los puntos de spawn de ese mapa, con el zoom justo para que quepan todos y un margen. No hay imágenes ni nada que configurar: una zona nueva añadida solo en `config.json` sale con su trozo de mapa sin tocar el PBO.
- El margen es fijo en el código (`NexoDM_Constants.MAP_VOTE_VIEW_*`): la caja de los spawns ×1,25, más `SpawnRadius` y 30 m por lado, con al menos 75 m de semieje. Sobre eso se aleja hasta ×1,5 (`MAP_VOTE_VIEW_ZOOM_OUT`), pero sin pasar de la escala a partir de la que el juego deja de dibujar los caminos (`MAP_VOTE_ROAD_SCALE`). Una arena tan grande que no quepa por debajo de esa escala sale entera, aunque sin caminos.
- La miniatura no se puede arrastrar ni hacer zoom, y no lleva marcadores.
- Configs de versiones anteriores con `"Image"` siguen cargando; esa clave ya no se usa.

## Comandos de admin (chat)
- `!nexodm`: arranca una ronda si no hay ninguna.
- `!nexodmstop`: termina la ronda en curso sin ganador.
- `!nexodmnext`: con una ronda en marcha la termina sin ganador y pasa a la pantalla final con la votación de mapa; en la pantalla final arranca ya la siguiente ronda en el mapa más votado.

## Estructura
- `LFGungame/`: mod (config.cpp, scripts 3_Game/4_World/5_Mission, layouts, stringtable).
- `dev/`: notas de desarrollo heredadas de LFGungame (CLAUDE.md, HANDOFF, product-spec, bug-ledger, APIs verificadas), herramientas de prueba y fixtures de config.
  `dev/examples/config.json` es un ejemplo del formato antiguo con el SteamID de admin sustituido por `CAMBIAR_STEAMID64`.

Los PBO y las firmas no se versionan (`.gitignore`).

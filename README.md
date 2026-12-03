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
- El margen es fijo en el código (`NexoDM_Constants.MAP_VOTE_VIEW_*`): la caja de los spawns ×1,25, más `SpawnRadius` y 30 m por lado, con al menos 75 m de semieje. Sobre eso se aleja ×3 (`MAP_VOTE_VIEW_ZOOM_OUT`): para ver más o menos mapa se cambia solo ese número.
- A esa distancia DayZ no dibuja los caminos ni deja alejarse más, así que `NexoDM/config.cpp` cambia tres valores de `MapDefaults` (`ptsPerSquareRoad`, `ptsPerSquareFor` y `scaleMax = 2.2`). Son comunes a todos los mapas 2D del juego: otros mapas pueden alejarse más que antes y enseñar caminos y bosque desde más lejos. Una arena mucho más grande que las de serie se queda en `scaleMax`.
- La miniatura no se puede arrastrar ni hacer zoom, y no lleva marcadores.
- Configs de versiones anteriores con `"Image"` siguen cargando; esa clave ya no se usa.

## Zona de juego (muro rojo)
- Cada mapa tiene un círculo fijo: el cliente pinta un muro rojo translúcido en su borde (paneles de 20 × 15 m, `NexoDM/data/zonewall.p3d`, solo visual) y la barrera son cajas invisibles con colisión (`NexoDM/data/zonewall_col.p3d`) que crean igual el servidor y cada cliente. Las balas no chocan con ellas. Solo como rescate, el servidor mira una vez por segundo y devuelve a 1,5 m dentro del borde a quien esté a más de 5 m fuera.
- Solo con la ronda activa. En la pantalla final y sin ronda no hay muro ni límite.
- Por defecto no hay que configurar nada: centro = centro de los spawns del mapa, radio = spawn más lejano + `SpawnRadius` + 40 m (mínimo 50 m).
- Para ajustarlo, en cada mapa de `config.json`: `"ZoneCenter": "x,y,z"` (la y se ignora) y `"ZoneRadius"` en metros. Vacío o 0 = automático. Un `ZoneCenter` mal escrito avisa `W_CFG_ZONE` y usa el automático; si queda algún spawn fuera del círculo avisa `W_CFG_ZONE_SPAWN_OUTSIDE`.
- El modelo del panel se genera con `dev/assets/zonewall/` (ver su README).

## Comandos de admin (chat)
- `!nexodm`: arranca una ronda si no hay ninguna.
- `!nexodmstop`: termina la ronda en curso sin ganador.
- `!nexodmnext`: con una ronda en marcha la termina sin ganador y pasa a la pantalla final con la votación de mapa; en la pantalla final arranca ya la siguiente ronda en el mapa más votado.

## Estructura
- `LFGungame/`: mod (config.cpp, scripts 3_Game/4_World/5_Mission, layouts, stringtable).
- `dev/`: notas de desarrollo heredadas de LFGungame (CLAUDE.md, HANDOFF, product-spec, bug-ledger, APIs verificadas), herramientas de prueba y fixtures de config.
  `dev/examples/config.json` es un ejemplo del formato antiguo con el SteamID de admin sustituido por `CAMBIAR_STEAMID64`.

Los PBO y las firmas no se versionan (`.gitignore`).

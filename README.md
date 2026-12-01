# Nexo-Deathmatch

Deathmatch por arenas para el servidor DayZ Nexo, basado en LFGungame.

Estado: punto de partida. `LFGungame/` es el código de LFGungame importado sin cambios; la versión 1.0 (NexoDM) se construye encima por fases, cada una en su PR.

## Dependencias
- [Community Framework](https://steamcommunity.com/sharedfiles/filedetails/?id=1559212036) (`JM_CF_Scripts`)
- LBmaster Core y LBmaster Groups (de pago, no incluidos): los loadouts se leen de los presets de LBmaster en `$profile\LBmaster\Config\Common\ItemPresets.json`.

## serverDZ.cfg
- `respawnTime = 0;`: el mod ya respawnea solo al acabar la cámara del asesino (`RespawnDelay`). La espera vanilla de `respawnTime` la aplica el motor después y no se puede cambiar desde script (`CGame.RespawnPlayer`/`CanRespawnPlayer` son nativos y la cuenta atrás llega como `RespawnEventTypeID`), así que se quita aquí.
- `disableRespawnDialog = 1;`: personaje aleatorio, sin el diálogo de elegir personaje.

## Imagen de mapa en la votación
- Clave opcional `"Image"` en cada entrada de `Maps` del `config.json`: ruta de una textura dentro de un PBO que carguen los clientes, sin barra inicial, p. ej. `"Image": "NexoDM/gui/maps/kamyshovo.paa"` (el archivo va en `NexoDM/gui/maps/` del mod, o en cualquier otro mod del servidor con su prefijo).
- El mod trae vistas cenitales de los cuatro mapas por defecto: `NexoDM/gui/maps/kamyshovo.paa`, `vybor.paa`, `pavlovo_militar.paa` y `grishino.paa`. Los mapas por defecto ya las usan; un `config.json` propio tiene que poner su `"Image"`.
- Formato `.paa` hecho con `ImageToPAA` de DayZ Tools, con lados potencia de dos: 256x128 con la vista 16:9 estirada a ese tamaño. Se dibuja a 80x44 en 1080p (64x36 con 7 u 8 mapas), así que recupera la proporción.
- Sin `"Image"`, o con una ruta que no existe en ningún PBO, la fila sale solo con el nombre: la miniatura queda oculta. Una ruta rota deja en el RPT del cliente `ImageWidget::LoadImageFile can't load '<ruta>'` cada vez que se abre la votación.

## Comandos de admin (chat)
- `!nexodm`: arranca una ronda si no hay ninguna.
- `!nexodmstop`: termina la ronda en curso sin ganador.
- `!nexodmnext`: con una ronda en marcha la termina sin ganador y pasa a la pantalla final con la votación de mapa; en la pantalla final arranca ya la siguiente ronda en el mapa más votado.

## Estructura
- `LFGungame/`: mod (config.cpp, scripts 3_Game/4_World/5_Mission, layouts, stringtable).
- `dev/`: notas de desarrollo heredadas de LFGungame (CLAUDE.md, HANDOFF, product-spec, bug-ledger, APIs verificadas), herramientas de prueba y fixtures de config.
  `dev/examples/config.json` es un ejemplo del formato antiguo con el SteamID de admin sustituido por `CAMBIAR_STEAMID64`.

Los PBO y las firmas no se versionan (`.gitignore`).

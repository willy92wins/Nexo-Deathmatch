# Nexo-Deathmatch

Deathmatch por arenas para el servidor DayZ Nexo, basado en LFGungame.

Estado: NexoDM se desarrolla por fases. El código actual del mod está en `NexoDM/`; partió de LFGungame.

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

## Primera ronda en un servidor de pruebas

1. Usa un perfil de pruebas separado. La primera vez que el mod carga su configuración, crea `$profile:NexoDM\config.json` si no existe. Si ya hay un archivo, guarda una copia antes de editarlo. `dev/examples/config.json` es del formato antiguo: no lo copies encima ni esperes una migración automática.
2. En `Admin`, sustituye `CAMBIAR_STEAMID64` por tu SteamID64 como texto dentro de la lista. En `ClothingPreset` y `Loadouts`, usa los nombres exactos de los presets de LBmaster que hayas configurado en `ItemPresets.json`; los nombres `CAMBIAR_*` son marcadores. Deja en `Maps` al menos una arena válida para el mundo cargado, con `WorldName` y puntos en `SpawnGroups`. Si necesitas preparar más arenas, consulta el [exportador de spawns](dev/F0-discovery.md).
3. Reinicia el servidor de pruebas para que el permiso de admin no dependa de la configuración que quedó en memoria. Entra con la cuenta del paso anterior y escribe `!nexodm` en el chat.

Si no arranca, mira el log del servidor: `E_CFG_LOAD_FAILED` indica un problema de lectura o formato; `E_CFG_MAPS`, que no hay una arena válida; `E_CFG_PRESET`, que faltan nombres válidos o que LBmaster no pudo resolverlos. Si la ronda termina pero el ranking no cambia, busca `no puntúa`: por defecto, el ranking global solo registra rondas con al menos 20 participantes contabilizados al cierre (`MinPlayersToScore`). No es un mínimo para iniciar la ronda.

## Comandos de admin (chat)
- `!nexodm`: arranca una ronda si no hay ninguna.
- `!nexodmstop`: termina la ronda en curso sin ganador.
- `!nexodmnext`: con una ronda en marcha la termina sin ganador y pasa a la pantalla final con la votación de mapa; en la pantalla final arranca ya la siguiente ronda en el mapa más votado.

## Estructura
- `NexoDM/`: mod (config.cpp, scripts 3_Game/4_World/5_Mission, layouts, stringtable, `data/` con los modelos del muro).
- `dev/`: notas de desarrollo, herramientas y datos de prueba (ejemplos de configuración y casos de prueba).
  `dev/examples/config.json` es un ejemplo del formato antiguo con el SteamID de admin sustituido por `CAMBIAR_STEAMID64`.
- `dev/tools/build.py`: empaquetador de NexoDM en Windows.

Los PBO y las firmas no se versionan (`.gitignore`).

## Comprobaciones offline y empaquetado
- Tests: `python -m unittest discover -s dev/tools` (suite de CI; no requiere DayZ).
- `dev/tools/build.py` es de Windows y usa DayZ Tools con AddonBuilder en `-packonly`: genera un PBO en una carpeta temporal, verifica su contenido y solo entonces reemplaza `build/@NexoDM/addons/NexoDM.pbo`. Si AddonBuilder no está en la ruta por defecto de Steam, apunta la variable de entorno `DAYZ_TOOLS_BIN` al directorio `Bin` que contiene `AddonBuilder\AddonBuilder.exe`.
- El empaquetado escribe salida local en `build/`; conviene hacerlo en una copia desechable del repositorio si solo se quiere comprobar que el PBO se genera.
- Para diagnosticar un entorno de pruebas de NexoDM ya preparado en Windows, ejecuta desde la raíz: `.\dev\tools\dayz-test.ps1 -Mod NexoDM -Mode offline -Mission chernarus -CheckOnly -BaseMods '@CF;@LBmaster_Core;@LBmaster_Groups'`.
  Usa los nombres exactos de los directorios instalados y la misma lista de mods prevista para la prueba. El lanzador añade `@NexoDM` por su cuenta. Si omites `-BaseMods`, comprueba `@CF;@Dabs Framework;@VPPAdminTools`, no los mods de LBmaster del ejemplo.
  La comprobación solo lee los requisitos del modo elegido, incluidos los directorios de los mods y la unión de `Mods` hacia `!Workshop`. No crea ni repara nada, no empaqueta, y no arranca ni detiene DayZ. No comprueba el contenido de los PBO ni la compatibilidad entre mods.
  `-Preflight` no es equivalente: puede preparar directorios, configuración y la unión local antes de salir.
- El lanzador de pruebas usa DayZDiag. La opción heredada `-Retail` no lanza el juego y no se puede combinar con `-CheckOnly`.
  Para una prueba retail manual y aislada, [el comprobador de versiones](dev/tools/check-retail-engine-pair.ps1) compara en solo lectura las versiones de archivo del cliente y el servidor retail que se le indiquen. No verifica qué ejecutables o mods cargará otra herramienta, ni sustituye una prueba en juego.
- Los lanzadores `dev/tools/client.bat`, `dev/tools/server.bat` y `dev/tools/offline.bat` son heredados y apuntan a `LFGungame`, no a NexoDM. No los uses para probar este mod.
- Estas comprobaciones no cubren firma, compilación nativa, arranque del juego ni despliegue.

### Arranque aislado de un PBO ya empaquetado con DayZDiag

Para comprobar solo que el candidato carga y que la misión arranca, sin tocar `!Workshop`: usa carpetas desechables para los perfiles, la misión y los mods. Guarda el SHA-256 del PBO candidato y coloca el archivo y sus dependencias en directorios `@Mod\Addons` separados. No uses la sesión de juego que ya esté abierta.

Prepara una misión mínima `smoke.ChernarusPlus` con un `init.c` que imprima un marcador único desde `void main()` y devuelva `new MissionGameplay()` desde `Mission CreateCustomMission(string path)`. Abre PowerShell en la carpeta de instalación de DayZ. Con `$perfil` y `$mision` apuntando a las rutas absolutas nuevas y `$mods` a la lista de directorios absolutos separados por punto y coma (dependencias antes del candidato):

```powershell
.\DayZDiag_x64.exe "-profiles=$perfil" "-mission=$mision" "-mod=$mods" -doLogs -window -nosplash -noPause
```

Da el arranque por verificado si el RPT confirma la carga del PBO y sus dependencias y el registro de script de esa sesión contiene el marcador, sin fallo de compilación. Esto no sustituye las pruebas multijugador, de interfaz o de lógica exclusiva del servidor.

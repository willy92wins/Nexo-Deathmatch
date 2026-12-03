# F9 · Sin pantalla de inicio, final de 20 s y votación de mapa

Pedido por Guillermo el 30-nov-2026. Base: rama de integración de PR #13 (`claude/project-thread-fctx00`).
Rama de trabajo: `claude/project-thread-va4np9`. R25: nada fuera de esta lista. R20: cada línea cambiada traza a un punto de aquí; dead code adyacente al bug-ledger.

## Decisiones (dichas a Guillermo en el hilo)

- D1. Sin cuenta atrás ni congelación al empezar la ronda: el servidor deja de enviar `COUNTDOWN` y de congelar. Se aparece y se juega.
- D2. Pantalla final = 20 s en total: tabla de la ronda 10 s y top global 10 s (tiempos actuales, no cambian), con la lista de votación visible los 20 s al lado.
- D3. Votación con ratón: al acabar la ronda se abre un menú con cursor y una fila por mapa válido (nombre + imagen opcional). Clic = voto; se puede cambiar. El jugador lo puede cerrar con Esc.
- D4. Se pueden votar todos los mapas válidos, también el que acaba de jugarse.
- D5. Recuento al arrancar la siguiente ronda (autostart o admin): gana el más votado; empate → al azar entre los empatados; sin votos → el mapa que ya eligió la rotación actual (`PickNextMapIndex`).
- D6. (Sustituida por D12.) Imagen: clave opcional `"Image"` por mapa en `config.json` (ruta dentro de un PBO cargado por el cliente, p. ej. `NexoDM/gui/maps/nuketown.edds`). Vacía o ausente → la fila sale solo con el nombre. No es regla de validación (no rechaza el config).
- D7. Máximo 8 filas en la lista; si hay más mapas válidos se muestran los 8 primeros y solo esos se pueden votar (log `W_VOTE_MAPS_TRUNCATED`).
- D8. Recuento en vivo (Guillermo, 30-nov, al elegir el mock de Neon): cada fila muestra «N votos». Al aceptar un voto, el servidor reenvía a todos los jugadores conectados el RPC `MAP_VOTE_COUNTS = 74621716` (serial, nº de opciones y un entero por opción). Diseño del menú: `dev/mocks/voto-neon.html` con la tabla y la lista centradas como conjunto, miniatura aérea desde `"Image"`, pestañas «Ronda» / «Top global» sin segundos y todos los textos por stringtable.
- D9. Comando de admin `!nexodmnext` (Guillermo, 30-nov): con la ronda `ACTIVE` la termina ya (razón `admin_next`, sin ganador, tratada como `admin_stop`), así sale la pantalla final con la votación y la siguiente ronda arranca con el autostart; en `IDLE` (pantalla final o votación) arranca ya la siguiente ronda con los votos que haya (misma ruta que `StartGame`, con el recuento de D5). Responde al admin «Siguiente mapa. / Next map.».
- D11. Reset al arrancar la ronda (Guillermo, 30-nov; sustituye a la D10, revertida): al arrancar la siguiente ronda (al acabar los 20 s de la pantalla final, en `StartGame` → `BeginRound`, nunca al empezar la pantalla final, porque un muerto no ve la votación) el servidor mata a todo participante que siga vivo, así reaparece con la vida llena, armas nuevas y los atajos por defecto (arma 1, cuchillo 2, venda 3) por la ruta normal de reaparición (`OnClientNewEvent` → nace en el spawn de la ronda → equipo de ronda). Antes de matarlo apunta su SteamID en `m_RoundResetSteamIds` y le manda el RPC de reaparición sin asesino, con retardo 0 y sin cámara; `OnPlayerKilled` consume esa muerte sin puntuarla. Criterios: (a) esa muerte no suma muertes, bajas, asistencias ni puntos, ni entra en el leaderboard; (b) no sale en el killfeed; (c) no hay cámara del asesino: reaparece al instante; (d) el log del servidor dice `round reset kill <id>` y `round reset death not scored <id>`; (e) con la ronda en marcha, una muerte normal se puntúa como siempre (la marca se borra al consumirse o al reaparecer). Fila 9.6 del test plan.

- D12. Miniaturas automáticas (Guillermo, 1-dic, F12; sustituye a D6 y a las `.paa` de F11): en cada fila, en lugar del `ImageWidget`, un `MapWidget` (el mapa del juego, como la M) de 80x44 (64x36 con 7 u 8 mapas) centrado en el centro de la caja de los puntos de spawn de esa zona, con el zoom que la abarca (semiejes ×1,25 + `SpawnRadius` + 30 m, mínimo 75 m; Guillermo lo pidió más alejado el 2-dic y otra vez el 3-dic, «la mitad de zoom», y el cliente aleja ×3, `MAP_VOTE_VIEW_ZOOM_OUT`; como por encima de escala ~0,8 el motor no dibuja los caminos y no pasa de 1, `config.cpp` cambia en `MapDefaults` `ptsPerSquareRoad`, `ptsPerSquareFor` y `scaleMax = 2.2`; `NexoDM_Constants.MAP_VOTE_VIEW_*`), sin interacción (`ignorepointer`, posición y escala reaplicadas cada frame) y sin marcadores. `MAP_VOTE_OPTIONS` lleva por opción nombre, centro x, centro z, semieje x y semieje z (metros) en vez de la ruta de imagen. El cliente ajusta la escala midiendo la proyección del propio widget (`MapToScreen` de dos puntos a 100 m), así vale a cualquier resolución. Fuera la clave `"Image"` del config y de `AddDefaultMaps` y las cuatro `NexoDM/gui/maps/*.paa` (R25: una sola ruta); un `config.json` viejo con `"Image"` sigue cargando.

## Cambios

Servidor (`NexoDM_RoundManager.c`):
1. `BeginRound`: quitar la congelación de participantes (`DisableSimulation(true)`/`SetAllowDamage(false)`), la llamada a `BroadcastCountdown` y el arranque de `m_FreezeTimer`; `m_FreezeActive` queda en false. Lo que queda sin llamador (`BroadcastCountdown`, `EndFreeze`, `ApplyFreezeToPlayer`, `SetFreezeForEntries`, cliente `StartCountdown`) → bug-ledger, no se borra.
2. `EndRound` (solo si `wasActive`): abrir votación (`m_VoteOpen = true`, vaciar `m_MapVotes`) y enviar a cada jugador conectado el RPC nuevo `MAP_VOTE_OPTIONS` con: serial, nº de opciones, y por opción nombre + imagen.
3. `OnRPC` servidor: RPC nuevo `MAP_VOTE_CAST` (cliente→servidor, int índice). Se acepta solo si `m_VoteOpen`, el remitente tiene identidad y el índice está en rango; guarda `m_MapVotes[steamId] = índice` (un voto por SteamID, el último gana).
4. Al arrancar la siguiente ronda (`StartGame`, antes de `BeginRound`): si `m_VoteOpen`, recuento con una función pura `PickVotedMapIndex(array<int> counts, int fallback)` (D5); fija `m_ActiveMapIndex`; cierra la votación y vacía los votos. `m_PreviousMapIndex` no se toca (ya lo fijó `EndRound`).

Config (`NexoDM_Config.c`): campo `string Image` en `NexoDM_MapConfig` y `NexoDM_ParsedMap`, copiado en `ParseMap`. Sin cambio de `version`.

Cliente:
5. `NexoDM_PlayerBase.OnRPC`: `MAP_VOTE_OPTIONS` → guarda opciones en `NexoDM_HudData` y abre el menú nuevo si el jugador está vivo y no hay otro menú abierto.
6. Menú nuevo `NexoDM_MapVote` (`UIScriptedMenu`, `UseMouse` true) + `gui/layouts/nexodm_mapvote.layout`, en el lado derecho para no tapar la tabla central. Estilo del HUD (menú de escape vanilla): negro plano 55 %, sin bordes, texto fino; fila elegida resaltada en negro con texto rojo (`COL_DANGER`). Título `#STR_NEXODM_VOTE_TITLE` ("Vota el próximo mapa" / "Vote next map"). Imagen con `ImageWidget.LoadImageFile(0, path)` si no está vacía. Se cierra solo a los 20 s, al llegar `HUD_ROUND` con ronda activa, o con Esc.
7. `NexoDM_HUD.UpdateEndPanels`: el menú de votación no cuenta como "otro menú" que bloquea las tablas.
8. `NexoDM_RPC`: `MAP_VOTE_OPTIONS = 74621714`, `MAP_VOTE_CAST = 74621715`. `NexoDM_MenuIDs.MAP_VOTE = 12042`. Stringtable: fila `STR_NEXODM_VOTE_TITLE` (15 columnas, es en la columna española).

## Criterios verificables (R26)

Estáticos (los corre la sesión que implementa, en el PC):
- V1. `dayz-script-validator` sobre `NexoDM/`: 0 errores y no más de los 17 avisos de base.
- V2. `python dev/tools/layer_check.py` → exit 0 (el menú y el layout viven en 4_World/5_Mission, nada de 3_Game referencia 4_World).
- V3. `python dev/tools/build.py` → exit 0 (el layout nuevo entra en el PBO). Firma con `Return0` y `DSCheckSignatures` OK.
- V4. `grep -n "BroadcastCountdown(\|DisableSimulation(true)" NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c` no tiene ninguna llamada dentro de `BeginRound`.
- V5. Stringtable: todas las filas con 15 columnas (`python -c` que cuente columnas con `csv`), incluida la nueva.
- V6. `PickVotedMapIndex` con estas entradas (traza a mano o fixture en `dev/tools/fixtures/vote/`): `[0,0,0], fb=2 → 2`; `[0,3,1], fb=0 → 1`; `[2,0,2], fb=1 → 0 o 2, nunca 1`; `[], fb=0 → 0`.
- V7. Servidor ignora `MAP_VOTE_CAST` con índice -1, con índice = nº de opciones, y con la votación cerrada (lectura del código: los tres `return` antes de guardar).

In-game (se añaden a `dev/v1-test-plan.md` como §9, para la prueba única):
- 9.1 Al empezar la ronda no aparece la cuenta atrás y se puede mover y disparar desde el primer segundo; el HUD vanilla se ve.
- 9.2 Al acabar la ronda: tabla de la ronda 10 s, top global 10 s, y la lista de mapas con cursor a la derecha los 20 s.
- 9.3 Dos clientes votan mapas distintos y luego el mismo: la siguiente ronda empieza en el votado. Nadie vota: rota como antes.
- 9.4 Un mapa con `"Image"` muestra su imagen; uno sin ella, solo el nombre.

## Para el config.json de Guillermo

Nada obligatorio. La miniatura de cada mapa sale sola de sus puntos de spawn (D12); `"Image"` ya no se usa.

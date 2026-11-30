# F9 (lógica) — Informe de cambios

Encargo: `_ENCARGO.md`. Contrato: `dev/F9-voto-mapa-plan.md` (cambios 1-5, 7, 8 + campo `Image`; el cambio 6/menú NO se hace).

## Cambios

### Punto 1 — `BeginRound` sin congelación ni cuenta atrás (D1)
`NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c`
- Eliminado el bloque `DisableSimulation(true)` / `SetAllowDamage(false)` de participantes dentro del loop de `BeginRound`.
- Eliminada la llamada `BroadcastCountdown(identity, 10)`.
- Eliminado el arranque de `m_FreezeTimer.Run(...)` (`EndFreeze`); sustituido por `m_FreezeActive = false;` explícito en `BeginRound` (:510-511).
- Se conserva `StopTimer(m_FreezeTimer)` al inicio (:467). No se borran `BroadcastCountdown`, `EndFreeze`, `ApplyFreezeToPlayer`, `SetFreezeForEntries`, `RevertFreezeIfApplied` ni el `StartCountdown` cliente (bug-ledger).
- Camino de entrada/reconexión: `ApplyFreezeToPlayer` sale temprano con `!m_FreezeActive` (:2391-2396) y `OnPlayerReconnect` descongela con `!m_FreezeActive` (:1298-1304), así que con `m_FreezeActive == false` el jugador queda libre.

### Punto 2 — Abrir votación en `EndRound` (solo `wasActive`)
`NexoDM_RoundManager.c`
- Miembros nuevos: `m_VoteOpen`, `m_VoteSerial`, `m_VoteOptionCount`, `m_MapVotes` (:64-67); inicializados en constructor (:93-96) y `m_MapVotes` en `EnsureCollections` (:3716-3717).
- `OpenMapVote()` llamada al final del bloque `if (wasActive)` de `EndRound`, junto a los demás envíos (:279).
- `OpenMapVote()` (:3142): toma `GetValidMaps()`, trunca a 8 y log `W_VOTE_MAPS_TRUNCATED` (:3163), no abre si 0 opciones, `m_VoteOpen = true`, incrementa serial, vacía votos, fija `m_VoteOptionCount`, y recorre `GetGame().GetPlayers(array<Man>)` enviando a cada jugador conectado.
- `SendMapVoteOptionsTo()` (:3200): `ScriptRPC` con `int serial`, `int count`, y por opción `string name`, `string image`; `Send(..., MAP_VOTE_OPTIONS, true, identity)` (:3227).

### Punto 3 — Recibir voto
`NexoDM_RoundManager.c`
- `void OnMapVoteCast(PlayerIdentity sender, int serial, int index)` (:322). Guards en orden con `return` antes de guardar: `CanMutateState()`, `!m_VoteOpen`, `!sender`, SteamID vacío, `serial != m_VoteSerial`, rango; luego `m_MapVotes.Set(steamId, index)` (:347).

### Punto 4 — Recuento al arrancar la ronda
`NexoDM_RoundManager.c`
- `int PickVotedMapIndex(array<int> counts, int fallback)` pura (:1531): null/vacío→fallback; máximo 0→fallback; empate→`Math.RandomInt(0, tied.Count())`.
- `ApplyMapVoteResult()` (:1568) llamada en `StartGame` justo antes de `BeginRound()` (:203). Construye `counts` a ceros, suma votos, compara `m_VoteOptionCount > validCount` → `W_VOTE_STALE` sin tocar `m_ActiveMapIndex`; si no, `m_ActiveMapIndex = PickVotedMapIndex(counts, m_ActiveMapIndex)` con log `VOTE_RESULT`; cierra con `m_VoteOpen = false; m_MapVotes.Clear(); m_VoteOptionCount = 0;` (:1620-1622). `m_PreviousMapIndex` no se toca.

### Config — campo `Image`
`NexoDM/scripts/3_Game/NexoDM/NexoDM_Config.c`
- `string Image;` en `NexoDM_MapConfig` (:18) y `NexoDM_ParsedMap` (:45).
- `ParseMap` copia `parsed.Image = mapCfg.Image;` (:521). Sin validación, sin cambio de `version`, sin tocar el config por defecto.

### Punto 5 — Cliente
`NexoDM/scripts/4_World/NexoDM/NexoDM_PlayerBase.c`
- `OnRPC`: rama `MAP_VOTE_OPTIONS` (servidor descarta, cliente `NexoDM_HandleMapVoteOptionsRPC`) (:93-101); rama `MAP_VOTE_CAST` (solo servidor, `NexoDM_HandleMapVoteCastRPC`) (:104-109).
- `NexoDM_HandleMapVoteCastRPC` (:352): guard `NexoDM_IsDedicatedServer()`, lee `serial` e `index`, llama `OnMapVoteCast`.
- `NexoDM_HandleMapVoteOptionsRPC` (:372): lee `serial`, `count` (rechaza `<0 || >8`), `count` pares `name`/`image` validando cada `Read`; guarda con `SetMapVoteOptions`.
- No se abre ningún menú.

`NexoDM/scripts/4_World/NexoDM/NexoDM_HudData.c`
- Estado: `m_MapVoteOpen`, `m_MapVoteSerial`, `m_MapVoteOpenedMs`, `m_MapVoteSelected`, `m_MapVoteNames`, `m_MapVoteImages` (:70-75); reset en constructor.
- `SetMapVoteOptions` (:601) abre, voto=-1 y sella `GetGame().GetTime()`.
- Getters `IsMapVoteOpen` (:633, 20 000 ms), `GetMapVoteCount`, `GetMapVoteName`, `GetMapVoteImage`, `GetMapVoteSelected`, `GetMapVoteSecondsLeft` (:646-690).
- `CastMapVote` (:692): valida abierta/rango, guarda índice y envía `MAP_VOTE_CAST` con `ScriptRPC` (`serial`, `index`) al jugador local con `null` como identidad (:719).
- `CloseMapVote` (:723); `SetRound` cierra la votación si llega con ronda activa (:276).

### Punto 7 — `UpdateEndPanels`
`NexoDM/scripts/4_World/NexoDM/NexoDM_HUD.c`
- `if (ui && ui.GetMenu() && ui.GetMenu().GetID() != NexoDM_MenuIDs.MAP_VOTE) blocked = true;` (:1059). El menú de votación ya no bloquea las tablas.

### Punto 8 — Constantes y stringtable
- `NexoDM/scripts/3_Game/NexoDM/NexoDM_RPC.c`: `MAP_VOTE_OPTIONS = 74621714`, `MAP_VOTE_CAST = 74621715` (:14-15, con coma en el anterior).
- `NexoDM/scripts/3_Game/NexoDM/NexoDM_MenuIDs.c`: `static const int MAP_VOTE = 12042;` (:4).
- `NexoDM/stringtable.csv`: fila `STR_NEXODM_VOTE_TITLE`, 15 columnas; `spanish` (columna 10) = `Vota el próximo mapa`, resto `Vote next map`. Fichero con finales LF, conservado.

## Firmas vanilla verificadas

Verificadas por uso previo citado en el propio repo (no se pudo leer `P:\scripts`):
- `Math.RandomInt(int,int)` max-exclusive — `NexoDM_RoundManager.c:1476` (comentario R2 a `scripts/1_core/proto/enmath.c:38`), usado en `PickVotedMapIndex`.
- `ScriptRPC.Send(Object,int,bool,PlayerIdentity)` — `NexoDM_RoundManager.c:1461` (R2 a `scripts/3_game/gameplay.c:117`).
- `Serializer.Write/Read(void)` — `NexoDM_RoundManager.c:1442`, `NexoDM_PlayerBase.c:346` (R2 a `serializer.c:57/58`).
- `map.Set(TKey,TValue)` — `NexoDM_RoundManager.c:3566` (R2 a `enscript.c:883`).
- `DayZGame.GetPlayers(out array<Man>)` — `NexoDM_RoundManager.c:3311` (R2 a `game.c:947`).
- `PlayerIdentity.GetPlainId()` — `NexoDM_RoundManager.c:536` (R2 a `gameplay.c:370`).
- `DayZGame.GetTime()` — `NexoDM_RoundManager.c:589` (R2 a `game.c:1510`).
- `CGame.GetPlayer()` — `NexoDM_Scoreboard.c:200` (R2 a `game.c:1090`).
- `DayZGame.IsDedicatedServer()` — `NexoDM_RoundManager.c:109` (R2 a `game.c:1127`).

## LO QUE NO PUDE VERIFICAR

- **`UIScriptedMenu.GetID()`**: no aparece en ningún uso dentro de este repo (`grep '\.GetID\(\)'` → 0) y no tengo acceso a `P:\scripts`. El punto 7 lo pide explícitamente; se implementó asumiendo la firma vanilla `UIScriptedMenu.GetID(): int` y que `UIManager.GetMenu()` devuelve `UIScriptedMenu` (sin `Cast`). A confirmar por el validador/build.
- No compilado.
- No probado en juego.
- Recuento de votos, RPCs y expiración de 20 s no ejecutados (solo lectura de código); V6/V7 no corridos.
- Scripttable: comprobación de 15 columnas no ejecutada con `csv` (solo inspección visual de la fila).

GATE NO CORRIDO: sin shell

## Recepción (orquestador, 2026-11-30)

- `UIScriptedMenu.GetID()` verificado en vanilla: `scripts/3_game/tools/uiscriptedmenu.c:151` (override de `UIMenuPanel.GetID()`, `:54`); `UIManager.GetMenu()` devuelve `UIScriptedMenu` (`scripts/3_game/tools/uimanager.c:59`).
- Corregido por el orquestador: la rama `MAP_VOTE_OPTIONS` de `NexoDM_PlayerBase.OnRPC` usaba `#ifdef SERVER ... #else`, que añadía un aviso al validador (18 frente a 17 de base). El handler ya está compilado fuera en servidor, así que la rama llama al handler sin `#else`.
- V1: validador con `--vanilla-root P:\scripts` y LBmaster como `--external-scripts`: 0 errores, 17 avisos (los mismos 17 de HEAD `a72c9c9`), sin reglas saltadas. V2: `layer_check.py` exit 0. V3: `build.py` exit 0 (25 ficheros), firma `Return0` y `DSCheckSignatures` OK. V4: ninguna llamada a `BroadcastCountdown(`/`DisableSimulation(true)` dentro de `BeginRound`. V5: 32 filas de 15 columnas. V6 y V7: por lectura (tres `return` antes de guardar en `OnMapVoteCast`; `PickVotedMapIndex` cumple las cuatro entradas del plan).
- Revisión de Sol (`gpt-6.2-sol`, solo lectura): sin P0/P1. P2: votos tras recargar un `config.json` reordenado, admisión de votos pasados los 20 s en el servidor, cierre temprano con autostart de menos de 20 s, estado de la votación que sobrevive a un cambio de misión, barrido diferido de armas al repetir arena. P3: `CastMapVote` cambia la selección local antes de comprobar el jugador; 9.3 puede dar un falso positivo si cambia el orden de mapas.

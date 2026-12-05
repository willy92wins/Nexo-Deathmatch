# F9 fase 2 — Informe de implementación

> Puntos 1-6 del `_ENCARGO2.md` ejecutados en fuente. **No compilado y no probado en juego**:
> esta sesión no tiene shell, git ni red.
>
> **GATE NO CORRIDO: sin shell**

## 0. Resumen

| Punto | Estado | Artefacto principal |
|---|---|---|
| 1. Menú de votación | hecho (sin verificar en juego) | `NexoDM_MapVote.c` + `nexodm_mapvote.layout` |
| 2. Recuento en vivo | hecho (sin verificar en juego) | `NexoDM_RPC.MAP_VOTE_COUNTS` + broadcast |
| 3. Pestañas y centrado | hecho (sin verificar en juego) | `EndTabs` en `nexodm_hud.layout` + `NexoDM_HUD.c` |
| 4. Stringtable | hecho | 5 claves nuevas |
| 5. Arreglos fase 1 | hecho | ventana 20 s, deadline, `ClearMapVote` |
| 6. `!nexodmnext` | hecho | `NexoDM_ChatHandler.c` |

`RoundSub` **ya cumplía** el margen derecho y NO se tocó: `0.64 + 0.3381 = 0.9781` sobre 640 px
= 626 px, 14 px de holgura (`NexoDM/gui/layouts/nexodm_hud.layout:1319-1321`). Igual el borde de
`RoundAssistsHead` (`0.8219 + 0.1563 = 0.9782`, `nexodm_hud.layout:1383-1385`).

## 1. Menú de votación

### Layout nuevo
`NexoDM/gui/layouts/nexodm_mapvote.layout` (622 líneas).

- Raíz `MapVoteRoot` transparente a pantalla completa (`:1-8`).
- Panel `MapVoteGroup` en `0.56875 0.05`, tamaño `0.23958 0.54815`
  = 460 x 592 px, alineado con `RoundGroup` (`:10-17`).
- Fondo `MapVoteBg` `0 0 0 0.55` (`:19-28`), título `#STR_NEXODM_VOTE_TITLE` (`:29-44`),
  temporizador (`:45-60`), barra pista/relleno (`:61-80`).
- 8 filas `ButtonWidgetClass MapVoteBtn0..7` con hijos bg / miniatura / nombre / votos.
  Filas a `y = 0.133446 + i*0.101351`; la fila 8 termina justo en `0.9375`, donde empieza el
  footer (`:81-592`, footer `:593-618`).
- Claves de texto baked en el layout y además forzadas por script con `TranslateString`
  (defensivo: en menús el baked resuelve, pero así no se depende de ello).

### Script nuevo
`NexoDM/scripts/5_Mission/NexoDM/NexoDM_MapVote.c` (380 líneas).

- `class NexoDM_MapVote extends UIScriptedMenu` (`:5`).
- `UseMouse() -> true` y `UseKeyboard() -> false`, patrón del Scoreboard (`:44-52`).
- `Init()` (`:54`): `GetWorkspace()` → `CreateWidgets("NexoDM/gui/layouts/nexodm_mapvote.layout")`,
  `SetID(NexoDM_MenuIDs.MAP_VOTE)`, localiza título/hint, cachea timer/barra/8 filas y llama
  `RefreshContent()` (`:54-113`).
- `Update()` (`:115`): `super`, poll de Esc con `GetUApi().GetInputByID(UAUIMenu/UAUIBack).LocalPress()`,
  cierre si `!data.IsMapVoteOpen()` y refresco (`:115-147`).
- `OnKeyDown()` cierra con `KC_ESCAPE` (`:155-164`); `OnClick()` vota (`:166-178`);
  `OnMouseEnter/Leave` mueven el hover (`:180-196`).
- `RefreshContent()` (`:219`): segundos = `GetMapVoteSecondsLeft()`; barra = `left/20`;
  `RefreshRows()`.
- `RefreshRows()` (`:242`): `Show(index < count)`, nombre, `FormatVotes`, miniatura, color
  fondo (`0 0 0 0` / hover `ARGB(184)` = 0.72 / votada `ARGB(230)` = 0.90) y color de texto
  (`NexoDM_UIConst.COL_TEXT/MUTED/DANGER`).
- `UpdateRowImage()` (`:309`): `LoadImageFile(0, path)` una vez por ruta; si falla o está vacía,
  `Show(false)` y el nombre vuelve al margen izquierdo (`0.034783`).
- `FormatVotes()` (`:368`): `"1 voto"` / `"N votos"` con `Widget.TranslateString`.
- Cierre: `Close()` desde `Update` (ventana/round terminado o Esc) y desde `OnKeyDown`/`OnHide`.

### Apertura
`NexoDM_HandleMapVoteOptionsRPC` (`NexoDM/scripts/4_World/NexoDM/NexoDM_PlayerBase.c:374-428`)
abre el menú tras `SetMapVoteOptions`, solo si hay jugador vivo y no hay otro menú:
`menuUi.EnterScriptedMenu(NexoDM_MenuIDs.MAP_VOTE, null)` (`:426`).
`MissionGameplay.CreateScriptedMenu` devuelve `new NexoDM_MapVote()` para ese id
(`NexoDM/scripts/5_Mission/NexoDM/NexoDM_MissionGameplay.c:214-230`).

## 2. Recuento en vivo

- RPC nuevo: `MAP_VOTE_COUNTS = 74621716`
  (`NexoDM/scripts/3_Game/NexoDM/NexoDM_RPC.c:16`).
- Servidor, tras voto aceptado: `OnMapVoteCast` llama `BroadcastMapVoteCounts()`
  (`NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c:358`).
- Payload: `serial`, `count` (opciones) y `count` enteros de votos
  (`NexoDM_RoundManager.c:3259-3304`), calculados con `BuildMapVoteCounts()` (`:1580-1599`),
  que es la misma cuenta que usa `ApplyMapVoteResult()` (`:1603-1648`).
- Cliente:
  - `NexoDM_HudData` guarda `m_MapVoteCounts` (`NexoDM/scripts/4_World/NexoDM/NexoDM_HudData.c:76`),
    expone `SetMapVoteCounts()` (`:701-711`), `GetMapVoteVotes()` (`:691-698`) y
    `GetMapVoteSerial()` (`:685-688`). `SetMapVoteOptions` resetea el recuento a 0
    (`:612-632`).
  - `PlayerBase` valida serial y `count` contra la lista local antes de aplicar
    (`NexoDM_PlayerBase.c:430-465`, rechaza negativos).
  - El menú repinta `N votos` cada frame (`NexoDM_MapVote.c:272-274`).

## 3. Pestañas y centrado

### Layout
`EndTabs` insertado antes de `RoundGroup`
(`NexoDM/gui/layouts/nexodm_hud.layout:1199-1283`): `position 0.3333 0.0204`,
`size 0.3333 0.0296` (= 32 px de alto), con `EndTabRound` y `EndTabGlobal` (mitad y mitad,
`:1208-1281`) y textos `#STR_NEXODM_END_TAB_ROUND/GLOBAL`.

### HUD
`NexoDM/scripts/4_World/NexoDM/NexoDM_HUD.c`:

- Campos `m_EndTabs`, `m_EndTabRoundBg/Text`, `m_EndTabGlobalBg/Text` (`:63-68`).
- Constantes `END_TABS_HEIGHT_FRAC = 0.02963`, `END_TABS_X_NORMAL = 0.3333`,
  `END_TABS_X_VOTE = 0.19167` (`:93-95`).
- Cache en `CacheWidgets` + textos por `TranslateString` (`:528-539`). **Motivo:** los widgets
  del HUD vienen de `workspace.CreateWidgets`, donde un `#STR_` baked no resuelve
  (`dev/memory/verified-apis.md:346-351`).
- `UpdateEndTabs()` (`:1179-1213`) se llama al final de `UpdateEndPanels` (`:1173`):
  - muestra las pestañas si se ve `RoundGroup` o `GlobalTopGroup`; si no, `Show(false)`;
  - `y = y del grupo visible - 0.02963` (32 px), usando `GetPos` (`:1206-1210`);
  - `ApplyEndTabState(showRound)` marca activa la pestaña de la fase visible
    (`:1228-1259`).
- `PositionGroupX()` (`:1215-1226`) mueve `RoundGroup` y `GlobalTopGroup` a `0.19167` durante
  el voto y a `0.3333` fuera; evita `SetPos` si ya están en destino.
- Excepción necesaria: `UpdateEndPanels` ya no considera "bloqueado" el menú `MAP_VOTE`
  (`:1085`); si no, el menú de voto (transparente) ocultaría las tablas.
- `Destroy()` limpia las referencias (`:211`).

Resultado del centrado: tabla 640 px + hueco 84 px + lista 460 px = 1184 px, `x` de tabla
`0.19167` (= 368 px) y lista `0.56875` (= 1092 px); el conjunto queda centrado en 1920 px.

## 4. Stringtable

`NexoDM/stringtable.csv`, 5 filas nuevas tras `STR_NEXODM_VOTE_TITLE`, 15 columnas cada una
(columna 10 = español):

- `STR_NEXODM_VOTE_VOTE` (`:33`)
- `STR_NEXODM_VOTE_VOTES` (`:34`)
- `STR_NEXODM_VOTE_ESC` (`:35`)
- `STR_NEXODM_END_TAB_ROUND` (`:36`)
- `STR_NEXODM_END_TAB_GLOBAL` (`:37`)

## 5. Arreglos de revisión fase 1

1. **Ventana única:** `MAP_VOTE_WINDOW_MS = 20000`
   (`NexoDM/scripts/3_Game/NexoDM/NexoDM_Constants.c:46-48`). El HUD la usa en
   `IsMapVoteOpen` (`NexoDM_HudData.c:652`) y `GetMapVoteSecondsLeft` (`:723`).
2. **Deadline servidor:** `m_VoteOpenedMs` se fija en `OpenMapVote`
   (`NexoDM_RoundManager.c:3206`) y `OnMapVoteCast` rechaza votos con
   `nowMs - m_VoteOpenedMs > MAP_VOTE_WINDOW_MS` (`:347-353`).
3. **`elapsed < 0`:** `IsMapVoteOpen` devuelve `false` (`NexoDM_HudData.c:649-651`).
4. **`ClearMapVote()`** (`NexoDM_HudData.c:770-782`): cierra, resetea serial/opened/selected y
   vacía nombres/imágenes/recuento. Se llama en `MissionGameplay.OnMissionFinish` tras
   `Reset()` (que también corre en respawn y no debe cortar el voto,
   `NexoDM_MissionGameplay.c:36-45`).
5. **`CastMapVote`:** ahora valida juego y jugador antes de fijar `m_MapVoteSelected`
   (`NexoDM_HudData.c:729-758`), así un voto que no se puede enviar no queda marcado.

## 6. Comando `!nexodmnext`

- Constantes: `CHAT_CMD_NEXT = "nexodmnext"` y `MSG_ROUND_NEXT`
  (`NexoDM_Constants.c:111`, `:116`).
- `NexoDM_IsCommand` incluye el comando (`NexoDM_ChatHandler.c:122-134`); como
  `ChatCommandExists`/`HasPermission` pasan por ahí, queda registrado y restringido a admins.
- `OnChatCommand` (`:88-119`):
  - `ACTIVE` → `EndRound("admin_next", "")` + `MSG_ROUND_NEXT`;
  - `IDLE` → `StartGame()` y confirma/rechaza como `nexodm`;
  - otro estado → log `"next ignored: round ending"`.
- `admin_next` se trata como `admin_stop` en `AnnounceWinner`
  (`NexoDM_RoundManager.c:1384-1390`) y en `BroadcastRoundResult` (`:3306-3321`): no inventa
  ganador.

## Firmas vanilla usadas

| API | path:line | Uso |
|---|---|---|
| `UIScriptedMenu.UseMouse/UseKeyboard` | `scripts/3_game/tools/uiscriptedmenu.c:33/41` | mouse sí, teclado no |
| `UIScriptedMenu.Init` | `scripts/3_game/tools/uiscriptedmenu.c:163` | construir menú |
| `UIScriptedMenu.Update` | `scripts/3_game/tools/uiscriptedmenu.c:195` | poll ventana/Esc |
| `UIScriptedMenu.OnHide` | `scripts/3_game/tools/uiscriptedmenu.c:184` | limpiar hover |
| `UIScriptedMenu.OnKeyDown` | `scripts/3_game/tools/uiscriptedmenu.c:433` | Esc |
| `UIScriptedMenu.OnClick` | `scripts/3_game/tools/uiscriptedmenu.c:238` | voto |
| `UIScriptedMenu.OnMouseEnter/Leave` | `scripts/3_game/tools/uiscriptedmenu.c:343/358` | hover |
| `UIManager.EnterScriptedMenu(int,UIMenuPanel)` | `scripts/3_game/tools/uimanager.c:4` | abrir menú |
| `UIManager.GetMenu()` | `scripts/3_game/tools/uimanager.c:59` | no abrir si hay otro |
| `MissionBase.CreateScriptedMenu(int)` | `scripts/5_mission/mission/missionbase.c:185` | registrar id |
| `WorkspaceWidget.CreateWidgets(string,Widget,bool)` | `scripts/1_core/proto/enwidgets.c:181` | cargar layout |
| `Widget.FindAnyWidget(string)` | `scripts/1_core/proto/enwidgets.c:169` | cachear widgets |
| `Widget.GetPos/SetPos` | `scripts/1_core/proto/enwidgets.c:151/140` | centrado/pestañas |
| `Widget.GetSize/SetSize` | `scripts/1_core/proto/enwidgets.c:152/141` | barra y nombre |
| `Widget.SetColor(int)` | `scripts/1_core/proto/enwidgets.c:144` | estados |
| `Widget.GetParent()` | `scripts/1_core/proto/enwidgets.c:158` | subir de hijo a botón |
| `ImageWidget.LoadImageFile(int,string,bool)` | `scripts/1_core/proto/enwidgets.c:257` | miniatura |
| `ImageWidget.SetImage(int)` | `scripts/1_core/proto/enwidgets.c:267` | miniatura |
| `Widget.TranslateString(string)` | `scripts/1_core/proto/enwidgets.c:112` | localización runtime |
| `Array.Insert/Get/Set/Clear/Count` | `scripts/1_core/proto/enscript.c` | recuentos |
| `Serializer.Write/Read` | `scripts/1_core/proto/serializer.c:57/58` | RPC |
| `ScriptRPC.Send` | `scripts/3_game/gameplay.c:117` | RPC |
| `CGame.GetPlayer()` | `scripts/3_game/global/game.c:1090` | jugador local |
| `CGame.GetTime()` | `scripts/3_game/global/game.c:1510` | ventana/serial |
| `CGame.GetPlayers(out array<Man>)` | `scripts/3_game/global/game.c:947` | broadcast |
| `CGame.GetUIManager()` | `scripts/3_game/global/game.c` (uso repo `NexoDM_HUD.c:583`) | abrir menú |
| `GetUApi()/GetInputByID(UAUIBack)` | `scripts/3_game/inputapi/uainput.c:239`; uso `missiongameplay.c:677` | Esc |
| `KeyCode.KC_ESCAPE` | uso repo `NexoDM_Scoreboard.c:100` | Esc |
| `PlayerIdentity.GetPlainId()` | `scripts/3_game/gameplay.c:370` | clave de voto |

Citas de `uiscriptedmenu.c`/`uimanager.c`/`enwidgets.c` tomadas de la verificación de fase 1 y
de los comentarios R2 del repo; **esta sesión no releyó el árbol vanilla** (sin shell).

## Decisiones

1. **`UseKeyboard()` false, como el Scoreboard.** Con el teclado sin capturar no está garantizado
   que llegue `OnKeyDown` (el Scoreboard no depende de él), así que Esc se implementa de dos
   formas: `OnKeyDown` (por si el motor lo entrega) y poll `UAUIMenu/UAUIBack.LocalPress()` en
   `Update` (la que cubre el caso normal). Cerrar con Esc al terminar la ronda no necesita input.
2. **Panel de 460 x 592 fijo (8 filas).** El mock crece con el número de mapas; se dejó fijo
   para respetar la convención proporcional del HUD y no depender de un `SetSize` en runtime
   que no se puede probar aquí. Las filas sin opción se ocultan; el footer queda al pie.
3. **`GetMapVoteSerial()` añadido.** La firma exigida `SetMapVoteCounts(array<int>)` no lleva
   serial, así que el handler necesita un getter para validar el recuento contra la lista actual.
4. **`BuildMapVoteCounts()` extraído.** `ApplyMapVoteResult` y `BroadcastMapVoteCounts` cuentan
   con el mismo código (una sola fuente de verdad); el comportamiento del resultado no cambia.
5. **Excepción del HUD para `MAP_VOTE`.** `UpdateEndPanels` sigue considerando bloqueantes los
   demás menús, pero no el de voto: el menú es transparente y debe convivir con la tabla y las
   pestañas.
6. **`admin_next` = `admin_stop` para el ganador.** `!nexodmnext` corta la ronda pero no inventa
   ganador ni anuncia uno vacío.
7. **Miniaturas:** ruta tal cual viene del config; `LoadImageFile` la resuelve. No se reescribe
   ni se añade extensión. Si falla, se oculta la miniatura y el nombre usa el margen izquierdo.
8. **Recuento fire-and-forget.** `MAP_VOTE_COUNTS` no lleva ack; si se pierde un paquete, el
   siguiente voto (o el cierre de ventana) vuelve a mandar el estado completo, así que converge.

## Archivos tocados

- `NexoDM/scripts/3_Game/NexoDM/NexoDM_Constants.c` — ventana, mensaje y comando.
- `NexoDM/scripts/3_Game/NexoDM/NexoDM_RPC.c` — `MAP_VOTE_COUNTS`.
- `NexoDM/scripts/4_World/NexoDM/NexoDM_HudData.c` — recuento, serial, `ClearMapVote`.
- `NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c` — deadline, broadcast, `admin_next`.
- `NexoDM/scripts/4_World/NexoDM/NexoDM_PlayerBase.c` — handler de recuento, auto-open.
- `NexoDM/scripts/4_World/NexoDM/NexoDM_HUD.c` — `EndTabs`, centrado, textos runtime.
- `NexoDM/scripts/5_Mission/NexoDM/NexoDM_MissionGameplay.c` — `ClearMapVote`, id de menú.
- `NexoDM/scripts/5_Mission/NexoDM/NexoDM_ChatHandler.c` — `!nexodmnext`.
- `NexoDM/scripts/5_Mission/NexoDM/NexoDM_MapVote.c` — **nuevo** menú.
- `NexoDM/gui/layouts/nexodm_mapvote.layout` — **nuevo** layout.
- `NexoDM/gui/layouts/nexodm_hud.layout` — bloque `EndTabs`.
- `NexoDM/stringtable.csv` — 5 claves.
- `dev/F9-MENU-REPORT.md` — este informe.

## LO QUE NO PUDE VERIFICAR

- **No compilado**: no hay build/Enforce compiler en esta sesión. No puedo confirmar que el
  script y los dos layouts parseen.
- **No probado en juego**: no puedo confirmar (a) que `ButtonWidget` con hijos renderice y
  reciba click/hover, (b) que `LoadImageFile` resuelva las rutas del config, (c) que
  `GetPos`/`SetPos` se comporten en unidades proporcionales (se infiere del patrón
  `m_ClockMarkLead` en `NexoDM_HUD.c`), (d) que el poll de `UAUIMenu/UAUIBack` cierre el menú, ni
  (e) que `ui.GetMenu().GetID()` devuelva `12042`.
- **No re-leído el árbol vanilla** esta sesión: las firmas de `uiscriptedmenu.c` /
  `enwidgets.c` / `uimanager.c` vienen de fase 1 y de los comentarios R2 del repo.
- **No verificado el recuento en multijugador real** (pérdida de paquetes, orden de RPC,
  jugador que se desconecta durante el voto).
- **No verificado que el HUD y el menú coexistan** visualmente: la excepción de
  `UpdateEndPanels` está razonada, pero no vista en pantalla.
- **Rellenos con `ImageWidget` + `SetColor` sin textura** (fondo del panel, filas, barra): es el
  mismo patrón del HUD existente, pero no lo vi pintar en esta sesión. En otro proyecto del
  mismo autor hay una nota de que un `ImageWidget` sin `LoadImageFile("#(argb,...)")` no
  rellena color. Si aquí tampoco pinta, es cosmético: clics, nombres y votos siguen funcionando.

**GATE NO CORRIDO: sin shell**

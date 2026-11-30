# F9 · D10 — Conservar asignaciones de la quickbar al reequipar

Implementado en `NexoDM/scripts/4_World/NexoDM/NexoDM_RoundManager.c`. Sin shell: no compilado ni ejecutado.

## Cambios

| `path:line` | Qué |
| --- | --- |
| `NexoDM_RoundManager.c:60-63` | Miembro `m_QuickBarAssignments`: `map<string, ref map<string, int>>` (SteamID → clave → índice). |
| `NexoDM_RoundManager.c:94` | Inicialización en el constructor. |
| `NexoDM_RoundManager.c:4091-4092` | Inicialización defensiva en `EnsureCollections`. |
| `NexoDM_RoundManager.c:719-721` | En `OnPlayerKilled`, guarda el layout del cadáver (`victim`) con `victimId` antes del `ScheduleCorpseAntiLoot` (`:811`) y de cualquier borrado. |
| `NexoDM_RoundManager.c:2215-2221` | En `EquipPlayer`, guarda el layout justo antes de `WipeInventory` (`:2223`). |
| `NexoDM_RoundManager.c:2238-2241` | Encola `GG_RestoreQuickBarAssignments` después de `GG_GiveKnifeAndBandage` (misma cola/categoría, delay 0). |
| `NexoDM_RoundManager.c:1247-1253` | `GG_ReadyWeapon`: el arma usa el índice guardado de `"#weapon"` o el 0 por defecto. |
| `NexoDM_RoundManager.c:2282-2291` | `GG_GiveKnifeAndBandage`: el cuchillo usa el índice guardado de su `GetType()` o el 1. |
| `NexoDM_RoundManager.c:2304-2312` | `GG_GiveKnifeAndBandage`: la venda usa el índice guardado de su `GetType()` o el 2. |
| `NexoDM_RoundManager.c:2316-2363` | `SaveQuickBarAssignments`: recorre `0..GetQuickBarSize()-1`, lee `GetQuickBarEntity(i)`, mapea armas a `"#weapon"` y el resto a `GetType()`; primera aparición gana; no guarda si la quickbar está vacía. |
| `NexoDM_RoundManager.c:2365-2375` | `GetQuickBarAssignments`: lectura por SteamID. |
| `NexoDM_RoundManager.c:2377-2395` | `QuickBarSlotClaimedByOther`: detecta si otro objeto con slot guardado ya reclama un índice. |
| `NexoDM_RoundManager.c:2397-2435` | `GG_ResolveQuickBarIndex`: índice guardado si es válido (`< GetQuickBarSize()`), si no el default solo cuando ningún otro guardado lo reclama; `-1` = no asignar. |
| `NexoDM_RoundManager.c:2437-2500` | `GG_RestoreQuickBarAssignments`: recorre el inventario con `EnumerateInventory(InventoryTraversalType.PREORDER, items)` y asigna los objetos con clave guardada (uno por clave); omite armas (las lleva `GG_ReadyWeapon`). |
| `NexoDM_RoundManager.c:3079-3082` | Limpieza en `OnParticipantDisconnected`: borra la entrada del SteamID antes de los guards de estado. |

Citas R2 usadas en el código nuevo: `PlayerBase.GetQuickBarSize()` `playerbase.c:2394`, `GetQuickBarEntity(int)` `:2399`, `SetQuickBarEntityShortcut(EntityAI,int,bool)` `:2411`. Las citas existentes a `playerbase.c:2232` se dejaron intactas (R20).

## Decisiones

- **Persistencia entre rondas:** `m_QuickBarAssignments` NO se limpia en `ResetStats`/`ReturnToIdle`; su objetivo es sobrevivir al cambio de mapa/ronda. Solo se borra al desconectar el SteamID.
- **No sobrescribir con vacío:** tanto en `EquipPlayer` como en `OnPlayerKilled` se construye primero un mapa temporal y solo se hace `Set` si tiene al menos una entrada, de modo que un personaje recién nacido no borra el layout guardado al morir/equipar.
- **Clave del arma:** `Weapon_Base.Cast(e)` no nulo → `"#weapon"`, porque el modelo cambia cada ronda; el resto `e.GetType()`. Si la misma clave sale en varios slots, se conserva la primera.
- **Slots por defecto (0/1/2):** se resuelven contra TODAS las claves guardadas. Si otro objeto guardado reclama el índice por defecto, el arma/cuchillo/venda se deja sin asignar (`-1`), no se mueve otro objeto.
- **Orden del paso de restauración:** se encola último. La lógica es además independiente del orden exacto: solo escribe claves guardadas, omite armas, y los defaults ya se resolvieron contra todas las claves guardadas; cuchillo/venda pueden escribirse dos veces con el mismo índice (idempotente esperado).
- **Fallo al matar/equipar sin identidad:** en `OnPlayerKilled` se usa `victimId` (identidad viva o `victim.m_GG_SteamId` de respaldo); si queda vacío, el guardado es no-op. En `EquipPlayer` se usa `player.GetIdentity()`; sin identidad no se guarda (caso normal: personaje nuevo con quickbar vacía).
- **Limpieza:** el fichero no tenía un borrado de cachés por SteamID al desconectar distinto de este punto; se usa `OnParticipantDisconnected` (`NexoDM_PlayerBase.c:274` llama aquí desde `OnDisconnect`).

## LO QUE NO PUDE VERIFICAR

- No compilado (sin shell).
- No probado en juego.
- GATE NO CORRIDO: sin shell.
- **Orden FIFO de `CallLater` con el mismo delay/categoría:** no hay fuente vanilla montada en este entorno, así que no lo verifiqué contra vanilla. El diseño no depende de ello para la corrección (ver Decisiones), pero el encolado va después por si el orden es FIFO.
- **Soporte del genérico anidado `map<string, ref map<string, int>>`:** no hay compilador disponible; sigue el patrón de genéricos `ref` anidados ya usado en el repo (`array<ref ...>`), pero no está verificado por compilación.
- **Estado de la quickbar del servidor en el instante de `OnPlayerKilled`:** se asume que `GetQuickBarEntity(i)` sigue devolviendo los objetos del cadáver antes del anti-loot (el encargo lo da por R2 vía `QuickBarBase.OnSetEntityRequest`); no lo probé en runtime.
- **Doble escritura cuchillo/venda:** el callback de restauración puede volver a escribir el mismo índice que ya fijó `GG_GiveKnifeAndBandage`; asumo que `SetQuickBarEntityShortcut` con el mismo entity+índice es inocuo, no verificado.


## Revisión (Sol, gpt-6.2-sol, dos rondas) y cierre del orquestador

- Ronda 1 sobre `6de8470`: 2 P1. (a) El cambio de ronda en vida perdía el slot del arma: `EndRound` ejecuta `WipeWeaponsOnly` antes de que `EquipPlayer` capture. (b) Una sola edición tras reaparecer sustituía toda la disposición guardada, porque las restauraciones van solo del servidor al cliente y la barra del servidor solo tiene lo que el cliente reenvía. Corregidos en `d9223e1`: captura en `EndRound` antes de `WipeWeaponsOnly`, y `SaveQuickBarAssignments` fusiona en vez de reemplazar.
- Ronda 2 (última, tope de 2) sobre `d9223e1`: los dos P1 cerrados. Un P1 nuevo en un caso límite: con la venda guardada en el slot 1 y el atajo de la venda borrado, si el jugador arrastra el cuchillo al slot del arma y muere, el arma se quedaba sin atajo. Corregido por el orquestador sin otra ronda: si el slot guardado y el de por defecto del arma no están disponibles, el arma toma el primer slot que no reclame ninguna clave guardada.
- P2 conocidos, sin arreglar (no bloquean): un KO que suelta el arma antes del remate la oculta de la captura de muerte (la fusión conserva el slot anterior, así que solo se pierde un cambio hecho en esa vida); un objeto guardado que no vuelve en el kit nuevo sigue reservando su slot; dos objetos del mismo tipo conservan solo un atajo; un atajo que el jugador borra a propósito se conserva hasta que otro objeto ocupe su slot; `CallLater` no documenta orden FIFO para el mismo plazo (el arma y el cuchillo resuelven igual en cualquier orden).
- La fila 9.6 del test plan puede pasar aunque falle algo de lo anterior: conviene probar también el cambio de ronda en vida (`!nexodmnext`) y morir otra vez después de mover un solo atajo.

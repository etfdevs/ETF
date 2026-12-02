# Agentdata removal (#34) — design notes

Status: **design only**, no live server/client switch yet.

This document records the investigation into removing the agentdata entity system
and moving the minimum required state onto the player entity. It also records
related findings from #33, #40, #41, #42, and #43 so a future session does not
have to re-derive them.

---

## 1. Current architecture

An agent currently owns a second, non-rendered entity:

- `gclient_t::agentdata` (`code/game/g_local.h`) points at a `gentity_t`.
- The entity is `ET_Q3F_AGENTDATA` and is spawned/linked in
  `g_q3f_playerclass.c`.
- `G_Q3F_AgentThink` runs on that entity and updates disguise/invisibility
  transitions, then frees it when both effects have finished.
- `G_Q3F_RunAgentData` / the `ET_Q3F_AGENTDATA` branch in `g_main.c` keeps it
  running each frame.
- Client code repeatedly scans `cg_entities[]` for an
  `ET_Q3F_AGENTDATA` whose `otherEntityNum` matches the player entity.

The body-queue-specific agentdata array was already removed for #33
(commit `2443cf0`). Corpses now store team/class directly in the corpse
entity state:

- `body->s.modelindex` = team
- `body->s.modelindex2` = class

The remaining agentdata entity is only for agent disguise/invisibility.

### Fields currently used by the agentdata entity

| Field | Meaning |
|---|---|
| `s.otherEntityNum` | owner player entity number |
| `s.modelindex2` bits `1/2/4/8` | disguise, disguise-end, invis, invis-end |
| `s.otherEntityNum2` | `DISGUISING_NOT/CLASS/TEAM/BOTH` |
| `s.torsoAnim` | disguised class |
| `s.weapon` | disguised team |
| `s.time` | disguise start time |
| `s.time2` | disguise morph end time |
| `s.origin2[0]` | invisibility start time |
| `s.legsAnim` | previous disguised class (disguise-to-disguise) |
| `s.frame` | previous disguised team (disguise-to-disguise) |
| `s.eType`, `classname`, `activator`, `think`, `nextthink`, pos/link | entity plumbing |

Server-side caches `gclient_t::agentclass` and `gclient_t::agentteam` are also
used heavily by movement, weapon remapping, footsteps, and bot code. These are
not entities and can remain as server-side caches.

---

## 2. Engine network budget

Checked on 2026-12-01 against:

- ETe: <https://github.com/etfdevs/ETe/blob/master/src/qcommon/msg.c>
- ET: Legacy: <https://github.com/etlegacy/etlegacy/blob/master/src/qcommon/msg.c>
- id ET: <https://github.com/id-Software/Enemy-Territory/blob/master/src/qcommon/msg.c>

All three agree on the relevant widths.

### `entityState_t`

| Field | Bits | Notes |
|---|---:|---|
| `eType` | 8 | |
| `eFlags` | **24** | high bits such as `0x01000000` (`EF_NEXT_SNAP`) are not transmitted |
| `time` / `time2` | 32 / 32 | |
| `otherEntityNum` / `otherEntityNum2` / `groundEntityNum` | `GENTITYNUM_BITS` | |
| `modelindex` / `modelindex2` | 9 / 9 | |
| `nextWeapon` | 8 | unused by ETF entity code |
| `teamNum` | 8 | unused by ETF entity code |
| `dmgFlags` | 32 | unused by ETF player rendering |
| `effect1Time` / `effect2Time` / `effect3Time` | 32 each | unused by ETF |
| `animMovetype` | **4** | too small for previous class+team |
| `aiState` | **2** | |

The usable free 24-bit `eFlags` bits are effectively:

```
0x00040000
0x00080000
0x00100000
0x00400000
```

`0x00200000` is `EF_TEAMVOTED`; `0x00800000` is `EF_AWARD_CAP`.
`0x01000000` (`EF_NEXT_SNAP`) and above are not sent by these engines.
The existing `EF_Q3F_DISGUISE` and `EF_Q3F_INVISIBLE` remain the active-state
bits.

### `playerState_t`

| Field | Bits | Notes |
|---|---:|---|
| `eFlags` | **24** | same free-bit caveat as entity state |
| `nextWeapon` | 8 | unused by ETF |
| `teamNum` | 8 | ETFs bot interface reads this as the player's team |
| `identifyClient` | 8 | |
| `identifyClientHealth` | 8 | |
| `aiState` | 2 | |

`stats[]` and `persistant[]` are sent as **16-bit shorts**, so they are only
suitable for flags or small values, not packed 32-bit agent state.

`playerState_t` is only the local player. Remote disguise rendering must use
each player entity's `entityState_t`.

---

## 3. Proposed mapping

For the player entity:

| Agentdata data | New home |
|---|---|
| disguised class | `entityState.nextWeapon` (8 bits) |
| disguised team | `entityState.teamNum` (8 bits) |
| disguise/invis phase bits | free 24-bit `entityState.eFlags` bits |
| disguise start | `entityState.effect1Time` |
| disguise morph end | `entityState.effect2Time` |
| invis start | `entityState.effect3Time` |
| previous disguised class/team + disguising type | `entityState.dmgFlags` (packed) |
| owner | implicit: the data is on the player entity |
| entity plumbing | removed |

Suggested `dmgFlags` packing (32 bits):

```
bits  0-3   previous disguised class
bits  4-6   previous disguised team
bits  7-8   DISGUISING_NOT / CLASS / TEAM / BOTH
bits  9-31  reserved
```

Use `animMovetype` / `aiState` only if a future engine change widens them; at
4 and 2 bits they are not enough for both previous class and team.

For local prediction/mirroring, if needed:

- `playerState.eFlags` can carry the same phase bits.
- `playerState.nextWeapon` / `teamNum` are 8-bit fields, but `teamNum` is
  currently consumed by the bot interface as the player's team; avoid
  repurposing it without updating bots.
- Prefer reading the local player's snapshot entity state in `cg_predict.c`
  instead of duplicating fake class/team into `playerState_t`.

`entityState.modelindex2` should stay reserved for corpse class; do not use it
for live-player agent state unless you also split corpse handling.

---

## 4. Server refactor outline

1. Add shared helpers in `bg_*` (usable by both game and cgame):
   - `BG_Q3F_AgentIsDisguised(const entityState_t *es)`
   - `BG_Q3F_AgentIsInvisible(...)`
   - `BG_Q3F_AgentClass(...)`
   - `BG_Q3F_AgentTeam(...)`
   - `BG_Q3F_AgentMorphState(...)`
2. Change `G_Q3F_AgentThink` to operate on the player `gentity_t`, reading and
   writing the player's entity-state fields.
3. Move morph timers to `effect1Time`/`effect2Time`/`effect3Time` (or to
   `gclient_t` if a timer is server-only).
4. Remove the `ET_Q3F_AGENTDATA` loop in `g_main.c` and
   `G_Q3F_RunAgentData`.
5. Make `G_Q3F_Agent_Death_Cleanup` / `Term_Cleanup` clear the player's agent
   fields/flags instead of freeing an entity.
6. Update `G_Q3F_IsDisguised`, reveal/disarm checks, bots
   (`g_bot_interface.c`), and Lua
   (`code/game/lua/etf_lualib_player.c`) to use the new helpers.
7. Keep `gclient_t::agentclass` / `agentteam` as server caches unless a second
   phase removes them.

## 5. Client refactor outline

1. Delete `cg.agentDataEntity` and all scans for `ET_Q3F_AGENTDATA`.
2. Read agent state from the player entity being rendered:
   - `CG_Player`
   - `CG_PlayerAnimation`
   - `CG_PlayerSprites`
   - `CG_AddPlayerWeapon`
   - `CG_Q3F_CalcAgentVisibility`
   - `CG_Q3F_UseFakeAgentModel`
   - crosshair/HUD code in `cg_draw.c`, `cg_newdraw.c`, `cg_weapons.c`
3. `cg_predict.c` should read the local player's snapshot entity state for
   `pm.agentclass`.
4. Gas hallucinations continue using `cg.gasPlayerClass[]` /
   `cg.gasPlayerTeam[]`; no fake agentdata entity is needed.
5. Keep an old-demo compatibility path that understands emitted
   `ET_Q3F_AGENTDATA` entities for demos recorded before the switch (#13).

---

## 6. Recommended migration order

1. **Dual-write:** keep agentdata, but also populate the player entity fields.
2. **Dual-read:** make cgame prefer the player entity fields, falling back to
   agentdata for old demos/servers.
3. **Server switch:** make game logic use the player entity fields only.
4. **Verify snapshots:** confirm every field arrives on ET, ETe, and ET:Legacy.
5. **Remove:** delete `ET_Q3F_AGENTDATA`, `gclient_t::agentdata`,
   `cg.agentDataEntity`, `G_Q3F_RunAgentData`, and the remaining commented
   body-queue agentdata references.
6. Keep only the old-demo parser for `ET_Q3F_AGENTDATA`.

Do not skip straight to step 5. The main unknown is whether every chosen
`entityState_t` field is actually transmitted for `ET_PLAYER` on every
supported engine; ETF does not own the engine's delta-field table.

### Snapshot validation

- Run `cl_shownet 2` or dump received entity states.
- Confirm nonzero `nextWeapon`, `teamNum`, `dmgFlags`, `effect*Time`, and the
  new `eFlags` bits arrive on remote players.
- Test with ET 2.60b, ETe, and ET:Legacy if possible.
- If a field is not transmitted, either move to another existing field or add
  an engine-side netfield; do not assume the struct layout alone is enough.

---

## 7. Risks / open questions

- `eFlags` is 24-bit on all checked engines. Do not use `0x01000000+` for
  networked state.
- `stats[]` / `persistant[]` are 16-bit, not 32-bit.
- `modelindex2` is only 9 bits and is used by corpses for class.
- `animMovetype` is only 4 bits; `aiState` only 2.
- `playerState_t` is local-only; remote rendering must use `entityState_t`.
- Old demos may contain `ET_Q3F_AGENTDATA`; keep a compatibility parser.
- Bots and Lua read `client->agentdata` directly today.
- Prediction must not rely on a fake entity that no longer exists.
- `gclient_t::agentclass`/`agentteam` are still useful server-side caches; do
  not remove them in the same step unless prepared to touch movement,
  weapon remapping, footsteps, and bot code.

---

## 8. Related issue notes

### #33 — corpse class/team and animations

Current corpse storage:

- `CopyToBodyQue()` (`g_client.c`) sets:
  - `body->s.modelindex = ent->client->sess.sessionTeam`
  - `body->s.modelindex2 = ent->client->ps.persistant[PERS_CURRCLASS]`
- Client `CG_Player` reads those as corpse `team` / `cls`.
- `CG_PlayerAnimation` uses `modelindex2` for the corpse F2R scripts.

Working-tree fixes from this investigation:

- `CG_ClearLerpFrame()` now ignores invalid/uninitialized animation numbers
  instead of raising `CG_SetLerpFrameAnimation: Bad animation number`.
- Head rendering now uses the stored corpse `team`, not `ci->team`, for
  `CG_AddRefEntityWithPowerups` / agent effects.
- `CG_ResetEntity()` now resets `cent->pe.legs` / `torso` for recycled
  `ET_Q3F_CORPSE` entities so a new body does not inherit stale yaw/pitch and
  lerp-frame state.

Remaining possible corpse issue:

- `CG_Player()` hides corpses when `ci->infoValid` is false, so bodies vanish
  when the owner disconnects. The corpse already stores class/team, so this
  could be relaxed for corpses if desired.

### #6 — spectator mapinfo stays after forced respawn

`target_respawn` (`G_Q3F_TargetRespawnTouch`) calls `ClientSpawn()` directly.
If no spawn point is free, `ClientSpawn()` sets `EF_Q3F_NOSPAWN` and returns
false, leaving the player to retry through `SpectatorThink()`.

`CG_Q3F_IsSpectator()` treats `EF_Q3F_NOSPAWN` as spectator, so `CG_Respawn()`
and `CG_NewClientInfo()` could write `ui_currentclass = spectator` even though
the player had a valid team/class. The HUD spectator mapinfo then stayed
visible until a later successful respawn.

Working-tree fix:

- `CG_Respawn()` and `CG_NewClientInfo()` now compute the HUD class from the
  actual `playerState_t` `PERS_TEAM` / `PERS_CURRCLASS`, not from
  `CG_Q3F_IsSpectator()`/stale clientinfo.
- `G_Q3F_TargetRespawnTouch()` no longer emits the teleport-in effect when
  `ClientSpawn()` fails; the normal retry path can try again.

The server-side `CG_Q3F_IsSpectator()` behavior is unchanged for gameplay code.

Additional context: the issue has been seen on a listen server with only one
player and no spawn-point pressure. Spawn exhaustion is therefore not the only
possible path. If it still reproduces after the HUD-class change, inspect
whether `target_respawn` is touching a client while it is still in
spectator/class-null state at map start, and whether `CG_Respawn()` is called
with `PERS_CURRCLASS == Q3F_CLASS_NULL`. In that case the next fix is to make
`target_respawn` skip spectators/class-null clients (or avoid incrementing the
spawn count for them) rather than treating them as active players.

### #40 / #41 — animation errors at round start / gas

Both point at the fatal `CG_SetLerpFrameAnimation()` validation. Likely inputs:

- transient `0`/invalid `legsAnim`/`torsoAnim` during spawn/round transitions
  (#40);
- gas hallucination class/team remapping producing a bad or missing animation
  (#41).

The reset-path animation guard above is safe. If errors persist, capture the
full `CG_SetLerpFrameAnimation` message (client id/name/corpse plus animation
number) and add gas class/team + current class/weapon context before changing
the gas mapping.

### #42 — ready-up prompt after match goes live

PR #62 (`2965818`) is on master and fixes the post-map-restart player count.
The remaining symptom is the cgame `menubox_ready` menu staying open after the
match state leaves `READYUP`; `etfmap` reloads cgame and clears it, while
`map_restart` does not, matching the report.

Working-tree fix:

- `CG_Q3F_CancelReadyMenu()` in `cg_q3f_menu.c` closes only `menubox_ready`.
- `CG_ParseMatchState()` calls it whenever `CS_MATCH_STATE` is not
  `MATCH_STATE_READYUP`.

If the prompt persists, log the server `g_matchState`/`CS_MATCH_STATE` through
warmup → `G_Q3F_RestartMap()`; it may be a server-state issue rather than UI.

### #43 — ladders

Commit `9a76f08` (“Make it possible to jump away from ladders again”) landed
after the issue and allows `PM_CheckJump()` to run when airborne but
`pml.ladder` is true.

Remaining suspicious logic in `PM_CheckJump`:

```c
product = pml.forward[2] * pm->cmd.forwardmove + pml.right[2] * pm->cmd.rightmove;
```

This uses the vertical components of the view vectors, so looking straight
ahead makes it zero even when moving backward. If the ladder is still “sticky,”
replace this with a horizontal wish-direction dot against `pml.ladderNormal`
(or explicitly allow backward/away movement plus crouch). That is a behavior
change and should be playtested.

---

## 9. Test harness

See `tests/README.md`.

- `etf_pmove_tests` — server-side pmove.
- `etf_pmove_predict_tests` — client prediction (`CGAME`).
- Config: `-DETF_BUILD_TESTS=ON`.
- Covers reload interrupts, weapon swaps, fire timing, pmove_fixed, and taunt
  suppression.

# Agentdata removal (#34) — design notes

Status: **agentdata entity removed on the server**.  Disguise/invisibility state
now lives on the player: full timestamps on the player entity for remote
clients, and a compact timer form in `playerState_t` for the owning client.
`ET_Q3F_AGENTDATA` remains in the enum/entity-name tables only so old demos can
still be parsed by cgame.

Last updated: **2026-12-06** — cgame animation/agent refactor status added in
section 10, final player-state implementation in section 11.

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

Cgame apparent-class/team resolution for disguise and gas is now centralized:

- `CG_Q3F_GetAgentClassFromModelState()` chooses the apparent class from the
  agent state (disguise-end, new morph, old disguise, or real class).
- `CG_Q3F_GetAgentClass()` applies that to a model section using the same
  timing as `CG_Q3F_CalcAgentVisibility()`.
- `CG_Q3F_AddAgentOverlay()` owns the agent shader overlay and its real-team
  colour invariant.
- `CG_Q3F_GetGasOverride()` owns the gas hallucination class/team override.

`CG_Q3F_UseFakeAgentModel()` and the global `cg.agentLastClass` cache have been
removed.  These helpers currently read `agentdata->currentState`; they are the
intended seam for moving the data onto the player entity.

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
   - `CG_AddPlayerWeapon` / `CG_AddViewWeapon`
   - `CG_Q3F_AddBackPack`
   - `CG_Q3F_CalcAgentVisibility`
   - `CG_Q3F_GetAgentClassFromModelState` / `CG_Q3F_GetAgentClass`
   - `CG_Q3F_AddAgentOverlay`
   - crosshair/HUD code in `cg_draw.c`, `cg_newdraw.c`, `cg_weapons.c`
3. `cg_predict.c` should read the local player's snapshot entity state for
   `pm.agentclass`.
4. Gas hallucinations continue using `cg.gasPlayerClass[]` /
   `cg.gasPlayerTeam[]`; no fake agentdata entity is needed.  This path is now
   already centralized in `CG_Q3F_GetGasOverride()`.
5. Keep an old-demo compatibility path that understands emitted
   `ET_Q3F_AGENTDATA` entities for demos recorded before the switch (#13).

The important seam is that animation, weapon, backpack, and first-person hand
code already call the apparent-class helpers instead of reading `agentdata`
directly.  When the entity is removed, those helpers should take the player
entity state (or a small synthesized agent state) as input; most call sites
should not need to change.  `CG_Q3F_AddRefEntityWithAgentEffect()` still takes
the global agentdata entity today and will need its input plumbed through the
same way.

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
- `CG_Q3F_UseFakeAgentModel()` and `cg.agentLastClass` are gone.  Morph state
  now flows through `CG_Q3F_GetAgentClassFromModelState()` /
  `CG_Q3F_GetAgentClass()`, using the same section-based timing as the rendered
  model.  The replacement player-entity state must preserve that timing.
- Invalid apparent classes are now rejected by `CG_Q3F_IsValidPlayerClass()`;
  any new packed fields must still be validated before asset indexing.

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

- `CG_RunLerpFrame()` now rejects invalid/uninitialized animation numbers and
  resets the lerp state instead of raising `CG_SetLerpFrameAnimation: Bad
  animation number`.  `CG_ClearLerpFrame()` was removed; the reset path uses
  direct lerp-frame memset.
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

Both pointed at the fatal `CG_SetLerpFrameAnimation()` validation.  That path
has been reworked:

- `CG_RunLerpFrame()` validates the animation number (including `0`/spawn
  transients) before indexing the F2R table and resets the lerp state if it is
  out of range.
- `CG_SetLerpFrameAnimation()` returns `qboolean` and no longer calls
  `CG_Error`.  A missing animation is logged with `Com_DPrintf` and falls back
  to the current pose, `ANI_MOVE_IDLESTAND`, the first weapon idle, or the first
  available animation.
- Gas/disguise remapping now preserves `ANIM_TOGGLEBIT`, and apparent classes
  are validated with `CG_Q3F_IsValidPlayerClass()`.
- `CG_ClearLerpFrame()` was removed; reset paths memset the leg/torso lerp
  frames directly.

If a missing-animation warning still appears, it now includes the client
id/name/corpse flag and animation number, and the client should keep running
with a fallback pose.  That points at incomplete F2R content rather than a
client-side fatal path.  Gas mapping can still be tightened if a specific
class/weapon pair produces visible wrong-pose fallbacks.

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

---

## 10. Cgame animation/agent refactor status (2026-12-06)

This section records the cgame-side work that the eventual agentdata removal
must account for.

### Apparent class/team helpers

- `CG_Q3F_GetAgentClassFromModelState(const entityState_t *agentstate,
  qboolean newmodel)` is now the single apparent-class decision point.
  - `DISGUISEEND` always returns the real class from `torsoAnim`.
  - `newmodel` returns the new disguise class (`torsoAnim`).
  - A forward disguise-to-disguise transition returns the old class
    (`legsAnim`).
  - Otherwise it returns `0` (use the real class).
  - Classes are validated with `CG_Q3F_IsValidPlayerClass()` before being
    returned.
- `CG_Q3F_GetAgentClass(const centity_t *agentdata, int section)` applies the
  section-based morph timing used by `CG_Q3F_CalcAgentVisibility()`.
  Callers: `CG_PlayerAnimation` (legs section 0, torso section 1).
- `CG_Q3F_AddAgentOverlay()` owns the agent shader overlay / invisible movement
  silhouette.  The overlay colour always uses the real player's team, never the
  gas/apparent team.
- `CG_Q3F_GetGasOverride()` owns the gas hallucination check and returns the
  validated hallucinated class/team.
- `CG_Q3F_UseFakeAgentModel()` and `cg.agentLastClass` no longer exist.  Weapon,
  backpack, first-person hand, and animation code all derive the apparent class
  from the helpers above.

### Agentdata dependency

The helpers now consume `bg_q3f_agentstate_t` directly, produced by
`CG_Q3F_GetAgentStateForEntity()` / `CG_Q3F_GetAgentStateForClientNum()`.
The owning client's state is unpacked from `playerState_t`; remote players are
decoded from the player entity.  The rest of cgame does not know where the state
came from.

Remaining direct agentdata consumers:

- The legacy fallback in `CG_Q3F_FindLegacyAgentData()` (`cg_players.c`),
  retained for demos recorded before this switch (#13).
- `cg_ents.c` still accepts/ignores `ET_Q3F_AGENTDATA` entities so old demos
  parse.
- The server no longer spawns/runs the entity; see section 11.

### Animation and weapon state

- `CG_RunLerpFrame()` rejects invalid animation numbers before F2R indexing and
  resets the lerp frame instead of erroring.
- `CG_SetLerpFrameAnimation()` no longer calls `CG_Error` for a missing
  animation; it logs with `Com_DPrintf` and falls back to a safe animation.
- `ANIM_TOGGLEBIT` is preserved through disguise/gas remapping.
- `CG_ClearLerpFrame()` was removed; reset paths memset the lerp frames.
- `cg.reloadendtime` now has a matching `cg.reloadendweapon`; reload-end raises
  are cleared on weapon change.
- Barrel/minigun state now uses `barrelCoasting`, and flamethrower wind-up/down
  sounds use `flameFiring` instead of sharing `barrelSpinning`.

### Dead-code cleanup

- Removed unused `CG_Q3F_HeadF2RScript`, `CG_Q3F_HeadSkin`, and the unused
  `lerpFrame_t flag` member.
- Removed the old `CG_AddViewWeapon` `cg_gun_frame` block, `CG_Player` old
  hallucination block, and the commented fallback block in
  `CG_Q3F_AddRefEntityWithAgentEffect`.
- Consolidated first-person-self checks into `CG_IsFirstPersonView()` /
  `CG_IsFirstPersonSelf()`.

---

## 11. Final player-state implementation (2026-12-06)

The architecture in sections 1-5 is the pre-removal design.  The server no
longer spawns, links, or thinks `ET_Q3F_AGENTDATA` entities.  `gclient_t` owns
the authoritative state in `agentstate`:

```c
typedef struct bg_q3f_agentstate_s {
    int mode;           // Q3F_AGENT_DISGUISE/DISGUISEEND/INVIS/INVISEND
    int classNum;
    int teamNum;
    int startTime;
    int morphEndTime;
    int invisStartTime;
    int previousClass;
    int previousTeam;
    int disguising;
} bg_q3f_agentstate_t;
```

`G_Q3F_AgentClientThink()` runs for every client from `ClientEndFrame()` and
advances the phases, updates `agentclass`/`agentteam`, syncs footsteps, and
writes both network representations.  `G_Q3F_StartAgentDisguise()`,
`G_Q3F_StopAgentDisguise()`, `G_Q3F_StartAgentInvisible()`, and
`G_Q3F_StopAgentInvisible()` now only mutate `client->agentstate`.

### Remote clients: full state on the player entity

Remote clients receive exact timestamps through unused `entityState_t` fields:

| Data | Player entity field |
|---|---|
| visual phase | `eFlags` (`EF_Q3F_AGENT_*`, see below) |
| disguised class | `nextWeapon` |
| disguised team | `teamNum` |
| disguise start | `effect1Time` |
| disguise morph end | `effect2Time` |
| invis start | `effect3Time` |
| previous class/team + `disguising_t` | `dmgFlags` |

`dmgFlags` packing: bits 0-3 previous class, bits 4-6 previous team, bits 7-8
`disguising_t`, bits 9-31 reserved.

The visual bits are separate from the gameplay `EF_Q3F_DISGUISE` /
`EF_Q3F_INVISIBLE` bits so pmove (cloak speed cap, silent footsteps) and other
gameplay checks keep their exact old timing:

| Bit | Value | Meaning |
|---|---:|---|
| `EF_Q3F_AGENT_DISGUISE` | 0x00040000 | visual disguise phase active |
| `EF_Q3F_AGENT_DISGUISEEND` | 0x00080000 | disguise fading back |
| `EF_Q3F_AGENT_INVIS` | 0x00100000 | visual invisibility phase active |
| `EF_Q3F_AGENT_INVISEND` | 0x00400000 | invisibility fading back |

All four fit in the 24 transmitted `eFlags` bits.

### Owning client: compact timers in `playerState_t`

The local player's entity state is rebuilt from `playerState_t`, so the
authoritative timestamps cannot be read from it.  The unused PS fields carry a
compact form instead:

| Data | `playerState_t` field |
|---|---|
| visual phase | `eFlags` (same `EF_Q3F_AGENT_*` bits) |
| disguised class | `nextWeapon` low nibble |
| previous class | `nextWeapon` high nibble |
| disguised team | `teamNum` bits 0-2 |
| previous team | `teamNum` bits 3-5 |
| `disguising_t` | `teamNum` bits 6-7 |
| disguise remaining | `classWeaponTime` low 16 bits (ms) |
| invis remaining | `classWeaponTime` high 16 bits (ms) |

Absolute `level.time` does not fit in the 8-bit fields.  `classWeaponTime` is a
32-bit playerstate field that is transmitted by ET, ETe, and ET:Legacy and is
unused by ETF, so it carries exact millisecond countdowns for both active
phases at once.

The client expands the countdowns back to absolute times using the snapshot
server time.  A zero countdown means the phase already finished and expands to a
time strictly before the snapshot time; `cg.time` can equal the snapshot time,
so an end time reconstructed as "now" would make the HUD and model code see a
completed morph as still in progress for a frame.  `G_Q3F_AgentClientThink()`
rewrites the countdowns every server frame, so the delta encoder only sends
changed bytes.  `BG_PlayerStateToEntityState()` no
longer copies `nextWeapon` or `teamNum`; those are only full agent fields on
remote entities.

Spare transmitted `playerState_t` fields still unused by ETF (verified against
the ET/ETe/ET:Legacy `playerStateFields` table): `weaponDelay` (16),
`viewlocked` (8), `weapAnim` (10), `curWeapHeat` (8), `aimSpreadScale` (8),
`serverCursorHint` (8), `serverCursorHintVal` (8), `identifyClient` (8),
`identifyClientHealth` (8), and `aiState` (2).  Fields that are not in that
table (for example `quickGrenTime`, `jumpTime`, `lastFireTime`,
`aimSpreadScaleFloat`, `weapHeat[]`) must not be used for client-visible
state.

The bot interface's `GEN_MSG_GETCURRENTTEAM` reads `sess.sessionTeam` instead
of `ps.teamNum`, and `ETF_MSG_GETAGENTINFO` now reads `client->agentstate`.

### Cgame

The intermediate synthesized `entityState_t` view is gone.  The cgame helpers
return `bg_q3f_agentstate_t` directly:

- `CG_Q3F_GetAgentStateForEntity()`
- `CG_Q3F_GetAgentStateForClientNum()`

For the owning client they call `BG_Q3F_UnpackAgentStatePlayer()`; for remote
players they call `BG_Q3F_ReadAgentStateEntity()`.  `CG_Player`,
`CG_PlayerAnimation`, `CG_PlayerSprites`, `CG_CustomSound`,
`CG_AddPlayerWeapon`, `CG_AddViewWeapon`, `CG_Q3F_AddBackPack`,
`CG_Q3F_AddRefEntityWithAgentEffect`, the HUD/crosshair code,
`EV_COCK_WEAPON`, and `cg_predict.c` all consume the struct directly.

### Compatibility

`ET_Q3F_AGENTDATA` stays in the `entityType_t` enum, `g_svcmds.c` name table,
and the bot logger so old demos still parse.  `cg_players.c` retains a single
legacy scan (`CG_Q3F_FindLegacyAgentData`) for demos/servers recorded before
this switch; it is not used by the new server path.  Old clients connecting to
a new server will not render agent effects, which version checking already
covers.

Section 6's snapshot validation is still recommended: confirm `nextWeapon`,
`teamNum`, `classWeaponTime`, `dmgFlags`, `effect*Time`, and the new `eFlags`
bits arrive on the supported engines.

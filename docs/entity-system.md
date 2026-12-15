# The Q3F/ETF extended map entity system

Status: analysis and reference. Items 1, 3, 4, 5, 8, 9, 12, 17, 19, 20, 21,
and the gameindex half of 23 in section 12 are fixed; the rest are
documentation only. The performance section is a static-analysis hypothesis,
not a measurement result.

Last reviewed: 2026-12-06

Scope: the C entity system in `qagame` - `q3f_mapent_t`, the map key grammar,
the five-state machine, goals (`func_goalinfo` / `func_goalitem`), criteria,
trigger propagation, and the map-scripted goal/HUD entities. This is the system
that existed in Q3F and was carried into ETF. The newer Lua layer is only
mentioned where it intercepts these C paths; see `docs/lua-scripting.md` for
that layer itself.

---

## 1. Summary

ETF does not use a generic "entity I/O" system like Source. Instead it layers a
small, data-driven state machine on top of ordinary id Tech 3 entities:

- Any entity that has a `targetname`, or any extended map key, gets a
  `q3f_mapent_t` (`mapdata`) attached at spawn.
- `mapdata` holds one of five states, bitmasks of allowed teams/classes, a set
  of criteria keys, and `target` arrays keyed by map entity names.
- The stock ET code paths that already call `use`/`touch`/`G_UseTargets` are
  redirected through `G_Q3F_UseEntity` / `G_Q3F_TouchEntity` /
  `G_Q3F_TriggerEntity`, so an existing `func_door`, `trigger_multiple`,
  `target_relay`, or a point entity can participate in the extended system with
  no code change.
- A state change is conceptually atomic: criteria are checked, `give` is
  applied, the state is written, the entity's own `use`/`touch`/`think` runs,
  messages are broadcast, a copy of the activator is saved, and every name in
  the state-specific `*target` list is triggered in turn.
- Goals are the visible end of this pipeline: `func_goalinfo` (touch-only goal
  volume) and `func_goalitem` (carryable flag/objective) are ordinary entities
  plus this state machine, plus a model/HUD presentation layer.

The most important architectural point for both map authors and performance is
that **the state machine is event-driven but the presentation and messaging are
not batched**. One logical event (pick up a flag) fans out into per-client
reliable commands, HUD entity-state rewrites, message rendering, and often
further recursive triggers. That is the area to examine when a flag event
appears to correlate with a lagometer spike.

---

## 2. Source map

| Path | Contents |
| --- | --- |
| `code/game/g_q3f_mapents.h` | `q3f_mapent_t`, flag/state constants, public API |
| `code/game/g_q3f_mapents.c` | Parsing, criteria, triggering, messages, goal spawning, target arrays, `target_reset` |
| `code/game/g_q3f_mapdata.h/.c` | Generic dynamically grown arrays and key/pair arrays, copying, sorting, lookup |
| `code/game/g_q3f_string.c` | Interned string tree (`G_Q3F_AddString`, `G_Q3F_RemString`, `G_Q3F_GetString`) |
| `code/game/g_spawn.c` | Field parser hook, entity spawn pipeline, auto-mapdata, resettable spawn-var backup |
| `code/game/g_utils.c` | `G_UseTargets` now looks names up in the extended target array |
| `code/game/g_active.c` | Player touch dispatch (`ClientImpacts`, `G_TouchTriggers`) |
| `code/game/g_trigger.c` | `trigger_multiple` touch/use entry points, HUD timer hooks |
| `code/game/g_target.c` | `target_relay` uses the criteria-aware use path |
| `code/game/g_combat.c` | Gauntlet-only entities, shootable movers |
| `code/game/g_mover.c` | Door/plat trigger creation and `mapdata` copy, rotating-door state filter |
| `code/game/g_q3f_flag.c` | `func_goalitem` (flags), carry/drop/return, flaginfo, `holding` checks |
| `code/game/g_q3f_specents.c` | Command points, HUD, forcefields, visibility, accumulators, timers, `func_damage`, `misc_onkill`, `target_cycle`, HUD timers |
| `code/game/g_q3f_panel.c` | Dynamic in-world panels (`panel_name`, `panel_scoresummary`, ...) |
| `code/game/bg_public.h` | `Q3F_STATE_*` enum, entity types, netsend flags |
| `code/game/g_local.h` | `gentity_t` additions (`mapdata`, `goalType`, `hud_ent`, `spawnIndex`, ...) |

The Lua document is intentionally separate: this one describes the pre-existing
C contract; `lua-scripting.md` describes the optional layer that attaches to it
by `targetname`/`groupname`.

---

## 3. Data model

### 3.1 `gentity_t` additions

Relevant fields added to the normal id Tech 3 entity (`code/game/g_local.h`):

| Field | Meaning |
| --- | --- |
| `mapdata` | Pointer to the optional extended map record. `NULL` means "plain ET entity". |
| `goalType` | `GOALTYPE_NONE`, `GOALTYPE_GOALITEM`, `GOALTYPE_GOALINFO`. Used by Lua and by the goal renderer to distinguish goal kinds even while `s.eType` is temporarily `ET_INVISIBLE`. |
| `hud_ent` | For a flag/mover/trigger, the HUD icon whose timer it drives. |
| `hudTimerEnd` | Absolute `level.time` end of the HUD countdown, stored on the HUD entity. |
| `hudTimerActive` | Whether the HUD countdown is currently displayed. |
| `spawnIndex` | BSP entity index, used by `target_reset` to recreate an entity. |
| `chain` | Intrusive list link for `level.hudHead` and `level.onKillHead`. |
| `luaHandle` | Lifetime token for Lua userdata (not used by the C system). |

`mapdata` is **server-only**. It is not part of `entityState_t` and is never sent
to clients. Only the fields the entity writes into `entityState_t` (`s`) are
networked. This matters when reasoning about "too much entity data": adding
more extended keys, groups, or criteria does not enlarge snapshots by itself.

### 3.2 `q3f_mapent_t`

`code/game/g_q3f_mapents.h:121`:

```c
typedef struct q3f_mapent_s {
    int state, statechangetime, statechangecount;
    int waittime, origetype;
    int team, ownerteam, flags, classes, gameindex;

    gentity_t *lastTriggerer;

    q3f_array_t        *groupname, *holding, *notholding;
    q3f_keypairarray_t *activetarget, *inactivetarget, *carrytarget;
    q3f_keypairarray_t *disabletarget, *invisibletarget, *failtarget;

    q3f_keypairarray_t *give, *checkstate, *clientstats;

    q3f_keypairarray_t *other;

    int (*statethink)( gentity_t *ent, gentity_t *activator, int targetstate,
                       int oldstate, int force, trace_t *trace );

    q3f_keypairarray_t *spawVars; // spawn keys, if this ent is resetable
} q3f_mapent_t;
```

Fields:

| Field | Purpose |
| --- | --- |
| `state` | Current `Q3F_STATE_*`. Default 0 (`INACTIVE`). |
| `statechangetime`, `statechangecount` | Same-millisecond loop guard. More than 100 changes in one millisecond is refused (`g_q3f_mapents.c:994`). |
| `waittime` | Absolute `level.time` at which an `ACTIVE` entity auto-reverts to `INACTIVE`. `-1` disables the auto-revert (used by doors/plats). |
| `origetype` | Saved `s.eType` while the entity is forcibly invisible; `-1` means "not hidden". |
| `team` | Bitmask of teams allowed to pass criteria (also used by command points / HUD visibility / forcefields). |
| `ownerteam` | Team that currently owns/activated the entity (command points, carried goals, HUD colour). |
| `flags` | `Q3F_FLAG_*` behaviour bits. |
| `classes` | Bitmask of allowed player classes. |
| `gameindex` | Bitmask of game-index variants this entity exists in; filtered at spawn (`g_spawn.c:674`). |
| `lastTriggerer` | Copy of the last activator, used by delayed/automatic transitions. |
| `groupname` | List of extra names this entity answers to (target lookup aliases). |
| `holding` / `notholding` | Names of goalitems a player must / must not be carrying to pass criteria. |
| `activetarget` / `inactivetarget` / `carrytarget` / `disabletarget` / `invisibletarget` / `failtarget` | Name-to-state lists propagated when the entity enters that state, or when criteria fail (`failtarget`). |
| `give` | Stat/powerup/score effects applied on the "highest" state transition. |
| `checkstate` | Name-to-state conditions requiring at least one entity of that name to be in that state. |
| `clientstats` | Player stat comparisons. |
| `other` | Every unrecognised key, stored as a sorted string map. This is where entity-specific tuning keys live. |
| `statethink` | Optional C filter/override called before a state is committed. Can change the target state or fail the transition. |
| `spawVars` | Original key/value pairs, saved only for `resetable` entities so `target_reset` can respawn them. Quad mode also snapshots breakables at spawn when it is enabled. |
| `quadHidden` | Set while quad mode has hidden this flag or HUD icon for the current round; HUD updates and flag info respect it. |
| `quadOwnerTeam` | Cached owner team of a quad objective or HUD icon, derived once from group names/model or the inverted picker team during validation. |

Quad mode (`g_q3f_quad.c`) also keeps a server-only prematch journal for entities touched during warmup or halftime. It records the baseline entity state, mover state, HUD timer state and map-entity runtime fields, and recreates map entities destroyed during the break from their captured spawn vars when the round starts. Map entities whose state changes outside the normal map-entity entry points must call `G_Q3F_PrematchJournalRecord` so the break can be rolled back.

### 3.3 Arrays, key/pair arrays and interned strings

`g_q3f_mapdata.c` implements two small containers:

- `q3f_array_t`: a flat, sparse array of `q3f_data_t`, which may be an integer,
  string, entity pointer, nested array, or nested key/pair array.
- `q3f_keypairarray_t`: a sparse array of `{ char *key, q3f_data_t value }`.

Both grow by doubling, shrink on deletion, and are **sorted** before lookup.
`G_Q3F_KeyPairArrayFind` is a binary search that compares `key` pointers, not
string contents. This is only valid because every key is interned through the
string tree in `g_q3f_string.c` (`G_Q3F_AddString`), so identical strings are
the same pointer. The tree is a plain unbalanced binary search tree keyed by
`strcmp`, with reference counting and hard-coded max refcount 255. Strings are
freed when the count drops to zero.

Consequences:

- Key lookups are cheap (pointer-compare binary search) but require that every
  lookup key is obtained through `G_Q3F_GetString`/`G_Q3F_AddString`, not a
  literal or `va()` result used directly.
- `G_Q3F_GetString` returns the shared empty string (`""`) if the key was never
  interned. A lookup for a missing key therefore still performs a valid search
  and simply fails.
- Entity target names are also interned and put into a global
  `level.targetnameArray` (name -> array of entities) at spawn
  (`G_Q3F_AddEntityToTargetArray`, `g_q3f_mapents.c:3119`). `groupname` adds
  aliases. This is the hash used by `G_UseTargets`, propagation, `checkstate`,
  `holding`, `flaginfo`, and Lua entity lookup.

### 3.4 The five states

`code/game/bg_public.h:824`:

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Q3F_STATE_INACTIVE` | At rest / available. Default state. |
| 1 | `Q3F_STATE_ACTIVE` | Used/triggered. For a carryable, this is "dropped on the ground". |
| 2 | `Q3F_STATE_DISABLED` | Removed from play; cannot be touched or activated. |
| 3 | `Q3F_STATE_INVISIBLE` | Hidden and unlinked (where the entity supports it). |
| 4 | `Q3F_STATE_CARRIED` | Held by a player (carryable goals only). |

`q3f_statestrings[]` (`g_q3f_mapents.c:68`) is the canonical text used in map
keys, message keys, flaginfo keys, and debug output.

### 3.5 Flags

`Q3F_FLAG_*` (`g_q3f_mapents.h:71`) are parsed from a comma-separated `flags`
key (`pfsmap[]`, `g_q3f_mapents.c:196`). Grouped by effect:

**Goal/carry behaviour**

- `carryable` - can be picked up (`Q3F_FLAG_CARRYABLE`).
- `hideactive` - entity becomes `ET_INVISIBLE` while `ACTIVE`.
- `showcarry` - draw the goal model on the carrier.
- `nodrop` - `G_Q3F_DropAllFlags` skips it.
- `keepondeath` - do not drop on death.
- `noshrink` - no spawn/return scale animation.
- `rotating` - set `EF_Q3F_ROTATING` (client-side bob/spin).
- `delayfirstspawn` - goalinfo starts hidden, then materialises after 45-60 s.

**Criteria behaviour**

- `reversecriteria` - invert the final criteria result.
- `disguisecriteria` - use an agent's fake team/class rather than the real one.
- `orclientstats` - OR the `clientstats` entries instead of AND.
- `sameclass` / `sameteam` - extra filters for `misc_onkill`.
- `allowdead` / `allowsame` - `target_cycle` / suicide handling.

**Interaction behaviour**

- `retouch` - an `ACTIVE` door/plat trigger can be touched again without a
  state change.
- `usegauntlet` - only the axe may activate it (also blocked for ordinary
  touches; `G_Q3F_Damage` routes the axe hit to `G_Q3F_UseEntity`).
- `chargeable` - engineer charges can trigger it (`g_q3f_charge.c`).
- `shootable` - door/plat parts get `takedamage`.
- `revealagent` - strip disguise/invisibility from the activator and schedule
  their auto-disguise.
- `faildirection` - forcefield direction applies to players who fail criteria.
- `detpipes` - forcefield detonates a grenadier's pipes on touch.
- `allowsentrylock` - declared but currently only exported to Lua; not consumed
  by the C sentry code.
- `affectteam` / `affectnonteam` - `give` affects the activator's team / the
  other teams.
- `effectdropoff` - `give` strength falls off with distance.
- `lineofsight` / `environment` - require LOS / same water environment for
  `give` (and LOS for some on-kill logic).
- `resetable` - `target_reset` may kill and respawn it.
- `flaginfo` / `killmsg` - set automatically when a `*_flaginfo` or `kill_*`
  key is present; they are lookup hints, not behaviour switches.

Note that `Q3F_FLAG_FLAGINFO` and `Q3F_FLAG_KILLMSG` are detection hints set by
the parser, and `Q3F_FLAG_ALLOWSENTRYLOCK` is currently inert.

---

## 4. Spawn pipeline

The extended system is attached during the normal ET spawn:

1. `G_SpawnGEntityFromSpawnVars` (`g_spawn.c:628`) iterates the BSP key/value
   pairs.
2. `G_ParseField` (`g_spawn.c:575`) tries the stock `fields[]` table first; if
   no field matches, it falls through to `G_Q3F_ProcessMapField`
   (`g_q3f_mapents.c:568`).
3. `G_Q3F_ProcessMapField` allocates `mapdata` on first use and initialises
   `state = INACTIVE`, `origetype = -1`. It parses the core keys (section 5) and
   stores everything else raw in `mapdata->other`. Raw values support `\n` and a
   leading `~` force marker.
4. `_sound` raw keys are precached with `G_SoundIndex` at parse time.
   `kill_*` and `*_flaginfo` keys set the corresponding flag hints. A
   compatibility hack rewrites `textures/q3f_hud` to `textures/etf_hud`.
5. `G_SpawnGEntityFromSpawnVars` sorts `mapdata->other`, and - crucially - if the
   entity has a `targetname` but no mapdata yet, it allocates an empty mapdata
   record so targetnamed entities are always triggerable (`g_spawn.c:697`).
6. `G_CallSpawn` runs the class spawn function (`SP_Q3F_func_goalinfo`,
   `SP_Q3F_func_flag`, `SP_func_door`, `SP_trigger_multiple`, ...).
7. After spawn: `other` is consolidated/sorted; `EF_Q3F_UNPREDICTABLE` is set
   (keeps the client from predicting map entities); the initial state is
   applied (`INVISIBLE` -> save `s.eType` and set `ET_INVISIBLE`; `CARRIED` ->
   downgrade to `INACTIVE`; `ACTIVE` -> set an initial `waittime`).
8. `G_Q3F_AddEntityToTargetArray` registers the entity under `targetname` and
   every `groupname` alias.
9. If `resetable` is set, every original spawn key is copied into
   `mapdata->spawVars` (`g_spawn.c:736`).

`G_SpawnGEntityFromSpawnVars` also handles `notq3f` / `notetf` and
`gameindex` filtering before the entity is created.

`G_Q3F_FreeMapData` destroys the attached arrays/strings when the entity is
freed. `G_Q3F_CopyMapData` deep-copies the target and criteria arrays for helper
triggers (door/plat trigger volumes). It copies configuration only, not runtime
state.

---

## 5. Criteria

`G_Q3F_CheckCriteria` (`g_q3f_mapents.c:887`) is the gatekeeper for touches,
uses, triggers, and forcefields. It returns `qtrue` when the entity has no
mapdata or the activator is not a client (so non-player triggers are not
blocked).

### 5.1 Keys

| Key | Parsed into | Grammar |
| --- | --- | --- |
| `allowteams` (alias `wf_team`) | `team` bitmask | `red,blue,yellow,green` (team names or numbers) |
| `allowclasses` | `classes` bitmask | class command names (`recon`, `soldier`, `agent`, ...) |
| `holding` | `holding` array | comma-separated entity/group names |
| `notholding` | `notholding` array | comma-separated entity/group names |
| `clientstats` | `clientstats` keypairs | `stat<op>value` where op is `=`, `<`, `>`, `<=`, `>=` |
| `checkstate` | `checkstate` keypairs | `name=state` (default state is `active`) |
| `flags` | `flags` bitmask | comma-separated flag names |

`GameIndex` is a separate spawn filter, not a criterion.

### 5.2 Evaluation

All criteria are ANDed:

```
team_ok && class_ok && holding_ok && notholding_ok && clientstats_ok && checkstate_ok
```

If `reversecriteria` is set, the entire result is inverted. `disguisecriteria`
changes the `team`/`classes` inputs for agents to their fake identity; it does
not affect `holding`, `clientstats`, or `checkstate`.

Each category is optional: an absent key passes. Team and class tests are
"any allowed bit matches", not "all".

`holding` requires every named entity/group to have at least one entity carried
by the activator. `notholding` requires none to be carried. Both use the global
target-name array and `mapdata->state == CARRIED && activator == player`.

`checkstate` requires every listed name to resolve to at least one entity whose
`mapdata->state` equals the requested state. Missing names fail the check.

### 5.3 `clientstats` grammar

`G_Q3F_ProcessClientStatsString` (`g_q3f_mapents.c:457`), evaluated by
`G_Q3F_CheckClientStats` (`g_q3f_mapents.c:1749`):

- `stat=value`, `stat<value`, `stat>value`, `stat<=value`, `stat>=value`.
- `value` may be negative (`-` before digits).
- `!` as the value suffix means "class maximum" (e.g. `health=!` means
  `health == class max`).
- All entries are ANDed by default. `orclientstats` makes them ORed.
- Recognised stat names (27): `health`, `armor`/`armour`, `ammo_shells`,
  `ammo_nails`, `ammo_rockets`, `ammo_cells`, `score`, `gren1`, `gren2`,
  `quad`, `regen`, `flight`, `battlesuit`, `invis`, `speed`, `ammo_medikit`,
  `ammo_charge`, `invuln`, `aqualung`, `gas`, `stun`, `flash`, `tranq`,
  `fire`, `ceasefire`, `disease`.

Semantics that are easy to get wrong:

- Powerup stats (`quad`, `regen`, `flight`, `battlesuit`, `invis`, `speed`,
  `invuln`, `aqualung`, `ceasefire`, `gas`, `stun`, `flash`) and `tranq` are
  converted to whole seconds remaining, rounded up; 0 means inactive. Thus
  `quad>0` means active, `quad=30` is the 30-second mark, and `quad<30` means
  less than 30 seconds left.
- `disease` uses the next damage-tick timestamp, not a remaining duration.
- `fire` compares `flameStacks` (a stack count), not time.
- `gren1` and `gren2` read the low and high bytes of packed `AMMO_GRENADES`.
- An entry without an operator leaves the evaluation mode at its previous
  value (initially -1), so it does not behave as an equality test.

### 5.4 Team / class source

Team is `client->sess.sessionTeam`; class is `client->ps.persistant[PERS_CURRCLASS]`.
For an agent with `disguisecriteria`, `agentteam`/`agentclass` override those
values when set.

---

## 6. Triggering

### 6.1 Entry points

| Entry | Function | Typical use |
| --- | --- | --- |
| Player touches | `G_Q3F_TouchEntity` (`g_q3f_mapents.c:806`) via `ClientImpacts` / `G_TouchTriggers` (`g_active.c:229`, `g_active.c:266`) | Pick up a flag, touch a door trigger, enter a goalinfo volume |
| Entity is used | `G_Q3F_UseEntity` (`g_q3f_mapents.c:754`) via `G_UseTargets` (`g_utils.c:269`), `target_relay`, shooting (`g_combat.c`) | Buttons, doors, relays, shootable entities |
| Direct trigger | `G_Q3F_TriggerEntity` (`g_q3f_mapents.c:931`) | Propagation, Lua goal methods, map logic, `target_reset`, automatic reverts |
| Damage | `G_Q3F_Damage` routes gauntlet-only and `ET_MOVER` hits to `G_Q3F_UseEntity` (`g_combat.c:671`, `g_combat.c:683`) | Axe-only objectives, shootable doors |

`G_Q3F_UseEntity` is a deliberate hack: it saves `ent->use`/`ent->touch`,
replaces `use` with an empty function, clears `touch`, calls the state machine,
then restores the original handlers and calls the original `use` only if the
state machine allowed the activation. This prevents the stock `use` from being
run twice or from running when criteria failed.

`G_Q3F_TouchEntity` decides the requested target state:

- `DISABLED`/`INVISIBLE`, or `usegauntlet` -> ignore the touch.
- Already `ACTIVE` and `retouch` set -> re-run the entity's `touch` directly
  after a criteria check (doors/plats), never a state change.
- `carryable` and state `INACTIVE`/`ACTIVE` -> request `CARRIED`.
- otherwise `INACTIVE` -> request `ACTIVE`; other states are ignored.
- If the requested state equals the current state, stop.

### 6.2 Legal transitions

Unless `force` is set, `G_Q3F_TriggerEntity` refuses (`g_q3f_mapents.c:1000`):

| From | Cannot go to |
| --- | --- |
| `DISABLED` or `INVISIBLE` | `ACTIVE`, `CARRIED` |
| `CARRIED` | `INACTIVE`, `DISABLED`, `INVISIBLE` |
| `ACTIVE` | `DISABLED`, `INVISIBLE` |

`force` is used by the engine-side auto-revert, `target_reset`, the delayed
goal spawn, and Lua helpers. Forced transitions also skip criteria and `give`.
The state loop guard (same millisecond, >100 changes) still applies.

### 6.3 Trigger order

For a non-forced transition, `G_Q3F_TriggerEntity` does, in order:

1. Reject during `level.ceaseFire`, and reject `CARRIED` outside the playing
   match state.
2. Resolve activator/entity display names for debug output.
3. No-op if there is no mapdata, if already in the target state, or if the loop
   guard trips.
4. Check the legal transition matrix above.
5. Evaluate `G_Q3F_CheckCriteria`. If it fails:
   - run the optional Lua `onfail` hook;
   - call `mapdata->statethink(..., -1, ...)` if present;
   - propagate `failtarget`;
   - return `qfalse`.
6. On success, for the "highest" state only (`ACTIVE` for normal entities,
   `CARRIED` for carryables), call `G_Q3F_MapGive`.
7. Run `statethink` if present. It may return a different state, the same state
   (abort), or a negative value (fail + `failtarget`). If the callback changed
   the state re-entrantly, abort the outer transition.
8. Commit `mapdata->state`, update the loop counter, send bot triggers, and
   broadcast state messages.
9. Save `lastTriggerer`; apply `hideactive`/`invisible` eType changes.
10. Apply `revealagent`: strip disguise/invisibility from the activator and
    schedule their auto-disguise.
11. Call the entity's own handler:
    - `CARRIED` -> `touch` (only if carryable);
    - `ACTIVE` -> `use` if present, otherwise `touch`; for carryables this is
      the drop path;
    - `INACTIVE`/`DISABLED`/`INVISIBLE` -> `think` if present (with rules about
      the pending think time), else clear `waittime`.
12. Update the HUD entity if this entity is `ET_Q3F_HUD`.
13. Propagate the target list matching the new state:
    `carrytarget`, `activetarget`, `inactivetarget`, `disabletarget`, or
    `invisibletarget`.

Note that the state is committed **before** the entity's own handler runs. A
`use`/`touch` function therefore sees the new state (this is intentional; Q3F
flag code relies on it).

### 6.4 `statethink` filters

`mapdata->statethink` is installed by specific entities:

| Entity | Function | Effect |
| --- | --- | --- |
| `func_commandpoint` | `G_Q3F_CommandPointStateThink` | `INVISIBLE` also clears `ownerteam`/`team` and becomes `INACTIVE` |
| `func_forcefield` | `G_Q3F_ForceFieldStateThink` | link/unlink the brush with visibility |
| `func_visibility` | `G_Q3F_VisibilityStateThink` | link/unlink the brush |
| `target_accumulator` | `G_Q3F_TargetAccumulatorStateThink` | increments/decrements `count`, broadcasts count-keyed messages/targets, always returns `INACTIVE` |
| `misc_matchtimer` | `G_Q3F_MiscMatchtimerStateThink` | start/stop the timer |
| `misc_stopwatch` | `misc_stopwatch_statethink` | timestamp handling |
| `func_rotating` | `G_Q3F_FuncRotatingStateThink` | stop/start rotation |

### 6.5 Propagation

`G_Q3F_PropogateTrigger` (`g_q3f_mapents.c:1636`) walks the key/pair list for
the state. Each key is a name; each value is the desired state plus an optional
`FORCE` flag. For every name it finds the entity array in
`level.targetnameArray` and calls `G_Q3F_TriggerEntity` for every entity in it.
A missing name is ignored.

Target syntax (`G_Q3F_ProcessStateString`, `g_q3f_mapents.c:73`):

```
targetname[=state][,targetname[=state]]...
```

- Default state is `active`.
- `=` may be followed by `~` to force the transition (`name=~inactive`).
- Unknown state names are fatal (`G_Error`).
- The list is consolidated and sorted by interned key pointer after parsing.

### 6.6 `waittime` and automatic reversion

After a non-forced activation to `ACTIVE` through touch or use, and provided
`waittime` is not already `-1`, `G_Q3F_TouchEntity`/`G_Q3F_UseEntity` set:

```
waittime = level.time + ent->wait + ent->random * crandom()
```

`G_RunFrame` checks every entity each frame (`g_main.c:2274`): if mapdata state
is `ACTIVE`, `waittime > 0`, and `waittime <= level.time`, it calls a **forced**
`INACTIVE` transition. That is how doors close and how flags return.

`waittime = -1` (set by movers while in motion) suppresses this. `wait` is in
seconds in the spawn key, converted to milliseconds by each spawn function.

Automatic reversion bypasses criteria and the transition matrix (it is forced).
This is by design, but it means Lua `checkcriteria` cannot veto a timer-driven
revert.

### 6.7 Loop protection

`mapdata->statechangetime` / `statechangecount` allow at most 100 state changes
for one entity within the same `level.time` millisecond. Beyond that, the
trigger is dropped with a console message. This protects against circular
target chains such as A activates B activates A.

---

## 7. Goals

### 7.1 `func_goalinfo`

`SP_Q3F_func_goalinfo` (`g_q3f_mapents.c:2988`):

- Requires mapdata; otherwise freed.
- Sets `r.contents = CONTENTS_TRIGGER`, `s.eType = ET_Q3F_GOAL`,
  `goalType = GOALTYPE_GOALINFO`, model/shader, default bounds
  `-15 -30 -30` to `15 15 15`.
- `touch` is a small function that runs the Lua `touch` hook and schedules the
  entity's respawn (`nextthink = level.time + wait + random`).
- `think` moves a hidden `ACTIVE` goalinfo back to `INACTIVE` (restoring
  visibility and firing the Lua `materialize` hook).
- `delayfirstspawn` starts it as hidden `ACTIVE` for 45-60 seconds.
- `G_Q3F_SetupSimpleShader` applies an explicit `simpleshader` first, then a
  model-to-shader fallback table for well-known goal models (flags, diamond/new/
  cross goal flags, keycards, shells/nails/cells/rockets ammo boxes, medium/mega
  health, backpacks, powerups, armour). The table includes the `etf_cathedrals`
  cross flags and uses the correct `redkey_safe`/`bluekey_safe`/`greenkey_safe`/
  `yellowkey_safe` names.

A goalinfo is effectively a brushless trigger with a model. It is used for
capture points, button-like objectives, and "you win" volumes.

### 7.2 `func_goalitem` (flags and carryables)

`SP_Q3F_func_flag` (`g_q3f_flag.c:162`):

- Requires mapdata; sets `ET_Q3F_GOAL`, `goalType = GOALTYPE_GOALITEM`,
  `CONTENTS_TRIGGER`, default bounds `-30 -30 -30` to `30 30 30`.
- Forces `Q3F_FLAG_CARRYABLE`.
- Reads presentation keys from `other`: `simpleshader`, `light`, `_color`,
  `sparkle`, `sparklescript`, `sparkleshader`, `speedscale`,
  `bouncefactor`, `netname`.
- Uses the shared `G_Q3F_SetupSimpleShader` helper/table for the cg_simpleItems
  icon fallback; an explicit `simpleshader` still wins.
- `touch` (`Q3F_func_flag_touch`) is only reached after criteria passed:
  clears the trigger contents/bounds, sets `r.ownerNum`, `s.otherEntityNum`,
  `activator`/`parent`, applies the speed scale, and refreshes HUD icons.
- `think` (`Q3F_func_flag_think`) implements dropped (`ACTIVE`) and returning
  (`INACTIVE`) behaviour, including the shrink animation and speed-scale
  recalculation.
- `G_Q3F_DropFlag` throws the item with gravity/bounce; `G_Q3F_RunGoal` runs
  every goal each server frame to evaluate trajectory, collision, expansion,
  and the no-drop volume check.

Carried goals are rendered by `CG_Q3F_Goal`; the carrier is encoded in
`s.otherEntityNum`. `EF_Q3F_SHOWCARRY` draws the item on the player.

### 7.3 Typical flag state flow

Assuming a standard CTF flag with `carryable` and the usual target lists:

```
INACTIVE (at base, visible)
  | player touches, criteria pass
  v
CARRIED (carrier; carrytarget fires)
  | carrier dies / presses drop / map forces drop
  v
ACTIVE (on ground, physics; activetarget fires)
  | wait expires, or G_Q3F_DropAllFlags/forced return
  v
INACTIVE (back at base; inactivetarget fires)
```

Capture is usually implemented by a goalinfo or trigger at the base that
requires the flag via `checkstate`/`holding` and awards `teamscore` through
`give`. The exact target graph is map data, not engine code.

### 7.4 HUD icons

`func_hud` (`SP_Q3F_func_hud`, `g_q3f_specents.c:775`) builds a HUD element:

- `slot` selects one of `Q3F_SLOT_MAX` HUD slots; required.
- `scale` sets `s.apos.trBase[0]`.
- `color` / `_color` sets the base colour.
- Per-state keys `<state>_model` and `<state>_shader` are precached at spawn by
  `G_PrecacheHud`.
- `G_Q3F_UpdateHUD` picks the model/shader for the current state, chooses a
  colour (explicit, single allowed team, or owner team), sets `s.modelindex2`
  to the allowed-team mask, and builds a 32-byte player-visibility mask.
- The player mask is not a separate field. It is packed into 32 bytes spread
  across `s.time2`, `s.origin`, `s.origin2`, `s.angles`, `s.angles2`,
  `s.powerups`, `s.otherEntityNum`, `s.otherEntityNum2`, and `s.legsAnim`.
  `CG_Q3F_Hud` unpacks those fields back into the mask. This is why one HUD
  refresh touches a large part of an entity state (section 13).
- `G_Q3F_UpdateHUDIcons` walks `level.hudHead` and refreshes every HUD when
  flags change, players change class, etc.

`G_Q3F_HUDTimersLinkAll` associates flags/movers/trigger volumes with HUD timer
icons in one post-spawn pass. It first prefers a direct HUD target, then follows
relay entities' `activetarget` chains up to a small depth; this covers maps such
as `etf_bringit` where the path is `func_goalitem` -> `info_notnull` ->
`func_hud`. Hidden HUDs and hidden owners are recognized through
`mapdata->origetype` (`ET_INVISIBLE` plus the saved type); bringit's `watchflag`
starts `initialstate invisible` and is still linked. The linked `hud_ent` only
drives the flag/mover's own start/stop countdown; separate clock HUDs such as
`misc_matchtimer` keep their own `EF_Q3F_HUD_CLOCK` path. On bringit, for
example, the matchtimer owns the spawn/score clock while the linked `flaghud`
shows the return countdown after a drop. The pass can reset existing timer state at
map start or preserve it when relinking after `target_reset`. Owners use
`G_Q3F_HUDTimerStart(owner, endTime)` and `G_Q3F_HUDTimerStop(owner)`, which set
`hudTimerActive`/`hudTimerEnd` on the HUD. The absolute end time is encoded into
`s.constantLight` together with `EF_Q3F_HUD_TIMER`; the separate clock-timer
variant still uses `EF_Q3F_HUD_CLOCK` plus `modelindex`/`constantLight`. The old
magic `flags` marker and `soundLoop` reuse are gone.

### 7.5 `flaginfo`

`G_Q3F_FlagInfo` (`g_q3f_flag.c:56`) is invoked by the `flaginfo` client
command (`g_cmds.c:4004`). It scans all entities above the body-queue range
with `Q3F_FLAG_FLAGINFO`, picks the first matching message for the viewer's
effective team, and sends one `finfo` command containing the assembled text.

Key selection order per entity state:

1. `<state>_<team>_flaginfo` for the viewer's actual or followed team.
2. `<state>_team_flaginfo` if the viewer is on the same team as the carrier.
3. `<state>_nonteam_flaginfo` otherwise.
4. `<state>_flaginfo` global fallback.

The message is rendered with `G_Q3F_MessageString`, so all tokens below work.

---

## 8. Messaging

### 8.1 State key generation

`G_Q3F_StateMessage` (`g_q3f_mapents.c:1318`) calls `G_Q3F_StateBroadcast` three
times, once per media suffix: `_message`, `_sound`, `_dict`.

For a normal state change, the key names are built from
`q3f_statestrings[state]`:

| Slot | Key | Audience |
| --- | --- | --- |
| 0 | `<state><suffix>` | the querier, plus spectators following them |
| 1 | `<state>_team<suffix>` | the querier's team, excluding the querier |
| 2 | `<state>_nonteam<suffix>` | other teams, plus spectators following other teams/free spectators |
| 3 | `<state>_all<suffix>` | every connected client (single broadcast, including free spectators) |

Examples: `active_message`, `inactive_team_message`, `carried_nonteam_sound`,
`active_all_dict`.

The "prefix" form is used for kill/use/restore/count messages. It builds
`<prefix><suffix>`, `<prefix>_team<suffix>`, `<prefix>_nonteam<suffix>`,
`<prefix>_all<suffix>`, and, unlike the normal form, per-team keys
`<prefix>_red<suffix>`, `_blue_`, `_yellow_`, `_green_` (indices 4-7).

Known prefixes:

| Prefix | Source | Example key |
| --- | --- | --- |
| `kill` | `G_Q3F_KillMessage` | `kill_message`, `kill_red_sound` |
| `use` | goalitem `useflag` command | `use_message`, `use_all_dict` |
| `health` | `func_damage` at full health | `health_message` |
| `damage` | `func_damage` destroyed | `damage_message` |
| `restore` | `func_damage` restored | `restore_message` |
| decimal count | `target_accumulator` | `3_message`, `3_all_sound` |

Broadcast types:

- `Q3F_BROADCAST_TEXT` -> `print` or `cp` server command (reliable).
- `Q3F_BROADCAST_SOUND` -> `play <soundindex>` (reliable) for most audiences;
  the non-forced `_all_sound` slot is sent once as an `EV_GENERAL_SOUND` event.
- `Q3F_BROADCAST_DICT` -> `playstring <text>` (reliable).

A leading `~` on the stored message value sets `Q3F_VFLAG_FORCE`, which makes
text use `cp` (centre print) rather than `print`, and makes `_all_sound` use
per-client `play` rather than the event. For `give` values, `~` means "ignore
the normal maximum".

### 8.2 Message tokens

`G_Q3F_MessageString` (`g_q3f_mapents.c:2575`) expands `%` and `$` tokens.
Case selects the entity: **lowercase refers to the querier (the viewer),
uppercase refers to the activator** (the player who caused the event). For
state messages the two are usually the same entity.

| Token | Expands to |
| --- | --- |
| `%n` / `%N` | Player name (querier / activator); for non-clients, a `netname` key or classname |
| `%h` / `%H` | Health |
| `%a` / `%A` | Armour |
| `%l` / `%L` | Current location |
| `%d` / `%D` | Death location |
| `%r` | Last reported location |
| `%p` | Location the player is facing (traced forward) |
| `%t` / `%T` | Team description (e.g. "Red Team"); also owner team for entities |
| `%c` / `%C` | Team colour name (e.g. "red") |
| `%g` / `%G` | Disguise description ("invisible Red Team Soldier" / "undisguised") |
| `%s` / `%S` | Player class title |
| `%e` | Entity state string (`inactive`, `active`, ...) |
| `%x` | The fixed `EntityMessage` buffer set by `G_Q3F_EntityMessage` |
| `%1` ... `%9` | Shorthand for the "other" entity (activator when lowercase would be querier) |

Unknown `%X` sequences are passed through so they can still be consumed by
`va()` formatting. `^` colour codes are preserved, with a 32-entry stack so
`^*` restores the previous colour.

The output buffer is a single 32000-byte static (`messagestringbuff`), so the
returned pointer is only valid until the next call.

### 8.3 `give` messages and death messages

`give` itself does not send messages; the map's `*_message` keys do. The goal
`useflag` command (`G_Q3F_FlagUse` path in `g_q3f_flag.c:706`) triggers
`use_message`/`use_sound`/`use_dict`, optionally with `usetarget`, `usegive`,
and `useteamscore` keys.

`G_Q3F_KillMessage` broadcasts `kill_*` keys to the victim, the victim's team,
non-team players, and everyone, using the attacker as activator. This is why
kill messages support both `%N` (attacker) and `%n` (victim).

---

## 9. The `give` system

`G_Q3F_MapGive` (`g_q3f_mapents.c:1965`) runs on the "highest" state
transition, after criteria pass. It is also called directly by command-point
pulses (with `pulsegive`) and by Lua.

Affected players:

- By default, only the activator.
- `affectteam` adds the activator's team.
- `affectnonteam` adds every other team.
- `affectteams "red,blue"` adds explicit teams.
- `effectradius N` applies to players within N units, with linear falloff.
- `environment` restricts to players in the same water/non-water state.
- `lineofsight` requires a clear `MASK_SOLID` trace.
- `holding` / `notholding` / `clientstats` are re-checked per candidate player.

`give` grammar (`G_Q3F_ProcessGiveString`). The key is everything before `=`;
the operator characters live in the value, so the spellings are
`stat=value`, `stat=+value`, `stat=-value`, `stat=~value`, and `stat=value!`:

```
stat=value[,stat=value]...
stat=+value   add to current
stat=-value   subtract
stat=~value   force past the normal maximum
stat=value!   use the class maximum instead of the literal value
```

`~` and `!` are scanned anywhere in the value, so `health=~30` and
`health=30!` are both valid; only one number is read. The common spelling for
the class maximum is `health=!`, since the number is ignored once `!` is seen.

Recognised `give` stats (36): `health`, `armor`, `ammo_shells`, `ammo_nails`,
`ammo_rockets`, `ammo_cells`, `score`, `gren1`, `gren2`, `quad`, `regen`,
`flight`, `battlesuit`, `invis`, `speed`, `armortype`, `aclass_shell`,
`aclass_nail`, `aclass_explosive`, `aclass_shock`, `aclass_fire`,
`aclass_all`, `ammo_medikit`, `ammo_charge`, `invuln`, `aqualung`,
`ceasefire`, `aclass_bullet`, `ammo_bullets`, `damage`, `gas`, `stun`,
`flash`, `tranq`, `fire`, `disease`.

Notes:

- Powerup values are seconds; the code converts them to `level.time + ms`.
- `health` below the current value heals normally, but if the result is lower
  it is applied as damage (`MOD_UNKNOWN`) except when adding positive health
  above max.
- `damage` applies `G_Damage` directly; `~` adds `DAMAGE_NO_ARMOR`.
- `disease` toggles/gives disease; zero cures it and prints a message.
- `score` always adds; `~` without `+` resets the score first.
- `armortype` is implicit: if armour is given and `armortype` was not
  explicitly set, the class maximum armour type is used.
- `teamscore N` (a raw `other` key) is handled before `give`; it adds to the
  team score(s), updates ranks, and credits a capture event.
- Giving `gren2` shifts correctly; `gren1` keeps the high byte.

`G_Q3F_MapGive` ends by calling `BG_PlayerStateToEntityState` for each affected
player, so the change is replicated through the normal player entity delta.

---

## 10. Advanced entity catalogue

These are the map-scripting primitives built on the same state machine. Several
read their tuning keys directly from `mapdata->other`.

| Entity | File | Role |
| --- | --- | --- |
| `func_goalinfo` | `g_q3f_mapents.c:2988` | Touch-only goal volume with model/HUD; respawn timer |
| `func_goalitem` | `g_q3f_flag.c:162` | Carryable flag/objective with physics and drop/return |
| `func_commandpoint` | `g_q3f_specents.c:274` | Capturable point: sets `team` masks on `teamset`/`nonteamset`, pulses `pulsetarget`, expiry via `expiretarget`, optional `pulsecount`/`pulseteamscore`/`overrideteams` |
| `func_hud` | `g_q3f_specents.c:775` | HUD icon/status element (models/shaders per state, colour, slot, scale, team/held visibility) |
| `func_forcefield` | `g_q3f_specents.c:3325` | Team/class/criteria-filtered collision brush; direction filter per axe-style `angles`; `detpipes` |
| `func_visibility` | `g_q3f_specents.c:3406` | Criteria/team/class/range-gated visible brush |
| `func_wall` | `g_q3f_specents.c:3198` | State-driven wall + area portal (hidden/disabled closes the portal) |
| `func_damage` | `g_q3f_specents.c:2427` | Damageable/regenerating objective; per-health `health_over_N_target`, `healthtarget`, `damagetarget`, `restoretarget`; criteria-filtered damage |
| `misc_onkill` / `misc_onprotect` | `g_q3f_specents.c:2785`, `2836` | Per-kill criteria and message/trigger chains; supports attacker and victim criteria, same-team/same-class, range/LOS |
| `target_accumulator` | `g_q3f_specents.c:3544` | Integer counter: `increment`, `failincrement`, `initialvalue`, `target_<count>`; always returns to `INACTIVE` |
| `target_cycle` | `g_q3f_specents.c:1745` | Cycles to the next matching player using `cycleallowteams`, `cycleallowclasses`, `cycleholding`, `cyclenotholding`, `cycleclientstats`, `cycletarget`, `cyclefailtarget` |
| `target_reset` | `g_q3f_mapents.c:3227` | Kills and respawns every `resetable` target from its saved spawn keys |
| `target_command` | `g_q3f_specents.c:1443` | Touch-run restricted console commands: `map`, `nextmap`, `intermission`, `ceasefire` |
| `misc_matchtimer` / `misc_stopwatch` | `g_q3f_specents.c:3799`, `4076` | HUD timer drivers |
| `misc_blackhole` | `g_q3f_specents.c:4015` | Removes entities by type/team/class in a volume |
| `misc_flamethrower` | `g_q3f_specents.c:4624` | Map-placed flame emitter |
| `misc_disableweapons`, `misc_classlimits`, `misc_changeclass`, `misc_setweapons` | `g_q3f_specents.c` | Server-rule/loadout entities |
| `func_damage` / `misc_beam` / `func_explosion` / `target_semitrigger` | `g_q3f_specents.c` | Remaining utility entities |

A few details worth knowing:

- `target_accumulator` broadcasts `"<count>_message"` etc. and triggers
  `target_<count>`; this is how maps build phase/counter logic without code.
- `target_cycle` passes the matching player as the activator to the target
  chain, not the entity that touched the cycle. The fail branch gets the
  original toucher.
- `misc_onkill` keeps a linked list (`level.onKillHead`) and evaluates every
  inactive on-kill entity per death. This is a per-kill scan of map entities,
  not per-frame.
- `func_damage` thinks once per second and checks `health_over_N_target` for
  every value crossed since the last think, so a large health jump can fire
  many target entries in one think.

---

## 11. Integration with stock ET

The system is not a parallel entity system; it hijacks the normal entry points:

| Stock path | Redirect |
| --- | --- |
| `G_UseTargets` (`g_utils.c:269`) | Looks the target up in `level.targetnameArray`, not `G_Find`, so `groupname` aliases and multiple entities per name work; each use goes through `G_Q3F_UseEntity`. |
| Player touch (`g_active.c`) | Every entity touch goes through `G_Q3F_TouchEntity`, which applies map criteria and maps the touch to a state. |
| `target_relay` (`g_target.c:377`) | The random-target branch uses `G_Q3F_UseEntity`. |
| Damage (`g_combat.c`) | `usegauntlet` and `ET_MOVER` branches go through `G_Q3F_UseEntity`. |
| Doors/plats (`g_mover.c`) | The generated trigger brush copies the door's mapdata and gets `retouch`; state changes drive open/close. |
| Trains (`g_mover.c`) | Path target selection skips `DISABLED`/`INVISIBLE` nodes. |
| `trigger_multiple` | Still has its own wait logic, but its targets are resolved through the extended lookup; HUD timer hooks use `hud_ent`. |

Two direct results:

- Existing ET maps that use plain targetnames keep working. A targetnamed
  entity silently gains mapdata and therefore gains `EF_Q3F_UNPREDICTABLE`, but
  with no extended keys its criteria are empty and its transitions are the
  normal `INACTIVE` <-> `ACTIVE` cycle.
- A mapper cannot opt an entity out of the extended path by using a stock
  targetname; it is always in the extended target array.

---

## 12. Correctness and robustness notes

These are observations from the static read. Items 1, 2, 3, 4, 5, 6, 7, 8, 9,
11, 12, 17, 19, 20, 21, 22, and the gameindex half of 23 have been fixed; the
rest are unchanged.

1. **Mapdata copy/free (fixed).** `G_Q3F_CopyMapData`
   (`g_q3f_mapents.c:702`) now copies `holding`, `notholding`, `checkstate`,
   and `clientstats` in addition to the six target arrays, `give`, `other`, and
   `groupname`, and frees any existing destination mapdata first. It
   deliberately does not copy runtime state (`state`, `waittime`,
   `lastTriggerer`, `statethink`); a generated helper trigger starts
   `INACTIVE` with `origetype = -1`. `G_Q3F_FreeMapData`
   (`g_q3f_mapents.c:676`) now also destroys `holding`, `notholding`, and
   `checkstate`, closing the leak.

2. **Flag drops executed `G_Q3F_DropFlag` twice (fixed).** `G_Q3F_DropFlag`
   now checks the state at the top (`g_q3f_flag.c:475`). If the flag is still
   `CARRIED`, it asks `G_Q3F_TriggerEntity` for the `ACTIVE` transition and
   returns immediately. The state machine's `ACTIVE` branch then re-enters
   `G_Q3F_DropFlag` with the state already `ACTIVE`
   (`g_q3f_mapents.c:1193`), so the drop setup, HUD timer, speed-scale update,
   throw animation, event-log entry, and `ondrop`/`onloseitem` hooks run exactly
   once. A refused transition (ceasefire, failed criteria, loop guard) now
   leaves the flag carried instead of partially dropping it.

3. **`_all` was not multicast (fixed).** `_all_message`, `_all_dict`, and
   forced `_all_sound` now use a single `trap_SendServerCommand(-1, ...)`.
   Querier/team/non-team and specific-team audiences still use per-client loops
   because they are subsets. Unforced `_all_sound` keeps its existing
   `EV_GENERAL_SOUND` entity-event path.

4. **The `_all` audience is now everyone (fixed).** The broadcast reaches free
   spectators as well as team players and followers. The team/non-team/follow
   paths still handle their own targeted audiences.

5. **`clientstats gren2` (fixed).** It compared
   `ps.ammo[AMMO_GRENADES] & 0xFF00` with `gren2max` (typically 1-5)
   (`g_q3f_mapents.c:1816`), which is inconsistent with the byte packing. It
   now uses `( ammo >> 8 ) & 0xFF`, matching the low-byte handling of `gren1`;
   `give gren2` already shifted correctly.

6. **Powerup clientstats used absolute timestamps (fixed).** `quad`, `regen`,
   etc. compared `ps.powerups[]` (`level.time + duration`) against the map
   value. `G_Q3F_StatSecondsLeft` (`g_q3f_mapents.c:1720`) now converts the
   expiry to whole seconds remaining, rounded up; 0 means inactive. `quad>0`
   still means active, while `quad=30` is the 30-second mark and `quad<30`
   means less than 30 seconds left. `tranq` is converted the same way.
   `disease` remains a next-damage-tick timestamp because it is not a duration.

7. **`checknotheld` early-out (fixed).** `G_Q3F_CheckNotHeld`
   (`g_q3f_flag.c:671`) used to return `qtrue` as soon as one listed name was
   not held, so later held names were never checked. It now returns `qfalse` as
   soon as any named entity is held and only returns `qtrue` after all names
   have been checked. A missing targetname still fails closed.

8. **Out-of-bounds suffix checks (fixed).** `G_Q3F_ProcessMapField` used to
   compute `key + strlen(key) - 9`, `- 6`, and `- 7` before `strcmp` without
   checking that the key was long enough. It now caches `keylen` once and
   guards each suffix test with `keylen >= 9`, `>= 6`, and `>= 7`
   (`g_q3f_mapents.c:652`, `662`, `667`), so short unknown keys no longer read
   before the string.

9. **Command point team restore key (fixed).** The spawn function stored
   `initialallowteams` (`g_q3f_specents.c:346`), while the expiry path looked up
   a misspelled variant (`g_q3f_specents.c:186`). The lookup now uses
   `initialallowteams`, so an expiring command point restores its initial
   allowed-team mask instead of always clearing it to 0. The store path also
   converts an existing string value to `Q3F_TYPE_INTEGER` before overwriting
   the union, so a map-supplied key cannot leave a dangling string type.

10. **`G_Q3F_UseEntity` is re-entrancy sensitive.** It swaps `use`/`touch`,
    calls the state machine, then restores the saved pointers. A nested trigger
    that reaches the same entity during that window could restore stale
    handlers. This is acknowledged in the source comments as a "nasty hack".

11. **`G_Q3F_StateBroadcast` null-client queryent (fixed).** The player/team
    block and the text log paths now require `queryent && queryent->client`
    (`g_q3f_mapents.c:1418`, `:1581`, `:1625`), so a non-client querier skips
    the player/team/non-team audiences and only the `_all` broadcast runs.

12. **State-range check (fixed).** `G_Q3F_StateBroadcast` now rejects
    `state >= Q3F_NUM_STATES` (`g_q3f_mapents.c:1354`) as well as negative
    states, so `state == Q3F_NUM_STATES` can no longer index past
    `q3f_statestrings`.

13. **`G_Q3F_ProcessInitialStateString` forbids `ACTIVE` and `CARRIED`.**
    `initialstate` can only select `inactive`, `disabled`, or `invisible`;
    any other value is fatal. This is intentional: `ACTIVE` and `CARRIED`
    need runtime context (activator, holder, timers) that does not exist at
    spawn. A flag with no explicit `initialstate` starts `INACTIVE`.

14. **`state` is committed before handlers run.** Map `use`/`touch` functions
    see the new state. Code that checks the old state inside those handlers
    will be surprised. This is relied upon by the flag code.

15. **Automatic reversion is forced.** `G_RunFrame`'s `waittime` expiry passes
    `force = qtrue`, so it bypasses `checkcriteria`, the transition matrix, and
    Lua override. A map cannot keep a door open simply by failing criteria.

16. **HUD player-mask limits.** `PackHudData` / `ExpandHUDData` use
    `Q3F_NUM_HUDPLAYERS` (32) as both the mask size and the packing cap. The
    packer writes 32 bytes and then has one more `HUDCOPY` for `torsoAnim` that
    can never run, so that line is dead. On the client, `CG_Q3F_Hud` scans only
    `2 * sizeof(currentState.angles)` = 24 bytes of the mask when testing
    `holding`/`notholding` visibility, so entries in the last 8 bytes are
    ignored. This only matters on very large teams or 64-slot servers, but it
    is a hard limit worth knowing.

17. **On-kill victim criteria used the wrong object (fixed).**
    `G_Q3F_CheckOnKillCriteria` (`g_q3f_specents.c:2599`) tested
    `Q3F_FLAG_DISGUISECRITERIA` against `other->flags`, where `other` is a
    player, and read `Q3F_FLAG_ORCLIENTSTATS` from `other->mapdata->flags`,
    which is NULL for players. Disguise-aware victim criteria therefore never
    applied, and any map using `victimclientstats` or `attackerclientstats` on
    `misc_onkill`/`misc_onprotect` crashed on the first death evaluated against
    that entity. Both checks now use `killdata->flags`
    (`g_q3f_specents.c:2619`, `:2634`), matching the per-role
    `victimflags`/`attackerflags` parsed by `G_Q3F_OnKillCriteria`.

18. **`give` runs before `statethink`.** In `G_Q3F_TriggerEntity`, the `give`
    block is at `g_q3f_mapents.c:1044` and `statethink` is invoked at
    `g_q3f_mapents.c:1071`. A filter that rewrites or vetoes the transition
    therefore cannot stop the give. The visible case is
    `target_accumulator`: its `statethink` always rewrites `ACTIVE` to
    `INACTIVE`, but an accumulator with a `give` key still grants that give on
    every activation.

19. **HUD and on-kill list lifetime (fixed).** `G_FreeEntity` now calls
    `G_Q3F_UnlinkEntityLists` (`g_utils.c:505`,
    `g_q3f_specents.c:708`), which removes the entity from `level.hudHead` and
    `level.onKillHead` and clears any `hud_ent` pointers aimed at a freed HUD.
    `G_Q3F_UpdateHUDIcons` and `G_Q3F_UpdateHUD` also reject non-inuse or
    mapdata-less nodes. `SP_Q3F_misc_onkill` now inserts new on-kill entities
    into `onKillHead` directly (`g_q3f_specents.c:2833`), so `target_reset` and
    runtime spawns are linked while the map-start `G_Q3F_LinkOnKillChain`
    rebuild still works. `G_Q3F_FreeOnKillData` (`g_utils.c:506`) frees the
    per-role `g_q3f_onkill_t` criteria allocated by `G_Q3F_OnKillCriteria`,
    including `holding`/`notholding`/`target`/`clientstats`.
    `G_Q3F_HUDTimersLinkAll( qfalse )` restores flag/mover `hud_ent` links
    after `target_reset` without clearing active timer state; map start uses
    the same helper with `qtrue` to reset timer displays.

20. **Binary search one-past-end (fixed).** Both `G_Q3F_KeyPairArrayFind`
    (`g_q3f_mapdata.c:504`) and `G_Q3F_ArrayFind` (`g_q3f_mapdata.c:243`) now
    start with `max = array->max - 1` and loop while `min <= max`, so a lookup
    greater than every stored key stays inside `0..max-1`. This removes the
    one-past-the-allocation read for full arrays.

21. **Colour-stack off-by-one (fixed).** `G_Q3F_MessageString` declares
    `colourstack[32]` and starts `colourstacksize = 0`
    (`g_q3f_mapents.c:2583`). The guard is now
    `if ( colourstacksize < 31 )` (`g_q3f_mapents.c:2802`), so the 32nd nested
    colour is not pushed instead of writing one `int` past the array; the write
    itself remains at `g_q3f_mapents.c:2803`.

22. **Latent null assumptions in the trigger API (fixed).** `G_Q3F_UseEntity`
    now rejects a NULL attacker (`g_q3f_mapents.c:763`), `G_Q3F_TouchEntity`
    rejects a non-client toucher (`:815`), and the `G_Q3F_StateBroadcast`
    player/team and log paths guard `queryent` (`:1418`, `:1581`, `:1625`).
    These were crash paths rather than valid map behaviour; the rest of the
    trigger API still assumes valid entities.

23. **Gameindex range (fixed); duplicate target aliases (open).**
    `G_Q3F_ProcessGameIndexString` now rejects gameindex values outside the
    supported single-digit 1-9 range (`g_q3f_mapents.c:388`) before
    `1 << gameindex` (`:391`), so negative or double-digit values can no longer
    reach the shift. Separately, a targetname that is also listed as a
    groupname is still added to `level.targetnameArray` twice, so
    `G_UseTargets` fires it twice and `target_reset` can collect the same
    entity twice; the removal path only removes one copy. That needs a decision
    on whether aliases should be de-duplicated at add time or ignored when
    identical.

24. **Visibility restore condition uses `&&` instead of `||`.**
    `G_Q3F_TriggerEntity`'s restore branch tests
    `!(state == Q3F_STATE_INVISIBLE && (state == Q3F_STATE_ACTIVE && HIDEACTIVE))`
    (`g_q3f_mapents.c:1156`). A state cannot be both `INVISIBLE` and `ACTIVE`,
    so the inner expression is always false and the branch runs whenever
    `origetype != -1`. A forced `INVISIBLE` -> `ACTIVE` transition on a
    `hideactive` entity therefore restores visibility immediately instead of
    keeping it hidden. The normal no-op case is masked by the earlier
    `mapdata->state == state` return, but forced or chained transitions can
    reach it.

---

## 13. Performance analysis: can a flag event cause a lagometer spike?

This section is a **hypothesis list from static analysis**, not a profile. The
server was not run and no network captures were taken. Treat the ordering as a
guide for measurement, not a conclusion.

### 13.1 What is actually networked

Understanding what is and is not sent narrows the search:

| Data | Networked? | Notes |
| --- | --- | --- |
| `q3f_mapent_t`, key/pair arrays, groups, criteria | No | Server-only heap. More map keys do not enlarge snapshots. |
| `gentity_t` size | No | Server-side struct. |
| Goal entities (`ET_Q3F_GOAL`) | Yes | Position, model, owner, flags, sparkle, shrink times. |
| HUD entities (`ET_Q3F_HUD`) | Yes | `SVF_BROADCAST`; each refresh dirties a large tail of `entityState_t`. |
| Forcefields/visibility brushes | Yes | `ET_Q3F_FORCEFIELD` / `ET_Q3F_VISIBILITY`; brushing/linking changes PVS. |
| `EF_Q3F_UNPREDICTABLE` | Yes | One flag bit on every mapdata entity; constant. |
| State messages (`print`, `cp`, `play`, `playstring`) | Yes, reliable | One `trap_SendServerCommand` per recipient per key. |
| Configstrings (models/shaders/sounds) | Only on first use | Most goal/HUD assets are precached at spawn. Lua or new strings can add them at runtime. |

So "too much entity data" in the sense of the extended key/array structures is
**not** a network-size problem. The network-relevant costs are (a) entity
deltas for HUD/goal/mover entities and (b) reliable command bursts.

### 13.2 The cost of one flag pickup

`ClientImpacts`/`G_TouchTriggers` -> `G_Q3F_TouchEntity` ->
`G_Q3F_TriggerEntity(CARRIED)`:

1. `G_Q3F_CheckCriteria` - a handful of bit tests, plus group scans only if
   `holding`/`checkstate`/`clientstats` are configured.
2. `G_Q3F_MapGive` - usually returns early when there is no `give` key; with
   `affectteam`/`effectradius` it scans up to `level.maxclients`.
3. State commit, `G_Q3F_StateMessage` -> three broadcasts. For each found
   audience key this loops `level.maxclients` and issues individual reliable
   commands. Worst case with all four text/sound/dict slots defined is roughly
   `9 * level.maxclients` sends for one state change; a typical map defines one
   or two slots.
4. `Q3F_func_flag_touch` - model/bounds/owner changes, speed scale, and
   `G_Q3F_UpdateHUDIcons`.
5. `G_Q3F_UpdateHUDIcons` - walks every HUD entity and calls
   `G_Q3F_UpdateHUD`. Each update can scan up to `level.maxclients` when
   `holding`/`notholding` is configured, and rewrites the 32-byte packed HUD
   mask across many `entityState_t` fields.
6. Target propagation (`carrytarget`) recursively triggers further entities,
   each with its own message fan-out.

A drop used to be worse: `G_Q3F_DropFlag` ran twice. After the fix in item 2,
a drop performs one HUD sweep and one set of Lua hooks. A return-to-base still
runs `flag_think` inside the state transition and then continues the
propagation, which can also refresh the HUD more than once in the same event.

### 13.3 Ranked hypotheses

**H1 - HUD entity-state churn on every flag/class change.** `G_Q3F_UpdateHUD`
writes `modelindex`, `modelindex2`, `eFlags`, sometimes `constantLight`, and the
32-byte mask spread over `time2`, `origin`, `origin2`, `angles`, `angles2`,
`powerups`, `otherEntityNum`, `otherEntityNum2`, `legsAnim`. HUD entities are
`SVF_BROADCAST`, so every refresh is a delta to every client. Updating all HUD
icons on every pickup, drop, and return means several entity deltas in the same
server frame. A single byte change in a packed field can dirty a whole field in
the delta. This is the most plausible "entity data" contributor.

**H2 - Reliable command fan-out.** `G_Q3F_StateBroadcast` still sends
team/non-team/specific-team audiences per client; only `_all` is now a single
broadcast. Each `print`/`play`/`playstring` is a reliable server command, acked
by the client. A dozen to a few dozen reliable commands in one frame can delay
or fragment the next snapshot on a rate-limited connection, which is exactly
the kind of thing the lagometer shows as a spike. This is the most plausible
"server command" contributor outside the `_all` path.

**H3 - Duplicate work on the drop path (eliminated).** The old path ran
`DropFlag` twice, doubling HUD sweeps, speed-scale scans, Lua
`ondrop`/`onloseitem` hooks, and event-log entries. Item 2 removed the
re-entry; a drop now does one of each. This is no longer a candidate for the
lagometer spike.

**H4 - Per-frame criteria work in trigger volumes.** `G_TouchTriggers` scans a
box of +/-40 by +/-40 by +/-52 units around every player every frame; for a
`retouch` door/plat it also runs `G_Q3F_CheckCriteria` per touch. Standing in a
spawn/capture volume with `checkstate`/`clientstats` configured makes this run
continuously, independent of the pickup event. This is server CPU, not network,
but a server frame spike also shows up on the lagometer.

**H5 - Message rendering and logging.** `G_Q3F_MessageString` scans the format
string and walks location/team/class lookups per audience. `G_Q3F_StateBroadcast`
also calls `G_LogPrintf` for each text audience, and `G_Q3F_MapGive` calls
`CalculateRanks` for `teamscore`. These are small per event but add up when a
state change fans out.

**H6 - Runtime configstrings.** If a model/shader/sound string appears that was
not precached, `G_ModelIndex`/`G_ShaderIndex`/`G_SoundIndex` adds a configstring,
and the engine sends a new configstring block to clients. Stock goal/HUD assets
are precached at spawn (`G_PrecacheHud`, `_sound` keys), so this should be rare
without Lua or unusual map data. Worth confirming rather than assuming.

### 13.4 What is probably not the cause

- The size of `q3f_mapent_t` or the number of extended keys. They are not in the
  snapshot.
- The number of `mapdata->other` keys, unless they drive per-frame Lua or
  per-frame HUD updates.
- `flaginfo` itself. It runs only when the user issues the `flaginfo` command,
  not per frame.
- `G_Q3F_HUDTimersLinkAll`. It runs once at map start and again after
  `target_reset`, not per frame.
- Event logging, unless `g_eventLog` is enabled (default `0`). When enabled it
  performs cJSON allocation/free and synchronous file writes per goal event.

### 13.5 Measurement plan (before changing anything)

1. **Reproduce with debug output.** Set `g_mapentDebug 1` and take/drop a flag.
   The trigger trace prints each state transition, criteria pass/fail, and
   propagation. This shows whether the event is one transition or a chain.
2. **Separate the two costs.** Test on a map with no `*_message`/`*_sound` keys
   at all, then on a map with the usual four audiences. If the spike disappears
   without messages, H2 is confirmed before any code inspection.
3. **Count sends.** Temporarily instrument `G_Q3F_StateBroadcast` (a debug
   counter around `trap_SendServerCommand`) and `G_Q3F_UpdateHUDIcons` (number
   of HUD entities updated) per event. Do not ship the instrumentation; use it
   to size the burst in one frame.
4. **Count HUD entities.** Print `level.hudHead` length and mark which ones
   actually change during a flag event. If every icon is rewritten on every
   event, H1 is confirmed.
5. **Check snapshots, not just pings.** Use the engine's lagometer and
   `\netgraphs` / `\snaps`; a server-side frame hitch and a reliable-command
   burst look different. Compare a listen server (client and server on one
   machine) with a dedicated server and a real client.
6. **Scale players.** Repeat with 2, 8, 16, and 32 players/bots. H2 scales with
   `level.maxclients`; H1 scales with HUD entity count, not player count; H4
   scales with players standing in volumes.
7. **Build with PERFLOG.** `g_main.c:669` already has a `PERFLOG` block that
   logs `G_RunFrame`, `G_RunEntities`, and client think timing to
   `performance_game.log`. A coarse per-frame number is enough to tell whether
   the server is hitching at all.
8. **Check event log state.** Confirm `g_eventLog` is `0` during the test.
9. **Watch string growth.** `\game_strings` dumps the interned string tree.
   Dynamic keys or Lua-set names that keep growing are visible here.

### 13.6 Candidate mitigations (deferred)

These are directions to consider only after the measurements above. They are
listed for planning, not approved changes.

- **Coalesce HUD refreshes.** Mark HUD entities dirty during the frame and
  update each once at the end, instead of calling `G_Q3F_UpdateHUDIcons` from
  every flag path. This would reduce the remaining single drop sweep's cost.
- **Shrink HUD deltas.** Split static presentation (model index, colour, team
  mask) from dynamic data (timer/player mask), and only rewrite the dynamic
  fields that changed.
- **Fix the narrow correctness issues** that are cheap and isolated: the
  `checknotheld` early-out and the duplicate targetname/groupname aliasing
  described in item 23.
- **Do not remove `EF_Q3F_UNPREDICTABLE` casually.** It prevents client
  prediction of map entities; removing it changes behaviour beyond bandwidth.

---

## 14. Debugging cheat sheet

| Tool | Use |
| --- | --- |
| `g_mapentDebug 1` | Prints trigger/criteria/state decisions to the server console (`g_cvar.h:182`) |
| `\game_strings` | Dumps the interned string tree and refcounts (`g_svcmds.c:932`) |
| `\flaginfo` | Asks the server for the assembled flag status text |
| `PERFLOG` build | Logs `G_RunFrame` / `G_RunEntities` / client think timing |
| `g_eventLog 1` | Writes JSON goal/pickup/fumble/score events (off by default) |

When reading `g_mapentDebug` output, the lines are:

```
>>> Trigger: <activator> (<num>) => <entity> (<num>), attempting|forcing <state>. (<time>)
    Passed criteria.
    Processing 'give'.
    State set, state count <n>.
    Executing use/touch/think() function.
<<< Triggering further targets.
```

A long sequence between one `>>>` and the next is the chain to investigate for
fan-out.

---

## 15. Open questions

- How many HUD entities does a typical ETF map create, and how many of them
  actually change on a flag event? This determines whether H1 is worth
  addressing.
- Do public servers see the spike with `*_message`/`*_sound` keys stripped? This
  cleanly separates H2 from H1.
- Is the lagometer spike a server frame hitch (late snapshot) or a client-side
  reliable-command backlog? The two have different fixes.
- How often do maps use `holding`/`checkstate` on doors and HUD icons? Those
  turn the cheap criteria checks into per-player scans on every refresh.
- Are any servers running with `g_eventLog 1` or Lua scripts that add per-event
  hooks? Either would change the cost profile.

---

## 16. Related documents

- `docs/lua-scripting.md` - the optional Lua layer that attaches to this system
  by `targetname`/`groupname`, including its own performance and correctness
  notes.
- `docs/flame.md` - burn stacks, which interact with the `give fire`/`fire`
  clientstat paths.
- `docs/agentdata-removal.md` - agent state storage, relevant to
  `disguisecriteria` and the `%g` message token.

---

## Appendix A: worked examples

These are illustrative spawn-key sets, not complete `.map` syntax.

**Capture point (goalinfo)**

```
"classname"     "func_goalinfo"
"targetname"    "cp_red"
"groupname"     "cp_all"
"model"         "models/mapobjects/cp/cp.md3"
"allowteams"    "red"
"holding"       "red_flag"
"give"          "score=5"
"teamscore"     "1"
"activetarget"  "cp_light=active,cp_counter=active"
"inactivetarget" "cp_light=inactive"
"failtarget"    "cp_denied=active"
"active_message" "You captured the point."
"active_all_message" "Red has captured the point."
"active_sound"  "sound/world/capture.wav"
```

Note that `teamscore` is a separate raw key, not part of `give`. The point can
only be taken while the player is carrying `red_flag` (`holding`), and the
target chain drives a light, a counter, and a denial message.

**Carryable flag (goalitem)**

```
"classname"     "func_goalitem"
"targetname"    "red_flag"
"groupname"     "flags"
"model"         "models/flags/r_flag.md3"
"flags"         "showcarry,rotating"
"wait"          "30"
"carrytarget"   "red_flag_carried=active"
"activetarget"  "red_flag_dropped=active"
"inactivetarget" "red_flag_home=active"
"inactive_flaginfo" "The red flag is at $l."
"active_flaginfo"   "The red flag is at $l."
"carried_nonteam_flaginfo" "%N has the red flag at $l."
"carried_team_flaginfo"    "%N has the red flag at $l."
```

`wait` is the respawn delay after a drop. The `*_flaginfo` keys are picked up by
the `flaginfo` command, not by the state-message path.

**Criteria-filtered door**

```
"classname"     "func_door"
"targetname"    "vault_door"
"allowteams"    "red"
"allowclasses"  "engineer"
"flags"         "retouch,shootable"
"activetarget"  "vault_light=active"
"inactivetarget" "vault_light=inactive"
```

The generated door trigger inherits `team`, `classes`, `flags`, the target
arrays, and the `holding`/`notholding`/`checkstate`/`clientstats` criteria.
Runtime state (current state, `waittime`, last activator, and the `statethink`
filter) is not inherited; the helper trigger starts `INACTIVE`.

---

## Appendix B: key index

**Core keys (parsed into `q3f_mapent_t`)**

`activetarget`, `inactivetarget`, `disabletarget`, `invisibletarget`,
`carrytarget`, `failtarget`, `give`, `initialstate`, `groupname`, `flags`,
`allowteams` (alias `wf_team`), `allowclasses`, `gameindex`, `checkstate`,
`holding`, `notholding`, `clientstats`.

**Goal / goalitem**

`model` (stock), `mins`/`maxs` (stock), `simpleshader`, `light`, `_color`,
`sparkle`, `sparklescript`, `sparkleshader`, `speedscale`, `bouncefactor`,
`netname`, `usetarget`, `usegive`, `useteamscore`.

**HUD / panel**

`slot`, `scale`, `color`, `_color`, `<state>_model`, `<state>_shader`.
`func_visibility` uses `spectatorvis`, `distance`, and `alpha`.

**Command point**

`teamset`, `nonteamset`, `pulsetarget`, `pulsecount`, `pulsegive`,
`pulseteamscore`, `expiretarget`, `overrideteams`, `initialallowteams`.

**Accumulator**

`increment`, `failincrement`, `initialvalue`, `target_<N>`.

**Target cycle**

`cycleallowteams`, `cycleallowclasses`, `cycleholding`, `cyclenotholding`,
`cycleclientstats`, `cycletarget`, `cyclefailtarget`.

**func_damage**

`healthtarget`, `damagetarget`, `restoretarget`, `health_over_<N>_target`.

**misc_onkill / misc_onprotect**

`range`, `watch`, `watchrange`; `victimallowteams`, `victimallowclasses`,
`victimholding`, `victimnotholding`, `victimclientstats`, `victimtarget`,
`victimflags`; the `attacker*` equivalents for onprotect.

**Movers / sounds**

`sound` (target_push), `button_sound`, `reachstart_sound`, `reachend_sound`,
`leavestart_sound`, `leaveend_sound`.

**Other utility entities**

- `misc_blackhole`: `type`, `affectteams`, `affectclasses`.
- `misc_disableweapons`: `affectteams`, `affectclasses`, `effectradius`,
  `weapons`.
- `target_semitrigger`: `semitarget`.
- `target_reset`: uses the stock `target` key; the source comment mentioning
  `resettarget` is stale. Targets must also have the `resetable` flag.

**Message / flaginfo key families**

- State messages: `<state>_message`, `<state>_team_message`,
  `<state>_nonteam_message`, `<state>_all_message`, and the same for `_sound`
  and `_dict`.
- Prefix messages: `<prefix>_message` plus `_team`, `_nonteam`, `_all`, `_red`,
  `_blue`, `_yellow`, `_green`, and the `_sound`/`_dict` variants.
- Flaginfo: `<state>_flaginfo`, `<state>_team_flaginfo`,
  `<state>_nonteam_flaginfo`, `<state>_<team>_flaginfo`.
- Kill messages: `kill_message`, `kill_team_message`, `kill_nonteam_message`,
  `kill_all_message`, `kill_<team>_message`, and the `_sound`/`_dict` variants.

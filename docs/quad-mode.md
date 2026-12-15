# Quad mode

This document tracks the quad-mode implementation on `feat/quad-mode` and the
remaining work to switch prematch and halftime to the QWTF-Live
frozen-intermission model.

Status as of the frozen-prematch work (December 2026):

- The two-round attack/defend loop is implemented and all three modules build.
- Frozen prematch and halftime are implemented: players are spawned but frozen,
  and client-driven map interaction is blocked.
- The prematch journal and its hooks have been removed; round start uses the
  normal reset paths.
- The mode has not been playtested on a real ETF map yet.

## Target model

QWTF-Live (`ssqc/quadmode.qc` and the newer `ssqc/pug.qc`) keeps players out of
the world between rounds:

- Players are spawned but frozen during prematch and halftime.
- No combat, building, charging, item pickup, flag interaction, button/trigger
  use, or class-ability use during the break.
- Team and class selection still work.
- Round start performs a clean reset of flags, objectives, doors, buttons,
  breakables, runtime entities, HUD timers, and player state.
- No journal is needed because the break cannot change the map.

ETF keeps its own round rules (two rounds, score carry-over, early finish,
`g_quadMapReset`). The frozen model replaces the break behavior; the journal
has been removed.

## Current behavior

| Area | Today | Remaining target |
|---|---|---|
| Warmup / ready-up / prepare | Players spawn frozen; dead players respawn and freeze; team and class changes work. Combat, movement, and map use are blocked. | Same; no further change. |
| Halftime | Players stay spawned but frozen; dead players respawn and freeze; team and class changes work. | Same; no further change. |
| Map interaction | Client use/touch/trigger, flags, item pickup, and gameplay commands are blocked during the break. | Same. |
| Damage | All damage is blocked during the break. | Same. |
| Flags | All flag interaction is denied, including touch pickup. | Same. |
| Building / projectiles | Blocked by `PM_FREEZE` and the command/special guards; the sweep remains as a safety net. | Keep the sweep as a safety net. |
| Round start | Cleans up runtime entities and resets map entities directly. | Same. |
| Map state changes | Client changes are prevented; the round reset returns doors/buttons/breakables. Autonomous map-think changes rely on reset coverage. | Playtest map-specific reset coverage. |
| Event log | Quad transitions only write `G_LogPrintf` lines; `G_EventLog_RoundStart/RoundEnd` are never called. | Wire quad rounds into the existing event-log round hooks. |
| HUD | Warmup countdown, halftime banner, and round-start centerprint exist. | Keep the countdown and banner; verify frozen-player HUD/prediction behavior. |

## Progress snapshot

Done:

- [x] Two timed rounds with attacker/defender swap.
- [x] Only the defending flag, its goals, and its HUD icons are active.
- [x] Scores carry over; round 2 ends early once the first-half score is beaten.
- [x] Draw handling and final match result.
- [x] Halftime break with in-place round 2 start.
- [x] Round cleanup for flags, buildables, projectiles, grenades, dropped items,
      ammo boxes, and client state.
- [x] Doors, buttons, and breakable reset (`g_quadMapReset`).
- [x] Warmup spawn cleanup and HUD timer relinking.
- [x] Invalid-map fallback to a normal restart.
- [x] Freeze prematch and halftime.
- [x] Respawn dead players and freeze them during the break.
- [x] Deny client map/combat interaction and gameplay commands during the break.
- [x] Player-facing docs updated for the frozen-break behavior.
- [x] Remove the prematch journal and its hooks.
- [x] Simplify round transitions that depended on journal restore.

Remaining:

- [ ] Make the break phases explicit (single owner for deadlines/state).
- [ ] Wire the event log into quad rounds.
- [ ] Playtest the full loop on real ETF maps.

## Work plan

### 1. Freeze and interaction lock (P0)

Goal: during `G_Q3F_MatchInBreak()` (ready-up, warmup, prepare, and halftime),
a living player cannot move, fire, build, use, touch, or damage anything.

- [x] Add a single quad break check that applies to all connected, living
      players. Reuse `G_Q3F_MatchInBreak()` where possible.
- [x] Apply `PM_FREEZE` to players during the break.
      - `ClientTimerActions()` (`g_active.c`) currently resets `pm_type` to
        `PM_NORMAL` every second; the break check is applied there without
        overriding `PM_DEAD`, spectator states, or admin noclip.
      - `ClientThink_real()` (`g_active.c`) sets `PM_FREEZE` before `Pmove()`
        for newly spawned players and players who just changed class.
      - `ClientSpawn()` (`g_client.c`) leaves a player frozen when the spawn
        happens during a break.
      - `PM_FREEZE` already stops movement and weapon processing in
        `bg_pmove.c`; queued fire/teleporter events are also guarded in
        `ClientEvents()`.
- [x] Block all damage during the break in `G_Damage()` (`g_combat.c`).
      - The old PvP exception is gone; the break returns unconditionally.
      - `level.quadStarting` keeps round setup covered until the match state
        switches to playing.
- [x] Block client-driven map interaction.
      - `G_Q3F_UseEntity()` and `G_Q3F_TouchEntity()` (`g_q3f_mapents.c`) now
        return false for every break interaction.
      - `G_Q3F_TriggerEntity()` player-driven activations are blocked during
        the break, while round setup and resets are allowed through.
      - `G_TouchTriggers()` and `ClientImpacts()` (`g_active.c`) skip the
        frozen player's touch list. This covers item pickup, jump pads,
        teleporters, hurt triggers, and doors.
      - Flag commands and the remaining gameplay commands are blocked in
        `g_cmds.c`.
- [x] Block building and class abilities.
      - `PM_FREEZE` covers firing, but the non-pmove paths are also gated:
        Engineer build/destroy/supply, charges/detonation, ammo drops, Recon
        and Agent special commands, disguise, and `UCMDF_SPECIAL`.
- [x] Keep team and class changes usable during the break.
      - `SetTeam()` and the class menu still work; spawn-point triggers are
        suppressed and the player is re-frozen after the class spawn.
- [x] Dead players respawn automatically during a break and are frozen
      immediately. Halftime clears the round-1 respawn/kill delay; prematch
      respawns dead players as soon as their normal respawn delay expires.
      A failed spawn is retried rather than leaving the player dead.
- [x] Verify spectators and admin spectators are unaffected. Spectator
      teleporter/fly-by handling bypasses the break guards.

Implementation notes:

- The break state is derived from `G_Q3F_MatchInBreak()`; no new phase flags
  were added yet.
- `G_Q3F_QuadFreezeClients()` freezes everyone immediately when halftime starts
  instead of waiting for `ClientTimerActions()`.
- `PM_FREEZE`, touch/use/trigger guards, gameplay-command guards, and
  spawn-point trigger suppression cover the frozen break.

### 2. Remove the prematch journal (done)

Goal: delete the journal once the frozen break makes client-driven map mutation
impossible.

- [x] Removed `prematchSnapshot_t` and
      `G_Q3F_PrematchJournalRecord/Free/Restore()` from `g_q3f_quad.c`.
- [x] Removed `prematchJournal` and `prematchRestoring` from `level` in
      `g_local.h`.
- [x] Removed journal calls from:
      - `g_q3f_mapents.c` (use, touch, trigger, and target mutations)
      - `g_q3f_specents.c` (goal/command-point mutations)
      - `g_mover.c`
      - `g_items.c`
      - `g_utils.c` (freed-entity capture)
- [x] Removed `G_Q3F_PrematchRecreateFromSpawnVars()` from `g_spawn.c` and its
      declaration in `g_q3f_quad.h`. The normal
      `G_Q3F_KillAndRecreateEntity()` path is still used by round reset.
- [x] Removed journal restore calls and failure logging from
      `G_Q3F_QuadSetRound()`, `G_Q3F_QuadStartMatch()`, and the halftime
      cleanup path.
- [x] Kept the parts that serve round reset:
      - `G_Q3F_QuadIsMoverResetable()`
      - `G_Q3F_QuadIsResetableMapEnt()`
      - `G_Q3F_QuadResetMapEntities()`
      - `level.quadResetEnts` and the validation-time snapshot list
      - `mapdata->spawVars` capture for resetable map entities
      - `G_Q3F_KillAndRecreateEntity()`
- [x] Kept `G_Q3F_QuadCleanupRuntime()`, `G_Q3F_QuadCleanupClients()`,
      `G_Q3F_QuadFreeWarmupSpawns()`, and HUD timer relinking as safety nets.
- [x] Confirmed no `prematchJournal`, `PrematchJournal`, or
      `prematchRestoring` references remain.

Result: about 300 lines removed from the quad implementation and its hooks.

Remaining risk: map thinks that run without player input are no longer rolled
back at round start; they rely on the round reset. Playtest maps with autonomous
doors, command points, or timers.

### 3. Round lifecycle and break flow (P1)

- [ ] Make the break phases explicit. Today the flow mixes `g_matchState`,
      `level.quadHalftime`, `level.quadHalftimeEnd`, and `level.warmupTime`.
      Consider a small quad phase value with absolute deadlines so entering and
      leaving a break has one owner.
- [x] Prematch flow:
      - `MATCH_STATE_WAITING` / `READYUP` / `WARMUP` / `PREPARE` freeze players.
      - Warmup expiry calls `G_Q3F_QuadStartMatch()` and round 1 starts in
        place; round start unfreezes and respawns everyone.
      - Ready-up disabled (`MATCH_MODE_NOREADYUP`) and warmup timer changes keep
        working.
- [x] Halftime flow:
      - Enter halftime, clean up round 1, freeze players, keep the countdown.
      - When the timer expires, run round 2 setup, respawn everyone, apply
        objectives, and unfreeze.
      - Halftime still finishes even if every player disconnects
        (`CheckMatches()` calls `G_Q3F_QuadThink()`).
- [x] Late join / team change / class change during a break spawn frozen, allow
      team/class selection, and suppress spawn-point triggers.
- [x] Round reset policy:
      - Flags, goals, doors/buttons, breakables, movers, and runtime entities
        are reset at round start.
      - Autonomous map thinks/command-point timers rely on that reset rather
        than rollback; this needs playtest coverage on real maps.
- [x] Existing early second-half finish, draw result, invalid-map fallback,
      `g_quadAttackFirst`, `g_quadHalftime`, and `g_quadMapReset` are unchanged.

### 4. Match reporting and HUD (P2)

- [ ] Call `G_EventLog_RoundStart()` when a round starts and
      `G_EventLog_RoundEnd()` when round 1 ends and when the match ends.
- [ ] Call `G_EventLog_TeamScores()` at halftime and match end.
- [ ] Check `G_EventLog_GameStart()` timing; it currently runs from the first
      `G_EventLog_PlayerStart()` as a workaround.
- [ ] Verify the cgame displays the frozen break correctly: warmup countdown,
      halftime banner, round-start centerprint, and no "dead" or respawn prompt
      while frozen.
- [ ] Add a round number / role indicator only if the playtest shows it is
      needed; QWTF-Live shows more status than ETF currently does.

### 5. QWTF-Live parity backlog (P3, separate from the freeze migration)

These are not required to make the frozen prematch/intermission model work, but
they remain gaps against QWTF-Live's full quad/pug feature set:

- [ ] Configurable round count and round time (ETF is hardcoded to two rounds).
- [ ] `fo_roundchange`-style map groups for round-specific goals, walls,
      spawns, plats, and control points.
- [ ] Attack/defence role tables, per-role class/grenade/detpipe limits, and
      respawn delay.
- [ ] All-time attack/defence team swapping, roster locks, and reconnect
      handling.
- [ ] Admin controls: force next round, set round time/score, status dump.
- [ ] Match telemetry beyond the event log (per-round stats baselines,
      announcements, MVD hooks).

Do not mix these into the freeze change unless the scope is deliberately
expanded.

### 6. Verification (P0)

- [x] Build all three Release x64 modules:
      `cmake --build build --config Release --parallel`.
- [x] Format touched C files with the pre-commit clang-format pin.
- [ ] Playtest on at least one ETF map:
      - Warmup and ready-up are frozen; no movement, firing, building, item
        pickup, door/button use, trigger firing, or damage.
      - Team and class changes work while frozen and do not fire spawn triggers.
      - Round 1 unfreezes, respawns, applies objectives, and starts the timer.
      - Round 1 end enters halftime, freezes players, and cleans up.
      - Round 2 resets doors/breakables/flags, respawns, swaps roles, and
        unfreezes.
      - Late join, disconnect, and reconnect during each phase.
      - All players leave during halftime and during warmup.
      - Early second-half finish, draw, and time-limit finish.
      - `map_restart` during a break and invalid-map fallback.
- [ ] Confirm the event-log JSON contains round start/end and final scores.
- [x] No `prematchJournal`, `PrematchJournal`, or `prematchRestoring`
      references remain.

## Decisions

1. **Break presentation:** resolved - players stay spawned and frozen at warmup
   spawns; the class menu and scoreboard stay available.
2. **Warmup gameplay:** resolved - ready-up plus the frozen warmup replaces the
   old "fight for fun" warmup.
3. **Reset-only guard:** resolved - the unconditional break damage return
   replaced `level.prematchRestoring`.
4. **Scope:** roles, all-time team swapping, map-group round changes, and admin
   controls stay in the P3 backlog for now.

## Remaining for done

- [ ] The full match flow works on a real ETF map, including late joins,
      disconnects, early finish, draw, and time limit.
- [ ] Event-log round entries match the new behavior.

## Reference

QWTF-Live implementation, for comparison (not copied into this tree):

- `ssqc/quadmode.qc` - legacy two-round flow, roles, map groups, telemetry.
- `ssqc/pug.qc` - newer self-contained phase machine, prematch ready/countdown,
  frozen world reset, admin controls, stats.
- `ssqc/clan.qc` - prematch timer/countdown flow.
- `ssqc/roles.qc` - attack/defence role settings and hidden-flag helpers.

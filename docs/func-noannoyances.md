# `func_noannoyances` — analysis, issues, and optimisation options

Status: §5 items 1-4, 6 and 7 were implemented on 2026-12-13; everything else is
analysis only with no code changed. Findings are from static reading of the
sources listed below; no in-game profiling was done. The cost figures in §4 are
a static estimate, not a measurement.

Last reviewed: 2026-12-13

Scope: `qagame`'s `func_noannoyances` map entity — the array it builds at spawn,
the per-frame checks it drives, and whether it is worth keeping for future maps.
`func_nobuild` shares the same implementation and is covered where it matters,
because fixing one without the other leaves the shared bugs in place.

---

## 1. Verdict

**Keep it, but stop treating it as expensive.**

The entity does not cost enough to justify removal, and it is the only mechanism
mappers have for suppressing grenade/rocket spam in a corridor or spawn exit.
The `/* This is going to be expensive */` comments in `g_missile.c` and
`g_q3f_grenades.c` date from before the flag bitfield and the
`levelhasnoannoys` short-circuit existed; the actual cost today is a rounding
error (see §4).

What was worth fixing, in order — all four are implemented (§7):

1. A missing `type` key silently produced a zone that blocks nothing (§3.1).
2. Statics survived map changes with the allocator reset underneath them (§3.2).
3. The reject test inside `G_Q3F_NoAnnoyCheck` was in the wrong order, doing
   ~15x more AABB work than it needed to (§4.1).
4. At-rest projectiles were re-tested every frame forever (§4.2).

Implementing (3) and (4) turned up one more thing: every free-flying grenade was
tested **twice per frame with the same box**, because the check was duplicated
into both the impact and free-flight branches of `G_Q3F_RunGrenade`. The second
copy is gone (§4.2).

Everything else in §3 is minor and can be fixed opportunistically.

---

## 2. What it does today

### 2.1 Source map

| Location | Contents |
| --- | --- |
| `code/game/g_q3f_specents.c:1450-1663` | Whole implementation: `g_q3f_nobuild_t`, `G_Q3F_NoAnnoyCheck`, `SP_Q3F_func_noannoyances`, `G_Q3F_NoAnnoyFinish`, `G_Q3F_MapHasNoAnnoys` |
| `code/game/g_q3f_mapents.h:55-62` | `Q3F_NOANNOY_*` flag bits |
| `code/game/g_q3f_mapents.h:234-239` | Public API |
| `code/game/g_spawn.c:344-345` | `func_noannoyances` → `SP_Q3F_func_noannoyances` |
| `code/game/g_main.c:885-889` | Per-map finish/consolidate, sets `levelhasnoannoys` |

Call sites:

| Call site | Entity tested | When |
| --- | --- | --- |
| `g_missile.c:386-405` | `WP_*` missiles, `TR_LINEAR` | every frame, per missile in flight |
| `g_missile.c:468-487` | `WP_*` missiles, `TR_STATIONARY`/`TR_GRAVITY` | every frame, per resting/gravity missile |
| `g_q3f_grenades.c:1733-1760` | `Q3F_GREN_*` | every frame, per grenade |
| `g_q3f_grenades.c:1842-1872` | `Q3F_GREN_*` (spawn path) | once per thrown grenade |
| `g_items.c:1111-1124` | `FL_DROPPED_ITEM` backpacks | every frame, per moving item |
| `g_q3f_engineer.c:600` | autosentry footprint | once per build attempt |
| `g_q3f_engineer.c:2349` | supply station footprint | once per build attempt |
| `g_q3f_charge.c:368` | charge footprint | once per charge placement |

### 2.2 Data flow

`SP_Q3F_func_noannoyances` runs at map load. It:

- creates the shared array on first use,
- `trap_SetBrushModel()` so the engine fills in the brush bounds,
- copies `r.absmin`/`r.absmax` into a 32-byte `g_q3f_nobuild_t`,
- parses the comma-separated `type` key into a flag bitfield,
- appends the struct to `noannoyarray` as a raw `intptr_t`,
- frees the brush entity — the brush stops existing as a game entity and only
  its AABB survives.

`G_Q3F_NoAnnoyFinish` consolidates the array, and `G_Q3F_MapHasNoAnnoys` caches
the "does this map use the feature at all" answer in `levelhasnoannoys`, which
every per-frame call site tests first.

That design is sound: a bitfield instead of strings, a global boolean instead of
an array walk, and no entity to run each frame. The remaining problems are
details, not architecture.

---

## 3. Issues

### 3.1 Missing `type` is a silent no-op (correctness, mapper-facing) — fixed

`g_q3f_specents.c:1624` initialises `noannoy->flags = 0`, and only the key parser
ever sets bits. If the mapper omits `type`, or typos it (`types`,
`type_noannoy`), the lookup at `g_q3f_specents.c:1626` simply fails, the loop is
skipped, and `G_Q3F_ArrayAdd` stores a zone whose flags are 0.

`G_Q3F_NoAnnoyCheck` requires `ptr->flags & mask`, so the zone matches **nothing**.
There is no warning, no map error, and no way for the mapper to tell a working
zone from a broken one. The same bug exists in `SP_Q3F_func_nobuild`
(`g_q3f_specents.c:1519`/`1521`).

This is the single most likely way for a mapper to waste an afternoon.

Suggested fix (now applied): if the key is absent, warn and default to all
bits — matching the "no key means no restriction" convention the rest of the
map-entity system uses (`team` absent already means "all teams" via `-1`).

### 3.2 Array statics outlive the allocator (latent, high impact) — fixed

`noannoyarray` (`g_q3f_specents.c:1554`) and `nobuildarray`
(`g_q3f_specents.c:1456`) are file statics holding pointers into the game memory
pool. `typestrptr` (`g_q3f_specents.c:1457`) is shared by both entities. None of
the three is ever freed or reset — there is no `G_ShutdownGame` hook, and
`G_InitGame` does not clear them.

`G_InitGame` calls `G_InitMemory()` at `g_main.c:712`, which resets the free list
(`g_mem.c:255-266`) but does **not** zero the pool. So if the game module stays
resident across a map change:

- `G_Q3F_NoBuildFinish()` at `g_main.c:885` calls
  `G_Q3F_ArrayConsolidate()` on a stale pointer. That reads `array->max` and
  `array->used` out of memory the allocator has already handed to the new map,
  then `G_Free(array->data)` on a stale block whose size header may now belong
  to another allocation. The best case is `G_Error("Horrific error in mem code!")`;
  the worst case is silent pool corruption.
- `G_Q3F_MapHasNoAnnoys()` (`g_main.c:889`) reads `noannoyarray->used` from the
  same stale memory. A non-zero garbage value sets `levelhasnoannoys = qtrue`
  for a map with no zones at all, and every projectile tick from then on walks
  the stale array and dereferences `data->d.intdata` as a `g_q3f_nobuild_t *` —
  arbitrary memory reads, and projectiles/backpacks/charges deleted at random.

Whether this is live depends on the engine reloading the module between maps.
The rest of the codebase clearly assumes it does — `stringroot`
(`g_q3f_string.c:54`) is never reset either, and the entire map-data layer would
break without a fresh pool. So this is almost certainly dormant today and should
be framed as hardening rather than a live crash.

It is, however, four lines to make unconditional: clear the statics right after
`G_InitMemory()` and reset `levelhasnoannoys`. That costs nothing at runtime and
removes a whole class of "works until someone hot-reloads" bug. This is now
`G_Q3F_ResetNoBuildNoAnnoy()` (§7.4).

### 3.3 Duplicate flag names produce a bogus warning (cosmetic) — fixed

`g_q3f_specents.c:1644-1647`:

```c
} else if ( !Q_stricmp( ptr, "normalgrens" ) && !( noannoy->flags & Q3F_NOANNOY_GRENS ) ) {
} else if ( !Q_stricmp( ptr, "grens" ) && !( noannoy->flags & Q3F_NOANNOY_GRENS ) ) {
```

The `!( flags & GRENS )` guards are pointless — OR-ing a bit twice is idempotent.
Worse, they break the `else if` chain: `type grens,normalgrens` sets `GRENS` on
the first token, the guard then fails on the second, the chain falls through to
the final `else`, and the server prints `Unknown flag 'normalgrens'` for a flag
it just accepted. The guards have been dropped.

### 3.4 `grens` only covered normal grenades (semantics, mapper-facing) — fixed

ETF has two independent grenade pipelines, and the flag names had drifted away
from them:

- **Offhand throws** are `ET_Q3F_GRENADE` entities run through
  `G_Q3F_RunGrenade` (`g_main.c:2293`). These are the `Q3F_GREN_*` types:
  hand/flash/flare/cluster/pulse, gas, napalm, nail/laser, and the HE charge.
- **Launcher grenades** come from `fire_grenade` (`g_missile.c:671`), which sets
  `WP_GRENADE_LAUNCHER` and `ET_MISSILE`, and therefore runs through
  `G_RunMissile`.

The intended mapping is one flag per pipeline:

- `grens` — the offhand throws: every `Q3F_GREN_*` except the HE charge, which is
  blocked when it is laid via `Q3F_NOANNOY_CHARGES` rather than in flight.
- `projectiles` — weapon-fired missiles, *including* `fire_grenade`.

`projectiles` was already correct: `G_RunMissile` tests every `ET_MISSILE`
against `Q3F_NOANNOY_PROJECTILES`, and `fire_grenade` is `TR_GRAVITY`, so it is
covered by the gravity branch.

`grens` was not. It only set `Q3F_NOANNOY_GRENS`, which `G_Q3F_RunGrenade`
selects for the `default:` case alone — hand, flash, flare, cluster and pulse.
Gas, napalm and nail throws needed their own flag names or flew straight through.
`grens` now expands to all four offhand bits, so it matches the pipeline it is
named after. The per-type names (`normalgrens`, `gasgrens`, `napalmgrens`,
`nailgrens`) still work for maps that want finer control.

Note: `Q3F_GREN_CONCUSS` is excluded from the in-flight check entirely and has no
flag of its own, so a stun grenade can never be noannoyed. That is intentional:
the concuss grenade is used for movement (conc-jumping), so deleting it mid-air
would break a class technique.

### 3.5 Unvalidated `1 << team` (hardening) — fixed

`g_q3f_specents.c:1572` computes `1 << team` from the caller's
`client->sess.sessionTeam`. Current callers always pass a real
`Q3F_TEAM_RED`..`Q3F_TEAM_SPECTATOR` value (0-5), so it is in range. If a future
call site passes a bot's or a connecting client's uninitialised team, `1 << -1`
is undefined behaviour. One `& 0x1F`, or an explicit range check, removes the
question. Applied: `teambit = 1 << ( team & 0x1F )`.

### 3.6 Zone `type`/`team` cannot change after spawn (limitation)

Because the brush entity is `G_FreeEntity`'d and only the AABB is retained
(`g_q3f_specents.c:1662`), a zone cannot participate in
`func_commandpoint` team flips or `target_reset` the way other map entities do.
`g_q3f_specents.c:1623` snapshots `mapdata->team` once and the runtime mutations
at `g_q3f_specents.c:262` are never seen. `func_nobuild` has the same limitation.

This is a reasonable trade — the comment at `g_q3f_specents.c:1450-1454` explains
it and the memory/entity-count saving is real — but it should be documented for
mappers so nobody adds `func_commandpoint` targeting a noannoy brush and expects
it to switch teams mid-round.

### 3.7 No `model` key → degenerate box at origin

`trap_SetBrushModel(ent, ent->model)` with `ent->model == NULL` leaves the bounds
at zero, so `absmin`/`absmax` become a zero-size box at the world origin. Every
projectile crossing map origin would then be deleted. Other specents in this file
validate their required keys and `G_FreeEntity` with a `G_Printf` when they are
missing; this one does not.

---

## 4. Where the time actually goes

### 4.1 The inner loop is ordered badly

`g_q3f_specents.c:1568-1576` rejects a zone on the *last* two conditions:

```c
if ( ptr->mins[0] > maxs[0] || ptr->mins[1] > maxs[1] || ptr->mins[2] > maxs[2] ||
     ptr->maxs[0] < mins[0] || ptr->maxs[1] < mins[1] || ptr->maxs[2] < mins[2] ||
     !( ptr->flags & mask ) || !( ptr->teams & ( 1 << team ) ) ) {
    continue;
}
```

For a typical map, most zones do not carry the flag being queried at all: a map
with `type projectiles` zones, `type backpacks` zones and `type buildings` zones
means a `Q3F_NOANNOY_PROJECTILES` query walks every zone and does six float
compares plus two loads on each before discovering the flags do not match.

Two bit tests reject those zones in ~2 cycles. Reordering to flags and teams
first is strictly better and changes no behaviour:

```c
if ( !( ptr->flags & mask ) || !( ptr->teams & teambit ) ) {
    continue;
}
if ( ptr->mins[0] > maxs[0] || /* ... */ ptr->maxs[2] < mins[2] ) {
    continue;
}
```

Also hoist `teambit = 1 << team` above the loop — it is currently recomputed on
every iteration.

### 4.2 At-rest projectiles are re-tested forever

This is the bulk of the wasted calls. `G_RunMissile`'s `TR_STATIONARY`/`TR_GRAVITY`
branch (`g_missile.c:460-487`) and `G_Q3F_RunGrenade`'s sticky branch
(`g_q3f_grenades.c:1705-1760`) ran the noannoy check every frame, including for
entities that are not moving at all:

- pipe bombs sitting on the ground waiting to be detonated,
- grenades stuck to a wall or a player (`g_q3f_grenades.c:1780` sets
  `TR_STATIONARY` when they stick),
- rocket launcher projectiles that have come to rest.

A pipe bomb's fuse is several seconds and a team can have a dozen out. Each one
re-tested against every zone at server frame rate, forever, while the answer
could not change.

**Do not gate on `pos.trType == TR_STATIONARY` alone**, which is what this
document originally recommended. A projectile at rest rides its ground entity:
`g_missile.c:436-445` and `g_q3f_grenades.c:1683-1690` re-evaluate the ground
entity's trajectory and move the projectile with it. A sticky grenade on a
player or a pipe on a mover therefore keeps moving while `trType` says
`TR_STATIONARY`, and skipping it would let a grenade be carried into a zone
untested.

What is actually safe is "the box did not move": if the bounds are unchanged
since the previous frame, the answer cannot have changed. The implementation
snapshots the origin before the frame's move and skips the check when
`VectorCompare()` reports it unchanged. That is exact rather than approximate,
and it still removes the resting-pipe and wall-stuck-grenade cases that dominate
the call count.

### 4.2a The free-flight check was duplicated

`G_Q3F_RunGrenade` ran the check once before testing `tr.fraction` and then again
inside the `tr.fraction == 1` (free flight) branch, with a box built from
`origin` instead of `tr.endpos`. Those are the same value when the trace is
unobstructed, so every grenade in free flight was tested twice per frame.
The second copy has been removed.

### 4.3 What it costs

Per call, with N zones:

- `levelhasnoannoys` test: ~1 cycle.
- Per zone: one out-of-line `G_Q3F_ArrayTraverse` call, one pointer chase to
  `data->d.intdata`, then the reject chain. The structs are individually
  `G_Alloc`'d out of a 4-16 MB pool, so each zone is a separate cache line and
  the walk is dominated by cache misses rather than by the comparisons.
- Estimated 100-200 ns per call at ~30 zones, most of it memory latency.

Frequency, at `sv_fps 20` and a busy 20-player server:

| Source | Calls/sec | Notes |
| --- | --- | --- |
| 14 projectiles/grenades in flight | ~280 | ~half are at rest (wasted) |
| 20 dropped backpacks moving | ~400 | short-lived, only while airborne |
| Build attempts | <10 | human-rate |

That is under 0.1 ms of CPU per second of gameplay — well under 0.01 % of one
core. At `sv_fps 125` and a deliberately pathological map (200 zones, 40 pipe
bombs out) it approaches 1 % of a core, which is still not a reason to change
anything, but is enough that the §4.1 and §4.2 fixes pay for themselves.

**Conclusion: the array walk is not a performance problem.** The comments calling
it expensive should be deleted so nobody re-litigates this a third time.

---

## 5. Recommendations, ranked

| # | Change | Status | Value |
| --- | --- | --- | --- |
| 1 | Warn and default to all bits when `type` is missing (both entities) | done | Removes the silent no-op footgun |
| 2 | Reject on `flags`/`teams` before the AABB; hoist `teambit` (both entities) | done | ~15x less AABB work in the hot loop |
| 3 | Skip the check when the entity did not move this frame | done | Removes most calls in practice |
| 4 | Clear the arrays/`typestrptr` and `levelhasnoannoys` after `G_InitMemory()` | done | Removes the cross-map stale-pointer class |
| 5 | Add `levelnoannoymasks` (OR of all zone flags) and early-out on `!(masks & mask)` | not done | Makes unused categories completely free |
| 6 | Drop the `!(flags & GRENS)` guards | done | Removes a bogus warning |
| 7 | Make `grens` mean the whole offhand pipeline, and document the split | done | Removes a semantics trap |
| 8 | Reject a brush with no `model` | not done | Prevents a whole-map hazard |
| 9 | Sort zones by `mins[0]` and `break` instead of `continue` | rejected | Only pays above ~100 zones |
| 10 | Remove the duplicated free-flight grenade check | done | Halves the per-frame grenade checks |

Items 1-4 and 6 are one commit and cover every issue that can actually bite a
mapper or a server admin. Items 5 and 8 remain open and are optional.

### 5.1 What not to do

- **Don't build a spatial hash or an octree.** With realistic zone counts the
  array walk is already faster than the lookup that would replace it.
- **Don't keep a persistent last-tested-position cache.** The per-frame snapshot
  in §4.2 is enough. A longer-lived cache has to be invalidated when an entity is
  teleported or a zone moves, and nothing currently does that.
- **Don't convert the zones to a `CONTENTS_*` bit** unless you are prepared to
  touch every trace mask that should and should not see them. `CONTENTS_FORCEFIELD`
  (`code/api/et/surfaceflags.h:58`) shows the pattern is viable, and folding the
  test into `G_Q3F_ForceFieldTrace`'s existing trace would be the cheapest
  possible implementation — but it changes what the projectile collides with, so
  it is a redesign, not an optimisation.

### 5.2 A redesign worth considering for future maps

Checking at **throw time** instead of **flight time** is roughly 100x cheaper
(one check per grenade rather than one per grenade per frame), removes §4.2
entirely, and is arguably better behaviour: a grenade that vanishes mid-air is
surprising, while "you cannot throw here" is not.

The trade is that a grenade lobbed from *outside* a zone into it would no longer
be suppressed — which is exactly the spam case the entity exists for. So this
only makes sense as an additional entity or spawnflag (`func_noannoyances 1` =
"block placement only", default = current behaviour), not as a replacement.

---

## 6. Should future maps keep using it?

Yes.

- It is ~150 lines, self-contained in `g_q3f_specents.c`, with no ABI surface.
- At measured-by-estimate cost below 0.01 % of a core, there is nothing to win by
  removing it.
- It is the only entity that can protect a spawn exit or a corridor from
  grenade and rocket spam. Criteria and forcefields are per-player views of the
  world; they cannot delete a projectile based on where it is.
- It already exists in shipped maps, so removal is a compatibility break for
  zero measurable gain.

The honest caveats for map authors, which belong in the map entity
documentation:

- `type` is mandatory in practice; without it the brush now warns and blocks
  everything rather than doing nothing.
- `grens` covers offhand throws only; launcher grenades are `projectiles`.
- `projectiles` does cover grenade launcher rounds (`fire_grenade`).
- A zone cannot be team-toggled at runtime.

If a future engine change ever makes the game module resident across maps, §3.2
moves from latent to live. Fixing it now costs nothing, so it is worth doing
regardless.

---

## 7. What was applied

### 7.1 Missing `type` (applied)

`Q3F_NOBUILD_ALL` and `Q3F_NOANNOY_ALL` were added to `g_q3f_mapents.h`, and both
spawn functions now warn and default to all bits when the key is absent:

```c
} else {
	// No usable type key. Block everything rather than silently blocking nothing.
	G_Printf( "%s at %s has no 'type' key, blocking all types.\n", ent->classname, vtos( ent->s.origin ) );
	noannoy->flags = Q3F_NOANNOY_ALL;
}
```

### 7.2 Reordered reject test (applied)

Both `G_Q3F_NoBuildCheck` and `G_Q3F_NoAnnoyCheck` now read:

```c
teambit = 1 << ( team & 0x1F );

i = -1;
while ( ( data = G_Q3F_ArrayTraverse( noannoyarray, &i ) ) ) {
	ptr = ( g_q3f_nobuild_t * )data->d.intdata;
	// Most zones do not carry the flag being queried, so the bit tests reject them
	// before we bother with the bounding box.
	if ( !( ptr->flags & mask ) || !( ptr->teams & teambit ) ) {
		continue;
	}
	if ( ptr->mins[0] > maxs[0] || /* ... */ ptr->maxs[2] < mins[2] ) {
		continue;
	}
	return ( qtrue );
}
```

The team index is masked with `0x1F` for §3.5, and `teambit` is hoisted out of
the loop.

### 7.3 Skip unchanged boxes (applied)

`G_RunMissile` snapshots `r.currentOrigin` before the frame's move and skips the
check when it is unchanged; `G_Q3F_RunGrenade` does the same. See §4.2 for why an
origin comparison is used rather than a `trType` test.

### 7.4 Reset across maps (applied)

`G_Q3F_ResetNoBuildNoAnnoy()` in `g_q3f_specents.c`, called immediately after
`G_InitMemory()` in `G_InitGame`:

```c
void G_Q3F_ResetNoBuildNoAnnoy( void ) {
	// G_InitMemory() has already returned the whole pool to the free list, so the
	// arrays built by the previous map are dangling. Drop the pointers instead of
	// letting the next map consolidate or walk stale memory.

	nobuildarray	 = NULL;
	noannoyarray	 = NULL;
	typestrptr		 = NULL;
	levelhasnoannoys = qfalse;
}
```

The live allocations are intentionally abandoned — `G_InitMemory` has already
reset the whole pool, so there is nothing to free.

### 7.5 `grens` expansion (applied)

`grens` now sets every offhand grenade bit instead of only the default one:

```c
} else if ( !Q_stricmp( ptr, "grens" ) ) {
	// Every offhand grenade the map can throw, except the HE charge
	// (which has its own bit and is blocked when it is laid, not in flight).
	noannoy->flags |= Q3F_NOANNOY_GRENS | Q3F_NOANNOY_GASGREN | Q3F_NOANNOY_NAPALMGREN | Q3F_NOANNOY_NAILGREN;
}
```

`projectiles` needed no change; `G_RunMissile` already covers `fire_grenade`.

### 7.6 Still open

`levelnoannoymasks` (§5 item 5) and the missing-`model` guard (§5 item 8) are not
implemented.

---

## 8. Related

- `code/ETF TODO.txt:6` — "Decide on whether to keep func_noannoyances around or
  if it can be improved so it isn't as expensive with projectiles and grenades."
  §1 and §5 are the answer to that entry.
- `docs/entity-system.md` §2 lists the same `g_q3f_mapdata.c` array primitives;
  the string-interning assumption in `G_Q3F_KeyPairArrayFind`
  (`g_q3f_mapdata.c:504-528` compares interned **pointers**, not contents) is why
  `typestrptr` must come from `G_Q3F_AddString` and why §3.2 matters.
- `func_nobuild` (`g_q3f_specents.c:1469-1546`) shares `g_q3f_nobuild_t`,
  `typestrptr`, the array lifecycle, the missing-`type` no-op and the reordered
  reject test. Any fix applied to one should be applied to both.

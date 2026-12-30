# Flamethrower and burning (server side)

This document describes the server-side flame code in `qagame` and the small
part of the player state that `cgame` relies on. The map/props flamethrower is
unfinished and currently shares the normal flame projectile; it is documented
here so the shared code is not mistaken for the player weapon.

## The three different "flames"

There are three unrelated things called "flame". Only the first two are server
entities, and neither one is transmitted to clients.

| Thing | Where | Type / classname | Sent to cgame? | Purpose |
| --- | --- | --- | --- | --- |
| Flame projectile | `fire_flame()` (`code/game/g_missile.c`) | `ET_MISSILE`, classname `FLAME_MISSILE_CLASSNAME` (`"flame"`) | No (`SVF_NOCLIENT`, `SVF_VISDUMMY`) | Travels, collides, does impact + splash damage, applies a burn stack |
| Burn stack (DoT) | `G_Q3F_Burn_Person()` (`code/game/g_q3f_weapon.c`) | `ET_FLAME`, classname `FLAME_BURN_CLASSNAME` (`"flame_burn"`) | No (`SVF_NOCLIENT`) | Attached to a player/sentry through `target_ent`; ticks damage over time |
| Flame chunks | `code/cgame/cg_flamethrower.c` | none | n/a | Purely client-side sprites driven by fire events and muzzle positions |

The old classname collision (`"flame"` for both server entities) is why death
cleanup, map entity fire control, and blackhole triggers were easy to misread.
The two names are defined in `code/game/g_local.h`; use the constants rather
than string literals.

### Flame projectile

`fire_flame()` creates one projectile per shot. For the player flamethrower,
`bg_q3f_weapon_flamethrower.firetime` is 100 ms, so roughly ten projectiles per
second are spawned while the trigger is held. Firing is blocked in pmove while
the player is standing or swimming in water (the original `origin + 3` water
probe, not just full submersion), so no ammo is spent and no firing sound plays
for a shot that the server would immediately extinguish.

Relevant values (`code/game/bg_q3f_weapon.h`, `code/game/g_missile.c`):

- speed `BG_Q3F_FLAME_VELOCITY` = 900 units/s
- lifetime `BG_Q3F_FLAME_LIFETIME` = 400 ms
- direct damage `bolt->damage` = 10
- splash damage `bolt->splashDamage` = 10
- `methodOfDeath` = `MOD_FLAME`
- `splashMethodOfDeath` = `MOD_FLAME_SPLASH`

On impact `G_MissileImpact()` applies:

1. one burn stack to the directly hit entity (unless immune/capped), and
2. direct fire damage, and
3. radial splash damage around the impact point. Flame splash is now tagged
   `DAMAGE_Q3F_FIRE`; other projectiles keep the generic explosion flag.

`G_RadiusDamage()` uses `radius = damage + 40` and linear falloff of 0.5 per
unit for flame splash. With 10 splash damage that is a 50-unit radius.

The projectile is `SVF_NOCLIENT`. `CG_Missile()` never sees it, so changing its
server classname, bounds, think function, or internal fields does not require a
cgame change. Keep `s.weapon = WP_FLAMETHROWER` because `G_MissileImpact()`
sends `EV_MISSILE_HIT`/`EV_MISSILE_MISS` with that weapon value and cgame uses it
for the impact effect.

For map/props flamethrowers, `s.otherEntityNum2` chains each projectile to the
previous one. Player flames no longer use that legacy chain (nor
`gclient_t.lastflame`), and cgame does not read it.

### Missile classification

`G_RunMissile()`/`G_MissileImpact()` only run `ET_MISSILE` entities. Every
`ET_MISSILE` spawn in the game sets `s.weapon` to the launching `WP_*`, so
`g_missile.c` uses `s.weapon` for behaviour and never compares classnames.
Offhand/throwable grenades are a separate `ET_Q3F_GRENADE` entity and overload
`s.weapon` with `Q3F_GREN_*`; they use their own touch/think code and never
enter the missile path. Classnames are now only entity identifiers for
debugging, map triggers, bots and Lua.

### Burn stack (DoT)

`G_Q3F_Burn_Person(target, attacker, mod)` attaches a burn entity to `target`.
It follows the target's position and ticks damage from its own think function.

Relevant values (`code/game/g_q3f_weapon.h`, `code/game/g_local.h`):

- `Q3F_DAMAGE_PER_BURN` = 2 damage per tick
- `Q3F_FLAMES_DAMAGE_EVERY` = 800 ms per tick
- `Q3F_FLAMES_LIFESPAN` = 5000 ms
- `Q3F_MAX_FLAMES_PER_PERSON` = 3 stacks maximum
- think interval = `FRAMETIME` (100 ms), used only to check the 800 ms timer

That is up to six ticks (12 damage) per stack, and up to three stacks. The first
tick happens 800 ms after the stack is applied. A stack is removed by expiry,
full water submersion (`waterlevel == 3`), invulnerability, or target death.

Each stack remembers its source MOD in `ent->methodOfDeath`, and the DoT uses
that MOD for `G_Damage()`. This keeps obituaries and damage stats correct for
flamethrower, napalm cannon, napalm grenade, and gas burns.

All burn targets, including players and buildables, keep their stack count in
`gentity_t.flameStacks`. Players mirror it through `playerState_t.extFlags`;
burning sentries mirror it through `entityState_t.extFlags`, which cgame reads
in `CG_Q3F_Sentry()` to draw the same fire shells as a burning player. Supply
stations do not currently accept burn stacks. Every target is capped at
`Q3F_MAX_FLAMES_PER_PERSON`. Sentries and supply stations use
`G_Q3F_ClearBurnsOnTarget()` as their `free` callback, so destruction,
dismantling, cancellation, or any other `G_FreeEntity()` path removes attached
burn entities instead of leaving a stale `target_ent`.

`attacker` may be `NULL` (for example the Lua on-fire effect). In that case the
burn is attributed to the world.

### Client-side flame chunks

`CG_FireFlameChunks()` in `code/cgame/cg_flamethrower.c` is the actual visible
flame. It is driven by:

- the local player firing (`CG_AddViewWeapon` / `CG_FlamethrowerFlame`),
- remote players with `EF_FIRING` and a flamethrower (`CG_AddPlayerWeapon`),
- `EV_ETF_FLAMETHROWER_EFFECT` for the map/props flamethrower.

The server never sends flame chunk positions. The cgame interpolates chunks
over time and caps them at 50 per frame; that cap only matters at extremely low
client frame rates. The third-person muzzle position and look of the stream are
entirely cgame concerns.

## Damage MOD matrix

| Source | Direct | Splash | Burn DoT |
| --- | --- | --- | --- |
| Player flamethrower | `MOD_FLAME` | `MOD_FLAME_SPLASH` | `MOD_FLAME` |
| Napalm cannon | `MOD_NAPALMCANNON` | `MOD_NAPALMCANNON_SPLASH` | whatever was passed to the burn stack |
| Napalm grenade | `MOD_NAPALMGREN` | n/a | `MOD_NAPALMGREN` |
| Gas explosion | `MOD_GASEXPLOSION` | `MOD_GASEXPLOSION` | `MOD_GASEXPLOSION` |
| Map entity "give fire" | n/a | n/a | `MOD_FLAME` |
| Lua on-fire effect | n/a | n/a | `MOD_FLAME` |

`G_DamageStats()`/`G_DeathStats()` map `MOD_FLAME` and `MOD_FLAME_SPLASH` to
`WP_FLAMETHROWER`, and the napalm MODs to `WP_NAPALMCANNON`.

## Timing and FPS

The server flame code is time-based, not frame-based:

- projectile positions come from `BG_EvaluateTrajectory()` and `level.time`;
- the DoT checks `level.time` against `ent->count`; `FRAMETIME` only controls how
  often that check runs, so tick jitter is at most one 100 ms think interval;
- the player fire rate is the pmove `weaponTime` of 100 ms, not the server frame
  rate.

`ent->count += Q3F_FLAMES_DAMAGE_EVERY` deliberately keeps the original cadence
after a server hitch, so damage is not lost, but a long hitch can produce one
catch-up tick per think until the timer is current again. This is lag behaviour,
not FPS behaviour.

There is no server-side per-frame flame spawning or per-frame damage.

## cgame compatibility contract

The server may freely change its flame entities as long as these remain true:

- `playerState.extFlags & EXTF_BURNING` is set while `ent->flameStacks > 0`
  (set in `ClientTimerActions()` in `code/game/g_active.c`);
- `EV_FIRE_WEAPON` still carries `WP_FLAMETHROWER`;
- projectile impacts still send `EV_MISSILE_HIT`/`EV_MISSILE_MISS` with
  `s.weapon = WP_FLAMETHROWER`;
- death events keep using the MOD values above (`EV_BURNTODEATH` is chosen in
  `player_die()` for all flame MODs).

No server flame entity is sent to clients, so the entity split, classnames,
`ET_FLAME`/`ET_MISSILE` types, and DoT bookkeeping are server-only. No cgame
protocol change is required for this cleanup.

Optional cgame polish (not required for compatibility): `CG_ModToWeapon()` in
`code/cgame/cg_draw.c` has the `MOD_NAPALMCANNON`/`MOD_NAPALMCANNON_SPLASH` icon
cases commented out, so napalm cannon kills have no kill-feed icon. The
obituary text for those MODs already exists in `CG_Obituary()`.

## Known/unfinished pieces

- `fire_mapflame()` and the old `misc_flamethrower` entity are inside `#if 0`;
  the map/props flamethrower (`props_flamethrower`) uses `fire_flame()` today.
  If `fire_mapflame()` is enabled later it now shares the `WP_FLAMETHROWER`
  water/extinguish and burn path with `fire_flame()`, because missile behaviour
  is selected by `s.weapon` rather than by the `"mapflame"` classname.
- The old `CG_Flame()` (`ET_FLAME`) renderer and its single `flameShader` have
  been removed: the server burn entity is `SVF_NOCLIENT`, so cgame never
  receives it. The `ET_FLAME` enum value remains reserved because entity types
  are part of the shared ABI.
- `G_Q3F_Burn_Person_FromMap()` was unused and has been removed.

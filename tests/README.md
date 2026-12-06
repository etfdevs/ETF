# ETF pmove/weapon tests

Standalone simulation tests for `code/game/bg_pmove.c`. They link the real
`bg_pmove.c`, `bg_slidemove.c`, Q3F weapon/class tables, and clip helpers, with
a flat-floor trace and a copy of the predictable-event queue from `bg_misc.c`.
No engine, game module, map, or network connection is needed.

Two executables are built from the same sources:

- `etf_pmove_tests` — server-side pmove (`QAGAME`-style).
- `etf_pmove_predict_tests` — client prediction (`CGAME`), which mirrors
  `cg_predict.c` always passing `retflags = 0`.

The tests drive `Pmove()` with synthetic `usercmd_t` input and assert on:

- `playerState_t.weaponstate`, `weaponTime`, `torsoAnim`, `torsoTimer`
- clip/ammo changes
- `EV_FIRE_WEAPON` / `EV_TAUNT` event counts
- fire-event intervals

Covered scenarios:

- sustained fire with/without `+gesture taunt`, including held and spammed
  gesture input
- taunt suppression while the gesture is held, and the `EV_TAUNT` event
- `pmove_fixed` 0 and 1, including 1 ms command intervals and a zero `pmove_msec` fallback
- talk-button suppression of fire and reload on `pmove_fixed` partial frames
- complete per-shell reloads
- firing out of a reload, and swapping weapons out of a reload
- reload requests that race a weapon swap
- clip-underflow, per-step timing, and reload-clip clamp guards for multi-ammo weapons
- airborne sniper fire suppression
- holdable slot bounds
- weapon animation lookup bounds and class variants
- reload animation playback scale for per-shell and full-clip reloads
- reload-end pmove retflag consumed by cgame
- animation state through reload, fire interruption, and swap interruption
- reload timing diagnostics

## Build and run

```powershell
cmake -B build-tests -G "Visual Studio 18 2026" -A x64 -DETF_BUILD_TESTS=ON
cmake --build build-tests --config Release --target etf_pmove_tests
ctest --test-dir build-tests -C Release --output-on-failure
```

On other platforms:

```sh
cmake -B build-tests -DETF_BUILD_TESTS=ON
cmake --build build-tests --config Release --target etf_pmove_tests
ctest --test-dir build-tests -C Release --output-on-failure
```

The executable can also be run directly; it prints one line per scenario and
returns non-zero on the first set of failed assertions.

## Adding a scenario

`ResetPlayer()` sets up a clean player/weapon state, `Step()` advances one
`Pmove()` command, and `CHECK()` records failures without aborting. The
`g_fire_event_*` counters come from the test event-queue stub in
`pmove_test_stubs.c`.

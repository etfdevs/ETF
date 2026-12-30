# ETF pmove/weapon tests

Standalone simulation tests for `code/game/bg_pmove.c`. They link the real
`bg_pmove.c`, `bg_slidemove.c`, Q3F weapon/class tables, and clip helpers, with
a flat-floor trace and a copy of the predictable-event queue from `bg_misc.c`.
No engine, game module, map, or network connection is needed.

The pmove executables are built from the same sources:

- `etf_pmove_tests` — server-side pmove (`QAGAME`-style).
- `etf_pmove_predict_tests` — the client-prediction (`CGAME`) build. The
  explicit taunt-skip prediction path is covered by its own test.

A third executable checks the shared countdown math and display formatting used
by `panel_timer` type 8 without needing a map or engine:

- `etf_panel_timer_tests` — countdown remaining-time clamping and `MM:SS` /
  `:SS` formatting, including the full starting second and exact minute
  boundaries.

The tests drive `Pmove()` with synthetic `usercmd_t` input and assert on:

- `playerState_t.weaponstate`, `weaponTime`, `torsoAnim`, `torsoTimer`
- clip/ammo changes
- `EV_FIRE_WEAPON` event counts
- fire-event intervals

Covered scenarios:

- sustained fire with/without `+gesture taunt`, including held and spammed
  gesture input
- taunt one-shot/latch handling and a cooldown tied to
  `max(class animation, Q3F_TAUNT_SOUND_MS)`
- hand signals: tap plays once, point/stop/beacon/look hold their final pose
  while held, and wave yes/no repeat while held
- gestures being suppressed by firing/reloading and cancelled by firing,
  weapon swaps, and build/interaction animations
- airborne jump animation not being restarted on every freefall frame
- client prediction skipping the taunt with `PMRF_SKIP_TAUNT`; hand signals
  are predicted normally
- the taunt animation state and the minigunner beacon animation duration
- `pmove_fixed` 0 and 1, including 1 ms command intervals and a zero `pmove_msec` fallback
- talk-button suppression of fire and reload on `pmove_fixed` partial frames
- complete per-shell reloads
- firing out of a reload, and swapping weapons out of a reload
- reload requests that race a weapon swap
- clip-underflow, per-step timing, and reload-clip clamp guards for multi-ammo weapons
- airborne sniper fire suppression
- flamethrower water blocks and the shot/ammo check
- holdable slot bounds
- weapon animation lookup bounds and class variants
- reload animation playback scale for per-shell and full-clip reloads
- reload-end pmove retflag consumed by cgame
- animation state through reload, fire interruption, and swap interruption
- throw/operate animations restoring an in-progress reload animation when they end
- reload timing diagnostics
- `panel_timer` type 8 countdown remaining-time clamping and display formatting
  (full starting second, `:SS` below a minute, `MM:SS` at and above a minute,
  zero only at expiry)

## Build and run

```powershell
cmake -B build-tests -G "Visual Studio 18 2026" -A x64 -DETF_BUILD_TESTS=ON
cmake --build build-tests --config Release --target etf_pmove_tests etf_pmove_predict_tests etf_panel_timer_tests
ctest --test-dir build-tests -C Release --output-on-failure
```

On other platforms:

```sh
cmake -B build-tests -DETF_BUILD_TESTS=ON
cmake --build build-tests --config Release --target etf_pmove_tests etf_panel_timer_tests
ctest --test-dir build-tests -C Release --output-on-failure
```

The executable can also be run directly; it prints one line per scenario and
returns non-zero on the first set of failed assertions.

## Adding a scenario

`ResetPlayer()` sets up a clean player/weapon state, `Step()` advances one
`Pmove()` command, and `CHECK()` records failures without aborting. The
`g_fire_event_*` counters come from the test event-queue stub in
`pmove_test_stubs.c`.

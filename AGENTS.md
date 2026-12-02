# AGENTS.md

ETF (Enemy Territory Fortress) is a **game mod for Wolfenstein: Enemy Territory**, not an engine. This repo builds three engine-loaded shared libraries; there is no executable or asset pack here. Runtime assets come from the separate `etf-pak6` release plus a full ET 1.6 install. Optional standalone pmove/weapon tests live in `tests/`.

## Layout

- `code/game/` — `qagame`: server game logic. Also contains the `bg_*` code shared with cgame/ui.
- `code/game/lua/` — server-side Lua scripting support, under active development. It is compiled into `qagame` when present; don't assume it is complete or portable yet.
- `code/cgame/` — `cgame`: client prediction, rendering, HUD.
- `code/ui_new/` — `ui`: menus (target name is still `ui`).
- `code/api/et/`, `code/api/shared/` — engine↔module ABI headers and `trap_*` syscall stubs. These mirror the ET engine, not app code.
- `assets/` — only UI menus/gfx (`assets/CMakeLists.txt` is disabled).
- `code/unix/Conscript-*` — legacy pre-CMake build scripts; do not use.

## Build

```powershell
cmake -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --parallel
```

- Outputs: `build/etf/cgame_mp_x64.dll`, `ui_mp_x64.dll`, `qagame_mp_x64.dll`, and `zetf-<ver>-<timestamp>.pk3`.
- Build one module: `cmake --build build --config Release --target cgame` (also `ui`, `qagame`).
- `mod_pk3` is part of `ALL` and packs **only** cgame+ui; `qagame` ships loose. CI's `make mod_release` step is stale — that target is inside `if(FALSE)` in `assets/CMakeLists.txt`.
- Options: `-DUSE_BOTS=ON` (Omni-Bot bridge; bot DLL is `dlopen`ed/LoadLibrary'd at runtime), `-DETF_BUILD_TESTS=ON` (optional standalone pmove/weapon tests), `-DUSE_SANITIZERS` / `-DUSE_ASAN|LSAN|UBSAN` (unsupported on MSVC).
- VS debugger: pass `-DET_PATH=<ET install>` and `-DET_EXE_NAME=ET.exe`; it runs with `fs_game etf`.
- Configure generates `assets/ui/git_version.h` into the source tree (gitignored). Version comes from `git describe`, which needs an **annotated** tag; otherwise it falls back to `VERSION.txt` + short hash, so builds often read `2.0.0-<hash>`.
- Module filenames/suffixes are engine-mandated (`_mp_x64.dll`, `.mp.x86_64.so`, `_mac`) — see `cmake/PlatformDetails.cmake`; do not rename targets or change `set_target_platform_details`.

## Change rules

- Source lists are explicit, with no globbing. A new `bg_*.c` must be added to **each** module that compiles it. Subsets differ per module: e.g. `bg_q3f_info.c` is in cgame+ui but not qagame, and `ui` omits `bg_pmove.c`/`bg_weapon.c`.
- `gentity_t` in `code/game/g_local.h` must keep its exact `entityState_t`/`entityShared_t` prefix — see the `DO NOT MODIFY ANYTHING ABOVE THIS` marker. The server lays out that struct.
- Treat `code/api/et/*` as a wire/ABI contract with the engine: `CS_*`, `entityState_t`, `playerState_t` in `q_shared.h`; `CG_*`/`G_*`/`UI_*` syscall enums and API versions in `cg_public.h`/`g_public.h`/`ui_public.h`. Never renumber enum members; adding a trap requires a matching engine-side change and the stub in `code/api/et/*_syscalls.c`.
- `FORTS_VERSION` / `FORTS_SHORTVERSION` in `code/game/bg_public.h` gate client↔server compatibility; bump `FORTS_SUB_VERSION` when cgame/server must not interoperate.
- `qagame` hardcodes `${CMAKE_SOURCE_DIR}/deps/lua/x64/lua55.lib`, which supplies the server Lua runtime and is why it currently links on Windows x64 only. Don't assume Linux/macOS or 32-bit `qagame` builds without reworking that link first.
- Keep the GPL + id Software additional-terms header block when creating files.

## Verification and style

- No tests run by default. Verification = a clean build of all three modules; CI is `.github/workflows/build.yml` (MSVC x86/x64, Linux x86/x86_64, macOS x86_64/arm64) on PRs to `master`. When touching pmove/weapon logic, also configure with `-DETF_BUILD_TESTS=ON` and run `ctest --test-dir build -C Release`.
- Formatting: `.clang-format` (LLVM base) with tabs, 120 columns, Q3 spacing (`if ( x )`, `void *ptr`) and `InsertBraces: true`. The pre-commit hook pins clang-format 22 (`pre-commit run --files <paths>`); format only files you touched, not the whole tree.
- `.editorconfig`/`.gitattributes` enforce LF, UTF-8, final newline (`.bat` stays CRLF). Keep LF on Windows.
- This is id Tech 3-era C11: `qboolean`, `vec3_t`, `G_`/`CG_`/`UI_`/`BG_`/`trap_` prefixes. Follow surrounding code rather than modern C idioms.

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

- Outputs: `build/etf/cgame_mp_x64.dll`, `ui_mp_x64.dll`, `qagame_mp_x64.dll`, `version.json`, and `zetf_client.pk3` (canonical client pak; build output is overwritten in place).
- Build one module: `cmake --build build --config Release --target cgame` (also `ui`, `qagame`).
- `mod_pk3` is part of `ALL` and packs **only** cgame+ui; `qagame` ships loose. It also embeds the generated `version.json`. The old `make mod_release` path is stale — that target is inside `if(FALSE)` in `assets/CMakeLists.txt`.
- CI: PR/master builds upload per-platform module artifacts. Every master push publishes a rolling `dev` **pre-release** with a build-specific bundle plus `manifest.json`/`SHA256SUMS`; annotated `v*` tags publish an immutable stable release. Never publish a branch build as a stable/`latest` release. `ci/package.py` emits one portable bundle (`etf/zetf_client.pk3` with cgame+ui for every platform, every available `qagame` module, `etf/version.json`, and the pinned `etf/etf_pak6.pk3`). `ci/pak6.lock.json` pins release/url/sha256; see `ci/pak6.lock.json.example`.
- Options: `-DUSE_BOTS=ON` (Omni-Bot bridge; bot DLL is `dlopen`ed/LoadLibrary'd at runtime), `-DETF_BUILD_TESTS=ON` (optional standalone pmove/weapon tests), `-DUSE_SANITIZERS` / `-DUSE_ASAN|LSAN|UBSAN` (unsupported on MSVC).
- VS debugger: pass `-DET_PATH=<ET install>` and `-DET_EXE_NAME=ET.exe`; it runs with `fs_game etf`.
- `VERSION.txt` is the single source of the release (`VERSION_MAJOR/MINOR/PATCH`) and compatibility epoch (`VERSION_COMPAT`). Git only supplies `ETF_BUILD_ID` (short hash, plus `-dirty` when tracked files are modified) and `ETF_IS_RELEASE` (clean tree at tag `v<release>`); it never changes the release number. Non-release builds report `<release>-dev` (e.g. `2.0.0-dev`) while keeping the same compat epoch, so local client/server testing still works. Local builds keep working with a normal `cmake` configure.
- Module filenames/suffixes are engine-mandated (`_mp_x64.dll`, `.mp.x86_64.so`, `_mac`) — see `cmake/PlatformDetails.cmake`; do not rename targets or change `set_target_platform_details`.

## Change rules

- Source lists are explicit, with no globbing. A new `bg_*.c` must be added to **each** module that compiles it. Subsets differ per module: e.g. `bg_q3f_info.c` is in cgame+ui but not qagame, and `ui` omits `bg_pmove.c`/`bg_weapon.c`.
- `gentity_t` in `code/game/g_local.h` must keep its exact `entityState_t`/`entityShared_t` prefix — see the `DO NOT MODIFY ANYTHING ABOVE THIS` marker. The server lays out that struct.
- Treat `code/api/et/*` as a wire/ABI contract with the engine: `CS_*`, `entityState_t`, `playerState_t` in `q_shared.h`; `CG_*`/`G_*`/`UI_*` syscall enums and API versions in `cg_public.h`/`g_public.h`/`ui_public.h`. Never renumber enum members; adding a trap requires a matching engine-side change and the stub in `code/api/et/*_syscalls.c`.
- `FORTS_VERSION`, `FORTS_SHORTVERSION`, and `FORTS_VERSIONINT` in `code/game/bg_public.h` are generated from `VERSION.txt`; do not hardcode them. Bump `VERSION_COMPAT` only when cgame/qagame must not interoperate (shared `bg_*`/`entityState_t`/`playerState_t`/`CS_*`/trap changes); the release semver is independent of it.
- Version fields have distinct jobs: `CS_FORTS_VERSION` / `g_etfversion` / `cg_etfversion` are the human release string only; `CS_FORTS_COMPAT` / `g_etfcompat` / `cg_etfcompat` are the compatibility gate; `CS_FORTS_BUILD` / `g_etfbuild` / `cg_etfbuild` carry the git build ID and are diagnostics only. Never gate on the build hash. `g_requireExactVersion` compares the release string, not the build.
- Compatibility review is part of any change: if you touch the cgame/qagame interop boundary (`playerState_t`/`entityState_t` fields, `CS_*` meanings, `code/api/et/*`, trap/API enums, or shared `bg_*` prediction/timing/gameplay behavior), explicitly warn the user before committing and ask whether to bump `VERSION_COMPAT` in `VERSION.txt`; never commit a known interop break with an unchanged compat epoch. Do not bump `VERSION_COMPAT` for client-only HUD/rendering changes, and do not change the release `VERSION_MAJOR/MINOR/PATCH` in ordinary work commits unless asked.
- The server-list (`getinfo`) response only exposes a fixed key set; `weaprestrict` is the mod-controlled carrier. The stock client parses it with `atoi` into `serverInfo_t.weaprestrict` and `LAN_GetServerInfo` re-emits `%i`, so any suffix does not reach the in-game list UI. Keep the first token numeric (the compat epoch). Full `g_etfversion` / `g_etfcompat` / `g_etfbuild` are available through `getstatus` and after connect; add proper ETe `SVC_Info` keys if the list itself needs them.
- `qagame` hardcodes `${CMAKE_SOURCE_DIR}/deps/lua/x64/lua55.lib`, which supplies the server Lua runtime and is why it currently links on Windows x64 only. Don't assume Linux/macOS or 32-bit `qagame` builds without reworking that link first.
- Keep the GPL + id Software additional-terms header block when creating files.

## Verification and style

- No tests run by default. Verification = a clean build of all three modules; CI is `.github/workflows/build.yml` (MSVC x86/x64, Linux x86/x86_64, macOS x86_64/arm64) on PRs to `master`. When touching pmove/weapon logic, also configure with `-DETF_BUILD_TESTS=ON` and run `ctest --test-dir build -C Release`.
- Formatting: `.clang-format` (LLVM base) with tabs, 120 columns, Q3 spacing (`if ( x )`, `void *ptr`) and `InsertBraces: true`. The pre-commit hook pins clang-format 22 (`pre-commit run --files <paths>`); format only files you touched, not the whole tree.
- `.editorconfig`/`.gitattributes` enforce LF, UTF-8, final newline (`.bat` stays CRLF). Keep LF on Windows.
- This is id Tech 3-era C11: `qboolean`, `vec3_t`, `G_`/`CG_`/`UI_`/`BG_`/`trap_` prefixes. Follow surrounding code rather than modern C idioms.

## Documentation

- Keep code and documentation changes in the same commit. If a change affects player- or server-visible behavior, settings/cvars, commands, map/entity keys, bot behavior, or developer workflow, update the matching document (`docs/whats-new-2025-2026.md`, `docs/entity-system.md`, `docs/flame.md`, `docs/lua-scripting.md`, README, etc.) in that commit rather than deferring it to a separate docs-only commit. Reserve standalone docs commits for doc-only rewrites or corrections with no accompanying code change.
- `docs/whats-new-2025-2026.md` is the player-facing roundup for the current release cycle. Add player-visible changes under the closest existing section in the same commit, including new or changed cvars/commands and their defaults in the Settings tables. Write entries for players (what they see/feel and defaults/tradeoffs; no file paths, commit hashes, or internal-only refactors). Do not add internal-only changes (CI, build tooling, formatting, pure refactors) or unfinished/disabled features.
- Before a release or periodic docs pass, consolidate entries, update the short version and the "About this document" coverage date, and verify setting names/defaults against `g_cvar.h`/`cg_cvar.h`/`ui_cvar.h`. Start a new dated `docs/whats-new-*.md` for the next release cycle and freeze the previous one instead of growing one document indefinitely.

## Git workflow

- Default to leaving changes uncommitted. Do not commit until the user explicitly asks or approves committing (e.g. "commit it" or "looks good, commit"); general approval during design iteration ("looks good") is not permission to commit. When implementation is complete and verified, summarize the result and ask whether to commit.
- If asked to commit but the build/tests fail, a compatibility bump decision is unresolved, or unrelated work cannot be cleanly separated, stop and report instead of committing.
- Worktrees often contain unrelated user edits, including in the same files. When asked to commit, inspect diffs and stage only the files/hunks belonging to the task; never revert, overwrite, or fold in unrelated work. Check `git diff --cached` after staging. The pre-commit hook may stash/restore unstaged changes and modify staged files, so re-check the index before finishing.
- Do not amend, rebase, or push unless asked. Prefer imperative commit subjects with an area prefix where useful (`cgame:`, `qagame:`, `ui:`, `build:`, `fix:`, `docs:`), and note secondary effects in the body.

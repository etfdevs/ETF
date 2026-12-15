# ETF 2.0

<p align="center">
  <img src="docs/etflogo.svg" width="400" alt="Enemy Territory Fortress">
</p>

[![build](https://github.com/etfdevs/ETF/actions/workflows/build.yml/badge.svg)](https://github.com/etfdevs/ETF/actions/workflows/build.yml) * <a href="https://discord.com/channels/253600486219972608/401475882897899523"><img src="https://img.shields.io/discord/253600486219972608?color=7289da&logo=discord&logoColor=white" alt="Discord server" /></a>

Enemy Territory Fortress (ETF) is a team-based class shooter mod for Wolfenstein: Enemy Territory, continuing the Q3F/ETF lineage with classes, buildables, and fast objective play.

## Requirements

* Wolfenstein: Enemy Territory 2.60b (macOS classic uses 2.60d), available free from Steam, GOG, or Splash Damage.
* Enemy Territory Fortress 1.6 base release.
* The matching [etf-pak6](https://github.com/etfdevs/etf-pak6/releases) asset pack when building from source. Published ETF bundles include the pinned `etf_pak6.pk3`; the expected release is tracked in `ci/pak6.lock.json`.
* Optional (recommended): [ETe 2.60e](https://github.com/etfdevs/ETe/) (version compatibility is not finalized yet).

## Releases

* [Development builds](https://github.com/etfdevs/ETF/releases/tag/dev) are rolling `2.0.0-dev` prereleases from `master`.
* Stable releases are published from annotated `v*` tags on the [releases page](https://github.com/etfdevs/ETF/releases).

## What's new

See [Enemy Territory Fortress: What's New](docs/whats-new-2025-2026.md) for the full player-facing roundup of changes since the April 2025 2.0/XT baseline. Older notes from the pre-2.0 README are preserved in [Changes over ETF 1.6](docs/changes-over-1.6.md). Technical and mapping documentation lives in [`docs/`](docs/).

## Building from source

```powershell
cmake -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --parallel
```

See [AGENTS.md](AGENTS.md) for module outputs, build options, and cross-platform notes.

## License

ETF is free software released under the GPLv3 with id Software's additional terms; see [license.txt](license.txt).

# Dirt Town: Mod Economy `v1.0.1`

> Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

## What's New in `v1.0.1`

### Stability, Concurrency & Edge-Case Fixes
- **Late-attach self-healing:** If `load_shop()` initializes before the proxy worker attaches, `VERSION.dll` now recovers the vanilla shop directly from the live `Shop` singleton (without touching `shop_once_guard` / `atexit`) and rebuilds the modded shop immediately instead of leaving mods free.
- **Non-destructive Shop rebuild & vanilla fallback:** Mod reload rebuilds now parse into a local temporary `Shop` first and fall back to clean vanilla `shop.toml` if parsing ever fails — preventing empty shop states and avoiding the engine's `Shop UI` crash (`ud2`) on stale mod entries.
- **Thread-safe 4-byte code patching & lifecycle hardening:** Suspends other threads and checks `RIP` bounds before applying/reverting the 4-byte `is_owned_mod_tail` patch (applied before `MH_EnableHook`), pins `VERSION.dll` against unexpected `FreeLibrary`, switches `Shop` synchronization to a recursive `CRITICAL_SECTION`, and hardens `logger.cpp` (`INIT_ONCE`, flush on `INFO`/`WARN`/`ERROR`, truncation markers).
- **Multi-account & TOML parser hardening:**
  - `language = "auto"` and unlisted-mod auto-pricing now sort Steam profiles in `%APPDATA%\Dirt Town\*` by `settings.machine.toml` modification time (freshest profile first, `mods` over `workshop-mods`, newest mod `version`).
  - Full UTF-8 validation in `EscapeTomlString` (invalid/CP1251/truncated/surrogate bytes replaced with `U+FFFD` instead of breaking `toml++`).
  - Transactional `ParseConfigToml` (syntax errors leave the previous config untouched), float32/UI-safe clamping (`price_multiplier` in `[0.01, 1000.0]`, prices `<= 100,000,000`), multiline `[...]` / `"""` / inline `engine = { power = ... }` support, tagline-only overrides in `mod_shop_prices.local.toml`, and `default_*_price = 0` free support.
- **PE/AOB bounds & strict CI checks:** Added strict PE header/section/address bounds validation in `aob.cpp`, expanded offline unit tests from 5 to **8 suites**, and enforced `$PSNativeCommandUseErrorActionPreference = $true` in GitHub Actions CI.

### Economy Rebalance & 31 Factual Tagline Corrections (`config/mod_shop_prices.toml`)
- **6 price rebalances:**
  - `fo_volvo_r100` (Volvo R100 4×2): `540,000` → **`430,000 cr`**
  - `iron_ridge_flowmaster` (towed folding stacker): `175,000` → **`95,000 cr`**
  - `stackerhdf` (HD Stacker F): `135,000` → **`115,000 cr`**
  - `hauler_l30d` / `l40d` / `l50d` / `l60d` (Maz family): `185k / 235k / 280k / 330k` → **`145k / 195k / 245k / 305k cr`**
  - `basalto_tr300` (1.5× yield jaw crusher): `485,000` → **`375,000 cr`**
  - `spreader_kit` (full 12–30 m spreader kit): `11,000` → **`26,000 cr`**
- **31 EN & RU tagline fixes:** Corrected 21 operating weights to true total `[[body]]` mass (including `pelle_longue` 51 t, `gh_large_dozer` 45 t, `gh_large_dozer_em` 74.5 t, `jk_k8` 68 t, `kat_iron` 65 t, `kat_bedrock*` 141/142 t, `kat_rampart` 126 t / 7.8 m, `mf_l250` 201 t, `mf_h400` 159 t, `r9800_hd_standard` 332 t, `fo_volvo_r100` 70 t, `bw_tc16` 40 t, `rivet_bw48` 99 t, `grabenfraese` 139 t, `boeschungsfraese` 167 t) and 10 technical descriptions (`bvw_bl8c_conveyor` 55 t bucket-ladder excavator, `gh_l586` six tools, `kat_r75` static soil roller, `LTM 11200` 210 t / 392 t counterweight wording, `scoop_rouge` 43 t / 17 t payload, `Vertex JC1813` 65 t & exact 2.0×/2.5×/6×/8× yield, plus separate-bucket notes for `KAT 895`, `GH RL586`, `HX-90`).

### Multiplayer / Co-op Compatibility (Verified)
- **Zero handshake/data-stamp conflicts:** `VERSION.dll` patches the shop in memory only and never modifies `data.pack` or game files on disk.
- **Host + Client both with addon:** Fully compatible (each player buys mods into their own local `player/owned.toml`).
- **Host without addon + Client with addon:** Fully compatible (client purchases locally and spawns normally on the host).
- **Host with addon + Client without addon:** No crashes or desync, but because Dirt Town's ownership check is client-authoritative, a guest without `VERSION.dll` can still spawn mods for free. For uniform co-op progression, both host and clients should install the addon.
- **Driving/sharing a teammate's modded machine:** Works normally without granting a free shop unlock.

## Installation
1. Download **`DirtTownModEconomy-v1.0.1-win64.zip`** below.
2. Extract **`VERSION.dll`** and **`mod_shop_prices.toml`** into your Dirt Town root folder next to `dirttown.exe`.
3. Verify checksums against **`SHA256SUMS.txt`** and the attached **SLSA Build Provenance** attestation generated publicly by GitHub Actions CI.

Copyright (c) 2026 druidqwerty. MIT License.

# MODLOG — Dirt Town: Mod Economy

## v1.0.0 (2026-12-24)

### Reverse Engineering & Root Cause (`Dirt Town 0.2.0`, build `20263572033`)
- Engine: native C++ x64 (MinGW-w64 / libstdc++), SDL3 `3.4.16`, Jolt Physics `5.6.0`, Dear ImGui `1.92.9`, `toml++ 3.4.0`, Luau `0.749`, Steamworks SDK `1.59` (`ISteamUGC v018`).
- Asset archive: `data.pack` (`DIGP` v1, 824 entries, 32-byte XOR key from offset 4, raw deflate `-15` for compressed entries). Vanilla prices live exclusively in `data/shop.toml` (13 shop entries + `[paint]`).
- Root cause of free modded vehicles:
  1. `mod.toml` (`format = 2`) and item `.toml` files enforce a strict allowlist with zero price/shop keys.
  2. `Game::is_owned` (`RVA 0x0d601d0`, mod fallback tail `RVA 0x0d602c5`) calls `get_mod_registry()` → `find_mod_item()` → `setne al`, making every loaded mod item unconditionally owned (`YOURS`).
  3. Meanwhile, `parse_shop` (`RVA 0x00e2b10`) validates sections against `station_items()` (`RVA 0x0591cf0`), which already includes all spawnable mod items (116 spawnable out of 125 `[[item]]` across 37 subscribed packs; the remaining 9 are runtime-spawned sub-objects in `ltm_heavy_lift` without `[hooks]`/`[engine]`/`[hitch]`).
  4. `player/owned.toml` persists arbitrary `classes = [...]` strings without rejecting unknown IDs on load, guaranteeing full Save-Guard safety on add/remove.

### Architecture & Implementation
- **Proxy DLL:** `VERSION.dll` (`MSVC /MT /W4 /WX /utf-8`), forwarding all 17 `System32\version.dll` exports (`@1..@17`), strictly `KERNEL32.dll`-only import table (0 delay-load imports).
- **Hooks & Safety:**
  - 100%-unique AOB scanner (`src/aob.cpp`) resolving all 13 target VAs + RIP-relative singleton/guard/dtor pointers dynamically (zero hardcoded RVAs; safely disables itself on signature mismatch).
  - MinHook hooks on `load_shop`, `parse_shop`, and `is_owned`, followed by verified 4-byte `is_owned_mod_tail` patch (`31 C0 EB 1E`) with full rollback on error or unload.
  - Lock-free fast path in `Hook_load_shop` tracking `get_mod_gen()`; full shop rebuild (`shop_dtor()` + `memset` + config reload + `parse_shop`) on mod reload in main menu.
  - Duplicate TOML section guard (`ExtractRootTomlSections` + `g_vanillaShopSections` + `seenIds`) preventing `toml++` exceptions on vanilla ID collisions.
  - Automatic fallback price estimator (`EstimatePriceFromItemToml` + `ScanUnlistedModItemTomls`) for future/unlisted Workshop mods, plus `mod_shop_prices.local.toml` override support and `auto`/`en`/`ru` tagline localization.
- **Balanced Price Schedule:** `config/mod_shop_prices.toml` covering all 125 items across 37 subscribed Workshop mods (`750 cr` to `1,850,000 cr`) with bilingual EN/RU shop taglines.

### Verification Evidence
- **Independent Audit (`critic`):** Found 2 defects on initial review (`toml++` duplicate-table guard and `MH_EnableHook` ordering before `ApplyTailPatch`); both fixed in `src/hooks.cpp`, rebuilt with 0 warnings, re-audited → **Verdict: PASS**.
- **Offline Unit Tests (`build\test_mod_economy.exe build\VERSION.dll`):** **5/5 PASS** (config/local overrides/escaping/RU-EN, price estimator & rounding, `BuildModShopToml`, 13/13 AOB resolution + ambiguity guard against real `dirttown.exe`, PE import `KERNEL32.dll`-only + 17/17 forwarded exports).
- **Price Coverage Verifier (`tools/verify_prices.py`):** **100% PASS** (`37/37` mods, `125/125` items, strict TOML syntax, UTF-8 no BOM, all family monotonicity checks).
- **Live Game Verification (`Dirt Town 0.2.0`, build `20263572033`):**
  - Pre-test Save-Guard backup: `backups/pre-live-test-20261224-145833/SHA256SUMS.txt` (10 files).
  - Run 1 (PID 36144, full startup to main menu + `start.toml` backdrop):
    - `Config loaded: from_file=1, enabled=1, lang=auto, mult=1.000, auto_price=1, explicit_rules=125, debug=0`
    - `AOB targets resolved (base=0x7ff6c7150000)` — 13/13 exact.
    - `All 3 hooks + 4-byte is_owned_mod_tail patch installed successfully`
    - `Shop parsed: vanilla=2091 B, explicit=116, auto_priced=0, skipped_free=0, append=24004 B, total Shop entries=129` (Russian taglines auto-selected, 0 errors).
    - `Shop initialized (mod_gen=2, entries=129)`
  - Run 2 (PID 27696, silent minimized muted via `bg-launch.ps1`): verified `Applied local override mod_shop_prices.local.toml` (`debug=1`).
  - Post-test Save-Guard SHA-256 verification: **10/10 files 100% match (`SAVE-GUARD ALL MATCH: True`)**.

### Release Checksums (`v1.0.0`)
- `VERSION.dll` (`293,376` B): `E6E84B3FBBD25B1F3EFD0C3FE15CCA4105902B2A1041E2AD963E672183BE64E5`
- `mod_shop_prices.toml` (`47,896` B): `3F0B0F5A4EFB5C881B31A5E483DB88A3EF81E03F4EDD919EEC8B802F5E90AA3E`
- `DirtTownModEconomy-v1.0.0-win64.zip` (`160,754` B): `8D9162C2B1A37113E06B10C01DA865D2702B66E3BD124B0E46196C4DD1BAEF5E`

Copyright (c) 2026 druidqwerty. MIT License.

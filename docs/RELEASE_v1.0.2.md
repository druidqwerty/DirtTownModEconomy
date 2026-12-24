# Dirt Town: Mod Economy `v1.0.2`

> Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

## What's New in `v1.0.2`

### Host Co-op Enforcement (`require_mod_in_coop = true` by default)
- **Anti-cheat co-op guard on the host:** Because Dirt Town's vehicle ownership is client-side, a friend joining a modded host without `VERSION.dll` could previously spawn modded vehicles for free.
- Starting in `v1.0.2`, when a host runs **Dirt Town: Mod Economy**, the new `[settings]` option **`require_mod_in_coop = true`** (enabled by default) verifies during the network `Hello` handshake that every joining player also has **Dirt Town: Mod Economy** active (`enabled = true`).
- **Instant, clear rejection:** Unmodded joiners (or players with `enabled = false`) are turned away immediately before map download with a clear bilingual on-screen notice:
  > `Host requires Dirt Town: Mod Economy (Workshop #3862247526) / Хост требует Dirt Town: Mod Economy (Workshop #3862247526)`
- **Configurable:** Set `require_mod_in_coop = false` in `mod_shop_prices.toml` (or `mod_shop_prices.local.toml`) on the host if you want to allow friends without the addon to join.
- **Full vanilla-host compatibility:** Modded clients can still join vanilla hosts (hosts without `VERSION.dll`) without changing any config settings — the handshake tag is strictly backwards-compatible with vanilla `dirttown.exe` and cleanly stripped on modded hosts.
- **Graceful patch resilience:** Co-op handshake AOBs (`serialize_hello`, `deserialize_hello`, `check_data_stamp`, `game_operator_new` — 17/17 total targets verified on build `20263572033`) degrade gracefully if a future game update changes networking only, keeping the singleplayer shop working.

## Installation
- **Option 1 (Recommended — Steam Workshop):** Subscribe to [Steam Workshop `#3862247526`](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) and copy `VERSION.dll` + `mod_shop_prices.toml` from `...\Steam\steamapps\workshop\content\5275590\3862247526\` next to `dirttown.exe`.
- **Option 2 (Alternative — GitHub Releases):** Download **`DirtTownModEconomy-v1.0.2-win64.zip`** below and extract `VERSION.dll` + `mod_shop_prices.toml` next to `dirttown.exe`. Verify checksums against **`SHA256SUMS.txt`** and the attached **SLSA Build Provenance** attestation.

Copyright (c) 2026 druidqwerty. MIT License.

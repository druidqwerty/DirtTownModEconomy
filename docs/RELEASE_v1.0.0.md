# Dirt Town: Mod Economy v1.0.0

First public release of **Dirt Town: Mod Economy** — makes all modded vehicles, heavy machines, cranes, crushers, conveyors, bridges, and attachments purchasable in the in-game Forward Station Shop instead of spawning for free.

## Highlights

- **Paid Mod Shop (`VERSION.dll`):** Removes the engine's unconditional free-ownership bypass for mod items and injects balanced shop entries directly into Dirt Town's native `parse_shop` pipeline (supporting both **MACHINES** and **ATTACHMENTS** tabs, native mod thumbnails, and persistent unlocks in `player/owned.toml`).
- **125 Hand-Balanced Items across 37 Workshop Modpacks:** Prices calibrated from `750 cr` to `1,850,000 cr` based on Dirt Town's vanilla economy and real vehicle/tool performance (mass, kW/torque, hopper m³, crusher yield & speed, intake L/s, hydraulic complexity, and cab electronics), complete with **English & Russian** shop taglines.
- **Auto-Pricing for Future Mods:** Unlisted Workshop mods are automatically estimated from their `.toml` specs so newly subscribed machinery also integrates into career progression.
- **Customizable & Reload-Safe:** Edit `mod_shop_prices.toml` or create `mod_shop_prices.local.toml` (`price_multiplier`, `language = "auto"|"en"|"ru"`, `price = 0` / `free = true` per item, `auto_price_unlisted`). Rebuilds shop cleanly on mod reload (`mod_gen` tracking).
- **Minimal, Open Source & Save-Guard Safe:** Imports strictly `KERNEL32.dll` only, uses 100% unique AOB signatures, safely disables itself on incompatible game updates, and is safe to add or remove on existing saves.

## Installation

1. Download **`DirtTownModEconomy-v1.0.0-win64.zip`** below.
2. Extract **`VERSION.dll`** and **`mod_shop_prices.toml`** into your Dirt Town root folder (next to `dirttown.exe`).
3. Launch Dirt Town normally.

## Verification & SHA-256 Checksums

- Tested live on **Dirt Town `0.2.0`** (build `20263572033`): `13/13` AOB targets resolved, `129` total shop entries parsed (`13` vanilla + `116` spawnable mod items across all 37 subscribed packs), `0` errors, `100%` Save-Guard SHA-256 integrity verified.
- Offline unit tests: `5/5 PASS` (`test_mod_economy.exe`), `125/125` price & monotonicity checks (`verify_prices.py`).
- **`DirtTownModEconomy-v1.0.0-win64.zip`** (`160,754` B): `8D9162C2B1A37113E06B10C01DA865D2702B66E3BD124B0E46196C4DD1BAEF5E`
- **`VERSION.dll`** (`293,376` B): `E6E84B3FBBD25B1F3EFD0C3FE15CCA4105902B2A1041E2AD963E672183BE64E5`
- **`mod_shop_prices.toml`** (`47,896` B): `3F0B0F5A4EFB5C881B31A5E483DB88A3EF81E03F4EDD919EEC8B802F5E90AA3E`

Copyright (c) 2026 druidqwerty. MIT License.

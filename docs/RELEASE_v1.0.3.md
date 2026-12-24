# Dirt Town: Mod Economy `v1.0.3`

> Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

## Required Game Build: `Staging 4` (`staging4`)
> **IMPORTANT:** This mod requires the latest **`staging4`** test branch of Dirt Town in Steam (build `20263572033`+).
> - **EN:** Steam Library → right-click **Dirt Town** → **Properties...** → **Game Versions & Betas** → select **`staging4`** (*"The next build, before everyone gets it"*, no access code needed).
> - **RU:** Библиотека Steam → ПКМ по **Dirt Town** → **Свойства...** → **Версии и бета-версии** → выберите **`staging4`** (*«The next build, before everyone gets it»*, код доступа не требуется).

## What's New in `v1.0.3`

### 1. Rebalanced Base Prices (-30% Vehicles / -25% Attachments) & 38th Workshop Mod
- Cut base prices by **-25%** across all 58 attachments/tools/rigging/bridges (`550 – 36,000 cr`, with strict step-100 ordering preserved on the S70 tool pack) and by **-30%** across all 67 vehicles (`6,000 – 1,295,000 cr`), plus updated fallback defaults (`125k` / `24.5k` / `9k`) and auto-pricing heuristics (`EstimatePriceFromItemToml`) by the exact same ratios.
- Added hand-balanced pricing and EN/RU taglines for **G 350 d Station Wagon 4.5** (`dq_station_wagon45`, Workshop `#3862313240`, `52,000 cr`) — bringing coverage to **38 Workshop packs / 126 items**.

### 2. Per-Category Percentage Pricing in `[settings]`
- Added three plain-percentage category settings in `mod_shop_prices.toml` (and `mod_shop_prices.local.toml`):
  - `vehicle_price_percent = 100.0` (vehicles & machines)
  - `trailer_price_percent = 100.0` (trailers)
  - `attachment_price_percent = 100.0` (attachments, tools & rigging)
- `100` = default, `75` = -25%, `150` = +50%, **`0` = entire category free**; composes cleanly with global `price_multiplier = 1.0`.

### 3. Host-Authoritative Co-op Economy Sync
- When joining a modded host, the host automatically transmits its active economy settings (`enabled`, `price_multiplier`, `vehicle_price_percent`, `trailer_price_percent`, `attachment_price_percent`, `auto_price_unlisted`, fallback defaults, and all per-item price/`free` rules) over a dedicated CRC32-verified reliable frame (`0x7E`, anti-spoof checked against `peer->is_host_peer`).
- Every connected modded player automatically obeys 100% of the host's economy (local client overrides cannot bypass host prices) while keeping their own local `EN`/`RU` shop language.
- Disconnecting, returning to the main menu, starting singleplayer, or dialing another host immediately clears the host override and restores the player's local config.
- **100% vanilla & v1.0.2 compatible:** vanilla clients never receive `0x7E` when `require_mod_in_coop = false`; modded clients still join vanilla hosts cleanly.
- **Patch resilience:** 5 new sync AOB targets (`handle_net_message`, `serialize_welcome`, `net_session_dtor`, `net_session_leave`, `net_peer_drop` — **22/22** total targets verified on `staging4` build `20263572033`) degrade independently if a future patch alters networking only.

## Installation
- **Step 0 (Required):** Switch Dirt Town to **`staging4`** in Steam (see above).
- **Option 1 (Recommended — Steam Workshop):** Subscribe to [Steam Workshop `#3862247526`](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) and copy `VERSION.dll` + `mod_shop_prices.toml` from `...\Steam\steamapps\workshop\content\5275590\3862247526\` next to `dirttown.exe`.
- **Option 2 (Alternative — GitHub Releases):** Download **`DirtTownModEconomy-v1.0.3-win64.zip`** below and extract `VERSION.dll` + `mod_shop_prices.toml` next to `dirttown.exe`. Verify checksums against **`SHA256SUMS.txt`** and the attached **SLSA Build Provenance** attestation.

Copyright (c) 2026 druidqwerty. MIT License.

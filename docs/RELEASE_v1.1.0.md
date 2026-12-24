# Dirt Town: Mod Economy `v1.1.0`

> Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

## Required Game Build: `Staging 4` (`staging4`)
> **IMPORTANT:** This mod requires the latest **`staging4`** test branch of Dirt Town in Steam (build `20263572033`+).
> - **EN:** Steam Library → right-click **Dirt Town** → **Properties...** → **Game Versions & Betas** → select **`staging4`** (*"The next build, before everyone gets it"*, no access code needed).
> - **RU:** Библиотека Steam → ПКМ по **Dirt Town** → **Свойства...** → **Версии и бета-версии** → выберите **`staging4`** (*«The next build, before everyone gets it»*, код доступа не требуется).

## What's New in `v1.1.0`

### 1. In-Game Sell Button for Modded Vehicles & Attachments (`80%` of Purchase Price)
- Adds a **Sell** button right next to the Buy button in the **Forward Station Shop** (`MACHINES` & `ATTACHMENTS` tabs) for any owned **modded** vehicle, trailer, or attachment (**vanilla items can never be sold**).
- Refunds **80%** (`sell_refund_percent = 80.0`, configurable `0–95%`, toggleable via `allow_sell_mod_items = true`) of the **actual price you paid**, tracked per profile in an HMAC-SHA256 authenticated ledger (`mod_economy_ledger.toml` next to `player/owned.toml`, pure C++17 — `VERSION.dll` remains strictly `KERNEL32.dll`-only).
- **Anti-abuse & Anti-cheat:**
  - **2-step confirmation click** (5-second confirmation window, automatically disarms on item/tab/world switch).
  - **Deployed-unit lock:** blocks selling while any unit of that class is deployed on the site (including loaded-from-save units in co-op) with a clear EN/RU tooltip.
  - **Tamper & arbitrage protection:** modifying `mod_economy_ledger.toml` manually or copying it from another profile fails constant-time HMAC verification and falls back safely to `min(current_shop_price, unscaled_base_price)`; in co-op, the refund basis is capped at `min(recorded_paid_price, current_host_shop_price)` to prevent singleplayer→co-op price arbitrage.
  - **Safe persistence:** unlinks the class from `OwnedState` using the game's native libstdc++ allocator/RB-tree routines and immediately saves `player/owned.toml` + the purchase ledger atomically.

### 2. In-Game 3-Minute Test Drive (`5%` Fee, Modded Vehicles Only)
- Adds a **Test Drive (3 min — 5%)** button on the **MACHINES** tab for any unowned paid modded vehicle or trailer (**attachments, vanilla vehicles, free items, and already-owned vehicles are strictly excluded**).
- Configurable via `allow_test_drive = true`, `test_drive_duration_sec = 180` (`30–600 s`), and `test_drive_fee_percent = 5.0` (`0–50%`).
- **Seamless rental lifecycle:**
  - Spawns natively without ever writing to `player/owned.toml` (Alt+F4 or crash can never permanently unlock a rented machine); the 5% fee is charged **only after spawn succeeds** (0 cr charged on refusal/failure).
  - Displays a clean top-center HUD countdown (`TEST DRIVE / ТЕСТ-ДРАЙВ: <Name> — MM:SS` + `End Now` / `Завершить`, color-coded at `< 30 s` and `< 10 s`).
  - Automatically unseats and returns the vehicle for free (`recovery_fee = 0`) when the timer expires or you click **End Now**, safely detaching any coupled owned or map-starter attachments onto the ground without deleting them.
  - Purchasing the actively test-driven vehicle promotes it seamlessly in singleplayer/host (or cleanly ends the rental in co-op while keeping your newly purchased vehicle owned).
- **Save-file & Unlock Anti-abuse:**
  - Periodic autosaves (`save_core`) transparently hide active Test Drive vehicles without shifting roster indices or touching coupled attachments, and manual/exit saves (`save_sync`) cleanly despawn active Test Drives first — rented machines can never leak into `.save` files.
  - `record_found` suppresses accidental free unlocks while a Test Drive is active.

### 3. Co-op Sync v2 (`0x7E`) & Authoritative Host Test Drive Enforcement (`0x7F`)
- Upgrades Host → Client sync (`0x7E`) to **v2** (backward-compatible with `v1.0.3` hosts), automatically syncing all 5 new Sell & Test Drive settings (`allow_sell_mod_items`, `sell_refund_percent`, `allow_test_drive`, `test_drive_duration_sec`, `test_drive_fee_percent`) from the host to all connected modded players.
- Adds reliable Client → Host notification (`0x7F`) for Co-op Test Drives:
  - Co-op clients require a `v1.1.0+` host for Test Drive (safely disabled with tooltip on vanilla or `v1.0.3` hosts so unpaid vehicles can never leak into a host's save).
  - Modded `v1.1.0+` hosts enforce max 1 active Test Drive per peer, vehicle-only validation, refusal of unapproved/duplicate brings in `host_bring`, authoritative timer force-despawn (`duration + 5 s`), peer-disconnect cleanup (`net_peer_drop`), and host-save cleanup.

### 4. Architecture, Patch Resilience & Verification
- **69/69 unique live AOB targets** (`13` core + `4` co-op handshake + `5` co-op sync + `47` independent `v1.1.0` feature targets) — zero hardcoded RVAs, independent graceful degradation per subsystem, strictly **`KERNEL32.dll`-only** import table + 17/17 `System32\version.dll` forwarders.
- Verified with **13/13** automated unit/PE/codec/HMAC-ledger/anti-abuse tests (`MSVC /MT /W4 /WX`, 0 warnings) and an independent read-only audit (`Verdict: PASS`).

## Installation
- **Step 0 (Required):** Switch Dirt Town to **`staging4`** in Steam (see above).
- **Option 1 (Recommended — Steam Workshop):** Subscribe to [Steam Workshop `#3862247526`](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) and copy `VERSION.dll` + `mod_shop_prices.toml` from `...\Steam\steamapps\workshop\content\5275590\3862247526\` next to `dirttown.exe`.
- **Option 2 (Alternative — GitHub Releases):** Download **`DirtTownModEconomy-v1.1.0-win64.zip`** below and extract `VERSION.dll` + `mod_shop_prices.toml` next to `dirttown.exe`. Verify checksums against **`SHA256SUMS.txt`** and the attached **SLSA Build Provenance** attestation.

Copyright (c) 2026 druidqwerty. MIT License.

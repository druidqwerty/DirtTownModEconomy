# Dirt Town: Mod Economy (`v1.1.0`)

[![Build, Test & Attest Release](https://github.com/druidqwerty/DirtTownModEconomy/actions/workflows/release.yml/badge.svg)](https://github.com/druidqwerty/DirtTownModEconomy/actions/workflows/release.yml)
[![Support on Boosty](https://raw.githubusercontent.com/druidqwerty/DirtTownModEconomy/1272b7e5d932eeaf730ded8424778f5606591219/docs/banner.png)](https://boosty.to/lrgpp)

> Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

- **Steam Workshop (Primary Install):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
- **GitHub Releases (`v1.1.0`, Alternative Install):** https://github.com/druidqwerty/DirtTownModEconomy/releases/tag/v1.1.0
- **Required Game Build:** **`staging4` (Staging 4)** test branch in Steam (see switching guide below)

![Dirt Town: Mod Economy Cover](docs/cover.jpg)

Makes **every modded vehicle, heavy machine, crane, crusher, conveyor, bridge, rigging kit, and attachment** in **Dirt Town** (`AppID 5275590`) purchasable in the in-game **Forward Station Shop** instead of spawning for free.

## Why This Addon Exists

In Dirt Town (`0.2.0` **`staging4`**, build `20263572033`), `Game::is_owned()` unconditionally returns `true` for every loaded Workshop mod item, and `mod.toml` (`format = 2`) has no price or shop fields. As a result, all modded machinery spawns for free on `DISPATCH -> YOURS` and bypasses career progression.

**Dirt Town: Mod Economy** solves this cleanly via a minimal, open-source `VERSION.dll` proxy (`KERNEL32.dll`-only, 17 standard exports forwarded to `System32\version.dll`):

- **Full In-Game Shop Integration:** Injects balanced prices and localized **EN / RU** taglines directly into the engine's native `shop.toml` parser (`parse_shop`), automatically displaying modded items under the **MACHINES** and **ATTACHMENTS** tabs with their native mod thumbnails (`mod-pictures/`).
- **126 Hand-Balanced Items across 38 Workshop Modpacks:** Calibrated against Dirt Town's vanilla economy and each item's real specs (operating mass, engine kW/torque, rimpull, container volume m³, crusher yield/speed, intake L/s, hydraulic complexity, and operator electronics) — rebalanced in `v1.0.3` with **-30%** on vehicles/trailers and **-25%** on attachments (`550 – 1,295,000 cr`).
- **Per-Category Percentage Scaling:** Adjust vehicles, trailers, and attachments independently in plain percentages (`vehicle_price_percent`, `trailer_price_percent`, `attachment_price_percent` — `100` = default, `75` = -25%, `150` = +50%, `0` = free category) alongside global `price_multiplier`.
- **In-Game Sell Button (`80%` Refund, Modded Only):** Sell any owned **modded** vehicle, trailer, or attachment right from the Forward Station Shop (2-step confirmation) for **80%** (`sell_refund_percent`) of the **actual purchase price** recorded in a tamper-evident per-profile HMAC-SHA256 ledger (`mod_economy_ledger.toml`). Vanilla items can never be sold; deployed units block sale; co-op caps refunds to prevent singleplayer→co-op arbitrage.
- **In-Game 3-Minute Test Drive (`5%` Fee, Vehicles Only):** Try any unowned paid modded vehicle or trailer for **3 minutes** (`test_drive_duration_sec = 180`) at **5%** (`test_drive_fee_percent = 5.0`) of its shop price (attachments & vanilla excluded). Features a live HUD countdown + **End Now**, charges only on confirmed spawn, never writes rented machines into `owned.toml` or `.save` files, detaches coupled attachments safely on despawn, and enforces timers/limits authoritatively on `v1.1.0+` co-op hosts.
- **Host-Authoritative Co-op Sync v2 & Enforcement:** Modded hosts automatically push all active economy, Sell, and Test Drive settings (`0x7E` v2 + `0x7F` host enforcement) to every connected modded friend, while `require_mod_in_coop = true` (default, toggleable) rejects unmodded joiners so nobody can bypass the economy. Disconnecting cleanly restores your local config.
- **Automatic Future-Mod Pricing:** Any new Workshop mod you subscribe to later is automatically estimated from its `.toml` specs (mass, engine power/torque, jaw crusher yield, belts, container, winch, rams) and added to the shop — no update required!
- **Persistent Ownership & Save-Guard Safe:** Purchased mod items are saved to `player/owned.toml` using the game's native save flow. Safe to add to and safe to remove from existing saves at any time.
- **Hot Reload & Patch Resilience:** Automatically rebuilds the shop when mods are reloaded in the main menu (`mod_gen` tracking, preventing the vanilla `ud2` crash on removed entries). Uses 100% unique AOB signature scanning (no hardcoded RVAs) and safely disables itself if a future game update changes the binary.

## Prerequisites — Required Game Build: `Staging 4` (`staging4`)

> **IMPORTANT:** This mod requires the latest **`staging4`** test branch of Dirt Town in Steam (build `20263572033`+). On the default public branch, the mod will safely detect the binary mismatch and disable itself without crashing.

### How to switch to `Staging 4` in Steam

**English:**
1. Open your **Steam Library**, right-click **Dirt Town** → **Properties...**
2. Go to the **Game Versions & Betas** (or **Betas**) tab.
3. Select **`staging4`** (*"The next build, before everyone gets it"*) — **no access code is required**.
4. Wait for Steam to finish downloading the `staging4` update, then install the mod below.

**Русский:**
1. В библиотеке **Steam** нажмите ПКМ по **Dirt Town** → **Свойства...**
2. Откройте вкладку **Версии и бета-версии** (или **Бета-версии**).
3. Выберите **`staging4`** (*«The next build, before everyone gets it»*) — **код доступа не требуется**.
4. Дождитесь завершения загрузки обновления в Steam, затем установите мод по инструкции ниже.

## Installation

### Option 1 (Recommended — From Steam Workshop Folder)

1. Make sure Dirt Town is switched to **`staging4`** in Steam (see above).
2. Subscribe to **[Dirt Town: Mod Economy](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526)** on Steam Workshop — Steam downloads `VERSION.dll` and `mod_shop_prices.toml` into `...\Steam\steamapps\workshop\content\5275590\3862247526\`.
3. In Steam, right-click **Dirt Town** → **Manage** → **Browse local files**.
4. Copy **`VERSION.dll`** and **`mod_shop_prices.toml`** from the Workshop folder (`...\workshop\content\5275590\3862247526\`) into the game root folder next to `dirttown.exe`.

### Option 2 (Alternative — GitHub Releases)

1. Make sure Dirt Town is switched to **`staging4`** in Steam (see above).
2. Download **`DirtTownModEconomy-v1.1.0-win64.zip`** from [GitHub Releases](https://github.com/druidqwerty/DirtTownModEconomy/releases/latest) (identical CI-built binary with SLSA Build Provenance & `SHA256SUMS.txt`).
3. Extract **`VERSION.dll`** and **`mod_shop_prices.toml`** into the game root folder next to `dirttown.exe`.

To uninstall, simply delete `VERSION.dll` and `mod_shop_prices.toml`.

## Configuration (`mod_shop_prices.toml`)

You can edit `mod_shop_prices.toml` directly or put personal overrides in `mod_shop_prices.local.toml` (same folder) so they survive updates:

```toml
[settings]
enabled = true
language = "auto"                # "auto" (matches game/OS), "en", or "ru"
price_multiplier = 1.0           # Global scale (e.g. 0.5 = easier, 1.5 = harder)
vehicle_price_percent = 100.0    # Category % for vehicles/machines (100 = default, 75 = -25%, 150 = +50%, 0 = free)
trailer_price_percent = 100.0    # Category % for trailers (100 = default, 0 = free)
attachment_price_percent = 100.0 # Category % for attachments/tools (100 = default, 0 = free)
auto_price_unlisted = true       # Auto-price future Workshop mods not listed below
default_vehicle_price = 125000.0
default_trailer_price = 24500.0
default_attachment_price = 9000.0
require_mod_in_coop = true       # Host: require joining friends to have this mod (set false to allow vanilla clients)
allow_sell_mod_items = true      # Enable in-game Sell button for owned modded vehicles & attachments (never vanilla)
sell_refund_percent = 80.0       # Sell refund % of recorded purchase price (0..95)
allow_test_drive = true          # Enable in-game Test Drive button for unowned modded vehicles/trailers (never attachments)
test_drive_duration_sec = 180    # Test Drive duration in seconds (30..600; default 180 = 3 minutes)
test_drive_fee_percent = 5.0     # Test Drive fee % of current shop price (0..50; default 5%)
debug_log = false
```

- To make any specific mod item free again, set `price = 0` or `free = true` under `[item_id]`.
- To make an entire category free, set its `*_price_percent = 0`.
- In co-op, all connected modded players automatically obey the **host's** economy settings (while keeping their own local `language`).
- Diagnostic logs are written to `dirttown_mod_economy.log` next to `dirttown.exe`.

## Price Tier Overview (38 Workshop Packs / 126 Items)

| Tier | Range (cr) | Representative Modded Equipment |
|---|---:|---|
| Attachments, Tools & Rigging (-25%) | `550 – 36,000` | Mini Scooter Blade (`550`), S70 Tool Pack (`2.2k – 29k`), RL586 / L350H / KAT 895 / HX-90 buckets & claws (`4.5k – 36k`), LTM ballasts/racks/slings/spreaders (`2.5k – 34k`), Modular Bridges (`13.5k – 32k`) |
| Compact & Early-Mid Fleet (-30%) | `6,000 – 175,000` | Midpanic Scooter (`6k`), G 350 d Station Wagon (`52k`), RAM 1500 TRX / Tracked (`57k / 69k`), KAT R75 Roller (`64k`), Flowmaster V4.2 (`67k`), KAT T450 (`67k`), Kestrel S6 (`81k`), HD Stacker F (`81k`), Maz L30D–L50D (`100k – 170k`), 379 Dump (`105k`), MST-4000 Ramp (`115k`), Tatra 813 8×8 (`120k`), KAT G160 (`120k`), KAT D6 (`150k`), Vertex JC1813 Classic (`160k`), JK K6 (`165k`), CAT 160M Road (`170k`) |
| Heavy Quarry & Mid-Late Fleet (-30%) | `180,000 – 415,000` | Rock Claw Loader (`180k`), BW TC16 Crane (`180k`), CAT 160M Snow (`185k`), GH RL586 (`185k`), Velvo FH16 (`190k`), Liebherr TA 210 (`195k`), Scoop Rouge (`200k`), Maz L60D (`215k`), Vertex JC1813X (`215k`), South Sucker 8×4 (`220k`), Long Reach Excavator (`235k`), BL8 Bucket-Ladder Excavator (`240k`), GH BD776 GradeMaster / PAT (`245k / 265k`), Volvo A60 (`250k`), Basalto TR-300 (`265k`), Volvo L350H (`270k`), PC700LC-11 (`290k`), TA 230 (`290k`), Volvo R100 (`300k`), KAT 755 Mammoth (`315k`), KAT 990 Ironclad (`320k`), JK K8 (`345k`), LTM 11200 5t (`365k – 410k`), GH EarthMover (`380k`), KAT 895 Bedrock Plain/Thumb (`390k / 415k`), TA 250 (`415k`) |
| Endgame Megamachines & OP Yield (-30%) | `545,000 – 1,295,000` | Hexcavator HX-90 (`545k`), TA 270 (`575k`), Vertex JC1813 High-Yield 6× (`615k`), KAT 1120 Rampart (`625k`), LTM 11200 210t (`645k`), Rivet BW-50 Bucket Wheel (`685k`), TA 290 (`770k`), Grabenfraese GF 68 (`805k`), MASSFORGE L250 (`825k`), LTM 11200 392t (`825k – 870k`), CAT 8200 Dragline (`875k`), Vertex JC1813X High-Yield 8× (`895k`), Boeschungsfraese BF 45 (`945k`), Liebherr R 9800 HD (`1.015M`), MASSFORGE H400 Colossus 178 m³ (`1.295M`) |

*(Full 126-item schedule: see [`config/mod_shop_prices.toml`](config/mod_shop_prices.toml).)*

## Save-Guard & Multiplayer Compatibility

- **Safe to add** to existing saves — already-placed site vehicles stay untouched; unpurchased modded classes move from `YOURS` to `SHOP`.
- **Safe to remove** at any time — delete `VERSION.dll` and `mod_shop_prices.toml`; Dirt Town's `player/owned.toml` reader cleanly tolerates any saved mod IDs without errors, and modded items return to vanilla free behavior.
- **Multiplayer / Co-op:**
  - **Zero handshake/join conflicts:** `VERSION.dll` patches the shop strictly in memory and never modifies `data.pack` or game files on disk (data stamps match vanilla clients).
  - **Host-Authoritative Economy Sync v2 & Test Drive Guard:** When you join a modded host, the host automatically sends its active economy, Sell, and Test Drive config (`enabled`, `price_multiplier`, category `%`, `auto_price_unlisted`, defaults, Sell/Test Drive rules, and custom item price/`free` overrides) over a CRC32-verified reliable frame (`0x7E` v2, host-peer anti-spoof checked). In co-op, Test Drive requires a `v1.1.0+` host (`0x7F` authoritative timer, max-1-per-peer, save-hiding, and disconnect cleanup); leaving the session or joining a vanilla host restores your local config immediately.
  - **Host without addon + Client with addon:** Fully compatible; the client uses its own local config and joins vanilla hosts without any errors.
  - **Host with addon + Client without addon (`require_mod_in_coop = true`, default):** The host automatically rejects unmodded joiners (or players with `enabled = false`) before map download with a clear EN/RU on-screen message so nobody can spawn modded vehicles for free. Set `require_mod_in_coop = false` on the host to allow vanilla friends to join (vanilla clients receive zero extra packets).
  - **Driving a teammate's modded vehicle:** Allowed normally without granting a free shop unlock.
- **Minimal & Auditable:** Built with MSVC `/MT` (zero external runtime DLLs), imports strictly `KERNEL32.dll` only — no DirectX hooks, no overlays, no external sockets.
- **Required & Tested Build:** Dirt Town `0.2.0` **`staging4`** (build `20263572033`).

## Building from Source

Requires MSVC BuildTools x64, CMake 3.20+, and Ninja:

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\test_mod_economy.exe .\build\VERSION.dll
python tools\verify_prices.py
```

## Security, VirusTotal & Checksums (`v1.1.0`)

- **Transparent GitHub Actions CI & Build Provenance:** Every commit and release tag is built publicly on GitHub's `windows-latest` runners via [`.github/workflows/release.yml`](.github/workflows/release.yml), verified by 13 automated unit/PE/codec/HMAC-ledger test suites (`KERNEL32.dll`-only + 17 exports), and signed with cryptographic SLSA Build Provenance (`actions/attest-build-provenance`).
- **Exact CI-attested `v1.1.0` checksums (`SHA256SUMS.txt`):**
  - `VERSION.dll` (`545,280` B): `SHA-256 = 58104547D9A00232F5688342DD80AF8C710B62BF76A6F4F7A8897C1C1199E900`
  - `mod_shop_prices.toml`: `SHA-256 = FB64E8FB6A500C6A3F5B13506016EDDDADCCD471C660CBA566C405E1D5A2EDB0`
  - `DirtTownModEconomy-v1.1.0-win64.zip` (`270,197` B): `SHA-256 = 8087987D9EDA8D342943880577F4EF63F106FC538D43524B5461E28F0596E0B5`
- **VirusTotal reference scan (`v1.0.0` release ZIP):** [1/65 — 64/65 Undetected](https://www.virustotal.com/gui/file/8d9162c2b1a37113e06b10c01da865d2702b66e3bd124b0e46196c4dd1baef5e)
  - **Why 1/65 (`Tamiza: Heur.Win32.DllSideload.ProxyHijack`)?** That single generic heuristic triggers on unsigned Windows proxy DLLs named `VERSION.dll` that forward exports to `C:\Windows\System32\version.dll` — the exact same loading mechanism used by BepInEx, UE4SS, ReShade, and other game mod loaders. You can inspect the entire 17-line proxy forwarder in [`src/version_proxy.cpp`](src/version_proxy.cpp) or build from source yourself.

---

Copyright (c) 2026 druidqwerty. MIT License.

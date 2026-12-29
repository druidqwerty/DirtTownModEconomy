# Dirt Town: Mod Economy (`v1.3.0`)

[Release notes • EN / RU](docs/RELEASE_v1.3.0.md) · [Install & play • EN / RU](INSTALL.txt)

**Plan your fleet, price an upgrade and track spending.** Requires Dirt Town **`staging5`** (`0.2.0 d92831bb5c11`, build `20263610013`, Steam buildid `27700264`).

[![Build, Test & Attest Release](https://github.com/druidqwerty/DirtTownModEconomy/actions/workflows/release.yml/badge.svg)](https://github.com/druidqwerty/DirtTownModEconomy/actions/workflows/release.yml)
[![Support on Boosty](https://raw.githubusercontent.com/druidqwerty/DirtTownModEconomy/3ec17e813dea2fa1891e30998925ff3173507a39/docs/banner.png)](https://boosty.to/lrgpp)

> Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

- **Download from GitHub.** The previous Workshop guide is unavailable. Workshop subscriptions do not install this DLL. See [installation steps](#installation).
- **GitHub Releases (Official CI Builds):** https://github.com/druidqwerty/DirtTownModEconomy/releases/latest
- **Required Game Build:** **`staging5` (Staging 5)** test branch in Steam (see switching guide below)
- **Optional vehicle packs:** [Workshop collection](https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859). There are 279 price rules for 62 packs. Only items actually exposed by the game’s station are listed; subscribing to all packs is not necessary.

![Dirt Town: Mod Economy Cover](docs/cover.jpg)

Makes **every modded vehicle, heavy machine, crane, crusher, conveyor, bridge, rigging kit, and attachment** in **Dirt Town** (`AppID 5275590`) purchasable in the in-game **Forward Station Shop** instead of spawning for free.

## Plan a purchase in v1.3.0

1. Open **Forward Station → Mod Economy → Catalog** and click **+Plan** on a paid machine or tool. You can add the missing paid items in the selected pack, or import favorites from the **Plan** tab. A batch that exceeds the 64-item limit is rejected in full.
2. Pick a **reserve** and compare **Priority** (`^` moves an item to the top) with **Cheapest first**. Each `[OK]` row consumes part of one simulated budget; unaffordable rows are skipped. For example, with 120,000 credits and a 20,000 reserve, a 90,000 machine fits first, or two 50,000 tools fit instead. The plan never spends or locks credits. The estimates use current station prices before any test drive credit.
3. **Show first [OK]** opens the shop card, not a purchase. Prices update with the shop, including host price changes. Owned, free and unavailable entries stay visible without inflating the bill. Remove rows individually, prune owned items or confirm clearing the list.
4. Select an owned item and its potential replacement with **+AB** to estimate the difference after resale and how much is still needed to keep the reserve. The preview handles either slot order, warns about deployed equipment and never sells anything.
5. In **History**, combine item, transaction and solo/host/guest filters. The total is for those matching entries out of the last 200, not lifetime earnings. A credited purchase already reflects the deposit, so it is not credited again.

The ordered list, reserve (0–1,000,000 credits) and mode live in `player/mod_economy_prefs.toml`. They are not host rules or save-game fields. Older preferences load without migration. Back this file up before downgrading: older releases drop new fields when saving. If a pack is removed, you can still clear its goal from **Portfolio**.

| Priority • Русский | Cheapest first • English |
|:--:|:--:|
| [![Priority example](docs/plan-ru.png)](docs/plan-ru.png) | [![Cheapest first example](docs/plan-en.png)](docs/plan-en.png) |

*Panel rendered in a standalone ImGui test with the same sample fleet. With 215,000 credits and a 25,000 reserve, priority fits the excavator and forks; cheapest first fits the forks, trailer and SUV. These are UI examples, not in-world captures.*

## Why This Addon Exists

In Dirt Town (`0.2.0 d92831bb5c11` **`staging5`**, build `20263610013`, Steam buildid `27700264`), `Game::is_owned()` unconditionally returns `true` for every loaded Workshop mod item, and `mod.toml` (`format = 2`) has no price or shop fields. As a result, all modded machinery spawns for free on `DISPATCH -> YOURS` and bypasses career progression.

**Dirt Town: Mod Economy** solves this cleanly via a minimal, open-source `VERSION.dll` proxy (`KERNEL32.dll`-only, 17 standard exports forwarded to `System32\version.dll`):

- **Full In-Game Shop Integration:** Injects balanced prices and localized **EN / RU** taglines directly into the engine's native `shop.toml` parser (`parse_shop`), automatically displaying modded items under the **MACHINES** and **ATTACHMENTS** tabs with their native mod thumbnails (`mod-pictures/`).
- **279 Hand-Balanced Items across 62 Workshop Modpacks:** Calibrated against Dirt Town's vanilla economy and each item's real specs (operating mass, engine kW/torque, rimpull, container volume m³, crusher yield/speed, intake L/s, hydraulic complexity, and operator electronics) — `550 – 1,295,000 cr` across vehicles, trailers, cranes, crushers, spreaders, tractors, and attachments. *(Gathered in an optional [Steam Workshop Collection](https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859) — the mod works with any subset and automatically prices any other Workshop vehicle mods!)*
- **In-Game 5-Tab Economy Panel (`Forward Station`, HiDPI / 4K Adaptive & Resizable):** Open via the compact top-right **`Mod Economy [containers/max]`** button inside Forward Station:
  - **Plan Tab:** Combine equipment across packs, budget for a reserve, prioritize upgrades and preview affordable combinations. Your shortlist is local to your profile.
  - **Settings Tab:** Live editor for multiplier, category `%`, Sell, Test Drive, deposit credit, Co-op mod requirement, and language; **1-click Difficulty Presets** (`Easy Start`, `Standard`, `Hardcore`, `Free Attachments`); **Live Price Impact Preview** (`Base x Mult x Cat% -> Final` + TD/Sell); **Quick Per-Item Override** (`-25%`..`+25%`, `Make Free`, `Reset Price`) saved to `mod_shop_prices.local.toml` with live `0x7E` broadcast to connected modded co-op peers; and **Auto-Backup `.bak` + In-Game Parse-Error Recovery Banner**.
  - **Catalog Tab:** Fast filter/sort across all installed modded items (status, category, price tier, `A-Z`, **installed Mod Pack**, **Favorites**), 1-click selection in Forward Station, **Mod-Pack Bundle** view (full & remaining set cost), **Savings Goal** pinning, and **Side-by-Side Machine Comparison (`A vs B`)** (price & diff, TD fee, sell refund, mass `t`, power `kW`, `cr/t`, container slot, hydraulic rams).
  - **History & Portfolio Tabs:** 200-entry local transaction log (`Buy`/`Buy(-TD)`/`Sell`/`TestDrive`, informational from `v1.2.0+`), Savings Goal HUD badge (`Goal: Name [78%]`), modded fleet portfolio summary, **live site voxel container counter (`active / max`, base 16 + extra)** + spawn check, health diagnostics, and **Auto-Priced Unlisted Mods Inspector** with 1-click draft TOML export (`mod_shop_prices.unlisted_export.toml`).
- **Per-Category Percentage Scaling:** Adjust vehicles, trailers, and attachments independently in plain percentages (`vehicle_price_percent`, `trailer_price_percent`, `attachment_price_percent` — `100` = default, `75` = -25%, `150` = +50%, `0` = free category) alongside global `price_multiplier`.
- **In-Game Sell Button (`80%` Refund, Modded Only):** Sell any owned **modded** vehicle, trailer, or attachment right from the Forward Station Shop (2-step confirmation) for **80%** (`sell_refund_percent`) of the **actual purchase price** recorded in a tamper-evident per-profile HMAC-SHA256 ledger (`mod_economy_ledger.toml`). Vanilla items can never be sold; deployed units block sale; co-op caps refunds to prevent singleplayer→co-op arbitrage.
- **In-Game 1-Minute Test Drive (`5%` Fee, Deposit Credit & Buy-from-HUD, Vehicles Only):** Try any unowned paid modded vehicle or trailer for **1 minute** (`test_drive_duration_sec = 60`, configurable `30..600 s`) at **5%** (`test_drive_fee_percent = 5.0`) of its shop price (attachments & vanilla excluded). Features a live HUD countdown, 30s warning toast, **Buy-from-HUD** (2-click confirm) with honest **Test Drive deposit credit** (`test_drive_credit_on_buy = true`, 0% arbitrage — paid fee counts toward purchase), **End Now**, zero leaks into `owned.toml` or `.save` files, safe detachment of coupled attachments, and authoritative host enforcement in co-op.
- **Host-Authoritative Co-op Sync v2 & Enforcement:** Modded hosts automatically push all active economy, Sell, and Test Drive settings (`0x7E` v2 + `0x7F` host enforcement) on join AND live when edited in-game to every connected modded friend, while `require_mod_in_coop = true` (default, toggleable) rejects unmodded joiners so nobody can bypass the economy. Disconnecting cleanly restores your local config.
- **Calibrated Auto-Pricer v4 for Future Mods:** Any new Workshop mod you subscribe to later is automatically estimated from its real `.toml` specs (mass, heavy passive ballast detection, micro-vehicle ramp, bucket width, engine power/torque, jaw crusher yield, belts, container, winch, rams, scripts). Some unusual machines will need a manual override.
- **Persistent Ownership & Save-Guard Safe:** Purchased mod items are saved to `player/owned.toml` using the game's native save flow. Safe to add to and safe to remove from existing saves at any time.
- **Hot Reload & Patch Resilience:** Automatically rebuilds the shop when mods are reloaded in the main menu (`mod_gen` tracking, preventing the vanilla `ud2` crash on removed entries). Uses 100% unique AOB signature scanning (no hardcoded RVAs) and safely disables itself if a future game update changes the binary.

## Prerequisites — Required Game Build: `Staging 5` (`staging5`)

> **IMPORTANT:** This mod requires the **`staging5`** test branch of Dirt Town in Steam (`0.2.0 d92831bb5c11`, build `20263610013`, Steam buildid `27700264`). On older builds (including `staging4`) or the default public branch, the mod will safely detect the binary mismatch and disable itself without crashing.

### How to switch to `Staging 5` in Steam

**English:**
1. Open your **Steam Library**, right-click **Dirt Town** → **Properties...**
2. Go to the **Game Versions & Betas** (or **Betas**) tab.
3. Select **`staging5`** — **no access code is required**.
4. Wait for Steam to finish downloading the `staging5` update, then install the mod below.

**Русский:**
1. В библиотеке **Steam** нажмите ПКМ по **Dirt Town** → **Свойства...**
2. Откройте вкладку **Версии и бета-версии** (или **Бета-версии**).
3. Выберите **`staging5`** — **код доступа не требуется**.
4. Дождитесь завершения загрузки обновления в Steam, затем установите мод по инструкции ниже.

## Installation

### Option 1 (Recommended — 1-Click Unified `.bat` Installer)

1. Make sure Dirt Town is switched to **`staging5`** in Steam (see above).
2. Download the plain-text **[`DirtTownModInstaller.bat`](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest)** and run it (verifies `staging5`, checks SHA-256 checksums, backs up saves, installs/updates `VERSION.dll` + `mod_shop_prices.toml`, and supports rollback & launch repair).

### Option 2 (Manual — GitHub Releases)

1. Make sure Dirt Town is switched to **`staging5`** in Steam (see above).
2. Download **`DirtTownModEconomy-v1.3.0-win64.zip`** from [GitHub Releases](https://github.com/druidqwerty/DirtTownModEconomy/releases/latest) (CI-built binary with SLSA Build Provenance & `SHA256SUMS.txt`; per Dirt Town Steam Workshop policy, `.dll` files are hosted on GitHub rather than the Workshop).
3. Extract **`VERSION.dll`** and **`mod_shop_prices.toml`** into the game root folder next to `dirttown.exe`.

Close the game before updating. Replace both files from the same release. Preserve `mod_shop_prices.local.toml` and never overwrite another mod’s `VERSION.dll`. To uninstall, finish any test drive, close the game and remove only this mod’s pair.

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
test_drive_duration_sec = 60     # Test Drive duration in seconds (30..600; default 60 = 1 minute)
test_drive_fee_percent = 5.0     # Test Drive fee % of current shop price (0..50; default 5%)
test_drive_credit_on_buy = true  # Credit paid Test Drive fee toward purchase while active (0% arbitrage)
debug_log = false
```

- To make any specific mod item free again, set `price = 0` or `free = true` under `[item_id]`.
- To make an entire category free, set its `*_price_percent = 0`.
- In co-op, all connected modded players automatically obey the **host's** economy settings (while keeping their own local `language`).
- Diagnostic logs are written to `dirttown_mod_economy.log` next to `dirttown.exe`.

## Price Tier Overview (62 Workshop Packs / 279 Items)

| Tier | Range (cr) | Representative Modded Equipment |
|---|---:|---|
| Attachments, Tools & Rigging | `550 – 36,000` | Mini Scooter Blade (`550`), Bobcat E10/S70/299D3/LR buckets & tools (`900 – 28k`), Volvo L350H forks/buckets/high-tip (`8.5k – 21k`), Excavator buckets R970/PC700/CX750D (`12k – 21k`), LYNX 966/992 buckets (`7.5k – 26.5k`), LTM 11200 / 1650 ballasts, loads & 20 m jib (`2.5k – 34k`), RL586 / KAT 895 / HX-90 claws (`4.5k – 36k`), Modular Bridges (`13.5k – 32k`) |
| Trailers & Lowloaders | `24,000 – 68,000` | G 350 d Expedition Ramp Trailer (`24k`), POLIC3 Drop-Side Flatbed (`28k`), POLIC3 Equipment Ramp Trailer (`42k`), MAZ-537 Dump Trailer (`58k`), ChMZAP Heavy Tank Lowboy (`68k`) |
| Compact & Early-Mid Fleet | `6,000 – 175,000` | Midpanic Scooter (`6k`), Bobcat E10–T770 & E245 (`24k – 155k`), Land Cruiser 79 (`48k / 54k`), G 350 d 4x4/Lift/Snowcat/Plow/6x6/Tipper/Crane (`52k – 98k`), RAM 1500 (`57k / 69k`), JCB Fastrac 155–Two (`72k – 145k`), GH 290 6x4 (`95k`), Maz L30D–L50D (`100k – 170k`), Liebherr LR 626/636 (`115k – 150k`), Cat 299D3 XE (`118k`), Chargeuses XP (`120k – 155k`), MAZ-537 8x8 (`130k – 155k`), LYNX 966 (`160k`), Liebherr R 914 (`165k`), Chip Spreader 10 ft (`165k`) |
| Heavy Quarry & Mid-Late Fleet | `180,000 – 585,000` | TA 230 XL (`185k`), Liebherr PR 736–776 Dozers (`190k – 515k`), CAT 160M Road/Snow (`195k / 215k`), Liebherr R 920–R 956 Excavators (`180k – 305k`), Chargeuse Carrière (`195k`), Chip Spreader XL (`205k`), MAZ-537 8x8 Crane (`220k`), Volvo A60 / L350H / L350H Classic / R100 (`250k – 300k`), RockMaw RM490 Road Mill (`315k`), GH EarthMover (`380k`), KAT 895 Bedrock (`390k / 415k`), LTM 11200 5t (`365k – 410k`), LYNX 992 / Chains (`525k / 575k`), LTM 1650-8.1 Crane (`560k`), TA 270 (`575k`), Cat D11 Mining Dozer (`585k`) |
| Endgame Megamachines & OP Yield | `615,000 – 1,295,000` | Vertex JC1813 High-Yield 6× (`615k`), KAT 1120 Rampart (`625k`), LTM 11200 210t–392t (`645k – 870k`), Rivet BW-50 (`685k`), TA 290 (`770k`), Cat D11 Extra Power (`790k`), Grabenfraese GF 68 (`805k`), MASSFORGE L250 (`825k`), Vertex JC1813X High-Yield 8× (`895k`), Boeschungsfraese BF 45 (`945k`), CAT 8200 Dragline (`960k`), Liebherr R 9800 HD (`1.015M`), Cat 6090 FS Mining Shovel (`1.19M`), MASSFORGE H400 Colossus 178 m³ (`1.295M`) |

*(Full 279-item schedule: see [`config/mod_shop_prices.toml`](config/mod_shop_prices.toml). All 62 Workshop packs are collected in [Steam Workshop Collection 3863798859](https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859) — see [`workshop/dependencies.txt`](workshop/dependencies.txt).)*

## Save-Guard & Multiplayer Compatibility

- **Safe to add** to existing saves — already-placed site vehicles stay untouched; unpurchased modded classes move from `YOURS` to `SHOP`.
- **Safe to remove** after ending a test drive and closing the game — remove `VERSION.dll` and `mod_shop_prices.toml`; Dirt Town's `player/owned.toml` reader cleanly tolerates any saved mod IDs without errors, and modded items return to vanilla free behavior.
- **Multiplayer / Co-op:**
  - **Data compatibility:** `VERSION.dll` patches the shop strictly in memory and never modifies `data.pack` or game files on disk (data stamps match vanilla clients).
  - **Host-Authoritative Economy Sync v2 & Test Drive Guard:** When you join a modded host, the host automatically sends its active economy, Sell, and Test Drive config (`enabled`, `price_multiplier`, category `%`, `auto_price_unlisted`, defaults, Sell/Test Drive rules, and custom item price/`free` overrides) over a CRC32-verified reliable frame (`0x7E` v2, host-peer anti-spoof checked). In co-op, Test Drive requires a `v1.1.0+` host (`0x7F` authoritative timer, max-1-per-peer, save-hiding, and disconnect cleanup); leaving the session or joining a vanilla host restores your local config immediately.
  - **Host without addon + Client with addon:** The client keeps its local config. Co-op test drives require a compatible modded host.
  - **Host with addon + Client without addon (`require_mod_in_coop = true`, default):** The host automatically rejects unmodded joiners (or players with `enabled = false`) before map download with a clear EN/RU on-screen message so nobody can spawn modded vehicles for free. Set `require_mod_in_coop = false` on the host to allow vanilla friends to join (vanilla clients receive zero extra packets).
  - **Driving a teammate's modded vehicle:** Allowed normally without granting a free shop unlock.
- **Minimal & Auditable:** Built with MSVC `/MT` (zero external runtime DLLs), imports strictly `KERNEL32.dll` only — no DirectX hooks or external sockets. The panel uses the in-game ImGui API.
- **Required & Tested Build:** Dirt Town `0.2.0 d92831bb5c11` **`staging5`** (build `20263610013`, Steam buildid `27700264`).

## Building from Source

Requires MSVC BuildTools x64, CMake 3.20+, and Ninja:

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure --no-tests=error
python tools\verify_prices.py --ci
```

CI checks the shipped catalog, price relationships and synthetic signature cases. For the **optional real ImGui test** used in CI, pass `-DDTME_IMGUI_DIR=<path>` to CMake with a checkout of [v1.92.9-docking](https://github.com/ocornut/imgui/tree/9b4eb24cee2071e61dc1f9ef3e5228097cdde720). It runs the panel and simulates clicks inside a separate ImGui context at 720p, 1080p and 4K in both languages. No OS input or game files are needed. This test dependency is never linked into the mod.

For the extra check against your licensed local game, pass absolute paths to the built DLL, the game executable and the catalog:

```powershell
.\build\test_mod_economy.exe (Resolve-Path .\build\VERSION.dll) "<game-folder>\dirttown.exe" (Resolve-Path .\config\mod_shop_prices.toml)
```

The local suite also verifies the 76 targets against the `staging5` executable. See [release notes](docs/RELEASE_v1.3.0.md) for the scope and limits of the game and UI checks.

## Security, credits and checksums

- Use `SHA256SUMS.txt` from **the same tag** for the ZIP, DLL and price file. The public [GitHub Actions workflow](.github/workflows/release.yml) builds with MSVC, runs the tests, packages the mod and issues GitHub build provenance attestations for the ZIP, DLL, price list and checksum file. Verify the archive with `gh attestation verify DirtTownModEconomy-v1.3.0-win64.zip --repo druidqwerty/DirtTownModEconomy`.
- Unsigned proxy DLLs can trigger heuristic warnings. Check the [17 export forwarders](src/version_proxy.cpp) and [look up the exact SHA-256 on VirusTotal](https://www.virustotal.com/gui/home/search). An [older report](https://www.virustotal.com/gui/file/8d9162c2b1a37113e06b10c01da865d2702b66e3bd124b0e46196c4dd1baef5e) is for the **v1.0.0 ZIP only**, not evidence about v1.3.0.
- Uses [MinHook](third_party/minhook/LICENSE.txt) and the game's existing Dear ImGui interface. Vehicle mods belong to their respective authors and are not included. AI-assisted development and checks for v1.3.0: DeepSeek Harness (GPT-6.3 Astra).

---

Copyright (c) 2026 druidqwerty. MIT License.

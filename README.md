# Dirt Town: Mod Economy (`v1.0.2`)

[![Build, Test & Attest Release](https://github.com/druidqwerty/DirtTownModEconomy/actions/workflows/release.yml/badge.svg)](https://github.com/druidqwerty/DirtTownModEconomy/actions/workflows/release.yml)
[![Support on Boosty](https://raw.githubusercontent.com/druidqwerty/DirtTownModEconomy/1272b7e5d932eeaf730ded8424778f5606591219/docs/banner.png)](https://boosty.to/lrgpp)

> Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

- **Steam Workshop (Primary Install):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
- **GitHub Releases (`v1.0.2`, Alternative Install):** https://github.com/druidqwerty/DirtTownModEconomy/releases/tag/v1.0.2

![Dirt Town: Mod Economy Cover](docs/cover.jpg)

Makes **every modded vehicle, heavy machine, crane, crusher, conveyor, bridge, rigging kit, and attachment** in **Dirt Town** (`AppID 5275590`) purchasable in the in-game **Forward Station Shop** instead of spawning for free.

## Why This Addon Exists

In Dirt Town (`0.2.0`, build `20263572033`), `Game::is_owned()` unconditionally returns `true` for every loaded Workshop mod item, and `mod.toml` (`format = 2`) has no price or shop fields. As a result, all modded machinery spawns for free on `DISPATCH -> YOURS` and bypasses career progression.

**Dirt Town: Mod Economy** solves this cleanly via a minimal, open-source `VERSION.dll` proxy (`KERNEL32.dll`-only, 17 standard exports forwarded to `System32\version.dll`):

- **Full In-Game Shop Integration:** Injects balanced prices and localized **EN / RU** taglines directly into the engine's native `shop.toml` parser (`parse_shop`), automatically displaying modded items under the **MACHINES** and **ATTACHMENTS** tabs with their native mod thumbnails (`mod-pictures/`).
- **125 Hand-Balanced Items across 37 Workshop Modpacks:** Every price is calibrated against Dirt Town's vanilla economy (`compactor = 140k`, `screener = 80k`, `feeder = 70k`, `tiltrotator = 45k`, `breaker = 30k`, `rock_claw = 28k`, `loader_rock_bucket = 24k`, `planing_bucket = 3.85k`) and each item's real specs (operating mass, engine kW/torque, rimpull, container volume m³, crusher yield/speed, intake L/s, hydraulic complexity, and operator electronics).
- **Automatic Future-Mod Pricing:** Any new Workshop mod you subscribe to later is automatically estimated from its `.toml` specs (mass, engine power/torque, jaw crusher yield, belts, container, winch, rams) and added to the shop — no update required!
- **Persistent Ownership & Save-Guard Safe:** Purchased mod items are saved to `player/owned.toml` using the game's native save flow. Safe to add to and safe to remove from existing saves at any time.
- **Hot Reload & Patch Resilience:** Automatically rebuilds the shop when mods are reloaded in the main menu (`mod_gen` tracking, preventing the vanilla `ud2` crash on removed entries). Uses 100% unique AOB signature scanning (no hardcoded RVAs) and safely disables itself if a future game update changes the binary.

## Installation

### Option 1 (Recommended — From Steam Workshop Folder)

1. Subscribe to **[Dirt Town: Mod Economy](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526)** on Steam Workshop — Steam downloads `VERSION.dll` and `mod_shop_prices.toml` into `...\Steam\steamapps\workshop\content\5275590\3862247526\`.
2. In Steam, right-click **Dirt Town** → **Manage** → **Browse local files**.
3. Copy **`VERSION.dll`** and **`mod_shop_prices.toml`** from the Workshop folder (`...\workshop\content\5275590\3862247526\`) into the game root folder next to `dirttown.exe`.

### Option 2 (Alternative — GitHub Releases)

1. Download **`DirtTownModEconomy-v1.0.2-win64.zip`** from [GitHub Releases](https://github.com/druidqwerty/DirtTownModEconomy/releases/latest) (identical CI-built binary with SLSA Build Provenance & `SHA256SUMS.txt`).
2. Extract **`VERSION.dll`** and **`mod_shop_prices.toml`** into the game root folder next to `dirttown.exe`.

To uninstall, simply delete `VERSION.dll` and `mod_shop_prices.toml`.

## Configuration (`mod_shop_prices.toml`)

You can edit `mod_shop_prices.toml` directly or put personal overrides in `mod_shop_prices.local.toml` (same folder) so they survive updates:

```toml
[settings]
enabled = true
language = "auto"                # "auto" (matches game/OS), "en", or "ru"
price_multiplier = 1.0           # Global scale (e.g. 0.5 = easier, 1.5 = harder)
auto_price_unlisted = true       # Auto-price future Workshop mods not listed below
default_vehicle_price = 180000.0
default_trailer_price = 35000.0
default_attachment_price = 12000.0
require_mod_in_coop = true       # Host: require joining friends to have this mod (set false to allow vanilla clients)
debug_log = false
```

- To make any specific mod item free again, set `price = 0` or `free = true` under `[item_id]`.
- Diagnostic logs are written to `dirttown_mod_economy.log` next to `dirttown.exe`.

## Price Tier Overview (37 Workshop Packs / 125 Items)

| Tier | Range (cr) | Representative Modded Equipment |
|---|---:|---|
| Attachments, Tools & Rigging | `750 – 48,000` | Mini Scooter Blade (`750`), S70 Tool Pack (`2.9k – 38k`), RL586 / L350H / KAT 895 / HX-90 buckets & claws (`6k – 48k`), LTM ballasts/racks/slings/spreaders (`3.5k – 45k`), Modular Bridges (`18k – 42k`) |
| Compact & Early-Mid Fleet | `8,500 – 250,000` | Midpanic Scooter (`8.5k`), RAM 1500 TRX / Tracked (`82k / 98k`), KAT R75 Roller (`92k`), Flowmaster V4.2 (`95k`), KAT T450 (`95k`), Kestrel S6 (`115k`), HD Stacker F (`115k`), Maz L30D–L50D (`145k – 245k`), 379 Dump (`148k`), MST-4000 Ramp (`165k`), Tatra 813 8×8 (`168k`), KAT G160 (`175k`), KAT D6 (`215k`), Vertex JC1813 Classic (`230k`), JK K6 (`235k`), CAT 160M Road (`240k`) |
| Heavy Quarry & Mid-Late Fleet | `255,000 – 595,000` | Rock Claw Loader (`255k`), BW TC16 Crane (`255k`), CAT 160M Snow (`265k`), GH RL586 (`265k`), Velvo FH16 (`270k`), Liebherr TA 210 (`275k`), Scoop Rouge (`285k`), Maz L60D (`305k`), Vertex JC1813X (`310k`), South Sucker 8×4 (`315k`), Long Reach Excavator (`335k`), BL8 Bucket-Ladder Excavator (`340k`), GH BD776 GradeMaster / PAT (`350k / 380k`), Volvo A60 (`355k`), Basalto TR-300 (`375k`), Volvo L350H (`385k`), PC700LC-11 (`415k`), TA 230 (`415k`), Volvo R100 (`430k`), KAT 755 Mammoth (`450k`), KAT 990 Ironclad (`460k`), JK K8 (`495k`), LTM 11200 5t (`520k – 585k`), GH EarthMover (`540k`), KAT 895 Bedrock Plain/Thumb (`560k / 595k`), TA 250 (`590k`) |
| Endgame Megamachines & OP Yield | `780,000 – 1,850,000` | Hexcavator HX-90 (`780k`), TA 270 (`820k`), Vertex JC1813 High-Yield 6× (`880k`), KAT 1120 Rampart (`890k`), LTM 11200 210t (`920k`), Rivet BW-50 Bucket Wheel (`980k`), TA 290 (`1.10M`), Grabenfraese GF 68 (`1.15M`), MASSFORGE L250 (`1.18M`), LTM 11200 392t (`1.18M – 1.24M`), CAT 8200 Dragline (`1.25M`), Vertex JC1813X High-Yield 8× (`1.28M`), Boeschungsfraese BF 45 (`1.35M`), Liebherr R 9800 HD (`1.45M`), MASSFORGE H400 Colossus 178 m³ (`1.85M`) |

*(Full 125-item schedule: see [`config/mod_shop_prices.toml`](config/mod_shop_prices.toml).)*

## Save-Guard & Multiplayer Compatibility

- **Safe to add** to existing saves — already-placed site vehicles stay untouched; unpurchased modded classes move from `YOURS` to `SHOP`.
- **Safe to remove** at any time — delete `VERSION.dll` and `mod_shop_prices.toml`; Dirt Town's `player/owned.toml` reader cleanly tolerates any saved mod IDs without errors, and modded items return to vanilla free behavior.
- **Multiplayer / Co-op:**
  - **Zero handshake/join conflicts:** `VERSION.dll` patches the shop strictly in memory and never modifies `data.pack` or game files on disk (data stamps match vanilla clients).
  - **Host + Client both with addon:** Fully compatible; each player buys modded machines into their own local `player/owned.toml`.
  - **Host without addon + Client with addon:** Fully compatible; the client buys mods locally and spawns them on the host normally.
  - **Host with addon + Client without addon (`require_mod_in_coop = true`, default):** The host automatically rejects unmodded joiners (or players with `enabled = false`) before map download with a clear EN/RU on-screen message so nobody can spawn modded vehicles for free. Set `require_mod_in_coop = false` in `mod_shop_prices.toml` (or `.local.toml`) on the host if you want to allow vanilla friends to join.
  - **Driving a teammate's modded vehicle:** Allowed normally without granting a free shop unlock.
- **Minimal & Auditable:** Built with MSVC `/MT` (zero external runtime DLLs), imports strictly `KERNEL32.dll` only — no DirectX hooks, no overlays, no network calls.
- **Tested on:** Dirt Town `0.2.0` (build `20263572033`, `staging4`).

## Building from Source

Requires MSVC BuildTools x64, CMake 3.20+, and Ninja:

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\test_mod_economy.exe .\build\VERSION.dll
python tools\verify_prices.py
```

## Security, VirusTotal & Checksums (`v1.0.2`)

- **Transparent GitHub Actions CI & Build Provenance:** Every commit and release tag is built publicly on GitHub's `windows-latest` runners via [`.github/workflows/release.yml`](.github/workflows/release.yml), verified by 9 automated unit/PE test suites (`KERNEL32.dll`-only + 17 exports), and signed with cryptographic SLSA Build Provenance (`actions/attest-build-provenance`).
- **Exact CI-attested `v1.0.2` checksums (`SHA256SUMS.txt`):**
  - `VERSION.dll`: `SHA-256 = 0E59EBD8D0EEB3D1BD4252C6E3CC41FC9C457AA94ECBC5F4C823C9BBC45B40F9`
  - `mod_shop_prices.toml`: `SHA-256 = E865A0D73AA4227D09D59FA3CD424585845496D16DA6EACA7C77C85948E1F09A`
  - `DirtTownModEconomy-v1.0.2-win64.zip` (`183,691` B): `SHA-256 = F0BD97DF296B7CA7D030CFA20F1C8497B1A4366F76B6C671DDBA75CE85E8CE67`
- **VirusTotal reference scan (`v1.0.0` release ZIP):** [1/65 — 64/65 Undetected](https://www.virustotal.com/gui/file/8d9162c2b1a37113e06b10c01da865d2702b66e3bd124b0e46196c4dd1baef5e)
  - **Why 1/65 (`Tamiza: Heur.Win32.DllSideload.ProxyHijack`)?** That single generic heuristic triggers on unsigned Windows proxy DLLs named `VERSION.dll` that forward exports to `C:\Windows\System32\version.dll` — the exact same loading mechanism used by BepInEx, UE4SS, ReShade, and other game mod loaders. You can inspect the entire 17-line proxy forwarder in [`src/version_proxy.cpp`](src/version_proxy.cpp) or build from source yourself.

---

Copyright (c) 2026 druidqwerty. MIT License.

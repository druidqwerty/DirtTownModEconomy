# Dirt Town: Mod Economy `v1.1.1`

> Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

## Required Game Build: `Staging 4` (`staging4`)
> **IMPORTANT:** This mod requires the latest **`staging4`** test branch of Dirt Town in Steam (build `20263572033`+).
> - **EN:** Steam Library → right-click **Dirt Town** → **Properties...** → **Game Versions & Betas** → select **`staging4`** (*"The next build, before everyone gets it"*, no access code needed).
> - **RU:** Библиотека Steam → ПКМ по **Dirt Town** → **Свойства...** → **Версии и бета-версии** → выберите **`staging4`** (*«The next build, before everyone gets it»*, код доступа не требуется).

## What's New in `v1.1.1`

### 1. Hand-Balanced Prices & EN/RU Taglines for 23 New Workshop Modpacks (+131 Items → **61 Mods / 257 Items**)
- Expanded hand-balanced pricing and factual EN/RU shop descriptions from **38 mods / 126 items** to **61 Steam Workshop equipment packs / 257 items** (`550 – 1,295,000 cr`), calibrated strictly to real `.toml` operating mass, engine kW/torque, rimpull, bucket volume, crusher yield, and the `v1.0.3` post-cut scale:
  - **Mining & Heavy Quarry Giants:** Cat 6090 FS Mining Shovel (`960k`), LTM 1650-8.1 Mobile Crane (`560k` + 7 ballasts/loads/20 m jib `6.5k – 34k`), LYNX 992 (`525k / 575k` Chains + 4 buckets), Cat D11 Mining Dozer (`365k`), RockMaw RM490 Road Mill (`315k`), Liebherr Dozer Pack PR 736–776 (`190k – 515k`), Liebherr Excavator Pack R 936–R 956 (`195k – 305k`), MAZ-537 8x8 Crane (`220k`).
  - **Loaders, Haulers, Tractors & Spreaders:** Chargeuses XP (`120k – 195k`), LYNX 966 (`160k` + 6 buckets), Liebherr LR 626 / LR 636 Crawler Loaders (`115k – 150k` + 10 buckets), MAZ-537 8x8 Pack (`130k – 155k` + 2 trailers `58k / 68k`), Self-Propelled Chip Spreader (`165k / 205k`), GH 290 D26 K 6x4 (`95k`), JCB Fastrac Pack (`72k – 145k`, incl. Fastrac Two).
  - **Compact Fleet, Trailers & Tool Packs:** Bobcat Pack (`24k – 155k`, 7 machines + 13 tools), Cat 299D3 Pack (`88k` + 5 tools), Land Cruiser 79 Pack (`48k / 54k`), POLIC3 Trailer Pack (`28k / 42k`), Attachment Pack for Excavator & Loader (25 S70/loader tools `2.1k – 28k`), and Excavator Buckets R970/PC700/CX750D (`12k – 21k`).

### 2. Optional Steam Workshop Dependencies List
- Listed all **61** covered vehicle/equipment Workshop packs in Steam Workshop's **Required Items** sidebar (via `workshop/dependencies.txt` + `dt_wsupload.py --deps`, excluding pure map mods and our own mod).
- **100% Optional:** You do **NOT** need to subscribe to any of those 61 packs — Mod Economy works with any subset of mods and automatically estimates prices for any other Workshop vehicle or attachment mods via `auto_price_unlisted = true`.

### 3. Includes All `v1.1.0` Features
- In-game **Sell button** (`80%` of recorded purchase price with HMAC-SHA256 ledger & anti-abuse, modded vehicles & attachments only), **3-minute Test Drive** (`5%` fee, modded vehicles only, zero `.save`/`owned.toml` leaks), and **Co-op Sync v2** (`0x7E` + `0x7F` host enforcement).

## Installation
- **Step 0 (Required):** Switch Dirt Town to **`staging4`** in Steam (see above).
- **Option 1 (Recommended — Steam Workshop):** Subscribe to [Steam Workshop `#3862247526`](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) and copy `VERSION.dll` + `mod_shop_prices.toml` from `...\Steam\steamapps\workshop\content\5275590\3862247526\` next to `dirttown.exe`.
- **Option 2 (Alternative — GitHub Releases):** Download **`DirtTownModEconomy-v1.1.1-win64.zip`** below and extract `VERSION.dll` + `mod_shop_prices.toml` next to `dirttown.exe`. Verify checksums against **`SHA256SUMS.txt`** and the attached **SLSA Build Provenance** attestation.

Copyright (c) 2026 druidqwerty. MIT License.

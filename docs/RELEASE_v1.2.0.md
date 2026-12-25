# Dirt Town: Mod Economy `v1.2.0`

**Major Feature Release — In-Game 4-Tab Economy Panel, Quick Catalog & Side-by-Side Machine Comparison (`E1`), Transaction History & Savings Goal, Test Drive Deposit Credit & Buy-from-HUD, Config Auto-Backup/Recovery, Calibrated Auto-Pricer v4, and 266 Workshop Items (`61` Packs)**

> **Required Game Build:** Dirt Town `0.2.0` **`staging4`** test branch in Steam (build `20263572033`+).
> **Steam Workshop Required Items are OPTIONAL:** All 61 vehicle packs listed under Steam's *"Required Items"* sidebar are **100% optional** — Mod Economy works with any subset and automatically prices any other Workshop vehicle mods.

---

## What's New in `v1.2.0`

### 1. In-Game 4-Tab Economy Panel inside Forward Station (`A1–A5`)
Open via the compact top-right **`Mod Economy [containers/max]`** button in Forward Station (zero FPS overhead while collapsed):
- **Live Settings Editor (`A1`) & Live Co-op Broadcast:** Adjust global multiplier, category percentages (vehicles / trailers / attachments), Sell refund %, Test Drive duration / fee % / deposit credit, Co-op mod requirement, language, and auto-pricing right inside the game — saved atomically to `mod_shop_prices.local.toml` and pushed live via `0x7E` to every connected modded friend! Co-op clients see a clear read-only view of active host rules (local language & Goal HUD toggle stay editable).
- **Live Price Impact Preview (`A2`):** Before clicking *Apply & Save*, inspect the exact formula breakdown (`Base x Mult x Cat% -> Final`, plus Test Drive fee & Sell refund) for the currently selected item and 3 representative fleet anchors (including auto-priced unlisted mods).
- **1-Click Difficulty Presets (`A3`):** `Easy Start` (`0.6x`, `90%` sell, `2%` TD / `4m` / credit ON), `Standard`, `Hardcore` (`1.5x`, `65%` sell, `8%` TD / `2m` / credit OFF), and `Free Attachments`.
- **Quick Per-Item Price Override (`A4`):** Adjust the selected modded item (`-25%`, `-10%`, `+10%`, `+25%`, `Make Free`, `Reset Price`) straight into `mod_shop_prices.local.toml` with live co-op sync.
- **Config Auto-Backup & In-Game Recovery (`A5`):** Valid configs automatically maintain SHA-256 deduplicated `.bak` snapshots. If a manual edit breaks TOML syntax, the mod falls back in-memory to `.bak`, shows a one-time toast + yellow recovery banner with the exact parse error, and provides 1-click **`Restore main .bak`**, **`Restore local .bak`**, and **`Reset .local.toml`** (broken files archived to `.broken.bak`).

### 2. Quick Catalog, Mod-Pack Bundles, Side-by-Side Compare (`E1`) & Portfolio (`B1–B3`)
- **Quick Catalog (`B1`):** Filter all installed modded items by status (`All` / `Unowned` / `Owned` / `Affordable` / `Favorites`), category, price tier, alphabet groups (`A-C`..`Q-Z`), and **installed Mod Pack** (with `owned/total` counts), sort by `Default` / `Price^` / `Pricev` / `Name`, star **Favorites**, and click any item to select it directly in Forward Station (`std_string_assign`).
- **Mod-Pack Bundle View (`B2`):** Inspect every item belonging to the selected item's mod pack, full pack cost, remaining unowned cost, and 1-click jump to any pack item.
- **Side-by-Side Machine Comparison (`E1`):** Compare any two machines (`A vs B`) directly in the Catalog tab: shop price & exact `B - A` difference, Test Drive fee, Sell refund, operating mass (`t`), engine power (`kW`), price per ton (`cr/t`), site voxel container slot flag (`16` cap), and hydraulic ram count.
- **Portfolio, Site Container Counter & Unlisted Mods Inspector (`B3`):** View modded fleet totals (owned vehicles/attachments, HMAC ledger total, total sell value), live **site voxel container slots (`active / max`, base `16` + extra)** + read-only `can_bring_class` spawn check, full AOB/HMAC/backup/co-op health diagnostics, and list of auto-priced unlisted mods with **1-click Export Draft File** (`mod_shop_prices.unlisted_export.toml`).

### 3. Informational Transaction History & Savings Goal Tracker (`C1–C2`)
- **Transaction History (`C1`):** Records up to 200 recent operations (`Buy`, `Buy(-TD)`, `Sell`, `TestDrive`) with local timestamps, deltas, credited deposit, post-op balance, and `SP`/`Host`/`Co-op` context in `player/mod_economy_history.toml` (strictly informational starting from `v1.2.0`; Sell refunds remain exclusively governed by the tamper-evident HMAC-SHA256 ledger).
- **Savings Goal (`C2`):** Pin any unowned paid mod item as your goal (`mod_economy_prefs.toml`), track progress in an optional compact HUD badge (`Goal: Name [78% | need 42,000 cr]`), receive a one-time *"Goal Reached"* toast, and auto-clear upon purchase.

### 4. Test Drive Deposit Credit, Buy-from-HUD & Auto-Pricer v4 (`D1–D2`)
- **Test Drive Deposit Credit (`test_drive_credit_on_buy = true`, 0% Arbitrage) & Buy-from-HUD (`D1`):** While an active Test Drive is running, you can buy the vehicle directly from the Test Drive HUD (2-click 5s confirmation) and have your paid Test Drive fee credited toward the purchase (net outlay = exact shop price, 0% arbitrage; SP/Host supports pre-advance with guaranteed rollback when `credits < price <= credits + feePaid`; Co-op client refunds deposit immediately upon confirmed delivery). Also adds a 30-second warning toast and backward-compatible `0x7E` v2 header flags (`0x20`/`0x40`, seamlessly compatible with `v1.1.0–v1.1.2` hosts/clients).
- **Calibrated Auto-Pricer v4 (`D2`):** Re-calibrated `EstimatePriceFromItemToml` on all 257+ Workshop items (separating heavy passive crane ballasts/rigging `>= 3200 kg`, smooth micro-vehicle ramp, `bucket.half_width`, scaled rams/controls/scripts) — **94.2%** of catalog items fall within `0.5x–2.0x` of hand-balanced prices (outliers reduced from 43 to 15).
- **Catalog Expansion (+9 New Workshop Variants → `266` Items / `61` Packs):** Added hand-balanced prices and EN/RU taglines for the latest Workshop updates to **Maz Haulers** (`L50D/L50+/L60D/L60+` & `Sideboards` variants, +6) and **G 350 d | Station Wagon 4.5 Pack** (`High Trail`, `Snowcat`, `6x6 Expedition`, +3).

---

## Technical Verification
- **PE & Safety:** Strictly **`KERNEL32.dll`-only** imports + **17/17** `System32\version.dll` forwarders; zero changes to `saves/*.save` or `player/owned.toml`.
- **AOB Resolution:** **76/76** unique 1-hit AOB targets (`13` core + `4` handshake + `5` sync + `47` v1.1 features + `5` v1.2 UI + `2` v1.2 containers) with independent graceful degradation per group.
- **Automated Tests:** **18/18** C++ unit/PE/codec/HMAC/ProfileStore/auto-pricer/anti-arbitrage tests PASS (live `dirttown.exe` & CI `--skip-game-exe`) + `tools/verify_prices.py` **100% PASS** (`61` mods / `266` items, byte-synced TOML).
- **Independent Audit:** Full ABI/disassembly, concurrency, security, and UI audit (`v12-critic`, 2 rounds) → **`VERDICT: PASS`**.

Copyright (c) 2026 druidqwerty. MIT License.

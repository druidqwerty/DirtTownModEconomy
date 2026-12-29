# MODLOG — Dirt Town: Mod Economy

## v1.3.0 (2026-12-29) — fleet planning and spending reports

- Starting point: v1.2.5 (`778c8b0`), Dirt Town `0.2.0 d92831bb5c11`, Steam `staging5` build `27700264`. Keep the existing 76 targets, proxy and sync protocol. Use the station's existing catalog, live shop prices, player-owned set and ImGui API; never issue purchases from the planner. Keep local preferences separate from the price config and transaction ledger.
- Isolated clone, copied game and private save-guard root only. Baseline: MSVC x64 Release, CTest and 20 native groups passed. The CI-only catalog check passed but the local Workshop comparison caught missing `liebherr_r920`, `liebherr_r924` and `volvo_l350h_classic`.

- `src/shopping.*`, `src/profile_store.*`, `src/economy_ui.*`, `src/economy_features.cpp`: added a fifth Plan tab (64 unique IDs, ordered or cheapest first, local reserve, pack/favorites import, explicit cleanup and shop links), A/B replacement quotes and filtered net spending. Prices are read live, missing items are preserved, and a deposit is not credited twice. No new hooks, save transactions or packet fields. The HUD no longer copies the favorites list with the panel closed.
- Corrected the three button palette indices against `v1.92.9-docking` (22/23/24), preserved long class IDs, added Reset, orphan goal removal and rollback feedback. Review found three edge cases: invalid quotes becoming free, a reserve label when preferences could not load, and unknown escape sequences in a goal ID. Fixed and covered by regression cases.
- Price list: R 920 at 180,000 cr and R 924 at 190,000 cr between R 914 and R 936; L350H Classic matches the 270,000 cr original. Workshop comparison: 274 local IDs from 61 packs, plus five retained IDs. The real station listed 265 mod items, all covered. Its list excludes the two loose slings and seven spreader variants in pack 3857075806. The catalog is 279 rules, not a promise that every pack will expose every class.
- MSVC x64 `/MT /W4 /WX`: native groups 24/24 including 76/76 real executable targets, 17 forwarders, KERNEL32-only, 279-rule sync (7,081 bytes). CTest passed for Debug and Ninja Release. Added an optional real ImGui test with synthetic shop data and six language/resolution combinations, using [v1.92.9-docking](https://github.com/ocornut/imgui/tree/9b4eb24cee2071e61dc1f9ef3e5228097cdde720) only in the test executable. Local off-screen WARP review covered the five tabs, filtered history, priority, cheapest-first and replacement estimates.
- Live check: the first harness closed its own game early due to an exclusive log reader. The corrected shared reader and explicit process checks verified menu + shop (265 explicit mod entries, 13 base, fallback=0), all 24 hooks, clean exit and Save-Guard 43/43 both standalone and with Character Skins, Fast Load and Radio DLLs. The next clean run also confirmed no residual startup warning. No physical desktop input. No in-world transactions, two-PC co-op or audio playback tested.
- Distribution: GitHub. The previous Workshop guide was unavailable before release. No Workshop update or replacement item submitted. Staged guide text is reference material only. The existing installer downloads stable GitHub builds and recognizes all three DLL markers. No queue or installer repository changes. The bilingual Boosty card is a draft, not an announcement.
- Preflight: source lint clean. Five allowed ZIP members only. The generic package linter expects a file named README; the archive deliberately uses `INSTALL.txt` as its bilingual installation and configuration guide, alongside both licenses.

---

## v1.2.5 (2026-12-28) — Dirt Town staging5 compatibility

- `src/aob.{h,cpp}`: updated all 76 AOB patterns, RVAs, and cross-checks for Dirt Town `staging5` (`0.2.0 d92831bb5c11`, build `20263610013`, Steam buildid `27700264`, `dirttown.exe` 31,951,640 B). Fixed `load_shop` offsets (`shop_once_guard` at `+0x07`, `shop_singleton` at `+0x0E`, `parse_anchor` at `+0x15a`/`0x00e1f8a`, `dtor_anchor` at `+0x1b5`), tightened `save_core` (`0x0fa7030`, avoiding false match at `0x040e180`), tightened `remove_machine` (`0x0f8b510`), cross-checked `get_mod_registry` (`0x04cc690`) and decoded `get_mod_gen` (`0x04baf40`) from `station_items` calls (`+0x33`/`+0x3B`), and decoded `get_player_dir` (`0x07e9470`) from `save_owned+0x21` with prologue verification. Updated co-op teardown targets (`net_session_dtor = 0x0b620c0`, `net_session_leave = 0x0b3a4e0` called from `run_world` at `0x92c6a3`, `net_peer_drop = 0x0b60680`). All 23 ImGui 1.92.9 targets shifted by `-0xda7c0` and resolved uniquely.
- `src/hooks.cpp`, `src/economy_features.cpp`: updated `kNetSessionIsHostOff = 0x1BA4` and all `Game*` offsets (`kGameIsEditorOff = 0x0D8E8`, `kGameOwnedStateOff = 0x0E018`, `kGameMachinesDataOff = 0x11820`, `kGameMachinesCountOff = 0x11828`, `kGameBedPoolOff = 0x11A18`, `kGameBringPendingOff = 0x11A20`, `kGameIsHostOff = 0x11A28`, `kGameSeatedIdxOff = 0x11A4C`, `kGameSeatStateOff = 0x11A50`, `kGameLocalPlayerIdOff = 0x11B14`, `kGameBroughtDataOff = 0x11DB0`, `kGameBroughtCountOff = 0x11DB8`, `kGameBringerDataOff = 0x11DC8`, `kGameBringerCountOff = 0x11DD0`, `kGameHostIsGoneOff = 0x12148`, `kGameIsMultiplayerOff = 0x121C0`, `kGameIsPlayingTakeOff = 0x121C2`, `kGameContainerTotalOff = 0x12398`, `kGameContainerFreeOff = 0x123B0`).
- `src/economy_ui.cpp`: bumped version labels to `v1.2.5`.
- `tests/test_mod_economy.cpp`: updated all 76 expected staging5 RVAs in `Test4_RealBinaryAobResolution`.
- Updated `README.md`, `INSTALL.txt`, `workshop/content/README.txt`, `workshop/workshop_en.txt`, `workshop/workshop_ru.txt`, `docs/BOOSTY_1.0.0.md`, and created `docs/RELEASE_v1.2.5.md`. Left historical `docs/RELEASE_v1.0.3..1.2.4.md` untouched.
- Verification: MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), `ctest --test-dir build --output-on-failure --no-tests=error` (`--skip-game-exe`) 1/1 passed (`0.39s`), `test_mod_economy.exe` against live `staging5` `dirttown.exe` passed 20/20 test groups + catalog sync (`276` items, `7,000` B) + `76/76` AOB targets + `KERNEL32.dll`-only & 17 forwarder exports, `python -B tools/verify_prices.py --ci` passed (`62` mods, `276` items). Live game launch, in-world transactions, and co-op were not run.

---

## v1.2.4 (2026-12-27) — delivery credit and profile reliability

- `src/economy_features.cpp`, `src/ledger.*`, `src/config.cpp`: use the amount actually debited on delivery for history, notifications and purchase credit. A balance of 17 at delivery against a requested fee of 50 previously allowed 50 credit. Refuse to erase ownership when the refund cannot increase the balance. Multiply before dividing percentages (29% of 100 → 29, 29% of 50 → fee 15); route preview through the same refund calculation. No changes to ledger authentication or network format.
- `src/profile_store.cpp`: roll back failed preference/history writes, including the oldest ring entry; never replace a profile file with one exceeding its 512 KiB read limit. Updated panel labels to v1.2.4.
- Registered CTest and wired it into the release workflow. MSVC x64 Release `/MT /W4 /WX` built locally; vendored MinHook reports a CMake compatibility deprecation. `ctest --test-dir build/audit124 -C Release -V --no-tests=error`: 1/1 passed (20 numbered groups, synthetic AOB only, KERNEL32-only and 17 forwarders). Shipped catalog → v2 → client: 276 items, 7,000 bytes, all prices and free flags matched. `python -B tools/verify_prices.py --ci` passed; 62 distinct IDs in the dependency list / 276 entries.
- CI release ZIP now includes `MinHook.LICENSE.txt` alongside `LICENSE`; verified all five local ZIP members against sources. Updated EN/RU guides and the local card copy.
- Local staging4: 76/76 signature checks, 276 rules loaded, 24 hooks installed. Combined five-mod startup to the menu and clean exit; protected files unchanged. Dedicated modkit registry passed. In-world purchases, sales and online sessions not exercised.

---

## v1.2.3 (2026-12-27)

### Catalog Expansion: +TA 230 XL Articulated Dump Truck (`3861039981`, `62` Packs / `276` Items)
- **Pricing (`config/mod_shop_prices.toml`, `tools/verify_prices.py`, `workshop/dependencies.txt`):**
  - Added hand-balanced prices and factual EN/RU taglines for **`TA 230 XL Articulated Dump Truck`** (`Workshop 3861039981`, 2 items): **`ta230`** and **`ta230_camo`** at **`185,000 cr`** (`27.5 t`, `340 kW`, `290 kN`, `56.9 km/h`, `26.5/33.4 m³` XL bed, rear pin hitch; livery parity `ta230 == ta230_camo`, monotonicity `hauler_l50d_boards 180k < ta230 185k < hauler_l50p 190k < fo_volvo_a60 250k`).
  - Retained all 5 public entries of `3858942398` (`Liebherr TA 210–290`) in `mod_shop_prices.toml` and whitelisted them in `RETAINED_CATALOG_IDS` inside `tools/verify_prices.py` so subscribed Workshop items remain 100% enforced with zero silent drift (`62` supported packs / `276` items).
  - Updated Economy Panel version badges (`src/economy_ui.cpp`) to `v1.2.3`.
- **Verification (`v1.2.3`):**
  - MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), **`19/19` tests PASS** (`76/76` live AOBs + `--skip-game-exe`, strictly `KERNEL32.dll`-only + 17/17 forwarders), `verify_prices.py` + `--ci` **100% PASS** (`62` mods / `276` items).

---

## v1.2.2 (2026-12-27)

### CAT Machinery Economy Rebalance, Default 1-Minute Test Drive (`60 s`) & +8 New Workshop Items (`274` Total)
- **CAT Rebalance (`config/mod_shop_prices.toml`, `tools/verify_prices.py`):**
  - Audited real physics specs (`power`, `rimpull`, `longitudinal_friction`, blade width, `cut.sharpness`, `push = false`) across all CAT equipment packs:
    - **`cat_d11_mining` (`Cat D11 - Mining Dozer`, newly split item):** added explicit price **`585,000 cr`** (was auto-priced at `305,000 cr`; `900 kW`, `1450 kN`, `2.7` friction, `6.34 m` 11U blade, `12.2 km/h`, ripper + auto-leveling — strictly above Liebherr PR 776 `515k`).
    - **`cat_d11_dozer` (`Cat D11 - Extra Power`):** raised **`365,000 → 790,000 cr`** (`sharpness = 0.006` + `push = false` ultra-low-drag blade — strictly above KAT 1120 Rampart `625k`).
    - **`cat6090_tripower` (`Cat 6090 FS`):** raised **`960,000 → 1,190,000 cr`** (`251.4 t`, `2400 kW` hydraulic pump, `52 m³` bottom-dump TriPower bucket with `push = false` — strictly above R 9800 HD `1,015k`).
    - **`cat8200` (`CAT 8200 Dragline`):** raised **`875,000 → 960,000 cr`**.
    - **`cat299d3_jaune`/`noir`/`noir_pg` (`Cat 299D3 XE`):** raised **`88,000 → 118,000 cr`** (`160 kW`, `135 kN`, `2.25` friction), plus blade `7,500 → 11,500 cr`, HM418 mulcher `15,000 → 21,000 cr`, grapple `6,500 → 7,500 cr`, toothed bucket `3,800 → 4,200 cr`.
    - **`road160m` / `snow160m` (`CAT 160M`):** raised **`170,000 / 185,000 → 195,000 / 215,000 cr`** (`4.27 m` moldboard, 15 / 19 rams).
- **Default 1-Minute Test Drive (`60 s`) Across All Machinery (`src/config.{h,cpp}`, `src/sync_codec.{h,cpp}`, `src/economy_features.cpp`, `src/economy_ui.cpp`, `config/mod_shop_prices.toml`):**
  - Switched `kDefaultTestDriveDurationSec` / `Settings::test_drive_duration_sec` / `HostSyncPayload::test_drive_duration_sec` / `mod_shop_prices.toml` from `180 s` → **`60 s`** (presets: `EasyStart = 120 s`, `Standard = 60 s`, `Hardcore = 45 s`, `FreeAttachments = 60 s`), updated Economy Panel duration chips to `{ 60, 120, 180, 300 }` (`1m / 2m / 3m / 5m`) + exact `tdRowW` measurement, and guarded `warned30s` with `td.durationSec > 35`.
  - Updated Economy Panel version badges to `v1.2.2`.
- **+8 New Steam Workshop Variants (`61` Mods / `274` Items):**
  - Added `cat_d11_mining` (`585k`), `liebherr_r914` (`165k`), `l350h_pallet_forks` (`8.5k`), `volvo_l350h_high_tip_bucket` (`17.5k`), `dq_g350d_trailer` (`24k`), `dq_g350d_plow` (`72k`), `dq_g350d_tipper` (`86k`), `dq_g350d_crane` (`98k`) with factual EN/RU taglines and updated monotonicity checks in `tools/verify_prices.py`.
- **Verification (`v1.2.2`):**
  - Independent read-only audit (`v122-critic`): verified all 61 Workshop mods / 274 items and every `60 s` default/sync/UI path (0 CRITICAL / 0 HIGH); caught 2 MEDIUM tagline mass discrepancies (`cat299d3_lame` `679 → 714 kg`, `road160m`/`snow160m` `16.4/16.9 → 16.2/16.6 t` body sum matching `E1` Compare) + `LOW` `dq_g350d_crane` RU phrasing and `Test11` `0u → 60` fallback test coverage — all fixed and re-verified.
  - MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), **`19/19` tests PASS** (live `dirttown.exe` `76/76` AOBs + `--skip-game-exe`, strictly `KERNEL32.dll`-only + 17/17 forwarders), `verify_prices.py` + `--ci` **100% PASS** (`61` mods / `274` items).

---

## v1.2.1 (2026-12-26)

### UI Hotfix: Adaptive HiDPI / 4K Font-Scaled Economy Panel, User-Resizable Window & Scaled HUD Spacing
- **Root cause (verified from user 4K screenshot & `dirttown.exe` ImGui `1.92.9`):** Dirt Town scales ImGui font & style padding proportionally to display resolution/UI scale (~`30 px` font height, `48 px` button height, `18 px` horizontal `FramePadding`, `12 px` `ItemSpacing.y`, `15 px` `WindowPadding` at 4K — ~2× standard 1080p metrics). Hardcoded `690×620` panel size, `same_line(210.0f)`, fixed button widths (`24–58 px` / `392 px`), fixed child heights, `NoResize`, `winPos.y = 54`, and Goal HUD `y = 58` clipped controls and overlapped text on 1440p/4K screens.
- **Fix (`src/economy_ui.{h,cpp}`, `src/economy_features.cpp`):**
  - Added deterministic font-metric layout engine (`ComputeEconomyPanelLayout`) calibrated against Dirt Town's real ImGui `1.92.9` metrics (`CalcTextSize` + `DisplaySize`), dynamically computing `panel_w`, `panel_h`, `panel_top_y` (strictly below the toggle bar), `valColX` across all 8 Settings left labels, uniform stepper/toggle widths (`-0.05`/`+0.05`/`-10%`/`+10%`/`ВКЛ`/`ВЫКЛ`/`-5%`/`-1%`), Catalog `favW`/`goalW`/`cmpW`, and dynamic full-width Catalog select buttons (`-rightReserveW`).
  - Removed `ImGuiWindowFlags_NoResize`, added `ImGuiWindowFlags_HorizontalScrollbar` safety net on the main panel, switched steady frames to `ImGuiCond_FirstUseEver` (re-anchoring both position & size via `kCondAlways` on resolution/font/language changes), split the long Portfolio HMAC+Shop line into 2 clean lines, added `header_wrap` / `presets_wrap` and guaranteed `>= 3.5`-row minimum list-height fallbacks so `BeginChild` never collapses to `4 px` when `Pack Picker` or `ConfigHealth` banners are open on tight viewports.
  - Scaled Forward Station Sell/Test Drive button padding/gap and Test Drive / Savings Goal HUD vertical pitch (`hudRowPitch`) & horizontal spacing from live font height.
- **Verification (`v1.2.1`):**
  - Independent audit (`ui-critic`, 2 rounds, verified `imgui_button`/`CalcItemSize`/`BeginChildEx`/`imgui_begin` against `dirttown.exe`): caught 2 HIGH (EN→RU right-edge drift without pos re-anchor; negative-Y `BeginChild` collapse on tight viewports / open Pack Picker), 2 MEDIUM (unmeasured Portfolio/History/Catalog/ConfigHealth lines; `X` clipping on narrow header), and 3 LOW items; all 7 fixed and re-verified → **`VERDICT: PASS`**.
  - MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), **`19/19` tests PASS** (live `dirttown.exe` `76/76` AOBs + `--skip-game-exe`, strictly `KERNEL32.dll`-only + 17/17 forwarders, including `Test 19` mock-ImGui 720p–4K & cramped viewport checks), `verify_prices.py --ci` **PASS** (`61` mods / `266` items).

---

## 2026-12-26 — Steam Workshop Cleanup: 0 Required Items & Vehicle Packs Collection (`3863798859`)
- Removed all **61** `Required Items` dependencies from `3862247526` via `ISteamUGC::RemoveDependency` (verified `children = 0`); added `--clear-deps` support to `workshop/dt_wsupload.py`.
- Created public Steam Workshop Collection **`3863798859`** (`k_EWorkshopFileTypeCollection = 2`, `visibility = 0`, EN/RU titles & descriptions, preview image) containing all **61** native vehicle/equipment packs from `workshop/dependencies.txt` (`GetCollectionDetails` verified `61/61` exact match; ID stored in `workshop/collection_id.txt`).
- Updated `3862247526` EN/RU descriptions and `workshop/content/README.txt` (`5,741` B, strict guide-only text) with links to collection `3863798859`, and updated `README.md`, `INSTALL.txt`, and `docs/BOOSTY_1.0.0.md`.

---

## v1.2.0 (2026-12-25)

### In-Game 4-Tab Economy Panel, Quick Catalog & Side-by-Side Compare (`E1`), History & Savings Goal, Test Drive Deposit Credit & Buy-from-HUD, Auto-Backup/Recovery, Calibrated Auto-Pricer v4 & 266 Workshop Items (`61` Packs)
- **Binary Recon & Extended AOBs (`src/aob.{h,cpp}` — `76/76` unique 1-hit targets):**
  - Added 2 independent graceful-degradation AOB groups verified against `dirttown.exe` (`staging4`, build `20263572033`): `v12_ui_targets_resolved` (`imgui_set_next_window_size` `0x17f3250`, `imgui_set_next_item_width` `0x17f8af0`, `imgui_begin_child` `0x1829d10`, `imgui_end_child` `0x1826f80`, `std_string_assign` `0x1c51810` verified at `StationBoard::draw` `0x1314bc2`) and `v12_container_targets_resolved` (`can_bring_class` `0x1027de0`, `container_extra_slots` `0x0cd0510`, plus `bedPool +0x11A50`, `totalBeds +0x123D0`, `freeBeds +0x123E8`).
- **Config Engine, Auto-Backup/Recovery, Presets & Calibrated Auto-Pricer v4 (`src/config.{h,cpp}`):**
  - Added `test_drive_credit_on_buy = true`, 4 1-click difficulty presets (`EasyStart`, `Standard`, `Hardcore`, `FreeAttachments`), `ComputePricePreview` formula breakdown, `SaveLocalOverridesAtomic` (preserving `price <= 0` as `free = true`), SHA-256 deduplicated `.bak` auto-backups, in-memory `.bak` fallback on parse error (`LoadConfigFromDirWithHealth`), 1-click `RestoreConfigFromBackup` / `ResetLocalOverrides` (without resurrecting deleted `.local.toml` overrides from stale `.bak`), `ExportAutoPricedDraftFile` (`mod_shop_prices.unlisted_export.toml`), `ScanInstalledModCatalogMeta`, 5s cached `"auto"` language probe in `ShouldUseRussian`, and calibrated `EstimatePriceFromItemToml` v4 (separating passive heavy ballasts `>= 3200 kg`, smooth micro-vehicle ramp, `bucket.half_width`, scaled rams/controls/scripts — `94.2%` of 257 Workshop items within `0.5x..2.0x`).
- **In-Game 4-Tab Economy Panel (`src/economy_ui.{h,cpp}` — `A1–A5`, `B1–B3`, `C1–C2`, `E1`):**
  - Compact top-right toggle button (`Mod Economy [active/max]` or `! Config Issue`, zero per-frame catalog overhead while collapsed) opening the bilingual EN/RU 4-tab window (`Settings`, `Catalog`, `History`, `Portfolio`): live settings editor + live `0x7E` broadcast to modded co-op peers (`BroadcastHostSyncToModdedPeers` outside `g_shopLock`), co-op client read-only view, live A2 preview, A3 presets, A4 quick per-item override (`-25%`/`-10%`/`+10%`/`+25%`/`Make Free`/`Reset Price`), A5 parse-error recovery banner, B1 Quick Catalog (status/category/price/alpha/mod-pack filters, sort, favorites, 1-click native Forward Station selection), B2 Mod-Pack Bundle pane, **E1 Side-by-Side Compare (`A vs B`)** (`price`, `B-A diff`, TD fee, sell refund, mass `t`, power `kW`, `cr/t`, container slot, hydraulic rams), C1 transaction history, and B3 portfolio + live site voxel container counter + spawn check + health diagnostics + unlisted mod inspector & export.
- **ProfileStore, Test Drive Deposit Credit & HUD (`src/profile_store.{h,cpp}`, `src/economy_features.cpp`, `src/sync_codec.{h,cpp}`):**
  - Implemented `ProfileStore` (`mod_economy_history.toml` 200-entry ring buffer + `mod_economy_prefs.toml` favorites/goal/HUD toggle, strict syntax validation with corrupt-file write protection, atomic write; strictly informational — sell refunds remain HMAC-ledger only).
  - Added Test Drive Buy-from-HUD (2-click 5s confirmation), 30s warning toast, Savings Goal HUD badge & one-time reached toast, and honest `test_drive_credit_on_buy` (0% arbitrage; SP/Host pre-advance with guaranteed rollback when `credits < price <= credits + feePaid`, Co-op post-confirmation refund, double-credit guard).
  - Extended `0x7E` v2 header flags with `0x20` (`kFlagTestDriveCreditOnBuy`) and `0x40` (`kFlagHasV12Flags`) keeping `protoVersion = 2` for 100% backward compatibility with `v1.1.0–v1.1.2` hosts/clients.
- **Catalog Expansion (+9 New Workshop Variants → `61` Mods / `266` Items):**
  - Priced 6 new **Maz Haulers** variants (`hauler_l50d_boards`, `hauler_l50p`, `hauler_l50p_boards`, `hauler_l60d_boards`, `hauler_l60p`, `hauler_l60p_boards`) and 3 new **G 350 d Pack** variants (`dq_g350d_lift`, `dq_g350d_tracks`, `dq_g350d_6x6`); byte-synced `config/mod_shop_prices.toml` ↔ `workshop/content/mod_shop_prices.toml` and added byte-parity + `test_drive_credit_on_buy` checks in `tools/verify_prices.py`.
- **Verification (`v1.2.0`):**
  - Independent audit (`v12-critic`, 2 rounds): verified all 7 new RVAs + `QuerySiteContainersInfo` offsets against `dirttown.exe`; caught `CRITICAL #1` (`ImGuiWindowFlags_NoMouseInputs` `1<<9` vs `NoFocusOnAppearing` `1<<12`), `HIGH #2–#4` (60Hz disk/config copy, `.local.toml.bak` resurrection after reset, auto-priced preview base), `MEDIUM #5–#7` (lock order, lockless broadcast, scrollbar/height/cap, trailing `same_line`, client feedback), and `LOW #8–#9`; all fixed and re-verified → **`VERDICT: PASS`**.
  - MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), **`18/18` unit/PE/codec/HMAC/ProfileStore/auto-pricer/anti-arbitrage tests PASS** (`76/76` live AOBs, strictly `KERNEL32.dll`-only + 17/17 forwarders), `--skip-game-exe` PASS, `verify_prices.py` (`61` mods / `266` items) + `--ci` **100% PASS**.

---

## v1.1.2 (2026-12-25)

### UX Fix: Visible On-Screen Toast Details & Localized Engine Spawn-Refusal Hints (EN / RU)
- **Root cause verified in `dirttown.exe` (`show_toast` `0x140cc3270` → `0x14095f903` → `0x1413254b0`):** Dirt Town renders ONLY arg2 (`rdx`) on screen and only echoes arg3 (`r8`) into `run.*.log` (`toast: ...`). Previously, Sell refunds (`+41,600 кр`), Test Drive fees (`3м (-18,250 кр)`), and engine spawn refusal reasons (`this site has no room for another bed`, caused by the engine's hard 16-container site limit at `0x141027f04`) were passed in `r8`, leaving only *"Тест-драйв недоступен"* visible on screen.
- **Fix (`src/economy_features.cpp`):**
  - Updated `ShowGameToast` to combine `title` and `subtitle` (`title - subtitle`) into the visible on-screen string (`rdx`) and echo the same string to `r8`.
  - Added `FormatNativeBringError` translating all native Dirt Town bring-refusal strings (`no room for another bed/bucket/hopper`, `no room beside the station`, `cannot be spawned`, `no numbers left for another machine`, `not in the editor`, `not while a take plays`, `Test drive denied`) into clear, actionable **EN / RU** on-screen notifications while preserving the raw engine string in `dirttown_mod_economy.log`.
  - Clarified co-op client refusal toast in `Hook_apply_brought_wrapper` and deduplicated the detach-attachment toast.
- **Verification:** MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), `13/13` unit/PE tests PASS (`69/69` live AOBs, strictly `KERNEL32.dll`-only + 17/17 forwarders), `verify_prices.py` (`61` mods / `257` items) + `--ci` PASS.

---

## v1.1.1 (2026-12-25)

### +23 New Steam Workshop Modpacks (+131 Items → 61 Mods / 257 Items) & Optional Workshop Dependencies
- **Full Workshop Inventory & Spec Extraction (`61` equipment mods / `257` items):**
  - Cross-referenced all 77 numeric Workshop folders against live `run.20261225-030713.30640.log` (`station: lists mod item`) and raw `.toml` bodies: `38` existing mods (`126` items) + **`23` new equipment mods (`131` new items: `50` vehicles, `77` attachments, `4` trailers)**, strictly excluding `15` pure map mods and our own mod `3862247526`.
  - Hand-balanced all 131 new items (`$900 – $960,000 cr`, overall `min=$550`, `max=$1,295,000`, `sum=$35,293,050`) against our `v1.0.3` post-cut economy anchors with 100% factual EN/RU taglines: Cat 6090 FS Mining Shovel, LTM 1650-8.1 Mobile Crane + ballasts/loads/jib, LYNX 966 & 992, Cat D11 Mining Dozer, RockMaw RM490 Road Mill, Liebherr Dozer Pack PR 736–776, Liebherr Excavator Pack R 936–956, Liebherr LR 626/636 Crawler Loaders & Buckets, Chargeuses XP, MAZ-537 8x8 Pack & Crane, Bobcat Pack (20 items), Cat 299D3 Pack & Attachments, Self-Propelled Chip Spreader, POLIC3 Trailer Pack, Land Cruiser 79 Pack, GH 290 D26 K 6x4, JCB Fastrac Pack, Attachment Pack (25 tools), and Excavator Buckets R970/PC700/CX750D.
  - Updated `tools/verify_prices.py` (`EXPECTED_MOD_COUNT = 61`, `EXPECTED_ITEM_COUNT = 257`, +32 new family monotonicity/parity rules covering 131/131 new items) and byte-synced `config/mod_shop_prices.toml` ↔ `workshop/content/mod_shop_prices.toml`.
- **Optional Steam Workshop Dependencies (`workshop/dependencies.txt` & `workshop/dt_wsupload.py`):**
  - Generated `workshop/dependencies.txt` with all 61 covered equipment Workshop IDs (excluding `3862247526` and all 15 map mods) and added `--deps`, `--deps-only`, `--deps-file`, unknown-flag rejection, self-dependency guard, and `SteamAPI_Shutdown()` cleanup on AppID mismatch in `workshop/dt_wsupload.py`.
  - Clearly documented across Steam Workshop (EN & RU), `README.md`, `INSTALL.txt`, and `docs/BOOSTY_1.0.0.md` that all 61 Workshop Required Items are **optional** because the mod automatically estimates prices for any other Workshop mods.
- **Verification (`v1.1.1`):**
  - Independent audit (`critic-6`, Neon XHigh): verified all 131 prices/specs, all 61 WIDs, and `steam_api64.dll` ABI; caught 3 MEDIUM tagline inaccuracies (`remorque_plateau`, `chmzap_trailer`, `chargeuse_*`) + 4 LOW polishes; all fixed and re-verified → **`Verdict: PASS`**.
  - `python tools/verify_prices.py` (live Workshop scan `61` mods / `257` items), `--ci`, `py_compile`, and `test_mod_economy.exe` (`13/13`) all **100% PASS**.

---

## v1.1.0 (2026-12-25)

### In-Game Mod Sell (`80%` + HMAC Ledger), 3-Minute Test Drive (`5%`, Vehicles Only), Anti-Abuse & Co-op Sync v2
- **Reverse Engineering (`dirttown.exe` `staging4` build `20263572033`):**
  - Reversed `StationBoard::draw` (`RVA 0x130f6a0`), Dear ImGui `1.92.9` MinGW x64 ABI (19 functions, including trivial-aggregate `ImVec2` RAX return for `GetItemRectMin`/`GetItemRectMax`/`CalcTextSize` at `0x17efd40`), `OwnedState` libstdc++ RB-tree (`_Rb_tree_rebalance_for_erase` `0x1c86f10`, `std_string_dtor` `0x1c4e810`, `operator delete` `0x1c97450`, `save_owned` `0x0b21850`, `get_player_dir` `0x07e9c80`, `buy_exec` `0x0d646d0`), and `show_toast` (`0x0cc3270`, move semantics handled via `GameOwnedString` + `game_operator_new`).
  - Reversed roster/spawn/despawn/save lifecycle (`local_bring_entry` `0x0dded70`, `host_bring` `0x0ddb5d0`, `local_send_back` `0x0dda640`, `apply_brought_wrapper` `0x102b610`, `before_remove_unseat` `0x102a6f0`, `remove_machine` `0x1043080` confirming native uncoupling of coupled tools without deleting them, `queue_brought_broadcast` `0x102e910`, `leave_seat` `0x0d12d60`, `recovery_fee` `0x0d67400`, `record_found` `0x0d61b00`, `save_core` `0x1066c60`, `save_sync` `0x106b7b0`, `run_world` `0x09503f0`, `world_step` `0x1162860`, `hud_overlay` `0x1323dc0`).
  - Verified **47** new unique AOB targets (`69/69` total live targets) in an independent `features_targets_resolved` group (including independent `ResolveGameOperatorNew`) with graceful degradation.
- **In-Game Sell (`src/ledger.{h,cpp}`, `src/economy_features.{h,cpp}`):**
  - Added Sell button in Forward Station Shop (`MACHINES` & `ATTACHMENTS` tabs) for owned modded items ONLY (never vanilla, never free, never active Test Drive) with 2-step 5s confirmation (cleared on tab/subtab/item/ownership/world switch) and `CountDeployedUnits` lock (blocking sale while deployed, including `bringer == 0` loaded-from-save co-op units).
  - Implemented pure C++17 RFC 6234 SHA-256 + RFC 2104 HMAC-SHA256 purchase ledger (`mod_economy_ledger.toml` next to `player/owned.toml`, profile-dir bound, constant-time verify, transient I/O error overwrite guard, atomic temp+flush+replace) recording actual paid prices; defaults to `sell_refund_percent = 80.0` (clamped `0..95`), tamper/legacy fallback `min(current_shop_price, unscaled_base_price)`, and co-op cap `min(paid_price, current_host_shop_price)`.
- **3-Minute Test Drive (`src/economy_features.{h,cpp}`):**
  - Added Test Drive button on `MACHINES` tab ONLY for unowned paid modded vehicles/trailers (never attachments, vanilla, owned, or free) at `test_drive_duration_sec = 180` (`30..600s`) and `test_drive_fee_percent = 5.0` (`0..50%`).
  - Spawns natively without touching `owned_classes`, charges fee only after confirmed spawn, displays top-center HUD countdown + `End Now` / `Завершить`, forces free despawn (`recovery_fee = 0.0`) on expiry/early-end while safely detaching coupled attachments via `remove_machine`, hides active Test Drive vehicles during autosaves (`Hook_save_core`) without hiding coupled tools, force-despawns before manual/exit saves (`Hook_save_sync`), suppresses `Hook_record_found` unlocks scoped by `playerId`, and promotes in-place on purchase in SP/Host (or cleanly returns rental in Co-op).
- **Co-op Sync v2 (`0x7E`) & Authoritative Host Enforcement (`0x7F`):**
  - Upgraded `sync_codec.{h,cpp}` to wire v2 (backward-compatible v1 decode defaulting `allow_test_drive = false` for `v1.0.3` hosts) syncing all 5 new settings; added `0x7F` Test Drive notice codec + `Hook_host_bring` denial enforcement + zero-trust `CANCEL` handling (active spawned rentals schedule immediate host force-despawn instead of disarming) + `duration + 5s` timeout & `net_peer_drop` cleanup.
- **Verification (`v1.1.0`):**
  - Independent audit (`critic-5`, Neon XHigh): caught 1 CRITICAL + 2 HIGH + 3 MEDIUM + 2 LOW defects in round 1 and 1 HIGH (`0x7F CANCEL` active-entry handling) + 1 LOW in round 2; all fixed cleanly and re-verified -> **`Verdict: PASS`**.
  - MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), **`13/13` tests PASS** (`69/69` live AOB targets, strictly `KERNEL32.dll`-only + 17/17 forwarders), `--skip-game-exe` PASS, `verify_prices.py --ci` **100% PASS** (`38` mods / `126` items, byte-synced TOML).

---

## v1.0.3 (2026-12-24)

### Price Rebalance (-25% Attachments / -30% Vehicles), Category `%` Settings, Host->Client Sync & `Staging 4` Requirement
- **Category Audit & Rebalance (`38` mods / `126` items):**
  - Verified exact engine `StationItem::cat` (`0x140591cf0`) for all 125 items (`67` vehicles `cat=0`, `49` listed + `9` sub-object = `58` attachments `cat=1`, `0` trailers `cat=2`).
  - Applied **-25%** to all 58 attachments (`550 – 36,000 cr`, with `step-100` tie-break on S70 tools preserving strict monotonicity) and **-30%** to all 67 vehicles (`6,000 – 1,295,000 cr`), plus updated fallback defaults (`125k` / `24.5k` / `9k`) and `EstimatePriceFromItemToml` constants.
  - Added 38th Workshop mod (`3862313240` — `G 350 d Station Wagon 4.5`, `dq_station_wagon45`, `52,000 cr`) and enforced S70 monotonicity in `tools/verify_prices.py`.
- **Category Percentage Settings (`src/config.{h,cpp}`):**
  - Added `vehicle_price_percent`, `trailer_price_percent`, `attachment_price_percent` (`100.0` default, `[0.0, 10000.0]`, `0.0` = free category) composing cleanly with `price_multiplier`.
- **Host-Authoritative Co-op Economy Sync (`src/sync_codec.{h,cpp}`, `src/aob.{h,cpp}`, `src/hooks.cpp`):**
  - Reversed `SteamLink` (`vtable[+0x10]` `send` / `[+0x30]` `is_open`), `HandleNetMessage` (`RVA 0x0bca8f0`), `serialize_welcome` (`RVA 0x08bf170`), `~NetSession` (`RVA 0x0baad50`), `NetSession::leave` (`RVA 0x0b96140`), and `peer_drop` (`RVA 0x0bc3de0`) — **22/22** total live AOB targets (`11` hooks: 3 core + 3 handshake + 5 sync).
  - Implemented pure C++17 binary codec (`opcode 0x7E`, magic `"DTME"`, version `1`, IEEE CRC32, `256 KiB` / `4096` items cap, zero extra DLL imports beyond `KERNEL32.dll`) transmitting host `[settings]` + all per-item price/`free` rules right after `Welcome` exclusively to modded joiners (`0xA400`), preserving 100% compatibility with vanilla clients (`require_mod_in_coop = false`), vanilla hosts, and v1.0.2 clients.
  - Client accepts `0x7E` strictly when `!isHost && peer->is_host_peer != 0` (anti-spoof), merges host pricing authoritatively while keeping local `language` + EN/RU taglines, bumps atomic `g_syncConfigGen` for live `Hook_load_shop` rebuilds, and clears host sync cleanly across every disconnect/session path (`peer_drop`, `0x0F Bye` from host, `isHost` defense-in-depth, `NetSession::leave`, `~NetSession`, and `serialize_hello`).
- **Documentation:** Added mandatory **`Staging 4` (`staging4`)** requirement + step-by-step EN/RU Steam switching instructions across `README.md`, `INSTALL.txt`, `workshop/content/README.txt`, `workshop/workshop_{en,ru}.txt`, `docs/BOOSTY_1.0.0.md`, and `docs/RELEASE_v1.0.3.md`.

---

## v1.0.2 (2026-12-24)

### Host Co-op Enforcement (`require_mod_in_coop`)
- **Protocol Reverse Engineering (`dirttown.exe` build `20263572033`):**
  - Identified 3 single-caller, 100%-unique handshake functions: `serialize_hello` (`RVA 0x08c3c80`), `deserialize_hello` (`RVA 0x08b2930`), `check_data_stamp` (`RVA 0x08b48b0`), plus `game_operator_new` (`RVA 0x1c974d0`, decoded directly from `check_data_stamp + 0x3A`).
  - Verified `Hello.tickrate_hz` (`+0x40`, `uint16_t`, normally `60`) is never rejected or stored by vanilla hosts (only logs a benign message if `!= host_hz`), enabling a 100% vanilla-host-compatible 6-bit presence tag (`0xA400` / mask `0xFC00`, low 10 bits preserving real tickrate `0..1023`).
  - Verified `turn_away` (`0x1408c4660`) transmits UTF-8 rejection strings up to `256` bytes directly to the joiner's UI before map download.
- **Implementation:**
  - Added `require_mod_in_coop = true` (default `true`, toggleable in `mod_shop_prices.toml` / `.local.toml`) in `src/config.{h,cpp}`, `config/mod_shop_prices.toml`, `workshop/content/mod_shop_prices.toml`, and `tools/verify_prices.py`.
  - Extended `src/aob.{h,cpp}` to resolve all 17/17 targets (`13` core shop + `4` co-op handshake) with graceful degradation if a future patch changes networking signatures only.
  - Added `Hook_serialize_hello` (RAII-restores stack `Hello+0x40`, tags only when `enabled = true`), `Hook_deserialize_hello` (strips tag back to clean tickrate on modded hosts, sets TLS flag), and `Hook_check_data_stamp` (preserves vanilla data-stamp mismatches, rejects unmodded joiners with a 129-byte bilingual `EN / RU` notice allocated on the game's MinGW heap with safe 15-byte SSO fallback).
- **Verification:**
  - Independent audit (`critic-3`, Neon XHigh): **VERDICT: PASS** (0 defects).
  - Offline unit tests (`test_mod_economy.exe`): **9/9 PASS** (including `17/17` live AOB targets, co-op fallback test, `KERNEL32.dll`-only + 17/17 forwarders, and `Test 9` config/tag roundtrip); `verify_prices.py` (normal + `--ci`) **100% PASS**.

---

## v1.0.1 (2026-12-24)

### Comprehensive Audit (Code/CI, Economy/Taglines, Multiplayer/Shop UI)
- **Code & CI audit:** Identified and fixed 1 critical late-attach startup race, 9 high-priority concurrency/memory/UTF-8/clamping/multi-account/CI bugs, and 13 medium/low edge cases.
- **Economy & 17-map income audit:** Verified total map quest+sold income (`12.90M cr` across 2 vanilla + 15 Workshop maps), rebalanced 6 pricing outliers, and corrected 31 factual/semantic tagline inaccuracies across both EN and RU (`21` total `[[body]]` operating weights + `10` technical descriptions).
- **Multiplayer & Shop UI reverse-engineering (`dirttown.exe` build `20263572033`):**
  - Verified `OwnedState` (`*(Game + 0xe058)`): `use_alt_state (+0x70)` / `alt_classes (+0x78)` / `alt_credits (+0xa8)` are unused reserved fields; test-drive and Workshop map starting credits work cleanly with our hooks.
  - Verified data-stamp handshake (`0x1408dbca0`): hashes disk `data.pack` tree only -> zero co-op join incompatibility between modded and unmodded clients.
  - Verified all 4 co-op scenarios (`buy_exec` `0x140d646d0`, packet `0x19` host handler `0x140bca8f0`, Forward Station check `0x140cd1920`, `record_found` `0x140d61b00`): ownership is client-authoritative (`player/owned.toml`); driving another player's mod vehicle never grants a free unlock; a guest without `VERSION.dll` can spawn mods freely on a modded host (documented).
  - Verified Shop UI (`0x14130f6a0`) and Dispatch UI (`0x141317cf0`) use dynamic `std::vector` containers (zero fixed-array limits on 129+ items) and confirmed the `ud2` (`0x1413177c4`) invariant requiring every Shop entry to exist in `station_items()`.

### Fixes Implemented
- **`src/hooks.cpp` / `src/dllmain.cpp` / `src/aob.cpp`:**
  - Added late-attach self-healing (`RecoverVanillaShopFromSingletonLocked`) reading exact `0x48`-byte `ShopEntry` records without resetting `shop_once_guard` (no double `atexit`).
  - Non-destructive `RebuildShopLocked` parsing into local `Shop tempShop{}` with automatic clean-vanilla fallback in both `RebuildShopLocked` and `Hook_parse_shop` before destroying the old singleton.
  - Recursive `CRITICAL_SECTION` (`INIT_ONCE`) + `t_inRebuildShop` guard; stack-allocated thread suspension + `RIP` window check (`WriteCode4BytesSafe`) for 4-byte `ApplyTailPatch`/`RevertTailPatch`; `ApplyTailPatch` applied before `MH_EnableHook(MH_ALL_HOOKS)`.
  - `GET_MODULE_HANDLE_EX_FLAG_PIN` + `g_stopping` guard in `dllmain.cpp`; overflow-safe PE header/section/`shop_singleton`/`shop_once_guard` image-bounds validation in `aob.cpp`; multiline TOML tracking in `ExtractRootTomlSections`; `Hook_is_owned` keeps `id->len > 256` mod items free.
- **`src/config.h` / `src/config.cpp` / `src/logger.cpp`:**
  - Added `ItemPriceRule::has_price`, transactional `ParseConfigToml`, float32/UI-safe clamping (`price_multiplier` `[0.01, 1000.0]`, `kMaxShopPrice = 100M`), strict UTF-8 validation (`U+FFFD` replacement) in `EscapeTomlString`, low manual price `< 250` preservation with `mult < 1.0`, `default_*_price = 0.0` free support, and tagline-only `.local.toml` fallthrough to auto-pricing.
  - Multi-account `ShouldUseRussian` and `ScanUnlistedModItemTomls` sorted by `settings.machine.toml` `ftLastWriteTime` desc (`mods` > `workshop-mods` > newest `version`), plus multiline `[...]` / `"""` / inline `engine = { power = ... }` TOML scanner.
  - `logger.cpp`: one-time `INIT_ONCE` `CRITICAL_SECTION` (never deleted), `g_acceptingLogs` shutdown gate, `FlushFileBuffers` on `INFO`/`WARN`/`ERROR`, and `...[truncated]` marker.
- **`config/mod_shop_prices.toml`, `tools/verify_prices.py`, `.github/workflows/release.yml`, `workshop/dt_wsupload.py`:**
  - Rebalanced `fo_volvo_r100` (`430k`), `iron_ridge_flowmaster` (`95k`), `stackerhdf` (`115k`), `hauler_l30d..l60d` (`145k/195k/245k/305k`), `basalto_tr300` (`375k`), `spreader_kit` (`26k`) and corrected all 31 EN/RU taglines (byte-synced to `workshop/content/mod_shop_prices.toml`).
  - Added `$ErrorActionPreference = 'Stop'; $PSNativeCommandUseErrorActionPreference = $true`, safe `gh release view` check, stdin Python packaging, and `utf8NoBOM` in CI workflow + reusable template; checked all Steamworks return values and expanded `FORBIDDEN_EXTS` in `dt_wsupload.py`.

### Verification Evidence (`v1.0.1`)
- **Independent Audit (`critic-2`, Neon XHigh):** **VERDICT: PASS** (0 real defects across all 12 modified files).
- **Offline Unit Tests (`test_mod_economy.exe`):** **8/8 PASS** (normal against real `dirttown.exe` + `--skip-game-exe`; strictly `KERNEL32.dll`-only + 17/17 forwarders).
- **Price & Combined Shop Validation:** `verify_prices.py` (normal + `--ci`) **100% PASS** (`37` mods, `125` items, `min=750.0`, `max=1850000.0`, `sum=34450050.0`); simulated combined EN+RU `shop.toml` strict parse **PASS** (`126` sections each).
- **Live Verification (`Dirt Town 0.2.0`, build `20263572033`, Save-Guard 249 files):**
  - Steam-guarded silent launches (`PID 44260`, `PID 40956`): 13/13 AOB resolved with ASLR, `WriteCode4BytesSafe` + 3 hooks installed in ~100 ms with 0 suspended-thread deadlocks, 116 Workshop mod items loaded into `station_items`, 0 warnings/errors.
  - Post-test Save-Guard SHA-256 verification: **249/249 files 100% match (`ALL_MATCH=True`)**.

---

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

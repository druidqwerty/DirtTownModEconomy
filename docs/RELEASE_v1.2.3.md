# Dirt Town: Mod Economy `v1.2.3`

> **Required Game Build:** Dirt Town **`staging4`** (`0.2.0`, build `20263572033`+).
> **Install (Recommended 1-Click Installer):** [`DirtTownModInstaller.bat`](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest)
> **Steam Workshop (Guide-Only Page, Zero DLLs):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
> **Optional Vehicle Packs Collection (62 Mods / 276 Items):** https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859

---

## What's Changed in `v1.2.3` (EN)

### New Workshop Pack Pricing (`62` Packs / `276` Items)
- Added hand-balanced shop prices and factual EN/RU taglines for **TA 230 XL Articulated Dump Truck** (`Workshop 3861039981` by POLIC3, +2 items):
  - **`ta230` (`TA 230 XL Articulated Dump Truck`):** **`185,000 cr`** (`27.5 t`, `340 kW`, `290 kN` rimpull, `56.9 km/h`, enlarged `26.5 / 33.4 m³` XL bed, rear pin hitch).
  - **`ta230_camo` (`TA 230 XL POLIC3 Camo`):** **`185,000 cr`** (identical specs in POLIC3 Camo livery).
- Retained all existing hand-balanced prices for public pack `3858942398` (`Liebherr TA 210–290`) so players using either pack stay 100% covered.
- Updated `tools/verify_prices.py` (`62` mods / `276` items, `ta230 == ta230_camo` parity, and articulated hauler monotonicity `hauler_l50d_boards < ta230 < hauler_l50p < fo_volvo_a60`), `workshop/dependencies.txt`, and public Steam Workshop Collection `3863798859`.
- Bumped in-game Economy Panel version label to `v1.2.3`.

### Verification
- MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), strictly `KERNEL32.dll`-only + 17/17 forwarders.
- **`19/19` automated unit/PE/codec/HMAC/UI tests PASS** (`76/76` live `dirttown.exe` AOBs + `--skip-game-exe`).
- `verify_prices.py` & `--ci` **100% PASS** (`62` supported packs / `276` items).

---

## Что изменилось в `v1.2.3` (RU)

### Новые цены из Steam Workshop (`62` мода / `276` позиций)
- Добавлены вручную сбалансированные цены и точные RU/EN описания для **TA 230 XL Articulated Dump Truck** (`Workshop 3861039981` от POLIC3, +2 позиции):
  - **`ta230` (`TA 230 XL Articulated Dump Truck`):** **`185 000 кр`** (`27.5 т`, `340 кВт`, тяга `290 кН`, `56.9 км/ч`, увеличенный кузов `26.5 / 33.4 м³`, задняя сцепка).
  - **`ta230_camo` (`TA 230 XL POLIC3 Camo`):** **`185 000 кр`** (аналогичные характеристики в камуфляже POLIC3).
- Сохранены все цены пака `3858942398` (`Liebherr TA 210–290`), чтобы игроки с любым из двух паков сохраняли полный ручной баланс.
- Обновлены `tools/verify_prices.py` (`62` мода / `276` позиций), `workshop/dependencies.txt`, публичная коллекция Steam Workshop `3863798859` и метка версии `v1.2.3` в панели «Экономика».

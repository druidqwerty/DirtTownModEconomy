# Dirt Town: Mod Economy `v1.2.2`

> **Required Game Build:** Dirt Town **`staging4`** (`0.2.0`, build `20263572033`+).
> **Install (Recommended 1-Click Installer):** [`DirtTownModInstaller.bat`](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest)
> **Steam Workshop (Guide-Only Page, Zero DLLs):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
> **Optional Vehicle Packs Collection (61 Mods / 274 Items):** https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859

---

## What's Changed in `v1.2.2` (EN)

### 1. CAT Heavy Machinery Rebalance (Anti-OP Pricing)
Re-audited real in-game physics parameters (`power`, `rimpull`, `longitudinal_friction`, blade width, cutting `sharpness`, and `push = false` low-drag blades) across all Caterpillar / CAT equipment mods:
- **`Cat D11 - Mining Dozer` (`cat_d11_mining`):** Newly added explicit rule at **`585,000 cr`** (was auto-priced at `305,000 cr` after the mod author split D11 into two dozers — `900 kW`, `1450 kN`, `2.7` track friction, `6.34 m` 11U blade, `12.2 km/h`, ripper, and auto-leveling; now sits properly above Liebherr PR 776 at `515,000 cr`).
- **`Cat D11 - Extra Power` (`cat_d11_dozer`):** Raised from **`365,000 cr` → `790,000 cr`** (reflecting its ultra-low-drag `sharpness = 0.006` + `push = false` blade that cuts through bulk hills with near-zero loose-dirt resistance; now strictly above KAT 1120 Rampart at `625,000 cr`).
- **`Cat 6090 FS Mining Shovel` (`cat6090_tripower`):** Raised from **`960,000 cr` → `1,190,000 cr`** (`251.4 t`, `2400 kW` hydraulic pump, `52 m³` bottom-dump TriPower bucket with `push = false`; now properly above Liebherr R 9800 HD at `1,015,000 cr`).
- **`CAT 8200 Walking Dragline` (`cat8200`):** Raised from **`875,000 cr` → `960,000 cr`**.
- **`Cat 299D3 XE` (`cat299d3_jaune` / `noir` / `noir_pg`):** Raised from **`88,000 cr` → `118,000 cr`** (`160 kW` / `135 kN` / `2.25` crawler friction — 3× the power of Bobcat T770), plus rebalanced its `2.73 m` 6-way dozer blade (`7,500 → 11,500 cr`), `HM418` mulcher (`15,000 → 21,000 cr`), grapple (`6,500 → 7,500 cr`), and toothed bucket (`3,800 → 4,200 cr`).
- **`CAT 160M Road & Snow` (`road160m` / `snow160m`):** Raised from **`170,000 / 185,000 cr` → `195,000 / 215,000 cr`** (`4.27 m` moldboard, 15 / 19 hydraulic rams).

### 2. Default 1-Minute Test Drive Across All Machinery (`60 s`)
- Changed the default Test Drive rental duration from `180 s` (3 min) to **`60 s` (1 minute)** everywhere: `config/mod_shop_prices.toml`, C++ defaults (`config`, `sync_codec`, `economy_features`), and `Standard` / `Free Attachments` presets (`Easy Start`: `120 s`, `Hardcore`: `45 s`).
- Updated Economy Panel quick-duration buttons to **`1m / 2m / 3m / 5m`** (`60 / 120 / 180 / 300 s`).
- Guarded the 30-second warning toast (`durationSec > 35`) so 1-minute rentals trigger a clean halfway warning at 30 s while custom 30 s rentals do not fire prematurely on frame 1.

### 3. +8 Newly Added Steam Workshop Variants (`61` Packs / `274` Items)
Added hand-balanced prices and factual EN/RU descriptions for every new item added in recent Workshop pack updates (`266 → 274` items, 100% parity):
- **Cat D11 Mining Dozer:** `cat_d11_mining` (`585,000 cr`)
- **Liebherr Pack:** `liebherr_r914` (`165,000 cr`, `20.8 t`, `165 kW`, `2.75 m` backfill blade, S70)
- **Volvo L350H:** `l350h_pallet_forks` (`8,500 cr`) & `volvo_l350h_high_tip_bucket` (`17,500 cr`)
- **G 350 d Pack:** `dq_g350d_trailer` (`24,000 cr`), `dq_g350d_plow` (`72,000 cr`), `dq_g350d_tipper` (`86,000 cr`), `dq_g350d_crane` (`98,000 cr`)

### Verification
- MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), strictly `KERNEL32.dll`-only + 17/17 forwarders.
- **`19/19` automated unit/PE/codec/HMAC/UI tests PASS** (`76/76` live `dirttown.exe` AOBs + `--skip-game-exe`).
- `verify_prices.py` & `--ci` **100% PASS** (`61` mods / `274` items, all monotonicity & spec invariants).
- Built publicly on GitHub Actions CI with SLSA Build Provenance (`SHA256SUMS.txt` attached).

---

## Что изменилось в `v1.2.2` (RU)

### 1. Перебалансировка техники CAT (анти-имба цены)
Проведён полный пересмотр реальных физических параметров (`мощность`, `тяга`, `сцепление гусениц`, ширина отвала, `sharpness` и флаги `push = false`) по всей технике CAT:
- **`Cat D11 - Mining Dozer` (`cat_d11_mining`):** добавлена явная цена **`585 000 кр`** (ранее автооценивался в `305 000 кр` после разделения мода D11 на два бульдозера — `900 кВт`, тяга `1450 кН`, сцепление `2.7`, отвал `6.34 м`, `12.2 км/ч`, рыхлитель и автовыравнивание; теперь стоит выше Liebherr PR 776 за `515 000 кр`).
- **`Cat D11 - Extra Power` (`cat_d11_dozer`):** цена повышена с **`365 000` → `790 000 кр`** (учитывает экстремальную режущую кромку `sharpness = 0.006` + `push = false` без торможения от отсыпанного грунта; теперь стоит строго выше KAT 1120 Rampart за `625 000 кр`).
- **`Cat 6090 FS` (`cat6090_tripower`):** цена повышена с **`960 000` → `1 190 000 кр`** (`251.4 т`, гидронасос `2400 кВт`, `52 м³` челюстной ковш TriPower с `push = false`; теперь выше Liebherr R 9800 HD за `1 015 000 кр`).
- **`CAT 8200 Walking Dragline` (`cat8200`):** **`875 000` → `960 000 кр`**.
- **`Cat 299D3 XE` (все 3 окраски):** **`88 000` → `118 000 кр`** (`160 кВт` / `135 кН` / сцепление `2.25`), плюс перебалансировка 6-ходового отвала `2.73 м` (`7 500 → 11 500 кр`), мульчера `HM418` (`15 000 → 21 000 кр`), грейфера (`6 500 → 7 500 кр`) и зубчатого ковша (`3 800 → 4 200 кр`).
- **`CAT 160M Road & Snow`:** **`170 000 / 185 000` → `195 000 / 215 000 кр`** (отвал `4.27 м`, 15 / 19 гидроцилиндров).

### 2. Стандартная аренда (тест-драйв) — 1 минута (`60` с) для всей техники
- Стандартная длительность тест-драйва изменена с `180` с (3 мин) на **`60` с (1 минута)** по всему моду: `mod_shop_prices.toml`, дефолты C++/кооп-синхронизации и пресеты *Стандарт* / *Беспл. обвесы* (*Лёгкий старт*: `120` с, *Хардкор*: `45` с).
- Кнопки быстрого выбора времени в панели «Экономика» обновлены на **`1м / 2м / 3м / 5м`**.
- Уточнено условие предупреждения за 30 с (`durationSec > 35`): при аренде на 1 минуту срабатывает ровно на середине (на 30 с), а при ручной настройке 30 с не дублируется на старте.

### 3. +8 новых позиций из обновлений Мастерской (`61` мод / `274` позиции)
Добавлены сбалансированные цены и точные RU/EN описания: `cat_d11_mining` (`585k`), `liebherr_r914` (`165k`), `l350h_pallet_forks` (`8.5k`), `volvo_l350h_high_tip_bucket` (`17.5k`), `dq_g350d_trailer` (`24k`), `dq_g350d_plow` (`72k`), `dq_g350d_tipper` (`86k`), `dq_g350d_crane` (`98k`).

Title / Заголовок: Dirt Town: Mod Economy — Paid Mod Shop (270+ Vehicles & Tools) / Экономика для модовой техники Dirt Town (270+ машин и обвесов)

---

## English

Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

**Dirt Town: Mod Economy (`v1.2.5`)** fixes one of the biggest progression issues in modded **Dirt Town**: in the base game, every vehicle and attachment from Steam Workshop spawns completely **free**.

This addon moves all modded machinery into the in-game **Forward Station Shop** (`MACHINES` and `ATTACHMENTS` tabs) with native mod thumbnails, persistent purchases saved in `player/owned.toml`, and balanced prices calibrated against vanilla Dirt Town!

> **Optional Vehicle Packs Collection (62 Mods):** All 62 vehicle packs with hand-balanced prices & EN/RU descriptions are gathered in a single optional Steam Workshop collection: https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859 . Subscribing is **100% optional** — Mod Economy works with any subset of mods and automatically estimates prices for any other Workshop vehicle mods!
>
> **Required Game Build (`Staging 5`):** Requires the **`staging5`** test branch in Steam (`0.2.0 d92831bb5c11`, build `20263610013`, Steam buildid `27700264`): right-click **Dirt Town** → **Properties...** → **Game Versions & Betas** → select **`staging5`** (no access code needed).

### Key Features
- **276 hand-balanced items across 62 popular Workshop packs:** excavators (incl. Cat 6090 FS, Liebherr R 914–R 9800), walking dragline, bucket-wheel excavator, dozers (Cat D11 Mining & Extra Power, Liebherr PR 736–776, KAT/GH), graders, wheel & crawler loaders (LYNX 966/992, LR 626/636, Chargeuses XP, Volvo L350H, MASSFORGE), haulers (incl. TA 230 XL, Maz L50+/L60+ Sideboards), MAZ-537, JCB tractors, Bobcat & Cat 299D3 compact packs, SUVs (incl. full 8-item G 350 d Pack), jaw crushers (RockMaw RM490, Vertex), chip spreaders, conveyors, heavy cranes (LTM 11200 / 1650), trailers/lowloaders, modular bridges, rigging kits, and 120+ attachments (`550 cr` → `1,295,000 cr`). *(Gathered in an optional [Steam Workshop Collection](https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859) — the mod works with any subset and auto-prices any other Workshop mods!)*
- **In-Game 4-Tab Economy Panel inside Forward Station (HiDPI / 4K Adaptive & Resizable):**
  - **Settings:** live editor for global multiplier, per-category `%` (`vehicle` / `trailer` / `attachment`), Sell, Test Drive, deposit credit, Co-op mod guard, and EN/RU language; 1-click **Difficulty Presets** (`Easy Start`, `Standard`, `Hardcore`, `Free Attachments`); **Live Price Impact Preview** (`Base x Mult x Cat% -> Final` + TD/Sell); **Quick Per-Item Price Override** (`-25%`..`+25%`, `Make Free`, `Reset Price`) saved to `mod_shop_prices.local.toml` with live co-op broadcast; and **Auto-Backup `.bak` + In-Game Parse-Error Recovery Banner**.
  - **Catalog, Bundles & Side-by-Side Compare (`A vs B`):** filter/sort all installed modded equipment by mod pack, status, category, price tier, `A–Z`, and **Favorites**; jump to any item in Forward Station in 1 click; inspect full **Mod-Pack Bundle** costs; pin a **Savings Goal** (with optional compact HUD badge); and compare any 2 machines side by side (`price`, `B-A diff`, TD fee, sell refund, mass `t`, power `kW`, `cr/t`, site container slot flag, hydraulic rams).
  - **History & Portfolio:** 200-entry local transaction log (`Buy`, `Buy(-TD)`, `Sell`, `TestDrive`), modded fleet valuation, **live site voxel container slot counter (`active / max`, base 16 + extra)** + spawn check, health diagnostics, and **Auto-Priced Unlisted Mods Inspector** with 1-click TOML draft export.
- **In-Game Sell (`80%` of purchase price, modded only):** sell owned modded vehicles & attachments right from the shop (2-step confirmation) with a tamper-evident HMAC-SHA256 purchase ledger (`mod_economy_ledger.toml`), deployed-unit check, and co-op anti-arbitrage protection. Vanilla items can never be sold.
- **1-Minute Test Drive (`5%` fee, Deposit Credit & Buy-from-HUD, vehicles only):** test any unowned modded vehicle/trailer for 1 minute (`60 s` default, configurable `30..600 s`) at `5%` of its shop price (attachments excluded) with live HUD countdown, 30s warning toast, **Buy-from-HUD** with honest **Test Drive deposit credit** (`test_drive_credit_on_buy = true`, 0% arbitrage), zero `.save`/`owned.toml` leaks, safe attachment detachment on return, and authoritative host enforcement in co-op.
- **Host-authoritative Co-op Sync v2 & Guard:** Modded hosts automatically push their active economy, Sell, and Test Drive settings (`0x7E` v2 + `0x7F`) on join and live when edited in-game to all connected modded friends, and `require_mod_in_coop = true` (default, toggleable) rejects unmodded joiners so nobody spawns modded vehicles for free. Disconnecting restores local settings automatically.
- **Calibrated Auto-Pricer v4 for future mods:** newly subscribed Workshop mods are automatically estimated from their real `.toml` specs (`94.2%` within `0.5x–2.0x` of hand-balanced prices) — no manual update required.
- **Minimal & Open Source:** `VERSION.dll` proxy importing strictly `KERNEL32.dll` only — no DirectX hooks, no external sockets.

### Quick Install
- **Step 0 (Required):** Switch **Dirt Town** to **`staging5`** in Steam (`Properties...` → `Game Versions & Betas` → `staging5`).
- **Option 1 (Recommended — 1-Click Unified `.bat` Installer):** Download **`DirtTownModInstaller.bat`** from [GitHub Releases](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest) and run it (verifies `staging5`, SHA-256, backs up saves, supports rollback & launch repair).
- **Option 2 (Manual — GitHub Releases):** Download **`DirtTownModEconomy-v1.2.5-win64.zip`** from [GitHub Releases](https://github.com/druidqwerty/DirtTownModEconomy/releases/latest) and extract `VERSION.dll` + `mod_shop_prices.toml` next to `dirttown.exe`.

- **Steam Workshop (guide-only page, zero DLLs per Dirt Town rules):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
- **GitHub (source, verified CI builds & SLSA Build Provenance):** https://github.com/druidqwerty/DirtTownModEconomy
- **VirusTotal (`v1.0.0` ZIP, 1/65 — 64/65 clean):** https://www.virustotal.com/gui/file/8d9162c2b1a37113e06b10c01da865d2702b66e3bd124b0e46196c4dd1baef5e *(the single `Tamiza: Heur.Win32.DllSideload.ProxyHijack` flag is a generic false positive on unsigned `VERSION.dll` proxies; full 17-line source is in `src/version_proxy.cpp`)*.

Copyright (c) 2026 druidqwerty. MIT License.

---

## Русский

Бесплатно, исходники открыты. Код пишет нейросеть, а с меня — постановка задач, тесты и время. Если мод сделал игру лучше: [поддержать на Boosty](https://boosty.to/lrgpp).

**Dirt Town: Mod Economy (`v1.2.5`)** решает главную проблему модов в **Dirt Town**: в базовой игре вся техника и навесное оборудование из Steam Workshop выдаются **бесплатно**, ломая карьерную прогрессию.

Аддон переносит всю модовую технику в **магазин передовой станции** (вкладки «Машины» и «Навесное») с родными превью, постоянным сохранением покупок в `player/owned.toml` и сбалансированными ценами под экономику игры!

> **Опциональная коллекция техники (62 мода):** все 62 мода техники с ручным балансом цен и RU/EN описаниями собраны в единую опциональную коллекцию Steam Workshop: https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859 . Подписываться на неё **не нужно** — аддон работает с любым набором модов и автоматически рассчитывает цены для любых других модов!
>
> **Обязательный билд игры («Staging 5»):** требуется тестовая ветка **`staging5`** в Steam (`0.2.0 d92831bb5c11`, билд `20263610013`, Steam buildid `27700264`): ПКМ по **Dirt Town** → **Свойства...** → **Версии и бета-версии** → выбрать **`staging5`** (код доступа не нужен).

### Основные возможности
- **276 вручную сбалансированных позиций из 62 популярных модов Workshop:** экскаваторы (Cat 6090 FS, Liebherr R 914–R 9800 и др.), драглайн, роторный экскаватор, бульдозеры (Cat D11 Mining и Extra Power, Liebherr PR 736–776, KAT/GH), грейдеры, колёсные и гусеничные погрузчики (LYNX 966/992, LR 626/636, Chargeuses XP, Volvo L350H, MASSFORGE), самосвалы (вкл. TA 230 XL, Maz L50+/L60+ с наращёнными бортами), МАЗ-537, тракторы JCB Fastrac, компактная техника (Bobcat, Cat 299D3), внедорожники (полный пак G 350 d из 8 машин), дробилки (RockMaw RM490, Vertex), щебнераспределители, конвейеры, тяжёлые автокраны (LTM 11200 / 1650), прицепы и тралы, мосты, стропы и более 120 обвесов (`550 кр` → `1 295 000 кр`). *(Все 62 мода собраны в опциональную [коллекцию Steam Workshop](https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859) — мод работает с любым набором и автоматически ставит цены для любых других модов!)*
- **Внутриигровая 4-вкладочная панель «Экономика» в передовой станции (адаптивная под HiDPI / 4K и с ресайзом):**
  - **Настройки:** живой редактор общего множителя, % по категориям (техника / прицепы / обвесы), продажи, тест-драйва, зачёта залога, кооп-проверки и языка EN/RU; **пресеты сложности в 1 клик** (*Лёгкий старт*, *Стандарт*, *Хардкор*, *Беспл. обвесы*); **предпросмотр влияния на цены** (`База x Множитель x %Кат -> Итог` + ТД/продажа); **быстрая правка цены выбранной машины** (`-25%`..`+25%`, *Сделать бесплатной*, *Сброс цены*) в `mod_shop_prices.local.toml` с живой рассылкой в коопе; и **авто-бэкап `.bak` + баннер восстановления при ошибке синтаксиса**.
  - **Каталог, комплекты и сравнение машин (`A vs B`):** фильтры и сортировка всей модовой техники (по мод-паку, статусу, категории, цене, A–Z и **Избранному**), переход к карточке в магазине в 1 клик, просмотр **комплекта мод-пака** (полная и оставшаяся стоимость), закрепление **Цели накопления** (с мини-виджетом в HUD) и **сравнение любых двух машин рядом** (цена, разница `B-A`, тест-драйв, возврат, масса `т`, мощность `кВт`, `кр/т`, флаг слота контейнера, гидравлика).
  - **История и Портфель:** журнал 200 последних операций (`Покупка`, `Выкуп(-ТД)`, `Продажа`, `Тест-драйв`), оценка автопарка, **живой счётчик слотов воксельных контейнеров на карте (`занято / макс`, база 16 + доп.)** + проверка спавна, диагностика состояния мода и инспектор автооценённых новинок с экспортом черновика в TOML.
- **Продажа модовой техники и обвесов из магазина (`80%` от цены покупки):** кнопка продажи с двойным подтверждением, запись реальной цены покупки в защищённый HMAC-SHA256 реестр (`mod_economy_ledger.toml`), запрет продажи выведенной на карту техники и защита от ценового арбитража в коопе (ванильную технику продать нельзя).
- **Тест-драйв модовой техники (`1 мин` по умолчанию за `5%` цены, выкуп с HUD и зачёт залога, без обвесов):** пробуйте любую некупленную модовую технику с таймером на экране (настраивается `30..600` с), предупреждением за 30с, кнопкой **«Купить» прямо на HUD** и честным **зачётом залога 5%** при покупке (`test_drive_credit_on_buy = true`, 0% арбитража) — арендованная техника не попадает в `owned.toml` и сейвы, безопасно отцепляет обвесы при возврате и контролируется хостом в коопе.
- **Живая синхронизация с хостом v2 и защита коопа:** хост с модом автоматически передаёт настройки экономики, продажи и тест-драйва при входе и на лету при правках в панели всем подключившимся друзьям (язык остаётся локальным, при выходе возвращается свой конфиг), а `require_mod_in_coop = true` (по умолчанию вкл., переключается) отклоняет гостей без мода.
- **Калиброванный авто-прайсер v4 для будущих модов:** новые моды из Workshop вне списка автоматически получают точную расчётную цену по своим `.toml`-характеристикам (`94.2%` попадают в `0.5x–2.0x` от ручной цены).
- **Минимализм и открытый код:** прокси `VERSION.dll`, импортирующий строго только `KERNEL32.dll` — без перехвата DirectX и сторонней сети.

### Быстрая установка
- **Шаг 0 (обязательно):** переключите **Dirt Town** на ветку **`staging5`** в Steam (`Свойства...` → `Версии и бета-версии` → `staging5`).
- **Способ 1 (рекомендуемый — единый `.bat`-установщик в 1 клик):** скачайте **`DirtTownModInstaller.bat`** с [GitHub Releases](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest) и запустите (проверяет `staging5`, SHA-256, делает бэкап сейвов, умеет откатывать и чинить запуск).
- **Способ 2 (вручную — GitHub Releases):** скачайте **`DirtTownModEconomy-v1.2.5-win64.zip`** с [GitHub Releases](https://github.com/druidqwerty/DirtTownModEconomy/releases/latest) и распакуйте `VERSION.dll` + `mod_shop_prices.toml` рядом с `dirttown.exe`.

- **Steam Workshop (страница-гайд без DLL по правилам Dirt Town):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
- **GitHub (исходный код, проверенные CI-сборки и SLSA Build Provenance):** https://github.com/druidqwerty/DirtTownModEconomy
- **VirusTotal (архив `v1.0.0`, 1/65 — 64/65 чисто):** https://www.virustotal.com/gui/file/8d9162c2b1a37113e06b10c01da865d2702b66e3bd124b0e46196c4dd1baef5e *(единственная эвристика `Tamiza: Heur.Win32.DllSideload.ProxyHijack` — ложное срабатывание на неподписанную прокси-`VERSION.dll`; весь 17-строчный исходник открыт в `src/version_proxy.cpp`)*.

Copyright (c) 2026 druidqwerty. Лицензия MIT.

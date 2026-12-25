Title / Заголовок: Dirt Town: Mod Economy — Paid Mod Shop (250+ Vehicles & Tools) / Экономика для модовой техники Dirt Town (250+ машин и обвесов)

---

## English

Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

**Dirt Town: Mod Economy (`v1.1.1`)** fixes one of the biggest progression issues in modded **Dirt Town**: in the base game, every vehicle and attachment from Steam Workshop spawns completely **free**.

This addon moves all modded machinery into the in-game **Forward Station Shop** (`MACHINES` and `ATTACHMENTS` tabs) with native mod thumbnails, persistent purchases saved in `player/owned.toml`, and balanced prices calibrated against vanilla Dirt Town!

> **Note — Steam Workshop Dependencies are OPTIONAL:** All 61 vehicle packs listed under Steam's *"Required Items"* sidebar are **100% optional** — they only list packs with hand-balanced prices & EN/RU descriptions. You do **NOT** need to subscribe to them: Mod Economy works with any subset of mods and automatically estimates prices for any other Workshop vehicle mods!
>
> **Required Game Build (`Staging 4`):** Requires the latest **`staging4`** test branch in Steam: right-click **Dirt Town** → **Properties...** → **Game Versions & Betas** → select **`staging4`** (*"The next build, before everyone gets it"*, no access code needed).

### Key Features
- **257 hand-balanced items across 61 popular Workshop packs:** excavators (incl. Cat 6090 FS, Liebherr R 936–R 9800), walking dragline, bucket-wheel excavator, dozers (Cat D11, Liebherr PR 736–776, KAT/GH), graders, wheel & crawler loaders (LYNX 966/992, LR 626/636, Chargeuses XP, Volvo, MASSFORGE), haulers, MAZ-537, JCB tractors, Bobcat & Cat 299D3 compact packs, SUVs, jaw crushers (RockMaw RM490, Vertex), chip spreaders, conveyors, heavy cranes (LTM 11200 / 1650), trailers/lowloaders, modular bridges, rigging kits, and 120+ attachments. *(All 61 packs listed under Steam's Required Items are **100% optional** — the mod works with any subset and auto-prices any other Workshop mods!)*
- **Rebalanced economy pricing (`550 cr` → `1,295,000 cr`, `-30%` vehicles / `-25%` attachments in `v1.0.3`):** weighted by operating mass, engine kW/torque, hopper volume (m³), crusher yield & throughput, hydraulic complexity, and operator electronics.
- **Category percentage settings & full customization (`EN` / `RU`):** edit `mod_shop_prices.toml` (or `mod_shop_prices.local.toml`) to scale categories in plain `%` (`vehicle_price_percent`, `trailer_price_percent`, `attachment_price_percent` — `100` = default, `0` = free category), adjust global `price_multiplier`, switch taglines (`auto`/`en`/`ru`), or mark any item `free = true` / `price = 0`.
- **In-Game Sell (`80%` of purchase price, modded only):** sell owned modded vehicles & attachments right from the shop (2-step confirmation) with a tamper-evident HMAC-SHA256 purchase ledger (`mod_economy_ledger.toml`), deployed-unit check, and co-op anti-arbitrage protection. Vanilla items can never be sold.
- **3-Minute Test Drive (`5%` fee, modded vehicles only):** test any unowned modded vehicle/trailer for 3 minutes (`180 s`) at `5%` of its shop price (attachments excluded) with a live HUD countdown + **End Now**, zero `.save`/`owned.toml` leaks, safe attachment detachment on return, and authoritative host enforcement in co-op (`v1.1.0+` host).
- **Host-authoritative Co-op Sync v2 & Guard:** Modded hosts automatically push their active economy, Sell, and Test Drive settings (`0x7E` v2 + `0x7F`) to all connected modded friends, and `require_mod_in_coop = true` (default, toggleable) rejects unmodded joiners so nobody spawns modded vehicles for free. Disconnecting restores local settings automatically.
- **Automatic pricing for future mods:** newly subscribed Workshop mods are automatically priced from their real `.toml` specs — no manual update required.
- **Minimal & Open Source:** `VERSION.dll` proxy importing strictly `KERNEL32.dll` only — no overlays, no DirectX hooks, no external sockets.

### Quick Install
- **Step 0 (Required):** Switch **Dirt Town** to **`staging4`** in Steam (`Properties...` → `Game Versions & Betas` → `staging4`).
- **Option 1 (Recommended — Steam Workshop):** Subscribe on [Steam Workshop (`3862247526`)](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) and copy `VERSION.dll` + `mod_shop_prices.toml` from `...\Steam\steamapps\workshop\content\5275590\3862247526\` into your Dirt Town root folder next to `dirttown.exe`.
- **Option 2 (Alternative — GitHub Releases):** Download **`DirtTownModEconomy-v1.1.1-win64.zip`** from [GitHub Releases](https://github.com/druidqwerty/DirtTownModEconomy/releases/latest) and extract `VERSION.dll` + `mod_shop_prices.toml` next to `dirttown.exe`.

- **Steam Workshop (primary install):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
- **GitHub (source, alternative install & SLSA Build Provenance):** https://github.com/druidqwerty/DirtTownModEconomy
- **VirusTotal (`v1.0.0` ZIP, 1/65 — 64/65 clean):** https://www.virustotal.com/gui/file/8d9162c2b1a37113e06b10c01da865d2702b66e3bd124b0e46196c4dd1baef5e *(the single `Tamiza: Heur.Win32.DllSideload.ProxyHijack` flag is a generic false positive on unsigned `VERSION.dll` proxies; full 17-line source is in `src/version_proxy.cpp`)*.

Copyright (c) 2026 druidqwerty. MIT License.

---

## Русский

Бесплатно, исходники открыты. Код пишет нейросеть, а с меня — постановка задач, тесты и время. Если мод сделал игру лучше: [поддержать на Boosty](https://boosty.to/lrgpp).

**Dirt Town: Mod Economy (`v1.1.1`)** решает главную проблему модов в **Dirt Town**: в базовой игре вся техника и навесное оборудование из Steam Workshop выдаются **бесплатно**, ломая карьерную прогрессию.

Аддон переносит всю модовую технику в **магазин передовой станции** (вкладки «Машины» и «Навесное») с родными превью, постоянным сохранением покупок в `player/owned.toml` и сбалансированными ценами под экономику игры!

> **Важно — зависимости в Steam Workshop опциональны:** все 61 мод техники в блоке «Необходимые предметы» — **строго необязательны** (это лишь список паков с ручным балансом цен и RU/EN описаниями). Подписываться на них **не нужно** — аддон работает с любым набором модов и автоматически рассчитывает цены для любых других модов!
>
> **Обязательный билд игры («Staging 4»):** требуется последняя тестовая ветка **`staging4`** в Steam: ПКМ по **Dirt Town** → **Свойства...** → **Версии и бета-версии** → выбрать **`staging4`** (*«The next build, before everyone gets it»*, код доступа не нужен).

### Основные возможности
- **257 вручную сбалансированных позиций из 61 популярного мода Workshop:** экскаваторы (Cat 6090 FS, Liebherr R 936–R 9800 и др.), драглайн, роторный экскаватор, бульдозеры (Cat D11, Liebherr PR 736–776, KAT/GH), грейдеры, колёсные и гусеничные погрузчики (LYNX 966/992, LR 626/636, Chargeuses XP, Volvo, MASSFORGE), самосвалы, МАЗ-537, тракторы JCB Fastrac, компактная техника (Bobcat, Cat 299D3), внедорожники, дробилки (RockMaw RM490, Vertex), щебнераспределители, конвейеры, тяжёлые автокраны (LTM 11200 / 1650), прицепы и тралы, мосты, стропы и более 120 обвесов. *(Все 61 мод в списке зависимостей Steam Workshop **строго опциональны** — мод работает с любым набором и автоматически ставит цены для любых других модов!)*
- **Обновлённые цены (`550 кр` → `1 295 000 кр`, в `v1.0.3` снижены на `-30%` для техники и `-25%` для обвесов):** учтены масса, мощность/момент, объём кузова (м³), выход дробилок, конвейеры, гидравлика и оснащение кабины.
- **Процентная настройка цен по категориям и RU/EN описания:** в `mod_shop_prices.toml` (или `mod_shop_prices.local.toml`) настраиваются `vehicle_price_percent`, `trailer_price_percent`, `attachment_price_percent` (`100` = стандарт, `75` = -25%, `150` = +50%, `0` = бесплатно), глобальный `price_multiplier`, язык (`auto`/`en`/`ru`) и бесплатность отдельных позиций (`free = true` / `price = 0`).
- **Продажа модовой техники и обвесов из магазина (`80%` от цены покупки):** кнопка продажи с двойным подтверждением, запись реальной цены покупки в защищённый HMAC-SHA256 реестр (`mod_economy_ledger.toml`), запрет продажи выведенной на карту техники и защита от ценового арбитража в коопе (ванильную технику продать нельзя).
- **Тест-драйв модовой техники (`3 мин` за `5%` цены, без обвесов):** пробуйте любую некупленную модовую технику прямо из магазина (вкладка «Машины») с таймером на экране и кнопкой «Завершить» — арендованная техника не попадает в `owned.toml` и сейвы, безопасно отцепляет ваши обвесы при возврате и контролируется хостом в коопе (`v1.1.0+`).
- **Синхронизация с хостом v2 и защита коопа:** хост с модом автоматически передаёт настройки экономики, продажи и тест-драйва всем подключившимся друзьям (язык сохраняется локальным, при выходе возвращается свой конфиг), а `require_mod_in_coop = true` (по умолчанию вкл., переключается) отклоняет гостей без мода.
- **Автоцены для будущих модов:** новые моды из Workshop вне списка автоматически получают расчётную цену по своим `.toml`-характеристикам.
- **Минимализм и открытый код:** прокси `VERSION.dll`, импортирующий строго только `KERNEL32.dll` — без оверлеев, перехвата DirectX и сторонней сети.

### Быстрая установка
- **Шаг 0 (обязательно):** переключите **Dirt Town** на ветку **`staging4`** в Steam (`Свойства...` → `Версии и бета-версии` → `staging4`).
- **Способ 1 (основной — Steam Workshop):** подпишитесь на [странице Steam Workshop (`3862247526`)](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) и скопируйте `VERSION.dll` + `mod_shop_prices.toml` из `...\Steam\steamapps\workshop\content\5275590\3862247526\` в корневую папку Dirt Town рядом с `dirttown.exe`.
- **Способ 2 (альтернативный — GitHub Releases):** скачайте **`DirtTownModEconomy-v1.1.1-win64.zip`** с [GitHub Releases](https://github.com/druidqwerty/DirtTownModEconomy/releases/latest) и распакуйте `VERSION.dll` + `mod_shop_prices.toml` рядом с `dirttown.exe`.

- **Steam Workshop (основная установка):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
- **GitHub (исходный код, альтернативная установка и SLSA Build Provenance):** https://github.com/druidqwerty/DirtTownModEconomy
- **VirusTotal (архив `v1.0.0`, 1/65 — 64/65 чисто):** https://www.virustotal.com/gui/file/8d9162c2b1a37113e06b10c01da865d2702b66e3bd124b0e46196c4dd1baef5e *(единственная эвристика `Tamiza: Heur.Win32.DllSideload.ProxyHijack` — ложное срабатывание на неподписанную прокси-`VERSION.dll`; весь 17-строчный исходник открыт в `src/version_proxy.cpp`)*.

Copyright (c) 2026 druidqwerty. Лицензия MIT.

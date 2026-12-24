Title / Заголовок: Dirt Town: Mod Economy — Paid Mod Shop (125+ Vehicles) / Экономика для модовой техники Dirt Town (125+ машин)

---

## English

Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

**Dirt Town: Mod Economy (`v1.0.2`)** fixes one of the biggest progression issues in modded **Dirt Town**: in the base game, every vehicle and attachment from Steam Workshop spawns completely **free**.

This addon moves all modded machinery into the in-game **Forward Station Shop** (`MACHINES` and `ATTACHMENTS` tabs) with native mod thumbnails, persistent purchases saved in `player/owned.toml`, and balanced prices calibrated against vanilla Dirt Town!

### Key Features
- **125 hand-balanced items across 37 popular Workshop packs:** excavators, walking dragline, bucket-wheel excavator, dozers, road/snow graders, wheel loaders, articulated & rigid haulers, jaw crushers, stackers/conveyors, heavy cranes, lowloaders, modular bridges, rigging kits, and S70 / loader tools.
- **Economy-balanced pricing (`750 cr` → `1,850,000 cr`):** weighted by operating mass, engine kW/torque, hopper volume (m³), crusher yield & throughput, hydraulic complexity, and operator electronics.
- **Automatic pricing for future mods:** newly subscribed Workshop mods are automatically priced from their real `.toml` specs — no manual update required.
- **Customizable & Bilingual (`EN` / `RU`):** edit `mod_shop_prices.toml` (or `mod_shop_prices.local.toml`) to adjust `price_multiplier`, switch taglines (`auto`/`en`/`ru`), or mark any item `free = true` / `price = 0`.
- **Minimal & Open Source:** `VERSION.dll` proxy importing strictly `KERNEL32.dll` only — no overlays, no DirectX hooks, no network code.

### Save-Guard & Co-op Compatibility
- **Safe to add** to existing saves and **safe to remove** at any time (just delete `VERSION.dll` and `mod_shop_prices.toml`; vanilla Dirt Town cleanly ignores mod IDs in `player/owned.toml`).
- **Co-op / Multiplayer & Host Guard:** Works in memory without modifying `data.pack` (modded clients can still join vanilla hosts). On modded hosts, `require_mod_in_coop = true` (default `true`, toggleable in config) automatically requires all joining friends to have the mod active so nobody can spawn modded vehicles for free.

### Quick Install
- **Option 1 (Recommended — Steam Workshop):** Subscribe on [Steam Workshop (`3862247526`)](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) and copy `VERSION.dll` + `mod_shop_prices.toml` from `...\Steam\steamapps\workshop\content\5275590\3862247526\` into your Dirt Town root folder next to `dirttown.exe`.
- **Option 2 (Alternative — GitHub Releases):** Download **`DirtTownModEconomy-v1.0.2-win64.zip`** from [GitHub Releases](https://github.com/druidqwerty/DirtTownModEconomy/releases/latest) and extract `VERSION.dll` + `mod_shop_prices.toml` next to `dirttown.exe`.

- **Steam Workshop (primary install):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
- **GitHub (source, alternative install & SLSA Build Provenance):** https://github.com/druidqwerty/DirtTownModEconomy
- **VirusTotal (`v1.0.0` ZIP, 1/65 — 64/65 clean):** https://www.virustotal.com/gui/file/8d9162c2b1a37113e06b10c01da865d2702b66e3bd124b0e46196c4dd1baef5e *(the single `Tamiza: Heur.Win32.DllSideload.ProxyHijack` flag is a generic false positive on unsigned `VERSION.dll` proxies; full 17-line source is in `src/version_proxy.cpp`)*.

Copyright (c) 2026 druidqwerty. MIT License.

---

## Русский

Бесплатно, исходники открыты. Код пишет нейросеть, а с меня — постановка задач, тесты и время. Если мод сделал игру лучше: [поддержать на Boosty](https://boosty.to/lrgpp).

**Dirt Town: Mod Economy (`v1.0.2`)** решает главную проблему модов в **Dirt Town**: в базовой игре вся техника и навесное оборудование из Steam Workshop выдаются **бесплатно**, ломая карьерную прогрессию.

Аддон переносит всю модовую технику в **магазин передовой станции** (вкладки «Машины» и «Навесное») с родными превью, постоянным сохранением покупок в `player/owned.toml` и сбалансированными ценами под экономику игры!

### Основные возможности
- **125 вручную сбалансированных позиций из 37 популярных модов Workshop:** экскаваторы, шагающий драглайн, роторный экскаватор, бульдозеры, грейдеры, фронтальные погрузчики, самосвалы, щековые дробилки, стакеры/конвейеры, тяжёлые автокраны, тралы, мостовые пролёты, стропы и наборы навесного (S70, RL586, L350H, KAT 895, HX-90).
- **Цены по реальным ТТХ (`750 кр` → `1 850 000 кр`):** учтены масса, мощность/момент, объём кузова (м³), выход и скорость дробилок, производительность конвейеров, гидравлика и оснащение кабины.
- **Автоцены для будущих модов:** новые моды из Workshop вне списка автоматически получают расчётную цену по своим `.toml`-характеристикам.
- **Гибкая настройка и RU/EN описания:** через `mod_shop_prices.toml` (или `mod_shop_prices.local.toml`) можно менять общий множитель цен `price_multiplier`, язык описаний (`auto`/`en`/`ru`) и возвращать бесплатность отдельным позициям (`price = 0` / `free = true`).
- **Минимализм и открытый код:** прокси `VERSION.dll`, импортирующий строго только `KERNEL32.dll` — без оверлеев, перехвата DirectX и сети.

### Save-Guard, кооп и совместимость
- **Безопасно добавлять** в существующее сохранение и **безопасно удалять** в любой момент (достаточно удалить `VERSION.dll` и `mod_shop_prices.toml`; ванильная игра без ошибок игнорирует сохранённые ID в `player/owned.toml`).
- **Кооп и защита хоста:** работает в памяти без правки `data.pack` (можно заходить к ванильному хосту). У хоста с модом по умолчанию включён `require_mod_in_coop = true` (переключается в конфиге): друзья без мода отклоняются с подсказкой, чтобы никто не читерил бесплатным спавном.

### Быстрая установка
- **Способ 1 (основной — Steam Workshop):** подпишитесь на [странице Steam Workshop (`3862247526`)](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) и скопируйте `VERSION.dll` + `mod_shop_prices.toml` из `...\Steam\steamapps\workshop\content\5275590\3862247526\` в корневую папку Dirt Town рядом с `dirttown.exe`.
- **Способ 2 (альтернативный — GitHub Releases):** скачайте **`DirtTownModEconomy-v1.0.2-win64.zip`** с [GitHub Releases](https://github.com/druidqwerty/DirtTownModEconomy/releases/latest) и распакуйте `VERSION.dll` + `mod_shop_prices.toml` рядом с `dirttown.exe`.

- **Steam Workshop (основная установка):** https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526
- **GitHub (исходный код, альтернативная установка и SLSA Build Provenance):** https://github.com/druidqwerty/DirtTownModEconomy
- **VirusTotal (архив `v1.0.0`, 1/65 — 64/65 чисто):** https://www.virustotal.com/gui/file/8d9162c2b1a37113e06b10c01da865d2702b66e3bd124b0e46196c4dd1baef5e *(единственная эвристика `Tamiza: Heur.Win32.DllSideload.ProxyHijack` — ложное срабатывание на неподписанную прокси-`VERSION.dll`; весь 17-строчный исходник открыт в `src/version_proxy.cpp`)*.

Copyright (c) 2026 druidqwerty. Лицензия MIT.

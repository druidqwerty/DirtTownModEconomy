# Dirt Town: Mod Economy v1.3.0 — Fleet planning / План закупок

**Windows x64 · Steam `staging5` · Dirt Town 0.2.0 d92831bb5c11 · build 27700264**

## English

**Will the excavator leave enough money for its tools?** Open **Forward Station → Mod Economy → Catalog** and click **+Plan**. Combine up to 64 items across packs, import favorites or add the missing paid items from a pack. Set a reserve, prioritize with `^` or try **Cheapest first**. The `[OK]` rows fit the same budget together. A click opens a shop card; nothing is purchased or reserved automatically.

[Preview the plan in English](https://github.com/druidqwerty/DirtTownModEconomy/blob/v1.3.0/docs/plan-en.png) (standalone ImGui example).

- **Replacement estimates.** Mark one owned and one unowned item with **+AB**. The comparison uses the estimated resale refund, not the original list price. It tells you when a machine is still deployed, selling is disabled or the reserve would be short. No automatic sale or bundled trade.
- **Filtered spending.** In **History**, combine transaction, model and solo/host/guest filters. Totals match the visible selection of the last 200 transactions. Credited test drives count only once.
- **279 price rules for 62 packs.** Added Liebherr R 920 (180,000 cr), R 924 (190,000 cr) and Volvo L350H Classic (270,000 cr). The actual list depends on which items the station exposes.
- **Panel fixes.** Reset catalog filters in one click. Clear a goal even after its pack is removed. Fixed shifted button colors and truncated control IDs; failed preference writes now show a warning and roll back.

**Install/update:** select `staging5`, close the game and back up your profile. Use [Dirt Town Mod Installer](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest) or put **both** `VERSION.dll` and `mod_shop_prices.toml` from `DirtTownModEconomy-v1.3.0-win64.zip` beside `dirttown.exe`. Keep `mod_shop_prices.local.toml`. Do not overwrite a different mod's DLL. The previous Workshop guide is unavailable; download this release from GitHub.

**Save-Guard:** safe to add and remove on existing saves. End test drives and close the game before uninstalling. Remove only the two installed files or use installer rollback. Plan, reserve and order live in `player/mod_economy_prefs.toml`. Back it up before downgrading. Missing packs stay on the list but do not affect totals. Quotes use current shop prices before any active test drive credit. No save schema, ownership, ledger or network protocol change.

**Verification:** MSVC x64, 24 native test groups, 76/76 targets on the real executable, 17 proxy exports, catalog sync (279 rules, 7,081 bytes). The panel was tested with simulated clicks in real Dear ImGui 1.92.9 at 720p, 1080p and 4K in both languages. Isolated game launches reached the menu and initialized the shop with 265 installed mod items plus 13 base entries, including a run with Character Skins, Fast Load and the Radio DLL. No changes to 43 protected files. In-world transactions and two-PC co-op were not played through.

Check `SHA256SUMS.txt` and GitHub build provenance. Unsigned proxy DLLs can trigger heuristic alerts: [source](https://github.com/druidqwerty/DirtTownModEconomy/blob/v1.3.0/src/version_proxy.cpp) · [VirusTotal hash search](https://www.virustotal.com/gui/home/search). AI-assisted code, human direction; includes MinHook under its own license.

© 2026 druidqwerty. MIT License.

---

## Русский

**Хватит ли после покупки экскаватора ещё и на навесное?** Откройте **«Передовая станция → Экономика → Каталог»** и нажмите **«+План»**. Соберите до 64 позиций из разных паков, добавьте избранное или недостающее из комплекта. Задайте резерв и расставьте приоритеты кнопкой `^` или выберите «Сначала дешёвые». На все строки с отметкой `[OK]` денег хватит одновременно. Нажатие открывает карточку без покупки. Деньги не блокируются.

[Пример плана на русском](https://github.com/druidqwerty/DirtTownModEconomy/blob/v1.3.0/docs/plan-ru.png) с отдельного стенда ImGui.

- **Оценка замены.** Отметьте кнопкой «+AB» купленную модель и новую. Сравнение покажет доплату с учётом возврата при продаже, а не просто разницу цен. Если продажа отключена, машина ещё на карте или не хватает денег с учётом резерва, появится предупреждение. Автоматической продажи нет.
- **Расходы по фильтрам.** В «Истории» совместите тип сделки, модель и режим: одиночная игра, хост или гость. Итоги считаются по выбранным записям из последних 200 операций. Залог тест-драйва не учитывается дважды.
- **279 цен для 62 паков.** Добавлены Liebherr R 920 (180 000 кр), R 924 (190 000 кр) и Volvo L350H Classic (270 000 кр). На станции видны позиции, которые доступны в вашей игре.
- **Исправления панели.** Фильтры каталога сбрасываются одной кнопкой. Цель накопления можно снять даже после удаления пака. Исправлены цвета кнопок и обрезка длинных идентификаторов. Если не удалось записать настройки, мод отменит изменение и предупредит об этом.

**Установка:** выберите ветку `staging5`, закройте игру и сделайте копию профиля. Используйте [установщик](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest) или положите рядом с `dirttown.exe` **оба** файла из `DirtTownModEconomy-v1.3.0-win64.zip`: `VERSION.dll` и `mod_shop_prices.toml`. Сохраните `mod_shop_prices.local.toml`. Не заменяйте DLL другого мода. Прежняя инструкция в Мастерской недоступна, сборку скачивайте с GitHub.

**Save-Guard:** мод можно добавить в текущее сохранение и удалить. Завершите тест-драйв, закройте игру и уберите только два файла мода или используйте откат установщика. Список, резерв и порядок хранятся в `player/mod_economy_prefs.toml`. Перед возвратом к старой версии сделайте копию этого файла. Недоступные позиции остаются в плане, но не входят в сумму. Расчёт идёт по текущему прайсу без вычета активного залога. Форматы сохранений и реестра покупок, правила владения и сетевой протокол не изменены.

**Проверки:** сборка MSVC x64, 24 группы тестов, 76/76 целей на реальном файле игры, 17 экспортов DLL и синхронизация 279 цен (7 081 байт). Панель проверена кликами на отдельном стенде с настоящим Dear ImGui 1.92.9, в обоих языках от 720p до 4K. Изолированные запуски дошли до меню и загрузили магазин: 265 модовых и 13 базовых позиций. Проверен также запуск с Character Skins, Fast Load и DLL радио. Все 43 защищённых файла остались без изменений. Сделки на игровой площадке и кооп на двух ПК не проходили.

Сверьте `SHA256SUMS.txt` и аттестацию сборки GitHub. Неподписанная прокси-DLL может вызвать эвристические предупреждения: [исходник](https://github.com/druidqwerty/DirtTownModEconomy/blob/v1.3.0/src/version_proxy.cpp) · [проверка хеша на VirusTotal](https://www.virustotal.com/gui/home/search). Код написан с помощью ИИ по заданию автора. У MinHook своя лицензия.

© 2026 druidqwerty. Лицензия MIT.

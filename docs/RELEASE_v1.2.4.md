# Dirt Town: Mod Economy `v1.2.4`

> **Required Game Build:** Dirt Town **`staging4`** (`0.2.0`, build `20263572033`).
> **Installer:** [DirtTownModInstaller.bat](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest)
> **Steam Workshop:** [Guide only](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) · [Optional vehicle packs](https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859)

## What's changed (EN)

- Test-drive credit now matches the fee actually collected at delivery. If the balance drops to 17 before a 50-credit rental arrives, the history and purchase credit both show 17.
- Sale previews and payouts use the same rounding. A 29% refund on 100 credits now pays 29, not 28. A sale stops before ownership is removed if the balance cannot increase.
- Failed profile writes no longer leave unsaved favorites, goals, HUD settings or history changes on screen. Oversized history writes preserve the previous file.
- No price list, save format or network protocol changes. Keep your local overrides.

**Update:** Back up your saves and close the game. From 1.2.3 replace only Mod Economy’s `VERSION.dll`. Keep your price files. Never overwrite a different loader.

**Verification:** 20 test groups, all 76 executable signature checks and 17 proxy exports passed. The catalog round-trip preserved 276 prices for 62 mod IDs. With all five mods installed, staging4 loaded 276 rules and activated 24 hooks. Purchases, sales and co-op were not exercised in a live world.

Unsigned proxy DLLs can trigger heuristic alerts. Compare the archive with `SHA256SUMS.txt` and verify the GitHub build attestation. [VirusTotal hash search](https://www.virustotal.com/gui/home/search).

© 2026 druidqwerty. MIT License.

---

## Что изменилось (RU)

- В зачёт покупки идёт только фактически списанный залог. Если к доставке машины на балансе осталось 17 кредитов вместо 50, в историю и в зачёт попадёт 17.
- Предпросмотр и продажа округляют возврат одинаково: 29% от 100 кредитов теперь дают 29, а не 28. Если деньги нельзя начислить, машина остаётся в собственности.
- При ошибке записи история, избранное, цель и её показ на экране сохраняют прежние значения. Слишком большой журнал не заменит читаемый файл.
- Прайс, форматы сохранения и сетевого обмена не менялись. Локальные настройки можно оставить.

**Обновление:** сделайте копию сохранений и закройте игру. При переходе с 1.2.3 замените только `VERSION.dll` от Mod Economy. Оставьте свои файлы цен. Не заменяйте чужой загрузчик.

**Проверка:** прошли 20 групп тестов, 76 проверок сигнатур игры и 17 экспортов DLL. После передачи каталога сохранились 276 цен для 62 модов. При запуске пяти модов вместе игра загрузила 276 правил и активировала 24 перехвата. Покупки, продажи и кооператив в живом мире не проверяли.

Неподписанная прокси-DLL может вызвать эвристические предупреждения. Сверьте архив с `SHA256SUMS.txt` и проверьте аттестацию сборки GitHub. [Поиск по хэшу на VirusTotal](https://www.virustotal.com/gui/home/search).

© 2026 druidqwerty. Лицензия MIT.

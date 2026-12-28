# Dirt Town: Mod Economy `v1.2.5`

> **Required Game Build:** Dirt Town **`staging5`** (`0.2.0 d92831bb5c11`, build `20263610013`, Steam buildid `27700264`).
> **Installer:** [DirtTownModInstaller.bat](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest)
> **Steam Workshop:** [Guide only](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) · [Optional vehicle packs](https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859)

## What's changed (EN)

- Updated all AOB signatures and cross-checks for Dirt Town **`staging5`** (`0.2.0 d92831bb5c11`, build `20263610013`, Steam buildid `27700264`, `dirttown.exe` 31,951,640 B): 76/76 unique targets resolved (13 core, 4 co-op handshake, 5 co-op sync, 47 feature targets including 19 ImGui 1.92.9 functions, 5 v1.2 UI targets, and 2 v1.2 container diagnostic targets).
- Fixed `load_shop` singleton/guard offsets (`+0x07`/`+0x0E`) and `parse_anchor` / `dtor_anchor` decoding, tightened `save_core` to eliminate a false match at `0x040e180`, and switched `get_mod_gen` and `get_player_dir` to call-target decoding with prologue checks (`get_mod_registry` cross-checked via `station_items`).
- Updated `Game` and `NetSession` struct offsets (`kNetSessionIsHostOff = 0x1BA4`, `kGameIsEditorOff = 0x0D8E8`, `kGameOwnedStateOff = 0x0E018`, `kGameMachines*`, `kGameBedPoolOff`, `kGameBringPendingOff`, `kGameIsHostOff`, `kGameSeatedIdxOff`, `kGameSeatStateOff`, `kGameLocalPlayerIdOff`, `kGameBrought*`, `kGameBringer*`, `kGameHostIsGoneOff`, `kGameIsMultiplayerOff`, `kGameIsPlayingTakeOff`, `kGameContainer*`).
- Corrected co-op teardown targets (`net_session_dtor = 0x0b620c0`, `net_session_leave = 0x0b3a4e0` called from `run_world`, `net_peer_drop = 0x0b60680`).
- Updated in-game Economy Panel version labels to `v1.2.5`. No price list, save format, or network protocol changes.

**Update:** Switch Dirt Town to **`staging5`** in Steam, back up your saves, and close the game. Replace `VERSION.dll` from `v1.2.4` (keep your local price files). Older game builds including `staging4` are no longer targeted by this release; the mod safely disables itself if signatures do not match.

**Verification:** MSVC x64 Release (`/MT /W4 /WX`, 0 warnings), `ctest` offline suite (`--skip-game-exe`) passed (`1/1`), `test_mod_economy.exe` passed **20/20** test groups + catalog sync (`276` items, `7,000` B) + **76/76** AOB checks on real `staging5` `dirttown.exe` + `KERNEL32.dll`-only & 17 forwarder exports, `tools/verify_prices.py --ci` passed (`62` mods, `276` items), and an isolated background `staging5` launch to the main menu alongside `dxgi.dll`, `WinPixEventRuntime.dll`, and `WINMM.dll` resolved 76/76 targets and installed all 24 hooks + 4-byte patch cleanly (Save-Guard 40/40 unchanged). Active-window purchases, sales, test-drive gameplay, and 2-PC co-op were not exercised during this update.

Unsigned proxy DLLs can trigger heuristic alerts. Compare the archive with `SHA256SUMS.txt` and verify the GitHub build attestation. [VirusTotal hash search](https://www.virustotal.com/gui/home/search).

© 2026 druidqwerty. MIT License.

---

## Что изменилось (RU)

- Обновлены все AOB-сигнатуры и перекрёстные проверки под Dirt Town **`staging5`** (`0.2.0 d92831bb5c11`, билд `20263610013`, Steam buildid `27700264`, `dirttown.exe` 31 951 640 Б): успешно разрешаются 76/76 целей (13 базовых, 4 рукопожатие коопа, 5 синхронизация коопа, 47 функций экономики включая 19 ImGui 1.92.9, 5 целей интерфейса v1.2 и 2 диагностики контейнеров v1.2).
- Обновлены смещения `shop_once_guard` / `shop_singleton` (`+0x07`/`+0x0E`) и якоря `parse_anchor` / `dtor_anchor` в `load_shop`, ужесточён шаблон `save_core` (исключено ложное срабатывание на `0x040e180`), `get_mod_gen` и `get_player_dir` декодируются из `call`-инструкций с проверкой пролога (`get_mod_registry` дополнительно сверяется по `station_items`).
- Обновлены смещения структур `Game` и `NetSession` (`kNetSessionIsHostOff = 0x1BA4`, `kGameIsEditorOff = 0x0D8E8`, `kGameOwnedStateOff = 0x0E018`, `kGameMachines*`, `kGameBedPoolOff`, `kGameBringPendingOff`, `kGameIsHostOff`, `kGameSeatedIdxOff`, `kGameSeatStateOff`, `kGameLocalPlayerIdOff`, `kGameBrought*`, `kGameBringer*`, `kGameHostIsGoneOff`, `kGameIsMultiplayerOff`, `kGameIsPlayingTakeOff`, `kGameContainer*`).
- Исправлены адреса завершения сетевой сессии (`net_session_dtor = 0x0b620c0`, `net_session_leave = 0x0b3a4e0` из `run_world`, `net_peer_drop = 0x0b60680`).
- Обновлены подписи версии во внутриигровой панели до `v1.2.5`. Прайс-лист, формат сохранений и сетевой протокол не менялись.

**Обновление:** переключите Dirt Town на ветку **`staging5`** в Steam, сделайте копию сохранений и закройте игру. Замените `VERSION.dll` поверх `v1.2.4` (локальные файлы цен можно оставить). Более старые билды, включая `staging4`, этим релизом не поддерживаются — при несовпадении сигнатур мод безопасно отключается.

**Проверка:** сборка MSVC x64 Release (`/MT /W4 /WX`, без предупреждений), `ctest` оффлайн (`--skip-game-exe`) прошёл (`1/1`), `test_mod_economy.exe` прошёл **20/20** групп тестов + синхронизацию каталога (`276` позиций, `7 000` Б) + **76/76** AOB-проверок на реальном `staging5` `dirttown.exe` + проверку строгого импорта `KERNEL32.dll` и 17 экспортов, `tools/verify_prices.py --ci` прошёл (`62` мода, `276` позиций), а изолированный фоновый запуск `staging5` до главного меню вместе с `dxgi.dll`, `WinPixEventRuntime.dll` и `WINMM.dll` разрешил 76/76 целей и установил 24 хука + 4-байтовый патч без ошибок (Save-Guard 40/40 без изменений). Покупки, продажи, тест-драйв в активном окне и кооператив на двух ПК не проверялись.

Неподписанная прокси-DLL может вызвать эвристические предупреждения. Сверьте архив с `SHA256SUMS.txt` и проверьте аттестацию сборки GitHub. [Поиск по хэшу на VirusTotal](https://www.virustotal.com/gui/home/search).

© 2026 druidqwerty. Лицензия MIT.

Dirt Town: Mod Economy v1.2.1 — Installation Guide / Инструкция по установке
============================================================================

[ENGLISH]
NOTE: Per Dirt Town Steam Workshop policy, native .dll binaries, executables,
scripts, and archives are NOT hosted in the Steam Workshop. This Workshop item
is a guide-only page pointing to the official open-source GitHub CI releases
(built with GitHub Actions & SLSA Build Provenance).

REQUIRED: Switch Dirt Town to the "staging4" test build in Steam first!
  Steam Library -> Right-click "Dirt Town" -> Properties... ->
  Game Versions & Betas -> select "staging4" (no access code needed).
  Required build: Dirt Town 0.2.0 staging4 (build 20263572033+).

Option 1 (Recommended — 1-click installer):
  Download the single plain-text installer DirtTownModInstaller.bat from:
    https://github.com/druidqwerty/DirtTownModInstaller/releases/latest
  What it does:
    - Verifies that Dirt Town is on the staging4 branch
    - Downloads official CI releases and verifies SHA-256 checksums
    - Backs up your saves before installing
    - Can repair launch issues and cleanly roll back/uninstall changes

Option 2 (Manual install from GitHub Releases):
  1. Download DirtTownModEconomy-v1.2.1-win64.zip from:
       https://github.com/druidqwerty/DirtTownModEconomy/releases/latest
  2. Open the Dirt Town root folder in Steam:
       Right-click "Dirt Town" -> Manage -> Browse local files
       (folder containing dirttown.exe).
  3. Extract BOTH files next to dirttown.exe:
       - VERSION.dll
       - mod_shop_prices.toml
  4. Verify SHA-256 checksums (see below) and launch Dirt Town normally.

Optional Vehicle Packs Collection (61 Mods / 266 Hand-Balanced Items):
  https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859
  (100% optional — Mod Economy works with any subset and auto-prices other mods.)

Official CI SHA-256 Checksums (v1.2.1, SLSA Build Provenance attested):
  VERSION.dll:
    1C721713FBCC04BB254554164B37CE7783B9A7939AA767D73F86381F71DBCE4B
  DirtTownModEconomy-v1.2.1-win64.zip:
    BD9017107AA077EF7F5A39262304F05C7E5D4F69E55AC6662873E1C9528C881B

Uninstall:
  Use DirtTownModInstaller.bat rollback, or delete VERSION.dll and
  mod_shop_prices.toml from the Dirt Town folder (vanilla ignores saved mod IDs
  in player/owned.toml with zero errors).

----------------------------------------------------------------------------

[РУССКИЙ]
Dirt Town: Mod Economy v1.2.1 — Экономика для модовой техники

ВАЖНО: По правилам Steam Workshop игры Dirt Town файлы .dll, исполняемые
файлы, скрипты и архивы НЕ размещаются в Мастерской. Эта страница служит
только гайдом со ссылками на официальные открытые CI-сборки на GitHub
(публичная сборка GitHub Actions с SLSA Build Provenance).

ОБЯЗАТЕЛЬНО: сначала переключите Dirt Town на тестовый билд «staging4»!
  Библиотека Steam -> ПКМ по «Dirt Town» -> Свойства... ->
  Версии и бета-версии -> выберите «staging4» (код доступа не нужен).
  Требуемый билд: Dirt Town 0.2.0 staging4 (билд 20263572033+).

Способ 1 (рекомендуемый — установщик в 1 клик):
  Скачайте единый текстовый установщик DirtTownModInstaller.bat с:
    https://github.com/druidqwerty/DirtTownModInstaller/releases/latest
  Что он делает:
    - Проверяет, что Dirt Town переключена на ветку staging4
    - Скачивает официальные CI-релизы и сверяет контрольные суммы SHA-256
    - Делает резервную копию сейвов перед установкой
    - Умеет чинить проблемы запуска и чисто откатывать/удалять изменения

Способ 2 (вручную с GitHub Releases):
  1. Скачайте DirtTownModEconomy-v1.2.1-win64.zip с:
       https://github.com/druidqwerty/DirtTownModEconomy/releases/latest
  2. Откройте корневую папку Dirt Town в Steam:
       ПКМ по «Dirt Town» -> Управление -> Просмотреть локальные файлы
       (папка с dirttown.exe).
  3. Распакуйте ОБА файла рядом с dirttown.exe:
       - VERSION.dll
       - mod_shop_prices.toml
  4. Сверьте SHA-256 (см. ниже) и запускайте Dirt Town как обычно.

Опциональная коллекция техники (61 мод / 266 позиций с ручным балансом):
  https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859
  (Необязательно — Mod Economy работает с любым набором и сам оценивает новые моды.)

Официальные контрольные суммы CI SHA-256 (v1.2.1, SLSA Build Provenance):
  VERSION.dll:
    1C721713FBCC04BB254554164B37CE7783B9A7939AA767D73F86381F71DBCE4B
  DirtTownModEconomy-v1.2.1-win64.zip:
    BD9017107AA077EF7F5A39262304F05C7E5D4F69E55AC6662873E1C9528C881B

Удаление:
  Используйте откат в DirtTownModInstaller.bat либо удалите VERSION.dll и
  mod_shop_prices.toml из папки Dirt Town (ванильная игра без ошибок
  игнорирует сохранённые ID модов в player/owned.toml).

Copyright (c) 2026 druidqwerty. MIT License.

# Dirt Town: Mod Economy `v1.2.1`

**UI Hotfix — Adaptive HiDPI / 4K Font-Scaled Economy Panel, User-Resizable Window & Scaled HUD Spacing · Dirt Town (`AppID 5275590`, `staging4`)**

> **Required Game Build:** Dirt Town `0.2.0` **`staging4`** test branch in Steam (build `20263572033`+).
> **Optional Vehicle Packs Collection (61 Mods / 266 Items):** https://steamcommunity.com/sharedfiles/filedetails/?id=3863798859

---

## What's Fixed in `v1.2.1` (EN)

- **Adaptive Font- & Resolution-Aware 4-Tab Economy Panel (`src/economy_ui.{h,cpp}`):**
  - Replaced hardcoded 1080p pixel sizes (`690×620`, `same_line(210)`, narrow `24–58 px` / `392 px` buttons, fixed child box heights, and hardcoded `54 px` top offset) with real Dear ImGui `1.92.9` font-metric layout computed dynamically via `CalcTextSize` and `DisplaySize`.
  - On 1440p, 4K, and high UI-scale displays, the Economy Panel now opens at a comfortable, unclipped size with zero overlapping multiplier labels, zero clipped `-0.05`/`+0.05`/`-10%`/`+10%`/`Goal`/`+AB`/`X` buttons, full price preview formulas, full tab & preset bars, and zero overlap with the top-right toggle button.
  - **User-Resizable Window:** Removed `ImGuiWindowFlags_NoResize` and switched steady frames to `ImGuiCond_FirstUseEver` (re-anchoring position & size automatically on resolution, UI scale, or EN↔RU language changes) with dynamic negative-Y scrollable panes and dynamic full-width Catalog item rows.
  - Added graceful wrapping & minimum list-height guards (`>= 3.5` rows) plus safety horizontal scrolling on cramped viewports or when `Pack Picker` / `ConfigHealth` banners are open.
- **Scaled Forward Station Shop Buttons & HUD Spacing (`src/economy_features.cpp`):**
  - Scaled Sell / Test Drive button horizontal padding and spacing from live font height, and scaled the vertical gap between the Test Drive HUD bar and the Savings Goal HUD badge so they never overlap at 1440p/4K.

### Install / Update
- **Recommended (1-click):** Run **[`DirtTownModInstaller.bat`](https://github.com/druidqwerty/DirtTownModInstaller/releases/latest)** — verifies `staging4`, checks SHA-256, backs up saves, and updates automatically.
- **Manual:** Switch Dirt Town to **`staging4`**, download `DirtTownModEconomy-v1.2.1-win64.zip`, and extract **`VERSION.dll`** + **`mod_shop_prices.toml`** next to `dirttown.exe` (your `mod_shop_prices.local.toml` overrides are preserved).

---

## Что исправлено в `v1.2.1` (RU)

- **Адаптивная HiDPI / 4K вёрстка 4-вкладочной панели «Экономика» (`src/economy_ui.{h,cpp}`):**
  - Заменены все жёстко заданные размеры (`690×620`, `same_line(210)`, узкие кнопки `24–58 px` / `392 px`, фиксированные высоты child-блоков и отступ сверху `54 px`) на динамический расчёт от реальных метрик шрифта (`CalcTextSize`) и разрешения экрана (`DisplaySize`).
  - На 1440p, 4K и крупном масштабе интерфейса панель сразу открывается в просторном размере без обрезки вкладок, пресетов, кнопок `-0.05`/`+0.05`/`-10%`/`+10%`/`Цель`/`+AB`/`X`, без наезда кнопок на текст «Множитель цен», с полными строками предпросмотра формул и без перекрытия с верхней кнопкой открытия панели.
  - **Ручной ресайз мышью:** снят флаг `NoResize`, позиция и размер пользователя сохраняются между кадрами (`FirstUseEver`) и автоматически пересчитываются при смене разрешения, UI-масштаба или языка `EN ↔ RU`; списки и строки каталога динамически растягиваются по размеру окна.
  - Добавлены перенос заголовка/пресетов и защита минимальной высоты списков (`>= 3.5` строки) на узких экранах и при открытом фильтре мод-паков / баннере ошибок конфига.
- **Масштабирование кнопок магазина и HUD (`src/economy_features.cpp`):**
  - Отступы кнопок «Продать» / «Тест-драйв» и вертикальный шаг между таймером тест-драйва и виджетом «Цель накопления» теперь масштабируются от высоты шрифта без перекрытий на 2K/4K.

### Техническая проверка
- **PE и безопасность:** строго **`KERNEL32.dll`-only** импорты + **17/17** форвардов `System32\version.dll`.
- **Автотесты:** **19/19 PASS** (включая `Test 19` по адаптивному масштабированию 720p–4K, отсутствию обрезки/наездов, смене языка и тесным viewport; **76/76** живых AOB) + `tools/verify_prices.py --ci` **PASS**.
- **Независимый аудит:** 2 раунда (`ui-critic`, верификация ImGui `1.92.9` по `dirttown.exe`) → **`VERDICT: PASS`**.

> Check `SHA256SUMS.txt` and GitHub's **SLSA Build Provenance** attestation attached to this release.

Copyright (c) 2026 druidqwerty. MIT License.

# Dirt Town: Mod Economy `v1.1.2`

> Free and open source. The code is written by an AI; the direction, the testing and the time are mine. If the mod made your game better: [support on Boosty](https://boosty.to/lrgpp).

## Required Game Build: `Staging 4` (`staging4`)
> **IMPORTANT:** This mod requires the latest **`staging4`** test branch of Dirt Town in Steam (build `20263572033`+).

## What's New in `v1.1.2`

### Clearer On-Screen Toasts & Localized Engine Spawn-Refusal Explanations (EN / RU)
- **Full on-screen toast details (`ShowGameToast`):** Fixed an engine UI quirk where Dirt Town's `show_toast(game, visibleMsg, logEcho)` only displays its first string on screen and writes the second string only to `run.*.log`. All Sell and Test Drive toasts now combine the headline and details (`+credits`, `-fee`, timer, vehicle name, and refusal reason) into the visible on-screen message.
- **Localized Dirt Town spawn-refusal hints (`FormatNativeBringError`):** When Dirt Town itself refuses to spawn a Test Drive vehicle (for example, when a map hits the engine's **16 active voxel container limit** for dump beds/buckets/hoppers on `this site has no room for another bed`), the on-screen toast now shows an immediate, clear EN/RU explanation telling the player what happened and how to fix it (e.g. send back an unused dump truck or bucket via Dispatch, or clear the Forward Station pad) instead of only saying *"Test Drive Unavailable"*.

## Installation
- **Step 0 (Required):** Switch Dirt Town to **`staging4`** in Steam.
- **Option 1 (Recommended — Steam Workshop):** Subscribe to [Steam Workshop `#3862247526`](https://steamcommunity.com/sharedfiles/filedetails/?id=3862247526) and copy `VERSION.dll` + `mod_shop_prices.toml` from `...\Steam\steamapps\workshop\content\5275590\3862247526\` next to `dirttown.exe`.
- **Option 2 (Alternative — GitHub Releases):** Download **`DirtTownModEconomy-v1.1.2-win64.zip`** below and extract `VERSION.dll` + `mod_shop_prices.toml` next to `dirttown.exe`. Verify checksums against **`SHA256SUMS.txt`** and the attached **SLSA Build Provenance** attestation.

Copyright (c) 2026 druidqwerty. MIT License.

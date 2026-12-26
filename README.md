# SkyForge v2.0.0 — The Skyrim Load-Order, BSA, Asset & Conflict Atlas

> **Boxing Day Challenge — Full Spec Edition**  
> **License:** `GPL-3.0-or-later` (see [`LICENSE`](LICENSE)) — 100% clean-room native C++23, **zero external runtime DLLs**.  
> **Safety Promise:** SkyForge is **100% read-only** against your modlist. It never edits, moves, or deletes a single file inside Mod Organizer 2 or your Skyrim folder.

---

## Quick Start for Any Skyrim Modder (No Command Line Needed!)
1. Unzip **`SkyForge-2.0.0.zip`** to any folder (e.g. `C:\Tools\SkyForge`).
2. Double-click **`SkyForge-GUI.bat`**.
3. Click **Browse...** beside *MO2 Folder* and pick your Mod Organizer 2 folder (the folder containing `ModOrganizer.ini`, for example `G:\modlists\JOJ`) — or pick a plain Skyrim `Data` folder.
4. Pick your **MO2 Profile** from the dropdown (auto-detected!).
5. Click **Run Scan**.
6. A few seconds later, your interactive **HTML5 Load-Order & Asset Atlas** opens in your web browser with tabs for:
   - **Conflict Matrix** — interactive heatmap of your top 20 most-conflicting plugins.
   - **Diagnostics** — missing/out-of-order/circular masters, slot limits, Form 43 Oldrim plugins, Oldrim v104 BSAs, and **NPC Dark-Face / Black-Face predictions**.
   - **Record Conflicts** — leveled lists, armor/weapon keywords, and container loot drops.
   - **Shadowed Mods** — enabled MO2 mods whose loose files are 100% (or heavily) overwritten by higher-priority mods.
   - **Assets & Missing** — forbidden `R5G6B5`/`X1R5G5B5` DDS textures, truncated mip chains, Oldrim `uv2=83` NIFs, legacy `NiTriShape` blocks, and dangling mesh/texture paths.
   - **BSA Archives** — every indexed archive with version & file counts.
   - **ESL Advisor** — exact list of full-slot plugins that are directly ESL-flaggable vs compactable!
   - **Auto-Patch** — optionally writes a minimal-master ESL `SkyForge_Patch.esp` strictly into your **Output Folder** (never into your modlist!) only if you tick the checkbox.

*(Want to try it without pointing at a real modlist? Click **Run Demo** in the GUI!)*

---

## Why SkyForge Exists (What Existing Tools Don't Do Together)
- **xEdit** inspects plugins deeply, **NifScan** checks loose assets, **BSA Browser** reads archives, **LOOT** checks master rules, and **MO2** shows loose-file overwrites — **none of them join all five layers simultaneously in one multi-threaded pass**.
- SkyForge indexes **Plugins + BSAs + MO2 USVFS Priority (`Stock Game\Data` + `mods\` + `overwrite\` + `Skyrim.ccc`) + DDS/NIF binaries** together in seconds, then hands you one searchable zero-CDN HTML5 Atlas + full JSON export.
- Tested live (read-only!) against the real ***Journals of Jyggalag*** mega-modlist (`G:\modlists\JOJ` — **3,535 enabled mods, 3,752 plugins**).

---

## Optional Command-Line Usage
```powershell
# Read-only audit of a real MO2 instance (writes ONLY to --out)
.\SkyForge.exe scan "G:\modlists\JOJ" --profile "Journals of Jyggalag" --out .\joj_audit

# Opt-in ESL conflict-resolution patch written ONLY to --out
.\SkyForge.exe scan "G:\modlists\JOJ" --out .\joj_audit --patch

# Fast scan skipping DDS/NIF binary checks
.\SkyForge.exe scan "G:\modlists\JOJ" --out .\joj_audit --no-assets

# Built-in stress demo (creates synthetic Data/, SkyForge_Patch.esp, and HTML5 Atlas)
.\SkyForge.exe demo --out .\demo_run

# Single-file inspectors
.\SkyForge.exe inspect-plugin MyMod.esp
.\SkyForge.exe inspect-bsa MyMod.bsa
.\SkyForge.exe inspect-asset bad_texture.dds
```

## Build & Test From Source
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\package-release.ps1
```

## License
Released under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)**. See [`LICENSE`](LICENSE).

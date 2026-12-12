# Grandleon 0.7.0 development preview

Grandleon lets you build and play tactical RPG campaigns once and run them on PC, Android, PlayStation 1, and Nintendo 64. Version 0.7.0 upgrades the visual presentation and combat feel across every platform, introduces the **Nintendo 64 8 MiB Expansion Pak Showcase**, expands the built-in multi-genre art library, and overhauls the bundled **Steel and Cedar** demo campaign.

## What’s new

- **Expanded multi-genre art & custom title screens**: 7 visual styles (Medieval, Sengoku, Mythical, Sci-Fi, Nature, Undead, Pirates), 112 animated character sheets and painted dialogue portraits, 8 heraldic role icons, seamless hand-painted 3D terrain materials, 31 placeable landmarks across 7 house families, 13 story backdrops, 16 biome combat arenas, and editor-customizable **Title Screen & Branding** carried automatically to PC, Android, PlayStation 1, and Nintendo 64.
- **Tactical clarity & combat VFX**: Threat range pinning (`T` / `R` / `R1` / tap), upcoming initiative turn previews, pre-battle deployment scouting, optional battle retries, escort exit tiles, and sequenced melee, arrow, and elemental spell VFX both in close-ups and directly on the tactical board.
- **Nintendo 64 8 MiB Expansion Pak Showcase**: Dual-mode `.z64` ROM automatically enabling painted hero portraits, 16-bit `RGBA16` story and combat backdrops, higher scenery budgets, pre-cached sprites, and sky-rim lighting on 8 MiB consoles while keeping full 4 MiB hardware compatibility. Adds jagged alpha-cutout tree boughs, soft feathered sky clouds/sun, all 7 themed house palettes, instanced settlement scenery, and 4-way 90° camera rotation.
- **PlayStation 1 presentation upgrade**: Replaces flat house cutouts with true 4-sided textured 3D cottages across 7 house families, adds dedicated `48×64` 4bpp painted hero portraits in the below-framebuffer VRAM strip, and adds full 4-way 90° camera rotation (`L2`/`R2`) with smooth eased pans and zoom-paired pitch angles.
- **Overhauled *Steel and Cedar* (0.7.0)**: Livelier, all-ages humorous dialogue with sly foreshadowing clues, Medieval 1P heroes paired with a **Nature** 2P woodland company (Lynx Archer Akari, River Otter Scout Ren, Red Fox Witness Hana), and a full **Undead climax** at Twin Gate Keep where Lord Masatora drops his disguise.

## Run a 0.7 build

Back up your editable projects before upgrading. The Creator opens earlier projects and keeps saves and packages compatible with the shared `.gpk` format.

| Build | How to start |
| --- | --- |
| Linux x86-64 | Extract and run `launch-pc.sh`. |
| Windows x64 | Extract and run `launch-pc.cmd`. |
| Android preview | Install the APK on a 64-bit Android 7 or newer device with OpenGL ES 3.0. |
| Console games | Open the N64 `.z64` (4 MiB standard or 8 MiB Expansion Pak) or keep the PlayStation `.bin` and `.cue` together and open the `.cue`. |
| Optional console builders | Install the target’s builder beside the desktop launcher. |

The PlayStation disc has no Sony licence sector and needs a compatible emulator or hardware setup. Both consoles target 30 FPS; the N64 preview targets NTSC timing. The Android APK is a development-signed preview.

[Downloads and checksums](https://github.com/lfelipe/grandleon/releases/tag/v0.7.0) · [Setup](../../CODING.md) · [Creating a game](../../docs/EDITOR.md) · [Steel and Cedar](../../games/steel_and_cedar/README.md)

# Capturing Grandleon for the guides

The public guides use the images and recordings in `showcase/`. The game and
editor supply the art, board state and UI. Keep filenames stable when replacing
a capture so links in the guides and release discussions keep working.

## Godot gameplay, terrain and editor

From the repository root on Linux, run:

```sh
platform/godot/scripts/capture-readme-media.sh build-godot docs/screenshots/showcase
```

The script builds the native player, imports the staged Godot project, compiles
the current Steel and Cedar source and records with isolated user data. It uses
Xvfb, jq and FFmpeg with H.264 and animated WebP support.

| Files | What was captured |
| --- | --- |
| `bell-orchard.webp` | Rowan crosses the bell court, hits the swordsman for six, takes one on the counter and returns to the tactical board. The normal player resolves the move, forecast and attack. The clip plays at 12 fps in the README. |
| `bell-coop.webp` | The same Bell Orchard in two-player mode. The player selects Rowan to show his reach and both companies’ starting positions. |
| `cedar-deepwood.webp` | The built-in Deepwood encounter rendered at the three river crossings. The capture centers the camera on the bridges. |
| `keep-exterior.webp`, `keep-interior.webp` | The Twin Gate reveal test loads the built-in encounter and positions Rowan on either side of the doorway. Both frames use the same camera and the game's roof visibility code. |
| `battle-guide.webp`, `workshop.webp` | A new campaign, Orchard Workshop, with trees, a bell and masonry placed through the map editor's stamp tools. |

The older six-part editor guide under `native-guide/` consists of UI stills
assembled into GIFs. Regenerate those with
`platform/godot/scripts/capture-creator-guide.sh`. The character previews are rebuilt from the Godot
sheets by `platform/godot/scripts/generate-art-roster.sh`. The historical Android screenshots and the newer phone battle capture have per-device metadata in [their capture record](android/captures.json).

## Gate Village on three players

The `gate-village-*.webp` looping animated WebP recordings show the one-player
opening sweep of the 18×12 Gate Village map and play inline on desktop and
mobile browsers without external `.mp4` links. For the Godot clip, the script
compiles a temporary copy of Steel and Cedar with Gate Village as its entry
stage. The production camera plays the complete opening, and the capture checks
the encounter state before and after the sweep. The console emulators ran
independently. The PlayStation footage samples the stage-overview probe; all
three presentation animations are silent. To record another pass, start a
one-player Gate Village stage build and allow the whole camera sweep to finish.

- **Nintendo 64.** The [ares runner](../../platform/nintendo64/ares/run-ares.sh) records emulator video using its checkpoint or controller film options. The capture log identifies Gate Village and the completed overview.
- **PlayStation.** On a Gate Village stage build, run `PSN00BSDK_ROOT=/path/to/sdk platform/playstation/mipsync/tests/run-stage-overview-probe.sh BUILD_DIR NEW_OUTPUT_DIR`. The `full` sequence contains the unskipped view. The log records the map dimensions, one player and matching encounter hashes before and after the sweep.

The 0.7 showcase animations regenerated on 11 December 2026 reflect the
Godot `4.8-stable` upgrade, Gate 0 visual/UX fixes, and Round 2 commercial
polish across Godot Desktop (`G5–G6`), Nintendo 64 (`ares` 4 MiB, `M9A`),
and PlayStation (`PCSX-Redux`, `M9B–M10B`).

| Output | SHA-256 |
| --- | --- |
| Godot Gate Village (`gate-village-godot.webp`) | `8100e4e946797ada2483dd6ef02dfe83180e99d494154840b21a6a5197d5012a` |
| Nintendo 64 Gate Village (`gate-village-n64.webp`) | `fee20dcaad7e101978f4d4db35db0c6a110addb36cc735c4cda2f0a9955900fd` |
| PlayStation Gate Village (`gate-village-ps1.webp`) | `5c737db3a302cd8464c3654daffab26bc444e014dd84a6128597cfe1a2739718` |

The older [Godot](godot/gameplay.gif), [Nintendo 64](nintendo64-console-renderer.gif)
and [PlayStation](playstation-console-renderer.gif) clips preserve a matched
solo Bell Orchard exchange from 10 November 2026. Its [scene record](../../tools/renderer_comparison/bell-orchard.json)
lists the five units, coordinates and combat outcome. It remains available for
historical comparisons. The isolated cinematic in `scene.json` uses a separate
fixture.

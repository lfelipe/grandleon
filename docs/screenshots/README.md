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
Xvfb, jq and FFmpeg with H.264, AAC and animated WebP support.

| Files | What was captured |
| --- | --- |
| `bell-orchard.mp4`, `bell-orchard.webp` | Rowan crosses the bell court, hits the swordsman for six, takes one on the counter and returns to the tactical board. The normal player resolves the move, forecast and attack. Godot's Movie Maker records at 30 frames per game second with game audio. The animated WebP is a silent 10 fps preview. |
| `bell-coop.webp` | The same Bell Orchard in two-player mode. The player selects Rowan to show his reach and both companies’ starting positions. |
| `cedar-deepwood.webp` | The built-in Deepwood encounter rendered at the three river crossings. The capture centers the camera on the bridges. |
| `keep-exterior.webp`, `keep-interior.webp` | The Twin Gate reveal test loads the built-in encounter and positions Rowan on either side of the doorway. Both frames use the same camera and the game's roof visibility code. |
| `battle-guide.webp`, `workshop.webp` | A new campaign, Orchard Workshop, with trees, a bell and masonry placed through the map editor's stamp tools. |

The older six-part editor guide under `native-guide/` consists of UI stills
assembled into GIFs. Regenerate those with
`platform/godot/scripts/capture-creator-guide.sh`. The character previews are rebuilt from the Godot
sheets by `platform/godot/scripts/generate-art-roster.sh`. The historical Android screenshots and the newer phone battle capture have per-device metadata in [their capture record](android/captures.json).

## Gate Village on three players

The `gate-village-*.mp4` recordings show the one-player opening sweep of the
18×12 Gate Village map. For the Godot clip, the script compiles a temporary
copy of Steel and Cedar with Gate Village as its entry stage. The production
camera plays the complete opening, and the capture checks the encounter state
before and after the sweep. The console emulators ran independently. The
PlayStation footage samples the stage-overview probe; all three presentation
clips are silent. To record another pass, start a one-player Gate Village
stage build and allow the whole camera sweep to finish.

- **Nintendo 64.** The [ares runner](../../platform/nintendo64/ares/run-ares.sh) records emulator video using its checkpoint or controller film options. The capture log identifies Gate Village and the completed overview.
- **PlayStation.** On a Gate Village stage build, run `PSN00BSDK_ROOT=/path/to/sdk platform/playstation/mipsync/tests/run-stage-overview-probe.sh BUILD_DIR NEW_OUTPUT_DIR`. The `full` sequence contains the unskipped view. The log records the map dimensions, one player and matching encounter hashes before and after the sweep.

The 0.6 preview footage selected on 21 November 2026 came from the following
camera-review recordings. These are the input movie SHA-256 digests, before
trimming the N64 menu lead-in and encoding for the guides.

| Input | SHA-256 |
| --- | --- |
| Nintendo 64 Gate Village | `9e779d3fb7b07c1c646e9b7952fcf0b92c2ac0b4ba1a8a0b5916c572fb0b6c7f` |
| PlayStation Gate Village | `e57707055eb5318da3b70f8bd6ba2948f4ebdca1593cb37eab28d608532d3405` |

The older [Godot](godot/gameplay.gif), [Nintendo 64](nintendo64-console-renderer.gif)
and [PlayStation](playstation-console-renderer.gif) clips preserve a matched
solo Bell Orchard exchange from 10 November 2026. Its [scene record](../../tools/renderer_comparison/bell-orchard.json)
lists the five units, coordinates and combat outcome. It remains available for
historical comparisons. The isolated cinematic in `scene.json` uses a separate
fixture.

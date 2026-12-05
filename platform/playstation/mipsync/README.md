# Mipsync PlayStation renderer

This directory contains Grandleon's sole PlayStation renderer, built on
Mipsync. It boots Steel and Cedar, including its five main battles and two
optional detours, saves and resumes on a PlayStation memory card, and supports both
one- and two-player campaigns. Battles use the shared simulation for movement,
Attack, equipped abilities, carried items, Talk, Wait, reinforcements,
objectives, and package-authored opposing turns. Stage-opening, Talk, and
character-fall conversations come from the game package and remain localized.
In two-player battles each physical controller
keeps its own visible cursor and can command only its authored units; choosing
two players is not merely a larger roster driven by controller one. A compact
forecast and the optional close-combat camera use the same disc and rules.
Music and weapon effects are supported. Real-hardware review and continued
graphics, frame-pacing and control polish remain. Mipsync is never
used as a fallback, and the removed renderer is not retained as one.

Solo and co-op are generated from their complete authored encounter variants,
not by removing Player 2 from the co-op battle. That preserves different
starts, opposition, reinforcement timing and tuning. The campaign probe drives
both player modes and verifies memory-card resumes.

Board movement follows the authoritative reachable route at ten presented
frames per tile. It uses both authored walk poses, left/right facing, full-size
north/south views, terrain height, a small footfall lift, and a dithered
contact cue baked into the existing character texture. The action menu
stays out of the way until the unit stops, and input waits for the presentation
to settle. Entering an authored hidden area reveals it only when the rendered
unit reaches the doorway rather than when the rules commit the destination.

Characters use an 8-bit indexed texture bank with a shared stage palette;
terrain materials use separate 16-colour palettes. All nine character poses
retain 64×64 detail. The six walking poses
share a VRAM slot and are uploaded on demand; idle, attack, and hurt images
stay resident independently. This allows identical character types to appear
on both sides of a fight. Native terrain forms use bark, foliage, and stone
materials, grouped within terrain pages to limit texture changes. Forest
canopies sway gently while their trunks stay planted. Water textures ripple
without moving the terrain or changing the palette.
Compatible close-combat scenes use the existing Godot panorama artwork,
split into four texture-page-safe strips with its own palette. The camera
places the actors on the panorama's foreground rather than its horizon.

When a game authors a deployment area, its tiles are marked on the live board.
Cross selects or places a character through the shared simulation and Start
begins battle. A fixed ready-to-play formation skips this step completely.

Help is available from the title and the in-battle Start menu. Settings include
close view, FPS display, music volume and sound-effects volume. A language
selector appears when the game includes translations. Settings are kept on the
memory card; play starts with FPS hidden.

Mipsync is pinned to upstream commit `58dfc4d`, including the merged renderer
optimizations and texture-bounds fixes from PR #2;
[`upstream.env`](../../../tools/upstream_patches/engines/mipsync/upstream.env)
records the full revision.
The upstream source is not vendored in the Grandleon repository. Release
packaging puts the pinned source and its licence inside the optional offline
builder. Generic engine fixes live as replayable `git format-patch` files under
`tools/upstream_patches/engines/mipsync`; Grandleon-specific package, simulation
and rendering adapters stay here.

To record movement, attacks, healing and the opposing turn from a normal
Steel and Cedar export, including personal packs and title/story screens, run:

```sh
python3 tools/renderer_comparison/playstation_project_combat.py \
  out/playstation-project out/playstation-project-combat
```

This is the bundled Bell Orchard controller scenario. It records every actual
VSync and keeps the existing audio/camera assertions; the video does not
retime slow frames to imply 30 FPS. Hardware and whole-campaign performance
checks remain separate.

## Package and simulation boundary

`grandleon_ps1_mipsync_scene_export` opens a real `.gpk`, loads the selected
encounter and its campaign through `package_runtime`, creates the real
simulation, and writes a renderer-neutral JSON build input. The target
generator reconstructs the same encounter and package-authored campaign graph.
`game_bridge.cpp` is the narrow seam between the shared rules and Mipsync scene
entities; Mipsync types do not enter the engine or package format.

```sh
cmake -S . -B build-mipsync-host -G Ninja \
  -DGRANDLEON_BUILD_TESTS=OFF -DGRANDLEON_DESKTOP_SDL=OFF
cmake --build build-mipsync-host \
  --target grandleon_ps1_mipsync_scene_export
build-mipsync-host/grandleon_ps1_mipsync_scene_export \
  path/to/game.gpk steel_and_cedar/bell_orchard 2 /tmp/bell-orchard.json
```

A successful export prints `GRANDLEON_PS1_RENDERER=MIPSYNC`. Content identities
are decimal strings in JSON because ordinary JSON numbers cannot preserve every
64-bit value.

## Build and prove the playable slice

The disc combines Grandleon's proven GCC 12.3/Nugget PlayStation toolchain with
the PSn00bSDK renderer libraries. The wrapper normalizes PSn00bSDK's symbol
tables for the Debian linker without changing code or data, applies the pinned
Mipsync patches, regenerates target data, builds the exact CUE/BIN and verifies
the embedded renderer identity and RAM budget.

`scripts/build-project.sh` is the production path used by the installed
creator. It reads the first (selected) campaign from `project.json`, builds each
encounter as a disc stage, honors its one/two/choice player policy, and writes
`game.bin` plus `game.cue`. `tests/run-project-launch-probe.sh` boots either the
small direct-entry demo or Steel and Cedar from those generated files.

The dedicated renderer and campaign probe builders enable
`GRANDLEON_MIPSYNC_FRAME_TELEMETRY` for the 600-update frame-budget report.
Production exports leave that report disabled to avoid a blocking firmware
console write during play. Use the display trace for production cadence checks.

```sh
PSN00BSDK_ROOT=/path/to/PSn00bSDK \
platform/playstation/mipsync/scripts/build-renderer-probe.sh \
  /tmp/deepwood.json /tmp/deepwood-output

PSN00BSDK_ROOT=/path/to/PSn00bSDK \
platform/playstation/mipsync/tests/run-scroll-probe.sh \
  /tmp/deepwood-output/build /tmp/deepwood-probe-output

PSN00BSDK_ROOT=/path/to/PSn00bSDK \
platform/playstation/mipsync/tests/run-visibility-probe.sh \
  /tmp/twin-gate-output/build /tmp/twin-gate-probe-output

platform/playstation/mipsync/tests/run-battle-moment-probe.sh \
  /tmp/conversation-output /tmp/conversation-probe-output

platform/playstation/mipsync/tests/run-item-probe.sh \
  /tmp/item-output /tmp/item-probe-output

platform/playstation/mipsync/tests/run-deployment-probe.sh \
  /tmp/deployment-output /tmp/deployment-probe-output
```

To review motion rather than still frames, run
`scripts/capture-review-motion.sh` against a full campaign build. It records a
real routed move and attack from the CUE/BIN and writes a browser-ready MP4.

For [The Three Courts](../../../games/steel_and_cedar/prototypes/README.md),
record a baseline and compare a candidate using the same scene and seat count.
Run these commands separately for the `one.json` and `two.json` scenes.

```sh
export PSN00BSDK_ROOT=/path/to/PSn00bSDK
castle_probe=platform/playstation/mipsync/tests/modular_castle_test.sh
GRANDLEON_MEASURE_PS1_SWAPS=1 GRANDLEON_MEASURE_PS1_PACKETS=1 \
  "$castle_probe" /tmp/reference/stages/01/two.json /tmp/reference /tmp/empty-reference-capture
GRANDLEON_PS1_CASTLE_BASELINE=/tmp/empty-reference-capture/castle-metrics.json \
  "$castle_probe" /tmp/candidate/stages/01/two.json /tmp/candidate /tmp/empty-candidate-capture
```

The reports record the exact disc, scene, emulator image and checkpoint
framebuffers, along with display flips, committed RAM, texture VRAM and the
native packet watermark. The indexed `scroll-swaps.csv`
trace brackets the room and both scrolling windows with outside samples. A
comparison flags a cadence loss above 3% or a hold about two 60 Hz retraces
longer, either when entering a window or within it. One extra nominal retrace
calls for a repeat. Each report locates both holds by their surrounding update
numbers and tallies the holds within each window by their rounded retrace
length. The comparison reports memory headroom, changed stills and changes in
that distribution when both reports carry it. Remeasure an older capture to
include its entry holds. Physical display timing remains a hardware check.

Set `GRANDLEON_PS1_CASTLE_TARGET_PHASE=horizontal` alongside the chosen baseline
to enforce the backlog's performance trial criteria. The comparison requires at
least 10% higher cadence in the selected phase and matching checkpoint stills,
in addition to the existing regression checks. Run it for both seat counts.
The same option accepts `room` or `vertical` when testing those phases.

Set `GRANDLEON_MEASURE_PS1_PRESENTED_FRAMES=1` on both runs to capture native
framebuffers during the room, horizontal and vertical windows. The probe
associates each displayed buffer with its submitted game update. The report
lists shared updates and changed frames for each window. With a target phase,
the comparison also requires shared samples and identical images at those
updates in that phase. The captures need about 35 MB per replay.

Set `GRANDLEON_MEASURE_PS1_RENDERER_CYCLES=1` on the same castle probe command
to include linked renderer function timings. The probe also measures display
swaps and packets in this mode. `renderer-cycles.csv` gives completed calls and
emulated cycles per game update. `castle-metrics.json` summarizes the room and
both scrolling windows. Entity dispatch, uncached drawing and visibility
topology timings show where the smaller projection and packet helpers fit.
Each function's elapsed cycles include its calls to other functions, so
parent and helper totals overlap. Inlined work appears in the timing of the
enclosing sampled function.

The visibility observer records each call with its linked mesh pointer in
`visibility-meshes.csv`. The report checks the mesh totals against the
function trace on each update and groups them by pointer in each timing
window. The first word of the mesh record points to its vertex buffer.
Use the exact stage executable and the replay's `symbols.txt` to resolve it.

Set `GRANDLEON_MEASURE_PS1_ENTRY_CYCLES=1` to include the exact snapshot and
UI functions in the renderer trace. This also writes
`renderer-entry-cycles.csv` for the 16 game updates before the horizontal
sweep. Use the same game update in the deadline trace to connect a long entry
hold to the frame that built the next command list.

The pinned PCSX-Redux interpreter models instruction-cache contents but
charges no extra cycles for its refill reads. Its cycle counter therefore
measures renderer changes under that emulator's CPU timing. For code
placement and scratchpad changes, measure cache behaviour separately and
confirm timing on a console. [Pinned cache implementation](https://github.com/pcsx-redux/pcsx-redux/blob/a415a98e6c347b41ca5a1d3f23bbc4eb26059687/src/core/r3000a.h#L474-L509) · [Pinned memory read timing](https://github.com/pcsx-redux/pcsx-redux/blob/a415a98e6c347b41ca5a1d3f23bbc4eb26059687/src/core/psxmem.cc#L390-L392)

Set `GRANDLEON_MEASURE_PS1_PACKET_TYPES=1` to record the linked ordering table
at `DrawOTag` alongside the usual swaps and packet watermark. The
`packet-types.csv` trace counts nonempty DMA packets by first GP0 opcode and
includes each packet's tag in its byte count. The `packet_profile` report gives
totals and sampled draw counts for each measured phase. Use it to see which
packet types change between builds, including textured triangles and quads.

Set `GRANDLEON_MEASURE_PS1_ORDERED_PACKETS=1` to capture the command bytes
in submission order during the same three windows. Match files by game
update and zero-based submission index in `ot-UPDATE-INDEX.bin`. Each
nonempty packet contains a one-byte word count followed by its GP0 words
in little-endian order. The timing report hashes each stream. Its comparison
counts shared and byte-identical submissions by phase and lists changed pairs
as `[update, index]`. Check whether a reported difference comes from unused
packet padding or a different scene state at that update. This option can run
alongside the opcode counts.

Set `GRANDLEON_MEASURE_PS1_DEADLINES=1` on a campaign export to record GPU
retraces, ordering-table clears, submissions, blocking `DrawSync` returns and
display flips in `display-deadlines.csv`. The timing report measures snapshot
age and the time spent building packets and waiting for GPU completion. For
each hold of at least three retraces, `late_draws` identifies the stage at the
last missed retrace. A positive `ready_delta_cycles` gives the extra time the
frame needed before the game observed GPU completion. This option can run alongside packet
and renderer profiling.

The combat probe boots the CUE through the pinned BIOS-style PCSX-Redux
interpreter, injects controller edges only at the public update boundary and
requires real animated movement, Player 1 Attack and healing, Player 2 Wait,
and the package-authored opposing turn. It captures the live forecast, close
combat and completed board views. The scroll probe drives both axes on the real
14x9 Cedar Deepwood map and requires viewport clamp, one active terrain page
and zero missed VBlanks. The visibility probe uses ordinary controls on the
real one-player Twin Gate encounter, captures the covered room, walks Rowan
through the door, and requires the authored 18-cell reveal before capturing
the room again. Focused action probes drive a package-authored Talk conversation,
consume a carried healing item only after the unit is wounded, and arrange a
real unit inside an authored deployment area before starting battle. See
`VALIDATION.md` for the 0.5 review and [this milestone's measurements](../../../TODO.md#performance-and-memory)
for current results.

The Market Ford controller regression checks simultaneous cursor movement on
the battle and deployment boards, plus reconnection during pause, aftermath
and deployment. Give the fixture a deployment area that contains both starting
positions, then build and verify the disc with the usual toolchain. The probe
takes a new directory for its card, logs and screenshot.

```sh
jq '(.campaigns[0].flow.nodes[] | select(.id == "market")).deployment =
    {id:"handoff", tiles:[{x:0,y:1},{x:1,y:1},{x:3,y:1},{x:4,y:1}]}' \
  tests/fixtures/campaign_projects/market_ford.json > /tmp/controller-handoff.json
PSN00BSDK_ROOT=/path/to/PSn00bSDK \
  platform/playstation/mipsync/scripts/build-project.sh \
  /tmp/controller-handoff.json /tmp/controller-handoff-disc
python3 platform/playstation/mipsync/tests/market_ford_test.py \
  /tmp/controller-handoff-disc /tmp/controller-handoff-evidence --controller-handoff
```

To check card directory cross-links, build the unmodified Market Ford fixture
and pass `--card-links` to `market_ford_test.py` with a fresh evidence directory.
Use `--card-remaps` with the same disc to test a card whose save header and
payload are stored in spare sectors. The probe compares the complete card
after a purchase and cold resume and checks that malformed maps cause no writes.

## Battle history reader trial

For a reader-trial disc, set `GRANDLEON_MIPSYNC_HISTORY_TRIAL=ON` when running
`scripts/build-project.sh` with the usual toolchain and source arguments.
Production builds default to `OFF`.

Open **History** from the battle pause menu. The panel shows the last 16
visible combat results, newest first. Use the directional pad to scroll and
Circle to return. In co-op, the controller that opened pause controls the
panel. History starts empty when opening or retrying a battle.

Use the [reader trial notes](../../../docs/COMPONENT_BACKLOG.md#idea-03-battle-explanation-trial)
for the native-size measurements and the participant prompts.

## Budgets and validation

The generic Mipsync runtime cannot coexist with Grandleon's campaign runtime
unchanged. This target compiles only the renderer pieces it uses and sizes the
static caches for the scene. Music plays from six CD audio tracks; a resident
51 KiB SPU ADPCM bank supplies interface, movement and combat effects. Music
and Effects have independent saved controls on the title and battle menus.
The playable-slice gate includes the audio code and bank in resident memory,
and retains an additional 64 KiB platform reserve, 32 KiB for stack and
512 KiB for gameplay heap inside the PlayStation's 2 MiB RAM.

Larger maps are split into overlapping viewport-sized terrain pages. Only the
closest page is visible, while the camera follows the cursor and clamps to the
authored playable rectangle. Units outside the viewport are culled only from
presentation; the complete encounter remains in the shared simulation.
Terrain follows a continuous low-poly surface instead of a flat board. Ground
materials use the matching Godot terrain palettes, while sparse native
conifers, outcrops, reeds, crops, bamboo, rubble, and ice forms provide height
and recognizable silhouettes without turning every cell into a separate
object. Characters and the cursor follow the same surface. The distant fog
colour follows the dominant natural terrain, and clustered surroundings plus
opt-in seam fill keep the board from reading as a noisy grid floating in a blue
void. The player targets 30 fps while controller polling and tactical rules
continue at 60 Hz. Richer scenery still exceeds that rendering budget in some
views; see the current measurements in [TODO](../../../TODO.md#performance-and-memory). Alternating retraces hold the completed front
buffer, giving shaped terrain and close combat a predictable two-VBlank render
budget without changing game speed. The close view repeats its dominant
terrain material across a floor that extends beyond the camera, so it no
longer exposes the edge of a small floating quad. The generated surroundings
policy stays portable across renderers (`natural_blend`, `extend_edges` or
`fixed_terrain`).

During combat, hold R1 to play at triple speed or press Circle to skip the
remaining presentation, including secondary ability targets. The simulation
resolves the same exchange in all three cases. A project's authored battle
view applies until a player changes the setting. Existing saved settings
retain the player's previous view.

Unchanged world frames reuse their GPU commands. Static ground and nearby
landmarks can also retain commands as one group while units and foliage
animate. Houses drawn with character priority stay separate, as does the
unrevealed castle cover. Exact snapshots track camera, mesh, visibility and
material state; moving units and combat render normally, and UI is rebuilt
every frame. Group and whole-world caches share snapshot storage with explicit
invalidation, keeping both keys exact without another entity array. Static
reuse also works during unit movement when the camera has settled. Camera
pans and opening sweeps skip fragment capture, avoiding templates that would
need rebuilding immediately.

One 56 KiB command arena and one ordering table replace two smaller pairs,
leaving more room for complete scenery within the same storage budget. The
renderer waits for previous GPU reads to finish before rebuilding either one;
the front and back display images in VRAM remain separate. This trades some
CPU/GPU overlap for drawing capacity. Both allocations are static ELF storage,
counted in the RAM audit, and do not consume the gameplay-heap reserve. Serial
measurements report minimum free world-command space. Generated geometry
budgets include both complete cursor outlines and refresh CMake automatically.

Release validation checks the following on the exact CUE/BIN:

- BIOS-style emulator and real PlayStation hardware boot;
- a clear visual improvement over the explicit baseline;
- steady 30 fps board and close-combat presentation with 60 Hz input and rules;
- main RAM, VRAM and packet headroom for the full campaign;
- real packages, complete encounters, save data and campaign flow;
- embedded `GRANDLEON_PS1_RENDERER=MIPSYNC` plus the fail-closed renderer audit.

Release and creator exports already point only to Mipsync and fail clearly if
it cannot build. There is no comparison renderer or alternate PlayStation
graphics path in the repository.

The large-scene paging regression uses the two-player Cedar Watch scene. Run
`PSN00BSDK_ROOT=/path/to/sdk python3 tests/run-scenery-pages-probe.py BUILD OUTPUT`
with an empty output directory. It drives the controller through nine camera
positions and verifies that every canopy page reaches the actual renderer,
including scene entries beyond index 63.

Campaigns with legacy shared supplies show the company store before battle.
Use Left and Right to choose a hero, Cross to give a copy, Circle to return
one, and Start to continue. Starting stock and chapter grants enter the store.

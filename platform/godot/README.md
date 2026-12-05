# Godot application

This is Grandleon's main player and campaign creator. One application opens the
included games, local projects, creation tools, settings, and exports.

## Build and run it

From the repository root:

```sh
platform/godot/scripts/build-steamos.sh --output out/grandleon-pc
GRANDLEON_WINDOWED=1 out/grandleon-pc/launch-pc.sh
```

The resulting folder is self-contained. It includes the pinned Godot runtime,
Grandleon's native game engine, its art, and the included campaign. A system
Godot installation is not required.

## Play

The home screen offers **Steel and Cedar**, campaigns created or imported on
this device, and the campaign browser. **Create / Edit Games** opens the creator.

Each local player has their own cursor and units. Campaigns can provide distinct
solo and co-op formations and offer a player-count choice at launch. The 0.6
development build also supports LAN co-op between Android devices and PCs;
see [playing with someone else](../../docs/PLAYING.md#play-with-someone-else).

The battlefield gives most of the window to the map. Unit details appear only
while a character is selected, and action menus choose a clear position rather
than covering the units or cells needed for the current decision. Settings
include remappable controls, text size, volume, camera impulse, cinematic
motion, and optional battle close-ups.

Battle close-ups move from the live board into a terrain-based view of the
attack, damage or miss, counterattack, and defeat. Hold **Confirm** to speed one
up or press **Cancel** to return to the board. Turning them off changes only the
presentation, never the combat result.

Conversations spoken during a battle reuse the same backdrop pools as close
combat. The speaking character's nearby terrain chooses a stable composition
for the whole scene. The current pools cover the painted Cedar Deepwood
forest, Bell Orchard, Cedar Watch, Gate Village, and walkable areas inside
Twin Gate Keep. Campaign-specific Medieval pools require the exact authored
map and landmark; a similar terrain mix elsewhere cannot select them. Between
battles, an authored **Deep Wood** backdrop uses the forest pool directly.
Other authored backdrops keep their clear colour treatment until a matching
art pool exists, so missing scenery never hides the portrait or text.

### Battle History reader trial

On desktop, append `--battle-history-trial` to the player launch command.
Open **Battle History** from the in-battle pause menu. It keeps the last 16
visible hits, misses, and restorations from the current battle. **Older** and
**Newer** move between pages. **Back** returns to pause. Starting or retrying
a battle clears the list.

The [reader session instructions](../../tools/renderer_comparison/READABILITY_STUDY.md#battle-history)
cover the Dawn Bridge fixture shared with the PlayStation trial.

## Create

Choose **Create / Edit Games**, then **New Campaign**. A starter campaign is
already playable and can be changed a piece at a time. The creator supports:

- terrain painting, map resizing, surroundings, interior visibility, and unit placement;
- deployment, objectives, local co-op ownership, and two-player scaling;
- story scenes and conversations inside battles;
- characters, roles, gear, abilities, growth, rewards, and supplies;
- linear chapters, alternate routes, and endings; and
- immediate testing in the normal player.

**Interior visibility** in Battle Setup lets an author paint rooms that begin
covered and choose how far a friendly unit reveals after entering. The map
preview shows the covered cells before testing. This is deliberately visual:
it makes building exploration easier to read without silently changing legal
moves, targets, enemies, objectives, or AI behavior. Room covers and reveals also work on Nintendo 64 and PlayStation. Larger castle layouts now
use cell-based masonry walls and individually fading stone roof sections in
Godot; the [32×24 castle study](../../games/steel_and_cedar/prototypes/README.md)
provides an editable example without replacing the built-in campaign.

[Creating a game](../../docs/CREATING_A_GAME.md) walks through a first playable battle. The
[artwork roster](../../docs/ARTWORK.md) shows the included themes, characters,
animations, team colours, and terrain coverage.

## Export

**Finish & Export** offers the targets installed on the current machine:

- **Portable Project** creates an editable `.grandleon.zip`.
- **Playable Campaign** creates a portable `.grandleon.game.zip` for PC or Android.
- The desktop PC target creates a standalone player-only folder.
- **Nintendo 64** creates a `.z64` when its optional builder is installed.
- **PlayStation** creates a `.bin` and `.cue` when its optional builder is
  installed.

Console builders are independent downloads. They work offline after
installation, and a missing builder disables only its own target. See
[Playing on Nintendo 64 and PlayStation](../../docs/CONSOLE_RENDERER.md) for
the current console experience and limitations.

## Files and backups

Projects, imports, exports, recovery data, settings, and campaign saves live in
the user's application-data directory. They are not written into the installed
program folder.

Local solo and same-device co-op automatically recover accepted battle actions
when the campaign is reopened. Manual save slots still hold between-battle
checkpoints. Recovery is separate for each player mode; damaged automatic
files are kept aside before returning to the campaign checkpoint. The local
recovery smoke command and Android verification limits are in
[Setting up](../../docs/SETUP.md#checking-interrupted-local-games).

A portable project contains its game source and project-owned assets. It does
not include usernames, computer paths, credentials, controller identities,
local settings, recovery data, or player saves.

Export a `.grandleon.zip` at useful milestones while the creator is still
evolving. The project card explains any update required for an older project. [Project updates and recovery](../../docs/CAMPAIGN_DESIGN.md#keep-projects-safe)

## Work on the application

For a faster incremental development build:

```sh
cmake -S . -B build-godot \
  -DGRANDLEON_BUILD_GODOT=ON \
  -DGRANDLEON_GODOT_API_VERSION=4.7 \
  -DGRANDLEON_WERROR=ON
cmake --build build-godot --parallel --target grandleon_godot_project
```

Godot is pinned to 4.7.2 and `godot-cpp` to 10.0.0-stable. Run the complete PC
release check with:

```sh
platform/godot/scripts/smoke-pc-release.sh --bundle out/grandleon-pc
```

The clean source player lane runs through `scripts/local-ci.sh --godot`.
For an iteration against the working tree, run
`bash platform/godot/scripts/check-source-player.sh build-godot`.

Rebuild the public screenshots and visual creator guide with:

```sh
platform/godot/scripts/capture-readme-media.sh
platform/godot/scripts/capture-creator-guide.sh
```

Presentation implementation notes live in [GRAPHICS.md](GRAPHICS.md),
[UI_GUIDE.md](UI_GUIDE.md), and [ANIMATION_PIPELINE.md](ANIMATION_PIPELINE.md).
They are maintainer references rather than player or creator instructions.

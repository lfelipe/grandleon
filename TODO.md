# Current development TODO

0.5 is released. The next milestone adds Windows and Android support, a
downloadable campaign library, and graphics and performance improvements
across Godot, Nintendo 64 and PlayStation. Completed
items below describe the existing foundation; they are not being reopened.

## Active component backlog

[Component backlog](docs/COMPONENT_BACKLOG.md) is the living list from the
December 2026 review. Start there for priorities, evidence, acceptance checks,
feature ideas and studies. The milestone history below retains its existing
release commitments and completed work. Graphics changes through G50 are
recorded in the [port parity tracker](docs/PORT_PARITY.md).

## 0.6

The broader terrain, landmark, animation and editor improvements below remain
part of 0.6, alongside performance work and platform validation.

### Windows builds

- [x] Build the Windows x64 native extension and campaign compiler with
  MinGW-w64, verify DLL exports and dependencies, and pass the complete
  Windows-target CTest suite under Wine, including installed SDK
  consumers and console text helpers. Real Windows desktop validation remains below.
- [x] Add Windows creator/player packaging with the native extension, pinned
  runtime, imported resources, launcher and license notices. Users need no
  compiler or separate Godot installation. The Windows engine passes the
  creator → export → independent play → victory flow under Wine with rendered
  graphics; native Windows desktop and launcher checks remain below.
- [x] Add Windows standalone-game export and launch the actual exported game
  after removing its creator copy, then play the authored campaign to victory.
  Fix accented campaign and save paths and exercise Unicode save round trips,
  reopening and atomic replacement.
- [ ] Run native tests and the complete create → export → play acceptance flow
  in Windows CI, with a runner that supports the required graphics and audio.
  The Quality workflow now has a native Windows job and can run the rendered
  acceptance flow on a Windows runner with a desktop.
- [ ] Test the downloadable application on a clean Windows machine: saves,
  keyboard and controllers, audio, live language switching, and project paths
  containing spaces or accented characters.
- [x] Fix retained audio playback on application exit. The normal home Exit,
  in-battle Exit and window close paths now release mixer references before
  terminating. Linux and the actual Windows runtime under Wine pass all three
  checks with active music/effects and no ObjectDB or resource warnings.
- [ ] Provide and test the optional console-builder installation and launch
  path on Windows, with clear dependencies. Desktop editing and play must work
  without those optional tools. Both console builds passed through the Linux
  side of the WSL bridge, using paths with spaces and accented characters.
  Run the same exports from the native Windows editor.
  [Setting up](docs/SETUP.md#windows-builds-for-06).

### Android player and editor

- [x] Let touch players select the visible character body instead of requiring
  a tap on its ground tile; retain ground picking for movement destinations.
- [x] Build the native extension and campaign compiler for Android ARM64.
  Package the Godot application, required runtime libraries and built-in
  campaign as an installable APK, with reproducible SDK/NDK and template pins.
  The development APK includes ARM64 and x86_64 libraries with 16 KiB page
  alignment. The x86_64 compiler runs in an Android emulator and produces the
  same campaign bytes as the PC compiler; ARM64 device testing remains below.
- [x] Load bundled campaigns through Godot's resource/byte-loading path and
  keep saves and downloaded content in writable app storage. Real emulator
  play and public campaign downloads use those paths.
- [x] Adapt play to touch: select units and targets, move around the board,
  zoom, cancel actions and end turns. Keep controller support and make text,
  buttons and popups readable on phones and tablets, including safe areas.
- [x] Bring campaign creation and playtesting to Android. Adapt editor panels,
  terrain painting, unit placement, scrolling and text entry for touch and
  the on-screen keyboard. The core creation, map editing, keyboard and export
  flows have real emulator coverage.
- [x] Adapt advanced editor forms and nested chapter lists to phone/tablet
  screens. Keep toolbars, action rows and stat grids bounded, scroll to focused
  fields after reflow, and keep Tab navigation in the open dialog. Native
  Android checks cover 17 panels, the on-screen keyboard, accented authoring,
  injected keyboard/mouse events, and system save/import with exact archive
  bytes. Physical peripherals remain in device acceptance below.
- [x] Make the phone player board-first with contextual controls. Show legal
  unit actions after selection, target details during targeting, and compact
  dialogue/close-up controls only while those views are active. Avoid a
  permanent row of redundant Confirm/Back/Wait buttons and move secondary
  settings off the main play view. Keep controls clear of important units.
- [x] Use available screen space and density to adapt the shared Android app;
  make play the main phone entry point and keep Create/Edit available on
  phones as well as tablets. Use focused phone editing forms while reserving
  more room on tablets and PCs. Keep one Android application and choose the
  layout from the available space, rather than removing the creator on phones.
- [x] Keep repeatable Android emulator screenshot/input checks for compact and
  wide phones and tablets, including the on-screen keyboard. Check actual
  display dimensions, physical touch targets, Tab/Shift-Tab and mouse input;
  keep the QA package separate from the regular app. Desktop mobile checks
  also cover larger player text, safe-area calculations and real native play.
- [ ] Verify display cutouts, physical keyboards/controllers, larger text and
  ergonomics on available phones/tablets. The current emulator can enable a
  cutout overlay without exposing any inset; this does not count as coverage.
- [x] Support importing, saving and sharing project archives through Android
  file handling. The Android editor creates and exports portable campaigns
  playable on Android and PC. Preserve an editable project export for the PC
  editor to build N64 ROMs and PS1 discs; console builds remain PC-only.
- [x] Show loading feedback and the Menu button before initializing the first
  board. Match Android's 3D sampling to the screen's pixel density while keeping
  text and touch coordinates in the logical layout.
- [x] Keep Android pause menus compact, and make long settings pages scroll
  within the screen. Scale touch targets and audio labels for phone/tablet
  density changes, wrap long labels, and show performance details only when
  the player enables Show FPS.
- [x] Reuse identical terrain and prop geometry instead of allocating duplicate
  mesh buffers. Bell Orchard uses 16 unique primitive meshes instead of 735;
  matched static captures are pixel-identical. Check all five demo maps,
  including the village and castle, for repeated geometry sharing.
- [x] Add Low, Medium and High graphics choices with a conservative automatic
  hardware recommendation and a persistent manual override. Changes apply
  during play; 3D sampling and shadows change while text and touch targets stay
  sharp. Thirty-second LAN board samples on a Moto G Play (2024) measured
  43.8 / 27.4 / 17.7 FPS; an ONN 13 Pro measured 90.0 / 90.0 / 81.8 FPS.
  Auto chooses Low and Medium respectively. These are opening-map samples;
  larger maps and sustained thermal testing remain part of device validation.
- [x] Recover active local solo and same-device co-op battles in the Godot
  player. Replay only accepted actions through the native rules, isolate each
  player mode, preserve explored rooms, and retain damaged recovery files.
  Real desktop process-kill checks cover accented save paths, interrupted
  replacements, compatible campaign updates and invalid recovery fallback.
- [ ] Validate accented Android filenames and active-battle recovery after
  suspension and process termination on Android itself. Desktop process-kill
  tests and emulator checks do not complete this physical-device check. An
  Android 15 x86_64 emulator restores solo movement/Wait and a second army's
  co-op action after `am force-stop`, retaining Portuguese and exact native
  snapshots. An in-place app update preserves recovery; solo and co-op remain
  isolated. Android system file pickers now preserve accented filenames and
  byte-exact editable archives through save and import. The latest emulator
  smoke test also recovered a solo round and movement after force-stop and
  independently opened the fresh 2P board.
  [Recovery checks](tools/renderer_comparison/android-local-recovery-06.json).
- [ ] Test installation, updates, audio, graphics, translations, controllers,
  background/resume and create → save → reopen → play on actual devices.
  Measure memory, cold shader/asset loading, APK size and performance before
  choosing quality presets. Check that long scene loads show useful progress.
  Check surrounding terrain at wide phone/tablet aspect ratios so expanding
  the board does not expose gaps beyond the authored terrain skirt.

An ARM64 ONN 13 Pro tablet running Android 16 now passes real 1P/2P launch,
touch movement, attack/counterattack, background/resume and creator
create → paint → save → compile → play checks. Roster art now loads on demand
and the language picker stays within the visible screen. This is functional
coverage on one tablet; wider device, audio and controller checks remain open.
Tablet-to-PC LAN discovery, a touch command accepted by the host, app restart
and rejoining the same army with its completed action preserved, and
background/resume behind the pause menu have also passed on this device.
Phone-to-tablet discovery, independent army ownership, touch movement and
attacks from both armies, a counterattack, and guest app restart/rejoin with
completed actions preserved now pass on the Moto G Play (2024) and ONN 13 Pro.

### Downloadable campaigns

The initial campaign library uses compiled campaign data and the artwork and
audio already installed with the player. Its official catalogue lives in the
public [grandleon-campaigns](https://github.com/lfelipe/grandleon-campaigns)
repository; keep engine code and deterministic test fixtures in this repository.

- [x] Define a versioned `catalog.json` that the Godot player fetches
  automatically to populate Browse Campaigns. The integration is tested on
  desktop and the Android emulator, including a real public HTTPS download.
  Include stable campaign ID, title, author, description, thumbnail, campaign
  version, languages, supported player modes, engine and content compatibility,
  required asset packs, download URL, byte size and SHA-256 checksum.
- [x] Cache the last valid catalogue and keep installed campaigns available
  offline. Show progress, installed/update states and useful error messages;
  a failed catalogue refresh must not block the main menu or existing games.
- [x] Publish versioned campaign packages as GitHub Release assets in the
  campaign repository, with a stable public catalogue URL. Browsing and
  downloading public campaigns must not require a GitHub account or token.
- [x] Validate catalogue/package compatibility and checksums before atomic
  installation. Use stable campaign identities and isolated save locations;
  preserve the playable installed version and its saves when an update fails,
  and avoid replacing a campaign version underneath an active play session.
- [x] Check campaign-update save compatibility against the downloaded
  package's real identity and content revision. Keep compatible progress;
  require a choice between keeping the installed version and updating to a
  fresh save namespace otherwise. Preserve previous save files. Real HTTP
  tests play a battle, restore its checkpoint after a compatible update, and
  verify cancellation, fresh start, native rejection and offline persistence
  for an incompatible revision.
- [x] Reuse the normal campaign launch and 1P/2P selection flow for downloaded
  games. Test download → install → play → save → offline resume, corrupt or
  interrupted downloads, incompatible versions and catalogue refresh failures.
- [x] Document a small author workflow: export a campaign, publish its
  versioned package, and submit a catalogue entry for review. Keep the first
  format data-only. Custom artwork/music need a separately defined portable
  asset bundle and installation workflow before the library can accept them.

The browser also accepts public catalogue URLs from other repositories now.
Cards show the catalogue source, player count and languages. Each source has
isolated downloads and saves, and unsupported asset requirements remain visible
instead of silently using built-in replacements. Catalogue metadata, download
and failure cases have deterministic HTTP tests, plus a real unauthenticated
GitHub release download. The real public package also passes an actual battle
victory, checkpoint save and offline resume without modifying built-in saves.
The Android development APK includes the same browser; device validation is
tracked above.

### First battle and named characters

- [x] Start new adventures with a heroes-first battle guide, then map, forces,
  goals and real solo/co-op playtests. Keep the same editing context on return
  and let creators add the next battle when ready. Enemy extras reuse existing
  archetypes rather than requiring unique character definitions.
- [x] Preserve a copied character's visual archetype independently of custom
  names. Existing campaigns retain their compiled presentation and save format.
- [x] Preserve pending translation text across navigation, search, filters,
  preview and PO export; keep translated forms usable on phone/tablet layouts.
- [x] Give named roster members multiple personal weapon affinities and their
  own starting weapons, independent of role/class changes. Enforce the same
  rules across all players while preserving legacy campaigns.
- [x] Add per-character defeat choices: permanent death, withdrawal and return,
  or a required hero whose defeat follows the battle's loss route. Keep this
  on the main roster and handle simultaneous outcomes consistently.
- [x] Keep hero-form validation visible beside Apply, explain incompatible
  weapons and show the effective starting kit. Test the selected battle from
  the map editor and preserve its map, stage and 1P/2P view on return.
- [x] Keep later recruits visible in authoring without joining them early, and
  open the selected battle's story scenes directly from the guide. Offer full
  adventure playtests as well as single-battle tests, returning to the same
  editing stage.
- [x] Explain older-project upgrades before changing files, preserve an exact
  recovery copy and leave cancelled imports and opens untouched.
- [x] Preserve map scenery, hidden rooms, conversations, terrain costs and the
  battle seed when casualties or retired heroes are excluded from a stage.
- [x] Make all Steel and Cedar landmarks placeable in the Map Editor,
  including orchard trees, the two-tile bell, signal beacons, watch ruins
  and town walls. Preview the footprint and place, remove or undo it in one
  edit. Verify fresh stamps compile and retain the demo's existing maps.
- [x] Put **Assign Player 2** beside a blocked 2P battle test. Open the selected
  map's 2P formation with ownership selected. Let authors make Player 2 allies
  and enemies appear only in 2P from **Battle Setup**.
- [ ] Walk one author through [The Last Ferry](platform/godot/tests/CREATOR_WALKTHROUGH.md) from
  a new project. Record where they look for each tool, where they get stuck
  and what they see in play. Turn those findings into editor improvements and
  checks using the normal authoring and play paths.
- [x] Prototype role matchups with the Flood Market battle in
  [The Last Ferry](platform/godot/tests/CREATOR_WALKTHROUGH.md#grow-it-into-a-campaign).
  Let authors set strengths from **Edit Heroes → Tune Role**, see the reciprocal
  weakness and review the full set. Try one shared damage adjustment with
  unassigned pairs neutral. Check that a role matchup survives a weapon swap
  and that players can read the reason and damage for attacks and counters.
  Test role and weapon-family rules as separate choices before considering
  combinations.
- [x] Make XP awards, level thresholds and stat growth chances directly
  editable. Open **Growth & Rewards** from a selected enemy in **Opening
  Forces & Waves** and return to that enemy after saving.
- [x] Try the progression exercise in [The Last Ferry](platform/godot/tests/CREATOR_WALKTHROUGH.md#grow-it-into-a-campaign).
  Give each role exact starting stats or optional per-stat ranges around its
  baseline. Preview the ranges side by side so an author can keep a physical
  role's Strength above a healer's. Let named characters override the role
  with exact starting stats and a starting or recruit level. Store each roll
  when the character first enters the campaign.
- [x] Set a battle enemy level inherited by opening forces and waves, with
  individual, wave and 2P overrides. Preview the role's expected growth
  and let a level-one override use exact role stats. Existing campaigns
  keep their authored stats.
- [x] Let creators opt into variation for leveled enemies and preview the
  resulting 1P and 2P ranges. Level one and dedicated boss roles can keep
  fixed stats.
- [ ] Review the difficulty curve along the main route and detours with a
  human playthrough. In the automated routes, 1P finishes Cedar Watch and
  Twin Gate with a single survivor. Check those battles in the human review.
- [x] Let authors reward effective healing once per healer turn. Carry XP
  and growth across battles and apply hero stat and range adjustments in
  PlayStation exports using the same rules as Godot and Nintendo 64.
- [x] Show earned XP by hero and any new levels after battle on Godot,
  Nintendo 64 and PlayStation.
- [ ] Review both co-op armies' progression with save and resume on the
  physical consoles.
- [x] Enter exact survival rounds and reinforcement schedules. Verify that a
  20-round defense reopens with the typed settings and plays to the specified
  round with all four authored waves in both 1P and 2P.
- [x] Let authors revise a goal from **This Battle** after its first playtest.
  Verify that a shared rule can use a different deadline in the edited
  battle, while the next battle keeps its original deadline and routes.
- [x] Type larger map sizes and show when a shrink would cut off a 2P starting
  position or patrol waypoint. Extend an authored victory route while keeping
  its defeat route. Start a fresh project, add a 20×14 castle finale, and
  verify entry, reveal and boss victory in both 1P and 2P.
- [x] Write separate closing scenes from Campaign Outline. Start from a new
  project, author victory and defeat endings, play the victory in both modes,
  and verify the scenes survive editable and playable exports.
- [x] Create and export five connected battles from a fresh project. Import
  the playable game, then finish it in 1P and 2P with alternate formations,
  earned gold and shop purchases, a 20-round defense with a co-op-only
  wave, and the castle reveal and ending.
- [x] Author questions and follow-up replies for map conversations in Godot.
  Route a final reply to a detour that rejoins the campaign or has its own
  ending. Verify both paths, skipping or declining, and local battle recovery.
- [x] Place hidden items and use discoveries to open detours in Godot. Show
  event routes in Campaign Outline. Verify crossing a tile, stopping to find
  the item, carrying it into the next stage, and recovery with a full pack.
- [x] Bring hidden-item discoveries to Nintendo 64 and PlayStation. Keep
  the optional glint on visible tiles and carry the item in the finder's pack.
  Verify that stopping on the tile and passing through it lead to the authored
  detour and main route respectively. Resume the detour from SRAM and memory
  card saves after restarting the consoles.
- [x] Export conversation questions and replies to Nintendo 64 and
  PlayStation. Verify follow-up questions, alternate closing scenes, and
  resuming the chosen routes from SRAM and memory card saves.
- [ ] Verify that one author can recreate the Steel and Cedar campaign from a
  blank project using the editor. Check both player modes, the reinforcement
  waves, the shop, the castle reveal and the final battle.
- [x] Complete direct console parity checks for those character rules,
  including defeated roster members, save/reload and newly acquired weapons.
  Both console controller probes pass permanent/withdrawn casualties,
  required-hero defeat and two fresh-process resumes in 1P and 2P. Direct
  console checks now also cover carrying a newly acquired compatible weapon
  into the next stage, choosing it for an attack and retaining the original.

### Enemy loot and carried equipment

- [x] Let creators configure an enemy's gold and weapon drops, including the
  amount and drop chance. Keep common enemy archetypes quick to reuse.
- [x] Keep found weapons and items with the unit that obtains them during the
  battle. Configure a combined carrying capacity per unit. A full bag prompts
  the player to leave the new item or drop an older one on the map; equipment
  must never become instantly available to a distant unit. Keep possession
  separate from weapon affinity so incompatible loot is not destroyed. Save
  carried and ground items and prevent duplicate awards during recovery.
- [x] Add nearby pickup/drop and full-bag replacement controls across all three
  players, with readable capacity feedback and editor bag-size settings.
  Revisit the older shared-store flow only as an explicit between-battle
  facility, not the destination for weapon or item drops during play.
- [x] Give selected demo enemies modest gold and weapon drops, with one
  guaranteed early sword pickup and a final-boss reward. Heroes start with
  five-slot personal packs and a single-use tonic. Verify actual ownership,
  pickup, weapon choice and stage/save transitions across all three players;
  retain separate physical-device acceptance checks.

- [x] Add optional shops before battles to the editor and all three players.
  Creators choose goods, gold prices and finite or unlimited stock. Purchases
  go to a chosen living hero, respect combined pack capacity and save gold,
  ownership and stock together. In co-op, each player shops for their own heroes;
  shared gold and stock are checked for every purchase, and both players mark
  themselves ready before the next battle.
  The demo's first shop opens before Cedar Deepwood.

### Graphics and animation

Prioritize visibly richer console scenes, then profile and recover performance.
Keep 30 FPS as the goal; a temporary frame-rate regression can be accepted for
a worthwhile visual improvement. RAM and VRAM allocations must still fit.

- [x] In Godot, gently fade Medieval mesh props such as the bell when they
  obstruct a unit, following its animated position and restoring opacity
  when it comes back into view. Shared scenery materials stay unchanged.
- [ ] Close the PlayStation visual gap with Nintendo 64 and Godot on the board
  and in close combat. Compare the same real campaign scenes, including large
  maps and the castle, rather than relying on isolated close-up renders.
- [ ] Expand reviewed terrain textures, depth, material variety and connected
  scenery across terrain families. Refine joins and cluster variation beyond
  the existing foundation while keeping walkable boundaries readable.
  The console material pass adds stable tree colour and silhouette variation;
  PS1 reeds, shrubs and outcrops also vary in size. Neutral texture detail
  preserves authored colours. Nintendo 64 has varied crown sway; PS1 forest
  crowns now move gently while trunks stay planted. The PS1 pass reuses static
  packets between wind updates; richer foliage and motion across other scenery
  remain open.
  Godot landscapes, including newly created campaigns, now have connected
  height meshes, shaped banks, branched trees, crops and leafy bamboo in
  temperate, autumn, winter
  and ashland. Winter has exposed branches and snow; ashland has bare trees.
  Ancient-grove foliage follows the season. Explicit custom scene bindings
  retain their authored rendering. Extend creator previews and thematic
  scenery families, then review the new scenery's performance on Android.
- [x] Give all five campaign maps a connected composition: cultivated orchard,
  brook and groves, ruined command court, staggered market village, and a keep
  with an attached tower and service court. Bring the shared house/grove art,
  branching orchard trees and named landmarks to both consoles. Draw continuous
  PS1 ground independently of nearby scenery so highlights stay over terrain;
  calibrate N64 colours and texture the surrounding landscape.
- [ ] Playtest the revised campaign layouts with people in 1p and 2p,
  checking cover, approach time, pressure, retreats and both players' roles.
  Extend related orchard varieties, fences, service buildings and fortifications
  where the design calls for them. Add restrained foliage, cloth, water and
  signal-fire motion, and continue console visual/performance work toward 30 FPS.
- [x] Mark the keep's entrance with restrained amber gatepost lanterns and a
  gold pennant above the arch. Share the geometry across all three players;
  preserve the doorway clearance and reveal only when a unit enters.
- [x] Introduce each stage with an eased camera sweep from the far side to
  the starting party. Keep gameplay and hidden-room discovery unchanged;
  allow normal controller, keyboard or touch input to skip the sweep.
  Orchard soil basins and supports, cart cargo, fuller garden beds, weathered
  wall feet and broader console undergrowth add another shared scenery pass.
- [x] Provide houses for all seven art themes. Sixteen shared drawings cover
  Medieval, Sengoku, pirates, sci-fi, mythical, nature and undead. Whole-plot
  editor stamps, stable drawing variation, mirroring and small offsets work
  across Godot, Nintendo 64 and PlayStation; Godot foundations match the
  console canvas scale and sit above the ground. A single landmark chooser
  with Place and Remove actions keeps the editor's terrain palette visible.
- [ ] Extend complete thematic landmark families beyond houses: gates,
  fortifications, towers, civic buildings, walls and bridges need corresponding
  art outside the current Medieval coverage. Keep footprints and editor
  placement straightforward, and build cohesive themed maps for review.
- [ ] Improve landmark silhouettes and terrain-matched backdrop variations on
  PlayStation, comparing equivalent views with Nintendo 64 and Godot.
- [x] Use the genuine north/south idle, contact and passing poses on Nintendo
  64. Stage six CI4 sprites per project drawing, retain each unit's facing
  through route turns and rest, and keep the existing side view for custom
  drawings without compass art. The five-battle 1P replay passes in base 4 MiB;
  the expanded scenery retains a measured memory margin. Hardware review remains open.
- [ ] Further polish movement, turns, planted feet, idle motion, attack,
  reaction and defeat animation on all three players. Preserve the accepted
  route, destination, event order and combat results.
- [ ] Expand ambient terrain motion beyond the existing water and forest crowns
  without invalidating static terrain caches. Review banners and other details, and refine
  Godot/N64 ambient motion where it improves the board's readability.
  - [x] Animate Godot's signal beacons from their existing flame meshes. Reduced
    motion keeps the flames still.
- [ ] Add richer close-combat character animation and terrain packs beyond the
  existing forest, orchard, watch, village and castle coverage. Refine camera
  transitions, grounding, lighting and effects on all three players while
  keeping stable attacker/defender sides and a clean return to the board.
- [ ] Add optional subtle motion to combat and conversation backgrounds, such
  as water, foliage, weather, light or particles. Keep a static presentation
  available within each platform's budget.
  - [x] Add drifting light motes above the foreground in Godot close-ups and
    conversation backdrops. Reduced motion keeps the same art static.
- [ ] Polish graphical menus, portraits, text boxes, button hints, selection
  and movement highlights. Keep text readable with translations and panels
  clear of relevant units. Add compact non-controller icons only when a player
  test shows they communicate faster than the existing concise labels.
  - [x] Show each ability by its authored name. Godot uses the selected spell's
    range for targeting, and PlayStation shares one row list between the menu
    count and renderer. Median PlayStation action menu preparation dropped from
    134,640 to 53,832 emulated CPU cycles in a two-ability fixture.
- [x] Complete a first console interface pass: illustrated main menus,
  framed popups, stronger focus rows, controller badges, health forecasts
  and clearer unit/movement markers. Review six matched before/after views
  per console from normal campaign builds. Nintendo 64 passes all five
  battles in base 4 MiB; PS1 fits all five memory budgets. Hardware review
  and the existing heavy-map PS1 frame-pacing work remain open.
- [x] Extend rendered hidden interiors beyond Twin Gate's single region to
  multiple authored rooms on all three players. The separate
  [32×24 castle study](games/steel_and_cedar/prototypes/README.md) has three
  chambers, 170 individually revealed roof cells, an open court and split
  co-op approaches. A real doorway move reveals the same nine nearby cells in
  Godot, Nintendo 64 and PlayStation. Looking across the map leaves the other
  rooms covered. The existing demo remains unchanged; gameplay fog of war and
  nighttime sight rules remain separate later work.
- [x] Support the 32×24 castle map in normal 1P/2P builds on both consoles.
  N64 arenas grow with loaded maps and legal movement ranges, supporting up
  to 768 cells within base 4 MiB. PS1 shares the wall/arch/roof pieces and keeps
  its full 2 MiB resource reserves. Both consoles exercise horizontal and
  vertical scrolling through ordinary controller input. See the
  [cross-platform castle review](tools/renderer_comparison/modular-castle-06.json).
- [x] Let creators mark or unmark a room rectangle with two corner selections
  and a single undo step. The 170-cell masks save, compile and play in both
  player modes. See the [authoring checks](tools/renderer_comparison/castle-room-authoring-06.json).
- [x] Expose castle wall, floor, doorway and dais painting in the Map Editor,
  with distinct stone-piece markers and translated labels/tooltips. Fresh
  project edits compile and undo through the native authoring path.
- [x] Show map cells used and the N64 board-size limit while editing. The
  editor warns above 768 cells without blocking PC creation, saving or play;
  PS1 geometry and memory still need export-time checks.
- [x] Place both tiles of a castle doorway with one mouse click or tap.
  Preview the two-tile footprint and undo the placement as one edit.
- [x] Show console geometry and memory limits while editing larger maps.
  **Console limits** shows N64 terrain memory and the selected campaign's
  atlas usage across reachable routes. The map and resize preview warn about
  PlayStation's side limit. Export still checks generated geometry and total
  memory.
- [ ] Playtest larger later stages for useful flanks, cover and co-op routes.
  Keep the tutorial compact and check the larger maps on physical consoles.

- [x] Add subtle water-surface motion on both consoles using the existing
  artwork and geometry. Keep fixed ground and bridges, with native campaign
  checks and all memory reserves preserved. Narrow raised timber bridges now
  preserve a connected water surface on all three players; authored movement
  cells remain unchanged. See the [river review](tools/renderer_comparison/river-continuity-06.json).

### Performance and memory

- [ ] Record the 0.5 production builds as baselines: artifact hashes, matched
  captures, frame timing, CPU/rendering cost, ROM/RAM and PS1 VRAM usage.
  The published hashes, Bell Orchard emulator captures and PS1 display timing
  are recorded. Measure the released ROM's frame pacing and the published
  builds' rendering cost and peak memory.
  [Production baselines](tools/renderer_comparison/console-release-baseline-05.json)
- [ ] Bring PS1 scrolling and castle views to consistent 30 fps. Retain the
  full terrain, units, camera behaviour and test scenarios; do not change
  gameplay or weaken checks to meet a performance gate. Static scenery now
  needs less CPU time when unit poses or foliage change, but camera-motion
  bursts and the strict keep frame-pacing check remain open.
  [Current measurements](tools/renderer_comparison/ps1-display-deadlines-06.json)
- [x] Simplify large modular castles during PS1 tactical scrolling. Batch
  textured wall runs and intact roofs, and skip packet-cache work while the
  camera moves. In the Three Courts co-op replay, horizontal scrolling went
  from 6.6 to 9.0 FPS and vertical scrolling from 7.4 to 12.3 FPS. Revealed
  rooms stayed open and the settled captures matched the original.
  [Scroll trials](tools/renderer_comparison/ps1-castle-scroll-06.json)
- [x] Size PS1 route and visibility storage to the authored map and reuse its
  scenery selections while the camera remains in the same window. Three
  Courts now fits within 2 MiB with the existing stack and heap reserves. Scrolling
  improved from 9.0 to 10.4 FPS horizontally and 12.3 to 13.7 FPS vertically.
  The three matched castle checkpoints are pixel-identical.
  [Scroll trials](tools/renderer_comparison/ps1-castle-scroll-06.json)
- [x] Export baked ground per eligible PS1 stage for faster camera pans and
  restore detailed ground when the camera settles. Keep standard scrolling
  when a stage needs live water or crosses the hardware budgets. Show the
  reason and a suggestion in the editor. On Three Courts, co-op scrolling
  reaches 16.2 FPS horizontally and 21.5 FPS vertically.
  [Export and emulator checks](tools/renderer_comparison/ps1-castle-scroll-06.json)
- [x] Retain exact PS1 static-command reuse on larger scenes without increasing
  the entity-key reservation. Lossless snapshots remove the 80-object cutoff;
  small scenes retain direct word keys. The 32×24 castle reduces renderer CPU
  time by 16–26% with identical solo/co-op captures. Full demo traversal, saves
  and co-op pass; the strict 30 FPS keep gate remains open.
  [Measurements](tools/renderer_comparison/ps1-bounded-snapshots-06.json)
- [x] Reuse unchanged PS1 scenery during unit movement when the camera remains
  still; retain exact camera invalidation and normal actor drawing.
- [x] Pace completed PS1 images from actual display deadlines and keep game
  updates at 60 Hz under rendering load. Native recordings remove the
  alternating short/long frame holds; full campaign and co-op checks pass.
- [ ] Remove the remaining cold return frame after close attacks and abilities.
  Replaying saved scenery directly brings both observed Bell Orchard returns
  to two retraces, down from seven and six before scenery reuse. The Twin Gate
  check rejects a saved fragment when the camera has moved and still reveals
  the room on entry. Broader return and frame pacing checks remain open.
  [Measurements](tools/renderer_comparison/ps1-combat-return-06.json)
- [x] Reuse the complete static PS1 ground/landmark group while idle units and
  foliage animate. Keep house drawing priority and castle reveals; native
  comparisons preserve every captured pixel while reducing orchard render cost.
- [x] Recover PS1 RAM with lossless encoded sprite uploads. The complete demo
  with shops keeps the original audio, stack and 512 KiB gameplay-heap reserves
  with at least 194 KiB extra headroom. Matching native movement captures
  preserve all 409 frames and the existing display-deadline result. Keep the
  open full-campaign performance and traversal checks below.
- [x] Omit unused per-vertex normals from PS1 terrain. The Three Courts uses
  42 KiB less RAM, with identical motion and room-reveal captures in both
  player modes. All seven Steel and Cedar stages fit with the existing
  reserves. [Measurements](tools/renderer_comparison/ps1-castle-scroll-06.json)
- [ ] Continue checking PS1 command headroom on larger creator maps. The
  orchard combat probe exposed missing board scenery, while its sampled
  close view was unchanged. Keep future buffers and geometry within real RAM.
  - [x] Measure the linked packet arena during the 32×24 Three Courts replay.
    A smaller scroll-only bake restores the fast path within the 2 MiB budget.
    Co-op scrolling in PCSX-Redux improved from 7.2 to 14.2 FPS horizontally
    and 13.0 to 20.3 FPS vertically. Peak submitted packets use 38,520 of
    57,344 bytes, and the settled room captures match before and after reveal.
  - [x] Halve scroll-only ground triangles on level sections of compact bakes.
    Preserve the finer surface where the neighbouring rows bend.
- [x] Restore complete tested PS1 orchard and castle geometry with one larger
  command arena and ordering table. Retire GPU reads before reusing storage;
  keep display double buffering and all audio, stack and gameplay-heap reserves.
- [x] Reuse static PS1 board and architecture commands independently of unit
  idle poses and foliage. Preserve depth ordering, moving actors, fresh UI,
  castle reveals and the original memory reserves. Native image comparisons
  cover scrolling, combat, conversations, campaign menus and the keep entrance.
- [x] Prepare upstream Mipsync texture-bounds protection and batched world
  projection as separate commits/patches. Sanitizers cover the bounds cases;
  matched movement, scrolling and castle-reveal frames remain pixel-identical.
  Solo/co-op five-stage traversal, save/continue and combat/camera checks pass;
  the replay follows the actual UI instead of assuming dialogue page counts.
  Deepwood now passes its strict frame-pacing check (one missed frame to zero);
  the heavier two-army castle scroll improves from nine misses to six and still
  needs work. All five campaign RAM/VRAM gates retain their original limits.
- [ ] Investigate pressure-aware topology-cache eviction with a small-pool
  regression fixture. The enabled-mesh retention prototype showed no frame-time
  gain and could starve newly visible pages, so it was not retained.
- [ ] Improve console texture/palette residency and streaming where it buys
  visible quality. Measure upload, cache, geometry and memory costs before
  spending the recovered budget on richer scenery, characters or effects.
- [x] Preserve house colours on both consoles. N64 uses CI8 artwork in
  filtering-safe strips rather than reducing every building to fifteen visible
  colours. PS1 houses have independent palettes in reserved VRAM; unit and UI
  colours remain stable. Keep the same footprints and authoritative campaign.
- [ ] Maintain the 30 fps console target and explicit memory limits, including
  base 4 MiB Nintendo 64 support. Improve quality within those limits rather
  than restoring retired renderers or adding silent fallbacks.
- [x] Present late Nintendo 64 frames at the next eligible refresh. Bell
  Orchard's longest frame hold fell from four refreshes to three at the same
  average FPS. [Nintendo 64 measurements](tools/renderer_comparison/n64-active-board-timing-06.json)
- [x] Measure GPU waits and architecture visibility during PS1 castle
  scrolling. GPU waits used less than 0.4% of either scroll, and tighter
  scenery culling left the scrolling rate unchanged.
  [PlayStation measurements](tools/renderer_comparison/ps1-castle-scroll-06.json)
- [x] Profile Godot's large-board idle, scrolling, ambient and cinematic
  workloads on Linux. Batch natural terrain by region and material. On the
  32×24 castle, draw calls fell from 2,192 to 1,150 during ambient motion,
  with similar frame rates in software rendering.
  [Godot board measurements](tools/renderer_comparison/godot-board-profile-06.json)
- [x] Reuse terrain samples while generating the board and selection meshes.
  The same castle's board setup took 3.0 seconds on Linux, down from 9.2,
  and 3.7 seconds under Wine, down from 16.3. The compared mesh data and
  exported ground textures match.
- [ ] Repeat the Godot board profile on Windows hardware and compare the
  frame timings and large-board loading time.

PS1 schedules completed images at two-retrace display deadlines and keeps
game updates at 60 Hz. The latest Bell Orchard replay averages 29.9 FPS.
The keep's opening sweep and scrolling across the 32×24 castle still exceed
the frame budget. The strict performance checks remain open.
[Current measurements and build identities](tools/renderer_comparison/ps1-display-deadlines-06.json).

### Review and release checks

- [x] Keep the Nintendo 64 terrain arena available through the final battle.
  Reserve space for the largest reachable map at startup. Steel and Cedar's
  full solo main route now reaches victory in base 4 MiB Ares, including
  Twin Gate Keep. [Replay and memory measurements](tools/renderer_comparison/n64-active-board-timing-06.json)
- [x] Reject failed or incomplete N64 controller scripts, container errors and
  emulator failures even when an interactive ROM's timeout is expected.
- [x] Carry the authored deployment capacity into PlayStation and let players
  decide who takes the field. Verified capped 1P and 2P starts and memory-card
  resume, including a 2P formation with only Player 2 fielded.
- [x] Export legacy shared starting supplies and chapter grants to both
  consoles. Players can give and return equipment at the company store before
  battle. Personal packs and shops retain individual ownership.
- [ ] Review movement, two-axis scrolling, UI overlap, combat sides, castle
  entry/reveal, story and save/resume on the actual console builds. Complete
  the matched physical-target castle review on Nintendo 64 and PlayStation.
- [ ] Validate PS1 streamed poses on hardware, including identical archetypes,
  scrolling and the worst-case 30 fps budget. Check the expanded N64 poses too.
- [ ] Judge each graphics change from a normal exported campaign and retain
  its build hash, screenshots/video and measurements. Keep matched board,
  close-up and castle captures current across all three players.
- [ ] Preserve 1P/2P functional parity, saves, translations and audio while
  changing rendering or packaging. Continue hardware listening and controller
  feedback, and run the Windows and console export acceptance checks.

A polished campaign, creator audio customization and AI translation suggestions
remain later milestones. The iOS export experiment is deferred until there is a
practical way to build, sign and test on a device.

## 0.7

- [x] Let players inspect and pin the threat range of a visible enemy.
  Keep allied move highlights readable and update the preview when the
  board changes.
  - [x] Compute one enemy's threat from the shared movement, equipment and
    ability rules. The Godot player bridge can query it by unit.
  - [x] Inspect, pin and clear a visible enemy's range in Godot. Keep allied
    movement highlights visible and refresh the pin after a local or LAN move.
  - [x] Add enemy threat inspection and pinning to Nintendo 64 and PlayStation.
- [x] Paint and name [escort exits](docs/CAMPAIGN_DESIGN.md#escort-a-character-to-safety)
  and use specific exits to route a battle to different endings. Author
  one-time entry events for conversations and reinforcements. Exercise escape
  routes in 1p and 2p.
- [x] Offer **Retry Battle** when enabled by the creator. Restore the opening
  formation and random state before applying any campaign consequences.
  Require both players to confirm in co-op.
- [x] Let players scout terrain and visible units during deployment.
- [x] Show the next three actors during initiative battles using the
  shared turn scheduler.
  - [x] Show **Next** in the Godot battle HUD. Covered characters stay hidden
    until discovery, and the preview stops before a round with pending arrivals.
  - [x] Add the same preview to the Nintendo 64 and PlayStation HUDs.

## Co-op across devices

- [x] Add Android/PC LAN host/join with automatic discovery, independent screens
  and one army per device. Keep authored two-player setups and same-device play.
  The host runs the native rules and supplies movement routes, battle events,
  legal actions and attack forecasts to its partner.
- [x] Save shared campaigns on the host, including unfinished battles. Preserve
  both armies, combat results, action flags and the returning partner's seat
  across disconnects, checkpoint loads and host restarts. Reject damaged saves
  without replacing the running game.
- [ ] Finish Android/PC hardware checks across different Wi-Fi access points,
  host background/resume, controllers and Windows firewalls. Discovery uses
  UDP 29531; gameplay uses UDP 29532. Keep direct-address joining available
  when an access point blocks broadcasts or isolates clients.
- [x] Let a returning army authenticate and replace its stale connection after
  an app restart, without waiting for ENet's disconnect timeout. Keep unrelated
  devices from disturbing the active army. Allow retry after a failed join or
  host departure, and prevent duplicate submissions during connection setup.
  Reconnect an interrupted running guest automatically with bounded retry
  backoff, while keeping the explicit Resume menu after Android suspension.
- [ ] Finish Android cold-load and rejoin performance checks. Native traces
  show emulator graphics-driver stalls during buffer uploads; the board can
  recover without background/foreground. Shared geometry and native-density
  rendering reduce the work, but first-frame delays still need profiling and
  physical-device verification.
- [ ] Plan internet play using the same authoritative session and save format.
  Replace LAN discovery with authenticated invitations or rooms. Investigate
  an encrypted relay so players behind NAT/firewalls can join without router
  configuration; direct connections can be an optimization later.
- [ ] Remote play must save and resume the same shared campaign, including
  unfinished battles. Keep a durable session identity, host-owned checkpoints,
  seat recovery, compatible campaign versions and clear reconnect/conflict
  handling. Consider explicit host transfer or save export later; do not merge
  independently progressed campaigns or treat remote co-op as two controllers.

## Prior to 1.0: a polished demo campaign

- [ ] Publish approachable tutorials for making a first battle, growing a
  campaign and sharing a playable game once the editor workflow settles.
- [ ] Design and playtest a cohesive campaign that introduces the rules through
  a gentle opening, builds tactical challenge across varied maps, and ends in
  a final boss battle. Give solo and local co-op distinct, balanced experiences.
  Treat the current Steel and Cedar campaign as a feature and translation test
  while this design work is planned.

## After 1.0: weapon wear and blacksmiths

- [ ] Explore weapons wearing down through use, with clear remaining-condition
  feedback and authored rules. This is not part of the current loot work.
- [ ] Let a blacksmith restore worn weapons, with creator-defined repair costs
  and availability. Preserve each weapon's condition in saves and co-op play.

## Loot and shops

- [ ] Extend the enemy loot foundation to battle rewards and map interactions.
  Keep carried equipment local to its owner; any camp storage must be an
  explicit facility between battles, with affinity-independent ownership.
- [ ] Extend the before-battle shops to merchants on the map and other
  authored interactions. Preserve personal ownership, prices, finite stock
  and saved purchases across both solo and co-op play.
- [x] Place battle-only allies from archetypes. They take their starting gear
  into one encounter, support 1P and 2P ownership, and stay outside the roster
  deployment cap. Use a roster hero for a recurring character.

## Creator audio customization

- [ ] Let authors import their own music and sound effects in the editor,
  preview them, and assign music to menus, maps, story scenes and boss battles.
- [ ] Allow distinct sounds for individual weapons and spells, including
  launch, hit, miss and healing cues synchronized with combat animations.
- [ ] Export the assigned audio with the game to Godot, Nintendo 64 and
  PlayStation, with clear file-format, duration and platform size guidance.
  Retain separate player Music and Effects volume controls.

## Terrain joins and variety

- [x] Make transitions between neighbouring terrain scenes feel seamless.
  Check borders, foundations, height, lighting, and repeated props so adjacent
  tiles read as one landscape instead of separate blocks.
- [x] Add deterministic cluster-aware variants for groups of the same or
  closely related terrain. A group of forest tiles could grow taller trees or
  a denser shared canopy in its interior, while its outer tiles use smaller
  trees, gaps, roots, or shrubs to form a readable edge.
- [x] Apply the same idea where it helps other terrain families, without
  hiding walkable boundaries or placing scenery over a different terrain kind.
  The result must be derived from terrain identity, neighbours, and coordinates
  so the same map always produces the same scene.

## Character movement

- [x] Add gentle, independently phased idle breathing on all three players,
  without moving units off their cells. Reduced motion restores a still pose.
- [x] Add rooted foliage sway on Godot and Nintendo 64, keeping existing
  geometry. Godot water ripples share world coordinates across tile edges.

- [x] Replace visibly linear tile-to-tile motion with a smoother presentation
  curve: short acceleration, steady travel, and deceleration at the destination.
- [x] Blend direction changes across route corners so characters turn into the
  next segment instead of snapping to a new facing.
- [x] Slow visual travel enough to read at tactical distance, then keep planted
  contacts, alternating weight transfer, body rise, terrain height, and walk
  frames in phase from distance travelled. Test short moves, long routes,
  simultaneous co-op movement, and interrupted or overlapping presentation
  events.
- [x] Preserve the simulation's authoritative route and destination. Smoothing
  may interpolate the picture between accepted states; it must never invent a
  position, shorten a route, delay input authority, or change a state hash.
- [x] Evaluate directional board poses for the curated roster and make
  east/west travel follow the current authoritative route leg on Nintendo 64
  and PlayStation, matching Godot's existing camera-relative mirroring. The
  shared right-facing walk cells mirror at no texture-memory cost. PlayStation
  uses compact authored north/south walk frames, and Nintendo 64 now includes
  genuine north/south idle, contact and passing poses for project drawings
  with compass art. Side-only custom drawings retain their mirrored fallback.
- [x] Establish the genuine north/south art pipeline with matching team masks,
  explicit profile metadata, Godot route-driven selection, fallback behavior,
  source audits, and measured compact-console projection. The current set
  covers all 112 bodies across all seven styles at 931,840 bytes of projected
  CI4 source payload per platform without changing current console executables.
- [x] Complete genuine north/south idle/walk coverage for all 112 curated
  bodies, reviewing identity, front/back readability, team tint, and planted
  walk phases for each. PlayStation enables compact north/south movement inside
  its measured RAM, VRAM, and frame budgets. The remaining Nintendo 64 compass
  bank adoption is scheduled for 0.6, with resident memory measured first.

## Character art and console graphics

- [x] Complete male and female high-resolution bodies for every intended
  archetype and style. All eight archetype pairs in all seven styles are
  complete and pass the shared compact-art-direction audit.
- [x] Add reusable team-colour masks to each complete curated roster so one
  body sheet can render the six faction colours without recolouring faces,
  hair, equipment, or effects.
- [x] Make every style, archetype and body used by Sevenfold available to the
  console campaign through the same curated cutout pipeline and team masks.
  Keep the tactical and close-view checks reproducible. See
  [Console renderer](docs/CONSOLE_RENDERER.md).
Implemented console presentation work:

  - [x] Replace the flat top-down tactical board with a depth-bearing
    production view on both consoles. Start from the proven isometric textured
    terrain, elevation faces, grounded shadows, and recognizable Godot-derived
    character cutouts; do not bring back the unrecognizable low-poly character
    experiments or the floating castle cutaway.
    - [x] Nintendo 64 now uses one projected renderer for normal campaign and
      custom-project ROMs: a scrolling 10-by-8 view, filtered CI4 materials,
      shaded elevation faces, depth-ordered landmarks, projected shadows and
      Godot-derived cutouts. Tarnholt's independent framebuffer probe and the
      normal Steel and Cedar campaign flow exercise this same path. The flat
      board, floating whole-castle art and their capture-only targets are gone.
    - [x] PlayStation now uses the same production rule for Steel and Cedar,
      Tarnholt, the demo, and arbitrary exports: textured diamond terrain,
      elevation faces, diagonal depth order, smaller Godot-derived cutouts and
      popup avoidance. The flat board and floating keep code, art, tests and
      build targets are gone.
  - [x] Judge console graphics from the ordinary release artifact, driven from
    title screen through save, story, real campaign movement, and combat. Record
    the reviewed ROM or disc hash and reject capture-only viewers as release
    evidence. Compare composition, material identity, unit silhouette, terrain
    depth, UI overlap, animation readability, and stable frame time against
    representative tactical games on each machine. The accepted Steel and
    Cedar ROM and disc were each driven through title, save, story and the real
    board; the N64 autopilot and depth probe pass, while the PS1 turn, campaign,
    resume, BIOS-disc and framebuffer gates pass inside their measured budgets.
  - [x] Evaluate Pyrite/Tiny3D as the N64 production runtime, including the
    libdragon Preview toolchain, real-RSP emulator and hardware path, generated
    scene data, ROM/RAM/frame budgets, and the cost of hosting Grandleon's
    existing simulation inside Pyrite's application shell. Adopt it only if a
    playable Steel and Cedar slice materially improves the real ROM. It is now
    the sole N64 player; the previous renderer and fallback were removed.
    - [x] Prove the runtime boundary on real packages and generated character
      cutouts. The full five-battle Steel and Cedar ROM holds its intentional
      30.00 fps target over a measured 120-frame window under accurate real-RSP
      ares in 4 MB mode, including denser terrain, campaign saves, localization,
      name entry, visibility, movement and close combat. This completed the
      adoption rather than creating a second selectable renderer.
  - [x] Establish the shared console UI kit with framed tactical action panels,
    focus rows, platform-correct button badges, owner accents, concise labels,
    and health meters on Nintendo 64 and PlayStation. It uses only bounded flat
    primitives and the resident font, preserves the board viewport, and moves
    action panels away from the selected character.
  - [x] Carry the same visual grammar through console title and launch, story,
    save, help, company inventory, aftermath, Stage selection, character
    information, confirmation, and ending screens. Story panels fit their
    actual text instead of hiding the unused part of the backdrop, and button
    names use each machine's own controller vocabulary.
  - [x] Improve console terrain in both tactical and close views with a first
    deterministic composition pass: stronger material identity, stable
    variants, cleaner neighbour transitions, clustered scenery, elevation
    cues, and terrain-specific close-view composition. The shared rules cover
    all 13 terrain kinds while preserving walkable-cell clarity. The N64 pass
    adds no packaged texture payload; the PlayStation keeps its existing VRAM
    allocation and remains inside its measured frame budget.
  - [x] Set both console players to a stable 30 fps presentation target and
    spend the recovered budget on visible quality. Nintendo 64 now uses
    filtered atlas materials without cross-cell texture bleed plus denser
    scenery; PlayStation uses more frequent, more detailed native terrain
    forms and a full-frustum close-combat floor while keeping controller input
    and rules at 60 Hz. Exact-emulator probes measure the resulting frame
    budget rather than assuming it.

### Follow-up from 0.4 hardware review

The 0.4 PlayStation and Nintendo 64 builds are accepted for release. Carry
these observed issues into the next console pass rather than holding that
release:

- [x] Skip the pre-battle **Company Musters** screen when the ready formation
  leaves the player with no meaningful roster, stage, loadout, or deployment
  choice. Apply the same rule consistently in Godot, Nintendo 64, and
  PlayStation; retain the screen only when an authored decision exists.
- [x] Tighten PlayStation and Nintendo 64 board navigation so selecting a
  character, choosing an action, moving between legal cells, cancelling, and
  ending a turn feel predictable on each controller.
- [x] Reduce tactical unit scale on both consoles so characters remain distinct
  without obscuring the map or nearby cells.
- [x] Slow close-up combat timing on both consoles enough for the attack,
  impact, damage, and counter-attack to be read comfortably on hardware.

## Unified demo campaign

Steel and Cedar is the current shared feature and translation demo. Proper
campaign design and playtesting remain pre-1.0 work. The tasks below concern
story, teaching, balance and map design; the remaining landmark art and visual
polish are in [0.6](#06).

- [ ] Design and build one cohesive campaign to replace the current included
  campaigns as Grandleon's main demo on Godot, Nintendo 64, and PlayStation.
  Treat this as game design work rather than a content checklist, and do not
  ship it until both the one-player and two-player routes are enjoyable.
- [ ] Build a focused Medieval-versus-Sengoku story with a small purposeful
  cast. Introduce only the roles the campaign can teach and use well; the demo
  does not need to force every art style or archetype into one plot.
- [ ] Start with a short, forgiving scenario that teaches movement, terrain,
  attacks, counter-attacks, objectives, and ending a turn through play. Add
  mechanics gradually across later chapters instead of opening with a manual
  or a large roster.
- [ ] Create a deliberate difficulty curve through varied objectives, enemy
  roles, reinforcements, positioning problems, and meaningful terrain. Finish
  with a memorable final-boss encounter that tests the campaign's lessons
  rather than relying only on inflated health or damage.
- [ ] Design each map around its fiction and tactical purpose. Use coherent
  terrain regions, readable routes, flanks, cover, chokepoints, landmarks, and
  objective spaces; remove random-looking terrain patches and avoid repeating
  the same central-lane layout.
The current feature baseline includes editor-placeable 2×2 groves and houses,
four Medieval house variants, and matching blocked footprints on all three
players. Twin Gate has a connected 6×6 castle with doors, a throne room and an
18-cell interior reveal. The remaining art families, room expansion and
physical-target visual review are scheduled in [0.6](#06).

- [ ] Tune 1P and 2P separately. Co-op must give both players useful characters
  and decisions without merely doubling the battle size; solo play must retain
  the same strategic possibilities at a manageable pace. Playtest every map
  in both modes, including loss, retry, save, and continuation paths. The
  deterministic baseline now wins all ten variants after losing all ten before
  tuning: the tutorial ends with the full company, combat begins by round two,
  no trace has more than one quiet round in a row, both co-op players perform
  at least one quarter of their side's combat actions, the active Watch reaches
  round 20 while passive waiting loses, and the late battles finish with one or
  two survivors. Treat those numbers as guardrails, not a substitute for the
  pending human sessions.
- [x] Add a deterministic campaign balance baseline that uses authored enemy
  behaviour, proves every 1P/2P battle reaches its objective, checks scrolling
  conflict extents, opening-group distribution, dead-turn gaps, co-op combat
  participation, explicit survival-wave orders, and final-castle access, and
  pins broad difficulty signals without claiming that automation proves fun.
- [x] Run the actual candidate through the Godot Campaign and Map editors, not
  only source-level fixtures. The focused smoke imports Steel and Cedar through
  the project library, compiles direct 1P/2P tests for all five battles, proves
  the Watch previews have distinct western/eastern starts and unique roster
  identities, and checks all 23 staggered arrivals through the real force setup.
- [ ] Keep the campaign within the real Nintendo 64 and PlayStation budgets
  from the beginning. Validate the same source on all three players, then add
  automated completion routes and human playtest notes for difficulty,
  duration, clarity, dead turns, and dominant strategies before it replaces
  the existing demos.

### Later gameplay visibility and exploration

Rendered room expansion is in [0.6](#06); the gameplay changes below remain
later work.

- [ ] Later, let authors enable the same visibility foundation for ordinary
  maps, including nighttime scenarios with limited sight. Treat visual fog,
  player knowledge and gameplay rules as separate choices: define sight
  radius and blockers, per-player or shared co-op exploration, enemy and
  objective visibility, persistence in saves, AI knowledge, editor preview,
  and equivalent behavior on every renderer before making it a gameplay rule.

## 0.4 player foundation and battle view

- [x] Add portable per-campaign launch policy for one player, two players, or a
  choice at launch. Carry it through source schema 1.3.0, migration, compiled
  packages, Godot, Nintendo 64, and PlayStation while preserving older package
  inference.
- [x] Make the Godot board the dominant surface. Replace the permanent side
  manual with a compact action strip and contextual unit card.
- [x] Place actionable popups from live board geometry so they avoid units,
  cursors, highlighted destinations and targets, and another player's menu.

## 0.5 editor workflow

### Web editor retirement audit

The retired browser editor was compared with the Godot editor before removal.
Godot already covers the everyday authoring path: projects and portable
archives, maps and terrain, units and deployment, dialogue, campaign routes and
outcomes, armies, gear, validation, playtesting, saves, and exports. The
remaining author-facing gaps are tracked here rather than preserving a second
editor and its separate browser runtime.

- [x] Add a clear **Game settings** screen for default turn order, permanent or
  recoverable character loss, an invulnerable testing mode, and controlled
  content-revision updates. Also expose per-battle turn-order overrides.
- [x] Add straightforward opening-force and reinforcement-wave editing,
  including arrival round, repeat cadence, wave count, hold or pursue
  behaviour, co-op-only forces, 1P/2P layout previews, alternate co-op starts,
  and a focused two-player opening-story action.
- [x] Complete advanced battle setup: draw numbered patrol paths on the map,
  set a reachable deployment capacity with company-size guidance, and order
  reusable scenes for the battle opening or when a named character falls.
- [x] Let an author playtest the currently selected battle directly, including
  later battles, without having to play from the campaign entrance. Direct 1P
  and 2P tests use the authored battle inside a clean save-isolated preview and
  return explicitly to the campaign editor; whole-campaign testing remains
  available for progression checks.
- [x] Add combat-design tools for weapon strengths and weaknesses, damage and
  accuracy bonuses, a two-character matchup preview, and a visual preview of
  attack range and area shapes.
- [x] Support more than one campaign in a project without silently editing,
  testing, playing, or exporting only the first campaign. The campaign outline,
  project play list, Linux build, and console builders all carry an explicit
  campaign identity; a portable project continues to keep every campaign.
- [x] Add safe deletion with a dependency preview, **Where used** summaries,
  and search and filtering for projects with large rosters or content lists.
  - [x] Build the shared dependency index and fail-closed deletion decision for
    campaigns, battles, maps, rosters, roles, factions, gear, dialogue, and
    presentation.
  - [x] Expose named, confirmation-based safe deletion for project-owned maps,
    gear, abilities, and reusable story scenes. Add search for projects,
    rosters, gear, story scenes, and translation catalogs.
  - [x] Apply the same dependency preview consistently to campaign routes,
    battles, roles, and factions. Terrain art, character bodies, themes, and
    backdrops are shared library choices: authors can replace them, but the
    editor does not pretend they are project-owned definitions that can be
    deleted. Add safe deletion if project-owned presentation definitions are
    introduced later.
- [x] Add a guided character flow that creates a useful character, role,
  appearance, side, weapon, and starting loadout together, with an optional
  randomized starting point.
- [x] Finish story-node sequencing outside battles: attach and detach multiple
  reusable scenes around a story node, show their numbered real play order,
  and move scenes earlier or later without editing portable source by hand.
- [x] Add human-readable project migration and recovery: explain an upcoming
  schema update, make a backup before rewriting, and preserve an unreadable
  source file so an author can recover or report it. Listing and search are
  read-only; project cards warn before the 1.3 → 1.4 update, opening keeps the
  original source in project recovery data, and completed recovery remains
  visible.

Browser-only infrastructure is deliberately not a Godot requirement. This
includes the PWA shell, IndexedDB storage, browser-side WebAssembly play mode,
HTTP ROM client, raw schema-record editor, and arbitrary terrain identifiers
without a matching art workflow. Godot should provide the equivalent author
outcomes through its native project library, player, and export tools rather
than reproduce those implementation details.

- [x] Add an end-to-end editor acceptance test that begins with an empty project
  library, uses the normal **New Campaign** workflow to author a small complete
  campaign, validates and exports it, then launches the exported player-only
  game and wins its first battle through normal controls. Cover authored
  terrain, units, teams, deployment, dialogue, victory rules, and player-count
  policy so this proves the full path from creation to play rather than export
  alone.
- [x] Let a campaign author choose one player, two players, or a choice at
  launch from the Campaign screen. Give immediate ownership guidance, disable
  impossible previews, and provide separate isolated **Test 1 Player** and
  **Test 2 Players** actions.
- [x] Carry the same player-count readiness checks into export, with focused
  tests for each policy and for a battle that is missing a Player 2 character.

### Localization

- [x] Localize Grandleon's own Godot player and editor. Use stable message
  identifiers, an explicit source language, predictable fallback, fonts and
  layouts that survive longer translated text, and language selection that is
  available before a project is open.
  - [x] Ship the first end-to-end shell slice in English, Spanish, and
    Brazilian Portuguese: a
    persistent language picker on the home and project screens, stable message identifiers,
    explicit English source text, deterministic English fallback, and localized
    home/player-launch and creator-project screens. Use a supported system
    locale only on first launch, persist the user's explicit override, and
    switch either open shell live without restarting or losing the project list.
  - [x] Move every current creator screen into the same catalog and audit longer
    translations, focus order, and compact layouts. English, Spanish, and
    Brazilian Portuguese now have exactly the same non-empty message IDs and
    formatting placeholders; the localization smoke test rejects catalog drift.
  - [x] Move the Godot player's session menu, display settings, checkpoint
    flow, diagnostics, and dialogue-continue prompt into the same catalog, with
    a Portuguese smoke test over the real player controls and compact layout.
  - [x] Move the Godot turn chip, unit card, action popup, contextual controls,
    controller ownership, and common command refusals into the same catalog;
    exercise the Portuguese battle HUD in the real player smoke test.
  - [x] Move the remaining Godot campaign outcomes, deployment notices,
    connection changes, optional Company screen, and uncommon error copy into
    the same catalog. Exercise the full Company workflow in Portuguese and
    keep exact catalog and placeholder parity under the localization smoke test.
- [x] Add portable project data for a game's source language and translations.
  Migration must preserve every authored string, and runtimes must fall back to
  the source text when a translation is missing rather than showing an empty
  label or an internal identifier.
- [x] Add the first focused **Translations** editor that gathers player-facing
  source copy, dialogue, stage and campaign labels, content names, and character
  names. It supports manual language codes, a first-class Brazilian Portuguese
  shortcut, source/translation preview, and missing/outdated filters.
- [x] Add lossless gettext `.po` export and import to the **Translations**
  screen so human translators can review a catalog in familiar tools. Keep the
  portable project catalog as the runtime source of truth for Godot, Nintendo
  64, and PlayStation; preserve stable message IDs, source text, review state,
  language tags, and named placeholders across the round trip. Stable IDs use
  gettext context, outdated reviews remain `fuzzy` with their prior source,
  and imports reject the wrong language or missing named placeholders.
- [x] Complete the final **Translations** gathering audit for every
  player-facing field in the current schema: project, campaign and stage text,
  dialogue, objectives, named battle placements, content names, and character
  names. Authors can filter missing or outdated entries and enter translations
  manually without hunting through the rest of the project. Internal route
  identities and author notes are deliberately excluded; the current schema
  does not yet define player-facing choice labels or content descriptions.
- [x] Treat character names as translatable authored text rather than assuming
  every proper name is universal. An author can save the same spelling as the
  reviewed translation when a proper name is deliberately shared.
- [x] Let authors preview the game in a selected language and validate
  completeness. Authored catalogs travel through the portable project and
  compiled package, the Godot player offers the authored languages before
  launch, and it localizes the project title, campaign/stage names, dialogue,
  objectives, company character names, named battle placements, unit types,
  weapons, abilities, and items with current-source fallback, including the
  console and shell surfaces. The workflow stays fully useful offline and
  without an external service.
  - [x] Add **Play Language** to the Translations screen with an explicit
    campaign and valid 1P/2P choice. It compiles the current project into a
    save-isolated preview, launches directly in the selected language, and
    returns to the same translation workflow.
  - [x] Reconnect authored-language selection to the new Pyrite/Tiny3D and
    Mipsync players. Godot, Nintendo 64, and PlayStation can now change among a
    game's authored languages from the live Settings menu, immediately refresh
    already-loaded title, stage, objective, dialogue, company, and named-content
    copy, preserve missing/outdated current-source fallback, and remember the
    choice without requiring a restart. The PS1 probe exercises an actual
    translated campaign disc and memory-card restore; N64 and Godot builds
    exercise their package-backed path without the retired renderer.
  - [x] Finish the compact-console interface-copy and glyph audit. Title,
    launch, help, pause, Settings, naming, tactical actions and results,
    deployment, aftermath, errors, and authored game copy follow the selected
    language. Automated checks keep English, Spanish, and Brazilian Portuguese
    inside the shared console glyph set and the measured PlayStation panels.
- [ ] Later, explore optional translation suggestions from an external AI model.
  Suggestions must be explicitly requested, remain visibly unapproved until a
  person accepts them, preserve source and manual translations, and never be a
  requirement for localization or export.

### Player-named characters

- [x] Let an author mark specific characters as player-nameable while requiring
  a normal authored default. The translated default appears until the player
  chooses another name and remains the safe fallback when naming is skipped.
- [x] Carry the chosen name through dialogue and objective substitutions,
  rosters, saves, campaign continuation, co-op views, and every export target.
  Player-entered names are never sent for translation; validate length, glyphs,
  duplicate-name clarity, and each platform's text-entry limitations.
  - [x] Save and restore an eligible character's chosen name in Godot, keep the
    authored and translated defaults separate, validate portable UTF-8 input,
    and fail closed on invalid or unauthorized save data.
  - [x] Apply chosen names to exact Godot battle units and explicit dialogue or
    objective member tokens, and warn clearly about duplicate company names
    without forbidding a deliberate duplicate.
  - [x] Reconnect controller-driven player name entry to the new Pyrite/Tiny3D
    and Mipsync players, with an explicit 18-glyph shared-console limit,
    authored-default reset, Cancel-without-writing, fixed-name exclusion, and
    no repeated prompt when a save is continued. Both players store the name in
    the portable campaign state rather than renderer-only data. The N64 ROM
    cross-build exercises the sole Pyrite player; the PS1 emulator probe enters
    a name on a real campaign disc, reboots over the same memory card, restores
    it, and proves that Continue does not repeat the prompt.
  - [x] Apply the chosen literal to explicit member tokens on both compact
    console players after localization. Nintendo 64 uses it in dialogue,
    objectives, and its deployment roster; PlayStation resolves the same token
    from generated stable member identities. Unknown, empty, or malformed
    tokens remain visible. The PS1 campaign probe enters `A`, renders
    `Hold, A.`, then proves the saved name survives reboot.

## Cinematic battle presentation

The Nintendo 64, PlayStation, and Godot players now consume real hit and miss
events in terrain-derived close views. Damage comes from the
simulation, and a legal counter-attack arrives as the next authoritative event
with the roles reversed. Further art, animation and presentation work is scheduled in [0.6](#06).

- [x] Add the first optional Godot close-up: frontal attacker and defender,
  terrain-derived backdrop, reported damage or miss, authoritative counter and
  defeat order, board-only fallback, persisted on/off and reduced-motion
  settings, hold-to-fast-forward, and skip.
- [x] Hand the Godot close-up smoothly from the real board to the focused
  attacker/target stage and back to the authoritative settled board, with a
  calm crossfade under Reduced motion.
- [x] Make the preference a portable game setting authors can choose, while
  retaining the local player override because the view adds meaningful time to
  every exchange. Older games default to enabled, while an explicit local or
  command-line player choice remains final.
- [x] Cover multi-target abilities, special results, and rapid queued combat.
  Area attacks keep their initiating character planted while targets rotate
  through the other stage slot; restoration, defeat, endurance and item drops
  use authoritative event results; queued exchanges use a shorter but complete
  board handoff. The close view is localized in English, Spanish and Brazilian
  Portuguese.
- [x] Reuse the same data-driven backdrop pools for in-game conversations.
  A conversation on a map should derive a calm composition from the speakers'
  locations and nearby terrain; an author can choose an explicit backdrop for
  an off-map scene. Reserve clear areas for portraits, choices, and dialogue,
  keep one variant stable for the scene, and fall back cleanly when a platform
  does not have that backdrop pack. Godot now plays native stage-opening, Talk
  and character-fall moments over the board, anchors them to the exact authored
  placement, and shares the same forest, orchard, watch, village and castle
  pools with combat.
  Unsupported scenes retain the existing readable wash until more art pools
  are authored.

## Implemented PlayStation graphics foundation

The remaining visual and performance tasks are scheduled in [0.6](#06).

- [x] Add indexed textures and a shared stage palette, restore 64×64 compass
  poses, and page walking frames through shared VRAM slots.
- [x] Increase native terrain density and add material textures to existing
  forms, grouping triangle pairs by material.
- [x] Use 4-bit palettes for terrain materials while preserving 8-bit units.
- [x] Reuse compatible Godot panoramas for console close-combat backdrops.

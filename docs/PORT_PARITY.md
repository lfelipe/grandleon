# Port parity review

This checklist covers the release players for PC and Android (Godot), Nintendo 64 (Pyrite), and PlayStation (Mipsync). The optional terminal and SDL developer frontends are documented separately.

## Capabilities

| Area | Godot PC and Android | Nintendo 64 | PlayStation |
| --- | --- | --- | --- |
| Combat and campaign | Shared rules, tactical AI, authored objectives, battle moments, branching outcomes, retries, shops, persistent company management, and English, Spanish, and Brazilian Portuguese | Same core; campaign packaged into a cartridge | Same core; campaign packaged into staged disc executables |
| Input and local co-op | Keyboard, mouse, gamepad, or touch as supported by the device; two seats | Two controllers, separate cursors and unit ownership | Two controllers, separate cursors and unit ownership |
| Network play | Host-authoritative LAN between PC and Android; host keeps the campaign | Local co-op | Local co-op |
| Save media | Manual checkpoint slots and active-battle recovery on the host | Separate 1P and 2P campaign checkpoints in SRAM, plus settings | One campaign checkpoint and settings on memory card |
| Campaign library and authoring | Download and import playable campaigns; edit and transfer projects; build console images on supported PC distributions | Play the campaign selected during export | Play the campaign selected during export |
| Rendering and audio | Layered terrain and conversation art, full-screen 3D or compact board renderer | Base-memory 3D board and resident or on-demand indexed sprites | 2 MiB main RAM with VRAM-packed textures, fixed-function 3D, and CD audio |

Touch gestures, LAN, creator tools, platform storage limits, and console asset and map export limits are platform capabilities. The issues below are differences in how the same content or player action behaves.

Godot supports deliberate restorative use at full HP and previews the spent item. The console menus keep the existing guard against spending a restorative at full HP.

## Audit and acceptance checks

| ID | Finding | Status and acceptance check |
| --- | --- | --- |
| 01 | Desktop clicks could select the ground behind a tall figure that Android could pick. | Fixed. Check a projected figure and ground placement for movement and ability centers. |
| 02 | Godot's next/previous shortcuts could drop the active attacker or speaker. | Fixed. Cycle through visible legal attack and talk targets while keeping the same actor and weapon. |
| 03 | Godot and N64 discarded terrain-weighted route cost in the UI. | Fixed. Compare route length and cost across terrain, including on the touch confirmation control. A LAN guest receives the host's exact calculation. |
| 04 | Godot and N64 lacked splash footprints while aiming an area ability. | Fixed. Aim at an empty center, see the footprint and affected units, and keep hidden cells concealed. |
| 05 | Godot's two inventory flows omitted item results. | Fixed. Preview the effect and remaining copies in both menus, including on a LAN guest. Deliberate use at full HP remains available. |
| 06 | Godot board HP jumped directly to the post-hit value. | Fixed. Check a second hit, a heal, and immediate settling under reduced motion. |
| 07 | N64 Continue could halt on a failed read. | Fixed. Refuse a corrupt slot, return to a usable save selection, and keep its contents. |
| 08 | N64 settings could halt on a failed SRAM write. | Fixed. Keep the new in-session value and offer a retry. |
| 09 | Failed SRAM writes could trap N64 battle entry or aftermath. | Fixed. Retry only the failed write and confirm that a resumed checkpoint contains one copy of each reward. |
| 10 | N64 guessed dialogue speakers' portraits from names and animated portraits with reduced motion enabled. | Fixed. Check the cast portrait with an alias and verify stationary portraits in reduced motion. |
| 11 | N64 presented campaign defeat with victory audio. | Fixed. Check that a committed defeat plays the defeat track and omits the victory cue. |
| 12 | N64 and PS1 ignored the package's default for combat close-ups. | Fixed. Check fresh storage, an explicit choice in an older save, and a save of unrelated settings. |
| 13 | PS1 lacked skip and fast-forward for combat close-ups. | Fixed. Compare normal, accelerated, and skipped presentations for the same outcome and restored tactical view. |
| 14 | PS1 previewed only four units and displayed one impact from a multi-target ability. | Fixed. Aim at an empty center with several units in range and check the previews, individual impacts, and final HP. |
| 15 | N64 and PS1 ignored the authored conversation backdrop. | Fixed. Check a console-sized image from a compatible art pack, the authored color fallback, and return to the board. |
| 16 | Dense console scenes can miss the 30 FPS target. | **Open.** Three Courts passes the memory and packet checks in both player modes. The current PS1 Twin Gate export reaches 28.85 FPS solo and 28.19 FPS in co-op in PCSX-Redux, and 25.59 and 25.43 FPS in SwanStation. On 4 MiB ares, a diagnostic Twin Gate ROM held two retraces across all 240 settled intervals after terrain culling. Original-hardware timing is pending on both consoles. [PlayStation export](COMPONENT_BACKLOG.md#playstation-texture-coordinate-saturation) · [Nintendo 64 trial](COMPONENT_BACKLOG.md#study-03-command-block-trial) |
| 17 | Simultaneous direction presses moved only the second cursor on the published PS1 disc. | Fixed in current source. The rebuilt PS1 player moved both cursors in one update on the deployment and battle boards. The published N64 ROM passed the battle check in 4 MiB ares, and a separate fixture passed in deployment. [Controller replays](COMPONENT_BACKLOG.md#controller-reconnection-verification) |

## Verification

- The published Linux and Windows downloads passed Creator export and standalone play. The published Android APK preserved a two-player save through upgrade in both an x86-64 emulator and a 16 KiB ARM64 guest. Both recovered the updated journal after a touch command and cold launch. [Desktop downloads](COMPONENT_BACKLOG.md#current-source-desktop-download-readback) · [Android download](COMPONENT_BACKLOG.md#current-source-android-download)
- Steel and Cedar reached both endings in both player modes on both console emulators. The published PlayStation disc repeated all four routes. The published Nintendo 64 ROM repeated the main and detour finales in both modes in 4 MiB ares. Both releases cold-resumed all four endings. The published Market Ford images recovered complete purchase checkpoints and preserved sampled interrupted writes. [Campaign replays](COMPONENT_BACKLOG.md#steel-and-cedar-controller-replays) · [Final field kit](COMPONENT_BACKLOG.md#field-kit-and-release-downloads-after-the-scalar-projection-patch) · [Console save trials](COMPONENT_BACKLOG.md#published-market-ford-interruption-checks)
- Original-console and physical Android checks remain open. [Physical-device acceptance](../release/0.6.0/README.md#physical-device-acceptance)

See the [Nintendo 64 release audit](../platform/nintendo64/pyrite/PARITY.md) and the [console renderer guide](CONSOLE_RENDERER.md) for platform budgets and performance probes.

## Graphics follow-up

The graphics rounds below record the measurements from each round. Current performance and acceptance are tracked in the component backlog. [Current priorities](COMPONENT_BACKLOG.md#current-priorities)

| ID | Scope | Improvement |
| --- | --- | --- |
| G1 | Godot · Major | Mark each movement segment that enters a visible threat tile. The route updates with the threat overlay in both board renderers. |
| G2 | N64 · Major | Bake directional contact lighting from visible scenery and terrain relief into the board's existing vertices. |
| G3 | PS1 · Major | Refine terrain and combat backdrop palettes in the console's native RGB555 color space to retain more distinct shades. |
| G4 | Godot | Keep coincident co-op cursors legible with separate outlines and one or two seat marks. |
| G5 | Godot | Show ownership and spent turns by shape on pixel-board health bars. |
| G6 | N64 | Shade shallow river banks differently from the center of the channel. |
| G7 | N64 | Keep the grain on cliff faces consistent across texture-atlas seams. |
| G8 | PS1 | Mark health quarters on the extended close-up fighter bars. |
| G9 | PS1 | Keep visible portions of selection and target brackets when a figure approaches the edge of the viewport. |
| G10 | All release players | Light the authored night camp with a cool forest palette and a warm clearing. Godot applies the lighting to the layers and the consoles bake it into their indexed story plates. |

The Godot river-crossing regression passed in both board renderers. The night-camp treatment was captured in Godot and both console emulators.

The N64 lighting build completed the same 243-command Steel and Cedar route in 4 MiB with an identical final simulation hash. Twin Gate's settled frame interval stayed near 40 ms. PlayStation's Bell Orchard backdrop gained 67 distinct RGB555 colors. All seven Steel and Cedar stages passed the disc and memory checks, and Three Courts retained 1,724 bytes of retail RAM headroom.

## Room reveals, scrolling, and combat effects

| ID | Scope | Improvement |
| --- | --- | --- |
| G11 | Godot · Major | Reveal concealed rooms outward from the entering ally in both board renderers. |
| G12 | N64 · Major | Batch terrain and scenery draws and cull offscreen tree groups. |
| G13 | PS1 · Major | Shift the close-up camera toward the primary hit and counterattack, with fixed framing under reduced motion. |
| G14 | Godot | Settle explored rooms immediately with reduced motion. |
| G15 | Godot | Draw modular slate roofs per room in the pixel renderer and leave open courtyards visible. |
| G16 | N64 | Follow terrain height with movement ribbons and show the final direction with an arrowhead. |
| G17 | N64 | Give restorative and offensive ability footprints distinct colors and edge marks. |
| G18 | PS1 | Give magical projectiles a directional trail. |
| G19 | PS1 | Make a missed attack read as an evade, with restrained motion in accessibility mode. |
| G20 | All release players | Expose more story artwork while keeping a dark reading surface. Godot follows the dialogue panel when it resizes. The consoles use a lower panel for illustrated dialogue, and long PlayStation pages use a full-height panel. |

The Godot castle tests covered both renderers and player counts in Three Courts, plus Twin Gate's legacy keep and recovered rooms. Native captures verified the story framing in all three renderers, including a localized PlayStation page long enough to require a continuation.

The PlayStation camera trace captured the primary shot, the mirrored counterattack and the return to center. Reduced motion kept the lens at 45° throughout. Both Bell Orchard runs ended with the same board hash, and Three Courts passed with byte-identical room and scroll checkpoints and 1,724 bytes of retail RAM headroom. The experimental floor-page cull left horizontal scrolling slower, so it was removed. The final build measured 20.4 FPS horizontally and 23.8 FPS vertically in Three Courts.

The final 4 MiB N64 run completed all five Steel and Cedar battles with the same command counts and final simulation hash. Settled frame intervals on stage 6 dropped from 37.8 ms to 33.4 ms. Twin Gate's overall sample dropped from 37.7 ms to 34.9 ms and its settled sample from 40.1 ms to 38.5 ms. Twin Gate retained 188,736 free heap bytes at load.

## Close-up readability, map orientation, and story skies

| ID | Scope | Improvement |
| --- | --- | --- |
| G21 | Godot · Major | Give close-up fighters HP meters that update on each hit, heal, and counterattack. |
| G22 | N64 · Major | Show the live formation and active cursor on a map while scouting deployment. |
| G23 | PS1 · Major | Give the opening sweep a north-up overview of terrain, covered rooms, and starting positions. |
| G24 | Godot | Draw distinct impact shapes for blade, bow, heavy, and arcane attacks. |
| G25 | Godot | Fit fighters and contact shadows to the close-up stage. Fade the shadow with a defeated fighter. |
| G26 | N64 | Show dust skids under close-up melee lunges and dodges. |
| G27 | N64 | Put quarter-health marks on close-up fighter gauges. |
| G28 | PS1 | Give the visible discovery glint a dark outline for contrast. |
| G29 | PS1 | Use distinct targeting marks for healing and offensive actions. |
| G30 | All release players | Draw a fixed night sky for authored star-field scenes and use the existing compact story panels to leave the sky visible. |

Godot's cinematic tests cover per-strike HP timing and the four impact styles. An N64 emulator probe used controller input to enter scouting, move the cursor, return to placement, and rearrange a unit. The PS1 framebuffer probe checked terrain, both start markers, and the cover for all 170 concealed cells in the 32×24 Three Courts castle. The castle retains its baked ground and fits retail RAM with 276 bytes free.

The same authored star-field scene was captured in Godot and on both console emulators. The unobscured stars line up across all three players.

Steel and Cedar finished its five-battle emulator route on a 4 MiB N64 with an unchanged final simulation hash. The PS1 disc verifier matched all seven stage executables, and each stage fit its retail RAM and VRAM budgets.

## Dialogue paging, attack reach, and combat poses

| ID | Scope | Improvement |
| --- | --- | --- |
| G31 | Godot · Major | Break long dialogue into pages that fit the current panel and text size. Read the remaining pages before advancing the conversation. |
| G32 | N64 · Major | Draw the equipped weapon's reach while aiming, including the inner gap for weapons with a minimum range. |
| G33 | PS1 · Major | Align fighter scale and anchors across idle, attack, and hurt frames in combat close-ups. |
| G34 | Godot | Give the text the portrait's space on lines without a portrait. |
| G35 | Godot | Align battle rewards into character, experience, and level rows. Distinguish level-ups visually. |
| G36 | N64 | Mark enemies that can counter the currently aimed attack. |
| G37 | N64 | Give dropped weapons and items different silhouettes on the board. |
| G38 | PS1 | Give wooden bridge decks consistent grain and plank shading. |
| G39 | PS1 | Make the dropped equipment chest's lid, body, and latch readable at board scale. |
| G40 | All release players | Keep authored discovery cues steady and outlined under reduced motion. Expose the saved preference in N64 battle settings. |

Godot's narrow-panel tests covered keyboard and touch confirmation, both player counts, and a 14-character reward table. The N64 controller probe showed sword reach and the counter indicator on an adjacent enemy, the bow's inner gap against that same enemy, and both loot silhouettes on a shared tile. Steel and Cedar completed all five battles on a 4 MiB N64 emulator with the same final simulation hash. Twin Gate retained 175,032 bytes of board heap at load and averaged 38.4 ms per settled frame.

PS1 Bell Orchard passed the native combat, camera, and audio checks at 29.91 FPS. Three Courts retains its baked ground and fits retail RAM with 244 bytes free. Its covered, entered, and far-corner framebuffer checks matched the preceding build. The two-stage inventory probe captured the new chest and bridge, and all seven Steel and Cedar stage executables passed disc verification and the retail RAM and VRAM checks.

Framebuffer checks verified steady discovery cues in desktop Godot and both console emulators. The N64 controller run enabled reduced motion from the battle menu and verified it stayed enabled after reboot.

## Objective markers, terrain details, and the open sea

| ID | Scope | Improvement |
| --- | --- | --- |
| G41 | Godot · Major | Show flags on objective exits, shields on protect targets, and reticles on defeat targets in both board views. Honor concealed terrain and units. |
| G42 | N64 · Major | Give forest undergrowth, river reeds, and field grass distinct silhouettes within the existing vertex budget. |
| G43 | PS1 · Major | Keep the scale and direction of castle masonry consistent between detailed and scrolling views. |
| G44 | Godot | Draw separate ground silhouettes for weapons and items, including stacks that share a tile. |
| G45 | Godot | Project loot badges onto the ground so they leave room for unit health and combat feedback. |
| G46 | N64 | Give sand dunes a long slope and a short slip face. |
| G47 | N64 | Keep a critical-health marker visible under reduced motion. |
| G48 | PS1 | Match the route endpoint arrow to the active player's cursor color. |
| G49 | PS1 | Vary river ripples across the existing water texture swatches. |
| G50 | All release players | Show an illustrated horizon and waves in authored open-sea story scenes. |

Godot's native entry-area and inventory tests covered both board views, solo and co-op objectives, concealed terrain, and a mixed equipment pile. N64 comparisons isolated the three vegetation silhouettes and dunes. A real combat exchange verified that the critical-health markers stay visible with reduced motion enabled. Allocating the terrain forms per map let the combined Steel and Cedar ROM complete all five battles on 4 MiB. The stage that previously ran out of memory had 94,648 bytes free at load, while Twin Gate had 200,120 bytes free and averaged 38.2 ms per settled frame.

The PS1 castle exporter kept the previous geometry totals. The larger Three Courts fixture passed room reveal and both scroll axes with 244 bytes of retail RAM headroom. Two-player route captures checked the gold and cyan endpoint arrows. A matched river replay isolated the changed pixels to the river and passed all 25 controller steps. All seven Steel and Cedar stage executables passed the final disc and retail memory checks.

The open-sea source image is generated by [the backdrop tool](../tools/placeholder_art/generate-open-sea.py). Desktop Godot and both console emulators showed the same horizon above the reading panel. The PS1 probe also advanced all three localized story lines and confirmed their portraits.

## 0.7 visual, combat VFX, and title-screen parity

| Area | Godot PC and Android | Nintendo 64 | PlayStation |
| --- | --- | --- | --- |
| Title screen & branding | Live-rendered panorama, heraldic emblem, display typography, palette-themed framing, title track, and footer credit line; editable with 16:9 / 4:3 preview in **Game Settings** | Build-time `256×64` CI4 metallic-beveled wordmark + emblem, optional scenic backdrop, dimmed sub-screen continuity, title track, and footer credit line | Boot-stage `256×64` 4bpp beveled wordmark (two UV-safe `128×64` halves), drifting `ABR=1` embers, palette-themed menu, dimmed sub-screen continuity, and full-width credit line |
| Terrain & lighting | Beer-Lambert water with Fresnel reflection, dual foam, and caustics; triplanar stratified cliffs; baked contact AO; cloud shadows; 9-tap disc-bokeh tilt-shift; emissive cottage windows; **Low / Medium / High** `RenderQuality` shader tier gating for mobile GPUs | Hardware `DITHER_SQUARE_SQUARE` on 3D & gradients, directional left/right sprite rim shading, warm cottage glow, and automatic 8 MiB Expansion Pak sky-rim fill light | Baked floor AO tint under structures/walls, 2-band `s_water_clut` wave cycling, `160×120` story plates, raised Gouraud polygon budget, and warm cottage windows |
| On-board & close-up combat VFX | Sequenced counterattack beat, elemental spell visuals (fire/frost/lightning/wind/holy/arcane), 3D additive energy pillars, defender dodge sidestep, shader ember KO dissolve, camera punch + hit-stop, and launch/impact-staggered SFX | Expanded `64×64` I8 `combat_vfx.sprite` (slash, starburst, arrow, rune ring, feathered beam) with wrap-free `RDPQ_BLENDER_MULTIPLY`, cast rune rings, parabolic arrows, lethal ember burst + 4-tick hit-stop, and launch/impact SFX sync | `64×64` 4bpp STP `0x8000` additive `combat_vfx_atlas`, `ABR=1` hit/heal flash, canonical elemental classification, parabolic arrows, cast rune rings, feathered pillars, gold-trimmed close-combat letterbox bars, and 3–4 tick hit-stop |

# Playing on Nintendo 64 and PlayStation

The bundled **Steel and Cedar** campaign uses the same maps, units and rules
on PC, Android, Nintendo 64 and PlayStation. The console builds play locally
with one or two controllers.

## Start a game

- **Nintendo 64**. Open the `.z64` ROM in a compatible emulator, FPGA system
  or flash cartridge. The game uses SRAM saves.
- **PlayStation**. Keep the `.bin` and `.cue` together and open the `.cue` in a
  compatible emulator or FPGA system. Use a memory card to save. The disc
  image has no Sony licence sector and needs compatible hardware.

Choose **New Game**, then **1 Player** or **2 Players** if the campaign offers
both. A formation screen appears when a battle needs a deployment choice.
**Help** on the title screen shows the controls.

## Controls and settings

| Action | Nintendo 64 | PlayStation |
| --- | --- | --- |
| Move the cursor | D-pad or left stick | D-pad or left stick |
| Confirm | A | Cross |
| Go back | B | Circle |
| Pin or clear enemy threat | R | R1 |
| Speed up a battle close-up | Hold R | Hold R1 |
| Skip a battle close-up | B | Circle |
| Open the game menu | Start | Start |

Select a unit to see its movement range. Attack highlights legal enemies and
shows health, damage, hit chance and possible counterattacks before you commit.
Move the cursor over a visible enemy to see its threat range in coral. Pin the
range with the right shoulder button to keep it visible while planning a move.
Press that button over the same enemy or an empty tile to clear it. With no
ally selected, Confirm also pins the enemy under the cursor.

In initiative battles, **Next** at the bottom of the board shows up to three
upcoming characters that you can see.

During deployment, press **R** on Nintendo 64 or **R1** on PlayStation to
scout the board and check visible units. Press it again to return to your
formation. If the campaign offers **Retry battle**, use Confirm to vote
after a defeat. Both controllers must confirm in 2p.

Confirm skips the opening stage sweep. The campaign supplies the initial
**Battle Close-ups** setting. Toggle it and adjust
**Music** and **Sound Effects** independently in **Settings**. You can enable
the FPS counter from the in-game menu. In the 0.6 preview, **Board Zoom** changes your view of the battlefield. PlayStation uses the normal framing on maps where the wider view would exceed its drawing budget.

Games that include translations offer **Language** in Settings. **Steel and
Cedar** ships with English, Spanish and Brazilian Portuguese. When a campaign
lets you name a character, the controller keyboard accepts up to 18 visible
characters. **Start** saves, **Default** restores the authored name, and
**C-Up** on Nintendo 64 or **Triangle** on PlayStation keeps the current name.

## Export your campaign

In the desktop editor, open **Finish & Export**. Install the optional builder
for each console you want to target. Nintendo 64 produces a `.z64` ROM.
PlayStation produces a `.bin` and matching `.cue`.

- [Set up the optional console builders](SETUP.md#console-builds)
- [See the map and hardware limits while creating a game](CAMPAIGN_DESIGN.md#console-map-limits)

Nintendo 64 uses Pyrite/Tiny3D. PlayStation uses Mipsync. Both use art adapted
from the Godot player and target 30 FPS. When you export, your authored **Title
Screen & Branding** settings (game name, subtitle, emblem, typography, palette,
backdrop, title music, and footer credit line) are rasterized automatically into
a beveled console title logo (`256×64` CI4 on N64, `256×64` 4bpp on PS1) so
renaming a project or starting a new game updates the console main menu with no
manual image conversion.

Nintendo 64 runs on a standard 4 MiB console and automatically enables an extra
sky-rim light and denser ambient particles when an 8 MiB Expansion Pak is
detected. PlayStation can still scroll slowly on large boards, particularly
around dense castle scenery. Test on your intended hardware before sharing a
campaign.

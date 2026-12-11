# Play Grandleon

[Download the release](https://github.com/lfelipe/grandleon/releases) and
extract the archive for your system: run `launch-pc.sh` on Linux, `launch-pc.cmd` on Windows, or install the Android APK. Console releases also include **Steel and Cedar** for Nintendo 64 (`.z64`) and PlayStation (`.bin`/`.cue`).

## Play your first turn

Choose **Steel and Cedar** on the home screen, choose **1 Player**, and select
a language when prompted. After the opening scene, find Rowan and Tomas
beside the orchard road. Confirm or tap to skip the opening camera sweep.

1. Select Rowan to see the tiles he can reach. On PC, Android and Nintendo 64,
   the outline shows the edge of the whole reachable area. Choose a highlighted
   tile beside an enemy to move there.
2. Choose **Attack** or the name of a weapon from the actions. Select an enemy
   and read the forecast. It shows the hit chance, damage and possible
   counterattack. On PC and Android, hatched sections of the health bars show
   how much health each unit could lose. Confirm to commit. Choose **Wait** to
   finish without attacking. If a unit knows several abilities, choose the
   one you want by name, then choose a highlighted target.
3. Select your next hero. Use the game menu when you want to change the
   language, adjust sound or turn off **Battle Close-ups**.

| Action | PC keyboard | Default controller |
| --- | --- | --- |
| Move the cursor | Arrow keys or WASD | D-pad or left stick |
| Confirm | Enter or Space | A |
| Cancel | Escape | B |
| Cycle allies or legal attack and talk targets | Q / E | Left / right shoulder |
| Open the menu | Escape with no unit selected | Start |

On Android, tap a unit or tile, then use its on-screen actions. Drag the board
to pan and pinch to zoom. Console button layouts are in the [Nintendo 64 and PlayStation guide](CONSOLE_RENDERER.md).
See the [port parity review](PORT_PARITY.md) for comparison and verification across release players.

When a battle opens with a formation choice, choose **Scout** to inspect
terrain and visible units. Choose **Back to deployment** to resume placing
the army. On keyboard, **V** switches between the two views. On controller,
use the same button that opens a unit's actions.

If the creator enabled **Retry battle**, you can try a defeat again from
the opening formation or continue along the campaign's defeat route. Both
players must confirm a co-op retry.

In initiative battles, **Next** shows up to three upcoming characters.
Only characters you can see are listed.

On PC and Android, put the cursor on a visible enemy to see the tiles they
threaten. Choose **Pin threat** on their card to keep the range visible while
planning an ally's move. With a controller, confirm on the enemy while no ally
is selected. On keyboard, press **T** to pin the enemy under the cursor or
clear the current pin. On touch, tap an enemy with no ally selected to inspect
them, then tap again to pin or unpin their range.

### Loot, hidden glints, packs and shops

- **Hidden map glints**: Some battlefields hide secret gear or story dispatches on a glinting tile (or an unmarked tile). End an ally's move on that tile to uncover it; discoveries can unlock optional detour battles or bonus endings.
- **Battlefield drops & personal packs**: Defeated enemies can drop gold (added to your campaign wallet) or equipment shown on the ground as a chest or weapon silhouette. Move onto the tile to collect it, or swap items if a hero's pack is full. Heroes carrying multiple weapons can choose which weapon to attack with right from their action menu, and campaigns that track weapon durability show remaining uses in the attack forecast and pack screen.
- **Pre-battle shops**: When a stage opens a shop, spend your campaign gold on weapons and supplies before deploying. In co-op, both players shop from the shared wallet and stock, then mark themselves ready.

![Bell Orchard on Android with large text and the Brazilian Portuguese end-turn button](screenshots/android/phone-battle.webp)

## Play with someone else

Choose **2 Players** on one system for local co-op. Each player has a cursor
and controls their own allies. In Steel and Cedar, Rowan and Tomas take one
route while Akari and Ren take another. On consoles, connect two controllers.

![The two-player Bell Orchard opening, with both companies and an extra guard on the lower road](screenshots/showcase/bell-coop.webp)

Two devices can also play co-op on the same network — including cross-platform **PC ↔ Android LAN play**. Choose
**Host on LAN** on one PC or Android device. On the second device choose
**Join a LAN game** and select the host. The host keeps the save, including
progress in the current battle.

## Keep playing

PC and Android automatically resume a local battle when you reopen a
campaign. Games that offer both 1P and 2P keep separate saves for each mode,
and manual save slots hold between-battle checkpoints. Nintendo 64 saves to SRAM
(and automatically enables its **8 MiB Expansion Pak Showcase** visuals when present),
and PlayStation uses a memory card.

Choose **Browse Campaigns** to download and install additional community games that work
offline, or choose **Open campaign file** to import a `.grandleon.game.zip` file shared
directly by a friend. For an update that needs a fresh save, you can keep
the installed version and continue your existing campaign.
[Campaign catalogue](https://github.com/lfelipe/grandleon-campaigns) · [Steel and Cedar battle guide, including optional paths](../games/steel_and_cedar/README.md)

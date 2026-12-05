# Play Grandleon

[Download the release](https://github.com/lfelipe/grandleon/releases) and
extract the archive for your system. For the published 0.5 Linux game, run
`launch-pc.sh`. The same release includes Steel and Cedar for Nintendo 64 and
PlayStation. Windows (`launch-pc.cmd`) and Android (APK) are part of the
[0.6 development preview](../release/0.6.0/README.md).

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

![Bell Orchard on Android with large text and the Brazilian Portuguese end-turn button](screenshots/android/phone-battle.webp)

## Play with someone else

Choose **2 Players** on one system for local co-op. Each player has a cursor
and controls their own allies. In Steel and Cedar, Rowan and Tomas take one
route while Akari and Ren take another. On consoles, connect two controllers.

![The two-player Bell Orchard opening, with both companies and an extra guard on the lower road](screenshots/showcase/bell-coop.webp)

In the **0.6 preview**, two devices can play on the same network. Choose
**Host on LAN** on one PC or Android device. On the second device choose
**Join a LAN game** and select the host. The host keeps the save, including
progress in the current battle.

## Keep playing

The 0.6 PC and Android player can resume a local battle when you reopen the
campaign. Games that offer both 1p and 2p keep separate saves for each mode.
Manual save slots hold between-battle checkpoints. In games played with an
earlier build that shared those slots, choose 1p to find the old checkpoints.
Nintendo 64 saves to SRAM, and PlayStation uses a memory card.

Choose **Browse Campaigns** in the 0.6 player to install another game. Installed
campaigns work offline. For an update that needs a fresh save, you can keep
the installed version and continue your existing campaign.
[Campaign catalogue](https://github.com/lfelipe/grandleon-campaigns) · [Steel and Cedar battle guide, including optional paths](../games/steel_and_cedar/README.md)

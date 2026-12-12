# Steel and Cedar

Steel and Cedar is Grandleon's built-in campaign. It follows two armies on
the road from an orchard to a fortified keep, with five main battles and two
optional detours.

A false treaty signal sends Commander Rowan Vale to stop the March and Cedar
from stumbling into war. The one-player campaign is Rowan's complete story,
with Tomas keeping his small company alive. In two-player mode, Akari Mori and
Ren Sato arrive with a separate Cedar army and story thread. They do not simply
become two more pieces in Rowan's army: the two companies begin on different
routes, face additional opposition, and must decide when to hold their own
front and when to rendezvous.

## The main route

| Battle | One player | Two players |
|---|---|---|
| **The Bell Orchard** (8×6) | Learn to move, fight and heal. The March Sergeant drops a sword that Tomas can use for a stronger adjacent attack, while his bell reaches two tiles. | Rowan and Tomas take the upper orchard road while Akari and Ren answer the signal on the lower road, with another enemy covering the gap. |
| **Cedar Deepwood** (14×9) | Rowan begins farther along the old track so the forest does not become a long empty walk. Ambushes guard clearings, rocks, and narrow paths. | The March starts on the northern trail and Cedar on the southern trail. Each army must win its route before meeting at the watch road. |
| **Cedar Watch** (16×12) | Keep Rowan standing for 12 rounds as waves come from the west, east and north. | Rowan holds the western court while Akari takes the eastern steps. Cedar's presence adds a southern front and more pressure on both roads. |
| **Gate Village** (18×12) | Find your way through the alleys and market to defeat Castellan Vere. Rowan has an advantage against Gate Shields, visible in the attack forecast. | The March takes the north gate and Cedar takes the south lane. Ren can break the south Gate Shield while Rowan takes the one by the market square. |
| **Twin Gate Keep** (20×14) | Spend your gold on limited supplies before opening the keep, where Lord Masatora drops his human disguise and commands an undead garrison. His Gatefall attack catches units next to its target. | Akari takes the lower court and Rowan takes the high approach. The companies cut through separate risen guards and crypt reserves before converging at the keep doors. |

The main battles after the tutorial are larger than one console view. Enemies are
placed as route guards, flank threats, ranged pressure, command posts, and wave
entry groups rather than one central blob. The same authored placements can
also give Rowan a closer solo start and a more separated two-player start
without creating a second copy of the character.

## Optional battles

- **Orchard Storehouse** opens if you stop on the glint beside the orchard
  bell. Look for the ledger in the walled yard before defeating the seal keeper.
- **Courier Ford** opens if you talk to the courier in Cedar Deepwood and ask
  him to show you the way. Get the witness to a signal post across either
  bridge. In 2p, Cedar can draw the archers away from the crossing.

Both detours rejoin the main story. The ledger and the witness each add a
scene to the ending. The end screen shows the battles you played,
the share of enemies defeated, allied falls, hidden finds, and conversations.

## What this demo showcases

Creators exploring `games/steel_and_cedar/source/project.json` can see live examples of:

- **Split 1P & 2P co-op authoring**: Separate formations, 2P-only forces/waves, and co-op story moments.
- **Two different detour triggers**: A **hidden map glint** (`Orchard Storehouse`) and an in-battle **talk conversation choice** (`Courier Ford`), plus hidden supply caches in mid/late battles.
- **All five objective types**: Rout (`Bell Orchard`, `Cedar Deepwood`), 12-round survival with timed waves (`Cedar Watch`), protect commander, defeat boss (`Gate Village`, `Twin Gate Keep`), and dual-bridge escort (`Courier Ford`).
- **RPG systems**: Role matchups against Gate Shields, guaranteed and random enemy drops, personal packs, pre-battle shops (`Cedar Deepwood` & `Twin Gate Keep`), AoE boss attacks (`Gatefall`), and a cutaway Stone Keep interior.
- **Mixed character styles in one campaign**: Medieval 1P company (Rowan & Tomas), **Nature** 2P woodland wardens (Lynx Archer Akari, River Otter Scout Ren, and Red Fox Witness Hana), Sengoku border raiders, and a full **Undead** finale at Twin Gate Keep after playful clues and slips across earlier battles.
- **Presentation & localization**: Illustrated story backdrops, custom title branding, end-of-campaign statistics, and complete English, Spanish, and Brazilian Portuguese catalogs.

A separate [castle study](prototypes/README.md) explores a 32×24 layout for
Twin Gate Keep with three hidden chambers and split co-op approaches.

## Environment direction

The campaign follows one road from orchard country through Cedar forest and
its old watch fort, then into Gate Village and the keep above it. See the
[map direction](MAP_DIRECTION.md) for each place's layout, scenery and solo/co-op
role.

The orchard has cultivated rows and a bell court. Deepwood follows a brook
around old groves. Watch has a ruined command court, and Village has staggered
houses, a market and a loading yard. The keep has connected fortifications
with separate approaches.

Both consoles use the Godot house and grove drawings, simplified branching
orchard trees, bell, watch details, village props and stone keep. The PS1 floor
continues across the whole map independently of its nearby scenery pages.
Nintendo 64 runs on a standard 4 MiB console and automatically enables its
**8 MiB Expansion Pak Showcase** (painted dialogue portraits, 16-bit RGBA16
backdrops, denser scenery, and extra sky-rim lighting) when detected. See
[console builds and controls](../../docs/EDITOR.md) for hardware details.

Twin Gate's connected 6×6 keep covers a playable chamber. Entering reveals that
room without moving the board or units; it stays open once explored.

## Playtesting and editing

All seven battles support 1P and 2P. Automated checks cover legal routes,
reinforcements, and both companies contributing to the main campaign.

Campaign revision `0.7.0` refreshes the story with livelier, all-ages humor, pairs Medieval 1P heroes with a **Nature** 2P woodland co-op company (Lynx, Otter, and Fox), and builds up to an Undead climax at Twin Gate Keep. Start a new playthrough to use them and collect statistics from the first battle.

Maintainers can regenerate the source and its overhead plans with:

```sh
python3 games/steel_and_cedar/generate_project.py
python3 games/steel_and_cedar/render_plans.py
```

Authored translations are retained. To check the real editing workflow:

```sh
platform/godot/scripts/smoke-steel-cedar-editor.sh
```

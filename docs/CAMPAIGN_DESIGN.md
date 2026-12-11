# Campaign design reference

Use these instructions when you want to change a campaign rule or add another way through a battle. To try the editor with a small, playable map first, follow [your first battle](CREATING_A_GAME.md).

## Heroes and equipment

Choose **Edit Heroes** in the Battle Guide to change a named hero’s kit, affinities or defeat rule.

Named heroes persist through the campaign. In **Weapons & Defeat**, choose
which weapon families each hero can use. A hero can have several affinities:
for example, sword and focus, even while taking a Mage role. Personal
weapon choices stay with that hero when their role changes. Choose a personal
starting kit independently; the first selected weapon starts in hand. Leaving
the personal kit empty starts the hero unarmed. Turn off a personal override
to use the existing role behavior.

The weapon summary shows what starts in hand and what else the hero carries.
If a starting weapon needs an affinity the hero lacks, the form names both
and explains what to change. Apply becomes available when the choices agree.
Creation and editing errors appear inside the open form, including on phones.

**If defeated** controls what happens when that hero falls:

- **Follow the game rule** follows the campaign's default.
- **Permanent death** removes the hero from later battles.
- **Withdraw and return** lets the hero fight again in a later battle.
- **Lose this battle and withdraw** makes this a required hero: their defeat
  loses the battle and follows its authored defeat route. The hero can return
  for another attempt.

Affinities control weapon use. The shared store can still hold weapons that
none of the current heroes can use. **Apply** keeps the character edit; save
the project before leaving. Test the full campaign to check losses and returns
across stages. Each creator preview starts fresh and leaves installed saves
alone.

Ordinary enemies can be placed from reusable archetypes; they do not need
their own hero or class definition. Open **Tune Role** to configure all 11 base
stats, Action Points, **movement traversal** (flying, water, or heights), and
**act after attacking (Canto)**. You can also add per-hero stat modifiers and
weapon range bonuses, or mark a hero as **player-nameable** so players can rename
them on PC, Android, or via the console controller keyboard. Open **Gear** to
author custom weapons (power, accuracy, minimum/maximum range bands), restorative
items, and custom physical or magical **AoE abilities** (`single`, `cross`, or
`diamond` areas).

New campaigns give each archetype five pack slots. A weapon or item copy uses
one slot, including the weapon in hand; gold uses none. **Hero Choices**
can give a named hero their own pack size, which stays with them when their
role changes. Existing projects keep their old inventory behavior until you
choose **Use Personal Packs in This Campaign**. Equipment found in battle stays
on the map until a character collects it. A full pack lets you leave it or
exchange an older item. Gold goes to the campaign wallet. *(Advanced campaign
files also support tracked weapon uses/durability, mid-battle map merchants, and
fog-of-war sight radius in the portable schema and runtime.)*

## Maps and formations

Open **Edit Terrain and Rooms** from the Battle Guide. **Brush**, **Fill** and **Rectangle** paint terrain across 18 terrain types;
**Undo** makes experimentation safe. Choose from **31 built-in landmarks** — including 7 style-themed house families, 12 thematic buildings (watchtowers, windmills, chapels, smithies, shrine gates, lighthouses, bunker turrets, and more), 5 biome 2×2 centerpieces, orchard/beacon/ruin pieces, and modular Stone Keep masonry ([full artwork library](ARTWORK.md)) — then click or tap the top-left tile.
The whole footprint is placed in one step. **Remove** clears the complete
landmark from any of its tiles. Castle doorways also place both tiles in one
step. **Interior Visibility** covers a room using two corners and reveals
nearby floor as characters explore it. Use **Deployment** to paint optional
pre-battle deployment zones and party size caps.

Open **Look** to choose a season. The terrain swatches preview how the ground
will look in that season.

In **More → Resize This Map**, type the width and height. New tiles use the
selected terrain. The preview shows what a smaller map would cut off,
including starting positions in the 2P formation.

Use **Place Heroes and Extras** to choose a **Roster Hero**, **Enemy** or
**Battle-only Ally**, then pick their starting tile. A battle-only ally uses
the archetype's starting gear and fights under a player's control. They
always take the field when present in that player mode, even if the battle
limits how many roster heroes can deploy. They leave with their pack when
the battle ends. Create a roster hero for a character you want to bring
back with their equipment and progress.

The roster picker shows when later heroes join. Their placements appear
after they've joined the campaign. Switch the **1P** and **2P** tabs above
the map to compare and edit each formation. Moving a unit in 2P keeps its
1P position.
If a 2P test needs an ally for the second player, use **Assign Player 2** in
the Battle Guide to open the correct formation. In **Battle Setup**, use
**2P-Only Units** to make a Player 2 ally or an enemy appear only in co-op.
Battle Setup also has reinforcements, AI stances (**Hold**, **Patrol** with up to 32 waypoints, and **Pursue**), and **Player Mode** (`1P`, `2P`, or `Choice`). For a repeating
wave, enter the first arrival round, the interval and the total number of
waves. The preview shows the schedule before you apply it.
**Pack & Drops**, beside an enemy archetype, sets its pack size and the gold,
weapon or item it leaves when defeated. The preview shows exact chances, and
the settings apply to every enemy using that archetype, including reinforcements.
Acquired equipment belongs to the character who obtains it. A full pack offers
a choice to leave equipment or exchange a carried copy; nothing is sent
automatically to shared supplies. During a test, select a hero again to open
their actions, then choose **Pack / Pick up**. Move onto dropped equipment to
collect it. After victory, **Continue** shows how many copies you would leave
behind; choose it when you have finished collecting.
Older campaigns that use shared supplies can still assign starting stock and
chapter rewards to individual heroes before battle, including on consoles.
When a hero can use several carried weapons, their actions list an attack for
each weapon by name. Choose one to see its targets and damage. Both weapons
stay in the pack; the choice applies to that attack.

## Weapons, levels and rewards

Use **Gear → Combat Design** to give a weapon family an edge over another.
Set how much damage and hit chance the edge adds, then preview an attacker
and defender. Changing the weapon used for an attack can change the matchup.
Use **Edit Heroes → Tune Role → Role Matchups** to base matchups on roles
instead. Each pair applies in both directions, and the attack forecast shows
its effect on the attack and counter. Campaigns use one approach at a time.

To give characters levels, open **Edit Heroes → Tune Role → Growth &
Rewards**. Set how much XP a hero needs per level and the chance each stat
will rise by one. In **Battle Setup → Opening Forces & Waves**, choose
an enemy and open **Growth & Rewards** to set its XP reward. The hero who
lands the finishing blow earns that XP. Set **XP for Healing an Ally** on
a healer’s role to reward restoring missing HP to another ally. The healer
can earn that reward once per turn, even when a spell heals several allies.
Open a whole-adventure playtest to see the new stats in the next battle.

Use **Tune Role → Starting Stats** to set a minimum and maximum and compare
another role alongside it. Players keep each hero’s roll throughout a
campaign. In **Personal Rules**, choose a hero’s starting level or use the
role’s exact stats plus any personal modifiers. The starting level applies
when the hero first joins, including late recruits.

Use **Opening Forces & Waves → Enemy Levels** to set a level for the battle’s
enemies. A specific enemy or recurring wave can override it. Set a separate
2P level when you want stronger opponents alongside the extra 2P units.
Enter 0 in an override to inherit the ordinary value. The preview shows
the resulting stats for each mode. Enemy levels use the role’s average
growth, rounded to whole points. Level 1 uses the role’s base stats.
Set growth chances in **Growth & Rewards** if higher levels should change
the role’s stats. Open **Starting Stats** from there to allow extra variation
above level 1. **Enemy Levels** then shows the resulting ranges.

## Win and loss conditions

Open **Edit Objective** from the Battle Guide. **This Battle** lists active
goals. **Reuse** lets you attach an existing one, and **Create** lets you
write a new rule. Battles can combine multiple goals (for either side), marked on
the board with flags, shields, and target reticles:

| Objective Kind | How it works |
| --- | --- |
| **Defeat all opponents** | Win by routing every enemy on the map. |
| **Defeat a target** | Win when a chosen boss or officer falls. |
| **Protect an ally** | Lose immediately if the protected character falls. |
| **Survive N rounds** | Hold out until the chosen round counter completes. |
| **Escort / Reach tiles** | Win when the chosen character reaches any of up to 16 marked exit tiles. |

### Escort a character to safety

In **Edit Objective → Create**, choose **Escort to a Safe Tile** and select
the character who must get there. Give the goal a name such as “Escape
through the north gate.” Choose **Paint exit area**, select up to 16 tiles
on the map, and choose **Use selected tiles**.

The party wins when that character reaches any marked tile. If they fall
first, the party loses. Give alternate exits their own named goals, then
use each goal's victory result to route to a different chapter or ending.
Test the exits from both starts if the campaign offers 1p and 2p.

### Revise and test a goal

In **This Battle**, select the rule and choose **Edit Goal**. **Apply to This
Battle** keeps the original rule in any other battle where you reused it.
Choose **Test 1P** or **Test 2P** in the guide, or **Test** in the map editor.
If several battles share a map, the editor asks which battle to test.

A direct battle test starts with the authored roster. Use **Play Adventure**
when you need earlier recruitment, upgrades or losses to affect the fight.

## Stages, story and routes

Once the first battle works, use **Add Next Battle**. Each stage can have its
own map, opponents, objectives, reinforcements and 1P/2P setup. If the current
battle has several outcomes, use **Continue On** to choose which route leads
through the new stage.

After a battle that awards XP, the player shows who earned it and any new
levels. Heroes bring those gains into later stages.

Use **Shop before battle** for an optional stop before a battle. Choose goods, gold prices
and stock limits; purchases go into the selected hero’s pack and respect its
size. In co-op, both players can shop for their own heroes, using shared gold
and stock. Each marks themselves ready before the battle starts. Leave the
shop disabled to go straight into play.

![Adding stages and connecting a campaign](screenshots/native-guide/04-build-the-campaign.gif)

Story scenes are optional. Add an opening, conversations, mid-campaign **recruits**, or an ending when
they help explain what happens. **Write Story** follows the selected battle;
choose a scene when several lead into it, or create one where none exists.
Pick from **13 built-in painted backdrops** and link speakers to unit types so their
painted portraits appear automatically. You can also attach an existing scene without changing the campaign's routes, or add **mid-battle story moments** (triggered when a battle opens, when a character talks, or when a character falls — including **2P-only co-op moments**).

### Give a conversation a choice

In **Map & Battle → Battle Setup**, use **Talk & Story Choices** to select
someone on the map. Open **Questions & Answers** and write the first
question. Each answer can end the conversation or open a follow-up question.

### Hide something on the map

In **Map & Battle → Battle Setup → Hidden Items**, select a tile and choose a
weapon or item from **Gear**. Leave the glint on to give players an occasional
hint, or turn it off for a pure secret tile. An ally has to finish a move on the tile to make the discovery. If their
pack is full, the item stays on that tile as a collectible ground drop to pick up or exchange.
Use **Move to Another Tile** to relocate a find and keep its routes intact.

### Trigger an event when an ally enters an area

In **Map & Battle → Battle Setup → Entry areas**, name an area and paint
its tiles. Choose an existing conversation, select one or more placements
to hold back as reinforcements, or do both. The first allied unit to end a
move in the area triggers the event. Reinforcements try to enter at their
authored placement. If a unit is already there, they take the nearest
available tile.

### Offer a battle retry

In **Game Settings**, enable **Offer a retry after a defeat**. Players can
retry from the formation they started the battle with or continue along the
authored defeat route. Each attempt starts with the same random state. In
co-op, both players confirm before a retry begins.

### Show end statistics

In **Game Settings**, turn on **Show end statistics when game is finished**
to display a summary after a completed campaign or a campaign-ending defeat.
Players see the battles they played, the percentage of enemies they defeated,
allied falls, hidden finds, and conversations. The setting starts off for
new games.

### Turn order, default rules and title screen branding

In **Game Settings**, you can also configure:

- **Turn Order**: Choose **Alternating**, **Side Blocks**, or **Initiative** as your campaign default (and override it per battle).
- **Default Character Loss & Battle Close-ups**: Set whether fallen heroes withdraw or suffer permanent death by default, and whether combat close-ups start on or off.
- **Title Screen & Branding**: Customize the title, subtitle, credit/URL line, emblem, typography, palette, scenic backdrop vista, and title track with a live PC 16:9 / Console 4:3 preview ([details](CREATING_A_GAME.md#customize-your-title-screen)).

### Plan a detour

Choose **New Event Detour** below the battle in **Campaign Outline**. Select
a final reply or hidden-item discovery, then choose where the stories meet
under **After the detour**. Choose **New Ending** to give the detour its own
ending. In **Campaign Outline**, use **Write Ending** beside any ending to
add its closing scene. To go straight to an existing stage, use the event
as a condition in the battle's **Outcomes**. Discovery counts even if the
player leaves the item behind.

The outline shows each event beside its detour and where it rejoins or ends.
Select that summary to edit the route. Use **Play Adventure** in the Godot
player to try both the main path and the detour. Hidden discoveries and
conversation choices work in Godot, Nintendo 64 and PlayStation exports.
On consoles, use the D-pad to choose a reply. Confirm to read more of a long
question or reply. Leaving the conversation before its final answer keeps
the unit's turn available.

Named speakers and battlefield moments can
reuse your characters. **Translations** lets you translate the game's copy
and names, including questions and answers, directly or through
gettext-compatible PO files. Pending text is
saved when moving between entries; **Discard Text Changes** restores the
last saved wording.

![Writing and previewing story scenes](screenshots/native-guide/03-write-the-story.gif)

Use **Play Adventure 1P/2P** in the guide to start from the opening scene and
check your story, new companions, and stage transitions together. **Test 1P/2P**
still starts only the selected battle. Both return to the same stage in the
guide and keep installed-game saves separate.

## Console map limits

In **Map & Battle**, open **Console limits** to see the map's size, its N64
terrain memory, and the terrain types shared by the campaign. The map and
resize preview warn when a layout exceeds a console size limit. PlayStation
exports measure the generated geometry and memory. You can keep editing,
saving and playing on PC when a console limit is exceeded.

PlayStation exports can simplify the ground while the camera moves on larger
castle maps. If a stage needs standard scrolling to stay within hardware
limits or keep moving water and bridges, **Finish & Export** names the stage
and suggests what you can adjust. The disc is still ready to play.

The PS1 disc has no Sony licence sector and needs a compatible test setup.
See [console controls and builders](CONSOLE_RENDERER.md).

## Keep projects safe

Export editable backups at useful milestones and keep copies outside the
application's project library. When an older project needs an update, opening
or importing it explains the changes before you choose **Update and continue**.
Cancel leaves the original intact. Updating keeps an exact recovery copy.

If a damaged project card offers **Recover a copy**, Grandleon creates a new
editable project from the previous save and copies the available project
assets. The damaged source and previous save remain in their original project.

Keep a campaign's identity stable when publishing an update. Change its
**Content Revision** when an update needs a fresh save.

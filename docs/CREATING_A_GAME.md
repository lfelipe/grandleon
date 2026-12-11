# Make your first battle

Make a small battle about protecting an orchard crossing. You will start with
a playable campaign, change where the fight takes place, then send someone a
copy they can play. These instructions follow the current Grandleon editor on PC and Android. If you downloaded the 0.5 Linux release, use its [versioned creator guide](https://github.com/lfelipe/grandleon/blob/v0.5.0/docs/CREATING_A_GAME.md).

## Start with a playable battle

1. From the home screen, choose **Create / Edit Games → New Campaign**. Name
   it *Orchard Watch* and choose **Create & Meet Your Heroes**.
2. The **Battle Guide** lists your heroes, map, forces and victory condition.
   Choose **Test 1P** now. Select an ally, choose a highlighted tile and try an
   attack when an enemy is in reach. This gives you a feel for the distance
   between the two sides.
3. Open the game menu and choose **Return to Campaign Editor**. Open **Edit Heroes** to give a
   starter hero a name. Keep the starting role and equipment for this fight,
   apply your change and save. Back in the guide, check the hero summary.

![The Battle Guide shows the heroes, terrain, forces, objective and test buttons together](screenshots/showcase/battle-guide.webp)

## Make the crossing yours

1. Open **Edit Terrain and Rooms**. With **Brush**, paint a short road leading
   to the crossing. Leave space on each side for a fighter to stand. Use
   **Undo** if you paint over the wrong tile.
2. Choose an orchard tree, bell, themed house, watchtower, shrine gate, or 2×2 biome centerpiece from **Landmarks**, then click or tap where you want it. The editor places the whole landmark. See [the built-in artwork library](ARTWORK.md) for all 31 landmarks. Save your map.
3. Open **Place Heroes and Extras** in the guide. On the **1P** tab, put a
   hero near the road and an enemy within a short march. Reuse archetypes
   for ordinary enemies and allies who fight in just this battle.
4. Open **Edit Objective** to read the starter's win condition. Return to the
   guide and choose **Test 1P**. See where the first fight happens. If the
   enemy takes too long to reach, move it closer and test again.

![An orchard crossing with a bell, painted terrain and two formation tabs in the map editor](screenshots/showcase/workshop.webp)

**Test 1P** starts the selected battle with its authored forces. **Play
Adventure 1P** starts at the opening scene and carries recruitment, equipment
and progress from battle to battle. Your playtests have their own saves.

## Give a second player a different opening

Use the **2P** tab in **Map & Battle** to place the second player's ally on a
different approach. The guide's **Assign Player 2** shortcut appears when an
ally needs an owner. Set an extra guard to **2P-only** in **Battle Setup** if
you want another enemy on that route. Run **Test 2P**, then switch back to
**1P** to check your original formation.

## Add the next scene or battle

Choose **Write Story** in the guide to give your fighters a reason to defend
the crossing. **Add Next Battle** lets them follow the survivors down the
road. Run **Play Adventure 1P** to see the opening and the transition between
stages together. For shops, hidden items, role growth, choices and branching
routes, use the [campaign design reference](CAMPAIGN_DESIGN.md).

## Customize your title screen

Open **Game Settings** from your project hub to give your game its own main menu under **Title Screen & Branding**:

- Set your **Game Title**, optional **Subtitle / Tagline**, and **Credit / Footer Line** (useful for studio credits or a demo URL).
- Pick from **8 illustrated emblems**, **4 typography styles** (classic serif, engraved gold, clean sci-fi, or brush & seal), **6 color palettes**, **10 scenic backdrop vistas** (spanning medieval, Sengoku, pirate, sci-fi, mythical, and undead settings), and **6 title music tracks**.
- Toggle the **Live Preview** between **PC 16:9** and **Console 4:3** to check framing before exporting.

Your choices carry automatically into standalone PC builds, Android playable packages, Nintendo 64 `.z64` ROMs (supporting both 4 MiB base consoles and the 8 MiB Expansion Pak Showcase), and PlayStation `.bin`/`.cue` discs.

## Share a playable game

Open **Finish & Export** and choose what your recipient needs.

| To share… | Choose |
| --- | --- |
| A game someone can open in Grandleon on PC or Android | **Playable Campaign** (`.grandleon.game.zip` + compiled `.gpk`) |
| A project a friend can edit, or a backup for yourself | **Editable Project** (`.grandleon.zip`) |
| A game that runs on a PC without the creator | The standalone PC target available in your desktop installation |
| A Nintendo 64 ROM or PlayStation disc image | The console target in the desktop editor, with its optional builder installed |
| A campaign players can install from **Browse Campaigns** | Publish your exported `.grandleon.game.zip` to a [campaign catalog](https://github.com/lfelipe/grandleon-campaigns) |

To open a playable campaign on PC or Android, choose **Open campaign file** and select the `.grandleon.game.zip` archive (or install it directly from **Browse Campaigns**).

Each playable export creates a new folder containing the campaign archive and
its matching compiled `.gpk` deterministic package. Earlier exports stay available when you publish
another version.

Keep editable backups outside the project library, especially before upgrading
the editor. You can reopen an editable archive from **Create / Edit Games**.
[Console requirements](CONSOLE_RENDERER.md) · [Project updates and recovery](CAMPAIGN_DESIGN.md#keep-projects-safe)

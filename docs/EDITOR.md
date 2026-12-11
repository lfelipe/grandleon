# Grandleon Editor Guide

Build a complete tactical RPG campaign on PC or Android without writing code — then play it solo, in couch co-op, over PC & Android LAN, or export it as a playable package, standalone PC build, Nintendo 64 `.z64` ROM, or PlayStation `.bin`/`.cue` disc.

![The map editor with terrain tools, landmarks, 1P/2P formations, and console budget counters](screenshots/showcase/workshop.webp)

---

## 1. Start Your First Battle

1. From the home screen, choose **Create / Edit Games → New Campaign**, name your project, and open the **Battle Guide**.
2. Click **Test 1P** immediately to feel distances, movement costs, and combat forecasts on the starter map.
3. Open **Edit Terrain and Rooms** to paint terrain and place landmarks, **Edit Heroes** to customize your cast, and **Write Story** to add scenes before or after the fight.
4. Use **Test 1P / Test 2P** to test the selected battle in isolation, or **Play Adventure 1P / 2P** to run the full campaign from its opening scene with recruitment, XP, gold, and story flags carried across chapters.

![The Battle Guide showing heroes, map, forces, objective, and test buttons](screenshots/showcase/battle-guide.webp)

---

## 2. Maps, Seasons & Built-in Landmarks

In **Edit Terrain and Rooms**, paint across **18 terrain types** with **Brush**, **Fill**, **Rectangle**, and **Undo**, and switch seasons (**Temperate**, **Autumn**, **Winter**, **Ashland**) under **Look & Feel**.

Stamp multi-tile **Landmarks** in one click with live footprint previews:

- **7 themed 2×2 house families (28 buildings)**: Four variants each for Medieval, Sengoku, Mythical, Sci-Fi, Nature, Undead, and Pirates.
- **12 thematic landmarks**: Watchtower, Windmill, Chapel, Lighthouse, Smithy, Shrine Gate, Crystal Obelisk, Bunker Turret, Harbor Tavern, Walled Garden, Village Well, and Abandoned Cart.
- **5 biome 2×2 centerpieces**: Ancient Grove (adapts across temperate oaks, winter pines, ashland spires, and bamboo shrines), Desert Oasis, Swamp Cypress, Pirate Shipwreck, and Sci-Fi Relay Array.
- **Tactical & fortress pieces**: Orchard trees and bell gate, signal beacons, watch ruins, town walls, and modular **Stone Keep** walls, doorways, floors, and dais tiles.
- **Cutaway interiors**: Use **Interior Visibility** to cover a room behind a stone roof; entering a doorway reveals the interior garrison automatically.
- **Deployment zones**: Paint optional pre-battle deployment areas and party capacity limits.

| Approaching a stone keep | Inside its revealed chamber |
| --- | --- |
| ![Stone keep exterior](screenshots/showcase/keep-exterior.webp) | ![Stone keep cutaway interior](screenshots/showcase/keep-interior.webp) |

---

## 3. Heroes, Classes, Gear & Balance

![Seven character themes and eight battlefield roles](screenshots/art-roster/readme-art-sampler.png)

- **Built-in character roster**: Mix and match **7 styles** (Medieval, Sengoku, Mythical, Sci-Fi, Nature, Undead, Pirates) × **8 roles** (Knight, Archer, Mage, Stormcaller, Healer, Commander, Rogue, Beast) × **2 figures** = **112 animated character sheets** with north/south directional movement, **112 painted dialogue portraits**, **8 heraldic role icons**, and **6 team colours** (Blue, Red, Green, Violet, Amber, Bone).
- **Custom classes (`Edit Heroes → Tune Role`)**: Configure all 11 stats, Action Points, **movement traversal** (flying, water, heights), and **act after attacking (Canto)**. Add per-hero stat modifiers, weapon range bonuses, personal weapon affinities, or mark heroes as **player-nameable**.
- **Custom gear & AoE abilities (`Gear`)**: Author weapons (power, accuracy, minimum/maximum range bands), restorative items, and physical or magical **AoE abilities** (`single`, `cross`, `diamond`).
- **Matchups, XP & growth**: Choose between a **weapon-family triangle** or **role matchups**, tune XP curves, healer XP, percentage stat growth rates, starting stat ranges, and per-battle enemy level scaling (with separate 2P enemy levels).
- **Personal packs & loot**: Heroes carry personal packs (default 5 slots, customizable per role or hero). Enemies can drop gold (shared campaign wallet) and equipment rendered on the ground until collected.
- **Per-hero stakes**: Set each hero's defeat rule individually or via the campaign default — **Withdraw and return**, **Permanent death**, or **Lose this battle and withdraw**.

---

## 4. Objectives, Branching Paths & Hidden Objects

Grandleon campaigns are full branching graphs, not just linear battle lists:

### Five Victory & Loss Objectives (`Edit Objective`)
Combine multiple objectives per battle (displayed on the board with flags, shields, and reticles):

| Objective | How it works |
| --- | --- |
| **Defeat all opponents** | Win by routing every enemy on the map. |
| **Defeat a target** | Win when a chosen boss or officer falls. |
| **Protect an ally** | Lose immediately if the protected character falls. |
| **Survive N rounds** | Hold out until the round counter completes. |
| **Escort / Reach tiles** | Win when a chosen character reaches any of up to 16 marked exit tiles. Author separate exit goals to branch into different chapters or endings. |

### Alternate Paths, Secrets & Dynamic Events
- **Hidden map objects & glints (`Battle Setup → Hidden Items`)**: Hide a weapon or item on any tile (with an optional map glint or completely unmarked). Ending a hero's move on that tile uncovers it and sets a story flag — even if their pack is full — which can unlock an optional detour battle or bonus epilogue scene.
- **In-battle conversations & choices (`Battle Setup → Talk & Story Choices`)**: Attach branching Q&A dialogues to any character on the map and route the campaign based on the player's answer.
- **Optional detours & multiple endings (`Campaign Outline → New Event Detour / New Ending`)**: Branch after a battle using conversation replies, hidden discoveries, or objective results; rejoin the main story later or branch to separate endings.
- **Entry-area ambushes (`Battle Setup → Entry areas`)**: Paint a zone that triggers a story conversation and/or holds back ambush reinforcements until an ally steps inside.
- **Reinforcements & AI stances**: Schedule single or repeating reinforcement waves (first round, interval, total waves) and set enemy stances to **Hold**, **Patrol** (up to 32 waypoints), or **Pursue**.
- **Pre-battle shops (`Shop before battle`)**: Configure gold prices and limited stock between battles, with shared-wallet co-op shopping and ready checks.
- **Story scenes & mid-battle moments (`Write Story`)**: Choose from **13 painted story backdrops** (Throne Hall, Night Camp, Deep Wood, Mountain Dusk, Open Sea, Star Field, Crypt, Tavern Hearth, Village Square, War Tent, Ancient Ruins, Desert Bazaar, Command Bridge) with automatic cast portraits, mid-campaign recruits, and mid-battle moments (battle open, talk, or unit defeat — including 2P-only beats).
- **Turn order, retries & stats (`Game Settings`)**: Pick **Alternating**, **Side Blocks**, or **Initiative** turn order (globally or per battle), toggle optional **Retry battle** on defeat, and enable **End-of-campaign statistics**.
- **Translations (`Translations`)**: Translate all game copy, names, and Q&A choices directly in the editor or via gettext `.po` files.

---

## 5. Two-Player Co-Op & LAN Authoring

- Set **Player Mode** to **1P**, **2P**, or **Choice** so players can play solo or together.
- Switch between the **1P** and **2P** formation tabs in the Map Editor to place heroes on different starting flanks without duplicating units.
- Mark extra allies, enemies, reinforcement waves, enemy levels, and story moments as **2P-only** so co-op feels designed for two armies rather than a scaled-up solo map.
- Every co-op campaign works automatically in **2-controller couch co-op** (PC, N64, PS1) and **PC & Android LAN co-op**.

---

## 6. Custom Title Screen & Branding

Open **Game Settings → Title Screen & Branding** to customize your game's main menu:

- Set your **Game Title**, **Subtitle / Tagline**, and **Credit / Footer Line** (e.g. studio name or website URL).
- Choose from **8 illustrated emblems**, **4 typography styles** (classic serif, engraved gold, clean sci-fi, brush & seal), **6 colour palettes**, **10 scenic backdrop vistas** (spanning medieval, Sengoku, pirate, sci-fi, mythical, and undead settings, or automatic stage selection), and **6 title music tracks**.
- Toggle the **Live Preview** between **PC 16:9** and **Console 4:3** before exporting. Your title branding is rasterized automatically into standalone PC builds, Nintendo 64 `.z64` ROMs, and PlayStation `.bin`/`.cue` discs.

---

## 7. Export & Share Anywhere

Open **Finish & Export** to package your campaign:

| Target | Output | Notes |
| --- | --- | --- |
| **Playable Campaign** | `.grandleon.game.zip` + `.gpk` | Open directly on PC or Android via **Open campaign file**, or publish to a [downloadable campaign catalog](https://github.com/lfelipe/grandleon-campaigns) for **Browse Campaigns**. |
| **Editable Project** | `.grandleon.zip` | Full editable backup or collaborator handoff. |
| **Standalone PC** | Self-contained desktop folder | Runs without the editor on Linux or Windows. |
| **Nintendo 64** | `.z64` ROM (optional desktop builder) | Single dual-mode ROM: runs on standard **4 MiB** hardware (SRAM saves, 2P co-op) and automatically enables the **8 MiB Expansion Pak Showcase** (84×84 painted hero portraits, 16-bit `RGBA16` backdrops, 480 trees / 960 terrain forms, pre-cached sprites, sky-rim lighting). |
| **PlayStation 1** | `.bin` + `.cue` disc (optional desktop builder) | Native 2 MiB staged disc image with CD audio, memory card saves, and 2-controller co-op. |

Check **Console limits** inside the Map Editor at any time to monitor map size, terrain memory, and console budgets (you can still exceed console limits if you are targeting PC and Android only).

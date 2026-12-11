<p align="center">
  <img src="tools/placeholder_art/gallery/logo.png" alt="Grandleon" width="220">
</p>

<h1 align="center">Grandleon</h1>

<p align="center">
  <strong>Make tactical RPG campaigns and play them on PC, Android, Nintendo 64, and PlayStation.</strong><br>
  Paint a battlefield, build your party, write the story, and test the fight right inside the editor — solo, couch co-op, or over LAN.
</p>

<p align="center">
  <a href="https://github.com/lfelipe/grandleon/releases">Download</a> ·
  <a href="docs/CREATING_A_GAME.md">Make your first battle</a> ·
  <a href="docs/PLAYING.md">How to play</a> ·
  <a href="docs/CONSOLE_RENDERER.md">N64 &amp; PS1 exports</a> ·
  <a href="docs/SETUP.md">Build from source</a>
</p>

<p align="center">
  <img src="docs/screenshots/showcase/bell-orchard.webp" alt="Rowan crosses Bell Orchard, trades blows with a swordsman in a close-up exchange, and returns to the tactical board" width="760">
</p>

<p align="center">
  <sub>Rowan crosses Bell Orchard, checks the damage and counter forecast, and trades blows beside the orchard bell.</sub>
</p>

---

## One Campaign, Four Platforms

Every campaign compiles into a single portable package driven by the same deterministic rules. Build it once on desktop or Android, share it with friends, or export a playable **Nintendo 64 cartridge image (`.z64`)** and **PlayStation disc image (`.bin`/`.cue`)** right from the desktop editor.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/gate-village-godot.webp" alt="Gate Village opening sweep on PC" width="100%"><br>
      <strong>PC (Linux &amp; Windows)</strong><br>
      <sub>Full visual editor, HD-2D diorama lighting, standalone game exports, and LAN co-op.</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/android/phone-battle.webp" alt="Bell Orchard with touch controls on Android" width="100%"><br>
      <strong>Android (Phones &amp; Tablets)</strong><br>
      <sub>Touch-adapted play and campaign editing, offline library, and cross-device LAN co-op with PC.</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/gate-village-n64.webp" alt="Gate Village running on Nintendo 64" width="100%"><br>
      <strong>Nintendo 64</strong><br>
      <sub>3D board and sprite close-ups built with Tiny3D/libdragon — automatic <strong>8 MiB Expansion Pak Showcase</strong> (painted dialogue portraits, 16-bit true-color backdrops, 2.5× scenery caps, sky-rim lighting) with full 4 MiB base console support.</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/gate-village-ps1.webp" alt="Gate Village running on PlayStation" width="100%"><br>
      <strong>PlayStation</strong><br>
      <sub>Native 2 MiB PlayStation disc image (<code>.bin</code>/<code>.cue</code>) with custom title branding, illustrated story plates, CD audio, memory card saves, and 2-controller couch co-op.</sub>
    </td>
  </tr>
</table>

---

## Tactical Battles That Read Clearly

Grandleon is built around readable, turn-based maps where terrain, elevation, and positioning decide the fight.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/cedar-deepwood.webp" alt="Cedar Deepwood river crossings and groves" width="100%"><br>
      <sub>Natural terrain blends, river crossings, and animated foliage</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/bell-coop.webp" alt="Bell Orchard in two-player co-op showing movement range" width="100%"><br>
      <sub>Two-player formations, threat previews, and clear movement bounds</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/keep-exterior.webp" alt="Twin Gate Keep exterior with battlements" width="100%"><br>
      <sub>Approach a fortified stone keep from outside the walls</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/keep-interior.webp" alt="Twin Gate Keep interior revealed as Rowan enters" width="100%"><br>
      <sub>Roofs lift automatically as units cross a doorway</sub>
    </td>
  </tr>
</table>

- **Tactical clarity**: Preview movement paths before committing, pin enemy threat ranges to the board, check upcoming turns in initiative battles, and scout terrain during deployment.
- **Play your way**: Watch full combat close-ups or keep the action directly on the board with weapon slashes, arrow arcs, and spell effects.
- **Solo, couch co-op, or LAN**: Share one screen with two controllers (including on N64 and PlayStation), or host a LAN session between PC and Android where each player commands their own army on their own screen.
- **Built-in languages**: English, Spanish, and Brazilian Portuguese out of the box, with translation tools for your own campaigns.

---

## What You Can Build in a Campaign

Pick **Create / Edit Games → New Campaign** to open a working starter battle with two heroes, enemies, and an objective. Paint terrain, stamp landmarks, place solo and co-op formations, and hit **Test Battle** to play it immediately — no coding required.

<p align="center">
  <img src="docs/screenshots/showcase/workshop.webp" alt="Map editor showing terrain painting, landmarks, 1P and 2P formations, and console budget counters" width="760">
</p>

### Branching Paths, Secrets & Dynamic Battles
- **Alternate paths & optional detours**: Branch your campaign flow using conversation choices, hidden discoveries, objective outcomes, or multi-exit escapes — rejoin the main plot later or lead into completely separate endings and bonus epilogue scenes.
- **Hidden map objects & loot drops**: Hide secret weapons or items on any tile (with an optional map glint or completely unmarked) that unlock story flags or detour chapters, alongside enemy gold and gear drops rendered on the battlefield until collected.
- **Five objective types & multi-goal stages**: Mix and match **Rout** (defeat all), **Defeat Leader**, **Protect Ally**, **Survive N Rounds**, and **Escort / Reach Exit Tiles** (up to 16 marked tiles per exit, with separate exits able to route to different chapters).
- **Mid-battle triggers & reinforcements**: Author timed or repeating reinforcement waves, **entry-area ambushes** that fire dialogue or hold-back units when a hero steps inside, mid-battle story moments (on battle open, talk, or unit defeat — including 2P-only scenes), and AI stances (**Hold**, **Patrol** waypoints, **Pursue**).

### Deep Tactical RPG Systems
- **Custom classes, abilities & traversal**: Author 11-stat classes with flying, water, and height traversal, **Canto** (act/move after attacking), custom weapon range bands, physical/magical **AoE abilities** (`single`, `cross`, `diamond`), weapon-triangle or role matchups, and personal weapon affinities.
- **Progression, economy & stakes**: Configure XP curves, percentage stat growth rates, enemy level scaling, **pre-battle shops** with gold wallets and limited stock (including shared-wallet co-op shopping), personal carry packs, **per-hero permadeath vs. withdraw rules**, optional battle retries, end-of-campaign statistics, and three turn-order systems (**Alternating**, **Side Blocks**, **Initiative**).
- **Co-op & cross-platform LAN play**: Design distinct 1P and 2P starting formations, 2P-only allies/enemies/waves/story beats, two-controller couch co-op (PC, N64, PS1), and host-authoritative **PC ↔ Android LAN co-op**.

### Ready-to-Use Artwork, Custom Branding & Publishing
- **Rich built-in art library**: Mix and match **7 visual styles** (Medieval, Sengoku, Mythical, Sci-Fi, Nature, Undead, Pirates) with **112 painted hero portraits**, **8 class/role icons**, **18 terrain types** across **4 seasons**, **31 placeable landmarks** (7 themed house families, 12 thematic buildings, 5 biome 2×2 centerpieces, and cutaway Stone Keep interiors), **13 painted story backdrops**, and **16 biome combat arenas**.
- **Custom title screen & branding**: Set your game's title, subtitle, credit/URL line, **8 emblems**, **4 typography styles**, **6 color palettes**, **10 genre backdrop vistas**, and **6 title tracks** in Game Settings with live **PC 16:9 / Console 4:3** previews — carried automatically into standalone PC builds, N64 ROMs, and PS1 discs.
- **Share & publish anywhere**: Export playable **`.grandleon.game.zip` / `.gpk`** packages for PC & Android, editable **`.grandleon.zip`** project backups, standalone desktop builds, native **N64 `.z64`** / **PS1 `.bin`+`.cue`** images, or publish to a [downloadable campaign catalog](https://github.com/lfelipe/grandleon-campaigns) for in-app **Browse Campaigns**.

[Make your first battle](docs/CREATING_A_GAME.md) · [Campaign design reference](docs/CAMPAIGN_DESIGN.md) · [Built-in artwork library](docs/ARTWORK.md) · [Console builders & controls](docs/CONSOLE_RENDERER.md)

---

## Included Demo: Steel and Cedar

**Steel and Cedar** comes bundled with Grandleon so you can jump straight into a multi-battle campaign (or open its source to see how a larger project is put together).

A false treaty signal pulls two rival marches toward war. In solo play, Rowan and Tomas trace the signal from Bell Orchard to Twin Gate Keep; in two-player co-op, Akari and Ren advance along separate flanks against their own opposition. The campaign spans five main battles and two optional detours, and serves as our live demo while we design a dedicated campaign for 1.0.

[Controls, co-op and saves](docs/PLAYING.md) · [Steel and Cedar guide](games/steel_and_cedar/README.md)

---

## Roadmap

- **0.6** — Revised creator workflow, Windows and Android builds, cross-device LAN co-op, and downloadable campaign catalogs. [0.6.0 release notes](release/0.6.0/README.md)
- **0.7 (in progress)** — Threat range pinning, initiative turn previews, escort exits, deployment scouting, optional battle retries, major graphics and combat VFX upgrades across PC, Android, N64, and PlayStation, and editor-customizable title screens.
- **Toward 1.0** — Step-by-step creator tutorials, custom audio import/export across platforms, and a newly designed, playtested flagship demo campaign. [Full development TODO](TODO.md)
- **iOS** — Deferred until there is a practical way to build, sign, and test on real devices. [Feasibility notes](docs/COMPONENT_BACKLOG.md#idea-07-ios-feasibility-preflight)

<details>
<summary>Earlier releases (0.1 – 0.5)</summary>

- **0.5** — Improved creator, multi-language support, Steel and Cedar demo campaign, and new Nintendo 64 (Pyrite/Tiny3D) and PlayStation (Mipsync) players.
- **0.4** — Expanded built-in artwork, console play, and combat close-ups.
- **0.3** — Moved the desktop creator and player to Godot.
- **0.2** — Multi-battle campaigns, dialogue, progression, and inventory.
- **0.1** — Core tactical rules and portable deterministic package format.

</details>

---

## Contribute & License

[Build from source](docs/SETUP.md) · [Contributing guide](CONTRIBUTING.md) · [Code & architecture](CODING.md) · [Translate Grandleon](TRANSLATING.md)

Originally created by Luis Felipe Strano Moraes; contributions are welcome.  
Grandleon is released under the [MIT License](LICENSE). Bundled third-party dependencies carry their own [notices](NOTICE).

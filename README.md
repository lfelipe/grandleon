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
      <sub>3D board and sprite close-ups built with Tiny3D/libdragon, running on a standard 4 MiB console.</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/gate-village-ps1.webp" alt="Gate Village running on PlayStation" width="100%"><br>
      <strong>PlayStation</strong><br>
      <sub>Native 2 MiB PlayStation executable with CD audio, memory card saves, and full battle cinematics.</sub>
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

## Make Your Own Game

Pick **Create / Edit Games → New Campaign** to open a working starter battle with two heroes, enemies, and an objective. Paint terrain, stamp landmarks, place solo and co-op formations, and hit **Test Battle** to play it immediately.

<p align="center">
  <img src="docs/screenshots/showcase/workshop.webp" alt="Map editor showing terrain painting, landmarks, 1P and 2P formations, and console budget counters" width="760">
</p>

- **Visual map & battle editor**: Brush, fill, rectangle, and landmark stamp tools (trees, bells, beacons, walls, ruins) with live 3D preview and N64/PS1 hardware budget counters.
- **Full RPG campaign structure**: Connect battles with branching story scenes, optional detours, escort exits, mid-battle reinforcements, hidden map loot, pre-battle shops, and per-hero permadeath or retreat rules.
- **Custom classes, weapons & growth**: Tune role matchups, personal weapon affinities, XP curves, and level-up stat growths.
- **Custom title screen & branding**: Set your game's title, subtitle, credit line, emblem, typography, palette, backdrop, and title track in Game Settings with a live PC and console preview — carried automatically into standalone PC exports, N64 ROMs, and PS1 discs.
- **Share & publish**: Export a playable standalone package, share an editable project file with a collaborator, or publish to a campaign catalog for **Browse Campaigns**.

[Make your first battle](docs/CREATING_A_GAME.md) · [Campaign design reference](docs/CAMPAIGN_DESIGN.md) · [Choosing artwork](docs/ARTWORK.md) · [Console builders & controls](docs/CONSOLE_RENDERER.md)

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

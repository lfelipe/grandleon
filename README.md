<p align="center">
  <img src="platform/godot/project/icon.png" alt="Grandleon" width="140">
</p>

<h1 align="center">Grandleon</h1>

<p align="center">
  <strong>Make tactical RPG campaigns and play them on PC, Android, PlayStation 1, and Nintendo 64.</strong><br>
  Build a game once with the visual editor — then play solo, in couch co-op, or over PC &amp; Android LAN.
</p>

<p align="center">
  <a href="https://github.com/lfelipe/grandleon/releases">Download</a> ·
  <a href="docs/EDITOR.md">Editor Guide</a> ·
  <a href="https://github.com/lfelipe/grandleon-campaigns">Browse Campaigns</a> ·
  <a href="games/steel_and_cedar/README.md">Steel and Cedar Demo</a> ·
  <a href="CODING.md">Build from Source</a>
</p>

<p align="center">
  <img src="docs/screenshots/showcase/grandleon-showcase.webp" alt="Build one tactical RPG in Grandleon and play the same battle continuously across PC, Android, PlayStation 1, and Nintendo 64" width="760">
</p>

<p align="center">
  <sub>Build one tactical RPG in the Campaign Creator, then play the exact same battle continuously across PC, Android, PlayStation 1, and Nintendo 64.</sub>
</p>

---

## One Campaign, Four Platforms

Every campaign compiles into a single portable package (`.gpk`) driven by the same deterministic tactical rules. Build it once on desktop or Android, share downloadable campaigns with friends, or export native **PlayStation 1 (`.bin`/`.cue`)** and **Nintendo 64 (`.z64`)** images right from the desktop editor.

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
      <sub>Touch-adapted play and campaign editing, offline library, and cross-platform PC &amp; Android LAN co-op.</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/gate-village-ps1.webp" alt="Gate Village running on PlayStation" width="100%"><br>
      <strong>PlayStation 1</strong><br>
      <sub>Native 2 MiB disc image (<code>.bin</code>/<code>.cue</code>) with 4-sided textured 3D cottages, painted hero portraits, 4-way camera rotation, custom title branding, CD audio, memory card saves, and 2-controller co-op.</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/gate-village-n64.webp" alt="Gate Village running on Nintendo 64" width="100%"><br>
      <strong>Nintendo 64</strong><br>
      <sub>Tiny3D/libdragon 3D board &amp; close-ups — automatic <strong>8 MiB Expansion Pak Showcase</strong> (painted dialogue portraits, 16-bit true-color backdrops, 2.5× scenery caps, sky-rim light) with full 4 MiB console support.</sub>
    </td>
  </tr>
</table>

---

## Play Solo, Co-Op, or Over LAN

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/cedar-deepwood.webp" alt="Cedar Deepwood river crossings and groves" width="100%"><br>
      <sub>Hand-painted terrain, river crossings, and animated foliage</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/showcase/bell-coop.webp" alt="Bell Orchard in two-player co-op showing movement range" width="100%"><br>
      <sub>Two-player co-op formations, threat previews, and clear movement bounds</sub>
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

- **Tactical clarity**: Preview weighted movement paths, damage/counter forecasts, enemy threat pins (`T` / `R` / `R1` / tap), upcoming initiative turns, and pre-battle scouting.
- **Play your way**: Watch dramatic combat close-ups or keep slashes, arrows, and elemental spells directly on the tactical board.
- **Solo, couch co-op, or PC &amp; Android LAN**: Play solo, share a screen with two controllers (PC, N64, PS1), or host a LAN session between PC and Android where each player commands their own army on their own screen.
- **Downloadable campaigns**: Install new community campaigns offline via **Browse Campaigns** ([campaign catalog](https://github.com/lfelipe/grandleon-campaigns)) or open shared `.grandleon.game.zip` files directly.
- **Built-in languages**: English, Spanish, and Brazilian Portuguese out of the box, with `.po` translation tools for your own games.

---

## What You Can Build in the Editor

Pick **Create / Edit Games → New Campaign** to start from a working battle and customize everything visually — no coding required. See the **[Editor Guide](docs/EDITOR.md)** for the full walkthrough.

<p align="center">
  <img src="docs/screenshots/showcase/workshop.webp" alt="Map editor showing terrain painting, landmarks, 1P and 2P formations, and console budget counters" width="760">
</p>

- **Branching paths &amp; alternate routes**: Branch your story using in-battle conversation Q&amp;A choices, hidden discoveries, or multi-exit escapes — rejoin the main route later or unlock completely separate endings.
- **Hidden map objects &amp; loot**: Place glinting or unmarked hidden weapons/items on any tile to trigger secret detours or bonus scenes, alongside enemy gold and gear drops collected right off the map.
- **Five objective types &amp; dynamic battles**: Combine **Rout**, **Defeat Leader**, **Protect Ally**, **Survive N Rounds**, and **Escort / Reach Exit Tiles**, plus entry-area ambushes, repeating reinforcement waves, mid-battle story moments, and **Hold / Patrol / Pursue** AI stances.
- **Deep tactical RPG rules**: Author custom 11-stat classes (flying/water/heights traversal &amp; Canto), custom AoE abilities (`single`/`cross`/`diamond`), weapon range bands, weapon-triangle or role matchups, XP &amp; stat growth curves, pre-battle shops, personal packs, per-hero permadeath vs. withdraw rules, and **Alternating / Side Blocks / Initiative** turn orders.
- **Built-in multi-genre art &amp; custom title screens**: **7 visual styles** (Medieval, Sengoku, Mythical, Sci-Fi, Nature, Undead, Pirates), **112 animated character sheets &amp; painted dialogue portraits**, **8 heraldic role icons**, **18 terrains × 4 seasons**, **31 placeable landmarks** (7 house families, 12 thematic buildings, 5 biome 2×2 centerpieces, cutaway Stone Keeps), **13 story backdrops**, **16 biome combat arenas**, and customizable **Title Screen &amp; Branding** (10 vistas, 8 emblems, 6 palettes, 4 typography styles, 6 tracks) carried automatically to PC, Android, PS1, and N64.

---

## Included Demo: Steel and Cedar

**Steel and Cedar** comes bundled with Grandleon so you can jump straight into a 7-battle campaign (5 main battles + 2 optional detours) or inspect its source to see how branching routes, hidden map glints, escort exits, shops, cutaway interiors, and split 1P/2P armies are built.

In solo play, Ser Rowan Vale and Tomas Reed lead a Medieval company tracing a prank peace bell from Bell Orchard to an Undead showdown at Twin Gate Keep; in two-player co-op, Akari Mori (Lynx Archer) and Ren Sato (River Otter Scout) lead a separate **Nature** woodland company along their own flanks and story arc. [Steel and Cedar overview](games/steel_and_cedar/README.md)

---

## Roadmap

- **0.6** — Revised creator workflow, Windows and Android builds, cross-device LAN co-op, and downloadable campaign catalogs. [0.6.0 release notes](release/0.6.0/README.md)
- **0.7** — Threat range pinning, initiative turn previews, escort exits, deployment scouting, optional battle retries, major graphics &amp; combat VFX upgrades across PC, Android, PS1 (3D cottages, painted portraits, 4-way camera), and N64 (**8 MiB Expansion Pak Showcase**, cutout trees, instanced props), 112 painted portraits &amp; expanded landmarks, customizable title screens, and the overhauled *Steel and Cedar* campaign. [0.7.0 release notes](release/0.7.0/README.md)
- **Toward 1.0** — Interactive creator tutorials, custom audio import/export across platforms, and a dedicated flagship 1.0 demo campaign. [Open roadmap](TODO.md)
- **iOS** — iOS support is a future project.

---

## Build from Source &amp; License

```sh
cmake -S . -B build -DGRANDLEON_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

See [CODING.md](CODING.md) for the Godot, Android, N64, and PS1 build pipelines, [CONTRIBUTING.md](CONTRIBUTING.md) for contributing guidelines, and [TRANSLATING.md](TRANSLATING.md) for translations.

Originally created by Luis Felipe Strano Moraes; contributions are welcome.  
Grandleon is released under the [MIT License](LICENSE). Bundled third-party dependencies carry their own [notices](NOTICE).

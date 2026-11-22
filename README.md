<p align="center">
  <img src="tools/placeholder_art/gallery/logo.png" alt="Grandleon" width="240">
</p>

# Grandleon

Make a tactical RPG and play it with a friend. Paint a battlefield, give your
heroes a reason to fight, and try the battle from inside the editor. You can
share a campaign with other players or turn it into a Nintendo 64 cartridge
image or a PlayStation disc image.

[Download Grandleon](https://github.com/lfelipe/grandleon/releases) · [Make your first battle](docs/CREATING_A_GAME.md) · [Start playing](docs/PLAYING.md)

The published **0.5** release includes the Linux creator and player, plus the
console games. The screenshots and videos below show **0.6 in development**,
which also runs on Windows and Android. [About the 0.6 preview](release/0.6.0/README.md)

[![Rowan moves through Bell Orchard, trades blows with a swordsman and returns to the board](docs/screenshots/showcase/bell-orchard.webp)](docs/screenshots/showcase/bell-orchard.mp4)

Rowan has just enough reach to catch the swordsman beside the orchard bell.
The attack forecast shows the damage he can deal and the counter he will take.
[Watch the exchange with game audio (10 seconds)](docs/screenshots/showcase/bell-orchard.mp4)

## Make a game

Choose **Create / Edit Games → New Campaign**. Your starter already has two
heroes, enemies and a goal. Open the map, paint a route, move an enemy into
place and choose **Test 1P** to see whether the fight plays the way you imagined.

![An author paints an orchard around a crossing in the map editor, with separate 1P and 2P formations](docs/screenshots/showcase/workshop.webp)

When the first battle feels right, add a second one. A conversation can open
an optional route, a glint beside the road can hide an item, or a shop can
give players a reason to save their gold. Share the finished game or send a
friend an editable copy. [Your first battle](docs/CREATING_A_GAME.md) · [Campaign design reference](docs/CAMPAIGN_DESIGN.md) · [Choosing artwork](docs/ARTWORK.md)

## Play Steel and Cedar

A false treaty signal draws two armies toward war. In solo play, Rowan and
Tomas follow the signal from Bell Orchard to Twin Gate Keep. Local co-op
brings Akari and Ren onto different approaches, with enemies of their own.
The 0.6 campaign has five main battles and two optional detours.

![The Cedar Deepwood battlefield, with guards beside ancient groves and bridges across the stream](docs/screenshots/showcase/cedar-deepwood.webp)

Play together on one system, or host a LAN game between two PCs or Android
devices in the 0.6 preview. Steel and Cedar includes English, Spanish and
Brazilian Portuguese. [Controls, co-op and saves](docs/PLAYING.md) · [Campaign and optional routes](games/steel_and_cedar/README.md)

## One battlefield on three platforms

These clips show the one-player opening camera sweep over **Gate Village** on PC, Nintendo 64 and PlayStation.
Look for the well in the market square as the view settles on the houses,
cart and fighters. Select a picture to watch that player’s recording.

| PC (Godot) · 4 seconds | Nintendo 64 · 4 seconds | PlayStation · 4 seconds |
| --- | --- | --- |
| [![The party beside the well and houses of Gate Village in Godot](docs/screenshots/showcase/gate-village-godot.webp)](docs/screenshots/showcase/gate-village-godot.mp4) | [![Gate Village's market square in the Nintendo 64 player](docs/screenshots/showcase/gate-village-n64.webp)](docs/screenshots/showcase/gate-village-n64.mp4) | [![The same village in the PlayStation player](docs/screenshots/showcase/gate-village-ps1.webp)](docs/screenshots/showcase/gate-village-ps1.mp4) |

The desktop editor can build both formats with the optional console builders.
Each console plays locally with one or two controllers. [Console controls and exports](docs/CONSOLE_RENDERER.md)

## Roadmap

- **0.6** revises the creator workflow and adds Windows, Android, LAN co-op and downloadable campaigns. [Preview notes](release/0.6.0/README.md)
- **0.7** focuses on threat and initiative previews, map objectives, scouting and optional retries.
- **Prior to 1.0**, the focus is a polished and playtested campaign, creator tutorials, audio customization and an iOS export experiment. [Development roadmap](TODO.md)

<details>
<summary>Earlier milestones</summary>

- **0.1** established the tactical rules and portable game format.
- **0.2** added complete campaigns, dialogue, progression and inventory.
- **0.3** moved the desktop creator and player to Godot.
- **0.4** expanded the artwork, console play and combat close-ups.
- **0.5** improved the creator, introduced translations and Steel and Cedar, and moved the console players to Pyrite and Mipsync.

</details>

## Contribute

[Build from source](docs/SETUP.md) · [Contribute](CONTRIBUTING.md) · [Code and architecture](CODING.md) · [Translate the interface](TRANSLATING.md)

Grandleon is by Luis Felipe Strano Moraes. The project uses the [MIT License](LICENSE).
Bundled dependencies have their own [notices](NOTICE).

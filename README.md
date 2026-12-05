<p align="center">
  <img src="tools/placeholder_art/gallery/logo.png" alt="Grandleon" width="240">
</p>

# Grandleon

Make a tactical RPG and play it with a friend. Paint a battlefield, give your
heroes a reason to fight, and try the battle from inside the editor. You can
share a campaign with other players or turn it into a Nintendo 64 cartridge
image or a PlayStation disc image.

[Download Grandleon](https://github.com/lfelipe/grandleon/releases) · [Make your first battle](docs/CREATING_A_GAME.md) · [Start playing](docs/PLAYING.md)

![Rowan moves through Bell Orchard, trades blows with a swordsman and returns to the board](docs/screenshots/showcase/bell-orchard.webp)

Rowan has just enough reach to catch the swordsman beside the orchard bell.
The attack forecast shows the damage he can deal and the counter he will take.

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

We put together Steel and Cedar as a quick showcase for the engine.
We plan to build and playtest a polished demo campaign for 1.0.

A false treaty signal draws two armies toward war. In solo play, Rowan and
Tomas follow the signal from Bell Orchard to Twin Gate Keep. Local co-op
brings Akari and Ren onto different approaches, with enemies of their own.
The campaign has five main battles and two optional detours.

![The Cedar Deepwood battlefield, with guards beside ancient groves and bridges across the stream](docs/screenshots/showcase/cedar-deepwood.webp)

Play together on one system, or host a LAN game between two PCs or Android
devices. Steel and Cedar includes English, Spanish and Brazilian Portuguese.
[Controls, co-op and saves](docs/PLAYING.md) · [Campaign and optional routes](games/steel_and_cedar/README.md)

## Platforms

The Android screenshot shows the touch controls in **Bell Orchard**. Select a
PC or console image to watch the opening camera sweep over **Gate Village**.

| PC (Linux and Windows) | Android | Nintendo 64 | PlayStation |
| --- | --- | --- | --- |
| [![The party beside the well and houses of Gate Village on PC](docs/screenshots/showcase/gate-village-godot.webp)](docs/screenshots/showcase/gate-village-godot.mp4) | ![Bell Orchard with touch controls on an Android phone](docs/screenshots/android/phone-battle.webp) | [![Gate Village's market square in the Nintendo 64 player](docs/screenshots/showcase/gate-village-n64.webp)](docs/screenshots/showcase/gate-village-n64.mp4) | [![The same village in the PlayStation player](docs/screenshots/showcase/gate-village-ps1.webp)](docs/screenshots/showcase/gate-village-ps1.mp4) |
| Create and play campaigns. | Create and play on phones and tablets. | Play cartridge images. | Play disc images. |

The desktop editor can build both console formats with optional builders.
[Console controls and exports](docs/CONSOLE_RENDERER.md)

## Roadmap

- **0.6** revises the creator workflow and adds Windows, Android, LAN co-op and downloadable campaigns. [Release notes](release/0.6.0/README.md)
- **0.7** focuses on threat and initiative previews, map objectives, scouting and optional retries.
- **Prior to 1.0**, work also includes creator tutorials and audio customization. [Development roadmap](TODO.md)
- **iOS** is deferred until there is a practical way to build, sign and test on a device. [Feasibility notes](docs/COMPONENT_BACKLOG.md#idea-07-ios-feasibility-preflight)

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

Originally created by Luis Felipe Strano Moraes, Grandleon welcomes contributions from others.
The project uses the [MIT License](LICENSE).
Bundled dependencies have their own [notices](NOTICE).

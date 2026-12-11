# Grandleon 0.6.0 development preview

Grandleon lets you build and play tactical RPG campaigns. Version 0.6.0 brings
the Creator and player to Windows and Android, joins PC and Android players
over LAN, and expands the playable **Steel and Cedar** campaign.

## What’s new

- Build a first battle from named heroes, then add shops, loot and optional
  routes. Edit solo and two-player formations separately.
- Play **Steel and Cedar** solo or in co-op. Explore a castle room by room,
  take an optional escort mission and find evidence that can change the ending.
- Join a LAN game from PC or Android and resume together from the host's save.
  Install campaigns with **Browse Campaigns** and play them offline.

## Run a 0.6 build

Back up your editable projects before upgrading. The Creator opens 0.5 projects
and upgrades them directly from schema `1.4.0` to `1.5.0`.

| Build | How to start |
| --- | --- |
| Linux x86-64 | Extract and run `launch-pc.sh`. |
| Windows x64 | Extract and run `launch-pc.cmd`. |
| Android preview | Install the APK on a 64-bit Android 7 or newer device with OpenGL ES 3.0. |
| Console games | Open the N64 `.z64` or keep the PlayStation `.bin` and `.cue` together and open the `.cue`. |
| Optional console builders | Install the target’s builder beside the desktop launcher. |

The PlayStation disc has no Sony licence sector and needs a compatible
emulator or hardware setup. Both consoles target 30 FPS. Scrolling on large
PlayStation castle maps can drop below 30 FPS. The N64 preview targets NTSC
timing. The Android APK is a development-signed preview.

[Downloads and checksums](https://github.com/lfelipe/grandleon/releases/tag/v0.6.0) · [Setup](../../CODING.md) · [Creating a game](../../docs/EDITOR.md) · [Console controls](../../docs/EDITOR.md)

# Sevenfold Gate

Sevenfold Gate is the compact console showcase from Grandleon 0.4. The current included
campaign is [Steel and Cedar](../steel_and_cedar/README.md). Its seven stages use
the medieval, sci-fi, mythical, nature, Sengoku, Undead and Pirates styles in
order. Across the campaign it fields every archetype, mixes male and female
characters on both sides, and uses every terrain kind.

The maps are deliberately different rather than palette swaps. They include a
crossroads, staggered ruins, ridge switchbacks, marsh islands, bamboo
courtyards, a broken grave road and a coastal landing. The generator verifies
that every starting tile remains connected despite water and ridges.

The same campaign supports one or two local players. In solo mode Player 1
controls all four Gatewardens. In co-op, the Gatewardens are split evenly
between Players 1 and 2 and one additional opponent enters the board.

## Build the Nintendo 64 campaign

The Nintendo 64 export fits all 13 terrain families and 56 drawings in one
cartridge, with a separate drawing budget for each battle.

```sh
platform/nintendo64/scripts/build-n64.sh \
  --project games/sevenfold/source/project.json
```

Open `build-n64/platform/nintendo64/grandleon_n64.z64` and choose one or two
players at the title screen. [Capture and export evidence](../../docs/COMPONENT_BACKLOG.md#study-05-inventory)

## Regenerate the campaign

`generate_project.py` keeps the 56-unit source project readable and
repeatable. Run it after changing style, archetype, placement or terrain tables,
then compile `source/project.json` normally.

Console controls, exports, and graphics limits are documented in
[Playing on Nintendo 64 and PlayStation](../../docs/CONSOLE_RENDERER.md).

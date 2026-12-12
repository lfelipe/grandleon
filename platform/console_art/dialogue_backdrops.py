# SPDX-License-Identifier: MIT
"""Flatten authored conversation art for console texture budgets."""

import json

from PIL import Image, ImageOps


# Match the package compiler's built-in background IDs.
BACKDROP_NAMES = (
    "", "throne_hall", "night_camp", "deep_wood", "mountain_dusk",
    "open_sea", "star_field", "crypt",
    "tavern_hearth", "village_square", "war_tent",
    "ancient_ruins", "desert_bazaar", "command_bridge",
)


def apply_lighting(plate, lighting, source_size):
    """Apply the same normalized light pool as the Godot canvas shader."""
    ambient, warm = lighting["ambient"], lighting["warm"]
    focus_x, focus_y = lighting["focus"]
    radius_x, radius_y = lighting["radius"]
    width, height = plate.size
    source_width, source_height = source_size
    # ImageOps.fit covers the destination by cropping equally on both sides.
    span_x = min(1.0, width * source_height / (height * source_width))
    span_y = min(1.0, height * source_width / (width * source_height))
    x_distance = [(((x + 0.5) / width - 0.5) * span_x + 0.5 - focus_x) ** 2 / radius_x ** 2
                  for x in range(width)]
    y_distance = [(((y + 0.5) / height - 0.5) * span_y + 0.5 - focus_y) ** 2 / radius_y ** 2
                  for y in range(height)]
    pixels = plate.load()
    for y, dy in enumerate(y_distance):
        for x, dx in enumerate(x_distance):
            light = max(0.0, 1.0 - dx - dy) ** 2
            red, green, blue, alpha = pixels[x, y]
            graded = tuple(min(255, round(channel * (base + (lit - base) * light)))
                           for channel, base, lit in zip((red, green, blue), ambient, warm))
            pixels[x, y] = (*graded, alpha)


def authored_plates(art_root, backdrop_ids, size):
    manifest = json.loads((art_root / "art/combat_backdrops/manifest.json").read_text())
    story_plates = manifest.get("story_plates", {})
    resampling = getattr(Image, "Resampling", Image)
    for index in sorted(set(backdrop_ids)):
        if not 0 < index < len(BACKDROP_NAMES):
            continue
        name = BACKDROP_NAMES[index]
        if name in story_plates:
            with Image.open(art_root / story_plates[name].removeprefix("res://")) as source:
                plate = source.convert("RGBA")
            yield index, ImageOps.fit(plate, size, resampling.LANCZOS)
            continue
        pack = next((pack for pack in manifest["packs"]
                     if name in pack.get("conversation", {}).get("authored_backdrops", [])), None)
        if pack is None:
            continue
        root = art_root / pack["root"].removeprefix("res://")
        plate = Image.new("RGBA", tuple(manifest["source_resolution"]))
        for role in manifest["layer_roles"]:
            with Image.open(root / pack["filename_patterns"][role].format(variant=0)) as layer:
                plate.alpha_composite(layer.convert("RGBA"))
        fitted = ImageOps.fit(plate, size, resampling.LANCZOS)
        lighting = pack["conversation"].get("lighting", {}).get(name)
        if lighting:
            apply_lighting(fitted, lighting, plate.size)
        yield index, fitted

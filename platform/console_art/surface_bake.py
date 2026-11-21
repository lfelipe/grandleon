"""Compose terrain edges and scenery contact shadows into console ground art."""

from functools import lru_cache
from math import sin

from PIL import Image, ImageOps

from scenery_style import ground_image, house_at, n64_ground_palette
from settlement_scenery import placements


def surface_profile(game_id, map_id, content_id):
    """Keep this comparison scoped to the two authored battlefields."""
    # Pyrite sees the source ID. Mipsync reads the compiled package ID.
    if game_id not in ("grandleon.steel_and_cedar", "751d322ddc604c6da1e1821e4dd7c617"):
        return None
    if map_id == content_id("gate_village"):
        return "contact"
    if map_id == content_id("cedar_deepwood"):
        return "edges"
    return None


@lru_cache(maxsize=96)
def material_tile(repo, kind, theme, side, n64=False):
    image = ground_image(repo, kind, theme).resize((side, side), Image.Resampling.BOX)
    if not n64:
        return image
    # Match the N64's neutral atlas modulated by the terrain kind's hue.
    grey = image.convert("L")
    mean = max(1, sum(i * n for i, n in enumerate(grey.histogram())) / (side * side))
    palette = n64_ground_palette(repo, theme)[kind]
    return Image.merge("RGB", tuple(
        grey.point([min(255, round(min(255, value * 238 / mean) * channel / 225))
                    for value in range(256)])
        for channel in palette
    ))


def smooth(value):
    value = max(0.0, min(1.0, value))
    return value * value * (3 - 2 * value)


def contact_footprints(repo, identities, width, height, content_id):
    footprint_size = {
        "village_house": (.76, .61), "village_well": (.49, .42),
        "abandoned_cart": (.72, .49), "walled_garden": (.84, .76),
        "watchtower": (.57, .56), "town_wall": (.67, .28),
        "town_wall_join": (.62, .34),
    }
    for x, y, kind, size in placements(identities, width, height, content_id):
        radius = footprint_size.get(kind)
        if radius is None:
            continue
        dx, dy = house_at(repo, x, y)["offset"] if kind == "village_house" else (0, 0)
        yield x + size / 2 + dx + .12, y + size / 2 + dy + .14, *radius


def contact_shade(wx, wy, footprints):
    # Combine rather than stack overlapping shadows at a house or wall join.
    return max((smooth(1.52 - ((wx-x)**2/rx**2 + (wy-y)**2/ry**2)) * .40
                for x, y, rx, ry in footprints), default=0)


def blended(base, accent, amount):
    return tuple(round(a + (b - a) * amount) for a, b in zip(base, accent))


def floor_edges(kind, x, y, kind_at):
    if kind == 0:
        return ()
    edges = []
    natural = (2, 6, 7, 9, 10, 11)
    for direction, (dx, dy) in enumerate(((0, -1), (1, 0), (0, 1), (-1, 0))):
        neighbour = kind_at(x + dx, y + dy)
        if neighbour == 0 or (kind == 1 and neighbour in natural):
            edges.append((direction, neighbour))
    return edges


def bake_tiles(repo, profile, width, height, kind_at, identities, content_id,
               theme, side, *, n64=False):
    footprints = tuple(contact_footprints(repo, identities, width, height, content_id)) if profile == "contact" else ()
    tiles = {}
    for y in range(height):
        for x in range(width):
            kind = kind_at(x, y)
            edges = floor_edges(kind, x, y, kind_at) if profile == "edges" else ()
            nearby = [(cx, cy, rx, ry) for cx, cy, rx, ry in footprints
                      if x - 1.25*rx < cx < x + 1 + 1.25*rx and
                         y - 1.25*ry < cy < y + 1 + 1.25*ry]
            if not edges and not nearby:
                continue
            base = material_tile(repo, kind, theme, side, n64)
            if (x + y) & 1:
                base = ImageOps.mirror(base)
            tile = base.copy()
            pixels = tile.load()
            accents = [(direction, material == 0, material_tile(
                repo, 1 if material == 0 else material, theme, side, n64
            ).load()) for direction, material in edges]
            changed = False
            for py in range(side):
                for px in range(side):
                    u, v = (px + .5) / side, (py + .5) / side
                    original = colour = pixels[px, py]
                    for direction, bank, accent in accents:
                        across = (v, 1 - u, 1 - v, u)[direction]
                        along = x + u if direction % 2 == 0 else y + v
                        drift = .052 * sin(along * 9) + .035 * sin(along * 19)
                        reach = (.25 if bank else .22) + drift
                        amount = smooth((reach - across) / (.17 if bank else .21))
                        stain = .60 if bank else .88
                        colour = blended(colour, accent[px, py], amount * stain)
                        if bank:
                            # Damp earth at the waterline, dry gravel farther back.
                            wet = .19 * smooth((.12 + drift * .5 - across) / .12)
                            colour = tuple(round(channel * (1 - wet)) for channel in colour)
                    shade = contact_shade(x + u, y + v, nearby)
                    if shade:
                        colour = tuple(round(channel * (1 - shade * strength))
                                       for channel, strength in zip(colour, (1, .91, .75)))
                    pixels[px, py] = colour
                    changed |= colour != original
            if changed:
                tiles[x, y] = tile
    return tiles

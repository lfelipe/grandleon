"""Compose terrain edges and scenery contact shadows into console ground art."""

from functools import lru_cache
from math import atan2, floor, hypot, pi, sin

from PIL import Image, ImageDraw, ImageFilter, ImageOps

from scenery_style import ground_image, house_at, n64_ground_palette
from settlement_scenery import load_models, placements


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


def grain(x, y, scale):
    """A repeatable grain in world coordinates, without seams at tile edges."""
    return ((floor(x * scale) * 1373 ^ floor(y * scale) * 5659) & 255) / 255


def light_filter(colour, shadow, sun):
    return tuple(min(255, round(value * (1 - shadow * loss + sun * gain)))
                 for value, loss, gain in zip(colour, (.48, .36, .24), (.18, .09, .02)))


def cast_shadows(repo, width, height, side, structures, theme):
    """Project the actual landmark meshes onto the map along one sun angle."""
    models = load_models(repo, theme)
    shadow = Image.new("L", (width * side, height * side))
    painter = ImageDraw.Draw(shadow)
    for x, y, kind, size in structures:
        if kind not in models:
            continue
        dx, dy = house_at(repo, x, y)["offset"] if kind == "village_house" else (0, 0)
        centre_x, centre_y = x + size / 2 + dx, y + size / 2 + dy
        for part in models[kind]:
            projected = [((centre_x + px + h * .73) * side,
                          (centre_y + py + h * .77) * side)
                         for px, h, py in part["vertices"]]
            indices = part["indices"]
            for i in range(0, len(indices), 3):
                painter.polygon([projected[j] for j in indices[i:i + 3]], fill=215)
    return shadow.filter(ImageFilter.GaussianBlur(side * .075))


def canopy_shadows(width, height, side, kind_at):
    shadow = Image.new("L", (width * side, height * side))
    painter = ImageDraw.Draw(shadow)
    for y in range(height):
        for x in range(width):
            kind = kind_at(x, y)
            if kind not in (2, 3):
                continue
            jitter = grain(x, y, 1)
            cx, cy = x + 1.02 + jitter * .34, y + 1.09
            radius = (.77 if kind == 2 else 1.09) + jitter * .21
            painter.ellipse(tuple(side * value for value in
                                  (cx - radius, cy - radius * .7, cx + radius, cy + radius * .7)),
                            fill=213 if kind == 2 else 242)
    return shadow.filter(ImageFilter.GaussianBlur(side * .20))


def village_paving(colour, x, y, well, n64):
    """Lay staggered curved courses around the well in world space."""
    dx, dy = x - well[0], y - well[1]
    radius = hypot(dx, dy)
    influence = smooth((3.06 - radius) / .47) * smooth((radius - .62) / .41)
    if not influence:
        return colour
    course = floor(radius / .36)
    arc = (atan2(dy, dx) / (2 * pi)) * max(10, course * 5) + .45 * (course & 1)
    radial_edge = abs(radius / .36 - course - .5) * 2
    mortar = smooth((max(radial_edge, abs(arc - floor(arc) - .5) * 2) - .70) / .30)
    stone = blended((145, 129, 105), (209, 186, 141), grain(floor(arc), course, 1))
    stone = blended(stone, (85, 81, 68), mortar * .83)
    if n64:
        # A wide stone border survives the smaller texture and CI4 palette.
        border = smooth((.22 - abs(radius - 2.47)) / .13)
        stone = blended(stone, (222, 205, 161), border * .97)
    return blended(colour, stone, influence * .95)


def village_ruts(colour, x, y, well):
    # The old cart route curves around the well toward the wall opening.
    dx, dy = x - well[0], y - well[1]
    centre = 1.57 - .096 * (dx - .7) ** 2
    distance = abs(dy - centre)
    envelope = smooth((5.4 - abs(dx - 1.15)) / .8)
    worn = smooth((.39 - distance) / .37)
    wheel = smooth((.108 - abs(distance - .24)) / .11)
    colour = blended(colour, (166, 129, 81), worn * envelope * .69)
    return blended(colour, (98, 75, 51), wheel * envelope * .71)


@lru_cache(maxsize=8)
def cedar_water(side):
    """Longitudinal shoals and streaks survive the console's scroll animation."""
    image = Image.new("RGB", (side, side))
    pixels = image.load()
    for y in range(side):
        phase = 2 * pi * y / side
        for x in range(side):
            across = x / (side - 1)
            outer = min(across / .34, (1 - across) / .22)
            shoal = 1 - smooth(outer)
            ripples = .07 * (1 + sin(3 * phase + across * 18 + .51 * sin(phase + across * 14)))
            foam = smooth((shoal - .54) / .39) * smooth((sin(2 * phase + across * 37) - .30) / .70)
            colour = blended((30, 107, 116), (105, 181, 157), shoal * .84 + ripples)
            pixels[x, y] = blended(colour, (187, 211, 165), foam * .74)
    return image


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
    village = profile == "contact"
    structures = placements(identities, width, height, content_id) if village else []
    footprints = tuple(contact_footprints(repo, identities, width, height, content_id)) if village else ()
    well = next(((x + size / 2, y + size / 2) for x, y, kind, size in structures
                 if kind == "village_well"), None)
    light = (cast_shadows(repo, width, height, side, structures, theme) if village
             else canopy_shadows(width, height, side, kind_at))
    tiles = {}
    for y in range(height):
        for x in range(width):
            kind = kind_at(x, y)
            if kind == 0:
                if not village and n64:
                    tiles[x, y] = cedar_water(side)
                continue
            edges = () if village else floor_edges(kind, x, y, kind_at)
            nearby = [(cx, cy, rx, ry) for cx, cy, rx, ry in footprints
                      if x - 1.25*rx < cx < x + 1 + 1.25*rx and
                         y - 1.25*ry < cy < y + 1 + 1.25*ry]
            mask = light.crop((x * side, y * side, (x + 1) * side, (y + 1) * side))
            square = well and kind in (1, 3, 12) and abs(x + .5 - well[0]) < 6 and abs(y + .5 - well[1]) < 4
            clearing = not village and kind in (1, 9) and abs(y + .5 - 1.95 - .23*x) < 1.65
            if not (edges or nearby or square or clearing or mask.getextrema()[1] > 20):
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
                    wx, wy = x + u, y + v
                    original = colour = pixels[px, py]
                    if square:
                        colour = village_paving(colour, wx, wy, well, n64)
                        if kind in (1, 12):
                            colour = village_ruts(colour, wx, wy, well)
                    for direction, bank, accent in accents:
                        across = (v, 1 - u, 1 - v, u)[direction]
                        along = x + u if direction % 2 == 0 else y + v
                        drift = .052 * sin(along * 9) + .035 * sin(along * 19)
                        reach = (.51 if bank else .40) + drift * 1.55
                        amount = smooth((reach - across) / (.28 if bank else .32))
                        stain = .69 if bank else .90
                        colour = blended(colour, accent[px, py], amount * stain)
                        if bank:
                            wet = smooth((.21 + drift * .5 - across) / .21)
                            stone = smooth((grain(wx, wy, 7) - .64) / .36) * amount
                            colour = blended(colour, (84, 96, 71), wet * .86)
                            colour = blended(colour, (204, 182, 135), stone * .91)
                    contact = contact_shade(wx, wy, nearby)
                    shadow = max(contact * 1.64, mask.getpixel((px, py)) / 255)
                    sun = smooth(1 - abs(wy - 1.95 - .23*wx) / 2.05) if clearing else 0
                    colour = light_filter(colour, shadow, sun)
                    pixels[px, py] = colour
                    changed |= colour != original
            if changed:
                tiles[x, y] = tile
    return tiles

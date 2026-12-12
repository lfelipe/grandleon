"""Compose terrain edges and scenery contact shadows into console ground art."""

from functools import lru_cache
from math import atan2, floor, hypot, pi, sin

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageOps

from scenery_style import HOUSE_FAMILIES, ground_image, house_at, n64_ground_palette
from settlement_scenery import load_models, modular_castle_placements, placements
from stone_keep import load_keep, part_mesh


def channel_axis(width, height, kind_at):
    """Use a directed current where the water has a clear dominant axis."""
    along_x = along_y = 0
    for y in range(height):
        for x in range(width):
            if kind_at(x, y) == 0:
                along_x += x + 1 < width and kind_at(x + 1, y) == 0
                along_y += y + 1 < height and kind_at(x, y + 1) == 0
    if along_y >= max(2, 2 * along_x):
        return "vertical"
    if along_x >= max(2, 2 * along_y):
        return "horizontal"
    return None


def house_family(kind):
    if kind == "village_house":
        return "medieval"
    return next((family for family in HOUSE_FAMILIES[1:] if kind == f"{family}_house"), None)


@lru_cache(maxsize=96)
def material_tile(repo, kind, theme, side, n64=False):
    image = ground_image(repo, kind, theme).resize((side, side), Image.Resampling.BOX)
    if not n64:
        return image
    # Preserve Godot's coloured surface grain while matching the N64 unbaked
    # atlas's mean channel brightness so baked and unbaked neighbours blend.
    palette = n64_ground_palette(repo, theme)[kind]
    channels = image.split()
    area = side * side
    adjusted = []
    for channel, target in zip(channels, palette):
        mean = max(1.0, sum(i * n for i, n in enumerate(channel.histogram())) / area)
        scale = (target * 238.0 / 225.0) / mean
        adjusted.append(channel.point([min(255, round(value * scale)) for value in range(256)]))
    return Image.merge("RGB", tuple(adjusted))


def smooth(value):
    value = max(0.0, min(1.0, value))
    return value * value * (3 - 2 * value)


def contact_footprints(repo, structures):
    footprint_size = {
        "village_house": (.76, .61), "village_well": (.49, .42),
        "abandoned_cart": (.72, .49), "walled_garden": (.84, .76),
        "watchtower": (.57, .56), "town_wall": (.67, .28),
        "town_wall_join": (.62, .34), "orchard_bell": (.84, .41),
    }
    for x, y, kind, size in structures:
        family = house_family(kind)
        radius = (.76, .61) if family else footprint_size.get(kind)
        if radius is None:
            continue
        dx, dy = house_at(repo, x, y, family)["offset"] if family else (0, 0)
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


def cast_shadows(repo, width, height, side, structures, theme, keep_centre):
    """Project the actual landmark meshes onto the map along one sun angle."""
    shadow = Image.new("L", (width * side, height * side))
    if not structures and not keep_centre:
        return shadow
    models = load_models(repo, theme)
    painter = ImageDraw.Draw(shadow)

    def project(vertices, faces, centre_x, centre_y):
        projected = [((centre_x + x + h * .73) * side,
                      (centre_y + y + h * .77) * side) for x, h, y in vertices]
        for face in faces:
            painter.polygon([projected[j] for j in face], fill=215)

    for x, y, kind, size in structures:
        family = house_family(kind)
        model = "village_house" if family else kind
        if model not in models:
            continue
        dx, dy = house_at(repo, x, y, family)["offset"] if family else (0, 0)
        for part in models[model]:
            indices = part["indices"]
            faces = (indices[i:i + 3] for i in range(0, len(indices), 3))
            project(part["vertices"], faces, x + size / 2 + dx, y + size / 2 + dy)
    if keep_centre:
        for part in load_keep(repo, "n64"):
            # The roof disappears when the party enters. Only bake permanent
            # geometry so the revealed room does not keep a roof's shadow.
            if part["upper"]:
                continue
            vertices, faces = part_mesh(part)
            project(vertices, faces, *keep_centre)
    return shadow.filter(ImageFilter.GaussianBlur(side * .075))


def canopy_shadows(width, height, side, kind_at, occupied):
    shadow = Image.new("L", (width * side, height * side))
    painter = ImageDraw.Draw(shadow)
    for y in range(height):
        for x in range(width):
            kind = kind_at(x, y)
            if kind not in (2, 3, 7, 11) or (x, y) in occupied:
                continue
            jitter = grain(x, y, 1)
            cx, cy = x + 1.02 + jitter * .34, y + 1.09
            radius = {2: .77, 3: 1.09, 7: .64, 11: .68}[kind] + jitter * .21
            painter.ellipse(tuple(side * value for value in
                                  (cx - radius, cy - radius * .7, cx + radius, cy + radius * .7)),
                            fill={2: 213, 3: 242, 7: 108, 11: 177}[kind])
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
def channel_water(side):
    """Longitudinal shoals, luminous caustics, and foam streaks survive scroll animation."""
    image = Image.new("RGB", (side, side))
    pixels = image.load()
    for y in range(side):
        phase = 2 * pi * y / side
        for x in range(side):
            across = x / (side - 1)
            outer = min(across / .34, (1 - across) / .22)
            shoal = 1 - smooth(outer)
            ripples = .11 * (1 + sin(3 * phase + across * 18 + .55 * sin(phase + across * 14)))
            caustic = smooth((sin(2 * phase - across * 24 + .7 * sin(phase + across * 11)) - .42) / .58)
            foam = smooth((shoal - .48) / .38) * smooth((sin(2 * phase + across * 37) - .22) / .78)
            colour = blended((24, 96, 118), (94, 178, 176), min(1.0, shoal * .78 + ripples))
            colour = blended(colour, (176, 232, 224), caustic * .34)
            pixels[x, y] = blended(colour, (226, 242, 222), foam * .82)
    return image


def floor_edges(kind, x, y, kind_at):
    edges = []
    natural = (2, 6, 7, 9, 10, 11)
    for direction, (dx, dy) in enumerate(((0, -1), (1, 0), (0, 1), (-1, 0))):
        neighbour = kind_at(x + dx, y + dy)
        if neighbour is None or neighbour == kind:
            continue
        if neighbour == 0:
            edges.append((direction, neighbour, "bank"))
        elif kind in (1, 12) and neighbour in (*natural, 8):
            edges.append((direction, neighbour, "hard"))
        elif kind in natural and neighbour in natural:
            edges.append((direction, neighbour, "soft"))
        elif (kind == 12 and neighbour == 1) or (kind == 1 and neighbour == 12):
            edges.append((direction, neighbour, "soft"))
        elif kind in natural and neighbour in (1, 12):
            edges.append((direction, neighbour, "shoulder"))
    return edges


def bake_tiles(repo, width, height, kind_at, identities, content_id, theme, side,
               *, n64=False, water_axis=None, gutter=0):
    inner = side - 2 * gutter
    if inner <= 0:
        raise ValueError(f"surface bake side {side} is too small for gutter {gutter}")
    structures = placements(identities, width, height, content_id)
    footprints = tuple(contact_footprints(repo, structures))
    well = next(((x + size / 2, y + size / 2) for x, y, kind, size in structures
                 if kind == "village_well"), None)
    castle = modular_castle_placements(identities, width, height, (), content_id)
    walls = [divmod(i, width) for i, tile in enumerate(identities)
             if int(tile) == content_id("mountain_castle_wall")]
    keep_centre = None
    if len(walls) == 18:
        rows, columns = zip(*walls)
        if max(rows) - min(rows) == max(columns) - min(columns) == 5:
            keep_centre = ((min(columns) + max(columns) + 1) / 2,
                           (min(rows) + max(rows) + 1) / 2)
    if not keep_centre:
        structures.extend(castle)
    light = cast_shadows(repo, width, height, inner, structures, theme, keep_centre)
    if well is None:
        # The settlement mesh already supplies shadows for orchard trees,
        # buildings and castle walls. General terrain shades the gaps.
        occupied = {(x + dx, y + dy) for x, y, kind, size in structures + castle
                    if kind != "ancient_grove"
                    for dx in range(size) for dy in range(size)}
        light = ImageChops.lighter(light, canopy_shadows(width, height, inner, kind_at, occupied))
    light_pixels = light.load()
    has_shade = light.getbbox() is not None
    warm_route = 1.95 + max(0, height - 9) * .23
    water = channel_water(32) if n64 else None
    if water is not None and water_axis == "horizontal":
        water = water.transpose(Image.Transpose.TRANSPOSE)

    base_cache = {}
    def base_pixels_for(cx, cy, kind):
        mirrored = bool((cx + cy) & 1)
        key = (kind, mirrored)
        cached = base_cache.get(key)
        if cached is None:
            tile = material_tile(repo, kind, theme, inner, n64)
            if mirrored:
                tile = ImageOps.mirror(tile)
            cached = tile.load()
            base_cache[key] = cached
        return cached

    accent_cache = {}
    def accent_pixels_for(material):
        key = 1 if material == 0 else material
        cached = accent_cache.get(key)
        if cached is None:
            cached = material_tile(repo, key, theme, inner, n64).load()
            accent_cache[key] = cached
        return cached

    def cell_state(cx, cy):
        kind = kind_at(cx, cy)
        square = bool(well and kind in (1, 3, 12) and abs(cx + .5 - well[0]) < 6 and abs(cy + .5 - well[1]) < 4)
        edges = () if square else floor_edges(kind, cx, cy, kind_at)
        nearby = [(fx, fy, rx, ry) for fx, fy, rx, ry in footprints
                  if cx - 1.25 * rx < fx < cx + 1 + 1.25 * rx and
                     cy - 1.25 * ry < fy < cy + 1 + 1.25 * ry]
        clearing = bool(has_shade and well is None and kind in (1, 9) and abs(cy + .5 - warm_route - .23 * cx) < 1.65)
        return kind, square, edges, nearby, clearing

    def shade_pixel(cx, cy, ix, iy, state):
        kind, square, edges, nearby, clearing = state
        u, v = (ix + .5) / inner, (iy + .5) / inner
        wx, wy = cx + u, cy + v
        original = colour = base_pixels_for(cx, cy, kind)[ix, iy]
        if square:
            colour = village_paving(colour, wx, wy, well, n64)
            if kind in (1, 12):
                colour = village_ruts(colour, wx, wy, well)
        for direction, material, mode in edges:
            bank = mode == "bank"
            across = (v, 1 - u, 1 - v, u)[direction]
            along = cx + u if direction % 2 == 0 else cy + v
            drift = .052 * sin(along * 9) + .035 * sin(along * 19)
            if bank:
                reach = .51 + drift * 1.55
                amount = smooth((reach - across) / .28)
                stain = .69
            elif mode == "hard":
                reach = .40 + drift * 1.55
                amount = smooth((reach - across) / .32)
                stain = .90
            elif mode == "soft":
                # Symmetrical organic feathering across natural/road seams so
                # neighbouring tiles meet seamlessly instead of on 90-degree squares.
                reach = .30 + drift * 1.35
                amount = smooth((reach - across) / .30)
                stain = .50
            else:  # shoulder
                reach = .18 + drift * 1.0
                amount = smooth((reach - across) / .18)
                stain = .28
            colour = blended(colour, accent_pixels_for(material)[ix, iy], amount * stain)
            if bank:
                wet = smooth((.21 + drift * .5 - across) / .21)
                stone = smooth((grain(wx, wy, 7) - .64) / .36) * amount
                colour = blended(colour, (84, 96, 71), wet * .86)
                colour = blended(colour, (204, 182, 135), stone * .91)
        contact = contact_shade(wx, wy, nearby)
        shadow = max(contact * 1.64, light_pixels[cx * inner + ix, cy * inner + iy] / 255)
        sun = smooth(1 - abs(wy - warm_route - .23 * wx) / 2.05) if clearing else 0
        colour = light_filter(colour, shadow, sun)
        return colour, colour != original

    states = {}
    def get_state(cx, cy):
        state = states.get((cx, cy))
        if state is None:
            state = cell_state(cx, cy)
            states[cx, cy] = state
        return state

    tiles = {}
    for y in range(height):
        for x in range(width):
            kind = kind_at(x, y)
            if kind == 0:
                if water is not None:
                    tiles[x, y] = water
                continue
            state = get_state(x, y)
            _kind, square, edges, nearby, clearing = state
            mask = light.crop((x * inner, y * inner, (x + 1) * inner, (y + 1) * inner))
            if not (edges or nearby or square or clearing or mask.getextrema()[1] > 20):
                continue
            tile = Image.new("RGB", (side, side))
            pixels = tile.load()
            changed = False
            for py in range(side):
                for px in range(side):
                    rel_x = px - gutter
                    rel_y = py - gutter
                    if 0 <= rel_x < inner and 0 <= rel_y < inner:
                        colour, diff = shade_pixel(x, y, rel_x, rel_y, state)
                        pixels[px, py] = colour
                        changed |= diff
                    else:
                        sx = x + (rel_x // inner)
                        sy = y + (rel_y // inner)
                        if 0 <= sx < width and 0 <= sy < height and kind_at(sx, sy) != 0:
                            ix = rel_x % inner
                            iy = rel_y % inner
                            colour, _ = shade_pixel(sx, sy, ix, iy, get_state(sx, sy))
                            pixels[px, py] = colour
                        else:
                            ix = max(0, min(inner - 1, rel_x))
                            iy = max(0, min(inner - 1, rel_y))
                            colour, _ = shade_pixel(x, y, ix, iy, state)
                            pixels[px, py] = colour
            if changed:
                tiles[x, y] = tile
    return tiles

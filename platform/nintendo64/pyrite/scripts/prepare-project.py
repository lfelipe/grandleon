#!/usr/bin/env python3
"""Stage one authored project for the Pyrite Nintendo 64 runtime.

The creator places the selected campaign first in project.json. This tool
validates the subset the base-memory renderer can hold, produces a small
project manifest, stages every required character pose, and authors a compact
terrain atlas/backdrop from the selected campaign's own terrain vocabulary.
Nothing falls back to Steel and Cedar assets.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import shutil
import sys

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "platform/console_art"))
from scenery_style import write_n64_header as write_style_header, save_ci8_opaque, save_ci8_cutout, grove_image, ground_image
from settlement_scenery import write_n64_header as write_settlement_header
from stone_keep import write_n64_header
from keep_motion import write_n64_motion_header
from surface_bake import bake_tiles, channel_axis
from dialogue_backdrops import BACKDROP_NAMES, authored_plates
from title_logo import (
    quantize_title_logo_ci4,
    render_title_logo_rgba,
    resolve_backdrop,
    resolve_music_index,
    resolve_palette,
)

# The pinned builder uses Pillow 9.0; filter values are unchanged across APIs.
RESAMPLING = getattr(Image, "Resampling", Image)
QUANTIZE = getattr(Image, "Quantize", Image)


TERRAIN_KINDS = (
    (("water", "river"), "water", (55, 112, 157), (91, 166, 190)),
    (("bridge", "road"), "road", (142, 111, 70), (210, 179, 119)),
    (("forest", "wood"), "forest", (50, 100, 54), (99, 151, 75)),
    (("mountain", "rock"), "mountain", (100, 104, 96), (159, 163, 144)),
    (("sand", "desert"), "sand", (176, 143, 80), (226, 194, 119)),
    (("snow", "ice"), "snow", (171, 199, 207), (233, 242, 238)),
    (("swamp", "marsh"), "swamp", (65, 91, 63), (116, 130, 76)),
    (("hill", "highland"), "hills", (105, 124, 72), (164, 174, 105)),
    (("ruin", "rubble"), "ruins", (106, 95, 87), (171, 157, 137)),
    (("grass", "plain"), "grass", (84, 139, 67), (139, 185, 95)),
    (("farm", "field"), "farmland", (129, 122, 61), (194, 169, 91)),
    (("bamboo", "thicket"), "bamboo", (57, 119, 67), (110, 166, 79)),
    (("pave", "cobble"), "paved", (116, 121, 117), (188, 191, 177)),
)
LIMITS = json.loads(
    (Path(__file__).resolve().parents[4] / "platform/godot/project/content/nintendo64_limits.json")
    .read_text(encoding="utf-8")
)
MAX_BOARD_CELLS = LIMITS["mapCells"]
MAX_APRON_CELLS = LIMITS["exteriorCells"]
MAX_DRAWINGS = LIMITS["characterDrawings"]
MAX_BATTLE_DRAWINGS = LIMITS["battleCharacterDrawings"]
# A 64x32 CI8 page occupies 2 KiB of texels plus a 256-colour TLUT in upper
# TMEM, uploading in one pass while eliminating CI4 per-page palette jumps.
SURFACE_PAGE_WIDTH = 64
SURFACE_PAGE_HEIGHT = 32
SURFACE_TILE_SIDE = 32
SURFACE_PAGE_LIMIT = 115


class ProjectError(RuntimeError):
    pass


def stable_id(value: str) -> int:
    result = 14695981039346656037
    for byte in value.encode("utf-8"):
        result ^= byte
        result = (result * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return result


def cpp_string(value: str) -> str:
    return json.dumps(value, ensure_ascii=True)


def terrain_kind(name: str) -> int:
    lowered = name.lower()
    for index, (keywords, _label, _dark, _light) in enumerate(TERRAIN_KINDS):
        if any(keyword in lowered for keyword in keywords):
            return index
    raise ProjectError(
        f"terrain {name!r} has no Nintendo 64 presentation kind; "
        "rename it with a supported terrain word"
    )


def reachable_campaign(project: dict) -> tuple[dict, list[dict]]:
    campaigns = project.get("campaigns")
    if not isinstance(campaigns, list) or not campaigns or not isinstance(campaigns[0], dict):
        raise ProjectError("the selected project has no playable campaign")
    campaign = campaigns[0]
    flow = campaign.get("flow")
    if not isinstance(flow, dict):
        raise ProjectError("the selected campaign has no flow graph")
    nodes = {
        str(node.get("id")): node
        for node in flow.get("nodes", [])
        if isinstance(node, dict) and node.get("id")
    }
    current = str(flow.get("entryNodeId") or "")
    if current not in nodes:
        raise ProjectError("the selected campaign entry node is missing")
    # Stage assets for every reachable battle. Runtime campaign predicates,
    # rather than the exporter, decide whether play follows victory or defeat.
    route: list[dict] = []
    visited: set[str] = set()
    active: set[str] = set()

    pending = [(current, False)]
    while pending:
        identity, exiting = pending.pop()
        if exiting:
            active.remove(identity)
            visited.add(identity)
            continue
        if identity in active:
            raise ProjectError("the selected campaign route contains a cycle")
        if identity in visited:
            continue
        if identity not in nodes:
            raise ProjectError(f"campaign targets missing node {identity!r}")
        active.add(identity)
        node = nodes[identity]
        route.append(node)
        pending.append((identity, True))
        if str(node.get("kind")) != "terminal":
            transitions = node.get("transitions", [])
            if not isinstance(transitions, list) or not transitions:
                raise ProjectError(f"campaign node {identity!r} has no route to another node")
            for transition in reversed(transitions):
                if not isinstance(transition, dict):
                    raise ProjectError(f"campaign node {identity!r} has an invalid transition")
                pending.append((str(transition.get("targetNodeId") or ""), False))

    if not any(node.get("kind") == "encounter" for node in route):
        raise ProjectError("the selected campaign contains no battles")
    return campaign, route


def selected_maps(project: dict, encounters: list[dict]) -> list[dict]:
    maps = {
        str(value.get("id")): value
        for value in project.get("maps", [])
        if isinstance(value, dict) and value.get("id")
    }
    result: list[dict] = []
    seen: set[str] = set()
    for encounter in encounters:
        map_id = str(encounter.get("mapId") or "")
        if map_id not in maps:
            raise ProjectError(
                f"campaign encounter {encounter.get('id')!r} names missing map {map_id!r}"
            )
        if map_id not in seen:
            seen.add(map_id)
            result.append(maps[map_id])
    return result


def draw_atlas(path: Path, kinds: list[int], theme: int, columns: int, cell_size: int,
               *, fixed_levels: bool = False) -> None:
    inner = cell_size - 2
    side = columns * cell_size
    image = Image.new(
        "RGB", (side, side), (241, 241, 241)
        if fixed_levels else (237, 237, 237)
    )
    for slot, kind in enumerate(kinds):
        # Vertex colours carry terrain identity; a neutral detail atlas avoids
        # double tinting and shares all sixteen luminance levels across kinds.
        # Wrap a 1-texel periodic border inside each slot so bilinear
        # filtering across exact half-texel edges never bleeds into neighbours.
        x0 = (slot % columns) * cell_size
        y0 = (slot // columns) * cell_size
        tile = ground_image(Path(__file__).resolve().parents[4], kind, theme).resize((inner, inner), RESAMPLING.BOX).convert("L")
        values = list(tile.getdata())
        mean = max(1.0, sum(values) / len(values))
        for y in range(cell_size):
            sy = (y - 1) % inner
            for x in range(cell_size):
                sx = (x - 1) % inner
                value = max(0, min(255, round(values[sy * inner + sx] * 238 / mean)))
                if fixed_levels:
                    # A concealed terrain type must not change the luminance
                    # levels used to render the cells already known.
                    value = 150 + 7 * round((max(150, value) - 150) / 7)
                image.putpixel((x0 + x, y0 + y), (value, value, value))
    image.quantize(colors=16, method=QUANTIZE.MEDIANCUT).convert("RGBA").save(path)


def write_surface_bakes(repo, maps, theme, assets, output):
    lines = [
        "// Generated from the authored settlement and terrain. Do not edit.",
        "#pragma once", "#include <array>", "#include <cstddef>", "#include <cstdint>",
        "struct GrandleonSurfaceBake {",
        "    std::uint64_t map; const std::uint16_t* slots; std::size_t cells;",
        "    const char* const* paths; std::size_t pages; int tile_side;",
        "    int water_page; int water_axis;",
        "};",
        f"inline constexpr int grandleon_surface_page_width = {SURFACE_PAGE_WIDTH};",
        f"inline constexpr int grandleon_surface_page_height = {SURFACE_PAGE_HEIGHT};",
    ]
    rows = []
    for selected in maps:
        map_id = stable_id(selected["id"])
        width, height = selected["width"], selected["height"]
        terrain = selected["terrain"]
        kinds = [terrain_kind(name) for name in terrain]

        def authored_kind(x, y):
            if not (0 <= x < width and 0 <= y < height):
                return None
            name = terrain[y * width + x]
            if name == "mountain_ancient_grove":
                return 2
            if name == "mountain_walled_garden" or (name.startswith("mountain_") and name.endswith("_house")):
                return 9
            if name in ("mountain_village_well", "mountain_abandoned_cart",
                        "mountain_town_wall", "mountain_watchtower"):
                return 12
            kind = kinds[y * width + x]
            if kind == 1 and (
                0 < y < height - 1 and kinds[(y - 1) * width + x] == kinds[(y + 1) * width + x] == 0
                or 0 < x < width - 1 and kinds[y * width + x - 1] == kinds[y * width + x + 1] == 0
            ):
                return 0
            return kind

        axis = channel_axis(width, height, authored_kind)
        axis_code = 1 if axis == "vertical" else 2 if axis == "horizontal" else 0
        tile_side = SURFACE_TILE_SIDE
        tiles = None
        for candidate_side in (SURFACE_TILE_SIDE, 21, 16, 8):
            tile_side = candidate_side
            tiles = bake_tiles(repo, width, height, authored_kind, list(map(stable_id, terrain)),
                               stable_id, theme, tile_side, n64=True,
                               water_axis=axis, gutter=1)
            if not tiles:
                break
            unique_land = len({tile.tobytes() for (x, y), tile in tiles.items() if authored_kind(x, y) != 0})
            page_slots = (SURFACE_PAGE_WIDTH // tile_side) * (SURFACE_PAGE_HEIGHT // tile_side)
            if unique_land <= SURFACE_PAGE_LIMIT * page_slots:
                break
        if not tiles:
            continue
        columns = SURFACE_PAGE_WIDTH // tile_side
        page_rows = SURFACE_PAGE_HEIGHT // tile_side
        page_slots = columns * page_rows
        key = f"surface_{map_id:016x}"
        names = []
        slots = [0] * (width * height)
        unique_tiles = {}
        water_cells = []
        atlas = None
        for (x, y), tile in tiles.items():
            if authored_kind(x, y) == 0:
                water_cells.append((x, y))
                continue
            pixels = tile.tobytes()
            if pixels in unique_tiles:
                slots[y * width + x] = unique_tiles[pixels]
                continue
            index = len(unique_tiles)
            unique_tiles[pixels] = index + 1
            slot = index % page_slots
            if slot == 0:
                if atlas is not None:
                    save_ci8_opaque(atlas, assets / f"{names[-1]}.png")
                atlas = Image.new("RGB", (SURFACE_PAGE_WIDTH, SURFACE_PAGE_HEIGHT), (149, 150, 132))
                names.append(f"{key}_{len(names)}")
                write_asset_config(assets / f"{names[-1]}.png.conf", names[-1], 3)
            atlas.paste(tile, (slot % columns * tile_side, slot // columns * tile_side))
            slots[y * width + x] = index + 1
        if atlas is not None:
            save_ci8_opaque(atlas, assets / f"{names[-1]}.png")
        water_page = -1
        if water_cells:
            # A dedicated 32x32 seamless CI8 water page repeats infinitely so
            # currents scroll smoothly across the whole river channel.
            water_page = len(names)
            first_slot = water_page * page_slots + 1
            name = f"{key}_{len(names)}"
            names.append(name)
            water = tiles[water_cells[0]].convert("RGB")
            save_ci8_opaque(water, assets / f"{name}.png")
            write_asset_config(assets / f"{name}.png.conf", name, 3)
            for x, y in water_cells:
                slots[y * width + x] = first_slot
        lines.append(f"inline constexpr std::uint16_t {key}_slots[] = {{{','.join(map(str, slots))}}};")
        paths = ",".join(cpp_string(f"rom:/{name}.sprite") for name in names)
        lines.append(f"inline constexpr const char* {key}_paths[] = {{{paths}}};")
        rows.append(f"    {{{map_id}ULL, {key}_slots, {len(slots)}, {key}_paths, {len(names)}, {tile_side}, {water_page}, {axis_code}}},")
    lines += [f"inline constexpr std::array<GrandleonSurfaceBake, {len(rows)}> grandleon_surface_bakes{{{{",
              *rows, "}};", ""]
    output.write_text("\n".join(lines))


def draw_backdrop(path: Path, dominant_kind: int) -> None:
    _keywords, _label, dark, light = TERRAIN_KINDS[dominant_kind]
    image = Image.new("RGB", (320, 240), (32, 50, 66))
    pixels = image.load()
    for y in range(240):
        if y < 116:
            blend = y / 116.0
            colour = tuple(round(34 + blend * component * 0.35) for component in (65, 86, 104))
        else:
            blend = (y - 116) / 124.0
            colour = tuple(round(light[channel] * (1.0 - blend * 0.48)) for channel in range(3))
        for x in range(320):
            noise = ((x * 13 + y * 7 + (x // 19) * 11) & 7) - 3
            pixels[x, y] = tuple(max(0, min(255, channel + noise)) for channel in colour)
    draw = ImageDraw.Draw(image)
    draw.rectangle((0, 112, 319, 121), fill=dark)
    for x in range(-20, 340, 34):
        draw.polygon(((x, 120), (x + 17, 104), (x + 34, 120)), fill=dark)
    for y in range(152, 240, 24):
        draw.line((0, y, 319, y), fill=dark, width=2)
    image.quantize(colors=256, method=QUANTIZE.MEDIANCUT).convert("RGBA").save(path)


def write_asset_config(path: Path, name: str, format_index: int) -> None:
    payload = {
        "baseScale": 16,
        "baseScaleOverride": 0,
        "compression": 0,
        "data": None,
        "exclude": False,
        "fontCharset": "",
        "fontId": 0,
        "format": format_index,
        "gltfBVH": False,
        "uuid": stable_id("grandleon-pyrite/" + name) & 0x7FFFFFFFFFFFFFFF,
        "wavCompression": 0,
        "wavForceMono": False,
        "wavResampleRate": 0,
    }
    path.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")


def draw_tree_detail(path: Path) -> None:
    """Two-band 64x32 RGBA16 foliage & bark swatch using the full 4 KiB TMEM.

    Rows 0..23 hold hand-painted leaf canopy clusters with a scalloped alpha-cutout
    bough fringe along rows 20..23; rows 24..31 hold opaque vertical bark grain.
    """
    import math
    mat_dir = Path(__file__).resolve().parents[3] / "godot/project/art/materials"
    canopy_src = mat_dir / "foliage_canopy.png"
    bark_src = mat_dir / "tree_bark.png"
    image = Image.new("RGBA", (64, 32), (0, 0, 0, 255))
    if canopy_src.is_file() and bark_src.is_file():
        with Image.open(canopy_src) as canopy:
            image.paste(canopy.convert("RGBA").resize((64, 24), RESAMPLING.LANCZOS), (0, 0))
        with Image.open(bark_src) as bark:
            image.paste(bark.convert("RGBA").resize((64, 8), RESAMPLING.LANCZOS), (0, 24))
    else:
        pixels = image.load()
        clusters = (
            (6, 5, 6), (15, 4, 6), (25, 6, 6), (36, 5, 6), (47, 4, 6), (57, 6, 6),
            (3, 12, 6), (12, 11, 6), (21, 12, 6), (31, 11, 6), (41, 12, 6), (52, 11, 6), (60, 12, 6),
            (7, 19, 6), (16, 18, 6), (26, 19, 6), (37, 18, 6), (48, 19, 6), (58, 18, 6),
        )
        for y in range(24):
            for x in range(64):
                best = 0.0
                highlight = 0.0
                rim = 0.0
                for cx, cy, r in clusters:
                    dx = ((x - cx + 32) % 64) - 32
                    dy = y - cy
                    d2 = dx * dx + dy * dy
                    if d2 < r * r:
                        w = 1.0 - (d2 / float(r * r))
                        if w > best:
                            best = w
                            highlight = max(0.0, (-dx * 0.45 - dy * 0.85) / float(r))
                            rim = max(0.0, (dy * 0.75 + dx * 0.25) / float(r))
                grain = ((x * 19 + y * 31) % 13) - 6
                value = round(132 + best * 86 + highlight * 42 - rim * 26 + grain)
                r_c = max(112, min(255, value - 6 + round(highlight * 14)))
                g_c = max(122, min(255, value + 10 + round(highlight * 8)))
                b_c = max(106, min(255, value - 14 - round(rim * 8)))
                pixels[x, y] = (r_c, g_c, b_c, 255)
        for y in range(24, 32):
            for x in range(64):
                furrow = ((x * 7 + (y // 2) * 3) % 11) - 5
                col = x % 6
                ridge = 24 if col in (1, 2) else (-28 if col == 4 else (-12 if col == 5 else 4))
                knot = ((x * 13 + y * 17) % 9) - 4
                value = max(102, min(248, 196 + furrow * 6 + ridge + knot * 3))
                pixels[x, y] = (value, max(92, value - 12), max(80, value - 24), 255)
    # Carve organic jagged leafy bough tips along the lower canopy edge (rows 20..23)
    # so 1-bit RGBA16 alpha-compare softens geometric hexagonal tree outlines.
    pixels = image.load()
    for x in range(64):
        wave = 1.8 * math.sin(x * math.pi * 2.0 / 10.666) + 0.9 * math.sin(x * math.pi * 2.0 / 5.333 + 1.1)
        cutoff = 21.4 + wave
        for y in range(20, 24):
            r_c, g_c, b_c, _ = pixels[x, y]
            if y >= cutoff:
                pixels[x, y] = (r_c, g_c, b_c, 0)
            else:
                # Subtle dark rim on leaf tips directly bordering the cutout
                if y + 1 >= cutoff:
                    pixels[x, y] = (max(40, r_c * 4 // 5), max(48, g_c * 4 // 5), max(36, b_c * 4 // 5), 255)
                else:
                    pixels[x, y] = (r_c, g_c, b_c, 255)
    image.save(path)


def draw_cliff_rock(path: Path) -> None:
    """Stratified 64x32 RGBA16 cliff-face swatch (full 4 KiB TMEM).

    Rows 0..4: ragged overhanging mossy grass rim.
    Rows 5..6: recessed dark overhang shadow lip.
    Rows 7..25: horizontally bedded stone/earth strata with mortar seams & cracks.
    Rows 26..31: dark earthy rubble base AO blending into lower terrain.
    """
    image = Image.new("RGB", (64, 32))
    pixels = image.load()
    strata_rows = (11, 16, 21, 26)
    for y in range(32):
        for x in range(64):
            # Ragged grass overhang depth varies organically across X
            fringe = 4 + ((x * 11 + (x // 3) * 7) % 3)
            grain = ((x * 23 + y * 37) % 15) - 7
            if y < fringe:
                # Mossy grass crown overhang (slightly brighter & greener than bare rock)
                blade = ((x * 7 + y * 13) % 9) - 4
                shade = 212 + (fringe - y) * 9 + blade * 3
                pixels[x, y] = (
                    max(148, min(244, shade - 18)),
                    max(168, min(255, shade + 14)),
                    max(134, min(226, shade - 28)),
                )
            elif y <= fringe + 1:
                # Sharp under-lip overhang shadow groove so elevated terraces read clearly
                val = max(84, min(142, 108 + grain * 2))
                pixels[x, y] = (val, val - 2, val - 6)
            else:
                band = 0
                for sy in strata_rows:
                    if y >= sy:
                        band += 1
                # Stagger vertical rock joints per horizontal stratum
                joint_x = (x + band * 11 + (y // 2)) % 16
                seam_y = any(abs(y - sy) == 0 for sy in strata_rows)
                bevel_y = any(y == sy + 1 for sy in strata_rows)
                block_var = (((x + band * 11) // 16) * 19 + band * 29) % 25 - 12
                base = 188 + block_var + grain
                if seam_y or joint_x == 0:
                    base -= 58
                elif bevel_y or joint_x == 1:
                    base += 22
                # Darken base rows 26..31 for grounded contact AO
                if y >= 26:
                    base -= (y - 25) * 13
                r_c = max(72, min(246, base + 6))
                g_c = max(70, min(242, base))
                b_c = max(66, min(236, base - 8))
                pixels[x, y] = (r_c, g_c, b_c)
    image.save(path)


def draw_bridge_wood(path: Path) -> None:
    """Weathered 64x32 RGBA16 timber plank swatch (full 4 KiB TMEM)."""
    plank_src = Path(__file__).resolve().parents[3] / "godot/project/art/materials/timber_planks.png"
    if plank_src.is_file():
        with Image.open(plank_src) as planks:
            planks.convert("RGB").resize((64, 32), RESAMPLING.LANCZOS).save(path)
        return
    image = Image.new("RGB", (64, 32))
    pixels = image.load()
    for y in range(32):
        plank = y // 8
        py = y % 8
        plank_tone = ((plank * 17) % 15) - 7
        for x in range(64):
            fiber = ((x * 5 + y * 29 + (x // 4) * 11) % 13) - 6
            grain = ((x * 3 + plank * 13) % 11) - 5
            val = 212 + plank_tone + fiber * 2 + grain
            # Horizontal seam between planks + sunlit top bevel
            if py == 0:
                val -= 68
            elif py == 1:
                val += 18
            elif py == 7:
                val -= 24
            # Occasional vertical butt joint staggered per plank
            joint = (x + plank * 21) % 32
            if joint == 0:
                val -= 56
            # Iron nail/bolt studs near joints
            if joint in (3, 4, 28, 29) and py in (3, 4):
                val = 96
            r_c = max(72, min(255, val + 12))
            g_c = max(64, min(244, val - 2))
            b_c = max(52, min(226, val - 20))
            pixels[x, y] = (r_c, g_c, b_c)
    image.save(path)


def draw_cottage_wall(path: Path) -> None:
    """Two-panel 64x32 RGBA16 half-timbered medieval cottage wall (full 4 KiB TMEM).

    Left half (0..31, 0..31):  side/back wall with stone plinth, oak timber beams,
                               plaster stucco, and warm glowing mullioned window.
    Right half (32..63, 0..31): front entrance facade with stone plinth, timber
                               framing, arched oak door, iron hinges & lantern glow.
    """
    image = Image.new("RGB", (64, 32))
    pixels = image.load()
    for y in range(32):
        for x in range(64):
            lx = x & 31
            is_front = x >= 32
            grain = ((x * 17 + y * 29) % 13) - 6
            # Base warm cream stucco plaster (neutral-high so vertex family tints work)
            r, g, b = 226 + grain, 218 + grain, 200 + grain
            # Fieldstone plinth along bottom rows (y = 24..31)
            if y >= 24:
                course = (y - 24) // 4
                jx = (lx + course * 5) % 8
                stone_var = (((lx + course * 5) // 8) * 19 + course * 11) % 25 - 12
                val = 152 + stone_var + grain
                if y == 24 or (y - 24) % 4 == 0 or jx == 0:
                    val -= 44
                elif (y - 24) % 4 == 1:
                    val += 16
                r, g, b = val + 6, val + 2, val - 4
            else:
                # Heavy dark oak half-timber frame: top eaves beam, mid sill, corner posts, diagonal braces
                beam = (
                    y <= 2 or y in (12, 13) or y == 23 or
                    lx <= 2 or lx >= 29 or
                    (not is_front and abs(lx - 15) <= 0 and y < 8) or
                    (y < 12 and (abs(lx - (y + 3)) <= 1 or abs((31 - lx) - (y + 3)) <= 1))
                )
                if beam:
                    wgrain = ((x * 7 + y * 19) % 11) - 5
                    r, g, b = 108 + wgrain, 76 + wgrain, 48 + wgrain
                    if y == 0 or lx == 0:
                        r -= 20; g -= 16; b -= 12
                elif not is_front:
                    # Warm glowing mullioned window with dark wooden shutters (lx=10..21, y=7..19)
                    if 7 <= lx <= 24 and 6 <= y <= 20:
                        if lx in (7, 8, 9, 22, 23, 24) and 7 <= y <= 19:
                            # Wooden shutters with slat lines
                            slat = -14 if (y % 2 == 0) else 8
                            r, g, b = 122 + slat, 84 + slat, 52 + slat
                        elif lx in (10, 21) or y in (6, 20):
                            # Window timber casing
                            r, g, b = 96, 66, 40
                        elif lx == 15 or lx == 16 or y == 13:
                            # Lead mullions
                            r, g, b = 82, 62, 42
                        else:
                            # Warm golden hearth-lit leaded glass panes
                            glow = 22 - abs(lx - 15) * 2 - abs(y - 13) * 2
                            r = min(255, 246 + glow)
                            g = min(255, 198 + glow)
                            b = min(255, 108 + glow // 2)
                else:
                    # Front wall: arched oak doorway (lx=10..21, y=10..31) + warm wall lantern
                    in_door = (10 <= lx <= 21 and y >= 13) or (
                        11 <= lx <= 20 and y == 12
                    ) or (12 <= lx <= 19 and y == 11)
                    if in_door:
                        if lx in (10, 21) or (y == 11 and 12 <= lx <= 19):
                            # Stone/timber door surround
                            r, g, b = 112, 86, 62
                        else:
                            plank = -16 if (lx % 3 == 0) else 6
                            r, g, b = 126 + plank, 84 + plank, 48 + plank
                            # Iron strap hinges & latch handle
                            if y in (16, 22) and 11 <= lx <= 16:
                                r, g, b = 56, 58, 64
                            elif lx == 19 and y in (19, 20):
                                r, g, b = 224, 194, 112
                    elif 24 <= lx <= 27 and 11 <= y <= 16:
                        # Small glowing brass lantern beside the doorway
                        if y in (11, 16) or lx in (24, 27):
                            r, g, b = 84, 68, 44
                        else:
                            r, g, b = 255, 224, 128
                    elif 4 <= lx <= 8 and 8 <= y <= 14:
                        # Small side casement window
                        if lx in (4, 8) or y in (8, 14):
                            r, g, b = 96, 66, 40
                        else:
                            r, g, b = 248, 204, 118
            # Extend door down through stone plinth rows on front panel
            if is_front and 11 <= lx <= 20 and y >= 24:
                if y == 31:
                    r, g, b = 166, 162, 152  # stone doorstep
                else:
                    plank = -16 if (lx % 3 == 0) else 6
                    r, g, b = 122 + plank, 80 + plank, 46 + plank
                    if y == 27 and 11 <= lx <= 16:
                        r, g, b = 56, 58, 64
            pixels[x, y] = (max(36, min(255, r)), max(36, min(255, g)), max(32, min(255, b)))
    image.save(path)


def draw_cottage_roof(path: Path) -> None:
    """Neutral-bright 64x32 RGBA16 overlapping roof shingle swatch (full 4 KiB TMEM)."""
    roof_src = Path(__file__).resolve().parents[3] / "godot/project/art/materials/roof_shingles.png"
    if roof_src.is_file():
        with Image.open(roof_src) as roof:
            roof.convert("RGB").resize((64, 32), RESAMPLING.LANCZOS).save(path)
        return
    image = Image.new("RGB", (64, 32))
    pixels = image.load()
    for y in range(32):
        course = y // 6
        cy = y % 6
        for x in range(64):
            sx = (x + (course & 1) * 4) % 8
            tile_var = (((x + (course & 1) * 4) // 8) * 23 + course * 17) % 27 - 13
            grain = ((x * 13 + y * 31) % 11) - 5
            val = 212 + tile_var + grain
            if y <= 2:
                # Heavy ridge cap beam along roof peak
                val = 236 - y * 12 + (grain // 2)
            elif cy == 0:
                val -= 66  # deep overlap shadow under previous shingle course
            elif cy == 1:
                val += 24  # sunlit top bevel of shingle
            elif cy == 5:
                val -= 20
            if y > 2 and sx == 0:
                val -= 44  # vertical shingle gap
            # Subtle mossy variation on occasional weathered shingles
            moss = ((x // 8) * 7 + course * 13) % 11 == 0 and cy >= 3
            r = max(68, min(255, val + (0 if not moss else -14)))
            g = max(68, min(255, val + (0 if not moss else 12)))
            b = max(64, min(255, val + (0 if not moss else -18)))
            pixels[x, y] = (r, g, b)
    image.save(path)


def draw_particle_atlas(path: Path) -> None:
    """Four-quadrant 64x64 I8 particle shape atlas (full 4 KiB TMEM).

    (0..31, 0..31):   Soft radial glow orb (fireflies, halos, bolts, dust).
    (32..63, 0..31):  Organic leaf / blossom petal silhouette.
    (0..31, 32..63):  Crisp 4-point diamond sparkle star (water glints, sparks, heals).
    (32..63, 32..63): Rising tapered flame / ember wisp.
    """
    image = Image.new("L", (64, 64), 0)
    pixels = image.load()
    for ly in range(32):
        for lx in range(32):
            # Keep 1-texel zero border around each 32x32 cell for clean bilinear clamping
            if lx == 0 or ly == 0 or lx == 31 or ly == 31:
                continue
            nx = (lx - 15.5) / 14.0
            ny = (ly - 15.5) / 14.0
            # Quadrant (0, 0): soft radial glow orb
            r2 = nx * nx + ny * ny
            if r2 < 1.0:
                orb = (1.0 - r2) ** 1.65
                pixels[lx, ly] = round(max(0.0, min(1.0, orb)) * 255)
            # Quadrant (1, 0): diagonal leaf / orchard petal
            u = (nx * 0.78 + ny * 0.62)
            v = (-nx * 0.62 + ny * 0.78)
            # Tapered almond petal curve
            if abs(u) < 0.92:
                width = max(0.05, (1.0 - u * u) * 0.56)
                dv = abs(v - 0.14 * (1.0 - u * u))
                if dv < width:
                    edge = 1.0 - (dv / width) ** 2
                    tip = 1.0 - abs(u) * 0.35
                    vein = 0.85 + 0.15 * (1.0 - min(1.0, abs(v) * 4.5))
                    pixels[32 + lx, ly] = round(max(0.0, min(1.0, edge * tip * vein * 1.25)) * 255)
            # Quadrant (0, 1): 4-point sparkle star
            dist = (nx * nx + ny * ny) ** 0.5
            if dist < 1.0:
                core = max(0.0, 1.0 - dist * 1.85) ** 1.5
                ax_h = max(0.0, 1.0 - abs(ny) * 5.2) * max(0.0, 1.0 - abs(nx))
                ax_v = max(0.0, 1.0 - abs(nx) * 5.2) * max(0.0, 1.0 - abs(ny))
                diag = max(0.0, 1.0 - abs(abs(nx) - abs(ny)) * 4.2) * max(0.0, 1.0 - dist * 1.5) * 0.55
                star = min(1.0, core + max(ax_h, ax_v) * 0.95 + diag)
                pixels[lx, 32 + ly] = round(star * 255)
            # Quadrant (1, 1): rising tapered flame / ember wisp (bright base, curling narrow tip)
            # ny = -1 is top, ny = +1 is bottom
            sway = 0.16 * (ny * ny - 0.35)
            wx = abs(nx - sway)
            if -0.92 <= ny <= 0.88:
                t = (ny + 0.92) / 1.80  # 0 at top tip, 1 at bottom base
                half_w = 0.68 * (t ** 0.72) * ((1.0 - max(0.0, t - 0.65) / 0.35 * 0.65))
                if half_w > 0.02 and wx < half_w:
                    body = 1.0 - (wx / half_w) ** 1.7
                    heat = 0.55 + 0.45 * (1.0 - abs(t - 0.62))
                    pixels[32 + lx, 32 + ly] = round(max(0.0, min(1.0, body * heat * 1.35)) * 255)
    image.save(path)


def draw_surface_detail(path: Path) -> None:
    """Neutral relief grain at 64x64 I8 (full 4 KiB TMEM, 4x texel area).

    Vertex colours define each material while multi-scale strata and stone
    micro-grain sharpen cliffs, rocks, dunes, and timber bridges.
    """
    image = Image.new("L", (64, 64))
    pixels = image.load()
    for y in range(64):
        strata = (((y // 6) * 11) % 9) - 4
        for x in range(64):
            broad = (((x // 8) * 13 + (y // 8) * 7) % 11) - 5
            medium = (((x // 3) * 17 + (y // 3) * 11) % 9) - 4
            fine = ((x * 19 + y * 29) % 11) - 5
            value = max(184, min(255, 234 + broad * 3 + medium * 2 + strata * 2 + fine))
            pixels[x, y] = value
    image.save(path)


def draw_combat_vfx(path: Path) -> None:
    """Compact 64x64 I8 atlas (4 KiB = exact 1-upload TMEM fit) for 3D & 2D VFX.

    Top-left (0..31, 0..31): curved tapered blade slash arc.
    Top-right (32..63, 0..15): 8-ray impact / arcane starburst.
    Mid-right (32..63, 16..31): feathered arrow / bolt flare.
    Bottom-left (0..31, 32..63): arcane / sanctuary rune ring.
    Bottom-right (32..63, 32..63): feathered vertical energy / lightning beam.
    """
    import math
    image = Image.new("L", (64, 64), 0)
    pixels = image.load()
    # Curved blade slash arc (0..31, 0..31)
    for y in range(32):
        for x in range(32):
            dx = (x - 4.0) / 26.0
            dy = (y - 16.0) / 15.0
            r = (dx * dx + dy * dy) ** 0.5
            if 0.58 <= r <= 1.02 and dx > -0.1:
                t = (r - 0.58) / 0.44
                profile = 1.0 - abs(t - 0.68) / 0.68
                taper = max(0.0, 1.0 - abs(dy) * 0.92)
                intensity = max(0.0, min(1.0, profile * taper * 1.45))
                pixels[x, y] = max(pixels[x, y], round(intensity * 255))
    # Starburst (32..63, 0..15) centered at (48, 8)
    for y in range(16):
        for x in range(32, 64):
            dx = (x - 47.5) / 14.0
            dy = (y - 7.5) / 7.0
            dist = (dx * dx + dy * dy) ** 0.5
            if dist < 1.0:
                core = max(0.0, 1.0 - dist * 1.55)
                axial = max(
                    max(0.0, 1.0 - abs(dy) * 5.0) * (1.0 - abs(dx)),
                    max(0.0, 1.0 - abs(dx) * 5.0) * (1.0 - abs(dy)),
                )
                diag = max(
                    max(0.0, 1.0 - abs(dx - dy) * 4.5),
                    max(0.0, 1.0 - abs(dx + dy) * 4.5),
                ) * (1.0 - dist)
                intensity = max(0.0, min(1.0, core + axial * 0.85 + diag * 0.65))
                pixels[x, y] = round(intensity * 255)
    # Feathered arrow / bolt streak (32..63, 16..31) pointing right
    for y in range(16, 32):
        for x in range(32, 64):
            lx = x - 32
            ly = abs(y - 23.5)
            val = 0.0
            if 3 <= lx <= 29 and ly <= 1.2:
                val = max(val, (1.0 - ly / 1.4) * (0.65 + 0.35 * lx / 29.0))
            if 22 <= lx <= 30:
                tip = (30.5 - lx) * 0.48
                if ly <= tip:
                    val = max(val, (1.0 - ly / max(0.5, tip)) * 1.0)
            if 1 <= lx <= 9 and ly <= (10 - lx) * 0.45:
                val = max(val, 0.72 * (1.0 - abs(ly - (10 - lx) * 0.25) / 3.0))
            pixels[x, y] = round(max(0.0, min(1.0, val)) * 255)
    # Arcane / sanctuary rune ring (0..31, 32..63) centered at (15.5, 47.5)
    for y in range(32, 64):
        for x in range(32):
            dx = (x - 15.5) / 14.0
            dy = (y - 47.5) / 14.0
            r = (dx * dx + dy * dy) ** 0.5
            ang = math.atan2(dy, dx)
            outer = max(0.0, 1.0 - abs(r - 0.84) / 0.14)
            inner = max(0.0, 1.0 - abs(r - 0.56) / 0.11) * 0.75
            notches = max(0.0, math.cos(ang * 8.0)) if 0.52 <= r <= 0.90 else 0.0
            runes = notches * 0.65 * max(0.0, 1.0 - abs(r - 0.70) / 0.16)
            glow = max(0.0, 1.0 - abs(r - 0.72) / 0.28) * 0.25
            pixels[x, y] = round(max(0.0, min(1.0, outer + inner + runes + glow)) * 255)
    # Feathered vertical energy / lightning column (32..63, 32..63)
    for y in range(32, 64):
        ly = (y - 32.0) / 31.0
        v_fade = math.sin(ly * math.pi) ** 0.45
        for x in range(32, 64):
            dx = abs((x - 47.5) / 14.5)
            core = max(0.0, 1.0 - dx * 2.4) ** 1.3
            halo = max(0.0, 1.0 - dx * 1.15) ** 2.0 * 0.62
            wisp = 0.22 * max(0.0, math.cos((x - 47.5) * 0.75 + ly * 8.0)) * max(0.0, 1.0 - dx * 1.2)
            pixels[x, y] = round(max(0.0, min(1.0, (core + halo + wisp) * v_fade)) * 255)
    image.save(path)


def check_supported_features(project: dict) -> None:
    if not isinstance(project, dict):
        raise ProjectError("the selected project must be a JSON object")


def check_battle_drawings(encounters: list[dict], manifest: dict, players: int) -> None:
    unit_drawings = manifest.get("unitTypeDrawings", {})
    if not isinstance(unit_drawings, dict):
        raise ProjectError("console art generator produced invalid unit drawing bindings")
    for encounter in encounters:
        drawings = set()
        for placement in encounter.get("placements", []):
            if placement.get("minimumPlayers", 1) > players:
                continue
            unit = placement["unitTypeId"]
            pair = unit_drawings.get(unit)
            if (not isinstance(pair, list) or len(pair) != 2 or
                    any(type(index) is not int or not 0 <= index < len(manifest["drawings"])
                        for index in pair)):
                raise ProjectError(f"console art generator produced no valid drawings for unit {unit!r}")
            drawings.add(pair[placement["side"] == "second"])
        if len(drawings) > MAX_BATTLE_DRAWINGS:
            name = encounter.get("name") or encounter["id"]
            raise ProjectError(
                f"battle {name!r} needs {len(drawings)} character drawings; the base-memory "
                f"Nintendo 64 cache supports at most {MAX_BATTLE_DRAWINGS} per battle. "
                "Reuse a style, figure, archetype and faction colour in this battle."
            )


def prepare(project_path: Path, manifest_path: Path, project_root: Path,
            review_driver: bool = False) -> None:
    project = json.loads(project_path.read_text(encoding="utf-8"))
    check_supported_features(project)
    campaign, route = reachable_campaign(project)
    encounters = [node for node in route if node.get("kind") == "encounter"]
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    maps = selected_maps(project, encounters)
    maps_by_id = {str(value["id"]): value for value in maps}
    max_map_cells = 0
    max_apron_cells = 0
    kinds_used = set()
    # Reject unsupported layouts before producing any cartridge assets. A
    # compiled package can be larger than this renderer's current buffers.
    for value in maps:
        width, height = int(value.get("width", 0)), int(value.get("height", 0))
        cells = width * height
        if cells > MAX_BOARD_CELLS:
            raise ProjectError(
                f"map {value.get('name') or value.get('id')!r} is {width}×{height} "
                f"({cells} cells); the current Nintendo 64 renderer "
                f"supports at most {MAX_BOARD_CELLS} cells. "
                "Use a smaller console map or test this layout in Godot."
            )
        max_map_cells = max(max_map_cells, cells)

        kinds_used.update(terrain_kind(cell) for cell in value["terrain"])
        outside = value.get("surroundings", {})
        mode = outside.get("mode")
        if mode in ("continue", "automatic", "manual", "fill", "blend"):
            depth = outside["depth"]
            apron = (width + 2 * depth) * (height + 2 * depth) - cells
            if apron > MAX_APRON_CELLS:
                raise ProjectError(
                    f"map {value.get('name') or value.get('id')!r} needs {apron} exterior cells "
                    f"at depth {depth}; Nintendo 64 supports at most {MAX_APRON_CELLS}. "
                    "Reduce the surroundings depth."
                )
            max_apron_cells = max(max_apron_cells, apron)
        elif mode is None:
            # Default packaged surroundings use depth 5 automatic when omitted.
            apron = (width + 10) * (height + 10) - cells
            max_apron_cells = max(max_apron_cells, min(MAX_APRON_CELLS, apron))
        if mode == "manual":
            kinds_used.update(terrain_kind(cell) for cell in outside["terrain"])
        elif mode in ("fill", "blend"):
            kinds_used.add(terrain_kind(outside["terrainId"]))

    # Allied sight can cover every cell. The authored reveal masks only need
    # room for the cells they name. Check each encounter because two battles
    # on the same map can have different sight rules.
    max_visibility_cells = 0
    for encounter in encounters:
        stage_map = maps_by_id[str(encounter["mapId"])]
        if "alliedSightRadius" in encounter:
            covered = len(stage_map["terrain"])
        else:
            covered = len(stage_map.get("visualVisibility", {}).get("hiddenCells", []))
        max_visibility_cells = max(max_visibility_cells, covered)
    kinds = sorted(kinds_used)
    # CI4 texels share TMEM with the TLUT. Both layouts have a 32-byte
    # aligned stride and use 1,920 or 2,048 bytes of the lower 2 KiB.
    atlas_columns, atlas_cell = (3, 20) if len(kinds) <= 9 else (4, 16)
    atlas_capacity = atlas_columns * atlas_columns
    if len(kinds) > atlas_capacity:
        labels = ", ".join(TERRAIN_KINDS[index][1] for index in kinds)
        raise ProjectError(
            f"campaign uses {len(kinds)} terrain kinds ({labels}); the base-memory "
            f"Nintendo 64 atlas supports at most {atlas_capacity}. "
            "Reuse terrain kinds across the campaign's maps and surroundings."
        )
    drawings = manifest.get("drawings", [])
    if not isinstance(drawings, list) or not drawings:
        raise ProjectError("console art generator produced no character drawings")
    if len(drawings) > MAX_DRAWINGS:
        raise ProjectError(
            f"project needs {len(drawings)} character drawings; the Nintendo 64 "
            f"cartridge art bank supports at most {MAX_DRAWINGS}. "
            "Reuse a style, figure, archetype and faction colour across more units."
        )
    if len(drawings) > MAX_BATTLE_DRAWINGS:
        players = 1 if campaign.get("playerMode", "one") == "one" else 2
        check_battle_drawings(encounters, manifest, players)

    assets = project_root / "assets"
    generated = project_root / "generated"
    source_art = manifest_path.parent
    assets.mkdir(parents=True, exist_ok=True)
    generated.mkdir(parents=True, exist_ok=True)

    staged_sprites: list[str] = []
    drawing_rows: list[str] = []
    art_root = Path(__file__).resolve().parents[3] / "godot/project"
    style_names = ("medieval", "scifi", "mythical", "nature", "sengoku", "undead", "pirates")
    archetype_names = ("knight", "archer", "mage", "stormcaller", "healer", "commander", "rogue", "beast")
    for index, drawing in enumerate(drawings):
        directional = drawing["assets"].get("directional", {})
        style_idx = int(drawing["style"])
        figure_idx = int(drawing["figure"])
        arch_idx = int(drawing["archetype"])
        has_portrait = False
        if 0 <= style_idx < len(style_names) and 0 <= arch_idx < len(archetype_names):
            gender = "male" if figure_idx == 0 else "female"
            portrait_src = art_root / f"art/portraits/{style_names[style_idx]}_{archetype_names[arch_idx]}_{gender}_portrait.png"
            if portrait_src.is_file():
                portrait_name = f"portrait_{index:02d}"
                with Image.open(portrait_src) as portrait_im:
                    portrait_im = portrait_im.convert("RGBA").resize((84, 84), RESAMPLING.LANCZOS)
                    save_ci8_cutout(portrait_im, assets / f"{portrait_name}.png")
                write_asset_config(assets / f"{portrait_name}.png.conf", portrait_name, 3)
                staged_sprites.append(f"filesystem/{portrait_name}.sprite")
                has_portrait = True
        drawing_rows.append(
            "    {%dU,%dU,%dU,%dU,%s,%s}," % (
                style_idx, figure_idx,
                arch_idx, int(drawing["colour"]),
                "true" if directional else "false",
                "true" if has_portrait else "false",
            )
        )
        assets_by_view = drawing["assets"]
        for target, view, pose in (
            ("board_idle", "board", "idle"),
            ("board_move", "board", "move"),
            ("close_idle", "close", "idle"),
            ("close_attack", "close", "attack"),
            ("close_hurt", "close", "hurt"),
        ):
            name = f"unit_{index:02d}_{target}"
            source = source_art / str(assets_by_view[view][pose])
            if not source.is_file():
                raise ProjectError(f"generated character asset is missing: {source.name}")
            shutil.copyfile(source, assets / f"{name}.png")
            # Close-combat and dialogue portrait sprites stay on demand (max 2 in RAM)
            # and are blitted in 2D via rdpq_sprite_blit, so CI8 (255 colors) delivers
            # 17x richer shading with only +8 KiB transient RAM.
            tex_format = 3 if view == "close" else 4
            write_asset_config(assets / f"{name}.png.conf", name, tex_format)
            staged_sprites.append(f"filesystem/{name}.sprite")
        if directional:
            for pose in ("north_idle", "north_contact", "north_move", "south_idle", "south_contact", "south_move"):
                source = source_art / str(directional.get(pose, ""))
                if not source.is_file():
                    raise ProjectError(f"generated directional asset is missing: {pose}")
                name = f"unit_{index:02d}_{pose}"
                shutil.copyfile(source, assets / f"{name}.png")
                write_asset_config(assets / f"{name}.png.conf", name, 4)
                staged_sprites.append(f"filesystem/{name}.sprite")

    slot_by_kind = [255] * (len(TERRAIN_KINDS) + 1)
    for slot, kind in enumerate(kinds):
        slot_by_kind[kind] = slot
    theme = ["temperate", "autumn", "winter", "ashland"].index(project.get("themeId", "temperate"))
    draw_atlas(assets / "material_atlas.png", kinds, theme, atlas_columns, atlas_cell,
               fixed_levels=any("alliedSightRadius" in encounter for encounter in encounters))
    write_asset_config(assets / "material_atlas.png.conf", "material_atlas", 4)
    write_surface_bakes(Path(__file__).resolve().parents[4], maps,
                       theme, assets, project_root / "src/user/GeneratedSurfaceBake.hpp")
    draw_surface_detail(assets / "surface_detail.png")
    write_asset_config(assets / "surface_detail.png.conf", "surface_detail", 5)
    draw_tree_detail(assets / "tree_detail.png")
    write_asset_config(assets / "tree_detail.png.conf", "tree_detail", 0)
    draw_cliff_rock(assets / "cliff_rock.png")
    write_asset_config(assets / "cliff_rock.png.conf", "cliff_rock", 0)
    draw_bridge_wood(assets / "bridge_wood.png")
    write_asset_config(assets / "bridge_wood.png.conf", "bridge_wood", 0)
    draw_cottage_wall(assets / "cottage_wall.png")
    write_asset_config(assets / "cottage_wall.png.conf", "cottage_wall", 0)
    draw_cottage_roof(assets / "cottage_roof.png")
    write_asset_config(assets / "cottage_roof.png.conf", "cottage_roof", 0)
    draw_particle_atlas(assets / "particle_atlas.png")
    write_asset_config(assets / "particle_atlas.png.conf", "particle_atlas", 5)
    draw_combat_vfx(assets / "combat_vfx.png")
    write_asset_config(assets / "combat_vfx.png.conf", "combat_vfx", 5)
    castle_source = Path(__file__).resolve().parents[4] / "platform/console_art"
    masonry = Image.open(castle_source / "stone_keep_masonry.png").convert("RGBA")
    masonry.resize((64, 32), RESAMPLING.BOX).save(assets / "castle_masonry.png")
    write_asset_config(assets / "castle_masonry.png.conf", "castle_masonry", 0)
    write_n64_header(castle_source.parents[1], project_root / "src/user/GeneratedStoneKeep.hpp",
                     any("castle_wall" in str(cell) for map_value in maps for cell in map_value.get("terrain", [])),
                     assets / "stone_keep_art.bin")
    write_n64_motion_header(castle_source.parents[1], project_root / "src/user/GeneratedKeepMotion.hpp",
                            any("castle_wall" in str(cell) for map_value in maps for cell in map_value.get("terrain", [])))
    write_settlement_header(castle_source.parents[1], project_root / "src/user/GeneratedSettlement.hpp",
                            theme, assets / "settlement_art.bin")
    write_style_header(castle_source.parents[1], project_root / "src/user/GeneratedSceneryStyle.hpp", theme)
    save_ci8_cutout(grove_image(castle_source.parents[1], 64, theme), assets / "scenery_grove.png")
    write_asset_config(assets / "scenery_grove.png.conf", "scenery_grove", 3)
    dominant = max(
        kinds,
        key=lambda kind: sum(
            terrain_kind(str(cell)) == kind
            for map_value in maps for cell in map_value.get("terrain", [])
        ),
    )
    draw_backdrop(assets / "combat_backdrop.png", dominant)
    write_asset_config(assets / "combat_backdrop.png.conf", "combat_backdrop", 3)
    backdrop_paths = []
    backdrop_hq_paths = []
    backdrop_manifest = json.loads((art_root / "art/combat_backdrops/manifest.json").read_text())
    for index, encounter in enumerate(encounters):
        encounter_hash = f"{stable_id(str(encounter.get('mapId'))):016x}"
        pack = next((pack for pack in backdrop_manifest["packs"]
                     if encounter_hash in pack.get("compatibility", {}).get("stage_ids", [])), None)
        sight = "alliedSightRadius" in encounter
        if pack is None and not sight:
            stage_map = maps_by_id[str(encounter["mapId"])]
            stage_kinds = [terrain_kind(str(cell)) for cell in stage_map.get("terrain", [])]
            dominant_name = TERRAIN_KINDS[max(set(stage_kinds), key=stage_kinds.count)][1]
            pack = next((value for value in backdrop_manifest["packs"]
                         if not value.get("compatibility") and value.get("dominant_terrain") == dominant_name), None)
        name = f"combat_stage_{index:02d}"
        hq_name = f"hq_combat_stage_{index:02d}"
        if pack is not None:
            variant = stable_id(encounter_hash) % int(pack["variant_count"])
            source = art_root / pack["root"].removeprefix("res://") / pack["filename_patterns"]["panorama"].format(variant=variant)
            with Image.open(source) as panorama:
                rgb_320 = panorama.convert("RGB").resize((320, 240), RESAMPLING.LANCZOS)
                rgb_320.quantize(
                    colors=256, method=QUANTIZE.MEDIANCUT
                ).convert("RGBA").save(assets / f"{name}.png")
                rgb_320.convert("RGBA").save(assets / f"{hq_name}.png")
            write_asset_config(assets / f"{hq_name}.png.conf", hq_name, 0)
            staged_sprites.append(f"filesystem/{hq_name}.sprite")
            backdrop_hq_paths.append(cpp_string(f"rom:/{hq_name}.sprite"))
        elif sight:
            draw_backdrop(assets / f"{name}.png", 9)
            backdrop_hq_paths.append("nullptr")
        else:
            shutil.copyfile(assets / "combat_backdrop.png", assets / f"{name}.png")
            backdrop_hq_paths.append("nullptr")
        write_asset_config(assets / f"{name}.png.conf", name, 3)
        backdrop_paths.append(f"rom:/{name}.sprite")

    dialogue_ids = set(campaign.get("dialogueIds", []))
    dialogue_ids.update(dialogue for node in route for dialogue in node.get("dialogueIds", []))
    dialogue_ids.update(moment.get("dialogueId") for node in encounters
                        for moment in node.get("moments", []))
    dialogue_backgrounds = {
        BACKDROP_NAMES.index(value["backgroundId"])
        for value in project.get("dialogues", [])
        if value.get("id") in dialogue_ids and value.get("backgroundId") in BACKDROP_NAMES
    }
    dialogue_plates = ["nullptr"] * len(BACKDROP_NAMES)
    dialogue_hq_plates = ["nullptr"] * len(BACKDROP_NAMES)
    for index, plate in authored_plates(art_root, dialogue_backgrounds, (320, 240)):
        name = f"dialogue_{index}"
        hq_name = f"hq_dialogue_{index}"
        rgb_plate = plate.convert("RGB")
        save_ci8_opaque(rgb_plate, assets / f"{name}.png")
        write_asset_config(assets / f"{name}.png.conf", name, 3)
        dialogue_plates[index] = cpp_string(f"rom:/{name}.sprite")
        rgb_plate.convert("RGBA").save(assets / f"{hq_name}.png")
        write_asset_config(assets / f"{hq_name}.png.conf", hq_name, 0)
        staged_sprites.append(f"filesystem/{hq_name}.sprite")
        dialogue_hq_plates[index] = cpp_string(f"rom:/{hq_name}.sprite")

    campaign_id = str(campaign.get("id") or "")
    title = str(project.get("title") or campaign.get("name") or "Grandleon")
    game_id = str(project.get("gameId") or "game")
    safe = re.sub(r"[^a-z0-9]+", "_", game_id.lower()).strip("_") or "game"
    save_base = f"g{stable_id(safe) & 0xFFFFFFFF:08x}"
    first_encounter = str(encounters[0].get("id"))
    scroll = any(int(value.get("width", 0)) > 8 or int(value.get("height", 0)) > 6 for value in maps)

    # Render build-time beveled title logo (256x64 CI4 = ~8 KiB) & optional scenic title backdrop.
    repo_root = Path(__file__).resolve().parents[4]
    theme_name = str(project.get("themeId") or "temperate")
    char_style_name = str(project.get("characterStyleId") or "medieval")
    ts_cfg = project.get("titleScreen") if isinstance(project.get("titleScreen"), dict) else {}
    ts_emblem = str(ts_cfg.get("emblemId", "auto"))
    ts_typo = str(ts_cfg.get("typographyStyle", "classic_serif"))
    ts_palette_id = str(ts_cfg.get("paletteId", "auto"))
    ts_backdrop_id = resolve_backdrop(ts_cfg.get("backdropId", "auto_stage"), theme_name)
    ts_music_track = resolve_music_index(ts_cfg.get("titleMusicId", "cedar_overture"))
    ts_subtitle = str(ts_cfg.get("subtitle", "")).strip()
    ts_credit = str(ts_cfg.get("creditLine", "")).strip()
    ts_palette = resolve_palette(ts_palette_id, theme_name)

    logo_rgba = render_title_logo_rgba(
        repo_root, title, emblem_id=ts_emblem, typography_id=ts_typo,
        palette_id=ts_palette_id, theme_id=theme_name, character_style=char_style_name,
        width=256, height=64,
    )
    logo_indices, logo_pal = quantize_title_logo_ci4(logo_rgba)
    logo_indexed = Image.new("P", (256, 64))
    flat_pal = [c for rgb in logo_pal for c in rgb] + [0] * (768 - len(logo_pal) * 3)
    logo_indexed.putpalette(flat_pal)
    logo_indexed.putdata(logo_indices)
    logo_indexed.info["transparency"] = 0
    logo_indexed.save(assets / "title_logo.png", transparency=0)
    write_asset_config(assets / "title_logo.png.conf", "title_logo", 4)

    title_backdrop_cpp = "nullptr"
    title_backdrop_hq_cpp = "nullptr"
    if ts_backdrop_id != "auto_stage":
        vista_sources = {
            "orchard_dawn": ("art/combat_backdrops/medieval_bell_orchard/panorama_0.png", (1.04, 0.99, 0.92)),
            "keep_dusk": ("art/combat_backdrops/medieval_castle/panorama_0.png", (0.92, 0.88, 0.98)),
            "deepwood_mist": ("art/combat_backdrops/medieval_forest_gate/panorama_0.png", (0.90, 0.98, 0.96)),
            "winter_pass": ("art/combat_backdrops/generic_snow_pass/panorama_0.png", (0.96, 0.99, 1.04)),
            "ashland_eclipse": ("art/combat_backdrops/generic_ashland_ruins/panorama_0.png", (1.04, 0.96, 0.94)),
            "sengoku_moon": ("art/title/backdrops/sengoku_moon.png", (1.0, 1.0, 1.0)),
            "pirate_harbor": ("art/title/backdrops/pirate_harbor.png", (1.0, 1.0, 1.0)),
            "scifi_citadel": ("art/title/backdrops/scifi_citadel.png", (1.0, 1.0, 1.0)),
            "mythical_sanctuary": ("art/title/backdrops/mythical_sanctuary.png", (1.0, 1.0, 1.0)),
            "undead_citadel": ("art/title/backdrops/undead_citadel.png", (1.0, 1.0, 1.0)),
        }
        rel_path, tint = vista_sources.get(ts_backdrop_id, vista_sources["orchard_dawn"])
        src_img = art_root / rel_path
        if src_img.is_file():
            with Image.open(src_img) as panorama:
                rgb = panorama.convert("RGB").resize((320, 240), RESAMPLING.LANCZOS)
                r_ch, g_ch, b_ch = rgb.split()
                r_ch = r_ch.point(lambda v: min(255, int(v * tint[0])))
                g_ch = g_ch.point(lambda v: min(255, int(v * tint[1])))
                b_ch = b_ch.point(lambda v: min(255, int(v * tint[2])))
                tinted = Image.merge("RGB", (r_ch, g_ch, b_ch))
                tinted.quantize(
                    colors=256, method=QUANTIZE.MEDIANCUT
                ).convert("RGBA").save(assets / "title_backdrop.png")
                tinted.convert("RGBA").save(assets / "hq_title_backdrop.png")
            write_asset_config(assets / "title_backdrop.png.conf", "title_backdrop", 3)
            staged_sprites.append("filesystem/title_backdrop.sprite")
            title_backdrop_cpp = cpp_string("rom:/title_backdrop.sprite")
            write_asset_config(assets / "hq_title_backdrop.png.conf", "hq_title_backdrop", 0)
            staged_sprites.append("filesystem/hq_title_backdrop.sprite")
            title_backdrop_hq_cpp = cpp_string("rom:/hq_title_backdrop.sprite")

    # Keep project.p64proj's canonical ROM header identity ('Grandleon Pyrite Gam')
    # untouched so release/export cutover verification passes; in-ROM branding is
    # rendered via title_logo.sprite + GeneratedProject.hpp.

    def _rgb_lit(key: str) -> str:
        r, g, b = ts_palette[key]
        return f"{{{r}U, {g}U, {b}U}}"

    header = f"""// Generated from the selected authored project. Do not edit.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

inline constexpr char grandleon_project_title[] = {cpp_string(title)};
inline constexpr char grandleon_title_subtitle[] = {cpp_string(ts_subtitle)};
inline constexpr char grandleon_title_credit[] = {cpp_string(ts_credit)};
inline constexpr unsigned grandleon_title_music_track = {ts_music_track}U;
inline constexpr const char* grandleon_title_backdrop_path = {title_backdrop_cpp};
inline constexpr const char* grandleon_title_backdrop_hq_path = {title_backdrop_hq_cpp};
struct GrandleonTitlePalette final {{
    std::uint8_t panel_top[3];
    std::uint8_t panel_bottom[3];
    std::uint8_t panel_border[3];
    std::uint8_t accent[3];
    std::uint8_t text_ivory[3];
    std::uint8_t subtitle[3];
    std::uint8_t wash[3];
}};
inline constexpr GrandleonTitlePalette grandleon_title_palette{{
    {_rgb_lit('panel_top')},
    {_rgb_lit('panel_bottom')},
    {_rgb_lit('panel_border')},
    {_rgb_lit('accent')},
    {_rgb_lit('text_ivory')},
    {_rgb_lit('subtitle_tint')},
    {_rgb_lit('wash')},
}};
inline constexpr bool grandleon_project_review_driver = {'true' if review_driver else 'false'};
inline constexpr char grandleon_project_game_id[] = {cpp_string(game_id)};
inline constexpr char grandleon_project_campaign_source[] = {cpp_string(campaign_id)};
inline constexpr char grandleon_project_save_base[] = {cpp_string(save_base)};
inline constexpr char grandleon_project_save_1p[] = {cpp_string(save_base + '_1p')};
inline constexpr char grandleon_project_save_2p[] = {cpp_string(save_base + '_2p')};
inline constexpr std::uint64_t grandleon_project_campaign_id = {stable_id(campaign_id)}ULL;
inline constexpr std::uint64_t grandleon_project_first_encounter_id = {stable_id(campaign_id + '/' + first_encounter)}ULL;
inline constexpr std::size_t grandleon_project_encounter_count = {len(encounters)}U;
inline constexpr std::size_t grandleon_project_max_map_cells = {max_map_cells}U;
inline constexpr std::size_t grandleon_project_max_visibility_cells = {max_visibility_cells}U;
inline constexpr std::size_t grandleon_project_max_apron_cells = {max(1, max_apron_cells)}U;
inline constexpr std::array<std::uint64_t, {len(encounters)}> grandleon_project_encounter_ids{{{{
    {','.join(str(stable_id(campaign_id + '/' + str(value.get('id')))) + 'ULL' for value in encounters)}
}}}};
inline constexpr std::array<const char*, {len(encounters)}> grandleon_project_backdrop_paths{{{{
    {','.join(cpp_string(path) for path in backdrop_paths)}
}}}};
inline constexpr std::array<const char*, {len(encounters)}> grandleon_project_backdrop_hq_paths{{{{
    {','.join(backdrop_hq_paths)}
}}}};
inline constexpr std::array<const char*, {len(dialogue_plates)}> grandleon_project_dialogue_plates{{{{
    {','.join(dialogue_plates)}
}}}};
inline constexpr std::array<const char*, {len(dialogue_hq_plates)}> grandleon_project_dialogue_hq_plates{{{{
    {','.join(dialogue_hq_plates)}
}}}};
inline constexpr bool grandleon_project_requires_scroll = {'true' if scroll else 'false'};
inline constexpr int grandleon_project_atlas_columns = {atlas_columns};
inline constexpr int grandleon_project_atlas_cell = {atlas_cell};
inline constexpr std::array<std::uint8_t, {len(slot_by_kind)}> grandleon_project_terrain_slots{{{{
    {','.join(str(value) + 'U' for value in slot_by_kind)}
}}}};
inline constexpr std::uint8_t grandleon_project_default_style = {int(manifest['defaultStyle'])}U;
inline constexpr std::uint8_t grandleon_project_default_figure = {int(manifest['defaultFigure'])}U;
struct GrandleonProjectDrawing final {{
    std::uint8_t style, figure, archetype, colour;
    bool directional;
    bool has_portrait;
}};
inline constexpr std::array<GrandleonProjectDrawing, {len(drawings)}> grandleon_project_drawings{{{{
{chr(10).join(drawing_rows)}
}}}};
"""
    (project_root / "src/user/GeneratedProject.hpp").write_text(header, encoding="utf-8")

    makefile = (
        "# Generated project sprite list.\n"
        "GRANDLEON_PROJECT_SPRITES := \\\n\t"
        + " \\\n\t".join(staged_sprites)
        + "\n"
    )
    (generated / "ProjectAssets.mk").write_text(makefile, encoding="utf-8")
    print(
        f"Pyrite project: {title} / {campaign_id}: {len(encounters)} battles, "
        f"{len(drawings)} drawings, {len(kinds)} terrain kinds",
        file=sys.stderr,
    )


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--project", type=Path, required=True)
    parser.add_argument("--art-manifest", type=Path)
    parser.add_argument("--project-root", type=Path)
    parser.add_argument("--check-features", action="store_true",
                        help="check required features before preparing a cartridge project")
    parser.add_argument("--review-driver", action="store_true",
                        help="enable automated input for emulator review builds only")
    args = parser.parse_args()
    if not args.check_features and (args.art_manifest is None or args.project_root is None):
        parser.error("--art-manifest and --project-root are required when preparing a project")
    try:
        if args.check_features:
            check_supported_features(json.loads(args.project.read_text(encoding="utf-8")))
        else:
            prepare(args.project, args.art_manifest, args.project_root, args.review_driver)
    except ProjectError as error:
        print(f"Nintendo 64 Pyrite export refused: {error}", file=sys.stderr)
        print("GRANDLEON_CONSOLE_DIAGNOSTIC " + json.dumps(str(error)), file=sys.stderr)
        return 2
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f"Nintendo 64 Pyrite export refused: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

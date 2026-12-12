#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Convert a neutral Grandleon scene manifest into Mipsync C data.

This is deliberately a Grandleon-side adapter.  The engine and package
runtime know nothing about Mipsync's structs, texture layout or cache limits.
"""

from __future__ import annotations

import argparse
from collections import Counter
import json
import math
from pathlib import Path
import re
import struct
import sys
from typing import NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
from texture_compression import encode_zero_runs, decode_zero_runs

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "platform/console_art"))
from scenery_style import FOREST_PALETTES, HOUSE_FAMILIES, document as scenery_style, house_at, house_image, grove_image, ground_image, materials as ground_materials
from settlement_scenery import load_models as load_settlement_models, placements as settlement_placements, modular_castle_placements
from stone_keep import load_keep, textured_part_mesh, face_normal, lit_colour, keep_vertex_tint
from landscape_paint import CUTOUT_BASE, ground_tint, model_tint, raised_tint, shade_model
from surface_bake import bake_tiles, channel_axis, channel_water, material_tile
from dialogue_backdrops import BACKDROP_NAMES, authored_plates
from title_logo import (
    quantize_title_logo_ci4,
    render_title_logo_rgba,
    resolve_backdrop,
    resolve_palette,
)

from PIL import Image, ImageDraw, ImageEnhance, ImageFilter, ImageOps


TERRAIN_NAMES = (
    "water", "road", "forest", "mountain", "sand", "snow", "swamp",
    "hills", "ruins", "grass", "farmland", "bamboo", "paved",
)
STYLE_NAMES = (
    "medieval", "scifi", "mythical", "nature", "sengoku", "undead",
    "pirates",
)
ARCHETYPE_NAMES = (
    "knight", "archer", "mage", "stormcaller", "healer", "commander",
    "rogue", "beast",
)
FIGURE_NAMES = ("first", "second")
COLOUR_NAMES = ("blue", "red", "green", "violet", "amber", "bone")
TEAM_COLOURS = (
    (0x23, 0x75, 0xA9), (0xB3, 0x48, 0x3F), (0x2C, 0x8A, 0x48),
    (0x6B, 0x42, 0xA3), (0xBC, 0x83, 0x25), (0x9E, 0x98, 0x86),
)
POLICIES = ("extend_edges", "fixed_terrain", "natural_blend")
RELIEF_MODES = ("flat", "smooth")
CELL_SOURCE_SIZE = 443
# The two 320x240 framebuffers occupy x=0..319.  The original adapter used
# only the upper-right 384x256 corner, leaving most of the PS1's actual texture
# space unavailable even though Mipsync already supports texture pages in both
# 256-line bands.  Keep the whole framebuffer-free strip available to the
# stage packer; individual textures still remain inside one 256-line page.
TEXTURE_X = 320
TEXTURE_Y = 0
TEXTURE_WIDTH = 704
TEXTURE_HEIGHT = 512
TEXTURE_PAGE_HEIGHT = 256
TEXTURE_DEPTH_BITS = 8
# One shared 256-colour stage palette keeps every texture page compatible
# while avoiding a separate 512-byte CLUT for every pose. The final VRAM row
# is outside all framebuffer rectangles and is reserved in TexturePacker.
CLUT_X = 768
CLUT_Y = 511
CLUT_COLOURS = 256
UNIT_POSES = (
    ("idle", 0, False, 64),
    ("move_contact", 2, False, 64),
    ("move_pass", 3, False, 64),
    # Indexed textures recover enough resident memory for full-size compass
    # poses. Board turns no longer drop to a visibly softer 32px cutout.
    ("move_north_contact", 2, True, 64),
    ("move_north_pass", 3, True, 64),
    ("move_south_contact", 6, True, 64),
    ("move_south_pass", 7, True, 64),
    ("attack", 5, False, 64),
    ("hurt", 7, False, 64),
)
UnitTextureIndices = tuple[int, int, int, int, int, int, int, int, int]
BOARD_UNIT_SCALE = (1.485, 2.09)
MAX_CACHE_VERTICES = 1024
MAX_CACHE_TOTAL = 1280  # Minimum pools; stage audits size them within hard limits.
MAX_CACHE_VERTEX_POOL = 4352  # Modular room grids; final 2 MiB reserves are checked at link time.
MAX_CACHE_TRIANGLE_POOL = 4096
SCROLL_SCENERY_BLOCK = 4
BAKED_SCROLL_CLUT_Y = 480
BAKED_SCROLL_MATERIAL = -120
SURFACE_BAKE_MATERIAL = -130
SURFACE_BAKE_CLUT_Y = 481
ROOF_MODELS = {"castle_roof", "visual_cover"}


class BakedScrollGeometryLimit(ValueError):
    """The optional ground layer exceeded the renderer's geometry budget."""


class SurfaceBakeGeometryLimit(ValueError):
    """Painted ground needs more projected vertices than the mesh can hold."""


class TextureCapacityLimit(ValueError):
    """The required texture atlas does not fit in the framebuffer-free strip."""


# Colour and proportions for the tiny low-poly forms embedded into each
# terrain page. The same bounded topology reads as reeds, rubble, crops,
# bamboo or rock. Forest crowns use a separate moving page batch.
TERRAIN_FORM_STYLES = (
    ((73, 130, 92), (0.28, 1.15, 0.28)),   # water reeds
    ((143, 127, 102), (0.62, 0.42, 0.54)), # road stone
    ((62, 121, 58), (0.72, 0.72, 0.72)),   # forest undergrowth
    ((154, 159, 155), (0.92, 1.42, 0.82)), # mountain outcrop
    ((213, 178, 105), (0.92, 0.48, 0.66)), # sand ridge
    ((199, 226, 231), (0.72, 1.05, 0.64)), # snow/ice
    ((91, 117, 62), (0.32, 1.28, 0.32)),   # swamp rushes
    ((126, 139, 92), (0.82, 1.02, 0.74)),  # hill rock
    ((135, 142, 139), (0.68, 0.62, 0.58)), # ruin rubble
    ((75, 143, 63), (0.64, 0.70, 0.64)),   # grass shrub
    ((202, 167, 69), (0.30, 1.18, 0.30)),  # crops
    ((83, 151, 68), (0.26, 2.05, 0.26)),   # bamboo
    ((155, 158, 153), (0.58, 0.34, 0.48)), # paved kerb
)

# Board-space height, where 64 mesh units equal one scene unit.  The values are
# deliberately shallow: they must read as a landscape without hiding units or
# turning an authored tactical tile into an apparent cliff.
TERRAIN_RELIEF_HEIGHTS = (
    -6, 0, 8, 28, 6, 11, -3, 19, 11, 3, 6, 10, 4,
)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("manifest", type=Path)
    parser.add_argument("repo_root", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--surroundings-policy", choices=POLICIES)
    parser.add_argument("--surroundings-seed", type=int, default=0x47A4D1E)
    parser.add_argument("--apron-depth", type=int)
    parser.add_argument("--terrain-relief", choices=RELIEF_MODES, default="smooth")
    parser.add_argument("--baked-scroll", action="store_true",
                        help="Try a baked ground layer on larger modular castles.")
    parser.add_argument("--scroll-texels-per-cell", type=int, choices=range(1, 7), default=6,
                        help="Cap the scroll-only ground resolution.")
    parser.add_argument("--surface-budget-reason", choices=("geometry", "ram", "vram"),
                        help="Use standard ground materials when the optional lighting bake exceeds a budget.")
    parser.add_argument("--standard-camera-budget", action="store_true",
                        help="Reserve geometry for normal board framing on unusually dense scenes.")
    return parser.parse_args()


def require_int(value: object, name: str, low: int, high: int) -> int:
    if not isinstance(value, int) or isinstance(value, bool) or not low <= value <= high:
        raise ValueError(f"{name} must be an integer from {low} through {high}")
    return value


def load_manifest(path: Path) -> dict[str, object]:
    document = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(document, dict):
        raise ValueError("scene manifest must be a JSON object")
    if document.get("schema") != "grandleon.mipsync.scene.v2":
        raise ValueError("unsupported scene manifest schema")
    if document.get("renderer") != "mipsync":
        raise ValueError("scene manifest is not marked for Mipsync")
    width = require_int(document.get("width"), "width", 1, 64)
    height = require_int(document.get("height"), "height", 1, 64)
    terrain = document.get("terrain")
    passability = document.get("passability")
    units = document.get("units")
    surroundings = document.get("surroundings")
    visibility = document.get("visual_visibility")
    if not isinstance(terrain, list) or len(terrain) != width * height:
        raise ValueError("terrain length does not match width times height")
    terrain_ids = document.get("terrain_ids")
    if terrain_ids is not None:
        if not isinstance(terrain_ids, list) or len(terrain_ids) != width * height:
            raise ValueError("terrain_ids length does not match the map")
        if any(not isinstance(value, str) or not value.isdecimal() or
               not 0 <= int(value) <= 0xFFFFFFFFFFFFFFFF for value in terrain_ids):
            raise ValueError("terrain_ids must contain unsigned 64-bit decimal strings")
    if not isinstance(passability, list) or len(passability) != width * height:
        raise ValueError("passability length does not match width times height")
    if not isinstance(units, list) or len(units) > 48:
        raise ValueError("units must be an array with at most 48 entries")
    if not isinstance(surroundings, dict):
        raise ValueError("surroundings must be an object")
    if not isinstance(visibility, dict):
        raise ValueError("visual_visibility must be an object")
    require_int(visibility.get("reveal_radius"), "reveal radius", 0, 8)
    hidden_cells = visibility.get("hidden_cells")
    if not isinstance(hidden_cells, list):
        raise ValueError("hidden_cells must be an array")
    if len(hidden_cells) > width * height:
        raise ValueError("hidden_cells exceeds the map")
    if len(set(hidden_cells)) != len(hidden_cells):
        raise ValueError("hidden_cells contains duplicates")
    for index, cell in enumerate(hidden_cells):
        require_int(cell, f"hidden_cells[{index}]", 0, width * height - 1)
    if not isinstance(document.get("simulation"), dict):
        raise ValueError("simulation must be an object")
    for index, kind in enumerate(terrain):
        require_int(kind, f"terrain[{index}]", 0, len(TERRAIN_NAMES) - 1)
    return document


def hash_cell(x: int, y: int, seed: int) -> int:
    value = (seed ^ ((x & 0xFFFF) * 0x45D9F3B) ^ ((y & 0xFFFF) * 0x119DE1F3)) & 0xFFFFFFFF
    value ^= value >> 16
    value = (value * 0x7FEB352D) & 0xFFFFFFFF
    value ^= value >> 15
    value = (value * 0x846CA68B) & 0xFFFFFFFF
    return (value ^ (value >> 16)) & 0xFFFFFFFF


def content_id(name: str) -> int:
    value = 14695981039346656037
    for byte in name.encode("utf-8"):
        value = ((value ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return value


def default_policy(mode: int) -> str:
    if mode == 3:
        return "fixed_terrain"
    if mode == 2:
        return "natural_blend"
    return "extend_edges"


def apron_kind(
    terrain: list[int], width: int, height: int, x: int, y: int,
    policy: str, fixed: list[int], seed: int,
) -> int:
    clamped_x = min(max(x, 0), width - 1)
    clamped_y = min(max(y, 0), height - 1)
    edge = terrain[clamped_y * width + clamped_x]
    if policy == "extend_edges":
        return edge
    roll = hash_cell(x, y, seed)
    if policy == "fixed_terrain":
        return fixed[roll % len(fixed)] if fixed else edge

    # Natural blend keeps the authored edge dominant, but occasionally borrows
    # a nearby edge cell. It is deterministic in world coordinates, so panning
    # or rebuilding a visible chunk cannot make the surroundings shimmer.
    # Sample one decision for a 2x2 world patch.  Cell-by-cell borrowing made
    # the infinite apron look like a noisy checkerboard and fragmented the
    # PS1 mesh into needless tiny runs.  Broad patches read as landscape and
    # remain deterministic while the camera scrolls.
    roll = hash_cell(x // 2, y // 2, seed)
    candidates = [edge, edge, edge]
    if x < 0 or x >= width:
        candidates.extend(
            terrain[yy * width + clamped_x]
            for yy in range(max(0, clamped_y - 2), min(height, clamped_y + 3))
        )
    if y < 0 or y >= height:
        candidates.extend(
            terrain[clamped_y * width + xx]
            for xx in range(max(0, clamped_x - 2), min(width, clamped_x + 3))
        )
    return candidates[roll % len(candidates)]


class TexturePacker:
    def __init__(self) -> None:
        # 8-word x 16-line grid eliminates 50-75% VRAM gutter waste on 4bpp
        # tiles and 80px combat strips while keeping clean 16px (8bpp) /
        # 32px (4bpp) UV alignment inside each 64-word PS1 texture page.
        self.column_words = 8
        self.row_lines = 16
        self.columns = TEXTURE_WIDTH // self.column_words
        self.rows = TEXTURE_HEIGHT // self.row_lines
        self.used = [[False] * self.columns for _ in range(self.rows)]
        palette_left = (CLUT_X - TEXTURE_X) // self.column_words
        palette_right = math.ceil(
            (CLUT_X - TEXTURE_X + CLUT_COLOURS) / self.column_words
        )
        # Reserve the entire y=480..511 CLUT band at x>=CLUT_X (rows 30..31)
        # plus the masonry CLUT row at (TEXTURE_X..TEXTURE_X+255, y=511).
        for palette_row in range(480 // self.row_lines, self.rows):
            for column in range(palette_left, palette_right):
                self.used[palette_row][column] = True
        for column in range(0, min(self.columns, 256 // self.column_words)):
            self.used[self.rows - 1][column] = True

    def place(self, width: int, height: int, depth_bits: int = 8) -> tuple[int, int]:
        page_width = 1024 // depth_bits
        if width > page_width or height > TEXTURE_PAGE_HEIGHT:
            raise ValueError("generated texture exceeds one PS1 texture page")
        width_words = math.ceil(width * depth_bits / 16)
        columns = math.ceil(width_words / self.column_words)
        rows = math.ceil(height / self.row_lines)
        for y in range(self.rows - rows + 1):
            pixel_y = TEXTURE_Y + y * self.row_lines
            if pixel_y // TEXTURE_PAGE_HEIGHT != (
                pixel_y + height - 1
            ) // TEXTURE_PAGE_HEIGHT:
                continue
            for x in range(self.columns - columns + 1):
                if any(self.used[yy][xx] for yy in range(y, y + rows) for xx in range(x, x + columns)):
                    continue
                pixel_x = TEXTURE_X + x * self.column_words
                page_word_offset = pixel_x & 63
                if page_word_offset + width_words > 64:
                    continue
                for yy in range(y, y + rows):
                    for xx in range(x, x + columns):
                        self.used[yy][xx] = True
                return pixel_x, pixel_y
        raise TextureCapacityLimit("generated textures exceed the framebuffer-free VRAM strip")


def opaque_psx_pixel(red: int, green: int, blue: int) -> int:
    value = (red >> 3) | ((green >> 3) << 5) | ((blue >> 3) << 10)
    return value or 1


def material_palette(rgb: Image.Image) -> tuple[tuple[int, int, int], ...]:
    """Pick and return actual opaque RGB555 colours for a 4-bit material."""
    limit = 15
    counts: Counter[int] = Counter()
    for count, pixel in rgb.getcolors(rgb.width * rgb.height):
        counts[opaque_psx_pixel(*pixel)] += count
    native = {
        word: tuple((value << 3) | (value >> 2)
                    for value in ((word >> shift) & 31 for shift in (0, 5, 10)))
        for word in sorted(counts)
    }

    def distance(a, b):
        return sum((x - y) ** 2 for x, y in zip(a, b))

    # Seed from median cut. Colliding centres share a slot, then the colours
    # with the largest weighted representation errors take the spare slots.
    centres = rgb.quantize(colors=limit, method=Image.Quantize.MEDIANCUT).getpalette()[:limit * 3]
    selected = list(dict.fromkeys(
        min(native, key=lambda word: distance(native[word], centres[i:i + 3]))
        for i in range(0, len(centres), 3)
    ))
    while len(selected) < min(limit, len(native)):
        selected.append(max(
            (word for word in native if word not in selected),
            key=lambda word: counts[word] * min(
                distance(native[word], native[other]) for other in selected),
        ))
    colours = tuple(native[word] for word in selected)
    return colours + (colours[-1],) * (limit - len(colours))


def shared_stage_palette(
    images: list[Image.Image],
    accents: tuple[tuple[int, int, int], ...] = (),
    *, native_environment: bool = False,
) -> tuple[tuple[tuple[int, int, int], ...], Image.Image]:
    """Build one deterministic 8-bpp palette for the complete stage.

    Index zero remains transparent. The remaining 255 colours are learned
    jointly from terrain, UI, every team colour and every animation pose, so
    page changes never need a palette upload and visual identity is retained.
    """
    visible: list[tuple[int, int, int]] = []
    for image in images:
        rgba = image.convert("RGBA")
        flattened = getattr(rgba, "get_flattened_data", None)
        pixels = flattened() if flattened is not None else rgba.getdata()
        for red, green, blue, alpha in pixels:
            if alpha >= 40:
                visible.append((red, green, blue))
    if not visible:
        raise ValueError("stage texture bank has no visible pixels")
    sample_width = 256
    sample_height = math.ceil(len(visible) / sample_width)
    sample = Image.new("RGB", (sample_width, sample_height), visible[-1])
    sample.putdata(visible + [visible[-1]] * (sample_width * sample_height - len(visible)))
    learned_count = CLUT_COLOURS - 1 - len(accents)
    quantized = sample.quantize(
        colors=learned_count,
        method=Image.Quantize.MEDIANCUT,
        dither=Image.Dither.NONE,
    )
    raw = list(quantized.getpalette() or [])
    fallback = raw[-3:] if len(raw) >= 3 else [255, 255, 255]
    while len(raw) < learned_count * 3:
        raw.extend(fallback)
    colours = tuple(
        (raw[index], raw[index + 1], raw[index + 2])
        for index in range(0, learned_count * 3, 3)
    ) + accents
    if native_environment:
        # The CLUT stores only five bits per channel. Keep the original median
        # cut clusters and spend duplicate hardware entries on missing tones.
        counts = Counter(opaque_psx_pixel(*pixel) for pixel in visible)
        selected = list(dict.fromkeys(opaque_psx_pixel(*rgb) for rgb in colours))

        def channels(word):
            return word & 31, (word >> 5) & 31, (word >> 10) & 31

        candidates = {word: channels(word) for word in sorted(counts) if word not in selected}
        errors = dict.fromkeys(candidates, 3000)
        fresh = selected
        while candidates and len(selected) < learned_count:
            for r, g, b in map(channels, fresh):
                for word, (x, y, z) in candidates.items():
                    distance = (r - x) ** 2 + (g - y) ** 2 + (b - z) ** 2
                    errors[word] = min(errors[word], distance)
            best = max(candidates, key=lambda word: counts[word] * errors[word])
            selected.append(best)
            del candidates[best]
            fresh = [best]
        selected.extend([selected[-1]] * (learned_count - len(selected)))
        colours = tuple(tuple((v << 3) | (v >> 2) for v in channels(word))
                        for word in selected)
    palette_image = Image.new("P", (1, 1))
    palette_image.putpalette(
        [channel for colour in colours for channel in colour] + list(colours[-1])
    )
    return colours, palette_image


def sight_stage_palette(accents: tuple[tuple[int, int, int], ...]):
    # Concealed art must leave visible colours unchanged when the stage loads.
    levels = (0, 51, 102, 153, 204, 255)
    cube = tuple((r, g, b) for r in levels for g in levels for b in levels)
    grey_count = CLUT_COLOURS - 1 - len(cube) - len(accents)
    greys = tuple((level,) * 3 for level in
                  (round(i * 255 / (grey_count + 1)) for i in range(1, grey_count + 1)))
    colours = cube + greys + accents
    palette = Image.new("P", (1, 1))
    palette.putpalette(
        [channel for colour in colours for channel in colour] + list(colours[-1])
    )
    return colours, palette


def build_combat_vfx_atlas() -> Image.Image:
    """Compact 64x64 grayscale atlas (packed as 4bpp STP additive = 2 KiB VRAM).
    Top-left (0..31, 0..31): Arcane / sanctuary rune circle.
    Top-right (32..63, 0..31): Gleaming tapered blade slash crescent.
    Bottom-left (0..31, 32..63): Feathered vertical lightning / energy column.
    Bottom-right top (32..63, 32..47): 8-ray starburst flare.
    Bottom-right bottom (32..63, 48..63): Feathered arrow / bolt streak.
    """
    image = Image.new("L", (64, 64), 0)
    px = image.load()
    # (0,0)-(31,31): Arcane / sanctuary rune circle
    for y in range(32):
        for x in range(32):
            dx = (x - 15.5) / 14.0
            dy = (y - 15.5) / 14.0
            r = (dx * dx + dy * dy) ** 0.5
            ang = math.atan2(dy, dx)
            outer = max(0.0, 1.0 - abs(r - 0.84) / 0.14)
            inner = max(0.0, 1.0 - abs(r - 0.56) / 0.11) * 0.75
            notches = max(0.0, math.cos(ang * 8.0)) if 0.52 <= r <= 0.90 else 0.0
            runes = notches * 0.65 * max(0.0, 1.0 - abs(r - 0.70) / 0.16)
            glow = max(0.0, 1.0 - abs(r - 0.72) / 0.28) * 0.25
            px[x, y] = round(max(0.0, min(1.0, outer + inner + runes + glow)) * 255)
    # (32,0)-(63,31): Curved blade slash crescent
    for y in range(32):
        for x in range(32, 64):
            dx = (x - 36.0) / 26.0
            dy = (y - 16.0) / 15.0
            r = (dx * dx + dy * dy) ** 0.5
            if 0.58 <= r <= 1.02 and dx > -0.1:
                t = (r - 0.58) / 0.44
                profile = 1.0 - abs(t - 0.68) / 0.68
                taper = max(0.0, 1.0 - abs(dy) * 0.92)
                px[x, y] = max(px[x, y], round(max(0.0, min(1.0, profile * taper * 1.45)) * 255))
    # (0,32)-(31,63): Feathered vertical lightning / energy column
    for y in range(32, 64):
        ly = (y - 32.0) / 31.0
        v_fade = math.sin(ly * math.pi) ** 0.45
        for x in range(32):
            dx = abs((x - 15.5) / 14.5)
            core = max(0.0, 1.0 - dx * 2.4) ** 1.3
            halo = max(0.0, 1.0 - dx * 1.15) ** 2.0 * 0.62
            wisp = 0.22 * max(0.0, math.cos((x - 15.5) * 0.75 + ly * 8.0)) * max(0.0, 1.0 - dx * 1.2)
            px[x, y] = round(max(0.0, min(1.0, (core + halo + wisp) * v_fade)) * 255)
    # (32,32)-(63,47): 8-ray starburst flare
    for y in range(32, 48):
        for x in range(32, 64):
            dx = (x - 47.5) / 14.0
            dy = (y - 39.5) / 7.0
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
                px[x, y] = round(max(0.0, min(1.0, core + axial * 0.85 + diag * 0.65)) * 255)
    # (32,48)-(63,63): Feathered arrow / bolt streak pointing right
    for y in range(48, 64):
        for x in range(32, 64):
            lx = x - 32
            ly = abs(y - 55.5)
            val = 0.0
            if 3 <= lx <= 29 and ly <= 1.2:
                val = max(val, (1.0 - ly / 1.4) * (0.65 + 0.35 * lx / 29.0))
            if 22 <= lx <= 30:
                tip = (30.5 - lx) * 0.48
                if ly <= tip:
                    val = max(val, (1.0 - ly / max(0.5, tip)) * 1.0)
            if 1 <= lx <= 9 and ly <= (10 - lx) * 0.45:
                val = max(val, 0.72 * (1.0 - abs(ly - (10 - lx) * 0.25) / 3.0))
            px[x, y] = round(max(0.0, min(1.0, val)) * 255)
    return image


def quantize_4bpp_opaque(image: Image.Image) -> tuple[list[int], list[int]]:
    """Quantize an RGB/RGBA image to 16 rich opaque PS1 BGR555 colours for 4bpp TIM."""
    rgb = image.convert("RGB")
    quantized = rgb.quantize(colors=16, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG)
    raw_pal = quantized.getpalette() or []
    psx_pal = []
    for i in range(16):
        r = raw_pal[i * 3] if i * 3 + 2 < len(raw_pal) else 0
        g = raw_pal[i * 3 + 1] if i * 3 + 2 < len(raw_pal) else 0
        b = raw_pal[i * 3 + 2] if i * 3 + 2 < len(raw_pal) else 0
        psx_pal.append(opaque_psx_pixel(r, g, b))
    flat = getattr(quantized, "get_flattened_data", None)
    indices = [int(v) & 15 for v in (flat() if flat is not None else quantized.getdata())]
    return indices, psx_pal


def build_cottage_wall_image() -> Image.Image:
    """64x32 half-timbered plaster wall: left (0..31) shuttered warm window, right (32..63) arched oak door + lantern."""
    img = Image.new("RGB", (64, 32), (228, 220, 206))
    px = img.load()
    for y in range(32):
        for x in range(64):
            grain = ((x * 17 + y * 29) % 11) - 5
            if y >= 26:
                mortar = (y == 26) or ((x + (y // 3) * 5) % 8 == 0)
                v = 112 if mortar else max(124, min(176, 152 + grain * 2))
                px[x, y] = (v, v - 2, v - 6)
            else:
                v = max(200, min(244, 228 + grain))
                px[x, y] = (v, v - 5, v - 13)
    oak = (96, 70, 48)
    oak_hi = (118, 88, 60)
    for y in range(26):
        for bx in (0, 1, 30, 31, 32, 33, 62, 63):
            px[bx, y] = oak if (bx & 1) == 0 else oak_hi
    for x in range(64):
        for by in (0, 1, 12, 24, 25):
            px[x, by] = oak if (by & 1) == 0 else oak_hi
    for y in range(6, 20):
        for x in range(8, 24):
            if x in (8, 9, 22, 23):
                px[x, y] = (86, 62, 42)
            elif x in (10, 21) or y in (6, 19) or x == 16 or y == 12:
                px[x, y] = (64, 46, 32)
            else:
                glow = 248 if y < 13 else 224
                px[x, y] = (glow, glow - 34, max(96, glow - 110))
    for y in range(9, 28):
        for x in range(42, 54):
            if y == 9 and (x < 44 or x > 51):
                continue
            if y == 10 and (x == 42 or x == 53):
                continue
            plank = ((x - 42) % 3 == 0)
            px[x, y] = (72, 50, 32) if plank else (112, 80, 50)
    for y in range(11, 16):
        for x in range(56, 60):
            px[x, y] = (252, 216, 112) if (57 <= x <= 58 and 12 <= y <= 14) else (136, 98, 48)
    return img


def build_cottage_roof_image() -> Image.Image:
    """64x32 overlapping pitched roof shingle/tile courses (tinted per house family/variant)."""
    img = Image.new("RGB", (64, 32), (210, 206, 200))
    px = img.load()
    for y in range(32):
        course = y // 5
        in_row = y % 5
        for x in range(64):
            tile_x = (x + (course & 1) * 4) % 8
            grain = ((x * 13 + y * 23) % 13) - 6
            if in_row == 4 or tile_x == 0:
                val = 148 + grain
            elif in_row == 0:
                val = 236 + grain
            else:
                val = 204 + grain
            val = max(120, min(248, val))
            px[x, y] = (val, val - 2, val - 4)
    return img


def resolve_painted_portrait_path(repo: Path, style: int, archetype: int, figure: int) -> Path | None:
    style_names = ("medieval", "scifi", "mythical", "nature", "sengoku", "undead", "pirates")
    archetype_names = ("knight", "archer", "mage", "stormcaller", "healer", "commander", "rogue", "beast")
    if not (0 <= style < len(style_names) and 0 <= archetype < len(archetype_names)):
        return None
    gender = "male" if figure == 0 else "female"
    candidate = repo / "platform/godot/project/art/portraits" / f"{style_names[style]}_{archetype_names[archetype]}_{gender}_portrait.png"
    return candidate if candidate.is_file() else None


def tim_words_4bpp_indexed(
    indices: list[int], width: int, height: int,
    x: int, y: int,
    psx_palette: list[int],
    palette_x: int, palette_y: int,
    include_palette: bool = True,
) -> list[int]:
    pixels = bytearray()
    for row in range(height):
        start = row * width
        row_indices = list(indices[start:start + width])
        row_indices.extend([0] * (-len(row_indices) % 4))
        pixels.extend(row_indices[i] | (row_indices[i + 1] << 4)
                      for i in range(0, len(row_indices), 2))
    data = bytearray(struct.pack("<II", 0x10, 0 | (8 if include_palette else 0)))
    if include_palette:
        data.extend(struct.pack("<IHHHH", 12 + len(psx_palette) * 2,
                                palette_x, palette_y, len(psx_palette), 1))
        data.extend(struct.pack(f"<{len(psx_palette)}H", *psx_palette))
    width_words = math.ceil(width * 4 / 16)
    data.extend(struct.pack("<IHHHH", 12 + len(pixels),
                            x, y, width_words, height))
    data.extend(pixels)
    if len(data) % 4:
        data.extend(b"\0" * (4 - len(data) % 4))
    return list(struct.unpack(f"<{len(data) // 4}I", data))


def tim_words(
    image: Image.Image, x: int, y: int, cutout: bool,
    colours: tuple[tuple[int, int, int], ...], palette_image: Image.Image,
    include_palette: bool = True,
    depth_bits: int = 8, palette_slot: int = 0,
    palette_row: int = CLUT_Y,
    font_palette: bool = False, palette_column: int = CLUT_X,
) -> list[int]:
    rgba = image.convert("RGBA")
    palette_size = 256
    palette_x, palette_y = palette_column, palette_row
    if font_palette:
        if depth_bits != 4:
            raise ValueError("font palette requires 4-bit texture storage")
        # Entry 1: pure white foreground; Entry 2: dark slate 1px drop shadow.
        colours = ((255, 255, 255), (24, 30, 42)) + ((255, 255, 255),) * 13
        palette_image = Image.new("P", (1, 1))
        palette_image.putpalette([255, 255, 255] * 256)
        palette_size = 16
        palette_x, palette_y = CLUT_X, CLUT_Y - 3
        include_palette = True
    elif depth_bits == 4:
        colours = material_palette(rgba.convert("RGB"))
        palette_image = Image.new("P", (1, 1))
        palette_image.putpalette([c for colour in colours for c in colour] + list(colours[-1]) * 241)
        palette_size = 16
        palette_x, palette_y = CLUT_X + palette_slot * 16, CLUT_Y - 1
        include_palette = True
    indexed = rgba.convert("RGB").quantize(
        palette=palette_image, dither=Image.Dither.FLOYDSTEINBERG,
    )
    indexed_flattened = getattr(indexed, "get_flattened_data", None)
    alpha = rgba.getchannel("A")
    alpha_flattened = getattr(alpha, "get_flattened_data", None)
    source_indices = list(
        indexed_flattened() if indexed_flattened is not None else indexed.getdata()
    )
    source_alpha = list(
        alpha_flattened() if alpha_flattened is not None else alpha.getdata()
    )
    pixels = bytearray()
    if font_palette:
        grid = [
            0 if source_alpha[offset] < 40 else 1
            for offset in range(rgba.width * rgba.height)
        ]
        # Bake a 1px bottom-right shadow (index 2) into unoccupied pixels inside
        # each 8x12 cell while keeping column 7 strictly blank for +7 advance.
        for cell_y in range(0, rgba.height, 12):
            for cell_x in range(0, rgba.width, 8):
                for ly in range(11):
                    for lx in range(6):
                        src = (cell_y + ly) * rgba.width + (cell_x + lx)
                        dst = (cell_y + ly + 1) * rgba.width + (cell_x + lx + 1)
                        if grid[src] == 1 and grid[dst] == 0:
                            grid[dst] = 2
        for row in range(rgba.height):
            start = row * rgba.width
            row_indices = grid[start:start + rgba.width]
            texels_per_word = 16 // depth_bits
            row_indices.extend([0] * (-len(row_indices) % texels_per_word))
            pixels.extend(row_indices[i] | (row_indices[i + 1] << 4)
                          for i in range(0, len(row_indices), 2))
    else:
        for row in range(rgba.height):
            start = row * rgba.width
            row_indices = []
            for column in range(rgba.width):
                offset = start + column
                row_indices.append(
                    0 if cutout and source_alpha[offset] < 40
                    else min(source_indices[offset], palette_size - 2) + 1
                )
            texels_per_word = 16 // depth_bits
            row_indices.extend([0] * (-len(row_indices) % texels_per_word))
            if depth_bits == 4:
                pixels.extend(row_indices[i] | (row_indices[i + 1] << 4)
                              for i in range(0, len(row_indices), 2))
            else:
                pixels.extend(row_indices)
    palette = [0, *(opaque_psx_pixel(*colour) for colour in colours)]
    mode = 0 if depth_bits == 4 else 1
    data = bytearray(struct.pack("<II", 0x10, mode | (8 if include_palette else 0)))
    if include_palette:
        data.extend(struct.pack("<IHHHH", 12 + len(palette) * 2,
                                palette_x, palette_y, len(palette), 1))
        data.extend(struct.pack(f"<{len(palette)}H", *palette))
    width_words = math.ceil(rgba.width * depth_bits / 16)
    data.extend(struct.pack("<IHHHH", 12 + len(pixels),
                            x, y, width_words, rgba.height))
    data.extend(pixels)
    if len(data) % 4:
        data.extend(b"\0" * (4 - len(data) % 4))
    return list(struct.unpack(f"<{len(data) // 4}I", data))


def c_words(words: list[int]) -> str:
    lines = []
    for offset in range(0, len(words), 8):
        lines.append("    " + ", ".join(f"0x{word:08x}u" for word in words[offset:offset + 8]) + ",")
    return "\n".join(lines)


def pose_anchor(image: Image.Image):
    alpha = image.getchannel("A").point(lambda value: 255 if value >= 40 else 0)
    bounds = alpha.getbbox()
    if bounds is None:
        raise ValueError("character pose has no visible pixels")
    left, top, right, bottom = bounds
    height = bottom - top
    torso = alpha.crop((left, top + height // 3, right, top + max(1, height * 2 // 3)))
    columns = list(torso.resize((torso.width, 1), Image.Resampling.BOX).getdata())
    half_mass = sum(columns) / 2
    mass = 0
    for x, coverage in enumerate(columns):
        mass += coverage
        if mass >= half_mass and coverage:
            return bounds, left + x + 0.5
    return bounds, (left + right) / 2


def walk_registration(images: list[Image.Image], side: int):
    anchors = [pose_anchor(image) for image in images]
    max_half_width = max(max(centre - bounds[0], bounds[2] - centre) for bounds, centre in anchors)
    max_height = max(bounds[3] - bounds[1] for bounds, _ in anchors)
    scale = min((side - 4) / (2 * max_half_width), (side - 2) / max_height)
    return [(bounds, centre, scale) for bounds, centre in anchors]


def combat_registration(image, side, idle_scale):
    bounds, torso = pose_anchor(image)
    left, top, right, bottom = bounds
    scale = min(idle_scale, (side - 4) / (right - left), (side - 2) / (bottom - top))
    # A fully extended weapon may cross the idle frame. Move the torso only
    # as far as necessary to keep both silhouette edges inside the gutter.
    half_span = (side / 2 - 2) / scale
    anchor = min(max(torso, right - half_span), left + half_span)
    return bounds, anchor, scale


def fitted_cutout(image: Image.Image, side: int = 64, registration=None) -> Image.Image:
    source = image.convert("RGBA")
    if registration is None:
        bounds = source.getchannel("A").getbbox()
        if bounds is None:
            raise ValueError("cutout source has no visible pixels")
        scale = min((side - 4) / (bounds[2] - bounds[0]), (side - 2) / (bounds[3] - bounds[1]))
        centre = (bounds[0] + bounds[2]) / 2
    else:
        bounds, centre, scale = registration
    crop = source.crop(bounds)
    crop = crop.resize(
        (max(1, round(crop.width * scale)), max(1, round(crop.height * scale))),
        Image.Resampling.LANCZOS,
    )
    crop_alpha = crop.getchannel("A")
    colour = ImageEnhance.Contrast(crop.convert("RGB")).enhance(1.08)
    colour = ImageEnhance.Color(colour).enhance(1.06)
    colour = ImageEnhance.Sharpness(colour).enhance(1.3)
    crop = colour.convert("RGBA")
    crop.putalpha(crop_alpha)
    result = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    # Grounding comes from true ground-plane ABR=2 subtractive shadows rendered
    # at terrain height in scene_adapter.c, keeping sprite silhouettes clean even
    # during mid-air hops and attack lunges.
    placement = (round(side / 2 - (centre - bounds[0]) * scale), side - crop.height)
    # A one-pixel silhouette survives affine nearest-neighbour sampling much
    # better than the soft alpha fringe in the high-resolution source art.
    outline = Image.new("RGBA", crop.size, (18, 22, 29, 255))
    outline.putalpha(crop.getchannel("A").filter(ImageFilter.MaxFilter(3)))
    result.alpha_composite(outline, placement)
    result.alpha_composite(crop, placement)
    result.putalpha(result.getchannel("A").point(lambda value: 255 if value >= 40 else 0))
    return result


def shifted_colour(
    colour: tuple[int, int, int], numerator: int,
) -> tuple[int, int, int]:
    return tuple(
        max(0, min(255, channel * numerator // 100)) for channel in colour
    )


def blended_colour(
    first: tuple[int, int, int], second: tuple[int, int, int],
    second_weight: int,
) -> tuple[int, int, int]:
    return tuple(
        (left * (100 - second_weight) + right * second_weight) // 100
        for left, right in zip(first, second)
    )


def terrain_colours(repo: Path, kind: int, theme: int = 0) -> tuple:
    base = tuple(ground_materials(repo)["palettes"][theme][kind])
    return base, shifted_colour(base, 90), shifted_colour(base, 110)


def terrain_image(repo: Path, kind: int, theme: int = 0, castle_paving: bool = False) -> Image.Image:
    source = ground_image(repo, kind, theme)
    image = Image.new("RGB", (128, 32))
    tile = source.resize((32, 32), Image.Resampling.LANCZOS)
    for variant in range(4):
        # Keep the full Godot tile: quarter crops magnify paving fourfold.
        rotated = tile.transpose((Image.Transpose.FLIP_LEFT_RIGHT,
                                  Image.Transpose.FLIP_TOP_BOTTOM,
                                  Image.Transpose.ROTATE_180)[variant - 1]) if variant else tile
        if castle_paving and kind == 12:
            # Keep the four reusable atlas tiles free of high-frequency detail.
            tones = (239, 254, 273, 254)
            left = (tones[variant],) * 3
            right = (tones[(variant + 1) % 4],) * 3
            rotated = paint_ground_tile(rotated, (left, right, left, right))
        image.paste(rotated, (variant * 32, 0))
    return image


def bake_surface_patches(repo, floor_groups, tiles, theme, side, board_atlas=None, castle_paving=False):
    """Use the original floor quad spans so the terrain submits the same faces."""
    patches = []
    for _key, cells in floor_groups:
        for x, y, kind, authored, width, height in cells:
            points = [(cx, cy) for cy in range(y, y + height) for cx in range(x, x + width)]
            if not authored or not any(point in tiles for point in points):
                continue
            patch = Image.new("RGB", (width * side, height * side))
            original = material_tile(repo, kind, theme, side)
            for cx, cy in points:
                tile = tiles.get((cx, cy), original)
                if castle_paving and kind == 12:
                    tile = paint_ground_tile(tile, castle_paving_colours(cx, cy))
                patch.paste(tile, ((cx - x) * side, (cy - y) * side))
            patches.append(((x, y, width, height), patch))
    pages = []
    placements = {}
    if board_atlas is not None and patches:
        # Keep neighbouring ground UVs continuous to reuse projected vertices
        # while the camera moves. Keep the unused texels close to the ground
        # palette in case affine sampling strays across a patch seam.
        page = Image.new("RGB", board_atlas, (113, 136, 82))
        filled = Image.new("1", page.size)
        for (x, y, _, _), patch in patches:
            u, v = x * side, y * side
            page.paste(patch, (u, v))
            filled.paste(1, (u, v, u + patch.width, v + patch.height))
        for (x, y, width, height), patch in patches:
            u0, v0 = x * side, y * side
            u1 = min((x + width) * side, page.width - 1)
            v1 = min((y + height) * side, page.height - 1)
            # Copy the outer edge into the adjoining texel when the next
            # ground patch will use a different material or the live water.
            for v in range(v0, v1 + 1):
                if not filled.getpixel((u1, v)):
                    page.putpixel((u1, v), patch.getpixel((patch.width - 1, min(v - v0, patch.height - 1))))
            for u in range(u0, u1 + 1):
                if not filled.getpixel((u, v1)):
                    page.putpixel((u, v1), patch.getpixel((min(u - u0, patch.width - 1), patch.height - 1)))
            placements[x, y, width, height] = 0, ((u0, v0), (u1, v0), (u0, v1), (u1, v1))
        return [page], placements
    page_width = 128
    page_height = 128
    x = y = row_height = 0
    for key, patch in sorted(patches, key=lambda item: (-item[1].height, -item[1].width, item[0])):
        if x + patch.width > page_width:
            x = 0
            y += row_height
            row_height = 0
        if not pages or y + patch.height > page_height:
            pages.append(Image.new("RGB", (page_width, page_height)))
            x = y = row_height = 0
        pages[-1].paste(patch, (x, y))
        uv = ((x, y), (x + patch.width - 1, y), (x, y + patch.height - 1),
              (x + patch.width - 1, y + patch.height - 1))
        placements[key] = len(pages) - 1, uv
        x += patch.width
        row_height = max(row_height, patch.height)
    return pages, placements


def unit_cutout(
    repo: Path, unit: dict[str, object], profiles: dict[str, object],
    pose: int, directional: bool = False,
) -> Image.Image:
    style_index = require_int(unit.get("style"), "unit style", 0, len(STYLE_NAMES) - 1)
    archetype_index = require_int(unit.get("archetype"), "unit archetype", 0, len(ARCHETYPE_NAMES) - 1)
    figure_index = require_int(unit.get("figure"), "unit figure", 0, len(FIGURE_NAMES) - 1)
    colour_index = require_int(unit.get("colour"), "unit colour", 0, len(COLOUR_NAMES) - 1)
    key = f"{ARCHETYPE_NAMES[archetype_index]}|*|{STYLE_NAMES[style_index]}|{FIGURE_NAMES[figure_index]}"
    binding = profiles.get(key)
    if not isinstance(binding, dict):
        raise ValueError(f"Godot graphics profile has no character binding {key!r}")
    sheet_binding = binding.get("directionalSheet") if directional else binding
    if not isinstance(sheet_binding, dict):
        raise ValueError(f"Godot graphics profile has no directional binding {key!r}")

    def resource(value: object) -> Path:
        text = str(value)
        if not text.startswith("res://"):
            raise ValueError(f"character resource is not project-relative: {text!r}")
        return repo / "platform/godot/project" / text.removeprefix("res://")

    left = pose % 4 * CELL_SOURCE_SIZE
    top = pose // 4 * CELL_SOURCE_SIZE
    bounds = (left, top, left + CELL_SOURCE_SIZE, top + CELL_SOURCE_SIZE)
    with Image.open(resource(sheet_binding.get("path"))) as sheet:
        source = sheet.convert("RGBA").crop(bounds)
    with Image.open(resource(sheet_binding.get("teamMaskPath"))) as sheet:
        mask = sheet.convert("RGBA").crop(bounds).getchannel("A")
    team = TEAM_COLOURS[colour_index]
    gray = ImageOps.grayscale(source)
    tinted = ImageOps.colorize(
        gray, tuple(max(0, channel // 5) for channel in team),
        tuple(min(255, channel + (255 - channel) * 3 // 4) for channel in team),
    ).convert("RGBA")
    tinted.putalpha(source.getchannel("A"))
    return Image.composite(tinted, source, mask)


class ScrollGroundPage(NamedTuple):
    image: Image.Image
    left: int
    top: int
    right: int
    bottom: int
    pixels_per_cell: int


def pack_vertex_tint(colour: tuple[int, int, int]) -> int:
    channels = tuple((value + 8) // 16 for value in colour)
    if channels == (16, 16, 16):
        return 0
    red, green, blue = channels
    return (red << 10) | (green << 5) | blue


def terrain_mesh_flags(vertices) -> str:
    flags = "PS1_MESH_FLAG_TERRAIN"
    if any(vertex[3] for vertex in vertices):
        flags += " | PS1_MESH_FLAG_VERTEX_TINT"
    return flags


def castle_paving_colours(x, y):
    """Sample a broad stone tint at shared tile corners in board coordinates."""
    def sample(cx, cy):
        gx, u = divmod(cx, 3)
        gy, v = divmod(cy, 3)
        def tone(px, py):
            return 236 + hash_cell(px, py, 7619) % 41
        top = tone(gx, gy) * (3 - u) + tone(gx + 1, gy) * u
        bottom = tone(gx, gy + 1) * (3 - u) + tone(gx + 1, gy + 1) * u
        return ((top * (3 - v) + bottom * v + 4) // 9,) * 3

    return sample(x, y), sample(x + 1, y), sample(x, y + 1), sample(x + 1, y + 1)


def paint_ground_tile(tile, corners):
    """Rasterize the corner colours into a ground texture."""
    pixels = tile.load()
    width, height = tile.size
    scale = 4 * width * height
    painted = tile.copy()
    output = painted.load()
    for y in range(height):
        v = 2 * y + 1
        opposite_v = 2 * height - v
        for x in range(width):
            u = 2 * x + 1
            opposite_u = 2 * width - u
            weights = (opposite_u * opposite_v, u * opposite_v, opposite_u * v, u * v)
            tint = tuple(sum(value * weight for value, weight in zip(colour, weights)) // scale
                         for colour in zip(*corners))
            output[x, y] = tuple(min(255, (value * light + 128) // 256)
                                 for value, light in zip(pixels[x, y], tint))
    return painted


def bake_scroll_ground(repo, width, height, apron, terrain, theme, paint=None, surface_tiles=None,
                       max_texels=6):
    # Use four indexed pages. Split on cell boundaries and fit each page
    # within the PS1's 128-texel limit for 8-bit textures.
    total_width, total_height = width + 2 * apron, height + 2 * apron
    x_edges = (-apron, -apron + (total_width + 1) // 2, width + apron)
    y_edges = (-apron, -apron + (total_height + 1) // 2, height + apron)
    pixels = min(max_texels, 126 // ((max(total_width, total_height) + 1) // 2))
    materials = {
        kind: ground_image(repo, kind, theme).convert("RGB").resize(
            (pixels, pixels), Image.Resampling.BOX)
        for kind in set(terrain.values())
    }
    mirrored = {kind: tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
                for kind, tile in materials.items()}
    pages = []
    for top, bottom in zip(y_edges, y_edges[1:]):
        for left, right in zip(x_edges, x_edges[1:]):
            u, v = (right - left) * pixels, (bottom - top) * pixels
            image = Image.new("RGB", (u + (u & 1), v))
            for y in range(top, bottom):
                for x in range(left, right):
                    kind = terrain[x, y]
                    tiles = mirrored if hash_cell(x, y, 797) & 1 else materials
                    tile = tiles[kind]
                    if surface_tiles and (x, y) in surface_tiles:
                        tile = surface_tiles[x, y].resize((pixels, pixels), Image.Resampling.BOX)
                        # Keep narrow banks and lane edges legible in motion
                        # without reintroducing fine material noise.
                        tile = tile.filter(ImageFilter.UnsharpMask(radius=0.7, percent=95, threshold=10))
                    corners = tuple(paint[point] for point in
                        ((x, y), (x + 1, y), (x, y + 1), (x + 1, y + 1))) if paint else None
                    if kind == 12:
                        paving = castle_paving_colours(x, y)
                        corners = tuple(tuple((value * tint + 128) // 256 for value, tint in zip(corner, shade))
                                        for corner, shade in zip(corners, paving)) if corners else paving
                    if corners:
                        tile = paint_ground_tile(tile, corners)
                    image.paste(tile, ((x - left) * pixels, (y - top) * pixels))
            if u & 1:
                image.paste(image.crop((u - 1, 0, u, v)), (u, 0))
            pages.append(ScrollGroundPage(image, left, top, right, bottom, pixels))
    return tuple(pages)


def baked_floor_mesh(pages, first_texture, width, height, relief, lifts, ground_paint=None):
    vertices, uvs, faces = [], [], []
    for index, (_, left, top, right, bottom, pixels) in enumerate(pages):
        # Finer subdivision in depth limits affine texture stretching. Keep
        # the same height samples along the edges of adjoining pages.
        xs = list(range(left, right, 4)) + [right]
        ys = list(range(top, bottom, 2)) + [bottom]
        row_heights = [tuple(corner_relief(x, y, lifts) if relief == "smooth" else 0 for x in xs)
                       for y in ys]
        rows = list(range(len(ys)))
        if pixels <= 4:
            # At compact texture density, merge two rows wherever the new
            # quads describe the same plane. Keep the old sampling on banks
            # and slopes, where larger triangles could bury unit feet.
            for middle in range(1, len(ys) - 1, 2):
                if ys[middle] - ys[middle - 1] != ys[middle + 1] - ys[middle]:
                    continue
                low, mid, high = row_heights[middle - 1:middle + 2]
                rise = high[0] - low[0]
                if all(c - a == rise and 2 * b == a + c for a, b, c in zip(low, mid, high)):
                    rows.remove(middle)
        first = len(vertices)
        for row in rows:
            y = ys[row]
            for x, lift in zip(xs, row_heights[row]):
                paint = ground_paint.get((x, y), 0) if ground_paint else 0
                vertices.append(((x * 2 - width) * 64, lift, (height - y * 2) * 64, paint))
                uvs.append((min((x - left) * pixels, (right - left) * pixels - 1),
                            min((y - top) * pixels, (bottom - top) * pixels - 1)))
        for row in range(len(rows) - 1):
            for col in range(len(xs) - 1):
                a = first + row * len(xs) + col
                b = a + len(xs)
                material = (first_texture + index, 255, 255, 255, 255)
                faces.extend(((a, a + 1, b, *material), (b, a + 1, b + 1, *material)))
    return vertices, uvs, faces


def write_textures(
    output: Path, repo: Path, terrain_kinds: list[int], units: list[dict[str, object]],
    map_id: str = "0", speakers: list[dict[str, object]] | None = None,
    castle: bool = False, houses: bool = False, theme: int = 0, grove: bool = False,
    house_drawings: tuple[int, ...] = (),
    baked_ground: tuple[ScrollGroundPage, ...] = (),
    surface_pages=(),
    river_channel=None,
    dialogue_backdrops=(),
    allied_sight: bool = False,
    title_logo_rgba: Image.Image | None = None,
    title_backdrop_id: str = "auto_stage",
    title_palette: dict[str, tuple[int, int, int]] | None = None,
    cottages_3d: bool = False,
) -> tuple[
    dict[int, int], dict[tuple[int, int, int, int], UnitTextureIndices],
    int, dict[str, object], dict[int, int],
]:
    profiles_path = repo / "platform/godot/project/content/graphics_profiles.json"
    profiles = json.loads(profiles_path.read_text(encoding="utf-8"))["profiles"]["voxel-sprites"]["assets"]["characterSprites"]
    packer = TexturePacker()
    textures: list[tuple[str, Image.Image, bool, int, int]] = []
    terrain_indices: dict[int, int] = {}
    unit_indices: dict[
        tuple[int, int, int, int], UnitTextureIndices
    ] = {}

    stage_palette_samples = {}
    for kind in sorted(set(terrain_kinds)):
        texture = terrain_image(repo, kind, theme, castle_paving=castle)
        if kind == 0 and river_channel:
            water = channel_water(32)
            for variant in range(4):
                texture.paste(water, (variant * 32, 0))
            # Water has a private CLUT. Keep its original colour weights when
            # deriving the independent palette used for actors and props.
            stage_palette_samples["terrain_water"] = texture
            texture = texture.copy()
            for variant in range(1, 4):
                swatch = water.copy()
                # Vary the interior wave phase while leaving the four edges
                # and bank colours unchanged at every join.
                for row in range(1, 31):
                    for column in range(1, 31):
                        envelope = math.sin(math.pi * row / 31) * math.sin(math.pi * column / 31)
                        offset = round((0, -5, 4, 8)[variant] * envelope)
                        swatch.putpixel((column, row), water.getpixel((column, (row + offset) % 32)))
                texture.paste(swatch, (variant * 32, 0))
        textures.append((f"terrain_{TERRAIN_NAMES[kind]}", texture, False, 0, 0))
        terrain_indices[kind] = len(textures)

    # Small material swatches give native terrain forms surface detail at
    # every viewing distance, without adding an entity or another polygon.
    # Face colours supply bark, foliage and stone hues. Neutral detail avoids
    # multiplying two coloured surfaces and muddying those authored colours.
    for material, base in ((-1, (226, 224, 220)), (-2, (222, 228, 218)),
                           (-3, (226, 226, 224))):
        swatch = Image.new("RGBA", (32, 32), (*base, 255))
        pixels = swatch.load()
        for y in range(32):
            for x in range(32):
                roll = hash_cell(x, y, 0x505331 + material)
                grain = (roll % 23) - 11
                if material == -1:
                    # Deep vertical fissured bark ridges and warm sunlit ribs.
                    col = (x + y // 8) % 6
                    grain += -42 if col == 0 else (-20 if col == 5 else (22 if col in (2, 3) else 0))
                elif material == -2:
                    # Crisp overlapping sunlit leaf tufts over deep shadowed pockets.
                    leaf_x = (x + (y // 8 & 1) * 4) % 8 - 4
                    leaf_y = y % 8 - 4
                    radius = 2 * leaf_x * leaf_x + leaf_y * leaf_y
                    if radius < 14:
                        grain += 30 if leaf_y < 0 else 12
                    elif radius < 23:
                        grain += 14 if leaf_y < 0 else -6
                    else:
                        grain -= 38
                else:
                    # Beveled ashlar stone / heavy timber joints.
                    row_seam = (y % 8) == 0
                    row_bevel = (y % 8) == 1
                    col_seam = ((x + (y // 8) * 7) % 16) == 0
                    if row_seam or col_seam:
                        grain -= 52
                    elif row_bevel:
                        grain += 22
                pixels[x, y] = tuple(max(96, min(255, c + grain)) for c in base) + (255,)
        textures.append((f"form_material_{-material}", swatch, False, 0, 0))
        terrain_indices[material] = len(textures)

    if castle:
        stone = Image.open(repo / "platform/console_art/stone_keep_masonry.png").convert("RGBA")
        stone = stone.resize((32, 32), Image.Resampling.BOX)
        masonry = Image.new("RGBA", (128, 128))
        for y in range(0, 128, 32):
            for x in range(0, 128, 32):
                masonry.paste(stone, (x, y))
        textures.append(("form_material_4", masonry, False, 0, 0))
        terrain_indices[-4] = len(textures)

    if houses:
        for drawing in (house_drawings or tuple(range(4))):
            textures.append((f"scenery_house_{drawing}", house_image(repo,drawing,96), True, 0, 0))
            terrain_indices[-10-drawing] = len(textures)

    cottage_3d_tex: dict[int, tuple[list[int], list[int], int, int]] = {}
    if cottages_3d:
        cw_img = build_cottage_wall_image()
        cr_img = build_cottage_roof_image()
        cw_idx, cw_pal = quantize_4bpp_opaque(cw_img)
        cr_idx, cr_pal = quantize_4bpp_opaque(cr_img)
        cottage_3d_tex[len(textures)] = (cw_idx, cw_pal, 0, 482)
        textures.append(("cottage_3d_wall", cw_img.convert("RGBA"), False, 0, 0))
        terrain_indices[-101] = len(textures)
        cottage_3d_tex[len(textures)] = (cr_idx, cr_pal, 16, 482)
        textures.append(("cottage_3d_roof", cr_img.convert("RGBA"), False, 0, 0))
        terrain_indices[-102] = len(textures)

    if grove:
        textures.append(("scenery_grove", grove_image(repo, 96, theme), True, 0, 0))
        terrain_indices[-100] = len(textures)

    for unit in units:
        key = (
            int(unit["style"]), int(unit["archetype"]), int(unit["figure"]),
            int(unit["colour"]),
        )
        if key in unit_indices:
            continue
        drawing = len(unit_indices)
        pose_indices = []
        cutouts = [unit_cutout(repo, unit, profiles, pose, directional)
                   for _name, pose, directional, _side in UNIT_POSES]
        # Board idle and the six directional walk poses share a body scale.
        registrations = walk_registration(cutouts[:7], UNIT_POSES[0][3])
        for index, (pose_name, _pose, _directional, side) in enumerate(UNIT_POSES):
            registration = registrations[index] if index < len(registrations) else combat_registration(
                cutouts[index], side, registrations[0][2])
            texture = fitted_cutout(cutouts[index], side, registration)
            if index >= len(registrations):
                # Sample colour at the pose's native fit. Its screen framing
                # should not rebalance the shared palette of idle units or props.
                stage_palette_samples[f"unit_{drawing}_{pose_name}"] = fitted_cutout(cutouts[index], side)
            textures.append((
                f"unit_{drawing}_{pose_name}", texture, True, 0, 0,
            ))
            pose_indices.append(len(textures))
        unit_indices[key] = tuple(pose_indices)  # type: ignore[assignment]

    # Pack dedicated 48x64 4bpp painted hero bust portraits for speaking characters
    # (CLUTs stored in the unused x=0..255, y=486..511 strip below framebuffers).
    speaker_indices: dict[int, int] = {}
    portrait_variants: dict[tuple[int, int, int, int], int] = {}
    painted_portraits: dict[int, tuple[list[int], list[int], int, int]] = {}
    painted_by_key: dict[tuple[int, int, int], int] = {}
    for speaker in speakers or []:
        style_i = int(speaker["style"])
        arch_i = int(speaker["archetype"])
        fig_i = int(speaker["figure"])
        col_i = int(speaker["colour"])
        key = (style_i, arch_i, fig_i, col_i)
        p_key = (style_i, arch_i, fig_i)
        portrait_path = None if allied_sight else resolve_painted_portrait_path(repo, style_i, arch_i, fig_i)
        if portrait_path is not None:
            if p_key in painted_by_key:
                texture_index = painted_by_key[p_key]
            else:
                with Image.open(portrait_path) as src_p:
                    bust = ImageOps.fit(src_p.convert("RGB"), (48, 64), Image.Resampling.LANCZOS, centering=(0.5, 0.35))
                p_idx_data, p_pal = quantize_4bpp_opaque(bust)
                slot_i = len(painted_by_key)
                clut_x = (slot_i % 16) * 16
                clut_y = 486 + (slot_i // 16)
                painted_portraits[len(textures)] = (p_idx_data, p_pal, clut_x, clut_y)
                textures.append((f"speaker_portrait_{slot_i}", bust.convert("RGBA"), False, 0, 0))
                texture_index = len(textures)
                painted_by_key[p_key] = texture_index
        elif key in unit_indices:
            texture_index = unit_indices[key][0]
        elif key in portrait_variants:
            texture_index = portrait_variants[key]
        else:
            texture = fitted_cutout(unit_cutout(repo, speaker, profiles, 0), side=32)
            textures.append((f"speaker_{len(portrait_variants)}", texture, True, 0, 0))
            texture_index = len(textures)
            portrait_variants[key] = texture_index
        speaker_indices[int(speaker["unit_type_id"])] = texture_index

    # One tiny, deterministic font atlas lets the target draw live health,
    # forecasts and arbitrary ability counts without shipping Sony's debug
    # font or baking encounter-specific text into the background.
    # Keep the atlas inside one indexed PS1 texture page.
    ui = Image.open(repo / "assets/fonts/spleen/console-latin-6x12.png").convert("RGBA")
    if ui.size != (64, 144):
        raise ValueError("console font atlas must contain 8x12 pixel cells")
    textures.append(("compact_ui_font", ui, True, 0, 0))
    ui_index = len(textures)
    backdrop_indices = []
    backdrop_root = repo / "platform/godot/project"
    backdrop_manifest = json.loads((backdrop_root / "art/combat_backdrops/manifest.json").read_text())
    map_hash = f"{int(map_id):016x}"
    backdrop_pack = None if allied_sight else next(
        (pack for pack in backdrop_manifest["packs"]
         if map_hash in pack.get("compatibility", {}).get("map_ids", [])), None
    )
    if not allied_sight and backdrop_pack is None and units and all(int(unit["style"]) == 0 for unit in units):
        dominant = TERRAIN_NAMES[max(set(terrain_kinds), key=terrain_kinds.count)]
        backdrop_pack = next((pack for pack in backdrop_manifest["packs"]
                              if not pack.get("compatibility") and pack.get("dominant_terrain") == dominant), None)
    if title_backdrop_id != "auto_stage" and title_logo_rgba is not None:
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
        rel_path, tint = vista_sources.get(title_backdrop_id, vista_sources["orchard_dawn"])
        src_img = backdrop_root / rel_path
        if src_img.is_file():
            with Image.open(src_img) as panorama:
                rgb = ImageOps.fit(panorama.convert("RGB"), (320, 240), Image.Resampling.LANCZOS)
                r_ch, g_ch, b_ch = rgb.split()
                r_ch = r_ch.point(lambda v: min(255, int(v * tint[0])))
                g_ch = g_ch.point(lambda v: min(255, int(v * tint[1])))
                b_ch = b_ch.point(lambda v: min(255, int(v * tint[2])))
                plate = Image.merge("RGB", (r_ch, g_ch, b_ch)).convert("RGBA")
                for strip in range(4):
                    textures.append((f"combat_plate_{strip}", plate.crop((strip * 80, 0, (strip + 1) * 80, 240)), False, 0, 0))
                    backdrop_indices.append(len(textures))
    if not backdrop_indices and backdrop_pack is not None:
        root = backdrop_root / backdrop_pack["root"].removeprefix("res://")
        patterns = backdrop_pack["filename_patterns"]
        # Flatten the Godot layers before downsampling to the four resident
        # strips. Preserve the backdrop's proportions on the 4:3 viewport.
        plate = Image.new("RGBA", tuple(backdrop_manifest["source_resolution"]))
        for role in backdrop_manifest["layer_roles"]:
            with Image.open(root / patterns[role].format(variant=0)) as layer:
                plate.alpha_composite(layer.convert("RGBA"))
        plate = ImageOps.fit(plate, (320, 240), Image.Resampling.LANCZOS)
        for strip in range(4):
            textures.append((f"combat_plate_{strip}", plate.crop((strip * 80, 0, (strip + 1) * 80, 240)), False, 0, 0))
            backdrop_indices.append(len(textures))
    if len(textures) > 256:
        raise ValueError("stage exceeds Mipsync's 256 texture descriptors")

    # Pack the tallest rectangles first. Scene order is semantic (indices are
    # embedded in meshes), but atlas placement is not; separating the two
    # avoids the narrow holes produced by first-fit terrain strips on stages
    # with a broader unit roster.
    placements: dict[int, tuple[int, int]] = {}
    # The castle's stone is near the camera, including in the reveal.
    # Reserve one full palette in the unused left side of the final CLUT row.
    masonry_index = terrain_indices.get(-4, 0) - 1
    material_palettes = {
        index: slot for slot, index in enumerate(
            index for index, (name, *_rest) in enumerate(textures)
            if name.startswith(("terrain_", "form_material_")) and index != masonry_index
        )
    }
    if len(material_palettes) > 16:
        raise ValueError("4-bit terrain bank exceeds reserved CLUT slots")
    font_index = ui_index - 1
    house_palettes = {
        index: slot for slot, index in enumerate(index for index, (name, *_rest) in enumerate(textures)
                                               if name.startswith("scenery_house_"))
    }
    # These rows are already excluded from texture allocation by TexturePacker.
    # Keep all private CLUTs inside that reserved final 32-line block.
    if house_palettes and CLUT_Y - 4 - (len(house_palettes) - 1) < (CLUT_Y // 32) * 32:
        raise ValueError("house palettes exceed the reserved CLUT rows")
    palette_owner = next((index for index in range(len(textures))
                          if index not in material_palettes and index != font_index and index != masonry_index
                          and index not in house_palettes and index not in cottage_3d_tex
                          and index not in painted_portraits and index + 1 not in backdrop_indices), None)
    # Only one unit walks at a time. Its six compass/contact frames share a
    # slot, while idle, attack and hurt remain independently resident so two
    # identical archetypes can fight without overwriting each other's art.
    residency_slots: dict[int, int] = {}
    for poses in unit_indices.values():
        owner = poses[1] - 1
        for pose in poses[1:7]:
            residency_slots[pose - 1] = owner
    for index in sorted(
        range(len(textures)),
        key=lambda item: (
            -math.ceil(textures[item][1].height / 32),
            -math.ceil(textures[item][1].width / 64),
            item,
        ),
    ):
        if index in residency_slots and residency_slots[index] != index:
            continue
        image = textures[index][1]
        is_4bpp_tex = (
            index in material_palettes
            or index == font_index
            or index in cottage_3d_tex
            or index in painted_portraits
        )
        placements[index] = packer.place(image.width, image.height, 4 if is_4bpp_tex else 8)
    for index, owner in residency_slots.items():
        placements[index] = placements[owner]

    dialogue_indices = [0] * len(BACKDROP_NAMES)
    for backdrop, plate in authored_plates(backdrop_root, dialogue_backdrops, (160, 120)):
        if len(textures) >= 255 or len(material_palettes) >= 16:
            break
        placed_plate = plate
        position = None
        for target_size in ((160, 120), (128, 96), (96, 72)):
            candidate = plate if plate.size == target_size else plate.resize(target_size, Image.Resampling.LANCZOS)
            try:
                position = packer.place(candidate.width, candidate.height, 4)
                placed_plate = candidate
                break
            except ValueError:
                continue
        if position is None:
            continue
        index = len(textures)
        placements[index] = position
        material_palettes[index] = len(material_palettes)
        textures.append((f"dialogue_plate_{backdrop}", placed_plate, False, 0, 0))
        dialogue_indices[backdrop] = index + 1

    # Pack 64x64 4bpp semi-transparent additive combat VFX atlas (2 KiB VRAM, CLUT at CLUT_X+32, CLUT_Y-3)
    vfx_atlas_index = 0
    vfx_atlas_image: Image.Image | None = None
    if len(textures) < 255:
        try:
            vfx_pos = packer.place(64, 64, 4)
            vfx_atlas_image = build_combat_vfx_atlas()
            idx = len(textures)
            placements[idx] = vfx_pos
            textures.append(("combat_vfx_atlas", vfx_atlas_image.convert("RGBA"), True, 0, 0))
            vfx_atlas_index = idx + 1
        except ValueError:
            vfx_atlas_index = 0

    # Pack 256x64 4bpp beveled title logo as two 128x64 halves (boot stage only; 0 bytes on late stages)
    title_logo_indices = [0, 0]
    title_logo_halves: dict[int, tuple[list[int], list[int], bool]] = {}
    if title_logo_rgba is not None and len(textures) + 2 <= 255:
        try:
            pos_l = packer.place(128, 64, 4)
            pos_r = packer.place(128, 64, 4)
            logo_indices, logo_rgb_pal = quantize_title_logo_ci4(title_logo_rgba)
            psx_logo_pal = [0] + [opaque_psx_pixel(*rgb) for rgb in logo_rgb_pal[1:16]]
            left_idx_data: list[int] = []
            right_idx_data: list[int] = []
            for row in range(64):
                row_off = row * 256
                left_idx_data.extend(logo_indices[row_off:row_off + 128])
                right_idx_data.extend(logo_indices[row_off + 128:row_off + 256])
            idx_l = len(textures)
            placements[idx_l] = pos_l
            textures.append(("title_logo_left", title_logo_rgba.crop((0, 0, 128, 64)), True, 0, 0))
            title_logo_halves[idx_l] = (left_idx_data, psx_logo_pal, True)
            idx_r = len(textures)
            placements[idx_r] = pos_r
            textures.append(("title_logo_right", title_logo_rgba.crop((128, 0, 256, 64)), True, 0, 0))
            title_logo_halves[idx_r] = (right_idx_data, psx_logo_pal, False)
            title_logo_indices = [idx_l + 1, idx_r + 1]
        except ValueError:
            title_logo_indices = [0, 0]
            title_logo_halves.clear()

    surface_start = len(textures)
    if surface_pages and surface_start + len(surface_pages) <= 255:
        original_usage = [row.copy() for row in packer.used]
        try:
            surface_placements = [packer.place(*page.size) for page in surface_pages]
        except ValueError:
            packer.used = original_usage
        else:
            terrain_indices[SURFACE_BAKE_MATERIAL] = surface_start + 1
            for index, (page, position) in enumerate(zip(surface_pages, surface_placements)):
                placements[surface_start + index] = position
                textures.append((f"surface_bake_{index}", page, False, 0, 0))

    # Append the optional pages after the normal atlas so texture coordinates
    # in the full-detail view stay identical. A full atlas can keep its
    # original layout without the baked pages.
    baked_start = len(textures)
    if (baked_ground and baked_start + len(baked_ground) <= 255
            and CLUT_Y - 4 - (len(house_palettes) - 1) > BAKED_SCROLL_CLUT_Y):
        try:
            baked_placements = [packer.place(*page.image.size) for page in baked_ground]
        except ValueError:
            # The normal atlas has already passed. Only the optional pages
            # may fail this additional placement.
            baked_placements = []
        if baked_placements:
            terrain_indices[BAKED_SCROLL_MATERIAL] = baked_start + 1
            for index, (page, placement) in enumerate(zip(baked_ground, baked_placements)):
                textures.append((f"baked_scroll_ground_{index}", page.image, False, 0, 0))
                placements[baked_start + index] = placement

    textures = [
        (name, image, cutout, *placements[index])
        for index, (name, image, cutout, _x, _y) in enumerate(textures)
    ]
    teams = range(len(TEAM_COLOURS)) if allied_sight else sorted(
        {key[3] for key in (*unit_indices, *portrait_variants)}
    )
    team_accents = tuple(dict.fromkeys(
        tuple(channel * 3 // 4 if light == 0 else (3 * channel + 255) // 4
              for channel in TEAM_COLOURS[team])
        for team in teams
        for light in range(2)
    ))
    palette_colours, palette_image = sight_stage_palette(team_accents) if allied_sight else shared_stage_palette(
        [image.crop((0, 0, 64, 96)) if name == "compact_ui_font" else stage_palette_samples.get(name, image)
         for name, image, _cutout, _x, _y in textures
        if not name.startswith(("combat_plate_", "dialogue_plate_", "baked_scroll_ground_", "surface_bake_", "cottage_3d_", "speaker_portrait_"))],
        team_accents,
    )
    backdrop_palette = shared_stage_palette(
        [textures[index - 1][1] for index in backdrop_indices], native_environment=True
    ) if backdrop_indices else None
    baked_palette = shared_stage_palette(
        [page.image for page in baked_ground], native_environment=True
    ) if baked_start < len(textures) else None
    surface_palette = shared_stage_palette(surface_pages, native_environment=True) if SURFACE_BAKE_MATERIAL in terrain_indices else None

    lines = ["/* Generated from a real Grandleon scene manifest. Do not edit. */", '#include "../runtime/textures.h"', ""]
    image_vram_bytes = 0
    embedded_texture_bytes = 0
    unpacked_texture_bytes = 0
    unpack_buffer_words = 0
    texture_storage = []
    # First pass builds raw TIM words for every texture; second pass selects
    # zero-run encoding for cutouts (including houses/grove when net RAM drops).
    built_tims: list[tuple[str, Image.Image, bool, list[int], bytes]] = []
    for index, (name, image, cutout, x, y) in enumerate(textures):
        if index in cottage_3d_tex:
            c_idx_data, c_pal, c_cx, c_cy = cottage_3d_tex[index]
            words = tim_words_4bpp_indexed(
                c_idx_data, image.width, image.height, x, y, c_pal, c_cx, c_cy, include_palette=True,
            )
            raw = struct.pack(f"<{len(words)}I", *words)
            built_tims.append((name, image, cutout, words, raw))
            continue
        if index in painted_portraits:
            p_idx_data, p_pal, p_cx, p_cy = painted_portraits[index]
            words = tim_words_4bpp_indexed(
                p_idx_data, image.width, image.height, x, y, p_pal, p_cx, p_cy, include_palette=True,
            )
            raw = struct.pack(f"<{len(words)}I", *words)
            built_tims.append((name, image, cutout, words, raw))
            continue
        if index in title_logo_halves:
            half_indices, psx_logo_pal, inc_pal = title_logo_halves[index]
            words = tim_words_4bpp_indexed(
                half_indices, 128, 64, x, y, psx_logo_pal,
                CLUT_X + 16, CLUT_Y - 3, include_palette=inc_pal,
            )
            raw = struct.pack(f"<{len(words)}I", *words)
            built_tims.append((name, image, cutout, words, raw))
            continue
        if vfx_atlas_index and index + 1 == vfx_atlas_index and vfx_atlas_image is not None:
            flat_l = getattr(vfx_atlas_image, "get_flattened_data", None)
            lum = list(flat_l() if flat_l is not None else vfx_atlas_image.getdata())
            vfx_indices = [0 if v < 12 else max(1, min(15, round(v * 15 / 255))) for v in lum]
            # STP bit 0x8000 set on entries 1..15 so ABR=1 additive POLY_FT4 glows cleanly!
            psx_vfx_pal = [0] + [
                0x8000 | (lvl << 10) | (lvl << 5) | lvl
                for lvl in (round(i * 31 / 15) for i in range(1, 16))
            ]
            words = tim_words_4bpp_indexed(
                vfx_indices, 64, 64, x, y, psx_vfx_pal,
                CLUT_X + 32, CLUT_Y - 3, include_palette=True,
            )
            raw = struct.pack(f"<{len(words)}I", *words)
            built_tims.append((name, image, cutout, words, raw))
            continue
        is_backdrop = index + 1 in backdrop_indices
        is_baked = index >= baked_start
        private_palette = index in house_palettes or index == masonry_index
        colours, palette = palette_colours, palette_image
        palette_owner_index, palette_row = palette_owner, CLUT_Y
        if private_palette:
            colours, palette = shared_stage_palette([image])
            palette_owner_index = index
            if index in house_palettes:
                palette_row = CLUT_Y - 4 - house_palettes[index]
        elif is_backdrop:
            colours, palette = backdrop_palette
            palette_owner_index, palette_row = backdrop_indices[0] - 1, CLUT_Y - 2
        elif is_baked:
            colours, palette = baked_palette
            palette_owner_index, palette_row = baked_start, BAKED_SCROLL_CLUT_Y
        elif index >= surface_start and surface_palette is not None:
            colours, palette = surface_palette
            palette_owner_index, palette_row = surface_start, SURFACE_BAKE_CLUT_Y
        words = tim_words(
            image, x, y, cutout, colours, palette,
            include_palette=index == palette_owner_index,
            depth_bits=4 if index in material_palettes or index == font_index else 8,
            palette_slot=material_palettes.get(index, 0),
            palette_row=palette_row,
            font_palette=index == font_index,
            palette_column=TEXTURE_X if index == masonry_index else CLUT_X,
        )
        raw = struct.pack(f"<{len(words)}I", *words)
        built_tims.append((name, image, cutout, words, raw))

    base_unpack_words = 0
    for name, _image, _cutout, words, raw in built_tims:
        if name.startswith(("unit_", "speaker_", "title_logo_")) or name in ("compact_ui_font", "combat_vfx_atlas"):
            packed = encode_zero_runs(raw)
            if len(packed) + (-len(packed) % 4) < len(raw):
                base_unpack_words = max(base_unpack_words, len(words))
    scenery_savings = 0
    scenery_unpack_words = base_unpack_words
    for name, _image, _cutout, words, raw in built_tims:
        if name.startswith("scenery_house_") or name == "scenery_grove":
            packed = encode_zero_runs(raw)
            padded_len = len(packed) + (-len(packed) % 4)
            if padded_len < len(raw):
                scenery_savings += len(raw) - padded_len
                scenery_unpack_words = max(scenery_unpack_words, len(words))
    compress_scenery = scenery_savings > (scenery_unpack_words - base_unpack_words) * 4

    for index, (name, image, cutout, words, raw) in enumerate(built_tims):
        compressible = (
            name.startswith(("unit_", "speaker_", "title_logo_"))
            or name in ("compact_ui_font", "combat_vfx_atlas")
            or (compress_scenery and (name.startswith("scenery_house_") or name == "scenery_grove"))
        )
        packed = encode_zero_runs(raw) if compressible else raw
        encoded_bytes = 0
        stored_words = words
        if len(packed) + (-len(packed) % 4) < len(raw):
            assert decode_zero_runs(packed, len(raw)) == raw
            encoded_bytes = len(packed)
            padded = packed + b"\0" * (-len(packed) % 4)
            stored_words = list(struct.unpack(f"<{len(padded) // 4}I", padded))
            unpack_buffer_words = max(unpack_buffer_words, len(words))
        texture_storage.append((len(words), encoded_bytes))
        unpacked_texture_bytes += len(raw)
        embedded_texture_bytes += len(stored_words) * 4
        lines.extend((f"static const uint32_t k_{name}_tim[] = {{", c_words(stored_words), "};", ""))
        if residency_slots.get(index, index) == index:
            is_4bpp = (
                index in material_palettes
                or index == font_index
                or index in cottage_3d_tex
                or index in painted_portraits
                or index in title_logo_halves
                or (vfx_atlas_index and index + 1 == vfx_atlas_index)
            )
            bits = 4 if is_4bpp else 8
            image_vram_bytes += math.ceil(image.width * bits / 16) * image.height * 2
    lines.append("const ps1_texture_desc g_ps1_textures[] = {")
    for index, (name, _image, cutout, _x, _y) in enumerate(textures):
        slot = residency_slots.get(index, index) + 1
        clut_owner = (
            title_logo_indices[0] if index in title_logo_halves else
            index + 1 if (vfx_atlas_index and index + 1 == vfx_atlas_index) else
            index + 1 if index in (font_index, masonry_index) or index in house_palettes or index in material_palettes or index in cottage_3d_tex or index in painted_portraits else
            backdrop_indices[0] if index + 1 in backdrop_indices else
            baked_start + 1 if index >= baked_start else
            surface_start + 1 if index >= surface_start else
            palette_owner + 1 if palette_owner is not None else 0
        )
        decoded_words, encoded_bytes = texture_storage[index]
        lines.append(
            f"    {{ k_{name}_tim, {decoded_words}, 0, {1 if cutout else 0}, {clut_owner}, {slot}, {encoded_bytes} }},"
        )
    lines.extend(("};", "const unsigned int g_ps1_texture_count =", "    sizeof(g_ps1_textures) / sizeof(g_ps1_textures[0]);", ""))
    if unpack_buffer_words:
        lines.extend((f"static uint32_t g_grandleon_texture_unpack_buffer[{unpack_buffer_words}];",
                      "void grandleon_textures_prepare(void) {",
                      f"    ps1_textures_set_unpack_buffer(g_grandleon_texture_unpack_buffer, {unpack_buffer_words});",
                      "}"))
    else:
        lines.extend(("void grandleon_textures_prepare(void) {",
                      "    ps1_textures_set_unpack_buffer(0, 0);", "}"))
    lines.append("const unsigned int g_grandleon_combat_plate_indices[4] = {" + ",".join(map(str, backdrop_indices or [0] * 4)) + "};")
    lines.append("const unsigned int g_grandleon_title_logo_indices[2] = {" + ",".join(map(str, title_logo_indices)) + "};")
    lines.append(f"const unsigned int g_grandleon_vfx_texture_index = {vfx_atlas_index}u;")
    tp = title_palette or resolve_palette("auto", "temperate")
    pal_rows = ",".join(
        "{" + ",".join(str(c) for c in tp[k]) + "}"
        for k in ("panel_top", "panel_bottom", "panel_border", "accent", "text_ivory", "subtitle_tint", "wash")
    )
    lines.append(f"const uint8_t g_grandleon_title_palette[7][3] = {{{pal_rows}}};")
    if any(dialogue_indices):
        lines.append(f"const uint8_t g_grandleon_dialogue_plate_indices[{len(BACKDROP_NAMES)}] = {{" + ",".join(map(str, dialogue_indices)) + "};")
    (output / "textures_data.c").write_text("\n".join(lines), encoding="utf-8")
    occupied_vram_bytes = (
        image_vram_bytes
        + (CLUT_COLOURS * 2 if palette_owner is not None else 0)
        + len(material_palettes) * 32 + 32
        + (32 if title_logo_indices[0] else 0)
        + (32 if vfx_atlas_index else 0)
        + len(cottage_3d_tex) * 32
        + len(painted_portraits) * 32
        + (512 if backdrop_indices else 0)
        + len(house_palettes) * 512
    )
    if masonry_index >= 0:
        occupied_vram_bytes += 512
    if baked_palette is not None:
        occupied_vram_bytes += 512
    if surface_palette is not None:
        occupied_vram_bytes += 512
    metrics = {
        "texture_count": len(textures),
        "texture_depth_bits": TEXTURE_DEPTH_BITS,
        "material_depth_bits": 4,
        "castle_masonry_depth_bits": 8 if masonry_index >= 0 else 0,
        "font_depth_bits": 4,
        "font_glyph_count": 96,
        "font_clut_row": CLUT_Y - 3,
        "palette_colours": CLUT_COLOURS,
        "palette_strategy": "shared_units_private_houses" if house_palettes else "shared_stage_clut",
        "house_palette_count": len(house_palettes),
        "residency_strategy": "resident_idle_combat_paged_walk",
        "combat_plate": bool(backdrop_indices),
        "dialogue_plates": [index for index, value in enumerate(dialogue_indices) if value],
        "texture_bytes": occupied_vram_bytes,
        "embedded_texture_bytes": embedded_texture_bytes,
        "unpacked_texture_bytes": unpacked_texture_bytes,
        "texture_unpack_buffer_bytes": unpack_buffer_words * 4,
        "texture_storage": "raw_tim_and_zero_run_sprites",
        "vram_reserved_bytes": (
            TEXTURE_WIDTH * TEXTURE_HEIGHT * 2 - occupied_vram_bytes
        ),
    }
    return terrain_indices, unit_indices, ui_index, metrics, speaker_indices


def emit_vectors(name: str, values: list[tuple[int, int, int, int]]) -> list[str]:
    result = [f"static const SVECTOR {name}[] = {{"]
    result.extend(f"    {{ {x}, {y}, {z}, {w} }}," for x, y, z, w in values)
    result.extend(("};", ""))
    return result


def page_starts(extent: int, visible: int) -> list[int]:
    if extent <= visible:
        return [0]
    last = extent - visible
    step = max(1, visible - 2)
    starts = list(range(0, last + 1, step))
    if starts[-1] != last:
        starts.append(last)
    return starts


def river_crossings(terrain: list[int], width: int, height: int) -> dict[tuple[int, int], int]:
    """Road/bridge crossings with opposing water: 1 spans X, 2 spans Z.

    This changes drawing only. The original road-kind cell remains walkable.
    A road merely approaching one bank must not become a bridge.
    """
    def water(x, y): return 0 <= x < width and 0 <= y < height and terrain[y * width + x] == 0
    result = {}
    for y in range(height):
        for x in range(width):
            if terrain[y * width + x] != 1: continue
            if water(x, y - 1) and water(x, y + 1): result[x, y] = 1
            elif water(x - 1, y) and water(x + 1, y): result[x, y] = 2
    return result


def append_river_bridge(vertices, uvs, triangles, x, y, axis, width, height, top, texture):
    """Narrow plank crossing above an unbroken water tile; native PS1 units."""
    cx, cz = (x * 2 + 1 - width) * 64, (height - y * 2 - 1) * 64
    def point(px, py, pz):
        if axis == 2: px, pz = pz, -px
        return (cx + px, top + py, cz + pz, 0)
    for step in range(4):
        left = -64 + step * 32
        first = len(vertices)
        vertices.extend(point(px, 0, pz) for px, pz in [(left, 23), (left + 30, 23), (left, -23), (left + 30, -23)])
        # Stretch a narrow material band down the length of each board.
        # Stagger the grain and value so the deck reads as four cut planks.
        v = (step * 7 + x * 3 + y * 5) % 24
        uvs.extend([(0, v), (31, v), (0, v + 6), (31, v + 6)])
        colour = ((155, 116, 76), (129, 93, 62), (150, 110, 68), (137, 102, 68))[step]
        triangles.extend([(first, first+1, first+2, texture, 255, *colour),
                          (first+2, first+1, first+3, texture, 255, *colour)])
    # A pair of low timber rails gives the crossing volume without masking
    # the water shoulders or requiring another texture/palette allocation.
    for z in [-25, 25]:
        first = len(vertices)
        vertices.extend(point(px, py, pz) for px, py, pz in [
            (-66,0,z+2),(66,0,z+2),(66,0,z-2),(-66,0,z-2),
            (-66,12,z+2),(66,12,z+2),(66,12,z-2),(-66,12,z-2)])
        uvs.extend([(0,0),(31,0),(31,31),(0,31)]*2)
        faces=[(4,5,6),(4,6,7),(0,4,7),(0,7,3),(1,2,6),(1,6,5),
               (0,1,5),(0,5,4),(3,7,6),(3,6,2)]
        triangles.extend((first+a,first+b,first+c,texture,255,101,69,38) for a,b,c in faces)


def relief_height(kind: int, x: int, y: int, seed: int) -> int:
    """Return a deterministic, restrained height for one terrain cell."""
    base = TERRAIN_RELIEF_HEIGHTS[kind]
    if kind in (0, 1, 6, 12):
        return base
    variation = int((hash_cell(x, y, seed) >> 9) % 5) - 2
    return base + variation


def raw_corner_relief(
    x: int, y: int, cell_lifts: dict[tuple[int, int], int],
) -> int:
    values = [
        cell_lifts[(cell_x, cell_y)]
        for cell_x, cell_y in (
            (x - 1, y - 1), (x, y - 1), (x - 1, y), (x, y),
        )
        if (cell_x, cell_y) in cell_lifts
    ]
    return round(sum(values) / len(values)) if values else 0


def corner_relief(
    x: int, y: int, cell_lifts: dict[tuple[int, int], int],
) -> int:
    """Sample a terrain-aware height field linear across four-cell bands."""
    minimum_x = min(cell[0] for cell in cell_lifts)
    maximum_x = max(cell[0] for cell in cell_lifts) + 1
    clamped_x = max(minimum_x, min(maximum_x, x))
    left = minimum_x + ((clamped_x - minimum_x) // 4) * 4
    right = min(maximum_x, left + 4)
    if left == right:
        return raw_corner_relief(left, y, cell_lifts)
    left_height = raw_corner_relief(left, y, cell_lifts)
    right_height = raw_corner_relief(right, y, cell_lifts)
    return round(
        (left_height * (right - clamped_x) +
         right_height * (clamped_x - left)) / (right - left)
    )


def surface_relief(
    x: int, y: int, cell_lifts: dict[tuple[int, int], int],
) -> int:
    return round(sum((
        corner_relief(x, y, cell_lifts),
        corner_relief(x + 1, y, cell_lifts),
        corner_relief(x, y + 1, cell_lifts),
        corner_relief(x + 1, y + 1, cell_lifts),
    )) / 4)


def page_cells(
    cells: list[tuple[int, int, int, bool, int, int]],
    width: int, height: int, apron_depth: int,
) -> list[tuple[tuple[int, int], list[tuple[int, int, int, bool, int, int]]]]:
    pages = []
    for start_y in page_starts(height, CAMERA_VIEW_TILES_Y):
        end_y = min(height, start_y + CAMERA_VIEW_TILES_Y)
        page_min_y = max(-apron_depth, start_y - 2)
        page_max_y = min(height + apron_depth, end_y + 2)
        for start_x in page_starts(width, CAMERA_VIEW_TILES_X):
            end_x = min(width, start_x + CAMERA_VIEW_TILES_X)
            page_min_x = max(-apron_depth, start_x - 2)
            page_max_x = min(width + apron_depth, end_x + 2)
            visible = []
            for x, y, kind, authored, span_x, span_y in cells:
                clipped_x0 = max(x, page_min_x)
                clipped_y0 = max(y, page_min_y)
                clipped_x1 = min(x + span_x, page_max_x)
                clipped_y1 = min(y + span_y, page_max_y)
                if clipped_x0 >= clipped_x1 or clipped_y0 >= clipped_y1:
                    continue
                visible.append((
                    clipped_x0, clipped_y0, kind, authored,
                    clipped_x1 - clipped_x0, clipped_y1 - clipped_y0,
                ))
            pages.append(((start_x, start_y), visible))
    return pages


def surface_strips(cells: list[tuple], width: int, height: int, depth: int,
                   *, painted_uvs=False) -> list[tuple]:
    """Continuous floor with each mesh below the engine's vertex limit."""
    rows = max(1, MAX_CACHE_VERTICES // (width + depth * 2 + 1) - 1)
    if painted_uvs and width >= 24:
        # Leave space for separate UVs along the border of a painted patch.
        rows = max(1, rows // 2)
    strips = []
    for first_y in range(-depth, height + depth, rows):
        last_y = min(height + depth, first_y + rows)
        clipped = []
        for x, y, kind, authored, span_x, span_y in cells:
            top, bottom = max(y, first_y), min(y + span_y, last_y)
            if top < bottom:
                clipped.append((x, top, kind, authored, span_x, bottom - top))
        strips.append(((0, first_y), clipped))
    return strips


def coalesce_vertical_runs(
    cells: list[tuple[int, int, int, bool, int, int]],
    cell_lifts: dict[tuple[int, int], int],
) -> list[tuple[int, int, int, bool, int, int]]:
    """Join compatible row pairs; seam-fill covers PS1 T-junction pinholes."""
    lookup = {
        (x, y, kind, authored, span_x): cell
        for cell in cells
        for x, y, kind, authored, span_x, span_y in (cell,)
        if span_y == 1
    }
    consumed: set[tuple[int, int, int, bool, int]] = set()
    merged: list[tuple[int, int, int, bool, int, int]] = []
    for cell in sorted(cells, key=lambda value: (value[1], value[0])):
        x, y, kind, authored, span_x, span_y = cell
        key = (x, y, kind, authored, span_x)
        if key in consumed:
            continue
        below = (x, y + 1, kind, authored, span_x)
        can_merge = kind not in (8, 12) and span_y == 1 and below in lookup and below not in consumed
        if can_merge:
            for edge_x in (x, x + span_x):
                top = corner_relief(edge_x, y, cell_lifts)
                middle = corner_relief(edge_x, y + 1, cell_lifts)
                bottom = corner_relief(edge_x, y + 2, cell_lifts)
                if middle * 2 != top + bottom:
                    can_merge = False
                    break
        merged.append((x, y, kind, authored, span_x, 2 if can_merge else span_y))
        consumed.add(key)
        if can_merge:
            consumed.add(below)
    return merged


def append_terrain_form(
    vertices: list[tuple[int, int, int, int]],
    uvs: list[tuple[int, int]],
    triangles: list[tuple[int, int, int, int, int, int, int, int]],
    kind: int, cx: int, floor: int, cz: int, roll: int,
    materials: dict[int, int], theme: int = 0,
) -> None:
    """Append one small native low-poly landmark for a terrain cell."""
    colour, scale = TERRAIN_FORM_STYLES[kind]
    bark = (102, 70, 42)
    canopy_tips = None
    if kind == 2 and theme != 0:
        bark, tones, highlights = FOREST_PALETTES[theme]
        colour = tones[(roll >> 13) & 3]
        canopy_tips = tuple(value + light for value, light in zip(colour, highlights))
    elif kind in (0, 2, 6, 9, 10, 11):
        # Stable per-cell variation survives scrolling and scene reloads.
        # The narrow palette stays within the terrain's own visual identity.
        foliage_tints = ((100, 100, 100), (112, 103, 84),
                         (86, 96, 109), (103, 111, 92))
        tint = foliage_tints[(roll >> 13) & 3]
        colour = tuple(min(255, c * t // 100) for c, t in zip(colour, tint))
    light = shifted_colour(colour, 122)
    width_percent = 88 + int((roll >> 3) % 25)
    depth_percent = 88 + int((roll >> 19) % 25)
    height_percent = 90 + int((roll >> 25) % 21)
    first_vertex = len(vertices)
    vertex_lighting = []
    # Use hardware Gouraud vertex tints (SVECTOR.pad) on normal-sized scenes
    # for smooth base-to-tip AO at 0 extra mesh RAM; fold flat on huge arenas.
    gouraud_forms = len(vertices) < 2000

    def vertex(x: int, y: int, z: int) -> int:
        if kind != 2:
            # Vary reeds, outcrops and shrubs too; authored castle walls and
            # the forest's independently varied canopies retain their shape.
            x = cx + (x - cx) * width_percent // 100
            z = cz + (z - cz) * depth_percent // 100
            y = floor + 1 + (y - floor - 1) * height_percent // 100
        index = len(vertices)
        height = (y - floor) / (108 if kind == 2 else 66)
        tint_rgb = raised_tint(height - (x - cx) / 480)
        vertex_lighting.append(tint_rgb)
        vertices.append((x, y, z, pack_vertex_tint(tint_rgb) if gouraud_forms else 0))
        uvs.append((((x - cx + z - cz) // 4 + 16) % 32,
                    ((y - floor + z - cz) // 4) % 32))
        return index

    def face(a: int, b: int, c: int, face_colour: tuple[int, int, int],
             material: int | None = None) -> None:
        if material is None:
            material = -2 if kind in (0, 2, 6, 10, 11) else -3
        if gouraud_forms:
            triangles.append((a, b, c, materials[material], 255, *face_colour))
        else:
            corners = (vertex_lighting[a - first_vertex], vertex_lighting[b - first_vertex],
                       vertex_lighting[c - first_vertex])
            painted = tuple(min(255, (value * sum(tints) + 384) // 768)
                            for value, tints in zip(face_colour, zip(*corners)))
            triangles.append((a, b, c, materials[material], 255, *painted))

    def pyramid(
        x: int, z: int, radius_x: int, radius_z: int, height: int,
        face_colour: tuple[int, int, int], bottom: int = 1,
    ) -> None:
        front_left = vertex(x - radius_x, floor + bottom, z + radius_z)
        front_right = vertex(x + radius_x, floor + bottom, z + radius_z)
        back_right = vertex(x + radius_x, floor + bottom, z - radius_z)
        back_left = vertex(x - radius_x, floor + bottom, z - radius_z)
        apex = vertex(x, floor + bottom + height, z)
        if kind == 2:
            for index, uv in zip((front_left, front_right, back_right, back_left, apex),
                                 ((0, 31), (31, 31), (31, 0), (0, 0), (16, 16))):
                uvs[index] = uv
        material = -1 if face_colour == bark else None
        face(front_left, front_right, apex, shifted_colour(face_colour, 114), material)
        face(front_right, back_right, apex, face_colour, material)
        face(back_right, back_left, apex, shifted_colour(face_colour, 82), material)
        face(back_left, front_left, apex, shifted_colour(face_colour, 92), material)

    def box(
        x: int, z: int, radius_x: int, radius_z: int, height: int,
        face_colour: tuple[int, int, int], bottom: int = 1, lean: int = 0,
    ) -> None:
        base = floor + bottom
        top = base + height
        front_left = vertex(x - radius_x, base, z + radius_z)
        front_right = vertex(x + radius_x, base, z + radius_z)
        back_right = vertex(x + radius_x, base, z - radius_z)
        back_left = vertex(x - radius_x, base, z - radius_z)
        head_x = x + lean
        top_x = radius_x - (1 if lean else 0)
        top_z = radius_z - (2 if lean else 0)
        top_front_left = vertex(head_x - top_x, top, z + top_z)
        top_front_right = vertex(head_x + top_x, top, z + top_z)
        top_back_right = vertex(head_x + top_x, top, z - top_z)
        top_back_left = vertex(head_x - top_x, top, z - top_z)
        material = -1 if face_colour == (102, 70, 42) else None
        front_colour = shifted_colour(face_colour, 114)
        face(front_left, front_right, top_front_right, front_colour, material)
        face(front_left, top_front_right, top_front_left, front_colour, material)
        face(front_right, back_right, top_back_right, face_colour, material)
        face(front_right, top_back_right, top_front_right, face_colour, material)
        face(top_front_left, top_front_right, top_back_right,
             shifted_colour(face_colour, 128), material)
        face(top_front_left, top_back_right, top_back_left,
             shifted_colour(face_colour, 128), material)

    def boulder(x: int, z: int, width: int, depth: int, height: int,
                face_colour: tuple[int, int, int]) -> None:
        # A fractured ridge has a broad footprint and unequal shoulders,
        # rather than the single apex that made every outcrop a white spike.
        points = ((-width, 1, depth), (width, 1, depth),
                  (width, 1, -depth), (-width, 1, -depth),
                  (-width // 2, height * 3 // 4, depth // 5),
                  (width // 3, height * 3 // 5, depth // 4),
                  (-width // 7, height, -depth // 2))
        indices = [vertex(x + dx, floor + dy, z + dz) for dx, dy, dz in points]
        for a, b, c, brightness in ((0, 1, 5, 106), (0, 5, 4, 106),
                                    (1, 2, 6, 75), (1, 6, 5, 75),
                                    (2, 3, 6, 82), (3, 0, 4, 116),
                                    (3, 4, 6, 116), (4, 5, 6, 124)):
            face(indices[a], indices[b], indices[c],
                 shifted_colour(face_colour, brightness))

    if kind == 2:  # forest: trunk plus a layered, faceted canopy
        canopy_height = 60 + int((roll >> 5) % 37)
        canopy_width = 33 + int((roll >> 18) % 18)
        canopy_depth = canopy_width - 8 + int((roll >> 23) % 13)
        lean = int((roll >> 9) % 13) - 6
        trunk_height = 35 + canopy_height // 10
        # The sheltered trunk needs no top cap. Its tapered four-face mesh
        # leaves the same triangle budget for a rounder six-sided main crown.
        pyramid(cx, cz, 6, 6, trunk_height, bark)
        ring = [vertex(cx - 5 + lean + dx, floor + 22, cz + 2 + dz)
                for dx, dz in ((-canopy_width, 0), (-canopy_width // 2, -canopy_depth),
                               (canopy_width // 2, -canopy_depth), (canopy_width, 0),
                               (canopy_width // 2, canopy_depth), (-canopy_width // 2, canopy_depth))]
        apex = vertex(cx - 5 + lean, floor + 22 + canopy_height, cz + 2)
        for index, uv in zip(ring + [apex],
                             ((0, 16), (8, 0), (24, 0), (31, 16),
                              (24, 31), (8, 31), (16, 16))):
            uvs[index] = uv
        for side, brightness in enumerate((100, 86, 78, 92, 114, 122)):
            face(ring[(side + 1) % 6], ring[side], apex,
                 shifted_colour(colour, brightness))
        pyramid(cx + lean, cz - 3, canopy_width * 2 // 3, canopy_depth * 2 // 3,
                canopy_height // 2, canopy_tips or colour, 22 + canopy_height * 3 // 4)
    elif kind == 3:  # mountain: fractured stone, with a smaller weathered spur
        stone_tones = ((111, 128, 136), (130, 125, 112), (115, 132, 125))
        stone = stone_tones[(roll >> 15) % len(stone_tones)]
        boulder(cx - 12, cz + 7, 48, 42, 102, stone)
        pyramid(cx + 32, cz - 17, 29, 26, 65, shifted_colour(stone, 106))
    elif kind == 11:  # bamboo: solid clustered stalks
        box(cx - 9, cz + 4, 4, 4, 108, colour)
        box(cx + 10, cz - 3, 4, 4, 128, light)
        box(cx + 1, cz + 13, 3, 3, 91, shifted_colour(colour, 90))
    elif kind == 10:  # farmland: short crop rows with visible volume
        for offset, height in ((-22, 42), (0, 54), (22, 48)):
            box(cx + offset, cz + offset // 6, 4, 5, height, colour, lean=3 + (height - 42) // 4)
    elif kind in (0, 6):  # water/swamp: sparse native reed fans
        for offset, height in ((-11, 45), (12, 58)):
            pyramid(
                cx + offset, cz + offset // 5, 4, 5, height,
                light if offset < 0 else colour,
            )
    elif kind in (1, 12):  # road/paved: two shallow raised stones
        box(cx - 22, cz + 8, 27, 20, 9, colour)
        box(cx + 24, cz - 14, 24, 18, 7, light)
    elif kind == 8:  # ruins: broken wall profile plus fallen masonry
        if roll & 3 == 0:
            box(cx - 25, cz, 7, 9, 58, colour)
            box(cx + 25, cz, 7, 9, 58, light)
            box(cx, cz, 33, 10, 12, colour, 58)
        else:
            box(cx - 10, cz, 28, 8, 58, colour)
        box(cx + 29, cz + 15, 20, 16, 15, light)
    elif kind == 9:  # meadow: rounded low scrub, not miniature conifers
        boulder(cx - 18, cz + 7, 24, 21, round(31 * scale[1]), colour)
        boulder(cx + 24, cz - 13, 17, 15, round(23 * scale[1]), light)
    elif kind == 5:  # snow: one clear faceted ice shard
        pyramid(cx, cz, 19, 16, 82, light)
    elif kind == 4:  # sand: broad, low dune crest
        pyramid(cx, cz, 48, 31, 30, colour)
    else:  # hills/grass: a restrained cluster of low-poly shrubs or rocks
        pyramid(cx - 18, cz + 7, 25, 22, round(50 * scale[1]), colour)
        pyramid(cx + 24, cz - 13, 18, 16, round(38 * scale[1]), light)


def append_keep_part(vertices: list, uvs: list, triangles: list, part: dict,
                     centre_x: int, centre_z: int, texture: int,
                     cell_lifts: dict, width: int, height: int) -> None:
    points, faces, source_uvs = textured_part_mesh(part, 8)
    if part["shape"] == "box" and min(part["size"][0], part["size"][2]) > 4:
        # A single roof-sized triangle crosses many floor ordering buckets.
        # Split its top into tile-sized faces so the PS1 painter's ordering
        # cannot draw nearer courtyard tiles over the raised stone terrace.
        faces = [face for face in faces if face_normal(points, face)[1] < 0.5]
        first_top = len(points)
        cx, cy, cz = part["centre"]
        sx, sy, sz = part["size"]
        for z in range(6):
            for x in range(6):
                px, pz = cx + (x / 5 - 0.5) * sx, cz + (z / 5 - 0.5) * sz
                points.append((px, cy + sy / 2, pz))
                source_uvs.append((px * 10 + 64, pz * 10 + 64))
        for z in range(5):
            for x in range(5):
                i = first_top + z * 6 + x
                faces.extend(((i, i + 1, i + 7), (i, i + 7, i + 6)))
    faces = [face for face in faces
             if not (face_normal(points, face)[1] < -0.5 or
                     face_normal(points, face)[2] > 0.2 and face_normal(points, face)[1] < 0.4)]
    if not part["masonry"] and part["size"][0] < 0.02 and part["colour"][0] > part["colour"][1] * 2:
        faces = [face for face in faces if face_normal(points, face)[0] < -0.5]
    used = sorted({index for face in faces for index in face})
    first = len(vertices)
    indices = {old: first + new for new, old in enumerate(used)}
    bottom = min(point[1] for point in points)
    tile_x = round((centre_x / 64 + width - 1) / 2 + part["centre"][0])
    tile_y = round((height - 1 - centre_z / 64) / 2 + part["centre"][2])
    floor = surface_relief(tile_x, tile_y, cell_lifts) - 4
    for old in used:
        x, y, z = points[old]
        elevation = round(y * 128)
        if part["grounded"] and abs(y - bottom) < 0.0001:
            elevation = min(elevation, floor)
        paint = pack_vertex_tint(keep_vertex_tint((x, y, z))) if part["masonry"] else 0
        vertices.append((centre_x + round(x * 128), elevation, centre_z - round(z * 128), paint))
        u, v = source_uvs[old]
        uvs.append((max(0, min(127, round(u))), max(0, min(127, round(v)))))
    for face in faces:
        normal = face_normal(points, face)
        triangles.append(tuple(indices[index] for index in face) +
                         (texture if part["masonry"] else 0, 255,
                          *lit_colour(part["colour"], normal)))


def compact_flat_mesh(vertices: list, uvs: list, triangles: list) -> tuple[list, list, list]:
    """Share identical exported vertices without changing faces or materials.

    Flat scenery has per-face baked colour and one unused up normal. Texture
    seams must stay separate; untextured faces need only the same position.
    Work on final integer coordinates, as those are what the console projects.
    """
    points, coordinates, faces = [], [], []
    remap = {}
    for face in triangles:
        mapped = []
        for index in face[:3]:
            uv = uvs[index] if face[3] else (0, 0)
            key = (vertices[index], uv)
            if key not in remap:
                remap[key] = len(points)
                points.append(vertices[index])
                coordinates.append(uv)
            mapped.append(remap[key])
        faces.append(tuple(mapped) + face[3:])
    return points, coordinates, faces


def castle_masonry_uv(point, normal, across, down, right=.499, front=-.499):
    # The 128-square atlas repeats the same 32-square stone sample. A merged
    # run must traverse another repeat for every extra board cell it covers.
    x, y, z = point
    def along(value, span):
        coordinate = (value + 0.5 + (span - 1 if value > 0 else 0)) * 32
        return max(0, min(span * 32 - 1, round(coordinate)))
    u, v = along(x, across), along(z, down)
    if abs(normal[1]) >= max(abs(normal[0]), abs(normal[2])):
        return u, v
    # Both upright faces begin at their shared front-right edge. Keeping that
    # UV seam welded preserves the vertex budget of the authored box.
    horizontal = v - along(front, down) if abs(normal[0]) > abs(normal[2]) else along(right, across) - u
    return horizontal, round((2 - y) * 32)


def append_settlement_model(board_vertices, board_uvs, board_triangles, kind, settlement_models, terrain_indices,
                            spans=(1, 1)):
    cx = cz = floor = 0
    if kind.startswith("cottage_3d_"):
        # True 4-sided 28-triangle textured 3D cottage (walls, gables, stone chimney,
        # overhanging pitched roof & fascia eaves) supporting full 4-way camera orbit.
        _prefix, _tag, fam_s, draw_s, mir_s = kind.split("_")
        family_i = int(fam_s) % 7
        variant = int(draw_s) & 3
        mirror = int(mir_s) != 0
        rot90 = (variant == 2)
        wall_palettes = (
            (244, 236, 224), (239, 231, 214), (216, 190, 154), (200, 216, 228),
            (242, 234, 216), (200, 208, 178), (156, 148, 164),
        )
        roof_variants = ((216, 104, 76), (182, 136, 88), (138, 154, 174), (216, 176, 98))
        family_roofs = (None, (82, 100, 120), (156, 104, 66), (112, 144, 172),
                        (200, 156, 76), (90, 132, 74), (94, 82, 108))
        wall_col = wall_palettes[family_i]
        roof_col = family_roofs[family_i] or roof_variants[variant]
        chim_col = (182, 176, 166)
        hw = 70 if variant == 3 else (66 if variant == 1 else 72)
        hd = 58 if variant == 3 else (56 if variant == 1 else 60)
        wall_h = 80 if variant == 3 else 68
        roof_h = 68 if variant == 3 else 60
        ex, ez, edrop = hw + 10, hd + 14, 8
        wall_tex = terrain_indices.get(-101, 0)
        roof_tex = terrain_indices.get(-102, 0)

        def xf(lx: int, ly: int, lz: int) -> tuple[int, int, int]:
            # Pure right-handed Y-axis rotations (determinant == +1 ALWAYS) so every
            # outer wall, gable, chimney, and roof slope has strictly outward PS1 winding.
            if mirror:
                lx, lz = -lx, -lz
            if rot90:
                return (lz, ly, -lx)
            return (lx, ly, lz)

        def add_quad(p0, p1, p2, p3, u0, v0, u1, v1, tex, col, ao_bot=True):
            base = len(board_vertices)
            bot_paint = pack_vertex_tint((204, 202, 196)) if ao_bot else 0
            pts = (xf(*p0), xf(*p1), xf(*p2), xf(*p3))
            board_vertices.extend([
                (*pts[0], bot_paint), (*pts[1], bot_paint), (*pts[2], 0), (*pts[3], 0),
            ])
            board_uvs.extend([(u0, v1), (u1, v1), (u1, v0), (u0, v0)])
            norm = face_normal(pts, (0, 1, 2))
            lit = lit_colour(col, (-norm[0], -norm[1], -norm[2]))
            board_triangles.extend([
                (base, base + 1, base + 2, tex, 255, *lit),
                (base, base + 2, base + 3, tex, 255, *lit),
            ])

        def add_tri(p0, p1, p2, uv0, uv1, uv2, tex, col):
            base = len(board_vertices)
            pts = (xf(*p0), xf(*p1), xf(*p2))
            board_vertices.extend([(*pts[0], 0), (*pts[1], 0), (*pts[2], 0)])
            board_uvs.extend([uv0, uv1, uv2])
            norm = face_normal(pts, (0, 1, 2))
            lit = lit_colour(col, (-norm[0], -norm[1], -norm[2]))
            board_triangles.append((base, base + 1, base + 2, tex, 255, *lit))

        add_quad((-hw, 0, hd), (hw, 0, hd), (hw, wall_h, hd), (-hw, wall_h, hd), 32, 0, 63, 31, wall_tex, wall_col)
        add_quad((hw, 0, -hd), (-hw, 0, -hd), (-hw, wall_h, -hd), (hw, wall_h, -hd), 0, 0, 31, 31, wall_tex, wall_col)
        add_quad((hw, 0, hd), (hw, 0, -hd), (hw, wall_h, -hd), (hw, wall_h, hd), 0, 0, 31, 31, wall_tex, wall_col)
        add_quad((-hw, 0, -hd), (-hw, 0, hd), (-hw, wall_h, hd), (-hw, wall_h, -hd), 0, 0, 31, 31, wall_tex, wall_col)
        add_tri((hw, wall_h, hd), (hw, wall_h, -hd), (hw, wall_h + roof_h, 0), (0, 24), (31, 24), (16, 0), wall_tex, wall_col)
        add_tri((-hw, wall_h, -hd), (-hw, wall_h, hd), (-hw, wall_h + roof_h, 0), (0, 24), (31, 24), (16, 0), wall_tex, wall_col)
        cx0, cx1 = -hw + 14, -hw + 32
        cz0, cz1 = -hd + 10, -hd + 28
        cy0, cy1 = wall_h + 10, wall_h + roof_h + 18
        add_quad((cx0, cy0, cz1), (cx1, cy0, cz1), (cx1, cy1, cz1), (cx0, cy1, cz1), 0, 26, 20, 31, wall_tex, chim_col, False)
        add_quad((cx1, cy0, cz0), (cx0, cy0, cz0), (cx0, cy1, cz0), (cx1, cy1, cz0), 0, 26, 20, 31, wall_tex, chim_col, False)
        add_quad((cx1, cy0, cz1), (cx1, cy0, cz0), (cx1, cy1, cz0), (cx1, cy1, cz1), 0, 26, 20, 31, wall_tex, chim_col, False)
        add_quad((cx0, cy0, cz0), (cx0, cy0, cz1), (cx0, cy1, cz1), (cx0, cy1, cz0), 0, 26, 20, 31, wall_tex, chim_col, False)
        add_quad((cx0, cy1, cz1), (cx1, cy1, cz1), (cx1, cy1, cz0), (cx0, cy1, cz0), 0, 26, 20, 31, wall_tex, (124, 120, 114), False)
        add_quad((-ex, wall_h - edrop, ez), (ex, wall_h - edrop, ez), (ex, wall_h + roof_h, 0), (-ex, wall_h + roof_h, 0), 0, 0, 63, 31, roof_tex, roof_col, False)
        add_quad((ex, wall_h - edrop, -ez), (-ex, wall_h - edrop, -ez), (-ex, wall_h + roof_h, 0), (ex, wall_h + roof_h, 0), 0, 0, 63, 31, roof_tex, roof_col, False)
        add_quad((-ex, wall_h - edrop - 4, ez), (ex, wall_h - edrop - 4, ez), (ex, wall_h - edrop, ez), (-ex, wall_h - edrop, ez), 0, 24, 63, 31, roof_tex, shifted_colour(roof_col, 78), False)
        add_quad((ex, wall_h - edrop - 4, -ez), (-ex, wall_h - edrop - 4, -ez), (-ex, wall_h - edrop, -ez), (ex, wall_h - edrop, -ez), 0, 24, 63, 31, roof_tex, shifted_colour(roof_col, 78), False)
        return
    if kind.startswith("house_cutout_") or kind == "grove_cutout":
        _prefix,_cutout,drawing,mirror = kind.split("_") if kind != "grove_cutout" else ("grove", "cutout", "4", "0")
        # Same full camera-facing canvas as Godot Sprite3D, fixed board angle.
        angle = math.radians(40.0)
        style = scenery_style(Path(__file__).resolve().parents[4])["ancientGrove" if kind == "grove_cutout" else "houses"]
        half = style["portableCanvasSide"] * 64
        centre = half * math.cos(angle)
        for x,y in [(-half,-half),(half,-half),(half,half),(-half,half)]:
            paint = pack_vertex_tint(CUTOUT_BASE) if y < 0 else 0
            board_vertices.append((round(x), round(centre + y * math.cos(angle)),
                                   round(-y * math.sin(angle)), paint))
        board_uvs.extend([(95 if mirror == "1" else 0,95),(0 if mirror == "1" else 95,95),(0 if mirror == "1" else 95,0),(95 if mirror == "1" else 0,0)])
        texture = terrain_indices[-100 if kind == "grove_cutout" else -10-int(drawing)]
        board_triangles.extend([(0,1,2,texture,255,255,255,255),(0,2,3,texture,255,255,255,255)])
        return
    # Several hundred faces per orchard tree can fill the command buffer in
    # a single grove. Paint their small faces at export like the terrain forms.
    flat_paint = kind.startswith("orchard_tree_")
    for part in settlement_models[kind]:
        source_indices = part["indices"]
        remap = {}
        masonry = part["masonry"] and (kind == "castle_roof" or kind.startswith("castle_wall_"))
        if masonry:
            right = max(point[0] for point in part["vertices"])
            front = min(point[2] for point in part["vertices"])
        source_uvs = part["uvs"]
        has_authored_uvs = any(abs(u) > 1e-4 or abs(v) > 1e-4 for u, v in source_uvs)
        if part["masonry"]:
            material = terrain_indices[-4 if kind.startswith("castle_") else -3]
        elif flat_paint or -1 not in terrain_indices:
            material = 0
        else:
            cr, cg, cb = part["colour"]
            if kind == "walled_garden" and cg > cr + 8 and cg > cb + 6 and -2 in terrain_indices:
                material = terrain_indices[-2]
            elif (kind in ("abandoned_cart", "orchard_bell", "castle_door") or (
                kind in ("village_well", "walled_garden") and cr > cb + 14
            ) or (kind.startswith("signal_beacon_") and cr > cb + 16 and cg < 200)) and -1 in terrain_indices:
                material = terrain_indices[-1]
            elif -3 in terrain_indices:
                material = terrain_indices[-3]
            else:
                material = 0
        for offset in range(0, len(source_indices), 3):
            face = source_indices[offset:offset + 3]
            normal = face_normal(part["vertices"], face)
            # The board uses a fixed camera direction. Drop buried and
            # rear faces exactly as the shared keep path already does.
            if normal[1] < -0.5 or (normal[2] > 0.2 and normal[1] < 0.4):
                continue
            mapped = []
            for old in face:
                point, uv = part["vertices"][old], source_uvs[old]
                if masonry:
                    texel = castle_masonry_uv(point, normal, *spans, right, front)
                elif has_authored_uvs:
                    texel = tuple(max(0, min(31, round(value * 31))) for value in uv)
                elif material:
                    anx, any_, anz = abs(normal[0]), abs(normal[1]), abs(normal[2])
                    if any_ >= anx and any_ >= anz:
                        bu, bv = point[0], point[2]
                    elif anx >= anz:
                        bu, bv = point[2], -point[1]
                    else:
                        bu, bv = point[0], -point[1]
                    texel = (int(round(bu * 24)) & 31, int(round(bv * 24)) & 31)
                else:
                    texel = (0, 0)
                key = (tuple(point), texel if material else ())
                if key not in remap:
                    px, py, pz = point
                    remap[key] = len(board_vertices)
                    paint = 0 if flat_paint else pack_vertex_tint(model_tint(kind, point))
                    board_vertices.append((cx + round(px * 128), floor + round(py * 128),
                                           cz - round(pz * 128), paint))
                    board_uvs.append(texel)
                mapped.append(remap[key])
            colour = lit_colour(part["colour"], normal)
            if flat_paint:
                centre = tuple(sum(part["vertices"][old][axis] for old in face) / 3
                               for axis in range(3))
                colour = shade_model(kind, centre, colour)
            board_triangles.append(tuple(mapped) + (material, 255, *colour))


def scenery_position(repo: Path, x: int, y: int, kind: str, size: int, width: int, height: int) -> tuple[int, int]:
    offset = house_at(repo, x, y)["offset"] if kind.startswith("house_cutout_") else (0, 0)
    return ((x * 2 + size - width) * 64 + round(offset[0] * 128),
            (height - y * 2 - size) * 64 - round(offset[1] * 128))


def scenery_cache_peak(instances: list[tuple], groups: dict, width: int, height: int,
                       scroll_batches: list[tuple] | None = None,
                       roof_groups: dict | None = None,
                       wide_camera: bool = False) -> tuple[int, int]:
    # Match tick_camera's centre-based culling at every possible camera centre.
    # For each roof group reserve the larger of its reduced mesh and its
    # individual cells. A reveal can select the cells independently per group.
    repo = Path(__file__).resolve().parents[4]
    costs = []
    for x, y, kind, size in instances:
        if scroll_batches is not None and kind.startswith("castle_wall_"):
            continue
        px, pz = scenery_position(repo, x, y, kind, size, width, height)
        roof = (roof_groups or {}).get((x, y), 0) if kind in ROOF_MODELS else 0
        costs.append((int(px / 64), int(pz / 64), len(groups[kind][0]), len(groups[kind][2]), 0, roof))
    for x, y, kind, roof in scroll_batches or []:
        px, pz = scenery_position(repo, x, y, kind, SCROLL_SCENERY_BLOCK, width, height)
        costs.append((int(px / 64), int(pz / 64), len(groups[kind][0]), len(groups[kind][2]),
                      SCROLL_SCENERY_BLOCK, -roof))
    view_tiles = CAMERA_WIDE_TILES if wide_camera else (CAMERA_VIEW_TILES_X, CAMERA_VIEW_TILES_Y)
    half_x, half_z = view_tiles[0] + 2, view_tiles[1] + 2
    peak_v = peak_t = 0
    for focus_x in range(-width - half_x, width + half_x + 1):
        for focus_z in range(-height - half_z, height + half_z + 1):
            total_v = total_t = 0
            roofs = {}
            for x, z, verts, tris, margin, roof in costs:
                if abs(x - focus_x) > half_x + margin or abs(z - focus_z) > half_z + margin:
                    continue
                if not roof:
                    total_v += verts
                    total_t += tris
                else:
                    old_v, old_t = roofs.get(roof, (0, 0))
                    roofs[roof] = (old_v + verts, old_t + tris)
            for roof in {abs(key) for key in roofs}:
                full = roofs.get(roof, (0, 0))
                reduced = roofs.get(-roof, (0, 0))
                total_v += max(full[0], reduced[0])
                total_t += max(full[1], reduced[1])
            peak_v = max(peak_v, total_v)
            peak_t = max(peak_t, total_t)
    return peak_v, peak_t


def scenery_rectangles(cells, extend_x, extend_y):
    """Cover each authored cell once without spanning any empty cell."""
    remaining = set(cells)
    for x, y in sorted(cells, key=lambda cell: (cell[1], cell[0])):
        if (x, y) not in remaining:
            continue
        across, down = 1, 1
        while extend_x and (x + across, y) in remaining:
            across += 1
        while extend_y and all((x + dx, y + down) in remaining for dx in range(across)):
            down += 1
        remaining.difference_update((x + dx, y + dy)
                                    for dx in range(across) for dy in range(down))
        yield x, y, across, down


def scroll_scenery_batches(instances, models, textures, cell_lifts, relief_mode):
    """Use one stone surface per uninterrupted roof patch or wall run."""
    blocks = {}
    size = SCROLL_SCENERY_BLOCK
    for x, y, kind, _size in instances:
        is_roof = kind in ROOF_MODELS
        if not is_roof and not kind.startswith("castle_wall_"):
            continue
        ox, oy = x // size * size, y // size * size
        floor = surface_relief(x, y, cell_lifts) if relief_mode == "smooth" else 0
        shapes = blocks.setdefault((ox, oy, is_roof), {})
        shapes.setdefault((kind, floor), []).append((x, y))

    batches = []
    roof_groups = {}
    for index, ((ox, oy, is_roof), shapes) in enumerate(sorted(blocks.items())):
        vertices, uvs, triangles = [], [], []
        roof_group = index + 1 if is_roof else 0
        for (kind, floor), cells in shapes.items():
            stone = {kind: models[kind][:1]}
            if is_roof:
                for cell in cells:
                    roof_groups[cell] = roof_group
            runs = scenery_rectangles(cells, is_roof or kind == "castle_wall_horizontal",
                                       is_roof or kind == "castle_wall_vertical")
            for x, y, across, down in runs:
                local, local_uvs, local_faces = [], [], []
                append_settlement_model(local, local_uvs, local_faces, kind, stone, textures, (across, down))
                if is_roof:
                    top = max(vertex[1] for vertex in local)
                    local_faces = [face for face in local_faces if all(local[i][1] == top for i in face[:3])]
                # Stretch the existing surface only over adjoining cells of
                # the same model and height. Doors and roof holes stay open.
                dx = ((x - ox) * 2 + across - size) * 64
                dz = (size - (y - oy) * 2 - down) * 64
                first = len(vertices)
                vertices.extend((vx + dx + ((across - 1) * 64 if vx > 0 else -(across - 1) * 64),
                                 vy + floor,
                                 vz + dz + ((down - 1) * 64 if vz > 0 else -(down - 1) * 64), tag)
                                for vx, vy, vz, tag in local)
                uvs.extend(local_uvs)
                triangles.extend((a + first, b + first, c + first, *material)
                                 for a, b, c, *material in local_faces)
        mesh = compact_flat_mesh(vertices, uvs, triangles)
        batches.append((ox, oy, f"scroll_scenery_{index}", roof_group, mesh))
    return batches, roof_groups


def write_meshes(
    output: Path,
    cell_groups: list[tuple[tuple[int, int], list[tuple[int, int, int, bool, int, int]]]],
    width: int, height: int,
    terrain_form_cells: list[tuple[int, int, int]],
    terrain_indices: dict[int, int], seed: int,
    relief_mode: str, cell_lifts: dict[tuple[int, int], int],
    hidden_cells: list[int],
    castle_cells: list[tuple[int, int]],
    keep_parts: list[dict] | None = None,
    settlement_instances: list[tuple] | None = None,
    settlement_models: dict | None = None,
    mesh_vertex_limit: int = MAX_CACHE_VERTICES,
    scenery_metadata: list | None = None,
    surface_count: int = 0,
    foliage_metadata: list | None = None,
    bridges: dict | None = None,
    per_cell_roofs: bool = False,
    scroll_scenery: bool = False,
    theme: int = 0,
    baked_ground: tuple[ScrollGroundPage, ...] = (),
    ground_paint: dict[tuple[int, int], int] | None = None,
    surface_patches=None,
    river_channel=None,
    wide_camera: bool = False,
    allied_sight: bool = False,
) -> tuple[int, int, list[tuple[int, int, int, int, int, int, int]]]:
    ground_paint = ground_paint or {}
    surface_patches = surface_patches or {}
    river_uv = ((0, 0), (0, 31), (31, 0), (31, 31)) if river_channel == "horizontal" else (
        (0, 0), (31, 0), (0, 31), (31, 31)
    )
    keep_parts = keep_parts or []
    bridges = bridges or {}
    settlement_instances = settlement_instances or []
    settlement_models = settlement_models or {}
    occupied = {(x + dx, y + dy) for x, y, _kind, size in settlement_instances for dy in range(size) for dx in range(size)}
    keep_centre_x = keep_centre_z = 0
    if keep_parts and castle_cells:
        keep_centre_x = (min(x for x, _ in castle_cells) + max(x for x, _ in castle_cells) + 1 - width) * 64
        keep_centre_z = (height - min(y for _, y in castle_cells) - max(y for _, y in castle_cells) - 1) * 64
    board_groups: list[tuple[
        list[tuple[int, int, int, int]], list[tuple[int, int]],
        list[tuple[int, int, int, int, int, int, int, int]],
        tuple[int, int, int, int],
    ]] = []
    foliage_groups = []
    page_origins: list[tuple[int, int]] = []
    sight_forms = {(x, y): (x, y, kind) for x, y, kind in terrain_form_cells} if allied_sight else {}
    for group_index, (key, group_cells) in enumerate(cell_groups):
        # The complete floor is drawn once. Near scenery remains paged.
        floor_cells = group_cells if not surface_count or group_index < surface_count else []
        board_vertices: list[tuple[int, int, int, int]] = []
        board_uvs: list[tuple[int, int]] = []
        board_triangles: list[tuple[int, int, int, int, int, int, int, int]] = []
        min_x = min(cell[0] for cell in group_cells)
        min_y = min(cell[1] for cell in group_cells)
        max_x = max(cell[0] + cell[4] for cell in group_cells)
        max_y = max(cell[1] + cell[5] for cell in group_cells)
        if relief_mode == "smooth":
            # Runs align to four-cell anchors. A shared grid can therefore use
            # a monotonic 0..127 texture ramp inside one anchor and reverse it
            # in the next without collapsing a patch's UVs at the apex.
            u_wave = (0, 31, 63, 95, 127, 95, 63, 31)
            relief_min_x = min(cell[0] for cell in cell_lifts)
            grid: dict[tuple[int, int], int] = {}
            corners = {
                point for x, y, _kind, _authored, span_x, span_y in floor_cells
                for point in ((x, y), (x + span_x, y),
                              (x, y + span_y), (x + span_x, y + span_y))
            }
            for grid_y, grid_x in sorted((y, x) for x, y in corners):
                grid[(grid_x, grid_y)] = len(board_vertices)
                board_vertices.append((
                    (grid_x * 2 - width) * 64,
                    corner_relief(grid_x, grid_y, cell_lifts),
                    (height - grid_y * 2) * 64,
                    ground_paint.get((grid_x, grid_y), 0),
                ))
                board_uvs.append((
                    u_wave[(grid_x - relief_min_x) % len(u_wave)],
                    31 if grid_y & 1 else 0,
                ))
            for x, y, kind, authored, span_x, span_y in floor_cells:
                top_left = grid[(x, y)]
                top_right = grid[(x + span_x, y)]
                bottom_left = grid[(x, y + span_y)]
                bottom_right = grid[(x + span_x, y + span_y)]
                heights = (
                    board_vertices[top_left][1], board_vertices[top_right][1],
                    board_vertices[bottom_left][1],
                    board_vertices[bottom_right][1],
                )
                relief_shade = min(24, (max(heights) - min(heights)) * 2)
                shade = max(0, (255 if authored else 210) - relief_shade)
                texture = terrain_indices[kind]
                patch = surface_patches.get((x, y, span_x, span_y))
                if patch or (kind == 0 and river_channel and authored):
                    if patch:
                        page, uv = patch
                        texture = terrain_indices[SURFACE_BAKE_MATERIAL] + page
                    else:
                        shift = ((x + 3 * y) & 3) * 32
                        uv = tuple((u + shift, v) for u, v in river_uv)
                    first = len(board_vertices)
                    board_vertices.extend(board_vertices[index] for index in
                                          (top_left, top_right, bottom_left, bottom_right))
                    board_uvs.extend(uv)
                    top_left, top_right, bottom_left, bottom_right = range(first, first + 4)
                board_triangles.extend((
                    (top_left, top_right, bottom_left, texture, shade,
                     255, 255, 255),
                    (bottom_left, top_right, bottom_right, texture,
                     shade, 255, 255, 255),
                ))
        else:
            for x, y, kind, authored, span_x, span_y in floor_cells:
                left = (x * 2 - width) * 64
                right = left + span_x * 128
                top = (height - y * 2) * 64
                bottom = top - span_y * 128
                first = len(board_vertices)
                board_vertices.extend((
                    (left, 0, top, ground_paint.get((x, y), 0)),
                    (right, 0, top, ground_paint.get((x + span_x, y), 0)),
                    (left, 0, bottom, ground_paint.get((x, y + span_y), 0)),
                    (right, 0, bottom, ground_paint.get((x + span_x, y + span_y), 0)),
                ))
                if authored:
                    variant = hash_cell(x, y, seed) % (5 - span_x)
                    u0 = variant * 32
                    u1 = u0 + span_x * 32 - 1
                else:
                    u0 = 0
                    u1 = min(127, span_x * 32 - 1)
                shade = 255 if authored else 210
                texture = terrain_indices[kind]
                patch = surface_patches.get((x, y, span_x, span_y))
                if patch:
                    page, uv = patch
                    texture = terrain_indices[SURFACE_BAKE_MATERIAL] + page
                elif kind == 0 and river_channel and authored:
                    shift = ((x + 3 * y) & 3) * 32
                    uv = tuple((u + shift, v) for u, v in river_uv)
                else:
                    uv = ((u0, 31), (u1, 31), (u0, 0), (u1, 0))
                board_uvs.extend(uv)
                board_triangles.extend((
                    (first, first + 1, first + 2, texture, shade,
                     255, 255, 255),
                    (first + 2, first + 1, first + 3, texture, shade,
                     255, 255, 255),
                ))
        for (bx, by), axis in bridges.items():
            if any(x <= bx < x + sx and y <= by < y + sy for x,y,_kind,_authored,sx,sy in floor_cells):
                top = surface_relief(bx, by, cell_lifts) + 6 if relief_mode == "smooth" else 6
                append_river_bridge(board_vertices, board_uvs, board_triangles,
                                    bx, by, axis, width, height, top, terrain_indices[-1])
        foliage_triangles = []
        if allied_sight:
            forms = (sight_forms[key],) if key in sight_forms else ()
        else:
            forms = [] if surface_count and group_index < surface_count else terrain_form_cells
        for x, y, kind in forms:
            if (x, y) in castle_cells or (x, y) in occupied:
                continue
            if not (min_x <= x < max_x and min_y <= y < max_y):
                continue
            # The outer floor guard closes the perspective frustum. Keep
            # expensive raised scenery to the nearer guard ring; distant floor
            # remains continuous and the next page supplies its nearer props.
            if not (key[0] - 1 <= x < key[0] + CAMERA_VIEW_TILES_X + 1 and
                    key[1] - 1 <= y < key[1] + CAMERA_VIEW_TILES_Y + 1):
                continue
            roll = hash_cell(x, y, seed)
            cx = (x * 2 + 1 - width) * 64 + (26 if roll & 1 else -26)
            cz = (height - y * 2 - 1) * 64 + (22 if roll & 2 else -22)
            floor = surface_relief(x, y, cell_lifts) if relief_mode == "smooth" else 0
            first_face = len(board_triangles)
            append_terrain_form(
                board_vertices, board_uvs, board_triangles,
                kind, cx, floor, cz, roll,
                terrain_indices, theme,
            )
            if kind == 2 and not allied_sight:
                # Keep trunks planted. Only the leaf material joins the small
                # moving batch; mesh data itself stays immutable at runtime.
                faces = board_triangles[first_face:]
                foliage_triangles.extend(face for face in faces if face[3] == terrain_indices[-2])
                board_triangles[first_face:] = [face for face in faces if face[3] != terrain_indices[-2]]
        for part in ([] if surface_count and group_index < surface_count else keep_parts):
            if part["upper"]:
                continue
            tile_x = (keep_centre_x / 64 + width - 1) / 2 + part["centre"][0]
            tile_y = (height - 1 - keep_centre_z / 64) / 2 + part["centre"][2]
            if min_x - 0.5 <= tile_x < max_x + 0.5 and min_y - 0.5 <= tile_y < max_y + 0.5:
                append_keep_part(board_vertices, board_uvs, board_triangles, part,
                                 keep_centre_x, keep_centre_z, terrain_indices[-4], cell_lifts, width, height)
        # Keep native triangle pairs together for the cached quad fast path,
        # and group their material descriptors to reduce texture switches.
        batches = [board_triangles[i:i + 2]
                   for i in range(0, len(board_triangles), 2)]
        batches.sort(key=lambda pair: pair[0][3])
        board_triangles = [triangle for pair in batches for triangle in pair]
        if not board_vertices:
            continue
        foliage_groups.append(compact_flat_mesh(
            board_vertices, board_uvs, foliage_triangles))
        board_vertices, board_uvs, board_triangles = compact_flat_mesh(
            board_vertices, board_uvs, board_triangles)
        page_origins.append(key)
        board_groups.append((
            board_vertices, board_uvs, board_triangles,
            (min_x, min_y, max_x, max_y),
        ))

    billboard_vertices = [(-512, 0, 0, 0), (512, 0, 0, 0), (512, 1024, 0, 0), (-512, 1024, 0, 0)]
    billboard_uvs = [(0, 63), (63, 63), (63, 0), (0, 0)]

    # A tile is 128 scene units across. The cursor mesh uses a 1/16 scale, so
    # +/-960 covers 120 of them and leaves only a four-unit breathing edge.
    # Four narrow quads make a border instead of the old solid 56-unit square:
    # the player can now see which whole tile is selected without losing the
    # terrain, unit feet, or team-colour information inside it.
    cursor_vertices = [
        (-960, 28, -960, 0), (960, 28, -960, 0),
        (960, 28, -800, 0), (-960, 28, -800, 0),
        (800, 28, -800, 0), (960, 28, -800, 0),
        (960, 28, 800, 0), (800, 28, 800, 0),
        (-960, 28, 800, 0), (960, 28, 800, 0),
        (960, 28, 960, 0), (-960, 28, 960, 0),
        (-960, 28, -800, 0), (-800, 28, -800, 0),
        (-800, 28, 800, 0), (-960, 28, 800, 0),
    ]
    cursor_triangles = tuple(
        triangle
        for first in range(0, len(cursor_vertices), 4)
        for triangle in (
            (first, first + 2, first + 1),
            (first, first + 3, first + 2),
        )
    )
    visibility_vertices: list[tuple[int, int, int, int]] = []
    visibility_uvs: list[tuple[int, int]] = []
    visibility_triangles: list[tuple] = []
    if allied_sight:
        visibility_vertices.extend(((-64, 0, 64, 0), (64, 0, 64, 0),
                                    (-64, 0, -64, 0), (64, 0, -64, 0)))
        visibility_uvs.extend(((0, 0),) * 4)
        visibility_triangles.extend(((0, 1, 2, 0, 255, 31, 43, 61),
                                     (2, 1, 3, 0, 255, 31, 43, 61)))
    for part in keep_parts:
        if part["upper"]:
            append_keep_part(visibility_vertices, visibility_uvs, visibility_triangles, part,
                             keep_centre_x, keep_centre_z, terrain_indices[-4], cell_lifts, width, height)
    for order, cell in enumerate([] if keep_parts or per_cell_roofs else hidden_cells):
        x = cell % width
        y = cell // width
        left = (x * 2 - width) * 64
        right = left + 128
        top = (height - y * 2) * 64
        bottom = top - 128
        roof = surface_relief(x, y, cell_lifts) + 43
        first = len(visibility_vertices)
        visibility_vertices.extend((
            (left, roof, top, 0), (right, roof, top, 0),
            (left, roof, bottom, 0), (right, roof, bottom, 0),
        ))
        visibility_uvs.extend(((0, 0), (0, 0), (0, 0), (0, 0)))
        colour = (109, 59, 49) if order % 2 == 0 else (91, 48, 43)
        visibility_triangles.extend((
            (first, first + 1, first + 2, 0, 255, *colour),
            (first + 2, first + 1, first + 3, 0, 255, *colour),
        ))
    visibility_vertices, visibility_uvs, visibility_triangles = compact_flat_mesh(
        visibility_vertices, visibility_uvs, visibility_triangles)
    # The close view used to expose the edge of one small quad, making its
    # actors look as though they stood on a card in empty space. A modest grid
    # reaches past the camera frustum, repeats a readable material instead of
    # stretching it, and still costs much less geometry than one board page.
    combat_floor_vertices: list[tuple[int, int, int, int]] = []
    combat_floor_uvs: list[tuple[int, int]] = []
    combat_floor_triangles: list[tuple[int, int, int, int]] = []
    combat_floor_columns = 6
    combat_floor_rows = 8
    combat_floor_cell = 144
    combat_floor_left = -(combat_floor_columns * combat_floor_cell) // 2
    combat_floor_front = (combat_floor_rows * combat_floor_cell) // 3
    for row in range(combat_floor_rows):
        front = combat_floor_front - row * combat_floor_cell
        back = front - combat_floor_cell
        for column in range(combat_floor_columns):
            left = combat_floor_left + column * combat_floor_cell
            right = left + combat_floor_cell
            first = len(combat_floor_vertices)
            combat_floor_vertices.extend((
                (left, 0, front, 0), (right, 0, front, 0),
                (left, 0, back, 0), (right, 0, back, 0),
            ))
            combat_floor_uvs.extend(((0, 31), (31, 31), (0, 0), (31, 0)))
            shade = 255 if (row + column) % 2 == 0 else 232
            combat_floor_triangles.extend((
                (first, first + 1, first + 2, shade),
                (first + 2, first + 1, first + 3, shade),
            ))
    combat_floor_counts: dict[int, int] = {}
    for _, group_cells in cell_groups:
        for _, _, terrain_id, authored, span_x, span_y in group_cells:
            if authored:
                combat_floor_counts[terrain_id] = (
                    combat_floor_counts.get(terrain_id, 0) + span_x * span_y
                )
    combat_floor_id = min(
        combat_floor_counts or terrain_indices,
        key=lambda terrain_id: (
            -combat_floor_counts.get(terrain_id, 0), terrain_id
        ),
    )
    combat_floor_texture = terrain_indices[combat_floor_id] if not allied_sight else 0

    # Only one terrain page is enabled by the camera at a time. All pages stay
    # in executable data, but the renderer's transformed-geometry cache must
    # hold the largest active page, not the sum of mutually exclusive pages.
    active_groups = [(len(group[0]) + len(foliage[0]), len(group[2]) + len(foliage[2]))
                     for group, foliage in zip(board_groups, foliage_groups)]
    paged_vertices = max((g[0] for g in active_groups[surface_count:]), default=0)
    paged_triangles = max((g[1] for g in active_groups[surface_count:]), default=0)
    if surface_count:
        vertex_count = sum(g[0] for g in active_groups[:surface_count]) + paged_vertices
        triangle_count = sum(g[1] for g in active_groups[:surface_count]) + paged_triangles
    else:
        vertex_count = paged_vertices
        triangle_count = paged_triangles
    scenery_groups = {}
    for _x, _y, kind, _size in settlement_instances:
        if kind in scenery_groups:
            continue
        verts, uvs, tris = [], [], []
        append_settlement_model(verts, uvs, tris, kind, settlement_models, terrain_indices)
        verts, uvs, tris = compact_flat_mesh(verts, uvs, tris)
        scenery_groups[kind] = (verts, uvs, tris)
    scenery_vertices, scenery_triangles = scenery_cache_peak(
        settlement_instances, scenery_groups, width, height, wide_camera=wide_camera,
    )
    scroll_batches, roof_groups = [], {}
    if scroll_scenery:
        batches, roof_groups = scroll_scenery_batches(
            settlement_instances, settlement_models, terrain_indices, cell_lifts, relief_mode,
        )
        for x, y, kind, roof, mesh in batches:
            scenery_groups[kind] = mesh
            scroll_batches.append((x, y, kind, roof))
        scroll_vertices, scroll_triangles = scenery_cache_peak(
            settlement_instances, scenery_groups, width, height, scroll_batches, roof_groups,
            wide_camera=wide_camera,
        )
        scenery_vertices = max(scenery_vertices, scroll_vertices)
        scenery_triangles = max(scenery_triangles, scroll_triangles)
    if any(len(group[0]) > mesh_vertex_limit for group in scenery_groups.values()):
        raise ValueError("a settlement model exceeds its per-mesh cache")
    lines = ["/* Generated from a real Grandleon scene manifest. Do not edit. */", '#include "../runtime/scene.h"', ""]
    lines += emit_vectors("k_billboard_vertices", billboard_vertices)
    lines += emit_vectors("k_billboard_normals", [(0, 0, 4096, 0)] * 4)
    lines.extend(("static const ps1_uv8 k_billboard_uvs[] = {", "    { 0, 63 }, { 63, 63 }, { 63, 0 }, { 0, 0 },", "};", "", "static const ps1_mesh_tri k_billboard_triangles[] = {", "    { .i0=0, .i1=1, .i2=2, .nz=4096, .shade=255, .color_r=255, .color_g=255, .color_b=255 },", "    { .i0=0, .i1=2, .i2=3, .nz=4096, .shade=255, .color_r=255, .color_g=255, .color_b=255 },", "};", ""))
    lines.extend((
        "static const ps1_uv8 k_billboard_mirrored_uvs[] = {",
        "    { 63, 63 }, { 0, 63 }, { 0, 0 }, { 63, 0 },",
        "};", "",
        "static const ps1_uv8 k_directional_billboard_uvs[] = {",
        "    { 0, 63 }, { 63, 63 }, { 63, 0 }, { 0, 0 },",
        "};", "",
        "static const ps1_uv8 k_directional_billboard_mirrored_uvs[] = {",
        "    { 63, 63 }, { 0, 63 }, { 0, 0 }, { 63, 0 },",
        "};", "",
    ))
    # Mipsync uses face normals for terrain meshes. Smooth lighting only
    # reads per-vertex normals from non-terrain meshes.
    chunk_descriptors: list[tuple[int, int, int, int, int, int, int]] = []
    chunk_mesh_lines: list[str] = []
    remembered_mesh_lines: list[str] = []
    for chunk_index, (vertices, uvs, triangles, bounds) in enumerate(board_groups):
        name = f"k_board_{chunk_index}"
        lines += emit_vectors(f"{name}_vertices", vertices)
        position_field = ""
        if chunk_index < surface_count:
            # Packed surface patches duplicate positions at texture seams.
            # Each reference also costs a lookup during face drawing, so use
            # the shared projection path where it can skip half the vertices.
            first_vertex = {}
            references = [first_vertex.setdefault(point, index) for index, point in enumerate(vertices)]
            if len(first_vertex) * 2 <= len(vertices):
                reference_name = f"{name}_position_refs"
                reference_field = f"{name.upper()}_POSITION_REFS"
                lines.append("#ifndef GRANDLEON_MIPSYNC_NO_FLOOR_PROJECTION_SHARING")
                lines.append(f"static const uint16_t {reference_name}[] = {{")
                for offset in range(0, len(references), 16):
                    lines.append("    " + ", ".join(map(str, references[offset:offset + 16])) + ",")
                lines.extend(("};", f"#define {reference_field} .position_refs={reference_name},",
                              "#else", f"#define {reference_field}", "#endif", ""))
                position_field = f"{reference_field} "
        lines.append(f"static const ps1_uv8 {name}_uvs[] = {{")
        lines.extend(f"    {{ {u}, {v} }}," for u, v in uvs)
        lines.extend(("};", "", f"static const ps1_mesh_tri {name}_triangles[] = {{"))
        for i0, i1, i2, texture, shade, red, green, blue in triangles:
            lines.append(f"    {{ .i0={i0}, .i1={i1}, .i2={i2}, .ny=4096, .shade={shade}, .color_r={red}, .color_g={green}, .color_b={blue}, .texture_index={texture} }},")
        lines.extend(("};", ""))
        centre_x = (min(vertex[0] for vertex in vertices) + max(vertex[0] for vertex in vertices)) // 2
        centre_z = (min(vertex[2] for vertex in vertices) + max(vertex[2] for vertex in vertices)) // 2
        radius = math.ceil(max(math.hypot(vertex[0] - centre_x, vertex[2] - centre_z) for vertex in vertices))
        flags = terrain_mesh_flags(vertices)
        chunk_mesh_lines.append(
            f"    {{ .verts={name}_vertices, .vert_count=sizeof({name}_vertices)/sizeof({name}_vertices[0]), .uvs={name}_uvs, .tris={name}_triangles, .tri_count=sizeof({name}_triangles)/sizeof({name}_triangles[0]), {position_field}.scale_q12=4096, .bounds_center_x={centre_x}, .bounds_center_z={centre_z}, .bounds_radius={radius}, .flags={flags} }},"
        )
        if allied_sight:
            lines.append(f"static const ps1_mesh_tri {name}_remembered_triangles[] = {{")
            for i0, i1, i2, texture, shade, red, green, blue in triangles:
                lines.append(f"    {{ .i0={i0}, .i1={i1}, .i2={i2}, .ny=4096, .shade={shade * 3 // 5}, .color_r={red}, .color_g={green}, .color_b={blue}, .texture_index={texture} }},")
            lines.extend(("};", ""))
            remembered_mesh_lines.append(
                chunk_mesh_lines[-1].replace(f"{name}_triangles", f"{name}_remembered_triangles")
            )
        start_x, start_y = page_origins[chunk_index]
        end_x = min(width, start_x + CAMERA_VIEW_TILES_X)
        end_y = min(height, start_y + CAMERA_VIEW_TILES_Y)
        focus_x = start_x + end_x - width
        focus_z = height - start_y - end_y
        chunk_descriptors.append((chunk_index + 2, *bounds, focus_x, focus_z))
    scenery_mesh_lines = []
    scenery_triangle_arrays = {}
    scenery_indices = {}
    scenery_mesh_start = len(board_groups) + 7 + int(allied_sight or (bool(hidden_cells) and not per_cell_roofs))
    for model_index, (kind, (verts, uvs, tris)) in enumerate(scenery_groups.items()):
        scenery_indices[kind] = scenery_mesh_start + model_index
        name = "k_scenery_" + kind
        lines += emit_vectors(name + "_vertices", verts)
        lines.append("static const ps1_uv8 " + name + "_uvs[] = {")
        lines += [f"    {{{u},{v}}}," for u,v in uvs]
        lines.append("};")
        # Meshes with identical ordered face data can share its read-only storage.
        triangle_key = tuple(tris)
        triangle_array = scenery_triangle_arrays.get(triangle_key)
        if triangle_array is None:
            triangle_array = f"{name}_triangles"
            scenery_triangle_arrays[triangle_key] = triangle_array
            lines.append(f"static const ps1_mesh_tri {triangle_array}[] = {{")
            for i0, i1, i2, texture, shade, r, g, b in tris:
                lines.append(f"    {{.i0={i0},.i1={i1},.i2={i2},.ny=4096,.shade={shade},.color_r={r},.color_g={g},.color_b={b},.texture_index={texture}}},")
            lines.append("};")
        centre_y = (min(v[1] for v in verts)+max(v[1] for v in verts))//2
        radius = math.ceil(max(math.sqrt(v[0]**2+(v[1]-centre_y)**2+v[2]**2) for v in verts))
        centre_x = centre_z = 0
        scenery_mesh_lines.append(
            f"    {{.verts={name}_vertices,.vert_count={len(verts)},.uvs={name}_uvs,"
            f".tris={triangle_array},.tri_count={len(tris)},.scale_q12=4096,"
            f".bounds_center_x={centre_x},.bounds_center_y={centre_y},.bounds_center_z={centre_z},"
            f".bounds_radius={radius},.flags={terrain_mesh_flags(verts)}}},"
        )
    if scenery_metadata is not None:
        for x,y,kind,size in settlement_instances:
            floor = max(surface_relief(x+dx,y+dy,cell_lifts) for dy in range(size) for dx in range(size)) if relief_mode == "smooth" else 0
            px, pz = scenery_position(Path(__file__).resolve().parents[4], x, y, kind, size, width, height)
            is_roof = kind in ROOF_MODELS
            roof_group = roof_groups.get((x, y), 0) if is_roof else 0
            full_detail_only = bool(roof_group or (scroll_batches and kind.startswith("castle_wall_")))
            scenery_metadata.append((scenery_indices[kind], px, floor, pz,
                kind.startswith("house_cutout_") or kind == "grove_cutout",
                y * width + x if is_roof else -1, int(full_detail_only), roof_group))
        for x, y, kind, roof in scroll_batches:
            px, pz = scenery_position(Path(__file__).resolve().parents[4], x, y, kind, SCROLL_SCENERY_BLOCK, width, height)
            scenery_metadata.append((scenery_indices[kind], px, 0, pz, False, -1, 2, roof))
    foliage_mesh_lines = []
    foliage_mesh_start = scenery_mesh_start + len(scenery_groups)
    for page, (verts, uvs, tris) in enumerate(foliage_groups):
        if not tris:
            if foliage_metadata is not None:
                foliage_metadata.append(0)
            continue
        if len(verts) > mesh_vertex_limit:
            raise ValueError("a foliage page exceeds its per-mesh cache")
        if foliage_metadata is not None:
            foliage_metadata.append(foliage_mesh_start + len(foliage_mesh_lines))
        name = f"k_foliage_{page}"
        lines += emit_vectors(name + "_vertices", verts)
        lines.append(f"static const ps1_uv8 {name}_uvs[] = {{")
        lines += [f"    {{{u},{v}}}," for u, v in uvs]
        lines += ["};", f"static const ps1_mesh_tri {name}_triangles[] = {{"]
        for i0, i1, i2, texture, shade, r, g, b in tris:
            lines.append(f"    {{.i0={i0},.i1={i1},.i2={i2},.ny=4096,.shade={shade},.color_r={r},.color_g={g},.color_b={b},.texture_index={texture}}},")
        lines.append("};")
        cx = (min(v[0] for v in verts) + max(v[0] for v in verts)) // 2
        cz = (min(v[2] for v in verts) + max(v[2] for v in verts)) // 2
        radius = math.ceil(max(math.hypot(v[0] - cx, v[2] - cz) for v in verts))
        foliage_mesh_lines.append(f"    {{.verts={name}_vertices,.vert_count={len(verts)},.uvs={name}_uvs,.tris={name}_triangles,.tri_count={len(tris)},.scale_q12=4096,.bounds_center_x={cx},.bounds_center_z={cz},.bounds_radius={radius},.flags={terrain_mesh_flags(verts)}}},")
    lines += emit_vectors("k_combat_floor_vertices", combat_floor_vertices)
    lines.append("static const ps1_uv8 k_combat_floor_uvs[] = {")
    lines.extend(f"    {{ {u}, {v} }}," for u, v in combat_floor_uvs)
    lines.extend(("};", "", "static const ps1_mesh_tri k_combat_floor_triangles[] = {"))
    for i0, i1, i2, shade in combat_floor_triangles:
        lines.append(
            f"    {{ .i0={i0}, .i1={i1}, .i2={i2}, .ny=4096, "
            f".shade={shade}, .color_r=255, .color_g=255, .color_b=255, "
            f".texture_index={combat_floor_texture} }},"
        )
    lines.extend(("};", ""))
    lines += emit_vectors("k_cursor_vertices", cursor_vertices)
    lines += emit_vectors(
        "k_cursor_normals", [(0, 4096, 0, 0)] * len(cursor_vertices)
    )
    if visibility_vertices:
        lines += emit_vectors("k_visibility_vertices", visibility_vertices)
        lines += emit_vectors(
            "k_visibility_normals",
            [(0, 4096, 0, 0)] * len(visibility_vertices),
        )
        lines.append("static const ps1_uv8 k_visibility_uvs[] = {")
        lines.extend(f"    {{ {u}, {v} }}," for u, v in visibility_uvs)
        lines.extend((
            "};", "", "static const ps1_mesh_tri k_visibility_triangles[] = {",
        ))
        for i0, i1, i2, texture, shade, red, green, blue in visibility_triangles:
            lines.append(
                f"    {{ .i0={i0}, .i1={i1}, .i2={i2}, .ny=4096, "
                f".shade={shade}, .color_r={red}, .color_g={green}, .color_b={blue}, .texture_index={texture} }},"
            )
        lines.extend(("};", ""))
        centre_x = (
            min(vertex[0] for vertex in visibility_vertices)
            + max(vertex[0] for vertex in visibility_vertices)
        ) // 2
        centre_y = (
            min(vertex[1] for vertex in visibility_vertices)
            + max(vertex[1] for vertex in visibility_vertices)
        ) // 2
        centre_z = (
            min(vertex[2] for vertex in visibility_vertices)
            + max(vertex[2] for vertex in visibility_vertices)
        ) // 2
        radius = math.ceil(max(
            math.sqrt(
                (vertex[0] - centre_x) ** 2
                + (vertex[1] - centre_y) ** 2
                + (vertex[2] - centre_z) ** 2
            )
            for vertex in visibility_vertices
        ))
        flags = terrain_mesh_flags(visibility_vertices)
        visibility_mesh_line = (
            "    { .verts=k_visibility_vertices, "
            ".vert_count=sizeof(k_visibility_vertices)/sizeof(k_visibility_vertices[0]), "
            ".uvs=k_visibility_uvs, .tris=k_visibility_triangles, "
            ".tri_count=sizeof(k_visibility_triangles)/sizeof(k_visibility_triangles[0]), "
            f".scale_q12=4096, .bounds_center_x={centre_x}, "
            f".bounds_center_y={centre_y}, .bounds_center_z={centre_z}, "
            f".bounds_radius={radius}, .flags={flags} }},"
        )
    else:
        visibility_mesh_line = None
    lines.append("static const ps1_uv8 k_cursor_uvs[] = {")
    lines.extend("    {0,0}," for _ in cursor_vertices)
    lines.extend(("};", "", "static const ps1_mesh_tri k_cursor_triangles[] = {"))
    lines.extend(
        f"    {{ .i0={i0}, .i1={i1}, .i2={i2}, .ny=4096, .shade=255, .color_r=255, .color_g=255, .color_b=255 }},"
        for i0, i1, i2 in cursor_triangles
    )
    baked_mesh_lines = []
    if baked_ground:
        vertices, coordinates, faces = baked_floor_mesh(
            baked_ground, terrain_indices[BAKED_SCROLL_MATERIAL],
            width, height, relief_mode, cell_lifts, ground_paint=ground_paint)
        vertex_count = max(vertex_count, paged_vertices + len(vertices))
        triangle_count = max(triangle_count, paged_triangles + len(faces))
        radius = math.ceil(max(math.sqrt(x*x + y*y + z*z) for x, y, z, _ in vertices))
        lines.append("};")
        lines += emit_vectors("k_baked_floor_vertices", vertices)
        lines.append("static const ps1_uv8 k_baked_floor_uvs[] = {")
        lines.extend(f"    {{{u},{v}}}," for u, v in coordinates)
        lines.extend(("};", "static const ps1_mesh_tri k_baked_floor_triangles[] = {"))
        lines.extend(
            f"    {{.i0={a},.i1={b},.i2={c},.ny=4096,.shade={shade},.color_r={r},"
            f".color_g={g},.color_b={blue},.texture_index={texture}}},"
            for a, b, c, texture, shade, r, g, blue in faces
        )
        baked_mesh_lines.append(
            f"    {{.verts=k_baked_floor_vertices,.vert_count={len(vertices)},"
            f".uvs=k_baked_floor_uvs,.tris=k_baked_floor_triangles,.tri_count={len(faces)},"
            f".scale_q12=4096,.bounds_radius={radius},.flags=PS1_MESH_FLAG_TERRAIN}},"
        )
    lines.extend((
        "};", "", "const ps1_mesh g_ps1_meshes[] = {",
        "    { .verts=k_billboard_vertices, .norms=k_billboard_normals, .vert_count=4, .uvs=k_billboard_uvs, .tris=k_billboard_triangles, .tri_count=2, .scale_q12=256, .bounds_center_y=512, .bounds_radius=724 },",
        *chunk_mesh_lines,
        "    { .verts=k_combat_floor_vertices, .vert_count=sizeof(k_combat_floor_vertices)/sizeof(k_combat_floor_vertices[0]), .uvs=k_combat_floor_uvs, .tris=k_combat_floor_triangles, .tri_count=sizeof(k_combat_floor_triangles)/sizeof(k_combat_floor_triangles[0]), .scale_q12=4096, .bounds_radius=860, .flags=PS1_MESH_FLAG_TERRAIN },",
        # Cursor and deployment entities share this mesh and supply their own tint.
        # The terrain flag would use the baked white face colors instead.
        "    { .verts=k_cursor_vertices, .vert_count=sizeof(k_cursor_vertices)/sizeof(k_cursor_vertices[0]), .uvs=k_cursor_uvs, .tris=k_cursor_triangles, .tri_count=sizeof(k_cursor_triangles)/sizeof(k_cursor_triangles[0]), .scale_q12=256, .bounds_radius=1360 },",
        *([visibility_mesh_line] if visibility_mesh_line else []),
        "    { .verts=k_billboard_vertices, .norms=k_billboard_normals, .vert_count=4, .uvs=k_billboard_mirrored_uvs, .tris=k_billboard_triangles, .tri_count=2, .scale_q12=256, .bounds_center_y=512, .bounds_radius=724 },",
        "    { .verts=k_billboard_vertices, .norms=k_billboard_normals, .vert_count=4, .uvs=k_directional_billboard_uvs, .tris=k_billboard_triangles, .tri_count=2, .scale_q12=256, .bounds_center_y=512, .bounds_radius=724 },",
        "    { .verts=k_billboard_vertices, .norms=k_billboard_normals, .vert_count=4, .uvs=k_directional_billboard_mirrored_uvs, .tris=k_billboard_triangles, .tri_count=2, .scale_q12=256, .bounds_center_y=512, .bounds_radius=724 },",
        *scenery_mesh_lines,
        *foliage_mesh_lines,
        *baked_mesh_lines,
        *remembered_mesh_lines,
        "};", "const unsigned int g_ps1_mesh_count =", "    sizeof(g_ps1_meshes) / sizeof(g_ps1_meshes[0]);", ""))
    (output / "mesh_data.c").write_text("\n".join(lines), encoding="utf-8")
    if max(max(len(group[0]) for group in board_groups), len(visibility_vertices)) > mesh_vertex_limit:
        error = SurfaceBakeGeometryLimit if surface_patches or river_channel else ValueError
        raise error(f"terrain page needs {vertex_count} vertices; per-mesh limit is {mesh_vertex_limit}")
    return (
        max(vertex_count, len(combat_floor_vertices)) + scenery_vertices + 2 * len(cursor_vertices) + (len(visibility_vertices) - len(hidden_cells) * 4 if keep_parts else 0),
        max(triangle_count, len(combat_floor_triangles)) + scenery_triangles + 2 * len(cursor_triangles) + (len(visibility_triangles) - len(hidden_cells) * 2 if keep_parts else 0),
        chunk_descriptors,
    )


def fixed(value: float) -> int:
    return round(value * 65536)


def select_terrain_form_cells(
    terrain: list[int], width: int, height: int, seed: int,
) -> list[tuple[int, int, int]]:
    """Choose sparse geometry only where relief/material cannot carry identity."""
    structured_kinds = {0, 2, 3, 4, 5, 6, 7, 8, 10, 11}
    candidates = [
        (x, y, terrain[y * width + x])
        for y in range(height) for x in range(width)
        if terrain[y * width + x] in structured_kinds
    ]
    if not candidates:
        return []
    present_kinds = {cell[2] for cell in candidates}
    # A handful of props over an entire large map still reads as a flat tile
    # sheet.  The active PS1 page has ample transformed-geometry headroom, so
    # give roughly one structural form to every three cells while keeping
    # a firm global ceiling. This is dense enough to define regions but keeps
    # worst-case terrain-page changes inside the two-retrace 30 fps budget.
    # Open grass, road and paved cells remain uncluttered.
    budget = max(len(present_kinds), max(1, (width * height + 2) // 3))
    budget = min(96, budget, len(candidates))
    selected: list[tuple[int, int, int]] = []
    selected_coordinates: set[tuple[int, int]] = set()
    for kind in sorted(present_kinds):
        member = min(
            (cell for cell in candidates if cell[2] == kind),
            key=lambda cell: hash_cell(cell[0], cell[1], seed),
        )
        selected.append(member)
        selected_coordinates.add((member[0], member[1]))
    ordered = sorted(
        candidates, key=lambda item: hash_cell(item[0], item[1], seed)
    )
    # Prefer coverage before density. This produces readable forest/mountain
    # regions without erecting a prop on every tactical square.
    for allow_adjacent in (False, True):
        for cell in ordered:
            if len(selected) >= budget:
                break
            coordinate = (cell[0], cell[1])
            if coordinate in selected_coordinates:
                continue
            if not allow_adjacent and any(
                abs(cell[0] - other_x) <= 1 and abs(cell[1] - other_y) <= 1
                for other_x, other_y in selected_coordinates
            ):
                continue
            selected.append(cell)
            selected_coordinates.add(coordinate)
    return selected


def compute_tile_light(
    terrain: list[int],
    width: int,
    height: int,
    terrain_ids: list | None = None,
) -> list[int]:
    """Bake per-cell unit shading (200=neutral, <200 cool shade, >200 warm glow)."""
    count = width * height
    if count <= 0:
        return [200]
    ids = [int(value) for value in terrain_ids] if terrain_ids and len(terrain_ids) == count else []
    beacon_ids = {content_id("paved_signal_beacon"), content_id("road_signal_beacon")}
    tall_ids = {
        content_id("mountain_castle_wall"),
        content_id("mountain_watchtower"),
        content_id("mountain_town_wall"),
        content_id("mountain_village_house"),
        content_id("mountain_ancient_grove"),
    }
    lights = [200] * count
    for y in range(height):
        for x in range(width):
            index = y * width + x
            kind = int(terrain[index]) if index < len(terrain) else 9
            if kind in (2, 6):  # forest canopy, deep swamp
                lights[index] -= 32
            elif kind in (8, 11):  # ruins, bamboo thicket
                lights[index] -= 18
            elif kind in (4, 5):  # bright sand, snow
                lights[index] += 10
            if ids and ids[index] in beacon_ids:
                for dy in range(-2, 3):
                    for dx in range(-2, 3):
                        dist = abs(dx) + abs(dy)
                        if dist > 2:
                            continue
                        nx, ny = x + dx, y + dy
                        if 0 <= nx < width and 0 <= ny < height:
                            lights[ny * width + nx] += 52 if dist == 0 else (28 if dist == 1 else 14)
            casts_shadow = kind in (2, 3) or (ids and ids[index] in tall_ids)
            if casts_shadow:
                for dx, dy, drop in ((1, 0, 16), (0, 1, 16), (1, 1, 22)):
                    nx, ny = x + dx, y + dy
                    if 0 <= nx < width and 0 <= ny < height:
                        lights[ny * width + nx] -= drop
    return [max(120, min(255, value)) for value in lights]


CAMERA_VIEW_TILES_X = 8
CAMERA_VIEW_TILES_Y = 6
CAMERA_WIDE_TILES = (CAMERA_VIEW_TILES_X + 2, CAMERA_VIEW_TILES_Y + 2)
CAMERA_HEIGHT = 11.5
CAMERA_TRAILING_DISTANCE = 14.0


def camera_focus(coordinate: int, extent: int, visible: int) -> int:
    """Return a clamped world-space camera focus for one tactical axis."""
    if extent <= visible:
        return 0
    world = coordinate * 2 + 1 - extent
    world_min = 1 - extent
    world_max = extent - 1
    margin = visible - 1
    return max(world_min + margin, min(world_max - margin, world))


def overview_map(terrain, hidden, width, height):
    # Use the same north-up coordinates as placement. Hidden cells contribute
    # only the cover colour, including when several cells share one sample.
    stride = max((width + 31) // 32, (height + 23) // 24)
    columns = (width + stride - 1) // stride
    rows = (height + stride - 1) // stride
    terrain_ink = (0, 3, 1, 2, 5, 6, 1, 2, 3, 4, 5, 1, 3)
    covered = set(hidden)
    runs = []
    for row in range(rows):
        previous = -1
        for column in range(columns):
            cells = [y * width + x for y in range(row * stride, min(height, (row + 1) * stride))
                     for x in range(column * stride, min(width, (column + 1) * stride))]
            ink = 7 if any(cell in covered for cell in cells) else Counter(
                terrain_ink[terrain[cell]] for cell in cells).most_common(1)[0][0]
            if ink == previous:
                runs[-1] += 1
            else:
                runs.append(ink << 5)
                previous = ink
    return columns, rows, runs


def write_scene(
    output: Path, document: dict[str, object],
    unit_indices: dict[tuple[int, int, int, int], UnitTextureIndices],
    terrain_chunks: list[tuple[int, int, int, int, int, int, int]],
    ui_texture_index: int,
    surface_lifts: list[int], fog_colour: tuple[int, int, int],
    speaker_indices: dict[int, int] | None = None,
    scenery_metadata: list | None = None,
    surface_count: int = 0,
    foliage_metadata: list | None = None,
    water_texture_index: int = 0,
    per_cell_roofs: bool = False,
    baked_ground: bool = False,
    wide_camera: bool = False,
    dialogue_plates: bool = False,
    allied_sight: bool = False,
) -> int:
    foliage_metadata = foliage_metadata or [0] * len(terrain_chunks)
    if len(foliage_metadata) != len(terrain_chunks):
        raise ValueError("foliage bindings must match terrain pages")
    scenery_metadata = scenery_metadata or []
    width = int(document["width"])
    height = int(document["height"])
    units = document["units"]
    assert isinstance(units, list)
    visibility = document["visual_visibility"]
    assert isinstance(visibility, dict)
    hidden_cells = [] if allied_sight else [int(value) for value in visibility["hidden_cells"]]
    beacon_ids = {content_id("paved_signal_beacon"), content_id("road_signal_beacon")}
    beacon_tiles = [] if allied_sight else [
        index for index, identity in enumerate(document.get("terrain_ids", []))
        if int(identity) in beacon_ids and index not in hidden_cells
    ][:16]
    map_covered = range(width * height) if allied_sight else hidden_cells
    map_columns, map_rows, map_runs = overview_map(document["terrain"], map_covered, width, height)
    legacy_cover = bool(hidden_cells) and not per_cell_roofs
    cover_mesh = allied_sight or legacy_cover
    mirrored_billboard_mesh_index = len(terrain_chunks) + 4 + int(cover_mesh)
    directional_billboard_mesh_index = mirrored_billboard_mesh_index + 1
    directional_mirrored_billboard_mesh_index = mirrored_billboard_mesh_index + 2
    if len(units) > 64:
        raise ValueError("Mipsync playable slice supports at most 64 units")
    lines = ["/* Generated from a real Grandleon scene manifest. Do not edit. */", '#include "grandleon_scene.h"', "", "static ps1_entity k_ps1_entities[] = {"]
    next_id = 1
    entity_index = 0
    terrain_entity_indices: list[int] = []
    tree_entity_indices: list[int] = []
    tree_detail: list[int] = []
    for chunk_index, (mesh_index, _min_x, _min_y, _max_x, _max_y, _focus_x, _focus_z) in enumerate(terrain_chunks):
        if not surface_count or chunk_index >= surface_count:
            terrain_entity_indices.append(entity_index)
        enabled = int(not allied_sight and chunk_index < max(1, surface_count))
        lines.append(
            f"    {{ .id={next_id}u, .name=\"terrain_apron_chunk\", .parent_entity_index=-1, .scale={{65536,65536,65536}}, .mesh=PS1_MESH_CUSTOM, .mesh_index={mesh_index}, .mesh_size=65536, .mesh_enabled={enabled}, .color_r=255, .color_g=255, .color_b=255, .texture_tiling_u_q8=256, .texture_tiling_v_q8=256, .render_unlit=1, .render_preset=PS1_RENDER_PRESET_FLOOR, .seam_fill=1, .rigid_root_entity_index=-1, .collider_shape=-1, .camera_shot_trigger_index=-1, .collider_camera_target_index=-1 }},"
        )
        next_id += 1
        entity_index += 1
    roof_entity_indices = {}
    roof_groups_by_cell = {}
    tree_roof_groups = []
    for mesh_index, x, y, z, is_house, roof_cell, detail, roof in scenery_metadata:
        if roof_cell >= 0:
            roof_entity_indices[roof_cell] = entity_index
            roof_groups_by_cell[roof_cell] = roof
        tree_entity_indices.append(entity_index)
        tree_detail.append(detail)
        tree_roof_groups.append(roof)
        preset = "PS1_RENDER_PRESET_CHARACTER" if is_house else "PS1_RENDER_PRESET_FLOOR"
        lines.append(f"    {{.id={next_id}u,.name=\"settlement_landmark\",.parent_entity_index=-1,.position={{{fixed(x/64)},{fixed(y/64)},{fixed(z/64)}}},.scale={{65536,65536,65536}},.mesh=PS1_MESH_CUSTOM,.mesh_index={mesh_index},.mesh_size=65536,.mesh_enabled=0,.color_r=255,.color_g=255,.color_b=255,.texture_tiling_u_q8=256,.texture_tiling_v_q8=256,.render_unlit=1,.render_preset={preset},.rigid_root_entity_index=-1,.collider_shape=-1,.camera_shot_trigger_index=-1,.collider_camera_target_index=-1}},")
        next_id += 1
        entity_index += 1
    combat_floor_index = entity_index
    combat_floor_mesh_index = 2 + len(terrain_chunks)
    lines.append(
        f"    {{ .id={next_id}u, .name=\"close_combat_floor\", .parent_entity_index=-1, .scale={{65536,65536,65536}}, .mesh=PS1_MESH_CUSTOM, .mesh_index={combat_floor_mesh_index}, .mesh_size=65536, .mesh_enabled=0, .color_r=255, .color_g=255, .color_b=255, .texture_tiling_u_q8=256, .texture_tiling_v_q8=256, .render_unlit=1, .render_preset=PS1_RENDER_PRESET_FLOOR, .rigid_root_entity_index=-1, .collider_shape=-1, .camera_shot_trigger_index=-1, .collider_camera_target_index=-1 }},"
    )
    next_id += 1
    entity_index += 1
    unit_entity_indices: list[int] = []
    unit_pose_texture_indices: list[UnitTextureIndices] = []
    for unit in units:
        if not isinstance(unit, dict):
            raise ValueError("every unit must be an object")
        x = require_int(unit.get("x"), "unit x", 0, width - 1)
        y = require_int(unit.get("y"), "unit y", 0, height - 1)
        key = (int(unit["style"]), int(unit["archetype"]), int(unit["figure"]), int(unit["colour"]))
        pose_textures = unit_indices[key]
        texture = pose_textures[0]
        unit_pose_texture_indices.append(pose_textures)
        unit_entity_indices.append(entity_index)
        world_x = (x + 0.5 - width / 2) * 2
        world_z = (height / 2 - y - 0.5) * 2
        world_y = fixed((surface_lifts[y * width + x] + 3) / 64)
        lines.append(
            f"    {{ .id={next_id}u, .name=\"unit\", .parent_entity_index=-1, .position={{{fixed(world_x)},{world_y},{fixed(world_z)}}}, .scale={{GRANDLEON_BOARD_UNIT_SCALE_X,GRANDLEON_BOARD_UNIT_SCALE_Y,65536}}, .mesh=PS1_MESH_CUSTOM, .mesh_index=1, .mesh_size=65536, .mesh_enabled={int(not allied_sight)}, .color_r=255, .color_g=255, .color_b=255, .texture_index={texture}, .texture_tiling_u_q8=256, .texture_tiling_v_q8=256, .render_unlit=1, .render_preset=PS1_RENDER_PRESET_CHARACTER, .rigid_root_entity_index=-1, .collider_shape=-1, .camera_shot_trigger_index=-1, .collider_camera_target_index=-1 }},"
        )
        next_id += 1
        entity_index += 1
    cursor_mesh_index = 3 + len(terrain_chunks)
    visibility_entity_index = 0
    if legacy_cover:
        visibility_entity_index = entity_index
        lines.append(
            f"    {{ .id={next_id}u, .name=\"visual_visibility_roof\", .parent_entity_index=-1, .scale={{65536,65536,65536}}, .mesh=PS1_MESH_CUSTOM, .mesh_index={cursor_mesh_index + 1}, .mesh_size=65536, .mesh_enabled=1, .color_r=255, .color_g=255, .color_b=255, .texture_tiling_u_q8=256, .texture_tiling_v_q8=256, .render_unlit=1, .render_preset=PS1_RENDER_PRESET_FLOOR, .rigid_root_entity_index=-1, .collider_shape=-1, .camera_shot_trigger_index=-1, .collider_camera_target_index=-1 }},"
        )
        next_id += 1
        entity_index += 1
    if per_cell_roofs and set(hidden_cells) != set(roof_entity_indices):
        raise ValueError("every covered cell must have an exported roof or visual cover")
    simulation = document["simulation"]
    assert isinstance(simulation, dict)
    deployment_tiles = simulation.get("deployment_tiles", [])
    if not isinstance(deployment_tiles, list):
        raise ValueError("simulation deployment tiles are not an array")
    deployment_entity_indices: list[int] = []
    for tile in deployment_tiles:
        if not isinstance(tile, list) or len(tile) != 2:
            raise ValueError("deployment tile is not an x/y pair")
        deploy_x = require_int(tile[0], "deployment x", 0, width - 1)
        deploy_y = require_int(tile[1], "deployment y", 0, height - 1)
        deploy_world_x = (deploy_x + 0.5 - width / 2) * 2
        deploy_world_z = (height / 2 - deploy_y - 0.5) * 2
        deploy_world_y = fixed(
            (surface_lifts[deploy_y * width + deploy_x] + 2) / 64
        )
        deployment_entity_indices.append(entity_index)
        lines.append(
            f"    {{ .id={next_id}u, .name=\"deployment_tile\", .parent_entity_index=-1, .position={{{fixed(deploy_world_x)},{deploy_world_y},{fixed(deploy_world_z)}}}, .scale={{65536,65536,65536}}, .mesh=PS1_MESH_CUSTOM, .mesh_index={cursor_mesh_index}, .mesh_size=65536, .mesh_enabled=1, .color_r=65, .color_g=190, .color_b=175, .texture_tiling_u_q8=256, .texture_tiling_v_q8=256, .render_unlit=1, .render_preset=PS1_RENDER_PRESET_FLOOR, .rigid_root_entity_index=-1, .collider_shape=-1, .camera_shot_trigger_index=-1, .collider_camera_target_index=-1 }},"
        )
        next_id += 1
        entity_index += 1
    first_unit = next(
        (unit for unit in units if isinstance(unit, dict) and int(unit["side"]) == 0),
        units[0],
    )
    assert isinstance(first_unit, dict)
    cursor_x = int(first_unit["x"])
    cursor_y = int(first_unit["y"])
    cursor_world_x = (cursor_x + 0.5 - width / 2) * 2
    cursor_world_z = (height / 2 - cursor_y - 0.5) * 2
    scenery_model_count = len({entry[0] for entry in scenery_metadata})
    mesh_count = (cursor_mesh_index + int(cover_mesh) + 3 + scenery_model_count
                  + sum(bool(mesh) for mesh in foliage_metadata))
    remembered_mesh_start = mesh_count + 1
    if allied_sight:
        mesh_count += width * height
    camera_focus_x = camera_focus(cursor_x, width, CAMERA_VIEW_TILES_X)
    camera_focus_z = -camera_focus(cursor_y, height, CAMERA_VIEW_TILES_Y)
    cursor_world_y = fixed(surface_lifts[cursor_y * width + cursor_x] / 64)
    cursor_index = entity_index
    lines.append(
        f"    {{ .id={next_id}u, .name=\"player_one_cursor\", .parent_entity_index=-1, .position={{{fixed(cursor_world_x)},{cursor_world_y},{fixed(cursor_world_z)}}}, .scale={{65536,65536,65536}}, .mesh=PS1_MESH_CUSTOM, .mesh_index={cursor_mesh_index}, .mesh_size=65536, .mesh_enabled=1, .color_r=255, .color_g=225, .color_b=48, .texture_tiling_u_q8=256, .texture_tiling_v_q8=256, .render_unlit=1, .render_preset=PS1_RENDER_PRESET_FLOOR, .rigid_root_entity_index=-1, .collider_shape=-1, .camera_shot_trigger_index=-1, .collider_camera_target_index=-1 }},"
    )
    next_id += 1
    entity_index += 1
    lines.append(
        # A smaller diagonal ring fits the full rotated cursor inside the cell.
        f"    {{ .id={next_id}u, .name=\"player_two_cursor\", .parent_entity_index=-1, .position={{{fixed(cursor_world_x)},{cursor_world_y},{fixed(cursor_world_z)}}}, .rotation={{0,{fixed(45)},0}}, .scale={{{fixed(0.70)},65536,{fixed(0.70)}}}, .mesh=PS1_MESH_CUSTOM, .mesh_index={cursor_mesh_index}, .mesh_size=65536, .mesh_enabled=0, .color_r=72, .color_g=220, .color_b=255, .texture_tiling_u_q8=256, .texture_tiling_v_q8=256, .render_unlit=1, .render_preset=PS1_RENDER_PRESET_FLOOR, .rigid_root_entity_index=-1, .collider_shape=-1, .camera_shot_trigger_index=-1, .collider_camera_target_index=-1 }},"
    )
    next_id += 1
    entity_index += 1
    foliage_entity_indices = []
    for mesh in foliage_metadata[surface_count:]:
        if not mesh:
            foliage_entity_indices.append(0xffffffff)
            continue
        foliage_entity_indices.append(entity_index)
        lines.append(f'    {{.id={next_id}u,.name="forest_canopies",.parent_entity_index=-1,.scale={{65536,65536,65536}},.mesh=PS1_MESH_CUSTOM,.mesh_index={mesh},.mesh_size=65536,.mesh_enabled=0,.color_r=255,.color_g=255,.color_b=255,.texture_tiling_u_q8=256,.texture_tiling_v_q8=256,.render_unlit=1,.render_preset=PS1_RENDER_PRESET_FLOOR,.rigid_root_entity_index=-1,.collider_shape=-1,.camera_shot_trigger_index=-1,.collider_camera_target_index=-1}},')
        next_id += 1
        entity_index += 1
    baked_floor_index = 0xffffffff
    if baked_ground:
        baked_floor_index = entity_index
        mesh_count += 1
        lines.append(
            f'    {{.id={next_id}u,.name="baked_scroll_ground",.parent_entity_index=-1,'
            f'.scale={{65536,65536,65536}},.mesh=PS1_MESH_CUSTOM,.mesh_index={mesh_count},'
            '.mesh_size=65536,.mesh_enabled=0,.color_r=255,.color_g=255,.color_b=255,'
            '.texture_tiling_u_q8=256,.texture_tiling_v_q8=256,.render_unlit=1,'
            '.render_preset=PS1_RENDER_PRESET_FLOOR,.seam_fill=1,.rigid_root_entity_index=-1,'
            '.collider_shape=-1,.camera_shot_trigger_index=-1,.collider_camera_target_index=-1},'
        )
        entity_index += 1
        next_id += 1
    camera_index = entity_index
    lines.extend((
        f"    {{ .id={next_id}u, .name=\"clamped_board_camera\", .parent_entity_index=-1, .position={{{fixed(camera_focus_x)},{fixed(CAMERA_HEIGHT)},{fixed(camera_focus_z + CAMERA_TRAILING_DISTANCE)}}}, .rotation={{{fixed(-40)},0,0}}, .scale={{65536,65536,65536}}, .rigid_root_entity_index=-1, .collider_shape=-1, .has_camera=1, .camera_primary=1, .camera_fov={fixed(45)}, .camera_near={fixed(0.2)}, .camera_far={fixed(80)}, .camera_shot_trigger_index=-1, .collider_camera_target_index=-1 }},",
        "};", "",
        '_Static_assert(sizeof(k_ps1_entities) / sizeof(k_ps1_entities[0]) <= PS1_RENDER_ENTITY_LIST_MAX,',
        '               "renderer entity index capacity omits scene entries");',
        "", "const ps1_scene g_ps1_scene = {", "    .entities=k_ps1_entities,", "    .entity_count=sizeof(k_ps1_entities)/sizeof(k_ps1_entities[0]),", f"    .camera_entity_index={camera_index},", "    .light={ .enabled=1, .dir_x=-1024, .dir_y=3072, .dir_z=2048, .color_r=255, .color_g=244, .color_b=220, .ambient_r=96, .ambient_g=96, .ambient_b=112 },", f"    .fog_enabled=1, .fog_r={fog_colour[0]}, .fog_g={fog_colour[1]}, .fog_b={fog_colour[2]},",
        # Keep foreground terrain legible; haze belongs beyond the near board.
        f"    .fog_start={fixed(24)}, .fog_end={fixed(36)},",
        f"    .meshes=g_ps1_meshes, .mesh_count={mesh_count},", "};", "",
        "const uint64_t g_grandleon_unit_ids[] = {",
        *(f"    {int(unit['id'])}ULL," for unit in units if isinstance(unit, dict)),
        "};",
        "const unsigned int g_grandleon_unit_entity_indices[] = {",
        *(f"    {index}u," for index in unit_entity_indices),
        "};",
        "const unsigned int g_grandleon_unit_pose_texture_indices[][9] = {",
        *("    {" + ",".join(f"{texture}u" for texture in textures) + "},"
          for textures in unit_pose_texture_indices),
        "};",
        "const uint64_t g_grandleon_speaker_unit_type_ids[] = {",
        *(f"    {identity}ULL," for identity in (speaker_indices or {})),
        "    0ULL," if not speaker_indices else "",
        "};",
        "const unsigned int g_grandleon_speaker_texture_indices[] = {",
        *(f"    {texture}u," for texture in (speaker_indices or {}).values()),
        "    0u," if not speaker_indices else "",
        "};",
        f"const unsigned int g_grandleon_speaker_count = {len(speaker_indices or {})}u;",
        "const unsigned int g_grandleon_board_billboard_mesh_index = 1u;",
        f"const unsigned int g_grandleon_mirrored_billboard_mesh_index = {mirrored_billboard_mesh_index}u;",
        f"const unsigned int g_grandleon_directional_billboard_mesh_index = {directional_billboard_mesh_index}u;",
        f"const unsigned int g_grandleon_directional_mirrored_billboard_mesh_index = {directional_mirrored_billboard_mesh_index}u;",
        "const unsigned int g_grandleon_unit_count = sizeof(g_grandleon_unit_ids) / sizeof(g_grandleon_unit_ids[0]);",
        f"const unsigned int g_grandleon_visibility_entity_index = {visibility_entity_index}u;",
        f"const unsigned int g_grandleon_visibility_per_cell = {int(per_cell_roofs)}u;",
        "const unsigned int g_grandleon_visibility_entity_indices[] = {",
        *(f"    {roof_entity_indices[cell] if per_cell_roofs else visibility_entity_index}u," for cell in hidden_cells),
        "    0u," if not hidden_cells else "",
        "};",
        "const uint16_t g_grandleon_visibility_cell_indices[] = {",
        *(f"    {cell}u," for cell in hidden_cells),
        "    0u," if not hidden_cells else "",
        "};",
        f"const unsigned int g_grandleon_visibility_cell_count = {len(hidden_cells)}u;",
        f"const unsigned int g_grandleon_visibility_reveal_radius = {int(visibility['reveal_radius'])}u;",
        "const unsigned int g_grandleon_deployment_entity_indices[] = {",
        *(f"    {index}u," for index in deployment_entity_indices),
        "    0u," if not deployment_entity_indices else "",
        "};",
        f"const unsigned int g_grandleon_deployment_entity_count = {len(deployment_entity_indices)}u;",
        "const int32_t g_grandleon_terrain_surface_y_q16[] = {",
        *(f"    {fixed(value / 64)}," for value in surface_lifts),
        "};",
        "const unsigned int g_grandleon_terrain_surface_count = sizeof(g_grandleon_terrain_surface_y_q16) / sizeof(g_grandleon_terrain_surface_y_q16[0]);",
        "const unsigned int g_grandleon_board_surface_entity_indices[] = {",
        *(f"    {index}u," for index in range(surface_count)),
        "};",
        f"const unsigned int g_grandleon_board_surface_count = {surface_count}u;",
        "const unsigned int g_grandleon_terrain_entity_indices[] = {",
        *(f"    {index}u," for index in terrain_entity_indices),
        "};",
        "const int16_t g_grandleon_terrain_chunk_bounds[][4] = {",
        *(f"    {{{min_x},{min_y},{max_x},{max_y}}}," for _mesh, min_x, min_y, max_x, max_y, _focus_x, _focus_z in terrain_chunks[surface_count:]),
        "};",
        "const int16_t g_grandleon_terrain_page_focus[][2] = {",
        *(f"    {{{focus_x},{focus_z}}}," for _mesh, _min_x, _min_y, _max_x, _max_y, focus_x, focus_z in terrain_chunks[surface_count:]),
        "};",
        "const unsigned int g_grandleon_terrain_chunk_count = sizeof(g_grandleon_terrain_entity_indices) / sizeof(g_grandleon_terrain_entity_indices[0]);",
        "const unsigned int g_grandleon_foliage_entity_indices[] = {",
        *(f"    {index}u," for index in foliage_entity_indices),
        "};",
        "const unsigned int g_grandleon_tree_entity_indices[] = {",
        *(f"    {index}u," for index in tree_entity_indices),
        "};",
        "const unsigned int g_grandleon_tree_count = sizeof(g_grandleon_tree_entity_indices) / sizeof(g_grandleon_tree_entity_indices[0]);",
        "const uint8_t g_grandleon_scenery_detail[] = {",
        *(f"    {detail}u," for detail in (tree_detail or [0])),
        "};",
        "const uint16_t g_grandleon_scenery_roof_group[] = {",
        *(f"    {group}u," for group in (tree_roof_groups or [0])),
        "};",
        "const uint16_t g_grandleon_visibility_roof_group[] = {",
        *(f"    {roof_groups_by_cell.get(cell, 0)}u," for cell in (hidden_cells or [0])),
        "};",
        f"uint8_t g_grandleon_scroll_roof_revealed[{max(tree_roof_groups, default=0) + 1}];",
        f"const unsigned int g_grandleon_scroll_roof_group_count = {max(tree_roof_groups, default=0) + 1}u;",
        f"const unsigned int g_grandleon_has_scroll_scenery = {int(2 in tree_detail)}u;",
        f"const unsigned int g_grandleon_scroll_scenery_margin = {SCROLL_SCENERY_BLOCK}u;",
        "const unsigned int g_grandleon_cursor_entity_indices[] = {",
        f"    {cursor_index}u, {cursor_index + 1}u,",
        "};",
        f"const unsigned int g_grandleon_combat_floor_entity_index = {combat_floor_index}u;",
        f"const unsigned int g_grandleon_camera_entity_index = {camera_index}u;",
        f"const int32_t g_grandleon_camera_height = {fixed(CAMERA_HEIGHT)};",
        f"const int32_t g_grandleon_camera_trailing_distance = {fixed(CAMERA_TRAILING_DISTANCE)};",
        f"const unsigned int g_grandleon_camera_view_tiles_x = {CAMERA_VIEW_TILES_X}u;",
        f"const unsigned int g_grandleon_camera_view_tiles_y = {CAMERA_VIEW_TILES_Y}u;",
        f"const unsigned int g_grandleon_camera_wide_available = {int(wide_camera)}u;",
        f"const unsigned int g_grandleon_ui_texture_index = {ui_texture_index}u;",
        "const uint8_t g_grandleon_overview_runs[] = {" + ",".join(map(str, map_runs)) + "};",
        "const uint8_t g_grandleon_tile_light[] = {" + ",".join(
            str(value) for value in compute_tile_light(
                document["terrain"], width, height, document.get("terrain_ids"),
            )
        ) + "};",
        "const unsigned int g_grandleon_tile_light_count = sizeof(g_grandleon_tile_light);",
        "const uint16_t g_grandleon_beacon_tiles[] = {" + ",".join(map(str, beacon_tiles or [0])) + "};",
        f"const unsigned int g_grandleon_beacon_count = {len(beacon_tiles)}u;",
        "ps1_entity* grandleon_scene_mutable_entity(unsigned int index) {",
        "    return index < g_ps1_scene.entity_count ? &k_ps1_entities[index] : 0;",
        "}", ""))
    (output / "scene_data.c").write_text("\n".join(lines), encoding="utf-8")
    # Mipsync biases named character shells within an ordering-table bucket.
    # Skip that scan only when every generated entry has a safe literal name.
    entity_rows = lines[4:lines.index("};")]
    shell_tokens = ("hat", "helmet", "headwear", "headdress", "hair")
    names = [re.findall(r'\.name\s*=\s*"([a-zA-Z0-9_]+)"\s*,', row) for row in entity_rows]
    fixed_names_without_shells = len(names) == entity_index + 1 and all(
        len(matches) == 1 and not any(token in matches[0].lower() for token in shell_tokens)
        for matches in names
    )
    header = """/* Generated from a real Grandleon scene manifest. Do not edit. */
#ifndef GRANDLEON_GENERATED_SCENE_H
#define GRANDLEON_GENERATED_SCENE_H
#include <stdint.h>
#include "../runtime/scene.h"
#ifdef __cplusplus
extern "C" {
#endif
extern const uint64_t g_grandleon_unit_ids[];
extern const uint8_t g_grandleon_overview_runs[];
extern const uint8_t g_grandleon_tile_light[];
extern const unsigned int g_grandleon_tile_light_count;
extern const uint16_t g_grandleon_beacon_tiles[];
extern const unsigned int g_grandleon_beacon_count;
extern const uint64_t g_grandleon_speaker_unit_type_ids[];
extern const unsigned int g_grandleon_speaker_texture_indices[];
extern const unsigned int g_grandleon_speaker_count;
extern const unsigned int g_grandleon_unit_entity_indices[];
extern const unsigned int g_grandleon_unit_pose_texture_indices[][9];
extern const unsigned int g_grandleon_board_billboard_mesh_index;
extern const unsigned int g_grandleon_mirrored_billboard_mesh_index;
extern const unsigned int g_grandleon_directional_billboard_mesh_index;
extern const unsigned int g_grandleon_directional_mirrored_billboard_mesh_index;
extern const unsigned int g_grandleon_unit_count;
extern const unsigned int g_grandleon_visibility_entity_index;
extern const unsigned int g_grandleon_visibility_per_cell;
extern const unsigned int g_grandleon_visibility_entity_indices[];
extern const uint16_t g_grandleon_visibility_cell_indices[];
extern const unsigned int g_grandleon_visibility_cell_count;
extern const unsigned int g_grandleon_visibility_reveal_radius;
extern const unsigned int g_grandleon_deployment_entity_indices[];
extern const unsigned int g_grandleon_deployment_entity_count;
extern const int32_t g_grandleon_terrain_surface_y_q16[];
extern const unsigned int g_grandleon_terrain_surface_count;
extern const unsigned int g_grandleon_terrain_entity_indices[];
extern const int16_t g_grandleon_terrain_chunk_bounds[][4];
extern const int16_t g_grandleon_terrain_page_focus[][2];
extern const unsigned int g_grandleon_board_surface_entity_indices[];
extern const unsigned int g_grandleon_board_surface_count;
extern const unsigned int g_grandleon_terrain_chunk_count;
extern const unsigned int g_grandleon_foliage_entity_indices[];
extern const unsigned int g_grandleon_tree_entity_indices[];
extern const unsigned int g_grandleon_tree_count;
enum {
    GRANDLEON_SCENERY_ALWAYS = 0,
    GRANDLEON_SCENERY_FULL = 1,
    GRANDLEON_SCENERY_DURING_SCROLL = 2,
};
extern const uint8_t g_grandleon_scenery_detail[];
extern const uint16_t g_grandleon_scenery_roof_group[];
extern const uint16_t g_grandleon_visibility_roof_group[];
extern uint8_t g_grandleon_scroll_roof_revealed[];
extern const unsigned int g_grandleon_scroll_roof_group_count;
extern const unsigned int g_grandleon_has_scroll_scenery;
extern const unsigned int g_grandleon_scroll_scenery_margin;
extern const unsigned int g_grandleon_cursor_entity_indices[2];
extern const unsigned int g_grandleon_combat_floor_entity_index;
extern const unsigned int g_grandleon_camera_entity_index;
extern const int32_t g_grandleon_camera_height;
extern const int32_t g_grandleon_camera_trailing_distance;
extern const unsigned int g_grandleon_camera_view_tiles_x;
extern const unsigned int g_grandleon_camera_view_tiles_y;
extern const unsigned int g_grandleon_camera_wide_available;
extern const unsigned int g_grandleon_ui_texture_index;
extern const unsigned int g_grandleon_combat_plate_indices[4];
extern const unsigned int g_grandleon_title_logo_indices[2];
extern const unsigned int g_grandleon_vfx_texture_index;
extern const uint8_t g_grandleon_title_palette[7][3];
extern const uint8_t g_grandleon_dialogue_plate_indices[__DIALOGUE_PLATE_COUNT__];
ps1_entity* grandleon_scene_mutable_entity(unsigned int index);
#ifdef __cplusplus
}
#endif
#endif
"""
    sight_meshes = (
        f"\n#define GRANDLEON_SIGHT_UNKNOWN_MESH {cursor_mesh_index + 1}u"
        f"\n#define GRANDLEON_SIGHT_REMEMBERED_MESH_START {remembered_mesh_start}u"
    ) if allied_sight else ""
    header = header.replace("__DIALOGUE_PLATE_COUNT__", str(len(BACKDROP_NAMES)))
    header = header.replace("#define GRANDLEON_GENERATED_SCENE_H",
        f"#define GRANDLEON_GENERATED_SCENE_H\n#define GRANDLEON_WATER_TEXTURE_INDEX {water_texture_index}u"
        f"\n#define GRANDLEON_OVERVIEW_COLUMNS {map_columns}"
        f"\n#define GRANDLEON_OVERVIEW_ROWS {map_rows}"
        f"\n#define GRANDLEON_OVERVIEW_WIDTH {width}"
        f"\n#define GRANDLEON_OVERVIEW_HEIGHT {height}"
        f"\n#define GRANDLEON_VISIBILITY_FLAGS {max(1, len(hidden_cells))}u"
        f"\n#define GRANDLEON_SCROLL_FLOOR_INDEX {baked_floor_index}u"
        f"\n#define GRANDLEON_HAS_STATIC_COVER {int(legacy_cover)}"
        f"{sight_meshes}"
        f"\n#define GRANDLEON_BOARD_UNIT_SCALE_X {fixed(BOARD_UNIT_SCALE[0])}"
        f"\n#define GRANDLEON_BOARD_UNIT_SCALE_Y {fixed(BOARD_UNIT_SCALE[1])}"
        f"\n#define GRANDLEON_HAS_DIALOGUE_PLATES {int(dialogue_plates)}"
        f"\n#define GRANDLEON_STATIC_NAMES_WITHOUT_SHELLS {int(fixed_names_without_shells)}", 1)
    (output / "grandleon_scene.h").write_text(header, encoding="utf-8")
    return entity_index + 1  # plus the camera appended below the indexed entities


def scene_dialogue_backdrops(document):
    campaign = document.get("campaign", {})
    nodes = {int(node["id"]): node for node in campaign.get("nodes", [])}
    encounter = int(campaign.get("current_node_id", 0))
    pending = [int(campaign.get("entry_node_id", 0)), encounter]
    visited = set()
    backdrops = set()
    while pending:
        current = pending.pop()
        node = nodes.get(current)
        if current in visited or node is None:
            continue
        visited.add(current)
        if int(node.get("encounter_id", 0)) and current != encounter:
            continue
        backdrops.update(int(line.get("backdrop", 0)) for line in node.get("dialogue_lines", []))
        pending.append(int(node.get("fallback", 0)))
        pending.extend(int(branch["target"]) for branch in node.get("branches", []))
    for localization in document.get("languages", []):
        for moment in localization.get("moments", []):
            backdrops.update(int(line.get("backdrop", 0)) for line in moment.get("lines", []))
    return backdrops


def main(surface_budget_reason=None, standard_camera_budget=False) -> int:
    args = parse_args()
    surface_budget_reason = surface_budget_reason or args.surface_budget_reason
    standard_camera_budget = standard_camera_budget or args.standard_camera_budget
    document = load_manifest(args.manifest)
    repo = args.repo_root.resolve()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    width = int(document["width"])
    height = int(document["height"])
    terrain = [int(value) for value in document["terrain"]]
    simulation = document["simulation"]
    assert isinstance(simulation, dict)
    allied_sight = bool(simulation.get("allied_sight"))
    surroundings = document["surroundings"]
    assert isinstance(surroundings, dict)
    mode = require_int(surroundings.get("mode"), "surroundings mode", 0, 3)
    requested_depth = require_int(surroundings.get("depth"), "surroundings depth", 0, 32)
    depth = min(requested_depth, 2) if args.apron_depth is None else require_int(args.apron_depth, "apron depth", 0, 8)
    if mode == 0 and args.apron_depth is None:
        depth = 0
    if allied_sight:
        # Meshes visible on opposite sides of a sight boundary share a flat
        # edge. Their shape and colour depend only on the tile being drawn.
        depth = 0
        args.terrain_relief = "flat"
    policy = args.surroundings_policy or default_policy(mode)
    fixed_terrain = [int(value) for value in surroundings.get("terrain", [])]
    for index, kind in enumerate(fixed_terrain):
        require_int(kind, f"surroundings terrain[{index}]", 0, len(TERRAIN_NAMES) - 1)

    bridges = {} if allied_sight else river_crossings(terrain, width, height)
    def kind_at(x: int, y: int) -> int:
        if 0 <= x < width and 0 <= y < height:
            return 0 if (x, y) in bridges else terrain[y * width + x]
        return apron_kind(
            terrain, width, height, x, y, policy, fixed_terrain,
            args.surroundings_seed,
        )

    cell_lifts = {
        (x, y): relief_height(kind_at(x, y), x, y, args.surroundings_seed)
        for y in range(-depth, height + depth)
        for x in range(-depth, width + depth)
    }
    cells: list[tuple[int, int, int, bool, int, int]] = []
    if allied_sight:
        cells = [(x, y, terrain[y * width + x], True, 1, 1)
                 for y in range(height) for x in range(width)]
    elif args.terrain_relief == "smooth":
        # Coherent horizontal patches share globally-derived corner heights.
        # Runs stop at the four-cell relief anchors and when terrain changes;
        # this preserves authored materials while allowing the PS1 to submit
        # one native textured quad instead of a primitive for every cell.
        # Use finer 2-cell horizontal strips on compact stages (< 200 cells) to
        # eliminate PS1 affine texture warp while keeping large stages under 4096t.
        authored_step = 2 if (width * height <= 200) else 4
        minimum_x = -depth
        maximum_x = width + depth
        for y in range(-depth, height + depth):
            x = minimum_x
            while x < maximum_x:
                kind = kind_at(x, y)
                authored = 0 <= x < width and 0 <= y < height
                step = authored_step if authored else 4
                anchor_end = min(
                    maximum_x,
                    minimum_x + ((x - minimum_x) // step + 1) * step,
                )
                span = 1
                while kind not in (8, 12) and x + span < anchor_end:
                    next_authored = (
                        0 <= x + span < width and 0 <= y < height
                    )
                    if kind_at(x + span, y) != kind or next_authored != authored:
                        break
                    span += 1
                cells.append((
                    x, y, kind, authored, span, 1,
                ))
                x += span
        cells = coalesce_vertical_runs(cells, cell_lifts)
    else:
        # Flat comparison mode retains the compact run-coalesced board used by
        # the previous renderer so captures can isolate the value of relief.
        for y in range(height):
            x = 0
            while x < width:
                kind = kind_at(x, y)
                span = 1
                while (
                    kind not in (8, 12) and span < 4 and x + span < width
                    and kind_at(x + span, y) == kind
                ):
                    span += 1
                cells.append((x, y, kind, True, span, 1))
                x += span
        if depth:
            horizontal_chunk = math.ceil((width + depth * 2) / 2)
            for y in (-depth, height):
                for x in range(-depth, width + depth, horizontal_chunk):
                    span_x = min(horizontal_chunk, width + depth - x)
                    cells.append((x, y, kind_at(x, y), False, span_x, depth))
            vertical_chunk = math.ceil(height / 2)
            for y in range(0, height, vertical_chunk):
                span_y = min(vertical_chunk, height - y)
                for x in (-depth, width):
                    cells.append((x, y, kind_at(x, y), False, depth, span_y))

    units = document["units"]
    assert isinstance(units, list)
    typed_units = [unit for unit in units if isinstance(unit, dict)]
    terrain_ids = document["terrain_ids"]
    castle_wall = content_id("mountain_castle_wall")
    castle_cells = [(index % width, index // width)
                    for index, value in enumerate(terrain_ids)
                    if int(value) == castle_wall]
    keep_parts = []
    modular_castle = bool(castle_cells) and not (len(castle_cells) == 18 and
        max(x for x, _ in castle_cells) - min(x for x, _ in castle_cells) == 5 and
        max(y for _, y in castle_cells) - min(y for _, y in castle_cells) == 5)
    if castle_cells and not modular_castle and not allied_sight:
        keep_parts = load_keep(repo, "ps1")
    hidden_cells = [] if allied_sight else document["visual_visibility"]["hidden_cells"]
    per_cell_roofs = not keep_parts and bool(hidden_cells)
    castle_door = content_id("paved_castle_door")
    has_door = any(int(identity) == castle_door for identity in terrain_ids)
    settlement_instances = [] if allied_sight else settlement_placements(terrain_ids, width, height, content_id)
    if not allied_sight and (modular_castle or per_cell_roofs or (has_door and not keep_parts)):
        settlement_instances += modular_castle_placements(terrain_ids, width, height, hidden_cells, content_id)
    theme = int(document.get("theme", 0))
    settlement_models = load_settlement_models(repo, theme) if settlement_instances else {}
    house_instances = []
    for x, y, kind, size in settlement_instances:
        if kind == "village_house" or kind in tuple(f"{family}_house" for family in HOUSE_FAMILIES[1:]):
            family = "medieval" if kind == "village_house" else kind.removesuffix("_house")
            family_idx = HOUSE_FAMILIES.index(family) if family in HOUSE_FAMILIES else 0
            drawing = house_at(repo, x, y, family)
            kind = f"cottage_3d_{family_idx}_{drawing['drawing']}_{int(drawing['mirror'])}"
        elif kind == "ancient_grove":
            kind = "grove_cutout"
        house_instances.append((x, y, kind, size))
    settlement_instances = house_instances
    beacon_ids = {content_id("paved_signal_beacon"), content_id("road_signal_beacon")}
    beacon_cells = [
        (index % width, index // width)
        for index, raw_id in enumerate(document["terrain_ids"])
        if int(raw_id) in beacon_ids
    ] if document.get("terrain_ids") else []
    def painted_corner(x: int, y: int) -> tuple[int, int, int]:
        neighbours = tuple(terrain[max(0, min(cy, height - 1)) * width +
                                   max(0, min(cx, width - 1))]
                           for cy in (y - 1, y) for cx in (x - 1, x))
        r, g, b = ground_tint(neighbours)
        # Sculpt cliff/bank contact AO and warm hearth glow around signal beacons
        # in the free SVECTOR.pad hardware Gouraud channel (0 extra RAM/VRAM).
        heights = tuple(TERRAIN_RELIEF_HEIGHTS[k] for k in neighbours)
        relief_span = max(heights) - min(heights)
        if relief_span >= 12:
            ao = min(28, (relief_span - 8) * 3 // 2)
            r = max(140, r - ao)
            g = max(144, g - ao * 7 // 8)
            b = max(150, b - ao * 5 // 8)
        for bx, by in beacon_cells:
            dx = x - (bx + 0.5)
            dy = y - (by + 0.5)
            d2 = dx * dx + dy * dy
            if d2 < 9.0:
                warm = (1.0 - d2 / 9.0)
                r = min(255, round(r + 36 * warm))
                g = min(255, round(g + 16 * warm))
                b = max(130, round(b - 18 * warm))
        return (r, g, b)

    corner_colours = {} if allied_sight else {
        (x, y): painted_corner(x, y)
        for y in range(-depth, height + depth + 1)
        for x in range(-depth, width + depth + 1)
    }
    all_kinds = [kind for _x, _y, kind, _authored, _span_x, _span_y in cells]
    floor_groups = [((cell[0], cell[1]), [cell]) for cell in cells] if allied_sight else (
        surface_strips(cells, width, height, depth, painted_uvs=not surface_budget_reason)
    )
    castle = bool(keep_parts) or any(kind.startswith("castle_") for _x, _y, kind, _size in settlement_instances)
    surface_pages, surface_patches, tiles, river_channel = (), {}, {}, None
    if not surface_budget_reason and not allied_sight:
        river_channel = channel_axis(width, height, kind_at)
        has_well = any(int(tile) == content_id("mountain_village_well") for tile in document["terrain_ids"])
        spatial_side = min(9 if river_channel else 16, 128 // width, 256 // height)
        detailed_paving = (river_channel is None and width < 24 and spatial_side < 12
                           and (terrain.count(8) + terrain.count(12)) * 8 >= width * height)
        # Broad shadows still read at four texels per cell on wide maps.
        # A spatial page avoids a unique UV seam at every ground patch.
        spatial = not (has_well or detailed_paving) and spatial_side >= (4 if width >= 24 else 8)
        tile_side = spatial_side if spatial else 16 if (has_well or width * height <= 320) else 12 if width * height <= 384 else 8
        tiles = bake_tiles(repo, width, height, kind_at, document["terrain_ids"], content_id, theme, tile_side)
        board_atlas = (width * tile_side, height * tile_side) if spatial else None
        surface_pages, surface_patches = bake_surface_patches(
            repo, floor_groups, tiles, theme, tile_side, board_atlas, castle_paving=castle
        )
    baked_ground = ()
    scroll_ground = {"mode": "standard"}
    if not allied_sight and args.baked_scroll and modular_castle and max(width, height) >= 24:
        # The normal floor owns the animated water and the raised crossing.
        if bridges or 0 in all_kinds:
            scroll_ground["reason"] = "water"
        else:
            ground_kinds = {(x, y): kind_at(x, y) for x, y in cell_lifts}
            # The four scrolling pages can keep authored joins and contact
            # shading even when the full surface mesh exceeded its budget.
            scroll_tiles = tiles or bake_tiles(
                repo, width, height, kind_at, document["terrain_ids"], content_id,
                theme, max(8, args.scroll_texels_per_cell),
            )
            baked_ground = bake_scroll_ground(repo, width, height, depth, ground_kinds,
                                              theme, corner_colours, scroll_tiles, args.scroll_texels_per_cell)
    # Determine whether this stage hosts the campaign title screen (boot stage)
    # so the 256x64 4bpp title logo costs 0 bytes on late battle stages.
    camp = document.get("campaign", {})
    camp_nodes = {int(n["id"]): n for n in camp.get("nodes", [])}
    cur_node = int(camp.get("current_node_id", 0))
    boot_node = int(camp.get("entry_node_id", cur_node))
    seen_nodes: set[int] = set()
    while boot_node in camp_nodes and boot_node not in seen_nodes and not int(camp_nodes[boot_node].get("encounter_id", 0)):
        seen_nodes.add(boot_node)
        boot_node = int(camp_nodes[boot_node].get("fallback", 0))
    is_boot_stage = (not camp_nodes) or (cur_node == boot_node)
    ts_doc = document.get("title_screen", {}) if isinstance(document.get("title_screen"), dict) else {}
    theme_names = ("temperate", "autumn", "winter", "ashland")
    theme_idx = int(document.get("theme", 0))
    theme_name = theme_names[theme_idx] if 0 <= theme_idx < len(theme_names) else "temperate"
    char_style_idx = int(typed_units[0]["style"]) if typed_units else 0
    char_style_name = STYLE_NAMES[char_style_idx] if 0 <= char_style_idx < len(STYLE_NAMES) else "medieval"
    ts_palette = resolve_palette(ts_doc.get("palette", 0), theme_name)
    ts_backdrop_id = resolve_backdrop(ts_doc.get("backdrop", 0), theme_name)
    title_logo_img = (
        render_title_logo_rgba(
            repo,
            str(document.get("project_title") or "Grandleon"),
            emblem_id=ts_doc.get("emblem", 0),
            typography_id=ts_doc.get("typography", 0),
            palette_id=ts_doc.get("palette", 0),
            theme_id=theme_name,
            character_style=char_style_name,
            width=256,
            height=64,
        )
        if is_boot_stage else None
    )
    try:
        terrain_indices, unit_indices, ui_texture, texture_metrics, speaker_indices = write_textures(
            output, repo, all_kinds, typed_units, str(document.get("map_id", "0")),
            document.get("speakers", []),
            castle=castle, houses=any(k.startswith("house_cutout_") for _x,_y,k,_size in settlement_instances), theme=int(document.get("theme",0)), grove=any(k == "grove_cutout" for _x,_y,k,_size in settlement_instances),
            house_drawings=tuple(sorted({int(k.split("_")[2]) for _x,_y,k,_size in settlement_instances if k.startswith("house_cutout_")})),
            baked_ground=baked_ground, surface_pages=surface_pages,
            river_channel=river_channel, dialogue_backdrops=scene_dialogue_backdrops(document),
            allied_sight=allied_sight,
            title_logo_rgba=title_logo_img,
            title_backdrop_id=ts_backdrop_id,
            title_palette=ts_palette,
            cottages_3d=any(k.startswith("cottage_3d_") for _x,_y,k,_size in settlement_instances),
        )
    except TextureCapacityLimit as error:
        campaign = document.get("campaign", {})
        authored_name = next((node["name"] for node in campaign.get("nodes", [])
                              if node["id"] == campaign.get("current_node_id")), "This stage")
        name = " ".join(authored_name.split())[:70]
        message = (f"{name} exceeds PlayStation texture memory. "
                   "Reuse unit appearances or simplify large scenery, then rebuild.")
        print("GRANDLEON_CONSOLE_DIAGNOSTIC " + json.dumps(message), file=sys.stderr)
        raise SystemExit(message) from error
    if surface_pages and SURFACE_BAKE_MATERIAL not in terrain_indices:
        return main("vram", standard_camera_budget)
    if baked_ground and BAKED_SCROLL_MATERIAL not in terrain_indices:
        baked_ground = ()
        scroll_ground["reason"] = "vram"
    elif baked_ground:
        scroll_ground = {"mode": "baked", "texels_per_cell": baked_ground[0].pixels_per_cell}
    if allied_sight:
        terrain_form_cells = [(x, y, kind) for x, y, kind, _, _, _ in cells
                              if kind in (2, 3, 4, 5, 6, 7, 8, 10, 11)
                              and hash_cell(x, y, args.surroundings_seed) % 3 == 0]
        terrain_groups = floor_groups
    else:
        terrain_form_cells = [cell for cell in select_terrain_form_cells(
            terrain, width, height, args.surroundings_seed,
        ) if (cell[0], cell[1]) not in bridges and (cell[0], cell[1]) not in castle_cells]
        terrain_groups = floor_groups + page_cells(cells, width, height, depth)
    distant_kind = max(
        sorted({kind for kind in terrain if kind not in (1, 12)} or set(terrain)),
        key=terrain.count,
    )
    surface_lifts = (
        [
            surface_relief(x, y, cell_lifts)
            for y in range(height) for x in range(width)
        ]
        if args.terrain_relief == "smooth" else [0] * (width * height)
    )
    for x, y in bridges:
        surface_lifts[y * width + x] += 6
    scenery_metadata = []
    foliage_metadata = []
    try:
        board_vertices, board_triangles, terrain_chunks = write_meshes(
            output, terrain_groups, width, height, terrain_form_cells,
            terrain_indices, args.surroundings_seed,
            args.terrain_relief, cell_lifts, hidden_cells, castle_cells,
            keep_parts, settlement_instances, settlement_models,
            MAX_CACHE_VERTICES, scenery_metadata, surface_count=len(floor_groups),
            foliage_metadata=foliage_metadata, bridges=bridges, per_cell_roofs=per_cell_roofs,
            scroll_scenery=modular_castle and (width > 2 * CAMERA_VIEW_TILES_X or height > 2 * CAMERA_VIEW_TILES_Y),
            theme=theme, baked_ground=baked_ground,
            ground_paint={corner: pack_vertex_tint(tint) for corner, tint in corner_colours.items()},
            surface_patches=surface_patches,
            river_channel=river_channel,
            wide_camera=not standard_camera_budget,
            allied_sight=allied_sight,
        )
    except SurfaceBakeGeometryLimit:
        return main("geometry", standard_camera_budget)
    entities = write_scene(
        output, document, unit_indices, terrain_chunks,
        ui_texture,
        surface_lifts,
        (8, 16, 24) if allied_sight else
        shifted_colour(terrain_colours(repo, distant_kind, int(document.get("theme",0)))[0], 65),
        speaker_indices, scenery_metadata, surface_count=len(floor_groups),
        foliage_metadata=foliage_metadata,
        water_texture_index=terrain_indices.get(0, 0),
        per_cell_roofs=per_cell_roofs, baked_ground=bool(baked_ground),
        wide_camera=not standard_camera_budget,
        dialogue_plates=bool(texture_metrics["dialogue_plates"]),
        allied_sight=allied_sight,
    )
    # Both armies can converge after deployment, even on stages restricted to
    # normal framing. Starting positions are not a bound on visible actors.
    visible_units = len(typed_units)
    # Modular roofs are already included in the visible scenery instance budget.
    visible_covers = 0 if per_cell_roofs else len(hidden_cells)
    deployment_tiles = simulation.get("deployment_tiles", [])
    if not isinstance(deployment_tiles, list):
        raise ValueError("simulation deployment tiles are not an array")
    deployment_markers = len(deployment_tiles)
    cache_vertices = board_vertices + (
        visible_units + visible_covers + deployment_markers
    ) * 4
    cache_triangles = board_triangles + (
        visible_units + visible_covers + deployment_markers
    ) * 2
    # These are CPU array capacities, not GPU texture pages. Small rounding
    # avoids reserving dozens of unused entries in each parallel cache; every
    # authored vertex/triangle remains represented and bounded below.
    cache_vertex_limit = max(MAX_CACHE_TOTAL, (cache_vertices + 7) // 8 * 8)
    cache_triangle_limit = max(MAX_CACHE_TOTAL, (cache_triangles + 7) // 8 * 8)
    if cache_vertex_limit > MAX_CACHE_VERTEX_POOL or cache_triangle_limit > MAX_CACHE_TRIANGLE_POOL:
        if not standard_camera_budget:
            return main(surface_budget_reason, True)
        if surface_patches or river_channel:
            return main("geometry", standard_camera_budget)
        error = BakedScrollGeometryLimit if baked_ground else ValueError
        raise error(f"authored scenery needs {cache_vertices} vertices and {cache_triangles} triangles; bounded static pools support {MAX_CACHE_VERTEX_POOL} vertices and {MAX_CACHE_TRIANGLE_POOL} triangles")
    if cache_vertices > cache_vertex_limit or cache_triangles > cache_triangle_limit:
        raise ValueError(
            f"visible scene exceeds Mipsync static pools: {cache_vertices}/{cache_vertex_limit} vertices, "
            f"{cache_triangles}/{cache_triangle_limit} triangles; production paging must split this view"
        )
    metadata = {
        "schema": "grandleon.mipsync.generated.v2", "renderer": "mipsync",
        "map": {"width": width, "height": height},
        "surroundings": {"policy": policy, "seed": args.surroundings_seed, "visible_depth": depth, "authored_depth": requested_depth},
        "entities": entities,
        "terrain_chunks": len(terrain_chunks),
        "foliage": {"pages": sum(bool(mesh) for mesh in foliage_metadata),
                    "entities": sum(bool(mesh) for mesh in foliage_metadata),
                    "max_displacement_mesh_units": [4, 0, 2],
                    "update_logic_ticks": 8},
        "terrain_forms": len(terrain_form_cells),
        "terrain_relief": args.terrain_relief,
        "terrain_material": "relay",
        "scroll_ground": scroll_ground,
        "surface_bake": {"pages": len(surface_pages), "river_current": river_channel,
                         "reason": surface_budget_reason},
        "visibility": {
            "cells": len(hidden_cells),
            "entities": len(hidden_cells) if per_cell_roofs else (1 if hidden_cells else 0),
            "reveal": "local_radius_on_entry" if per_cell_roofs else "whole_authored_region_on_entry",
        },
        "deployment_markers": deployment_markers,
        "visible": {"units": visible_units, "covers": visible_covers},
        "cache": {"vertices": cache_vertices, "vertex_limit": cache_vertex_limit, "triangles": cache_triangles, "triangle_limit": cache_triangle_limit, "mesh_vertex_limit": MAX_CACHE_VERTICES},
        "vram": texture_metrics,
        "camera": {
            "clamp": "viewport_aware_playable_bounds", "static_probe": False,
            "visible_tiles": [CAMERA_VIEW_TILES_X, CAMERA_VIEW_TILES_Y],
            "wide_available": not standard_camera_budget,
        },
    }
    (output / "scene-metrics.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    print(
        "GRANDLEON_PS1_RENDERER=MIPSYNC "
        f"generated={output} policy={policy} cells={len(cells)} entities={entities} "
        f"cache={cache_vertices}v/{cache_triangles}t textures={texture_metrics['texture_count']}"
    )
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except BakedScrollGeometryLimit as error:
        print(f"generate_scene.py: {error}", file=sys.stderr)
        raise SystemExit(3) from error
    except (OSError, KeyError, TypeError, ValueError, json.JSONDecodeError) as error:
        raise SystemExit(f"generate_scene.py: {error}") from error

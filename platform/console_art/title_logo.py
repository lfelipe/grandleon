#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Deterministic build-time title logo, emblem, and palette generator for
Grandleon console ports (Nintendo 64 Pyrite & PlayStation 1 mipsync).

Renders any authored game title + emblem + typography style + palette preset
using only Pillow and the repository's bundled Noto fonts so N64 (CI4/CI8)
and PS1 (4bpp TIM) builds produce crisp, bespoke commercial-RPG title lockups
with zero manual image authoring.
"""

from __future__ import annotations

import math
from pathlib import Path
from typing import Dict, List, Tuple

from PIL import Image, ImageDraw, ImageFont

RGB = Tuple[int, int, int]
RGBA = Tuple[int, int, int, int]

EMBLEM_NAMES: Tuple[str, ...] = (
    "auto",
    "sword_crest",
    "halberd_shield",
    "crown_laurel",
    "star_compass",
    "torii_moon",
    "skull_flag",
    "leaf_stag",
    "anchor_cutlass",
    "none",
)

TYPOGRAPHY_NAMES: Tuple[str, ...] = (
    "classic_serif",
    "engraved_gold",
    "clean_scifi",
    "brush_ink",
)

PALETTE_NAMES: Tuple[str, ...] = (
    "auto",
    "royal_slate_gold",
    "crimson_iron",
    "forest_parchment",
    "obsidian_arcane",
    "frost_silver",
    "amber_hearth",
)

BACKDROP_NAMES: Tuple[str, ...] = (
    "auto_stage",
    "orchard_dawn",
    "keep_dusk",
    "deepwood_mist",
    "winter_pass",
    "ashland_eclipse",
    "sengoku_moon",
    "pirate_harbor",
    "scifi_citadel",
    "mythical_sanctuary",
    "undead_citadel",
)

MUSIC_NAMES: Tuple[str, ...] = (
    "cedar_overture",
    "banners_afar",
    "willow_village",
    "stone_and_shadow",
    "drums_at_the_gate",
    "first_light",
)

STYLE_TO_DEFAULT_EMBLEM: Dict[str, str] = {
    "medieval": "sword_crest",
    "scifi": "star_compass",
    "mythical": "crown_laurel",
    "nature": "leaf_stag",
    "sengoku": "torii_moon",
    "undead": "skull_flag",
    "pirates": "anchor_cutlass",
}

THEME_TO_DEFAULT_PALETTE: Dict[str, str] = {
    "temperate": "royal_slate_gold",
    "autumn": "amber_hearth",
    "winter": "frost_silver",
    "ashland": "crimson_iron",
}

TITLE_PALETTES: Dict[str, Dict[str, RGB]] = {
    "royal_slate_gold": {
        "title_top": (252, 244, 214),
        "title_mid": (232, 196, 114),
        "title_bottom": (176, 128, 52),
        "outline": (14, 18, 28),
        "shadow": (6, 10, 18),
        "rule": (218, 178, 96),
        "emblem_primary": (232, 194, 108),
        "emblem_secondary": (64, 102, 152),
        "emblem_highlight": (254, 248, 226),
        "panel_top": (18, 28, 46),
        "panel_bottom": (10, 16, 28),
        "panel_border": (196, 158, 86),
        "accent": (238, 200, 114),
        "text_ivory": (244, 238, 218),
        "subtitle_tint": (188, 204, 224),
        "wash": (8, 16, 28),
    },
    "crimson_iron": {
        "title_top": (254, 234, 212),
        "title_mid": (228, 146, 94),
        "title_bottom": (162, 66, 44),
        "outline": (24, 10, 12),
        "shadow": (14, 6, 8),
        "rule": (214, 118, 76),
        "emblem_primary": (226, 164, 102),
        "emblem_secondary": (146, 36, 38),
        "emblem_highlight": (254, 238, 216),
        "panel_top": (36, 18, 22),
        "panel_bottom": (18, 9, 12),
        "panel_border": (198, 114, 72),
        "accent": (238, 154, 96),
        "text_ivory": (248, 232, 220),
        "subtitle_tint": (224, 182, 164),
        "wash": (22, 10, 12),
    },
    "forest_parchment": {
        "title_top": (252, 246, 220),
        "title_mid": (214, 198, 134),
        "title_bottom": (132, 148, 78),
        "outline": (14, 24, 16),
        "shadow": (8, 14, 10),
        "rule": (182, 174, 102),
        "emblem_primary": (218, 196, 120),
        "emblem_secondary": (52, 104, 66),
        "emblem_highlight": (250, 248, 224),
        "panel_top": (18, 34, 24),
        "panel_bottom": (10, 20, 14),
        "panel_border": (168, 162, 92),
        "accent": (214, 198, 122),
        "text_ivory": (244, 240, 218),
        "subtitle_tint": (186, 212, 188),
        "wash": (10, 20, 14),
    },
    "obsidian_arcane": {
        "title_top": (242, 236, 254),
        "title_mid": (176, 152, 238),
        "title_bottom": (102, 86, 182),
        "outline": (14, 10, 26),
        "shadow": (8, 6, 18),
        "rule": (162, 142, 224),
        "emblem_primary": (204, 186, 246),
        "emblem_secondary": (78, 52, 142),
        "emblem_highlight": (246, 242, 255),
        "panel_top": (22, 16, 40),
        "panel_bottom": (12, 9, 24),
        "panel_border": (152, 132, 214),
        "accent": (196, 176, 248),
        "text_ivory": (238, 234, 252),
        "subtitle_tint": (186, 178, 224),
        "wash": (12, 8, 24),
    },
    "frost_silver": {
        "title_top": (250, 254, 255),
        "title_mid": (182, 214, 238),
        "title_bottom": (106, 148, 188),
        "outline": (12, 20, 32),
        "shadow": (6, 12, 22),
        "rule": (166, 202, 228),
        "emblem_primary": (214, 232, 248),
        "emblem_secondary": (58, 102, 146),
        "emblem_highlight": (255, 255, 255),
        "panel_top": (18, 30, 46),
        "panel_bottom": (10, 18, 30),
        "panel_border": (162, 196, 224),
        "accent": (196, 226, 248),
        "text_ivory": (242, 248, 254),
        "subtitle_tint": (184, 210, 232),
        "wash": (10, 18, 30),
    },
    "amber_hearth": {
        "title_top": (255, 242, 208),
        "title_mid": (238, 178, 92),
        "title_bottom": (176, 102, 42),
        "outline": (24, 14, 8),
        "shadow": (14, 8, 4),
        "rule": (224, 162, 82),
        "emblem_primary": (242, 186, 98),
        "emblem_secondary": (132, 68, 34),
        "emblem_highlight": (255, 246, 218),
        "panel_top": (36, 24, 16),
        "panel_bottom": (20, 13, 8),
        "panel_border": (208, 148, 74),
        "accent": (242, 188, 102),
        "text_ivory": (250, 238, 214),
        "subtitle_tint": (224, 194, 158),
        "wash": (20, 12, 8),
    },
}


def resolve_emblem(emblem_id: str | int, character_style: str = "medieval") -> str:
    if isinstance(emblem_id, int):
        name = EMBLEM_NAMES[emblem_id] if 0 <= emblem_id < len(EMBLEM_NAMES) else "auto"
    else:
        name = str(emblem_id or "auto").strip()
    if name == "auto" or name not in EMBLEM_NAMES:
        return STYLE_TO_DEFAULT_EMBLEM.get(character_style, "sword_crest")
    return name


def resolve_typography(typography_id: str | int) -> str:
    if isinstance(typography_id, int):
        return TYPOGRAPHY_NAMES[typography_id] if 0 <= typography_id < len(TYPOGRAPHY_NAMES) else "classic_serif"
    name = str(typography_id or "classic_serif").strip()
    return name if name in TYPOGRAPHY_NAMES else "classic_serif"


def resolve_palette_name(palette_id: str | int, theme_id: str = "temperate") -> str:
    if isinstance(palette_id, int):
        name = PALETTE_NAMES[palette_id] if 0 <= palette_id < len(PALETTE_NAMES) else "auto"
    else:
        name = str(palette_id or "auto").strip()
    if name == "auto" or name not in TITLE_PALETTES:
        return THEME_TO_DEFAULT_PALETTE.get(theme_id, "royal_slate_gold")
    return name


def resolve_palette(palette_id: str | int, theme_id: str = "temperate") -> Dict[str, RGB]:
    return TITLE_PALETTES[resolve_palette_name(palette_id, theme_id)]


def resolve_backdrop(backdrop_id: str | int, theme_id: str = "temperate") -> str:
    if isinstance(backdrop_id, int):
        name = BACKDROP_NAMES[backdrop_id] if 0 <= backdrop_id < len(BACKDROP_NAMES) else "auto_stage"
    else:
        name = str(backdrop_id or "auto_stage").strip()
    if name not in BACKDROP_NAMES:
        return "auto_stage"
    return name


def resolve_music_index(music_id: str | int) -> int:
    if isinstance(music_id, int):
        return music_id if 0 <= music_id < len(MUSIC_NAMES) else 0
    name = str(music_id or "cedar_overture").strip()
    return MUSIC_NAMES.index(name) if name in MUSIC_NAMES else 0


def _font_path(repo_root: Path, typography: str) -> Path:
    fonts_dir = repo_root / "platform" / "godot" / "project" / "theme" / "fonts"
    if typography == "clean_scifi":
        candidate = fonts_dir / "NotoSans-Regular.ttf"
    else:
        candidate = fonts_dir / "NotoSerif-Bold.ttf"
    if candidate.is_file():
        return candidate
    fallback = fonts_dir / "NotoSerif-Bold.ttf"
    if fallback.is_file():
        return fallback
    raise FileNotFoundError(f"Bundled font missing under {fonts_dir}")


def _lerp_rgb(a: RGB, b: RGB, t: float) -> RGB:
    t = max(0.0, min(1.0, t))
    return (
        int(round(a[0] + (b[0] - a[0]) * t)),
        int(round(a[1] + (b[1] - a[1]) * t)),
        int(round(a[2] + (b[2] - a[2]) * t)),
    )


def _split_title_lines(title: str, max_lines: int = 2) -> List[str]:
    clean = " ".join(title.strip().split())
    if not clean:
        return ["GRANDLEON"]
    if max_lines <= 1 or len(clean) <= 16 or " " not in clean:
        return [clean]
    words = clean.split(" ")
    best_split = 1
    best_score = 10**9
    for idx in range(1, len(words)):
        left = " ".join(words[:idx])
        right = " ".join(words[idx:])
        score = abs(len(left) - len(right)) + max(len(left), len(right)) * 2
        if score < best_score:
            best_score = score
            best_split = idx
    return [" ".join(words[:best_split]), " ".join(words[best_split:])]


def _emblem_art_path(emblem: str) -> Path:
    return Path(__file__).resolve().parents[1] / "godot" / "project" / "art" / "title" / "emblems" / f"{emblem}.png"


def draw_emblem(
    canvas: Image.Image,
    emblem: str,
    cx: float,
    cy: float,
    radius: float,
    palette: Dict[str, RGB],
) -> None:
    """Draw a crisp heraldic or genre crest centered at (cx, cy)."""
    if emblem == "none":
        return
    r = float(radius)
    emblem_path = _emblem_art_path(emblem)
    if emblem_path.is_file():
        side = max(8, int(round(r * 2.24)))
        with Image.open(emblem_path) as src:
            art = src.convert("RGBA").resize((side, side), Image.Resampling.LANCZOS)
        left = int(round(cx - side * 0.5))
        top = int(round(cy - side * 0.5))
        shd_rgb = palette["outline"]
        alpha = art.getchannel("A")
        shadow_alpha = alpha.point(lambda a: int(a * 0.55))
        shadow = Image.new("RGBA", (side, side), shd_rgb + (0,))
        shadow.putalpha(shadow_alpha)
        canvas.alpha_composite(shadow, (left + 2, top + 2))
        canvas.alpha_composite(art, (left, top))
        return
    draw = ImageDraw.Draw(canvas)
    pri = palette["emblem_primary"] + (255,)
    sec = palette["emblem_secondary"] + (255,)
    hi = palette["emblem_highlight"] + (255,)
    out = palette["outline"] + (255,)
    shd = palette["shadow"] + (220,)

    def poly(pts: List[Tuple[float, float]], fill: RGBA, outline: RGBA | None = out, width: int = 2) -> None:
        draw.polygon(pts, fill=fill)
        if outline is not None and width > 0:
            draw.line(pts + [pts[0]], fill=outline, width=width, joint="curve")

    # Subtle drop shadow disc
    draw.ellipse((cx - r * 0.96 + 2, cy - r * 0.96 + 3, cx + r * 0.96 + 2, cy + r * 0.96 + 3), fill=shd)

    if emblem == "sword_crest":
        shield = [
            (cx - r * 0.72, cy - r * 0.68),
            (cx + r * 0.72, cy - r * 0.68),
            (cx + r * 0.66, cy + r * 0.18),
            (cx, cy + r * 0.88),
            (cx - r * 0.66, cy + r * 0.18),
        ]
        poly(shield, sec, pri, max(2, int(r * 0.13)))
        # Upright broadsword
        blade = [
            (cx, cy - r * 0.98),
            (cx + r * 0.16, cy - r * 0.64),
            (cx + r * 0.12, cy + r * 0.28),
            (cx - r * 0.12, cy + r * 0.28),
            (cx - r * 0.16, cy - r * 0.64),
        ]
        poly(blade, hi, out, max(2, int(r * 0.08)))
        draw.line([(cx, cy - r * 0.88), (cx, cy + r * 0.22)], fill=pri, width=max(1, int(r * 0.06)))
        # Crossguard & pommel
        guard = [
            (cx - r * 0.48, cy + r * 0.24),
            (cx + r * 0.48, cy + r * 0.24),
            (cx + r * 0.36, cy + r * 0.40),
            (cx - r * 0.36, cy + r * 0.40),
        ]
        poly(guard, pri, out, max(2, int(r * 0.08)))
        draw.rectangle((cx - r * 0.09, cy + r * 0.38, cx + r * 0.09, cy + r * 0.72), fill=pri, outline=out)
        draw.ellipse((cx - r * 0.15, cy + r * 0.64, cx + r * 0.15, cy + r * 0.92), fill=hi, outline=out)
    elif emblem == "halberd_shield":
        shield = [
            (cx - r * 0.68, cy - r * 0.56),
            (cx + r * 0.68, cy - r * 0.56),
            (cx + r * 0.54, cy + r * 0.32),
            (cx, cy + r * 0.84),
            (cx - r * 0.54, cy + r * 0.32),
        ]
        poly(shield, sec, pri, max(2, int(r * 0.13)))
        # Diagonal halberd shaft + crescent axe blade
        draw.line([(cx - r * 0.78, cy + r * 0.78), (cx + r * 0.74, cy - r * 0.78)], fill=out, width=max(4, int(r * 0.20)))
        draw.line([(cx - r * 0.78, cy + r * 0.78), (cx + r * 0.74, cy - r * 0.78)], fill=pri, width=max(2, int(r * 0.11)))
        axe = [
            (cx + r * 0.24, cy - r * 0.38),
            (cx + r * 0.86, cy - r * 0.12),
            (cx + r * 0.64, cy + r * 0.28),
            (cx + r * 0.14, cy - r * 0.08),
        ]
        poly(axe, hi, out, max(2, int(r * 0.08)))
        spear = [
            (cx + r * 0.92, cy - r * 0.94),
            (cx + r * 0.56, cy - r * 0.74),
            (cx + r * 0.74, cy - r * 0.54),
        ]
        poly(spear, hi, out, max(1, int(r * 0.07)))
    elif emblem == "crown_laurel":
        # Medallion backing
        draw.ellipse((cx - r * 0.84, cy - r * 0.84, cx + r * 0.84, cy + r * 0.84), fill=sec, outline=pri, width=max(2, int(r * 0.10)))
        # Crown silhouette
        crown = [
            (cx - r * 0.58, cy + r * 0.28),
            (cx - r * 0.66, cy - r * 0.34),
            (cx - r * 0.26, cy - r * 0.02),
            (cx, cy - r * 0.56),
            (cx + r * 0.26, cy - r * 0.02),
            (cx + r * 0.66, cy - r * 0.34),
            (cx + r * 0.58, cy + r * 0.28),
        ]
        poly(crown, pri, out, max(2, int(r * 0.08)))
        draw.rectangle((cx - r * 0.56, cy + r * 0.22, cx + r * 0.56, cy + r * 0.42), fill=hi, outline=out)
        draw.ellipse((cx - r * 0.12, cy - r * 0.04, cx + r * 0.12, cy + r * 0.20), fill=hi, outline=out)
    elif emblem == "star_compass":
        draw.ellipse((cx - r * 0.82, cy - r * 0.82, cx + r * 0.82, cy + r * 0.82), fill=sec, outline=pri, width=max(2, int(r * 0.10)))
        pts: List[Tuple[float, float]] = []
        for i in range(16):
            ang = math.radians(i * 22.5 - 90.0)
            rad = r * (0.94 if i % 4 == 0 else (0.58 if i % 2 == 0 else 0.26))
            pts.append((cx + math.cos(ang) * rad, cy + math.sin(ang) * rad))
        poly(pts, hi, out, max(1, int(r * 0.07)))
        draw.ellipse((cx - r * 0.20, cy - r * 0.20, cx + r * 0.20, cy + r * 0.20), fill=pri, outline=out)
    elif emblem == "torii_moon":
        draw.ellipse((cx - r * 0.82, cy - r * 0.82, cx + r * 0.82, cy + r * 0.82), fill=hi, outline=out, width=max(2, int(r * 0.08)))
        # Top curved lintel (kasagi)
        lintel = [
            (cx - r * 0.88, cy - r * 0.48),
            (cx + r * 0.88, cy - r * 0.48),
            (cx + r * 0.74, cy - r * 0.26),
            (cx - r * 0.74, cy - r * 0.26),
        ]
        poly(lintel, sec, out, max(2, int(r * 0.07)))
        draw.rectangle((cx - r * 0.64, cy - r * 0.12, cx + r * 0.64, cy + r * 0.04), fill=pri, outline=out)
        draw.rectangle((cx - r * 0.46, cy - r * 0.28, cx - r * 0.28, cy + r * 0.78), fill=sec, outline=out)
        draw.rectangle((cx + r * 0.28, cy - r * 0.28, cx + r * 0.46, cy + r * 0.78), fill=sec, outline=out)
    elif emblem == "skull_flag":
        banner = [
            (cx - r * 0.66, cy - r * 0.74),
            (cx + r * 0.66, cy - r * 0.74),
            (cx + r * 0.66, cy + r * 0.56),
            (cx, cy + r * 0.88),
            (cx - r * 0.66, cy + r * 0.56),
        ]
        poly(banner, sec, pri, max(2, int(r * 0.11)))
        # Stylized visor / skull crest
        draw.ellipse((cx - r * 0.40, cy - r * 0.46, cx + r * 0.40, cy + r * 0.24), fill=hi, outline=out, width=max(2, int(r * 0.07)))
        draw.rectangle((cx - r * 0.24, cy + r * 0.12, cx + r * 0.24, cy + r * 0.42), fill=hi, outline=out)
        draw.ellipse((cx - r * 0.24, cy - r * 0.18, cx - r * 0.06, cy + r * 0.02), fill=out)
        draw.ellipse((cx + r * 0.06, cy - r * 0.18, cx + r * 0.24, cy + r * 0.02), fill=out)
    elif emblem == "leaf_stag":
        draw.ellipse((cx - r * 0.82, cy - r * 0.82, cx + r * 0.82, cy + r * 0.82), fill=sec, outline=pri, width=max(2, int(r * 0.10)))
        leaf = [
            (cx, cy - r * 0.72),
            (cx + r * 0.46, cy - r * 0.06),
            (cx, cy + r * 0.68),
            (cx - r * 0.46, cy - r * 0.06),
        ]
        poly(leaf, pri, out, max(2, int(r * 0.08)))
        draw.line([(cx, cy - r * 0.56), (cx, cy + r * 0.76)], fill=hi, width=max(2, int(r * 0.08)))
        draw.line([(cx, cy - r * 0.10), (cx - r * 0.30, cy - r * 0.36)], fill=hi, width=max(1, int(r * 0.06)))
        draw.line([(cx, cy - r * 0.10), (cx + r * 0.30, cy - r * 0.36)], fill=hi, width=max(1, int(r * 0.06)))
    elif emblem == "anchor_cutlass":
        draw.ellipse((cx - r * 0.82, cy - r * 0.82, cx + r * 0.82, cy + r * 0.82), fill=sec, outline=pri, width=max(2, int(r * 0.10)))
        # Anchor shank, ring, crossbar, flukes
        draw.ellipse((cx - r * 0.18, cy - r * 0.66, cx + r * 0.18, cy - r * 0.30), outline=hi, width=max(2, int(r * 0.09)))
        draw.line([(cx, cy - r * 0.32), (cx, cy + r * 0.66)], fill=hi, width=max(3, int(r * 0.14)))
        draw.line([(cx - r * 0.44, cy - r * 0.10), (cx + r * 0.44, cy - r * 0.10)], fill=pri, width=max(3, int(r * 0.12)))
        draw.arc((cx - r * 0.58, cy - r * 0.04, cx + r * 0.58, cy + r * 0.72), 15, 165, fill=hi, width=max(3, int(r * 0.14)))


def render_title_logo_rgba(
    repo_root: Path,
    title: str,
    emblem_id: str | int = "auto",
    typography_id: str | int = "classic_serif",
    palette_id: str | int = "auto",
    theme_id: str = "temperate",
    character_style: str = "medieval",
    width: int = 256,
    height: int = 64,
    supersample: int = 2,
) -> Image.Image:
    """Render a crisp, beveled display title wordmark + emblem lockup (RGBA)."""
    emblem = resolve_emblem(emblem_id, character_style)
    typography = resolve_typography(typography_id)
    palette = resolve_palette(palette_id, theme_id)
    font_file = _font_path(repo_root, typography)

    sw = width * supersample
    sh = height * supersample
    canvas = Image.new("RGBA", (sw, sh), (0, 0, 0, 0))

    has_emblem = emblem != "none"
    pad_x = int(6 * supersample)
    emblem_box = int(50 * supersample) if has_emblem else 0
    gap = int(6 * supersample) if has_emblem else 0
    text_left = pad_x + emblem_box + gap
    text_right = sw - pad_x
    avail_w = max(40, text_right - text_left)
    avail_h = int((height - 14) * supersample)

    if has_emblem:
        draw_emblem(
            canvas,
            emblem,
            pad_x + emblem_box * 0.5,
            sh * 0.47,
            emblem_box * 0.44,
            palette,
        )

    display_title = title.strip() or "Grandleon"
    if typography == "clean_scifi":
        display_title = display_title.upper()

    # Try 1 line first, then balanced 2 lines if 1 line would become too small.
    measure_draw = ImageDraw.Draw(canvas)
    best_choice = None
    for max_lines in (1, 2):
        lines = _split_title_lines(display_title, max_lines=max_lines)
        start_size = int((30 if len(lines) == 1 else 21) * supersample)
        min_size = int((17 if len(lines) == 1 else 13) * supersample)
        for pt in range(start_size, min_size - 1, -1):
            font = ImageFont.truetype(str(font_file), pt)
            boxes = [measure_draw.textbbox((0, 0), ln, font=font) for ln in lines]
            max_w = max(b[2] - b[0] for b in boxes)
            line_h = max(b[3] - b[1] for b in boxes)
            leading = int(pt * 0.18) if len(lines) > 1 else 0
            total_h = line_h * len(lines) + leading * (len(lines) - 1)
            if max_w <= avail_w and total_h <= avail_h:
                best_choice = (lines, font, boxes, line_h, leading, total_h)
                break
        if best_choice is not None and (max_lines == 1 and best_choice[1].size >= int(20 * supersample)):
            break

    if best_choice is None:
        lines = _split_title_lines(display_title, max_lines=2)
        font = ImageFont.truetype(str(font_file), int(12 * supersample))
        boxes = [measure_draw.textbbox((0, 0), ln, font=font) for ln in lines]
        line_h = max(b[3] - b[1] for b in boxes)
        leading = int(2 * supersample)
        total_h = line_h * len(lines) + leading * (len(lines) - 1)
        best_choice = (lines, font, boxes, line_h, leading, total_h)

    lines, font, boxes, line_h, leading, total_h = best_choice
    y_cursor = int((sh - int(10 * supersample) - total_h) * 0.5)

    # Render alpha mask of text so we can fill with metallic bevel gradient + outline + shadow.
    text_mask = Image.new("L", (sw, sh), 0)
    mask_draw = ImageDraw.Draw(text_mask)
    line_positions: List[Tuple[int, int, str]] = []
    for ln, box in zip(lines, boxes):
        w_ln = box[2] - box[0]
        if has_emblem:
            x_ln = text_left + max(0, (avail_w - w_ln) // 2) - box[0]
        else:
            x_ln = (sw - w_ln) // 2 - box[0]
        y_ln = y_cursor - box[1]
        mask_draw.text((x_ln, y_ln), ln, fill=255, font=font)
        if typography == "clean_scifi":
            # Faux semi-bold crisp stroke for NotoSans
            mask_draw.text((x_ln + 1, y_ln), ln, fill=255, font=font)
        line_positions.append((x_ln, y_ln, ln))
        y_cursor += line_h + leading

    # Drop shadow pass
    shadow_layer = Image.new("RGBA", (sw, sh), (0, 0, 0, 0))
    sh_draw = ImageDraw.Draw(shadow_layer)
    sh_col = palette["shadow"] + (235,)
    sh_dx = int(2 * supersample)
    sh_dy = int(2 * supersample)
    for x_ln, y_ln, ln in line_positions:
        sh_draw.text((x_ln + sh_dx, y_ln + sh_dy), ln, fill=sh_col, font=font)
    canvas = Image.alpha_composite(canvas, shadow_layer)

    # Dark outline pass
    outline_layer = Image.new("RGBA", (sw, sh), (0, 0, 0, 0))
    ol_draw = ImageDraw.Draw(outline_layer)
    ol_col = palette["outline"] + (255,)
    ol_r = max(2, int(1.6 * supersample))
    for ox in range(-ol_r, ol_r + 1):
        for oy in range(-ol_r, ol_r + 1):
            if ox * ox + oy * oy > ol_r * ol_r + 1:
                continue
            for x_ln, y_ln, ln in line_positions:
                ol_draw.text((x_ln + ox, y_ln + oy), ln, fill=ol_col, font=font)
    canvas = Image.alpha_composite(canvas, outline_layer)

    # Metallic vertical bevel gradient fill across glyph bbox
    bbox = text_mask.getbbox()
    if bbox is not None:
        bx0, by0, bx1, by1 = bbox
        grad = Image.new("RGBA", (sw, sh), (0, 0, 0, 0))
        grad_px = grad.load()
        span_y = max(1, by1 - by0)
        top_c = palette["title_top"]
        mid_c = palette["title_mid"]
        bot_c = palette["title_bottom"]
        if typography == "engraved_gold":
            top_c = (255, 250, 224)
            mid_c = (242, 198, 96)
            bot_c = (156, 102, 34)
        elif typography == "brush_ink":
            top_c = (254, 248, 232)
            mid_c = palette["title_top"]
            bot_c = palette["title_mid"]
        for y in range(by0, by1):
            t = (y - by0) / float(span_y)
            if typography == "engraved_gold":
                # Crisp metallic sheen band across upper-mid
                if t < 0.42:
                    col = _lerp_rgb(top_c, mid_c, t / 0.42)
                elif t < 0.54:
                    col = _lerp_rgb(mid_c, (255, 252, 236), (t - 0.42) / 0.12)
                else:
                    col = _lerp_rgb(mid_c, bot_c, (t - 0.54) / 0.46)
            else:
                if t < 0.50:
                    col = _lerp_rgb(top_c, mid_c, t * 2.0)
                else:
                    col = _lerp_rgb(mid_c, bot_c, (t - 0.50) * 2.0)
            rgba = col + (255,)
            for x in range(bx0, bx1):
                grad_px[x, y] = rgba
        grad.putalpha(text_mask)
        canvas = Image.alpha_composite(canvas, grad)

    # Ornamental bottom rule with central diamond / sci-fi ticks
    rule_y = sh - int(6 * supersample)
    rx0 = text_left + int(4 * supersample)
    rx1 = text_right - int(4 * supersample)
    rcx = (rx0 + rx1) // 2
    rdraw = ImageDraw.Draw(canvas)
    rdraw.line([(rx0, rule_y + supersample), (rx1, rule_y + supersample)], fill=palette["shadow"] + (210,), width=max(2, supersample))
    rdraw.line([(rx0, rule_y), (rx1, rule_y)], fill=palette["rule"] + (255,), width=max(2, supersample))
    d = int(3 * supersample)
    if typography == "clean_scifi":
        rdraw.rectangle((rx0, rule_y - d, rx0 + d * 2, rule_y + d), fill=palette["emblem_highlight"] + (255,))
        rdraw.rectangle((rx1 - d * 2, rule_y - d, rx1, rule_y + d), fill=palette["emblem_highlight"] + (255,))
    elif typography == "brush_ink":
        # Vermilion hanko seal square on right end of rule
        seal = int(4.5 * supersample)
        rdraw.rectangle((rx1 - seal * 2, rule_y - seal, rx1, rule_y + seal), fill=(186, 44, 38, 255), outline=palette["outline"] + (255,))
    else:
        diamond = [(rcx, rule_y - d), (rcx + d, rule_y), (rcx, rule_y + d), (rcx - d, rule_y)]
        rdraw.polygon(diamond, fill=palette["emblem_highlight"] + (255,), outline=palette["outline"] + (255,))

    down = canvas.resize((width, height), Image.Resampling.LANCZOS)
    # Sharpen alpha slightly so 1-bit alpha cutouts on consoles stay crisp without dark halos.
    px = down.load()
    for y in range(height):
        for x in range(width):
            r, g, b, a = px[x, y]
            if a < 48:
                px[x, y] = (0, 0, 0, 0)
            elif a < 220:
                px[x, y] = (r, g, b, 255)
    return down


def quantize_title_logo_ci4(image: Image.Image) -> Tuple[List[int], List[RGB]]:
    """Quantize an RGBA title logo to 16-color indexed (index 0 = transparent)."""
    rgba = image.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()
    opaque_pixels: List[RGB] = []
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a >= 128:
                opaque_pixels.append((r, g, b))
    if not opaque_pixels:
        return [0] * (w * h), [(0, 0, 0)] * 16

    sample = Image.new("RGB", (len(opaque_pixels), 1))
    sample.putdata(opaque_pixels)
    quant = sample.quantize(colors=15, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    raw_pal = quant.getpalette() or []
    palette: List[RGB] = [(0, 0, 0)]
    for i in range(15):
        base = i * 3
        if base + 2 < len(raw_pal):
            palette.append((raw_pal[base], raw_pal[base + 1], raw_pal[base + 2]))
        else:
            palette.append((0, 0, 0))

    # Build lookup by nearest color in our 15 opaque entries
    cache: Dict[RGB, int] = {}
    indices: List[int] = [0] * (w * h)
    for y in range(h):
        row = y * w
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 128:
                indices[row + x] = 0
                continue
            key = (r, g, b)
            idx = cache.get(key)
            if idx is None:
                best_i = 1
                best_d = 10**9
                for ci in range(1, 16):
                    pr, pg, pb = palette[ci]
                    d = (r - pr) ** 2 + (g - pg) ** 2 + (b - pb) ** 2
                    if d < best_d:
                        best_d = d
                        best_i = ci
                cache[key] = best_i
                idx = best_i
            indices[row + x] = idx
    return indices, palette


def render_emblem_icon_rgba(
    emblem_id: str | int,
    palette_id: str | int = "auto",
    theme_id: str = "temperate",
    character_style: str = "medieval",
    size: int = 128,
) -> Image.Image:
    """Render a standalone square icon (e.g. for Godot standalone bundle icons)."""
    emblem = resolve_emblem(emblem_id, character_style)
    palette = resolve_palette(palette_id, theme_id)
    img = Image.new("RGBA", (size, size), palette["panel_bottom"] + (255,))
    draw = ImageDraw.Draw(img)
    for y in range(size):
        t = y / float(max(1, size - 1))
        col = _lerp_rgb(palette["panel_top"], palette["panel_bottom"], t)
        draw.line([(0, y), (size, y)], fill=col + (255,))
    b = max(3, size // 28)
    draw.rectangle((b, b, size - 1 - b, size - 1 - b), outline=palette["panel_border"] + (255,), width=b)
    if emblem != "none":
        draw_emblem(img, emblem, size * 0.5, size * 0.5, size * 0.36, palette)
    return img

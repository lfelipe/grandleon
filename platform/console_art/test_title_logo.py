#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
import unittest
from pathlib import Path

from title_logo import (
    EMBLEM_NAMES,
    PALETTE_NAMES,
    TYPOGRAPHY_NAMES,
    quantize_title_logo_ci4,
    render_emblem_icon_rgba,
    render_title_logo_rgba,
    resolve_emblem,
    resolve_palette_name,
)

REPO_ROOT = Path(__file__).resolve().parents[2]


class TitleLogoTest(unittest.TestCase):
    def test_auto_resolution_matches_style_and_theme(self) -> None:
        self.assertEqual(resolve_emblem("auto", "scifi"), "star_compass")
        self.assertEqual(resolve_emblem("auto", "medieval"), "sword_crest")
        self.assertEqual(resolve_palette_name("auto", "ashland"), "crimson_iron")
        self.assertEqual(resolve_palette_name("auto", "winter"), "frost_silver")

    def test_renders_short_and_long_titles_deterministically(self) -> None:
        a = render_title_logo_rgba(REPO_ROOT, "Steel and Cedar")
        b = render_title_logo_rgba(REPO_ROOT, "Steel and Cedar")
        self.assertEqual(a.size, (256, 64))
        self.assertEqual(a.tobytes(), b.tobytes())
        # Non-empty opaque glyph & emblem coverage
        alpha = [p[3] for p in a.getdata()]
        self.assertGreater(sum(1 for v in alpha if v > 0), 1500)

        long_img = render_title_logo_rgba(
            REPO_ROOT,
            "Chronicles of the Northern Iron Reach",
            emblem_id="halberd_shield",
            typography_id="engraved_gold",
            palette_id="crimson_iron",
        )
        self.assertEqual(long_img.size, (256, 64))
        indices, pal = quantize_title_logo_ci4(long_img)
        self.assertEqual(len(indices), 256 * 64)
        self.assertEqual(len(pal), 16)
        self.assertTrue(any(v > 0 for v in indices))

    def test_all_emblems_palettes_and_typography_render(self) -> None:
        for emblem in EMBLEM_NAMES:
            icon = render_emblem_icon_rgba(emblem, size=64)
            self.assertEqual(icon.size, (64, 64))
        for typo in TYPOGRAPHY_NAMES:
            for pal in PALETTE_NAMES[:3]:
                img = render_title_logo_rgba(
                    REPO_ROOT,
                    "The Bridge at Dawn",
                    emblem_id="auto",
                    typography_id=typo,
                    palette_id=pal,
                    character_style="scifi",
                )
                self.assertEqual(img.size, (256, 64))

    def test_accented_non_ascii_and_multiline_titles_quantize_cleanly(self) -> None:
        samples = [
            ("Crónicas de São João", "classic_serif", "royal_slate_gold"),
            ("A Ponte do Amanhã — Edição Especial", "engraved_gold", "amber_hearth"),
            ("El Puente del Alba: Ñandú & Ceniza", "clean_scifi", "obsidian_arcane"),
            ("Flores de Kaga — edição de outono", "brush_ink", "forest_parchment"),
        ]
        for title, typo, pal in samples:
            img = render_title_logo_rgba(
                REPO_ROOT,
                title,
                emblem_id="sword_crest",
                typography_id=typo,
                palette_id=pal,
                width=256,
                height=64,
            )
            self.assertEqual(img.size, (256, 64))
            indices, palette = quantize_title_logo_ci4(img)
            self.assertEqual(len(indices), 256 * 64)
            self.assertEqual(len(palette), 16)
            self.assertGreater(sum(1 for idx in indices if idx > 0), 1200)


if __name__ == "__main__":
    unittest.main()

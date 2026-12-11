# SPDX-License-Identifier: MIT
class_name TitleBranding
extends RefCounted

const SERIF_FONT_PATH := "res://theme/fonts/NotoSerif-Bold.ttf"
const SANS_FONT_PATH := "res://theme/fonts/NotoSans-Regular.ttf"

const EMBLEMS := [
	{"id": "auto", "label": "Auto (match character style)"},
	{"id": "sword_crest", "label": "Sword & Shield Crest"},
	{"id": "halberd_shield", "label": "Halberd & Kite Shield"},
	{"id": "crown_laurel", "label": "Royal Crown Medallion"},
	{"id": "star_compass", "label": "Star Compass Astrolabe"},
	{"id": "torii_moon", "label": "Torii & Moon"},
	{"id": "skull_flag", "label": "War Banner & Visor"},
	{"id": "leaf_stag", "label": "Cedar Leaf Crest"},
	{"id": "anchor_cutlass", "label": "Harbor Anchor"},
	{"id": "none", "label": "None (Wordmark only)"},
]

const TYPOGRAPHY_STYLES := [
	{"id": "classic_serif", "label": "Classic RPG Serif"},
	{"id": "engraved_gold", "label": "Engraved Gold Serif"},
	{"id": "clean_scifi", "label": "Clean Sci-Fi Caps"},
	{"id": "brush_ink", "label": "Brush & Seal"},
]

const PALETTES := [
	{"id": "auto", "label": "Auto (match world theme)"},
	{"id": "royal_slate_gold", "label": "Royal Slate & Gold"},
	{"id": "crimson_iron", "label": "Crimson & Forged Iron"},
	{"id": "forest_parchment", "label": "Forest & Parchment"},
	{"id": "obsidian_arcane", "label": "Obsidian & Arcane"},
	{"id": "frost_silver", "label": "Frost & Silver"},
	{"id": "amber_hearth", "label": "Amber Hearth"},
]

const BACKDROPS := [
	{"id": "auto_stage", "label": "Auto (opening stage vista)"},
	{"id": "orchard_dawn", "label": "Orchard at Dawn"},
	{"id": "keep_dusk", "label": "Stone Keep at Dusk"},
	{"id": "deepwood_mist", "label": "Deepwood Gate Mist"},
	{"id": "winter_pass", "label": "Winter Watch Pass"},
	{"id": "ashland_eclipse", "label": "Ashland Eclipse"},
	{"id": "sengoku_moon", "label": "Sengoku Harvest Moon"},
	{"id": "pirate_harbor", "label": "Pirate Cove Twilight"},
	{"id": "scifi_citadel", "label": "Frontier Orbital Citadel"},
	{"id": "mythical_sanctuary", "label": "Mythical Cloud Sanctuary"},
	{"id": "undead_citadel", "label": "Gothic Moonlit Citadel"},
]

const TITLE_MUSIC := [
	{"id": "cedar_overture", "label": "Cedar Overture"},
	{"id": "banners_afar", "label": "Banners Afar"},
	{"id": "willow_village", "label": "Willow Village"},
	{"id": "stone_and_shadow", "label": "Stone and Shadow"},
	{"id": "drums_at_the_gate", "label": "Drums at the Gate"},
	{"id": "first_light", "label": "First Light"},
]

const STYLE_TO_EMBLEM := {
	"medieval": "sword_crest",
	"scifi": "star_compass",
	"mythical": "crown_laurel",
	"nature": "leaf_stag",
	"sengoku": "torii_moon",
	"undead": "skull_flag",
	"pirates": "anchor_cutlass",
}

const THEME_INDEX_TO_NAME := ["temperate", "autumn", "winter", "ashland"]

const THEME_TO_PALETTE := {
	"temperate": "royal_slate_gold",
	"autumn": "amber_hearth",
	"winter": "frost_silver",
	"ashland": "crimson_iron",
}

const PALETTE_DEFS := {
	"royal_slate_gold": {
		"title_top": Color(0.99, 0.96, 0.84),
		"title_bottom": Color(0.78, 0.60, 0.28),
		"outline": Color(0.05, 0.07, 0.11),
		"rule": Color(0.85, 0.70, 0.38),
		"emblem_primary": Color(0.91, 0.76, 0.42),
		"emblem_secondary": Color(0.25, 0.40, 0.60),
		"emblem_highlight": Color(1.0, 0.97, 0.89),
		"panel_top": Color(0.07, 0.11, 0.18, 0.92),
		"panel_bottom": Color(0.04, 0.06, 0.11, 0.94),
		"panel_border": Color(0.77, 0.62, 0.34, 0.95),
		"accent": Color(0.93, 0.78, 0.45),
		"text_ivory": Color(0.96, 0.93, 0.85),
		"subtitle": Color(0.74, 0.80, 0.88),
		"wash": Color(0.03, 0.06, 0.11, 0.56),
	},
	"crimson_iron": {
		"title_top": Color(1.0, 0.92, 0.83),
		"title_bottom": Color(0.75, 0.34, 0.22),
		"outline": Color(0.09, 0.04, 0.05),
		"rule": Color(0.84, 0.46, 0.30),
		"emblem_primary": Color(0.89, 0.64, 0.40),
		"emblem_secondary": Color(0.57, 0.14, 0.15),
		"emblem_highlight": Color(1.0, 0.93, 0.85),
		"panel_top": Color(0.14, 0.07, 0.09, 0.92),
		"panel_bottom": Color(0.07, 0.04, 0.05, 0.94),
		"panel_border": Color(0.78, 0.45, 0.28, 0.95),
		"accent": Color(0.93, 0.60, 0.38),
		"text_ivory": Color(0.97, 0.91, 0.86),
		"subtitle": Color(0.88, 0.71, 0.64),
		"wash": Color(0.09, 0.04, 0.05, 0.58),
	},
	"forest_parchment": {
		"title_top": Color(0.99, 0.96, 0.86),
		"title_bottom": Color(0.62, 0.64, 0.36),
		"outline": Color(0.05, 0.09, 0.06),
		"rule": Color(0.71, 0.68, 0.40),
		"emblem_primary": Color(0.85, 0.77, 0.47),
		"emblem_secondary": Color(0.20, 0.41, 0.26),
		"emblem_highlight": Color(0.98, 0.97, 0.88),
		"panel_top": Color(0.07, 0.13, 0.09, 0.92),
		"panel_bottom": Color(0.04, 0.08, 0.05, 0.94),
		"panel_border": Color(0.66, 0.64, 0.36, 0.95),
		"accent": Color(0.84, 0.78, 0.48),
		"text_ivory": Color(0.96, 0.94, 0.85),
		"subtitle": Color(0.73, 0.83, 0.74),
		"wash": Color(0.04, 0.08, 0.05, 0.56),
	},
	"obsidian_arcane": {
		"title_top": Color(0.95, 0.93, 1.0),
		"title_bottom": Color(0.55, 0.46, 0.86),
		"outline": Color(0.05, 0.04, 0.10),
		"rule": Color(0.64, 0.56, 0.88),
		"emblem_primary": Color(0.80, 0.73, 0.96),
		"emblem_secondary": Color(0.31, 0.20, 0.56),
		"emblem_highlight": Color(0.96, 0.95, 1.0),
		"panel_top": Color(0.09, 0.06, 0.16, 0.92),
		"panel_bottom": Color(0.05, 0.04, 0.09, 0.94),
		"panel_border": Color(0.60, 0.52, 0.84, 0.95),
		"accent": Color(0.77, 0.69, 0.97),
		"text_ivory": Color(0.93, 0.92, 0.99),
		"subtitle": Color(0.73, 0.70, 0.88),
		"wash": Color(0.05, 0.03, 0.10, 0.60),
	},
	"frost_silver": {
		"title_top": Color(0.98, 1.0, 1.0),
		"title_bottom": Color(0.56, 0.74, 0.90),
		"outline": Color(0.05, 0.08, 0.13),
		"rule": Color(0.65, 0.79, 0.89),
		"emblem_primary": Color(0.84, 0.91, 0.97),
		"emblem_secondary": Color(0.23, 0.40, 0.57),
		"emblem_highlight": Color(1.0, 1.0, 1.0),
		"panel_top": Color(0.07, 0.12, 0.18, 0.92),
		"panel_bottom": Color(0.04, 0.07, 0.12, 0.94),
		"panel_border": Color(0.64, 0.77, 0.88, 0.95),
		"accent": Color(0.77, 0.89, 0.97),
		"text_ivory": Color(0.95, 0.97, 1.0),
		"subtitle": Color(0.72, 0.82, 0.91),
		"wash": Color(0.04, 0.07, 0.12, 0.56),
	},
	"amber_hearth": {
		"title_top": Color(1.0, 0.95, 0.82),
		"title_bottom": Color(0.80, 0.50, 0.22),
		"outline": Color(0.09, 0.05, 0.03),
		"rule": Color(0.88, 0.64, 0.32),
		"emblem_primary": Color(0.95, 0.73, 0.38),
		"emblem_secondary": Color(0.52, 0.27, 0.13),
		"emblem_highlight": Color(1.0, 0.96, 0.85),
		"panel_top": Color(0.14, 0.09, 0.06, 0.92),
		"panel_bottom": Color(0.08, 0.05, 0.03, 0.94),
		"panel_border": Color(0.82, 0.58, 0.29, 0.95),
		"accent": Color(0.95, 0.74, 0.40),
		"text_ivory": Color(0.98, 0.93, 0.84),
		"subtitle": Color(0.88, 0.76, 0.62),
		"wash": Color(0.08, 0.05, 0.03, 0.56),
	},
}

const BACKDROP_ASSETS := {
	"orchard_dawn": {
		"layers": [
			"res://art/combat_backdrops/medieval_bell_orchard/panorama_0.png",
			"res://art/combat_backdrops/medieval_bell_orchard/midground_orchard_0.png",
			"res://art/combat_backdrops/medieval_bell_orchard/props_0.png",
		],
		"tint": Color(1.04, 0.99, 0.92),
	},
	"keep_dusk": {
		"layers": [
			"res://art/combat_backdrops/medieval_castle/panorama_0.png",
			"res://art/combat_backdrops/medieval_castle/midground_castle_0.png",
			"res://art/combat_backdrops/medieval_castle/props_0.png",
		],
		"tint": Color(0.92, 0.88, 0.98),
	},
	"deepwood_mist": {
		"layers": [
			"res://art/combat_backdrops/medieval_forest_gate/panorama_0.png",
			"res://art/combat_backdrops/medieval_forest_gate/midground_forest_0.png",
			"res://art/combat_backdrops/medieval_forest_gate/props_0.png",
		],
		"tint": Color(0.90, 0.98, 0.96),
	},
	"winter_pass": {
		"layers": [
			"res://art/combat_backdrops/generic_snow_pass/panorama_0.png",
		],
		"tint": Color(0.96, 0.99, 1.04),
	},
	"ashland_eclipse": {
		"layers": [
			"res://art/combat_backdrops/generic_ashland_ruins/panorama_0.png",
		],
		"tint": Color(1.04, 0.96, 0.94),
	},
	"sengoku_moon": {
		"layers": [
			"res://art/title/backdrops/sengoku_moon.png",
		],
		"tint": Color(1.0, 1.0, 1.0),
	},
	"pirate_harbor": {
		"layers": [
			"res://art/title/backdrops/pirate_harbor.png",
		],
		"tint": Color(1.0, 1.0, 1.0),
	},
	"scifi_citadel": {
		"layers": [
			"res://art/title/backdrops/scifi_citadel.png",
		],
		"tint": Color(1.0, 1.0, 1.0),
	},
	"mythical_sanctuary": {
		"layers": [
			"res://art/title/backdrops/mythical_sanctuary.png",
		],
		"tint": Color(1.0, 1.0, 1.0),
	},
	"undead_citadel": {
		"layers": [
			"res://art/title/backdrops/undead_citadel.png",
		],
		"tint": Color(1.0, 1.0, 1.0),
	},
}


static func id_from_index(items: Array, value: Variant, fallback: String) -> String:
	if value is int:
		var idx: int = value
		if idx >= 0 and idx < items.size():
			return str(items[idx].id)
		return fallback
	var s := str(value).strip_edges()
	for entry: Dictionary in items:
		if str(entry.id) == s:
			return s
	return fallback


static func resolve(
	title_screen: Dictionary,
	theme_value: Variant = "temperate",
	character_style: String = "medieval"
) -> Dictionary:
	var theme_name := "temperate"
	if theme_value is int:
		var tidx: int = theme_value
		if tidx >= 0 and tidx < THEME_INDEX_TO_NAME.size():
			theme_name = THEME_INDEX_TO_NAME[tidx]
	elif not str(theme_value).is_empty():
		theme_name = str(theme_value)

	var emblem_raw := id_from_index(EMBLEMS, title_screen.get("emblemId", title_screen.get("emblem", "auto")), "auto")
	var emblem := str(STYLE_TO_EMBLEM.get(character_style, "sword_crest")) if emblem_raw == "auto" else emblem_raw

	var typography := id_from_index(
		TYPOGRAPHY_STYLES,
		title_screen.get("typographyStyle", title_screen.get("typography", "classic_serif")),
		"classic_serif"
	)

	var palette_raw := id_from_index(PALETTES, title_screen.get("paletteId", title_screen.get("palette", "auto")), "auto")
	var palette_id := str(THEME_TO_PALETTE.get(theme_name, "royal_slate_gold")) if palette_raw == "auto" else palette_raw
	var palette: Dictionary = PALETTE_DEFS.get(palette_id, PALETTE_DEFS["royal_slate_gold"])

	var backdrop_raw := id_from_index(BACKDROPS, title_screen.get("backdropId", title_screen.get("backdrop", "auto_stage")), "auto_stage")
	var backdrop_id := backdrop_raw
	if backdrop_id == "auto_stage":
		match theme_name:
			"autumn":
				backdrop_id = "keep_dusk"
			"winter":
				backdrop_id = "winter_pass"
			"ashland":
				backdrop_id = "ashland_eclipse"
			_:
				match character_style:
					"sengoku":
						backdrop_id = "sengoku_moon"
					"pirates":
						backdrop_id = "pirate_harbor"
					"scifi":
						backdrop_id = "scifi_citadel"
					"mythical":
						backdrop_id = "mythical_sanctuary"
					"undead":
						backdrop_id = "undead_citadel"
					"nature":
						backdrop_id = "deepwood_mist"
					_:
						backdrop_id = "orchard_dawn"

	var music_id := id_from_index(
		TITLE_MUSIC,
		title_screen.get("titleMusicId", title_screen.get("title_music", "cedar_overture")),
		"cedar_overture"
	)

	return {
		"emblem": emblem,
		"typography": typography,
		"palette_id": palette_id,
		"palette": palette,
		"backdrop_id": backdrop_id,
		"backdrop": BACKDROP_ASSETS.get(backdrop_id, BACKDROP_ASSETS["orchard_dawn"]),
		"music_id": music_id,
		"subtitle": str(title_screen.get("subtitle", "")).strip_edges(),
		"credit_line": str(title_screen.get("creditLine", title_screen.get("credit_line", ""))).strip_edges(),
	}


static func display_font(typography: String) -> Font:
	var path := SANS_FONT_PATH if typography == "clean_scifi" else SERIF_FONT_PATH
	if ResourceLoader.exists(path):
		var loaded := ResourceLoader.load(path)
		if loaded is Font:
			return loaded
	return ThemeDB.fallback_font


static var _emblem_texture_cache: Dictionary = {}


static func _emblem_texture(emblem: String) -> Texture2D:
	if _emblem_texture_cache.has(emblem):
		return _emblem_texture_cache[emblem] as Texture2D
	var path := "res://art/title/emblems/%s.png" % emblem
	var tex: Texture2D = null
	if ResourceLoader.exists(path, "Texture2D"):
		tex = ResourceLoader.load(path, "Texture2D") as Texture2D
	_emblem_texture_cache[emblem] = tex
	return tex


static func draw_emblem(
	canvas: CanvasItem,
	emblem: String,
	center: Vector2,
	radius: float,
	palette: Dictionary
) -> void:
	if emblem == "none" or radius <= 1.0:
		return
	var pri: Color = palette.get("emblem_primary", Color(0.91, 0.76, 0.42))
	var sec: Color = palette.get("emblem_secondary", Color(0.25, 0.40, 0.60))
	var hi: Color = palette.get("emblem_highlight", Color(1.0, 0.97, 0.89))
	var out: Color = palette.get("outline", Color(0.05, 0.07, 0.11))
	var shd := Color(out.r, out.g, out.b, 0.68)
	var r := radius
	var c := center

	var tex := _emblem_texture(emblem)
	if tex != null:
		var side := r * 2.24
		var rect := Rect2(c - Vector2(side, side) * 0.5, Vector2(side, side))
		canvas.draw_texture_rect(tex, Rect2(rect.position + Vector2(2.0, 3.0), rect.size), false, Color(out.r, out.g, out.b, 0.52))
		canvas.draw_texture_rect(tex, rect, false, Color.WHITE)
		return

	canvas.draw_circle(c + Vector2(2.0, 3.0), r * 0.96, shd)

	match emblem:
		"sword_crest":
			var shield := PackedVector2Array([
				c + Vector2(-r * 0.72, -r * 0.68),
				c + Vector2(r * 0.72, -r * 0.68),
				c + Vector2(r * 0.66, r * 0.18),
				c + Vector2(0.0, r * 0.88),
				c + Vector2(-r * 0.66, r * 0.18),
			])
			canvas.draw_colored_polygon(shield, sec)
			canvas.draw_polyline(shield + PackedVector2Array([shield[0]]), pri, maxf(2.0, r * 0.12), true)
			var blade := PackedVector2Array([
				c + Vector2(0.0, -r * 0.96),
				c + Vector2(r * 0.16, -r * 0.62),
				c + Vector2(r * 0.12, r * 0.28),
				c + Vector2(-r * 0.12, r * 0.28),
				c + Vector2(-r * 0.16, -r * 0.62),
			])
			canvas.draw_colored_polygon(blade, hi)
			canvas.draw_polyline(blade + PackedVector2Array([blade[0]]), out, 1.5, true)
			canvas.draw_line(c + Vector2(0.0, -r * 0.84), c + Vector2(0.0, r * 0.22), pri, maxf(1.5, r * 0.06))
			var guard := PackedVector2Array([
				c + Vector2(-r * 0.48, r * 0.24),
				c + Vector2(r * 0.48, r * 0.24),
				c + Vector2(r * 0.36, r * 0.40),
				c + Vector2(-r * 0.36, r * 0.40),
			])
			canvas.draw_colored_polygon(guard, pri)
			canvas.draw_polyline(guard + PackedVector2Array([guard[0]]), out, 1.5, true)
			canvas.draw_rect(Rect2(c + Vector2(-r * 0.09, r * 0.38), Vector2(r * 0.18, r * 0.34)), pri)
			canvas.draw_circle(c + Vector2(0.0, r * 0.76), r * 0.14, hi)
		"halberd_shield":
			var shield := PackedVector2Array([
				c + Vector2(-r * 0.68, -r * 0.56),
				c + Vector2(r * 0.68, -r * 0.56),
				c + Vector2(r * 0.54, r * 0.32),
				c + Vector2(0.0, r * 0.84),
				c + Vector2(-r * 0.54, r * 0.32),
			])
			canvas.draw_colored_polygon(shield, sec)
			canvas.draw_polyline(shield + PackedVector2Array([shield[0]]), pri, maxf(2.0, r * 0.12), true)
			canvas.draw_line(c + Vector2(-r * 0.76, r * 0.76), c + Vector2(r * 0.74, -r * 0.76), out, maxf(4.0, r * 0.18), true)
			canvas.draw_line(c + Vector2(-r * 0.76, r * 0.76), c + Vector2(r * 0.74, -r * 0.76), pri, maxf(2.0, r * 0.10), true)
			var axe := PackedVector2Array([
				c + Vector2(r * 0.24, -r * 0.38),
				c + Vector2(r * 0.86, -r * 0.12),
				c + Vector2(r * 0.64, r * 0.28),
				c + Vector2(r * 0.14, -r * 0.08),
			])
			canvas.draw_colored_polygon(axe, hi)
			canvas.draw_polyline(axe + PackedVector2Array([axe[0]]), out, 1.5, true)
		"crown_laurel":
			canvas.draw_circle(c, r * 0.84, sec)
			canvas.draw_arc(c, r * 0.84, 0.0, TAU, 32, pri, maxf(2.0, r * 0.10), true)
			var crown := PackedVector2Array([
				c + Vector2(-r * 0.56, r * 0.28),
				c + Vector2(-r * 0.64, -r * 0.32),
				c + Vector2(-r * 0.24, -r * 0.02),
				c + Vector2(0.0, -r * 0.54),
				c + Vector2(r * 0.24, -r * 0.02),
				c + Vector2(r * 0.64, -r * 0.32),
				c + Vector2(r * 0.56, r * 0.28),
			])
			canvas.draw_colored_polygon(crown, pri)
			canvas.draw_polyline(crown + PackedVector2Array([crown[0]]), out, 1.5, true)
			canvas.draw_rect(Rect2(c + Vector2(-r * 0.54, r * 0.22), Vector2(r * 1.08, r * 0.18)), hi)
			canvas.draw_circle(c + Vector2(0.0, r * 0.08), r * 0.11, hi)
		"star_compass":
			canvas.draw_circle(c, r * 0.82, sec)
			canvas.draw_arc(c, r * 0.82, 0.0, TAU, 32, pri, maxf(2.0, r * 0.10), true)
			var pts := PackedVector2Array()
			for i in range(16):
				var ang := deg_to_rad(float(i) * 22.5 - 90.0)
				var rad := r * (0.92 if i % 4 == 0 else (0.58 if i % 2 == 0 else 0.26))
				pts.append(c + Vector2(cos(ang) * rad, sin(ang) * rad))
			canvas.draw_colored_polygon(pts, hi)
			canvas.draw_polyline(pts + PackedVector2Array([pts[0]]), out, 1.5, true)
			canvas.draw_circle(c, r * 0.18, pri)
		"torii_moon":
			canvas.draw_circle(c, r * 0.82, hi)
			canvas.draw_arc(c, r * 0.82, 0.0, TAU, 32, out, 1.8, true)
			var lintel := PackedVector2Array([
				c + Vector2(-r * 0.86, -r * 0.46),
				c + Vector2(r * 0.86, -r * 0.46),
				c + Vector2(r * 0.72, -r * 0.26),
				c + Vector2(-r * 0.72, -r * 0.26),
			])
			canvas.draw_colored_polygon(lintel, sec)
			canvas.draw_rect(Rect2(c + Vector2(-r * 0.62, -r * 0.12), Vector2(r * 1.24, r * 0.15)), pri)
			canvas.draw_rect(Rect2(c + Vector2(-r * 0.44, -r * 0.28), Vector2(r * 0.18, r * 1.04)), sec)
			canvas.draw_rect(Rect2(c + Vector2(r * 0.26, -r * 0.28), Vector2(r * 0.18, r * 1.04)), sec)
		"skull_flag":
			var banner := PackedVector2Array([
				c + Vector2(-r * 0.64, -r * 0.74),
				c + Vector2(r * 0.64, -r * 0.74),
				c + Vector2(r * 0.64, r * 0.54),
				c + Vector2(0.0, r * 0.86),
				c + Vector2(-r * 0.64, r * 0.54),
			])
			canvas.draw_colored_polygon(banner, sec)
			canvas.draw_polyline(banner + PackedVector2Array([banner[0]]), pri, maxf(2.0, r * 0.10), true)
			canvas.draw_circle(c + Vector2(0.0, -r * 0.10), r * 0.36, hi)
			canvas.draw_rect(Rect2(c + Vector2(-r * 0.22, r * 0.12), Vector2(r * 0.44, r * 0.28)), hi)
			canvas.draw_circle(c + Vector2(-r * 0.14, -r * 0.10), r * 0.09, out)
			canvas.draw_circle(c + Vector2(r * 0.14, -r * 0.10), r * 0.09, out)
		"leaf_stag":
			canvas.draw_circle(c, r * 0.82, sec)
			canvas.draw_arc(c, r * 0.82, 0.0, TAU, 32, pri, maxf(2.0, r * 0.10), true)
			var leaf := PackedVector2Array([
				c + Vector2(0.0, -r * 0.70),
				c + Vector2(r * 0.44, -r * 0.06),
				c + Vector2(0.0, r * 0.66),
				c + Vector2(-r * 0.44, -r * 0.06),
			])
			canvas.draw_colored_polygon(leaf, pri)
			canvas.draw_line(c + Vector2(0.0, -r * 0.56), c + Vector2(0.0, r * 0.74), hi, maxf(2.0, r * 0.08))
		"anchor_cutlass":
			canvas.draw_circle(c, r * 0.82, sec)
			canvas.draw_arc(c, r * 0.82, 0.0, TAU, 32, pri, maxf(2.0, r * 0.10), true)
			canvas.draw_arc(c + Vector2(0.0, -r * 0.46), r * 0.16, 0.0, TAU, 16, hi, maxf(2.0, r * 0.08), true)
			canvas.draw_line(c + Vector2(0.0, -r * 0.30), c + Vector2(0.0, r * 0.64), hi, maxf(3.0, r * 0.12))
			canvas.draw_line(c + Vector2(-r * 0.42, -r * 0.08), c + Vector2(r * 0.42, -r * 0.08), pri, maxf(3.0, r * 0.10))
			canvas.draw_arc(c + Vector2(0.0, r * 0.24), r * 0.44, deg_to_rad(20.0), deg_to_rad(160.0), 20, hi, maxf(3.0, r * 0.12), true)


class EmblemView extends Control:
	var emblem_id := "sword_crest"
	var palette: Dictionary = PALETTE_DEFS["royal_slate_gold"]

	func _draw() -> void:
		var radius := minf(size.x, size.y) * 0.45
		var branding_script = load("res://scripts/title_branding.gd")
		branding_script.draw_emblem(self, emblem_id, size * 0.5, radius, palette)


class TitlePreviewCard extends Control:
	var game_title := "Steel and Cedar"
	var branding: Dictionary = {}
	var console_aspect := false
	var _textures: Array[Texture2D] = []
	var _loaded_backdrop := ""

	func configure(title_text: String, resolved_branding: Dictionary, is_console: bool) -> void:
		game_title = title_text.strip_edges() if not title_text.strip_edges().is_empty() else "Grandleon"
		branding = resolved_branding
		console_aspect = is_console
		var bid := str(branding.get("backdrop_id", "orchard_dawn"))
		if bid != _loaded_backdrop:
			_loaded_backdrop = bid
			_textures.clear()
			var asset: Dictionary = branding.get("backdrop", BACKDROP_ASSETS["orchard_dawn"])
			for path: String in asset.get("layers", []):
				if ResourceLoader.exists(path):
					var tex := ResourceLoader.load(path)
					if tex is Texture2D:
						_textures.append(tex)
		queue_redraw()

	func _draw() -> void:
		var pal: Dictionary = branding.get("palette", PALETTE_DEFS["royal_slate_gold"])
		var target_ratio := (4.0 / 3.0) if console_aspect else (16.0 / 9.0)
		var avail := size
		var rect_w := avail.x
		var rect_h := rect_w / target_ratio
		if rect_h > avail.y:
			rect_h = avail.y
			rect_w = rect_h * target_ratio
		var frame := Rect2((avail - Vector2(rect_w, rect_h)) * 0.5, Vector2(rect_w, rect_h))
		draw_rect(Rect2(Vector2.ZERO, avail), Color(0.02, 0.04, 0.07), true)

		var backdrop_tint: Color = branding.get("backdrop", {}).get("tint", Color.WHITE)
		draw_rect(frame, pal.get("panel_bottom", Color(0.04, 0.06, 0.11)), true)
		for tex: Texture2D in _textures:
			draw_texture_rect(tex, frame, false, backdrop_tint)
		draw_rect(frame, pal.get("wash", Color(0.03, 0.06, 0.11, 0.55)), true)

		# Subtle top/bottom vignette bars
		var top_fade := Color(pal.panel_bottom.r, pal.panel_bottom.g, pal.panel_bottom.b, 0.58)
		draw_rect(Rect2(frame.position, Vector2(frame.size.x, frame.size.y * 0.34)), top_fade, true)
		draw_rect(Rect2(frame.position + Vector2(0.0, frame.size.y * 0.72), Vector2(frame.size.x, frame.size.y * 0.28)), top_fade, true)

		# Emblem + Display Title Lockup in upper third
		var typo := str(branding.get("typography", "classic_serif"))
		var emblem := str(branding.get("emblem", "sword_crest"))
		var branding_script = load("res://scripts/title_branding.gd")
		var font: Font = branding_script.display_font(typo)
		var show_title := game_title.to_upper() if typo == "clean_scifi" else game_title
		var title_size := int(clampf(frame.size.y * 0.135, 16.0, 32.0))
		var header_y := frame.position.y + frame.size.y * 0.24
		var emblem_r := frame.size.y * 0.115 if emblem != "none" else 0.0
		var text_left := frame.position.x + frame.size.x * (0.23 if emblem != "none" else 0.08)
		var text_w := frame.size.x - (text_left - frame.position.x) - frame.size.x * 0.07

		if emblem != "none":
			var emblem_center := Vector2(frame.position.x + frame.size.x * 0.14, header_y)
			branding_script.draw_emblem(self, emblem, emblem_center, emblem_r, pal)

		var title_col: Color = pal.get("title_top", Color(0.99, 0.96, 0.84))
		var out_col: Color = pal.get("outline", Color(0.05, 0.07, 0.11))
		var baseline := header_y + float(title_size) * 0.30
		for off: Vector2 in [Vector2(2, 2), Vector2(-1, 0), Vector2(1, 0), Vector2(0, -1), Vector2(0, 1)]:
			draw_string(font, Vector2(text_left, baseline) + off, show_title, HORIZONTAL_ALIGNMENT_CENTER, text_w, title_size, out_col)
		draw_string(font, Vector2(text_left, baseline), show_title, HORIZONTAL_ALIGNMENT_CENTER, text_w, title_size, title_col)

		# Ornamental rule
		var rule_y := header_y + frame.size.y * 0.12
		var rule_col: Color = pal.get("rule", Color(0.85, 0.70, 0.38))
		draw_line(Vector2(text_left + 12.0, rule_y), Vector2(text_left + text_w - 12.0, rule_y), rule_col, 2.0)
		var mid_x := text_left + text_w * 0.5
		if typo == "brush_ink":
			draw_rect(Rect2(text_left + text_w - 22.0, rule_y - 5.0, 10.0, 10.0), Color(0.74, 0.18, 0.15))
		else:
			var diamond := PackedVector2Array([
				Vector2(mid_x, rule_y - 4.5), Vector2(mid_x + 4.5, rule_y),
				Vector2(mid_x, rule_y + 4.5), Vector2(mid_x - 4.5, rule_y),
			])
			draw_colored_polygon(diamond, pal.get("emblem_highlight", Color.WHITE))

		var subtitle := str(branding.get("subtitle", ""))
		if not subtitle.is_empty():
			var sub_size := int(clampf(frame.size.y * 0.058, 10.0, 15.0))
			draw_string(
				ThemeDB.fallback_font,
				Vector2(text_left, rule_y + float(sub_size) + 6.0),
				subtitle,
				HORIZONTAL_ALIGNMENT_CENTER,
				text_w,
				sub_size,
				pal.get("subtitle", Color(0.8, 0.85, 0.92))
			)

		# Sleek RPG menu box in lower portion
		var menu_w := frame.size.x * (0.44 if console_aspect else 0.32)
		var menu_h := frame.size.y * 0.34
		var menu_pos := Vector2(
			frame.position.x + (frame.size.x - menu_w) * (0.50 if console_aspect else 0.50),
			frame.position.y + frame.size.y * 0.53
		)
		var menu_rect := Rect2(menu_pos, Vector2(menu_w, menu_h))
		draw_rect(menu_rect, pal.get("panel_top", Color(0.07, 0.11, 0.18, 0.90)), true)
		draw_rect(menu_rect, pal.get("panel_border", Color(0.77, 0.62, 0.34)), false, 2.0)

		var rows := ["NEW GAME", "CONTINUE", "SETTINGS", "HELP"]
		var row_size := int(clampf(menu_h * 0.16, 9.0, 14.0))
		for idx in rows.size():
			var ry := menu_rect.position.y + menu_h * (0.24 + float(idx) * 0.21)
			if idx == 0:
				draw_rect(
					Rect2(menu_rect.position.x + 6.0, ry - float(row_size) * 0.85, menu_w - 12.0, float(row_size) * 1.25),
					Color(pal.accent.r, pal.accent.g, pal.accent.b, 0.22),
					true
				)
			var col: Color = pal.accent if idx == 0 else pal.text_ivory
			draw_string(ThemeDB.fallback_font, Vector2(menu_rect.position.x + 14.0, ry), ("> " if idx == 0 else "  ") + rows[idx], HORIZONTAL_ALIGNMENT_LEFT, menu_w - 24.0, row_size, col)

		var credit := str(branding.get("credit_line", ""))
		var footer_text := credit if not credit.is_empty() else ("4:3 CONSOLE PREVIEW (N64 / PS1)" if console_aspect else "16:9 DESKTOP / ANDROID PREVIEW")
		var foot_size := int(clampf(frame.size.y * 0.048, 9.0, 12.0))
		draw_string(
			ThemeDB.fallback_font,
			Vector2(frame.position.x + 8.0, frame.position.y + frame.size.y - 8.0),
			footer_text,
			HORIZONTAL_ALIGNMENT_CENTER,
			frame.size.x - 16.0,
			foot_size,
			pal.get("subtitle", Color(0.75, 0.80, 0.88))
		)

		draw_rect(frame, pal.get("panel_border", Color(0.77, 0.62, 0.34)), false, 2.0)

# SPDX-License-Identifier: MIT
class_name GrandleonBoardView
extends Node2D

const ArtLibrary = preload("res://scripts/art_library.gd")
const Locomotion = preload("res://scripts/locomotion.gd")
const MotionPath = preload("res://scripts/motion_path.gd")
const GraphicsProfiles = preload("res://scripts/graphics_profiles.gd")
const PresentationFacing = preload("res://scripts/presentation_facing.gd")
const VisualVisibility = preload("res://scripts/visual_visibility.gd")
const TerrainSceneSelector = preload("res://scripts/terrain_scene_selector.gd")
const SceneryStyle = preload("res://scripts/scenery_style.gd")
const TILE_SOURCE := 32
const BLOB_COLUMNS := 8
const CURSOR_COLOURS := [Color("69d9ff"), Color("ffca63")]
const ATTACK_TINT := Color(1.0, 0.25, 0.31, 0.38)

var art = ArtLibrary.new()
var snapshot: Dictionary = {}
var terrain: Array = []
var terrain_features: Array = []
var _keep_bounds := Rect2i()
var surroundings: Dictionary = {}
var visual_visibility: Dictionary = {}
var theme := 0
var profile_config: Dictionary = {}
var seats: Array = []
var _mobile_view_active := false
var _mobile_pan := Vector2.ZERO
var _mobile_zoom := 1.0
var tile_size := 64.0
var origin := Vector2(54, 112)
var selected_units: Array[int] = [0, 0]
var action_modes: Array[String] = ["move", "move"]
var highlight_styles: Array[String] = ["move", "move"]
var _health_trails := preload("res://scripts/board_health_trails.gd").new()
var _attack_forecast: Dictionary = {}
var _movement_routes := [[], []]
var _ability_areas := [[], []]
var highlight_tiles: Array = [[], []]
var threat_tiles: Array = []
var global_threat_tiles: Array = []
var battle_speed := 1.0
var _threat_cells := {}
var camera_impulse_enabled := true
var _ambient_motion_enabled := true
var _authoritative_positions: Dictionary = {}
var _motion_states: Dictionary = {}
var _pending_motion_records: Dictionary = {}
var _unit_stride_distances: Dictionary = {}
var _last_units: Dictionary = {}
var _event_flash_until: Dictionary = {}
var _event_flash_colours: Dictionary = {}
var _unit_animation_states: Dictionary = {}
var _unit_animation_started: Dictionary = {}
var _unit_animation_until: Dictionary = {}
var _unit_facing_right: Dictionary = {}
var _unit_headings: Dictionary = {}
var _combat_effects: Array[Dictionary] = []
var _pulse := 0.0
var _visibility = VisualVisibility.new()


func _ready() -> void:
	set_process(true)


func set_profile(_name: String, value: Dictionary) -> void:
	profile_config = value
	art.configure_profile(profile_config)
	_unit_facing_right.clear()
	_unit_headings.clear()


func set_ambient_motion_enabled(value: bool) -> void:
	_ambient_motion_enabled = value
	_health_trails.enabled = value
	if not value: _health_trails.active.clear()

func set_camera_impulse_enabled(value: bool) -> void:
	camera_impulse_enabled = value


func configure(
	new_snapshot: Dictionary, new_terrain: Array, new_theme: int,
	new_surroundings: Dictionary = {}, new_terrain_features: Array = [],
	_new_route_identity: Dictionary = {}
) -> void:
	_health_trails.clear()
	_movement_routes = [[], []]
	_ability_areas = [[], []]
	terrain = new_terrain
	terrain_features = new_terrain_features.duplicate()
	_keep_bounds = TerrainSceneSelector.keep_bounds(terrain_features, int(new_snapshot.get("width", 0)), int(new_snapshot.get("height", 0)))
	theme = new_theme
	surroundings = new_surroundings.duplicate(true)
	update_snapshot(new_snapshot)
	_configure_visual_visibility()


func set_surroundings(value: Dictionary) -> void:
	surroundings = value.duplicate(true)
	queue_redraw()


func set_visual_visibility(value: Dictionary, previous: VisualVisibility = null) -> void:
	visual_visibility = value.duplicate(true)
	_configure_visual_visibility()
	_visibility.carry_exploration_from(previous)
	queue_redraw()


func visual_visibility_state() -> VisualVisibility:
	return _visibility


func update_snapshot(value: Dictionary) -> void:
	var now_msec := Time.get_ticks_msec()
	snapshot = value
	if value.has("player_sight"):
		terrain = value.sight_terrain
		terrain_features = value.sight_terrain_features
		_keep_bounds = TerrainSceneSelector.keep_bounds(terrain_features, int(value.width), int(value.height))
		_configure_visual_visibility()
	_health_trails.observe(value.get("units", []), now_msec)
	_last_units.clear()
	var present: Dictionary = {}
	for unit: Dictionary in snapshot.get("units", []):
		var id := int(unit.id)
		present[id] = true
		var destination := Vector2(unit.x, unit.y)
		var previous: Vector2 = _authoritative_positions.get(id, destination)
		_last_units[id] = unit
		if previous != destination:
			var record: Dictionary = _pending_motion_records.get(id, {})
			var animation_config: Dictionary = profile_config.get("animation", {})
			var motion_state := MotionPath.begin(
				_animated_position(id, now_msec), previous, destination,
				record, now_msec, float(animation_config.get("moveSpeed", 10.0))
			)
			motion_state.stride_origin = float(_unit_stride_distances.get(id, 0.0))
			_motion_states[id] = motion_state
			_pending_motion_records.erase(id)
		_authoritative_positions[id] = destination
	for id: Variant in _authoritative_positions.keys():
		if not present.has(id):
			_authoritative_positions.erase(id)
			_motion_states.erase(id)
			_pending_motion_records.erase(id)
			_unit_stride_distances.erase(id)
			_unit_facing_right.erase(id)
			_unit_headings.erase(id)
			_event_flash_until.erase(id)
			_event_flash_colours.erase(id)
			_unit_animation_states.erase(id)
			_unit_animation_started.erase(id)
			_unit_animation_until.erase(id)
	queue_redraw()


func _animated_position(id: int, now_msec: int) -> Vector2:
	var destination: Vector2 = _authoritative_positions.get(id, Vector2.ZERO)
	if not _motion_states.has(id):
		return destination
	var sampled: Dictionary = MotionPath.sample(_motion_states[id], now_msec)
	_unit_stride_distances[id] = (
		float(_motion_states[id].get("stride_origin", 0.0))
		+ float(sampled.get("distance", 0.0))
	)
	if not bool(sampled.done):
		_face_unit_in_direction(id, Vector2(sampled.direction))
	if sampled.done:
		_motion_states.erase(id)
	return Vector2(sampled.position)


func set_seats_without_focus(value: Array) -> void:
	seats = value
	queue_redraw()


func set_seats(value: Array) -> void:
	seats = value
	if not snapshot.is_empty() and is_inside_tree():
		var dimensions := Vector2(snapshot.width, snapshot.height) * tile_size
		var board_area := get_viewport_rect().size - Vector2(32.0, 32.0)
		if dimensions.x > board_area.x or dimensions.y > board_area.y:
			for seat: Dictionary in seats:
				if seat.get("active", false):
					var c := Vector2(seat.get("cursor", Vector2i.ZERO)) + Vector2(0.5, 0.5)
					var target_pan := (Vector2(snapshot.width, snapshot.height) * 0.5 - c) * tile_size
					_mobile_pan = target_pan
					_fit_board()
					break
	queue_redraw()


func set_selected(seat: int, unit_id: int, mode: String) -> void:
	if selected_units[seat] != unit_id or mode != "move":
		_movement_routes[seat] = []
	if selected_units[seat] != unit_id or mode != "ability":
		_ability_areas[seat] = []
	selected_units[seat] = unit_id
	action_modes[seat] = mode
	queue_redraw()


func set_highlights(seat: int, value: Array, style := "") -> void:
	highlight_tiles[seat] = value
	highlight_styles[seat] = action_modes[seat] if style.is_empty() else style
	queue_redraw()


func set_attack_forecast(health_after: Dictionary) -> void:
	_attack_forecast = health_after
	queue_redraw()

func set_ability_area(seat: int, tiles: Array) -> void:
	if _ability_areas[seat] != tiles:
		_ability_areas[seat] = tiles
		queue_redraw()

func set_movement_route(seat: int, cells: Array[Vector2i]) -> void:
	if _movement_routes[seat] != cells:
		_movement_routes[seat] = cells
		queue_redraw()

func set_threat_tiles(value: Array, global_tiles: Array = []) -> void:
	if threat_tiles == value and global_threat_tiles == global_tiles:
		return
	threat_tiles = value
	global_threat_tiles = global_tiles
	_threat_cells.clear()
	for tile: Dictionary in global_tiles:
		_threat_cells[Vector2i(tile.x, tile.y)] = false
	for tile: Dictionary in threat_tiles:
		_threat_cells[Vector2i(tile.x, tile.y)] = true
	queue_redraw()


func present_events(events: Array, action := "", content_id := 0, _definitions: Dictionary = {}) -> void:
	var now := Time.get_ticks_msec()
	for event: Dictionary in events:
		var kind := String(event.get("kind", ""))
		var unit_id := int(event.get("unit_id", 0))
		var related_id := int(event.get("related_unit_id", 0))
		if event.has("x") and kind in ["unit_damaged", "attack_missed", "unit_restored", "unit_endured", "unit_defeated", "unit_talked"]:
			if not outcome_cell_is_visible(Vector2i(event.x, event.y)):
				continue
		if kind == "unit_moved":
			_pending_motion_records[unit_id] = {
				"route": event.get("route", []).duplicate(true),
				"duration_msec": roundi(float(event.get("duration_msec", 0)) / battle_speed),
			}
		elif kind == "unit_damaged":
			_face_unit_toward(related_id, unit_id)
			_set_unit_animation(
				related_id, "ability" if action == "ability" else "attack",
				480 if action == "ability" else 430
			)
			_set_unit_animation(unit_id, "hurt", 300)
			_event_flash_until[unit_id] = now + 260
			_event_flash_colours[unit_id] = Color("ff776f")
			_queue_combat_effect(related_id, unit_id, action, content_id, true)
		elif kind == "attack_missed":
			_face_unit_toward(related_id, unit_id)
			_set_unit_animation(
				related_id, "ability" if action == "ability" else "attack",
				480 if action == "ability" else 430
			)
			_queue_combat_effect(related_id, unit_id, action, content_id, false)
		elif kind == "unit_restored":
			_face_unit_toward(related_id, unit_id)
			_set_unit_animation(related_id, "ability", 480)
			_event_flash_until[unit_id] = now + 360
			_event_flash_colours[unit_id] = Color("75e7a0")
			_queue_combat_effect(related_id, unit_id, action, content_id, true)
		elif kind == "item_used":
			_set_unit_animation(unit_id, "item", 420)
		elif kind == "unit_talked":
			_face_unit_toward(related_id, unit_id)
			_face_unit_toward(unit_id, related_id)
			_set_unit_animation(related_id, "talk", 480)
		elif kind == "unit_defeated":
			_set_unit_animation(unit_id, "defeat", 900)
			_event_flash_until[unit_id] = now + 420
			_event_flash_colours[unit_id] = Color("ff524f")
		elif kind == "unit_endured":
			_event_flash_until[unit_id] = now + 420
			_event_flash_colours[unit_id] = Color("ffca63")
	queue_redraw()


func _face_unit_toward(actor_id: int, target_id: int) -> void:
	if not _last_units.has(actor_id) or not _last_units.has(target_id):
		return
	var actor: Dictionary = _last_units[actor_id]
	var target: Dictionary = _last_units[target_id]
	_face_unit_in_direction(
		actor_id,
		Vector2(float(target.x) - float(actor.x), float(target.y) - float(actor.y))
	)


func _face_unit_in_direction(id: int, direction: Vector2) -> void:
	if not _last_units.has(id):
		return
	_unit_headings[id] = PresentationFacing.cardinal_canvas(
		direction, String(_unit_headings.get(id, ""))
	)
	var unit: Dictionary = _last_units[id]
	var info := art.character_frame(unit)
	if not bool(info.get("directional_flip", true)):
		return
	var current := bool(
		_unit_facing_right.get(id, bool(info.get("faces_right", true)))
	)
	_unit_facing_right[id] = PresentationFacing.faces_canvas_right(
		direction, current
	)


func cell_at(screen_position: Vector2) -> Vector2i:
	if snapshot.is_empty():
		return Vector2i(-1, -1)
	var local := screen_position - origin
	var cell := Vector2i(floori(local.x / tile_size), floori(local.y / tile_size))
	if cell.x < 0 or cell.y < 0:
		return Vector2i(-1, -1)
	if cell.x >= int(snapshot.width) or cell.y >= int(snapshot.height):
		return Vector2i(-1, -1)
	return cell


func cell_is_visible(cell: Vector2i) -> bool:
	return _visibility.cell_is_visible(cell)


func outcome_cell_is_visible(cell: Vector2i) -> bool:
	return (
		Rect2i(0, 0, int(snapshot.get("width", 0)), int(snapshot.get("height", 0))).has_point(cell)
		and _visibility.visibility_at(cell.y * int(snapshot.width) + cell.x) >= 0.5
	)


func screen_position_for_cell(cell: Vector2i) -> Vector2:
	return to_global(origin + (Vector2(cell) + Vector2(0.5, 0.35)) * tile_size)


func screen_position_for_ground(cell: Vector2i) -> Vector2:
	return to_global(origin + (Vector2(cell) + Vector2(0.5, 0.5)) * tile_size)

func screen_position_for_objective_unit(id: int) -> Vector2:
	var visual := _animated_position(id, Time.get_ticks_msec())
	if not outcome_cell_is_visible(Vector2i(visual.round())): return Vector2.INF
	return to_global(origin + (visual + Vector2(0.78, 0.30)) * tile_size)

func screen_position_for_glint(cell: Vector2i) -> Vector2:
	return to_global(origin + (Vector2(cell) + Vector2(0.62, 0.60)) * tile_size)

func screen_position_for_outcome(cell: Vector2i) -> Vector2:
	return to_global(origin + (Vector2(cell) + Vector2(0.5, -0.16)) * tile_size)


func unit_at(cell: Vector2i) -> Dictionary:
	for unit: Dictionary in snapshot.get("units", []):
		if unit.get("on_board", false) and int(unit.x) == cell.x and int(unit.y) == cell.y:
			return unit
	return {}


func _process(delta: float) -> void:
	_pulse += delta
	var now := Time.get_ticks_msec()
	for index in range(_combat_effects.size() - 1, -1, -1):
		if now >= int(_combat_effects[index].end):
			_combat_effects.remove_at(index)
	var positions: Array = []
	for id: Variant in _last_units:
		var unit: Dictionary = _last_units[id].duplicate()
		var visual := _animated_position(int(id), now)
		unit["x"] = visual.x
		unit["y"] = visual.y
		positions.append(unit)
	_visibility.reveal_from_positions(positions)
	_visibility.advance(delta, _ambient_motion_enabled)
	queue_redraw()


func _draw() -> void:
	if snapshot.is_empty() or terrain.is_empty():
		return
	_fit_board()
	_draw_surrounding_colour()
	_draw_board_shadow()
	_draw_surrounding_terrain()
	_draw_terrain()
	_draw_cluster_landmarks()
	_draw_castle_landmark()
	_draw_visual_visibility()
	_draw_selected_tiles()
	_draw_ability_areas()
	_draw_movement_routes()
	_draw_units()
	_draw_combat_effects()
	_draw_cursors()


func _queue_combat_effect(
	actor_id: int, target_id: int, action: String, content_id: int, landed: bool
) -> void:
	if not _last_units.has(actor_id) or not _last_units.has(target_id):
		return
	var actor: Dictionary = _last_units[actor_id]
	var target: Dictionary = _last_units[target_id]
	var from := Vector2(float(actor.x), float(actor.y))
	var to := Vector2(float(target.x), float(target.y))
	if not outcome_cell_is_visible(Vector2i(from)) or not outcome_cell_is_visible(Vector2i(to)):
		return
	var distance := from.distance_to(to)
	var kind := "slash"
	var duration := 420
	if action == "ability":
		kind = "magic"
		duration = 520
	elif action == "item":
		kind = "aura"
		duration = 540
	elif distance > 1.1:
		kind = "projectile"
		duration = 260 + int(distance * 70.0)
	if not landed and kind in ["projectile", "magic"]:
		to += (to - from).orthogonal().normalized() * 0.42
	var start := Time.get_ticks_msec()
	_combat_effects.append({
		"kind": kind,
		"from": from,
		"to": to,
		"landed": landed,
		"content_id": content_id,
		"start": start,
		"end": start + duration,
	})


func _draw_combat_effects() -> void:
	var now := Time.get_ticks_msec()
	for effect: Dictionary in _combat_effects:
		var progress := clampf(
			float(now - int(effect.start)) /
			float(maxi(1, int(effect.end) - int(effect.start))),
			0.0, 1.0
		)
		var from := origin + (Vector2(effect.from) + Vector2(0.5, 0.5)) * tile_size
		var to := origin + (Vector2(effect.to) + Vector2(0.5, 0.5)) * tile_size
		var kind := String(effect.kind)
		var landed := bool(effect.landed)
		if kind == "magic":
			_draw_magic_effect(from, to, progress, landed)
		elif kind == "aura":
			_draw_aura_effect(to, progress)
		elif kind == "projectile":
			_draw_projectile_effect(from, to, progress, landed)
		else:
			_draw_slash_effect(from, to, progress, landed)


func _draw_slash_effect(from: Vector2, to: Vector2, progress: float, landed: bool) -> void:
	var angle := (to - from).angle()
	var colour := _effect_colour("weapon", Color("fff0b0")) if landed else Color("c5d5dc")
	colour.a = 1.0 - progress
	var sweep := lerpf(0.18, 1.55, minf(1.0, progress * 2.4))
	draw_arc(
		to, tile_size * lerpf(0.20, 0.48, progress),
		angle - sweep, angle + sweep, 18, colour,
		maxf(3.0, tile_size * 0.075)
	)
	draw_circle(to, tile_size * 0.07 * (1.0 - progress), colour)


func _draw_projectile_effect(from: Vector2, to: Vector2, progress: float, landed: bool) -> void:
	var tangent := to - from - Vector2(0, cos(progress * PI) * PI * tile_size * 0.55)
	var direction := tangent.normalized()
	var at := from.lerp(to, progress)
	at.y -= sin(progress * PI) * tile_size * 0.55
	var colour := _effect_colour("projectile", Color("ffca63")) if landed else Color("b7cbd3")
	colour.a = 1.0 - maxf(0.0, progress - 0.72) / 0.28
	draw_line(
		at - direction * tile_size * 0.30, at + direction * tile_size * 0.10,
		colour, maxf(3.0, tile_size * 0.075), true
	)
	draw_circle(at, maxf(3.0, tile_size * 0.065), colour)


func _draw_magic_effect(from: Vector2, to: Vector2, progress: float, landed: bool) -> void:
	var at := from.lerp(to, progress)
	at.y -= sin(progress * PI) * tile_size * 0.72
	var colour := _effect_colour("magic", Color("b58cff")) if landed else Color("9cb9c8")
	colour.a = 1.0 - maxf(0.0, progress - 0.78) / 0.22
	draw_arc(from, tile_size * (0.22 + progress * 0.16), 0, TAU, 20, colour, maxf(2.0, tile_size * 0.045))
	draw_circle(at, tile_size * (0.08 + sin(progress * PI) * 0.08), colour)
	draw_arc(to, tile_size * lerpf(0.12, 0.48, progress), 0, TAU, 24, colour, maxf(2.0, tile_size * 0.055))


func _draw_aura_effect(at: Vector2, progress: float) -> void:
	var colour := _effect_colour("restore", Color("75e7a0"))
	colour.a = 1.0 - progress
	draw_arc(at, tile_size * lerpf(0.18, 0.55, progress), 0, TAU, 24, colour, maxf(2.0, tile_size * 0.055))
	draw_line(at + Vector2(0, -tile_size * 0.35), at + Vector2(0, tile_size * 0.35), colour, maxf(3.0, tile_size * 0.07))
	draw_line(at + Vector2(-tile_size * 0.35, 0), at + Vector2(tile_size * 0.35, 0), colour, maxf(3.0, tile_size * 0.07))


func _effect_colour(key: String, fallback: Color) -> Color:
	var values: Dictionary = profile_config.get("effects", {})
	var encoded := String(values.get(key, ""))
	return Color(encoded) if not encoded.is_empty() and Color.html_is_valid(encoded) else fallback


func _fit_board() -> void:
	var viewport := get_viewport_rect().size
	var board_area := Vector2(viewport.x - 32.0, viewport.y - 32.0)
	tile_size = floorf(minf(
		board_area.x / maxf(1.0, float(snapshot.width)),
		board_area.y / maxf(1.0, float(snapshot.height))
	))
	tile_size = clampf(tile_size, 32.0, 82.0) * _mobile_zoom
	var dimensions := Vector2(snapshot.width, snapshot.height) * tile_size
	origin = Vector2(
		16.0 + maxf(0.0, (board_area.x - dimensions.x) * 0.5),
		16.0 + maxf(0.0, (board_area.y - dimensions.y) * 0.5)
	)

	var travel := Vector2(maxf(0, (dimensions.x - board_area.x) * 0.5), maxf(0, (dimensions.y - board_area.y) * 0.5))
	_mobile_pan = _mobile_pan.clamp(-travel, travel)
	if dimensions.x > board_area.x or dimensions.y > board_area.y or _mobile_view_active:
		origin += (board_area - dimensions).min(Vector2.ZERO) * 0.5 + _mobile_pan


func pan_view(delta: Vector2) -> void:
	if snapshot.is_empty():
		return
	_mobile_view_active = true
	_mobile_pan += delta
	_fit_board()
	queue_redraw()


func zoom_view(factor: float) -> void:
	if snapshot.is_empty() or factor <= 0:
		return
	_mobile_view_active = true
	_mobile_zoom = clampf(_mobile_zoom * factor, 0.5, 2.0)
	_fit_board()
	queue_redraw()


func _draw_board_shadow() -> void:
	var depth := _surrounding_depth()
	var size := Vector2(
		int(snapshot.width) + depth * 2,
		int(snapshot.height) + depth * 2
	) * tile_size
	var at := origin - Vector2(depth, depth) * tile_size
	draw_style_box(
		_panel_style(Color(0.01, 0.015, 0.025, 0.72), 18),
		Rect2(at - Vector2(18, 18), size + Vector2(36, 36))
	)


func _draw_surrounding_colour() -> void:
	var mode := String(surroundings.get("mode", "none"))
	if mode != "solid":
		return
	var encoded := int(surroundings.get("colour", 0))
	var colour := Color8(
		(encoded >> 16) & 255, (encoded >> 8) & 255, encoded & 255
	)
	draw_rect(Rect2(Vector2.ZERO, get_viewport_rect().size), colour, true)


func _draw_surrounding_terrain() -> void:
	var depth := _surrounding_depth()
	if depth == 0:
		return
	var width := int(snapshot.width)
	var height := int(snapshot.height)
	var ring_index := 0
	for y in range(-depth, height + depth):
		for x in range(-depth, width + depth):
			if x >= 0 and y >= 0 and x < width and y < height:
				continue
			_draw_terrain_cell(x, y, _surrounding_kind(x, y, ring_index), 255)
			ring_index += 1


func _draw_terrain() -> void:
	var width := int(snapshot.width)
	var height := int(snapshot.height)
	for y in height:
		for x in width:
			var at := y * width + x
			if _visibility.is_unseen(at):
				continue
			var kind := int(terrain[at]) if at < terrain.size() else 9
			if kind == 255:
				kind = 9
			var mask := _neighbour_mask(x, y, kind, width, height)
			_draw_terrain_cell(x, y, kind, mask)


func _draw_visual_visibility() -> void:
	var width := int(snapshot.get("width", 0))
	for index: int in _visibility.hidden_cells():
		var alpha := 0.82 * (1.0 - _visibility.visibility_at(index))
		if alpha <= 0.001:
			continue
		var x := index % width
		var y := index / width
		var tile := Rect2(origin + Vector2(x, y) * tile_size, Vector2.ONE * tile_size)
		if _visibility.uses_native_sight():
			var opacity := 1.0 - _visibility.visibility_at(index)
			draw_rect(tile, Color(Color("182130"), opacity))
			continue
		if not _keep_bounds.has_area() and index < terrain_features.size() and terrain_features[index] in ["castle_floor", "castle_dais"]:
			var opacity := 1.0 - _visibility.visibility_at(index)
			draw_rect(tile, Color(Color("525663"), opacity))
			for course in 3:
				var top := tile.position + Vector2(0, course * tile_size / 3.0)
				var seam := top + Vector2(tile_size * (0.25 if (course + y) % 2 == 0 else 0.75), 0)
				draw_line(top, top + Vector2(tile_size, 0), Color(Color("a19e94"), opacity), maxf(1, tile_size * 0.035))
				draw_line(seam, seam + Vector2(0, tile_size / 3.0), Color(Color("333a47"), opacity), maxf(1, tile_size * 0.025))
		else:
			draw_rect(tile, Color(0.025, 0.045, 0.065, alpha), true)


func _configure_visual_visibility() -> void:
	_visibility.configure(
		visual_visibility, terrain_features,
		int(snapshot.get("width", 0)), int(snapshot.get("height", 0)), _keep_bounds.has_area(),
		snapshot.get("player_sight", [])
	)


func visibility_presentation_state() -> Dictionary:
	return _visibility.presentation_state()


func _draw_cluster_landmarks() -> void:
	var width := int(snapshot.width)
	var height := int(snapshot.height)
	var occupied: Dictionary = {}
	for y in range(maxi(0, height - 1)):
		for x in range(maxi(0, width - 1)):
			var cells := [
				Vector2i(x, y), Vector2i(x + 1, y),
				Vector2i(x, y + 1), Vector2i(x + 1, y + 1),
			]
			var complete := true
			var anchor_index := y * width + x
			var landmark_kind := (
				str(terrain_features[anchor_index])
				if anchor_index < terrain_features.size() else ""
			)
			if (
				landmark_kind not in ["village_house", "ancient_grove"]
				and not SceneryStyle.is_cutout_landmark(landmark_kind)
			):
				continue
			for cell: Vector2i in cells:
				var index := cell.y * width + cell.x
				if (
					occupied.has(cell) or index >= terrain_features.size()
					or int(terrain[index]) != 3
					or str(terrain_features[index]) != landmark_kind
				):
					complete = false
					break
			if not complete:
				continue
			for cell: Vector2i in cells:
				occupied[cell] = true
			var bounds := Rect2(
				origin + Vector2(x, y) * tile_size,
				Vector2(tile_size * 2.0, tile_size * 2.0)
			).grow(-tile_size * 0.08)
			if SceneryStyle.is_cutout_landmark(landmark_kind):
				var entry := SceneryStyle.landmark_entry(landmark_kind)
				var tex: Texture2D = art.texture("res://" + str(entry.get("drawing", "")))
				if tex != null:
					draw_texture_rect(tex, bounds, false)
					continue
			if landmark_kind == "ancient_grove":
				var trunk := bounds.get_center() + Vector2(0, tile_size * 0.18)
				draw_rect(Rect2(trunk - Vector2(tile_size * 0.15, tile_size * 0.55), Vector2(tile_size * 0.30, tile_size * 0.90)), Color("654733"), true)
				draw_circle(bounds.get_center() + Vector2(0, -tile_size * 0.22), tile_size * 0.72, Color("28583c"))
				draw_circle(bounds.get_center() + Vector2(-tile_size * 0.35, -tile_size * 0.08), tile_size * 0.46, Color("3f8151"))
				draw_circle(bounds.get_center() + Vector2(tile_size * 0.38, -tile_size * 0.04), tile_size * 0.42, Color("5a9b5d"))
			else:
				draw_rect(bounds.grow(-tile_size * 0.16), Color("d6bd8e"), true)
				var roof := PackedVector2Array([
					bounds.position + Vector2(tile_size * 0.08, tile_size * 0.64),
					bounds.position + Vector2(tile_size, tile_size * 0.08),
					bounds.position + Vector2(tile_size * 1.92, tile_size * 0.64),
					bounds.position + Vector2(tile_size * 1.70, tile_size),
					bounds.position + Vector2(tile_size * 0.30, tile_size),
				])
				draw_colored_polygon(roof, Color("7f342d"))
				draw_rect(Rect2(bounds.get_center() + Vector2(tile_size * 0.26, tile_size * 0.12), Vector2(tile_size * 0.34, tile_size * 0.58)), Color("251c1a"), true)


func _draw_castle_landmark() -> void:
	if not _keep_bounds.has_area():
		return
	var bounds := Rect2(origin + Vector2(_keep_bounds.position) * tile_size,
		Vector2(_keep_bounds.size) * tile_size).grow(-tile_size * 0.06)
	# The 2D fallback keeps the same authored footprint visibly connected. The
	# 3D player supplies the full exterior-to-interior cutaway transition.
	draw_rect(bounds, Color("61584c"), true)
	draw_rect(bounds.grow(-tile_size * 0.16), Color("a59a84"), true)
	var door_height := tile_size * 1.75
	draw_rect(Rect2(
		Vector2(bounds.position.x, bounds.get_center().y - door_height * 0.5),
		Vector2(tile_size * 0.34, door_height)
	), Color("422c22"), true)
	var chamber := Rect2(
		bounds.position + Vector2(tile_size * 1.05, tile_size * 1.0),
		bounds.size - Vector2(tile_size * 2.0, tile_size * 2.0)
	)
	draw_rect(chamber, Color("81766a"), true)
	for column_x in [chamber.position.x + tile_size * 0.45, chamber.end.x - tile_size * 0.45]:
		draw_circle(Vector2(column_x, chamber.position.y + tile_size * 0.45), tile_size * 0.16, Color("c4b69a"))


func _draw_terrain_cell(x: int, y: int, kind: int, mask: int) -> void:
	var variant := art.terrain_variant(mask)
	var source := Rect2(
		float(variant % BLOB_COLUMNS) * TILE_SOURCE,
		float(variant / BLOB_COLUMNS) * TILE_SOURCE,
		TILE_SOURCE, TILE_SOURCE
	)
	var destination := Rect2(
		origin + Vector2(x, y) * tile_size,
		Vector2(tile_size, tile_size)
	)
	draw_texture_rect_region(art.terrain_texture(kind, theme), destination, source)
	var index := y * int(snapshot.width) + x
	if not _keep_bounds.has_area() and x >= 0 and y >= 0 and x < int(snapshot.width) and y < int(snapshot.height) and index < terrain_features.size():
		match terrain_features[index]:
			"castle_wall":
				draw_rect(destination, Color("544d48"))
				draw_rect(destination.grow(-tile_size * 0.10), Color("968775"))
				draw_line(destination.position, Vector2(destination.end.x, destination.position.y),
					Color("c6b7a3"), maxf(1, tile_size * 0.06))
			"castle_door":
				draw_rect(destination.grow(-tile_size * 0.08), Color("655342"))
				for plank in [0.25, 0.5, 0.75]:
					var top := destination.position + Vector2(float(plank) * tile_size, tile_size * 0.08)
					draw_line(top, top + Vector2(0, tile_size * 0.84), Color("403730"), 1)
			"castle_floor", "castle_dais":
				draw_rect(destination, Color("746d67"))
				draw_rect(destination.grow(-tile_size * 0.035), Color("9c9385"))
				if terrain_features[index] == "castle_dais":
					draw_rect(destination.grow(-tile_size * 0.13), Color("805044"))
	# A restrained bevel gives the 32px source art depth at PC display size.
	draw_line(
		destination.position,
		destination.position + Vector2(tile_size, 0),
		Color(1, 1, 1, 0.035), 1.0
	)
	draw_line(
		destination.end,
		destination.position + Vector2(tile_size, 0),
		Color(0, 0, 0, 0.09), 1.0
	)


func _surrounding_depth() -> int:
	var mode := String(surroundings.get("mode", "none"))
	if mode not in ["automatic", "continue", "manual", "fill", "blend"]:
		return 0
	return clampi(int(surroundings.get("depth", 0)), 0, 8)


func _surrounding_kind(x: int, y: int, ring_index: int) -> int:
	if String(surroundings.get("mode", "none")) in ["manual", "fill", "blend"]:
		var outside: Array = surroundings.get("terrain", [])
		if ring_index < outside.size():
			var authored := int(outside[ring_index])
			return 9 if authored == 255 else authored
	var width := int(snapshot.width)
	var height := int(snapshot.height)
	var nearest_x := clampi(x, 0, width - 1)
	var nearest_y := clampi(y, 0, height - 1)
	var index := nearest_y * width + nearest_x
	var edge_kind := int(terrain[index]) if index < terrain.size() else 9
	# Continue the authored edge without making it part of the board. A road can
	# leave the frame and a shore can keep flowing, but neither accepts input.
	return 9 if edge_kind == 255 else edge_kind


func _neighbour_mask(x: int, y: int, kind: int, width: int, height: int) -> int:
	var mask := 0
	var samples := [
		Vector3i(0, -1, 1), Vector3i(1, -1, 2), Vector3i(1, 0, 4),
		Vector3i(1, 1, 8), Vector3i(0, 1, 16), Vector3i(-1, 1, 32),
		Vector3i(-1, 0, 64), Vector3i(-1, -1, 128)
	]
	for sample: Vector3i in samples:
		var nx := x + sample.x
		var ny := y + sample.y
		if nx < 0 or ny < 0 or nx >= width or ny >= height:
			continue
		var index := ny * width + nx
		var neighbour := int(terrain[index])
		if _visibility.uses_native_sight() and neighbour == 255:
			neighbour = kind if _visibility.is_unseen(index) else 9
		if neighbour == kind:
			mask |= sample.z
	return mask


func _draw_selected_tiles() -> void:
	for cell: Vector2i in _threat_cells:
		var area := Rect2(origin + Vector2(cell) * tile_size, Vector2.ONE * tile_size)
		var focused: bool = _threat_cells[cell]
		draw_rect(area, Color(0.96, 0.36, 0.33, 0.30 if focused else 0.16), true)
		_draw_tile_border(area, cell, _threat_cells, Color("f97763"), 2.0 if focused else 1.0)
	for seat in min(2, selected_units.size()):
		var style := highlight_styles[seat]
		var glyph := style in ["attack", "ability", "restore", "talk"]
		var tint: Color = {"attack": ATTACK_TINT, "ability": Color(0.75, 0.53, 1.0, 0.34),
			"restore": Color(0.46, 0.94, 0.63, 0.30), "talk": Color(0.87, 0.76, 0.42, 0.30)}.get(
			style, Color(CURSOR_COLOURS[seat], 0.20))
		var covered := {}
		for tile: Dictionary in highlight_tiles[seat]:
			covered[Vector2i(tile.x, tile.y)] = true
		for tile: Dictionary in highlight_tiles[seat]:
			var cell := Vector2i(tile.x, tile.y)
			var highlighted := Rect2(origin + Vector2(cell) * tile_size, Vector2.ONE * tile_size)
			draw_rect(highlighted, tint, true)
			var ink := Color(tint, 0.90)
			if glyph:
				_draw_target_glyph(highlighted.get_center(), style, ink)
				continue
			_draw_tile_border(highlighted, cell, covered, ink, 2.5)
		var id := selected_units[seat]
		if id == 0 or not _last_units.has(id):
			continue
		var unit: Dictionary = _last_units[id]
		var rect := Rect2(
			origin + Vector2(unit.x, unit.y) * tile_size,
			Vector2(tile_size, tile_size)
		)
		draw_rect(rect.grow(-3), tint, true)
		draw_rect(rect.grow(-3), CURSOR_COLOURS[seat], false, 3.0)


func _draw_tile_border(area: Rect2, cell: Vector2i, covered: Dictionary, colour: Color, width: float) -> void:
	var corners := [area.position, Vector2(area.end.x, area.position.y),
		area.end, Vector2(area.position.x, area.end.y)]
	var neighbours := [Vector2i.UP, Vector2i.RIGHT, Vector2i.DOWN, Vector2i.LEFT]
	for index in neighbours.size():
		if not covered.has(cell + neighbours[index]):
			draw_line(corners[index], corners[(index + 1) % 4], colour, width)


func _draw_ability_areas() -> void:
	for seat in _ability_areas.size():
		var covered := {}
		for tile: Dictionary in _ability_areas[seat]:
			covered[Vector2i(tile.x, tile.y)] = true
		for cell: Vector2i in covered:
			var rect := Rect2(origin + Vector2(cell) * tile_size, Vector2.ONE * tile_size)
			draw_rect(rect, Color("#cd9bff30"))
			_draw_tile_border(rect, cell, covered, Color("#dfbdff"), 2.0)


func _draw_movement_routes() -> void:
	for seat in _movement_routes.size():
		var cells: Array = _movement_routes[seat]
		if cells.size() < 2:
			continue
		var points := PackedVector2Array()
		for cell: Vector2i in cells:
			points.append(origin + (Vector2(cell) + Vector2(0.5, 0.5)) * tile_size)
		var tip := points[points.size() - 1]
		var heading := (tip - points[points.size() - 2]).normalized()
		var base := tip - heading * tile_size * 0.22
		var wing := heading.orthogonal() * tile_size * 0.12
		points[points.size() - 1] = base
		draw_polyline(points, Color("121f29"), maxf(4.0, tile_size * 0.12), true)
		draw_polyline(points, CURSOR_COLOURS[seat], maxf(2.0, tile_size * 0.06), true)
		draw_colored_polygon(PackedVector2Array([tip, base + wing, base - wing]), CURSOR_COLOURS[seat])
		for index in range(1, cells.size()):
			if not _threat_cells.has(cells[index]): continue
			var from := origin + (Vector2(cells[index - 1]) + Vector2(0.5, 0.5)) * tile_size
			var travel := Vector2(cells[index] - cells[index - 1])
			var side := travel.orthogonal() * tile_size
			for fraction: float in [0.57, 0.72]:
				var at := from + travel * (tile_size * fraction)
				draw_line(at - side * 0.13, at + side * 0.13, Color("271922"), maxf(3, tile_size * 0.065), true)
				draw_line(at - side * 0.105, at + side * 0.105, Color("ffe99a"), maxf(1, tile_size * 0.039), true)


func _draw_target_glyph(at: Vector2, style: String, tint: Color) -> void:
	var half := tile_size * 0.19
	if style == "restore":
		draw_line(at - Vector2(half, 0), at + Vector2(half, 0), tint, 3.5)
		draw_line(at - Vector2(0, half), at + Vector2(0, half), tint, 3.5)
	elif style == "ability":
		var diamond := PackedVector2Array([at - Vector2(0, half), at + Vector2(half, 0),
			at + Vector2(0, half), at - Vector2(half, 0), at - Vector2(0, half)])
		draw_polyline(diamond, tint.lightened(0.25), 3.0, true)
	elif style == "talk":
		draw_arc(at - Vector2(0, half * 0.14), half, 0.0, TAU, 20, tint, 2.8, true)
		draw_line(at + Vector2(0, half * 0.74), at + Vector2(-half * 0.47, half * 1.18), tint, 2.8)
	else:
		for side in [-1.0, 1.0]:
			var point := at + Vector2(side * half * 0.55, 0)
			draw_line(at + Vector2(side * half * 1.5, -half), point, tint, 3.0)
			draw_line(at + Vector2(side * half * 1.5, half), point, tint, 3.0)


func _draw_units() -> void:
	var now := Time.get_ticks_msec()
	var sorted_units: Array = snapshot.get("units", []).duplicate()
	sorted_units.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		var ay := int(a.get("y", 0))
		var by := int(b.get("y", 0))
		if ay != by:
			return ay < by
		return int(a.get("x", 0)) < int(b.get("x", 0))
	)
	for unit: Dictionary in sorted_units:
		var id := int(unit.id)
		var on_board := bool(unit.get("on_board", false))
		var state := _unit_animation_state(id, now)
		if not on_board and state != "defeat":
			continue
		var board_position := _animated_position(id, now)
		var unit_cell := roundi(board_position.y) * int(snapshot.width) + roundi(board_position.x)
		if _visibility.visibility_at(unit_cell) < 0.5:
			continue
		var centre := origin + (board_position + Vector2(0.5, 0.5)) * tile_size
		var elapsed := _unit_animation_elapsed(id, state, now)
		if state == "idle" and not _ambient_motion_enabled:
			elapsed = 0.0
		var animation_config: Dictionary = profile_config.get("animation", {})
		var gait := Locomotion.pose(
			float(_unit_stride_distances.get(id, 0.0)), animation_config
		)
		var bob := 0.0
		if state == "move":
			bob = float(gait.bob) * tile_size
		elif _ambient_motion_enabled:
			bob = sin(_pulse * 3.0 + float(id % 11)) * tile_size * 0.025
		var frame_info := art.character_frame(
			unit, state, elapsed, String(_unit_headings.get(id, ""))
		)
		var cell_size: Vector2i = frame_info.cell_size
		var flip_h := _character_flip_h(id, frame_info)
		var pivot := PresentationFacing.pivot_for_flip(
			Vector2(frame_info.pivot), flip_h
		)
		var scale := minf(
			tile_size * 0.88 / maxf(1.0, float(cell_size.x)),
			tile_size * 0.88 / maxf(1.0, float(cell_size.y))
		)
		var sprite_dimensions := Vector2(cell_size) * scale * GraphicsProfiles.MAP_FIGURE_SCALE
		var sprite_size := maxf(sprite_dimensions.x, sprite_dimensions.y)
		if on_board and int(unit.get("archetype", -1)) == 5:
			# Keep the faction colour on the character itself. A gold command ring
			# makes leaders immediately findable without making them look like a
			# third team.
			draw_arc(
				centre + Vector2(0, tile_size * 0.28), tile_size * 0.31,
				0.0, TAU, 32, Color("f4cc62"), maxf(2.0, tile_size * 0.045), true
			)
			var pennant := PackedVector2Array([
				centre + Vector2(-tile_size * 0.10, -tile_size * 0.42),
				centre + Vector2(tile_size * 0.10, -tile_size * 0.42),
				centre + Vector2(0, -tile_size * 0.27),
			])
			draw_colored_polygon(pennant, Color("f4cc62"))
		# Soft layered shadows make units sit on the board without changing art.
		draw_circle(centre + Vector2(0, tile_size * 0.31), tile_size * 0.27, Color(0.01, 0.02, 0.025, 0.24))
		draw_circle(centre + Vector2(0, tile_size * 0.30), tile_size * 0.18, Color(0.01, 0.02, 0.025, 0.32))
		var ground := centre + Vector2(0, tile_size * 0.34 - bob)
		var destination := Rect2(ground - pivot * sprite_dimensions, sprite_dimensions)
		var frame := int(frame_info.frame)
		var columns := int(frame_info.columns)
		var source := Rect2(
			float(frame % columns) * float(cell_size.x),
			float(frame / columns) * float(cell_size.y),
			float(cell_size.x), float(cell_size.y)
		)
		_draw_character_frame(
			art.character_frame_texture(frame_info), destination, source, flip_h,
			float(gait.sway) if state == "move" else 0.0
		)
		if now < int(_event_flash_until.get(id, 0)):
			var flash: Color = _event_flash_colours.get(id, Color.WHITE)
			flash.a = 0.62 + sin(_pulse * 22.0) * 0.20 if _ambient_motion_enabled else 0.62
			draw_rect(destination.grow(-4), flash, false, maxf(2.0, tile_size * 0.05))
		if on_board:
			if unit.get("has_acted", false):
				draw_circle(centre, tile_size * 0.39, Color(0.02, 0.03, 0.04, 0.38))
			_draw_health(unit, centre, sprite_size)


func _character_flip_h(id: int, frame_info: Dictionary) -> bool:
	if not bool(frame_info.get("directional_flip", true)):
		return false
	var native_right := bool(frame_info.get("faces_right", true))
	var faces_right := bool(_unit_facing_right.get(id, native_right))
	return native_right != faces_right


func _draw_character_frame(
	texture: Texture2D, destination: Rect2, source: Rect2, flip_h: bool,
	rotation := 0.0
) -> void:
	if not flip_h and is_zero_approx(rotation):
		draw_texture_rect_region(texture, destination, source)
		return
	var centre := destination.get_center()
	draw_set_transform(
		centre, rotation, Vector2(-1.0, 1.0) if flip_h else Vector2.ONE
	)
	draw_texture_rect_region(
		texture, Rect2(destination.size * -0.5, destination.size), source
	)
	draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE)


func _set_unit_animation(id: int, state: String, duration_msec: int) -> void:
	if id == 0:
		return
	var now := Time.get_ticks_msec()
	_unit_animation_states[id] = state
	_unit_animation_started[id] = now
	_unit_animation_until[id] = now + duration_msec


func _unit_animation_state(id: int, now_msec: int) -> String:
	if now_msec < int(_unit_animation_until.get(id, 0)):
		return String(_unit_animation_states.get(id, "idle"))
	if _motion_states.has(id):
		return "move"
	return "idle"


func _unit_animation_elapsed(id: int, state: String, now_msec: int) -> float:
	var started := 0
	if now_msec < int(_unit_animation_until.get(id, 0)):
		started = int(_unit_animation_started.get(id, now_msec))
	elif state == "move":
		var animation_config: Dictionary = profile_config.get("animation", {})
		return float(Locomotion.pose(
			float(_unit_stride_distances.get(id, 0.0)), animation_config
		).animation_time)
	return float(maxi(0, now_msec - started)) / 1000.0


func _draw_health(unit: Dictionary, centre: Vector2, sprite_size: float) -> void:
	var ratio := clampf(float(unit.health) / maxf(1.0, float(unit.maximum_health)), 0.0, 1.0)
	var size := Vector2(sprite_size * 0.72, maxf(4.0, tile_size * 0.07))
	var at := centre + Vector2(-size.x * 0.5, tile_size * 0.38)
	var owner_colour := Color("ff5267")
	if String(unit.get("side", "")) == "first":
		owner_colour = Color("69d9ff") if int(unit.get("player", 1)) == 1 else Color("ffca63")
	var spent := bool(unit.get("has_acted", false))
	var edge := owner_colour.darkened(0.4) if spent else owner_colour
	var pip := maxf(2, size.y * 0.48)
	var badge := at + Vector2(-pip * 2.6 - 2, size.y * 0.5)
	draw_rect(Rect2(badge - Vector2(2 * pip, size.y * 0.5 + 3), Vector2(4 * pip + 2, size.y + 6)), Color("101820"))
	if unit.get("side") == "first":
		var n := clampi(int(unit.get("player", 1)), 1, 2)
		for index in n:
			var x := (float(index) - (n - 1) * 0.5) * pip * 1.8
			draw_rect(Rect2(badge + Vector2(x - pip * 0.5, -pip), Vector2(pip, 2 * pip)), edge)
	else:
		draw_colored_polygon(PackedVector2Array([badge + Vector2(0, -1.3 * pip),
			badge + Vector2(1.5 * pip, pip), badge + Vector2(-1.5 * pip, pip)]), edge)
	if spent:
		draw_line(badge + Vector2(-1.6, 0) * pip, badge + Vector2(1.6, 0) * pip, Color("e3ded1"), 1.5)
	draw_rect(Rect2(at - Vector2(3, 3), size + Vector2(6, 6)), edge, true)
	draw_rect(Rect2(at - Vector2(1, 1), size + Vector2(2, 2)), Color(0.01, 0.015, 0.025, 0.92), true)
	var trail := _health_trails.shown(int(unit.id), Time.get_ticks_msec()) / maxf(float(unit.maximum_health), 1.0)
	if trail > ratio:
		draw_rect(Rect2(at, Vector2(size.x * trail, size.y)), Color("ffe2aa"), true)
	draw_rect(Rect2(at, Vector2(size.x * ratio, size.y)), edge, true)
	if _attack_forecast.has(int(unit.id)):
		var after := clampf(float(_attack_forecast[int(unit.id)]) / maxf(float(unit.maximum_health), 1.0), 0.0, 1.0)
		if is_equal_approx(after, ratio):
			return
		var start := floori(size.x * minf(ratio, after))
		var end := ceili(size.x * maxf(ratio, after))
		var light := Color("94f5b3") if after > ratio else Color("ffe2aa")
		var dark := Color("265a40") if after > ratio else Color("552e37")
		for index in range(start, end):
			draw_line(at + Vector2(index, 0), at + Vector2(index, size.y),
				light if (index - start) % 4 < 2 else dark)


func _draw_cursors() -> void:
	for seat in min(2, seats.size()):
		var value: Dictionary = seats[seat]
		if not value.get("active", false):
			continue
		var cursor: Vector2i = value.get("cursor", Vector2i.ZERO)
		var rect := Rect2(
			origin + Vector2(cursor) * tile_size,
			Vector2(tile_size, tile_size)
		).grow(-4)
		if seat == 1 and seats[0].get("active", false) and Vector2i(seats[0].get("cursor", Vector2i(-1, -1))) == cursor:
			rect = rect.grow(-maxf(4, tile_size * 0.095))
		var wave := 0.72 + sin(_pulse * 6.0 + seat) * 0.22 if _ambient_motion_enabled else 0.9
		var colour: Color = CURSOR_COLOURS[seat]
		colour.a = wave
		draw_rect(rect, colour, false, maxf(3.0, tile_size * 0.055))
		_draw_cursor_dot(rect, seat)


func _draw_cursor_dot(rect: Rect2, seat: int) -> void:
	var inset := clampf(tile_size * 0.13, 6.0, 10.0)
	var centre := rect.position + Vector2(inset, inset)
	if seat == 1:
		centre.x = rect.end.x - inset
	var radius := clampf(tile_size * 0.05, 2.5, 4.0)
	for pip in seat + 1:
		var at := centre - Vector2(pip * radius * 2.7, 0)
		draw_circle(at, radius + 1.5, Color("07131d"))
		draw_circle(at, radius, CURSOR_COLOURS[seat])


var _panel_style_cache: Dictionary = {}

func _panel_style(colour: Color, radius: int) -> StyleBoxFlat:
	var key := "%s|%d" % [colour.to_html(true), radius]
	if _panel_style_cache.has(key):
		return _panel_style_cache[key]
	var style := StyleBoxFlat.new()
	style.bg_color = colour
	style.corner_radius_top_left = radius
	style.corner_radius_top_right = radius
	style.corner_radius_bottom_left = radius
	style.corner_radius_bottom_right = radius
	_panel_style_cache[key] = style
	return style

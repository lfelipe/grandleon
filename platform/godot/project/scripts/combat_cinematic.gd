# SPDX-License-Identifier: MIT
class_name GrandleonCombatCinematic
extends Control

const ArtLibrary = preload("res://scripts/art_library.gd")
const BackdropMotes = preload("res://scripts/backdrop_motes.gd")
const BackdropPackResolver = preload("res://scripts/conversation_backdrop_resolver.gd")
const MobileLayout = preload("res://scripts/mobile_layout.gd")
const HIT_STOP_SECONDS := 0.07
const TERRAIN_COLOURS := [
	Color("287da3"), Color("a8845b"), Color("3f8151"), Color("75838a"),
	Color("b89a62"), Color("d6e4e6"), Color("486f5b"), Color("789568"),
	Color("85877f"), Color("68a45f"), Color("8da85f"), Color("5b9561"),
	Color("8f9187"),
]
const PHASE_IDLE := "idle"
const PHASE_ENTERING := "entering"
const PHASE_PLAYING := "playing"
const PHASE_EXITING := "exiting"
const FULL_ENTER_SECONDS := 1.10
const FULL_EXIT_SECONDS := 0.95
const REDUCED_ENTER_SECONDS := 0.34
const REDUCED_EXIT_SECONDS := 0.30
const QUEUED_ENTER_SECONDS := 0.55
const QUEUED_EXIT_SECONDS := 0.42
const DEFAULT_COPY := {
	"player.cinematic.attack": "ATTACK",
	"player.cinematic.counterattack": "COUNTERATTACK",
	"player.cinematic.ability": "ABILITY",
	"player.cinematic.restore": "RESTORE",
	"player.cinematic.damage": "−{amount}",
	"player.cinematic.restored": "+{amount}  RESTORED",
	"player.cinematic.defeated": "DEFEATED",
	"player.cinematic.held_on": "HELD ON",
	"player.cinematic.item_found": "ITEM FOUND",
	"player.cinematic.miss": "MISS",
	"player.cinematic.fast_forward": "FAST-FORWARDING  ·  RELEASE {confirm} FOR NORMAL SPEED  ·  {cancel} SKIPS",
	"player.cinematic.controls": "HOLD {confirm} TO FAST-FORWARD  ·  {cancel} SKIPS",
}

signal exchange_finished
signal queue_drained
signal combat_sound(beat: Dictionary, action: String, content_id: int, impact: bool)

var art = ArtLibrary.new()
var backdrop_resolver = BackdropPackResolver.new()
var motion_mode := "full"
var text_scale := 1.0
var capture_hud_mode := false
var _translate: Callable
var _control_labels := {"confirm": "CONFIRM", "cancel": "CANCEL"}
var _queue: Array[Dictionary] = []
var _current: Dictionary = {}
var _terrain: Array = []
var _theme := 0
var _beat_index := 0
var _elapsed := 0.0
var _backdrop_elapsed := 0.0
var _sound_launched := false
var _sound_impacted := false
var _fast_forward := false
var _playback_paused := false
var _phase := PHASE_IDLE
var _transition_elapsed := 0.0
var _focus_points: Array[Vector2] = []
var _stage_left_unit: Dictionary = {}
var _stage_right_unit: Dictionary = {}
var _board_camera_host: Node
var _board_camera_engaged := false
var _queued_handoff := false
var _capture_backdrop_layers: Array[Texture2D] = []
var _capture_backdrop_variant := ""
var _capture_floor_strip_top := 0.66
var _backdrop_selection: Dictionary = {}
var _capture_backdrop_forced := false
var _headline: Label
var _result: Label
var _actor_name: Label
var _target_name: Label
var _hint: Label
var battle_speed := 1.0
var _hit_hold_remaining := 0.0
var _mobile_skip: Button


func _ready() -> void:
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	visible = false
	_create_labels()
	set_process(true)


func configure(
	profile: Dictionary, new_text_scale: float, new_motion_mode: String,
	new_translate := Callable(),
	new_control_labels: Dictionary = {}
) -> void:
	art.configure_profile(profile)
	text_scale = clampf(new_text_scale, 1.0, 1.20)
	motion_mode = new_motion_mode if new_motion_mode in ["full", "reduced"] else "full"
	_translate = new_translate
	_control_labels = {
		"confirm": String(new_control_labels.get("confirm", "CONFIRM")),
		"cancel": String(new_control_labels.get("cancel", "CANCEL")),
	}
	_update_font_sizes()
	_update_labels()


func set_text_scale(value: float) -> void:
	text_scale = clampf(value, 1.0, 1.20)
	_update_font_sizes()
	_update_labels()


func set_capture_hud_mode(value: bool) -> void:
	capture_hud_mode = value
	_apply_capture_hud_visibility()
	queue_redraw()


func capture_hud_state() -> Dictionary:
	return {
		"enabled": capture_hud_mode,
		"headline_visible": _headline.visible if _headline != null else false,
		"actor_name_visible": _actor_name.visible if _actor_name != null else false,
		"target_name_visible": _target_name.visible if _target_name != null else false,
		"hint_visible": _hint.visible if _hint != null else false,
		"damage_visible": _result.visible if _result != null else false,
	}


func set_capture_backdrop(
	layer_paths: Array, variant_id: String, floor_strip_top: float
) -> bool:
	_capture_backdrop_forced = true
	return _apply_backdrop_selection({
		"mode": "layers",
		"source": "capture",
		"pack_id": "capture",
		"variant_id": variant_id,
		"layer_paths": layer_paths.duplicate(),
		"floor_strip_top": floor_strip_top,
	})


func capture_backdrop_state() -> Dictionary:
	return {
		"variant": _capture_backdrop_variant,
		"layer_count": _capture_backdrop_layers.size(),
		"floor_strip_top": _capture_floor_strip_top,
		"source": String(_backdrop_selection.get("source", "fallback")),
		"pack_id": String(_backdrop_selection.get("pack_id", "")),
		"forced": _capture_backdrop_forced,
	}


func enqueue(
	plan: Dictionary, terrain: Array, theme: int, focus_points: Array = [],
	terrain_features: Array = [], route_identity: Dictionary = {}
) -> bool:
	if not bool(plan.get("valid", false)) or plan.get("beats", []).is_empty():
		return false
	_queue.append({
		"plan": plan.duplicate(true),
		"terrain": terrain.duplicate(),
		"theme": theme,
		"focus_points": focus_points.duplicate(),
		"backdrop": _resolve_backdrop(
			plan, terrain, terrain_features, route_identity
		),
	})
	if _current.is_empty():
		_start_next()
	return true


func is_active() -> bool:
	return not _current.is_empty()


func queued_exchange_count() -> int:
	return _queue.size() + (0 if _current.is_empty() else 1)


func transition_phase() -> String:
	return _phase


func transition_opacity() -> float:
	return modulate.a if visible else 0.0


func focus_points() -> Array[Vector2]:
	return _focus_points.duplicate()


func stage_render_state() -> Dictionary:
	var beat := _beat()
	if beat.is_empty() or _stage_left_unit.is_empty() or _stage_right_unit.is_empty():
		return {}
	var actor_slot := _stage_slot(int(beat.get("actor_id", 0)))
	var target_slot := _stage_slot(int(beat.get("target_id", 0)))
	var viewport_size := get_viewport_rect().size
	var tile_delta := Vector2i(
		int(_stage_left_unit.get("x", 0)) - int(_stage_right_unit.get("x", 0)),
		int(_stage_left_unit.get("y", 0)) - int(_stage_right_unit.get("y", 0))
	)
	var adjacent := absi(tile_delta.x) + absi(tile_delta.y) == 1
	var spacing := viewport_size.x * (0.15 if adjacent else 0.205)
	var ground := Vector2(viewport_size.x * 0.5, viewport_size.y * 0.67)
	return {
		"beat_index": _beat_index,
		"left_unit_id": int(_stage_left_unit.get("id", 0)),
		"right_unit_id": int(_stage_right_unit.get("id", 0)),
		"actor_slot": actor_slot,
		"target_slot": target_slot,
		"impact_slot": target_slot,
		"left_ground": ground - Vector2(spacing, 0),
		"right_ground": ground + Vector2(spacing, 0),
		"restored": bool(beat.get("restored", false)),
		"ambient_motion": motion_mode == "full" and not _capture_backdrop_layers.is_empty(),
	}


func set_board_camera_host(value: Node) -> void:
	if _board_camera_host == value:
		return
	_restore_board_camera()
	_board_camera_host = value


func set_fast_forward(value: bool) -> void:
	_fast_forward = value
	_update_hint()


func is_fast_forwarding() -> bool:
	return _fast_forward


func set_playback_paused(value: bool) -> void:
	_playback_paused = value


func skip_exchange() -> void:
	if _current.is_empty():
		return
	_complete_exchange()


func clear() -> void:
	_restore_board_camera()
	_queue.clear()
	_current.clear()
	_terrain.clear()
	_beat_index = 0
	_elapsed = 0.0
	_fast_forward = false
	_hit_hold_remaining = 0.0
	_phase = PHASE_IDLE
	_transition_elapsed = 0.0
	_focus_points.clear()
	_stage_left_unit.clear()
	_stage_right_unit.clear()
	_queued_handoff = false
	if not _capture_backdrop_forced:
		_apply_backdrop_selection({})
	modulate.a = 0.0
	scale = Vector2.ONE
	visible = false
	queue_redraw()


func _process(delta: float) -> void:
	if _current.is_empty() or _playback_paused:
		return
	_backdrop_elapsed += delta
	var presentation_delta := delta * battle_speed * ((2.0 if OS.has_feature("android") else 3.0) if _fast_forward else 1.0)
	if _phase == PHASE_ENTERING:
		_transition_elapsed += presentation_delta
		_update_board_camera_focus(_transition_elapsed / _entrance_duration())
		if _transition_elapsed >= _entrance_duration():
			_phase = PHASE_PLAYING
			_transition_elapsed = 0.0
			_elapsed = 0.0
		_update_transition_visuals()
		_update_labels()
		queue_redraw()
		return
	if _phase == PHASE_EXITING:
		_transition_elapsed += presentation_delta
		_update_board_camera_focus(1.0 - _transition_elapsed / _exit_duration())
		if _transition_elapsed >= _exit_duration():
			_complete_exchange()
			return
		_update_transition_visuals()
		_update_labels()
		queue_redraw()
		return
	while not _current.is_empty():
		var duration := _beat_duration()
		var impact := duration * 0.48
		if _fast_forward:
			_hit_hold_remaining = 0.0
		elif not _sound_impacted and motion_mode == "full" and _elapsed + presentation_delta >= impact:
			var beat := _beat()
			if beat.get("landed", false) and not beat.get("restored", false):
				presentation_delta -= impact - _elapsed
				_elapsed = impact
				_emit_combat_audio(0.48)
				_hit_hold_remaining = HIT_STOP_SECONDS
		var held := minf(_hit_hold_remaining, presentation_delta)
		_hit_hold_remaining -= held
		presentation_delta -= held
		var remaining := duration - _elapsed
		if presentation_delta < remaining:
			_elapsed += presentation_delta
			_emit_combat_audio(_elapsed / duration)
			break
		presentation_delta -= remaining
		_emit_combat_audio(1.0)
		_beat_index += 1
		_elapsed = 0.0
		_sound_launched = false
		_sound_impacted = false
		if _beat_index >= _beats().size():
			_begin_exit()
			return
		_set_stage_for_beat(_beat())
	_update_labels()
	queue_redraw()


func _emit_combat_audio(progress: float) -> void:
	var plan: Dictionary = _current.get("plan", {})
	if not _sound_launched and progress >= 0.22:
		_sound_launched = true
		combat_sound.emit(_beat(), String(plan.get("action", "")), int(plan.get("content_id", 0)), false)
	if not _sound_impacted and progress >= 0.48:
		_sound_impacted = true
		combat_sound.emit(_beat(), String(plan.get("action", "")), int(plan.get("content_id", 0)), true)


func _start_next() -> void:
	if _queue.is_empty():
		_current.clear()
		visible = false
		queue_drained.emit()
		return
	_current = _queue.pop_front()
	_terrain = Array(_current.get("terrain", [])).duplicate()
	_theme = int(_current.get("theme", 0))
	if not _capture_backdrop_forced:
		_apply_backdrop_selection(_current.get("backdrop", {}))
	_backdrop_elapsed = 0.0
	_focus_points.clear()
	for value: Variant in _current.get("focus_points", []):
		if value is Vector2:
			_focus_points.append(value)
	var first_beat: Dictionary = _beats()[0]
	_set_stage_for_beat(first_beat)
	_begin_board_camera_focus()
	_beat_index = 0
	_elapsed = 0.0
	_hit_hold_remaining = 0.0
	_sound_launched = false
	_sound_impacted = false
	_phase = PHASE_ENTERING
	_transition_elapsed = 0.0
	modulate.a = 0.0
	pivot_offset = get_viewport_rect().size * 0.5
	scale = Vector2.ONE
	visible = true
	move_to_front()
	_update_labels()
	queue_redraw()


func _begin_exit() -> void:
	var beats := _beats()
	if not beats.is_empty():
		_beat_index = clampi(_beat_index, 0, beats.size() - 1)
	_phase = PHASE_EXITING
	_transition_elapsed = 0.0
	_elapsed = _beat_duration()
	_update_board_camera_focus(1.0)
	_update_transition_visuals()
	_update_labels()
	queue_redraw()


func _complete_exchange() -> void:
	var continue_queue := not _queue.is_empty()
	_restore_board_camera()
	exchange_finished.emit()
	_current.clear()
	_beat_index = 0
	_elapsed = 0.0
	if not continue_queue:
		_fast_forward = false
	_phase = PHASE_IDLE
	_transition_elapsed = 0.0
	_focus_points.clear()
	_stage_left_unit.clear()
	_stage_right_unit.clear()
	modulate.a = 0.0
	scale = Vector2.ONE
	_queued_handoff = continue_queue
	_start_next()


func _entrance_duration() -> float:
	if _queued_handoff and motion_mode != "reduced":
		return QUEUED_ENTER_SECONDS
	return REDUCED_ENTER_SECONDS if motion_mode == "reduced" else FULL_ENTER_SECONDS


func _exit_duration() -> float:
	if not _queue.is_empty() and motion_mode != "reduced":
		return QUEUED_EXIT_SECONDS
	return REDUCED_EXIT_SECONDS if motion_mode == "reduced" else FULL_EXIT_SECONDS


func _transition_progress() -> float:
	if _phase == PHASE_ENTERING:
		return clampf(_transition_elapsed / _entrance_duration(), 0.0, 1.0)
	if _phase == PHASE_EXITING:
		return clampf(_transition_elapsed / _exit_duration(), 0.0, 1.0)
	return 1.0 if _phase == PHASE_PLAYING else 0.0


func _update_transition_visuals() -> void:
	var progress := _transition_progress()
	pivot_offset = get_viewport_rect().size * 0.5
	if _phase == PHASE_ENTERING:
		modulate.a = (
			smoothstep(0.08, 0.92, progress)
			if motion_mode == "reduced" or not _board_camera_engaged
			else smoothstep(0.74, 1.0, progress)
		)
	elif _phase == PHASE_EXITING:
		modulate.a = (
			1.0 - smoothstep(0.08, 0.92, progress)
			if motion_mode == "reduced" or not _board_camera_engaged
			else 1.0 - smoothstep(0.05, 0.34, progress)
		)
	elif _phase == PHASE_PLAYING:
		modulate.a = 1.0
	scale = Vector2.ONE


func _begin_board_camera_focus() -> void:
	_board_camera_engaged = false
	if (
		motion_mode != "full"
		or _board_camera_host == null
		or not is_instance_valid(_board_camera_host)
		or not _board_camera_host.has_method("begin_combat_focus")
	):
		return
	_board_camera_engaged = bool(_board_camera_host.call(
		"begin_combat_focus",
		Vector2i(int(_stage_left_unit.get("x", 0)), int(_stage_left_unit.get("y", 0))),
		Vector2i(int(_stage_right_unit.get("x", 0)), int(_stage_right_unit.get("y", 0)))
	))


func _update_board_camera_focus(progress: float) -> void:
	if (
		not _board_camera_engaged
		or _board_camera_host == null
		or not is_instance_valid(_board_camera_host)
	):
		return
	_board_camera_host.call("set_combat_focus_progress", clampf(progress, 0.0, 1.0))


func _restore_board_camera() -> void:
	if (
		_board_camera_engaged
		and _board_camera_host != null
		and is_instance_valid(_board_camera_host)
		and _board_camera_host.has_method("end_combat_focus")
	):
		_board_camera_host.call("end_combat_focus")
	_board_camera_engaged = false


func _beats() -> Array:
	if _current.is_empty():
		return []
	return Dictionary(_current.get("plan", {})).get("beats", [])


func _beat() -> Dictionary:
	var values := _beats()
	if _beat_index < 0 or _beat_index >= values.size():
		return {}
	return values[_beat_index]


func _set_stage_for_beat(beat: Dictionary) -> void:
	# Older/manual plans may not carry per-beat stage entries, so retain the
	# actor/target fallback used before multi-target presentations were added.
	_stage_left_unit = Dictionary(
		beat.get("stage_left", beat.get("actor", {}))
	).duplicate(true)
	_stage_right_unit = Dictionary(
		beat.get("stage_right", beat.get("target", {}))
	).duplicate(true)


func _resolve_backdrop(
	plan: Dictionary, terrain: Array, terrain_features: Array = [],
	route_identity: Dictionary = {}
) -> Dictionary:
	var focus_cells: Array[Vector2i] = []
	var seen: Dictionary = {}
	for value: Variant in plan.get("beats", []):
		if not value is Dictionary:
			continue
		var beat: Dictionary = value
		for role: String in ["actor", "target"]:
			var unit: Dictionary = beat.get(role, {})
			if unit.is_empty():
				continue
			var cell := Vector2i(int(unit.get("x", 0)), int(unit.get("y", 0)))
			if seen.has(cell):
				continue
			seen[cell] = true
			focus_cells.append(cell)
	var first: Dictionary = plan.get("beats", [])[0]
	var exchange_key := "%s:%d:%d:%d" % [
		String(plan.get("action", "attack")), int(plan.get("content_id", 0)),
		int(first.get("actor_id", 0)), int(first.get("target_id", 0)),
	]
	return backdrop_resolver.resolve_for_exchange(
		exchange_key, plan.get("before_snapshot", {}), terrain, focus_cells,
		terrain_features, route_identity
	)


func _apply_backdrop_selection(selection: Dictionary) -> bool:
	_capture_backdrop_layers.clear()
	_backdrop_selection = selection.duplicate(true)
	_capture_backdrop_variant = String(selection.get("variant_id", ""))
	_capture_floor_strip_top = clampf(
		float(selection.get("floor_strip_top", 1.0)), 0.60, 1.0
	)
	if String(selection.get("mode", "fallback")) != "layers":
		queue_redraw()
		return false
	for value: Variant in selection.get("layer_paths", []):
		var path := String(value)
		if path.is_empty() or not ResourceLoader.exists(path):
			_capture_backdrop_layers.clear()
			_backdrop_selection["mode"] = "fallback"
			push_error("combat backdrop layer is unavailable: " + path)
			queue_redraw()
			return false
		var resource: Resource = load(path)
		if not resource is Texture2D:
			_capture_backdrop_layers.clear()
			_backdrop_selection["mode"] = "fallback"
			push_error("combat backdrop layer is not a texture: " + path)
			queue_redraw()
			return false
		_capture_backdrop_layers.append(resource as Texture2D)
	queue_redraw()
	return not _capture_backdrop_layers.is_empty()


func _stage_slot(unit_id: int) -> String:
	if unit_id == int(_stage_left_unit.get("id", 0)):
		return "left"
	if unit_id == int(_stage_right_unit.get("id", 0)):
		return "right"
	return "unassigned"


func _beat_duration() -> float:
	if motion_mode == "reduced":
		return 1.35
	var beat := _beat()
	return 2.05 - HIT_STOP_SECONDS if beat.get("landed", false) and not beat.get("restored", false) else 2.05


func _progress() -> float:
	return clampf(_elapsed / _beat_duration(), 0.0, 1.0)


func _create_labels() -> void:
	_headline = _label(30, Color("e9f7ff"))
	_headline.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	add_child(_headline)
	_result = _label(46, Color("fff0b0"))
	_result.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	add_child(_result)
	_actor_name = _label(23, Color("e9f7ff"))
	_actor_name.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	add_child(_actor_name)
	_target_name = _label(23, Color("e9f7ff"))
	_target_name.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	add_child(_target_name)
	_hint = _label(17, Color("b6cbd5"))
	_hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	add_child(_hint)
	if OS.has_feature("android"):
		_mobile_skip = Button.new()
		_mobile_skip.focus_mode = Control.FOCUS_NONE
		_mobile_skip.pressed.connect(skip_exchange)
		add_child(_mobile_skip)
	_update_font_sizes()


func _label(font_size: int, colour: Color) -> Label:
	var label := Label.new()
	label.set_meta("base_font_size", font_size)
	label.add_theme_font_size_override("font_size", font_size)
	label.add_theme_color_override("font_color", colour)
	label.add_theme_color_override("font_shadow_color", Color(0, 0, 0, 0.9))
	label.add_theme_constant_override("shadow_offset_x", 3)
	label.add_theme_constant_override("shadow_offset_y", 3)
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return label


func _update_font_sizes() -> void:
	for label: Label in [_headline, _result, _actor_name, _target_name, _hint]:
		if label != null:
			var base := float(label.get_meta("base_font_size", 16))
			if OS.has_feature("android"):
				base = maxf(base, 16 * MobileLayout.units_per_dp(get_viewport()))
			label.add_theme_font_size_override(
				"font_size",
				roundi(base * text_scale)
			)


func _update_labels() -> void:
	var beat := _beat()
	var render_state := stage_render_state()
	if render_state.is_empty():
		return
	var viewport_size := get_viewport_rect().size
	var caption_width := viewport_size.x * 0.30
	var left_x: float = render_state.left_ground.x - caption_width * 0.5
	var right_x: float = render_state.right_ground.x - caption_width * 0.5
	var bar_height := maxf(46.0, viewport_size.y * 0.065)
	_headline.position = Vector2(viewport_size.x * 0.20, bar_height + 8.0)
	_headline.size = Vector2(viewport_size.x * 0.60, 58)
	_headline.text = (
		_text("player.cinematic.counterattack") if bool(beat.get("counter", false))
		else _text("player.cinematic.restore") if bool(beat.get("restored", false))
		else _text("player.cinematic.ability") if String(_current.plan.get("action", "")) == "ability"
		else _text("player.cinematic.attack")
	)
	_actor_name.position = Vector2(left_x, viewport_size.y - 150)
	_actor_name.size = Vector2(caption_width, 44)
	_actor_name.text = String(_stage_left_unit.get("name", "Unit"))
	_target_name.position = Vector2(right_x, viewport_size.y - 150)
	_target_name.size = Vector2(caption_width, 44)
	_target_name.text = String(_stage_right_unit.get("name", "Unit"))
	if OS.has_feature("android"):
		var safe := MobileLayout.current_rect(get_viewport())
		var density := MobileLayout.units_per_dp(get_viewport())
		var hint_height := maxf(32.0, ceilf(22.0 * density * text_scale))
		var name_height := maxf(44.0, ceilf(24.0 * density * text_scale))
		var name_y := safe.end.y - hint_height - name_height - 10.0 * density
		for label: Label in [_actor_name, _target_name]:
			label.position.y = name_y
			label.size.y = name_height
	var result_width := minf(viewport_size.x * 0.44, caption_width * 1.45)
	var target_ground_x: float = render_state.left_ground.x if String(render_state.target_slot) == "left" else render_state.right_ground.x
	var result_x := clampf(target_ground_x - result_width * 0.5, 24.0, maxf(24.0, viewport_size.x - result_width - 24.0))
	_result.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_result.position = Vector2(result_x, viewport_size.y * 0.22)
	_result.size = Vector2(result_width, 110)
	var progress := _progress()
	_result.visible = progress >= 0.52
	if bool(beat.get("restored", false)):
		_result.text = _text("player.cinematic.restored", {
			"amount": int(beat.get("amount", 0)),
		})
		_result.add_theme_color_override("font_color", Color("7ff0a6"))
	elif bool(beat.get("landed", false)):
		var hp_lost := int(beat.get("hp_lost", beat.get("damage", 0)))
		var held_on := bool(beat.get("endured", false))
		_result.text = _text("player.cinematic.held_on") if hp_lost == 0 and held_on else \
			_text("player.cinematic.damage", {"amount": hp_lost})
		if bool(beat.get("defeated", false)) and progress >= 0.78:
			_result.text += "  " + _text("player.cinematic.defeated")
		elif held_on and hp_lost > 0 and progress >= 0.78:
			_result.text += "  " + _text("player.cinematic.held_on")
		if not beat.get("special_results", []).is_empty() and progress >= 0.88:
			_result.text += "  ·  " + _text("player.cinematic.item_found")
		_result.add_theme_color_override("font_color", Color("ffcf72"))
	else:
		_result.text = _text("player.cinematic.miss")
		_result.add_theme_color_override("font_color", Color("d8edf2"))
	if _mobile_skip != null:
		var safe := MobileLayout.current_rect(get_viewport())
		var density := MobileLayout.units_per_dp(get_viewport())
		_mobile_skip.text = _text("player.touch.skip") + " »"
		_mobile_skip.add_theme_font_size_override("font_size", roundi(16 * density * text_scale))
		_mobile_skip.size = Vector2(102, 48) * density
		_mobile_skip.position = safe.end - _mobile_skip.size - Vector2(14, 14) * density
		_mobile_skip.visible = not capture_hud_mode
		var hint_height := maxf(32.0, ceilf(22.0 * density * text_scale))
		_hint.position = Vector2(safe.position.x + 14 * density, safe.end.y - hint_height - 6 * density)
		_hint.size = Vector2(maxf(120.0, _mobile_skip.position.x - _hint.position.x - 12 * density), hint_height)
	else:
		_hint.position = Vector2(viewport_size.x * 0.25, viewport_size.y - 72)
		_hint.size = Vector2(viewport_size.x * 0.5, 40)
	var label_alpha := 1.0
	if _phase == PHASE_ENTERING:
		label_alpha = smoothstep(0.52, 0.92, _transition_progress())
	elif _phase == PHASE_EXITING:
		label_alpha = 1.0 - smoothstep(0.0, 0.58, _transition_progress())
	for label: Label in [_headline, _result, _actor_name, _target_name, _hint]:
		label.self_modulate.a = label_alpha
	_update_hint()
	_apply_capture_hud_visibility()


func _update_hint() -> void:
	if _hint == null:
		return
	if _mobile_skip != null:
		_hint.text = _text("player.touch.cinematic_controls")
		return
	_hint.text = (
		_text("player.cinematic.fast_forward", _control_labels)
		if _fast_forward
		else _text("player.cinematic.controls", _control_labels)
	)


func _text(message_id: String, values: Dictionary = {}) -> String:
	if _translate.is_valid():
		var translated: Variant = _translate.call(message_id, values)
		if translated is String and not String(translated).is_empty():
			return String(translated)
	return String(DEFAULT_COPY.get(message_id, "[%s]" % message_id)).format(values)


func _apply_capture_hud_visibility() -> void:
	for label: Label in [_headline, _actor_name, _target_name, _hint]:
		if label != null:
			label.visible = not capture_hud_mode


func mobile_skip_at(position: Vector2) -> bool:
	return _mobile_skip != null and _mobile_skip.is_visible_in_tree() and _mobile_skip.get_global_rect().has_point(position)


func covers_board() -> bool:
	return _phase == PHASE_PLAYING and is_visible_in_tree()


func _draw() -> void:
	var beat := _beat()
	var render_state := stage_render_state()
	if render_state.is_empty():
		return
	var viewport_size := get_viewport_rect().size
	var stage_context := _stage_right_unit
	var terrain_kind := _terrain_kind(
		int(stage_context.get("x", 0)), int(stage_context.get("y", 0))
	)
	var ground: Color = TERRAIN_COLOURS[terrain_kind]
	var sky: Color = ground.darkened(0.68).lerp(Color("13243b"), 0.48)
	var progress := _progress()
	var actor_slot := String(render_state.actor_slot)
	var target_slot := String(render_state.target_slot)
	var left_home: Vector2 = render_state.left_ground
	var right_home: Vector2 = render_state.right_ground
	var left_at: Vector2 = left_home
	var right_at: Vector2 = right_home
	var struck := bool(beat.get("landed", false)) and not bool(beat.get("restored", false))
	var defeated := bool(beat.get("defeated", false))
	var stage_shake := Vector2.ZERO
	if motion_mode == "full":
		var direction := 1.0 if actor_slot == "left" else -1.0
		var cue := String(beat.get("presentation_cue", ""))
		var dash := 0.0
		if cue in ["blade", "heavy"]:
			dash = (smoothstep(0.14, 0.44, progress) - smoothstep(0.66, 0.92, progress)) * viewport_size.x * 0.10
		var recoil := (smoothstep(0.48, 0.56, progress) - smoothstep(0.57, 0.78, progress)) * viewport_size.x * 0.025 if struck else 0.0
		if actor_slot == "left":
			left_at.x += dash * direction
			right_at.x += recoil * direction
		else:
			right_at.x += dash * direction
			left_at.x += recoil * direction
		if struck and progress >= 0.48 and progress < 0.66:
			var impulse := (1.0 - smoothstep(0.48, 0.66, progress)) * (14.0 if defeated else 9.0)
			stage_shake = Vector2(cos(progress * 117.0), sin(progress * 88.0) * 0.45) * impulse
	draw_rect(Rect2(Vector2.ZERO, viewport_size), sky)
	draw_set_transform(stage_shake, 0.0, Vector2.ONE)
	if _capture_backdrop_layers.is_empty():
		_draw_skyline(viewport_size, stage_context, terrain_kind)
		_draw_floor(viewport_size, stage_context)
	else:
		_draw_capture_backdrop(viewport_size)
		_draw_capture_floor_strip(viewport_size)
		if render_state.ambient_motion:
			BackdropMotes.draw_motes(self, viewport_size, _backdrop_elapsed)
	_draw_actor(
		_stage_left_unit, left_at, left_home, true, progress,
		actor_slot == "left", struck and target_slot == "left",
		defeated and target_slot == "left", stage_shake
	)
	_draw_actor(
		_stage_right_unit, right_at, right_home, false, progress,
		actor_slot == "right", struck and target_slot == "right",
		defeated and target_slot == "right", stage_shake
	)
	draw_set_transform(stage_shake, 0.0, Vector2.ONE)
	var actor_ground := left_at if actor_slot == "left" else right_at
	var target_ground := left_at if target_slot == "left" else right_at
	_draw_trajectory(viewport_size, beat, progress, actor_ground, target_ground)
	var impact_ground := target_ground
	if not bool(beat.get("landed", false)) and String(beat.get("presentation_cue", "")) in ["bow", "arcane"]:
		impact_ground.y -= viewport_size.y * 0.095
	_draw_impact(viewport_size, beat, progress, impact_ground)
	draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE)
	if struck and motion_mode == "full" and progress >= 0.48 and progress < 0.54:
		var flash_a := (1.0 - smoothstep(0.48, 0.54, progress)) * (0.24 if defeated else 0.12)
		draw_rect(Rect2(Vector2.ZERO, viewport_size), Color(1.0, 0.94, 0.80, flash_a))
	_draw_cinematic_frame(viewport_size)
	if not capture_hud_mode:
		_draw_fighter_health(_actor_name, _stage_left_unit, beat, target_slot == "left", progress)
		_draw_fighter_health(_target_name, _stage_right_unit, beat, target_slot == "right", progress)


func _display_health(unit: Dictionary, beat: Dictionary, is_target: bool, progress: float) -> int:
	var hp := int(unit.get("health", 0))
	if not is_target or progress < 0.48: return hp
	var after := int(beat.get("hp_after", hp))
	if motion_mode == "reduced": return after
	return roundi(lerpf(hp, after, smoothstep(0.48, 0.68, progress)))


func _draw_fighter_health(caption: Label, unit: Dictionary, beat: Dictionary, is_target: bool, progress: float) -> void:
	var maximum := int(unit.get("maximum_health", 0))
	if maximum <= 0: return
	var hp := clampi(_display_health(unit, beat, is_target, progress), 0, maximum)
	var width := minf(caption.size.x * 0.76, 240 * text_scale)
	var height := clampf(width * 0.055, 7, 15)
	var at := caption.position + Vector2((caption.size.x - width) * 0.5, -height - 4)
	var bg := Color("111c25")
	var tint := Color("ef8c81") if unit.get("side", "") != "first" else (
		Color("efc86d") if int(unit.get("player", 1)) == 2 else Color("79d2e4"))
	draw_rect(Rect2(at - Vector2(2, 2), Vector2(width + 6, height + 7)), Color(0, 0, 0, 0.45))
	draw_rect(Rect2(at - Vector2.ONE * 3, Vector2(width + 6, height + 6)), Color("c5a25d"))
	draw_rect(Rect2(at - Vector2.ONE * 2, Vector2(width + 4, height + 4)), bg)
	draw_rect(Rect2(at, Vector2(width, height)), Color("26333d"))
	var before := int(unit.get("health", hp))
	if is_target and before > hp and progress < 0.87:
		var trail := lerpf(float(before), float(hp), smoothstep(0.64, 0.87, progress))
		draw_rect(Rect2(at, Vector2(width * trail / maximum, height)), Color("ffdda4"))
	if hp > 0:
		var fill_w := maxf(1, width * hp / maximum)
		draw_rect(Rect2(at, Vector2(fill_w, height)), tint)
		draw_rect(Rect2(at, Vector2(fill_w, maxf(2.0, height * 0.28))), tint.lightened(0.35))
	var font := caption.get_theme_font("font") if caption != null else ThemeDB.fallback_font
	if font == null:
		font = ThemeDB.fallback_font
	var font_size := roundi(clampf(width * 0.10, 13, 24))
	var text := "%d / %d" % [hp, maximum]
	var role_mod := int(beat.get("role_damage", 0))
	if not is_target and role_mod != 0:
		text += "  %+d ADV" % role_mod
	var baseline := at + Vector2(0, -4)
	draw_string_outline(font, baseline, text, HORIZONTAL_ALIGNMENT_CENTER, width, font_size, 4, bg)
	draw_string(font, baseline, text, HORIZONTAL_ALIGNMENT_CENTER, width, font_size, Color.WHITE)


func _draw_cinematic_frame(viewport_size: Vector2) -> void:
	var bar_height := maxf(46.0, viewport_size.y * 0.065)
	draw_rect(Rect2(0, 0, viewport_size.x, bar_height), Color(0.008, 0.012, 0.02, 0.90))
	draw_rect(
		Rect2(0, viewport_size.y - bar_height, viewport_size.x, bar_height),
		Color(0.008, 0.012, 0.02, 0.90)
	)
	# Soft side bands keep attention on the exchange without hiding either
	# board anchor during the handoff.
	for edge in 5:
		var width := viewport_size.x * (0.012 + float(edge) * 0.010)
		var alpha := 0.09 * (1.0 - float(edge) / 5.0)
		draw_rect(Rect2(0, 0, width, viewport_size.y), Color(0, 0, 0, alpha))
		draw_rect(
			Rect2(viewport_size.x - width, 0, width, viewport_size.y),
			Color(0, 0, 0, alpha)
		)


func _draw_skyline(size: Vector2, target: Dictionary, fallback_kind: int) -> void:
	var horizon := size.y * 0.54
	for column in 12:
		var kind := _terrain_kind(
			int(target.get("x", 0)) + column - 6,
			int(target.get("y", 0)) - 2,
			fallback_kind
		)
		var colour: Color = TERRAIN_COLOURS[kind].darkened(0.34)
		var left := float(column) * size.x / 12.0
		var width := size.x / 12.0 + 2.0
		var height := size.y * (0.08 + float((column * 5 + kind * 3) % 4) * 0.025)
		if kind in [2, 11]:
			height += size.y * 0.12
		elif kind in [3, 7]:
			height += size.y * 0.17
		draw_colored_polygon(PackedVector2Array([
			Vector2(left, horizon), Vector2(left + width, horizon),
			Vector2(left + width * 0.58, horizon - height),
			Vector2(left + width * 0.24, horizon - height * 0.72),
		]), colour)


func _draw_floor(size: Vector2, target: Dictionary) -> void:
	var horizon := size.y * 0.50
	var bottom := size.y
	for row in 4:
		var near_y := lerpf(horizon, bottom, float(row + 1) / 4.0)
		var far_y := lerpf(horizon, bottom, float(row) / 4.0)
		var near_width := lerpf(size.x * 0.28, size.x * 1.18, float(row + 1) / 4.0)
		var far_width := lerpf(size.x * 0.28, size.x * 1.18, float(row) / 4.0)
		for column in 6:
			var kind := _terrain_kind(
				int(target.get("x", 0)) + column - 3,
				int(target.get("y", 0)) + row - 1
			)
			var far_left := size.x * 0.5 - far_width * 0.5 + far_width * float(column) / 6.0
			var far_right := size.x * 0.5 - far_width * 0.5 + far_width * float(column + 1) / 6.0
			var near_left := size.x * 0.5 - near_width * 0.5 + near_width * float(column) / 6.0
			var near_right := size.x * 0.5 - near_width * 0.5 + near_width * float(column + 1) / 6.0
			var colour: Color = TERRAIN_COLOURS[kind].lightened(
				0.035 if (row + column) % 2 == 0 else 0.0
			)
			draw_colored_polygon(PackedVector2Array([
				Vector2(far_left, far_y), Vector2(far_right, far_y),
				Vector2(near_right, near_y), Vector2(near_left, near_y),
			]), colour)
			var texture := art.terrain_texture(kind, _theme)
			if texture != null and row >= 2:
				draw_texture_rect(
					texture,
					Rect2(Vector2(near_left, far_y), Vector2(near_right - near_left, near_y - far_y)),
					true, Color(1, 1, 1, 0.18)
				)


func _draw_capture_backdrop(size: Vector2) -> void:
	var depth := 0.0
	for texture: Texture2D in _capture_backdrop_layers:
		if texture == null:
			continue
		var tex_size := texture.get_size()
		if tex_size.x <= 0.0 or tex_size.y <= 0.0 or size.x <= 0.0 or size.y <= 0.0:
			draw_texture_rect(texture, Rect2(Vector2.ZERO, size), false)
			continue
		depth += 1.0
		var drift := sin(_backdrop_elapsed * 0.45) * minf(16.0, depth * 4.0) if motion_mode == "full" else 0.0
		var scale_factor := maxf((size.x + absf(drift) * 2.0) / tex_size.x, size.y / tex_size.y)
		var drawn_size := tex_size * scale_factor
		var offset := (size - drawn_size) * 0.5
		offset.x += drift
		draw_texture_rect(texture, Rect2(offset, drawn_size), false)


func _draw_capture_floor_strip(size: Vector2) -> void:
	# Full-floor backdrop packs own the foreground as well as the horizon. Keep
	# this path for older packs that still need a live strip, but do not place a
	# second surface over a continuous plate.
	if _capture_floor_strip_top >= 0.99:
		return
	var horizon := size.y * _capture_floor_strip_top
	var bottom := size.y
	for row in 2:
		var far_y := lerpf(horizon, bottom, float(row) / 2.0)
		var near_y := lerpf(horizon, bottom, float(row + 1) / 2.0)
		var far_width := lerpf(size.x * 0.72, size.x * 1.10, float(row) / 2.0)
		var near_width := lerpf(size.x * 0.72, size.x * 1.10, float(row + 1) / 2.0)
		for column in 6:
			var kind := 9 if column < 3 else 12
			var far_left := size.x * 0.5 - far_width * 0.5 + far_width * float(column) / 6.0
			var far_right := size.x * 0.5 - far_width * 0.5 + far_width * float(column + 1) / 6.0
			var near_left := size.x * 0.5 - near_width * 0.5 + near_width * float(column) / 6.0
			var near_right := size.x * 0.5 - near_width * 0.5 + near_width * float(column + 1) / 6.0
			var colour: Color = TERRAIN_COLOURS[kind].lightened(0.025 if (row + column) % 2 == 0 else 0.0)
			var polygon := PackedVector2Array([
				Vector2(far_left, far_y), Vector2(far_right, far_y),
				Vector2(near_right, near_y), Vector2(near_left, near_y),
			])
			draw_colored_polygon(polygon, colour)
			var texture := art.terrain_texture(kind, _theme)
			if texture != null:
				draw_texture_rect(
					texture,
					Rect2(Vector2(near_left, far_y), Vector2(near_right - near_left, near_y - far_y)),
					true, Color(1, 1, 1, 0.16)
				)


func _draw_actor(
	unit: Dictionary, ground: Vector2, home_ground: Vector2, faces_right: bool, progress: float,
	is_actor: bool, struck: bool, defeated: bool, stage_shake: Vector2 = Vector2.ZERO
) -> void:
	var state := "idle"
	var state_elapsed := 0.0
	if is_actor and progress >= 0.12 and progress < 0.66:
		state = (
			"ability"
			if bool(_beat().get("restored", false))
				or String(_current.plan.get("action", "")) == "ability"
			else "attack"
		)
		state_elapsed = maxf(0.0, (progress - 0.12) * _beat_duration())
	elif struck and progress >= 0.52:
		if defeated and progress >= 0.76:
			state = "defeat"
			state_elapsed = maxf(0.0, (progress - 0.76) * _beat_duration())
		else:
			state = "hurt"
			state_elapsed = maxf(0.0, (progress - 0.52) * _beat_duration())
	var info := art.character_frame(unit, state, state_elapsed)
	var texture := art.character_frame_texture(info)
	if texture == null:
		return
	var cell_size := Vector2(info.cell_size)
	var frame := int(info.frame)
	var columns := maxi(1, int(info.columns))
	var source := Rect2(
		float(frame % columns) * cell_size.x,
		float(frame / columns) * cell_size.y,
		cell_size.x, cell_size.y
	)
	var viewport_size := get_viewport_rect().size
	# Compute fighter scale from fixed home anchor so melee lunge never shrinks the attacker.
	var span := minf(560.0, minf(viewport_size.y * 0.52, absf(viewport_size.x * 0.5 - home_ground.x) * 1.9))
	var scale := span / maxf(1.0, maxf(cell_size.x, cell_size.y))
	var dimensions := cell_size * scale
	var pivot := Vector2(info.pivot)
	var native_right := bool(info.get("faces_right", true))
	var flip := bool(info.get("directional_flip", true)) and native_right != faces_right
	if flip:
		pivot.x = 1.0 - pivot.x
	# Keep the sprite and its shadow on the same ground point throughout the exchange.
	var lean := 0.0
	if struck and motion_mode == "full":
		var recoil := smoothstep(0.49, 0.55, progress) * (1.0 - smoothstep(0.55, 0.74, progress))
		lean = deg_to_rad(5.0) * recoil * (-1.0 if faces_right else 1.0)
	var alpha := 1.0
	if defeated and progress >= 0.76:
		alpha = 1.0 - clampf((progress - 0.76) / 0.24, 0.0, 0.82)
	var world_ground := ground + stage_shake
	_draw_oval(
		world_ground + Vector2(0, span * 0.007), Vector2(dimensions.x * 0.30, span * 0.04),
		Color(0.01, 0.02, 0.025, 0.48 * alpha)
	)
	draw_set_transform(world_ground, lean, Vector2(-1.0, 1.0) if flip else Vector2.ONE)
	var destination := Rect2(-pivot * dimensions, dimensions)
	var hit_flash := (1.0 - smoothstep(0.48, 0.58, progress)) if struck and progress >= 0.48 else 0.0
	draw_texture_rect_region(texture, destination, source, Color(1.0 + hit_flash * 0.9, 1.0 + hit_flash * 0.85, 1.0 + hit_flash * 0.75, alpha))
	if hit_flash > 0.05:
		draw_circle(Vector2(0, -dimensions.y * 0.48), dimensions.x * 0.26 * hit_flash, Color(1.0, 0.94, 0.78, 0.42 * hit_flash))
	draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE)


func _draw_oval(at: Vector2, radius: Vector2, colour: Color) -> void:
	draw_set_transform(at, 0.0, radius)
	draw_circle(Vector2.ZERO, 1.0, colour)
	draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE)


func _draw_trajectory(size: Vector2, beat: Dictionary, progress: float,
		actor_ground: Vector2, target_ground: Vector2) -> void:
	var cue := String(beat.get("presentation_cue", ""))
	if cue not in ["bow", "arcane", "healing"] or motion_mode == "reduced" or progress < 0.22 or progress > 0.48:
		return
	var t := (progress - 0.22) / 0.26
	var start := actor_ground - Vector2(0, size.y * 0.15)
	var end := target_ground - Vector2(0, size.y * (0.14 if bool(beat.get("landed", false)) else 0.235))
	var tip := start.lerp(end, t) - Vector2(0, sin(t * PI) * size.y * 0.09)
	var tangent := (end - start - Vector2(0, cos(t * PI) * size.y * 0.09 * PI)).normalized()
	var thickness := maxf(2.0, size.y * 0.005)
	if cue == "bow":
		var back := tip - tangent * size.y * 0.035
		draw_line(back, tip, Color("e5c78e"), thickness)
		var normal := tangent.orthogonal() * thickness
		draw_colored_polygon(PackedVector2Array([tip, tip - tangent * thickness * 2.5 + normal,
			tip - tangent * thickness * 2.5 - normal]), Color("fcf4dd"))
	else:
		var colour := Color("7af5ae") if cue == "healing" else Color("a3c0ff")
		for index in range(4, -1, -1):
			draw_circle(tip - tangent * thickness * 2.0 * index, thickness * (1.8 - 0.22 * index),
				Color(colour, 0.95 - 0.16 * index))


func _draw_impact(
	size: Vector2, beat: Dictionary, progress: float,
	target_ground: Vector2
) -> void:
	if progress < 0.48 or progress > 0.76:
		return
	var phase := clampf((progress - 0.48) / 0.28, 0.0, 1.0)
	var at := target_ground + Vector2(0.0, -size.y * 0.14)
	var restored := bool(beat.get("restored", false))
	var landed := bool(beat.get("landed", false))
	var colour := (
		Color("7ff0a6") if restored
		else Color("fff0b0") if landed
		else Color("d8edf2")
	)
	colour.a = 1.0 - phase
	if motion_mode == "reduced":
		var radius := clampf(size.y * 0.025, 8.0, 22.0)
		if restored:
			draw_line(at - Vector2(radius, 0), at + Vector2(radius, 0), colour, 4.0)
			draw_line(at - Vector2(0, radius), at + Vector2(0, radius), colour, 4.0)
		else:
			draw_arc(at, radius, 0.0, TAU, 20, colour, 3.0, true)
			if landed:
				draw_circle(at, radius * 0.36, colour)
		return
	var radius := lerpf(28.0, 135.0, phase)
	if restored:
		draw_arc(at, radius * 0.72, 0.0, TAU, 30, colour, 9.0)
		for ray in 6:
			var direction := Vector2.from_angle(float(ray) * TAU / 6.0)
			draw_line(
				at + direction * radius * 0.30,
				at + direction * radius * 0.72,
				colour, 7.0
			)
	elif landed:
		var direction := 1.0 if String(beat.get("target_slot", "right")) == "right" else -1.0
		match String(beat.get("presentation_cue", "")):
			"bow":
				for angle: float in [-0.58, 0.0, 0.58]:
					var ray := Vector2(cos(angle) * direction, sin(angle))
					draw_line(at + ray * radius * 0.16, at + ray * radius * 0.70, colour, 5.0, true)
			"arcane":
				var crystal := PackedVector2Array()
				for i in 5:
					crystal.append(at + Vector2.from_angle(i * PI * 0.5) * radius * 0.76)
				draw_polyline(crystal, Color(Color("b9c9ff"), colour.a), 6.0, true)
			"heavy":
				for ring in [0.48, 0.88]:
					_draw_oval_outline(at, Vector2(radius, radius * 0.45) * float(ring), colour)
			_:
				var ribbon := PackedVector2Array()
				var inside := PackedVector2Array()
				for i in 17:
					var t := float(i) / 16.0
					var radial := Vector2(cos(lerpf(-1.36, 1.1, t)) * direction, sin(lerpf(-1.36, 1.1, t)))
					var width := sin(t * PI) * 16.0 * (1.0 - phase)
					ribbon.append(at + radial * (radius + width))
					if i > 0 and i < 16:
						inside.append(at + radial * (radius - width))
				inside.reverse()
				ribbon.append_array(inside)
				draw_colored_polygon(ribbon, colour)
		for index in 12:
			var ray := Vector2.from_angle(float(index) * 2.39996)
			var at_spark := at + ray * radius * (0.35 + float(index % 3) * 0.2)
			draw_circle(at_spark, maxf(1.0, 4.0 * (1.0 - phase)), colour)
	else:
		draw_arc(at, radius * 0.72, 0.0, TAU, 30, colour, 8.0)


func _draw_oval_outline(at: Vector2, extent: Vector2, colour: Color) -> void:
	var points := PackedVector2Array()
	for i in 33:
		points.append(at + Vector2.from_angle(TAU * i / 32.0) * extent)
	draw_polyline(points, colour, 6.0, true)


func _terrain_kind(x: int, y: int, fallback := 9) -> int:
	var plan: Dictionary = _current.get("plan", {})
	var before: Dictionary = plan.get("before_snapshot", {})
	var width := int(before.get("width", 0))
	var height := int(before.get("height", 0))
	if x < 0 or y < 0 or x >= width or y >= height:
		return clampi(fallback, 0, TERRAIN_COLOURS.size() - 1)
	var index := y * width + x
	if index < 0 or index >= _terrain.size():
		return clampi(fallback, 0, TERRAIN_COLOURS.size() - 1)
	var kind := int(_terrain[index])
	return 9 if kind == 255 else clampi(kind, 0, TERRAIN_COLOURS.size() - 1)

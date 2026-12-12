# SPDX-License-Identifier: MIT
class_name GrandleonConversationBackdrop
extends Control

# Draws a resolved layer pack behind the existing modal dialogue panel. The
# lower scrim deliberately encloses that panel's portrait and text rectangle;
# art may add detail around a conversation, but it never competes with words.

const DEFAULT_READING_FRAME := Rect2(170, 680, 1580, 300)
const BackdropMotes = preload("res://scripts/backdrop_motes.gd")
const ConversationLighting = preload("res://shaders/conversation_lighting.gdshader")

static var _texture_cache: Dictionary = {}

var _selection: Dictionary = {}
var _fade_tween: Tween
var _layer_nodes: Array[TextureRect] = []
var _tone: ColorRect
var _safe_scrim: Panel
var _reading_frame := DEFAULT_READING_FRAME
var _starfield: Control
var _motes: Control
var _motion_enabled := false


func _ready() -> void:
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	visible = false


func set_motion_enabled(value: bool) -> void:
	_motion_enabled = value
	if _motes != null:
		_motes.visible = value


func set_reading_frame(frame: Rect2) -> void:
	_reading_frame = frame
	if _safe_scrim != null:
		_safe_scrim.position = frame.position
		_safe_scrim.size = frame.size


func present(selection: Dictionary) -> bool:
	var mode := String(selection.get("mode", "fallback"))
	var textured := mode == "layers" or mode == "plate"
	if visible and mode == "stars" and _starfield != null:
		_selection = selection.duplicate(true)
		return true
	if (
		visible
		and textured
		and mode == _selection.get("mode", "")
		and selection.get("layer_paths", []) == _selection.get("layer_paths", [])
		and int(selection.get("variant", -1)) == int(_selection.get("variant", -2))
		and String(selection.get("pack_id", "")) == String(_selection.get("pack_id", ""))
		and selection.get("lighting", {}) == _selection.get("lighting", {})
	):
		_selection = selection.duplicate(true)
		return true
	clear()
	if mode == "stars":
		_starfield = Control.new()
		_starfield.mouse_filter = Control.MOUSE_FILTER_IGNORE
		_starfield.draw.connect(_draw_starfield)
		_starfield.resized.connect(_starfield.queue_redraw)
		add_child(_starfield)
		_starfield.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		_add_reading_scrim()
		_selection = selection.duplicate(true)
		visible = true
		return true
	if not textured:
		return false
	var paths_value: Variant = selection.get("layer_paths", [])
	if not paths_value is Array or paths_value.is_empty():
		return false
	var textures: Array[Texture2D] = []
	for value: Variant in paths_value:
		var path := String(value)
		var resource: Resource = _texture_cache.get(path)
		if resource == null:
			if not ResourceLoader.exists(path):
				clear()
				return false
			resource = load(path)
			if resource is Texture2D:
				_texture_cache[path] = resource
		if not resource is Texture2D:
			clear()
			return false
		textures.append(resource as Texture2D)
	var lighting: Dictionary = selection.get("lighting", {})
	var material: ShaderMaterial
	if not lighting.is_empty():
		material = ShaderMaterial.new()
		material.shader = ConversationLighting
		for parameter: String in ["ambient", "warm"]:
			var rgb_val: Variant = lighting.get(parameter)
			if rgb_val is Array and rgb_val.size() >= 3:
				material.set_shader_parameter(parameter, Vector3(float(rgb_val[0]), float(rgb_val[1]), float(rgb_val[2])))
		for parameter: String in ["focus", "radius"]:
			var coord_val: Variant = lighting.get(parameter)
			if coord_val is Array and coord_val.size() >= 2:
				material.set_shader_parameter(parameter, Vector2(float(coord_val[0]), float(coord_val[1])))
	for texture: Texture2D in textures:
		var layer := TextureRect.new()
		layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		layer.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		layer.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_COVERED
		layer.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
		layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
		layer.texture = texture
		layer.material = material
		add_child(layer)
		_layer_nodes.append(layer)
	if mode == "layers":
		_motes = BackdropMotes.new()
		_motes.visible = _motion_enabled
		add_child(_motes)
	_tone = ColorRect.new()
	_tone.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_tone.color = Color(0.004, 0.008, 0.014, 0.12)
	_tone.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_tone)
	_add_reading_scrim()
	_selection = selection.duplicate(true)
	visible = true
	if _fade_tween != null:
		_fade_tween.kill()
	if _motion_enabled and DisplayServer.get_name() != "headless":
		modulate.a = 0.0
		_fade_tween = create_tween()
		_fade_tween.tween_property(self, "modulate:a", 1.0, 0.16)
	else:
		modulate.a = 1.0
	return true


func _add_reading_scrim() -> void:
	_safe_scrim = Panel.new()
	var scrim_style := StyleBoxFlat.new()
	scrim_style.bg_color = Color(0.004, 0.009, 0.017, 0.45)
	scrim_style.set_corner_radius_all(22)
	scrim_style.shadow_color = Color(0.004, 0.009, 0.017, 0.65)
	scrim_style.shadow_size = 30
	scrim_style.shadow_offset = Vector2(0, 6)
	_safe_scrim.add_theme_stylebox_override("panel", scrim_style)
	_safe_scrim.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_safe_scrim)
	set_reading_frame(_reading_frame)


func _draw_starfield() -> void:
	var scale := _starfield.size / Vector2(320, 240)
	_starfield.draw_rect(Rect2(Vector2.ZERO, _starfield.size), Color8(20, 17, 46))
	# Match console_starfield.h and retain the same pattern on resize.
	for index in 40:
		var key := ((index + 1) * 0x9e3779b9) & 0xffffffff
		key ^= key >> 16
		var point := Vector2(8 + ((key & 511) * 304 >> 9),
			4 + (((key >> 9) & 511) * 216 >> 9))
		var shade := (key >> 18) & 3
		var colour := Color8(70 + shade * 44, 105 + shade * 40, 144 + shade * 33)
		var side := 2 if shade == 3 else 1
		_starfield.draw_rect(Rect2(point * scale, Vector2.ONE * side * scale.y), colour)


func clear() -> void:
	for child: Node in get_children():
		remove_child(child)
		child.free()
	_layer_nodes.clear()
	_motes = null
	_starfield = null
	_tone = null
	_safe_scrim = null
	_selection.clear()
	visible = false


func presentation_state() -> Dictionary:
	return {
		"visible": visible,
		"layer_count": _layer_nodes.size(),
		"safe_rect": _reading_frame,
		"has_overview_tone": _tone != null,
		"has_text_safe_scrim": _safe_scrim != null,
		"has_starfield": _starfield != null,
		"ambient_motion": _motes != null and _motes.is_visible_in_tree(),
		"selection": _selection.duplicate(true),
	}

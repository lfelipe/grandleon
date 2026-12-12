# SPDX-License-Identifier: MIT
extends Control

const DISPLAY_FONT := preload("res://theme/fonts/NotoSerif-Bold.ttf")
const LIFE_MSEC := 980
const MAX_VISIBLE := 12

var _board: CanvasItem
var _labels: Array[Dictionary] = []
var _reduced_motion := false
var _text_scale := 1.0


func _ready() -> void:
	set_process(false)


func present(events: Array, board: CanvasItem, reduced_motion: bool, text_scale: float, translate: Callable) -> void:
	_board = board
	_reduced_motion = reduced_motion
	_text_scale = text_scale
	var now := Time.get_ticks_msec()
	for event: Dictionary in events:
		var cell := Vector2i(int(event.get("x", -1)), int(event.get("y", -1)))
		if cell.x < 0 or cell.y < 0:
			continue
		var outcome := _outcome(event, translate)
		if outcome.is_empty() or not board.outcome_cell_is_visible(cell):
			continue
		if _labels.size() == MAX_VISIBLE:
			_labels.pop_front()
		outcome["cell"] = cell
		outcome["started"] = now
		_labels.append(outcome)
	set_process(not _labels.is_empty())
	queue_redraw()


func clear() -> void:
	_labels.clear()
	set_process(false)
	queue_redraw()


func _outcome(event: Dictionary, translate: Callable) -> Dictionary:
	match String(event.get("kind", "")):
		"unit_damaged":
			var hp_lost := int(event.get("hp_lost", event.get("amount", 0)))
			if hp_lost == 0:
				return {"text": "0", "colour": Color("d9e9f1")}
			var big := hp_lost >= 8 or int(event.get("advantage", 0)) > 0
			return {
				"text": "−%d" % hp_lost,
				"colour": Color("ffd36e") if big else Color("ffb47e"),
				"emphasis": big,
			}
		"unit_restored":
			return {"text": "+%d" % int(event.get("amount", 0)), "colour": Color("94f5b3")}
		"attack_missed":
			var miss := String(translate.call("player.cinematic.miss")) if translate.is_valid() else "MISS"
			return {"text": miss, "colour": Color("d9e9f1")}
		"unit_endured":
			var endured := String(translate.call("player.combat.endured")) if translate.is_valid() else "ENDURED"
			return {"text": endured, "colour": Color("ffe18d")}
		"unit_defeated":
			var defeated := String(translate.call("player.cinematic.defeated")) if translate.is_valid() else "DEFEATED"
			return {"text": defeated, "colour": Color("ff856c"), "emphasis": true}
	return {}


func _process(_delta: float) -> void:
	var now := Time.get_ticks_msec()
	while not _labels.is_empty() and now - int(_labels[0].started) >= LIFE_MSEC:
		_labels.pop_front()
	set_process(not _labels.is_empty())
	queue_redraw()


func _draw() -> void:
	if not is_instance_valid(_board) or not _board.is_visible_in_tree():
		return
	var now := Time.get_ticks_msec()
	var font: Font = DISPLAY_FONT if DISPLAY_FONT != null else ThemeDB.fallback_font
	var font_size := roundi(24.0 * _text_scale)
	var to_local := get_global_transform().affine_inverse()
	var stacks := {}
	var stack_sizes := {}
	for label: Dictionary in _labels:
		stack_sizes[label.cell] = int(stack_sizes.get(label.cell, 0)) + 1
	for label: Dictionary in _labels:
		var cell: Vector2i = label.cell
		if not _board.outcome_cell_is_visible(cell):
			continue
		var at: Vector2 = to_local * _board.screen_position_for_outcome(cell)
		if not Rect2(Vector2.ZERO, size).has_point(at):
			continue
		var line := int(stacks.get(cell, 0))
		stacks[cell] = line + 1
		var progress := clampf(float(now - int(label.started)) / LIFE_MSEC, 0.0, 1.0)
		var pop := 1.0 if _reduced_motion else (1.0 + 0.18 * sin(minf(1.0, progress * 5.0) * PI))
		if label.get("emphasis", false):
			pop *= 1.35
		var draw_size := roundi(float(font_size) * pop)
		var bounce := clampf(progress * 2.2, 0.0, 1.0)
		var rise := 0.0 if _reduced_motion else 20.0 * progress + 25.0 * bounce * (1.0 - bounce) * 4.0
		var alpha := 1.0 if _reduced_motion else 1.0 - smoothstep(0.72, 1.0, progress)
		var text := String(label.text)
		var text_width := font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, draw_size).x
		at.x = clampf(at.x - text_width * 0.5, 5.0, maxf(5.0, size.x - text_width - 5.0))
		var line_height := font_size + 3
		var room := mini(int(stack_sizes[cell]) - 1, maxi(0, floori((size.y - font_size - 10.0) / line_height)))
		if line > room:
			continue
		var baseline := clampf(at.y - rise, font_size + 5.0 + room * line_height, maxf(font_size + 5.0, size.y - 5.0))
		at.y = baseline - line * line_height
		draw_string_outline(font, at, text, HORIZONTAL_ALIGNMENT_LEFT, -1, draw_size, 4, Color(0.035, 0.055, 0.08, alpha))
		draw_string(font, at, text, HORIZONTAL_ALIGNMENT_LEFT, -1, draw_size, Color(label.colour, alpha))

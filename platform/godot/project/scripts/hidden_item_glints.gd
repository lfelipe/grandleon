# SPDX-License-Identifier: MIT
extends Control

const FLASH_TIME := 0.55

var board: CanvasItem
var timers: Dictionary = {}
var random := RandomNumberGenerator.new()
var _motion_enabled := true
var _last_projected_anchor := Vector2(-99999.0, -99999.0)


func set_motion_enabled(enabled: bool) -> void:
	if _motion_enabled == enabled: return
	_motion_enabled = enabled
	_last_projected_anchor = Vector2(-99999.0, -99999.0)
	queue_redraw()


func set_cells(cells: Array) -> void:
	var next := {}
	for entry: Dictionary in cells:
		var cell := Vector2i(int(entry.x), int(entry.y))
		next[cell] = timers[cell] if timers.has(cell) else random.randf_range(0.9, 3.8)
	timers = next
	_last_projected_anchor = Vector2(-99999.0, -99999.0)
	set_process(not timers.is_empty())
	queue_redraw()


func _process(delta: float) -> void:
	if not _motion_enabled:
		if is_instance_valid(board) and board.visible and not timers.is_empty():
			var sample_cell: Vector2i = timers.keys()[0]
			var projected: Vector2 = board.screen_position_for_glint(sample_cell)
			if projected.distance_squared_to(_last_projected_anchor) > 0.25:
				_last_projected_anchor = projected
				queue_redraw()
		return
	var redraw := false
	for cell: Vector2i in timers:
		var time: float = timers[cell]
		var next := time - delta
		redraw = redraw or time <= FLASH_TIME or next <= FLASH_TIME
		timers[cell] = next if next > 0.0 else random.randf_range(2.8, 5.8)
	if redraw: queue_redraw()


func _draw() -> void:
	if not is_instance_valid(board) or not board.visible: return
	for cell: Vector2i in timers:
		var time: float = timers[cell]
		if (_motion_enabled and time > FLASH_TIME) or not board.cell_is_visible(cell): continue
		var point: Vector2 = get_global_transform().affine_inverse() * board.screen_position_for_glint(cell)
		if not Rect2(Vector2.ZERO, size).has_point(point): continue
		var strength := sin(PI * time / FLASH_TIME) if _motion_enabled else 1.0
		if _motion_enabled:
			draw_circle(point, 7.0, Color(1.0, 0.83, 0.40, strength * 0.16), true, -1.0, true)
		var shape := PackedVector2Array([
			point + Vector2(0, -6), point + Vector2(1, -1), point + Vector2(5, 0),
			point + Vector2(1, 1), point + Vector2(0, 6), point + Vector2(-1, 1),
			point + Vector2(-5, 0), point + Vector2(-1, -1),
		])
		draw_colored_polygon(shape, Color(1.0, 0.94, 0.67, strength * 0.90))
		shape.append(shape[0])
		draw_polyline(shape, Color(0.22, 0.15, 0.08, strength), 1.25, true)

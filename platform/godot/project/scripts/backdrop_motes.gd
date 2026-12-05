# SPDX-License-Identifier: MIT
extends Control

var _elapsed := 0.0


func _ready() -> void:
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE


func _process(delta: float) -> void:
	if is_visible_in_tree():
		_elapsed += delta
		queue_redraw()


func _draw() -> void:
	draw_motes(self, size, _elapsed)


static func draw_motes(canvas: CanvasItem, extent: Vector2, elapsed: float) -> void:
	# Keep the particles above the foreground and the dialogue text area.
	var radius := clampf(extent.y * 0.0016, 0.8, 2.0)
	for index in 12:
		var lane := fposmod(float(index) * 0.618, 1.0)
		var travel := fposmod(lane + elapsed * (0.034 + float(index % 3) * 0.006), 1.0)
		var wobble := sin(elapsed * 0.72 + float(index) * 2.3) * 0.013
		var height := 0.12 + 0.32 * fposmod(float(index) * 0.381 + 0.23, 1.0) + wobble
		var opacity := pow(sin(travel * PI), 2.0) * (0.18 + 0.14 * lane)
		canvas.draw_circle(Vector2(extent.x * travel, extent.y * height), radius * (0.72 + lane * 0.48),
			Color(0.98, 0.87, 0.65, opacity), true, -1.0, true)

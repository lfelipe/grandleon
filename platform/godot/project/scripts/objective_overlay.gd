# SPDX-License-Identifier: MIT
extends Node2D

var player: Node
var exits: Array[Vector2i] = []
var targets := {}
var drawn_exits: Array[Vector2i] = []
var drawn_targets := {}
var merchant_cell := Vector2i(-1, -1)
var drawn_merchant := false


func set_objectives(values: Array) -> void:
	exits.clear()
	targets.clear()
	drawn_exits.clear()
	drawn_targets.clear()
	for objective: Dictionary in values:
		if objective.get("side") != "first": continue
		match objective.get("kind"):
			"reach_tiles":
				for cell: Vector2i in objective.get("exit_tiles", []):
					if cell not in exits: exits.append(cell)
			"protect_target", "defeat_target":
				targets[int(objective.target_unit_id)] = objective.kind
	_refresh_processing()


func set_merchant(cell: Vector2i) -> void:
	merchant_cell = cell
	_refresh_processing()


func _refresh_processing() -> void:
	set_process(not exits.is_empty() or not targets.is_empty() or merchant_cell.x >= 0)
	queue_redraw()


func _ready() -> void:
	set_process(false)


func _process(_delta: float) -> void:
	queue_redraw()


func _draw() -> void:
	drawn_exits.clear()
	drawn_targets.clear()
	drawn_merchant = false
	if player == null or player.board == null or not player.board.is_visible_in_tree(): return
	if (player.battle_visual_visibility.is_empty() and not player.snapshot.has("player_sight")) or player.snapshot.get("outcome") != "ongoing": return
	if player._dialogue_visible() or player._stage_overview_active() or not player.combat_board_snapshots.is_empty(): return
	var board = player.board
	var view := get_viewport_rect().grow(16)
	if merchant_cell.x >= 0 and board.outcome_cell_is_visible(merchant_cell):
		var point: Vector2 = board.screen_position_for_ground(merchant_cell)
		if point.is_finite() and view.has_point(point):
			drawn_merchant = true
			_draw_badge(to_local(point), "merchant")
	for cell in exits:
		if not board.outcome_cell_is_visible(cell): continue
		var point: Vector2 = board.screen_position_for_ground(cell)
		if point.is_finite() and view.has_point(point):
			drawn_exits.append(cell)
			_draw_badge(to_local(point) + Vector2(-10, -5), "reach_tiles")
	if targets.is_empty(): return
	for unit: Dictionary in board.snapshot.get("units", []):
		var id := int(unit.id)
		if not targets.has(id) or not unit.get("on_board", false): continue
		if not board.outcome_cell_is_visible(Vector2i(unit.x, unit.y)): continue
		var point: Vector2 = board.screen_position_for_objective_unit(id)
		if point.is_finite() and view.has_point(point):
			drawn_targets[id] = targets[id]
			_draw_badge(to_local(point), targets[id])


var _badge_icons := {}
const BADGE_ICON_PATHS := {
	"reach_tiles": "res://art/icons/badge_reach.png",
	"protect_target": "res://art/icons/badge_protect.png",
	"defeat_target": "res://art/icons/badge_defeat.png",
	"merchant": "res://art/icons/badge_merchant.png",
}


func _badge_icon(kind: String) -> Texture2D:
	if not _badge_icons.has(kind):
		var path := String(BADGE_ICON_PATHS.get(kind, ""))
		_badge_icons[kind] = (
			ResourceLoader.load(path, "Texture2D") as Texture2D
			if not path.is_empty() and ResourceLoader.exists(path, "Texture2D")
			else null
		)
	return _badge_icons[kind] as Texture2D


func _draw_badge(at: Vector2, kind: String) -> void:
	var ink := Color("14232d")
	draw_circle(at, 13.0, ink, true, -1, true)
	var icon := _badge_icon(kind)
	if icon != null:
		draw_texture_rect(icon, Rect2(at - Vector2(10.5, 10.5), Vector2(21, 21)), false)
		return
	match kind:
		"reach_tiles":
			var gold := Color("ffdb83")
			draw_line(at + Vector2(-4, 7), at + Vector2(-4, -7), gold, 2, true)
			draw_colored_polygon(PackedVector2Array([at + Vector2(-4,-7), at + Vector2(7,-4), at + Vector2(-4,0)]), gold)
		"protect_target":
			var shield := PackedVector2Array([at + Vector2(-6,-6), at + Vector2(6,-6),
				at + Vector2(5,2), at + Vector2(0,7), at + Vector2(-5,2), at + Vector2(-6,-6)])
			draw_polyline(shield, Color("97ebdc"), 2, true)
		"defeat_target":
			draw_arc(at, 5, 0, TAU, 24, Color("ff9083"), 2, true)
			for axis: Vector2 in [Vector2.RIGHT, Vector2.LEFT, Vector2.UP, Vector2.DOWN]:
				draw_line(at + axis * 4, at + axis * 8, Color("ff9083"), 2, true)
		"merchant":
			var gold := Color("ffdb83")
			draw_colored_polygon(PackedVector2Array([at + Vector2(-4, -7), at + Vector2(4, -7),
				at + Vector2(2, -2), at + Vector2(6, 3), at + Vector2(4, 7), at + Vector2(-4, 7),
				at + Vector2(-6, 3), at + Vector2(-2, -2)]), gold)
			draw_line(at + Vector2(-3, -2), at + Vector2(3, -2), ink, 2, true)

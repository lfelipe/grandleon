# SPDX-License-Identifier: MIT
# The badges follow piles in the displayed snapshot, including after pickups.
extends Node2D
var player: Node
var drawn_cells: Array[Vector2i] = []
var drawn_categories := {}

func _process(_delta: float) -> void:
	if player == null or player.board == null or not player.board.is_visible_in_tree():
		if not drawn_cells.is_empty(): queue_redraw()
		return
	if player.board.snapshot.get("ground_items", []).is_empty() and drawn_cells.is_empty():
		return
	queue_redraw()

func _draw() -> void:
	drawn_cells.clear()
	drawn_categories.clear()
	if player == null or player.board == null or not player.board.is_visible_in_tree(): return
	if (player.battle_visual_visibility.is_empty() and not player.snapshot.has("player_sight")) or not player.combat_board_snapshots.is_empty(): return
	if player._dialogue_visible() or player._stage_overview_active(): return
	var view := get_viewport_rect().grow(18)
	var piles := {}
	for pile: Dictionary in player.board.snapshot.get("ground_items", []):
		var cell := Vector2i(int(pile.x), int(pile.y))
		if not player.board.outcome_cell_is_visible(cell): continue
		piles[cell] = int(piles.get(cell, 0)) | (2 if pile.get("category") == "weapon" else 1)
	for cell: Vector2i in piles:
		var point: Vector2 = player.board.screen_position_for_ground(cell)
		if not point.is_finite() or not view.has_point(point): continue
		drawn_cells.append(cell)
		drawn_categories[cell] = piles[cell]
		var at := to_local(point)
		var mixed: bool = piles[cell] == 3
		if piles[cell] & 1: _item_badge(at + Vector2(-8 if mixed else 0, 0))
		if piles[cell] & 2: _weapon_badge(at + Vector2(8 if mixed else 0, 0))

func _item_badge(at: Vector2) -> void:
	draw_circle(at, 9, Color("172730"), true, -1, true)
	var bottle := PackedVector2Array([at + Vector2(-2,-6), at + Vector2(2,-6), at + Vector2(2,-2),
		at + Vector2(5,2), at + Vector2(4,6), at + Vector2(-4,6), at + Vector2(-5,2), at + Vector2(-2,-2)])
	draw_colored_polygon(bottle, Color("a0e4c5"))
	draw_line(at + Vector2(-3,-6), at + Vector2(3,-6), Color("ffdb93"), 2)

func _weapon_badge(at: Vector2) -> void:
	draw_circle(at, 9, Color("172730"), true, -1, true)
	draw_colored_polygon(PackedVector2Array([at + Vector2(-3,1), at + Vector2(3,-6),
		at + Vector2(6,-7), at + Vector2(5,-3), at + Vector2(0,3)]), Color("d1e7ed"))
	draw_line(at + Vector2(-5,-1), at + Vector2(1,5), Color("ffcf78"), 2, true)
	draw_line(at + Vector2(-2,2), at + Vector2(-6,6), Color("ffcf78"), 2, true)

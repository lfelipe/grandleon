# SPDX-License-Identifier: MIT
extends SceneTree

const BoardOutcomes = preload("res://scripts/board_outcomes.gd")


class VisibleBoard extends Node2D:
	func outcome_cell_is_visible(cell: Vector2i) -> bool:
		return cell != Vector2i(2, 2)

	func screen_position_for_outcome(cell: Vector2i) -> Vector2:
		return Vector2(20, 20) + Vector2(cell) * 40.0


func _init() -> void:
	call_deferred("_run")


func _run() -> void:
	var board := VisibleBoard.new()
	root.add_child(board)
	var overlay := BoardOutcomes.new()
	root.add_child(overlay)
	overlay.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var translate := func(key: String) -> String: return key.get_slice(".", 2).to_upper()
	overlay.present([
		{"kind": "unit_damaged", "x": 0, "y": 0, "amount": 4},
		{"kind": "unit_endured", "x": 0, "y": 0},
		{"kind": "unit_damaged", "x": 1, "y": 0, "amount": 6, "hp_lost": 2},
		{"kind": "unit_damaged", "x": 0, "y": 1, "amount": 6, "hp_lost": 0},
		{"kind": "unit_endured", "x": 0, "y": 1},
		{"kind": "unit_restored", "x": 1, "y": 1, "amount": 3},
		{"kind": "attack_missed", "x": 2, "y": 1},
		{"kind": "unit_damaged", "x": 2, "y": 2, "amount": 5},
	], board, true, 1.4, translate)
	var visible: Array = overlay._labels.map(func(row: Dictionary) -> String: return row.text)
	if visible != ["−4", "ENDURED", "−2", "ENDURED", "+3", "MISS"]:
		push_error("board outcomes must show HP loss, preserve endurance and omit concealed recipients: %s" % [visible])
		quit(1)
		return
	await process_frame
	for row: Dictionary in overlay._labels:
		row.started -= BoardOutcomes.LIFE_MSEC + 1
	overlay._process(0.0)
	if not overlay._labels.is_empty() or overlay.is_processing():
		push_error("expired outcomes must leave no overlay work")
		quit(1)
		return
	print("BOARD_OUTCOMES_PASS")
	quit()

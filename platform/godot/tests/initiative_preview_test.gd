# SPDX-License-Identifier: MIT
extends SceneTree

const ProjectLibrary = preload("res://scripts/creator/project_library.gd")


func _init() -> void:
	call_deferred("_run")


func _run() -> void:
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var source: Dictionary = JSON.parse_string(
		FileAccess.get_file_as_string("res://content/templates/starter_campaign.json")
	)
	var flow: Dictionary = source.campaigns[0].flow
	flow.entryNodeId = "first_battle"
	flow.nodes.remove_at(0)
	var encounter: Dictionary = flow.nodes[0]
	encounter.turnOrder = "initiative"
	source.classes[0].baseStats.speed = 12
	encounter.placements[2].name = "Hidden Raider"
	encounter.placements[3].name = "Open Raider"
	source.maps[0].visualVisibility = {
		"revealRadius": 1,
		"hiddenCells": [{"x": 6, "y": 1}],
	}
	var compiled: Dictionary = compiler.compile_source_json(
		JSON.stringify(ProjectLibrary.new()._integer_numbers(source))
	)
	if not compiled.get("ok", false):
		_fail("initiative campaign did not compile: %s" % compiled.get("diagnostics", []))
		return
	root.get_node("LaunchContext").stage_package(compiled.package, "first_adventure", true, 1, "", "", "en")
	var player = load("res://main.tscn").instantiate()
	root.add_child(player)
	var deadline := Time.get_ticks_msec() + 15000
	var started_battle := false
	while Time.get_ticks_msec() < deadline and not player.initiative_label.visible:
		if player._management_visible() and not started_battle:
			var proceed := InputEventKey.new()
			proceed.keycode = KEY_ENTER
			proceed.ctrl_pressed = true
			proceed.pressed = true
			player._input(proceed)
			started_battle = true
		await process_frame
	if not player.initiative_label.visible:
		_fail("normal launch did not display the initiative preview")
		return
	var ids: Array = player.snapshot.get("upcoming_initiative", [])
	var hidden_id := 0
	var open_id := 0
	for id: int in ids:
		var unit: Dictionary = player._unit_by_id(id)
		if unit.name == "Hidden Raider":
			hidden_id = id
		elif unit.name == "Open Raider":
			open_id = id
	if ids.size() != 3 or hidden_id == 0 or open_id == 0:
		_fail("the native bridge did not publish all three scheduled actors")
		return
	if "Hidden Raider" in player.initiative_label.text or "Open Raider" not in player.initiative_label.text:
		_fail("the initiative HUD must show visible actors and keep covered actors private")
		return
	var threat: Array = player.session.query_tiles("threat", open_id, 0)
	if threat.is_empty() or not player.session.query_tiles("threat", 0, 0).is_empty():
		_fail("the native query must provide threat tiles for a scheduled enemy")
		return
	var visibility: Dictionary = player.battle_visual_visibility.duplicate()
	visibility.recovered_positions = [{"x": 6, "y": 1}]
	player.board.set_visual_visibility(visibility)
	await process_frame
	await process_frame
	if "Hidden Raider" not in player.initiative_label.text:
		_fail("the initiative HUD did not update after room exploration")
		return
	print("Initiative order, visible names, room reveal, and the native threat query passed")
	player.set_process(false)
	player.session.stop()
	player.session = null
	player.queue_free()
	await process_frame
	await process_frame
	root.get_node("PCAudio").request_quit()


func _fail(message: String) -> void:
	push_error(message)
	root.get_node("PCAudio").request_quit(1)

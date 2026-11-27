# SPDX-License-Identifier: MIT
extends SceneTree

const Library = preload("res://scripts/creator/project_library.gd")
var failure := false

func _init() -> void:
	call_deferred("_run")


func _wait_for(predicate: Callable) -> bool:
	var deadline := Time.get_ticks_msec() + 9000
	while not predicate.call() and Time.get_ticks_msec() < deadline:
		await process_frame
	return predicate.call()


func _run() -> void:
	var source: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(
		"res://content/templates/starter_campaign.json"
	))
	var flow: Dictionary = source.campaigns[0].flow
	flow.entryNodeId = "first_battle"
	flow.nodes.remove_at(0)
	var battle: Dictionary = flow.nodes[0]
	for foe: Dictionary in battle.placements.slice(2): foe.behavior = "hold"
	source.maps[0].terrain.fill("grass")
	source.dialogues.append({
		"id": "gate_signal", "name": "A Signal",
		"lines": [{"speaker": "Scout", "text": "A lantern blinks."}],
	})
	battle.entryAreas = [{"id": "approach", "name": "Approach to the gates",
		"tiles": [{"x": 2, "y": 1}, {"x": 2, "y": 4}], "dialogueId": "gate_signal",
		"wavePlacementIds": ["raider_south"]}]
	var routes := [
		["north_gate", "aren", 1, "North Gate"],
		["south_gate", "mira", 4, "South Gate"],
	]
	battle.objectiveIds = []
	battle.transitions = []
	flow.nodes.pop_back()
	for entry: Array in routes:
		var id: String = entry[0]
		source.objectives.append({"id": id, "name": entry[3], "kind": "reachTiles", "side": "first",
			"targetPlacementId": entry[1], "exitTiles": [{"x": 0, "y": entry[2]}]})
		battle.objectiveIds.append(id)
		battle.transitions.append({"id": id + "_route", "targetNodeId": id + "_ending", "priority": battle.transitions.size(),
			"when": {"kind": "objectiveResult", "objectiveId": id, "result": "victory"}})
		source.dialogues.append({"id": id + "_farewell", "name": entry[3],
			"lines": [{"speaker": "Scout", "text": "We escaped through the " + entry[3] + "."}]})
		flow.nodes.append({"id": id + "_ending", "name": entry[3], "kind": "terminal",
			"dialogueIds": [id + "_farewell"], "transitions": []})
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var compiled: Dictionary = compiler.compile_source_json(JSON.stringify(Library.new()._integer_numbers(source)))
	if not compiled.ok:
		_fail("entry fixture did not compile: " + str(compiled.diagnostics))
		return
	for players in [1, 2]:
		await _play(compiled.package, players)
		if failure: return
	print("ENTRY_AREAS_PASS solo_north=true coop_south=true dialogue_once=true wave_once=true")
	root.get_node("PCAudio").request_quit(0)


func _play(package: PackedByteArray, players: int) -> void:
	root.get_node("LaunchContext").stage_package(package, "first_adventure", true, players, "", "", "en")
	var player = load("res://main.tscn").instantiate()
	root.add_child(player)
	if not await _wait_for(func() -> bool: return not player.snapshot.is_empty() or player._management_visible()):
		_fail("entry fixture did not reach the board")
		return
	if player._management_visible(): player.session.submit_management("proceed", 0, 0, 0)
	if not await _wait_for(func() -> bool: return not player.snapshot.is_empty()):
		_fail("entry fixture did not reach the board after management")
		return
	player.board.finish_stage_overview()
	var hero: Dictionary = player.board.unit_at(Vector2i(1, 1 if players == 1 else 4))
	var y := int(hero.y)
	var id := int(hero.id)
	var foes := func() -> int:
		return player.snapshot.units.filter(func(unit: Dictionary) -> bool: return unit.side == "second" and unit.on_board).size()
	var before: int = foes.call()
	player._submit("move", id, 0, Vector2i(2, y))
	if not await _wait_for(func() -> bool: return foes.call() == before + 1 and player._dialogue_visible()):
		_fail("entry did not release its wave and begin the conversation")
		return
	if not "A lantern blinks." in player.dialogue_text.text:
		_fail("entry did not show the authored conversation")
		return
	player._advance_dialogue()
	for x in [1, 2, 0]:
		var active_round := int(player.snapshot.round)
		for unit: Dictionary in player.snapshot.units:
			if unit.side == "first" and unit.on_board and not unit.has_acted:
				player._submit("wait", int(unit.id))
		if not await _wait_for(func() -> bool: return player.snapshot.active_side == "first" and int(player.snapshot.round) > active_round):
			_fail("the next round did not open")
			return
		player._submit("move", id, 0, Vector2i(x, y))
		if not await _wait_for(func() -> bool: return int(player._unit_by_id(id).get("x", -1)) == x):
			_fail("a legal route move was refused")
			return
		if x != 0 and (player._dialogue_visible() or foes.call() != before + 1):
			_fail("re-entering the area repeated its conversation or wave")
			return
	if not await _wait_for(func() -> bool: return player.final_outcome == "first_side_won"):
		_fail("the selected exit did not complete the encounter")
		return
	var expected := "North Gate" if players == 1 else "South Gate"
	if not await _wait_for(func() -> bool: return ("We escaped through the " + expected) in player.dialogue_text.text):
		_fail("the selected exit did not lead to the " + expected + " ending")
		return
	player.set_process(false)
	player.session.stop()
	player.session = null
	player.queue_free()
	await process_frame


func _fail(message: String) -> void:
	failure = true
	push_error(message)
	root.get_node("PCAudio").request_quit(1)

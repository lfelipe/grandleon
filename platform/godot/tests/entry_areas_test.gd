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
		"lines": [{"speaker": "Scout", "text": "A lantern blinks. " + "Keep to the river until you reach the gate. ".repeat(21) + "Wait for my signal."}],
	})
	battle.entryAreas = [{"id": "approach", "name": "Approach to the gates",
		"tiles": [{"x": 2, "y": 1}, {"x": 2, "y": 4}], "dialogueId": "gate_signal",
		"wavePlacementIds": ["raider_south"]}]
	var routes := [
		["north_gate", "aren", 1, "North Gate"],
		["south_gate", "mira", 4, "South Gate"],
	]
	source.objectives.append({"id": "guard_aren", "name": "Guard Aren", "kind": "protectTarget", "side": "first", "targetPlacementId": "aren"})
	source.objectives.append({"id": "fell_raider", "name": "Fell Raider", "kind": "defeatTarget", "side": "first", "targetPlacementId": "raider_north"})
	battle.objectiveIds = ["guard_aren", "fell_raider"]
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
	if player.board.has_method("finish_stage_overview"): player.board.finish_stage_overview()
	if DisplayServer.get_name() != "headless":
		player._set_graphics_profile("pixel" if players == 2 else "voxel-sprites")
		if not await _wait_for(func(): return player.objective_overlay.drawn_exits.size() == 2 and player.objective_overlay.drawn_targets.size() == 2):
			_fail("the active native battle must show both exits, a shield, and a defeat target")
			return
		var mask := {"hidden_cells": [int(player.snapshot.width), int(player.snapshot.width) + 6], "reveal_radius": 0}
		player.board.set_visual_visibility(mask)
		if not await _wait_for(func(): return Vector2i(0, 1) not in player.objective_overlay.drawn_exits and player.objective_overlay.drawn_targets.size() == 1):
			_fail("concealed objective exits must stay hidden")
			return
		if players == 1:
			# Leave one room explored and one covered with no friendly still
			# standing in either. Recovery positions do not include this visit.
			player.battle_visual_visibility = mask
			var visibility: GrandleonVisualVisibility = player.board.visual_visibility_state()
			visibility.reveal_from_positions([{"x": 0, "y": 1}])
			visibility.advance(0.0, false)
			for profile in ["pixel", "voxel-sprites", "pixel"]:
				player._set_graphics_profile(profile)
				if (
					not player.board.cell_is_visible(Vector2i(0, 1))
					or player.board.cell_is_visible(Vector2i(6, 1))
					or player.hidden_item_glints.board != player.board
				):
					_fail("renderer switch must retain explored cells, hidden cells and glint binding")
					return
			player.battle_visual_visibility = {}
		player.board.set_visual_visibility(player.battle_visual_visibility)
		await _wait_for(func(): return player.objective_overlay.drawn_exits.size() == 2 and player.objective_overlay.drawn_targets.size() == 2)
		for argument: String in OS.get_cmdline_user_args():
			if argument.begins_with("--objective-capture="):
				await _wait_for(func(): return player.toast_label.modulate.a < 0.01)
				await RenderingServer.frame_post_draw
				var path := argument.trim_prefix("--objective-capture=")
				root.get_texture().get_image().save_png(path.get_basename() + "-%dp.png" % players)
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
	player.mobile_dialogue_panel.size.x = 660
	player.dialogue_text.add_theme_font_size_override("normal_font_size", 35)
	await process_frame
	await process_frame
	var scroll: VScrollBar = player.dialogue_text.get_v_scroll_bar()
	if player.dialogue_portrait.visible or scroll.max_value <= scroll.page or not player.dialogue_hint.text.contains("▼"):
		_fail("an unillustrated long line must reclaim its portrait column and show continuation")
		return
	for argument: String in OS.get_cmdline_user_args():
		if argument.begins_with("--capture=") and players == 1 and DisplayServer.get_name() != "headless":
			await RenderingServer.frame_post_draw
			if root.get_texture().get_image().save_png(argument.trim_prefix("--capture=")) != OK:
				_fail("the over-board story page could not be captured")
				return
	var opening_index := int(player.dialogue_index)
	var pages := 0
	while scroll.value + scroll.page < scroll.max_value - 1 and pages < 50:
		var previous := scroll.value
		if pages % 2 == 0:
			var confirm := InputEventKey.new()
			confirm.keycode = KEY_ENTER
			player._handle_key(confirm)
		else:
			player._mobile_tap(Vector2.ZERO)
		if player.dialogue_index != opening_index or scroll.value <= previous or scroll.value - previous > scroll.page + 1:
			_fail("confirm and tap must read each viewport without consuming the queued event")
			return
		pages += 1
	if pages < 1 or pages >= 50:
		_fail("dialogue pagination must reach the final line")
		return
	player._advance_dialogue()
	var rewards := []
	for i in 14:
		rewards.append({"name": "Guard [%d]" % i, "xp": 12, "level": 2, "leveled_up": i % 2 == 0})
	player._handle_event({"type": "battle_rewards", "rewards": rewards})
	await process_frame
	await process_frame
	if not player.dialogue_text.get_parsed_text().contains("Guard [13]") or not player.dialogue_text.get_parsed_text().contains("Level 2 reached") or scroll.max_value <= scroll.page:
		_fail("the narrow reward table must retain every name, XP and level and allow paging")
		return
	pages = 0
	while player._dialogue_visible() and pages < 50:
		player._advance_dialogue()
		pages += 1
	if pages < 2 or player._dialogue_visible():
		_fail("reward pages must reach the final recipient and return to the board")
		return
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

# SPDX-License-Identifier: MIT
extends SceneTree

const Library = preload("res://scripts/creator/project_library.gd")

func _init() -> void:
	call_deferred("_run")


func _wait_for(predicate: Callable) -> bool:
	var deadline := Time.get_ticks_msec() + 8000
	while not predicate.call() and Time.get_ticks_msec() < deadline:
		await process_frame
	return predicate.call()


func _run() -> void:
	var source: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(
		"res://content/templates/starter_campaign.json"
	))
	source.allowBattleRetry = true
	source.battleCloseups = false
	source.classes[0].baseStats.health = 1
	source.classes[2].baseStats.strength = 40
	source.weapons[2].accuracy = 100
	var flow: Dictionary = source.campaigns[0].flow
	flow.entryNodeId = "first_battle"
	flow.nodes.remove_at(0)
	var battle: Dictionary = flow.nodes[0]
	battle.deployment = {"id": "camp", "tiles": [{"x": 1, "y": 1}, {"x": 2, "y": 1}]}
	battle.placements[2].x = 3
	battle.placements[2].behavior = "hold"
	source.maps[0].visualVisibility = {"revealRadius": 0, "hiddenCells": [{"x": 6, "y": 4}]}
	source.objectives.append({
		"id": "guard_aren", "kind": "protectTarget", "side": "first",
		"name": "Protect Aren", "targetPlacementId": "aren",
	})
	battle.objectiveIds = ["guard_aren", "defeat_all_opponents"]
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var compiled: Dictionary = compiler.compile_source_json(JSON.stringify(Library.new()._integer_numbers(source)))
	if not compiled.ok:
		_fail("retry fixture did not compile: " + str(compiled.diagnostics))
		return
	root.get_node("LaunchContext").stage_package(compiled.package, "first_adventure", true, 2, "", "", "en")
	var player = load("res://main.tscn").instantiate()
	root.add_child(player)
	if not await _wait_for(func() -> bool: return player.snapshot.get("deploying", false) or player._management_visible()):
		_fail("preview did not reach deployment management")
		return
	if player._management_visible(): player.session.submit_management("proceed", 0, 0, 0)
	if not await _wait_for(func() -> bool: return player.snapshot.get("deploying", false)):
		_fail("preview did not reach native deployment")
		return
	player.board.finish_stage_overview()
	if not await _wait_for(func() -> bool: return player.scout_button.visible):
		_fail("deployment does not offer scouting")
		return
	player.scout_button.pressed.emit()
	player._move_cursor(0, Vector2i(6, 4) - Vector2i(player.seats[0].cursor))
	if not player.scouting or player.unit_name.text != "Unexplored tile":
		_fail("scouting exposes a covered enemy")
		return
	player._move_cursor(0, Vector2i(3, 1) - Vector2i(player.seats[0].cursor))
	var enemy_label: String = player.unit_name.text
	player._accept_at(0)
	if "Raider" not in enemy_label or player.selected_units[0] != 0 or player._submit("begin") != 0:
		_fail("scouting must inspect a visible enemy without starting a command")
		return
	var next_request: int = player.next_request_id
	player._cycle_unit(0, 1)
	player._cycle_mode(0, 1)
	player._wait_selected(0)
	if player.selected_units[0] != 0 or player.unit_name.text != enemy_label or player.next_request_id != next_request:
		_fail("deployment scout shortcuts must leave inspection read-only")
		return
	player.scout_button.pressed.emit()
	var aren: Dictionary = player.board.unit_at(Vector2i(1, 1))
	player._submit("deploy", int(aren.id), 0, Vector2i(2, 1))
	if not await _wait_for(func() -> bool: return int(player._unit_by_id(int(aren.id)).get("x", -1)) == 2):
		_fail("leaving scouting did not restore placement")
		return
	player._submit("begin")
	if not await _wait_for(func() -> bool: return not player.snapshot.get("deploying", true)):
		_fail("deployment could not be finalized")
		return
	var opening: Dictionary = player.snapshot.duplicate(true)
	for unit: Dictionary in opening.units:
		if unit.side == "first" and unit.on_board:
			player._submit("wait", int(unit.id))
	if not await _wait_for(func() -> bool: return player.retry_panel.visible):
		_fail("defeat did not offer the authored retry")
		return
	var retry_focus := root.gui_get_focus_owner()
	player._mobile_back()
	if not player._session_menu_visible() or player.session_menu_layer.get_index() <= player.retry_panel.get_index():
		_fail("Android Back must put the session menu above the retry decision")
		return
	var back := InputEventKey.new()
	back.keycode = KEY_ESCAPE
	back.pressed = true
	player._input(back)
	if player._session_menu_visible() or not player.retry_panel.visible or player.retry_votes[0] or player.retry_votes[1] or root.gui_get_focus_owner() != retry_focus:
		_fail("closing the top session menu must return to an unanswered retry decision")
		return
	player.retry_buttons[0].pressed.emit()
	await process_frame
	if not player.retry_panel.visible or not player.retry_votes[0] or player.snapshot.get("outcome") == "ongoing":
		_fail("one vote must never restart a two-player battle")
		return
	player.retry_buttons[1].pressed.emit()
	if not await _wait_for(func() -> bool: return player.snapshot.get("outcome") == "ongoing"):
		_fail("the second vote did not restart the battle")
		return
	if player.snapshot != opening or player.retry_panel.visible:
		_fail("retry did not restore the exact opening formation and statistics")
		return
	player.set_process(false)
	player.session.stop()
	player.session = null
	player.queue_free()
	await process_frame
	if not await _verify_local(compiled.package):
		return
	if not await _verify_lan(compiled.package):
		return
	print("RETRY_SCOUT_PASS covered_inspection=true read_only=true coop_votes=2 same_opening=true local_resume=true lan_resume=true")
	root.get_node("PCAudio").request_quit(0)


func _verify_local(package: PackedByteArray) -> bool:
	var adapter := load("res://scripts/local_campaign.gd")
	var directory := ProjectSettings.globalize_path("user://retry-local-%d" % Time.get_ticks_usec())
	var game = adapter.new()
	if not game.start_package(package, "first_adventure", 2, directory, "en"):
		_fail("could not start local retry recovery fixture")
		return false
	var state := {"game": game, "snapshot": {}, "retry": false}
	var poll := func() -> void:
		for event: Dictionary in state.game.poll():
			match event.type:
				"management": state.game.submit_management("proceed")
				"battle_begins", "snapshot", "deployment_begins": state.snapshot = event.snapshot
				"battle_retry": state.retry = true
	if not await _wait_for(func() -> bool:
		poll.call()
		return state.snapshot.get("deploying", false)
	):
		_fail("local session never reached deployment")
		return false
	for unit: Dictionary in state.snapshot.units:
		if unit.side == "first" and unit.player == 1:
			game.submit_intent("deploy", int(unit.id), 0, 2, 1, 0, 1)
			break
	game.submit_intent("begin", 0, 0, 0, 0, 0, 2)
	if not await _wait_for(func() -> bool:
		poll.call()
		return not state.snapshot.get("deploying", true)
	):
		_fail("local session could not begin the deployed battle")
		return false
	var opening: Dictionary = state.snapshot.duplicate(true)
	var request := 3
	for unit: Dictionary in opening.units:
		if unit.side != "first" or not unit.on_board: continue
		game.submit_intent("wait", int(unit.id), 0, 0, 0, 0, request)
		request += 1
	if not await _wait_for(func() -> bool:
		poll.call()
		return state.retry
	):
		_fail("local session did not offer retry")
		return false
	game.stop()
	game = adapter.new()
	if not game.start_package(package, "first_adventure", 2, directory, "en"):
		_fail("could not reopen before deciding on retry")
		return false
	state.game = game
	state.snapshot = {}
	state.retry = false
	if not await _wait_for(func() -> bool:
		poll.call()
		return not state.game.is_restoring() and state.retry
	):
		_fail("local recovery omitted the pending retry decision")
		return false
	game.submit_intent("retry_battle")
	if not await _wait_for(func() -> bool:
		poll.call()
		return state.snapshot == opening
	):
		_fail("local retry failed to return to the deployed opening")
		return false
	var saved: Dictionary = game.checkpoints.read(0)
	var commands: Array = saved.get("commands", [])
	if commands.map(func(command: Dictionary) -> String: return command.kind) != ["deploy", "begin"]:
		_fail("local retry must keep a replayable deployment and discard the defeated attempt")
		return false
	game.stop()
	return true


func _verify_lan(package: PackedByteArray) -> bool:
	var transport = load("res://scripts/network/lan_session.gd")
	var adapter = load("res://scripts/network/lan_campaign.gd")
	var host = transport.new()
	var guest = transport.new()
	var directory := "user://retry-lan-" + str(Time.get_ticks_usec())
	host.storage_root = directory + "/host"
	guest.storage_root = directory + "/guest"
	root.add_child(host)
	root.add_child(guest)
	var port := 51000 + OS.get_process_id() % 1000 * 2
	if not host.host(package, "first_adventure", "Retry Test", "", port, port + 1):
		_fail("could not start the real LAN host")
		return false
	guest.join("127.0.0.1", port)
	if not await _wait_for(func() -> bool: return host.connected and guest.connected):
		_fail("could not connect the real LAN peer")
		return false
	var server = adapter.new(host)
	var client = adapter.new(guest)
	var save_root := ProjectSettings.globalize_path(directory + "/campaign")
	server.start_package(package, "first_adventure", 2, save_root, "en")
	client.start_package(package, "first_adventure", 2, "", "en")
	var pump := func() -> void:
		for event: Dictionary in server.poll():
			if event.get("type") == "management": server.submit_management("proceed")
		client.poll()
	if not await _wait_for(func() -> bool:
		pump.call()
		return server._snapshot.get("deploying", false) and client._snapshot.get("deploying", false)
	):
		_fail("both LAN players must reach deployment")
		return false
	var aren: Dictionary = {}
	for unit: Dictionary in server._snapshot.units:
		if unit.side == "first" and unit.player == 1: aren = unit
	server.submit_intent("deploy", int(aren.id), 0, 2, 1, 0, 1)
	if not await _wait_for(func() -> bool:
		pump.call()
		return server._journal.size() == 1
	):
		_fail("LAN deployment was not recorded")
		return false
	server.submit_intent("begin", 0, 0, 0, 0, 0, 2)
	if not await _wait_for(func() -> bool:
		pump.call()
		return not client._snapshot.get("deploying", true) and server._journal.size() == 2
	):
		_fail("LAN opening was not recorded")
		return false
	var opening: Dictionary = server._snapshot.duplicate(true)
	for unit: Dictionary in opening.units:
		if unit.side != "first" or not unit.on_board: continue
		var owner = server if int(unit.player) == 1 else client
		owner.submit_intent("wait", int(unit.id), 0, 0, 0, 0, 3)
	if not await _wait_for(func() -> bool:
		pump.call()
		return client._bootstrap.has("battle_retry")
	):
		_fail("the LAN guest never received the defeat decision")
		return false
	client.vote_retry(true)
	if not await _wait_for(func() -> bool:
		pump.call()
		return bool(server._bootstrap.get("battle_retry", {}).get("votes", [false, false])[1])
	):
		_fail("the LAN host did not receive the guest vote")
		return false
	if server._snapshot.get("outcome") == "ongoing":
		_fail("one LAN vote restarted the battle")
		return false
	server.vote_retry(true)
	if not await _wait_for(func() -> bool:
		pump.call()
		return server._snapshot == opening and client._snapshot == opening
	):
		_fail("both LAN players did not recover the exact opening state")
		return false
	if server._journal.size() != 2 or not server.save_checkpoint(1) or not server.load_checkpoint(1):
		_fail("retry did not trim the LAN save to its original deployment")
		return false
	if not await _wait_for(func() -> bool:
		pump.call()
		return not server.is_restoring() and client._state_generation == server._state_generation and client._snapshot == opening
	):
		_fail("a saved retry could not resume on the same opening snapshot")
		return false
	for unit: Dictionary in opening.units:
		if unit.side != "first" or not unit.on_board: continue
		var owner = server if int(unit.player) == 1 else client
		owner.submit_intent("wait", int(unit.id), 0, 0, 0, 0, 4)
	if not await _wait_for(func() -> bool:
		pump.call()
		return client._bootstrap.has("battle_retry")
	):
		_fail("the shared battle did not offer the second defeat decision")
		return false
	client.vote_retry(false)
	if not await _wait_for(func() -> bool:
		pump.call()
		return server._bootstrap.has("campaign_ended") and client._bootstrap.has("campaign_ended")
	):
		_fail("accepting defeat did not finish the shared campaign")
		return false
	if server.checkpoints.exists(0) or server.checkpoint_save_ready() or not server.checkpoints.exists(1):
		_fail("a finished LAN campaign must clear its automatic replay and keep manual saves")
		return false
	server.stop()
	client.stop()
	host.queue_free()
	guest.queue_free()
	await process_frame
	return true


func _fail(message: String) -> void:
	push_error(message)
	root.get_node("PCAudio").request_quit(1)

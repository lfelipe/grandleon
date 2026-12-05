# SPDX-License-Identifier: MIT
extends SceneTree

# Drives the production scene and authoritative session. No synthetic board,
# edited HP, presentation plan, or timing overrides enter this recording.
const ROWAN := 7543913367842920562
const TARGET := 7878946346193111832
var player
var output_dir := ""
var evidence: Dictionary = {"renderer": "Godot", "campaign": "steel_and_cedar", "players": 1}

func _init() -> void:
	call_deferred("_run")

func _run() -> void:
	var recording_movie := OS.has_feature("movie") or "--write-movie" in OS.get_cmdline_args()
	var skip_closeup := "--skip-close-up" in OS.get_cmdline_user_args()
	for argument: String in OS.get_cmdline_user_args():
		if argument.begins_with("--capture-dir="):
			output_dir = argument.trim_prefix("--capture-dir=")
	if output_dir.is_empty():
		_fail("--capture-dir is required")
		return
	player = load("res://main.tscn").instantiate()
	root.add_child(player)
	current_scene = player
	var deadline := create_timer(180.0)
	while player.snapshot.is_empty() or player._dialogue_visible():
		if deadline.time_left <= 0.0:
			_fail("normal campaign opening timed out")
			return
		if player._dialogue_visible():
			var confirm := InputEventKey.new()
			confirm.keycode = KEY_ENTER
			confirm.pressed = true
			player._input(confirm)
			await create_timer(0.15).timeout
		await process_frame
	if int(player.snapshot.width) != 8 or int(player.snapshot.height) != 6:
		_fail("capture must use authored 8x6 Bell Orchard")
		return
	var units: Array = player.snapshot.units
	var live_units := 0
	for unit: Dictionary in units:
		if unit.on_board:
			live_units += 1
	if live_units != 5:
		_fail("normal 1P opening must keep all five authored units")
		return
	var rowan: Dictionary = player._unit_by_id(ROWAN)
	var target: Dictionary = player._unit_by_id(TARGET)
	if rowan.is_empty() or target.is_empty() or Vector2i(int(rowan.x), int(rowan.y)) != Vector2i(1, 2) or Vector2i(int(target.x), int(target.y)) != Vector2i(5, 1):
		_fail("authored combatants/positions do not match console capture")
		return
	evidence["before"] = player.snapshot.duplicate(true)
	player.seats[0].cursor = Vector2i(1, 2)
	player.board.set_seats(player.seats)
	while player._stage_overview_active() or player.stage_overview_pending:
		if deadline.time_left <= 0.0:
			_fail("stage overview did not settle")
			return
		await process_frame
	player._accept_at(0)
	await create_timer(1.0).timeout
	FileAccess.open(output_dir.path_join("ready"), FileAccess.WRITE).store_string("ready")
	while not recording_movie and not FileAccess.file_exists(output_dir.path_join("recording")):
		await process_frame
	evidence["first_movie_frame"] = Engine.get_process_frames()
	var began := Time.get_ticks_msec()
	await create_timer(1.0).timeout
	if recording_movie:
		evidence["move_movie_frame"] = Engine.get_process_frames()
	else:
		evidence["move_at_seconds"] = float(Time.get_ticks_msec() - began) / 1000.0
	player.seats[0].cursor = Vector2i(4, 1)
	player.board.set_seats(player.seats)
	player._accept_at(0)
	deadline = create_timer(15.0)
	while true:
		await process_frame
		rowan = player._unit_by_id(ROWAN)
		if int(rowan.x) == 4 and int(rowan.y) == 1 and not player.board._unit_motion_states.has(ROWAN):
			break
		if deadline.time_left <= 0.0:
			_fail("authoritative move or full walk animation did not settle")
			return
	var forecast: Dictionary = player.session.forecast_attack(ROWAN, TARGET)
	if not bool(forecast.get("available", false)) or int(forecast.damage) != 6 or int(forecast.hit_chance) != 100 or int(forecast.counter_damage) != 1:
		_fail("real forecast differs from matched 6 damage / 1 counter")
		return
	evidence["forecast"] = forecast
	# Select the production Attack option. Its native target auto-focus and HP
	# forecast stay visible before the ordinary confirm commits the command.
	player._activate_action_popup(0)
	if Vector2i(player.seats[0].cursor) != Vector2i(5, 1):
		_fail("production Attack did not focus the matched enemy")
		return
	await create_timer(0.75).timeout
	if recording_movie:
		evidence["attack_movie_frame"] = Engine.get_process_frames()
	else:
		evidence["attack_at_seconds"] = float(Time.get_ticks_msec() - began) / 1000.0
	var before_health := _board_health()
	var final_health: Array[int] = [int(forecast.attacker_health_after), int(forecast.target_health_after)]
	player._accept_at(0)
	deadline = create_timer(30.0)
	if player.battle_closeups_enabled:
		while not player.combat_cinematic.is_active():
			await process_frame
			if deadline.time_left <= 0.0:
				_fail("real accepted attack did not enter its production close-up")
				return
		while player.combat_cinematic.is_active():
			if _board_health() != before_health:
				_fail("board HP changed before the close-up finished")
				return
			if skip_closeup:
				player.combat_cinematic.skip_exchange()
				break
			await process_frame
			if deadline.time_left <= 0.0:
				_fail("normal-speed combat close-up did not finish")
				return
	else:
		while _board_health() != final_health:
			await process_frame
			if player.combat_cinematic.is_active() or deadline.time_left <= 28.0:
				_fail("combat must settle on the board without a close-up")
				return
	if _board_health() != final_health:
		_fail("board HP did not catch up when the combat presentation ended")
		return
	evidence["after"] = player.snapshot.duplicate(true)
	rowan = player._unit_by_id(ROWAN)
	target = player._unit_by_id(TARGET)
	if int(rowan.health) != int(forecast.attacker_health_after) or int(target.health) != int(forecast.target_health_after):
		_fail("settled HP disagrees with authoritative forecast")
		return
	await create_timer(1.0).timeout
	if not recording_movie:
		evidence["duration_seconds"] = float(Time.get_ticks_msec() - began) / 1000.0
	evidence["last_movie_frame"] = Engine.get_process_frames()
	FileAccess.open(output_dir.path_join("evidence.json"), FileAccess.WRITE).store_string(JSON.stringify(evidence, "\t"))
	print("Bell Orchard combat and board HP passed: closeups=%s skip=%s damage=6 counter=1" % [player.battle_closeups_enabled, skip_closeup])
	root.get_node("PCAudio").request_quit()


func _board_health() -> Array[int]:
	var health: Array[int] = [-1, -1]
	for unit: Dictionary in player.board.snapshot.get("units", []):
		match int(unit.id):
			ROWAN: health[0] = int(unit.health)
			TARGET: health[1] = int(unit.health)
	return health


func _fail(message: String) -> void:
	push_error(message)
	quit(1)

# SPDX-License-Identifier: MIT
extends SceneTree

func _init() -> void:
	call_deferred("_run")

func _run() -> void:
	var player = load("res://main.tscn").instantiate()
	root.add_child(player)
	var deadline := Time.get_ticks_msec() + 45000
	while Time.get_ticks_msec() < deadline and not player._stage_overview_active():
		await process_frame
	if not player._stage_overview_active():
		push_error("normal campaign launch must reach its stage overview")
		root.get_node("PCAudio").request_quit(1)
		return
	var before := JSON.stringify(player.snapshot)
	for argument in OS.get_cmdline_user_args():
		if argument.begins_with("--capture-village="):
			await _capture_village(player, before, argument.trim_prefix("--capture-village="))
			return
	var selected: Array = player.selected_units.duplicate()
	var skip := InputEventKey.new()
	skip.keycode = KEY_SPACE
	skip.pressed = true
	Input.parse_input_event(skip)
	await process_frame
	if player._stage_overview_active() or player.selected_units != selected or JSON.stringify(player.snapshot) != before:
		push_error("normal keyboard skip must end the pan without selecting or moving a unit")
		root.get_node("PCAudio").request_quit(1)
		return
	skip.pressed = false
	Input.parse_input_event(skip)
	print("Normal Godot campaign launch and keyboard overview skip pass without changing the encounter")
	player.session.stop()
	player.session = null
	player.queue_free()
	await process_frame
	await process_frame
	await RenderingServer.frame_post_draw
	root.get_node("PCAudio").request_quit()

# Record the unskipped production opening on the same Gate Village map as
# the console previews. Movie-frame markers exclude the loading screen.
func _capture_village(player, snapshot_before: String, frame_path: String) -> void:
	if player.snapshot.width != 18 or player.snapshot.height != 12 or player.player_count != 1:
		push_error("Expected the solo, 18×12 Gate Village encounter")
		root.get_node("PCAudio").request_quit(1)
		return
	player.board_preview = false
	var frames := {"first": Engine.get_process_frames()}
	var timeout := create_timer(12)
	while player._stage_overview_active():
		if timeout.time_left <= 0:
			push_error("Gate Village opening did not reach the party")
			root.get_node("PCAudio").request_quit(1)
			return
		await process_frame
	if JSON.stringify(player.snapshot) != snapshot_before:
		push_error("The stage overview changed the encounter")
		root.get_node("PCAudio").request_quit(1)
		return
	await create_timer(0.3).timeout
	frames["last"] = Engine.get_process_frames()
	FileAccess.open(frame_path, FileAccess.WRITE).store_string(JSON.stringify(frames))
	print("Recorded the solo Gate Village opening without changing the encounter")
	root.get_node("PCAudio").request_quit()

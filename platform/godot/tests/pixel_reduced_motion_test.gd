# SPDX-License-Identifier: MIT
extends SceneTree


func _init() -> void:
	call_deferred("_run")


func _draw_frame(board: GrandleonBoardView, pulse: float) -> PackedByteArray:
	board._pulse = pulse
	board.queue_redraw()
	await RenderingServer.frame_post_draw
	return root.get_texture().get_image().get_data()


func _run() -> void:
	if DisplayServer.get_name() == "headless":
		push_error("Pixel motion test requires a rendering display.")
		quit(1)
		return
	var board := GrandleonBoardView.new()
	var profiles := GrandleonGraphicsProfiles.new()
	board.set_profile("pixel", profiles.profile("pixel"))
	root.add_child(board)
	board.configure({
		"width": 3, "height": 3, "units": [{
			"id": 11, "x": 1, "y": 1, "side": "first", "player": 1,
			"health": 15, "maximum_health": 18, "on_board": true, "archetype": 1,
		}],
	}, [0, 0, 0, 0, 0, 0, 0, 0, 0], 0)
	board.set_process(false)
	var full_idle := await _draw_frame(board, 0.0)
	var full_idle_later := await _draw_frame(board, 0.55)
	board.set_ambient_motion_enabled(false)
	var reduced_idle := await _draw_frame(board, 0.0)
	var reduced_idle_later := await _draw_frame(board, 0.55)
	board._event_flash_until[11] = Time.get_ticks_msec() + 5_000
	board._event_flash_colours[11] = Color.ORANGE
	var reduced_outcome := await _draw_frame(board, 0.0)
	var reduced_outcome_later := await _draw_frame(board, 0.55)
	board.set_ambient_motion_enabled(true)
	var full_outcome := await _draw_frame(board, 0.0)
	var full_outcome_later := await _draw_frame(board, 0.55)
	var matches := (
		full_idle != full_idle_later and reduced_idle == reduced_idle_later
		and reduced_idle != reduced_outcome and reduced_outcome == reduced_outcome_later
		and full_outcome != full_outcome_later
	)
	if matches:
		print("PIXEL_REDUCED_MOTION_PASS steady_idle=true steady_outcome=true")
	else:
		push_error("Reduced motion must keep idle and outcome pixels steady while preserving the outline.")
	quit(0 if matches else 1)

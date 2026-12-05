# SPDX-License-Identifier: MIT
extends SceneTree


func _initialize() -> void:
	call_deferred("_run")


func _run() -> void:
	var automation := root.get_node("AutomationControl")
	if automation.control_root.is_empty():
		_fail("Automation inbox is unavailable")
		return
	var command := str(automation.inbox_dir).path_join("stall.json")
	var staged := FileAccess.open(command + ".tmp", FileAccess.WRITE)
	if staged == null:
		_fail("Automation inbox is unavailable")
		return
	staged.store_string('{"op":"measure","seconds":1}')
	staged.close()
	if DirAccess.rename_absolute(command + ".tmp", command) != OK:
		_fail("Could not publish the measurement request")
		return
	if not await _wait_for_file(str(automation.processed_dir).path_join("stall.json")):
		_fail("Automation did not accept the measurement request")
		return
	await create_timer(0.35).timeout
	# Block a main-loop frame across the measurement deadline.
	OS.delay_msec(850)
	var result_path := str(automation.results_dir).path_join("stall.json")
	if not await _wait_for_file(result_path):
		_fail("Automation did not finish after the stalled frame")
		return
	var result: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(result_path))
	var timing: Dictionary = result.get("performance", {})
	var expected_source := "process" if DisplayServer.get_name() == "headless" else "frame_post_draw"
	if not result.get("ok", false) or float(timing.get("peak_msec", 0.0)) < 800.0:
		_fail("The benchmark lost the deadline-crossing stall: " + str(timing))
		return
	if timing.source != expected_source or timing.seconds < 1.0 or not is_equal_approx(timing.frames / timing.fps, timing.seconds) or timing.p99_msec < timing.p95_msec:
		_fail("The benchmark reported inconsistent intervals: " + str(timing))
		return
	print("Automation timing preserved the stalled frame using ", timing.source, " (", timing.peak_msec, " ms)")
	root.get_node("PCAudio").request_quit()


func _wait_for_file(path: String) -> bool:
	var deadline := Time.get_ticks_usec() + 3_000_000
	while not FileAccess.file_exists(path) and Time.get_ticks_usec() < deadline:
		await process_frame
	return FileAccess.file_exists(path)


func _fail(message: String) -> void:
	push_error(message)
	quit(1)

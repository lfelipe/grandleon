# SPDX-License-Identifier: MIT
extends SceneTree

# Create the starter and follow its Battle Guide into the playable map editor.
func _init() -> void:
	call_deferred("_run")


func _run() -> void:
	var output := OS.get_cmdline_user_args()
	if output.size() != 2:
		push_error("Pass the paths for the Battle Guide and map screenshots after --")
		quit(1)
		return
	var creator = load("res://creator.tscn").instantiate()
	root.add_child(creator)
	current_scene = creator
	for frame in 5:
		await process_frame
	creator._open_new_campaign()
	creator.new_campaign_title.text = "Orchard Workshop"
	await process_frame
	creator.new_campaign_create_button.pressed.emit()
	await scene_changed
	for frame in 5:
		await process_frame
	var guide = current_scene
	if guide.scene_file_path != "res://first_battle.tscn":
		push_error("The new campaign did not open its Battle Guide")
		quit(1)
		return
	await RenderingServer.frame_post_draw
	if root.get_texture().get_image().save_png(output[0]) != OK:
		quit(1)
		return
	guide.map_button.pressed.emit()
	await scene_changed
	for frame in 5:
		await process_frame
	var editor = current_scene
	if editor.scene_file_path != "res://map_editor.tscn":
		push_error("The Battle Guide did not open its map")
		quit(1)
		return
	var stamps := {
		"landmark_farmland_orchard_tree": [17, 26, 27],
		"landmark_forest_orchard_tree": [8, 9],
		"landmark_paved_signal_beacon": [37],
		"landmark_road_signal_beacon": [29],
		"landmark_watch_ruin": [41],
		"landmark_town_wall": [46, 47],
		"landmark_orchard_bell": [43],
	}
	for tool: String in stamps:
		editor._select_tool(tool)
		for cell: int in stamps[tool]:
			editor._paint_cell(cell)
	var compiled: Dictionary = editor.compiler.compile_source_json(editor.source)
	if not compiled.ok:
		push_error(str(compiled.get("diagnostics", [])))
		quit(1)
		return
	editor._preview_stamp(13, 8)
	await process_frame
	await RenderingServer.frame_post_draw
	var result := root.get_texture().get_image().save_png(output[1])
	root.get_node("PCAudio").request_quit(0 if result == OK else 1)

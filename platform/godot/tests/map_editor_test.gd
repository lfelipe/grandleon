# SPDX-License-Identifier: MIT
extends SceneTree

const ProjectLibrary = preload("res://scripts/creator/project_library.gd")

var failures := 0


func _init() -> void:
	call_deferred("_run")


func _run() -> void:
	var library = ProjectLibrary.new()
	var template := FileAccess.get_file_as_string("res://content/templates/starter_battle.json")
	var created: Dictionary = library.create_project("Painted Crossing", template)
	_expect("starter project created", created.ok, true)
	if not created.ok:
		quit(1)
		return
	var creator_context = root.get_node("CreatorContext")
	creator_context.open_project(created.id)
	# This fixture reuses Dawn Bridge in three battles. Open the intended
	# campaign/node just as the guide or outline does, rather than relying on
	# whichever shared-map encounter happens to be first in the source.
	creator_context.choose_campaign("demo_campaign")
	creator_context.choose_map("dawn_bridge", "bridge_encounter")
	var localization = root.get_node("Localization")
	var prior_language := str(localization.call("current_language"))
	localization.call("select_language", "pt-BR", false)
	var packed: PackedScene = load("res://map_editor.tscn")
	var localized_editor = packed.instantiate()
	root.add_child(localized_editor)
	current_scene = localized_editor
	await process_frame
	await process_frame
	_expect(
		"Map Editor opens in Brazilian Portuguese",
		localized_editor.title_label.text,
		"PAINTED CROSSING  /  MAPA E BATALHA"
	)
	_expect(
		"Portuguese workflow guidance is visible",
		_tree_has_text(localized_editor, "MODELE O MAPA"),
		true
	)
	_expect(
		"Portuguese ready status is visible",
		localized_editor.status_label.text,
		"PRONTO  /  ESCOLHA O TERRENO E PINTE O TABULEIRO"
	)
	_expect(
		"Portuguese solo preview is visible",
		localized_editor.experience_tabs.get_tab_title(0),
		"1P"
	)
	_expect(
		"Portuguese long status copy keeps smart wrapping",
		localized_editor.status_label.autowrap_mode,
		TextServer.AUTOWRAP_WORD_SMART
	)
	_expect(
		"localized Map selector receives controller focus",
		localized_editor.map_select.has_focus(),
		true
	)
	localized_editor._open_surroundings()
	await process_frame
	_expect(
		"Portuguese surroundings help is visible",
		localized_editor.surroundings_guidance_label.text.contains("borda mais próxima"),
		true
	)
	_expect(
		"localized surroundings help keeps smart wrapping",
		localized_editor.surroundings_guidance_label.autowrap_mode,
		TextServer.AUTOWRAP_WORD_SMART
	)
	_expect(
		"localized surroundings workflow keeps controller focus",
		localized_editor.surroundings_first_button.has_focus(),
		true
	)
	localized_editor._close_surroundings()
	localized_editor._open_visibility()
	await process_frame
	_expect(
		"Portuguese interior visibility guidance is visible",
		localized_editor.visibility_help_label.text.contains("apenas um efeito visual"),
		true
	)
	_expect(
		"localized visibility guidance keeps smart wrapping",
		localized_editor.visibility_help_label.autowrap_mode,
		TextServer.AUTOWRAP_WORD_SMART
	)
	_expect(
		"localized visibility workflow keeps controller focus",
		localized_editor.visibility_first_button.has_focus(), true
	)
	localized_editor.queue_free()
	await process_frame
	localization.call("select_language", "en", false)
	var editor = packed.instantiate()
	root.add_child(editor)
	current_scene = editor
	await process_frame
	await process_frame
	var terrain_guide_directory := _argument_path("--terrain-guide-frames=")
	if not terrain_guide_directory.is_empty():
		DirAccess.make_dir_recursive_absolute(terrain_guide_directory)
		await _capture_guide_frame(terrain_guide_directory, "01-map.png")
		editor._select_tool("brush")
		editor._select_terrain("water")
		editor._paint_cell(0)
		await _capture_guide_frame(terrain_guide_directory, "02-brush.png")
		editor._select_tool("fill")
		editor._select_terrain("ruins")
		editor._paint_cell(2)
		await _capture_guide_frame(terrain_guide_directory, "03-fill.png")
		editor._select_tool("rectangle")
		editor._select_terrain("forest")
		editor._paint_cell(0)
		editor._paint_cell(7)
		await _capture_guide_frame(terrain_guide_directory, "04-rectangle.png")
		editor._undo()
		await _capture_guide_frame(terrain_guide_directory, "05-undo.png")
		editor._redo()
		await _capture_guide_frame(terrain_guide_directory, "06-redo.png")
		print("terrain guide frames saved: %s" % terrain_guide_directory)
		quit()
		return
	var placement_screenshot_path := _argument_path("--placement-screenshot=")
	if not placement_screenshot_path.is_empty():
		editor._open_add_placement()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(placement_screenshot_path)
		print("placement picker capture saved: %s" % placement_screenshot_path)
		quit()
		return
	var setup_screenshot_path := _argument_path("--setup-screenshot=")
	if not setup_screenshot_path.is_empty():
		editor._open_setup()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(setup_screenshot_path)
		print("battle setup capture saved: %s" % setup_screenshot_path)
		quit()
		return
	var talk_screenshot_path := _argument_path("--talk-screenshot=")
	if not talk_screenshot_path.is_empty():
		editor._select_tool("talk")
		editor._paint_cell(8)
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(talk_screenshot_path)
		print("Talk conversation capture saved: %s" % talk_screenshot_path)
		quit()
		return
	var copy_setup_screenshot_path := _argument_path("--copy-setup-screenshot=")
	if not copy_setup_screenshot_path.is_empty():
		for index in editor.encounters.size():
			editor._select_encounter(index)
			editor._collect_copy_setup_candidates()
			if not editor.copy_setup_candidates.is_empty():
				break
		editor._open_setup()
		editor._setup_copy()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(copy_setup_screenshot_path)
		print("copy battle setup capture saved: %s" % copy_setup_screenshot_path)
		quit()
		return
	var more_screenshot_path := _argument_path("--more-screenshot=")
	if not more_screenshot_path.is_empty():
		editor._open_more()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(more_screenshot_path)
		print("more map options capture saved: %s" % more_screenshot_path)
		quit()
		return
	var rename_screenshot_path := _argument_path("--rename-screenshot=")
	if not rename_screenshot_path.is_empty():
		editor._open_more()
		editor._more_rename()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(rename_screenshot_path)
		print("map and battle names capture saved: %s" % rename_screenshot_path)
		quit()
		return
	var look_screenshot_path := _argument_path("--look-screenshot=")
	if not look_screenshot_path.is_empty():
		editor._open_look()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(look_screenshot_path)
		print("look and feel capture saved: %s" % look_screenshot_path)
		quit()
		return
	var chapter_screenshot_path := _argument_path("--chapter-screenshot=")
	if not chapter_screenshot_path.is_empty():
		editor._open_new_chapter()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(chapter_screenshot_path)
		print("new chapter capture saved: %s" % chapter_screenshot_path)
		quit()
		return
	var deployment_screenshot_path := _argument_path("--deployment-screenshot=")
	if not deployment_screenshot_path.is_empty():
		editor._begin_deployment_edit()
		editor._paint_cell(6)
		editor._paint_cell(7)
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(deployment_screenshot_path)
		print("deployment editor capture saved: %s" % deployment_screenshot_path)
		quit()
		return
	var resize_screenshot_path := _argument_path("--resize-screenshot=")
	if not resize_screenshot_path.is_empty():
		editor._open_resize()
		editor._set_resize_dimensions(2, 2)
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(resize_screenshot_path)
		print("map resize capture saved: %s" % resize_screenshot_path)
		quit()
		return
	var surroundings_screenshot_path := _argument_path("--surroundings-screenshot=")
	if not surroundings_screenshot_path.is_empty():
		editor._open_surroundings()
		editor._cycle_surroundings_mode()
		editor._cycle_surroundings_mode()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(surroundings_screenshot_path)
		print("map surroundings capture saved: %s" % surroundings_screenshot_path)
		quit()
		return
	var surroundings_board_path := _argument_path("--surroundings-board-screenshot=")
	if not surroundings_board_path.is_empty():
		editor._open_surroundings()
		editor._cycle_surroundings_mode()
		editor._cycle_surroundings_mode()
		editor._apply_surroundings()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(surroundings_board_path)
		print("map surroundings board capture saved: %s" % surroundings_board_path)
		quit()
		return
	var surroundings_play_path := _argument_path("--surroundings-play-screenshot=")
	if not surroundings_play_path.is_empty():
		editor._open_surroundings()
		editor._cycle_surroundings_mode()
		editor._apply_surroundings()
		await process_frame
		editor._play_draft()
		for frame in 90:
			await process_frame
		get_root().get_texture().get_image().save_png(surroundings_play_path)
		print("map surroundings play capture saved: %s" % surroundings_play_path)
		quit()
		return
	var screenshot_path := _argument_path("--screenshot=")
	if not screenshot_path.is_empty():
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(screenshot_path)
		print("map editor capture saved: %s" % screenshot_path)
		quit()
		return

	_expect("project opens in map creator", editor.project_id, created.id)
	_expect("starter maps listed", editor.maps.size(), 2)
	_expect("first map board drawn", editor.grid.get_child_count(), 24)
	_expect("map encounters listed", editor.encounters.is_empty(), false)
	_expect("encounter selector populated", editor.encounter_select.item_count > 0, true)
	_expect("current battle shows its fielded count", editor.target_budget_label.text.contains("2 FIELDED"), true)
	_expect("current battle shows the Nintendo 64 limit", editor.target_budget_label.text.contains("N64 2 / 48"), true)
	_expect("current battle shows the PlayStation limit", editor.target_budget_label.text.contains("PS1 2 / 48"), true)
	_expect("ally placement shown on board", editor.grid.get_child(6).tooltip_text.contains("FIRST"), true)
	_expect("enemy placement shown on board", editor.grid.get_child(8).tooltip_text.contains("SECOND"), true)
	_expect("board tooltip hides enemy source identity", editor.grid.get_child(8).tooltip_text.contains("river_watch_leader"), false)
	_expect("map selector receives controller focus", editor.map_select.has_focus(), true)
	_expect("editor reports the native map-size limit", editor.target_budget_label.text.contains("N64 MAP 24 / 768 CELLS"), true)
	var before_paint_switch: String = editor.source
	var start_battle: int = editor.encounter_index
	editor._open_entry_areas()
	editor.entry_area_name.text = "A warning for the bridge"
	if editor.entry_area_dialogue.item_count > 1:
		editor.entry_area_dialogue.select(1)
	editor._begin_objective_area(true)
	editor._paint_cell(7)
	_expect("the entry-area draft has a painted cell", editor.objective_area_cells, [7])
	var another_battle: int = (start_battle + 1) % editor.encounter_select.item_count
	editor.encounter_select.select(another_battle)
	editor.encounter_select.item_selected.emit(another_battle)
	_expect("switching battles on one map cancels area painting", editor.objective_area_painting, false)
	_expect("switching battles discards the stale area form", editor.entry_areas_layer.visible, false)
	editor._finish_objective_area(true)
	editor._apply_entry_area(false)
	_expect("an area started on the bridge cannot be applied to the other battle", editor.source, before_paint_switch)
	_choose_demo_battle(editor)
	var before_map_budget: String = editor.source
	editor._open_resize()
	var width_entry: LineEdit = editor.resize_width_input.get_line_edit()
	var height_entry: LineEdit = editor.resize_height_input.get_line_edit()
	_expect("map dimensions offer a numeric keyboard", width_entry.virtual_keyboard_type, LineEdit.KEYBOARD_TYPE_NUMBER)
	await process_frame
	_expect("the focused dimension is ready to replace", width_entry.get_selected_text(), "6")
	width_entry.text = "32"
	width_entry.text_changed.emit(width_entry.text)
	height_entry.text = "24"
	height_entry.text_changed.emit(height_entry.text)
	await process_frame
	_expect("typed dimensions update the preview before applying", Vector2i(editor.resize_preview.width, editor.resize_preview.height), Vector2i(32, 24))
	_expect("typed dimensions do not change the project until Apply", editor.source, before_map_budget)
	editor.resize_apply_button.pressed.emit()
	_expect("largest supported map is reported", editor.target_budget_label.text.contains("N64 MAP 768 / 768 CELLS"), true)
	editor.target_budget_button.button_pressed = true
	_expect("console limits can be opened from the map", editor.target_budget_details.visible, true)
	_expect("the largest N64 terrain arena needs 192 KiB", editor.target_budget_details.text.contains("192 KiB"), true)
	_expect("the PS1 report shows the current map dimensions", editor.target_budget_details.text.contains("32×24"), true)
	_expect("the PS1 report shows the actual texture VRAM allowance", editor.target_budget_details.text.contains("704 KiB"), true)
	editor.target_budget_button.button_pressed = false
	_expect("the map can hide the limits to reclaim board space", editor.target_budget_details.visible, false)
	_expect("supported size does not raise an overrun", editor._current_map_is_over_budget(), false)
	var expanded_source: String = editor.source
	editor.experience_tabs.current_tab = 1
	editor._select_tool("unit")
	editor._paint_cell(32)
	editor._paint_cell(32 + 30)
	_expect("2P formation can place an ally beyond the solo board", int(editor._placement_at(62, 32).get("twoPlayerPosition", {}).get("x", -1)), 30)
	var wide_formation: String = editor.source
	editor.experience_tabs.current_tab = 0
	editor._open_resize()
	width_entry.text = "8"
	width_entry.text_changed.emit(width_entry.text)
	await process_frame
	_expect("a shrink identifies the clipped 2P start from the 1P tab", editor.resize_preview.coop_clipped, 1)
	_expect("the solo placements still fit", editor.resize_preview.placement_clipped, 0)
	_expect("the preview names the affected formation", editor.resize_preview_label.text.contains("2P starting positions"), true)
	_expect("clipping only the 2P start still disables Apply", editor.resize_apply_button.disabled, true)
	editor.resize_apply_button.pressed.emit()
	_expect("the rejected resize leaves both formations intact", editor.source, wide_formation)
	editor._close_resize()
	editor._undo()
	_expect("undo restores the board before the co-op move", editor.source, expanded_source)
	editor._select_tool("brush")
	editor._open_resize()
	editor._set_resize_dimensions(33, 24)
	editor._apply_resize()
	_expect("oversized map remains editable", _parse(editor.source).maps[0].terrain.size(), 792)
	_expect("oversized map is clearly identified", editor.target_budget_label.text.contains("MAP TOO LARGE FOR N64"), true)
	_expect("oversized source still compiles for PC", editor.compiler.compile_source_json(editor.source).ok, true)
	var budget_encounter_index: int = editor.encounter_index
	editor.encounter_index = -1
	_expect("a map without a selected battle still shows its size warning", editor._target_impact_summary().contains("MAP TOO LARGE FOR N64"), true)
	editor.encounter_index = budget_encounter_index

	editor._undo()
	editor._undo()
	_expect("map size review undoes without affecting the campaign", editor.source, before_map_budget)
	editor._open_resize()
	editor._set_resize_dimensions(65, 6)
	_expect("resize warns before exceeding the PlayStation side limit",
		editor.resize_preview_label.text.contains("PS1 MAP SIDES MUST BE 64 CELLS OR LESS"), true)
	_expect("the warning leaves Apply available", editor.resize_apply_button.disabled, false)
	editor.resize_apply_button.pressed.emit()
	_expect("a PlayStation-only size overrun is reported on the board",
		editor.target_budget_label.text.contains("PS1 MAP SIDES MUST BE 64 CELLS OR LESS") and
		not editor.target_budget_label.text.contains("MAP TOO LARGE FOR N64"), true)
	_expect("the wider map still compiles for PC", editor.compiler.compile_source_json(editor.source).ok, true)
	editor._undo()
	_expect("undo refreshes the console warnings", editor._current_map_is_over_budget(), false)
	editor.redo_stack.clear()
	var castle_original_source: String = editor.source
	var castle_pieces := ["mountain_castle_wall", "paved_castle_floor", "paved_castle_door", "paved_castle_dais"]
	for index in castle_pieces.size():
		var piece: String = castle_pieces[index]
		_expect("castle piece is available in a fresh project: " + piece, editor.palette_buttons.has(piece), true)
		editor._select_tool("brush")
		editor._select_terrain(piece)
		editor._paint_cell(index)
		_expect("castle paint reaches the native source", _parse(editor.source).maps[0].terrain[index], piece)
		_expect("castle piece has a distinct map preview", editor.grid.get_child(index).has_node("CastlePieceMarker"), true)
	_expect("painted castle pieces compile", editor.compiler.compile_source_json(editor.source).ok, true)
	var castle_capture := _argument_path("--castle-palette-screenshot=")
	if not castle_capture.is_empty():
		for frame in 3: await process_frame
		var palette_scroll: ScrollContainer = editor.palette_list.get_parent()
		palette_scroll.ensure_control_visible(editor.palette_buttons["paved_castle_dais"])
		for frame in 8: await process_frame
		get_root().get_texture().get_image().save_png(castle_capture)
		print("castle palette capture saved: %s" % castle_capture)
		quit(1 if failures else 0)
		return

	for index in castle_pieces.size(): editor._undo()
	_expect("castle painting undoes without affecting the campaign", editor.source, castle_original_source)
	editor.redo_stack.clear()
	var doorway_original: String = editor.source
	editor._select_terrain("paved_castle_door")
	_expect("doorway selects the single-stamp brush", editor.active_tool, "brush")
	_expect("doorway does not offer a misleading flood fill", editor.tool_buttons.fill.disabled, true)
	editor._preview_stamp(4, 6)
	_expect("doorway previews its first cell", editor.grid.get_child(4).has_node("StampPreview"), true)
	_expect("doorway previews its second cell", editor.grid.get_child(10).has_node("StampPreview"), true)
	var doorway_undo: int = editor.undo_stack.size()
	editor._paint_cell(4)
	_expect("one click places both doorway cells", _parse(editor.source).maps[0].terrain.count("paved_castle_door"), 2)
	_expect("doorway stamp is one undo step", editor.undo_stack.size(), doorway_undo + 1)
	var stamped_source: String = editor.source
	editor._paint_cell(10)
	_expect("clicking an existing arch does not extend it", editor.source, stamped_source)
	editor._paint_cell(16)
	_expect("a joined third doorway cell is refused atomically", editor.source, stamped_source)
	editor._paint_cell(22)
	_expect("bottom-edge doorway cannot leave a partial stamp", editor.source, stamped_source)
	editor._undo()
	_expect("one undo removes the complete doorway", editor.source, doorway_original)
	editor._redo()
	_expect("redo restores both doorway cells", editor.source, stamped_source)
	editor._undo()
	await process_frame
	await process_frame
	var doorway_touch := InputEventScreenTouch.new()
	doorway_touch.index = 0
	doorway_touch.pressed = true
	doorway_touch.position = editor.grid.get_child(4).get_global_rect().get_center()
	var before_cancel_undo: int = editor.undo_stack.size()
	var before_cancel_dirty: bool = editor.dirty
	root.push_input(doorway_touch, true)
	await process_frame
	_expect("touch records the stamp preview", editor.touch_brush_last, 4)
	doorway_touch.pressed = false
	doorway_touch.canceled = true
	root.push_input(doorway_touch, true)
	await process_frame
	_expect("canceled touch discards the pending doorway", editor.source, doorway_original)
	_expect("canceled touch leaves undo history intact", editor.undo_stack.size(), before_cancel_undo)
	_expect("canceled touch preserves the dirty state", editor.dirty, before_cancel_dirty)
	_expect("canceled touch releases the brush", editor.touch_brush_pointer, -1)
	_expect("canceled touch clears the preview", editor.grid.get_child(4).self_modulate, Color.WHITE)
	doorway_touch.pressed = true
	doorway_touch.canceled = false
	root.push_input(doorway_touch, true)
	await process_frame
	var doorway_drag := InputEventScreenDrag.new()
	doorway_drag.index = 0
	doorway_drag.position = editor.grid.get_child(5).get_global_rect().get_center()
	root.push_input(doorway_drag, true)
	await process_frame
	doorway_touch.pressed = false
	doorway_touch.position = doorway_drag.position
	root.push_input(doorway_touch, true)
	await process_frame
	_expect("one touch gesture stamps one arch instead of a trail", _parse(editor.source).maps[0].terrain.count("paved_castle_door"), 2)
	_expect("touch stamp remains anchored to the pressed tile", _parse(editor.source).maps[0].terrain[4], "paved_castle_door")
	_expect("touch stamp includes the second footprint cell", _parse(editor.source).maps[0].terrain[10], "paved_castle_door")
	editor._undo()
	_expect("touch doorway also undoes in one step", editor.source, doorway_original)
	editor._select_terrain("grass")
	_expect("ordinary terrain restores fill", editor.tool_buttons.fill.disabled, false)
	editor.redo_stack.clear()
	var visibility_original_source: String = editor.source
	editor._open_visibility()
	_expect("interior visibility controls open", editor.interior_visibility_layer.visible, true)
	_expect("new maps use a two-cell reveal radius", editor.visibility_radius, 2)
	editor._begin_visibility_paint()
	_expect("visibility paint is a direct map tool", editor.active_tool, "visibility")
	editor._paint_cell(0)
	editor._paint_cell(1)
	var visibility_map: Dictionary = _parse(editor.source).maps[0]
	_expect("visibility painting authors two covered cells", visibility_map.visualVisibility.hiddenCells.size(), 2)
	_expect("visibility painting preserves the chosen radius", int(visibility_map.visualVisibility.revealRadius), 2)
	_expect("covered cells are visibly previewed on the board", editor.grid.get_child(0).tooltip_text.contains("Begins visually covered"), true)
	var visibility_history: int = editor.undo_stack.size()
	editor._open_visibility()
	editor._change_visibility_radius(-1)
	_expect("reveal radius is authored without repainting", int(_parse(editor.source).maps[0].visualVisibility.revealRadius), 1)
	_expect("radius editing is undoable", editor.undo_stack.size(), visibility_history + 1)
	editor._clear_visibility()
	_expect("clearing visibility removes the optional source object", _parse(editor.source).maps[0].has("visualVisibility"), false)
	var before_visibility_rectangle: String = editor.source
	var rectangle_undo_count: int = editor.undo_stack.size()
	var visibility_width := int(_parse(editor.source).maps[0].width)
	editor._begin_visibility_paint(true)
	editor._paint_cell(visibility_width + 2)
	_expect("first rectangle corner does not edit the project", editor.source, before_visibility_rectangle)
	_expect("rectangle anchor is visibly labelled", editor.grid.get_child(visibility_width + 2).get_node("VisibilityRectangleCorner").text, "CORNER")
	editor._paint_cell(0)
	_expect("reverse-order corners cover a complete six-cell rectangle", _parse(editor.source).maps[0].visualVisibility.hiddenCells.size(), 6)
	_expect("the entire rectangle is one undo step", editor.undo_stack.size(), rectangle_undo_count + 1)
	_expect("covering a room does not repaint its terrain", _parse(editor.source).maps[0].terrain, _parse(before_visibility_rectangle).maps[0].terrain)
	editor._undo()
	_expect("one undo removes the complete room cover", editor.source, before_visibility_rectangle)
	editor._redo()
	_expect("redo restores all room cover cells", _parse(editor.source).maps[0].visualVisibility.hiddenCells.size(), 6)
	var visibility_screenshot := _argument_path("--visibility-screenshot=")
	if not visibility_screenshot.is_empty():
		await process_frame
		await process_frame
		await RenderingServer.frame_post_draw
		get_root().get_texture().get_image().save_png(visibility_screenshot)
	var unrelated_covered_cell: int = _parse(editor.source).maps[0].terrain.size() - 1
	editor._begin_visibility_paint()
	editor._paint_cell(unrelated_covered_cell)
	editor._begin_visibility_paint(true)
	editor._paint_cell(0)
	editor._paint_cell(visibility_width + 2)
	_expect("removing a rectangle preserves unrelated covered cells", _parse(editor.source).maps[0].visualVisibility.hiddenCells.size(), 1)
	editor._begin_visibility_paint()
	editor._paint_cell(unrelated_covered_cell)
	_expect("clearing the last covered cell removes the optional source object", _parse(editor.source).maps[0].has("visualVisibility"), false)
	editor._begin_visibility_paint(true)
	editor._paint_cell(0)
	var cancel_rectangle := InputEventAction.new()
	cancel_rectangle.action = "ui_cancel"
	cancel_rectangle.pressed = true
	editor._unhandled_input(cancel_rectangle)
	_expect("cancel abandons the first corner without an edit", editor.rectangle_anchor, -1)
	_expect("cancel keeps the rectangle tool available", editor.active_tool, "visibility")
	_expect("cancel does not author a partial rectangle", _parse(editor.source).maps[0].has("visualVisibility"), false)
	editor._paint_cell(0)
	editor._select_tool("brush")
	_expect("switching tools removes the pending corner marker", editor.grid.get_child(0).has_node("VisibilityRectangleCorner"), false)

	editor.interior_visibility_layer.visible = false
	editor.setup_layer.visible = false
	editor._select_tool("brush")
	editor.source = visibility_original_source
	editor.undo_stack.clear()
	editor.redo_stack.clear()
	editor.dirty = false
	editor._read_source()
	editor._refresh_maps()
	var house_feature: Dictionary = editor._cluster_landmark_for_cell(
		0, 0, 4, 4, [
			"mountain_village_house", "mountain_village_house", "grass", "grass",
			"mountain_village_house", "mountain_village_house", "grass", "grass",
			"grass", "grass", "grass", "grass",
			"grass", "grass", "grass", "grass",
		]
	)
	_expect("a four-cell obstacle is recognized as one house", house_feature.kind, "village_house")
	_expect("the house keeps one stable top-left anchor", house_feature.anchor, Vector2i(0, 0))
	var grove_feature: Dictionary = editor._cluster_landmark_for_cell(
		1, 1, 4, 4, [
			"forest", "forest", "forest", "grass",
			"forest", "mountain_ancient_grove", "mountain_ancient_grove", "forest",
			"forest", "mountain_ancient_grove", "mountain_ancient_grove", "forest",
			"grass", "forest", "forest", "grass",
		]
	)
	_expect("the same footprint follows its forest context", grove_feature.kind, "ancient_grove")
	_expect("the editor offers a one-action house stamp", editor.tool_buttons.has("landmark_house"), true)
	_expect("the editor offers a one-action grove stamp", editor.tool_buttons.has("landmark_grove"), true)
	_expect("the editor offers whole-landmark removal", editor.tool_buttons.has("landmark_remove"), true)
	_expect(
		"raw house cells are not offered as a one-cell terrain brush",
		editor.palette_buttons.has("mountain_village_house"),
		false
	)
	var original_landmark_source: String = editor.source
	editor._select_tool("landmark_house")
	editor._paint_cell(16)
	await process_frame
	var house_terrain: Array = _parse(editor.source).maps[0].terrain
	for index: int in [16, 17, 22, 23]:
		_expect(
			"house stamp writes its exact source id at cell %d" % index,
			house_terrain[index],
			"mountain_village_house"
		)
	_expect("house placement is one undo command", editor.undo_stack.size(), 1)
	_expect("house tooltip names its complete blocked footprint",
		editor.grid.get_child(16).tooltip_text.contains("VILLAGE HOUSE · 2×2 · BLOCKED"), true)
	var complete_house_source: String = editor.source
	editor._select_tool("brush")
	editor._select_terrain("grass")
	editor._paint_cell(16)
	_expect("a one-cell brush cannot split a landmark", editor.source, complete_house_source)
	_expect("partial landmark edit explains the whole-footprint action", editor.status_label.text.contains("REMOVE LANDMARK"), true)
	editor._select_tool("landmark_grove")
	editor._paint_cell(23)
	_expect("a 2x2 stamp cannot extend beyond the map", editor.source, complete_house_source)
	_expect("edge refusal explains the required bounds", editor.status_label.text.contains("INSIDE THE MAP"), true)
	editor._paint_cell(15)
	_expect("a shifted stamp cannot overlap an existing landmark", editor.source, complete_house_source)
	_expect("overlap refusal is explicit", editor.status_label.text.contains("CANNOT OVERLAP"), true)
	editor._select_tool("landmark_remove")
	editor._paint_cell(23)
	await process_frame
	var cleared_house: Array = _parse(editor.source).maps[0].terrain
	for index: int in [16, 17, 22, 23]:
		_expect("house removal restores paved terrain at cell %d" % index, cleared_house[index], "paved")
	_expect("whole house removal is one undo command", editor.undo_stack.size(), 2)
	editor._undo()
	editor._undo()
	await process_frame
	_expect("house placement and removal undo to the original source", editor.source, original_landmark_source)

	editor._select_tool("landmark_grove")
	editor._paint_cell(4)
	await process_frame
	var grove_terrain: Array = _parse(editor.source).maps[0].terrain
	for index: int in [4, 5, 10, 11]:
		_expect(
			"grove stamp writes its exact source id at cell %d" % index,
			grove_terrain[index],
			"mountain_ancient_grove"
		)
	editor._select_tool("landmark_remove")
	editor._paint_cell(11)
	await process_frame
	var cleared_grove: Array = _parse(editor.source).maps[0].terrain
	for index: int in [4, 5, 10, 11]:
		_expect("grove removal restores forest at cell %d" % index, cleared_grove[index], "forest")
	editor._undo()
	editor._undo()
	await process_frame
	_expect("grove placement and removal undo to the original source", editor.source, original_landmark_source)
	_expect("landmark round trips leave no undo history", editor.undo_stack.size(), 0)
	for kind: String in [
		"abandoned_cart", "village_well", "watchtower", "walled_garden",
		"sengoku_house", "pirates_house", "scifi_house", "mythical_house", "nature_house", "undead_house",
		"smithy", "windmill", "chapel", "lighthouse", "shrine_gate", "crystal_obelisk", "bunker_turret", "harbor_tavern",
		"desert_oasis", "swamp_cypress", "pirate_shipwreck", "scifi_relay_array",
	]:
		var tool := "landmark_" + kind
		_expect("the editor offers %s as one stamp" % kind, editor.tool_buttons.has(tool), true)
		if kind.ends_with("_house"):
			_expect("all house themes share one stamp button", editor.tool_buttons[tool], editor.tool_buttons["landmark_house"])
			for index in editor.landmark_select.item_count:
				if str(editor.landmark_select.get_item_metadata(index)) == tool:
					editor.landmark_select.select(index)
					editor.landmark_select.item_selected.emit(index)
			_expect("the family chooser selects the real tool", editor.active_tool, tool)
		else:
			editor._select_tool(tool)
		editor._paint_cell(16)
		await process_frame
		var stamped: Array = _parse(editor.source).maps[0].terrain
		for index: int in [16, 17, 22, 23]:
			_expect("%s authors its complete blocked footprint" % kind, stamped[index], "mountain_" + kind)
		_expect("%s gets its own label" % kind, editor.grid.get_child(16).tooltip_text.contains(editor._t("map.landmark." + kind)), true)
		if kind in ["sengoku_house", "pirates_house", "scifi_house", "mythical_house", "nature_house", "undead_house"]:
			var themed_package: Dictionary = editor.compiler.compile_source_json(editor.source)
			_expect("%s stamp exports a playable package" % kind, themed_package.get("ok", false), true)
		editor._select_tool("landmark_remove")
		editor._paint_cell(23)
		editor._undo()
		editor._undo()
		await process_frame
		_expect("%s stamp and removal undo together" % kind, editor.source, original_landmark_source)

	await _exercise_demo_landmarks(editor)

	editor._select_tool("landmark_house")
	editor._paint_cell(0)
	_expect("a blocked footprint cannot be stamped under a character", editor.source, original_landmark_source)
	_expect("occupied-footprint refusal tells the creator what to move", editor.status_label.text.contains("MOVE CHARACTERS"), true)
	editor._select_tool("landmark_grove")
	editor._paint_cell(13)
	_expect("a blocked footprint cannot cover another battle's deployment", editor.source, original_landmark_source)
	_expect("deployment-footprint refusal explains what to change", editor.status_label.text.contains("DEPLOYMENT AREA"), true)
	editor._apply_diagnostic_focus({
		"object_id": editor.compiler.stable_source_id(
			"demo_campaign/bridge_encounter/river_watch_leader"
		),
		"object": "River Watch",
		"field": "placements",
		"x": 2,
		"y": 1,
	})
	await process_frame
	_expect("diagnostic recovery selects the exact unit", editor.selected_placement_id, "river_watch_leader")
	_expect("diagnostic recovery prepares one-step movement", editor.active_tool, "unit")
	_expect("diagnostic recovery names the visible unit", editor.status_label.text.contains("RIVER WATCH"), true)
	_expect("diagnostic recovery focuses the unit's cell", editor.grid.get_child(8).has_focus(), true)
	editor._select_tool("brush")
	editor._open_setup()
	await process_frame
	_expect("battle setup opens", editor.setup_layer.visible, true)
	_expect("battle setup focuses its first action", editor.setup_first_button.has_focus(), true)
	_expect("single-battle campaign cannot copy from nowhere", editor.copy_setup_button.disabled, true)
	_expect("battle setup offers Talk without cluttering map tools", editor.tool_buttons.has("talk"), true)
	editor._close_setup()
	await process_frame
	_expect("battle setup returns focus", editor.setup_button.has_focus(), true)
	editor._open_more()
	await process_frame
	_expect("more map options opens", editor.more_layer.visible, true)
	_expect("more map options skips disabled redo", editor.more_first_button.has_focus(), true)
	editor._close_more()
	await process_frame
	_expect("more map options returns focus", editor.more_button.has_focus(), true)
	editor._open_more()
	editor._more_look()
	await process_frame
	_expect("look and feel opens from map options", editor.look_layer.visible, true)
	_expect("look and feel begins with world theme", editor.look_theme.has_focus(), true)
	_expect("look and feel previews four real terrain assets", editor.look_terrain_previews.size(), 4)
	editor.look_theme.select(2)
	editor._select_look(2, "themeId")
	_expect("world theme reaches portable source", _parse(editor.source).themeId, "winter")
	_expect("map creator previews the selected world theme", editor._terrain_icon("grass", 0).atlas.resource_path.contains("_winter"), true)
	_expect("Look uses the exported winter ground material",
		editor.look_terrain_previews[0].texture.resource_path, "res://assets/natural_materials/2_grass.png")
	editor.look_style.select(2)
	editor._select_look(2, "characterStyleId")
	_expect("character style reaches portable source", _parse(editor.source).characterStyleId, "mythical")
	_expect("look and feel previews an actual character asset", editor.look_character_preview.texture != null, true)
	editor._close_look()
	await process_frame
	_expect("look and feel returns to map options", editor.more_layer.visible, true)
	_expect("look and feel action regains focus", editor.look_button.has_focus(), true)
	editor._close_more()
	editor._undo()
	editor._undo()
	_expect("look and feel changes are undoable", _parse(editor.source).get("themeId", "temperate"), "temperate")
	_expect("look and feel undo restores character style", _parse(editor.source).characterStyleId, "scifi")
	editor._select_tool("ownership")
	editor._paint_cell(6)
	await process_frame
	var player_two_placement: Dictionary = _parse(editor.source).campaigns[0].flow.nodes[0].placements[0]
	_expect("ownership tool assigns an ally to player two", int(player_two_placement.player), 2)
	_expect("player two has an amber board badge", editor.grid.get_child(6).tooltip_text.contains("PLAYER 2"), true)
	_expect("ownership is one undo command", editor.undo_stack.size(), 1)
	editor._undo()
	await process_frame
	_expect(
		"ownership undo restores sparse player one source",
		_parse(editor.source).campaigns[0].flow.nodes[0].placements[0].has("player"),
		false
	)
	editor._select_tool("brush")
	var before := _parse(editor.source)
	_expect("first source cell", before.maps[0].terrain[0], "forest")
	editor._select_terrain("water")
	editor._paint_cell(0)
	await process_frame
	var painted := _parse(editor.source)
	_expect("selected cell painted", painted.maps[0].terrain[0], "water")
	_expect("paint marks project dirty", editor.dirty, true)
	_expect("paint creates undo command", editor.undo_stack.size(), 1)

	editor._undo()
	await process_frame
	_expect("undo restores source cell", _parse(editor.source).maps[0].terrain[0], "forest")
	editor._redo()
	await process_frame
	_expect("redo restores paint", _parse(editor.source).maps[0].terrain[0], "water")

	editor._select_tool("fill")
	editor._select_terrain("ruins")
	editor._paint_cell(2)
	await process_frame
	var filled: Array = _parse(editor.source).maps[0].terrain
	_expect("fill replaces connected first cell", filled[2], "ruins")
	_expect("fill replaces connected neighbour", filled[3], "ruins")
	_expect("fill does not cross other terrain", filled[14], "water")
	_expect("fill is one undo command", editor.undo_stack.size(), 2)

	editor._select_tool("rectangle")
	editor._select_terrain("forest")
	var before_rectangle: String = editor.source
	editor._paint_cell(0)
	_expect("rectangle first corner does not edit", editor.source, before_rectangle)
	editor._paint_cell(7)
	await process_frame
	var rectangle: Array = _parse(editor.source).maps[0].terrain
	for index: int in [0, 1, 6, 7]:
		_expect("rectangle paints cell %d" % index, rectangle[index], "forest")
	_expect("rectangle is one undo command", editor.undo_stack.size(), 3)
	editor._undo()
	await process_frame
	_expect("rectangle undo restores first cell", _parse(editor.source).maps[0].terrain[0], "water")
	editor._redo()
	await process_frame
	_expect("rectangle redo restores first cell", _parse(editor.source).maps[0].terrain[0], "forest")

	var before_resize: String = editor.source
	editor._open_resize()
	_expect("resize preview opens", editor.resize_layer.visible, true)
	editor._set_resize_dimensions(2, 2)
	_expect("unsafe shrink is blocked", editor.resize_preview.blocked, true)
	_expect(
		"unsafe shrink identifies placements",
		int(editor.resize_preview.placement_clipped) > 0,
		true
	)
	_expect(
		"unsafe shrink identifies deployment tiles",
		int(editor.resize_preview.deployment_clipped) > 0,
		true
	)
	_expect("unsafe resize disables apply", editor.resize_apply_button.disabled, true)
	editor._apply_resize()
	_expect("blocked resize leaves source untouched", editor.source, before_resize)

	var shared_map := _parse(before_resize)
	var encounter: Dictionary = shared_map.campaigns[0].flow.nodes[0]
	var second_encounter: Dictionary = encounter.duplicate(true)
	second_encounter.id = "resize_shared_map"
	var edge := {"x": 5, "y": 0}
	second_encounter.entryAreas = [{"id": "edge", "name": "Edge", "tiles": [edge], "dialogueId": "example"}]
	shared_map.campaigns[0].flow.nodes.append(second_encounter)
	editor.source = JSON.stringify(shared_map)
	editor._read_source()
	editor._set_resize_dimensions(4, 3)
	_expect("entry area of another encounter on this map blocks resize", editor.resize_apply_button.disabled, true)
	_expect("the preview identifies the entry-area tile", editor.resize_preview.entry_clipped, 1)

	second_encounter.erase("entryAreas")
	second_encounter.objectiveIds.append("resize_escape")
	shared_map.objectives.append({"id": "resize_escape", "kind": "reachTiles", "exitTiles": [edge]})
	editor.source = JSON.stringify(shared_map)
	editor._read_source()
	editor._set_resize_dimensions(4, 3)
	_expect("escape goal of another encounter on this map blocks resize", editor.resize_apply_button.disabled, true)
	_expect("the preview identifies the escape-goal tile", editor.resize_preview.exit_clipped, 1)
	editor.source = before_resize
	editor._read_source()
	editor._set_resize_dimensions(4, 3)
	_expect("safe shrink is allowed", editor.resize_preview.blocked, false)
	_expect("safe shrink previews clipped terrain", editor.resize_preview.terrain_clipped, 12)
	_expect("safe shrink keeps encounter data", editor.resize_preview.placement_clipped, 0)
	_expect("safe resize enables apply", editor.resize_apply_button.disabled, false)
	editor._apply_resize()
	await process_frame
	var resized := _parse(editor.source)
	_expect("resize changes map width", int(resized.maps[0].width), 4)
	_expect("resize changes map height", int(resized.maps[0].height), 3)
	_expect("resize changes terrain length", resized.maps[0].terrain.size(), 12)
	_expect("resize preserves first row", resized.maps[0].terrain[2], "ruins")
	_expect("resize is one undo command", editor.undo_stack.size(), 4)
	editor._undo()
	await process_frame
	_expect("resize undo restores width", int(_parse(editor.source).maps[0].width), 6)
	editor._redo()
	await process_frame
	_expect("resize redo restores width", int(_parse(editor.source).maps[0].width), 4)

	editor._select_tool("unit")
	var before_unit_selection: String = editor.source
	editor._paint_cell(4)
	_expect("selecting a unit does not edit source", editor.source, before_unit_selection)
	_expect("unit is selected by stable id", editor.selected_placement_id, "dawn_guard_leader")
	editor._paint_cell(0)
	await process_frame
	var moved_placement: Dictionary = _parse(editor.source).campaigns[0].flow.nodes[0].placements[0]
	_expect("unit move changes x", int(moved_placement.x), 0)
	_expect("unit move changes y", int(moved_placement.y), 0)
	_expect("unit move clears selection", editor.selected_placement_id, "")
	_expect("unit move is one undo command", editor.undo_stack.size(), 5)
	editor._undo()
	await process_frame
	_expect(
		"unit move undo restores y",
		int(_parse(editor.source).campaigns[0].flow.nodes[0].placements[0].y),
		1
	)
	editor._redo()
	await process_frame
	_expect(
		"unit move redo restores y",
		int(_parse(editor.source).campaigns[0].flow.nodes[0].placements[0].y),
		0
	)

	var before_protected_remove: String = editor.source
	editor._select_tool("remove_unit")
	editor._paint_cell(0)
	_expect("last ally removal is refused", editor.source, before_protected_remove)

	editor._open_add_placement()
	_expect("add unit picker opens", editor.placement_layer.visible, true)
	_expect("enemy is the default placement kind", editor.placement_kind, "enemy")
	_expect("enemy unit types are available", editor.placement_candidates.is_empty(), false)
	var candidate_name := str(editor.placement_candidates[0].name)
	var candidate_source_id := str(editor.placement_candidates[0].unit_type_id)
	_expect("placement choice uses the visible character name", editor.placement_candidate_label.text.contains(candidate_name), true)
	_expect("placement choice hides the source identity", editor.placement_candidate_label.text.contains(candidate_source_id), false)
	_expect("placement choice previews its fielded impact", editor.placement_candidate_label.text.contains("AFTER ADD  /  3 FIELDED"), true)
	editor.placement_kind_buttons.hero.pressed.emit()
	_expect("used ally is unavailable", editor.placement_candidates.size(), 0)
	_expect("empty ally picker disables placement", editor.placement_apply_button.disabled, true)
	var before_extra: String = editor.source
	editor.placement_kind_buttons.battle_ally.pressed.emit()
	_expect("battle-only allies can reuse an archetype after all heroes are placed", editor.placement_candidates.is_empty(), false)
	_expect("the picker explains the temporary ally's lifetime", editor.placement_candidate_label.text.contains("leaves after the battle"), true)
	editor.placement_apply_button.pressed.emit()
	editor._paint_cell(3)
	await process_frame
	var extra: Dictionary = editor._placement_at(3, int(editor._current_map().width))
	_expect("the placed extra is an explicit battle-only ally", extra.get("battleOnly", false), true)
	_expect("the extra is not tied to a roster member", extra.has("memberId"), false)
	_expect("the extra leaves the roster deployment count alone", editor._deployment_fieldable_count(), 1)
	_expect("the tile identifies the temporary ally", editor.grid.get_child(3).tooltip_text.contains("Battle-only Ally"), true)
	editor._undo()
	await process_frame
	_expect("undo removes the extra in one step", editor.source, before_extra)
	editor._open_add_placement()
	editor._begin_add_placement()
	_expect("unit picker closes for board placement", editor.placement_layer.visible, false)
	_expect("add unit tool becomes active", editor.active_tool, "add_unit")
	_expect("pending enemy has no member", editor.pending_placement.member_id, "")
	editor._paint_cell(3)
	await process_frame
	var with_added_unit: Dictionary = _parse(editor.source)
	_expect("enemy unit is added", with_added_unit.campaigns[0].flow.nodes[0].placements.size(), 3)
	_expect("added enemy side", with_added_unit.campaigns[0].flow.nodes[0].placements[2].side, "second")
	_expect("fielded impact updates after adding", editor.target_budget_label.text.contains("N64 3 / 48"), true)
	_expect("placement result names the visible character", editor.status_label.text.contains(candidate_name.to_upper()), true)
	_expect("placement result hides the generated identity", editor.status_label.text.contains(candidate_source_id.to_upper()), false)
	_expect("add unit is one undo command", editor.undo_stack.size(), 6)
	editor._select_tool("scaling")
	editor._paint_cell(3)
	await process_frame
	var scaled_placement: Dictionary = _parse(editor.source).campaigns[0].flow.nodes[0].placements[2]
	_expect("2P tool authors the player minimum", int(scaled_placement.minimumPlayers), 2)
	_expect("solo preview hides a 2P-only enemy", editor.grid.get_child(3).tooltip_text.contains("2 PLAYERS"), false)
	editor._select_experience_preview(1)
	_expect("co-op preview shows a 2P-only enemy", editor.grid.get_child(3).tooltip_text.contains("2 PLAYERS"), true)
	editor._select_experience_preview(0)
	_expect("player scaling is one undo command", editor.undo_stack.size(), 7)
	editor._undo()
	await process_frame
	_expect(
		"scaling undo restores an always-present enemy",
		_parse(editor.source).campaigns[0].flow.nodes[0].placements[2].has("minimumPlayers"),
		false
	)
	editor._select_tool("talk")
	editor._paint_cell(3)
	await process_frame
	var talkable_placement: Dictionary = _parse(editor.source).campaigns[0].flow.nodes[0].placements[2]
	_expect("Talk tool makes an opponent talkable", talkable_placement.has("talk"), true)
	_expect("Talk memory remains a hidden generated identity", str(talkable_placement.talk.flagId).begins_with("talk_"), true)
	_expect("talkable opponent has a visible board badge", editor.grid.get_child(3).tooltip_text.contains("TALKABLE"), true)
	_expect("Talk is one undo command", editor.undo_stack.size(), 7)
	_expect("Talk opens one focused story-choice screen", editor.talk_layer.visible, true)
	_expect("new Talk choice begins with writing the conversation", editor.talk_write_button.text, "WRITE CONVERSATION")
	var talk_scene_id: String = editor._ensure_talk_dialogue()
	_expect("Talk conversation receives hidden generated identity", talk_scene_id.begins_with("talk_scene_"), true)
	var with_talk_scene: Dictionary = _parse(editor.source)
	_expect("Talk conversation adds one encounter moment", with_talk_scene.campaigns[0].flow.nodes[0].moments.size(), 1)
	_expect("Talk conversation remains one creator action", editor.undo_stack.size(), 8)
	editor._remove_talk_choice()
	await process_frame
	var without_talk_scene: Dictionary = _parse(editor.source)
	_expect("Remove Talk also clears the encounter moment", without_talk_scene.campaigns[0].flow.nodes[0].has("moments"), false)
	_expect("Remove Talk clears the optional interaction", without_talk_scene.campaigns[0].flow.nodes[0].placements[2].has("talk"), false)
	var generated_scene_remains := false
	for dialogue_value: Variant in without_talk_scene.get("dialogues", []):
		if dialogue_value is Dictionary and str(dialogue_value.get("id", "")) == talk_scene_id:
			generated_scene_remains = true
	_expect("Remove Talk clears its unshared generated scene", generated_scene_remains, false)
	editor._undo()
	await process_frame
	_expect("Talk removal is one undo", _parse(editor.source).campaigns[0].flow.nodes[0].has("moments"), true)
	editor._undo()
	await process_frame
	_expect("conversation creation is one undo", _parse(editor.source).campaigns[0].flow.nodes[0].has("moments"), false)
	editor._undo()
	await process_frame
	_expect("Talk undo removes the optional interaction", _parse(editor.source).campaigns[0].flow.nodes[0].placements[2].has("talk"), false)
	editor._select_tool("remove_unit")
	editor._paint_cell(3)
	await process_frame
	_expect("added enemy can be removed", _parse(editor.source).campaigns[0].flow.nodes[0].placements.size(), 2)
	_expect("remove unit is one undo command", editor.undo_stack.size(), 7)
	editor._undo()
	await process_frame
	_expect("remove undo restores unit", _parse(editor.source).campaigns[0].flow.nodes[0].placements.size(), 3)
	editor._redo()
	await process_frame
	_expect("remove redo removes unit", _parse(editor.source).campaigns[0].flow.nodes[0].placements.size(), 2)

	var before_deployment: String = editor.source
	editor._begin_deployment_edit()
	_expect("deployment draft opens", editor.deployment_editing, true)
	_expect("deployment tool becomes active", editor.active_tool, "deployment")
	_expect("new deployment starts empty", editor.deployment_draft.size(), 0)
	_expect("unchanged deployment cannot apply", editor.deployment_apply_button.disabled, true)
	editor._paint_cell(0)
	editor._paint_cell(1)
	_expect("deployment draft has two cells", editor.deployment_draft, [0, 1])
	_expect("deployment draft does not edit source", editor.source, before_deployment)
	_expect("pending deployment is visible", editor.grid.get_child(0).tooltip_text.contains("PENDING DEPLOYMENT"), true)
	_expect("changed deployment can apply", editor.deployment_apply_button.disabled, false)
	editor.more_button.pressed.emit()
	_expect("deployment draft blocks the menu that resizes or changes maps", editor.more_layer.visible, false)
	_expect("blocked menu explains how to finish deployment", editor.status_label.text, "APPLY OR CANCEL THE DEPLOYMENT DRAFT FIRST")
	_expect("blocked menu keeps the pending deployment tiles", editor.deployment_draft, [0, 1])
	editor._apply_deployment_edit()
	await process_frame
	var with_deployment: Dictionary = _parse(editor.source)
	_expect("deployment is added", with_deployment.campaigns[0].flow.nodes[0].deployment.tiles.size(), 2)
	_expect("deployment receives portable id", with_deployment.campaigns[0].flow.nodes[0].deployment.id, "deployment")
	_expect("deployment apply exits draft", editor.deployment_editing, false)
	editor.more_button.pressed.emit()
	_expect("applying deployment makes the map actions available again", editor.more_layer.visible, true)
	editor._close_more()
	_expect("deployment is one undo command", editor.undo_stack.size(), 8)
	_expect("saved deployment remains visible", editor.grid.get_child(0).tooltip_text.contains("DEPLOYMENT ZONE"), true)
	editor._undo()
	await process_frame
	_expect("deployment undo removes rule", _parse(editor.source).campaigns[0].flow.nodes[0].has("deployment"), false)
	editor._redo()
	await process_frame
	_expect("deployment redo restores rule", _parse(editor.source).campaigns[0].flow.nodes[0].deployment.tiles.size(), 2)

	var before_invalid_deployment: String = editor.source
	editor._begin_deployment_edit()
	editor._paint_cell(0)
	_expect("invalid draft leaves one unoccupied cell", editor.deployment_draft, [1])
	editor._apply_deployment_edit()
	_expect("unoccupied deployment is refused", editor.source, before_invalid_deployment)
	_expect("refused deployment stays editable", editor.deployment_editing, true)
	_expect("deployment refusal names semantic rule", editor.status_label.text.contains("INVALID_DEPLOYMENT"), true)
	editor._cancel_deployment_edit()
	_expect("deployment cancel exits draft", editor.deployment_editing, false)
	_expect("deployment cancel preserves source", editor.source, before_invalid_deployment)

	# The starter has one ally, so give this focused capacity check a second
	# authored company member and restore the fixture afterwards.
	var before_capacity_check: String = editor.source
	var capacity_fixture := _parse(editor.source)
	var reserve_member: Dictionary = capacity_fixture.campaigns[0].roster[0].duplicate(true)
	reserve_member.id = "capacity_reserve"
	reserve_member.name = "Capacity Reserve"
	capacity_fixture.campaigns[0].roster.append(reserve_member)
	var reserve_placement: Dictionary = capacity_fixture.campaigns[0].flow.nodes[0].placements[0].duplicate(true)
	reserve_placement.id = "capacity_reserve"
	reserve_placement.memberId = "capacity_reserve"
	reserve_placement.x = 1
	reserve_placement.y = 0
	capacity_fixture.campaigns[0].flow.nodes[0].placements.append(reserve_placement)
	editor.source = JSON.stringify(editor._integer_numbers(capacity_fixture), "  ", true) + "\n"
	_expect("capacity fixture remains portable", editor.compiler.compile_source_json(editor.source).ok, true)
	editor._read_source()
	editor._refresh_maps_after_edit(0)
	editor._begin_deployment_edit()
	_expect("deployment explains an unlimited company by default", editor.deployment_capacity_label.text, "NO FIELDING LIMIT")
	editor._change_deployment_capacity(1)
	_expect("capacity guidance names the company size", editor.deployment_capacity_label.text, "FIELD UP TO 1 OF 2 ALLIES")
	_expect("capacity cannot be raised to an unreachable value", editor.deployment_capacity_plus.disabled, true)
	editor._apply_deployment_edit()
	await process_frame
	_expect("deployment authors its fielding limit", int(_parse(editor.source).campaigns[0].flow.nodes[0].deployment.capacity), 1)
	_expect("capacity edit preserves the authored zone", _parse(editor.source).campaigns[0].flow.nodes[0].deployment.tiles.size(), 2)
	editor.source = before_capacity_check
	editor.undo_stack.pop_back()
	editor.redo_stack.clear()
	editor._read_source()
	editor._refresh_maps_after_edit(0)

	var preceding_map: Dictionary = editor._current_map().duplicate(true)
	editor._open_new_chapter()
	await process_frame
	_expect("next chapter overlay opens", editor.chapter_layer.visible, true)
	_expect("next chapter name receives focus", editor.chapter_title.has_focus(), true)
	editor.chapter_title.text = "Second Crossing"
	editor._create_chapter()
	await process_frame
	var with_new_map := _parse(editor.source)
	_expect("next chapter adds a map", with_new_map.maps.size(), 3)
	_expect("next chapter adds story and battle", with_new_map.campaigns[0].flow.nodes.size(), 4)
	_expect("new map receives portable id", with_new_map.maps[2].id, "chapter_1_map")
	_expect("new map receives the chapter name", with_new_map.maps[2].name, "Second Crossing")
	_expect("new map keeps the working width", int(with_new_map.maps[2].width), int(preceding_map.width))
	_expect("new map keeps the working height", int(with_new_map.maps[2].height), int(preceding_map.height))
	_expect("new map uses selected terrain", with_new_map.maps[2].terrain[-1], "forest")
	_expect("new map becomes selected", editor.map_index, 2)
	_expect("new battle is immediately editable", editor.encounters.size(), 1)
	_expect("new chapter is one undo command", editor.undo_stack.size(), 9)
	editor._undo()
	await process_frame
	_expect("chapter undo removes map", _parse(editor.source).maps.size(), 2)
	_expect("chapter undo removes flow nodes", _parse(editor.source).campaigns[0].flow.nodes.size(), 2)
	_expect("chapter undo refreshes selector", editor.map_select.item_count, 2)
	editor._redo()
	await process_frame
	_expect("chapter redo restores map", _parse(editor.source).maps.size(), 3)
	_expect("chapter redo restores flow", _parse(editor.source).campaigns[0].flow.nodes.size(), 4)
	_expect("chapter redo refreshes selector", editor.map_select.item_count, 3)
	_choose_demo_battle(editor)
	var objective_count_before: int = _parse(editor.source).objectives.size()
	editor._open_objectives()
	_expect("objective editor opens", editor.objective_layer.visible, true)
	_expect("assigned objectives are listed", editor.objective_candidates.is_empty(), false)
	var available_goals: Array = editor.project.objectives
	var escort_target: Dictionary = editor.objective_targets[0]
	var escort := {"id": "fitting_exit", "kind": "reachTiles", "side": escort_target.side,
		"targetPlacementId": escort_target.id, "exitTiles": [{"x": 0, "y": 0}]}
	var distant_exit := escort.duplicate(true)
	distant_exit.id = "outside_exit"
	distant_exit.exitTiles = [{"x": editor._current_map().width, "y": 0}]
	var wrong_side := escort.duplicate(true)
	wrong_side.id = "opposing_exit"
	wrong_side.side = "second" if escort.side == "first" else "first"
	available_goals.append_array([escort, distant_exit, wrong_side])
	editor._cycle_objective_mode()
	var shown_goals: Array = editor.objective_candidates.map(func(goal: Dictionary) -> String: return goal.id)
	_expect("a compatible escape goal is available", shown_goals.has("fitting_exit"), true)
	_expect("an escape goal for a larger map is omitted", shown_goals.has("outside_exit"), false)
	_expect("an escape goal for a unit on the other team is omitted", shown_goals.has("opposing_exit"), false)
	available_goals.resize(available_goals.size() - 3)
	editor._cycle_objective_mode()
	_expect("objective editor reaches new mode", editor.objective_mode, "new")
	for step in 3:
		editor._cycle_objective_kind()
	editor.objective_rounds_input.get_line_edit().text = "4"
	editor._apply_objective_action()
	await process_frame
	var with_objective := _parse(editor.source)
	_expect("objective editor creates a definition", with_objective.objectives.size(), objective_count_before + 1)
	_expect("new objective is attached to encounter", with_objective.campaigns[0].flow.nodes[0].objectiveIds.has("survive_rounds"), true)
	_expect("new objective carries authored rounds", int(with_objective.objectives[-1].rounds), 4)
	_expect("objective summary hides its source identity", editor.objective_candidate_label.text.contains("SURVIVE_ROUNDS"), false)
	editor._close_objectives()
	await process_frame

	editor._open_surroundings()
	_expect("outside-area editor opens", editor.surroundings_layer.visible, true)
	_expect("edge continuation is the initial outside mode", editor.surroundings_mode, "continue")
	_expect("live outside preview surrounds the board before apply", editor.grid.get_child_count(), 90)
	editor._cycle_surroundings_mode()
	_expect("outside mode cycles to one-terrain fill", editor.surroundings_mode, "fill")
	editor.surroundings_fill_terrain = "forest"
	editor._update_surroundings_view()
	_expect("coverage guidance names the generated cell count", editor.surroundings_guidance_label.text.contains("78"), true)
	editor._apply_surroundings()
	await process_frame
	var filled_outside: Dictionary = _parse(editor.source).maps[0].surroundings
	_expect("terrain fill policy is authored", filled_outside.mode, "fill")
	_expect("chosen outside terrain is portable", filled_outside.terrainId, "forest")
	_expect("recommended outside depth is authored", int(filled_outside.depth), 3)
	_expect("filled ring is visible around the board", editor.grid.get_child_count(), 90)

	editor._open_surroundings()
	editor._cycle_surroundings_mode()
	editor._apply_surroundings()
	await process_frame
	var blended_outside: Dictionary = _parse(editor.source).maps[0].surroundings
	_expect("natural blend policy is authored", blended_outside.mode, "blend")
	_expect("natural blend keeps its chosen destination", blended_outside.terrainId, "forest")
	_expect("outside tooltip states the cell is non-playable", editor.grid.get_child(0).tooltip_text.contains("can never enter"), true)
	editor._open_setup()
	_expect("another chapter makes setup reuse available", editor.copy_setup_button.disabled, false)
	editor._setup_copy()
	await process_frame
	_expect("copy setup picker opens from battle setup", editor.copy_setup_layer.visible, true)
	_expect("copy setup begins with its named source", editor.copy_setup_select.has_focus(), true)
	_expect("copy setup stays inside the current campaign", editor.copy_setup_select.item_count, 1)
	_expect("copy setup previews portable content", editor.copy_setup_summary.text.contains("characters"), true)
	var copied_talk_probe: Array = editor._copied_setup_placements({
		"placements": [{
			"id": "speaker",
			"talk": {"flagId": "talk_hidden"},
		}]
	})
	_expect("copy setup does not share hidden conversation memory", copied_talk_probe[0].has("talk"), false)
	var copy_target_before: Dictionary = _parse(editor.source).campaigns[0].flow.nodes[0].duplicate(true)
	editor._apply_copy_setup()
	await process_frame
	var copied_setup: Dictionary = _parse(editor.source).campaigns[0].flow.nodes[0]
	_expect("copied setup replaces the target goals", copied_setup.objectiveIds.has("survive_rounds"), false)
	_expect("copied setup preserves battle identity", str(copied_setup.id), str(copy_target_before.id))
	_expect("copied setup preserves battle name", str(copied_setup.name), str(copy_target_before.name))
	_expect("copied setup preserves target map", str(copied_setup.mapId), str(copy_target_before.mapId))
	editor._undo()
	await process_frame
	_expect("copy setup is one undo", _parse(editor.source).campaigns[0].flow.nodes[0].objectiveIds.has("survive_rounds"), true)
	editor._redo()
	await process_frame
	_expect("copy setup is redoable", _parse(editor.source).campaigns[0].flow.nodes[0].objectiveIds.has("survive_rounds"), false)
	editor._undo()
	await process_frame
	_expect("copy setup undo restores authored target", _parse(editor.source).campaigns[0].flow.nodes[0].objectiveIds.has("survive_rounds"), true)

	var before_talk_copy: String = editor.source
	var copy_fixture := _parse(editor.source)
	var copy_nodes: Array = copy_fixture.campaigns[0].flow.nodes
	var talk_target: Dictionary = copy_nodes[0].placements[1]
	talk_target.talk = {"flagId": "keep_original_talk"}
	for node: Dictionary in copy_nodes:
		if node.get("kind") != "encounter" or node.id == copy_nodes[0].id:
			continue
		var reinforcement: Dictionary = node.placements[1].duplicate(true)
		reinforcement.id = "entry_reinforcement"
		node.placements.append(reinforcement)
		node.entryAreas = [{"id": "test_gate", "name": "Gate", "tiles": [{"x": 0, "y": 0}],
			"wavePlacementIds": [reinforcement.id]}]
	editor.source = JSON.stringify(editor._integer_numbers(copy_fixture))
	editor._read_source()
	editor._refresh_maps_after_edit(0)
	editor._open_setup()
	editor._setup_copy()
	editor._apply_copy_setup()
	var event_setup: Dictionary = _parse(editor.source).campaigns[0].flow.nodes[0]
	_expect("copy setup preserves the target's existing Talk flag",
		event_setup.placements[1].get("talk", {}).get("flagId"), "keep_original_talk")
	_expect("copy setup preserves the incoming reinforcement trigger",
		event_setup.get("entryAreas", []).any(func(area: Dictionary) -> bool: return "entry_reinforcement" in area.wavePlacementIds), true)
	_expect("copied event setup remains playable", editor.compiler.compile_source_json(editor.source).ok, true)
	editor._undo()
	editor.source = before_talk_copy
	editor._read_source()
	editor._refresh_maps_after_edit(0)

	var original_map_id := str(_parse(editor.source).maps[0].id)
	var original_battle_id := str(_parse(editor.source).campaigns[0].flow.nodes[0].id)
	editor._open_more()
	editor._more_rename()
	_expect("map and battle names open from less-used options", editor.rename_layer.visible, true)
	_expect("map name receives text-entry focus", editor.rename_map_input.has_focus(), true)
	_expect("existing map name is shown", editor.rename_map_input.text, "Dawn Bridge")
	_expect("existing battle name is shown", editor.rename_battle_input.text, "A Friendly Rivalry")
	editor.rename_map_input.text = "   "
	editor._apply_rename()
	_expect("empty map name is refused", editor.rename_layer.visible, true)
	_expect("empty map name returns focus", editor.rename_map_input.has_focus(), true)
	editor.rename_map_input.text = "Fordlight Crossing"
	editor.rename_battle_input.text = "First Stand at Fordlight"
	editor._apply_rename()
	await process_frame
	var renamed := _parse(editor.source)
	_expect("map receives player-facing name", str(renamed.maps[0].name), "Fordlight Crossing")
	_expect("battle receives player-facing name", str(renamed.campaigns[0].flow.nodes[0].name), "First Stand at Fordlight")
	_expect("map identity survives rename", str(renamed.maps[0].id), original_map_id)
	_expect("battle identity survives rename", str(renamed.campaigns[0].flow.nodes[0].id), original_battle_id)
	_expect("map selector refreshes renamed choice", editor.map_select.get_item_text(0), "Fordlight Crossing")
	_expect("battle selector refreshes renamed choice", editor.encounter_select.get_item_text(0).contains("First Stand at Fordlight"), true)
	editor._undo()
	await process_frame
	_expect("map and battle rename is one undo", str(_parse(editor.source).maps[0].name), "Dawn Bridge")
	_expect("rename undo restores battle name", str(_parse(editor.source).campaigns[0].flow.nodes[0].name), "A Friendly Rivalry")
	editor._redo()
	await process_frame
	_expect("rename redo restores map name", str(_parse(editor.source).maps[0].name), "Fordlight Crossing")
	_expect("rename redo restores battle name", str(_parse(editor.source).campaigns[0].flow.nodes[0].name), "First Stand at Fordlight")

	_choose_demo_battle(editor)
	var used_map_source: String = editor.source
	editor._open_more()
	editor._more_delete_map()
	await process_frame
	_expect("map where-used review opens from map options", editor.dependency_layer.visible, true)
	_expect("map where-used review names the selected map", editor.dependency_heading.text.contains("FORDLIGHT CROSSING"), true)
	_expect("map where-used review names a real battle", editor.dependency_uses.text.contains("First Stand at Fordlight"), true)
	_expect("used map cannot be deleted", editor.dependency_confirm_button.disabled, true)
	_expect("used map deletion is refused", editor._confirm_map_delete(), false)
	_expect("used map refusal preserves source", editor.source, used_map_source)
	editor._close_dependency_review()
	await process_frame
	_expect("map delete review returns to map options", editor.more_layer.visible, true)
	_expect("map delete review returns focus", editor.delete_map_button.has_focus(), true)
	editor._close_more()

	editor._create_map()
	await process_frame
	_expect("unused map fixture is selected", str(editor._current_map().id), "map_1")
	editor._open_more()
	editor._more_delete_map()
	_expect("unused map receives a confirmation preview", editor.dependency_layer.visible, true)
	_expect("unused map preview reports no references", editor.dependency_uses.text, "No campaign or battle references this map.")
	_expect("unused map can be deliberately deleted", editor.dependency_confirm_button.disabled, false)
	var history_before_map_delete: int = editor.undo_stack.size()
	_expect("unused map deletion succeeds", editor._confirm_map_delete(), true)
	_expect("map deletion closes confirmation", editor.dependency_layer.visible, false)
	_expect("unused map definition is removed", _has_map(_parse(editor.source), "map_1"), false)
	_expect("map deletion records exactly one undo step", editor.undo_stack.size(), history_before_map_delete + 1)
	editor._undo()
	await process_frame
	_expect("map deletion is undoable", _has_map(_parse(editor.source), "map_1"), true)
	editor._redo()
	await process_frame
	_expect("map deletion is redoable", _has_map(_parse(editor.source), "map_1"), false)
	var protected_map_source: String = editor.source
	editor.dependency_category = "theme"
	editor.dependency_id = "autumn"
	_expect("shared terrain theme deletion is refused", editor._confirm_map_delete(), false)
	_expect("shared terrain refusal preserves source", editor.source, protected_map_source)
	editor.dependency_category = "map"
	editor.dependency_id = "missing_map"
	_expect("missing map deletion is refused", editor._confirm_map_delete(), false)
	_expect("missing map refusal preserves source", editor.source, protected_map_source)
	_choose_demo_battle(editor)

	var before_variant := _parse(editor.source)
	var baseline_ally: Dictionary = before_variant.campaigns[0].flow.nodes[0].placements[0]
	var baseline_width := int(before_variant.maps[0].width)
	var baseline_cell := int(baseline_ally.y) * baseline_width + int(baseline_ally.x)
	var coop_cell := -1
	for candidate_cell in baseline_width * int(before_variant.maps[0].height):
		if candidate_cell == baseline_cell or not editor._placement_at(candidate_cell, baseline_width).is_empty():
			continue
		var terrain_name := str(before_variant.maps[0].terrain[candidate_cell])
		if not terrain_name.contains("water") and not terrain_name.contains("mountain"):
			coop_cell = candidate_cell
			break
	_expect("fixture has room for a distinct co-op start", coop_cell >= 0, true)
	editor.experience_tabs.current_tab = 1
	_expect("map can preview the co-op variant", editor.preview_players, 2)
	editor._select_tool("unit")
	editor._paint_cell(baseline_cell)
	editor._paint_cell(coop_cell)
	await process_frame
	var with_coop_start := _parse(editor.source)
	var moved_ally: Dictionary = with_coop_start.campaigns[0].flow.nodes[0].placements[0]
	_expect("co-op move preserves the solo x", int(moved_ally.x), int(baseline_ally.x))
	_expect("co-op move preserves the solo y", int(moved_ally.y), int(baseline_ally.y))
	_expect("co-op move authors its own x", int(moved_ally.twoPlayerPosition.x), coop_cell % baseline_width)
	_expect("co-op move authors its own y", int(moved_ally.twoPlayerPosition.y), coop_cell / baseline_width)
	_expect(
		"co-op board explains both starting cells",
		editor.grid.get_child(editor._map_grid_child(coop_cell)).tooltip_text.contains("1P"),
		true
	)
	var variant_source: String = editor.source
	var variant_undo_size: int = editor.undo_stack.size()
	editor.experience_tabs.current_tab = 0
	_expect("solo preview returns the ally to its baseline", editor._placement_at(baseline_cell, baseline_width).is_empty(), false)
	_expect("map tabs sit directly above the board", editor.experience_tabs.get_parent(), editor.mobile_board_scroll.get_parent())
	_expect("map offers two placement tabs", editor.experience_tabs.tab_count, 2)
	_expect("solo tab retains its universal shorthand", editor.experience_tabs.get_tab_title(0), "1P")
	_expect("co-op tab retains its universal shorthand", editor.experience_tabs.get_tab_title(1), "2P")
	editor.experience_tabs.current_tab = 1
	_expect("returning to co-op retains its edited position", editor._placement_at(coop_cell, baseline_width).get("id"), baseline_ally.id)
	editor.experience_tabs.current_tab = 0
	_expect("comparing placement tabs never edits the source", editor.source, variant_source)
	_expect("comparing placement tabs never adds undo entries", editor.undo_stack.size(), variant_undo_size)


	editor._open_forces()
	await process_frame
	_expect("opening forces and waves opens from battle setup", editor.forces_layer.visible, true)
	_expect("wave editor lists authored opponents", editor.force_candidates.is_empty(), false)
	_expect("ordinary opponents start on the board", editor.force_mode, "opening")
	var wave_placement_id := str(editor._selected_force().get("id", ""))
	_expect("opening forces hide arrival fields", editor.forces_arrival_fields.visible, false)
	editor.forces_mode_button.pressed.emit()
	_expect("single arrival exposes its round", editor.forces_arrival_fields.visible, true)
	_expect("single arrival hides repeat fields", editor.forces_repeat_row.visible, false)
	editor.forces_mode_button.pressed.emit()
	editor.forces_round_input.get_line_edit().text = "5"
	editor.forces_every_input.get_line_edit().text = "3"
	editor.forces_times_input.get_line_edit().text = "4"
	editor.force_behavior = "pursue"
	editor._update_forces_view()
	_expect("repeating mode reveals cadence controls", editor.forces_repeat_row.visible, true)
	editor.forces_apply_button.pressed.emit()
	await process_frame
	var with_wave := _parse(editor.source)
	var readiness = load("res://scripts/creator/campaign_readiness.gd")
	var wave_battle: Dictionary = with_wave.campaigns[0].flow.nodes[0]
	_expect("a sole reinforcement remains editable but cannot be playtested", readiness.can_test_battle(wave_battle, 1), false)
	with_wave.campaigns[0].playerMode = "one"
	_expect("export identifies the missing opening opponent", readiness.playable_export(with_wave, str(with_wave.campaigns[0].id)).get("code"), "missing_opening_opponent")
	var gated_battle := wave_battle.duplicate(true)
	for placement: Dictionary in gated_battle.placements:
		if placement.id == wave_placement_id: placement.erase("arrival")
	gated_battle.entryAreas = [{"wavePlacementIds": [wave_placement_id]}]
	_expect("an area-triggered wave is absent from the opening count", readiness.opening_sides(gated_battle, 1).opponents, 0)
	var authored_wave: Dictionary = {}
	for placement_value: Variant in with_wave.campaigns[0].flow.nodes[0].placements:
		if placement_value is Dictionary and str(placement_value.get("id", "")) == wave_placement_id:
			authored_wave = placement_value
			break
	_expect("wave keeps the selected opponent", authored_wave.is_empty(), false)
	_expect("wave authors its first arrival", int(authored_wave.arrival.round), 5)
	_expect("wave authors its cadence", int(authored_wave.arrival.every), 3)
	_expect("wave authors its total arrivals", int(authored_wave.arrival.times), 4)
	_expect("wave can advance toward the players", str(authored_wave.behavior), "pursue")
	var wave_cell := int(authored_wave.y) * int(with_wave.maps[0].width) + int(authored_wave.x)
	_expect(
		"scheduled arrival remains visible on the board",
		editor.grid.get_child(editor._map_grid_child(wave_cell)).tooltip_text.contains("ARRIVES ROUND 5"),
		true
	)
	editor._close_forces()
	editor.experience_tabs.current_tab = 1
	editor._select_tool("unit")
	var wave_width := int(with_wave.maps[0].width)
	editor._move_unit_at(wave_cell, wave_width)
	editor._move_unit_at(0, wave_width)
	var moved_wave: Dictionary = editor._placement_at(0, wave_width)
	_expect("2P placement can move a timed reinforcement", moved_wave.get("id"), wave_placement_id)
	_expect("the wave moves at its actual arrival point", Vector2i(int(moved_wave.get("x", -1)), int(moved_wave.get("y", -1))), Vector2i.ZERO)
	_expect("a wave move retains the arrival schedule", moved_wave.get("arrival", {}), authored_wave.arrival)
	_expect("a wave never gains a forbidden starting position override", moved_wave.has("twoPlayerPosition"), false)
	editor._undo()
	editor.experience_tabs.current_tab = 0
	editor._open_forces()
	# This fixture has one opponent. Restore it to the opening force so the
	# existing draft-play handoff below still enters a live battle.
	editor.force_mode = "opening"
	editor._apply_force_schedule()
	await process_frame
	var restored_opening := _parse(editor.source)
	for placement_value: Variant in restored_opening.campaigns[0].flow.nodes[0].placements:
		if placement_value is Dictionary and str(placement_value.get("id", "")) == wave_placement_id:
			_expect("wave can return to the opening force", placement_value.has("arrival"), false)
			break
	editor.force_behavior = "patrol"
	editor._update_forces_view()
	_expect("patrol behavior reveals its map workflow", editor.forces_patrol_button.visible, true)
	_expect("a patrol cannot apply without a route", editor.forces_apply_button.disabled, true)
	editor._begin_patrol_edit()
	_expect("patrol route is authored directly on the map", editor.active_tool, "patrol")
	editor._paint_cell(1)
	editor._paint_cell(2)
	_expect("patrol draft keeps waypoint order", editor.patrol_draft, [1, 2])
	_expect("patrol waypoint is numbered on the board", editor.grid.get_child(editor._map_grid_child(1)).tooltip_text.contains("WAYPOINT 1"), true)
	editor.more_button.pressed.emit()
	_expect("patrol draft blocks the menu that resizes or changes maps", editor.more_layer.visible, false)
	_expect("blocked menu explains how to finish the patrol", editor.status_label.text, "APPLY OR CANCEL THE PATROL ROUTE FIRST")
	_expect("blocked menu keeps the pending patrol route", editor.patrol_draft, [1, 2])
	editor._apply_patrol_edit()
	await process_frame
	var with_patrol := _parse(editor.source)
	var patrolling_force: Dictionary = {}
	for placement_value: Variant in with_patrol.campaigns[0].flow.nodes[0].placements:
		if placement_value is Dictionary and str(placement_value.get("id", "")) == wave_placement_id:
			patrolling_force = placement_value
			break
	_expect("patrol route selects portable patrol behavior", str(patrolling_force.behavior), "patrol")
	_expect("patrol stores two ordered points", patrolling_force.patrolPoints.size(), 2)
	_expect("first patrol point preserves its x", int(patrolling_force.patrolPoints[0].x), 1)
	_expect("second patrol point preserves its x", int(patrolling_force.patrolPoints[1].x), 2)
	editor._close_forces()
	editor._open_resize()
	editor._set_resize_dimensions(2, int(editor._current_map().height))
	_expect("resize detects a patrol waypoint outside the new board", editor.resize_preview.patrol_clipped, 1)
	_expect("resize names the patrol waypoint issue", editor.resize_preview_label.text.contains("Patrol waypoints"), true)
	editor._close_resize()
	editor._open_forces()
	editor._begin_patrol_edit()
	editor._clear_patrol_points()
	editor._apply_patrol_edit()
	await process_frame
	var cleared_patrol := _parse(editor.source)
	for placement_value: Variant in cleared_patrol.campaigns[0].flow.nodes[0].placements:
		if placement_value is Dictionary and str(placement_value.get("id", "")) == wave_placement_id:
			_expect("clearing a patrol returns the opponent to holding", str(placement_value.behavior), "hold")
			_expect("clearing a patrol omits stale waypoints", placement_value.has("patrolPoints"), false)
			break
	editor._close_forces()
	await process_frame

	editor._open_moments()
	_expect("scripted moments have a focused manager", editor.moments_layer.visible, true)
	_expect("new moments begin available to both variants", editor.moment_two_player_only, false)
	editor._add_battle_moment("stageOpens")
	await process_frame
	_expect("opening moment receives a reusable scene", _parse(editor.source).campaigns[0].flow.nodes[0].moments.size(), 1)
	editor.moment_target_index = 1
	editor._toggle_moment_players()
	editor._add_battle_moment("characterFalls")
	await process_frame
	var with_moments := _parse(editor.source)
	_expect("fall moment follows the opening in authored order", str(with_moments.campaigns[0].flow.nodes[0].moments[1].when.kind), "characterFalls")
	_expect("fall moment names the selected character", str(with_moments.campaigns[0].flow.nodes[0].moments[1].when.placementId), wave_placement_id)
	_expect("a moment can belong only to the co-op story", int(with_moments.campaigns[0].flow.nodes[0].moments[1].minimumPlayers), 2)
	var fall_moment_id := str(with_moments.campaigns[0].flow.nodes[0].moments[1].id)
	editor._move_battle_moment(-1)
	await process_frame
	var reordered_moments: Array = _parse(editor.source).campaigns[0].flow.nodes[0].moments
	_expect("moment ordering is portable array order", str(reordered_moments[0].id), fall_moment_id)
	_expect("moving a moment keeps its scene trigger", str(reordered_moments[0].when.kind), "characterFalls")
	editor._remove_battle_moment()
	await process_frame
	_expect("moment removal leaves the other ordered scene", _parse(editor.source).campaigns[0].flow.nodes[0].moments.size(), 1)
	editor._close_moments()
	await process_frame

	# Keep one authored mask in the saved draft so the real compiler/session/player
	# path is exercised rather than only the editor's source mutation.
	editor.visibility_radius = 1
	var saved_visibility_cells: Array[int] = [0, 1]
	editor._apply_visual_visibility(saved_visibility_cells, -1, "visibility fixture")
	editor._save()
	_expect("save clears dirty state", editor.dirty, false)
	var stored: Dictionary = library.load_source(created.id)
	_expect("saved rectangle reopens", stored.project.maps[0].terrain[0], "forest")
	_expect("saved fill reopens", stored.project.maps[0].terrain[2], "ruins")
	_expect("saved resize reopens", int(stored.project.maps[0].width), 4)
	_expect("saved new chapter reopens", stored.project.maps[2].id, "chapter_1_map")
	_expect("saved unit move reopens", int(stored.project.campaigns[0].flow.nodes[0].placements[0].y), 0)
	_expect("saved unit removal reopens", stored.project.campaigns[0].flow.nodes[0].placements.size(), 2)
	_expect("saved deployment reopens", stored.project.campaigns[0].flow.nodes[0].deployment.tiles.size(), 2)
	_expect("saved objective reopens", stored.project.campaigns[0].flow.nodes[0].objectiveIds.has("survive_rounds"), true)
	_expect("saved outside presentation reopens", stored.project.maps[0].surroundings.mode, "blend")
	_expect("saved outside terrain reopens", stored.project.maps[0].surroundings.terrainId, "forest")
	_expect("saved visibility mask reopens", stored.project.maps[0].visualVisibility.hiddenCells.size(), 2)
	_expect("saved map name reopens", str(stored.project.maps[0].name), "Fordlight Crossing")
	_expect("saved battle name reopens", str(stored.project.campaigns[0].flow.nodes[0].name), "First Stand at Fordlight")
	var stored_force: Dictionary = {}
	for placement_value: Variant in stored.project.campaigns[0].flow.nodes[0].placements:
		if placement_value is Dictionary and str(placement_value.get("id", "")) == wave_placement_id:
			stored_force = placement_value
			break
	_expect("saved opening-force restoration reopens", stored_force.has("arrival"), false)
	_expect("saved force no longer carries a cleared patrol", stored_force.has("patrolPoints"), false)
	_expect("saved ordered battle opening reopens", str(stored.project.campaigns[0].flow.nodes[0].moments[0].when.kind), "stageOpens")
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	_expect("saved edit compiles", compiler.compile_source_json(stored.source).ok, true)

	var editor_preview_players: int = editor.preview_players
	editor._play_draft()
	# Draft compilation and the native campaign worker are asynchronous. Wait for
	# both the scene handoff and its separate presentation event instead of
	# assuming they land within two render frames on every PC.
	for frame in 120:
		await process_frame
		if (
			current_scene.name == "PC"
			and not current_scene.battle_surroundings.is_empty()
			and not current_scene.battle_visual_visibility.is_empty()
		):
			break
	_expect("edited draft opens in play scene", current_scene.name, "PC")
	if current_scene.name == "PC":
		_expect("edited draft campaign selected", current_scene.campaign_key, "demo_campaign")
		_expect("edited draft is marked as a preview", current_scene.draft_preview, true)
		_expect("map test uses the selected solo/co-op preview", current_scene.player_count, editor_preview_players)
		_expect("map test returns to the map editor", current_scene.preview_return_scene, "res://map_editor.tscn")
		_expect("draft preview cannot alter installed checkpoints", current_scene.campaign_save_root, "")
		_expect("draft publishes outside presentation", current_scene.battle_surroundings.get("mode", ""), "blend")
		_expect("draft publishes every decorative perimeter cell", current_scene.battle_surroundings.get("terrain", []).size(), 78)
		_expect("active renderer receives outside presentation", current_scene.board.get("surroundings"), current_scene.battle_surroundings)
		_expect("draft publishes visual visibility", current_scene.battle_visual_visibility.hidden_cells.size(), 2)
		_expect("active renderer receives visual visibility", current_scene.board.get("visual_visibility"), current_scene.battle_visual_visibility)
		_expect("draft remembers creator return", creator_context.project_id, created.id)
		current_scene._open_projects()
		await process_frame
		await process_frame
		_expect("session returns to same project", current_scene.name, "MapEditor")
		if current_scene.name == "MapEditor":
			_expect("returned project identity", current_scene.project_id, created.id)
			var returned_editor = current_scene
			returned_editor._select_tool("brush")
			returned_editor._select_terrain("water")
			returned_editor._paint_cell(0)
			_expect("map-to-story transition starts with unsaved work", returned_editor.dirty, true)
			returned_editor._open_story()
			await process_frame
			await process_frame
			_expect("next story opens without a discard prompt", current_scene.name, "StoryEditor")
			var transition_saved: Dictionary = library.load_source(created.id)
			_expect(
				"next story saves the map change automatically",
				transition_saved.project.maps[0].terrain[0],
				"water"
			)

	if failures == 0:
		print("map editor smoke passed")
	localization.call("select_language", prior_language, false)
	root.get_node("PCAudio").request_quit(1 if failures > 0 else 0)


func _exercise_demo_landmarks(editor: Control) -> void:
	var original: String = editor.source
	var terrain_by_tool := {
		"landmark_forest_orchard_tree": ["forest_orchard_tree", "forest"],
		"landmark_farmland_orchard_tree": ["farmland_orchard_tree", "farmland"],
		"landmark_orchard_bell": ["paved_orchard_bell", "paved"],
		"landmark_road_signal_beacon": ["road_signal_beacon", "road"],
		"landmark_paved_signal_beacon": ["paved_signal_beacon", "paved"],
		"landmark_watch_ruin": ["ruins_watch_ruin", "ruins"],
		"landmark_town_wall": ["mountain_town_wall", "paved"],
	}
	for tool: String in terrain_by_tool:
		var entry := -1
		for index: int in editor.landmark_select.item_count:
			if editor.landmark_select.get_item_metadata(index) == tool:
				entry = index
				break
		_expect("demo landmark is available in the chooser: " + tool, entry >= 0, true)
		if entry < 0:
			continue
		editor.landmark_select.select(entry)
		editor.landmark_select.item_selected.emit(entry)
		_expect("demo landmark is selected: " + tool, editor.active_tool, tool)
		var terrain: Array = terrain_by_tool[tool]
		var cells := [22, 23] if tool == "landmark_orchard_bell" else [22]
		editor._preview_stamp(22, 6)
		_expect("preview highlights the whole footprint: " + tool,
			editor.grid.get_child(cells.back()).has_node("StampPreview"), true)
		editor.grid.get_child(22).pressed.emit()
		await process_frame
		var map := _parse(editor.source).maps[0] as Dictionary
		_expect("stamp writes every footprint cell: " + tool, map.terrain.count(terrain[0]), cells.size())
		for cell: int in cells:
			_expect("stamp writes the expected tile index", map.terrain[cell], terrain[0])
		_expect("stamp creates one undo entry", editor.undo_stack.size(), 1)
		_expect("stamp compiles through the native project compiler", editor.compiler.compile_source_json(editor.source).ok, true)
		if tool == "landmark_orchard_bell":
			var stamped: String = editor.source
			editor._paint_cell(20)
			_expect("adjacent bell gets an explanation", editor.status_label.text.contains("ONE TILE BETWEEN BELLS"), true)
			editor._paint_cell(17)
			_expect("right-edge bell cannot wrap into the next row", editor.source, stamped)
			editor._open_resize()
			editor._set_resize_dimensions(5, 4)
			_expect("resizing cannot clip off half a bell", editor.resize_apply_button.disabled, true)
			_expect("resize explains the cut footprint", editor.resize_preview_label.text.contains("CUTS THROUGH ORCHARD BELL"), true)
			editor._close_resize()
			editor.palette_buttons["grass"].pressed.emit()
			_expect("choosing ground switches from the stamp back to painting", editor.active_tool, "brush")
			editor._paint_cell(23)
			_expect("brush cannot repaint one half of a bell", editor.source, stamped)
		editor._select_tool("landmark_remove")
		editor._paint_cell(cells.back())
		for cell: int in cells:
			_expect("removal restores the appropriate ground", _parse(editor.source).maps[0].terrain[cell], terrain[1])
		editor._undo()
		editor._undo()
		await process_frame
		_expect("stamp and removal undo to the exact previous source", editor.source, original)
	editor._select_tool("landmark_paved_signal_beacon")
	editor._paint_cell(0)
	_expect("a walkable landmark can share a tile with a character", _parse(editor.source).maps[0].terrain[0], "paved_signal_beacon")
	editor._undo()
	editor._select_tool("landmark_town_wall")
	editor._paint_cell(0)
	_expect("a blocked town wall cannot displace a character", editor.source, original)


func _parse(value: String) -> Dictionary:
	var parsed: Variant = JSON.parse_string(value)
	if not parsed is Dictionary:
		_fail("source was not readable JSON")
		return {}
	return parsed


func _has_map(project: Dictionary, identity: String) -> bool:
	for value: Variant in project.get("maps", []):
		if value is Dictionary and str(value.get("id", "")) == identity:
			return true
	return false


func _tree_has_text(node: Node, expected: String) -> bool:
	if node is Label or node is Button:
		if expected in str(node.text):
			return true
	for child: Node in node.get_children():
		if _tree_has_text(child, expected):
			return true
	return false


func _capture_guide_frame(directory: String, file_name: String) -> void:
	for frame in 8:
		await process_frame
	var texture := get_root().get_texture()
	if texture == null:
		_fail("terrain guide viewport texture was unavailable")
		return
	var error := texture.get_image().save_png(directory.path_join(file_name))
	if error != OK:
		_fail("terrain guide frame could not be saved: %s" % file_name)


func _argument_path(prefix: String) -> String:
	for argument: String in OS.get_cmdline_user_args():
		if argument.begins_with(prefix):
			return argument.trim_prefix(prefix)
	return ""


func _expect(label: String, actual: Variant, expected: Variant) -> void:
	if actual != expected:
		_fail("%s: expected %s, got %s" % [label, expected, actual])


func _fail(message: String) -> void:
	failures += 1
	push_error(message)


func _choose_demo_battle(editor: Control) -> void:
	editor.map_select.select(0)
	editor.map_select.item_selected.emit(0)
	for index in editor.encounters.size():
		var encounter: Dictionary = editor.encounters[index]
		if str(encounter.campaign_id) == "demo_campaign" and str(encounter.node.id) == "bridge_encounter":
			editor.encounter_select.select(index)
			editor.encounter_select.item_selected.emit(index)
			return
	_fail("demo battle remains available on its shared map")

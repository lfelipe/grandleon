# SPDX-License-Identifier: MIT
extends SceneTree
const ProjectLibrary = preload("res://scripts/creator/project_library.gd")
const LocalCampaigns = preload("res://scripts/creator/local_campaigns.gd")
const PortableExporter = preload("res://scripts/creator/portable_campaign_exporter.gd")

class BundlePublishFailure extends PortableExporter:
	func _publish_bundle(_staged: String, _destination: String) -> Error:
		return ERR_CANT_CREATE

class CountingCampaigns extends LocalCampaigns:
	var inspections := 0

	func inspect_file(path: String) -> Dictionary:
		inspections += 1
		return super.inspect_file(path)

var failed := false
func _initialize() -> void:
	call_deferred("_run")
func check(value: bool, message: String) -> void:
	if not value:
		failed = true
		push_error(message)
func _run() -> void:
	var library = ProjectLibrary.new("user://portable-author-test-" + str(Time.get_ticks_usec()) + "/projects")
	var creator = load("res://creator.tscn").instantiate()
	creator.library = library
	root.add_child(creator)
	creator._open_new_campaign()
	creator.new_campaign_title.text = "Portable Lantern Road"
	creator._create_named_campaign(false)
	var projects: Array = library.list_projects()
	check(projects.size() == 1, "Actual New Campaign must create the authored project")
	if projects.is_empty(): quit(2); return
	var id: String = projects[0].id
	root.get_node("CreatorContext").open_project(id)
	var editor = load("res://map_editor.tscn").instantiate()
	editor.library = library
	root.add_child(editor)
	editor._select_tool("brush")
	editor._select_terrain("water")
	editor._paint_cell(0)
	await process_frame
	var first: Control
	var next: Control
	for cell: Node in editor.grid.get_children():
		if cell.get_meta("terrain_index", -1) == 2: first = cell
		elif cell.get_meta("terrain_index", -1) == 3: next = cell
	check(first != null and next != null, "Real map grid must expose touch paint cells")
	if first != null and next != null:
		var before: int = editor.undo_stack.size()
		var touch := InputEventScreenTouch.new()
		touch.index = 0
		touch.pressed = true
		touch.position = first.get_global_rect().get_center()
		root.push_input(touch, true)
		await process_frame
		var drag := InputEventScreenDrag.new()
		drag.index = 0
		drag.position = next.get_global_rect().get_center()
		drag.relative = drag.position - touch.position
		root.push_input(drag, true)
		await process_frame
		touch = InputEventScreenTouch.new()
		touch.index = 0
		touch.pressed = false
		touch.position = drag.position
		root.push_input(touch, true)
		await process_frame
		var terrain: Array = editor._current_map().terrain
		check(str(terrain[2]) == "water" and str(terrain[3]) == "water", "Real touch drag must paint both traversed cells")
		check(editor.undo_stack.size() == before + 1, "A touch brush stroke must remain one undoable edit")
	check(editor._save(), "Real terrain edit must save")
	check(str(library.load_source(id).project.maps[0].terrain[0]) == "water", "Authored edit must reach disk")
	creator._open_export_center(id, "Portable Lantern Road")
	check(creator.export_campaign_button != null and not creator.export_campaign_button.disabled, "Creator must expose portable campaign export")
	var result: Dictionary = creator._export_campaign_package(id, creator.export_campaign_id)
	check(result.get("ok", false), "Actual edited project must export through readiness and native compiler")
	if not result.get("ok", false):
		quit(2)
		return
	check(FileAccess.get_file_as_bytes(result.path) == result.package, "Exported GPK must be the actual compiled artifact")
	var exact_path: String = library.root_path.get_base_dir().path_join("chosen.gpk")
	var explicit: Dictionary = creator._export_campaign_package(id, creator.export_campaign_id, exact_path)
	check(explicit.get("ok", false) and explicit.path == exact_path, "An export can still publish to an explicit GPK path")
	var explicit_archive := FileAccess.get_file_as_bytes(str(explicit.get("bundle_path", "")))
	var local_games := CountingCampaigns.new(library.root_path.get_base_dir().path_join("local-imports"))
	var local: Dictionary = local_games.import_file(result.bundle_path)
	if not local.get("ok", false):
		push_error("Local import refused: " + JSON.stringify(local))
		quit(2)
		return
	check(local.get("ok", false) and local.package == result.package, "Playable envelope must validate and import its actual native GPK")
	check(local_games.import_file(result.bundle_path).get("id", "") == local.get("id", "missing"), "Identical reimport must preserve local save namespace")
	var installed_path: String = local_games.root.path_join(local.id).path_join("game.grandleon.game.zip")
	await create_timer(1.1).timeout
	var listed := local_games.entries()
	var inspections := local_games.inspections
	check(listed.size() == 1 and not listed[0].has("package"), "Listing keeps display metadata only")
	check(local_games.entries() == listed and local_games.inspections == inspections, "Unchanged library refresh reuses the validated listing")
	check(local_games.read_launch(local).ok and local_games.inspections == inspections + 1, "Launching still validates the stored package")
	check(PortableExporter.write_bytes(PackedByteArray([1, 2, 3]), installed_path).ok, "Fixture damages the installed archive")
	check(local_games.entries().is_empty(), "Damaged local campaign is excluded from the games library")
	check(local_games.import_file(result.bundle_path).get("ok", false), "Reimport repairs the damaged copy")
	var repaired: Dictionary = local_games.read_launch(local)
	check(local_games.entries().size() == 1 and repaired.get("package") == result.package and repaired.get("save_scope") == local.save_scope, "Repaired local campaign stays available with the same saves")
	var home = load(get_script().resource_path.get_base_dir().path_join("campaign_browser_home.gd")).new()
	home.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	home.local_campaigns = local_games
	home.catalog = load("res://scripts/campaign_catalog.gd").new(library.root_path.get_base_dir().path_join("catalog"), "")
	root.add_child(home)
	home.library = library
	home._refresh_games()
	var game_focus := ["local", local.id]
	home._restore_game_focus(game_focus)
	check(root.gui_get_focus_owner().get_meta("game_focus", []) == game_focus, "Imported campaign can take keyboard focus")
	home._refresh_games()
	await process_frame
	check(root.gui_get_focus_owner().get_meta("game_focus", []) == game_focus, "Home refresh restores the same campaign")
	home._play_local(local)
	check(home.player_choice_overlay.visible, "Playing the import offers the player count")
	home._refresh_games()
	await process_frame
	home._cancel_player_choice()
	check(root.gui_get_focus_owner().get_meta("game_focus", []) == game_focus, "Cancel returns focus to the rebuilt campaign button")
	var opened: Dictionary = home._import_campaign_file(result.bundle_path)
	check(opened.get("ok", false) and home.player_choice_overlay.visible, "Real Open Campaign handler must offer authored player choice")
	home._choose_players(1)
	check(home.observed_launch.players == 1 and home.observed_launch.package == result.package and not home.observed_launch.save_scope.is_empty(), "Imported game must stage genuine bytes, chosen players and isolated saves")
	var tampered: Dictionary = result.metadata.duplicate(true)
	tampered.playerMode = "two"
	var bad := str(result.bundle_path) + ".bad.zip"
	local_games.write_bundle(bad, result.package, tampered)
	check(not local_games.import_file(bad).get("ok", false), "Descriptor mode must match native authored campaign")
	tampered = result.metadata.duplicate(true)
	tampered.assets = {"kind": "custom"}
	local_games.write_bundle(bad, result.package, tampered)
	check(local_games.import_file(bad).get("error", "") == "unsupported_assets", "Imported game must reject unsupported assets")
	tampered = result.metadata.duplicate(true)
	tampered.minimumPlayerVersion = "999.0.0"
	local_games.write_bundle(bad, result.package, tampered)
	check(local_games.import_file(bad).get("error", "") == "incompatible_player", "Future-player requirements must be rejected before launch")
	tampered = result.metadata.duplicate(true)
	tampered.sha256 = "0".repeat(64)
	local_games.write_bundle(bad, result.package, tampered)
	check(local_games.import_file(bad).get("error", "") == "checksum_mismatch", "Package digest must match the descriptor")
	var corrupt := FileAccess.get_file_as_bytes(result.bundle_path)
	corrupt[42] = corrupt[42] ^ 1
	PortableExporter.write_bytes(corrupt, bad)
	check(not local_games.import_file(bad).get("ok", false), "ZIP entry CRC must be checked before native parsing")
	var compressed := ZIPPacker.new()
	compressed.open(bad)
	compressed.start_file("campaign.json")
	compressed.write_file("{}".to_utf8_buffer())
	compressed.close_file()
	compressed.start_file("campaign.gpk")
	compressed.write_file(result.package)
	compressed.close_file()
	compressed.close()
	check(not local_games.import_file(bad).get("ok", false), "Compressed archives must fail bounded stored-ZIP preflight")
	check(result.metadata.campaign == "first_adventure" and result.metadata.assets.kind == "builtin", "Portable metadata must select authored campaign and actual asset support")
	var source: Dictionary = library.export_project(id)
	check(source.get("ok", false), "Editable archive must export independently")
	var pc = ProjectLibrary.new(library.root_path.get_base_dir().path_join("pc/projects"))
	var imported: Dictionary = pc.import_project(source.path)
	check(imported.get("ok", false), "A separate PC library must import the real source archive")
	if imported.get("ok", false):
		var compiled: Dictionary = pc.compiler.compile_source_json(pc.load_source(imported.id).source)
		check(compiled.get("ok", false) and compiled.package == result.package, "Imported project must compile byte-identical native gameplay content")
	var session = ClassDB.instantiate("GrandleonSession")
	check(session.start_package(local_games.read_launch(local).package, "first_adventure", 1, "", "en"), "Portable GPK must start genuine native gameplay")
	var saw_battle := false
	var deadline := Time.get_ticks_msec() + 10000
	while not saw_battle and Time.get_ticks_msec() < deadline:
		await process_frame
		for event: Dictionary in session.poll():
			if event.get("type", "") == "management": session.submit_management("proceed")
			elif event.get("type", "") == "deployment_begins": session.submit_intent("begin")
			elif event.get("type", "") == "battle_begins":
				saw_battle = event.get("snapshot", {}).get("units", []).size() >= 4
	check(saw_battle, "Portable authored campaign must enter its real battle with both armies")
	session.stop()
	var before_second: Dictionary = library.load_source(id)
	var two_campaigns: Dictionary = before_second.project.duplicate(true)
	var alternate: Dictionary = two_campaigns.campaigns[0].duplicate(true)
	alternate.id = "alternate_adventure"
	alternate.name = "Alternate Adventure"
	two_campaigns.campaigns.append(alternate)
	check(library.save_source(id, JSON.stringify(integer_numbers(two_campaigns))).get("ok", false), "One project holds two selectable campaigns")
	var alternate_export: Dictionary = creator._export_campaign_package(id, "alternate_adventure")
	check(alternate_export.get("ok", false) and alternate_export.get("bundle_path", "") != result.bundle_path, "Portable filenames distinguish campaigns in the same project")
	check(FileAccess.get_file_as_bytes(result.path) == result.package, "A second campaign export keeps the first GPK intact")
	check(local_games.import_file(result.bundle_path).get("campaign", "") == "first_adventure", "The first bundle retains its campaign selection")
	check(library.save_source(id, before_second.source).get("ok", false), "Restore the single-campaign fixture for further editing")
	editor._select_terrain("water")
	editor._paint_cell(1)
	check(editor._save(), "Second authored edit must save")
	var newer: Dictionary = creator._export_campaign_package(id, creator.export_campaign_id)
	check(newer.path != result.path and FileAccess.get_file_as_bytes(result.path) == result.package,
		"An updated export publishes a separate generation and keeps the original")
	var refused := BundlePublishFailure.new(library).export_campaign_package(id, creator.export_campaign_id, exact_path)
	check(not refused.ok and FileAccess.get_file_as_bytes(exact_path) == explicit.package and
		FileAccess.get_file_as_bytes(explicit.bundle_path) == explicit_archive,
		"Failure to publish the second file rolls back the first and preserves both previous artifacts")
	var repeated: Dictionary = creator._export_campaign_package(id, creator.export_campaign_id, exact_path)
	check(repeated.get("ok", false) and repeated.package == newer.package,
		"A successful retry replaces the explicit export with both new artifacts")
	var imported_new: Dictionary = local_games.import_file(newer.bundle_path)
	check(imported_new.get("ok", false) and imported_new.id != local.id, "Changed native content must receive a distinct local save namespace")
	check(local_games.read_launch(local).package == result.package, "New import must preserve the earlier game's bytes and saves")
	DirAccess.remove_absolute(newer.bundle_path)
	check(local_games.read_launch(imported_new).get("ok", false), "Installed game must remain playable after original export document is removed")
	var legacy: Dictionary = library.load_source(id)
	legacy.project.schemaVersion = ProjectLibrary.SHOP_PREVIOUS_SCHEMA_VERSION
	var original := (JSON.stringify(integer_numbers(legacy.project)) + "\n").to_utf8_buffer()
	var directory: String = library.root_path.path_join(id)
	var primary := directory.path_join(ProjectLibrary.PROJECT_FILE)
	var previous := directory.path_join(ProjectLibrary.PREVIOUS_FILE)
	check(PortableExporter.write_bytes(original, primary).ok, "Legacy fixture writes its primary project")
	home._refresh_games()
	check(FileAccess.get_file_as_bytes(primary) == original, "Home listing leaves a legacy primary unchanged")
	check(PortableExporter.write_bytes(original, previous).ok and DirAccess.remove_absolute(primary) == OK,
		"Recovery fixture leaves only the previous copy")
	home._refresh_games()
	check(not FileAccess.file_exists(primary) and FileAccess.get_file_as_bytes(previous) == original,
		"Home listing leaves an available recovery untouched")
	check(not DirAccess.dir_exists_absolute(directory.path_join(ProjectLibrary.RECOVERY_DIRECTORY)),
		"Home listing does not create a migration backup")
	check(library.load_source(id).ok and FileAccess.file_exists(primary), "Explicit opening still performs recovery")
	home.queue_free()
	var asset_path: String = library.root_path.path_join(id).path_join("assets")
	var portrait := Image.create_empty(16, 24, false, Image.FORMAT_RGBA8)
	portrait.fill(Color("ca864a"))
	var samples := {
		"portraits/guardiã.png": portrait.save_png_to_buffer(),
		"music/primeira_luz.ogg": FileAccess.get_file_as_bytes("res://audio/music/first_light.ogg"),
	}
	for relative: String in samples:
		var path := asset_path.path_join(relative)
		DirAccess.make_dir_recursive_absolute(path.get_base_dir())
		var file := FileAccess.open(path, FileAccess.WRITE)
		file.store_buffer(samples[relative])
		file.close()
		check(not samples[relative].is_empty(), "Source archive fixture has media bytes")
	check(creator._export_campaign_package(id, creator.export_campaign_id).get("code", "") == "unsupported_assets", "Portable data-only export must reject unsupported custom files")
	var media_archive: String = library.root_path.path_join("media-study.grandleon.zip")
	var archived: Dictionary = library.export_project_to(id, media_archive)
	check(archived.ok, "Custom files must remain exportable in editable source archives")
	if archived.ok:
		var restored: Dictionary = library.import_project(media_archive)
		check(restored.ok and int(restored.get("assets", 0)) == samples.size(), "The editable archive imports both media files")
		if restored.ok:
			var restored_assets: String = library.root_path.path_join(str(restored.id)).path_join("assets")
			for relative: String in samples:
				check(FileAccess.get_file_as_bytes(restored_assets.path_join(relative)) == samples[relative],
					"The imported media file is byte-identical: " + relative)
	editor.queue_free()
	creator.queue_free()
	await process_frame
	print("portable creator edit/GPK/source archive/native gameplay integration: ", "FAIL" if failed else "PASS")
	quit(2 if failed else 0)

func integer_numbers(value: Variant) -> Variant:
	if value is float and value == floorf(value): return int(value)
	if value is Array:
		return value.map(integer_numbers)
	if value is Dictionary:
		var converted: Dictionary = {}
		for key: Variant in value: converted[key] = integer_numbers(value[key])
		return converted
	return value

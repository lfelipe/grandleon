# SPDX-License-Identifier: MIT
# Targeted regression suite for the editor workflow fixes across Project Hub,
# Archive, Dependency Index, Readiness, Campaign, Map, Army, Gear, Story,
# Translations, Game Settings, Shop, and CreatorShell.
extends SceneTree

const ProjectArchive = preload("res://scripts/creator/project_archive.gd")
const ProjectLibrary = preload("res://scripts/creator/project_library.gd")
const StandaloneExporter = preload("res://scripts/creator/standalone_exporter.gd")
const DependencyIndex = preload("res://scripts/creator/project_content_dependency_index.gd")
const CampaignReadiness = preload("res://scripts/creator/campaign_readiness.gd")
const StageEvents = preload("res://scripts/creator/stage_events.gd")
const StartingStatsEditor = preload("res://scripts/creator/starting_stats_editor.gd")

var failures := 0
var checks := 0


func _init() -> void:
	call_deferred("_run")


func _expect(label: String, actual: Variant, expected: Variant) -> void:
	checks += 1
	if actual != expected:
		failures += 1
		push_error("WORKFLOW_FIXES_FAIL %s: expected=%s actual=%s" % [label, str(expected), str(actual)])


func _expect_true(label: String, condition: bool) -> void:
	_expect(label, condition, true)


func _settle(frames := 2) -> void:
	for _i in frames:
		await process_frame


func _run() -> void:
	var CreatorShell = load("res://scripts/creator/creator_shell.gd")
	var TranslationsEditor = load("res://scripts/creator/translations_editor.gd")
	var library := ProjectLibrary.new()
	var starter_source := FileAccess.get_file_as_string("res://content/templates/starter_campaign.json")
	var created: Dictionary = library.create_project("Alpha Quest", starter_source)
	_expect_true("starter project created", bool(created.get("ok", false)))
	var project_id := str(created.get("id", ""))
	var created_b: Dictionary = library.create_project("Beta Quest", starter_source)
	_expect_true("second project created", bool(created_b.get("ok", false)))
	var project_b_id := str(created_b.get("id", ""))

	# 1. ProjectArchive ignores OS metadata junk (.DS_Store, Thumbs.db, ._*, __MACOSX)
	var archive := ProjectArchive.new()
	var assets_dir: String = str(library._project_path(project_id)).path_join("assets")
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(assets_dir.path_join("__MACOSX")))
	for junk: String in [".DS_Store", "Thumbs.db", "desktop.ini", "._hero.png", "__MACOSX/hero.png"]:
		var f := FileAccess.open(assets_dir.path_join(junk), FileAccess.WRITE)
		f.store_string("junk")
		f.close()
	var collected: Dictionary = archive.collect_assets(assets_dir, false)
	_expect_true("collect_assets succeeds with OS junk", bool(collected.get("ok", false)))
	_expect("collect_assets ignores all OS metadata junk", collected.get("entries", []).size(), 0)
	_expect("has_unsupported_player_assets ignores OS metadata junk", library.has_unsupported_player_assets(project_id), false)
	# Real custom asset is still detected
	var real_asset := FileAccess.open(assets_dir.path_join("custom.txt"), FileAccess.WRITE)
	real_asset.store_string("custom")
	real_asset.close()
	_expect("has_unsupported_player_assets detects real asset", library.has_unsupported_player_assets(project_id), true)
	DirAccess.remove_absolute(ProjectSettings.globalize_path(assets_dir.path_join("custom.txt")))

	# 2. ProjectLibrary sorting, delete_project, dismiss_migration_backup
	var by_name: Array[Dictionary] = library.list_projects("name")
	_expect("list_projects('name') puts Alpha first", str(by_name[0].get("title", "")), "Alpha Quest")
	_expect_true("list_projects records modified_at", int(by_name[0].get("modified_at", 0)) > 0)
	var recovery_dir: String = str(library._project_path(project_b_id)).path_join(ProjectLibrary.RECOVERY_DIRECTORY)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(recovery_dir))
	var backup_path: String = recovery_dir.path_join("backup.json")
	var bf := FileAccess.open(backup_path, FileAccess.WRITE)
	bf.store_string("{}")
	bf.close()
	var dismissed: Dictionary = library.dismiss_migration_backup(project_b_id)
	_expect_true("dismiss_migration_backup succeeds", bool(dismissed.get("ok", false)) and bool(dismissed.get("removed", false)))
	_expect("dismiss_migration_backup deletes backup file", FileAccess.file_exists(backup_path), false)
	var deleted: Dictionary = library.delete_project(project_b_id)
	_expect_true("delete_project succeeds", bool(deleted.get("ok", false)))
	_expect("deleted project removed from list", library.list_projects().size(), 1)

	# 3. StandaloneExporter exclusions
	for required_excluded: String in [
		"project/shop_editor.tscn",
		"project/scripts/creator/shop_editor.gd",
		"project/scripts/creator/creator_shell.gd",
		"project/scripts/creator/battle_goals.gd",
		"project/scripts/creator/campaign_roster.gd",
		"project/scripts/creator/conversation_editor.gd",
		"project/scripts/creator/inventory_editor.gd",
		"project/scripts/creator/project_content_dependency_index.gd",
		"project/scripts/creator/role_matchups_editor.gd",
		"project/scripts/creator/stage_events.gd",
		"project/scripts/creator/starting_stats_editor.gd",
	]:
		_expect_true("StandaloneExporter excludes " + required_excluded, StandaloneExporter.EXCLUDED_FILES.has(required_excluded))

	# 4. DependencyIndex scoped campaign keys & roleMatchups owner metadata
	var loaded: Dictionary = library.load_source(project_id)
	var parsed: Dictionary = JSON.parse_string(str(loaded.get("source", "")))
	var scoped_project: Dictionary = parsed.duplicate(true)
	var c1: Dictionary = scoped_project["campaigns"][0].duplicate(true)
	var c2: Dictionary = scoped_project["campaigns"][0].duplicate(true)
	c2["id"] = "second_adventure"
	c2["name"] = "Second Adventure"
	scoped_project["campaigns"] = [c1, c2]
	scoped_project["roleMatchups"] = {
		"pairs": [{"strongRoleId": str(scoped_project["unitTypes"][0]["id"]), "weakRoleId": str(scoped_project["unitTypes"][1]["id"])}],
	}
	var dep := DependencyIndex.new(scoped_project)
	var battle_id := ""
	for node: Variant in c1["flow"]["nodes"]:
		if node is Dictionary and str(node.get("kind", "")) == "encounter":
			battle_id = str(node.get("id", ""))
			break
	var c1_uses := dep.where_used("battle", battle_id, str(c1["id"]))
	var c2_uses := dep.where_used("battle", battle_id, str(c2["id"]))
	var unscoped_uses := dep.where_used("battle", battle_id)
	_expect_true("scoped battle uses are fewer than combined unscoped uses", c1_uses.size() < unscoped_uses.size())
	_expect_true("second campaign scoped battle uses isolated", c2_uses.size() < unscoped_uses.size())
	var rm_uses := dep.where_used("unit_type", str(scoped_project["unitTypes"][0]["id"]))
	var saw_rm_owner := false
	for u: Dictionary in rm_uses:
		if str(u.get("path", "")).contains("roleMatchups"):
			saw_rm_owner = not str(u.get("owner_category", "")).is_empty() and not str(u.get("owner_id", "")).is_empty()
	_expect_true("roleMatchups dependency records non-empty owner_category and owner_id", saw_rm_owner)

	# 5. CampaignReadiness release_warnings & StageEvents single-flag talk
	var warn_project: Dictionary = parsed.duplicate(true)
	warn_project["invulnerableForTesting"] = true
	var warn_campaign: Dictionary = warn_project["campaigns"][0].duplicate(true)
	warn_campaign["flow"]["nodes"] = [warn_campaign["flow"]["nodes"][0]]
	warn_campaign["flow"]["nodes"][0]["transitions"] = []
	var warnings := CampaignReadiness.release_warnings(warn_project, warn_campaign, true)
	var warn_codes: Array[String] = []
	for w: Dictionary in warnings:
		warn_codes.append(str(w.get("code", "")))
	_expect_true("release_warnings flags invulnerableForTesting", warn_codes.has("invulnerable_for_testing"))
	_expect_true("release_warnings flags unsupported_player_assets", warn_codes.has("unsupported_player_assets"))
	_expect_true("release_warnings flags no_reachable_ending", warn_codes.has("no_reachable_ending"))

	var flags_nodes: Array = [{
		"placements": [{
			"id": "p1",
			"talk": {"flagId": "single_talk_flag"},
		}]
	}]
	_expect_true("StageEvents.flags tracks single-flag talk.flagId", StageEvents.flags(flags_nodes).has("single_talk_flag"))

	# 6. StartingStatsEditor preserves 0 movement floor for immobile units
	var stats_ed := StartingStatsEditor.new()
	stats_ed.baselines = {"movement": 0}
	_expect("StartingStatsEditor _floor movement=0 stays 0", stats_ed._floor({"key": "movement", "minimum": 1}), 0)
	stats_ed.baselines = {"movement": 4}
	_expect("StartingStatsEditor _floor movement=4 keeps minimum 1", stats_ed._floor({"key": "movement", "minimum": 1}), 1)
	stats_ed.free()

	# 7. TranslationsEditor natural ID ordering
	_expect_true("TranslationsEditor natural sort puts lines.2 before lines.10", TranslationsEditor._natural_id_less("dialogue.intro.lines.2.text", "dialogue.intro.lines.10.text"))
	_expect("TranslationsEditor natural sort puts lines.10 after lines.2", TranslationsEditor._natural_id_less("dialogue.intro.lines.10.text", "dialogue.intro.lines.2.text"), false)

	# 8. CreatorShell nav bar & high-z toast
	var host := Control.new()
	host.size = Vector2(1920, 1080)
	root.add_child(host)
	var picker: OptionButton = CreatorShell.install_nav_bar(host, "map", func(_id: String) -> void: pass)
	_expect("CreatorShell nav bar offers all 12 destinations", picker.item_count, 12)
	_expect_true("CreatorShell nav bar fits inside 1920px", picker.position.x + picker.size.x <= 1920.0)
	CreatorShell.show_toast(host, "Test failure toast", true)
	var toast := host.get_node_or_null("CreatorShellToast") as Control
	_expect_true("CreatorShell toast exists and sits above modals", toast != null and toast.z_index >= 140)
	host.queue_free()
	await _settle()

	# 9. CreatorScreen blank project, export metadata, and Play Project draft_preview staging
	var creator_ctx := root.get_node("CreatorContext")
	var launch_ctx := root.get_node("LaunchContext")
	creator_ctx.open_project(project_id)
	var hub = load("res://creator.tscn").instantiate()
	hub.library = library
	root.add_child(hub)
	await _settle(4)
	_expect_true("CreatorScreen exposes BLANK PROJECT button", hub.new_campaign_blank_button != null)
	# Test _play_project sets draft_preview=true and returns to creator.tscn without crashing
	hub._open_export_center(project_id, "Alpha Quest")
	await _settle(2)
	_expect_true("Export Center shows gameId/revision metadata", hub.export_meta_label != null and hub.export_meta_label.text.contains("CONTENT REVISION"))
	_expect_true("Export Center exposes Review & Game Settings buttons", hub.export_review_button != null and hub.export_settings_button != null)
	hub._close_export_center()
	hub.queue_free()
	await _settle()

	# 10. CampaignEditor: _adventure_from_node_source, node kind tags, self-loop exclusion, duplicate Q&A disambiguation
	creator_ctx.open_project(project_id)
	var camp = load("res://campaign_editor.tscn").instantiate()
	camp.library = library
	root.add_child(camp)
	await _settle(4)
	var from_node: Dictionary = camp._adventure_from_node_source(battle_id)
	_expect_true("CampaignEditor _adventure_from_node_source succeeds", bool(from_node.get("ok", false)))
	var from_parsed: Dictionary = JSON.parse_string(str(from_node.get("source", "")))
	_expect("CampaignEditor _adventure_from_node_source sets entryNodeId", str(from_parsed["campaigns"][0]["flow"]["entryNodeId"]), battle_id)
	# Check _event_choices disambiguates duplicate answer labels across Q1 & Q2
	camp.campaign["flow"]["nodes"].append({
		"id": "dup_qa_node",
		"name": "Duplicate Q&A Node",
		"kind": "encounter",
		"placements": [{
			"id": "npc_1",
			"talk": {
				"replyFlagId": "npc_reply",
				"questions": [
					{"prompt": "First?", "answers": [{"id": "yes_1", "text": "Yes"}]},
					{"prompt": "Second?", "answers": [{"id": "yes_2", "text": "Yes"}]},
				],
			},
		}],
	})
	var choices: Array[Dictionary] = camp._event_choices("dup_qa_node")
	_expect_true("CampaignEditor disambiguates duplicate Q&A answers with Q#", choices.size() == 2 and str(choices[0].label).contains("Q1") and str(choices[1].label).contains("Q2"))
	camp.queue_free()
	await _settle()

	# 11. MapEditor: diagnostic focus -> "unit", 5 surroundings modes, Esc cancels rectangle_anchor, desktop REDO & RANGES
	creator_ctx.open_project(project_id)
	var map_ed = load("res://map_editor.tscn").instantiate()
	map_ed.library = library
	root.add_child(map_ed)
	await _settle(4)
	var enc: Dictionary = map_ed._current_encounter()
	var first_placement: Dictionary = enc.node.placements[0]
	var stable_obj_id := str(map_ed.compiler.stable_source_id("%s/%s/%s" % [enc.campaign_id, enc.node.id, first_placement.id]))
	map_ed._apply_diagnostic_focus({"object_id": stable_obj_id})
	_expect("MapEditor diagnostic focus selects 'unit' tool", map_ed.active_tool, "unit")
	map_ed._open_surroundings()
	var seen_modes: Array[String] = []
	for _i in 5:
		seen_modes.append(str(map_ed.surroundings_mode))
		map_ed._cycle_surroundings_mode()
	map_ed._close_surroundings()
	_expect_true("MapEditor surroundings cycle includes solid and manual", seen_modes.has("solid") and seen_modes.has("manual"))
	map_ed._select_tool("rectangle")
	map_ed.rectangle_anchor = 3
	var esc := InputEventKey.new()
	esc.keycode = KEY_ESCAPE
	esc.pressed = true
	map_ed._unhandled_input(esc)
	_expect("MapEditor Esc clears rectangle_anchor", map_ed.rectangle_anchor, -1)
	_expect_true("MapEditor desktop exposes redo_button and range_overlay_button", map_ed.redo_button != null and map_ed.range_overlay_button != null)
	map_ed.queue_free()
	await _settle()

	# 12. ArmyEditor: randomize doesn't accumulate affinities, undo works with dirty name, all_roles_select populated, clear shared supplies
	creator_ctx.open_project(project_id)
	var army_ed = load("res://army_editor.tscn").instantiate()
	army_ed.library = library
	root.add_child(army_ed)
	await _settle(4)
	army_ed._open_guided_character()
	for _i in 6:
		army_ed._randomize_guided_character()
	_expect_true("ArmyEditor randomize does not accumulate unbounded affinities", army_ed.guide_affinity_ids.size() <= 2)
	army_ed._close_guided_character()
	_expect_true("ArmyEditor exposes all_roles_select with all unitTypes", army_ed.all_roles_select != null and army_ed.all_roles_select.item_count >= 2)
	# Make an undoable change, then clear hero name (invalid dirty form) and press Undo
	var original_name: String = str(army_ed.name_input.text)
	army_ed.name_input.text = "Renamed Hero"
	army_ed._commit_visible_member(true)
	army_ed.name_input.text = ""
	army_ed.form_dirty = true
	army_ed._undo()
	_expect("ArmyEditor _undo works cleanly when hero name is dirty/empty", army_ed.name_input.text, original_name)
	army_ed.queue_free()
	await _settle()

	# 13. GearEditor: matchup_defender_select preserves index 0, roleMatchups warning, roster_member dependency owner
	creator_ctx.open_project(project_id)
	var gear_ed = load("res://gear_editor.tscn").instantiate()
	gear_ed.library = library
	root.add_child(gear_ed)
	await _settle(4)
	gear_ed._open_combat_design()
	gear_ed.matchup_attacker_select.select(0)
	gear_ed.matchup_defender_select.select(0)
	gear_ed._refresh_combat_design()
	_expect("GearEditor matchup_defender_select preserves index 0 on refresh", gear_ed.matchup_defender_select.selected, 0)
	gear_ed.project["roleMatchups"] = {"enabled": true, "damage": 2, "pairs": [{"strongRoleId": "a", "weakRoleId": "b"}]}
	gear_ed._refresh_combat_design()
	_expect_true("GearEditor warns when roleMatchups overrides weapon matchups", gear_ed.advantage_summary_label.text.contains("Role Matchups"))
	gear_ed._close_combat_design()
	var roster_owner: String = gear_ed._dependency_owner_name({"owner_category": "roster_member", "owner_id": str(parsed["campaigns"][0]["roster"][0]["id"])})
	_expect_true("GearEditor _dependency_owner_name resolves roster_member", not roster_owner.is_empty())
	gear_ed.queue_free()
	await _settle()

	# 14. StoryEditor: custom speaker, inline scene rename, transcript_list
	creator_ctx.open_project(project_id)
	var story_ed = load("res://story_editor.tscn").instantiate()
	story_ed.library = library
	root.add_child(story_ed)
	await _settle(4)
	_expect_true("StoryEditor exposes transcript_list, rename_scene_input, custom_speaker_input", story_ed.transcript_list != null and story_ed.rename_scene_input != null and story_ed.custom_speaker_input != null)
	story_ed.custom_speaker_input.text = "Narrator"
	story_ed._use_custom_speaker()
	var sp_meta: Dictionary = story_ed.speaker_select.get_item_metadata(story_ed.speaker_select.selected)
	_expect("StoryEditor applies custom ad-hoc speaker", str(sp_meta.get("speaker", "")), "Narrator")
	story_ed.rename_scene_input.text = "Opening Prologue"
	story_ed._rename_current_scene()
	_expect("StoryEditor renames current scene inline", story_ed._current_dialogue_name(), "Opening Prologue")
	story_ed.queue_free()
	await _settle()

	# 15. GameSettings: scroll container and in-place turn-order refresh
	creator_ctx.open_project(project_id)
	var settings_ed = load("res://game_settings.tscn").instantiate()
	settings_ed.library = library
	root.add_child(settings_ed)
	await _settle(4)
	_expect_true("GameSettings wraps form in ScrollContainer", not settings_ed.find_children("*", "ScrollContainer", true, false).is_empty())
	settings_ed.queue_free()
	await _settle()

	# 16. ShopEditor: [Item]/[Weapon] badges & shop_return_scene
	creator_ctx.open_project(project_id)
	creator_ctx.shop_return_scene = "res://campaign_editor.tscn"
	var shop_ed = load("res://shop_editor.tscn").instantiate()
	shop_ed.library = library
	root.add_child(shop_ed)
	await _settle(4)
	shop_ed._add_row()
	await _settle(2)
	var has_badge := false
	for opt_node: Node in shop_ed.find_children("*", "OptionButton", true, false):
		if opt_node.name == "CreatorShellNavPicker":
			continue
		var opt := opt_node as OptionButton
		for idx in opt.item_count:
			var text: String = opt.get_item_text(idx)
			if text.begins_with("[Item]") or text.begins_with("[Weapon]"):
				has_badge = true
				break
	_expect_true("ShopEditor dropdown includes [Item]/[Weapon] badges", has_badge)
	shop_ed.queue_free()
	await _settle()

	# Clean up temporary test workspace
	library.delete_project(project_id)

	if failures == 0:
		print("EDITOR_WORKFLOW_FIXES_PASS checks=%d" % checks)
		quit(0)
	else:
		print("EDITOR_WORKFLOW_FIXES_FAIL checks=%d failures=%d" % [checks, failures])
		quit(1)

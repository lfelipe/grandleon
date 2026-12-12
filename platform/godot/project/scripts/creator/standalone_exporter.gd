# SPDX-License-Identifier: MIT
class_name StandaloneExporter
extends RefCounted

const ProjectLibrary = preload("res://scripts/creator/project_library.gd")
const CampaignReadiness = preload("res://scripts/creator/campaign_readiness.gd")
const REQUIRED_SHELL_FILES := [
	"BUILD-INFO.txt",
	"godot",
	"launch-pc.sh",
	"control-pc.sh",
	"project/project.godot",
	"project/bin/libgrandleon_godot.so",
]
const WINDOWS_SHELL_FILES := [
	"BUILD-INFO.txt",
	"Godot_v4.8-stable_win64.exe",
	"Godot_v4.8-stable_win64_console.exe",
	"launch-pc.cmd",
	"project/project.godot",
	"project/bin/grandleon_godot.dll",
]
const RUNTIME_DIRECTORY := "runtime"
const EXCLUDED_DIRECTORIES := [
	RUNTIME_DIRECTORY,
	"builders",
	"project/content/templates",
	"project/content/included",
]
const EXCLUDED_FILES := [
	"graphics.local.json",
	"controls.local.json",
	"project/graphics.local.json",
	"project/controls.local.json",
	"project/creator.tscn",
	"project/first_battle.tscn",
	"project/campaign_editor.tscn",
	"project/map_editor.tscn",
	"project/story_editor.tscn",
	"project/army_editor.tscn",
	"project/gear_editor.tscn",
	"project/game_settings.tscn",
	"project/shop_editor.tscn",
	"project/translations_editor.tscn",
	"project/scripts/creator/battle_goals.gd",
	"project/scripts/creator/campaign_roster.gd",
	"project/scripts/creator/conversation_editor.gd",
	"project/scripts/creator/creator_screen.gd",
	"project/scripts/creator/creator_shell.gd",
	"project/scripts/creator/first_battle.gd",
	"project/scripts/creator/campaign_editor.gd",
	"project/scripts/creator/document_transfer.gd",
	"project/scripts/creator/inventory_editor.gd",
	"project/scripts/creator/mobile_creator_layout.gd",
	"project/scripts/creator/local_campaigns.gd",
	"project/scripts/creator/portable_campaign_exporter.gd",
	"project/scripts/creator/project_content_dependency_index.gd",
	"project/scripts/creator/campaign_readiness.gd",
	"project/scripts/creator/console_builder.gd",
	"project/scripts/creator/console-builder-wsl.sh",
	"project/scripts/creator/map_editor.gd",
	"project/scripts/creator/role_matchups_editor.gd",
	"project/scripts/creator/shop_editor.gd",
	"project/scripts/creator/stage_events.gd",
	"project/scripts/creator/starting_stats_editor.gd",
	"project/scripts/creator/story_editor.gd",
	"project/scripts/creator/army_editor.gd",
	"project/scripts/creator/gear_editor.gd",
	"project/scripts/creator/game_settings.gd",
	"project/scripts/creator/translations_editor.gd",
	"project/scripts/creator/translation_po.gd",
	"project/scripts/creator/standalone_exporter.gd",
]

var library
var compiler
var shell_root: String
var export_root: String


func _init(
	project_library = null,
	shell_root_override := "",
	export_root_override := ""
) -> void:
	library = project_library if project_library != null else ProjectLibrary.new()
	compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	shell_root = (
		ProjectSettings.globalize_path("res://").trim_suffix("/").get_base_dir()
		if shell_root_override.is_empty()
		else ProjectSettings.globalize_path(shell_root_override)
	).simplify_path()
	export_root = (
		library.root_path.get_base_dir().path_join("exports/games")
		if export_root_override.is_empty()
		else ProjectSettings.globalize_path(export_root_override)
	).simplify_path()


func linux_availability() -> Dictionary:
	if not OS.has_feature("linux"):
		return _failure("host_not_linux", "Linux PC export is available from the Linux edition.")
	return availability()


func availability() -> Dictionary:
	if not OS.has_feature("linux") and not OS.has_feature("windows"):
		return _failure("host_not_supported", "PC export requires the Linux or Windows edition.")
	var compared_export := export_root.to_lower() if OS.has_feature("windows") else export_root
	var compared_shell := shell_root.to_lower() if OS.has_feature("windows") else shell_root
	var inside_shell := compared_export == compared_shell or compared_export.begins_with(compared_shell + "/")
	# The Linux launcher keeps user:// in runtime, which is skipped during copying.
	var inside_runtime := compared_export.begins_with(compared_shell.path_join(RUNTIME_DIRECTORY) + "/")
	if inside_shell and not inside_runtime:
		return _failure(
			"export_directory_unsafe",
			"The game export directory cannot be inside the installed program files."
		)
	var required := WINDOWS_SHELL_FILES if OS.has_feature("windows") else REQUIRED_SHELL_FILES
	for relative: String in required:
		if not FileAccess.file_exists(shell_root.path_join(relative)):
			return _failure(
				"player_shell_unavailable",
				"The PC player shell is not installed in this build."
			)
	var build_info := FileAccess.get_file_as_string(
		shell_root.path_join("BUILD-INFO.txt")
	)
	if not build_info.contains("sourceTree=clean"):
		return _failure(
			"player_shell_unverified",
			"The installed player shell does not identify a clean release build."
		)
	return {"ok": true, "message": "READY TO BUILD"}


func export_linux_player(project_id: String, campaign_id := "") -> Dictionary:
	var available := linux_availability()
	if not available.ok:
		return available
	return export_player(project_id, campaign_id)


func export_player(project_id: String, campaign_id := "") -> Dictionary:
	var available := availability()
	if not available.ok:
		return available
	if compiler == null:
		return _failure(
			"native_compiler_unavailable",
			"The native project compiler did not load."
		)
	var loaded: Dictionary = library.load_source(project_id)
	if not loaded.ok:
		return loaded
	var project: Dictionary = loaded.project
	var campaigns: Array = project.get("campaigns", [])
	if campaigns.is_empty():
		return _failure(
			"campaign_missing",
			"Add a playable campaign before building a PC game."
		)
	var selected_campaign: Dictionary = {}
	if not campaign_id.is_empty():
		for value: Variant in campaigns:
			if value is Dictionary and str(value.get("id", "")) == campaign_id:
				selected_campaign = value
				break
	elif campaigns.size() == 1 and campaigns[0] is Dictionary:
		selected_campaign = campaigns[0]
	elif campaigns.size() > 1:
		return _failure(
			"campaign_selection_required",
			"Choose which campaign this PC game should start."
		)
	if selected_campaign.is_empty():
		return _failure(
			"campaign_not_found",
			"The selected campaign is no longer available."
		)
	campaign_id = str(selected_campaign.get("id", ""))
	if campaign_id.is_empty():
		return _failure("campaign_missing", "The selected campaign needs an ID.")
	var ready := CampaignReadiness.playable_export(project, campaign_id)
	if not ready.ok:
		return ready
	if library.has_unsupported_player_assets(project_id):
		return _failure("unsupported_assets",
			"PC game export uses built-in artwork and sound. Export the editable project to keep custom files.")
	var compiled: Dictionary = compiler.compile_source_json(str(loaded.source))
	if not compiled.ok:
		return {
			"ok": false,
			"code": "project_not_playable",
			"message": "Fix the campaign errors before building a PC game.",
			"diagnostics": compiled.diagnostics,
		}
	var game_id := str(project.get("gameId", "game"))
	var package_id := str(project.get("packageId", project_id))
	var platform_suffix := "-windows" if OS.has_feature("windows") else "-linux"
	var stem := _safe_stem(game_id)
	if campaigns.size() > 1 and not campaign_id.is_empty():
		stem += "-" + _safe_stem(campaign_id)
	stem += platform_suffix
	if DirAccess.make_dir_recursive_absolute(export_root) != OK:
		return _failure(
			"export_directory_failed",
			"The standalone export directory could not be created."
		)
	var destination := _unique_destination(stem)
	var staging := export_root.path_join(".%s.tmp" % _random_token())
	if DirAccess.make_dir_recursive_absolute(staging) != OK:
		return _failure(
			"export_stage_failed",
			"The PC game could not be staged."
		)
	var copied := _copy_shell_tree(shell_root, staging, "")
	if not copied.ok:
		_remove_tree(staging)
		return copied
	if not _write_bytes(staging.path_join("project/game.gpk"), compiled.package):
		_remove_tree(staging)
		return _failure("write_failed", "The compiled game package could not be written.")
	if not _write_text(
		staging.path_join("PLAYER-ONLY"),
		"Player-only Grandleon game bundle.\n"
	) or not _write_text(staging.path_join("DEFAULT-CAMPAIGN"), campaign_id + "\n"):
		_remove_tree(staging)
		return _failure("write_failed", "The player launch metadata could not be written.")
	var godot_cfg_path := staging.path_join("project/project.godot")
	var authored_title := str(project.get("title", "")).strip_edges()
	if not authored_title.is_empty() and FileAccess.file_exists(godot_cfg_path):
		var cfg_text := FileAccess.get_file_as_string(godot_cfg_path)
		var safe_title := authored_title.replace("\\", "\\\\").replace("\"", "\\\"")
		cfg_text = cfg_text.replace("config/name=\"Grandleon PC\"", "config/name=\"%s\"" % safe_title)
		_write_text(godot_cfg_path, cfg_text)
	var digest := _sha256(compiled.package)
	var info := _export_build_info(
		FileAccess.get_file_as_string(staging.path_join("BUILD-INFO.txt")),
		campaign_id, game_id, package_id, str(project.get("contentRevision", "")),
		digest
	)
	if not _write_text(staging.path_join("BUILD-INFO.txt"), info):
		_remove_tree(staging)
		return _failure("write_failed", "The PC build report could not be written.")
	if DirAccess.rename_absolute(staging, destination) != OK:
		_remove_tree(staging)
		return _failure(
			"export_replace_failed",
			"The completed PC game could not enter the export directory."
		)
	return {
		"ok": true,
		"name": destination.get_file(),
		"path": destination,
		"campaign": campaign_id,
		"game_id": game_id,
		"package_id": package_id,
		"package_sha256": digest,
		"creator_included": false,
	}


func _copy_shell_tree(source: String, destination: String, relative: String) -> Dictionary:
	var directory := DirAccess.open(source)
	if directory == null:
		return _failure("player_shell_unreadable", "The installed player shell cannot be read.")
	directory.include_hidden = true
	var directories: Array[String] = []
	directories.assign(directory.get_directories())
	directories.sort()
	for name: String in directories:
		var child_relative := name if relative.is_empty() else relative.path_join(name)
		if EXCLUDED_DIRECTORIES.has(child_relative):
			continue
		if directory.is_link(name):
			return _failure(
				"player_shell_link_refused",
				"The installed player shell contains an unsupported link."
			)
		var child_destination := destination.path_join(name)
		if DirAccess.make_dir_recursive_absolute(child_destination) != OK:
			return _failure("copy_failed", "A player directory could not be created.")
		var copied := _copy_shell_tree(
			source.path_join(name), child_destination, child_relative
		)
		if not copied.ok:
			return copied
	var files: Array[String] = []
	files.assign(directory.get_files())
	files.sort()
	for name: String in files:
		var file_relative := name if relative.is_empty() else relative.path_join(name)
		if EXCLUDED_FILES.has(file_relative):
			continue
		if directory.is_link(name):
			return _failure(
				"player_shell_link_refused",
				"The installed player shell contains an unsupported link."
			)
		var from := source.path_join(name)
		var to := destination.path_join(name)
		if DirAccess.copy_absolute(from, to) != OK:
			return _failure("copy_failed", "A player-shell file could not be copied.")
		if OS.has_feature("linux"):
			FileAccess.set_unix_permissions(to, FileAccess.get_unix_permissions(from))
	return {"ok": true}


func _export_build_info(
	original: String,
	campaign_id: String,
	game_id: String,
	package_id: String,
	content_revision: String,
	digest: String
) -> String:
	var lines: PackedStringArray = []
	for line: String in original.split("\n"):
		if line.is_empty():
			continue
		if line.begins_with("defaultCampaign="):
			lines.append("defaultCampaign=%s" % campaign_id)
		elif line.begins_with("creatorIncluded="):
			lines.append("creatorIncluded=no")
		elif not line.begins_with("exported") and not line.begins_with("packageSha256="):
			lines.append(line)
	lines.append("exportedGameId=%s" % game_id)
	lines.append("exportedPackageId=%s" % package_id)
	lines.append("exportedContentRevision=%s" % content_revision)
	lines.append("packageSha256=%s" % digest)
	return "\n".join(lines) + "\n"


func _unique_destination(stem: String) -> String:
	var candidate := export_root.path_join(stem)
	var number := 2
	while DirAccess.dir_exists_absolute(candidate) or FileAccess.file_exists(candidate):
		candidate = export_root.path_join("%s-%d" % [stem, number])
		number += 1
	return candidate


func _safe_stem(value: String) -> String:
	var expression := RegEx.new()
	expression.compile("[^a-z0-9._-]+")
	var stem := expression.sub(value.to_lower(), "-", true).trim_prefix("-").trim_suffix("-")
	return "game" if stem.is_empty() else stem.left(72)


func _random_token() -> String:
	return Crypto.new().generate_random_bytes(16).hex_encode()


func _sha256(bytes: PackedByteArray) -> String:
	var context := HashingContext.new()
	context.start(HashingContext.HASH_SHA256)
	context.update(bytes)
	return context.finish().hex_encode()


func _write_bytes(path: String, bytes: PackedByteArray) -> bool:
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		return false
	var stored := file.store_buffer(bytes)
	file.flush()
	var complete := stored and file.get_error() == OK and file.get_length() == bytes.size()
	file.close()
	return complete


func _write_text(path: String, value: String) -> bool:
	return _write_bytes(path, value.to_utf8_buffer())


func _remove_tree(path: String) -> void:
	if not DirAccess.dir_exists_absolute(path):
		return
	var directory := DirAccess.open(path)
	if directory == null:
		return
	directory.include_hidden = true
	for name: String in directory.get_files():
		DirAccess.remove_absolute(path.path_join(name))
	for name: String in directory.get_directories():
		_remove_tree(path.path_join(name))
	DirAccess.remove_absolute(path)


func _failure(code: String, message: String) -> Dictionary:
	return {"ok": false, "code": code, "message": message}

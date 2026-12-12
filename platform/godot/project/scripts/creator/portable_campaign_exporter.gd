# SPDX-License-Identifier: MIT
extends RefCounted

const LocalCampaigns = preload("res://scripts/creator/local_campaigns.gd")
const CampaignReadiness = preload("res://scripts/creator/campaign_readiness.gd")
const MAXIMUM_BYTES := 16 * 1024 * 1024
var library
var compiler: RefCounted

func _init(project_library) -> void:
	library = project_library
	compiler = ClassDB.instantiate("GrandleonProjectCompiler")

func export_campaign_package(project_id: String, campaign_id: String, destination := "") -> Dictionary:
	if compiler == null: return _failure("native_compiler_unavailable")
	var loaded: Dictionary = library.load_source(project_id)
	if not loaded.get("ok", false): return loaded
	var campaign: Dictionary = {}
	for value: Variant in loaded.project.get("campaigns", []):
		if value is Dictionary and str(value.get("id", "")) == campaign_id:
			campaign = value
	if campaign.is_empty(): return _failure("campaign_selection_required")
	var ready := CampaignReadiness.playable_export(loaded.project, campaign_id)
	if not ready.ok: return ready
	# Portable campaigns currently use the same built-in artwork on every player.
	# Keep custom files in the editable archive until asset packs are supported.
	if library.has_unsupported_player_assets(project_id): return _failure("unsupported_assets")
	var compiled: Dictionary = compiler.compile_source_json(str(loaded.source))
	if not compiled.get("ok", false):
		var failed := _failure("project_not_playable")
		failed["diagnostics"] = compiled.get("diagnostics", [])
		return failed
	var bytes: PackedByteArray = compiled.package
	if bytes.is_empty() or bytes.size() > MAXIMUM_BYTES: return _failure("package_too_large")
	var inspector: RefCounted = ClassDB.instantiate("GrandleonSession")
	var inspected: Dictionary = inspector.inspect_campaign(bytes, campaign_id)
	if not inspected.get("ok", false): return _failure("project_not_playable")
	var hashing := HashingContext.new()
	hashing.start(HashingContext.HASH_SHA256)
	hashing.update(bytes)
	var metadata := {
		"title": inspected.get("title", loaded.project.get("title", "")),
		"campaign": campaign_id, "playerMode": inspected.playerMode,
		"languages": inspected.languages, "sizeBytes": bytes.size(),
		"sha256": hashing.finish().hex_encode(),
		"minimumPlayerVersion": inspected.playerVersion,
		"assets": {"kind": "builtin", "pack": "grandleon-core", "version": 1},
	}
	var name := "campaign-%s--%s.gpk" % [
		str(loaded.project.get("gameId", "campaign")).validate_filename(),
		campaign_id.validate_filename(),
	]
	if destination.is_empty():
		var root: String = library.root_path.get_base_dir().path_join("exports/campaigns")
		if DirAccess.make_dir_recursive_absolute(root) != OK: return _failure("storage_error")
		var published := _publish_generation(root, name, bytes, metadata)
		if published.is_empty(): return _failure("storage_error")
		destination = published.path_join(name)
	else:
		if destination.begins_with("content://"): return _failure("storage_error")
		destination = ProjectSettings.globalize_path(destination).simplify_path()
		if not _publish_at_path(destination, bytes, metadata): return _failure("storage_error")
	var bundle := _bundle_path(destination)
	return {"ok": true, "path": destination, "name": name, "package": bytes,
		"metadata": metadata, "bundle_path": bundle, "bundle_name": bundle.get_file()}

func _publish_generation(root: String, name: String, bytes: PackedByteArray, metadata: Dictionary) -> String:
	var staging := root.path_join(".campaign-" + Crypto.new().generate_random_bytes(16).hex_encode())
	if DirAccess.make_dir_absolute(staging) != OK:
		return ""
	if _stage_pair(staging.path_join(name), bytes, metadata):
		var stem := name.trim_suffix(".gpk")
		for number in range(1, 10000):
			var target := root.path_join(stem if number == 1 else "%s-%d" % [stem, number])
			if DirAccess.dir_exists_absolute(target) or FileAccess.file_exists(target):
				continue
			if DirAccess.rename_absolute(staging, target) == OK:
				return target
			if not DirAccess.dir_exists_absolute(target) and not FileAccess.file_exists(target):
				break
	library._remove_tree(staging)
	return ""

func _publish_at_path(path: String, bytes: PackedByteArray, metadata: Dictionary) -> bool:
	var bundle := _bundle_path(path)
	var parent := path.get_base_dir()
	var directory := DirAccess.open(parent)
	if directory == null or directory.is_link(path.get_file()) or directory.is_link(bundle.get_file()):
		return false
	if DirAccess.dir_exists_absolute(path) or DirAccess.dir_exists_absolute(bundle):
		return false
	var staging := parent.path_join(".campaign-write-" + bundle.get_file().to_lower().sha256_text())
	if DirAccess.make_dir_absolute(staging) != OK:
		return false
	var outputs := staging.path_join("outputs")
	if DirAccess.make_dir_absolute(outputs) != OK:
		library._remove_tree(staging)
		return false
	var staged := outputs.path_join(path.get_file())
	var backup := staging.path_join(".previous")
	var had_package := FileAccess.file_exists(path)
	var ready := _stage_pair(staged, bytes, metadata)
	if ready and had_package:
		ready = DirAccess.copy_absolute(path, backup) == OK
	if not ready or DirAccess.rename_absolute(staged, path) != OK:
		library._remove_tree(staging)
		return false
	if _publish_bundle(_bundle_path(staged), bundle) == OK:
		library._remove_tree(staging)
		return true
	var rollback := DirAccess.rename_absolute(backup, path) if had_package else DirAccess.remove_absolute(path)
	if rollback == OK:
		library._remove_tree(staging)
	return false

func _publish_bundle(staged: String, destination: String) -> Error:
	return DirAccess.rename_absolute(staged, destination)

func _stage_pair(path: String, bytes: PackedByteArray, metadata: Dictionary) -> bool:
	var bundle := _bundle_path(path)
	var local := LocalCampaigns.new()
	if not write_bytes(bytes, path).ok or not local.write_bundle(bundle, bytes, metadata).ok:
		return false
	var verified: Dictionary = local.archive.read_data_archive(bundle, {
		LocalCampaigns.DESCRIPTOR: 64 * 1024, LocalCampaigns.PACKAGE: MAXIMUM_BYTES,
	})
	return (
		verified.ok and verified.contents[LocalCampaigns.PACKAGE] == bytes
		and FileAccess.get_file_as_bytes(path) == bytes
	)

static func _bundle_path(path: String) -> String:
	return path.trim_suffix(".gpk") + ".grandleon.game.zip"

static func write_bytes(bytes: PackedByteArray, destination: String) -> Dictionary:
	# SAF destinations are content:// URIs. Use FileAccess directly; filesystem
	# rename, mkdir, and globalize_path do not apply to document-provider URIs.
	var file := FileAccess.open(destination, FileAccess.WRITE)
	if file == null: return {"ok": false, "code": "storage_error"}
	file.store_buffer(bytes)
	file.flush()
	var error := file.get_error()
	file.close()
	return {"ok": error == OK, "code": "storage_error" if error != OK else ""}

func _failure(code: String) -> Dictionary:
	return {"ok": false, "code": code}

# SPDX-License-Identifier: MIT
extends Node

signal completed
signal failed
signal cancelled

const MAXIMUM_BYTES := 64 * 1024 * 1024
const CHUNK_BYTES := 256 * 1024
var dialog: FileDialog
var pending_path := ""

func save_document(path: String, suggested_name: String) -> void:
	var source := FileAccess.open(path, FileAccess.READ)
	if source == null or source.get_length() <= 0 or source.get_length() > MAXIMUM_BYTES:
		failed.emit()
		return
	source.close()
	_close_dialog()
	pending_path = path
	dialog = FileDialog.new()
	dialog.access = FileDialog.ACCESS_FILESYSTEM
	dialog.file_mode = FileDialog.FILE_MODE_SAVE_FILE
	dialog.use_native_dialog = OS.has_feature("android")
	dialog.current_file = suggested_name
	var pattern := "*.grandleon.game.zip" if suggested_name.ends_with(".grandleon.game.zip") else "*.grandleon.zip"
	if OS.has_feature("android"):
		# Document providers return opaque content:// IDs, not filenames. A
		# suffix filter makes FileDialog append .zip to the granted URI itself.
		# The MIME filter and suggested name identify the archive on Android.
		pattern = "*"
	dialog.add_filter(pattern, Localization.text("creator.export.campaign") if suggested_name.ends_with(".grandleon.game.zip") else Localization.text("creator.export.source"), "application/zip")
	dialog.file_selected.connect(_save_selected)
	dialog.canceled.connect(func():
		_close_dialog()
		cancelled.emit()
	)
	add_child(dialog)
	dialog.popup_centered_ratio(0.8)

func _close_dialog() -> void:
	pending_path = ""
	if dialog != null:
		dialog.queue_free()
		dialog = null

func _save_selected(destination: String) -> void:
	var path := pending_path
	_close_dialog()
	if _copy_document(path, destination): completed.emit()
	else: failed.emit()

static func stage_import(uri: String, snapshot := false) -> Dictionary:
	if not snapshot and not uri.begins_with("content://"):
		return {"ok": true, "path": uri}
	var root := ProjectSettings.globalize_path("user://document-imports")
	if DirAccess.make_dir_recursive_absolute(root) != OK:
		return {"ok": false, "code": "storage_error"}
	var token := Crypto.new().generate_random_bytes(16).hex_encode()
	var path := root.path_join(token + ".grandleon.zip")
	if not _copy_document(uri, path):
		DirAccess.remove_absolute(path)
		return {"ok": false, "code": "storage_error"}
	return {"ok": true, "path": path, "temporary": true}

static func discard_staged(staged: Dictionary) -> void:
	if staged.get("temporary", false):
		DirAccess.remove_absolute(str(staged.path))

static func _copy_document(path: String, destination: String) -> bool:
	if path.is_empty():
		return false
	var source := FileAccess.open(path, FileAccess.READ)
	if source == null:
		return false
	var length := source.get_length()
	if length > MAXIMUM_BYTES or (length <= 0 and not path.begins_with("content://")):
		return false
	# A content:// destination is a provider handle and must be written directly.
	if destination.begins_with("content://"):
		return _copy_stream(source, length, destination)
	var target := ProjectSettings.globalize_path(destination).simplify_path()
	if ProjectSettings.globalize_path(path).simplify_path() == target:
		return true
	var token := Crypto.new().generate_random_bytes(16).hex_encode()
	var temporary := target.get_base_dir().path_join(".document-%s.tmp" % token)
	var copied := _copy_stream(source, length, temporary)
	source.close()
	if not copied or DirAccess.rename_absolute(temporary, target) != OK:
		DirAccess.remove_absolute(temporary)
		return false
	return true

static func _copy_stream(source: FileAccess, length: int, destination: String) -> bool:
	var output := FileAccess.open(destination, FileAccess.WRITE)
	if output == null:
		return false
	var copied := 0
	while length <= 0 or copied < length:
		# One additional byte distinguishes an exactly full stream from one
		# that would exceed the limit. It is never written to the destination.
		var limit := length - copied if length > 0 else MAXIMUM_BYTES - copied + 1
		var count := mini(limit, CHUNK_BYTES)
		var chunk := source.get_buffer(count)
		if chunk.is_empty():
			if length <= 0 and source.eof_reached():
				break
			return false
		if copied + chunk.size() > MAXIMUM_BYTES:
			return false
		if source.get_error() not in [OK, ERR_FILE_EOF] or not output.store_buffer(chunk):
			return false
		copied += chunk.size()
	output.flush()
	return (
		copied > 0 and output.get_error() == OK
		and (length <= 0 or source.get_length() == length)
	)

# SPDX-License-Identifier: MIT
class_name GrandleonPresentationSettings
extends RefCounted

const CONTRACT_VERSION := "1.0.0"
const DEFAULT_PATH := "user://pc-presentation.json"
const STICK_MODES := ["deliberate", "extra_firm"]
const CINEMATIC_MOTION_MODES := ["full", "reduced"]

var storage_path: String
var _warning := ""


func _init(path: String = DEFAULT_PATH) -> void:
	storage_path = ProjectSettings.globalize_path(path)


func load_settings(available_profiles: Array) -> Dictionary:
	_warning = ""
	var target := storage_path
	var previous := storage_path + ".previous"
	if not FileAccess.file_exists(target) and FileAccess.file_exists(previous):
		if DirAccess.rename_absolute(previous, target) != OK:
			_warning = "DISPLAY SETTINGS COULD NOT BE RECOVERED"
	if not FileAccess.file_exists(target):
		return {}

	var loaded := _read(target, available_profiles)
	if not loaded.is_empty():
		return loaded
	var recovered := _read(previous, available_profiles)
	if not recovered.is_empty():
		if FileAccess.file_exists(target):
			DirAccess.remove_absolute(target)
		if DirAccess.rename_absolute(previous, target) == OK:
			_warning = "PREVIOUS DISPLAY SETTINGS RESTORED"
		else:
			_warning = "PREVIOUS DISPLAY SETTINGS IN USE"
		return recovered
	_warning = "DISPLAY SETTINGS WERE IGNORED"
	return {}


func save_settings(
	graphics_profile: String,
	camera_impulse: bool,
	text_scale: float,
	available_profiles: Array,
	effects_level: float = 1.0,
	stick_mode := "deliberate",
	battle_closeups := true,
	cinematic_motion := "full",
	show_fps := false,
	store_battle_closeups := true,
	game_language := "",
	music_level: float = 0.45,
	battle_speed: int = 1
) -> bool:
	_warning = ""
	if not available_profiles.has(graphics_profile):
		_warning = "DISPLAY SETTINGS WERE NOT SAVED"
		return false
	if text_scale < 1.0 or text_scale > 1.20:
		_warning = "DISPLAY SETTINGS WERE NOT SAVED"
		return false
	if not _valid_effects_level(effects_level) or not _valid_effects_level(music_level):
		_warning = "DISPLAY SETTINGS WERE NOT SAVED"
		return false
	if stick_mode not in STICK_MODES:
		_warning = "DISPLAY SETTINGS WERE NOT SAVED"
		return false
	if (
		typeof(battle_closeups) != TYPE_BOOL
		or cinematic_motion not in CINEMATIC_MOTION_MODES
		or typeof(show_fps) != TYPE_BOOL
		or typeof(store_battle_closeups) != TYPE_BOOL
		or game_language.length() > 31
	):
		_warning = "DISPLAY SETTINGS WERE NOT SAVED"
		return false

	var directory := storage_path.get_base_dir()
	if DirAccess.make_dir_recursive_absolute(directory) != OK:
		_warning = "DISPLAY SETTINGS WERE NOT SAVED"
		return false
	var temporary := "%s.tmp-%d-%d" % [
		storage_path, OS.get_process_id(), Time.get_ticks_usec()
	]
	var file := FileAccess.open(temporary, FileAccess.WRITE)
	if file == null:
		_warning = "DISPLAY SETTINGS WERE NOT SAVED"
		return false
	var document := {
		"contractVersion": CONTRACT_VERSION,
		"graphicsProfile": graphics_profile,
		"cameraImpulse": camera_impulse,
		"textScale": text_scale,
		"effectsLevel": effects_level,
		"musicLevel": music_level,
		"battleSpeed": clampi(battle_speed, 1, 3),
		"stickMode": stick_mode,
		"cinematicMotion": cinematic_motion,
		"showFps": show_fps,
		"gameLanguage": game_language,
	}
	if store_battle_closeups:
		document["battleCloseups"] = battle_closeups
	file.store_string(JSON.stringify(document, "  ", true) + "\n")
	file.flush()
	var write_error := file.get_error()
	file.close()
	if write_error != OK:
		DirAccess.remove_absolute(temporary)
		_warning = "DISPLAY SETTINGS WERE NOT SAVED"
		return false

	var previous := storage_path + ".previous"
	if FileAccess.file_exists(previous):
		DirAccess.remove_absolute(previous)
	if FileAccess.file_exists(storage_path):
		if DirAccess.rename_absolute(storage_path, previous) != OK:
			DirAccess.remove_absolute(temporary)
			_warning = "DISPLAY SETTINGS WERE NOT SAVED"
			return false
	if DirAccess.rename_absolute(temporary, storage_path) != OK:
		if FileAccess.file_exists(previous):
			DirAccess.rename_absolute(previous, storage_path)
		DirAccess.remove_absolute(temporary)
		_warning = "DISPLAY SETTINGS WERE NOT SAVED"
		return false
	return true


func reset() -> bool:
	_warning = ""
	var ok := true
	for path: String in [storage_path, storage_path + ".previous"]:
		if FileAccess.file_exists(path) and DirAccess.remove_absolute(path) != OK:
			ok = false
	if not ok:
		_warning = "DISPLAY SETTINGS COULD NOT BE RESET"
	return ok


func warning() -> String:
	return _warning


func _read(path: String, available_profiles: Array) -> Dictionary:
	if not FileAccess.file_exists(path):
		return {}
	var parser := JSON.new()
	if parser.parse(FileAccess.get_file_as_string(path)) != OK:
		return {}
	var parsed: Variant = parser.data
	if not parsed is Dictionary:
		return {}
	var document: Dictionary = parsed
	if String(document.get("contractVersion", "")).get_slice(".", 0) != "1":
		return {}
	var profile := String(document.get("graphicsProfile", ""))
	if not available_profiles.has(profile):
		# A removed presentation choice must not discard unrelated accessibility
		# and control preferences. A release with one supported profile can move
		# the old choice to that profile without ambiguity.
		if available_profiles.size() != 1:
			return {}
		profile = String(available_profiles[0])
	if typeof(document.get("cameraImpulse")) != TYPE_BOOL:
		return {}
	var scale_value: Variant = document.get("textScale")
	if typeof(scale_value) != TYPE_FLOAT and typeof(scale_value) != TYPE_INT:
		return {}
	var scale := float(scale_value)
	if scale < 1.0 or scale > 1.20:
		return {}
	var effects_value: Variant = document.get("effectsLevel", 1.0)
	if typeof(effects_value) != TYPE_FLOAT and typeof(effects_value) != TYPE_INT:
		return {}
	var effects := float(effects_value)
	var music_value: Variant = document.get("musicLevel", 0.45)
	if typeof(music_value) != TYPE_FLOAT and typeof(music_value) != TYPE_INT:
		return {}
	var music := float(music_value)
	if not _valid_effects_level(music):
		return {}
	if not _valid_effects_level(effects):
		return {}
	var stick_mode := String(document.get("stickMode", "deliberate"))
	if stick_mode not in STICK_MODES:
		return {}
	var battle_closeups_value: Variant = document.get("battleCloseups", true)
	if typeof(battle_closeups_value) != TYPE_BOOL:
		return {}
	var cinematic_motion := String(document.get("cinematicMotion", "full"))
	if cinematic_motion not in CINEMATIC_MOTION_MODES:
		return {}
	var show_fps_value: Variant = document.get("showFps", false)
	if typeof(show_fps_value) != TYPE_BOOL:
		return {}
	var game_language := String(document.get("gameLanguage", ""))
	if game_language.length() > 31:
		return {}
	return {
		"graphics_profile": profile,
		"camera_impulse": bool(document.cameraImpulse),
		"text_scale": scale,
		"effects_level": effects,
		"music_level": music,
		"battle_speed": clampi(int(document.get("battleSpeed", 1)), 1, 3),
		"stick_mode": stick_mode,
		"battle_closeups": bool(battle_closeups_value),
		"battle_closeups_set": document.has("battleCloseups"),
		"cinematic_motion": cinematic_motion,
		"show_fps": bool(show_fps_value),
		"game_language": game_language,
	}


func _valid_effects_level(value: float) -> bool:
	return is_finite(value) and value >= 0.0 and value <= 1.0

# SPDX-License-Identifier: MIT
extends Node

signal changed

const CHOICES := ["auto", "low", "medium", "high"]
const SETTINGS_PATH := "user://grandleon/render-quality.cfg"
var choice := "auto"
var recommended := "high"
var settings_path := SETTINGS_PATH
var battery_saver := false
var haptics := true
var _auto_limit := ""


func _ready() -> void:
	var mobile := OS.has_feature("mobile")
	recommended = recommend(mobile, RenderingServer.get_video_adapter_name(), int(OS.get_memory_info().get("physical", 0)))
	if mobile:
		Engine.max_fps = 60
	var config := ConfigFile.new()
	if config.load(settings_path) == OK:
		var saved := str(config.get_value("graphics", "quality", "auto"))
		if saved in CHOICES: choice = saved
		battery_saver = bool(config.get_value("graphics", "battery_saver", false))
		haptics = bool(config.get_value("feedback", "haptics", true))
	if mobile:
		Engine.max_fps = 30 if battery_saver else 60


static func recommend(mobile: bool, adapter: String, memory_bytes: int) -> String:
	if not mobile: return "high"
	var gpu := adapter.to_lower()
	for entry: String in ["adreno (tm) 610", "adreno (tm) 612", "adreno (tm) 505", "adreno (tm) 506", "mali-g52", "powervr ge", "powervr bxm"]:
		if gpu.contains(entry): return "low"
	if memory_bytes > 0 and memory_bytes <= 4 * 1024 * 1024 * 1024: return "low"
	for entry: String in ["adreno (tm) 618", "adreno (tm) 619"]:
		if gpu.contains(entry): return "medium"
	if memory_bytes >= 8 * 1024 * 1024 * 1024:
		for entry: String in ["adreno (tm) 730", "adreno (tm) 735", "adreno (tm) 740",
			"adreno (tm) 750", "adreno (tm) 830", "mali-g710", "mali-g715",
			"immortalis-g715", "immortalis-g720", "xclipse 920", "xclipse 940"]:
			if gpu.contains(entry): return "high"
	return "medium"


static func profile(level: String) -> Dictionary:
	match level:
		"low": return {"scale": 0.6, "msaa": Viewport.MSAA_DISABLED, "shadows": false,
			"shadow_distance": 24.0, "sprite_cache_limit": 16,
			"grass_blades": 10, "border_depth": 2, "tree_lod": Vector2i(8, 4)}
		"medium": return {"scale": 0.8, "msaa": Viewport.MSAA_2X, "shadows": true,
			"shadow_distance": 28.0, "sprite_cache_limit": 24,
			"grass_blades": 17, "border_depth": 3, "tree_lod": Vector2i(10, 5)}
		_: return {"scale": 1.0, "msaa": Viewport.MSAA_4X, "shadows": true,
			"shadow_distance": 34.0, "sprite_cache_limit": 24,
			"grass_blades": 24, "border_depth": 4, "tree_lod": Vector2i(10, 5)}


func effective() -> String:
	if choice != "auto": return choice
	return recommended if _auto_limit.is_empty() else _auto_limit


func reduce_automatic_quality() -> bool:
	if choice != "auto" or effective() == "low" or battery_saver:
		return false
	_auto_limit = "medium" if effective() == "high" else "low"
	changed.emit()
	return true


func select(value: String) -> bool:
	if value not in CHOICES: return false
	var config := ConfigFile.new()
	config.load(settings_path)
	config.set_value("graphics", "quality", value)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(settings_path.get_base_dir()))
	if config.save(settings_path) != OK: return false
	choice = value
	_auto_limit = ""
	changed.emit()
	return true


func set_battery_saver(value: bool) -> void:
	battery_saver = value
	if OS.has_feature("mobile"):
		Engine.max_fps = 30 if value else 60
	_save_option("graphics", "battery_saver", value)


func set_haptics(value: bool) -> void:
	haptics = value
	_save_option("feedback", "haptics", value)


func _save_option(section: String, key: String, value: bool) -> void:
	var config := ConfigFile.new()
	config.load(settings_path)
	config.set_value(section, key, value)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(settings_path.get_base_dir()))
	config.save(settings_path)


func make_selector(height: float) -> OptionButton:
	var selector: OptionButton = load("res://scripts/render_quality_selector.gd").new()
	selector.custom_minimum_size.y = height
	selector.add_theme_font_size_override("font_size", 24)
	selector.get_popup().add_theme_font_size_override("font_size", 24)
	return selector

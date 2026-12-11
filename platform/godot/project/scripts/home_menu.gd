# SPDX-License-Identifier: MIT
extends Control

const ControlProfile = preload("res://scripts/control_profile.gd")
const PresentationSettings = preload("res://scripts/presentation_settings.gd")
const ProjectLibrary = preload("res://scripts/creator/project_library.gd")
const TitleBranding = preload("res://scripts/title_branding.gd")
const GRAPHICS_PROFILES := ["voxel-sprites"]
const INCLUDED_GAMES_PATH := "res://content/included_games.json"
const INSTALLED_PAGE_SIZE := 12

var launch_in_progress := false

var library
var compiler
var controls
var creator_enabled := true
var controls_path := ""
var first_button: Button
var language_select: OptionButton
var games_list: VBoxContainer
var status_label: Label
var screenshot_path := ""
var screenshot_frames := -1
var home_smoke := false
var home_stick_expected := ""
var stick_mode := "deliberate"
var included_games: Array[Dictionary] = []
var default_package_path := "res://game.gpk"
var default_campaign := "emberbound"
var default_players := 0
var player_choice_overlay: Control
var player_one_button: Button
var player_two_button: Button
var pending_package := PackedByteArray()
var pending_campaign := ""
var pending_preview := false
var player_choice_return_focus: Control
var player_choice_game_focus: Array = []
var pending_save_scope := ""
var catalog: Node
var _catalog_rows: VBoxContainer
var _catalog_games: Array[Dictionary] = []
var _catalog_page := 0
var _catalog_games_dirty := false
var browser: Control
var browse_button: Button
var home_frame: Control
var lan_lobby: Control
var mobile_settings: Control
var mobile_settings_open := false
var mobile_settings_button: Button
var mobile_settings_back: Button
var local_campaigns
var open_campaign_button: Button
var campaign_file_dialog: FileDialog
var _audio_save_timer: Timer
var _audio_preview_ready := false
var _fullscreen_requested := false


func _ready() -> void:
	if OS.has_feature("android"): OS.low_processor_usage_mode = true
	_fit_mobile_canvas()
	LANSession.game_ready.connect(_lan_game_ready)
	get_viewport().size_changed.connect(_fit_mobile_canvas)
	PCNavigation.set_ui_button_bridge(false)
	_parse_arguments()
	if _fullscreen_requested and DisplayServer.get_name() != "headless":
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN)
	if _should_open_game_directly():
		call_deferred("_open_game_directly")
		return
	controls = ControlProfile.new(controls_path)
	var stored_settings: Dictionary = PresentationSettings.new().load_settings(
		GRAPHICS_PROFILES
	)
	stick_mode = String(stored_settings.get("stick_mode", "deliberate"))
	PCAudio.set_effects_level(float(stored_settings.get("effects_level", 1.0)))
	PCAudio.set_music_level(float(stored_settings.get("music_level", 0.45)))
	var title_branding := _resolve_home_branding()
	PCAudio.play_music(str(title_branding.get("music_id", "cedar_overture")))
	if not creator_enabled and DisplayServer.get_name() != "headless":
		DisplayServer.window_set_title(_home_title_text())
	PCNavigation.configure(
		controls.stick_press_threshold(),
		controls.stick_release_threshold(),
		stick_mode,
		controls.button("confirm"),
		controls.button("cancel")
	)
	PCNavigation.allow_all_devices()
	library = ProjectLibrary.new()
	compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	if creator_enabled:
		if local_campaigns == null: local_campaigns = load("res://scripts/creator/local_campaigns.gd").new()
		if catalog == null:
			catalog = load("res://scripts/campaign_catalog.gd").new()
		add_child(catalog)
		catalog.entries_ready.connect(_receive_catalog_entries)
	_build_interface()
	_build_player_choice()
	_audio_preview_ready = true
	# Let Android draw Home before constructing the hidden campaign browser.
	if not OS.has_feature("android") or home_smoke or DisplayServer.get_name() == "headless":
		_build_browser()
	_refresh_games()
	_restore_game_focus([])
	if home_smoke:
		_run_smoke()
	elif catalog != null:
		_start_catalog_browser.call_deferred()


func _process(_delta: float) -> void:
	if screenshot_frames > 0:
		screenshot_frames -= 1
	elif screenshot_frames == 0:
		screenshot_frames = -1
		get_viewport().get_texture().get_image().save_png(screenshot_path)
		get_tree().quit()


func _has_open_option_popup() -> bool:
	var focused := get_viewport().gui_get_focus_owner()
	if focused is OptionButton and focused.get_popup().visible:
		return true
	if language_select != null and language_select.get_popup().visible:
		return true
	return false


func _input(event: InputEvent) -> void:
	if _has_open_option_popup():
		return
	if lan_lobby != null:
		var focused_in_lobby := get_viewport().gui_get_focus_owner()
		if focused_in_lobby is LineEdit:
			if event is InputEventKey and event.pressed and event.keycode == KEY_ESCAPE:
				focused_in_lobby.release_focus()
				get_viewport().set_input_as_handled()
			return
		if (event is InputEventKey and event.pressed and event.keycode == KEY_ESCAPE) or (event is InputEventJoypadButton and event.pressed and controls.matches("cancel", event.button_index)):
			_close_lan_lobby()
			get_viewport().set_input_as_handled()
			return
	if mobile_settings != null and mobile_settings.visible:
		if (event is InputEventKey and event.pressed and event.keycode == KEY_ESCAPE) or (event is InputEventJoypadButton and event.pressed and controls.matches("cancel", event.button_index)):
			get_viewport().set_input_as_handled()
			_show_mobile_settings(false)
			return
	if player_choice_overlay != null and player_choice_overlay.visible:
		if event is InputEventKey and event.pressed and event.keycode == KEY_ESCAPE:
			get_viewport().set_input_as_handled()
			_cancel_player_choice()
			return
		if (
			event is InputEventJoypadButton
			and event.pressed
			and controls.matches("cancel", event.button_index)
		):
			get_viewport().set_input_as_handled()
			_cancel_player_choice()
			return
	if browser != null and browser.visible:
		if browser.has_method("has_open_dialog") and browser.has_open_dialog():
			return
		if (event is InputEventKey and event.pressed and event.keycode == KEY_ESCAPE) or (
			event is InputEventJoypadButton and event.pressed
			and controls.matches("cancel", event.button_index)
		):
			get_viewport().set_input_as_handled()
			browser.close()
			return
	if browser != null and browser.visible and get_viewport().gui_get_focus_owner() is LineEdit:
		return
	if event is InputEventKey and event.pressed and not event.echo:
		if event.keycode in [KEY_ENTER, KEY_SPACE]:
			get_viewport().set_input_as_handled()
			_activate_focus()
		return
	if event is InputEventJoypadButton and event.pressed:
		if controls.matches("confirm", event.button_index):
			get_viewport().set_input_as_handled()
			_activate_focus()
		elif event.button_index == JOY_BUTTON_A:
			# A remapped confirm must not leave the built-in UI accept active too.
			get_viewport().set_input_as_handled()


func _parse_arguments() -> void:
	for argument: String in OS.get_cmdline_user_args():
		if argument == "--player-only":
			creator_enabled = false
		elif argument == "--fullscreen":
			_fullscreen_requested = true
		elif argument.begins_with("--package="):
			default_package_path = argument.trim_prefix("--package=")
		elif argument.begins_with("--campaign="):
			default_campaign = argument.trim_prefix("--campaign=")
		elif argument.begins_with("--players="):
			default_players = clampi(int(argument.trim_prefix("--players=")), 1, 2)
		elif argument.begins_with("--controls="):
			controls_path = argument.trim_prefix("--controls=")
		elif argument == "--home-smoke":
			home_smoke = true
		elif argument.begins_with("--home-stick-expect="):
			home_stick_expected = argument.trim_prefix("--home-stick-expect=")
		elif argument.begins_with("--home-screenshot="):
			screenshot_path = argument.trim_prefix("--home-screenshot=")
			screenshot_frames = 20


func _should_open_game_directly() -> bool:
	if home_smoke or not screenshot_path.is_empty():
		return false
	for argument: String in OS.get_cmdline_user_args():
		if (
			argument.contains("smoke")
			or argument in [
				"--demo-reel",
				"--movement-reel",
				"--menu-preview",
				"--board-preview",
				"--graphics-cycle-smoke",
			]
			or argument.begins_with("--screenshot=")
		):
			return true
	return false


func _open_game_directly() -> void:
	get_tree().change_scene_to_file("res://main.tscn")


func _build_interface() -> void:
	_fit_mobile_canvas()
	if OS.has_feature("android"):
		_build_mobile_interface()
		return
	var branding := _resolve_home_branding()
	var pal: Dictionary = branding.palette
	_install_title_backdrop(branding)

	var frame := PanelContainer.new()
	home_frame = frame
	frame.position = Vector2(360, 40)
	frame.size = Vector2(1200, 1000)
	if not creator_enabled:
		frame.add_theme_stylebox_override(
			"panel", _panel(pal.panel_top, 28, pal.panel_border, 40)
		)
	else:
		frame.add_theme_stylebox_override(
			"panel", _panel(Color(0.04, 0.09, 0.14, 0.88), 28, Color(0.77, 0.62, 0.34, 0.55), 40)
		)
	add_child(frame)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 14)
	frame.add_child(column)

	var identity := HBoxContainer.new()
	identity.add_theme_constant_override("separation", 26)
	column.add_child(identity)
	if not creator_enabled:
		var emblem_name := str(branding.get("emblem", "sword_crest"))
		if emblem_name != "none":
			var crest := TitleBranding.EmblemView.new()
			crest.emblem_id = emblem_name
			crest.palette = pal
			crest.custom_minimum_size = Vector2(128, 128)
			identity.add_child(crest)
	else:
		var icon := TextureRect.new()
		icon.texture = load("res://icon.png")
		icon.custom_minimum_size = Vector2(128, 128)
		icon.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		icon.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		identity.add_child(icon)
	var words := VBoxContainer.new()
	words.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	identity.add_child(words)
	var title_lbl := _label(_home_title_text(), 50 if not creator_enabled else 48, pal.title_top if not creator_enabled else Color("f7efda"))
	var display_font := TitleBranding.display_font(str(branding.get("typography", "classic_serif")))
	title_lbl.add_theme_font_override("font", display_font)
	title_lbl.add_theme_color_override("font_shadow_color", Color(0.03, 0.05, 0.08, 0.90))
	title_lbl.add_theme_constant_override("shadow_offset_x", 2)
	title_lbl.add_theme_constant_override("shadow_offset_y", 3)
	words.add_child(title_lbl)
	var rule := ColorRect.new()
	rule.custom_minimum_size = Vector2(0, 2)
	rule.color = pal.rule if not creator_enabled else Color(0.84, 0.69, 0.37, 0.65)
	words.add_child(rule)
	words.add_child(_label(_home_tagline_text(), 22, pal.subtitle if not creator_enabled else Color("b4c7d6")))
	var language_column := VBoxContainer.new()
	language_column.custom_minimum_size.x = 300
	language_column.add_theme_constant_override("separation", 6)
	identity.add_child(language_column)
	var language_label := _label(_t("language.label"), 15, Color("69d9ff"))
	language_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	language_column.add_child(language_label)
	language_select = OptionButton.new()
	language_select.custom_minimum_size = Vector2(300, 54)
	language_select.add_theme_font_size_override("font_size", 17)
	var current_language := Localization.current_language()
	for language: Dictionary in Localization.available_languages():
		language_select.add_item(str(language.native_name))
		var at := language_select.item_count - 1
		language_select.set_item_metadata(at, str(language.code))
		if str(language.code) == current_language:
			language_select.select(at)
	language_select.item_selected.connect(_select_language)
	language_column.add_child(language_select)
	var quality_select := RenderQuality.make_selector(54)
	quality_select.add_theme_font_size_override("font_size", 17)
	language_column.add_child(quality_select)
	for category: String in ["music", "sound_effects"]:
		var row := HBoxContainer.new()
		var label := _label("", 15, Color("8ba5b3"))
		label.custom_minimum_size.x = 180
		row.add_child(label)
		var slider := HSlider.new()
		slider.custom_minimum_size = Vector2(120, 28)
		slider.max_value = 1.0
		slider.step = 0.05
		slider.value = PCAudio.music_level() if category == "music" else PCAudio.effects_level()
		label.text = _t("player.settings." + category, {"value": "%d%%" % roundi(slider.value * 100)})
		slider.value_changed.connect(func(value: float):
			if category == "music": PCAudio.set_music_level(value)
			else:
				PCAudio.set_effects_level(value)
				if _audio_preview_ready: PCAudio.play_cue("focus")
			label.text = _t("player.settings." + category, {"value": "%d%%" % roundi(value * 100)})
			_schedule_audio_save()
		)
		slider.drag_ended.connect(func(_changed: bool): _save_audio_settings())
		row.add_child(slider)
		language_column.add_child(row)

	column.add_child(_label(_t("home.play.heading"), 16, Color("69d9ff")))
	var scroll := ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.follow_focus = true
	column.add_child(scroll)
	games_list = VBoxContainer.new()
	games_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	games_list.add_theme_constant_override("separation", 10)
	scroll.add_child(games_list)

	var divider := HSeparator.new()
	divider.modulate = Color(0.35, 0.70, 0.84, 0.28)
	column.add_child(divider)
	if creator_enabled:
		open_campaign_button = _button(_t("home.import_game.open"))
		open_campaign_button.pressed.connect(_open_campaign_file)
		column.add_child(open_campaign_button)
		browse_button = _button(_t("catalog.browse"))
		browse_button.pressed.connect(_open_browser)
		column.add_child(browse_button)
		var editor := _button(_t("home.create_edit"))
		editor.pressed.connect(_open_editor)
		column.add_child(editor)
	var quit := _button(_t("home.exit"))
	quit.pressed.connect(PCAudio.request_quit)
	column.add_child(quit)
	status_label = _label("", 17, Color("8ba5b3"))
	status_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	status_label.custom_minimum_size.y = 28
	column.add_child(status_label)
	var hint := _label(
		_t("home.controls_hint", {"confirm": controls.label("confirm")}),
		16, Color("8ba3b3")
	)
	hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	column.add_child(hint)
	if not creator_enabled:
		var credit_text := str(branding.get("credit_line", ""))
		if credit_text.is_empty():
			credit_text = "Powered by Grandleon"
		var credit_lbl := _label(credit_text, 14, pal.subtitle)
		credit_lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		column.add_child(credit_lbl)


func _schedule_audio_save() -> void:
	if _audio_save_timer == null or not is_instance_valid(_audio_save_timer):
		_audio_save_timer = Timer.new()
		_audio_save_timer.one_shot = true
		_audio_save_timer.wait_time = 0.3
		_audio_save_timer.timeout.connect(_save_audio_settings)
		add_child(_audio_save_timer)
	_audio_save_timer.start()


func _save_audio_settings() -> void:
	if _audio_save_timer != null and is_instance_valid(_audio_save_timer):
		_audio_save_timer.stop()
	var store = PresentationSettings.new()
	var saved: Dictionary = store.load_settings(GRAPHICS_PROFILES)
	var ok: bool = store.save_settings(
		String(saved.get("graphics_profile", "voxel-sprites")),
		bool(saved.get("camera_impulse", true)), float(saved.get("text_scale", 1.0)),
		GRAPHICS_PROFILES, PCAudio.effects_level(), String(saved.get("stick_mode", "deliberate")),
		bool(saved.get("battle_closeups", true)), String(saved.get("cinematic_motion", "full")),
		bool(saved.get("show_fps", false)), bool(saved.get("battle_closeups_set", false)),
		String(saved.get("game_language", "")), PCAudio.music_level(), int(saved.get("battle_speed", 1))
	)
	if not ok and status_label != null and not store.warning().is_empty():
		_set_status(store.warning(), true)


func _inspect_default_package() -> Dictionary:
	if not FileAccess.file_exists(default_package_path):
		return {}
	var bytes := FileAccess.get_file_as_bytes(default_package_path)
	var inspector: RefCounted = ClassDB.instantiate("GrandleonSession")
	if bytes.is_empty() or inspector == null or not inspector.has_method("inspect_campaign"):
		return {}
	var info: Dictionary = inspector.inspect_campaign(bytes, default_campaign)
	return info if info.get("ok", false) else {}


func _resolve_home_branding() -> Dictionary:
	if not creator_enabled and included_games.is_empty():
		var info := _inspect_default_package()
		var ts_val: Variant = info.get("title_screen", {})
		var ts: Dictionary = ts_val if ts_val is Dictionary else {}
		return TitleBranding.resolve(ts, info.get("theme", 0), "medieval")
	return TitleBranding.resolve({}, "temperate", "medieval")


func _install_title_backdrop(branding: Dictionary) -> void:
	var pal: Dictionary = branding.palette
	var base := ColorRect.new()
	base.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	base.color = Color(pal.panel_bottom.r, pal.panel_bottom.g, pal.panel_bottom.b, 1.0)
	base.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(base)
	var asset: Dictionary = branding.get("backdrop", {})
	var tint: Color = asset.get("tint", Color.WHITE)
	for path: String in asset.get("layers", []):
		if ResourceLoader.exists(path):
			var tex := ResourceLoader.load(path)
			if tex is Texture2D:
				var layer := TextureRect.new()
				layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
				layer.texture = tex
				layer.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
				layer.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_COVERED
				layer.modulate = tint
				layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
				add_child(layer)
	var wash := ColorRect.new()
	wash.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	wash.color = pal.wash if not creator_enabled else Color(0.03, 0.06, 0.11, 0.68)
	wash.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(wash)


func _home_title_text() -> String:
	if not creator_enabled and included_games.is_empty():
		var info := _inspect_default_package()
		var game_title := str(info.get("title", "")).strip_edges()
		if not game_title.is_empty():
			return game_title
	return _t("app.name")


func _home_tagline_text() -> String:
	if not creator_enabled:
		var branding := _resolve_home_branding()
		var sub := str(branding.get("subtitle", "")).strip_edges()
		if not sub.is_empty():
			return sub
		return _t("home.play.heading")
	return _t("home.tagline")


func _build_player_choice() -> void:
	player_choice_overlay = ColorRect.new()
	player_choice_overlay.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	player_choice_overlay.color = Color(0.015, 0.035, 0.05, 0.90)
	player_choice_overlay.visible = false
	add_child(player_choice_overlay)

	var center := CenterContainer.new()
	center.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	player_choice_overlay.add_child(center)
	var panel := PanelContainer.new()
	panel.custom_minimum_size = Vector2(560, 0)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 22, Color("69d9ff"), 28)
	)
	center.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 14)
	panel.add_child(column)
	var heading := _label(_t("home.player_choice.heading"), 28, Color("f2f7f9"))
	heading.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	column.add_child(heading)
	player_one_button = _button(_t("home.player_choice.one"))
	player_one_button.pressed.connect(_choose_players.bind(1))
	column.add_child(player_one_button)
	player_two_button = _button(_t("home.player_choice.two"))
	player_two_button.pressed.connect(_choose_players.bind(2))
	column.add_child(player_two_button)
	var host_button := _button(_t("lan.host"))
	host_button.pressed.connect(_host_lan)
	column.add_child(host_button)
	var cancel := _button(_t("common.back"))
	cancel.pressed.connect(_cancel_player_choice)
	column.add_child(cancel)


func _refresh_games(focus_key: Array = []) -> void:
	var focused := get_viewport().gui_get_focus_owner()
	if focus_key.is_empty() and focused != null and games_list.is_ancestor_of(focused):
		focus_key = focused.get_meta("game_focus", [])
	if not focus_key.is_empty():
		_restore_game_focus.call_deferred(focus_key)
	for child: Node in games_list.get_children():
		games_list.remove_child(child)
		child.queue_free()
	var join_button := _button(_t("lan.join"))
	join_button.pressed.connect(_browse_lan)
	join_button.set_meta("game_focus", ["lan"])
	games_list.add_child(join_button)
	included_games = _available_included_games()
	for game: Dictionary in included_games:
		var caption := str(game.get("label", ""))
		if caption.is_empty():
			caption = _t("home.included.label." + str(game.playerMode))
		var included := _button("%s\n%s" % [
			str(game.title).to_upper(), caption.to_upper()
		])
		included.alignment = HORIZONTAL_ALIGNMENT_LEFT
		included.pressed.connect(_play_included.bind(game))
		_add_game_button(included, ["included", game.path, game.campaign])
	if included_games.is_empty() and FileAccess.file_exists(default_package_path):
		var default_label := _t("home.included.default_title")
		var info := _inspect_default_package()
		var bundled_title := str(info.get("title", "")).strip_edges()
		if not bundled_title.is_empty():
			var mode_str := str(info.get("playerMode", "one"))
			var mode_caption := _t("home.included.label." + mode_str) if mode_str in ["one", "two", "choice"] else ""
			default_label = ("%s\n%s" % [bundled_title.to_upper(), mode_caption.to_upper()]) if not mode_caption.is_empty() else bundled_title.to_upper()
		var included := _button(default_label)
		included.alignment = HORIZONTAL_ALIGNMENT_LEFT
		included.pressed.connect(_play_default_included)
		_add_game_button(included, ["default"])
	if OS.has_feature("android"):
		# Keep the included campaign in view above the LAN action on compact screens.
		games_list.move_child(join_button, games_list.get_child_count() - 1)
	if local_campaigns != null:
		for entry: Dictionary in local_campaigns.entries():
			var local := _button(str(entry.title) + "\n" + _t("home.import_game.installed"))
			local.alignment = HORIZONTAL_ALIGNMENT_LEFT
			local.pressed.connect(_play_local.bind(entry))
			_add_game_button(local, ["local", entry.id])
	_catalog_rows = VBoxContainer.new()
	_catalog_rows.add_theme_constant_override("separation", games_list.get_theme_constant("separation"))
	games_list.add_child(_catalog_rows)
	_add_catalog_games()
	var projects: Array = library.list_projects() if creator_enabled and library != null else []
	for project: Dictionary in projects:
		var title := String(project.get("title", "Untitled Game"))
		var project_id := String(project.get("id", ""))
		var campaigns: Variant = project.project.get("campaigns", [])
		if not campaigns is Array or campaigns.is_empty():
			var empty := _button(title)
			empty.alignment = HORIZONTAL_ALIGNMENT_LEFT
			empty.disabled = true
			_add_game_button(empty, ["project", project_id, ""])
			continue
		for campaign_value: Variant in campaigns:
			if not campaign_value is Dictionary:
				continue
			var campaign: Dictionary = campaign_value
			var campaign_id := String(campaign.get("id", ""))
			var label := title
			if campaigns.size() > 1:
				label += "\n%s" % String(campaign.get("name", campaign_id)).to_upper()
			var button := _button(label)
			button.alignment = HORIZONTAL_ALIGNMENT_LEFT
			button.disabled = not bool(project.get("readable", false)) or campaign_id.is_empty()
			button.pressed.connect(_play_project.bind(project_id, campaign_id))
			_add_game_button(button, ["project", project_id, campaign_id])
	_find_first_game_button()


func _receive_catalog_entries(entries: Array) -> void:
	var installed: Array[Dictionary] = []
	for entry: Dictionary in entries:
		if entry.get("installed", false):
			installed.append(entry)
	if installed == _catalog_games:
		return
	_catalog_games = installed
	_catalog_games_dirty = true
	if home_frame.is_visible_in_tree():
		var focused := get_viewport().gui_get_focus_owner()
		if focused != null and games_list.is_ancestor_of(focused):
			var key: Array = focused.get_meta("game_focus", [])
			if key.size() == 2 and key[0] == "catalog":
				var index := installed.find_custom(func(entry: Dictionary): return entry.key == key[1])
				if index >= 0:
					_catalog_page = index / INSTALLED_PAGE_SIZE
		_refresh_catalog_games()


func _catalog_page_count() -> int:
	return maxi(1, ceili(float(_catalog_games.size()) / INSTALLED_PAGE_SIZE))


func _add_catalog_games() -> void:
	_catalog_games_dirty = false
	_catalog_rows.visible = not _catalog_games.is_empty()
	var pages := _catalog_page_count()
	_catalog_page = clampi(_catalog_page, 0, pages - 1)
	var start := _catalog_page * INSTALLED_PAGE_SIZE
	for index in range(start, mini(start + INSTALLED_PAGE_SIZE, _catalog_games.size())):
		var entry := _catalog_games[index]
		var installed := _button(str(entry.get("title", "")) + "\n" + _t("catalog.installed_label"))
		installed.alignment = HORIZONTAL_ALIGNMENT_LEFT
		installed.pressed.connect(_play_catalog.bind(entry))
		_add_game_button(installed, ["catalog", entry.key], _catalog_rows)
	if pages == 1:
		return
	var navigation := HBoxContainer.new()
	var previous := _button(_t("catalog.previous"))
	previous.disabled = _catalog_page == 0
	previous.set_meta("game_focus", ["catalog_page", -1])
	previous.pressed.connect(_move_catalog_page.bind(-1))
	navigation.add_child(previous)
	var page_label := _label(_t("catalog.page", {"current": _catalog_page + 1, "total": pages}),
		26 if OS.has_feature("android") else 17, Color("f2f7f9"))
	page_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	page_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	page_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	navigation.add_child(page_label)
	var next := _button(_t("catalog.next"))
	next.disabled = _catalog_page + 1 == pages
	next.set_meta("game_focus", ["catalog_page", 1])
	next.pressed.connect(_move_catalog_page.bind(1))
	navigation.add_child(next)
	_catalog_rows.add_child(navigation)


func _refresh_catalog_games(focus_key: Array = []) -> void:
	var focused := get_viewport().gui_get_focus_owner()
	if focus_key.is_empty() and focused != null and _catalog_rows.is_ancestor_of(focused):
		focus_key = focused.get_meta("game_focus", [])
	var first_precedes_downloads := (
		first_button != null
		and first_button.get_parent() == games_list
		and first_button.get_index() < _catalog_rows.get_index()
	)
	for child: Node in _catalog_rows.get_children():
		_catalog_rows.remove_child(child)
		child.queue_free()
	_add_catalog_games()
	if not first_precedes_downloads:
		_find_first_game_button()
	if not focus_key.is_empty():
		_restore_game_focus.call_deferred(focus_key)


func _move_catalog_page(direction: int) -> void:
	var last := _catalog_page_count() - 1
	_catalog_page = clampi(_catalog_page + direction, 0, last)
	if _catalog_page == 0:
		direction = 1
	elif _catalog_page == last:
		direction = -1
	_refresh_catalog_games(["catalog_page", direction])


func _add_game_button(button: Button, focus_key: Array, list: VBoxContainer = null) -> void:
	button.set_meta("game_focus", focus_key)
	(list if list != null else games_list).add_child(button)


func _find_first_game_button() -> void:
	first_button = null
	for button: Button in games_list.find_children("*", "Button", true, false):
		var key: Array = button.get_meta("game_focus", [])
		if not key.is_empty() and key[0] not in ["lan", "catalog_page"] and not button.disabled:
			first_button = button
			return


func _available_included_games() -> Array[Dictionary]:
	var available: Array[Dictionary] = []
	var source := FileAccess.get_file_as_string(INCLUDED_GAMES_PATH)
	var parsed := JSON.new()
	if source.is_empty() or parsed.parse(source) != OK or not parsed.data is Dictionary:
		return available
	for value: Variant in parsed.data.get("games", []):
		if not value is Dictionary:
			continue
		var game: Dictionary = value
		var path := str(game.get("path", ""))
		var campaign := str(game.get("campaign", ""))
		var title := str(game.get("title", ""))
		var player_mode := str(game.get("playerMode", ""))
		if (
			path.begins_with("res://content/included/")
			and path.ends_with(".gpk")
			and FileAccess.file_exists(path)
			and not campaign.is_empty()
			and not title.is_empty()
			and player_mode in ["one", "two", "choice"]
		):
			available.append(game.duplicate(true))
	return available


func _play_included(game: Dictionary) -> void:
	var bytes := FileAccess.get_file_as_bytes(str(game.path))
	if bytes.is_empty():
		_set_status(_t("home.error.included_open"), true)
		return
	var mode := str(game.playerMode)
	if default_players != 0 and mode == "choice":
		_stage_package(bytes, str(game.campaign), false, default_players)
	else:
		_launch_package_for_mode(
			bytes, str(game.campaign), mode, false
		)


func _play_default_included() -> void:
	var bytes := FileAccess.get_file_as_bytes(default_package_path)
	var inspector: RefCounted = ClassDB.instantiate("GrandleonSession")
	if bytes.is_empty() or inspector == null:
		_set_status(_t("home.error.included_open"), true)
		return
	var mode: String = inspector.campaign_player_mode(bytes, default_campaign)
	if mode.is_empty():
		_set_status(_t("home.error.included_open"), true)
		return
	if default_players != 0 and mode == "choice":
		_stage_package(bytes, default_campaign, false, default_players)
	else:
		_launch_package_for_mode(bytes, default_campaign, mode, false)


func _play_project(project_id: String, selected_campaign := "") -> void:
	if library == null or compiler == null:
		_set_status(_t("home.error.game_open"), true)
		return
	var loaded: Dictionary = library.load_source(project_id)
	if not loaded.get("ok", false):
		_set_status(_t("home.error.game_open"), true)
		return
	var compiled: Dictionary = compiler.compile_source_json(String(loaded.source))
	if not compiled.get("ok", false):
		_set_status(_t("home.error.finish_before_play"), true)
		return
	var campaigns: Array = loaded.project.get("campaigns", [])
	if campaigns.is_empty():
		_set_status(_t("home.error.campaign_required"), true)
		return
	var campaign_data: Dictionary = {}
	for value: Variant in campaigns:
		if value is Dictionary and (
			str(value.get("id", "")) == selected_campaign
			or (selected_campaign.is_empty() and campaigns.size() == 1)
		):
			campaign_data = value
			break
	if campaign_data.is_empty():
		_set_status(_t("home.error.campaign_required"), true)
		return
	var campaign := String(campaign_data.get("id", ""))
	if campaign.is_empty():
		_set_status(_t("home.error.campaign_required"), true)
		return
	_launch_package_for_mode(
		compiled.package,
		campaign,
		String(campaign_data.get("playerMode", "one")),
		false
	)


func _launch_package_for_mode(
	bytes: PackedByteArray, campaign: String, mode: String, preview: bool, save_scope := ""
) -> void:
	if mode in ["choice", "two"]:
		player_one_button.visible = mode == "choice"
		pending_package = bytes.duplicate()
		pending_campaign = campaign
		pending_preview = preview
		pending_save_scope = save_scope
		player_choice_return_focus = get_viewport().gui_get_focus_owner()
		if player_choice_return_focus != null:
			player_choice_game_focus = player_choice_return_focus.get_meta("game_focus", [])
		_set_player_choice_background_focus(Control.FOCUS_BEHAVIOR_DISABLED)
		player_choice_overlay.visible = true
		var first_choice := player_one_button if mode == "choice" else player_two_button
		first_choice.grab_focus()
		return
	_stage_package(bytes, campaign, preview, 2 if mode == "two" else 1, save_scope)


func _choose_players(players: int) -> void:
	if pending_package.is_empty() or pending_campaign.is_empty():
		_cancel_player_choice()
		return
	var bytes := pending_package
	var campaign := pending_campaign
	var preview := pending_preview
	var scope := pending_save_scope
	_clear_player_choice()
	_stage_package(bytes, campaign, preview, players, scope)


func _stage_package(
	bytes: PackedByteArray, campaign: String, preview: bool, players: int, scope := ""
) -> void:
	if launch_in_progress:
		return
	launch_in_progress = true
	var language := str(LANSession.metadata.get("language", "")) if LANSession.active() else ""
	if LANSession.public_guest():
		LaunchContext.stage_lan_guest(campaign, language)
	else:
		LaunchContext.stage_package(bytes, campaign, preview, players, "", "", language, scope)
	if OS.has_feature("android"):
		# Dismiss the lobby address editor before replacing its scene.
		get_viewport().gui_release_focus()
		DisplayServer.virtual_keyboard_hide()
		var shade := ColorRect.new()
		shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		shade.color = Color("07111b")
		add_child(shade)
		var message := _label(_t("player.status.loading_campaign"), 48, Color("e9f7ff"))
		message.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		message.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		message.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		shade.add_child(message)
		# Draw feedback before entering the next scene's resource initialization.
		await get_tree().process_frame
		await get_tree().process_frame
		if not is_inside_tree():
			return
	get_tree().change_scene_to_file("res://main.tscn")


func _cancel_player_choice() -> void:
	var return_focus := player_choice_return_focus
	var game_focus := player_choice_game_focus
	_clear_player_choice()
	if not game_focus.is_empty():
		_restore_game_focus(game_focus)
	elif is_instance_valid(return_focus):
		return_focus.grab_focus()


func _clear_player_choice() -> void:
	player_choice_overlay.visible = false
	_set_player_choice_background_focus(Control.FOCUS_BEHAVIOR_INHERITED)
	pending_package = PackedByteArray()
	pending_campaign = ""
	pending_preview = false
	pending_save_scope = ""
	player_choice_return_focus = null
	player_choice_game_focus = []


func _set_player_choice_background_focus(behavior: Control.FocusBehaviorRecursive) -> void:
	home_frame.focus_behavior_recursive = behavior
	if browser != null:
		browser.focus_behavior_recursive = behavior


func _open_editor() -> void:
	CreatorContext.clear()
	get_tree().change_scene_to_file("res://creator.tscn")


func _select_language(index: int) -> void:
	if language_select == null or index < 0 or index >= language_select.item_count:
		return
	var selected := str(language_select.get_item_metadata(index))
	if selected == Localization.current_language():
		return
	Localization.select_language(selected)
	call_deferred("_rebuild_localized_interface")


func _rebuild_localized_interface() -> void:
	browser = null
	for child: Node in get_children():
		if child == catalog: continue
		remove_child(child)
		child.queue_free()
	first_button = null
	language_select = null
	games_list = null
	status_label = null
	player_choice_overlay = null
	player_one_button = null
	pending_package = PackedByteArray()
	pending_campaign = ""
	pending_preview = false
	pending_save_scope = ""
	player_choice_return_focus = null
	player_choice_game_focus = []
	_build_interface()
	_build_player_choice()
	_audio_preview_ready = true
	_build_browser()
	_refresh_games()
	_restore_game_focus([])


func _t(message_id: String, values: Dictionary = {}) -> String:
	return Localization.text(message_id, values)


func _activate_focus() -> void:
	var focused := get_viewport().gui_get_focus_owner()
	if not (focused is BaseButton) or focused.disabled:
		return
	if focused is OptionButton:
		focused.show_popup()
	elif focused is CheckButton or focused.toggle_mode:
		focused.button_pressed = not focused.button_pressed
	else:
		focused.emit_signal("pressed")


func _set_status(message: String, failure: bool) -> void:
	status_label.text = message
	status_label.add_theme_color_override(
		"font_color", Color("ff7a83") if failure else Color("72e08f")
	)


func _run_smoke() -> void:
	var valid := (
		included_games.size() == 1
		and first_button != null
		and first_button.text.contains("STEEL AND CEDAR")
		and str(included_games[0].playerMode) == "choice"
		and str(included_games[0].campaign) == "steel_and_cedar"
		and controls != null
		and PCNavigation.raw_stick_ui_event_count() == 0
		and (home_stick_expected.is_empty() or stick_mode == home_stick_expected)
	)
	if not valid:
		push_error("home menu did not publish its simple game list")
		get_tree().quit(2)
		return
	var tree := get_tree()
	var device := 491
	var below_threshold := InputEventJoypadMotion.new()
	below_threshold.device = device
	below_threshold.axis = JOY_AXIS_LEFT_Y
	below_threshold.axis_value = maxf(
		PCNavigation.release_threshold() + 0.05,
		PCNavigation.press_threshold() - 0.08
	)
	PCNavigation.handle_motion(below_threshold)
	await get_tree().process_frame
	if get_viewport().gui_get_focus_owner() != first_button:
		push_error("ordinary stick tilt moved home-menu focus")
		get_tree().quit(2)
		return
	var deliberate := InputEventJoypadMotion.new()
	deliberate.device = device
	deliberate.axis = JOY_AXIS_LEFT_Y
	deliberate.axis_value = minf(0.99, PCNavigation.press_threshold() + 0.04)
	PCNavigation.handle_motion(deliberate)
	await get_tree().process_frame
	var next_focus := get_viewport().gui_get_focus_owner()
	if next_focus == null or next_focus == first_button:
		push_error("deliberate stick tilt did not move home-menu focus")
		get_tree().quit(2)
		return
	deliberate.axis_value = 0.96
	PCNavigation.handle_motion(deliberate)
	await get_tree().process_frame
	if get_viewport().gui_get_focus_owner() != next_focus:
		push_error("held stick repeated home-menu navigation")
		get_tree().quit(2)
		return
	PCNavigation.reset_device(device)
	var select := InputEventKey.new()
	select.keycode = KEY_ENTER
	select.pressed = true
	first_button.grab_focus()
	_input(select)
	if not player_choice_overlay.visible or pending_campaign != "steel_and_cedar":
		push_error("included demo did not offer its authored one/two-player choice")
		tree.quit(2)
		return
	_choose_players(2)
	print("home menu integration smoke passed")
	print("home menu selection smoke passed")
	tree.quit()


func _label(value: String, size: int, colour: Color) -> Label:
	var label := Label.new()
	label.text = value
	label.add_theme_font_size_override("font_size", size)
	label.add_theme_color_override("font_color", colour)
	return label


func _button(value: String) -> Button:
	var button := Button.new()
	button.text = value
	button.custom_minimum_size = Vector2(0, 74)
	button.add_theme_font_size_override("font_size", 22)
	button.add_theme_color_override("font_color", Color("dcebf0"))
	button.add_theme_color_override("font_disabled_color", Color("607682"))
	button.add_theme_color_override("font_hover_color", Color("071018"))
	button.add_theme_color_override("font_pressed_color", Color("071018"))
	button.add_theme_color_override("font_focus_color", Color("071018"))
	button.add_theme_stylebox_override(
		"normal", _panel(Color("102431"), 12, Color(0.25, 0.62, 0.74, 0.30), 16)
	)
	button.add_theme_stylebox_override(
		"disabled", _panel(Color("0a151e"), 12, Color(0.18, 0.30, 0.36, 0.22), 16)
	)
	var active := _panel(Color("69d9ff"), 12, Color("b9f2ff"), 16)
	button.add_theme_stylebox_override("hover", active)
	button.add_theme_stylebox_override("pressed", active)
	button.add_theme_stylebox_override("focus", active)
	return button


func _panel(fill: Color, radius: int, border: Color, padding: int) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = fill
	style.border_color = border
	style.set_border_width_all(1)
	style.set_corner_radius_all(radius)
	style.content_margin_left = padding
	style.content_margin_right = padding
	style.content_margin_top = padding
	style.content_margin_bottom = padding
	return style


func _start_catalog_browser() -> void:
	if browser == null:
		await RenderingServer.frame_post_draw
	if not is_inside_tree() or is_queued_for_deletion():
		return
	_build_browser()
	browser.refresh_catalog()


func _build_browser() -> void:
	if catalog == null or browser != null: return
	browser = load("res://scripts/campaign_browser.gd").new()
	browser.configure(catalog)
	browser.hide()
	add_child(browser)
	move_child(player_choice_overlay, get_child_count() - 1)
	browser.launch_requested.connect(_launch_catalog)
	browser.closed.connect(func():
		home_frame.show()
		if _catalog_games_dirty:
			_refresh_catalog_games()
		browse_button.grab_focus()
	)

func _open_browser() -> void:
	_build_browser()
	home_frame.hide()
	browser.open()


func _catalog_error(result: Dictionary) -> String:
	_build_browser()
	return browser._error(result)


func _play_catalog(entry: Dictionary) -> void:
	var launch: Dictionary = catalog.read_launch(entry)
	if launch.get("ok", false):
		_launch_catalog(launch)
	else:
		_set_status(_catalog_error(launch), true)

func _launch_catalog(launch: Dictionary) -> void:
	_launch_package_for_mode(launch.package, str(launch.campaign), str(launch.playerMode), false, str(launch.save_scope))


func _restore_game_focus(focus_key: Array) -> void:
	if games_list == null or (browser != null and browser.visible) or (
		player_choice_overlay != null and player_choice_overlay.visible
	):
		return
	for button: Button in games_list.find_children("*", "Button", true, false):
		if not button.disabled and button.get_meta("game_focus", []) == focus_key:
			button.grab_focus()
			return
	var fallback: Button = first_button if first_button != null else games_list.get_child(0)
	fallback.grab_focus()


func _fit_mobile_canvas() -> void:
	if not OS.has_feature("android"):
		return
	var layout := preload("res://scripts/mobile_layout.gd")
	var safe := layout.current_rect(get_viewport())
	grow_horizontal = Control.GROW_DIRECTION_END
	grow_vertical = Control.GROW_DIRECTION_END
	set_anchors_and_offsets_preset(Control.PRESET_TOP_LEFT)
	position = safe.position
	size = safe.size
	load("res://scripts/creator/mobile_creator_layout.gd").install.call_deferred(self)


func _open_campaign_file() -> void:
	if campaign_file_dialog != null: campaign_file_dialog.queue_free()
	campaign_file_dialog = FileDialog.new()
	campaign_file_dialog.access = FileDialog.ACCESS_FILESYSTEM
	campaign_file_dialog.file_mode = FileDialog.FILE_MODE_OPEN_FILE
	campaign_file_dialog.use_native_dialog = OS.has_feature("android")
	campaign_file_dialog.title = _t("home.import_game.open")
	campaign_file_dialog.add_filter("*.grandleon.game.zip", _t("creator.export.campaign"), "application/zip")
	campaign_file_dialog.file_selected.connect(_import_campaign_file)
	add_child(campaign_file_dialog)
	campaign_file_dialog.popup_centered_ratio(0.8)


func _import_campaign_file(path: String) -> Dictionary:
	var imported: Dictionary = local_campaigns.import_file(path)
	if not imported.get("ok", false):
		_set_status(_catalog_error(imported), true)
		return imported
	_refresh_games()
	_set_status(_t("home.import_game.ready", {"title": str(imported.title)}), false)
	_launch_catalog(imported)
	return imported


func _play_local(entry: Dictionary) -> void:
	var launch: Dictionary = local_campaigns.read_launch(entry)
	if launch.get("ok", false):
		_launch_catalog(launch)
	else:
		_refresh_games()
		_set_status(_catalog_error(launch), true)


func _notification(what: int) -> void:
	if what != NOTIFICATION_WM_GO_BACK_REQUEST or launch_in_progress: return
	if lan_lobby != null:
		_close_lan_lobby()
		return
	if mobile_settings != null and mobile_settings.visible:
		_show_mobile_settings(false)
	elif player_choice_overlay != null and player_choice_overlay.visible:
		_cancel_player_choice()
	elif browser != null and browser.visible:
		browser.close()
	else:
		PCAudio.request_quit()


func _build_mobile_interface() -> void:
	var branding := _resolve_home_branding()
	var pal: Dictionary = branding.palette
	_install_title_backdrop(branding)
	var frame := PanelContainer.new()
	home_frame = frame
	frame.add_theme_stylebox_override(
		"panel",
		_panel(
			pal.panel_top if not creator_enabled else Color(0.04, 0.09, 0.14, 0.88),
			24,
			pal.panel_border if not creator_enabled else Color(0.77, 0.62, 0.34, 0.65),
			24
		)
	)
	add_child(frame)
	frame.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	frame.offset_left = 24
	frame.offset_top = 24
	frame.offset_right = -24
	frame.offset_bottom = -24
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 16)
	frame.add_child(column)
	var heading := HBoxContainer.new()
	heading.add_theme_constant_override("separation", 24)
	column.add_child(heading)
	if not creator_enabled and str(branding.get("emblem", "sword_crest")) != "none":
		var crest := TitleBranding.EmblemView.new()
		crest.emblem_id = str(branding.emblem)
		crest.palette = pal
		crest.custom_minimum_size = Vector2(126, 126)
		heading.add_child(crest)
	else:
		var icon := TextureRect.new()
		icon.texture = load("res://icon.png")
		icon.custom_minimum_size = Vector2(126, 126)
		icon.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		icon.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		heading.add_child(icon)
	var words := VBoxContainer.new()
	words.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	heading.add_child(words)
	var mtitle := _label(_home_title_text(), 54, pal.title_top if not creator_enabled else Color("f7efda"))
	mtitle.add_theme_font_override("font", TitleBranding.display_font(str(branding.get("typography", "classic_serif"))))
	words.add_child(mtitle)
	words.add_child(_label(_home_tagline_text(), 38, pal.subtitle if not creator_enabled else Color("b4c7d6")))
	mobile_settings_button = _button(_t("player.session.settings"))
	mobile_settings_button.custom_minimum_size = Vector2(260, 126)
	mobile_settings_button.pressed.connect(_show_mobile_settings.bind(true))
	heading.add_child(mobile_settings_button)
	mobile_settings = Control.new()
	mobile_settings.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	mobile_settings.visible = mobile_settings_open
	add_child(mobile_settings)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.005, 0.015, 0.025, 0.94)
	mobile_settings.add_child(shade)
	var settings_panel := PanelContainer.new()
	settings_panel.name = "SettingsPanel"
	settings_panel.add_theme_stylebox_override("panel", _panel(Color("0a1823"), 24, Color("235568"), 24))
	mobile_settings.add_child(settings_panel)
	settings_panel.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	settings_panel.anchor_left = 0.19
	settings_panel.anchor_right = 0.81
	settings_panel.offset_top = 24
	settings_panel.offset_bottom = -24
	var settings_scroll := ScrollContainer.new()
	settings_scroll.follow_focus = true
	settings_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	settings_panel.add_child(settings_scroll)
	var settings_column := VBoxContainer.new()
	settings_column.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	settings_column.add_theme_constant_override("separation", 20)
	settings_scroll.add_child(settings_column)
	settings_column.add_child(_label(_t("player.session.settings"), 42, Color("e9f7ff")))
	language_select = OptionButton.new()
	language_select.custom_minimum_size = Vector2(440, 126)
	language_select.tooltip_text = _t("language.label")
	for language: Dictionary in Localization.available_languages():
		language_select.add_item(str(language.native_name))
		var index := language_select.item_count - 1
		language_select.set_item_metadata(index, str(language.code))
		if str(language.code) == Localization.current_language(): language_select.select(index)
	language_select.item_selected.connect(_select_language)
	settings_column.add_child(language_select)
	settings_column.add_child(RenderQuality.make_selector(96))
	var battery := CheckButton.new()
	battery.text = _t("player.settings.battery_saver")
	battery.button_pressed = RenderQuality.battery_saver
	battery.toggled.connect(RenderQuality.set_battery_saver)
	settings_column.add_child(battery)
	var vibration := CheckButton.new()
	vibration.text = _t("player.settings.haptics")
	vibration.button_pressed = RenderQuality.haptics
	vibration.toggled.connect(RenderQuality.set_haptics)
	settings_column.add_child(vibration)
	var audio := VBoxContainer.new()
	audio.add_theme_constant_override("separation", 28)
	settings_column.add_child(audio)
	for category: String in ["music", "sound_effects"]:
		var row := VBoxContainer.new()
		row.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		audio.add_child(row)
		var label := _label("", 38, Color("8ba5b3"))
		label.custom_minimum_size.x = 0
		label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		row.add_child(label)
		var slider := HSlider.new()
		slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		slider.custom_minimum_size = Vector2(280, 126)
		slider.max_value = 1.0
		slider.step = 0.05
		slider.value = PCAudio.music_level() if category == "music" else PCAudio.effects_level()
		label.text = _t("player.settings." + category, {"value": "%d%%" % roundi(slider.value * 100)})
		slider.value_changed.connect(func(value: float):
			if category == "music": PCAudio.set_music_level(value)
			else:
				PCAudio.set_effects_level(value)
				if _audio_preview_ready: PCAudio.play_cue("focus")
			label.text = _t("player.settings." + category, {"value": "%d%%" % roundi(value * 100)})
			_schedule_audio_save()
		)
		slider.drag_ended.connect(func(_changed: bool): _save_audio_settings())
		row.add_child(slider)
	mobile_settings_back = _button(_t("player.session.back"))
	mobile_settings_back.pressed.connect(_show_mobile_settings.bind(false))
	settings_column.add_child(mobile_settings_back)
	if mobile_settings_open: _show_mobile_settings.call_deferred(true)
	var scroll := ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.custom_minimum_size.y = 280
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	column.add_child(scroll)
	games_list = VBoxContainer.new()
	games_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	games_list.add_theme_constant_override("separation", 16)
	scroll.add_child(games_list)
	var actions := GridContainer.new()
	actions.columns = 2
	actions.add_theme_constant_override("h_separation", 16)
	actions.add_theme_constant_override("v_separation", 16)
	column.add_child(actions)
	if creator_enabled:
		open_campaign_button = _button(_t("home.import_game.open"))
		open_campaign_button.pressed.connect(_open_campaign_file)
		actions.add_child(open_campaign_button)
		browse_button = _button(_t("catalog.browse"))
		browse_button.pressed.connect(_open_browser)
		actions.add_child(browse_button)
		var create := _button(_t("home.create_edit"))
		create.pressed.connect(_open_editor)
		actions.add_child(create)
	var quit := _button(_t("home.exit"))
	quit.pressed.connect(PCAudio.request_quit)
	actions.add_child(quit)
	for button: Control in actions.get_children(): button.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	status_label = _label(_t("home.mobile_hint"), 38, Color("8ba5b3"))
	status_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(status_label)


func _show_mobile_settings(open: bool) -> void:
	mobile_settings_open = open
	if mobile_settings == null: return
	mobile_settings.visible = open
	if home_frame != null:
		home_frame.focus_behavior_recursive = Control.FOCUS_BEHAVIOR_DISABLED if open else Control.FOCUS_BEHAVIOR_INHERITED
	if open:
		mobile_settings.move_to_front()
		mobile_settings_back.grab_focus()
	elif mobile_settings_button != null:
		mobile_settings_button.grab_focus()


func _browse_lan() -> void:
	LANSession.browse()
	_show_lan_lobby()

func _host_lan() -> void:
	if pending_package.is_empty(): return
	var bytes := pending_package
	var campaign := pending_campaign
	var scope := pending_save_scope
	_clear_player_choice()
	var ok := LANSession.host(bytes, campaign, campaign.replace("_", " ").capitalize(), scope)
	if not ok:
		_set_status(_t(LANSession.status_key if not LANSession.status_key.is_empty() else "lan.host_failed"), true)
		return
	_show_lan_lobby()

func _show_lan_lobby() -> void:
	if lan_lobby != null: return
	if home_frame != null:
		home_frame.focus_behavior_recursive = Control.FOCUS_BEHAVIOR_DISABLED
	if browser != null:
		browser.focus_behavior_recursive = Control.FOCUS_BEHAVIOR_DISABLED
	lan_lobby = load("res://scripts/network/lan_lobby.gd").new()
	add_child(lan_lobby)
	lan_lobby.configure(LANSession, _close_lan_lobby)

func _close_lan_lobby() -> void:
	LANSession.leave()
	if lan_lobby != null:
		lan_lobby.queue_free()
		lan_lobby = null
	if home_frame != null:
		home_frame.focus_behavior_recursive = Control.FOCUS_BEHAVIOR_INHERITED
	if browser != null:
		browser.focus_behavior_recursive = Control.FOCUS_BEHAVIOR_INHERITED
	if first_button != null: first_button.grab_focus()

func _lan_game_ready() -> void:
	if launch_in_progress or not LANSession.active(): return
	_stage_package(LANSession.package_bytes, str(LANSession.metadata.campaign), false, 2, str(LANSession.metadata.get("scope", "")))

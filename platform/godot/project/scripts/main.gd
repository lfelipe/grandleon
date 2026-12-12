# SPDX-License-Identifier: MIT
extends Node2D

const ArtLibrary = preload("res://scripts/art_library.gd")
const BoardView = preload("res://scripts/board_view.gd")
const BoardView3D = preload("res://scripts/board_view_3d.gd")
const PlayerPack = preload("res://scripts/player_pack.gd")
const GroundLootOverlay = preload("res://scripts/ground_loot_overlay.gd")
const ObjectiveOverlay = preload("res://scripts/objective_overlay.gd")
const HiddenItemGlints = preload("res://scripts/hidden_item_glints.gd")
const BoardOutcomes = preload("res://scripts/board_outcomes.gd")
const BattleHistory = preload("res://scripts/battle_history.gd")
const CampaignManager = preload("res://scripts/campaign_manager.gd")
const CombatCinematic = preload("res://scripts/combat_cinematic.gd")
const CombatPresentationPlan = preload("res://scripts/combat_presentation_plan.gd")
const BackdropPackResolver = preload("res://scripts/conversation_backdrop_resolver.gd")
const ConversationBackdrop = preload("res://scripts/conversation_backdrop.gd")
const ControlProfile = preload("res://scripts/control_profile.gd")
const ControllerSeats = preload("res://scripts/controller_seats.gd")
const FrameTiming = preload("res://scripts/frame_timing.gd")
const GraphicsProfiles = preload("res://scripts/graphics_profiles.gd")
const PresentationSettings = preload("res://scripts/presentation_settings.gd")
const MobileInput = preload("res://scripts/mobile_input.gd")
const MobileLayout = preload("res://scripts/mobile_layout.gd")
const PLAYER_COLOURS := [Color("69d9ff"), Color("ffca63")]
const MODES := ["move", "attack", "ability", "talk"]
const PUBLIC_GRAPHICS_PROFILES := ["voxel-sprites"]
const DIAGNOSTIC_GRAPHICS_PROFILES := [
	"pixel", "diorama", "voxel-sprites", "voxel"
]

var lan_waiting_for_host := false
var lan_status_panel: PanelContainer
var lan_status_text: Label
var lan_retry_button: Button
var mobile_gestures := MobileInput.new()
var mobile_twist := 0.0
var mobile_turn_confirmation := 0
var mobile_turn_confirmation_key := ""
var mobile_combat_touch := -1
var mobile_combat_touch_started := 0
var mobile_bar: PanelContainer
var mobile_menu_panel: PanelContainer
var mobile_context_row: HBoxContainer
var mobile_menu_row: HBoxContainer
var mobile_context_key := ""
var mobile_density := 0.0
var mobile_context_tween: Tween
var mobile_buttons: Dictionary = {}
var mobile_popup_lists: Array[VBoxContainer] = []
var mobile_popup_scrolls: Array[ScrollContainer] = []
var mobile_seat := 0
var mobile_backgrounded := false
var mobile_host_resume_pending := false
var mobile_previously_paused := false
var mobile_top_panel: Control
var mobile_dialogue_panel: Control
var mobile_dialogue_skip: Button
var mobile_session_panel: Control
var mobile_session_column: VBoxContainer
var mobile_session_pages: VBoxContainer
var mobile_session_scroll: ScrollContainer

var battle_history: BattleHistory
var session_menu_history: VBoxContainer
var session_menu_history_button: Button
var player_pack: Control
var collection_button: Button
var ground_loot_overlay: Node2D
var objective_overlay: Node2D
var battle_merchant := {}
var session
var board: Node
var player_count := 2
var package_path := "res://game.gpk"
var campaign_key := "emberbound"
var game_language := ""
var game_languages: Array[String] = []
var creator_enabled := true
var graphics_profile := ""
var graphics_argument_explicit := false
var persistent_graphics_profile := ""
var graphics_pack_path := ""
var controls_path := ""
var camera_impulse_enabled := true
var text_scale := 1.0
var effects_level := 1.0
var music_level := 0.45
var stick_mode := "deliberate"
var battle_closeups_enabled := true
var battle_closeups_argument_explicit := false
var battle_closeups_local_override := false
var persistent_battle_closeups_enabled := true
var cinematic_motion := "full"
var stage_overview_pending := false
var stage_overview_showing := false
var show_fps_enabled := false
var screenshot_path := ""
var screenshot_frames := -1
var smoke_auto := false
var coop_smoke := false
var coop_smoke_started := false
var coop_smoke_requests: Dictionary = {}
var coop_smoke_expected := 0
var coop_smoke_accepted := 0
var coop_smoke_routes := 0
var demo_reel := false
var demo_reel_round := -1
var demo_reel_phase := 0
var demo_reel_next_msec := 0
var demo_reel_seats_ready := false
var demo_reel_movement_only := false
var demo_reel_movement_started := false
var menu_preview := false
var menu_preview_page := "root"
var board_preview := false
var graphics_cycle_smoke := false
var graphics_cycle_smoke_index := 0
var graphics_cycle_smoke_next_msec := 0
var controls_smoke := false
var presentation_settings_smoke := ""
var frame_timing_smoke := false
var campaign_progress_enabled := true
var campaign_save_root := ""
var campaign_save_scope := ""
var campaign_persistence_smoke := false
var campaign_persistence_resetting := false
var campaign_management_smoke := false
var campaign_management_preview := false
var campaign_management_phase := 0
var campaign_management_member_id := 0
var campaign_management_item_id := 0
var fixed_formation_smoke := false
var fixed_formation_skipped := false
var combat_cinematic_smoke := false
var combat_cinematic_preview := false
var included_campaign_smoke := false
var player_localization_preview := false
var draft_preview := false
var preview_return_scene := ""
var preview_staged_snapshot: Dictionary = {}
var preview_label := ""
var campaign_save_state := ""
var campaign_complete := false
var campaign_statistics: Dictionary = {}
var final_outcome := "ongoing"
var current_stage_name := ""
var current_campaign_name := ""
var progress_reset_armed := false
var seats: Array = []
var device_to_seat: Dictionary = {}
var keyboard_seat := -1
var selected_units: Array[int] = [0, 0]
var action_modes: Array[String] = ["move", "move"]
var attack_weapons: Array[int] = [0, 0]
var attack_weapon_copies: Array[int] = [0, 0]
var attack_weapon_actors: Array[int] = [0, 0]
var selected_abilities: Array[int] = [0, 0]
var hud_seat := 0
var route_readouts: Array[Vector2i] = [Vector2i.ZERO, Vector2i.ZERO]
var snapshot: Dictionary = {}
var battle_terrain: Array = []
var battle_terrain_features: Array = []
var battle_route_identity: Dictionary = {}
var battle_theme := 0
var battle_surroundings: Dictionary = {}
var battle_visual_visibility: Dictionary = {}
var definitions: Dictionary = {"weapons": [], "abilities": [], "items": []}
var dialogue_lines: Array = []
var dialogue_index := -1
var pending_company: Dictionary = {}
var management_menu_suspended := false
var pending_requests: Dictionary = {}
var pending_combat_presentation: Dictionary = {}
var combat_board_snapshots: Array[Dictionary] = []
var hidden_item_glints: Control
var board_outcomes: Control
var pending_discoveries: Array[Dictionary] = []
var next_request_id := 1
var font_size_bindings: Array[Dictionary] = []
var action_popups: Array[Dictionary] = [{}, {}]
var action_popup_panels: Array[PanelContainer] = []
var action_popup_titles: Array[Label] = []
var action_popup_lists: Array[RichTextLabel] = []

var title_label: Label
var objective_label: Label
var status_label: Label
var turn_label: Label
var initiative_label: Label
var initiative_bar: HBoxContainer
var initiative_signature := ""
var ready_button: Button
var danger_button: Button
var speed_button: Button
var compass_label: Label
var battle_speed := 1
var quality_sample_after := 0
var quality_slow_windows := 0
var enemy_held_confirm := false
var camera_trigger_latches: Dictionary = {}
const MobileHaptics = preload("res://scripts/mobile_haptics.gd")
var inspect_button: Button
var inspect_expanded := false
var inspected_unit := 0
var unit_panel: PanelContainer
var unit_portrait: TextureRect
var unit_portrait_id := 0
var unit_role_icon: TextureRect
var help_panel: PanelContainer
var unit_name: Label
var unit_stats: RichTextLabel
var threat_button: Button
var scout_button: Button
var scouting := false
var show_all_threats := false
var all_threats_revision := -1
var all_threats_tiles: Array = []
var last_input_was_keyboard := false
var desktop_pan_dragging := false
var desktop_pan_last := Vector2.ZERO
var desktop_pan_moved := false
var end_turn_armed_seat := -1
var end_turn_armed_at := 0
var queued_enemy_events: Array = []
var enemy_event_wait_until := 0
var retry_panel: CenterContainer
var retry_header: Label
var retry_buttons: Array[Button] = []
var accept_defeat_button: Button
var retry_pending := false
var retry_submitted := false
var retry_votes: Array = [false, false]
var pinned_threat := 0
var threat_query_unit := 0
var threat_query_tiles: Array = []
var controller_label: RichTextLabel
var help_label: RichTextLabel
var toast_label: Label
var fps_overlay: Label
var toast_tween: Tween
var dialogue_layer: Control
var talk_panel: Control
var talk_conversations: Dictionary = {}
var talk_selection: Dictionary = {}
var dialogue_shade: ColorRect
var dialogue_speaker: Label
var dialogue_text: RichTextLabel
var dialogue_portrait: TextureRect
var dialogue_hint: Label
var conversation_backdrop: Control
var campaign_manager: Control
var session_menu_layer: Control
var session_menu_return_focus: Control
var session_menu_header: Label
var session_menu_title: Label
var session_menu_subtitle: Label
var session_menu_hint: Label
var session_menu_diagnostics: Label
var session_menu_root: VBoxContainer
var campaign_statistics_panel: PanelContainer
var campaign_statistics_captions: Dictionary = {}
var campaign_statistics_values: Dictionary = {}
var session_menu_saves: VBoxContainer
var session_menu_slot_actions: VBoxContainer
var session_menu_settings: VBoxContainer
var session_menu_resume: Button
var session_menu_projects: Button
var session_menu_save_load: Button
var session_menu_restart_test: Button
var session_menu_release_seat: Button
var session_menu_settings_button: Button
var session_menu_return_root_button: Button
var session_menu_audio_save_timer: Timer
var lan_menu_button: Button
var _collection_last_text := ""
var session_menu_camera: Button
var session_menu_text: Button
var session_menu_stick: Button
var session_menu_audio: HSlider
var session_menu_music: HSlider
var session_menu_audio_label: Label
var session_menu_music_label: Label
var session_menu_closeups: Button
var session_menu_cinematic_motion: Button
var session_menu_fps: Button
var session_menu_haptics: Button
var session_menu_language: Button
var session_menu_new_campaign: Button
var session_menu_quit: Button
var session_menu_checkpoint_buttons: Array[Button] = []
var session_menu_checkpoint_save: Button
var session_menu_checkpoint_load: Button
var session_menu_saves_back: Button
var session_menu_slot_back: Button
var session_menu_settings_back: Button
var session_menu_page := "root"
var selected_checkpoint_slot := 1
var art = ArtLibrary.new()
var graphics_profiles
var presentation_settings
var controls
var frame_timing = FrameTiming.new()
var backdrop_pack_resolver = BackdropPackResolver.new()
var frame_timing_next_update_msec := 0
var fps_overlay_next_update_msec := 0
var combat_cinematic: Control
var game_language_picker_layer: CanvasLayer
var pending_language_launch: Dictionary = {}


func _ready() -> void:
	if OS.has_feature("android"): OS.low_processor_usage_mode = false
	PCNavigation.set_ui_button_bridge(false)
	_parse_arguments()
	campaign_save_state = _ui("player.save.auto_no_checkpoint")
	var staged: Dictionary = LaunchContext.take_package()
	draft_preview = bool(staged.get("draft_preview", false))
	if draft_preview:
		preview_staged_snapshot = staged.duplicate()
	campaign_save_scope = str(staged.get("save_scope", ""))
	if not staged.is_empty():
		campaign_key = str(staged.get("campaign", campaign_key))
		player_count = clampi(int(staged.get("players", player_count)), 1, 2)
		var staged_language := str(staged.get("language", ""))
		if not staged_language.is_empty():
			game_language = staged_language
		preview_return_scene = str(staged.get("preview_return_scene", ""))
		preview_label = str(staged.get("preview_label", ""))
		if not preview_label.is_empty():
			current_stage_name = preview_label
	# A creator preview must neither resume nor replace the installed game's
	# campaign checkpoints. It still enters battle through the native company
	# command below, preserving portable roster and deployment validation.
	campaign_save_root = "" if draft_preview or staged.get("lan_guest", false) else _resolve_campaign_save_root()
	controls = ControlProfile.new(controls_path)
	graphics_profiles = GraphicsProfiles.new(graphics_pack_path)
	presentation_settings = PresentationSettings.new()
	var stored_settings: Dictionary = {}
	if _use_presentation_settings():
		stored_settings = presentation_settings.load_settings(PUBLIC_GRAPHICS_PROFILES)
	# The package is inspected after the native bridge and launch bytes are
	# available. Until then, apply local/CLI precedence over the historical
	# default so settings-only and controls smokes observe the same local choice.
	_apply_battle_closeup_precedence(stored_settings, true)
	stick_mode = String(stored_settings.get("stick_mode", "deliberate"))
	PCNavigation.configure(
		controls.stick_press_threshold(),
		controls.stick_release_threshold(),
		stick_mode,
		controls.button("confirm"),
		controls.button("cancel")
	)
	PCNavigation.direction_pressed.connect(_on_stick_direction)
	if not graphics_argument_explicit and stored_settings.has("graphics_profile"):
		graphics_profile = String(stored_settings.graphics_profile)
	if stored_settings.has("graphics_profile"):
		persistent_graphics_profile = String(stored_settings.graphics_profile)
	graphics_profile = graphics_profiles.resolve(graphics_profile)
	if persistent_graphics_profile.is_empty():
		persistent_graphics_profile = graphics_profiles.resolve("")
	var initial_profile: Dictionary = graphics_profiles.profile(graphics_profile)
	art.configure_profile(initial_profile)
	camera_impulse_enabled = bool(
		stored_settings.get("camera_impulse", initial_profile.get("cameraImpulse", true))
	)
	text_scale = clampf(
		float(stored_settings.get("text_scale", initial_profile.get("textScale", 1.0))),
		1.0,
		1.20
	)
	effects_level = float(stored_settings.get("effects_level", 1.0))
	music_level = float(stored_settings.get("music_level", 0.45))
	battle_speed = int(stored_settings.get("battle_speed", 1))
	cinematic_motion = String(stored_settings.get("cinematic_motion", "full"))
	show_fps_enabled = bool(stored_settings.get("show_fps", false))
	PCAudio.set_effects_level(effects_level)
	PCAudio.set_music_level(music_level)
	PCAudio.play_music()
	_create_background()
	_create_board(graphics_profile)
	_create_interface()
	if LANSession.active(): _create_lan_status()
	if OS.has_feature("android"):
		_create_mobile_controls()
	_create_combat_cinematic(initial_profile)
	_update_session_labels()
	if LANSession.active() and LANSession.role == "client":
		session_menu_save_load.disabled = true
		session_menu_save_load.tooltip_text = _ui("lan.host_saves")
		session_menu_language.disabled = true
		session_menu_language.tooltip_text = _ui("lan.host_language")
	if player_localization_preview:
		return
	if frame_timing_smoke:
		_run_frame_timing_smoke()
		return
	if not controls.warning().is_empty():
		_show_toast(_localized_runtime_warning(controls.warning()))
	if not graphics_profiles.warning().is_empty():
		_show_toast(_localized_runtime_warning(graphics_profiles.warning()))
	if not presentation_settings.warning().is_empty():
		_show_toast(_localized_runtime_warning(presentation_settings.warning()))
	if not presentation_settings_smoke.is_empty():
		_run_presentation_settings_smoke()
		return
	if controls_smoke:
		_run_controls_smoke()
		return
	if battle_history == null:
		battle_history = BattleHistory.new()
	session = load("res://scripts/network/lan_campaign.gd").new(LANSession) if LANSession.active() else ClassDB.instantiate("GrandleonSession")
	if session == null:
		_show_fatal(_ui("player.error.native_bridge"))
		return
	if not LANSession.active():
		session = load("res://scripts/local_campaign.gd").new(session)
	var launch_package := PackedByteArray()
	if staged.is_empty():
		launch_package = FileAccess.get_file_as_bytes(
			package_path
		)
	else:
		launch_package = staged.package
	var presentation_info: Dictionary = session.package_presentation(launch_package)
	_apply_battle_closeup_precedence(
		stored_settings,
		bool(presentation_info.get("battle_closeups", true))
	)
	_update_session_labels()
	var language_info: Dictionary = session.package_languages(launch_package)
	var authored_languages: Array = language_info.get("languages", [])
	game_languages.clear()
	for value: Variant in authored_languages:
		game_languages.append(str(value))
	var shell_language := Localization.current_language()
	var remembered_language := str(stored_settings.get("game_language", ""))
	if game_language.is_empty() and shell_language in game_languages:
		game_language = shell_language
	elif game_language.is_empty() and remembered_language in game_languages:
		game_language = remembered_language
	if game_language.is_empty() and authored_languages.size() > 1:
		_show_game_language_picker(staged, launch_package, language_info)
		return
	if game_language.is_empty():
		game_language = str(language_info.get("source", ""))
	_select_matching_interface_language(game_language)
	_configure_seats()
	Input.joy_connection_changed.connect(_on_joy_connection_changed)
	if OS.has_feature("android"):
		# Put loading feedback and the Menu button on screen before the first
		# board initializes its geometry, textures and graphics pipelines.
		_update_mobile_controls()
		await RenderingServer.frame_post_draw
		if not is_inside_tree(): return
	var started: bool = session.start_package(
		launch_package, campaign_key, player_count, campaign_save_root, game_language
	)
	if not started:
		_show_fatal(session.last_error())
	else:
		status_label.text = _ui("player.status.loading_campaign")
		_persist_presentation_settings()
		if included_campaign_smoke:
			print(
				"included campaign integration smoke passed: %s (%d players)" % [
					campaign_key, player_count
				]
			)
			get_tree().quit()
			return
	set_process(true)


func _exit_tree() -> void:
	if mobile_backgrounded:
		get_tree().paused = mobile_previously_paused
	if session:
		session.stop()


func _process(delta: float) -> void:
	if mobile_backgrounded:
		return
	if LANSession.active(): _update_lan_status()
	if OS.has_feature("android"):
		_update_mobile_controls()
		_update_long_press_ring()
		var inspection: Dictionary = mobile_gestures.inspect()
		if not inspection.is_empty():
			_mobile_inspect(inspection.position)
		if mobile_combat_touch != -1 and combat_cinematic != null and combat_cinematic.is_active():
			combat_cinematic.set_fast_forward(Time.get_ticks_msec() - mobile_combat_touch_started >= 180)
	frame_timing.sample(delta)
	_update_render_pacing()
	_update_controller_camera(delta)
	if show_fps_enabled:
		_update_fps_overlay()
	if _session_menu_visible():
		_update_session_diagnostics()
	if not session:
		return
	var polled: Array = session.poll()
	if not polled.is_empty():
		if _should_pace_enemy_batch(polled):
			queued_enemy_events.append_array(polled)
		else:
			if not queued_enemy_events.is_empty():
				_flush_queued_enemy_events()
			_dispatch_event_batch(polled)
	_step_queued_enemy_events()
	_update_scout_button()
	_update_retry_panel()
	_refresh_threat()
	if snapshot.has("upcoming_initiative"):
		_update_initiative()
	_show_pending_discovery()
	_show_pending_management()
	if stage_overview_pending and not _dialogue_visible() and not _management_visible() and not _session_menu_visible():
		stage_overview_pending = false
		if board.has_method("begin_stage_overview") and cinematic_motion != "reduced":
			board.begin_stage_overview(Vector2i(seats[0].cursor))
	if _stage_overview_active():
		stage_overview_showing = true
		if help_panel != null: help_panel.visible = false
		if unit_panel != null: unit_panel.visible = false
		return
	if stage_overview_showing:
		stage_overview_showing = false
		_update_context_help()
	_position_action_popups()
	_update_collection_action()
	if OS.has_feature("android"):
		_position_mobile_context()
		if unit_panel.visible:
			var shown := _unit_by_id(selected_units[mobile_seat])
			if action_modes[mobile_seat] == "attack": shown = board.unit_at(Vector2i(seats[mobile_seat].cursor))
			if shown.is_empty(): shown = _threat_enemy(mobile_seat)
			if not shown.is_empty(): _position_unit_panel(shown, mobile_seat)
	if menu_preview:
		if _dialogue_visible():
			_advance_dialogue()
		elif not snapshot.is_empty():
			menu_preview = false
			_open_session_menu()
			if menu_preview_page in ["saves", "settings"]:
				_show_session_menu_page(menu_preview_page)
	if (
		not _session_menu_visible() and not _management_visible()
		and (combat_cinematic == null or not combat_cinematic.is_active())
	):
		if fixed_formation_smoke and _dialogue_visible():
			_advance_dialogue()
		elif graphics_cycle_smoke:
			_run_graphics_cycle_smoke()
		elif demo_reel:
			_run_demo_reel()
		elif campaign_persistence_smoke:
			_run_campaign_persistence_smoke()
		elif smoke_auto:
			_run_smoke_auto()
		elif coop_smoke:
			_run_coop_smoke()
		elif board_preview:
			if _dialogue_visible():
				_advance_dialogue()
			elif not snapshot.is_empty() and selected_units[0] == 0:
				# Documentation captures should show the choice a player actually
				# makes, including the reachable area, rather than an inert board.
				_cycle_unit(0, 1)
	var waits_for_board := (
		board_preview or menu_preview or smoke_auto or coop_smoke or demo_reel
		or graphics_cycle_smoke
	)
	var capture_ready := not waits_for_board or (not snapshot.is_empty() and not _dialogue_visible())
	if coop_smoke:
		capture_ready = (
			capture_ready
			and coop_smoke_started
			and coop_smoke_accepted == coop_smoke_expected
			and coop_smoke_routes == coop_smoke_expected
		)
	if combat_cinematic_preview:
		capture_ready = (
			combat_cinematic != null and combat_cinematic.is_active()
		)
	if screenshot_frames > 0 and capture_ready:
		screenshot_frames -= 1
	elif screenshot_frames == 0 and capture_ready:
		screenshot_frames = -1
		get_viewport().get_texture().get_image().save_png(screenshot_path)
		get_tree().quit()


func _should_pace_enemy_batch(events: Array) -> bool:
	if (
		smoke_auto or coop_smoke or demo_reel or menu_preview or board_preview
		or DisplayServer.get_name() == "headless"
		or snapshot.is_empty()
	):
		return false
	var enemy_presentations := 0
	for ev: Dictionary in events:
		if ev.get("type") == "presentation":
			for eff: Dictionary in ev.get("events", []):
				var uid := int(eff.get("unit_id", 0))
				var u := _unit_by_id(uid)
				if not u.is_empty() and str(u.get("side", "")) == "second":
					enemy_presentations += 1
					break
	return enemy_presentations >= 2


func _dispatch_event_batch(events: Array) -> void:
	for index in events.size():
		var event: Dictionary = events[index]
		var opening_surroundings: Dictionary = {}
		if event.get("type") == "battle_begins" and index + 1 < events.size():
			var following: Dictionary = events[index + 1]
			if following.get("type") == "battle_surroundings":
				opening_surroundings = _battle_surroundings_from_event(following)
		_handle_event(event, opening_surroundings)


func _step_queued_enemy_events() -> void:
	if queued_enemy_events.is_empty() or (combat_cinematic != null and combat_cinematic.is_active()):
		return
	var now := Time.get_ticks_msec()
	if now < enemy_event_wait_until and not enemy_held_confirm:
		return
	while not queued_enemy_events.is_empty():
		var ev: Dictionary = queued_enemy_events.pop_front()
		_handle_event(ev)
		if ev.get("type") == "snapshot":
			var fast := enemy_held_confirm or Input.is_key_pressed(KEY_SPACE) or Input.is_key_pressed(KEY_ENTER)
			enemy_event_wait_until = now + roundi((70.0 if fast else 260.0) / _battle_speed_factor())
			return


func _flush_queued_enemy_events() -> void:
	enemy_event_wait_until = 0
	var remaining := queued_enemy_events.duplicate()
	queued_enemy_events.clear()
	_dispatch_event_batch(remaining)


func _stage_overview_active() -> bool:
	return board != null and board.has_method("stage_overview_active") and board.stage_overview_active()


func _input(event: InputEvent) -> void:
	if mobile_backgrounded:
		return
	if game_language_picker_layer != null:
		if (event is InputEventKey and event.pressed and not event.echo and event.keycode == KEY_ESCAPE) or (
			event is InputEventJoypadButton and event.pressed and controls.matches("cancel", event.button_index)
		):
			get_viewport().set_input_as_handled()
			_return_home()
		return
	if event is InputEventKey or event is InputEventMouseButton or event is InputEventMouseMotion:
		last_input_was_keyboard = true
	elif event is InputEventJoypadButton or event is InputEventJoypadMotion:
		last_input_was_keyboard = false
	if _session_menu_visible():
		_handle_session_menu_input(event)
		return
	if lan_status_panel != null and lan_status_panel.visible:
		if (event is InputEventKey and event.pressed and not event.echo and event.keycode == KEY_ESCAPE) or (
			event is InputEventJoypadButton and event.pressed and (controls.matches("menu", event.button_index) or controls.matches("menu_alt", event.button_index))
		):
			_open_session_menu(true)
			get_viewport().set_input_as_handled()
			return
		var focused_lan := get_viewport().gui_get_focus_owner()
		if focused_lan is Button and lan_status_panel.is_ancestor_of(focused_lan) and not focused_lan.disabled:
			if (event is InputEventKey and event.pressed and not event.echo and event.keycode in [KEY_ENTER, KEY_SPACE]) or (
				event is InputEventJoypadButton and event.pressed and controls.matches("confirm", event.button_index)
			):
				focused_lan.pressed.emit()
				get_viewport().set_input_as_handled()
				return
	var controller_event := event is InputEventJoypadButton or event is InputEventJoypadMotion
	if talk_panel != null and talk_panel.visible:
		if event is InputEventAction:
			for act: StringName in [&"ui_up", &"ui_down", &"ui_left", &"ui_right"]:
				if event.is_action(act):
					get_viewport().set_input_as_handled()
					return
		if controller_event and int(device_to_seat.get(event.device, -1)) != int(talk_selection.seat):
			get_viewport().set_input_as_handled()
		elif event is InputEventKey and event.pressed and not event.echo:
			if event.keycode in [KEY_UP, KEY_W]:
				talk_panel.step_focus(-1)
				get_viewport().set_input_as_handled()
			elif event.keycode in [KEY_DOWN, KEY_S]:
				talk_panel.step_focus(1)
				get_viewport().set_input_as_handled()
			elif event.keycode in [KEY_ENTER, KEY_SPACE]:
				talk_panel.activate_answer()
				get_viewport().set_input_as_handled()
			elif event.keycode == KEY_ESCAPE:
				talk_panel.hide()
				get_viewport().set_input_as_handled()
		elif event is InputEventJoypadButton and event.pressed:
			if event.button_index == JOY_BUTTON_DPAD_UP:
				talk_panel.step_focus(-1)
				get_viewport().set_input_as_handled()
			elif event.button_index == JOY_BUTTON_DPAD_DOWN:
				talk_panel.step_focus(1)
				get_viewport().set_input_as_handled()
			elif controls.matches("confirm", event.button_index):
				talk_panel.activate_answer()
				get_viewport().set_input_as_handled()
			elif controls.matches("cancel", event.button_index):
				talk_panel.hide()
				get_viewport().set_input_as_handled()
		elif event.is_action_pressed("ui_cancel"):
			talk_panel.hide()
			get_viewport().set_input_as_handled()
		return
	if retry_panel != null and retry_panel.visible:
		if event is InputEventKey and event.pressed and not event.echo and event.keycode == KEY_ESCAPE:
			_open_session_menu(true)
			get_viewport().set_input_as_handled()
			return
		if event is InputEventJoypadButton and event.pressed:
			var seat := int(device_to_seat.get(event.device, -1))
			if controls.matches("menu", event.button_index) or controls.matches("menu_alt", event.button_index):
				_open_session_menu(true)
			elif seat >= 0 and controls.matches("confirm", event.button_index):
				var focused_retry := get_viewport().gui_get_focus_owner()
				if focused_retry is Button and retry_panel.is_ancestor_of(focused_retry) and not focused_retry.disabled:
					focused_retry.pressed.emit()
				else:
					_choose_defeat(true, seat)
			elif seat >= 0 and controls.matches("cancel", event.button_index):
				if player_count > 1 and not LANSession.active():
					if accept_defeat_button != null and not accept_defeat_button.disabled:
						if get_viewport().gui_get_focus_owner() == accept_defeat_button:
							_choose_defeat(false, seat)
						else:
							accept_defeat_button.grab_focus()
				else:
					_choose_defeat(false, seat)
			get_viewport().set_input_as_handled()
		return
	if _stage_overview_active():
		var skip: bool = (event is InputEventKey and event.pressed and not event.echo and event.keycode in [KEY_ENTER, KEY_SPACE, KEY_ESCAPE])
		skip = skip or (event is InputEventJoypadButton and event.pressed and (controls.matches("confirm", event.button_index) or controls.matches("cancel", event.button_index)))
		skip = skip or (event is InputEventMouseButton and event.pressed) or (event is InputEventScreenTouch and event.pressed)
		if skip: board.finish_stage_overview()
		get_viewport().set_input_as_handled()
		return
	if event is InputEventJoypadButton and controls.matches("confirm", event.button_index):
		enemy_held_confirm = event.pressed and not queued_enemy_events.is_empty()
	if not queued_enemy_events.is_empty():
		var skip_enemy: bool = (event is InputEventKey and event.pressed and not event.echo and event.keycode in [KEY_ESCAPE]) or (
			event is InputEventJoypadButton and event.pressed and controls.matches("cancel", event.button_index)
		)
		if skip_enemy:
			_flush_queued_enemy_events()
			get_viewport().set_input_as_handled()
			return
	if player_pack != null and player_pack.visible:
		if controller_event and int(device_to_seat.get(event.device, -1)) != player_pack.seat:
			get_viewport().set_input_as_handled()
		elif event is InputEventKey and player_count > 1 and not LANSession.active() and keyboard_seat >= 0 and keyboard_seat != player_pack.seat:
			get_viewport().set_input_as_handled()
		elif player_pack.handle_input(event, controls): get_viewport().set_input_as_handled()
		return
	if event is InputEventMouseButton or event is InputEventScreenTouch:
		var over_top_button := (
			(collection_button != null and collection_button.visible and collection_button.get_global_rect().has_point(event.position))
			or (threat_button != null and threat_button.is_visible_in_tree() and threat_button.get_global_rect().has_point(event.position))
			or (scout_button != null and scout_button.is_visible_in_tree() and scout_button.get_global_rect().has_point(event.position))
		)
		if over_top_button:
			if event is InputEventScreenTouch and not event.pressed:
				mobile_gestures.reset()
			return
	if OS.has_feature("android"):
		# Let Controls receive emulated mouse events; only the original screen
		# gesture may issue a board command, after release and drag rejection.
		if event is InputEventMouseButton and event.device == -1:
			return
		if event is InputEventScreenTouch or event is InputEventScreenDrag:
			_handle_mobile_screen(event)
			return
	if combat_cinematic != null and combat_cinematic.is_active():
		if event is InputEventKey and not event.echo:
			if event.keycode in [KEY_ENTER, KEY_SPACE]:
				combat_cinematic.set_fast_forward(event.pressed)
				get_viewport().set_input_as_handled()
				return
			if event.pressed and event.keycode == KEY_ESCAPE:
				combat_cinematic.skip_exchange()
				get_viewport().set_input_as_handled()
				return
		if event is InputEventJoypadButton:
			if controls.matches("confirm", event.button_index):
				combat_cinematic.set_fast_forward(event.pressed)
				get_viewport().set_input_as_handled()
				return
			if event.pressed and controls.matches("cancel", event.button_index):
				combat_cinematic.skip_exchange()
				get_viewport().set_input_as_handled()
				return
		if event is InputEventMouseButton and event.pressed:
			combat_cinematic.skip_exchange()
			get_viewport().set_input_as_handled()
			return
		return
	if _management_visible():
		var shop_player: int = (int(device_to_seat.get(event.device, -1)) + 1) if event is InputEventJoypadButton else (
			int(campaign_manager.shop.active_player) if campaign_manager.shop.visible and not campaign_manager.shop.split else (maxi(0, keyboard_seat) + 1)
		)
		if campaign_manager.handle_input(event, controls, shop_player):
			get_viewport().set_input_as_handled()
		return
	if not OS.has_feature("android") and not _dialogue_visible() and board != null:
		if event is InputEventMouseButton and event.pressed and event.button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
			if board.has_method("zoom_view"):
				board.zoom_view(1.12 if event.button_index == MOUSE_BUTTON_WHEEL_UP else 1.0 / 1.12)
				get_viewport().set_input_as_handled()
				return
		if event is InputEventMouseButton and event.button_index in [MOUSE_BUTTON_MIDDLE, MOUSE_BUTTON_RIGHT]:
			if event.pressed:
				desktop_pan_dragging = true
				desktop_pan_last = event.position
				desktop_pan_moved = false
			else:
				var was_right: bool = event.button_index == MOUSE_BUTTON_RIGHT
				var had_drag := desktop_pan_moved
				desktop_pan_dragging = false
				desktop_pan_moved = false
				if was_right and not had_drag:
					var cancel_seat := _ensure_keyboard_seat()
					if cancel_seat >= 0:
						if scouting: _toggle_scout(cancel_seat)
						elif bool(action_popups[cancel_seat].get("open", false)): _cancel(cancel_seat)
						elif selected_units[cancel_seat] != 0: _cancel(cancel_seat)
						elif pinned_threat != 0: pinned_threat = 0
					get_viewport().set_input_as_handled()
					return
			get_viewport().set_input_as_handled()
			return
		if event is InputEventMouseMotion and desktop_pan_dragging:
			var delta_pan: Vector2 = event.position - desktop_pan_last
			desktop_pan_last = event.position
			if delta_pan.length_squared() > 9.0:
				desktop_pan_moved = true
			if desktop_pan_moved and board.has_method("pan_view"):
				board.pan_view(delta_pan)
			get_viewport().set_input_as_handled()
			return
	if event is InputEventMouseMotion and not OS.has_feature("android") and not _dialogue_visible():
		var seat := keyboard_seat if keyboard_seat >= 0 else (0 if player_count == 1 and not seats.is_empty() else -1)
		if board != null and seat >= 0 and seat < seats.size() and not action_popups[seat].get("open", false):
			var cell := _pointer_cell(event.position, seat)
			if cell.x >= 0 and cell != Vector2i(seats[seat].cursor):
				hud_seat = seat
				seats[seat].cursor = cell
				if board.has_method("set_seats_without_focus"):
					board.set_seats_without_focus(seats)
				else:
					board.set_seats(seats)
				if selected_units[seat] != 0:
					if action_modes[seat] in ["ability", "attack", "talk"]:
						_refresh_selected_panel(seat)
					else:
						_update_move_route(seat)
				elif scouting:
					_scout_cell(seat)
				else:
					var hovered := _visible_unit_at(cell)
					if not hovered.is_empty():
						_show_unit(hovered, seat)
					else:
						_scout_cell(seat)
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		if _dialogue_visible():
			_advance_dialogue()
		else:
			var seat := _ensure_keyboard_seat()
			for panel: PanelContainer in action_popup_panels:
				if panel.is_visible_in_tree() and panel.get_global_rect().has_point(event.position):
					return # The popup receives the click through Godot's GUI.
			if seat >= 0 and action_popups[seat].get("open", false):
				_close_action_popup(seat)
				get_viewport().set_input_as_handled()
				return
			var cell := _pointer_cell(event.position, seat)
			if seat >= 0 and cell.x >= 0:
				var enemy := _visible_enemy(cell)
				var inspect := not enemy.is_empty() and selected_units[seat] == 0 and Vector2i(seats[seat].cursor) != cell
				seats[seat].cursor = cell
				board.set_seats(seats)
				if inspect:
					_show_unit(enemy, seat)
				else:
					_accept_at(seat)
		get_viewport().set_input_as_handled()
		return
	if event is InputEventKey and event.pressed and not event.echo:
		_handle_key(event)
		return
	if event is InputEventJoypadButton and event.pressed:
		_handle_pad_button(event)
		return


func _show_game_language_picker(
	staged: Dictionary, launch_package: PackedByteArray, language_info: Dictionary
) -> void:
	pending_language_launch = {
		"package": launch_package.duplicate(),
		"campaign": campaign_key,
		"players": player_count,
		"draft_preview": bool(staged.get("draft_preview", false)),
		"preview_return_scene": str(staged.get("preview_return_scene", "")),
		"preview_label": str(staged.get("preview_label", "")),
		"save_scope": campaign_save_scope,
	}
	game_language_picker_layer = CanvasLayer.new()
	game_language_picker_layer.layer = 100
	add_child(game_language_picker_layer)

	var shade := ColorRect.new()
	shade.color = Color(0.035, 0.075, 0.125, 0.94)
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	game_language_picker_layer.add_child(shade)

	var panel := PanelContainer.new()
	panel.custom_minimum_size = Vector2(520, 0)
	game_language_picker_layer.add_child(panel)

	var margin := MarginContainer.new()
	margin.add_theme_constant_override("margin_left", 38)
	margin.add_theme_constant_override("margin_right", 38)
	margin.add_theme_constant_override("margin_top", 32)
	margin.add_theme_constant_override("margin_bottom", 32)
	panel.add_child(margin)
	var choices := VBoxContainer.new()
	choices.add_theme_constant_override("separation", 12)
	var language_scroll := ScrollContainer.new()
	language_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	language_scroll.follow_focus = true
	margin.add_child(language_scroll)
	choices.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	language_scroll.add_child(choices)

	var heading := Label.new()
	heading.text = _shell_text("player.language.heading")
	heading.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	heading.add_theme_font_size_override("font_size", 28)
	choices.add_child(heading)
	var explanation := Label.new()
	explanation.text = _shell_text("player.language.explanation")
	explanation.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	choices.add_child(explanation)
	if OS.has_feature("android"):
		heading.add_theme_font_size_override("font_size", roundi(20 * MobileLayout.units_per_dp(get_viewport())))
		explanation.add_theme_font_size_override("font_size", roundi(16 * MobileLayout.units_per_dp(get_viewport())))
		panel.custom_minimum_size.x = 900

	var source_language := str(language_info.get("source", ""))
	var first_button: Button = null
	for value: Variant in language_info.get("languages", []):
		var language := str(value)
		var button := Button.new()
		button.text = _game_language_name(language)
		if language == source_language:
			button.text += "  /  " + _shell_text("player.language.original")
		button.custom_minimum_size = Vector2(0, maxf(112, 48 * MobileLayout.units_per_dp(get_viewport())) if OS.has_feature("android") else 48)
		if OS.has_feature("android"):
			button.add_theme_font_size_override("font_size", roundi(16 * MobileLayout.units_per_dp(get_viewport())))
		button.pressed.connect(_select_game_language.bind(language))
		choices.add_child(button)
		if first_button == null:
			first_button = button
	if first_button != null:
		first_button.grab_focus.call_deferred()
	var layout := _layout_game_language_picker.bind(panel, choices)
	get_viewport().size_changed.connect(layout)
	choices.minimum_size_changed.connect(layout, CONNECT_DEFERRED)
	layout.call_deferred()


func _layout_game_language_picker(panel: PanelContainer, choices: VBoxContainer) -> void:
	if not is_inside_tree() or not is_instance_valid(panel) or not panel.is_inside_tree():
		return
	var safe := MobileLayout.current_rect(get_viewport())
	panel.grow_horizontal = Control.GROW_DIRECTION_END
	panel.grow_vertical = Control.GROW_DIRECTION_END
	panel.set_anchors_preset(Control.PRESET_TOP_LEFT)
	panel.custom_minimum_size.x = minf(900 if OS.has_feature("android") else 520, safe.size.x - 48)
	panel.size = Vector2(panel.custom_minimum_size.x,
		minf(choices.get_combined_minimum_size().y + 64, safe.size.y - 48))
	panel.position = safe.get_center() - panel.size * 0.5


func _game_language_name(language: String) -> String:
	for available: Dictionary in Localization.available_languages():
		if str(available.get("code", "")) == language:
			return "%s  (%s)" % [str(available.get("native_name", language)), language]
	return language


func _select_game_language(language: String) -> void:
	if pending_language_launch.is_empty():
		return
	LaunchContext.stage_package(
		pending_language_launch.package,
		str(pending_language_launch.campaign),
		bool(pending_language_launch.draft_preview),
		int(pending_language_launch.players),
		str(pending_language_launch.preview_return_scene),
		str(pending_language_launch.preview_label),
		language,
		str(pending_language_launch.get("save_scope", ""))
	)
	get_tree().reload_current_scene()


func _select_matching_interface_language(language: String, persist := false) -> void:
	# Grandleon's shell currently ships English, Spanish, and Brazilian
	# Portuguese. An authored language outside that set still changes all game
	# copy, while the shell predictably falls back to English.
	Localization.select_language(language, persist)


func _shell_text(message_id: String) -> String:
	return Localization.text(message_id)


func _parse_arguments() -> void:
	for argument: String in OS.get_cmdline_user_args():
		if argument.begins_with("--package="):
			package_path = argument.trim_prefix("--package=")
		elif argument.begins_with("--campaign="):
			campaign_key = argument.trim_prefix("--campaign=")
		elif argument == "--player-only":
			creator_enabled = false
		elif argument.begins_with("--graphics="):
			graphics_profile = argument.trim_prefix("--graphics=")
			graphics_argument_explicit = true
		elif argument.begins_with("--graphics-pack="):
			graphics_pack_path = argument.trim_prefix("--graphics-pack=")
		elif argument.begins_with("--controls="):
			controls_path = argument.trim_prefix("--controls=")
		elif argument.begins_with("--players="):
			player_count = clampi(int(argument.trim_prefix("--players=")), 1, 2)
		elif argument.begins_with("--game-language="):
			game_language = argument.trim_prefix("--game-language=")
		elif argument == "--battle-closeups":
			_set_battle_closeups_argument("on")
		elif argument == "--no-battle-closeups":
			_set_battle_closeups_argument("off")
		elif argument == "--battle-history-trial":
			battle_history = BattleHistory.new()
		elif argument.begins_with("--battle-closeups="):
			_set_battle_closeups_argument(
				argument.trim_prefix("--battle-closeups=")
			)
		elif argument == "--fullscreen":
			DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN)
		elif argument.begins_with("--screenshot="):
			screenshot_path = argument.trim_prefix("--screenshot=")
			screenshot_frames = 20
		elif argument.begins_with("--screenshot-frames="):
			screenshot_frames = int(argument.trim_prefix("--screenshot-frames="))
		elif argument == "--smoke-auto":
			smoke_auto = true
		elif argument == "--coop-smoke":
			coop_smoke = true
		elif argument == "--demo-reel":
			demo_reel = true
		elif argument == "--movement-reel":
			demo_reel = true
			demo_reel_movement_only = true
		elif argument == "--menu-preview":
			menu_preview = true
		elif argument.begins_with("--menu-preview-page="):
			menu_preview = true
			menu_preview_page = argument.trim_prefix("--menu-preview-page=")
		elif argument == "--board-preview":
			board_preview = true
		elif argument == "--graphics-cycle-smoke":
			graphics_cycle_smoke = true
		elif argument == "--controls-smoke":
			controls_smoke = true
		elif argument.begins_with("--presentation-settings-smoke="):
			presentation_settings_smoke = argument.trim_prefix(
				"--presentation-settings-smoke="
			)
		elif argument == "--frame-timing-smoke":
			frame_timing_smoke = true
		elif argument == "--no-progress":
			campaign_progress_enabled = false
		elif argument == "--campaign-persistence-smoke":
			campaign_persistence_smoke = true
		elif argument == "--campaign-management-smoke":
			campaign_management_smoke = true
		elif argument == "--campaign-management-preview":
			campaign_management_preview = true
		elif argument == "--fixed-formation-smoke":
			fixed_formation_smoke = true
		elif argument == "--combat-cinematic-smoke":
			combat_cinematic_smoke = true
			demo_reel = true
		elif argument == "--combat-cinematic-preview":
			combat_cinematic_preview = true
			demo_reel = true
		elif argument == "--included-campaign-smoke":
			included_campaign_smoke = true


func _set_battle_closeups_argument(value: String) -> void:
	var normalized := value.strip_edges().to_lower()
	if normalized in ["on", "true", "1"]:
		battle_closeups_enabled = true
		battle_closeups_argument_explicit = true
	elif normalized in ["off", "false", "0"]:
		battle_closeups_enabled = false
		battle_closeups_argument_explicit = true


func _apply_battle_closeup_precedence(
	stored_settings: Dictionary, authored_default: bool
) -> void:
	battle_closeups_local_override = bool(stored_settings.get(
		"battle_closeups_set", stored_settings.has("battle_closeups")
	))
	persistent_battle_closeups_enabled = bool(
		stored_settings.get("battle_closeups", authored_default)
	)
	if battle_closeups_argument_explicit:
		return
	battle_closeups_enabled = (
		persistent_battle_closeups_enabled
		if battle_closeups_local_override
		else authored_default
	)


func _resolve_campaign_save_root() -> String:
	if not campaign_progress_enabled:
		return ""
	if not campaign_persistence_smoke and (
		controls_smoke
		or frame_timing_smoke
		or smoke_auto
		or coop_smoke
		or demo_reel
		or board_preview
		or graphics_cycle_smoke
		or (
			not screenshot_path.is_empty()
			and not menu_preview
			and not campaign_management_preview
		)
	):
		return ""
	return _scoped_campaign_save_root(ProjectSettings.globalize_path("user://campaigns"), campaign_save_scope)


static func _scoped_campaign_save_root(root: String, scope: String) -> String:
	# The scope is one directory, never a path supplied by a downloaded catalogue.
	if not scope.is_empty():
		root = root.path_join("downloaded").path_join(scope.sha256_text())
	return root


func _use_presentation_settings() -> bool:
	if not presentation_settings_smoke.is_empty():
		return true
	return not (
		controls_smoke
		or frame_timing_smoke
		or smoke_auto
		or coop_smoke
		or demo_reel
		or menu_preview
		or board_preview
		or graphics_cycle_smoke
		or combat_cinematic_smoke
		or not screenshot_path.is_empty()
	)


func _run_presentation_settings_smoke() -> void:
	var expected_profile := (
		"pixel" if presentation_settings_smoke == "cli" else "voxel-sprites"
	)
	var valid := (
		graphics_profile == expected_profile
		and not camera_impulse_enabled
		and is_equal_approx(text_scale, 1.15)
		and is_equal_approx(effects_level, 0.45)
		and stick_mode == "extra_firm"
		and battle_closeups_enabled == (presentation_settings_smoke == "cli")
		and cinematic_motion == "reduced"
		and show_fps_enabled
		and is_equal_approx(PCNavigation.press_threshold(), 0.88)
		and PCAudio.level_name() == "LOW"
	)
	if not valid:
		push_error(
			"presentation settings did not load with the expected argument precedence"
		)
		get_tree().quit(2)
		return
	if presentation_settings_smoke == "cli":
		_set_camera_impulse_enabled(true)
		var saved: Dictionary = presentation_settings.load_settings(
			PUBLIC_GRAPHICS_PROFILES
		)
		valid = (
			String(saved.get("graphics_profile", "")) == "voxel-sprites"
			and bool(saved.get("camera_impulse", false))
			and is_equal_approx(float(saved.get("text_scale", 0.0)), 1.15)
			and is_equal_approx(float(saved.get("effects_level", -1.0)), 0.45)
			and String(saved.get("stick_mode", "")) == "extra_firm"
			and not bool(saved.get("battle_closeups", true))
			and String(saved.get("cinematic_motion", "")) == "reduced"
			and bool(saved.get("show_fps", false))
		)
		if not valid:
			push_error("a launch override replaced the stored graphics choice")
			get_tree().quit(2)
			return
	print("presentation settings %s integration smoke passed" % presentation_settings_smoke)
	get_tree().quit()


func _run_controls_smoke() -> void:
	var checks := {
		"confirm": controls.binding("confirm") == "x",
		"cancel": controls.binding("cancel") == "y",
		"next action": controls.binding("next_action") == "b",
		"end turn": controls.binding("end_turn") == "a",
		"menu": controls.binding("menu") == "start",
		"optional control": controls.button("previous_unit") < 0,
		"stick press": is_equal_approx(controls.stick_press_threshold(), 0.90),
		"stick release": is_equal_approx(controls.stick_release_threshold(), 0.20),
		"active stick press": is_equal_approx(PCNavigation.press_threshold(), 0.90),
		"profile warning": controls.warning().is_empty(),
		"play help": help_label.text.contains("[b]1[/b][/color]  SELECT"),
		"battle HUD omits menu": not help_label.text.contains("SESSION MENU"),
		"resume label": session_menu_resume.text == "RESUME",
		"save label": session_menu_save_load.text == "SAVE / LOAD",
		"audio label": session_menu_audio_label.text == "SOUND EFFECTS  /  100%",
		"close-up label": session_menu_closeups.text == "BATTLE CLOSE-UPS  /  ON",
		"motion setting is absent": session_menu_cinematic_motion == null,
		"FPS label defaults off": session_menu_fps.text == "SHOW FPS  /  OFF",
		"FPS overlay defaults hidden": not fps_overlay.visible,
		"stick label": session_menu_stick.text == "STICK INPUT  /  DELIBERATE",
		"filtered stick UI": PCNavigation.raw_stick_ui_event_count() == 0,
		"exit label": session_menu_quit.text == "EXIT GAME",
		"select hint": session_menu_hint.text.contains("1 / ENTER  SELECT"),
		"back hint": session_menu_hint.text.contains("2 / ESC  RESUME"),
		"dialogue hint": dialogue_hint.text.contains("1 / ENTER"),
		"company hints": campaign_manager.control_hints_match("1", "2", "MENU"),
		"fixed formation skips company": not _company_has_management_options({}),
		"deployment keeps company": _company_has_management_options({
			"has_deployment_options": true,
		}),
		"stage picker keeps company": _company_has_management_options({
			"stages": [{"name": "Stage"}],
		}),
	}
	var failed: Array[String] = []
	for check: String in checks:
		if not bool(checks[check]):
			failed.append(check)
	_show_save_page()
	if session_menu_page != "saves" or session_menu_checkpoint_buttons.size() != 3:
		failed.append("save page")
	_select_checkpoint_slot(1)
	if (
		session_menu_page != "slot"
		or not session_menu_checkpoint_save.disabled
		or not session_menu_checkpoint_load.disabled
	):
		failed.append("empty checkpoint actions")
	_show_settings_page()
	if session_menu_page != "settings" or not session_menu_audio.visible:
		failed.append("settings page")
	session_menu_layer.visible = true
	var quality_selector := session_menu_settings.get_child(0) as OptionButton
	quality_selector.grab_focus()
	_activate_session_menu_focus()
	if not quality_selector.get_popup().visible:
		failed.append("keyboard/controller opens graphics choices")
	var popup_back := InputEventKey.new()
	popup_back.pressed = true
	popup_back.keycode = KEY_ESCAPE
	_handle_session_menu_input(popup_back)
	if session_menu_page != "settings":
		failed.append("graphics popup owns its Back input")
	quality_selector.get_popup().hide()
	session_menu_layer.visible = false
	session_menu_closeups.pressed.emit()
	if battle_closeups_enabled or session_menu_closeups.text != "BATTLE CLOSE-UPS  /  OFF":
		failed.append("battle close-up setting")
	session_menu_closeups.pressed.emit()
	_toggle_cinematic_motion()
	if (
		cinematic_motion != "reduced"
		or session_menu_cinematic_motion != null
	):
		failed.append("reduced cinematic motion setting")
	_toggle_cinematic_motion()
	session_menu_stick.pressed.emit()
	if (
		stick_mode != "extra_firm"
		or not is_equal_approx(PCNavigation.press_threshold(), 0.95)
		or session_menu_stick.text != "STICK INPUT  /  EXTRA FIRM"
	):
		failed.append("extra-firm stick setting")
	session_menu_stick.pressed.emit()
	if (
		stick_mode != "deliberate"
		or not is_equal_approx(PCNavigation.press_threshold(), 0.90)
	):
		failed.append("deliberate stick setting")
	session_menu_fps.pressed.emit()
	if (
		not show_fps_enabled
		or session_menu_fps.text != "SHOW FPS  /  ON"
		or not fps_overlay.visible
	):
		failed.append("FPS display setting")
	session_menu_fps.pressed.emit()
	if show_fps_enabled or fps_overlay.visible:
		failed.append("FPS display turns off")
	_show_root_page()
	final_outcome = "second_side_won"
	campaign_complete = true
	_maybe_show_campaign_result()
	if (
		not _session_menu_visible()
		or session_menu_title.text != "COMPANY DEFEATED"
		or session_menu_resume.visible
		or session_menu_settings_button.visible
		or session_menu_save_load.text != "LOAD / NEW CAMPAIGN"
	):
		failed.append("campaign result screen")
	_session_menu_back()
	if not _session_menu_visible():
		failed.append("campaign result cannot return to battle")
	campaign_complete = false
	final_outcome = "ongoing"
	session_menu_layer.visible = false
	_show_root_page()
	snapshot = {
		"active_side": "first",
		"deploying": false,
		"units": [{"id": 11, "has_acted": false}],
	}
	selected_units[0] = 11
	action_modes[0] = "attack"
	_update_context_help(0)
	if (
		not help_label.text.contains("1[/b][/color]  ATTACK")
		or not help_label.text.contains("3[/b]  ACTION")
		or not help_label.text.contains("4[/b]  FINISH")
	):
		failed.append("action context")
	selected_units[0] = 0
	_update_context_help(0)
	if not help_label.text.contains("4[/b]  FINISH"):
		failed.append("team finish context")
	selected_units[0] = 11
	pending_requests[1] = {"unit_id": 11, "seat": 0, "kind": "move"}
	_update_context_help(0)
	if not help_label.text.contains("MOVING"):
		failed.append("simultaneous context")
	pending_requests.clear()
	selected_units = [0, 0]
	action_modes = ["move", "move"]
	snapshot = {
		"width": 4,
		"height": 3,
		"active_side": "first",
		"deploying": false,
		"units": [],
	}
	seats = [
		{"active": true, "device": 41, "cursor": Vector2i(1, 1)},
		{"active": false, "device": -1, "cursor": Vector2i.ZERO},
	]
	device_to_seat = {41: 0}
	board.set_seats(seats)
	# A menu candidate covering the acting unit and cursor must lose to an
	# unobstructed candidate, even when the latter is farther from the actor.
	snapshot.units = [{
		"id": 11, "x": 1, "y": 1, "on_board": true,
		"side": "first", "player": 1, "has_acted": false,
	}]
	var protected_anchor: Vector2 = board.screen_position_for_cell(Vector2i(1, 1))
	var clear_candidate := Vector2(1580, 780)
	var placed := _best_overlay_position(
		Vector2(200, 150),
		[protected_anchor - Vector2(100, 75), clear_candidate],
		protected_anchor, 0, unit_panel
	)
	if not placed.is_equal_approx(clear_candidate):
		failed.append("action popup avoids the acting unit")
	_on_stick_direction(41, Vector2i.RIGHT)
	if Vector2i(seats[0].cursor) != Vector2i(2, 1):
		failed.append("filtered stick reaches gameplay cursor")
	dialogue_layer.visible = true
	_update_context_help(0)
	if help_panel.visible:
		failed.append("dialogue hides battle controls")
	dialogue_layer.visible = false
	_update_context_help(0)
	if not help_panel.visible:
		failed.append("battle controls return after dialogue")
	snapshot = {}
	seats = []
	device_to_seat.clear()
	if not failed.is_empty():
		push_error("control profile did not propagate: " + ", ".join(failed))
		PCAudio.request_quit(2)
		return
	print("control profile integration smoke passed")
	PCAudio.request_quit()


func _run_frame_timing_smoke() -> void:
	frame_timing.reset()
	for unused in 120:
		frame_timing.sample(1.0 / 60.0)
	_update_session_diagnostics(true)
	var expected := (
		session_menu_diagnostics != null
		and session_menu_diagnostics.text.contains("60 FPS")
		and session_menu_diagnostics.text.contains("P95 16.7 MS")
		and session_menu_diagnostics.text.contains("PEAK 16.7 MS")
		and session_menu_diagnostics.text.contains("WINDOW ")
		and session_menu_diagnostics.text.contains("CANVAS ")
		and session_menu_diagnostics.text.contains("NOT SAVED")
		and not session_menu_diagnostics.text.contains("://")
	)
	if not expected:
		push_error("frame timing did not reach the private session-menu summary")
		PCAudio.request_quit(2)
		return
	print("frame timing integration smoke passed")
	PCAudio.request_quit()


func _run_smoke_auto() -> void:
	if _dialogue_visible():
		_advance_dialogue()
		return
	if snapshot.is_empty() or snapshot.get("deploying", false):
		return
	if String(snapshot.get("active_side", "")) != "first":
		return
	_wait_selected(0)


func _run_campaign_persistence_smoke() -> void:
	if campaign_persistence_resetting:
		return
	if _dialogue_visible():
		_advance_dialogue()
		return
	if snapshot.is_empty():
		return
	if not pending_requests.is_empty():
		return
	if snapshot.get("deploying", false):
		_submit("begin")
		return
	if String(snapshot.get("active_side", "")) != "first":
		return
	var enemies: Array = []
	for candidate: Dictionary in snapshot.get("units", []):
		if candidate.get("on_board", false) and String(candidate.get("side", "")) == "second":
			enemies.append(candidate)
	for unit: Dictionary in snapshot.get("units", []):
		if String(unit.get("side", "")) != "first" or not unit.get("on_board", false):
			continue
		if unit.get("has_acted", false) or _unit_is_pending(int(unit.id)):
			continue
		if enemies.is_empty():
			_submit("wait", int(unit.id))
			return
		var target: Dictionary = enemies[0]
		var attack_tiles: Array = session.query_tiles("attack", int(unit.id), 0)
		var target_cell := Vector2i(int(target.x), int(target.y))
		if _positions_contain(attack_tiles, target_cell):
			_submit("attack", int(unit.id), int(target.id), target_cell)
			return
		var move_tiles: Array = session.query_tiles("move", int(unit.id), 0)
		var best := Vector2i(int(unit.x), int(unit.y))
		var best_distance := absi(best.x - target_cell.x) + absi(best.y - target_cell.y)
		for tile: Dictionary in move_tiles:
			var cell := Vector2i(int(tile.x), int(tile.y))
			var distance := absi(cell.x - target_cell.x) + absi(cell.y - target_cell.y)
			if distance < best_distance:
				best = cell
				best_distance = distance
		if best != Vector2i(int(unit.x), int(unit.y)):
			_submit("move", int(unit.id), 0, best)
		else:
			_submit("wait", int(unit.id))
		return


func _positions_contain(positions: Array, cell: Vector2i) -> bool:
	for value: Dictionary in positions:
		if int(value.x) == cell.x and int(value.y) == cell.y:
			return true
	return false


func _run_coop_smoke() -> void:
	if _dialogue_visible():
		_advance_dialogue()
		return
	if snapshot.is_empty() or snapshot.get("deploying", false):
		return
	if String(snapshot.get("active_side", "")) != "first":
		return
	if coop_smoke_started:
		return
	_activate_automated_coop_seats(false)
	var queued := _queue_two_friendly_moves(true)
	coop_smoke_expected = mini(2, queued)
	coop_smoke_started = queued == 2
	if not coop_smoke_started:
		push_error("co-op smoke could not queue two independent moves")
		get_tree().quit(2)
		return
	print("co-op smoke queued %d tracked moves" % coop_smoke_expected)
	status_label.text = "CO-OP SMOKE / %d MOVES QUEUED" % queued


func _run_demo_reel() -> void:
	var now := Time.get_ticks_msec()
	if _dialogue_visible():
		if demo_reel_movement_only:
			_advance_dialogue()
			return
		if now >= demo_reel_next_msec:
			_advance_dialogue()
			demo_reel_next_msec = now + 700
		return
	if snapshot.is_empty() or snapshot.get("deploying", false):
		return
	if not demo_reel_seats_ready:
		_activate_automated_coop_seats(true)
		demo_reel_seats_ready = true
	if demo_reel_movement_only:
		if demo_reel_movement_started:
			return
		if demo_reel_next_msec == 0:
			# Let the recorder attach after the board replaces the rapidly skipped
			# story. The resulting clip begins on a calm pose, then shows the full
			# acceleration, route, planted contacts and deceleration.
			demo_reel_next_msec = now + 1500
			return
		if now < demo_reel_next_msec:
			return
		var queued := _queue_two_friendly_moves(false)
		if queued != 2:
			push_error("movement reel could not queue two independent moves")
			get_tree().quit(2)
			return
		demo_reel_movement_started = true
		status_label.text = "MOVEMENT / TWO INDEPENDENT ROUTES"
		return
	var round := int(snapshot.get("round", 0))
	if round != demo_reel_round:
		demo_reel_round = round
		demo_reel_phase = 0
		demo_reel_next_msec = now + 700
	if String(snapshot.get("active_side", "")) != "first" or now < demo_reel_next_msec:
		return
	if demo_reel_phase == 0:
		var queued := _queue_two_friendly_actions()
		status_label.text = "DEMO / %d TEAM ACTIONS" % queued
		demo_reel_phase = 1
		demo_reel_next_msec = now + 1400
	elif demo_reel_phase == 1:
		for unit: Dictionary in snapshot.get("units", []):
			if String(unit.get("side", "")) != "first" or not unit.get("on_board", false):
				continue
			if unit.get("has_acted", false) or _unit_is_pending(int(unit.id)):
				continue
			_submit("wait", int(unit.id))
			demo_reel_next_msec = now + 350
			return
		demo_reel_phase = 2
		demo_reel_next_msec = now + 2400


func _activate_automated_coop_seats(place_on_friendly_units: bool) -> void:
	# Automation submits intents directly, so its captures need the same two
	# active visual seats that physical controllers provide without inventing
	# controller input events.
	var friendly_cells: Array[Vector2i] = []
	if place_on_friendly_units:
		for unit: Dictionary in snapshot.get("units", []):
			if (
				String(unit.get("side", "")) != "first"
				or not unit.get("on_board", false)
			):
				continue
			friendly_cells.append(Vector2i(int(unit.x), int(unit.y)))
			if friendly_cells.size() >= 2:
				break
	for seat in mini(2, seats.size()):
		seats[seat].active = true
		if seat != keyboard_seat and int(seats[seat].get("device", -1)) < 0:
			seats[seat].device = 900 + seat
		if seat < friendly_cells.size():
			seats[seat].cursor = friendly_cells[seat]
	board.set_seats(seats)
	_update_controller_label()


func _run_graphics_cycle_smoke() -> void:
	if _dialogue_visible():
		_advance_dialogue()
		return
	if snapshot.is_empty() or battle_terrain.is_empty():
		return
	var now := Time.get_ticks_msec()
	if now < graphics_cycle_smoke_next_msec:
		return
	if graphics_cycle_smoke_index >= DIAGNOSTIC_GRAPHICS_PROFILES.size():
		print("live graphics profile cycle passed")
		get_tree().quit()
		return
	if graphics_cycle_smoke_index == 0 and selected_units[0] == 0:
		_cycle_unit(0, 1)
	_set_camera_impulse_enabled(graphics_cycle_smoke_index >= 2)
	_set_text_scale(1.15 if graphics_cycle_smoke_index >= 2 else 1.0)
	_set_graphics_profile(DIAGNOSTIC_GRAPHICS_PROFILES[graphics_cycle_smoke_index])
	if not _board_matches_current_state() or not _font_sizes_match():
		push_error("live graphics profile did not preserve its display state")
		get_tree().quit(2)
		return
	print("live graphics profile: " + graphics_profile)
	graphics_cycle_smoke_index += 1
	graphics_cycle_smoke_next_msec = now + 450


func _queue_two_friendly_actions() -> int:
	var occupied: Dictionary = {}
	for unit: Dictionary in snapshot.get("units", []):
		if unit.get("on_board", false):
			occupied["%d,%d" % [int(unit.x), int(unit.y)]] = true
	var reserved: Dictionary = {}
	var queued := 0
	for unit: Dictionary in snapshot.get("units", []):
		if String(unit.get("side", "")) != "first" or not unit.get("on_board", false):
			continue
		if unit.get("has_acted", false) or _unit_is_pending(int(unit.id)):
			continue
		var ability_target: Dictionary = {}
		var ability_id := 0
		for candidate_id: Variant in unit.get("abilities", []):
			ability_target = _first_enemy_on_tiles(
				session.query_tiles("ability", int(unit.id), int(candidate_id))
			)
			if not ability_target.is_empty():
				ability_id = int(candidate_id)
				break
		if ability_id != 0:
			_submit(
				"ability", int(unit.id), 0,
				Vector2i(int(ability_target.x), int(ability_target.y)), ability_id
			)
			queued += 1
		else:
			var attack_target := _first_enemy_on_tiles(
				session.query_tiles("attack", int(unit.id), 0)
			)
			if not attack_target.is_empty():
				_submit(
					"attack", int(unit.id), int(attack_target.id),
					Vector2i(int(attack_target.x), int(attack_target.y))
				)
				queued += 1
			elif _queue_friendly_move(unit, occupied, reserved, false, true):
				queued += 1
		if queued >= 2:
			break
	return queued


func _queue_two_friendly_moves(track_smoke_requests: bool) -> int:
	var occupied: Dictionary = {}
	for unit: Dictionary in snapshot.get("units", []):
		if unit.get("on_board", false):
			occupied["%d,%d" % [int(unit.x), int(unit.y)]] = true
	var reserved: Dictionary = {}
	var queued := 0
	for unit: Dictionary in snapshot.get("units", []):
		if String(unit.get("side", "")) != "first" or not unit.get("on_board", false):
			continue
		if _queue_friendly_move(unit, occupied, reserved, track_smoke_requests, false):
			queued += 1
		if queued >= 2:
			break
	return queued


func _queue_friendly_move(
	unit: Dictionary, occupied: Dictionary, reserved: Dictionary,
	track_smoke_request: bool, prefer_enemy: bool
) -> bool:
	var tiles: Array = session.query_tiles("move", int(unit.id), 0)
	var chosen: Dictionary = {}
	var chosen_distance := 1 << 30
	for tile_index in range(tiles.size() - 1, -1, -1):
		var tile: Dictionary = tiles[tile_index]
		var key := "%d,%d" % [int(tile.x), int(tile.y)]
		if occupied.has(key) or reserved.has(key):
			continue
		if not prefer_enemy:
			chosen = tile
			break
		var distance := _distance_to_nearest_enemy(int(tile.x), int(tile.y))
		if distance < chosen_distance:
			chosen = tile
			chosen_distance = distance
	if chosen.is_empty():
		return false
	var chosen_key := "%d,%d" % [int(chosen.x), int(chosen.y)]
	reserved[chosen_key] = true
	var request_id := _submit(
		"move", int(unit.id), 0, Vector2i(int(chosen.x), int(chosen.y))
	)
	if track_smoke_request:
		coop_smoke_requests[request_id] = int(unit.id)
	return true


func _verify_coop_motion(events: Array) -> void:
	for event: Dictionary in events:
		if String(event.get("kind", "")) != "unit_moved":
			continue
		var unit_id := int(event.get("unit_id", 0))
		if unit_id not in coop_smoke_requests.values():
			continue
		var route: Array = event.get("route", [])
		var actor: Dictionary = {}
		for unit: Dictionary in snapshot.get("units", []):
			if int(unit.get("id", 0)) == unit_id:
				actor = unit
				break
		if actor.is_empty() or route.is_empty():
			_fail_coop_motion("accepted move has no routed origin or path")
			return
		var previous := Vector2i(int(actor.x), int(actor.y))
		for cell: Dictionary in route:
			var current := Vector2i(int(cell.get("x", -1)), int(cell.get("y", -1)))
			if absi(current.x - previous.x) + absi(current.y - previous.y) != 1:
				_fail_coop_motion("accepted route contains a non-adjacent step")
				return
			if (
				current.x < 0
				or current.y < 0
				or current.x >= int(snapshot.width)
				or current.y >= int(snapshot.height)
			):
				_fail_coop_motion("accepted route leaves the board")
				return
			previous = current
		var destination := Vector2i(int(event.get("x", -1)), int(event.get("y", -1)))
		if previous != destination:
			_fail_coop_motion("accepted route does not end at its event destination")
			return
		# The portable presentation now recommends ten 60 Hz ticks per cell.
		# Rendering profiles may pace that recommendation separately.
		var portable_duration := floori(float(route.size() * 10 * 1000) / 60.0)
		if int(event.get("duration_msec", 0)) != portable_duration:
			_fail_coop_motion("accepted route duration does not match portable timing")
			return
		coop_smoke_routes += 1
		print(
			"co-op smoke validated route %d/%d (%d cells)" % [
				coop_smoke_routes, coop_smoke_expected, route.size()
			]
		)


func _fail_coop_motion(message: String) -> void:
	push_error("co-op motion smoke failed: " + message)
	get_tree().quit(2)


func _first_enemy_on_tiles(tiles: Array) -> Dictionary:
	var cells: Dictionary = {}
	for tile: Dictionary in tiles:
		cells["%d,%d" % [int(tile.x), int(tile.y)]] = true
	for unit: Dictionary in snapshot.get("units", []):
		if String(unit.get("side", "")) == "first" or not unit.get("on_board", false):
			continue
		if cells.has("%d,%d" % [int(unit.x), int(unit.y)]):
			return unit
	return {}


func _distance_to_nearest_enemy(x: int, y: int) -> int:
	var result := 1 << 30
	for unit: Dictionary in snapshot.get("units", []):
		if String(unit.get("side", "")) == "first" or not unit.get("on_board", false):
			continue
		result = mini(result, absi(int(unit.x) - x) + absi(int(unit.y) - y))
	return result


func _create_board(profile: String) -> void:
	if profile == "pixel":
		board = BoardView.new()
	else:
		board = BoardView3D.new()
	board.set_profile(profile, graphics_profiles.profile(profile))
	add_child(board)
	board.set_camera_impulse_enabled(camera_impulse_enabled)
	if combat_cinematic != null:
		combat_cinematic.set_board_camera_host(board)


func _create_combat_cinematic(profile: Dictionary) -> void:
	if board != null and board.has_method("set_ambient_motion_enabled"):
		board.set_ambient_motion_enabled(cinematic_motion != "reduced")
	var layer := CanvasLayer.new()
	layer.layer = 40
	add_child(layer)
	combat_cinematic = CombatCinematic.new()
	combat_cinematic.combat_sound.connect(_on_combat_sound)
	combat_cinematic.exchange_finished.connect(_settle_combat_board)
	layer.add_child(combat_cinematic)
	combat_cinematic.set_board_camera_host(board)
	combat_cinematic.set_playback_paused(combat_cinematic_smoke)
	combat_cinematic.configure(
		profile, text_scale, cinematic_motion,
		Callable(self, "_ui"), {
			"confirm": controls.label("confirm"),
			"cancel": controls.label("cancel"),
		}
	)


func _on_combat_sound(beat: Dictionary, action: String, content_id: int, impact: bool) -> void:
	PCAudio.present_combat_beat(beat, action, content_id, impact, definitions)


func _configure_combat_cinematic() -> void:
	if board != null and board.has_method("set_ambient_motion_enabled"):
		board.set_ambient_motion_enabled(cinematic_motion != "reduced")
	if conversation_backdrop != null:
		conversation_backdrop.set_motion_enabled(cinematic_motion != "reduced")
	if hidden_item_glints != null:
		hidden_item_glints.set_motion_enabled(cinematic_motion != "reduced")
	if board != null:
		board.battle_speed = _battle_speed_factor()
	if combat_cinematic == null or graphics_profiles == null:
		return
	combat_cinematic.battle_speed = _battle_speed_factor()
	combat_cinematic.configure(
		graphics_profiles.profile(graphics_profile), text_scale,
		cinematic_motion, Callable(self, "_ui"), {
			"confirm": controls.label("confirm"),
			"cancel": controls.label("cancel"),
		}
	)


func _set_graphics_profile(requested: String) -> void:
	var resolved: String = graphics_profiles.resolve(requested)
	persistent_graphics_profile = resolved
	if resolved == graphics_profile and board != null:
		_update_session_labels()
		_persist_presentation_settings()
		return
	var displayed_snapshot := snapshot
	var previous_visibility: RefCounted
	if board != null:
		previous_visibility = board.visual_visibility_state()
		if not combat_board_snapshots.is_empty():
			displayed_snapshot = board.snapshot
		remove_child(board)
		board.queue_free()
	graphics_profile = resolved
	art.configure_profile(graphics_profiles.profile(graphics_profile))
	_create_board(graphics_profile)
	_configure_combat_cinematic()
	if not snapshot.is_empty() and not battle_terrain.is_empty():
		board.configure(
			displayed_snapshot, battle_terrain, battle_theme, battle_surroundings,
			battle_terrain_features, battle_route_identity
		)
		board.set_visual_visibility(battle_visual_visibility, previous_visibility)
	board.set_seats(seats)
	if hidden_item_glints != null:
		_update_hidden_glints()
	for seat in min(2, seats.size()):
		board.set_selected(seat, selected_units[seat], action_modes[seat])
		_update_highlights(seat)
	_update_session_labels()
	_persist_presentation_settings()


func _toggle_camera_impulse() -> void:
	_set_camera_impulse_enabled(not camera_impulse_enabled)


func _set_camera_impulse_enabled(value: bool) -> void:
	camera_impulse_enabled = value
	if board != null:
		board.set_camera_impulse_enabled(camera_impulse_enabled)
	_update_session_labels()
	_persist_presentation_settings()


func _toggle_text_scale() -> void:
	_set_text_scale(1.0 if text_scale > 1.05 else 1.15)


func _set_text_scale(value: float) -> void:
	text_scale = clampf(value, 1.0, 1.20)
	for binding: Dictionary in font_size_bindings:
		var control: Control = binding.control
		if is_instance_valid(control):
			control.add_theme_font_size_override(
				StringName(binding.key), roundi(float(binding.base) * text_scale)
			)
	if campaign_manager != null:
		campaign_manager.set_text_scale(text_scale)
	if player_pack != null and player_pack.has_method("set_text_scale"):
		player_pack.set_text_scale(text_scale)
	if talk_panel != null and talk_panel.has_method("set_text_scale"):
		talk_panel.set_text_scale(text_scale)
	_configure_combat_cinematic()
	_update_session_labels()
	_persist_presentation_settings()


func _schedule_session_audio_persist() -> void:
	if session_menu_audio_save_timer == null or not is_instance_valid(session_menu_audio_save_timer):
		session_menu_audio_save_timer = Timer.new()
		session_menu_audio_save_timer.one_shot = true
		session_menu_audio_save_timer.wait_time = 0.3
		session_menu_audio_save_timer.timeout.connect(_persist_presentation_settings)
		add_child(session_menu_audio_save_timer)
	session_menu_audio_save_timer.start()


func _set_effects_level(value: float) -> void:
	effects_level = value
	PCAudio.set_effects_level(effects_level)
	if _session_menu_visible():
		PCAudio.play_cue("focus")
	_update_session_labels()
	_schedule_session_audio_persist()


func _set_music_level(value: float) -> void:
	music_level = clampf(value, 0.0, 1.0)
	PCAudio.set_music_level(music_level)
	_update_session_labels()
	_schedule_session_audio_persist()


func _toggle_stick_mode() -> void:
	_set_stick_mode("extra_firm" if stick_mode == "deliberate" else "deliberate")


func _set_stick_mode(value: String) -> void:
	stick_mode = value if value in PresentationSettings.STICK_MODES else "deliberate"
	PCNavigation.configure(
		controls.stick_press_threshold(),
		controls.stick_release_threshold(),
		stick_mode,
		controls.button("confirm"),
		controls.button("cancel")
	)
	_update_session_labels()
	_persist_presentation_settings()


func _toggle_battle_closeups() -> void:
	battle_closeups_enabled = not battle_closeups_enabled
	battle_closeups_local_override = true
	persistent_battle_closeups_enabled = battle_closeups_enabled
	if not battle_closeups_enabled:
		if not pending_combat_presentation.is_empty():
			_present_combat_on_board(pending_combat_presentation)
		var had_closeup := not combat_board_snapshots.is_empty()
		_clear_combat_presentation()
		if had_closeup:
			_refresh_board_snapshot()
	_update_session_labels()
	_persist_presentation_settings()


func _toggle_cinematic_motion() -> void:
	cinematic_motion = "reduced" if cinematic_motion == "full" else "full"
	_configure_combat_cinematic()
	_update_session_labels()
	_persist_presentation_settings()


func _toggle_show_fps() -> void:
	show_fps_enabled = not show_fps_enabled
	if fps_overlay != null:
		fps_overlay.visible = show_fps_enabled
	if show_fps_enabled:
		_update_fps_overlay(true)
	_update_session_labels()
	_persist_presentation_settings()


func _cycle_game_language() -> void:
	if session == null or game_languages.size() < 2:
		return
	var at := game_languages.find(game_language)
	var selected := game_languages[wrapi(at + 1, 0, game_languages.size())]
	if not session.set_language(selected):
		_show_toast(session.last_error())
		return
	game_language = selected
	_select_matching_interface_language(game_language)
	_apply_localized_runtime_state(session.localized_state())
	_refresh_queued_dialogue_language()
	_refresh_live_interface_language()
	_persist_presentation_settings()


func _apply_localized_runtime_state(state: Dictionary) -> void:
	talk_conversations = state.get("talk_conversations", talk_conversations)
	var definitions_event: Dictionary = state.get("definitions", {})
	if not definitions_event.is_empty():
		definitions = definitions_event
	var snapshot_event: Dictionary = state.get("snapshot", {})
	if not snapshot_event.is_empty() and snapshot_event.has("snapshot"):
		snapshot = snapshot_event.snapshot
		if battle_history != null:
			battle_history.refresh_names(snapshot.get("units", []))
		_refresh_board_snapshot()
	var campaign_event: Dictionary = state.get("campaign", {})
	if not campaign_event.is_empty():
		current_campaign_name = str(campaign_event.get("campaign_name", current_campaign_name))
	var management_event: Dictionary = state.get("management", {})
	if not management_event.is_empty():
		var company: Dictionary = management_event.get("company", {})
		if not company.is_empty():
			_remember_campaign_stage(company)
			if management_menu_suspended:
				pending_company = company.duplicate(true)
			elif _management_visible():
				campaign_manager.present(company)


func _refresh_queued_dialogue_language() -> void:
	if session == null or dialogue_lines.is_empty():
		return
	var localized_by_id: Dictionary = {}
	for index in dialogue_lines.size():
		var current: Dictionary = dialogue_lines[index]
		var dialogue_id := int(current.get("dialogue_id", 0))
		if dialogue_id == 0:
			continue
		if not localized_by_id.has(dialogue_id):
			localized_by_id[dialogue_id] = session.localized_dialogue(dialogue_id)
		var event: Dictionary = localized_by_id[dialogue_id]
		var lines: Array = event.get("lines", [])
		var line_index := int(current.get("dialogue_line_index", -1))
		if line_index < 0 or line_index >= lines.size():
			continue
		var localized: Dictionary = lines[line_index]
		current["speaker"] = localized.get("speaker", current.get("speaker", ""))
		current["text"] = localized.get("text", current.get("text", ""))
		dialogue_lines[index] = current
	if _dialogue_visible():
		_show_dialogue_line()


func _refresh_live_interface_language() -> void:
	if session_menu_header != null:
		session_menu_header.text = _ui("player.session.header")
	if session_menu_resume != null:
		session_menu_resume.text = _ui("player.session.resume")
	if session_menu_history_button != null:
		session_menu_history_button.text = _ui("player.history.title")
		if session_menu_page == "history":
			session_menu_title.text = _ui("player.history.title")
			battle_history.refresh()
	if session_menu_save_load != null:
		session_menu_save_load.text = _ui("player.session.save_load")
		if LANSession.active() and LANSession.role == "client":
			session_menu_save_load.tooltip_text = _ui("lan.host_saves")
	if session_menu_restart_test != null:
		session_menu_restart_test.text = _ui("player.session.play_again")
	if session_menu_release_seat != null:
		session_menu_release_seat.text = _ui("lan.new_partner")
	if session_menu_language != null and LANSession.active() and LANSession.role == "client":
		session_menu_language.tooltip_text = _ui("lan.host_language")
	for stat_key: String in campaign_statistics_captions:
		var cap: Label = campaign_statistics_captions[stat_key]
		if is_instance_valid(cap):
			cap.text = _ui("player.statistics." + stat_key)
	_update_progress_reset_label()
	if campaign_manager != null and campaign_manager.has_method("refresh_localization"):
		campaign_manager.refresh_localization()
	if session_menu_settings_button != null:
		session_menu_settings_button.text = _ui("player.session.settings")
	if session_menu_projects != null:
		session_menu_projects.text = (
			_ui("player.session.return_editor")
			if not preview_return_scene.is_empty()
			else _ui("player.session.main_menu")
		)
	if session_menu_quit != null:
		session_menu_quit.text = _ui("player.session.exit_game")
	for button: Button in [
		session_menu_saves_back, session_menu_slot_back, session_menu_settings_back
	]:
		if button != null:
			button.text = _ui("player.session.back")
	if session_menu_checkpoint_save != null:
		session_menu_checkpoint_save.text = _ui("player.session.save_here")
	if session_menu_checkpoint_load != null:
		session_menu_checkpoint_load.text = _ui("player.session.load_checkpoint")
	for heading: Label in action_popup_titles:
		heading.text = _ui("player.hud.action")
	for seat in action_popups.size():
		if bool(action_popups[seat].get("open", false)):
			_close_action_popup(seat)
	_update_dialogue_hint()
	_configure_combat_cinematic()
	_update_session_labels()
	_update_status()
	_refresh_selected_panel()
	_update_controller_label()
	if session_menu_layer != null and session_menu_layer.visible:
		_show_session_menu_page(session_menu_page)


func _persist_presentation_settings() -> void:
	if presentation_settings == null or not _use_presentation_settings():
		return
	if not presentation_settings.save_settings(
		persistent_graphics_profile,
		camera_impulse_enabled,
		text_scale,
		PUBLIC_GRAPHICS_PROFILES,
		effects_level,
		stick_mode,
		persistent_battle_closeups_enabled,
		cinematic_motion,
		show_fps_enabled,
		battle_closeups_local_override,
		game_language,
		music_level,
		battle_speed
	):
		_show_toast(_localized_runtime_warning(presentation_settings.warning()))


func _graphics_profile_name() -> String:
	return {
		"pixel": _ui("player.graphics.pixel"),
		"diorama": _ui("player.graphics.diorama"),
		"voxel-sprites": _ui("player.graphics.voxel_sprites"),
		"voxel": _ui("player.graphics.voxel"),
	}.get(graphics_profile, _ui("player.graphics.pc"))


func _update_session_labels() -> void:
	var name := _graphics_profile_name()
	if title_label != null:
		title_label.text = (
			current_stage_name.to_upper()
			if not current_stage_name.is_empty()
			else current_campaign_name.to_upper()
			if not current_campaign_name.is_empty()
			else name
		)
	if session_menu_camera != null:
		session_menu_camera.text = _ui("player.settings.camera_impulse", {
			"value": _state_text("on" if camera_impulse_enabled else "off"),
		})
	if session_menu_text != null:
		session_menu_text.text = _ui("player.settings.text_size", {
			"value": _state_text("large" if text_scale > 1.05 else "normal"),
		})
	if session_menu_stick != null:
		session_menu_stick.text = _ui("player.settings.stick_input", {
			"value": _state_text("extra_firm" if stick_mode == "extra_firm" else "deliberate"),
		})
	if session_menu_audio != null:
		session_menu_audio_label.text = _ui("player.settings.sound_effects", {
			"value": "%d%%" % roundi(effects_level * 100.0),
		})
		session_menu_audio.set_value_no_signal(effects_level)
	if session_menu_music != null:
		session_menu_music_label.text = _ui("player.settings.music", {
			"value": "%d%%" % roundi(music_level * 100.0),
		})
		session_menu_music.set_value_no_signal(music_level)
	if session_menu_closeups != null:
		session_menu_closeups.text = _ui("player.settings.battle_closeups", {
			"value": _state_text("on" if battle_closeups_enabled else "off"),
		})
	if session_menu_cinematic_motion != null:
		session_menu_cinematic_motion.text = _ui("player.settings.cinematic_motion", {
			"value": _state_text("reduced" if cinematic_motion == "reduced" else "full"),
		})
	if session_menu_fps != null:
		session_menu_fps.text = _ui("player.settings.show_fps", {
			"value": _state_text("on" if show_fps_enabled else "off"),
		})
	if session_menu_haptics != null:
		session_menu_haptics.text = "%s: %s" % [
			_ui("player.settings.haptics"),
			_state_text("on" if RenderQuality.haptics else "off"),
		]
	if session_menu_language != null:
		session_menu_language.visible = game_languages.size() > 1
		session_menu_language.text = _ui("player.settings.game_language", {
			"value": _game_language_name(game_language),
		})


func _board_matches_current_state() -> bool:
	if board == null:
		return false
	if board.get("snapshot") != snapshot or board.get("terrain") != battle_terrain:
		return false
	if board.get("terrain_features") != battle_terrain_features:
		return false
	if board.get("surroundings") != battle_surroundings:
		return false
	if board.get("seats") != seats or board.get("selected_units") != selected_units:
		return false
	if bool(board.get("camera_impulse_enabled")) != camera_impulse_enabled:
		return false
	return true


func _font_sizes_match() -> bool:
	for binding: Dictionary in font_size_bindings:
		var control: Control = binding.control
		var expected := roundi(float(binding.base) * text_scale)
		if not is_instance_valid(control):
			return false
		if control.get_theme_font_size(StringName(binding.key)) != expected:
			return false
	return true


func _create_background() -> void:
	var background := ColorRect.new()
	background.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	background.mouse_filter = Control.MOUSE_FILTER_IGNORE
	background.z_index = -100
	var shader := Shader.new()
	shader.code = FileAccess.get_file_as_string("res://shaders/pc_backdrop.gdshader")
	var material := ShaderMaterial.new()
	material.shader = shader
	background.material = material
	var layer := CanvasLayer.new()
	layer.layer = -10
	add_child(layer)
	layer.add_child(background)


func _create_interface() -> void:
	var layer := CanvasLayer.new()
	layer.layer = 20
	add_child(layer)
	hidden_item_glints = HiddenItemGlints.new()
	hidden_item_glints.mouse_filter = Control.MOUSE_FILTER_IGNORE
	hidden_item_glints.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	hidden_item_glints.set_motion_enabled(cinematic_motion != "reduced")
	hidden_item_glints.set_cells([])
	layer.add_child(hidden_item_glints)
	board_outcomes = BoardOutcomes.new()
	board_outcomes.mouse_filter = Control.MOUSE_FILTER_IGNORE
	board_outcomes.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	layer.add_child(board_outcomes)

	var top := PanelContainer.new()
	mobile_top_panel = top
	top.position = Vector2(18, 16)
	top.size = Vector2(1884, 44)
	top.add_theme_stylebox_override("panel", _panel(Color(0.018, 0.035, 0.055, 0.82), 12, Color(0.20, 0.62, 0.78, 0.25), 9))
	layer.add_child(top)
	var top_row := HBoxContainer.new()
	top_row.add_theme_constant_override("separation", 18)
	top.add_child(top_row)
	title_label = _label("PC", 19, Color("e9f7ff"))
	title_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	if OS.has_feature("android"):
		title_label.clip_text = true
		title_label.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	top_row.add_child(title_label)
	objective_label = _label("", 15, Color("ffdb83"))
	objective_label.clip_text = true
	objective_label.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	objective_label.custom_minimum_size.x = 0
	objective_label.hide()
	top_row.add_child(objective_label)
	initiative_label = _label("", 15, Color("e9f7ff"))
	initiative_label.clip_text = true
	initiative_label.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	initiative_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	initiative_label.custom_minimum_size.x = 440
	initiative_label.hide()
	initiative_bar = HBoxContainer.new()
	initiative_bar.hide()
	top_row.add_child(initiative_bar)
	initiative_bar.add_child(initiative_label)
	initiative_label.set_as_top_level(true)
	initiative_label.modulate.a = 0
	initiative_label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	turn_label = _label(_ui("player.status.loading_campaign"), 17, Color("69d9ff"))
	if OS.has_feature("android"):
		turn_label.mouse_filter = Control.MOUSE_FILTER_STOP
		turn_label.gui_input.connect(_on_turn_chip_input)
	top_row.add_child(turn_label)
	ready_button = Button.new()
	ready_button.hide()
	ready_button.focus_mode = Control.FOCUS_NONE
	ready_button.pressed.connect(func(): _cycle_unit(hud_seat, 1))
	top_row.add_child(ready_button)
	danger_button = Button.new()
	danger_button.toggle_mode = true
	danger_button.focus_mode = Control.FOCUS_NONE
	danger_button.pressed.connect(_toggle_all_threats)
	danger_button.hide()
	top_row.add_child(danger_button)
	speed_button = Button.new()
	speed_button.text = "%dx" % battle_speed
	speed_button.focus_mode = Control.FOCUS_NONE
	_bind_font_size(speed_button, "font_size", 16)
	speed_button.pressed.connect(_cycle_battle_speed)
	top_row.add_child(speed_button)
	compass_label = _label("", 17, Color("ffdd8a"))
	compass_label.hide()
	top_row.add_child(compass_label)
	scout_button = Button.new()
	scout_button.focus_mode = Control.FOCUS_NONE
	_bind_font_size(scout_button, "font_size", 16)
	scout_button.pressed.connect(_toggle_scout.bind(-1))
	scout_button.hide()
	top_row.add_child(scout_button)
	status_label = _label(_ui("player.hud.starting"), 16, Color("9db6c5"))
	# Kept as the internal status sink for loading and automation, but routine
	# play communicates state through the compact turn chip and transient toast.
	status_label.visible = false
	top_row.add_child(status_label)

	# Unit information is contextual. It floats over the lower-left corner only
	# while a character is under the cursor or selected, leaving the rest of the
	# screen to the board.
	unit_panel = PanelContainer.new()
	unit_panel.position = Vector2(24, 936)
	unit_panel.size = Vector2(560, 192) if OS.has_feature("android") else Vector2(350, 104)
	unit_panel.visible = false
	unit_panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
	if OS.has_feature("android"):
		unit_panel.mouse_filter = Control.MOUSE_FILTER_STOP
		unit_panel.gui_input.connect(_on_unit_panel_input)
	unit_panel.add_theme_stylebox_override(
		"panel", _panel(Color(0.018, 0.032, 0.052, 0.91), 13, Color(0.22, 0.60, 0.76, 0.36), 12)
	)
	layer.add_child(unit_panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 3)
	unit_panel.add_child(column)
	var identity := HBoxContainer.new()
	identity.add_theme_constant_override("separation", 10)
	column.add_child(identity)
	unit_portrait = TextureRect.new()
	unit_portrait.custom_minimum_size = Vector2(52, 52)
	unit_portrait.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	unit_portrait.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	unit_portrait.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
	unit_portrait.mouse_filter = Control.MOUSE_FILTER_IGNORE
	unit_portrait.hide()
	identity.add_child(unit_portrait)
	unit_role_icon = TextureRect.new()
	unit_role_icon.custom_minimum_size = Vector2(26, 26)
	unit_role_icon.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	unit_role_icon.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	unit_role_icon.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
	unit_role_icon.mouse_filter = Control.MOUSE_FILTER_IGNORE
	unit_role_icon.hide()
	identity.add_child(unit_role_icon)
	unit_name = _label("", 19, Color("f2f7f9"))
	unit_name.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	unit_name.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	identity.add_child(unit_name)
	unit_stats = RichTextLabel.new()
	unit_stats.bbcode_enabled = true
	unit_stats.fit_content = true
	if OS.has_feature("android"):
		unit_stats.mouse_filter = Control.MOUSE_FILTER_IGNORE
	unit_stats.custom_minimum_size = Vector2(318, 38)
	_bind_font_size(unit_stats, "normal_font_size", 14)
	unit_stats.add_theme_color_override("default_color", Color("b9cbd5"))
	column.add_child(unit_stats)
	inspect_button = Button.new()
	inspect_button.focus_mode = Control.FOCUS_NONE
	inspect_button.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	inspect_button.pressed.connect(_toggle_inspect)
	inspect_button.hide()
	column.add_child(inspect_button)
	threat_button = Button.new()
	threat_button.focus_mode = Control.FOCUS_NONE
	threat_button.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	threat_button.hide()
	_bind_font_size(threat_button, "font_size", 14)
	threat_button.pressed.connect(_toggle_threat.bind(-1))
	column.add_child(threat_button)

	# Kept as a diagnostic source for controller changes, but not permanently
	# drawn beside the board. Connection changes already surface as toasts.
	controller_label = RichTextLabel.new()
	controller_label.bbcode_enabled = true
	controller_label.visible = false
	_bind_font_size(controller_label, "normal_font_size", 15)
	layer.add_child(controller_label)

	# Controls are a short action strip, not a manual pinned to the screen.
	help_panel = PanelContainer.new()
	help_panel.position = Vector2(560, 1022)
	help_panel.size = Vector2(800, 42)
	help_panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
	help_panel.add_theme_stylebox_override(
		"panel", _panel(Color(0.018, 0.032, 0.052, 0.86), 11, Color(0.22, 0.60, 0.76, 0.28), 8)
	)
	layer.add_child(help_panel)
	help_label = RichTextLabel.new()
	help_label.bbcode_enabled = true
	help_label.fit_content = false
	help_label.custom_minimum_size = Vector2(776, 24)
	_bind_font_size(help_label, "normal_font_size", 14)
	help_label.add_theme_color_override("default_color", Color("a9bdc9"))
	help_label.text = _help_text()
	help_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	help_panel.add_child(help_label)

	toast_label = _label("", 18, Color.WHITE)
	toast_label.position = Vector2(620, 70)
	toast_label.size = Vector2(680, 46)
	toast_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	toast_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	toast_label.add_theme_stylebox_override("normal", _panel(Color(0.08, 0.02, 0.03, 0.94), 12, Color(1.0, 0.30, 0.38, 0.6)))
	toast_label.modulate.a = 0.0
	layer.add_child(toast_label)
	fps_overlay = _label("FPS --", 18, Color("dcebf0"))
	fps_overlay.position = Vector2(1744, 68)
	fps_overlay.size = Vector2(150, 42)
	fps_overlay.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	fps_overlay.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	fps_overlay.mouse_filter = Control.MOUSE_FILTER_IGNORE
	fps_overlay.add_theme_stylebox_override(
		"normal", _panel(
			Color(0.012, 0.027, 0.043, 0.90), 10,
			Color(0.30, 0.76, 0.92, 0.46), 8
		)
	)
	fps_overlay.visible = show_fps_enabled
	layer.add_child(fps_overlay)

	_create_action_popups(layer)
	_create_dialogue(layer)
	_create_session_menu(layer)
	_create_retry_panel(layer)
	_create_campaign_manager(layer)
	objective_overlay = ObjectiveOverlay.new()
	objective_overlay.player = self
	layer.add_child(objective_overlay)
	layer.move_child(objective_overlay, 0)
	ground_loot_overlay = GroundLootOverlay.new()
	ground_loot_overlay.player = self
	layer.add_child(ground_loot_overlay)
	layer.move_child(ground_loot_overlay, 0)
	collection_button = Button.new()
	collection_button.focus_mode = Control.FOCUS_NONE
	collection_button.pressed.connect(_finish_collection)
	collection_button.hide()
	layer.add_child(collection_button)
	player_pack = PlayerPack.new()
	layer.add_child(player_pack)
	player_pack.command_requested.connect(_pack_command)


func _create_action_popups(layer: CanvasLayer) -> void:
	for seat in 2:
		var panel := PanelContainer.new()
		panel.visible = false
		panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
		panel.size = Vector2(198, 176)
		panel.add_theme_stylebox_override(
			"panel",
			_panel(
				Color(0.012, 0.027, 0.043, 0.96), 13,
				Color(PLAYER_COLOURS[seat], 0.92), 10
			)
		)
		layer.add_child(panel)
		action_popup_panels.append(panel)
		var column := VBoxContainer.new()
		column.add_theme_constant_override("separation", 2)
		panel.add_child(column)
		var heading := _label(_ui("player.hud.action"), 15, PLAYER_COLOURS[seat])
		heading.visible = false
		column.add_child(heading)
		action_popup_titles.append(heading)
		var choices := RichTextLabel.new()
		choices.bbcode_enabled = true
		choices.fit_content = true
		choices.custom_minimum_size = Vector2(166, 112)
		choices.mouse_filter = Control.MOUSE_FILTER_STOP
		choices.meta_underlined = false
		choices.meta_clicked.connect(_choose_desktop_action.bind(seat))
		_bind_font_size(choices, "normal_font_size", 16)
		choices.add_theme_color_override("default_color", Color("dcebf0"))
		column.add_child(choices)
		action_popup_lists.append(choices)
		var touch_choices := VBoxContainer.new()
		touch_choices.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		var touch_scroll := ScrollContainer.new()
		touch_scroll.visible = OS.has_feature("android")
		touch_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
		touch_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
		touch_scroll.follow_focus = true
		column.add_child(touch_scroll)
		touch_scroll.add_child(touch_choices)
		mobile_popup_scrolls.append(touch_scroll)
		mobile_popup_lists.append(touch_choices)
		if OS.has_feature("android"):
			choices.visible = false
			panel.mouse_filter = Control.MOUSE_FILTER_STOP
			panel.custom_minimum_size.x = 340



func _create_campaign_manager(layer: CanvasLayer) -> void:
	campaign_manager = CampaignManager.new()
	campaign_manager.configure(
		controls.label("confirm"), controls.label("cancel"), controls.label("menu"),
		text_scale
	)
	campaign_manager.intent_requested.connect(_on_management_intent)
	campaign_manager.player_name_requested.connect(_on_player_name_requested)
	campaign_manager.shop_purchase_requested.connect(_on_shop_purchase)
	campaign_manager.shop_ready_requested.connect(_on_shop_ready)
	campaign_manager.session_menu_requested.connect(_open_management_session_menu)
	layer.add_child(campaign_manager)


func _create_dialogue(layer: CanvasLayer) -> void:
	dialogue_layer = Control.new()
	dialogue_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	dialogue_layer.visible = false
	dialogue_layer.mouse_filter = Control.MOUSE_FILTER_STOP
	layer.add_child(dialogue_layer)
	conversation_backdrop = ConversationBackdrop.new()
	dialogue_layer.add_child(conversation_backdrop)
	conversation_backdrop.set_motion_enabled(cinematic_motion != "reduced")
	dialogue_shade = ColorRect.new()
	dialogue_shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	dialogue_shade.color = Color(0.005, 0.009, 0.016, 0.68)
	dialogue_layer.add_child(dialogue_shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(170, 680)
	panel.size = Vector2(1580, 300)
	if ResourceLoader.exists("res://art/ui/dialogue_frame.png", "Texture2D"):
		var dialogue_box := StyleBoxTexture.new()
		dialogue_box.texture = ResourceLoader.load("res://art/ui/dialogue_frame.png", "Texture2D") as Texture2D
		dialogue_box.texture_margin_left = 36.0
		dialogue_box.texture_margin_top = 36.0
		dialogue_box.texture_margin_right = 36.0
		dialogue_box.texture_margin_bottom = 36.0
		dialogue_box.content_margin_left = 24.0
		dialogue_box.content_margin_top = 20.0
		dialogue_box.content_margin_right = 24.0
		dialogue_box.content_margin_bottom = 20.0
		panel.add_theme_stylebox_override("panel", dialogue_box)
	else:
		panel.add_theme_stylebox_override("panel", _panel(Color(0.018, 0.032, 0.052, 0.98), 22, Color(0.30, 0.76, 0.92, 0.55)))
	dialogue_layer.add_child(panel)
	conversation_backdrop.set_reading_frame(panel.get_rect())
	panel.item_rect_changed.connect(func() -> void: conversation_backdrop.set_reading_frame(panel.get_rect()))
	mobile_dialogue_panel = panel
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 28)
	panel.add_child(row)
	dialogue_portrait = TextureRect.new()
	dialogue_portrait.custom_minimum_size = Vector2(220, 220)
	dialogue_portrait.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	dialogue_portrait.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	dialogue_portrait.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	var portrait_border := PanelContainer.new()
	portrait_border.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	var has_portrait_frame := ResourceLoader.exists("res://art/ui/portrait_frame.png", "Texture2D")
	if has_portrait_frame:
		var dark_bg := StyleBoxFlat.new()
		dark_bg.bg_color = Color("0e1722")
		dark_bg.corner_radius_top_left = 10
		dark_bg.corner_radius_top_right = 10
		dark_bg.corner_radius_bottom_left = 10
		dark_bg.corner_radius_bottom_right = 10
		portrait_border.add_theme_stylebox_override("panel", dark_bg)
	else:
		portrait_border.add_theme_stylebox_override("panel", _panel(Color("111b26"), 10, Color("d5b775"), 4))
	row.add_child(portrait_border)
	var portrait_inset := MarginContainer.new()
	var inset_px := 12 if has_portrait_frame else 0
	portrait_inset.add_theme_constant_override("margin_left", inset_px)
	portrait_inset.add_theme_constant_override("margin_top", inset_px)
	portrait_inset.add_theme_constant_override("margin_right", inset_px)
	portrait_inset.add_theme_constant_override("margin_bottom", inset_px)
	portrait_border.add_child(portrait_inset)
	portrait_inset.add_child(dialogue_portrait)
	if has_portrait_frame:
		var frame_overlay := TextureRect.new()
		frame_overlay.texture = ResourceLoader.load("res://art/ui/portrait_frame.png", "Texture2D") as Texture2D
		frame_overlay.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		frame_overlay.stretch_mode = TextureRect.STRETCH_SCALE
		frame_overlay.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
		frame_overlay.mouse_filter = Control.MOUSE_FILTER_IGNORE
		portrait_border.add_child(frame_overlay)
	dialogue_portrait.visibility_changed.connect(func(): portrait_border.visible = dialogue_portrait.visible)
	var words := VBoxContainer.new()
	words.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(words)
	dialogue_speaker = _label("", 26, Color("69d9ff"))
	words.add_child(dialogue_speaker)
	dialogue_text = RichTextLabel.new()
	dialogue_text.bbcode_enabled = true
	var story_scroll := dialogue_text.get_v_scroll_bar()
	story_scroll.changed.connect(_update_dialogue_hint)
	story_scroll.value_changed.connect(func(_offset: float) -> void: _update_dialogue_hint())
	dialogue_text.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_bind_font_size(dialogue_text, "normal_font_size", 25)
	dialogue_text.add_theme_color_override("default_color", Color("e9f0f4"))
	words.add_child(dialogue_text)
	dialogue_hint = _label(
		_ui("player.dialogue.continue", {"confirm": controls.label("confirm")}),
		15, Color("89a8b8")
	)
	dialogue_hint.visible = true
	dialogue_hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	if OS.has_feature("android"):
		var footer := HBoxContainer.new()
		words.add_child(footer)
		dialogue_hint.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		dialogue_hint.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		footer.add_child(dialogue_hint)
		mobile_dialogue_skip = Button.new()
		mobile_dialogue_skip.text = _ui("player.touch.skip") + " ››"
		_style_touch_button(mobile_dialogue_skip, "cancel")
		mobile_dialogue_skip.pressed.connect(_skip_dialogue)
		footer.add_child(mobile_dialogue_skip)
	else:
		words.add_child(dialogue_hint)
	talk_panel = load("res://scripts/map_conversation_panel.gd").new()
	layer.add_child(talk_panel)
	talk_panel.answered.connect(_submit_talk_answer)


func _create_retry_panel(layer: CanvasLayer) -> void:
	retry_panel = CenterContainer.new()
	retry_panel.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	retry_panel.mouse_filter = Control.MOUSE_FILTER_STOP
	retry_panel.hide()
	layer.add_child(retry_panel)
	var panel := PanelContainer.new()
	panel.add_theme_stylebox_override("panel", _panel(Color("10212e"), 12, Color("b69a60")))
	retry_panel.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 12)
	panel.add_child(column)
	retry_header = _label("", 22, Color("e9f7ff"))
	column.add_child(retry_header)
	for seat in 2:
		var button := Button.new()
		button.custom_minimum_size.y = 56
		_bind_font_size(button, "font_size", 18)
		button.pressed.connect(_choose_defeat.bind(true, seat))
		column.add_child(button)
		retry_buttons.append(button)
	accept_defeat_button = Button.new()
	accept_defeat_button.custom_minimum_size.y = 56
	_bind_font_size(accept_defeat_button, "font_size", 18)
	accept_defeat_button.pressed.connect(_choose_defeat.bind(false, -1))
	column.add_child(accept_defeat_button)


func _choose_defeat(retry: bool, seat: int) -> void:
	if not retry_pending or retry_submitted:
		return
	if LANSession.active():
		if seat >= 0 and seat != LANSession.local_seat(): return
		session.vote_retry(retry)
		return
	if retry:
		if seat < 0 or seat >= player_count: return
		retry_votes[seat] = true
		if player_count > 1 and not (retry_votes[0] and retry_votes[1]):
			_update_retry_panel()
			return
	retry_submitted = true
	session.submit_intent("retry_battle" if retry else "accept_defeat", 0, 0, 0, 0, 0, 0, 0, "item", 0)


func _update_retry_panel() -> void:
	if retry_panel == null: return
	var visible := retry_pending and not _dialogue_visible() and combat_board_snapshots.is_empty()
	var opening := visible and not retry_panel.visible
	retry_panel.visible = visible
	if not visible: return
	retry_header.text = _ui("player.result.battle_lost")
	var local_seat: int = LANSession.local_seat() if LANSession.active() else -1
	var first_enabled: Button = null
	for seat in retry_buttons.size():
		var button := retry_buttons[seat]
		button.visible = seat < player_count and (local_seat < 0 or local_seat == seat)
		button.text = _ui("player.retry.waiting" if retry_votes[seat] else ("player.retry.player" if player_count > 1 else "player.retry.open"), {"seat": seat + 1})
		button.disabled = retry_submitted or retry_votes[seat] or (LANSession.active() and not LANSession.connected)
		if first_enabled == null and button.visible and not button.disabled:
			first_enabled = button
	accept_defeat_button.text = _ui("player.retry.continue")
	accept_defeat_button.disabled = retry_submitted or (LANSession.active() and not LANSession.connected)
	var current_focus := get_viewport().gui_get_focus_owner()
	var focus_invalid: bool = current_focus == null or not retry_panel.is_ancestor_of(current_focus) or (current_focus is Button and current_focus.disabled)
	if opening or focus_invalid:
		if first_enabled != null:
			first_enabled.grab_focus()
		elif not accept_defeat_button.disabled:
			accept_defeat_button.grab_focus()


func _reset_retry_panel() -> void:
	retry_pending = false
	retry_submitted = false
	retry_votes = [false, false]
	if retry_panel != null: retry_panel.hide()


func _create_session_menu(layer: CanvasLayer) -> void:
	session_menu_layer = Control.new()
	session_menu_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	session_menu_layer.visible = false
	session_menu_layer.mouse_filter = Control.MOUSE_FILTER_STOP
	layer.add_child(session_menu_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.84)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	session_menu_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(590, 75)
	panel.size = Vector2(740, 930)
	panel.add_theme_stylebox_override(
		"panel", _panel(
			Color(0.018, 0.032, 0.052, 0.99), 24,
			Color(0.30, 0.76, 0.92, 0.65)
		)
	)
	session_menu_layer.add_child(panel)
	mobile_session_panel = panel
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 14)
	panel.add_child(column)
	mobile_session_column = column
	session_menu_header = _label(_ui("player.session.header"), 16, Color("69d9ff"))
	if OS.has_feature("android"): session_menu_header.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(session_menu_header)
	session_menu_title = _label(_ui("player.session.paused"), 38, Color("f2f7f9"))
	if OS.has_feature("android"): session_menu_title.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(session_menu_title)
	session_menu_subtitle = _label(_ui("player.session.choose_option"), 18, Color("a9bdc9"))
	session_menu_subtitle.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	session_menu_subtitle.custom_minimum_size.y = 54
	column.add_child(session_menu_subtitle)
	mobile_session_scroll = ScrollContainer.new()
	mobile_session_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	mobile_session_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	mobile_session_scroll.follow_focus = true
	column.add_child(mobile_session_scroll)
	mobile_session_pages = VBoxContainer.new()
	mobile_session_pages.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	mobile_session_scroll.add_child(mobile_session_pages)
	var pages := mobile_session_pages

	session_menu_root = _session_menu_page()
	pages.add_child(session_menu_root)
	campaign_statistics_panel = PanelContainer.new()
	campaign_statistics_panel.add_theme_stylebox_override(
		"panel", _panel(Color("102335"), 14, Color("33516b"))
	)
	campaign_statistics_panel.hide()
	session_menu_root.add_child(campaign_statistics_panel)
	var statistics_rows := GridContainer.new()
	statistics_rows.columns = 2
	statistics_rows.add_theme_constant_override("v_separation", 6)
	statistics_rows.add_theme_constant_override("h_separation", 24)
	campaign_statistics_panel.add_child(statistics_rows)
	for key: String in ["battles", "enemy_defeat_percentage", "allies_fallen",
			"hidden_items_found", "conversations"]:
		var caption := _label(_ui("player.statistics." + key), 18, Color("a9bdc9"))
		caption.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		caption.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		statistics_rows.add_child(caption)
		campaign_statistics_captions[key] = caption
		var value := _label("", 22, Color("f2f7f9"))
		value.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		statistics_rows.add_child(value)
		campaign_statistics_values[key] = value
	session_menu_resume = _menu_button(_ui("player.session.resume"))
	session_menu_resume.pressed.connect(_close_session_menu)
	session_menu_root.add_child(session_menu_resume)
	if battle_history != null:
		session_menu_history_button = _menu_button(_ui("player.history.title"))
		session_menu_history_button.pressed.connect(func() -> void:
			battle_history.page = 0
			_show_session_menu_page("history")
		)
		session_menu_root.add_child(session_menu_history_button)
		session_menu_history = _session_menu_page()
		pages.add_child(session_menu_history)
		battle_history.create_controls(
			session_menu_history, _label, _menu_button, _ui, _show_root_page
		)
	session_menu_save_load = _menu_button(_ui("player.session.save_load"))
	session_menu_save_load.pressed.connect(_show_save_page)
	session_menu_save_load.disabled = campaign_save_root.is_empty()
	session_menu_root.add_child(session_menu_save_load)
	session_menu_restart_test = _menu_button(_ui("player.session.play_again"))
	session_menu_restart_test.visible = false
	session_menu_restart_test.pressed.connect(_restart_creator_preview)
	session_menu_root.add_child(session_menu_restart_test)
	session_menu_release_seat = _menu_button(_ui("lan.new_partner"))
	session_menu_release_seat.visible = false
	session_menu_release_seat.pressed.connect(func():
		LANSession.release_seat()
		_show_toast(_ui("lan.waiting_partner"))
		session_menu_release_seat.visible = false
	)
	session_menu_root.add_child(session_menu_release_seat)
	session_menu_settings_button = _menu_button(_ui("player.session.settings"))
	session_menu_settings_button.pressed.connect(_show_settings_page)
	session_menu_root.add_child(session_menu_settings_button)
	session_menu_projects = _menu_button(
		_ui("player.session.return_editor")
		if not preview_return_scene.is_empty()
		else _ui("player.session.main_menu")
	)
	session_menu_projects.pressed.connect(_leave_play_session)
	session_menu_root.add_child(session_menu_projects)
	session_menu_quit = _menu_button(_ui("player.session.exit_game"))
	session_menu_quit.pressed.connect(_quit_to_launcher)
	session_menu_root.add_child(session_menu_quit)

	session_menu_saves = _session_menu_page()
	pages.add_child(session_menu_saves)
	for slot in range(1, 4):
		var checkpoint_button := _menu_button("")
		checkpoint_button.pressed.connect(_select_checkpoint_slot.bind(slot))
		session_menu_checkpoint_buttons.append(checkpoint_button)
		session_menu_saves.add_child(checkpoint_button)
	if not campaign_save_root.is_empty():
		session_menu_new_campaign = _menu_button("")
		session_menu_new_campaign.pressed.connect(_request_progress_reset)
		session_menu_saves.add_child(session_menu_new_campaign)
	session_menu_saves_back = _menu_button(_ui("player.session.back"))
	session_menu_saves_back.pressed.connect(_show_root_page)
	session_menu_saves.add_child(session_menu_saves_back)

	session_menu_slot_actions = _session_menu_page()
	pages.add_child(session_menu_slot_actions)
	session_menu_checkpoint_save = _menu_button(_ui("player.session.save_here"))
	session_menu_checkpoint_save.pressed.connect(_save_selected_checkpoint)
	session_menu_slot_actions.add_child(session_menu_checkpoint_save)
	session_menu_checkpoint_load = _menu_button(_ui("player.session.load_checkpoint"))
	session_menu_checkpoint_load.pressed.connect(_load_selected_checkpoint)
	session_menu_slot_actions.add_child(session_menu_checkpoint_load)
	session_menu_slot_back = _menu_button(_ui("player.session.back"))
	session_menu_slot_back.pressed.connect(_show_save_page)
	session_menu_slot_actions.add_child(session_menu_slot_back)

	session_menu_settings = _session_menu_page()
	pages.add_child(session_menu_settings)
	var quality_selector: OptionButton = RenderQuality.make_selector(64 if OS.has_feature("android") else 58)
	_bind_font_size(quality_selector, "font_size", 22)
	session_menu_settings.add_child(quality_selector)
	session_menu_camera = _settings_button("")
	session_menu_camera.pressed.connect(_toggle_camera_impulse)
	session_menu_settings.add_child(session_menu_camera)
	session_menu_text = _settings_button("")
	session_menu_text.pressed.connect(_toggle_text_scale)
	session_menu_settings.add_child(session_menu_text)
	session_menu_stick = _settings_button("")
	session_menu_stick.pressed.connect(_toggle_stick_mode)
	session_menu_settings.add_child(session_menu_stick)
	session_menu_music_label = _label("", 18, Color("a9bdc9"))
	session_menu_settings.add_child(session_menu_music_label)
	session_menu_music = HSlider.new()
	if OS.has_feature("android"): session_menu_music.mouse_filter = Control.MOUSE_FILTER_PASS
	session_menu_music.max_value = 1.0
	session_menu_music.step = 0.05
	session_menu_music.custom_minimum_size = Vector2(280, 48 * MobileLayout.units_per_dp(get_viewport()) if OS.has_feature("android") else 32)
	session_menu_music.value_changed.connect(_set_music_level)
	session_menu_music.drag_ended.connect(func(_c: bool): _persist_presentation_settings())
	session_menu_settings.add_child(session_menu_music)
	session_menu_audio_label = _label("", 18, Color("a9bdc9"))
	session_menu_settings.add_child(session_menu_audio_label)
	session_menu_audio = HSlider.new()
	if OS.has_feature("android"): session_menu_audio.mouse_filter = Control.MOUSE_FILTER_PASS
	session_menu_audio.max_value = 1.0
	session_menu_audio.step = 0.05
	session_menu_audio.custom_minimum_size = Vector2(280, 48 * MobileLayout.units_per_dp(get_viewport()) if OS.has_feature("android") else 32)
	session_menu_audio.value_changed.connect(_set_effects_level)
	session_menu_audio.drag_ended.connect(func(_c: bool): _persist_presentation_settings())
	session_menu_settings.add_child(session_menu_audio)
	session_menu_closeups = _settings_button("")
	session_menu_closeups.pressed.connect(_toggle_battle_closeups)
	session_menu_settings.add_child(session_menu_closeups)
	session_menu_fps = _settings_button("")
	session_menu_fps.pressed.connect(_toggle_show_fps)
	session_menu_settings.add_child(session_menu_fps)
	session_menu_haptics = _settings_button("")
	session_menu_haptics.pressed.connect(func() -> void:
		RenderQuality.set_haptics(not RenderQuality.haptics)
		_update_session_labels()
		if RenderQuality.haptics:
			MobileHaptics.cue("select", _active_gamepad_device())
	)
	session_menu_settings.add_child(session_menu_haptics)
	session_menu_language = _settings_button("")
	session_menu_language.pressed.connect(_cycle_game_language)
	session_menu_settings.add_child(session_menu_language)
	session_menu_diagnostics = _label("", 16, Color("718896"))
	session_menu_diagnostics.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	session_menu_diagnostics.custom_minimum_size.y = 86
	session_menu_settings.add_child(session_menu_diagnostics)
	session_menu_settings_back = _settings_button(_ui("player.session.back"))
	session_menu_settings_back.pressed.connect(_show_root_page)
	session_menu_settings.add_child(session_menu_settings_back)

	session_menu_hint = _label("", 16, Color("718896"))
	session_menu_hint.visible = not OS.has_feature("android")
	session_menu_hint.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(session_menu_hint)
	_update_session_labels()
	_update_progress_reset_label()
	_update_session_diagnostics(true)
	_show_session_menu_page("root")


func _session_menu_page() -> VBoxContainer:
	var page := VBoxContainer.new()
	page.add_theme_constant_override("separation", 12)
	return page


func _menu_button(value: String) -> Button:
	var button := Button.new()
	button.text = value
	button.custom_minimum_size = Vector2(680, 48 * MobileLayout.units_per_dp(get_viewport()) if OS.has_feature("android") else 76)
	if OS.has_feature("android"):
		button.mouse_filter = Control.MOUSE_FILTER_PASS
		button.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_bind_font_size(button, "font_size", 22)
	button.add_theme_color_override("font_color", Color("dcebf0"))
	button.add_theme_color_override("font_hover_color", Color("071018"))
	button.add_theme_color_override("font_pressed_color", Color("071018"))
	button.add_theme_color_override("font_focus_color", Color("071018"))
	button.add_theme_stylebox_override(
		"normal", _panel(Color("0d1e2a"), 12, Color(0.25, 0.62, 0.74, 0.34))
	)
	var active := _panel(Color("69d9ff"), 12, Color("b9f2ff"))
	button.add_theme_stylebox_override("hover", active)
	button.add_theme_stylebox_override("pressed", active)
	button.add_theme_stylebox_override("focus", active)
	return button


func _settings_button(value: String) -> Button:
	var button := _menu_button(value)
	if not OS.has_feature("android"): button.custom_minimum_size.y = 58
	return button


func _show_session_menu_page(page: String) -> void:
	session_menu_page = page
	session_menu_root.visible = page == "root"
	session_menu_saves.visible = page == "saves"
	session_menu_slot_actions.visible = page == "slot"
	session_menu_settings.visible = page == "settings"
	if session_menu_history != null:
		session_menu_history.visible = page == "history"
		session_menu_history_button.visible = not snapshot.is_empty() and board.visible and not campaign_complete
	session_menu_subtitle.visible = not OS.has_feature("android") or page != "root" or campaign_complete or not preview_return_scene.is_empty()
	match page:
		"saves":
			session_menu_title.text = _ui("player.session.save_load")
			session_menu_subtitle.text = _ui("player.session.saves_help")
			_refresh_checkpoint_slots()
		"slot":
			_refresh_checkpoint_action()
		"settings":
			session_menu_title.text = _ui("player.session.settings")
			session_menu_subtitle.text = _ui("player.session.settings_help")
			_update_session_diagnostics(true)
		"history":
			session_menu_title.text = _ui("player.history.title")
			session_menu_subtitle.text = ""
			session_menu_subtitle.hide()
			battle_history.refresh()
		_:
			session_menu_page = "root"
			if not preview_return_scene.is_empty():
				session_menu_title.text = (
					_ui("player.session.test_complete")
					if campaign_complete else _ui("player.session.testing_battle")
				)
				session_menu_subtitle.text = (
					("%s  /  " % preview_label.to_upper())
					if not preview_label.is_empty()
					else ""
				) + _ui("player.session.test_no_saves")
			elif campaign_complete:
				session_menu_title.text = (
					_ui("player.session.company_defeated")
					if final_outcome == "second_side_won"
					else _ui("player.session.campaign_complete")
				)
				session_menu_subtitle.text = _ui("player.session.battle_over")
			else:
				session_menu_title.text = _ui("player.session.paused")
				session_menu_subtitle.text = _ui(
					"player.session.paused_save", {"save": campaign_save_state}
				)
	campaign_statistics_panel.visible = campaign_complete and not campaign_statistics.is_empty()
	if campaign_statistics_panel.visible:
		for key: String in campaign_statistics_values:
			var value: Label = campaign_statistics_values[key]
			value.text = str(campaign_statistics.get(key, 0))
		var enemies: Label = campaign_statistics_values["enemy_defeat_percentage"]
		var encountered := int(campaign_statistics.get("enemies_encountered", 0))
		enemies.text = "—" if encountered == 0 else "%d%%" % campaign_statistics["enemy_defeat_percentage"]
	session_menu_resume.visible = not campaign_complete
	session_menu_settings_button.visible = not campaign_complete
	if session_menu_restart_test != null:
		session_menu_restart_test.visible = campaign_complete and not preview_return_scene.is_empty() and not preview_staged_snapshot.is_empty()
	if session_menu_release_seat != null:
		session_menu_release_seat.visible = LANSession.active() and LANSession.role == "host" and not LANSession.connected and LANSession.has_reserved_seat()
	if not preview_return_scene.is_empty() and campaign_save_root.is_empty():
		session_menu_save_load.visible = false
	session_menu_save_load.text = (
		_ui("player.session.load_new_campaign")
		if campaign_complete else _ui("player.session.save_load")
	)
	var back_text := (
		_ui("player.session.resume")
		if session_menu_page == "root" else _ui("player.session.back")
	)
	session_menu_hint.text = _ui("player.session.hint", {
		"confirm": controls.label("confirm"),
		"cancel": controls.label("cancel"),
		"back": back_text,
	})
	_grab_first_session_menu_focus()
	if OS.has_feature("android"):
		mobile_session_scroll.scroll_vertical = 0
		_layout_mobile_controls.call_deferred()


func _grab_first_session_menu_focus() -> void:
	var page: Control = {
		"saves": session_menu_saves,
		"slot": session_menu_slot_actions,
		"settings": session_menu_settings,
		"history": session_menu_history,
	}.get(session_menu_page, session_menu_root)
	for child in page.get_children():
		if child is Button and child.visible and not child.disabled:
			child.grab_focus()
			return


func _show_root_page() -> void:
	var return_button := session_menu_return_root_button
	if session_menu_page == "history" and session_menu_history_button != null:
		return_button = session_menu_history_button
	elif session_menu_page == "saves" and session_menu_save_load != null:
		return_button = session_menu_save_load
	elif session_menu_page == "settings" and session_menu_settings_button != null:
		return_button = session_menu_settings_button
	progress_reset_armed = false
	_update_progress_reset_label()
	_show_session_menu_page("root")
	if is_instance_valid(return_button) and return_button.is_visible_in_tree() and not return_button.disabled:
		return_button.grab_focus()


func _show_save_page() -> void:
	session_menu_return_root_button = session_menu_save_load
	progress_reset_armed = false
	_update_progress_reset_label()
	_show_session_menu_page("saves")


func _show_settings_page() -> void:
	session_menu_return_root_button = session_menu_settings_button
	_show_session_menu_page("settings")


func _checkpoint_entry(slot: int) -> Dictionary:
	if session == null:
		return {"index": slot, "exists": false, "active": false}
	for entry: Dictionary in session.checkpoint_slots():
		if int(entry.get("index", 0)) == slot:
			return entry
	return {"index": slot, "exists": false, "active": false}


func _active_checkpoint_slot() -> int:
	if session == null:
		return 0
	for entry: Dictionary in session.checkpoint_slots():
		if bool(entry.get("active", false)):
			return int(entry.get("index", 0))
	return 0


func _refresh_checkpoint_slots() -> void:
	if session_menu_checkpoint_buttons.is_empty():
		return
	for index in session_menu_checkpoint_buttons.size():
		var entry := _checkpoint_entry(index + 1)
		var state := (
			_ui("player.checkpoint.saved")
			if bool(entry.get("exists", false)) else _ui("player.checkpoint.empty")
		)
		if bool(entry.get("active", false)):
			state += " / " + _ui("player.checkpoint.current")
		session_menu_checkpoint_buttons[index].text = _ui(
			"player.checkpoint.entry", {"slot": index + 1, "state": state}
		)


func _select_checkpoint_slot(slot: int) -> void:
	selected_checkpoint_slot = slot
	_show_session_menu_page("slot")


func _refresh_checkpoint_action() -> void:
	var entry := _checkpoint_entry(selected_checkpoint_slot)
	var exists := bool(entry.get("exists", false))
	var ready: bool = session != null and session.checkpoint_save_ready()
	session_menu_title.text = _ui(
		"player.checkpoint.title", {"slot": selected_checkpoint_slot}
	)
	if ready:
		session_menu_subtitle.text = _ui("player.checkpoint.ready_help")
	else:
		session_menu_subtitle.text = _ui("player.checkpoint.between_help")
	session_menu_checkpoint_save.disabled = not ready
	session_menu_checkpoint_load.disabled = not exists
	var current_focus := get_viewport().gui_get_focus_owner()
	if current_focus is Button and current_focus.disabled and session_menu_slot_actions != null and session_menu_slot_actions.is_ancestor_of(current_focus):
		_grab_first_session_menu_focus()
	session_menu_checkpoint_save.text = (
		_ui("player.session.save_here")
		if not exists else _ui("player.checkpoint.replace")
	)
	session_menu_checkpoint_load.text = _ui("player.session.load_checkpoint")


func _save_selected_checkpoint() -> void:
	if session == null or not session.save_checkpoint(selected_checkpoint_slot):
		_show_toast(
			session.last_error()
			if session != null else _ui("player.checkpoint.unavailable")
		)
		_refresh_checkpoint_action()
		return
	_show_toast(_ui(
		"player.checkpoint.saved_toast", {"slot": selected_checkpoint_slot}
	))
	_show_save_page()


func _load_selected_checkpoint() -> void:
	if session == null or not session.load_checkpoint(selected_checkpoint_slot):
		_show_toast(
			session.last_error()
			if session != null else _ui("player.checkpoint.unavailable")
		)
		_refresh_checkpoint_action()
		return
	management_menu_suspended = false
	if campaign_manager != null:
		campaign_manager.dismiss()
	_clear_session_presentation()
	_close_session_menu()
	status_label.text = _ui(
		"player.checkpoint.loading", {"slot": selected_checkpoint_slot}
	)
	_show_toast(status_label.text)
	campaign_save_state = _ui("player.save.manual_state", {
		"slot": selected_checkpoint_slot,
		"state": _ui("player.checkpoint.loading_state"),
	})
	_update_session_diagnostics(true)


func _session_menu_back() -> void:
	PCAudio.play_cue("cancel")
	match session_menu_page:
		"slot":
			_show_save_page()
		"saves", "settings", "history":
			_show_root_page()
		_:
			if campaign_complete:
				_show_toast(_ui("player.checkpoint.choose_after_end"))
			else:
				_close_session_menu()


func _open_session_menu(force_over_dialogue := false) -> void:
	if session_menu_layer == null or (_dialogue_visible() and not force_over_dialogue):
		return
	if not session_menu_layer.visible:
		session_menu_return_focus = get_viewport().gui_get_focus_owner()
	session_menu_layer.get_parent().move_child(session_menu_layer, -1)
	session_menu_layer.visible = true
	_update_session_diagnostics(true)
	_show_session_menu_page("root")


func _update_session_diagnostics(force := false) -> void:
	if session_menu_diagnostics == null:
		return
	if session_menu_diagnostics.visible != show_fps_enabled:
		session_menu_diagnostics.visible = show_fps_enabled
		if OS.has_feature("android"): _layout_mobile_controls.call_deferred()
	var now := Time.get_ticks_msec()
	if not force and now < frame_timing_next_update_msec:
		return
	frame_timing_next_update_msec = now + 500
	var values: Dictionary = frame_timing.metrics()
	var timing := _ui("player.session.warming_up")
	if bool(values.ready):
		timing = "%d FPS · P95 %.1f MS · PEAK %.1f MS" % [
			roundi(float(values.fps)),
			float(values.p95_msec),
			float(values.peak_msec),
		]
	var window := DisplayServer.window_get_size()
	var canvas := Vector2i(get_viewport().get_visible_rect().size)
	var save_summary := (
		campaign_save_state
		if not campaign_save_root.is_empty() else _ui("player.session.not_saved")
	)
	session_menu_diagnostics.text = (
		_ui("player.session.live_performance", {"timing": timing}) + "\n"
		+ _ui("player.session.window", {
			"width": window.x,
			"height": window.y,
			"canvas_width": canvas.x,
			"canvas_height": canvas.y,
			"save": save_summary,
		})
	)


func _update_fps_overlay(force := false) -> void:
	if fps_overlay == null or not show_fps_enabled:
		return
	var now := Time.get_ticks_msec()
	if not force and now < fps_overlay_next_update_msec:
		return
	fps_overlay_next_update_msec = now + 500
	var values: Dictionary = frame_timing.metrics()
	if not bool(values.get("ready", false)):
		fps_overlay.text = "FPS --"
	elif OS.has_feature("android"):
		var scale_pct := roundi(float(board._viewport.scaling_3d_scale) * 100.0) if board != null and board._viewport != null else 100
		var p95 := float(values.get("p95_msec", 1000.0 / maxf(1.0, float(values.fps))))
		fps_overlay.text = "FPS %d · %.1fms · %d%% · %s" % [
			roundi(float(values.fps)), p95, scale_pct, RenderQuality.effective().to_upper()
		]
	else:
		fps_overlay.text = "FPS %d" % roundi(float(values.fps))


func _close_session_menu() -> void:
	if campaign_complete:
		return
	progress_reset_armed = false
	_update_progress_reset_label()
	if session_menu_layer != null:
		session_menu_layer.visible = false
	_resume_mobile_host()
	get_viewport().gui_release_focus()
	if management_menu_suspended and campaign_manager != null:
		management_menu_suspended = false
		campaign_manager.resume_focus()
	elif is_instance_valid(session_menu_return_focus) and session_menu_return_focus.is_visible_in_tree():
		session_menu_return_focus.grab_focus()
	session_menu_return_focus = null


func _quit_to_launcher() -> void:
	status_label.text = _ui("player.status.exiting")
	PCAudio.request_quit()


func _request_progress_reset() -> void:
	if session == null:
		return
	if not progress_reset_armed:
		progress_reset_armed = true
		_update_progress_reset_label()
		_show_toast(_ui("player.progress.press_again"))
		return
	_restart_without_progress()


func _update_progress_reset_label() -> void:
	if session_menu_new_campaign == null:
		return
	if progress_reset_armed:
		session_menu_new_campaign.text = _ui("player.progress.confirm_new")
	else:
		session_menu_new_campaign.text = _ui("player.progress.new")


func _restart_without_progress() -> void:
	progress_reset_armed = false
	_update_progress_reset_label()
	if session == null or not session.reset_progress():
		var err: String = str(session.last_error()) if session != null else ""
		if err.is_empty():
			err = _ui("player.checkpoint.unavailable")
		_show_toast(err)
		return
	management_menu_suspended = false
	if campaign_manager != null:
		campaign_manager.dismiss()
	_clear_session_presentation()
	_close_session_menu()
	status_label.text = _ui("player.progress.starting")
	_show_toast(status_label.text)
	campaign_save_state = _ui("player.save.auto_no_checkpoint")
	_update_session_diagnostics(true)


func _clear_session_presentation() -> void:
	stage_overview_pending = false
	queued_enemy_events.clear()
	enemy_event_wait_until = 0
	if _stage_overview_active(): board.finish_stage_overview()
	if campaign_manager != null:
		campaign_manager.dismiss()
	if player_pack != null:
		player_pack.hide()
	if talk_panel != null:
		talk_panel.hide()
	for seat in action_popups.size():
		_close_action_popup(seat)
	campaign_statistics.clear()
	campaign_complete = false
	final_outcome = "ongoing"
	dialogue_lines.clear()
	dialogue_index = -1
	if dialogue_layer != null:
		dialogue_layer.visible = false
	if conversation_backdrop != null:
		conversation_backdrop.clear()
	pending_requests.clear()
	_clear_combat_presentation()
	if battle_history != null: battle_history.clear()
	board_outcomes.clear()
	pending_discoveries.clear()
	hidden_item_glints.set_cells([])
	pending_company.clear()
	snapshot = {}
	_reset_retry_panel()
	scouting = false
	_reset_threat()
	_update_initiative()
	definitions = {"weapons": [], "abilities": [], "items": []}
	objective_overlay.set_objectives([])
	_set_battle_merchant({})
	selected_units = [0, 0]
	attack_weapons = [0, 0]
	attack_weapon_copies = [0, 0]
	attack_weapon_actors = [0, 0]
	selected_abilities = [0, 0]
	if board != null:
		board.visible = false


func _exercise_progress_reset_smoke() -> void:
	progress_reset_armed = false
	_request_progress_reset()
	if not progress_reset_armed:
		push_error("campaign reset did not require its second confirmation")
		get_tree().quit(2)
		return
	_request_progress_reset()


func _open_projects() -> void:
	if not creator_enabled:
		return
	status_label.text = _ui("player.status.opening_creator")
	if session:
		session.stop()
	if not preview_return_scene.is_empty():
		get_tree().change_scene_to_file(preview_return_scene)
	elif CreatorContext.project_id.is_empty():
		get_tree().change_scene_to_file("res://creator.tscn")
	else:
		get_tree().change_scene_to_file("res://map_editor.tscn")


func _restart_creator_preview() -> void:
	if preview_staged_snapshot.is_empty():
		return
	LaunchContext.stage_package(
		preview_staged_snapshot.get("package", PackedByteArray()),
		str(preview_staged_snapshot.get("campaign", campaign_key)),
		true,
		int(preview_staged_snapshot.get("players", player_count)),
		str(preview_staged_snapshot.get("preview_return_scene", preview_return_scene)),
		str(preview_staged_snapshot.get("preview_label", preview_label)),
		str(preview_staged_snapshot.get("language", game_language))
	)
	get_tree().change_scene_to_file("res://main.tscn")


func _leave_play_session() -> void:
	if draft_preview and not CreatorContext.project_id.is_empty():
		_open_projects()
	else:
		_return_home()


func _return_home() -> void:
	status_label.text = _ui("player.status.opening_main_menu")
	if session:
		session.stop()
	get_tree().change_scene_to_file("res://home.tscn")


func _session_menu_visible() -> bool:
	return session_menu_layer != null and session_menu_layer.visible


func _handle_session_menu_input(event: InputEvent) -> void:
	var focused := get_viewport().gui_get_focus_owner()
	if focused is OptionButton and focused.get_popup().visible:
		return
	if event is InputEventJoypadButton and not device_to_seat.has(event.device):
		get_viewport().set_input_as_handled()
		return
	if event is InputEventJoypadMotion and not device_to_seat.has(event.device):
		get_viewport().set_input_as_handled()
		return
	if event is InputEventKey and event.pressed and not event.echo:
		if event.keycode in [KEY_ENTER, KEY_SPACE]:
			_activate_session_menu_focus()
		elif event.keycode == KEY_ESCAPE:
			_session_menu_back()
		if event.keycode in [KEY_ESCAPE, KEY_ENTER, KEY_SPACE]:
			get_viewport().set_input_as_handled()
	elif event is InputEventJoypadButton and event.pressed:
		if controls.matches("confirm", event.button_index):
			_activate_session_menu_focus()
		elif (
			controls.matches("cancel", event.button_index)
			or controls.matches("menu", event.button_index)
			or controls.matches("menu_alt", event.button_index)
		):
			_session_menu_back()
		if (
			controls.matches("confirm", event.button_index)
			or controls.matches("cancel", event.button_index)
			or controls.matches("menu", event.button_index)
			or controls.matches("menu_alt", event.button_index)
		):
			get_viewport().set_input_as_handled()


func _activate_session_menu_focus() -> void:
	var focused := get_viewport().gui_get_focus_owner()
	if focused is Range:
		return
	if focused is OptionButton:
		if not focused.disabled:
			focused.show_popup()
	elif focused is BaseButton:
		if not focused.disabled:
			focused.emit_signal("pressed")
	else:
		_session_menu_back()


func _configure_seats() -> void:
	var previous_keyboard := keyboard_seat
	var previous_devices: Array[int] = [-1, -1]
	for index in min(2, seats.size()):
		previous_devices[index] = int(seats[index].get("device", -1))
	var assignments: Array[int] = ControllerSeats.assign(
		previous_devices, Input.get_connected_joypads(), player_count
	)
	var next_seats: Array = []
	device_to_seat.clear()
	keyboard_seat = ControllerSeats.assign_keyboard(
		previous_keyboard, assignments, player_count
	)
	if LANSession.active():
		assignments = [-1, -1]
		keyboard_seat = LANSession.local_seat()
		mobile_seat = keyboard_seat
		hud_seat = keyboard_seat
		var connected_pads := Input.get_connected_joypads()
		if not connected_pads.is_empty(): assignments[keyboard_seat] = int(connected_pads[0])
	for index in 2:
		var device := assignments[index]
		var active := index < player_count and (device >= 0 or index == keyboard_seat or OS.has_feature("android"))
		if LANSession.active(): active = index == LANSession.local_seat()
		var cursor := Vector2i(index, index)
		if index < seats.size():
			cursor = Vector2i(seats[index].get("cursor", cursor))
		next_seats.append({
			"active": active,
			"device": device,
			"cursor": cursor,
		})
		if not active:
			selected_units[index] = 0
			action_modes[index] = "move"
		if device >= 0:
			device_to_seat[device] = index
	seats = next_seats
	PCNavigation.set_allowed_devices(device_to_seat.keys())
	_update_controller_label()
	if board:
		board.set_seats(seats)
		for index in 2:
			if not seats[index].active:
				board.set_selected(index, 0, "move")
				board.set_highlights(index, [])


func _ensure_keyboard_seat() -> int:
	if seats.is_empty():
		return -1
	if keyboard_seat >= 0 and keyboard_seat < player_count and keyboard_seat < seats.size():
		return keyboard_seat
	for index in mini(player_count, seats.size()):
		if int(seats[index].get("device", -1)) < 0:
			keyboard_seat = index
			seats[index].active = true
			_update_controller_label()
			if board:
				board.set_seats(seats)
			_show_toast(_ui("player.controller.keyboard_ready", {
				"army": _control_colour_name(index),
			}))
			return index
	if player_count == 1 and seats.size() > 0:
		return 0
	return -1


func _on_joy_connection_changed(device: int, connected: bool) -> void:
	var previous_seat := int(device_to_seat.get(device, -1))
	if (
		not connected and previous_seat >= 0 and session != null
		and not LANSession.active() and session.has_method("reset_shop_readiness")
		and campaign_manager != null and campaign_manager.visible and campaign_manager.shop.visible
	):
		session.reset_shop_readiness()
	PCNavigation.reset_device(device)
	_configure_seats()
	var current_seat := int(device_to_seat.get(device, -1))
	var controllers: Array[int] = []
	for seat: Dictionary in seats:
		controllers.append(int(seat.get("device", -1)))
	var notice := ControllerSeats.connection_notice(
		connected, previous_seat, current_seat, controllers, keyboard_seat
	)
	var seat := int(notice.get("seat", -1))
	match String(notice.get("kind", "none")):
		"ready":
			_show_toast(_ui("player.controller.connected", {
				"army": _control_colour_name(seat),
			}))
		"ignored":
			_show_toast(_ui("player.controller.extra_ignored"))
		"replacement":
			_show_toast(_ui("player.controller.replacement_ready", {
				"army": _control_colour_name(seat),
			}))
		"keyboard":
			_show_toast(_ui("player.controller.disconnected_keyboard", {
				"army": _control_colour_name(seat),
			}))
		"waiting":
			_show_toast(_ui("player.controller.disconnected_waiting", {
				"army": _control_colour_name(seat),
			}))


func _update_controller_label() -> void:
	if controller_label == null:
		return
	var lines: Array[String] = []
	for index in min(player_count, seats.size()):
		var seat: Dictionary = seats[index]
		var colour: String = Color(PLAYER_COLOURS[index]).to_html()
		var state := _ui(
			"player.controller.ready"
			if seat.get("active", false) else "player.controller.waiting"
		)
		lines.append("[color=#%s][b]%s[/b][/color]  %s %s  /  %s" % [
			colour,
			_control_colour_name(index),
			_ui("player.controller.first" if index == 0 else "player.controller.second"),
			_ui("player.controller.control"),
			state,
		])
	lines.append("[color=#ff5267][b]%s[/b][/color]  %s" % [
		_ui("player.controller.red"), _ui("player.controller.enemy")
	])
	controller_label.text = "\n".join(lines)


func _control_colour_name(seat: int) -> String:
	return _ui("player.controller.amber" if seat == 1 else "player.controller.cyan")


func _battle_surroundings_from_event(event: Dictionary) -> Dictionary:
	return {
		"mode": String(event.get("mode", "none")),
		"colour": int(event.get("colour", 0)),
		"depth": int(event.get("depth", 0)),
		"terrain": event.get("terrain", []).duplicate(),
	}


func _handle_event(event: Dictionary, opening_surroundings := {}) -> void:
	match String(event.get("type", "")):
		"campaign_begun":
			current_campaign_name = str(event.get("campaign_name", "")).strip_edges()
			_update_session_labels()
			var resumed := bool(event.get("resumed", false))
			var manual_slot := _active_checkpoint_slot()
			if manual_slot > 0:
				campaign_save_state = _ui("player.save.manual_state", {
					"slot": manual_slot,
					"state": _ui(
						"player.checkpoint.resumed"
						if resumed else "player.checkpoint.new"
					),
				})
			else:
				campaign_save_state = (
					_ui("player.save.auto_resumed")
					if resumed else _ui("player.save.auto_no_checkpoint")
				)
			if resumed:
				status_label.text = _ui("player.save.campaign_resumed")
			if campaign_persistence_smoke and resumed and not campaign_persistence_resetting:
				campaign_persistence_resetting = true
				call_deferred("_exercise_progress_reset_smoke")
			elif campaign_persistence_smoke and campaign_persistence_resetting and not resumed:
				print("campaign persistence reset started a fresh campaign")
				get_tree().quit()
		"checkpoint_saved":
			if bool(event.get("successful", false)):
				var manual_slot := _active_checkpoint_slot()
				campaign_save_state = (
					_ui("player.save.manual_state", {
						"slot": manual_slot,
						"state": _ui("player.checkpoint.current"),
					})
					if manual_slot > 0 else _ui("player.save.auto_current")
				)
				_show_toast(_ui("player.save.campaign_saved"))
				if campaign_persistence_smoke and not campaign_persistence_resetting:
					print("campaign persistence wrote a checkpoint")
					get_tree().quit()
			else:
				campaign_save_state = _ui("player.save.auto_failed")
				_show_toast(_ui("player.save.campaign_failed"))
				if campaign_persistence_smoke:
					push_error("campaign persistence smoke could not save")
					get_tree().quit(2)
		"checkpoint_refused":
			campaign_save_state = _ui("player.save.auto_rejected")
			_show_toast(_ui("player.save.old_rejected"))
		"management":
			_set_battle_merchant({})
			var company: Dictionary = event.get("company", {})
			_remember_campaign_stage(company)
			_handle_management(company)
		"management_committed":
			if not bool(event.get("successful", false)) and not campaign_manager.shop.visible:
				var reason := String(event.get("message", "change refused"))
				_show_toast(_ui("player.company.change_refused", {
					"reason": reason.to_upper().replace("_", " "),
				}))
		"shop_state":
			var previous_token: String = str(campaign_manager.shop.shop_state.get("token", ""))
			campaign_manager.shop.update_state(event)
			if not bool(event.get("finished", false)) and previous_token != str(event.get("token", "")) and campaign_manager._finished_shop_node == int(event.get("node", 0)) and campaign_manager._finished_shop_node != 0 and not _session_menu_visible():
				campaign_manager._finished_shop_node = 0
				campaign_manager.present(campaign_manager._company)
				lan_waiting_for_host = false
			if bool(event.get("finished", false)) and LANSession.active() and LANSession.role == "client":
				var done_node := int(event.get("node", 0))
				campaign_manager.dismiss()
				campaign_manager._finished_shop_node = done_node
				lan_waiting_for_host = true
		"shop_result":
			var shop_player := int(event.get("player", 1))
			if bool(event.get("successful", false)):
				campaign_manager.shop.purchase_succeeded(shop_player)
			else:
				campaign_manager.shop.submission_refused(shop_player)
		"shop_disconnected":
			campaign_manager.shop.disconnected()
		"shop_finished":
			if LANSession.active() and LANSession.role == "client":
				var done_node := int(event.get("node", 0))
				campaign_manager.dismiss()
				campaign_manager._finished_shop_node = done_node
				lan_waiting_for_host = true
			elif _management_automation_enabled() and not draft_preview:
				session.submit_management("proceed")
			elif not _session_menu_visible():
				campaign_manager._finish_shop()
			else:
				campaign_manager._finished_shop_node = int(event.get("node", 0))
		"dialogue":
			if not bool(event.get("over_board", false)):
				PCAudio.play_music("willow_village")
			var scene_cast: Array[int] = []
			for cast_line_value: Variant in event.get("lines", []):
				if not cast_line_value is Dictionary:
					continue
				var cast_unit_type := int(cast_line_value.get("unit_type_id", 0))
				if cast_unit_type != 0 and cast_unit_type not in scene_cast:
					scene_cast.append(cast_unit_type)
			var event_lines: Array = event.get("lines", [])
			for line_index in event_lines.size():
				var source_line: Dictionary = event_lines[line_index]
				var line := source_line.duplicate()
				line["backdrop"] = int(event.get("backdrop", 0))
				line["dialogue_id"] = event.get("id", 0)
				line["dialogue_line_index"] = line_index
				line["over_board"] = bool(event.get("over_board", false))
				line["subject_unit_id"] = event.get("subject_unit_id", 0)
				line["scene_cast"] = scene_cast.duplicate()
				dialogue_lines.append(line)
			if not _dialogue_visible():
				dialogue_index = dialogue_lines.size() - event.get("lines", []).size()
				_show_dialogue_line()
		"battle_begins":
			_set_battle_merchant({})
			# Older LAN bootstrap streams send current definitions before the recovered board.
			if not event.get("recovered", false): objective_overlay.set_objectives([])
			_reset_retry_panel()
			talk_panel.hide()
			talk_conversations = event.get("talk_conversations", {})
			if player_pack != null: player_pack.hide()
			lan_waiting_for_host = false
			PCAudio.play_music("banners_afar")
			_clear_combat_presentation()
			if battle_history != null: battle_history.clear()
			board_outcomes.clear()
			for seat in action_popups.size():
				_close_action_popup(seat)
			pending_company.clear()
			management_menu_suspended = false
			if campaign_manager != null:
				campaign_manager.dismiss()
			if campaign_management_smoke:
				if campaign_management_phase != 5:
					_fail_campaign_management_smoke("the battle opened before all gestures completed")
				else:
					print("campaign management validated take, give, bench, field, and proceed")
					get_tree().quit()
				return
			board.visible = true
			scouting = false
			_reset_threat()
			snapshot = event.snapshot
			battle_terrain = snapshot.get("sight_terrain", event.get("terrain", [])).duplicate()
			battle_terrain_features = snapshot.get("sight_terrain_features", event.get("terrain_features", [])).duplicate()
			battle_route_identity = {
				"stage_id": String(event.get("stage_id", "")),
				"map_id": String(event.get("map_id", "")),
				"encounter_id": String(event.get("encounter_id", "")),
			}
			battle_theme = int(event.get("theme", 0))
			battle_surroundings = opening_surroundings
			battle_visual_visibility = {}
			board.configure(
				snapshot, battle_terrain, battle_theme, battle_surroundings,
				battle_terrain_features, battle_route_identity
			)
			pending_discoveries.clear()
			_update_hidden_glints()
			selected_units = [0, 0]
			action_modes = ["move", "move"]
			attack_weapons = [0, 0]
			attack_weapon_copies = [0, 0]
			attack_weapon_actors = [0, 0]
			selected_abilities = [0, 0]
			for seat in 2:
				board.set_selected(seat, 0, "move")
			_seed_cursors()
			final_outcome = "ongoing"
			stage_overview_pending = not bool(event.get("recovered", false))
			_show_no_selection(LANSession.local_seat() if LANSession.active() else 0)
			_update_status()
			if fixed_formation_smoke:
				if not fixed_formation_skipped:
					push_error("fixed formation opened without skipping company management")
					get_tree().quit(2)
				else:
					print("fixed formation started without an empty company screen")
					get_tree().quit()
		"battle_surroundings":
			battle_surroundings = _battle_surroundings_from_event(event)
			board.set_surroundings(battle_surroundings)
		"battle_visual_visibility":
			battle_visual_visibility = {
				"reveal_radius": int(event.get("reveal_radius", 2)),
				"hidden_cells": event.get("hidden_cells", []).duplicate(),
				"recovered_positions": event.get("recovered_positions", []).duplicate(true),
			}
			board.set_visual_visibility(battle_visual_visibility)
		"network_resync":
			# Always clear any active overlays (including shop/pack/talk) on resync.
			if (
				not snapshot.is_empty() or _dialogue_visible() or not pending_company.is_empty()
				or _management_visible() or (player_pack != null and player_pack.visible)
				or (talk_panel != null and talk_panel.visible)
			):
				_clear_session_presentation()
			# Reconnection must preserve the explicit Resume decision after an
			# Android suspension, or a menu the player opened while waiting.
			lan_waiting_for_host = false
		"recovery_stage":
			_remember_campaign_stage(event.get("company", {}))
		"recovery_notice":
			_show_toast(_ui(str(event.get("key", "player.recovery.unavailable"))))
		"network_save_failed":
			_show_toast(_ui("lan.storage_error"))
		"network_language":
			game_language = str(event.get("language", game_language))
			_select_matching_interface_language(game_language)
			_apply_localized_runtime_state(event.get("state", {}))
			_refresh_live_interface_language()
		"definitions":
			definitions = event
			objective_overlay.set_objectives(event.get("objectives", []))
		"battle_merchant":
			_set_battle_merchant(event)
		"deployment_begins":
			snapshot = event.snapshot
			board.update_snapshot(snapshot)
			hidden_item_glints.set_cells([])
			status_label.text = _ui("player.deployment.start")
		"presentation":
			if _stage_overview_active(): board.finish_stage_overview()
			var presentation_events: Array = event.get("events", [])
			var presentation_action := String(event.get("action", ""))
			if battle_history != null and not snapshot.is_empty():
				battle_history.record(presentation_events, _unit_by_id, board.outcome_cell_is_visible, int(snapshot.get("round", 0)) + 1)
				if _session_menu_visible() and session_menu_page == "history":
					battle_history.refresh()
			for effect: Dictionary in presentation_events:
				if effect.get("kind") == "gold_gained" and _gold_claimant_in_company(effect):
					_show_toast(_ui("player.pack.gold_gained", {"amount": int(effect.amount)}))
				elif effect.get("kind") == "hidden_item_found":
					pending_discoveries.append(effect)
				elif effect.get("kind") == "inventory_purchased":
					_show_toast(_ui("player.battle_merchant.purchased"))
			if coop_smoke:
				_verify_coop_motion(presentation_events)
			var content_id := int(event.get("action_content_id", 0))
			var concealed_strike := snapshot.has("player_sight") and presentation_events.any(
				func(effect: Dictionary) -> bool:
					return effect.get("kind") == "unit_damaged" and int(effect.get("related_unit_id", 0)) == 0
			)
			if (
				battle_closeups_enabled and combat_cinematic != null
				and CombatPresentationPlan.has_combat(presentation_events)
				and not snapshot.is_empty() and not concealed_strike
			):
				pending_combat_presentation = {
					"before_snapshot": snapshot.duplicate(true),
					"events": presentation_events.duplicate(true),
					"action": presentation_action,
					"content_id": content_id,
				}
			else:
				_present_board_events(presentation_events, presentation_action, content_id, snapshot)
		"snapshot":
			snapshot = event.snapshot
			if snapshot.has("player_sight"):
				battle_terrain = snapshot.sight_terrain
				battle_terrain_features = snapshot.sight_terrain_features
			if scouting and not snapshot.get("deploying", false):
				scouting = false
				_show_no_selection(hud_seat)
			threat_query_unit = 0
			all_threats_revision = -1
			_finalize_pending_combat_presentation(snapshot)
			_refresh_board_snapshot()
			_update_hidden_glints()
			_complete_request(event)
			# Auto-release any selected unit that finished its turn or left the board.
			for seat in selected_units.size():
				if selected_units[seat] != 0:
					var active_unit := _unit_by_id(selected_units[seat])
					if active_unit.is_empty() or not active_unit.get("on_board", false) or _unit_finished(active_unit):
						_close_action_popup(seat)
						_clear_unit_selection(seat)
			_update_status()
			_refresh_selected_panel()
			_update_highlights(0)
			_update_highlights(1)
			_refresh_pack()
		"threat_result":
			threat_query_unit = 0
		"aim_result":
			if action_modes[hud_seat] == "ability":
				_refresh_selected_panel()
			else:
				_update_move_route(hud_seat)
		"refused":
			if coop_smoke and coop_smoke_requests.has(int(event.get("request_id", 0))):
				coop_smoke_requests.erase(int(event.get("request_id", 0)))
				push_error("co-op smoke move was refused: " + String(event.get("message", "unknown")))
				get_tree().quit(2)
			_complete_request(event)
			PCAudio.play_cue("refuse")
			MobileHaptics.cue("refuse", _active_gamepad_device())
			_refresh_pack()
			_show_toast(_ui("player.command.refused", {
				"reason": String(event.get("message", "unknown")),
			}))
		"battle_retry":
			retry_pending = true
			retry_votes = event.get("votes", [false, false]).duplicate()
		"battle_ended":
			_reset_retry_panel()
			talk_panel.hide()
			if player_pack != null: player_pack.hide()
			for seat in action_popups.size():
				_close_action_popup(seat)
			snapshot = event.snapshot
			final_outcome = String(snapshot.get("outcome", "ongoing"))
			_finalize_pending_combat_presentation(snapshot)
			_refresh_board_snapshot()
			hidden_item_glints.set_cells([])
			status_label.text = _ui(
				"player.result.battle_won"
				if final_outcome == "first_side_won"
				else "player.result.battle_lost"
			)
		"battle_rewards":
			var rewards: Array = event.get("rewards", [])
			if rewards.is_empty():
				return
			var first := dialogue_lines.size()
			dialogue_lines.append({"battle_rewards": rewards})
			if not _dialogue_visible():
				dialogue_index = first
				_show_dialogue_line()
		"campaign_ended":
			_set_battle_merchant({})
			campaign_statistics = event.get("statistics", {}).duplicate()
			if not campaign_statistics.is_empty():
				final_outcome = "second_side_won" if campaign_statistics.get("lost", false) else "first_side_won"
			elif bool(event.get("lost", false)):
				final_outcome = "second_side_won"
			PCAudio.play_music("stone_and_shadow" if final_outcome == "second_side_won" else "first_light")
			campaign_complete = true
			_show_toast(
				_ui("player.session.company_defeated")
				if final_outcome == "second_side_won"
				else _ui("player.session.campaign_complete")
			)
			_maybe_show_campaign_result()
		"session_failed":
			if LANSession.public_room(): _clear_session_presentation()
			var reason := String(event.get("message", "session failed"))
			_show_fatal(_ui("player.save.old_rejected") if reason == "resume_refused" else reason)
		"session_finished":
			status_label.text = (
				_ui("player.session.company_defeated")
				if final_outcome == "second_side_won"
				else _ui("player.result.session_complete")
			)
			_maybe_show_campaign_result()


func _update_hidden_glints() -> void:
	hidden_item_glints.board = board
	hidden_item_glints.set_cells(snapshot.get("hidden_glints", []))


func _show_pending_discovery() -> void:
	if pending_discoveries.is_empty(): return
	var discovery: Dictionary = pending_discoveries.front()
	if board.has_method("is_unit_moving") and board.is_unit_moving(int(discovery.unit_id)): return
	pending_discoveries.pop_front()
	var key := "player.hidden_item.pack_full" if int(discovery.ground_item_id) != 0 else "player.hidden_item.found"
	_show_toast(_ui(key, {"item": str(discovery.name)}))


func _present_board_events(events: Array, action: String, content_id: int, before: Dictionary) -> void:
	var has_defeat := events.any(func(event: Dictionary): return event.get("kind", "") == "unit_defeated")
	if has_defeat or events.any(func(event: Dictionary): return event.get("kind", "") == "unit_damaged"):
		MobileHaptics.cue("impact", _active_gamepad_device())
		if board != null and board.has_method("trigger_hit_stop"):
			board.trigger_hit_stop(88 if has_defeat else 55)
	PCAudio.present_events(events, action, content_id, definitions, before, board != null and board.visible)
	if board.has_method("present_events"):
		board.present_events(events, action, content_id, definitions)
	if board_outcomes != null:
		board_outcomes.present(events, board, cinematic_motion == "reduced", text_scale, Callable(self, "_ui"))


func _present_combat_on_board(pending: Dictionary) -> void:
	_present_board_events(
		pending.get("events", []), String(pending.get("action", "")),
		int(pending.get("content_id", 0)), pending.get("before_snapshot", {})
	)


func _clear_combat_presentation() -> void:
	pending_combat_presentation.clear()
	combat_board_snapshots.clear()
	if combat_cinematic != null:
		combat_cinematic.clear()


func _refresh_board_snapshot() -> void:
	if board != null and combat_board_snapshots.is_empty():
		board.update_snapshot(snapshot)


func _settle_combat_board() -> void:
	if combat_board_snapshots.is_empty():
		return
	combat_board_snapshots.pop_front()
	# The session can advance while the camera is away. Show the board at the
	# start of the next exchange, or catch up with the session after the last one.
	board.update_snapshot(snapshot if combat_board_snapshots.is_empty() else combat_board_snapshots.front())


func _finalize_pending_combat_presentation(after_snapshot: Dictionary) -> void:
	if pending_combat_presentation.is_empty():
		return
	var pending := pending_combat_presentation.duplicate(true)
	pending_combat_presentation.clear()
	if not battle_closeups_enabled or combat_cinematic == null:
		_present_combat_on_board(pending)
		return
	var plan := CombatPresentationPlan.build(
		pending.get("before_snapshot", {}), after_snapshot,
		pending.get("events", []), String(pending.get("action", "")),
		int(pending.get("content_id", 0))
	)
	if plan.is_empty() or not _combat_plan_visible(plan):
		_present_combat_on_board(pending)
		return
	for beat: Dictionary in plan.beats:
		beat["presentation_cue"] = PCAudio.combat_beat_cue(beat, String(plan.action),
			int(plan.content_id), definitions)
	if combat_cinematic.enqueue(
		plan, battle_terrain, battle_theme, _combat_cinematic_focus_points(plan),
		battle_terrain_features, battle_route_identity
	):
		combat_board_snapshots.append(pending.before_snapshot)
		_present_board_events(
			plan.get("passthrough_events", []), String(pending.get("action", "")),
			int(pending.get("content_id", 0)), pending.get("before_snapshot", {})
		)
		for seat in action_popups.size():
			_close_action_popup(seat)
		unit_panel.visible = false
		if combat_cinematic_smoke:
			if (
				not combat_cinematic.is_active()
				or board.get("snapshot") != pending.before_snapshot
				or combat_cinematic.focus_points().size() != 2
			):
				push_error("combat cinematic did not preserve the snapshot and board anchors")
				get_tree().quit(2)
				return
			combat_cinematic.set_fast_forward(true)
			if not combat_cinematic.is_fast_forwarding():
				push_error("combat cinematic fast-forward control did not engage")
				get_tree().quit(2)
				return
			combat_cinematic.skip_exchange()
			combat_cinematic.set_playback_paused(false)
			if combat_cinematic.is_active() or board.get("snapshot") != snapshot:
				push_error("combat cinematic skip did not restore the settled board")
				get_tree().quit(2)
				return
			combat_cinematic_smoke = false
			print("combat cinematic native event, snapshot, fast-forward, and skip smoke passed")
			get_tree().quit()
	else:
		_present_combat_on_board(pending)


func _combat_plan_visible(plan: Dictionary) -> bool:
	if board == null:
		return false
	for beat: Dictionary in plan.beats:
		var actor := Vector2i(int(beat.actor.x), int(beat.actor.y))
		var target := Vector2i(int(beat.target.x), int(beat.target.y))
		if not board.outcome_cell_is_visible(actor) or not board.outcome_cell_is_visible(target):
			return false
	return true


func _combat_cinematic_focus_points(plan: Dictionary) -> Array[Vector2]:
	var result: Array[Vector2] = []
	if board == null or not board.has_method("screen_position_for_cell"):
		return result
	var beats: Array = plan.get("beats", [])
	if beats.is_empty():
		return result
	var beat: Dictionary = beats[0]
	for role: String in ["actor", "target"]:
		var unit: Dictionary = beat.get(role, {})
		if unit.is_empty():
			continue
		result.append(board.screen_position_for_cell(
			Vector2i(int(unit.get("x", 0)), int(unit.get("y", 0)))
		))
	return result


func _maybe_show_campaign_result() -> void:
	if not campaign_complete or _dialogue_visible() or session_menu_layer == null:
		return
	session_menu_layer.visible = true
	_update_session_diagnostics(true)
	_show_session_menu_page("root")


func _handle_management(company: Dictionary) -> void:
	var node_id := int(company.get("node_id", 0))
	var shop_already_done: bool = (
		(campaign_manager != null and campaign_manager._finished_shop_node == node_id and node_id != 0)
		or (
			campaign_manager != null and campaign_manager.shop != null
			and bool(campaign_manager.shop.shop_state.get("finished", false))
			and int(campaign_manager.shop.shop_state.get("node", 0)) == node_id
		)
	)
	var shopping: bool = not company.get("shop_offers", []).is_empty() and str(company.get("refused", "none")) in ["", "none"] and not shop_already_done
	if LANSession.active() and LANSession.role == "client" and not shopping:
		lan_waiting_for_host = true
		pending_company.clear()
		return
	if shopping: lan_waiting_for_host = false
	if company.is_empty():
		_show_fatal(_ui("player.error.company_missing"))
		return
	if _lan_host_cannot_proceed():
		pending_company = company.duplicate(true)
		return
	if campaign_management_smoke:
		campaign_manager.present(company)
		_run_campaign_management_smoke(company)
		return
	if _management_automation_enabled() and (company.get("shop_offers", []).is_empty() or not draft_preview):
		if shopping:
			for player in int(company.get("local_players", 1)): session.set_shop_ready(player + 1, true)
			return
		if not session.submit_management("proceed"):
			push_error("automated campaign could not leave company management")
			get_tree().quit(2)
		return
	if (_dialogue_visible() or _session_menu_visible() or (combat_cinematic != null and combat_cinematic.is_active())) and not _management_visible():
		pending_company = company.duplicate(true)
		return
	if fixed_formation_smoke and _company_has_management_options(company):
		push_error("fixed formation unexpectedly published management options")
		get_tree().quit(2)
		return
	if not campaign_management_preview and not _company_has_management_options(company):
		fixed_formation_skipped = true
		pending_company.clear()
		status_label.text = _ui("player.status.starting_stage", {"stage": (
			current_stage_name.to_upper()
			if not current_stage_name.is_empty() else _ui("player.company.fixed_formation")
		)})
		if not session.submit_management("proceed"):
			_show_fatal(_ui("player.error.fixed_formation"))
		return
	_present_company(company)


func _remember_campaign_stage(company: Dictionary) -> void:
	var encounter_id := int(company.get("encounter_id", 0))
	current_stage_name = (
		preview_label
		if not preview_label.is_empty()
		else str(company.get("stage_name", "")).strip_edges()
	)
	for stage_value: Variant in company.get("stages", []):
		if not stage_value is Dictionary:
			continue
		var stage: Dictionary = stage_value
		if int(stage.get("encounter_id", 0)) != encounter_id:
			continue
		current_stage_name = String(stage.get("name", "")).strip_edges()
		break
	_update_session_labels()


func _present_company(company: Dictionary) -> void:
	# Dictionaries are shared references in GDScript. A company deferred behind
	# dialogue is also `pending_company`, so preserve it before clearing the
	# queue or the management screen receives an empty dictionary.
	var presented_company := company.duplicate(true)
	pending_company.clear()
	board.visible = false
	status_label.text = _ui("player.shop.title" if not presented_company.get("shop_offers", []).is_empty() else "player.status.preparing_company")
	campaign_manager.shop.local_player = LANSession.local_seat() + 1 if LANSession.active() else 0
	campaign_manager.present(presented_company)


func _company_has_management_options(company: Dictionary) -> bool:
	if not company.get("shop_offers", []).is_empty(): return true
	if bool(company.get("has_deployment_options", false)):
		return true
	if not company.get("stages", []).is_empty():
		return true
	for member: Dictionary in company.get("roster", []):
		if bool(member.get("player_nameable", false)):
			return true
	return String(company.get("refused", "none")) not in ["", "none"]


func _show_pending_management() -> void:
	if pending_company.is_empty() or _lan_host_cannot_proceed() or _dialogue_visible() or _session_menu_visible() or (combat_cinematic != null and combat_cinematic.is_active()):
		return
	var company := pending_company.duplicate(true)
	pending_company.clear()
	_handle_management(company)


func _lan_host_cannot_proceed() -> bool:
	return LANSession.role == "host" and (not LANSession.connected or LANSession.game_paused)


func _management_visible() -> bool:
	return campaign_manager != null and campaign_manager.visible


func _management_automation_enabled() -> bool:
	return (
		campaign_persistence_smoke
		or smoke_auto
		or coop_smoke
		or demo_reel
		or menu_preview
		or board_preview
		or graphics_cycle_smoke
		or draft_preview
	)


func _on_management_intent(kind: String, member_id: int, item_id: int, stage_id: int) -> void:
	if session != null and session.submit_management(kind, member_id, item_id, stage_id):
		return
	campaign_manager.submission_refused()
	_show_toast(_ui("player.company.command_rejected"))


func _on_shop_purchase(player: int, member_id: int, offer_id: int) -> void:
	if session != null and session.buy_shop_offer(member_id, offer_id, player): return
	campaign_manager.shop.submission_refused(player)

func _on_shop_ready(player: int, ready: bool) -> void:
	if session != null and session.set_shop_ready(player, ready): return
	campaign_manager.shop.submission_refused(player)


func _on_player_name_requested(member_id: int, chosen_name: String) -> void:
	if session != null and session.submit_player_name(member_id, chosen_name):
		return
	campaign_manager.submission_refused()
	_show_toast(_ui("player.company.name_rejected"))


func _open_management_session_menu() -> void:
	if not _management_visible():
		return
	management_menu_suspended = true
	campaign_manager.visible = false
	_open_session_menu(true)


func _run_campaign_management_smoke(company: Dictionary) -> void:
	var roster: Array = company.get("roster", [])
	if roster.size() != 2 or campaign_manager.displayed_member_count() != roster.size():
		_fail_campaign_management_smoke("the two-member company was not rendered")
		return
	if not campaign_manager.has_actionable_member():
		_fail_campaign_management_smoke("the selected member had no controller action")
		return
	match campaign_management_phase:
		0:
			if int(company.get("fielded_count", -1)) != 2 or not company.get("store", []).is_empty():
				_fail_campaign_management_smoke("the founding company was not intact")
				return
			campaign_manager.emit_signal("session_menu_requested")
			if not _session_menu_visible() or _management_visible():
				_fail_campaign_management_smoke("the company could not open the session menu")
				return
			_close_session_menu()
			if not _management_visible():
				_fail_campaign_management_smoke("the company did not resume from the session menu")
				return
			for member: Dictionary in roster:
				if member.get("carried", []).is_empty():
					_fail_campaign_management_smoke("a founding member did not carry a field item")
					return
			campaign_management_member_id = int(roster[0].get("member_id", 0))
			campaign_management_item_id = int(roster[0].get("carried", [])[0].get("id", 0))
			campaign_management_phase = 1
			_submit_campaign_management_smoke("take")
		1:
			if _inventory_count(company.get("store", []), campaign_management_item_id) != 1:
				_fail_campaign_management_smoke("returning an item did not update the store")
				return
			if _member_inventory_count(
				company, campaign_management_member_id, campaign_management_item_id
			) != 0:
				_fail_campaign_management_smoke("the returned item remained in the member kit")
				return
			campaign_management_phase = 2
			_submit_campaign_management_smoke("give")
		2:
			if _inventory_count(company.get("store", []), campaign_management_item_id) != 0:
				_fail_campaign_management_smoke("giving an item did not debit the store")
				return
			if _member_inventory_count(
				company, campaign_management_member_id, campaign_management_item_id
			) != 1:
				_fail_campaign_management_smoke("the given item did not reach the member kit")
				return
			campaign_management_phase = 3
			_submit_campaign_management_smoke("bench")
		3:
			if (
				int(company.get("fielded_count", -1)) != 1
				or _member_fielded(company, campaign_management_member_id)
			):
				_fail_campaign_management_smoke("benching did not change the portable roster")
				return
			campaign_management_phase = 4
			_submit_campaign_management_smoke("field")
		4:
			if (
				int(company.get("fielded_count", -1)) != 2
				or not _member_fielded(company, campaign_management_member_id)
			):
				_fail_campaign_management_smoke("fielding did not restore the portable roster")
				return
			campaign_management_phase = 5
			var confirm := InputEventJoypadButton.new()
			confirm.pressed = true
			confirm.button_index = controls.button("confirm")
			if not campaign_manager.handle_input(confirm, controls):
				_fail_campaign_management_smoke("the primary action did not accept the configured confirm button")
		_:
			_fail_campaign_management_smoke("company management published an extra screen")


func _submit_campaign_management_smoke(kind: String) -> void:
	var member_id := 0 if kind == "proceed" else campaign_management_member_id
	var item_id := campaign_management_item_id if kind in ["take", "give"] else 0
	if not session.submit_management(kind, member_id, item_id, 0):
		_fail_campaign_management_smoke("the native bridge refused " + kind)


func _inventory_count(inventory: Array, item_id: int) -> int:
	for item: Dictionary in inventory:
		if int(item.get("id", 0)) == item_id:
			return int(item.get("count", 0))
	return 0


func _member_inventory_count(company: Dictionary, member_id: int, item_id: int) -> int:
	for member: Dictionary in company.get("roster", []):
		if int(member.get("member_id", 0)) == member_id:
			return _inventory_count(member.get("carried", []), item_id)
	return -1


func _member_fielded(company: Dictionary, member_id: int) -> bool:
	for member: Dictionary in company.get("roster", []):
		if int(member.get("member_id", 0)) == member_id:
			return bool(member.get("fielded", false))
	return false


func _fail_campaign_management_smoke(message: String) -> void:
	push_error("campaign management smoke failed: " + message)
	get_tree().quit(2)


func _handle_key(event: InputEventKey) -> void:
	if _dialogue_visible():
		if event.keycode == KEY_ESCAPE:
			_open_session_menu(true)
		elif event.keycode == KEY_BACKSPACE:
			_skip_dialogue()
		elif event.keycode in [KEY_ENTER, KEY_SPACE]:
			_advance_dialogue()
		get_viewport().set_input_as_handled()
		return
	var seat := _ensure_keyboard_seat()
	if seat < 0:
		if event.keycode == KEY_ESCAPE:
			_open_session_menu()
			get_viewport().set_input_as_handled()
		return
	if bool(action_popups[seat].get("open", false)):
		match event.keycode:
			KEY_UP, KEY_W: _move_action_popup(seat, -1)
			KEY_DOWN, KEY_S: _move_action_popup(seat, 1)
			KEY_ENTER, KEY_SPACE: _activate_action_popup(seat)
			KEY_ESCAPE: _cancel(seat)
		get_viewport().set_input_as_handled()
		return
	match event.keycode:
		KEY_LEFT, KEY_A: _move_cursor(seat, Vector2i.LEFT)
		KEY_RIGHT, KEY_D: _move_cursor(seat, Vector2i.RIGHT)
		KEY_UP, KEY_W: _move_cursor(seat, Vector2i.UP)
		KEY_DOWN, KEY_S: _move_cursor(seat, Vector2i.DOWN)
		KEY_ENTER, KEY_SPACE: _accept_at(seat)
		KEY_ESCAPE:
			if scouting:
				_toggle_scout(seat)
			elif selected_units[seat] != 0:
				_cancel(seat)
			else:
				_open_session_menu()
		KEY_TAB: _cycle_mode(seat, 1)
		KEY_Q: _cycle_unit_or_target(seat, -1)
		KEY_E: _cycle_unit_or_target(seat, 1)
		KEY_F: _wait_selected(seat)
		KEY_T:
			if event.shift_pressed:
				_toggle_all_threats()
			else:
				_toggle_threat(seat)
		KEY_G: _toggle_all_threats()
		KEY_I: _toggle_inspect()
		KEY_V: _toggle_scout(seat)
		KEY_BRACKETLEFT:
			if board != null and board.has_method("rotate_view"):
				board.rotate_view(-1)
		KEY_BRACKETRIGHT:
			if board != null and board.has_method("rotate_view"):
				board.rotate_view(1)
		KEY_B:
			if snapshot.get("deploying", false):
				_submit("begin")


func _skip_dialogue() -> void:
	_advance_dialogue(true)


func _toggle_all_threats() -> void:
	if not _threat_available():
		return
	show_all_threats = not show_all_threats
	all_threats_revision = -1
	_refresh_threat()
	_show_toast(_ui("player.toast.all_threats_on" if show_all_threats else "player.toast.all_threats_off"))


func _handle_pad_button(event: InputEventJoypadButton) -> void:
	var seat := int(device_to_seat.get(event.device, -1))
	if seat < 0 or seat >= player_count:
		return
	if _dialogue_visible():
		if controls.matches("menu", event.button_index) or controls.matches("menu_alt", event.button_index):
			_open_session_menu(true)
		elif controls.matches("confirm", event.button_index):
			_advance_dialogue()
		return
	if bool(action_popups[seat].get("open", false)):
		if event.button_index == JOY_BUTTON_DPAD_UP:
			_move_action_popup(seat, -1)
		elif event.button_index == JOY_BUTTON_DPAD_DOWN:
			_move_action_popup(seat, 1)
		elif controls.matches("confirm", event.button_index):
			_activate_action_popup(seat)
		elif controls.matches("cancel", event.button_index):
			_cancel(seat)
		return
	match event.button_index:
		JOY_BUTTON_LEFT_STICK:
			_toggle_all_threats()
			return
		JOY_BUTTON_RIGHT_STICK:
			_cycle_battle_speed()
			return
		JOY_BUTTON_DPAD_LEFT:
			_move_cursor(seat, Vector2i.LEFT)
			return
		JOY_BUTTON_DPAD_RIGHT:
			_move_cursor(seat, Vector2i.RIGHT)
			return
		JOY_BUTTON_DPAD_UP:
			_move_cursor(seat, Vector2i.UP)
			return
		JOY_BUTTON_DPAD_DOWN:
			_move_cursor(seat, Vector2i.DOWN)
			return
	if controls.matches("confirm", event.button_index):
		_accept_at(seat)
	elif controls.matches("cancel", event.button_index):
		if scouting: _toggle_scout(seat)
		else: _cancel(seat)
	elif controls.matches("next_action", event.button_index):
		if snapshot.get("deploying", false): _toggle_scout(seat)
		else: _cycle_mode(seat, 1)
	elif controls.matches("end_turn", event.button_index):
		_wait_selected(seat)
	elif controls.matches("previous_unit", event.button_index):
		_cycle_unit_or_target(seat, -1)
	elif controls.matches("next_unit", event.button_index):
		_cycle_unit_or_target(seat, 1)
	elif controls.matches("menu", event.button_index):
		if snapshot.get("deploying", false):
			_submit("begin")
		else:
			_open_session_menu()
	elif controls.matches("menu_alt", event.button_index):
		_open_session_menu()


func _on_stick_direction(device: int, direction: Vector2i) -> void:
	if (
		mobile_backgrounded or _session_menu_visible() or _stage_overview_active()
		or (retry_panel != null and retry_panel.visible)
	):
		return
	if talk_panel != null and talk_panel.visible:
		if int(device_to_seat.get(device, -1)) == int(talk_selection.seat) and direction.y != 0:
			talk_panel.step_focus(direction.y)
		return
	if _management_visible() and campaign_manager.shop.visible:
		campaign_manager.shop.move_choice(int(device_to_seat.get(device, -1)) + 1, direction)
		return
	if player_pack != null and player_pack.visible:
		if int(device_to_seat.get(device, -1)) == player_pack.seat and direction.y != 0:
			var key := InputEventKey.new()
			key.pressed = true
			key.keycode = KEY_DOWN if direction.y > 0 else KEY_UP
			player_pack.handle_input(key, controls)
		return
	if (
		_management_visible() or _dialogue_visible()
		or (combat_cinematic != null and combat_cinematic.is_active())
	):
		return
	var seat := int(device_to_seat.get(device, -1))
	if seat < 0 or seat >= player_count:
		return
	if bool(action_popups[seat].get("open", false)):
		if direction.y != 0:
			_move_action_popup(seat, direction.y)
		return
	_move_cursor(seat, direction)


func _move_cursor(seat: int, delta: Vector2i) -> void:
	if snapshot.is_empty() or seat >= seats.size():
		return
	hud_seat = seat
	var direction: Vector2i = board.screen_direction_to_grid(delta) if board.has_method("screen_direction_to_grid") else delta
	var cursor: Vector2i = seats[seat].cursor + direction
	cursor.x = wrapi(cursor.x, 0, int(snapshot.width))
	cursor.y = wrapi(cursor.y, 0, int(snapshot.height))
	seats[seat].cursor = cursor
	PCAudio.play_cue("focus")
	board.set_seats(seats)
	MobileHaptics.cue("select")
	if scouting:
		_scout_cell(seat)
		return
	if selected_units[seat] != 0:
		if action_modes[seat] == "move":
			_update_move_route(seat)
		else:
			_update_highlights(seat)
	var hovered := _visible_unit_at(cursor)
	if selected_units[seat] != 0 and action_modes[seat] in ["attack", "ability"]:
		_refresh_selected_panel(seat)
	elif not hovered.is_empty():
		_show_unit(hovered, seat)
	elif selected_units[seat] == 0:
		_scout_cell(seat)
	else:
		_update_context_help(seat)


func _accept_at(seat: int) -> void:
	if _stage_overview_active():
		board.finish_stage_overview()
		return
	if LANSession.active() and (not LANSession.connected or LANSession.game_paused or lan_waiting_for_host): return
	if snapshot.is_empty():
		return
	hud_seat = seat
	var cursor: Vector2i = seats[seat].cursor
	if scouting:
		_scout_cell(seat)
		return
	var occupant := _visible_unit_at(cursor)
	var selected := selected_units[seat]
	if selected != 0 and not snapshot.get("deploying", false) and action_modes[seat] != "move":
		_accept_target(seat, selected, cursor, occupant)
		return
	if not occupant.is_empty() and String(occupant.side) == "first":
		if not _unit_owned_by_seat(occupant, seat):
			_show_toast(_ui("player.toast.other_army", {
				"army": _control_colour_name(
					clampi(int(occupant.get("player", 1)) - 1, 0, 1)
				),
			}))
			return
		var owner := _selected_by_other_seat(seat, int(occupant.id))
		if owner >= 0:
			_show_toast(_ui("player.toast.other_commanding"))
			return
		if _unit_is_pending(int(occupant.id)):
			_show_toast(_ui("player.toast.already_moving"))
			return
		if _unit_finished(occupant):
			_show_toast(_ui("player.toast.finished_round"))
			return
		if selected == int(occupant.id) and not snapshot.get("deploying", false):
			_open_action_popup(seat, selected)
			return
		_close_action_popup(seat)
		selected_units[seat] = int(occupant.id)
		selected_abilities[seat] = 0
		board.set_selected(seat, selected_units[seat], action_modes[seat])
		_update_highlights(seat)
		_show_unit(occupant, seat)
		return
	if selected == 0:
		if not _visible_enemy(cursor).is_empty():
			_show_unit(occupant, seat)
			_toggle_threat(seat)
			return
		_show_toast(_ui("player.toast.choose_friendly", {
			"finish": _ui("player.touch.end_turn") if OS.has_feature("android") else controls.label("end_turn"),
		}))
		return
	if _unit_is_pending(selected):
		_show_toast(_ui("player.toast.already_moving"))
		return
	if snapshot.get("deploying", false):
		_submit("deploy", selected, 0, cursor)
		return
	if not occupant.is_empty():
		var enemy_id := int(occupant.id)
		if String(occupant.get("side", "")) == "second":
			var forecast := _forecast_attack(selected, enemy_id, _attack_weapon(seat), _attack_weapon_copy(seat))
			if bool(forecast.get("available", false)):
				action_modes[seat] = "attack"
				selected_abilities[seat] = 0
				board.set_selected(seat, selected, "attack")
				_update_highlights(seat)
				_refresh_selected_panel(seat)
				return
			_show_unit(occupant, seat)
			_show_toast(_ui("player.toast.choose_target", {"action": _action_text("attack")}))
			return
		_submit("attack", selected, enemy_id, cursor, 0, seat)
	else:
		_submit("move", selected, 0, cursor)


func _accept_target(seat: int, selected: int, cursor: Vector2i, occupant: Dictionary) -> void:
	if _unit_is_pending(selected):
		_show_toast(_ui("player.toast.already_moving"))
		return
	var mode := action_modes[seat]
	var content := _action_content(selected, seat, mode)
	if mode == "attack":
		var copy := _attack_weapon_copy(seat)
		if not occupant.is_empty() and _forecast_attack(selected, int(occupant.id), content, copy).get("available", false):
			_submit(mode, selected, int(occupant.id), cursor, content, seat, 0, "item", 0, copy)
			return
		_refresh_selected_panel(seat)
	elif board.cell_is_visible(cursor):
		for tile: Dictionary in session.query_tiles(mode, selected, content):
			if Vector2i(tile.x, tile.y) != cursor:
				continue
			if mode == "ability":
				_submit(mode, selected, 0, cursor, content, seat)
			elif mode == "talk" and not occupant.is_empty():
				_open_map_conversation(selected, occupant, cursor, seat)
			return
	_show_toast(_ui("player.toast.choose_target", {"action": _selected_action_text(seat)}))

func _open_map_conversation(actor: int, target: Dictionary, cell: Vector2i, seat: int) -> void:
	var target_id := int(target.id)
	var pages: Array = talk_conversations.get(target_id, [])
	if pages.is_empty():
		_submit("talk", actor, target_id, cell)
		return
	var unit := _unit_by_id(actor)
	if unit.is_empty() or absi(unit.x - cell.x) + absi(unit.y - cell.y) != 1:
		_show_toast(_ui("player.toast.talk_adjacent"))
		return
	talk_selection = {"actor": actor, "target": target_id, "cell": cell, "seat": seat}
	talk_panel.start(str(target.name), pages)

func _submit_talk_answer(answer_id: int) -> void:
	_submit("talk", int(talk_selection.actor), int(talk_selection.target), talk_selection.cell, answer_id, int(talk_selection.seat))
	talk_selection.clear()


func _submit(
	kind: String, unit_id := 0, target_id := 0, cell := Vector2i.ZERO,
	content_id := 0, command_seat := -1, ground_id := 0, carried_category := "item",
	carried_content_id := 0, weapon_copy_id := 0
) -> int:
	if scouting and kind in ["deploy", "begin"]:
		return 0
	var request_id := next_request_id
	next_request_id += 1
	var seat := command_seat
	if seat < 0:
		for candidate in selected_units.size():
			if selected_units[candidate] == unit_id:
				seat = candidate
				break
	if seat < 0 and unit_id != 0:
		var actor := _unit_by_id(unit_id)
		if not actor.is_empty():
			seat = clampi(int(actor.get("player", 1)) - 1, 0, 1)
	pending_requests[request_id] = {
		"unit_id": unit_id,
		"seat": seat,
		"kind": kind,
	}
	if board != null:
		board.set_attack_forecast({})
	if kind == "buy_battle_offer": session.submit_battle_purchase(unit_id, content_id, seat + 1, request_id)
	elif weapon_copy_id != 0:
		session.submit_intent(kind, unit_id, target_id, cell.x, cell.y, content_id, request_id, ground_id, carried_category, carried_content_id, weapon_copy_id)
	else: session.submit_intent(kind, unit_id, target_id, cell.x, cell.y, content_id, request_id, ground_id, carried_category, carried_content_id)
	for selected_seat in selected_units.size():
		if selected_units[selected_seat] == unit_id:
			hud_seat = selected_seat
			_update_context_help(selected_seat)
			break
	return request_id


func _complete_request(event: Dictionary) -> void:
	var request_id := int(event.get("request_id", 0))
	if request_id != 0:
		var completed: Variant = pending_requests.get(request_id, {})
		if coop_smoke and coop_smoke_requests.has(request_id):
			coop_smoke_requests.erase(request_id)
			coop_smoke_accepted += 1
			print("co-op smoke accepted move %d/%d" % [coop_smoke_accepted, coop_smoke_expected])
		pending_requests.erase(request_id)
		if (
			completed is Dictionary
			and String(event.get("type", "")) == "snapshot"
			and not demo_reel_movement_only
		):
			var command: Dictionary = completed
			if String(command.get("kind", "")) == "move":
				_open_action_popup(
					int(command.get("seat", -1)), int(command.get("unit_id", 0))
				)
			elif String(command.get("kind", "")) == "undo_move":
				var seat := int(command.get("seat", -1))
				var unit := _unit_by_id(int(command.get("unit_id", 0)))
				if seat >= 0 and not unit.is_empty():
					seats[seat].cursor = Vector2i(int(unit.x), int(unit.y))
					board.set_seats(seats)
					_update_highlights(seat)
					_show_unit(unit, seat)


func _unit_is_pending(unit_id: int) -> bool:
	if unit_id == 0:
		return false
	for value: Variant in pending_requests.values():
		if value is Dictionary and int(value.get("unit_id", 0)) == unit_id:
			return true
		if value is int and int(value) == unit_id:
			return true
	return false


func _set_battle_merchant(value: Dictionary) -> void:
	battle_merchant = value.duplicate()
	if objective_overlay != null:
		objective_overlay.set_merchant(Vector2i(int(value.get("x", -1)), int(value.get("y", -1))))
	for seat in action_popups.size():
		var popup: Dictionary = action_popups[seat]
		if not popup.get("open", false): continue
		var options: Array = popup.get("options", [])
		for index in options.size():
			if options[index].get("mode") != "buy_battle_offer": continue
			var fresh := _merchant_action(_unit_by_id(int(popup.unit_id)))
			if fresh.is_empty(): options[index].disabled = true
			else: options[index] = fresh
			_render_action_popup(seat)


func _merchant_action(unit: Dictionary) -> Dictionary:
	if battle_merchant.is_empty() or unit.is_empty() or _collecting_loot() or snapshot.get("active_side") != "first": return {}
	var cell := Vector2i(int(battle_merchant.x), int(battle_merchant.y))
	var difference := (Vector2i(int(unit.x), int(unit.y)) - cell).abs()
	if difference.x + difference.y != 1 or not board.cell_is_visible(cell): return {}
	var item_name := _ui("player.battle_merchant.item")
	for item: Dictionary in definitions.get("items", []):
		if int(item.id) == int(battle_merchant.item):
			item_name = str(item.name)
			break
	var price := int(battle_merchant.price)
	var stock := int(battle_merchant.remaining)
	var gold := int(battle_merchant.gold)
	var label := _ui("player.battle_merchant.sold_out", {"item": item_name}) if stock == 0 else _ui(
		"player.battle_merchant.buy", {"item": item_name, "price": price, "stock": stock, "gold": gold})
	return {"mode": "buy_battle_offer", "offer": int(battle_merchant.offer), "label": label, "disabled": stock == 0 or gold < price}


func _open_action_popup(seat: int, unit_id: int) -> void:
	if snapshot.get("deploying", false) or seat < 0 or seat >= player_count or seat >= action_popups.size():
		return
	var unit := _unit_by_id(unit_id)
	if (
		unit.is_empty()
		or _unit_finished(unit)
		or not unit.get("on_board", false)
		or not _unit_owned_by_seat(unit, seat)
	):
		return
	var options: Array[Dictionary] = []
	if not _collecting_loot():
		var weapons: Array = unit.get("weapons", [])
		if unit.has("pack_entries"):
			for index in unit.pack_entries.size():
				var entry: Dictionary = unit.pack_entries[index]
				if entry.category != "weapon" or not entry.usable:
					continue
				var weapon := int(entry.id)
				var copy := int(entry.get("weapon_copy_id", 0))
				options.append({
					"mode": "attack", "weapon": weapon, "weapon_copy": copy,
					"label": _action_text("attack") + " · " + PlayerPack.weapon_label(entry, index + 1),
					"disabled": _legal_attack_targets(unit_id, weapon, copy).is_empty(),
				})
		elif weapons.size() > 1:
			for weapon: Variant in weapons:
				options.append({"mode": "attack", "weapon": int(weapon), "label": _action_text("attack") + " · " + _weapon_name(int(weapon)), "disabled": _legal_attack_targets(unit_id, int(weapon)).is_empty()})
		elif not _legal_attack_targets(unit_id).is_empty():
			options.append({"mode": "attack", "label": _action_text("attack")})
	if not _collecting_loot():
		options.append_array(_ability_actions(unit))
	if not _collecting_loot() and not _visible_target_tiles("talk", unit_id, 0).is_empty():
		options.append({"mode": "talk", "label": _action_text("talk")})
	var merchant := _merchant_action(unit)
	if not merchant.is_empty(): options.append(merchant)
	if snapshot.get("inventory_mode", "legacy") == "carried":
		options.append({"mode": "pack", "label": _ui("player.pack.open")})
	elif not _collecting_loot():
		for held: Dictionary in unit.get("items", []):
			if int(held.get("count", 0)) <= 0: continue
			for item: Dictionary in definitions.get("items", []):
				if item.id == held.id and item.kind != "none":
					var forecast: Variant = session.forecast_item(unit_id, int(item.id))
					var label := PlayerPack.forecast_label(_ui("player.pack.use", {"name": item.name}), unit, forecast)
					options.append({"mode": "item", "item": int(item.id), "label": label,
						"disabled": forecast != null and forecast.is_empty()})
					break
	if _collecting_loot():
		options.append({"mode": "move", "label": _action_text("move")})
	else: options.append({"mode": "wait", "label": _action_text("wait")})
	if _can_undo_move(unit_id):
		options.append({"mode": "undo_move", "label": _ui("player.action.undo_move")})
	action_popups[seat] = {
		"open": true,
		"unit_id": unit_id,
		"options": options,
		"row": 0,
	}
	for index in options.size():
		if not options[index].get("disabled", false):
			action_popups[seat].row = index
			break
	if selected_units[seat] != unit_id:
		action_modes[seat] = "move"
		selected_abilities[seat] = 0
	selected_units[seat] = unit_id
	board.set_selected(seat, unit_id, action_modes[seat])
	_render_action_popup(seat)
	_position_action_popups()
	_update_context_help(seat)


func _render_action_popup(seat: int) -> void:
	if seat < 0 or seat >= action_popups.size():
		return
	var popup: Dictionary = action_popups[seat]
	var open := bool(popup.get("open", false))
	action_popup_panels[seat].visible = open
	if not open:
		return
	var lines: Array[String] = []
	var row := int(popup.get("row", 0))
	var options: Array = popup.get("options", [])
	for index in options.size():
		var label := String(options[index].get("label", _ui("player.hud.action"))).replace("[", "[lb]")
		if options[index].get("disabled", false):
			lines.append("   [color=#718896]%s[/color]" % label)
		elif index == row:
			lines.append("[url=%d][color=#%s][b]▶ %s[/b][/color][/url]" % [index, PLAYER_COLOURS[seat].to_html(), label])
		else:
			lines.append("   [url=%d]%s[/url]" % [index, label])
	if OS.has_feature("android"):
		_render_touch_action_popup(seat, options, row, MobileLayout.units_per_dp(get_viewport()))
		return
	var choices := action_popup_lists[seat]
	var width := 198.0
	for option: Dictionary in options:
		width = maxf(width, choices.get_theme_font("normal_font").get_string_size(str(option.label), HORIZONTAL_ALIGNMENT_LEFT, -1, choices.get_theme_font_size("normal_font_size")).x + 60)
	action_popup_panels[seat].custom_minimum_size.x = minf(width, minf(560, MobileLayout.current_rect(get_viewport()).size.x - 32))
	var height := minf(24.0 + float(options.size()) * 27.0, MobileLayout.current_rect(get_viewport()).size.y * 0.75)
	choices.fit_content = false
	choices.custom_minimum_size.y = maxf(40, height - 24)
	choices.text = "\n".join(lines)
	action_popup_panels[seat].size.y = height
	choices.call_deferred("scroll_to_paragraph", row)


func _choose_desktop_action(metadata: Variant, seat: int) -> void:
	if keyboard_seat != seat or not action_popups[seat].get("open", false):
		return
	var row := int(metadata)
	if row >= 0 and row < action_popups[seat].options.size():
		action_popups[seat].row = row
		_activate_action_popup(seat)


func _render_touch_action_popup(seat: int, options: Array, row: int, density: float) -> void:
	action_popup_lists[seat].hide()
	mobile_popup_scrolls[seat].show()
	var list := mobile_popup_lists[seat]
	var safe := MobileLayout.current_rect(get_viewport()).grow(-16)
	var button_height := maxf(96, 48 * density)
	for child in list.get_children():
		list.remove_child(child)
		child.queue_free()
	for index in options.size():
		var button := Button.new()
		button.text = str(options[index].get("label", ""))
		button.disabled = bool(options[index].get("disabled", false))
		button.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		button.custom_minimum_size = Vector2(0, button_height)
		button.add_theme_font_size_override("font_size", roundi(16 * density * text_scale))
		_style_touch_button(button, "cancel" if button.disabled else "confirm")
		button.pressed.connect(_mobile_popup_chosen.bind(seat, index))
		list.add_child(button)
	action_popup_panels[seat].custom_minimum_size.x = minf(safe.size.x, maxf(340, 260 * density))
	action_popup_panels[seat].size.y = minf(safe.size.y * 0.75, 24 + options.size() * (button_height + 2))
	if row < list.get_child_count(): mobile_popup_scrolls[seat].call_deferred("ensure_control_visible", list.get_child(row))


func _position_action_popups() -> void:
	if board == null or not board.has_method("screen_position_for_cell"):
		return
	for seat in action_popups.size():
		var popup: Dictionary = action_popups[seat]
		if not bool(popup.get("open", false)):
			continue
		var unit := _unit_by_id(int(popup.get("unit_id", 0)))
		if OS.has_feature("android"):
			action_popup_panels[seat].visible = not _mobile_unit_busy(int(popup.get("unit_id", 0)))
		if unit.is_empty() or _unit_finished(unit) or not unit.get("on_board", false):
			_close_action_popup(seat)
			continue
		var anchor: Vector2 = board.screen_position_for_cell(
			Vector2i(int(unit.x), int(unit.y))
		)
		var panel := action_popup_panels[seat]
		var right := anchor + Vector2(38.0, -panel.size.y * 0.45)
		var left := anchor + Vector2(-panel.size.x - 38.0, -panel.size.y * 0.45)
		var candidates: Array[Vector2] = [
			right if seat == 0 else left,
			left if seat == 0 else right,
			anchor + Vector2(-panel.size.x * 0.5, -panel.size.y - 48.0),
			anchor + Vector2(-panel.size.x * 0.5, 58.0),
			Vector2(16, 66),
			Vector2(1904.0 - panel.size.x, 66),
			Vector2(16, 1064.0 - panel.size.y),
			Vector2(1904.0 - panel.size.x, 1064.0 - panel.size.y),
		]
		panel.position = _best_overlay_position(
			panel.size, candidates, anchor, seat, panel
		)


func _position_unit_panel(unit: Dictionary, seat: int) -> void:
	if unit_panel == null or board == null or not board.has_method("screen_position_for_cell"):
		return
	var anchor: Vector2 = board.screen_position_for_cell(
		Vector2i(int(unit.x), int(unit.y))
	)
	var safe := MobileLayout.current_rect(get_viewport()).grow(-16) if OS.has_feature("android") else Rect2(16, 66, 1888, 998)
	var candidates: Array[Vector2] = [
		Vector2(safe.position.x, safe.end.y - unit_panel.size.y),
		Vector2(safe.end.x - unit_panel.size.x, safe.end.y - unit_panel.size.y),
		safe.position,
		Vector2(safe.end.x - unit_panel.size.x, safe.position.y),
	]
	unit_panel.position = _best_overlay_position(
		unit_panel.size, candidates, anchor, seat, unit_panel
	)


# Actionable overlays choose among nearby and corner placements using the
# board's live geometry. Units and cursors are expensive to cover; highlighted
# destinations and targets are expensive too. The small distance term keeps a
# menu near its actor when more than one clear position exists.
func _best_overlay_position(
	overlay_size: Vector2, candidates: Array[Vector2], anchor: Vector2,
	seat: int, moving_overlay: Control
) -> Vector2:
	var best := candidates[0]
	var best_score := INF
	var points := _important_board_points(seat)
	var limits := Rect2(Vector2(16, 64), Vector2(1888, 1000))
	if OS.has_feature("android"):
		limits = MobileLayout.current_rect(get_viewport()).grow(-16)
	for index in candidates.size():
		var candidate := Vector2(
			clampf(candidates[index].x, limits.position.x, maxf(limits.position.x, limits.end.x - overlay_size.x)),
			clampf(candidates[index].y, limits.position.y, maxf(limits.position.y, limits.end.y - overlay_size.y))
		)
		var area := Rect2(candidate, overlay_size)
		var score := area.get_center().distance_to(anchor) * 0.002 + float(index) * 0.01
		if OS.has_feature("android"):
			for control: Control in [mobile_bar, mobile_menu_panel, mobile_top_panel]:
				if control != null and control != moving_overlay and control.visible and area.intersects(control.get_global_rect().grow(12)):
					score += 100000.0
		for item: Dictionary in points:
			if area.grow(float(item.padding)).has_point(Vector2(item.point)):
				score += float(item.weight)
		for popup: PanelContainer in action_popup_panels:
			if (
				popup != moving_overlay
				and popup.visible
				and area.intersects(Rect2(popup.position, popup.size).grow(12.0))
			):
				score += 700.0
		if (
			unit_panel != moving_overlay
			and unit_panel.visible
			and area.intersects(Rect2(unit_panel.position, unit_panel.size).grow(12.0))
		):
			score += 700.0
		if score < best_score:
			best_score = score
			best = candidate
	return best


func _important_board_points(seat: int) -> Array[Dictionary]:
	var points: Array[Dictionary] = []
	if board == null or not board.has_method("screen_position_for_cell"):
		return points
	if not battle_merchant.is_empty():
		var cell := Vector2i(int(battle_merchant.x), int(battle_merchant.y))
		if board.outcome_cell_is_visible(cell):
			var point: Vector2 = board.screen_position_for_ground(cell)
			if point.is_finite(): points.append({"point": point, "weight": 650.0, "padding": 16.0})
	for unit: Dictionary in snapshot.get("units", []):
		if not unit.get("on_board", false):
			continue
		points.append({
			"point": board.screen_position_for_cell(Vector2i(int(unit.x), int(unit.y))),
			"weight": 600.0,
			"padding": maxf(34, 48 * MobileLayout.units_per_dp(get_viewport())) if OS.has_feature("android") else 34.0,
		})
	var highlights: Variant = board.get("highlight_tiles")
	if highlights is Array and seat >= 0 and seat < highlights.size():
		for tile: Variant in highlights[seat]:
			var cell := Vector2i(-1, -1)
			if tile is Dictionary:
				cell = Vector2i(int(tile.get("x", -1)), int(tile.get("y", -1)))
			elif tile is Vector2i:
				cell = tile
			if cell.x >= 0:
				points.append({
					"point": board.screen_position_for_cell(cell),
					"weight": 160.0,
					"padding": 16.0,
				})
	for seat_state: Dictionary in seats:
		if seat_state.get("active", false):
			points.append({
				"point": board.screen_position_for_cell(Vector2i(seat_state.cursor)),
				"weight": 360.0,
				"padding": 22.0,
			})
	return points


func _close_action_popup(seat: int) -> void:
	if seat < 0 or seat >= action_popups.size():
		return
	action_popups[seat] = {}
	action_popup_panels[seat].visible = false
	if help_label != null:
		_update_context_help(seat)


func _move_action_popup(seat: int, direction: int) -> bool:
	if seat < 0 or seat >= action_popups.size():
		return false
	var popup: Dictionary = action_popups[seat]
	if not bool(popup.get("open", false)):
		return false
	var options: Array = popup.get("options", [])
	if options.is_empty():
		return true
	for attempt in options.size():
		popup["row"] = wrapi(int(popup.get("row", 0)) + direction, 0, options.size())
		if not options[int(popup.row)].get("disabled", false): break
	action_popups[seat] = popup
	_render_action_popup(seat)
	PCAudio.play_cue("move")
	return true


func _activate_action_popup(seat: int) -> bool:
	if seat < 0 or seat >= action_popups.size():
		return false
	var popup: Dictionary = action_popups[seat]
	if not bool(popup.get("open", false)):
		return false
	var options: Array = popup.get("options", [])
	if options.is_empty():
		_close_action_popup(seat)
		return true
	var unit_id := int(popup.get("unit_id", 0))
	var chosen: Dictionary = options[int(popup.get("row", 0))]
	if chosen.get("disabled", false): return true
	var mode := String(chosen.get("mode", "wait"))
	_close_action_popup(seat)
	if mode == "pack":
		_open_pack(seat, unit_id)
		return true
	if mode == "item":
		_submit("item", unit_id, 0, Vector2i.ZERO, int(chosen.item), seat)
		return true
	if mode == "buy_battle_offer":
		var offer := _merchant_action(_unit_by_id(unit_id))
		if not offer.is_empty() and not offer.disabled and not _unit_is_pending(unit_id):
			_submit(mode, unit_id, 0, Vector2i.ZERO, int(offer.offer), seat)
		return true
	if mode == "wait":
		_submit("wait", unit_id, 0, Vector2i.ZERO, 0, seat)
		return true
	if mode == "undo_move":
		_submit("undo_move", unit_id, 0, Vector2i.ZERO, 0, seat)
		return true
	action_modes[seat] = mode
	selected_units[seat] = unit_id
	if mode == "attack":
		attack_weapons[seat] = int(chosen.get("weapon", 0))
		attack_weapon_copies[seat] = int(chosen.get("weapon_copy", 0))
		attack_weapon_actors[seat] = unit_id
	selected_abilities[seat] = int(chosen.get("ability", 0))
	board.set_selected(seat, unit_id, mode)
	_update_highlights(seat)
	_focus_attack_target(seat)
	_refresh_selected_panel(seat)
	_show_toast(_ui("player.toast.choose_target", {
		"action": _selected_action_text(seat),
	}))
	return true


func _focus_attack_target(seat: int) -> void:
	if action_modes[seat] != "attack" or selected_units[seat] == 0:
		return
	var targets := _legal_attack_targets(selected_units[seat], _attack_weapon(seat), _attack_weapon_copy(seat))
	if not targets.is_empty():
		seats[seat].cursor = Vector2i(int(targets[0].x), int(targets[0].y))
		board.set_seats(seats)


# The native forecast includes every actor/target gate, so an Attack option
# always has a command the engine can accept rather than merely a reach tile.
func _legal_attack_targets(unit_id: int, weapon := 0, copy := 0) -> Array[Dictionary]:
	var targets: Array[Dictionary] = []
	for unit: Dictionary in snapshot.get("units", []):
		if not unit.get("on_board", false) or unit.get("side", "") != "second" or not board.cell_is_visible(Vector2i(unit.x, unit.y)):
			continue
		if bool(_forecast_attack(unit_id, int(unit.id), weapon, copy).get("available", false)):
			targets.append(unit)
	return targets


func _forecast_attack(unit_id: int, target_id: int, weapon: int, copy: int) -> Dictionary:
	if copy != 0:
		return session.forecast_attack(unit_id, target_id, weapon, copy)
	return session.forecast_attack(unit_id, target_id, weapon)


func _weapon_name(identity: int) -> String:
	for weapon: Dictionary in definitions.get("weapons", []):
		if int(weapon.id) == identity: return str(weapon.name)
	return _action_text("attack")


func _attack_weapon(seat: int) -> int:
	if attack_weapon_actors[seat] != selected_units[seat]: return 0
	var actor := _unit_by_id(selected_units[seat])
	if _attack_weapon_copy(seat) == 0 and attack_weapons[seat] not in actor.get("weapons", []): return 0
	return attack_weapons[seat]


func _attack_weapon_copy(seat: int) -> int:
	return attack_weapon_copies[seat] if attack_weapon_actors[seat] == selected_units[seat] else 0


func _ability_actions(unit: Dictionary) -> Array[Dictionary]:
	var choices: Array[Dictionary] = []
	for identity: int in unit.get("abilities", []):
		if not _visible_target_tiles("ability", int(unit.id), identity).is_empty():
			choices.append({"mode": "ability", "ability": identity, "label": _ability_name(identity)})
	return choices


func _ability_name(identity: int) -> String:
	for ability: Dictionary in definitions.get("abilities", []):
		if int(ability.id) == identity:
			return str(ability.name)
	return _action_text("ability")


func _selected_action_text(seat: int) -> String:
	var mode := action_modes[seat]
	if mode == "ability":
		return _ability_name(selected_abilities[seat])
	var weapon := _attack_weapon(seat) if mode == "attack" else 0
	var copy := _attack_weapon_copy(seat) if mode == "attack" else 0
	if copy != 0:
		var entries: Array = _unit_by_id(selected_units[seat]).get("pack_entries", [])
		for index in entries.size():
			var entry: Dictionary = entries[index]
			if int(entry.get("weapon_copy_id", 0)) == copy and int(entry.id) == weapon:
				return _action_text(mode) + " · " + PlayerPack.weapon_label(entry, index + 1)
	return _action_text(mode) + (" · " + _weapon_name(weapon) if weapon != 0 else "")


func _selected_by_other_seat(seat: int, unit_id: int) -> int:
	for other in selected_units.size():
		if other != seat and other < seats.size() and seats[other].get("active", false) and selected_units[other] == unit_id:
			return other
	return -1


func _unit_owned_by_seat(unit: Dictionary, seat: int) -> bool:
	if LANSession.active() and seat != LANSession.local_seat(): return false
	return (
		String(unit.get("side", "")) == "first"
		and int(unit.get("player", 1)) == seat + 1
	)


func _can_undo_move(unit_id: int) -> bool:
	return (
		unit_id != 0 and int(snapshot.get("undo_move_unit", 0)) == unit_id
		and not LANSession.active() and not snapshot.has("player_sight")
		and battle_visual_visibility.get("hidden_cells", []).is_empty()
		and not _unit_is_pending(unit_id)
	)


func _cancel(seat: int) -> void:
	PCAudio.play_cue("cancel")
	hud_seat = seat
	if bool(action_popups[seat].get("open", false)):
		var id := int(action_popups[seat].get("unit_id", 0))
		_close_action_popup(seat)
		if _can_undo_move(id):
			_submit("undo_move", id, 0, Vector2i.ZERO, 0, seat)
		return
	if selected_units[seat] != 0 and action_modes[seat] != "move":
		var actor := _unit_by_id(selected_units[seat])
		action_modes[seat] = "move"
		selected_abilities[seat] = 0
		if not actor.is_empty():
			seats[seat].cursor = Vector2i(int(actor.x), int(actor.y))
			board.set_seats(seats)
		board.set_selected(seat, selected_units[seat], "move")
		_update_highlights(seat)
		if not actor.is_empty():
			_show_unit(actor, seat)
		return
	if selected_units[seat] == 0:
		pinned_threat = 0
	_clear_unit_selection(seat)
	_show_no_selection(seat)


func _clear_unit_selection(seat: int) -> void:
	selected_units[seat] = 0
	route_readouts[seat] = Vector2i.ZERO
	action_modes[seat] = "move"
	attack_weapons[seat] = 0
	attack_weapon_copies[seat] = 0
	attack_weapon_actors[seat] = 0
	selected_abilities[seat] = 0
	board.set_selected(seat, 0, "move")
	board.set_highlights(seat, [])
	if board.has_method("set_destination_preview"):
		board.set_destination_preview(seat, {}, Vector2i.ZERO, [], "")


func _cycle_mode(seat: int, direction: int) -> void:
	if snapshot.get("deploying", false):
		return
	hud_seat = seat
	if _collecting_loot():
		_open_action_popup(seat, selected_units[seat])
		return
	var choices: Array[Dictionary] = [{"mode": "move"}]
	var selected := selected_units[seat]
	if selected != 0:
		if not _legal_attack_targets(selected, _attack_weapon(seat), _attack_weapon_copy(seat)).is_empty():
			choices.append({"mode": "attack"})
		choices.append_array(_ability_actions(_unit_by_id(selected)))
		if not _visible_target_tiles("talk", selected, 0).is_empty():
			choices.append({"mode": "talk"})
	var at := -1
	for index in choices.size():
		var choice := choices[index]
		if choice.mode == action_modes[seat] and int(choice.get("ability", 0)) == selected_abilities[seat]:
			at = index
			break
	var chosen := choices[wrapi(at + direction, 0, choices.size())]
	action_modes[seat] = chosen.mode
	selected_abilities[seat] = int(chosen.get("ability", 0))
	_focus_attack_target(seat)
	board.set_selected(seat, selected_units[seat], action_modes[seat])
	_update_highlights(seat)
	_refresh_selected_panel(seat)


func _cycle_unit_or_target(seat: int, direction: int) -> void:
	var mode := action_modes[seat]
	var actor := selected_units[seat]
	if actor == 0 or mode not in ["attack", "talk", "ability"]:
		_cycle_unit(seat, direction)
		return
	var actor_unit := _unit_by_id(actor)
	if actor_unit.is_empty() or _unit_finished(actor_unit):
		_clear_unit_selection(seat)
		_cycle_unit(seat, direction)
		return
	var targets: Array = (
		_legal_attack_targets(actor, _attack_weapon(seat), _attack_weapon_copy(seat)) if mode == "attack"
		else (_visible_target_tiles("ability", actor, _action_content(actor, seat, "ability")) if mode == "ability"
		else _visible_target_tiles("talk", actor, 0))
	)
	if targets.is_empty():
		return
	var cursor := Vector2i(seats[seat].cursor)
	var current := -1
	for index in targets.size():
		var unit: Dictionary = targets[index]
		if Vector2i(unit.x, unit.y) == cursor:
			current = index
			break
	if current < 0 and direction < 0:
		current = 0
	var target: Dictionary = targets[wrapi(current + direction, 0, targets.size())]
	seats[seat].cursor = Vector2i(target.x, target.y)
	board.set_seats(seats)
	_refresh_selected_panel(seat)


func _cycle_unit(seat: int, direction: int) -> void:
	if scouting:
		return
	hud_seat = seat
	var available: Array = []
	for unit: Dictionary in snapshot.get("units", []):
		if (
			unit.get("on_board", false)
			and _unit_owned_by_seat(unit, seat)
			and not _unit_finished(unit)
		):
			available.append(unit)
	if available.is_empty():
		return
	var current := -1
	for index in available.size():
		if int(available[index].id) == selected_units[seat]:
			current = index
			break
	if current < 0 and direction < 0:
		current = 0
	var chosen: Dictionary = available[wrapi(current + direction, 0, available.size())]
	action_modes[seat] = "move"
	selected_abilities[seat] = 0
	selected_units[seat] = int(chosen.id)
	seats[seat].cursor = Vector2i(int(chosen.x), int(chosen.y))
	board.set_seats(seats)
	board.set_selected(seat, selected_units[seat], action_modes[seat])
	_update_highlights(seat)
	_show_unit(chosen, seat)


func _action_content(unit: int, seat: int, mode: String) -> int:
	if mode == "attack":
		return _attack_weapon(seat)
	if mode == "ability":
		var abilities: Array = _unit_by_id(unit).get("abilities", [])
		return selected_abilities[seat] if selected_abilities[seat] in abilities else 0
	return 0


func _visible_target_tiles(mode: String, unit: int, content: int, copy := 0) -> Array:
	var tiles: Array = (session.query_tiles(mode, unit, content, copy) if copy != 0
		else session.query_tiles(mode, unit, content))
	return tiles.filter(
		func(tile: Dictionary) -> bool: return board.cell_is_visible(Vector2i(tile.x, tile.y))
	)


func _update_highlights(seat: int) -> void:
	if not session or seat >= selected_units.size() or selected_units[seat] == 0:
		if board:
			board.set_highlights(seat, [])
		return
	var mode := "deploy" if snapshot.get("deploying", false) else action_modes[seat]
	var style := mode
	var unit := selected_units[seat]
	var content_id := _action_content(unit, seat, mode)
	if mode == "ability":
		for ability: Dictionary in definitions.get("abilities", []):
			if int(ability.get("id", 0)) == content_id and ability.get("kind", "") == "restore":
				style = "restore"
				break
	var tiles: Array = (session.query_tiles(mode, unit, content_id) if mode in ["deploy", "move"]
		else _visible_target_tiles(mode, unit, content_id, _attack_weapon_copy(seat) if mode == "attack" else 0))
	board.set_highlights(seat, tiles, style)
	_update_move_route(seat)


func _update_move_route(seat: int) -> void:
	if board == null or seat >= seats.size():
		return
	var route: Array[Vector2i] = []
	var cost := 0
	var attack_targets: Array = []
	var id := selected_units[seat]
	if id != 0 and action_modes[seat] == "move" and not snapshot.get("deploying", false) and not scouting:
		var unit := _unit_by_id(id)
		var aim := Vector2i(seats[seat].cursor)
		if not unit.is_empty() and board.cell_is_visible(aim):
			var start := Vector2i(unit.x, unit.y)
			if start != aim and board.cell_is_visible(start):
				route.append(start)
				var plan: Dictionary = session.movement_plan(id, aim.x, aim.y)
				cost = int(plan.get("cost", 0))
				attack_targets = plan.get("attack_targets", [])
				for step: Dictionary in plan.get("tiles", []):
					var cell := Vector2i(step.x, step.y)
					if not board.cell_is_visible(cell):
						route.clear()
						break
					route.append(cell)
	if route.size() < 2:
		route.clear()
	route_readouts[seat] = Vector2i(route.size() - 1, cost) if not route.is_empty() else Vector2i.ZERO
	board.set_movement_route(seat, route)
	if board.has_method("set_destination_preview"):
		if route.is_empty():
			board.set_destination_preview(seat, {}, Vector2i.ZERO, [], "")
		else:
			var actor := _unit_by_id(id)
			var target_cells := attack_targets.filter(func(tile: Dictionary) -> bool:
				return board.cell_is_visible(Vector2i(tile.x, tile.y)))
			board.set_destination_preview(seat, actor, route.back(), target_cells,
				"%d / %d" % [cost, int(actor.get("movement", 0))])
	_update_context_help()


func _wait_selected(seat: int) -> void:
	if snapshot.get("deploying", false):
		return
	if _collecting_loot():
		_finish_collection()
		return
	hud_seat = seat
	var selected := selected_units[seat]
	if selected != 0:
		if _unit_is_pending(selected):
			_show_toast(_ui("player.toast.still_moving"))
			_update_context_help(seat)
			return
		var unit := _unit_by_id(selected)
		if not unit.is_empty() and not unit.get("has_acted", false):
			_submit("wait", selected)
			return
		_clear_unit_selection(seat)
	var submitted := 0
	for unit: Dictionary in snapshot.get("units", []):
		var unit_id := int(unit.get("id", 0))
		if (
			String(unit.get("side", "")) != "first"
			or not _unit_owned_by_seat(unit, seat)
			or not unit.get("on_board", false)
			or unit.get("has_acted", false)
			or _unit_is_pending(unit_id)
			or _selected_by_other_seat(seat, unit_id) >= 0
		):
			continue
		_submit("wait", unit_id)
		submitted += 1
	if submitted == 0:
		_show_toast(_ui("player.toast.no_ready", {
			"army": _control_colour_name(seat),
		}))
		_update_context_help(seat)
	else:
		_show_toast(_ui(
			"player.toast.finishing_one"
			if submitted == 1 else "player.toast.finishing_many",
			{"count": submitted}
		))


func _seed_cursors() -> void:
	for seat in min(2, seats.size()):
		for unit: Dictionary in snapshot.get("units", []):
			if unit.get("on_board", false) and _unit_owned_by_seat(unit, seat):
				seats[seat].cursor = Vector2i(int(unit.x), int(unit.y))
				break
	board.set_seats(seats)


func _visible_unit_at(cell: Vector2i) -> Dictionary:
	if board == null or not board.cell_is_visible(cell):
		return {}
	return board.unit_at(cell)


func _visible_enemy(cell: Vector2i) -> Dictionary:
	var unit := _visible_unit_at(cell)
	return unit if unit.get("side", "") == "second" else {}


func _threat_enemy(seat: int) -> Dictionary:
	if seat < 0 or seat >= seats.size() or not seats[seat].get("active", false):
		return {}
	return _visible_enemy(Vector2i(seats[seat].cursor))


func _toggle_threat(seat: int) -> void:
	if not _threat_available():
		return
	if seat < 0:
		seat = hud_seat
	var enemy := int(_threat_enemy(seat).get("id", 0))
	pinned_threat = 0 if enemy == pinned_threat else enemy
	_refresh_threat()


func _can_scout() -> bool:
	return (
		snapshot.get("deploying", false) and board != null and board.visible
		and not _dialogue_visible() and not _stage_overview_active()
		and not _management_visible() and not _session_menu_visible()
		and not (LANSession.active() and (not LANSession.connected or LANSession.game_paused or lan_waiting_for_host))
	)


func _update_scout_button() -> void:
	if scout_button == null:
		return
	scout_button.visible = _can_scout()
	scout_button.text = _ui("player.scout.back" if scouting else "player.scout.open")


func _toggle_scout(seat: int) -> void:
	if not _can_scout():
		return
	if seat < 0:
		seat = mobile_seat if OS.has_feature("android") else hud_seat
	scouting = not scouting
	for index in selected_units.size():
		_clear_unit_selection(index)
	_update_scout_button()
	if scouting: _scout_cell(seat)
	else: _show_no_selection(seat)


func _scout_cell(seat: int) -> void:
	hud_seat = seat
	var cell: Vector2i = seats[seat].cursor
	var visible: bool = board.cell_is_visible(cell)
	var unit: Dictionary = board.unit_at(cell) if visible else {}
	if not unit.is_empty():
		_show_unit(unit, seat)
		return
	unit_panel.show()
	inspected_unit = 0
	if unit_portrait != null: unit_portrait.hide()
	if unit_role_icon != null: unit_role_icon.hide()
	if inspect_button != null: inspect_button.hide()
	var index := cell.y * int(snapshot.width) + cell.x
	var kind := int(battle_terrain[index]) if index >= 0 and index < battle_terrain.size() else -1
	var kinds: Array = BoardView3D.TERRAIN_NAMES
	unit_name.text = _ui("map.terrain." + str(kinds[kind])) if visible and kind >= 0 and kind < kinds.size() else _ui("player.scout.covered")
	var move_cost: PackedByteArray = snapshot.get("move_cost", PackedByteArray())
	var cost := int(move_cost[index]) if index >= 0 and index < move_cost.size() else 1
	var elev := int(board.cell_elevation(cell)) if board != null and board.has_method("cell_elevation") else 0
	unit_stats.text = "%s %d   ·   Elev %d" % [_ui("player.hud.move"), cost, elev] if visible else ""
	_position_unit_panel({"x": cell.x, "y": cell.y}, seat)
	_update_context_help(seat)


func _reset_threat() -> void:
	pinned_threat = 0
	show_all_threats = false
	all_threats_revision = -1
	all_threats_tiles = []
	threat_query_unit = 0
	threat_query_tiles = []
	if board != null:
		board.set_threat_tiles([])
	if threat_button != null:
		threat_button.hide()


func _threat_available() -> bool:
	return (
		session != null and board != null and board.visible and snapshot.get("outcome", "") == "ongoing"
		and not _dialogue_visible() and not _stage_overview_active()
		and combat_board_snapshots.is_empty()
		and not (LANSession.active() and (not LANSession.connected or LANSession.game_paused or lan_waiting_for_host))
	)


func _refresh_threat() -> void:
	if board == null or threat_button == null:
		return
	var active := _threat_available()
	danger_button.visible = active and not OS.has_feature("android")
	danger_button.text = _ui("player.hud.danger") + " [G]"
	danger_button.set_pressed_no_signal(show_all_threats)
	var inspected := _threat_enemy(hud_seat) if active else {}
	var hovered := int(inspected.get("id", 0))
	var pinned := _unit_by_id(pinned_threat) if pinned_threat != 0 else {}
	if not pinned.get("on_board", false) or (not pinned.is_empty() and not board.cell_is_visible(Vector2i(pinned.x, pinned.y))):
		pinned_threat = 0
	var target := hovered
	if target == 0 and active and pinned_threat != 0:
		target = pinned_threat
	if target != threat_query_unit:
		threat_query_unit = target
		threat_query_tiles = [] if target == 0 else session.query_tiles("threat", target, 0)
	var visible_tiles: Array = []
	var visible_global: Array = []
	if active and show_all_threats:
		var rev: int = int(snapshot.get("activation_count", 0))
		if all_threats_revision != rev:
			all_threats_revision = rev
			all_threats_tiles = []
			var seen := {}
			for u: Dictionary in snapshot.get("units", []):
				if String(u.get("side", "")) != "second" or not u.get("on_board", false):
					continue
				if not board.cell_is_visible(Vector2i(int(u.x), int(u.y))):
					continue
				for tile: Dictionary in session.query_tiles("threat", int(u.id), 0):
					var key := Vector2i(int(tile.x), int(tile.y))
					if not seen.has(key):
						seen[key] = true
						all_threats_tiles.append(tile)
		for tile: Dictionary in all_threats_tiles:
			if board.cell_is_visible(Vector2i(int(tile.x), int(tile.y))):
				visible_global.append(tile)
	if target != 0:
		for tile: Dictionary in threat_query_tiles:
			if board.cell_is_visible(Vector2i(tile.x, tile.y)):
				visible_tiles.append(tile)
	board.set_threat_tiles(visible_tiles, visible_global)
	var show_button := active and unit_panel.visible and (hovered != 0 or pinned_threat != 0)
	if show_button:
		var clear := hovered == 0 or hovered == pinned_threat
		threat_button.text = _ui("player.hud.clear_threat" if clear else "player.hud.pin_threat")
	if threat_button.visible != show_button:
		threat_button.visible = show_button
		unit_panel.size.y = 0
		var subject := inspected if hovered != 0 else _unit_by_id(selected_units[hud_seat])
		if unit_panel.visible and not subject.is_empty():
			_position_unit_panel.call_deferred(subject, hud_seat)


func _show_unit(unit: Dictionary, seat := 0) -> void:
	hud_seat = seat
	unit_panel.visible = true
	inspected_unit = int(unit.get("id", 0))
	if inspect_button != null:
		inspect_button.visible = true
		inspect_button.text = _ui("player.hud.inspect") + (" [I]" if not OS.has_feature("android") else "")
	unit_name.text = String(unit.get("name", _ui("player.unit.unnamed")))
	if unit_role_icon != null:
		var role_tex: Texture2D = art.archetype_icon_texture(int(unit.get("archetype", 0)))
		unit_role_icon.texture = role_tex
		unit_role_icon.visible = role_tex != null
	var heading_colour := "#ff8a9a"
	if String(unit.get("side", "")) == "first":
		var player := clampi(int(unit.get("player", 1)), 1, 2)
		heading_colour = PLAYER_COLOURS[player - 1].to_html()
	var terrain_tag := ""
	var unit_x := int(unit.get("x", -1))
	var unit_y := int(unit.get("y", -1))
	if not snapshot.is_empty() and unit_x >= 0 and unit_y >= 0:
		var t_idx := unit_y * int(snapshot.get("width", 0)) + unit_x
		if t_idx >= 0 and t_idx < battle_terrain.size():
			var t_kind := int(battle_terrain[t_idx])
			if t_kind >= 0 and t_kind < BoardView3D.TERRAIN_NAMES.size():
				terrain_tag = "   ·   " + _ui("map.terrain." + str(BoardView3D.TERRAIN_NAMES[t_kind]))
	unit_stats.text = (
		"[color=%s][b]%s %d/%d[/b][/color]   " % [
			heading_colour, _ui("player.hud.hp"), unit.health, unit.maximum_health
		]
		+ "%s %d   %s %d–%d   " % [
			_ui("player.hud.move"), unit.movement,
			_ui("player.hud.range"), unit.minimum_reach, unit.maximum_reach
		]
		+ (
			"[color=#718896]%s[/color]" % _ui("player.hud.done")
			if unit.get("has_acted", false)
			else "[color=#72e08f]%s[/color]" % _ui("player.hud.ready")
		)
		+ terrain_tag
	)
	var health_after := {}
	var ability_area: Array = []
	if action_modes[seat] == "attack" and selected_units[seat] != 0:
		var target := _visible_unit_at(Vector2i(seats[seat].cursor))
		if not target.is_empty():
			var forecast := _forecast_attack(selected_units[seat], int(target.id), _attack_weapon(seat), _attack_weapon_copy(seat))
			if bool(forecast.get("available", false)):
				health_after[int(target.id)] = int(forecast.target_health_after)
				unit_name.text = String(target.get("name", _ui("player.unit.unnamed")))
				var dmg := maxi(0, int(target.health) - int(forecast.target_health_after))
				var ko_tag := "  [color=#ff6b7b][b]KO[/b][/color]" if int(forecast.target_health_after) == 0 else ""
				unit_stats.text = "%s %d → %d (-%d)   %s %d%%%s" % [
					_ui("player.hud.hp"), int(target.health), int(forecast.target_health_after), dmg,
					_ui("player.hud.hit"), int(forecast.hit_chance), ko_tag
				]
				if int(forecast.hit_chance) < 100:
					unit_stats.text += "  " + _ui("player.hud.on_hit")
				if forecast.has("weapon_uses"):
					unit_stats.text += "  ·  " + _ui("player.pack.weapon_uses", {"uses": int(forecast.weapon_uses)})
				var role_damage := int(forecast.get("role_damage", 0))
				if role_damage != 0:
					unit_stats.text += "  " + _ui("player.hud.role_damage", {"damage": "%+d" % role_damage})
				if bool(forecast.counter):
					var actor := _unit_by_id(selected_units[seat])
					health_after[selected_units[seat]] = int(forecast.attacker_health_after)
					var c_ko := "  [color=#ff6b7b][b]KO[/b][/color]" if int(forecast.attacker_health_after) == 0 else ""
					unit_stats.text += "\n%s  %s %d → %d  (%d%%)%s" % [
						_ui("player.hud.counter"), _ui("player.hud.hp"), int(actor.health),
						int(forecast.attacker_health_after), int(forecast.counter_chance), c_ko
					]
					if forecast.has("counter_uses"):
						unit_stats.text += "  ·  " + _ui("player.pack.weapon_uses", {"uses": int(forecast.counter_uses)})
					var counter_role_damage := int(forecast.get("counter_role_damage", 0))
					if counter_role_damage != 0:
						unit_stats.text += "  " + _ui("player.hud.role_damage", {"damage": "%+d" % counter_role_damage})
				else:
					unit_stats.text += "\n[color=#72e08f]NO COUNTER[/color]"
	elif action_modes[seat] == "ability" and selected_units[seat] != 0:
		var aim := Vector2i(seats[seat].cursor)
		var ability := _action_content(selected_units[seat], seat, "ability")
		if ability != 0 and board.cell_is_visible(aim):
			var plan: Dictionary = session.ability_plan(selected_units[seat], ability, aim.x, aim.y)
			var footprint: Array = plan.get("area", [])
			ability_area = footprint.filter(
				func(tile: Dictionary) -> bool: return board.cell_is_visible(Vector2i(tile.x, tile.y))
			)
			var effects: Dictionary = plan.get("effects", {})
			var focus := {}
			var hit_count := 0
			for id in effects:
				var target := _unit_by_id(int(id))
				if target.is_empty() or not board.cell_is_visible(Vector2i(target.x, target.y)):
					continue
				hit_count += 1
				health_after[int(id)] = int(effects[id].health_after)
				if focus.is_empty() or Vector2i(target.x, target.y) == aim:
					focus = target
			if not focus.is_empty():
				var hit := int(effects[int(focus.id)].hit_chance)
				unit_name.text = String(focus.get("name", _ui("player.unit.unnamed"))) + ((" (+%d)" % (hit_count - 1)) if hit_count > 1 else "")
				unit_stats.text = "%s %d → %d   %s %d%%" % [
					_ui("player.hud.hp"), int(focus.health), health_after[int(focus.id)],
					_ui("player.hud.hit"), hit,
				]
				if hit < 100:
					unit_stats.text += "  " + _ui("player.hud.on_hit")
	if inspect_expanded:
		unit_stats.text += "\n%s" % _inspect_details(unit)
		if unit_portrait != null and int(unit.id) != unit_portrait_id:
			unit_portrait.texture = _unit_bust(unit)
			unit_portrait_id = int(unit.id)
	if unit_portrait != null: unit_portrait.visible = inspect_expanded
	board.set_attack_forecast(health_after)
	board.set_ability_area(seat, ability_area)
	_position_unit_panel(unit, seat)
	_update_context_help(seat)


func _toggle_inspect() -> void:
	var unit := _unit_by_id(inspected_unit)
	if unit.is_empty():
		return
	inspect_expanded = not inspect_expanded
	_show_unit(unit, hud_seat)


func _on_unit_panel_input(event: InputEvent) -> void:
	if event is InputEventScreenTouch:
		if event.pressed:
			unit_panel.set_meta("touch_started", true)
		elif not event.canceled and bool(unit_panel.get_meta("touch_started", false)):
			unit_panel.set_meta("touch_started", false)
			_toggle_inspect()
		else:
			unit_panel.set_meta("touch_started", false)


func _inspect_details(unit: Dictionary) -> String:
	var lines := PackedStringArray([_ui("player.hud.inspect_stats", {
		"attack": unit.get("attack", 0), "defense": unit.get("defense", 0),
		"accuracy": unit.get("accuracy", 0), "avoid": unit.get("avoid", 0),
	})])
	var role := String(unit.get("role_name", ""))
	if not role.is_empty():
		if unit.has("level"):
			role += " · " + _ui("player.hud.inspect_level", {"level": unit.level})
		lines.insert(0, role.replace("[", "[lb]"))
	var weapons: Array = unit.get("weapons", [])
	if not weapons.is_empty():
		var weapon := _weapon_name(int(weapons.front()))
		for entry: Dictionary in unit.get("pack_entries", []):
			if entry.get("equipped", false) and entry.has("uses"):
				weapon += " · " + _ui("player.pack.weapon_uses", {"uses": int(entry.uses)})
				break
		lines.append(weapon.replace("[", "[lb]"))
	var abilities := PackedStringArray()
	for ability: Dictionary in definitions.get("abilities", []):
		if int(ability.get("id", 0)) in unit.get("abilities", []):
			abilities.append(str(ability.get("name", "")).replace("[", "[lb]"))
	if not abilities.is_empty():
		lines.append(" · ".join(abilities))
	return "\n".join(lines)


func _unit_bust(unit: Dictionary) -> Texture2D:
	if graphics_profile != "pixel":
		var authored_portrait: Texture2D = art.character_portrait_texture(unit)
		if authored_portrait != null:
			return authored_portrait
	var frame := art.character_frame(unit)
	var bust := AtlasTexture.new()
	bust.atlas = art.character_frame_texture(frame)
	var cell := Vector2(frame.cell_size)
	var cols := maxi(1, int(frame.get("columns", 1)))
	var idx := int(frame.get("frame", 0))
	var origin := Vector2(float(idx % cols) * cell.x, float(idx / cols) * cell.y)
	bust.region = Rect2(origin, cell * Vector2(1.0, 0.68))
	return bust


func _show_no_selection(seat: int) -> void:
	hud_seat = seat
	unit_panel.visible = false
	inspected_unit = 0
	inspect_expanded = false
	if inspect_button != null: inspect_button.hide()
	unit_name.text = ""
	if unit_role_icon != null: unit_role_icon.hide()
	unit_stats.text = ""
	if board != null:
		board.set_attack_forecast({})
		board.set_ability_area(seat, [])
	_update_controller_label()
	_update_context_help(seat)


func _refresh_selected_panel(seat := -1) -> void:
	if seat < 0:
		seat = hud_seat
	seat = clampi(seat, 0, selected_units.size() - 1)
	var unit := _unit_by_id(selected_units[seat])
	if not unit.is_empty():
		_show_unit(unit, seat)
	else:
		var enemy := _threat_enemy(seat)
		if enemy.is_empty():
			_show_no_selection(seat)
		else:
			_show_unit(enemy, seat)


func _update_context_help(seat := -1) -> void:
	if help_label == null:
		return
	if _dialogue_visible():
		help_label.text = ""
		if help_panel != null:
			help_panel.visible = false
		return
	if seat < 0:
		seat = hud_seat
	seat = clampi(seat, 0, selected_units.size() - 1)
	if OS.has_feature("android"):
		help_label.text = ""
		if help_panel != null:
			help_panel.visible = false
		return
	help_label.text = _context_help_text(seat)
	if help_panel != null:
		help_panel.visible = not help_label.text.is_empty()


func _context_help_text(seat: int) -> String:
	if snapshot.is_empty():
		return _help_text()
	var use_kb := last_input_was_keyboard and not OS.has_feature("android")
	var confirm: String = "Enter/Click" if use_kb else controls.label("confirm")
	var cancel: String = "Esc/RMB" if use_kb else controls.label("cancel")
	var next_action: String = "Tab" if use_kb else controls.label("next_action")
	var finish: String = "F" if use_kb else controls.label("end_turn")
	var menu: String = "B" if (use_kb and snapshot.get("deploying", false)) else ("Esc" if use_kb else controls.label("menu"))
	if scouting:
		return "[b]%s[/b]  %s     [b]%s[/b]  %s" % [
			cancel, _ui("player.hud.back"),
			"T / G" if use_kb else controls.label("confirm"), _ui("player.hud.pin_threat"),
		]
	if _collecting_loot(): return _ui("player.pack.collection_help")
	if String(snapshot.get("active_side", "")) != "first":
		return "[color=#ff5267][b]%s[/b][/color]     %s" % [
			_ui("player.hud.enemy_turn"), _ui("player.hud.enemy_pacing", {
				"confirm": _help_badge("Enter" if use_kb else confirm, "a8e2ff"),
				"cancel": _help_badge("Esc" if use_kb else cancel, "ffc3a8"),
			}),
		]
	if bool(action_popups[seat].get("open", false)):
		return ""
	var selected := selected_units[seat]
	if selected == 0:
		var final_hint := "%s  %s" % [_help_badge(finish, "f4d491"), _ui("player.hud.finish")]
		if snapshot.get("deploying", false):
			final_hint = "%s  %s" % [_help_badge(menu, "f4d491"), _ui("player.hud.begin")]
		return (
			"%s  %s     %s" % [
				_help_badge(confirm, PLAYER_COLOURS[seat].to_html(false)),
				_ui("player.hud.select"), final_hint,
			]
		)
	var unit := _unit_by_id(selected)
	if _unit_is_pending(selected):
		return "[color=#69d9ff][b]%s[/b][/color]" % _ui("player.hud.moving")
	if not unit.is_empty() and unit.get("has_acted", false):
		return "[color=#718896][b]%s[/b][/color]" % _ui("player.hud.done")
	if snapshot.get("deploying", false):
		return "[b]%s[/b]  %s     [b]%s[/b]  %s     [b]%s[/b]  %s" % [
			confirm, _ui("player.hud.place"),
			cancel, _ui("player.hud.back"),
			menu, _ui("player.hud.begin"),
		]
	var mode := action_modes[seat]
	var action := (
		_selected_action_text(seat)
		if mode in MODES else _ui("player.hud.confirm")
	)
	var route_cost := _route_cost_text(seat)
	if not route_cost.is_empty():
		action += " · " + route_cost
	return (
		"%s  %s     " % [_help_badge(confirm, "a8e2ff"), action]
		+ "%s  %s     %s  %s     %s  %s" % [
			_help_badge(next_action, "e5edaf"), _ui("player.hud.action_button"),
			_help_badge(cancel, "ffc3a8"), _ui("player.hud.back"),
			_help_badge(finish, "f4d491"), _ui("player.hud.finish"),
		]
	)


func _help_badge(label: String, colour: String) -> String:
	return "[bgcolor=#263745][color=#%s][b] %s [/b][/color][/bgcolor]" % [colour, label.replace("[", "[lb]")]


func _route_cost_text(seat: int) -> String:
	var route := route_readouts[seat]
	if action_modes[seat] != "move" or route.y <= 0:
		return ""
	return _ui("player.hud.route_cost", {"steps": route.x, "cost": route.y})


func _unit_by_id(id: int) -> Dictionary:
	for unit: Dictionary in snapshot.get("units", []):
		if int(unit.id) == id:
			return unit
	return {}


func _update_initiative() -> void:
	if initiative_label == null:
		return
	var names := PackedStringArray()
	var visible_units: Array[Dictionary] = []
	if (
		board != null and board.visible
		and snapshot.has("upcoming_initiative")
		and combat_board_snapshots.is_empty() and not _dialogue_visible()
	):
		for id: int in snapshot.get("upcoming_initiative", []):
			var unit := _unit_by_id(id)
			if unit.get("on_board", false) and board.cell_is_visible(Vector2i(unit.x, unit.y)):
				names.append(str(unit.name))
				visible_units.append(unit)
				if visible_units.size() == (4 if OS.has_feature("android") else 8):
					break
	var line := "" if names.is_empty() else _ui("player.hud.upcoming_initiative", {
		"names": "  ›  ".join(names),
	})
	if initiative_label.text != line:
		initiative_label.text = line
		initiative_label.tooltip_text = line
	var show_preview := not line.is_empty()
	var signature := str(visible_units.map(func(unit: Dictionary): return [unit.id, unit.health, unit.name]))
	if initiative_signature != signature:
		initiative_signature = signature
		_preview_initiative_unit(0)
		for child: Node in initiative_bar.get_children():
			if child != initiative_label:
				initiative_bar.remove_child(child)
				child.queue_free()
		for unit in visible_units:
			var chip := Button.new()
			chip.focus_mode = Control.FOCUS_NONE
			chip.custom_minimum_size = Vector2(45, 44)
			chip.expand_icon = true
			chip.icon = _unit_bust(unit)
			chip.tooltip_text = "%s · %d/%d HP" % [unit.name, unit.health, unit.maximum_health]
			var trim: Color = Color("ff8a9a") if unit.side == "second" else PLAYER_COLOURS[clampi(int(unit.player) - 1, 0, 1)]
			chip.add_theme_stylebox_override("normal", _panel(Color("162333"), 5, trim, 3))
			chip.add_theme_stylebox_override("hover", _panel(Color("22354a"), 5, trim.lightened(0.22), 3))
			chip.add_theme_stylebox_override("pressed", _panel(Color("2d4259"), 5, trim.lightened(0.32), 3))
			chip.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST if graphics_profile == "pixel" else CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
			chip.pressed.connect(_focus_initiative_unit.bind(int(unit.id)))
			chip.mouse_entered.connect(_preview_initiative_unit.bind(int(unit.id)))
			chip.mouse_exited.connect(_preview_initiative_unit.bind(0))
			initiative_bar.add_child(chip)
			var health := ColorRect.new()
			health.color = trim
			health.mouse_filter = Control.MOUSE_FILTER_IGNORE
			health.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_WIDE)
			health.anchor_right = float(unit.health) / maxf(float(unit.maximum_health), 1.0)
			health.offset_top = -3
			chip.add_child(health)
	initiative_bar.visible = show_preview
	if initiative_label.visible != show_preview:
		initiative_label.visible = show_preview
		if OS.has_feature("android"):
			_layout_mobile_controls()


func _preview_initiative_unit(id: int) -> void:
	if board is GrandleonBoardView3D:
		board.initiative_preview_unit = id


func _focus_initiative_unit(id: int) -> void:
	var unit := _unit_by_id(id)
	if unit.is_empty() or seats.is_empty():
		return
	var cell := Vector2i(unit.x, unit.y)
	if not board.cell_is_visible(cell):
		return
	seats[hud_seat].cursor = cell
	board.set_seats(seats)
	_show_unit(unit, hud_seat)


func _on_turn_chip_input(event: InputEvent) -> void:
	if not (event is InputEventScreenTouch) or seats.is_empty():
		return
	if event.pressed:
		turn_label.set_meta("touch_started", true)
		return
	var started := bool(turn_label.get_meta("touch_started", false))
	turn_label.set_meta("touch_started", false)
	if event.canceled or not started:
		return
	var unit_id := int(snapshot.get("active_unit_id", 0))
	if unit_id == 0:
		unit_id = selected_units[hud_seat]
	if unit_id == 0:
		for unit: Dictionary in snapshot.get("units", []):
			if _unit_owned_by_seat(unit, hud_seat) and unit.get("on_board", false) and not _unit_finished(unit):
				unit_id = int(unit.id)
				break
	_focus_initiative_unit(unit_id)
	var unit := _unit_by_id(unit_id)
	if not unit.is_empty() and board.has_method("pan_view"):
		var cell := Vector2i(unit.x, unit.y)
		if board.cell_is_visible(cell):
			board.pan_view(board.size * 0.5 - board.screen_position_for_ground(cell))


func _update_status() -> void:
	if snapshot.is_empty():
		return
	var phase := _ui("player.hud.phase.deploy") if snapshot.get("deploying", false) else (
		_ui("player.hud.phase.team")
		if String(snapshot.active_side) == "first" else _ui("player.hud.phase.enemy")
	)
	turn_label.text = _ui("player.hud.round", {
		"round": int(snapshot.round) + 1,
		"phase": phase,
	})
	turn_label.add_theme_color_override(
		"font_color",
		Color("69d9ff") if String(snapshot.active_side) == "first" else Color("ff7182")
	)
	var ready := 0
	var deployed := 0
	for unit: Dictionary in snapshot.get("units", []):
		if _unit_owned_by_seat(unit, hud_seat) and unit.get("on_board", false):
			deployed += 1
			if not _unit_finished(unit): ready += 1
	ready_button.visible = deployed > 0 and not OS.has_feature("android") and not snapshot.has("upcoming_initiative") and not snapshot.get("deploying", false)
	ready_button.text = _ui("player.hud.ready_count", {"ready": ready, "total": deployed})
	_update_objective_banner()
	_update_initiative()
	status_label.text = _ui("player.pack.collection_help") if _collecting_loot() else phase
	_update_context_help()


func _update_objective_banner() -> void:
	if objective_label == null:
		return
	var summary := ""
	for obj: Dictionary in definitions.get("objectives", []):
		if str(obj.get("side", "")) != "first":
			continue
		var label := str(obj.get("name", "")).strip_edges()
		var kind := str(obj.get("kind", ""))
		if kind == "survive_rounds" and int(obj.get("round_count", 0)) > 0:
			var cur := mini(int(snapshot.get("round", 0)) + 1, int(obj.round_count))
			summary = "%s (%d/%d)" % [label if not label.is_empty() else "Survive", cur, int(obj.round_count)]
		elif not label.is_empty():
			summary = label
		if not summary.is_empty():
			break
	objective_label.text = summary
	objective_label.visible = not summary.is_empty() and not OS.has_feature("android")


func _show_dialogue_line() -> void:
	if dialogue_index < 0 or dialogue_index >= dialogue_lines.size():
		dialogue_layer.visible = false
		if conversation_backdrop != null:
			conversation_backdrop.clear()
		_update_context_help()
		return
	var line: Dictionary = dialogue_lines[dialogue_index]
	PCAudio.play_cue("dialogue")
	dialogue_layer.visible = true
	if help_panel != null:
		help_panel.visible = false
	dialogue_speaker.text = String(line.get("speaker", ""))
	dialogue_text.text = String(line.get("text", ""))
	dialogue_text.get_v_scroll_bar().value = 0
	dialogue_portrait.hide()
	dialogue_portrait.texture = null
	_update_dialogue_hint()
	if line.has("battle_rewards"):
		dialogue_speaker.text = _ui("player.result.battle_rewards")
		dialogue_text.clear()
		dialogue_text.push_table(3)
		for column in 3:
			dialogue_text.set_table_column_expand(column, true, [4, 2, 5][column])
		for reward: Dictionary in line.battle_rewards:
			_draw_reward_cell(str(reward.name), Color("e9f0f4"))
			var xp := _ui("player.result.xp_reward", {"name": "", "xp": reward.xp}).strip_edges()
			_draw_reward_cell(xp, Color("9ce5c5"))
			var level := _ui("player.result.level_reward", {"level": reward.level}) if reward.leveled_up else ""
			_draw_reward_cell(level, Color("ffd582"))
		dialogue_text.pop()
		conversation_backdrop.clear()
		_set_dialogue_backdrop(0)
		return
	var backdrop_selection := backdrop_pack_resolver.resolve_for_conversation(
		line.get("dialogue_id", 0), int(line.get("backdrop", 0)),
		bool(line.get("over_board", false)), snapshot, battle_terrain,
		line.get("scene_cast", []), int(line.get("subject_unit_id", 0)),
		battle_terrain_features, battle_route_identity
	)
	var layered: bool = (
		conversation_backdrop != null
		and conversation_backdrop.present(backdrop_selection)
	)
	_set_dialogue_backdrop(int(line.get("backdrop", 0)), layered)
	if line.has("archetype"):
		var authored_portrait: Texture2D = (
			art.character_portrait_texture(line) if graphics_profile != "pixel" else null
		)
		if authored_portrait != null:
			dialogue_portrait.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
			dialogue_portrait.texture = authored_portrait
			dialogue_portrait.show()
		else:
			var portrait_frame := art.character_frame(line, "idle")
			var portrait := AtlasTexture.new()
			portrait.atlas = art.character_frame_texture(portrait_frame)
			var portrait_size: Vector2i = portrait_frame.cell_size
			portrait.region = Rect2(Vector2.ZERO, Vector2(portrait_size))
			if portrait.atlas != null:
				dialogue_portrait.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS if portrait_size.y >= 128 and graphics_profile != "pixel" else CanvasItem.TEXTURE_FILTER_NEAREST
				dialogue_portrait.texture = portrait
				dialogue_portrait.show()


func _draw_reward_cell(value: String, tint: Color) -> void:
	dialogue_text.push_cell()
	dialogue_text.set_cell_padding(Rect2(0, 3, 12, 3))
	dialogue_text.push_color(tint)
	dialogue_text.add_text(value)
	dialogue_text.pop()
	dialogue_text.pop()


func _set_dialogue_backdrop(index: int, layered := false) -> void:
	var washes := [
		Color(0.005, 0.009, 0.016, 0.68),
		Color(0.10, 0.045, 0.03, 0.72),
		Color(0.015, 0.04, 0.075, 0.72),
		Color(0.015, 0.07, 0.045, 0.72),
		Color(0.11, 0.045, 0.08, 0.72),
		Color(0.015, 0.075, 0.10, 0.72),
		Color(0.018, 0.012, 0.075, 0.72),
		Color(0.055, 0.025, 0.075, 0.72),
	]
	dialogue_shade.color = (
		Color(0.004, 0.008, 0.014, 0.16)
		if layered else washes[clampi(index, 0, washes.size() - 1)]
	)


func _update_dialogue_hint() -> void:
	if dialogue_hint == null or dialogue_text == null: return
	var scroll := dialogue_text.get_v_scroll_bar()
	var more := _dialogue_visible() and scroll.page > 0 and scroll.value + scroll.page < scroll.max_value - 1
	var hint := _ui("player.touch.tap_continue") if OS.has_feature("android") else _ui("player.dialogue.continue", {"confirm": controls.label("confirm")})
	dialogue_hint.text = hint + ("  ▼" if more else "")


func _next_dialogue_page() -> bool:
	var lines := dialogue_text.get_line_count()
	var scroll := dialogue_text.get_v_scroll_bar()
	var end := scroll.value + scroll.page
	if scroll.page <= 0 or end >= scroll.max_value - 1: return false
	# Start at the first partially visible line; a tall table or inline image
	# may instead span several full pages by itself.
	var next := end
	if dialogue_lines[dialogue_index].has("battle_rewards"):
		var row_height := dialogue_text.get_theme_font("normal_font").get_height(dialogue_text.get_theme_font_size("normal_font_size"))
		next -= minf(row_height, scroll.page * 0.25)
	for line in lines:
		var top := dialogue_text.get_line_offset(line)
		if top <= scroll.value + 1: continue
		if top + dialogue_text.get_line_height(line) > end:
			next = minf(top, end)
			break
	scroll.value = next
	return true


func _advance_dialogue(skip_remaining := false) -> void:
	if not _dialogue_visible() or (not skip_remaining and _next_dialogue_page()):
		return
	dialogue_index = dialogue_lines.size() if skip_remaining else dialogue_index + 1
	if dialogue_index >= dialogue_lines.size():
		dialogue_lines.clear()
		dialogue_index = -1
		dialogue_layer.visible = false
		if conversation_backdrop != null:
			conversation_backdrop.clear()
		_show_pending_management()
		_maybe_show_campaign_result()
		_update_context_help()
	else:
		_show_dialogue_line()


func _dialogue_visible() -> bool:
	return dialogue_layer != null and dialogue_layer.visible


func _show_toast(message: String) -> void:
	toast_label.text = message
	_position_toast()
	if toast_tween and toast_tween.is_running():
		toast_tween.kill()
	toast_label.modulate.a = 1.0
	toast_tween = create_tween()
	toast_tween.tween_interval(1.8)
	toast_tween.tween_property(toast_label, "modulate:a", 0.0, 0.45)


func _position_toast() -> void:
	if toast_label == null:
		return
	if OS.has_feature("android"):
		var safe := MobileLayout.current_rect(get_viewport()).grow(-16)
		var density := MobileLayout.units_per_dp(get_viewport())
		toast_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		toast_label.size = Vector2(safe.size.x * 0.8, 0)
		toast_label.size.y = maxf(48 * density, toast_label.get_minimum_size().y)
		var left := safe.get_center().x - toast_label.size.x * 0.5
		var top := safe.position.y + 48 * density + 28
		var bottom := safe.end.y - toast_label.size.y - 48 * density - 28
		var positions: Array[Vector2] = [Vector2(left, top), Vector2(left, bottom)]
		toast_label.position = _best_overlay_position(toast_label.size, positions, safe.get_center(), hud_seat, toast_label)
		return
	var width := toast_label.size.x
	var height := toast_label.size.y
	var candidates: Array[Vector2] = [
		Vector2((1920.0 - width) * 0.5, 68.0),
		Vector2((1920.0 - width) * 0.5, 1064.0 - height),
		Vector2(16.0, 1064.0 - height),
		Vector2(1904.0 - width, 1064.0 - height),
	]
	toast_label.position = _best_overlay_position(
		toast_label.size, candidates, Vector2(960, 540), hud_seat, toast_label
	)


func _show_fatal(message: String) -> void:
	var safe_message := message.replace("[", "[lb]").replace("]", "[rb]")
	status_label.text = _ui("player.error.cannot_start")
	if turn_label != null:
		turn_label.text = _ui("player.error.cannot_start")
		turn_label.add_theme_color_override("font_color", Color("ff7182"))
	unit_panel.visible = true
	unit_name.text = _ui("player.error.client")
	var return_hint := _ui("player.session.main_menu") if OS.has_feature("android") else "Esc — %s" % _ui("player.session.main_menu")
	unit_stats.text = "[color=#ff7182]%s[/color]\n[color=#a9bdc9]%s[/color]" % [safe_message, return_hint]
	_show_toast(message)


func _help_text() -> String:
	return "[color=#69d9ff][b]%s[/b][/color]  %s" % [
		controls.label("confirm"), _ui("player.hud.select")
	]


func _ui(message_id: String, values: Dictionary = {}) -> String:
	return Localization.text(message_id, values)


func _state_text(state: String) -> String:
	return _ui("player.state.%s" % state)


func _action_text(action: String) -> String:
	return _ui("player.action.%s" % action)


func _localized_runtime_warning(message: String) -> String:
	var message_id: String = {
		"CONTROL PROFILE / UNAVAILABLE / DEFAULTS ACTIVE": "player.warning.controls_unavailable",
		"CONTROL PROFILE / INVALID / DEFAULTS ACTIVE": "player.warning.controls_invalid",
		"CONTROL PROFILE / INCOMPLETE / DEFAULTS ACTIVE": "player.warning.controls_incomplete",
		"CONTROL PROFILE / AMBIGUOUS / DEFAULTS ACTIVE": "player.warning.controls_ambiguous",
		"BUILT-IN GRAPHICS PROFILE IS INVALID": "player.warning.graphics_builtin",
		"GRAPHICS OVERRIDE COULD NOT BE READ": "player.warning.graphics_unreadable",
		"GRAPHICS OVERRIDE CONTRACT IS INCOMPATIBLE": "player.warning.graphics_incompatible",
		"DISPLAY SETTINGS COULD NOT BE RECOVERED": "player.warning.display_recovery_failed",
		"PREVIOUS DISPLAY SETTINGS RESTORED": "player.warning.display_restored",
		"PREVIOUS DISPLAY SETTINGS IN USE": "player.warning.display_previous",
		"DISPLAY SETTINGS WERE IGNORED": "player.warning.display_ignored",
		"DISPLAY SETTINGS WERE NOT SAVED": "player.warning.display_not_saved",
		"DISPLAY SETTINGS COULD NOT BE RESET": "player.warning.display_not_reset",
	}.get(message, "")
	return _ui(message_id) if not message_id.is_empty() else message


func _bind_font_size(control: Control, key: String, base: int) -> void:
	var authored_base := base
	if OS.has_feature("android"):
		base = maxi(base, roundi(16 * MobileLayout.units_per_dp(get_viewport())))
	var keys: Array[String] = [key]
	if OS.has_feature("android") and control is RichTextLabel and key == "normal_font_size":
		keys.append_array(["bold_font_size", "italics_font_size", "bold_italics_font_size", "mono_font_size"])
	for font_key: String in keys:
		font_size_bindings.append({"control": control, "key": font_key, "base": base, "authored_base": authored_base})
		control.add_theme_font_size_override(StringName(font_key), roundi(float(base) * text_scale))


func _label(value: String, size: int, colour: Color) -> Label:
	var label := Label.new()
	if size >= 24: label.theme_type_variation = &"HeadingLabel"
	label.text = value
	_bind_font_size(label, "font_size", size)
	label.add_theme_color_override("font_color", colour)
	label.add_theme_color_override("font_shadow_color", Color(0, 0, 0, 0.7))
	label.add_theme_constant_override("shadow_offset_x", 2)
	label.add_theme_constant_override("shadow_offset_y", 2)
	return label


func _uses_bronze_trim() -> bool:
	var campaign_style := String(snapshot.get("style", "")).to_lower()
	if not campaign_style.is_empty():
		return campaign_style != "scifi" and campaign_style != "modern" and campaign_style != "voxel"
	return true


func _active_gamepad_device() -> int:
	for device: Variant in device_to_seat:
		if int(device_to_seat[device]) == hud_seat:
			return int(device)
	var devices := Input.get_connected_joypads()
	return int(devices[0]) if not devices.is_empty() else -1


func _panel(
	colour: Color, radius: int, border: Color, compact_padding := -1
) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = colour
	style.corner_radius_top_left = radius
	style.corner_radius_top_right = radius
	style.corner_radius_bottom_left = radius
	style.corner_radius_bottom_right = radius
	style.border_width_left = 1
	style.border_width_top = 2
	style.border_width_right = 1
	style.border_width_bottom = 2
	style.border_color = border.lerp(Color("c4a16b"), 0.45) if _uses_bronze_trim() else border
	style.shadow_color = Color(0, 0, 0, 0.40)
	style.shadow_size = 5
	style.shadow_offset = Vector2(0, 3)
	style.content_margin_left = 22 if compact_padding < 0 else compact_padding
	style.content_margin_top = 16 if compact_padding < 0 else compact_padding
	style.content_margin_right = 22 if compact_padding < 0 else compact_padding
	style.content_margin_bottom = 16 if compact_padding < 0 else compact_padding
	return style


func _create_mobile_controls() -> void:
	var layer := CanvasLayer.new()
	layer.layer = 60
	add_child(layer)
	mobile_bar = PanelContainer.new()
	mobile_bar.add_theme_stylebox_override("panel", _panel(Color(0.018, 0.032, 0.052, 0.95), 12, Color("b69a60"), 8))
	layer.add_child(mobile_bar)
	mobile_context_row = HBoxContainer.new()
	mobile_context_row.add_theme_constant_override("separation", 12)
	mobile_bar.add_child(mobile_context_row)
	mobile_menu_panel = PanelContainer.new()
	mobile_menu_panel.add_theme_stylebox_override("panel", _panel(Color(0.018, 0.032, 0.052, 0.88), 12, Color("b69a60"), 6))
	layer.add_child(mobile_menu_panel)
	mobile_menu_row = HBoxContainer.new()
	mobile_menu_row.add_theme_constant_override("separation", 8)
	mobile_menu_panel.add_child(mobile_menu_row)
	for action in ["cancel", "actions", "confirm", "wait", "end_turn", "seat", "next_ready", "danger", "rotate", "menu"]:
		var button := Button.new()
		button.visible = false
		button.pressed.connect(_mobile_action.bind(action))
		_style_touch_button(button, action)
		(mobile_menu_row if action in ["menu", "seat", "next_ready", "danger", "rotate"] else mobile_context_row).add_child(button)
		mobile_buttons[action] = button
	get_viewport().size_changed.connect(_layout_mobile_controls)
	_layout_mobile_controls()


func _style_touch_button(button: Button, kind: String) -> void:
	var trim := Color("7eb6d8")
	var background := Color("1c354c")
	match kind:
		"confirm":
			trim = Color("f2c864")
			background = Color("6b4b18")
		"end_turn":
			trim = Color("d89572")
			background = Color("2b303f")
		"end_turn_confirm":
			trim = Color("ffbe52")
			background = Color("993818")
		"danger_active":
			trim = Color("ff8878")
			background = Color("7f2228")
		"cancel":
			trim = Color("93a2ad")
			background = Color("222e38")
		"menu", "seat":
			trim = Color("89b0cb")
			background = Color("192d40")
	button.add_theme_stylebox_override("normal", _panel(background, 9, trim, 8))
	button.add_theme_stylebox_override("hover", _panel(background.lightened(0.14), 9, trim.lightened(0.10), 8))
	button.add_theme_stylebox_override("pressed", _panel(trim.darkened(0.38), 9, trim.lightened(0.24), 8))


func _mobile_ready_count() -> int:
	var count := 0
	for unit: Dictionary in snapshot.get("units", []):
		if _unit_owned_by_seat(unit, mobile_seat) and unit.get("on_board", false) and not _unit_finished(unit):
			count += 1
	return count


func _mobile_turn_key() -> String:
	return str([mobile_seat, snapshot.get("round", 0), snapshot.get("active_side", ""),
		snapshot.get("activation_count", 0), _mobile_ready_count()])



func _mobile_unit_busy(unit_id: int) -> bool:
	return unit_id != 0 and (_unit_is_pending(unit_id) or (
		board != null and board.has_method("is_unit_moving") and board.is_unit_moving(unit_id)))


func _mobile_context_actions() -> Array:
	if (LANSession.active() and (not LANSession.connected or LANSession.game_paused or lan_waiting_for_host)) or snapshot.is_empty() or _dialogue_visible() or (combat_cinematic != null and combat_cinematic.is_active()):
		return []
	var selected: int = selected_units[mobile_seat]
	if _mobile_unit_busy(selected):
		return []
	if snapshot.get("deploying", false):
		if scouting: return []
		if LANSession.active() and LANSession.role == "client": return ["cancel"] if selected != 0 else []
		return ["cancel"] if selected != 0 else ["end_turn"]
	if str(snapshot.get("active_side", "")) != "first":
		return []
	if action_popups[mobile_seat].get("open", false):
		return ["cancel"]
	if _collecting_loot() and selected == 0:
		return [] if LANSession.active() and LANSession.role == "client" else ["end_turn"]
	if selected != 0:
		if _unit_finished(_unit_by_id(selected)): return ["cancel"]
		if action_modes[mobile_seat] != "move": return ["cancel", "confirm"]
		return ["cancel", "actions", "confirm"] if route_readouts[mobile_seat].x > 0 else ["cancel", "actions"]
	for unit: Dictionary in snapshot.get("units", []):
		if _unit_owned_by_seat(unit, mobile_seat) and unit.get("on_board", false) and not unit.get("has_acted", false):
			return ["end_turn"]
	return []


func _layout_mobile_controls() -> void:
	if mobile_bar == null:
		return
	var safe := MobileLayout.current_rect(get_viewport())
	if board is Control:
		board.size = get_viewport().get_visible_rect().size
	var density := MobileLayout.units_per_dp(get_viewport())
	mobile_density = density
	var height := 48 * density
	for binding: Dictionary in font_size_bindings:
		if is_instance_valid(binding.control):
			binding.base = maxi(int(binding.get("authored_base", binding.base)), roundi(16 * density))
			binding.control.add_theme_font_size_override(StringName(binding.key), roundi(float(binding.base) * text_scale))
			if binding.control is OptionButton:
				binding.control.get_popup().add_theme_font_size_override("font_size", roundi(float(binding.base) * text_scale))
			if OS.has_feature("android") and binding.control is Button and mobile_session_panel.is_ancestor_of(binding.control):
				binding.control.custom_minimum_size.y = 48 * density
	for action: String in mobile_buttons:
		var button: Button = mobile_buttons[action]
		var is_icon := action in ["next_ready", "danger", "rotate"]
		button.add_theme_font_size_override(
			"font_size",
			roundi((21 if is_icon else 16) * density * (1.0 if is_icon else text_scale))
		)
		var width_dp := 48.0 if is_icon else (64.0 if action in ["menu", "seat"] else 96.0)
		button.custom_minimum_size = Vector2(width_dp * density, height)
	var context_width := 16.0
	var visible_count := 0
	for button: Button in mobile_context_row.get_children():
		if button.visible:
			context_width += button.get_combined_minimum_size().x
			visible_count += 1
	context_width += maxf(0, visible_count - 1) * 12
	mobile_bar.size = Vector2(context_width, height + 16)
	mobile_bar.position = Vector2(safe.end.x - context_width - 16, safe.end.y - height - 32)
	var menu_width := 12.0
	for button: Button in mobile_menu_row.get_children():
		if button.visible: menu_width += button.get_combined_minimum_size().x + 8
	mobile_menu_panel.size = Vector2(menu_width, height + 12)
	mobile_menu_panel.position = Vector2(safe.end.x - menu_width - 16, safe.position.y + 12)
	mobile_gestures.drag_threshold = maxf(18, 10 * density)
	if mobile_top_panel != null:
		mobile_top_panel.position = safe.position + Vector2(16, 12)
		title_label.visible = safe.size.x / density >= 720
		var top_width := maxf(120, safe.size.x - menu_width - 52)
		var turn_width := turn_label.get_combined_minimum_size().x + 24
		if speed_button != null and speed_button.visible:
			_style_touch_button(speed_button, "actions")
			speed_button.custom_minimum_size = Vector2(54 * density, height)
			speed_button.add_theme_font_size_override("font_size", roundi(16 * density * text_scale))
			turn_width += speed_button.get_combined_minimum_size().x + 12
		if compass_label != null and compass_label.visible:
			compass_label.add_theme_font_size_override("font_size", roundi(16 * density * text_scale))
			turn_width += compass_label.get_combined_minimum_size().x + 12
		if scout_button.visible:
			_style_touch_button(scout_button, "actions")
			turn_width += int(scout_button.get_combined_minimum_size().x) + 12
			scout_button.custom_minimum_size.y = height
		initiative_label.custom_minimum_size.x = minf(300 * density, maxf(0, top_width - turn_width - 18))
		var preview_width := initiative_bar.get_combined_minimum_size().x + 18 if initiative_bar.visible else 0.0
		mobile_top_panel.size = Vector2(
			top_width if title_label.visible else turn_width + preview_width,
			height + 12
		)
	if mobile_dialogue_panel != null:
		var dialogue_height := minf(safe.size.y * 0.46, maxf(160 * density, 280))
		mobile_dialogue_panel.size = Vector2(safe.size.x - 32, dialogue_height)
		mobile_dialogue_panel.position = Vector2(safe.position.x + 16, safe.end.y - dialogue_height - 16)
		var portrait_side := clampf(dialogue_height - 72.0, 96.0 * density, 204.0 * density)
		dialogue_portrait.custom_minimum_size = Vector2(portrait_side, portrait_side)
		dialogue_hint.visible = true
		if mobile_dialogue_skip != null:
			mobile_dialogue_skip.custom_minimum_size = Vector2(92, 48) * density
			mobile_dialogue_skip.add_theme_font_size_override("font_size", roundi(16 * density * text_scale))
		_update_dialogue_hint()
	if help_panel != null:
		help_panel.visible = false
	if mobile_session_panel != null:
		if OS.has_feature("android"):
			session_menu_music.custom_minimum_size.y = 48 * density
			session_menu_audio.custom_minimum_size.y = 48 * density
		var panel_width := minf(840, safe.size.x * 0.88)
		var panel_height := safe.size.y - 48
		if mobile_session_scroll != null:
			var header_height := mobile_session_column.get_combined_minimum_size().y - mobile_session_scroll.get_combined_minimum_size().y
			var content_height := mobile_session_pages.get_combined_minimum_size().y
			var padding := mobile_session_panel.get_theme_stylebox("panel").get_minimum_size().y
			panel_height = minf(panel_height, header_height + content_height + padding)
		mobile_session_panel.size = Vector2(panel_width, panel_height)
		mobile_session_panel.position = safe.get_center() - mobile_session_panel.size * 0.5
	if toast_label != null:
		toast_label.position = Vector2(safe.position.x + safe.size.x * 0.16, safe.position.y + height + 36)
		toast_label.size = Vector2(safe.size.x * 0.68, 32 * density)
	if fps_overlay != null:
		fps_overlay.position = Vector2(safe.position.x + 16, safe.position.y + height + 28)
	if unit_panel != null:
		unit_panel.custom_minimum_size.x = 0
		unit_panel.size = Vector2(minf(560, safe.size.x * 0.46), 0)
		unit_stats.custom_minimum_size.x = maxf(180, unit_panel.size.x - 24)
		if inspect_button != null:
			inspect_button.visible = false
		_style_touch_button(threat_button, "danger_active" if pinned_threat != 0 else "actions")
		threat_button.custom_minimum_size.y = 48 * density
	if combat_cinematic != null:
		combat_cinematic.set_text_scale(text_scale)


func _position_mobile_context() -> void:
	if mobile_bar == null or not mobile_bar.visible or board == null or snapshot.is_empty(): return
	var safe := MobileLayout.current_rect(get_viewport()).grow(-16)
	var anchor := safe.get_center()
	var actor := _unit_by_id(selected_units[mobile_seat])
	if not actor.is_empty(): anchor = board.screen_position_for_cell(Vector2i(int(actor.x), int(actor.y)))
	var candidates: Array[Vector2] = [
		Vector2(safe.end.x - mobile_bar.size.x, safe.end.y - mobile_bar.size.y),
		Vector2(safe.position.x, safe.end.y - mobile_bar.size.y),
		Vector2(safe.get_center().x - mobile_bar.size.x * 0.5, safe.end.y - mobile_bar.size.y),
	]
	mobile_bar.position = _best_overlay_position(mobile_bar.size, candidates, anchor, mobile_seat, mobile_bar)


func _update_mobile_controls() -> void:
	if mobile_bar == null:
		return
	var available := game_language_picker_layer == null and not _management_visible() and not _session_menu_visible() and not mobile_backgrounded and not player_pack.visible and not retry_panel.visible
	var conversation: bool = _dialogue_visible() or (combat_cinematic != null and combat_cinematic.is_active())
	var actions: Array = _mobile_context_actions() if available else []
	for action: String in mobile_buttons:
		var button: Button = mobile_buttons[action]
		var shortcut: String = {"next_ready": "▸▸", "danger": "⚠", "rotate": "↻"}.get(action, "")
		button.text = _ui("player.touch." + action, {"seat": mobile_seat + 1}) if shortcut.is_empty() else shortcut
		button.tooltip_text = _ui("player.touch." + action) if not shortcut.is_empty() else ""
		button.visible = action in actions or (available and (action == "menu"
			or (action == "seat" and player_count > 1 and not conversation and not LANSession.active())
			or (not shortcut.is_empty() and not conversation and not snapshot.is_empty())))
		button.disabled = false
	if mobile_turn_confirmation > 0 and (Time.get_ticks_msec() >= mobile_turn_confirmation or
		"end_turn" not in actions or _mobile_turn_confirmation_key_changed()):
		mobile_turn_confirmation = 0
	if snapshot.get("deploying", false):
		mobile_buttons.end_turn.text = _ui("player.hud.begin")
		_style_touch_button(mobile_buttons.end_turn, "confirm")
	elif _collecting_loot():
		mobile_buttons.end_turn.text = _ui("player.pack.continue")
		_style_touch_button(mobile_buttons.end_turn, "confirm")
	elif mobile_turn_confirmation > 0:
		mobile_buttons.end_turn.text = _ui("player.touch.end_turn_confirm", {"count": _mobile_ready_count()})
		_style_touch_button(mobile_buttons.end_turn, "end_turn_confirm")
	else:
		_style_touch_button(mobile_buttons.end_turn, "end_turn")
	if mobile_buttons.has("danger"):
		_style_touch_button(mobile_buttons.danger, "danger_active" if show_all_threats else "actions")
	if mobile_buttons.has("next_ready"):
		var ready_n := _mobile_ready_count()
		mobile_buttons.next_ready.text = "▸%d" % ready_n if ready_n > 0 else "▸▸"
	var confirm_text := ""
	if "confirm" in actions:
		confirm_text = _action_text(action_modes[mobile_seat])
		var route_cost := _route_cost_text(mobile_seat)
		if not route_cost.is_empty(): confirm_text += " · " + route_cost
		mobile_buttons.confirm.text = confirm_text
	mobile_bar.visible = available and not actions.is_empty()
	mobile_menu_panel.visible = available
	if mobile_top_panel != null: mobile_top_panel.visible = available and not conversation
	if help_panel != null: help_panel.visible = false
	var key := str([available, actions, conversation, player_count, mobile_seat, confirm_text, mobile_buttons.end_turn.text, snapshot.get("round", 0), snapshot.get("active_side", ""), Localization.current_language(), text_scale])
	if key != mobile_context_key or absf(MobileLayout.units_per_dp(get_viewport()) - mobile_density) > 0.01:
		mobile_context_key = key
		_layout_mobile_controls()
		if mobile_context_tween != null: mobile_context_tween.kill()
		mobile_bar.modulate.a = 1.0
		if mobile_bar.visible and cinematic_motion != "reduced":
			mobile_bar.modulate.a = 0.65
			mobile_context_tween = create_tween()
			mobile_context_tween.tween_property(mobile_bar, "modulate:a", 1.0, 0.10)


func _mobile_turn_confirmation_key_changed() -> bool:
	return mobile_turn_confirmation_key != _mobile_turn_key()


func _mobile_popup_chosen(seat: int, row: int) -> void:
	if mobile_backgrounded or _session_menu_visible() or _mobile_unit_busy(selected_units[seat]) or not action_popups[seat].get("open", false):
		return
	mobile_gestures.reset()
	mobile_seat = seat
	action_popups[seat].row = row
	_activate_action_popup(seat)


func _mobile_action(action: String) -> void:
	if _stage_overview_active():
		board.finish_stage_overview()
		return
	if mobile_backgrounded:
		return
	mobile_gestures.reset()
	if action != "end_turn":
		mobile_turn_confirmation = 0
	match action:
		"menu": _open_session_menu(true)
		"next_ready": _cycle_unit(mobile_seat, 1)
		"danger": _toggle_all_threats()
		"rotate":
			if board != null and board.has_method("rotate_view"):
				board.rotate_view(1)
		"actions":
			if not _mobile_unit_busy(selected_units[mobile_seat]) and not _unit_finished(_unit_by_id(selected_units[mobile_seat])):
				_open_action_popup(mobile_seat, selected_units[mobile_seat])
		"cancel": _mobile_back()
		"seat":
			mobile_seat = (mobile_seat + 1) % player_count
			hud_seat = mobile_seat
			_refresh_selected_panel(mobile_seat)
		"confirm":
			MobileHaptics.cue("confirm")
			if _mobile_unit_busy(selected_units[mobile_seat]) or _unit_finished(_unit_by_id(selected_units[mobile_seat])): return
			if combat_cinematic != null and combat_cinematic.is_active():
				combat_cinematic.skip_exchange()
			elif _dialogue_visible():
				_advance_dialogue()
			else:
				_accept_at(mobile_seat)
		"wait":
			if selected_units[mobile_seat] != 0:
				_close_action_popup(mobile_seat)
				_wait_selected(mobile_seat)
		"end_turn":
			if snapshot.get("deploying", false):
				_submit("begin")
			else:
				if not _collecting_loot() and _mobile_ready_count() > 0:
					var key := _mobile_turn_key()
					if Time.get_ticks_msec() >= mobile_turn_confirmation or key != mobile_turn_confirmation_key:
						mobile_turn_confirmation = Time.get_ticks_msec() + 3000
						mobile_turn_confirmation_key = key
						_update_mobile_controls()
						return
				mobile_turn_confirmation = 0
				# Existing end-turn policy waits only this player's ready units.
				_close_action_popup(mobile_seat)
				_clear_unit_selection(mobile_seat)
				_wait_selected(mobile_seat)


func _mobile_over_buttons(position: Vector2) -> bool:
	if scout_button != null and scout_button.is_visible_in_tree() and scout_button.get_global_rect().has_point(position):
		return true
	if threat_button != null and threat_button.is_visible_in_tree() and threat_button.get_global_rect().has_point(position):
		return true
	if lan_status_panel != null and lan_status_panel.is_visible_in_tree() and lan_status_panel.get_global_rect().has_point(position):
		return true
	if mobile_dialogue_skip != null and mobile_dialogue_skip.is_visible_in_tree() and mobile_dialogue_skip.get_global_rect().has_point(position):
		return true
	for panel: Control in [mobile_bar, mobile_menu_panel, unit_panel, mobile_top_panel]:
		if panel != null and panel.visible and panel.get_global_rect().has_point(position):
			return true
	for panel: PanelContainer in action_popup_panels:
		if panel.visible and panel.get_global_rect().has_point(position):
			return true
	return false


func _handle_mobile_screen(event: InputEvent) -> void:
	if game_language_picker_layer != null or _management_visible() or _session_menu_visible() or player_pack.visible:
		mobile_gestures.reset()
		return # Godot Controls handle taps, scrolling, and the soft keyboard.
	if combat_cinematic != null and combat_cinematic.is_active() and event is InputEventScreenTouch:
		if combat_cinematic.mobile_skip_at(event.position) and mobile_combat_touch < 0:
			return
		if event.pressed and mobile_combat_touch < 0:
			mobile_combat_touch = event.index
			mobile_combat_touch_started = Time.get_ticks_msec()
		elif not event.pressed and event.index == mobile_combat_touch:
			combat_cinematic.set_fast_forward(false)
			if not event.canceled and Time.get_ticks_msec() - mobile_combat_touch_started < 180:
				combat_cinematic.skip_exchange()
			mobile_combat_touch = -1
		get_viewport().set_input_as_handled()
		return
	if event is InputEventScreenTouch and event.pressed:
		mobile_twist = 0.0
		if board != null and board.has_method("fling_view"):
			board.fling_view(Vector2.ZERO)
	if event is InputEventScreenTouch and event.pressed and _mobile_over_buttons(event.position):
		mobile_gestures.reset() # Mixed board/UI contacts cannot finish a board tap.
		return
	if event is InputEventScreenTouch and not event.pressed and _mobile_over_buttons(event.position) and not mobile_gestures.tracks(event.index):
		return
	var gesture: Dictionary = mobile_gestures.handle(event)
	if not gesture.is_empty():
		if gesture.kind == "tap" and not _mobile_over_buttons(gesture.position):
			_mobile_tap(gesture.position)
		elif gesture.kind == "long_press":
			_mobile_inspect(gesture.position)
		elif not _dialogue_visible() and (combat_cinematic == null or not combat_cinematic.is_active()):
			if gesture.kind == "pan" and board != null and board.has_method("pan_view"):
				board.pan_view(gesture.delta)
			elif gesture.kind == "fling" and board != null and board.has_method("fling_view"):
				board.fling_view(gesture.velocity)
			elif gesture.kind == "transform" and board != null and board.has_method("zoom_view_at"):
				board.zoom_view_at(gesture.factor, gesture.center - gesture.pan)
				board.pan_view(gesture.pan)
				mobile_twist += float(gesture.angle)
				if absf(mobile_twist) > deg_to_rad(35):
					board.rotate_view(1 if mobile_twist > 0.0 else -1)
					mobile_twist = 0.0
	get_viewport().set_input_as_handled()


var _long_press_ring: Control


func _update_long_press_ring() -> void:
	var progress: float = mobile_gestures.long_press_progress()
	if progress <= 0.0:
		if _long_press_ring != null:
			_long_press_ring.visible = false
		return
	if _long_press_ring == null:
		var layer := CanvasLayer.new()
		layer.layer = 65
		add_child(layer)
		_long_press_ring = Control.new()
		_long_press_ring.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		_long_press_ring.mouse_filter = Control.MOUSE_FILTER_IGNORE
		_long_press_ring.draw.connect(func() -> void:
			var p := float(_long_press_ring.get_meta("progress", 0.0))
			var pos := Vector2(_long_press_ring.get_meta("pos", Vector2.ZERO))
			var radius := 30.0 * MobileLayout.units_per_dp(get_viewport())
			_long_press_ring.draw_arc(pos, radius, 0.0, TAU, 32, Color(0.05, 0.09, 0.14, 0.55), 5.0, true)
			_long_press_ring.draw_arc(pos, radius, -PI * 0.5, -PI * 0.5 + TAU * p, 32, Color("f6ce74"), 5.0, true)
		)
		layer.add_child(_long_press_ring)
	_long_press_ring.set_meta("progress", progress)
	_long_press_ring.set_meta("pos", mobile_gestures.press_position())
	_long_press_ring.visible = true
	_long_press_ring.queue_redraw()


func _mobile_inspect(position: Vector2) -> void:
	if seats.is_empty() or _dialogue_visible() or _mobile_over_buttons(position):
		return
	var cell := _pointer_cell(position, mobile_seat)
	if cell.x < 0 or not board.cell_is_visible(cell):
		return
	seats[mobile_seat].cursor = cell
	board.set_seats(seats)
	inspect_expanded = not _visible_unit_at(cell).is_empty()
	MobileHaptics.cue("select")
	_scout_cell(mobile_seat)


func _pointer_cell(position: Vector2, seat: int) -> Vector2i:
	if board == null or seat < 0:
		return Vector2i(-1, -1)
	var cell: Vector2i = board.cell_at(position)
	if not board.has_method("unit_cell_at") or (action_modes[seat] == "ability" and not scouting):
		return cell
	var figure: Vector2i = board.unit_cell_at(position)
	var unit := _visible_unit_at(figure) if figure.x >= 0 else {}
	if not unit.is_empty() and (
		scouting or selected_units[seat] == 0 or action_modes[seat] in ["attack", "talk"]
		or int(unit.id) == selected_units[seat]
	):
		return figure
	return cell


func _mobile_tap(position: Vector2) -> void:
	mobile_turn_confirmation = 0
	if combat_cinematic != null and combat_cinematic.is_active():
		combat_cinematic.skip_exchange()
		return
	if _dialogue_visible():
		_advance_dialogue()
		return
	if board == null or seats.is_empty():
		return
	if action_popups[mobile_seat].get("open", false):
		_close_action_popup(mobile_seat)
		return # A tap outside a decision card never activates its focused row.
	var cell := _pointer_cell(position, mobile_seat)
	if cell.x < 0:
		return
	var unit := _visible_unit_at(cell)
	if scouting:
		seats[mobile_seat].cursor = cell
		board.set_seats(seats)
		_scout_cell(mobile_seat)
		return
	var selected: int = selected_units[mobile_seat]
	var enemy := _visible_enemy(cell)
	if selected == 0 and not enemy.is_empty():
		var same_cell := Vector2i(seats[mobile_seat].cursor) == cell
		seats[mobile_seat].cursor = cell
		board.set_seats(seats)
		_show_unit(enemy, mobile_seat)
		if same_cell:
			_toggle_threat(mobile_seat)
		return
	if (_mobile_unit_busy(selected) or _unit_finished(_unit_by_id(selected))) and (unit.is_empty() or unit.get("side", "") != "first"):
		return
	# Selecting the current unit a second time reveals its legal actions.
	if selected != 0 and action_modes[mobile_seat] == "move" and int(unit.get("id", 0)) == selected and not _mobile_unit_busy(selected):
		_open_action_popup(mobile_seat, selected)
		return
	var mode := action_modes[mobile_seat]
	var peek_move: bool = mode == "move" and unit.is_empty() and not snapshot.get("deploying", false) and not _collecting_loot()
	if selected != 0 and (peek_move or mode == "ability" or (mode == "attack" and unit.get("side", "") == "second")):
		if Vector2i(seats[mobile_seat].cursor) != cell:
			if peek_move:
				var plan: Dictionary = session.movement_plan(selected, cell.x, cell.y)
				if plan.get("tiles", []).is_empty():
					_show_toast(_ui("player.toast.choose_target", {"action": _action_text("move")}))
					return
			hud_seat = mobile_seat
			seats[mobile_seat].cursor = cell
			board.set_seats(seats)
			if peek_move:
				_update_move_route(mobile_seat)
			else:
				_refresh_selected_panel(mobile_seat)
			return
	if not LANSession.active() and selected_units[mobile_seat] == 0 and unit.get("side", "") == "first":
		mobile_seat = clampi(int(unit.get("player", 1)) - 1, 0, player_count - 1)
	seats[mobile_seat].active = true
	seats[mobile_seat].cursor = cell
	board.set_seats(seats)
	_accept_at(mobile_seat)


func _mobile_back() -> void:
	mobile_gestures.reset()
	mobile_combat_touch = -1
	if game_language_picker_layer != null:
		_return_home()
	elif _session_menu_visible():
		_session_menu_back()
	elif player_pack != null and player_pack.visible:
		player_pack._leave()
	elif talk_panel != null and talk_panel.visible:
		talk_panel.hide()
	elif retry_panel != null and retry_panel.visible:
		_open_session_menu(true)
	elif _management_visible():
		if not campaign_manager.mobile_back():
			_open_management_session_menu()
	elif combat_cinematic != null and combat_cinematic.is_active():
		combat_cinematic.skip_exchange()
	elif scouting:
		_toggle_scout(mobile_seat)
	elif selected_units[mobile_seat] != 0 or action_popups[mobile_seat].get("open", false):
		_cancel(mobile_seat)
	elif pinned_threat != 0:
		pinned_threat = 0
	else:
		_open_session_menu(true)


func _notification(what: int) -> void:
	if not OS.has_feature("android"):
		return
	if what == NOTIFICATION_WM_GO_BACK_REQUEST:
		_mobile_back()
	elif what == NOTIFICATION_APPLICATION_PAUSED:
		_mobile_set_backgrounded(true)
	elif what == NOTIFICATION_APPLICATION_RESUMED:
		_mobile_set_backgrounded(false)


func _mobile_set_backgrounded(value: bool) -> void:
	if value == mobile_backgrounded:
		return
	mobile_gestures.reset()
	for action: StringName in InputMap.get_actions():
		Input.action_release(action)
	for device: int in Input.get_connected_joypads():
		PCNavigation.reset_device(device)
	if combat_cinematic != null:
		combat_cinematic.set_fast_forward(false)
	mobile_backgrounded = value
	mobile_combat_touch = -1
	PCAudio.set_backgrounded(value)
	if session != null and session.has_method("set_backgrounded"):
		session.set_backgrounded(value)
	if value and LANSession.role == "host":
		mobile_host_resume_pending = true
		LANSession.set_host_paused(true)
	if value:
		mobile_previously_paused = get_tree().paused
		get_tree().paused = true
	else:
		get_tree().paused = mobile_previously_paused
		# The old connection can still look live after Android suspends polling.
		# Reclaim the reserved seat before taking commands from the guest again.
		if LANSession.role == "client" and LANSession.adapter != null:
			LANSession.rejoin()
		_layout_mobile_controls()
		if _management_visible():
			_open_management_session_menu()
		else:
			_open_session_menu(true)
		if not _session_menu_visible():
			_resume_mobile_host()


func _resume_mobile_host() -> void:
	if mobile_backgrounded or not mobile_host_resume_pending:
		return
	mobile_host_resume_pending = false
	LANSession.set_host_paused(false)


func _create_lan_status() -> void:
	var layer := CanvasLayer.new()
	layer.layer = 64
	add_child(layer)
	lan_status_panel = PanelContainer.new()
	lan_status_panel.add_theme_stylebox_override("panel", _panel(Color("0a1823"), 16, Color("b69a60"), 16))
	layer.add_child(lan_status_panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 12)
	lan_status_panel.add_child(column)
	lan_status_text = _label("", 24, Color("f2f7f9"))
	lan_status_text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(lan_status_text)
	lan_retry_button = Button.new()
	lan_retry_button.text = _ui("lan.rejoin")
	lan_retry_button.custom_minimum_size.y = 96
	_bind_font_size(lan_retry_button, "font_size", 24)
	lan_retry_button.pressed.connect(LANSession.rejoin)
	column.add_child(lan_retry_button)
	lan_menu_button = Button.new()
	lan_menu_button.text = _ui("player.session.main_menu")
	lan_menu_button.custom_minimum_size.y = 72
	_bind_font_size(lan_menu_button, "font_size", 22)
	lan_menu_button.pressed.connect(_return_home)
	lan_menu_button.hide()
	column.add_child(lan_menu_button)
	_update_lan_status()

func _update_lan_status() -> void:
	if lan_status_panel == null: return
	var restoring: bool = session != null and session.has_method("is_restoring") and session.is_restoring()
	var was_visible := lan_status_panel.visible
	lan_status_panel.visible = (not LANSession.connected or LANSession.game_paused or lan_waiting_for_host or restoring) and not _session_menu_visible()
	if not lan_status_panel.visible: return
	var terminal_lan := LANSession.status_key in ["lan.different_room", "lan.seat_reserved", "lan.version_mismatch", "lan.invalid_campaign"]
	lan_status_text.text = _ui("lan.restoring" if restoring else ("lan.host_preparing" if lan_waiting_for_host else LANSession.status_key))
	lan_retry_button.visible = LANSession.role == "client" and not LANSession.connected and not LANSession.is_connecting() and not terminal_lan
	if lan_menu_button != null:
		lan_menu_button.text = _ui("player.session.main_menu")
		lan_menu_button.visible = terminal_lan
	if not was_visible:
		if lan_retry_button.visible: lan_retry_button.grab_focus()
		elif lan_menu_button != null and lan_menu_button.visible: lan_menu_button.grab_focus()
	var safe := MobileLayout.current_rect(get_viewport())
	lan_status_panel.size = Vector2(minf(980, safe.size.x * 0.82), 0)
	lan_status_panel.position = Vector2(safe.get_center().x - lan_status_panel.size.x * 0.5, safe.position.y + (160 if OS.has_feature("android") else 90))


func _collecting_loot() -> bool:
	return bool(snapshot.get("collecting_loot", false))

func _gold_claimant_in_company(effect: Dictionary) -> bool:
	var claimant := _unit_by_id(int(effect.get("related_unit_id", 0)))
	return claimant.get("side") == "first" and int(claimant.get("member_id", 0)) != 0

func _unit_finished(unit: Dictionary) -> bool:
	return bool(unit.get("has_acted", false)) and not _collecting_loot()

func _open_pack(seat: int, unit_id: int) -> void:
	var unit := _unit_by_id(unit_id)
	if unit.is_empty() or not _unit_owned_by_seat(unit, seat) or _unit_finished(unit) or _unit_is_pending(unit_id): return
	if snapshot.get("active_side") != "first" and not _collecting_loot(): return
	if snapshot.get("inventory_mode", "legacy") != "carried" or snapshot.get("deploying", false): return
	player_pack.item_forecast = session.forecast_item
	player_pack.present(unit, snapshot.get("ground_items", []), seat, _collecting_loot())

func _pack_command(kind: String, ground: int, category: String, content: int, weapon_copy_id: int) -> void:
	var unit := _unit_by_id(player_pack.unit_id)
	if not _unit_owned_by_seat(unit, player_pack.seat) or _unit_is_pending(player_pack.unit_id):
		_refresh_pack()
		return
	_submit(kind, player_pack.unit_id, 0, Vector2i.ZERO, content if kind == "item" else 0, player_pack.seat, ground, category, content, weapon_copy_id)

func _refresh_pack() -> void:
	if player_pack != null and player_pack.visible:
		var unit := _unit_by_id(player_pack.unit_id)
		if _unit_finished(unit) or (snapshot.get("active_side") != "first" and not _collecting_loot()): player_pack.hide()
		else: player_pack.refresh(unit, snapshot.get("ground_items", []), _collecting_loot())

func _finish_collection() -> void:
	if not _collecting_loot() or (LANSession.active() and LANSession.role != "host"): return
	if not pending_requests.is_empty(): return
	if player_pack != null: player_pack.hide()
	_submit("finish_collection")

func _update_collection_action() -> void:
	if collection_button == null: return
	var mobile_already_shows_continue: bool = OS.has_feature("android") and mobile_buttons.has("end_turn") and bool(mobile_buttons.end_turn.visible)
	collection_button.visible = _collecting_loot() and not mobile_already_shows_continue and not _dialogue_visible() and not _session_menu_visible() and not player_pack.visible and not (combat_cinematic != null and combat_cinematic.is_active())
	if not collection_button.visible: return
	var remaining := 0
	for pile: Dictionary in snapshot.get("ground_items", []): remaining += int(pile.get("count", 0))
	var next_text := _ui("player.pack.continue_leave", {"count": remaining}) if remaining > 0 else _ui("player.pack.continue")
	if LANSession.active() and LANSession.role != "host": next_text = _ui("player.pack.host_continue")
	collection_button.disabled = not pending_requests.is_empty() or (LANSession.active() and LANSession.role != "host")
	if next_text != _collection_last_text:
		_collection_last_text = next_text
		collection_button.text = next_text
		var safe := MobileLayout.current_rect(get_viewport())
		var density := MobileLayout.units_per_dp(get_viewport()) if OS.has_feature("android") else 1.0
		collection_button.custom_minimum_size = Vector2(320, maxf(56, 48 * density))
		collection_button.add_theme_font_size_override("font_size", roundi(maxf(18, 16 * density)))
		collection_button.reset_size()
		collection_button.position = Vector2(safe.end.x - collection_button.size.x - 24, safe.position.y + 90)


func _battle_speed_factor() -> float:
	return [1.0, 1.75, 2.75][clampi(battle_speed, 1, 3) - 1]


func _cycle_battle_speed() -> void:
	battle_speed = battle_speed % 3 + 1
	speed_button.text = "%dx" % battle_speed
	_configure_combat_cinematic()
	_persist_presentation_settings()


func _update_controller_camera(delta: float) -> void:
	if board == null or not board.has_method("rotate_view") or _dialogue_visible() or _management_visible() or _session_menu_visible():
		return
	if combat_cinematic != null and combat_cinematic.is_active():
		return
	for device: int in device_to_seat:
		for axis in [JOY_AXIS_TRIGGER_LEFT, JOY_AXIS_TRIGGER_RIGHT]:
			var key := Vector2i(device, axis)
			var amount := Input.get_joy_axis(device, axis)
			if amount >= 0.65 and not camera_trigger_latches.get(key, false):
				board.rotate_view(-1 if axis == JOY_AXIS_TRIGGER_LEFT else 1)
				camera_trigger_latches[key] = true
			elif amount < 0.25:
				camera_trigger_latches.erase(key)
		var stick := Vector2(Input.get_joy_axis(device, JOY_AXIS_RIGHT_X), Input.get_joy_axis(device, JOY_AXIS_RIGHT_Y))
		if stick.length() > 0.25:
			board.pan_view(Vector2(-stick.x, -stick.y) * delta * 560.0)
	if compass_label != null:
		var yaw := int(board.camera_quarter_turns())
		var show_compass := yaw != 0
		if compass_label.visible != show_compass:
			compass_label.visible = show_compass
			if OS.has_feature("android"):
				_layout_mobile_controls()
		compass_label.text = ["↑ N", "→ N", "↓ N", "← N"][yaw]


func _update_render_pacing() -> void:
	if not OS.has_feature("android") or board == null or not board.has_method("set_render_suspended"):
		return
	var covered: bool = _management_visible() or _session_menu_visible() or player_pack.visible or (
		combat_cinematic != null and combat_cinematic.covers_board()
	)
	board.set_render_suspended(covered)
	if covered or Time.get_ticks_msec() < quality_sample_after:
		return
	quality_sample_after = Time.get_ticks_msec() + 6000
	var metrics: Dictionary = frame_timing.metrics()
	quality_slow_windows = quality_slow_windows + 1 if metrics.ready and float(metrics.p95_msec) > 28.0 else 0
	if quality_slow_windows >= 2 and RenderQuality.reduce_automatic_quality():
		quality_slow_windows = 0
		frame_timing.reset()

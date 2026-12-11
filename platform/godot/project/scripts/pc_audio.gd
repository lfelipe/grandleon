# SPDX-License-Identifier: MIT
extends Node

const PLAYER_COUNT := 10
const MUSIC_THEMES := ["cedar_overture", "banners_afar", "willow_village",
	"stone_and_shadow", "drums_at_the_gate", "first_light"]
# Restrict pitch jitter to organic/physical SFX; keep UI chimes and musical fanfares pitch-true.
const JITTER_CUES := {
	"move": true, "impact": true, "blade": true, "bow": true,
	"heavy": true, "arcane": true, "miss": true,
}

var _streams: Dictionary = {}
var _players: Array[AudioStreamPlayer] = []
var _next_player := 0
var _effects_level := 1.0
var _music_level := 0.45
var _music_player: AudioStreamPlayer
var _outgoing_music: AudioStreamPlayer
var _music_fade: Tween
var _music_mix := 1.0
var _music_theme := ""
var _bound_buttons: Dictionary = {}
var _shutting_down := false
var _retiring_playbacks: Array[WeakRef] = []
var _scheduled_cues: Array[Dictionary] = []
var _backgrounded := false
var _previously_muted := false


func _ready() -> void:
	get_tree().auto_accept_quit = false
	get_tree().root.close_requested.connect(request_quit)
	_build_streams()
	_music_player = AudioStreamPlayer.new()
	_outgoing_music = AudioStreamPlayer.new()
	for music: AudioStreamPlayer in [_music_player, _outgoing_music]:
		music.bus = &"Master"
		add_child(music)
		music.finished.connect(func():
			if music == _music_player and music.stream != null and not _shutting_down:
				music.play()
		)
	for unused in PLAYER_COUNT:
		var player := AudioStreamPlayer.new()
		player.bus = &"Master"
		add_child(player)
		_players.append(player)
	get_tree().node_added.connect(_on_node_added)
	call_deferred("_bind_existing_buttons")


func _notification(what: int) -> void:
	if not OS.has_feature("android"):
		return
	if what == NOTIFICATION_APPLICATION_PAUSED:
		set_backgrounded(true)
	elif what == NOTIFICATION_APPLICATION_RESUMED:
		set_backgrounded(false)


func set_backgrounded(value: bool) -> void:
	if value == _backgrounded:
		return
	var master := AudioServer.get_bus_index("Master")
	_backgrounded = value
	if value:
		_previously_muted = AudioServer.is_bus_mute(master)
		AudioServer.set_bus_mute(master, true)
	else:
		AudioServer.set_bus_mute(master, _previously_muted)


func set_effects_level(value: float) -> void:
	_effects_level = clampf(value, 0.0, 1.0)
	for player: AudioStreamPlayer in _players:
		player.volume_db = linear_to_db(maxf(_effects_level, 0.00001))
	if is_zero_approx(_effects_level):
		for player: AudioStreamPlayer in _players:
			_remember_retiring_playback(player)
			player.stop()


func request_quit(exit_code := 0) -> void:
	if _shutting_down:
		return
	_shutting_down = true
	var tree := get_tree()
	tree.root.set_disable_input(true)
	for player: AudioStreamPlayer in _players:
		_remember_retiring_playback(player)
	for music: AudioStreamPlayer in [_music_player, _outgoing_music]:
		if is_instance_valid(music):
			_remember_retiring_playback(music)
	_release_playback()
	for player: AudioStreamPlayer in _players:
		player.queue_free()
	_players.clear()
	if is_instance_valid(_music_player):
		_music_player.queue_free()
		_music_player = null
	if is_instance_valid(_outgoing_music):
		_outgoing_music.queue_free()
		_outgoing_music = null
	# AudioServer retires playback references on its mixer thread. Observe
	# their release instead of guessing a delay from the output buffer size.
	# Keep an unavailable audio backend from holding application exit forever.
	var deadline := Time.get_ticks_msec() + 1000
	await tree.process_frame
	await tree.process_frame
	while _retiring_playbacks.any(func(value: WeakRef): return value.get_ref() != null):
		if Time.get_ticks_msec() >= deadline:
			break
		await tree.process_frame

	tree.quit(exit_code)


func _exit_tree() -> void:
	_shutting_down = true
	_release_playback()
	_bound_buttons.clear()
	_retiring_playbacks.clear()
	for player: AudioStreamPlayer in _players:
		if is_instance_valid(player):
			player.free()
	_players.clear()
	if is_instance_valid(_music_player):
		_music_player.free()
		_music_player = null
	if is_instance_valid(_outgoing_music):
		_outgoing_music.free()
		_outgoing_music = null


func _remember_retiring_playback(player: AudioStreamPlayer) -> void:
	if not player.has_stream_playback():
		return
	# Stopped or replaced streams can still belong to the mixer after the
	# player has lost its playback reference.
	_retiring_playbacks = _retiring_playbacks.filter(func(value: WeakRef): return value.get_ref() != null)
	_retiring_playbacks.append(weakref(player.get_stream_playback()))


func _release_playback() -> void:
	_music_theme = ""
	for player: AudioStreamPlayer in _players:
		if is_instance_valid(player):
			player.stop()
			player.stream = null
	if _music_fade != null and _music_fade.is_valid():
		_music_fade.kill()
	_music_fade = null
	for music: AudioStreamPlayer in [_music_player, _outgoing_music]:
		if is_instance_valid(music):
			music.stop()
			music.stream = null
	_streams.clear()


func effects_level() -> float:
	return _effects_level


func set_music_level(value: float) -> void:
	_music_level = clampf(value, 0.0, 1.0)
	_set_music_mix(_music_mix)


func _set_music_mix(value: float) -> void:
	_music_mix = value
	if is_instance_valid(_music_player):
		_music_player.volume_db = linear_to_db(maxf(_music_level * value, 0.00001))
		_music_player.stream_paused = is_zero_approx(_music_level)
	if is_instance_valid(_outgoing_music):
		_outgoing_music.volume_db = linear_to_db(maxf(_music_level * (1.0 - value), 0.00001))
		_outgoing_music.stream_paused = is_zero_approx(_music_level)


func music_level() -> float:
	return _music_level


func play_music(theme := "cedar_overture") -> bool:
	if _shutting_down or theme not in MUSIC_THEMES or not is_instance_valid(_music_player):
		return false
	if theme == _music_theme:
		return true
	var stream = load("res://audio/music/%s.ogg" % theme)
	if not stream is AudioStream:
		return false
	_music_theme = theme
	if _music_fade != null and _music_fade.is_valid():
		_music_fade.kill()
	var outgoing := _music_player
	_music_player = _outgoing_music
	_outgoing_music = outgoing
	_remember_retiring_playback(_music_player)
	_music_player.stop()
	_music_player.stream = stream
	var crossfade := _outgoing_music.playing and not is_zero_approx(_music_level)
	_set_music_mix(0.0 if crossfade else 1.0)
	_music_player.play()
	_music_player.stream_paused = is_zero_approx(_music_level)
	if crossfade:
		_music_fade = create_tween()
		_music_fade.tween_method(_set_music_mix, 0.0, 1.0, 0.7)
		_music_fade.tween_callback(_stop_outgoing_music)
	else:
		_stop_outgoing_music()
	return true


func _stop_outgoing_music() -> void:
	_remember_retiring_playback(_outgoing_music)
	_outgoing_music.stop()
	_outgoing_music.stream = null


func level_name() -> String:
	if is_zero_approx(_effects_level):
		return "OFF"
	if _effects_level < 0.75:
		return "LOW"
	return "FULL"


func play_cue(cue: String) -> bool:
	if _shutting_down or is_zero_approx(_effects_level) or not _streams.has(cue) or _players.is_empty():
		return false
	var player := _players[_next_player]
	_next_player = (_next_player + 1) % _players.size()
	_remember_retiring_playback(player)
	player.stop()
	player.stream = _streams[cue]
	player.volume_db = linear_to_db(_effects_level)
	player.pitch_scale = randf_range(0.95, 1.05) if JITTER_CUES.has(cue) else 1.0
	player.play()
	return true


func _process(_delta: float) -> void:
	if _shutting_down:
		_scheduled_cues.clear()
		return
	if _scheduled_cues.is_empty():
		return
	var now := Time.get_ticks_msec()
	for i in range(_scheduled_cues.size() - 1, -1, -1):
		var item: Dictionary = _scheduled_cues[i]
		if now >= int(item.at):
			_scheduled_cues.remove_at(i)
			play_cue(String(item.cue))


func play_cue_delayed(cue: String, delay_msec: int) -> void:
	if _shutting_down or is_zero_approx(_effects_level) or not _streams.has(cue):
		return
	if delay_msec <= 0 or DisplayServer.get_name() == "headless":
		play_cue(cue)
		return
	_scheduled_cues.append({"cue": cue, "at": Time.get_ticks_msec() + delay_msec})


func present_events(events: Array, action: String, content_id := 0,
	definitions: Dictionary = {}, snapshot: Dictionary = {}, skip_move := false) -> void:
	var cues := cues_for_events(events, action, content_id, definitions, snapshot)
	var has_launch := false
	for cue: String in cues:
		if cue in ["blade", "bow", "heavy", "arcane", "healing", "attack", "ability"]:
			has_launch = true
			break
	for cue: String in cues:
		if skip_move and cue == "move":
			continue
		if has_launch and cue in ["impact", "miss", "restore"]:
			play_cue_delayed(cue, 135)
		elif has_launch and cue in ["defeat", "endure"]:
			play_cue_delayed(cue, 240)
		else:
			play_cue(cue)


func cues_for_events(events: Array, action: String, content_id := 0,
	definitions: Dictionary = {}, snapshot: Dictionary = {}) -> Array[String]:
	var cues: Dictionary = {}
	var initial_actor := 0
	for event: Dictionary in events:
		if String(event.get("kind", "")) in ["unit_damaged", "attack_missed", "unit_restored"]:
			initial_actor = int(event.get("related_unit_id", 0))
			break
	for event: Dictionary in events:
		match String(event.get("kind", "")):
			"unit_moved":
				cues["move"] = true
			"unit_damaged":
				if not snapshot.has("player_sight") or int(event.get("related_unit_id", 0)) != 0:
					cues[_combat_cue(event, action, content_id, definitions, snapshot, initial_actor)] = true
				cues["impact"] = true
			"attack_missed":
				cues[_combat_cue(event, action, content_id, definitions, snapshot, initial_actor)] = true
				cues["miss"] = true
			"unit_restored":
				cues["healing" if not definitions.is_empty() else "ability"] = true
				cues["restore"] = true
			"item_used":
				cues["item"] = true
			"unit_talked":
				cues["talk"] = true
			"unit_defeated":
				cues["defeat"] = true
			"unit_endured":
				cues["endure"] = true
	var result: Array[String] = []
	for cue: String in cues:
		result.append(cue)
	result.sort()
	return result


func present_combat_beat(beat: Dictionary, action: String, content_id: int,
	impact: bool, definitions: Dictionary) -> void:
	if impact:
		play_cue("restore" if bool(beat.get("restored", false)) else
			"impact" if bool(beat.get("landed", false)) else "miss")
		if bool(beat.get("defeated", false)):
			play_cue("defeat")
		elif bool(beat.get("endured", false)):
			play_cue("endure")
		return
	play_cue(combat_beat_cue(beat, action, content_id, definitions))


func combat_beat_cue(beat: Dictionary, action: String, content_id: int, definitions: Dictionary) -> String:
	if bool(beat.get("restored", false)):
		return "healing"
	var actor: Dictionary = beat.get("actor", {})
	var counter := bool(beat.get("counter", false))
	return _combat_cue(beat.get("event", {}), "attack" if counter else action,
		0 if counter else content_id, definitions, {"units": [actor]}, int(actor.get("id", 0)))


func _combat_cue(event: Dictionary, action: String, content_id: int,
	definitions: Dictionary, snapshot: Dictionary, initial_actor: int) -> String:
	# Content identities and rules drive this, never translated display names.
	var actor_id := int(event.get("related_unit_id", 0))
	if action == "ability" and actor_id == initial_actor:
		for ability: Dictionary in definitions.get("abilities", []):
			if int(ability.get("id", 0)) == content_id:
				if String(ability.get("kind", "")) == "restore":
					return "healing"
				return "arcane" if String(ability.get("damage_type", "physical")) == "magical" else "heavy"
		return "ability"
	var weapon_id := content_id if action == "attack" and actor_id == initial_actor else 0
	if weapon_id == 0:
		for unit: Dictionary in snapshot.get("units", []):
			if int(unit.get("id", 0)) == actor_id:
				var weapons: Array = unit.get("weapons", [])
				if not weapons.is_empty():
					weapon_id = int(weapons[0])
				break
	for weapon: Dictionary in definitions.get("weapons", []):
		if int(weapon.get("id", 0)) == weapon_id:
			return "bow" if int(weapon.get("minimum_reach", 1)) > 1 else "blade"
	return "attack"


func available_cues() -> Array[String]:
	var result: Array[String] = []
	for cue: String in _streams:
		result.append(cue)
	result.sort()
	return result


func cue_length_msec(cue: String) -> int:
	if not _streams.has(cue):
		return 0
	return roundi((_streams[cue] as AudioStreamWAV).get_length() * 1000.0)


func _on_node_added(node: Node) -> void:
	if node is BaseButton:
		_bind_button(node)


func _bind_existing_buttons() -> void:
	_bind_buttons_below(get_tree().root)


func _bind_buttons_below(node: Node) -> void:
	if node is BaseButton:
		_bind_button(node)
	for child: Node in node.get_children():
		_bind_buttons_below(child)


func _bind_button(button: BaseButton) -> void:
	var id := button.get_instance_id()
	if _bound_buttons.has(id):
		return
	_bound_buttons[id] = true
	# Reparenting keeps signal connections even though tree_exiting clears
	# the registry. Reuse those callbacks when a layout moves a button.
	var focus := play_cue.bind("focus")
	var hover := _play_button_hover.bind(button)
	var confirm := play_cue.bind("confirm")
	var forget := _forget_button.bind(id)
	if not button.focus_entered.is_connected(focus):
		button.focus_entered.connect(focus)
	if not button.mouse_entered.is_connected(hover):
		button.mouse_entered.connect(hover)
	if not button.pressed.is_connected(confirm):
		button.pressed.connect(confirm)
	if not button.tree_exiting.is_connected(forget):
		button.tree_exiting.connect(forget)


func _play_button_hover(button: BaseButton) -> void:
	if not button.disabled and not button.has_focus():
		play_cue("focus")


func _forget_button(id: int) -> void:
	_bound_buttons.erase(id)


func _build_streams() -> void:
	for cue: String in ["focus", "confirm", "cancel", "refuse", "dialogue",
		"move", "attack", "ability", "impact", "miss", "restore", "item",
		"talk", "defeat", "endure", "victory", "blade", "bow", "heavy", "arcane", "healing"]:
		_streams[cue] = load("res://audio/sfx/%s.wav" % cue)

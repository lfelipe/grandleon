# SPDX-License-Identifier: MIT
# The native session remains authoritative. Only accepted player intents are
# recorded; recovery rebuilds the battle through those same rules and RNG.
extends RefCounted
const Checkpoint = preload("res://scripts/network/lan_checkpoint.gd")
const VisualVisibility = preload("res://scripts/visual_visibility.gd")
const REPLAY_REQUEST_BASE := 3000000000
const BOOTSTRAP := ["campaign_begun", "definitions", "recovery_stage", "battle_begins", "battle_surroundings", "battle_visual_visibility", "deployment_begins", "snapshot", "management", "campaign_ended", "battle_retry"]
var native
var shop
var checkpoints: RefCounted
var _events: Array = []
var _snapshot: Dictionary = {}
var _bootstrap: Dictionary = {}
var _commands: Array = []
var _visited: Dictionary = {}
var _opening_dialogues: Array = []
var _pending: Dictionary = {}
var _base := PackedByteArray()
var _fallback := PackedByteArray()
var _saved: Dictionary = {}
var _native_slot := 0
var _replaying := false
var _replay_next := 0
var _replay_request := 0
var _replay_matched := false
var _replay_progress_at := 0
var _retry_in_flight := false
var _stopped := false
var _write_failed := false
var _error := ""

func _init(native_session = null) -> void:
	native = native_session if native_session != null else ClassDB.instantiate("GrandleonSession")
	shop = load("res://scripts/shop_session.gd").new(native)

func package_presentation(bytes: PackedByteArray) -> Dictionary: return native.package_presentation(bytes)
func package_languages(bytes: PackedByteArray) -> Dictionary: return native.package_languages(bytes)
func player_version() -> String: return native.player_version()
func inspect_campaign(bytes: PackedByteArray, key: String) -> Dictionary: return native.inspect_campaign(bytes, key)
func last_error() -> String: return _error if not _error.is_empty() else native.last_error()
func running() -> bool: return not _stopped and native.running()
func language() -> String: return native.language()
func has_progress() -> bool: return native.has_progress()
func localized_state() -> Dictionary: return native.localized_state()
func localized_dialogue(id: int) -> Dictionary: return native.localized_dialogue(id)
func checkpoint_slots() -> Array: return native.checkpoint_slots()
func checkpoint_save_ready() -> bool: return not _replaying and not shop.busy() and native.checkpoint_save_ready()
func save_checkpoint(slot: int) -> bool:
	if not checkpoint_save_ready():
		_error = Localization.text("player.shop.saving" if shop.busy() else "player.save.auto_no_checkpoint")
		return false
	return native.save_checkpoint(slot)
func is_restoring() -> bool: return _replaying
func query_tiles(kind: String, id: int, content := 0, copy := 0) -> Array:
	return [] if _replaying else native.query_tiles(kind, id, content, copy)
func forecast_attack(id: int, target: int, weapon := 0, copy := 0) -> Dictionary:
	return {} if _replaying else native.forecast_attack(id, target, weapon, copy)

func forecast_item(id: int, item: int) -> Dictionary:
	return {} if _replaying else native.forecast_item(id, item)
func forecast_ability(id: int, ability: int, x: int, y: int) -> Dictionary:
	return ability_plan(id, ability, x, y).get("effects", {})

func ability_plan(id: int, ability: int, x: int, y: int) -> Dictionary:
	return {} if _replaying else native.ability_plan(id, ability, x, y)
func movement_route(id: int, x: int, y: int) -> Array:
	return movement_plan(id, x, y).get("tiles", [])
func movement_plan(id: int, x: int, y: int) -> Dictionary:
	return {} if _replaying else native.movement_plan(id, x, y)
func set_language(value: String) -> bool: return native.set_language(value)
func submit_player_name(id: int, value: String) -> bool:
	return not _replaying and native.submit_player_name(id, value)
func buy_shop_offer(member: int, offer: int, player := 1) -> bool:
	return not _replaying and shop.buy(member, offer, player)
func set_shop_ready(player: int, value: bool) -> bool:
	return not _replaying and shop.set_ready(player, value)
func reset_shop_readiness() -> void: shop.clear_readiness()

func submit_management(kind: String, member := 0, item := 0, stage := 0) -> bool:
	if kind == "proceed" and shop.active() and not shop.finished: return false
	return not _replaying and native.submit_management(kind, member, item, stage)

func start_package(bytes: PackedByteArray, campaign: String, players := 1, save_root := "", chosen_language := "") -> bool:
	players = clampi(players, 1, 2)
	if save_root.is_empty(): return native.start_package(bytes, campaign, players, save_root, chosen_language)
	var info: Dictionary = native.inspect_campaign(bytes, campaign)
	if not info.get("ok", false):
		_error = str(info.get("detail", info.get("error", "")))
		return false
	# Compatible package updates may change their bytes (e.g. translations),
	# but retain the actual package identity and content revision.
	var identity := "%s:%s:%s:%d" % [info.gameId, info.contentRevision, campaign, players]
	checkpoints = Checkpoint.new(save_root.path_join(str(info.gameId)), campaign, identity.sha256_text(), "local-%d" % players)
	var saved: Dictionary = checkpoints.read(0)
	if not checkpoints.error.is_empty():
		if not checkpoints.keep_rejected_auto():
			_error = Localization.text("player.recovery.unavailable")
			return false
		_events.append({"type": "recovery_notice", "key": "player.recovery.unavailable"})
	if not native.start_package(bytes, campaign, players, save_root, chosen_language): return false
	if saved.is_empty(): return true
	if native.started_from_battle_checkpoint() and int(saved.get("native_slot", 0)) == 0: return true
	var slot := _journal_slot(saved)
	if slot < 0 or (slot > 0 and not native.load_checkpoint(slot)):
		if not checkpoints.keep_rejected_auto():
			_error = Localization.text("player.recovery.unavailable")
			return false
		_events.append({"type": "recovery_notice", "key": "player.recovery.unavailable"})
		return true
	_native_slot = slot
	if native.started_from_battle_checkpoint(): return true
	if not native.restore_campaign_checkpoint(saved.base, false):
		if not checkpoints.keep_rejected_auto():
			_error = Localization.text("player.recovery.unavailable")
			return false
		_events.append({"type": "recovery_notice", "key": "player.recovery.unavailable"})
		return true
	_fallback = saved.base
	_saved = saved
	_base = saved.base
	_commands = saved.commands.duplicate(true)
	_replaying = true
	_replay_progress_at = Time.get_ticks_msec()
	return true

func _journal_slot(saved: Dictionary) -> int:
	if saved.has("native_slot"): return saved.native_slot
	# Older journals omitted their slot. Match the saved boundary before
	# replaying onto an independent checkpoint.
	var automatic: PackedByteArray = native.campaign_checkpoint_bytes()
	if saved.base == automatic: return 0
	var matched := -1
	for entry: Dictionary in native.checkpoint_slots():
		if not entry.exists or saved.base != native.campaign_checkpoint_bytes(entry.index): continue
		if matched != -1: return -1
		matched = entry.index
	return 0 if matched == -1 and automatic.is_empty() else matched

func submit_intent(kind: String, unit := 0, target := 0, x := 0, y := 0, content := 0, request := 0, ground := 0, category := "item", carried := 0, copy := 0) -> void:
	if _replaying or _pending.has(request):
		_events.append({"type": "refused", "request_id": request, "message": Localization.text("player.recovery.restoring")})
		return
	if kind in ["retry_battle", "accept_defeat"]:
		_retry_in_flight = kind == "retry_battle"
		native.submit_intent(kind)
		return
	_pending[request] = {"kind": kind, "unit": unit, "target": target, "x": x, "y": y, "content": content, "ground": ground, "category": category, "carried": carried}
	if copy != 0: _pending[request].weapon_copy_id = copy
	native.submit_intent(kind, unit, target, x, y, content, request, ground, category, carried, copy)

func submit_battle_purchase(unit: int, offer: int, player: int, request: int) -> void:
	if _replaying or not _snapshot.get("native_battle_journal", false):
		_events.append({"type": "refused", "request_id": request, "message": Localization.text("player.recovery.restoring")})
		return
	native.submit_battle_purchase(unit, offer, player, request)

func _remember(event: Dictionary) -> void:
	var kind := str(event.get("type", ""))
	if kind in BOOTSTRAP: _bootstrap[kind] = event.duplicate(true)
	if kind == "management":
		_bootstrap["recovery_stage"] = {"type": "recovery_stage", "company": event.get("company", {}).duplicate(true)}
	if kind == "dialogue" and _replaying and _saved.commands.is_empty():
		_opening_dialogues.append(event.duplicate(true))
	if kind in ["battle_begins", "management"]:
		_visited.clear()
		if not _replaying:
			if kind == "battle_begins" and event.snapshot.get("native_battle_journal", false):
				_commands.clear()
				_base.clear()
			elif kind == "battle_begins" and _retry_in_flight:
				Checkpoint.keep_deployment(_commands)
			else:
				_commands.clear()
				_base = native.campaign_checkpoint_bytes()
		_retry_in_flight = false
		if kind == "battle_begins":
			_bootstrap.erase("management")
			_bootstrap.erase("campaign_ended")
			_bootstrap.erase("battle_retry")
		else:
			_snapshot.clear()
			_bootstrap.erase("battle_begins")
			_bootstrap.erase("snapshot")
	if kind == "battle_ended":
		_retry_in_flight = false
		_bootstrap.erase("battle_retry")
	if kind in ["snapshot", "battle_begins", "deployment_begins"]:
		_snapshot = event.get("snapshot", {}).duplicate(true)
		if not _snapshot.get("deploying", false): _bootstrap.erase("deployment_begins")
	# Rebuild exploration from real friendly snapshots and native motion routes.
	# No extra gameplay state or alternate visibility rules are saved.
	VisualVisibility.remember_exploration(_visited, event, _snapshot)
	if kind == "checkpoint_saved" and event.get("successful", false) and not _replaying and _snapshot.is_empty():
		_base = native.campaign_checkpoint_bytes()
	if kind == "campaign_ended" and not _replaying:
		_base.clear()
		_commands.clear()
		if checkpoints != null: checkpoints.erase_auto()

func poll() -> Array:
	var events: Array = native.poll()
	for event: Dictionary in events:
		if not _replaying: shop.observe(event)
		var request := int(event.get("request_id", 0))
		if _pending.has(request) and event.get("type") in ["snapshot", "refused"]:
			if event.get("type") == "snapshot" and not event.snapshot.get("native_battle_journal", false):
				_commands.append(_pending[request])
			_pending.erase(request)
		if _replaying and request == _replay_request and event.get("type") in ["snapshot", "refused"]:
			if event.get("type") == "refused":
				_fail_restore()
				return _drain()
			_replay_request = 0
		_remember(event)
		# An automatic enemy turn can emit several snapshots in one batch.
		# Remember reaching the saved state even if it has already advanced.
		if _replaying and _replay_next == _saved.commands.size() and _replay_request == 0 and Checkpoint.same_state(_snapshot, _saved.snapshot):
			_replay_matched = true
	if _replaying:
		if not events.is_empty(): _replay_progress_at = Time.get_ticks_msec()
		_replay_step(events)
	else:
		if not events.is_empty(): _persist()
		_events.append_array(events)
		shop.pump()
		_events.append_array(shop.drain())
	return _drain()

func _drain() -> Array:
	var events := _events
	_events = []
	return events

func _persist() -> void:
	if checkpoints == null or _snapshot.get("native_battle_journal", false) or _base.is_empty() or not _pending.is_empty(): return
	var ok: bool = checkpoints.write(0, _base, _commands, _snapshot, _native_slot)
	if not ok and not _write_failed:
		_events.append({"type": "recovery_notice", "key": "player.recovery.save_failed"})
	_write_failed = not ok

func _replay_step(events: Array) -> void:
	if Time.get_ticks_msec() - _replay_progress_at > 30000:
		_fail_restore()
		return
	for event: Dictionary in events:
		if event.get("type") == "management":
			if _saved.commands.is_empty() and _saved.snapshot.is_empty():
				_finish_restore()
				return
			native.submit_management("proceed")
	if _replay_request != 0 or _snapshot.is_empty(): return
	if _replay_next < _saved.commands.size():
		var command: Dictionary = _saved.commands[_replay_next]
		_replay_request = REPLAY_REQUEST_BASE + _replay_next
		_replay_next += 1
		native.submit_intent(str(command.kind), int(command.get("unit", 0)), int(command.get("target", 0)), int(command.get("x", 0)), int(command.get("y", 0)), int(command.get("content", 0)), _replay_request, int(command.get("ground", 0)), str(command.get("category", "item")), int(command.get("carried", 0)), int(command.get("weapon_copy_id", 0)))
	elif _replay_matched or Checkpoint.same_state(_snapshot, _saved.snapshot):
		_finish_restore()
	elif _snapshot.get("active_side", "first") != "second":
		_fail_restore()

func _finish_restore() -> void:
	_replaying = false
	_saved.clear()
	if _snapshot.is_empty():
		_commands.clear()
		_base = native.campaign_checkpoint_bytes()
	_persist()
	for kind: String in BOOTSTRAP:
		if not _bootstrap.has(kind): continue
		var event: Dictionary = _bootstrap[kind].duplicate(true)
		if kind == "battle_visual_visibility":
			event["recovered_positions"] = _visited.values()
		if kind == "battle_begins":
			event.snapshot = _snapshot.duplicate(true)
			event["recovered"] = true
		event.request_id = 0
		shop.observe(event)
		_events.append(event)
	_events.append_array(shop.drain())
	_events.append_array(_opening_dialogues)
	_opening_dialogues.clear()

func _fail_restore() -> void:
	_replaying = false
	_saved.clear()
	_pending.clear()
	_commands.clear()
	_base.clear()
	_snapshot.clear()
	_bootstrap.clear()
	_visited.clear()
	_opening_dialogues.clear()
	if checkpoints.keep_rejected_auto() and native.restore_campaign_checkpoint(_fallback):
		_events.append({"type": "recovery_notice", "key": "player.recovery.unavailable"})
	else:
		native.stop()
		_error = Localization.text("player.recovery.unavailable")
		_events.append({"type": "session_failed", "message": _error})

func set_backgrounded(value: bool) -> void:
	_replay_progress_at = Time.get_ticks_msec()
	if value and not _replaying:
		var events := poll()
		_events.append_array(events)

func load_checkpoint(slot: int) -> bool:
	if shop.busy():
		_error = Localization.text("player.shop.saving")
		return false
	if not native.load_checkpoint(slot): return false
	_native_slot = slot
	_clear_recovery()
	return true
func reset_progress() -> bool:
	if shop.busy():
		_error = Localization.text("player.shop.saving")
		return false
	if not native.reset_progress(): return false
	_native_slot = 0
	_clear_recovery()
	return true
func _clear_recovery() -> void:
	shop.reset()
	_replaying = false
	_retry_in_flight = false
	_saved.clear()
	_fallback.clear()
	_replay_request = 0
	_replay_next = 0
	_replay_matched = false
	_write_failed = false
	_error = ""
	if checkpoints != null: checkpoints.erase_auto()
	_commands.clear()
	_pending.clear()
	_base.clear()
	_snapshot.clear()
	_bootstrap.clear()
	_visited.clear()
	_opening_dialogues.clear()
	_events.clear()
func stop() -> void:
	if _stopped: return
	if not _replaying: poll()
	_stopped = true
	native.stop()

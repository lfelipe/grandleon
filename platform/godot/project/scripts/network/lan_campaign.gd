# SPDX-License-Identifier: MIT
# Native host authority; the guest consumes the exact presentation stream and
# query results from that host. The guest never simulates an independent game.
extends RefCounted
const REMOTE_REQUEST_BASE := 1000000000
const REPLAY_REQUEST_BASE := 3000000000
const Checkpoint = preload("res://scripts/network/lan_checkpoint.gd")
const VisualVisibility = preload("res://scripts/visual_visibility.gd")
const BOOTSTRAP := [
	"campaign_begun", "definitions", "battle_begins", "battle_surroundings",
	"battle_visual_visibility", "deployment_begins", "snapshot", "management",
	"campaign_ended", "battle_retry",
]
var net: Node
var native
var shop
var _shop_state: Dictionary = {}
var _shop_next_request := 0
var _shop_waiting_request := 0
var _shop_last_remote_request := 0
var _events: Array = []
var _snapshot: Dictionary = {}
var _visited: Dictionary = {}
var _cache: Dictionary = {}
var _bootstrap: Dictionary = {}
var _queries: Dictionary = {}
var _forecasts: Dictionary = {}
var _retry_sequence := 0
var _retry_in_flight := false
var _threat_revision := 0
var _threat_cache: Dictionary = {}
var _threat_pending: Dictionary = {}
var _error := ""
var _last_remote_request := 0
var _next_state_request := 0
var _state_generation := 0
var _stopped := false
var checkpoints: RefCounted
var _journal: Array = []
var _pending_journal: Dictionary = {}
var _journal_base := PackedByteArray()
var _replaying := false
var _replay_data: Dictionary = {}
var _replay_next := 0
var _replay_request := 0
var _replay_matched := false
var _replay_progress_at := 0

func _init(transport: Node) -> void:
	net = transport
	native = ClassDB.instantiate("GrandleonSession")
	shop = load("res://scripts/shop_session.gd").new(native)
	net.message_received.connect(_message)
	net.status_changed.connect(_shop_connection_changed)

func package_presentation(bytes: PackedByteArray) -> Dictionary: return native.package_presentation(bytes)
func package_languages(bytes: PackedByteArray) -> Dictionary: return native.package_languages(bytes)
func player_version() -> String: return native.player_version()
func inspect_campaign(bytes: PackedByteArray, key: String) -> Dictionary: return native.inspect_campaign(bytes, key)
func last_error() -> String: return _error if not _error.is_empty() else native.last_error()
func running() -> bool: return not _stopped and (native.running() if net.role == "host" else net.connected)
func language() -> String: return str(net.metadata.get("language", "en"))
func has_progress() -> bool: return native.has_progress() if net.role == "host" else false
func localized_state() -> Dictionary: return native.localized_state() if net.role == "host" else _cache.get("localized", {})
func localized_dialogue(id: int) -> Dictionary: return native.localized_dialogue(id) if net.role == "host" else {}
func checkpoint_slots() -> Array:
	if net.role != "host" or checkpoints == null: return []
	var slots: Array = []
	for index in range(1, 4): slots.append({"index": index, "exists": checkpoints.exists(index), "active": false})
	return slots
func is_restoring() -> bool: return _replaying
func checkpoint_save_ready() -> bool:
	return net.role == "host" and checkpoints != null and not _replaying and not _retry_in_flight and not shop.busy() and _pending_journal.is_empty() and not _journal_base.is_empty()
func save_checkpoint(slot: int) -> bool:
	if net.role != "host":
		_error = Localization.text("lan.host_saves")
		return false
	if slot < 1 or slot > 3 or not checkpoint_save_ready(): return false
	var saved: bool = checkpoints.write(slot, _journal_base, _journal, _snapshot)
	if not saved: _error = Localization.text(checkpoints.error)
	return saved
func load_checkpoint(slot: int) -> bool:
	if net.role != "host" or shop.busy() or checkpoints == null or slot < 1 or slot > 3: return false
	var saved: Dictionary = checkpoints.read(slot)
	if saved.is_empty():
		_error = Localization.text(checkpoints.error if not checkpoints.error.is_empty() else "lan.invalid_save")
		return false
	return _restore(saved)

func reset_progress() -> bool:
	if net.role != "host" or not net.connected or shop.busy(): return false
	if not native.reset_progress(): return false
	if checkpoints != null: checkpoints.erase_auto()
	_journal.clear()
	_pending_journal.clear()
	_journal_base.clear()
	_clear_state()
	net.send_message({"type": "reset_presentation"})
	return true
func set_language(value: String) -> bool:
	if net.role != "host":
		_error = Localization.text("lan.host_language")
		return false
	if not native.set_language(value): return false
	net.metadata.language = native.language()
	_send_language_state()
	return true

func _send_language_state() -> void:
	var state: Dictionary = native.localized_state()
	net.send_message({"type": "language", "language": state.get("language", language()), "state": state})

func start_package(bytes: PackedByteArray, campaign: String, _players := 2, save_root := "", chosen_language := "") -> bool:
	net.attach(self)
	if net.role == "host":
		if save_root.is_empty(): return native.start_package(bytes, campaign, 2, save_root, chosen_language)
		var info := inspect_campaign(bytes, campaign)
		if not info.get("ok", false):
			_error = str(info.get("detail", info.get("error", "")))
			return false
		var package_hash := Checkpoint.hash_bytes(bytes)
		# LAN journals replay the exact package. Keep older revisions and other
		# projects' journals available when returning to their original package.
		var journal_root := save_root.path_join(str(info.gameId)).path_join(package_hash)
		checkpoints = Checkpoint.new(journal_root, campaign, package_hash)
		if not _copy_matching_legacy_checkpoints(save_root, campaign, package_hash):
			_error = Localization.text("lan.storage_error")
			return false
		var saved: Dictionary = checkpoints.read(0)
		if not checkpoints.error.is_empty():
			if not checkpoints.keep_rejected_auto():
				_error = Localization.text("lan.storage_error")
				return false
			_events.append({"type": "recovery_notice", "key": "player.recovery.unavailable"})
		if not native.start_package(bytes, campaign, 2, save_root, chosen_language): return false
		if not saved.is_empty() and not _restore(saved):
			if not checkpoints.keep_rejected_auto(): return false
			_error = ""
			_events.append({"type": "recovery_notice", "key": "player.recovery.unavailable"})
			if not native.running(): return native.start_package(bytes, campaign, 2, save_root, chosen_language)
	return true

func _copy_matching_legacy_checkpoints(save_root: String, campaign: String, package_hash: String) -> bool:
	var marker: String = checkpoints.root.path_join(".legacy-checked")
	if FileAccess.file_exists(marker): return true
	var legacy := Checkpoint.new(save_root, campaign, package_hash)
	for slot in range(4):
		if checkpoints.exists(slot): continue
		var saved: Dictionary = legacy.read(slot)
		if not saved.is_empty() and not checkpoints.write(slot, saved.base, saved.commands, saved.snapshot):
			return false
	if DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(checkpoints.root)) != OK: return false
	var marker_file := FileAccess.open(marker, FileAccess.WRITE)
	if marker_file == null: return false
	marker_file.close()
	return true

func _clear_state() -> void:
	shop.reset()
	_shop_state.clear()
	_shop_waiting_request = 0
	_bootstrap.clear()
	_snapshot.clear()
	_visited.clear()
	_retry_in_flight = false
	_queries.clear()
	_forecasts.clear()
	_invalidate_threats(_threat_revision + 1)
	_state_generation += 1

func resynchronize() -> void:
	_events.clear()
	_events.append({"type": "network_resync"})
	_last_remote_request = 0
	net.send_message({"type": "state_request"})

func _remember(event: Dictionary) -> void:
	var kind := str(event.get("type", ""))
	if kind == "battle_retry" and net.role == "host" and not event.has("token"):
		_retry_sequence += 1
		event.token = _retry_sequence
		event.votes = [false, false]
	if kind in BOOTSTRAP:
		_bootstrap[kind] = event.duplicate(true)
	if kind == "battle_begins":
		_visited.clear()
		if not _replaying and net.role == "host":
			if _retry_in_flight:
				Checkpoint.keep_deployment(_journal)
			else:
				_journal.clear()
				_journal_base = native.campaign_checkpoint_bytes()
		_retry_in_flight = false
		_bootstrap.erase("battle_retry")
		_bootstrap.erase("management")
		_bootstrap.erase("campaign_ended")
	if kind == "battle_ended":
		_retry_in_flight = false
		_bootstrap.erase("battle_retry")
	if kind == "campaign_ended" and net.role == "host" and not _replaying:
		_journal.clear()
		_journal_base.clear()
		_pending_journal.clear()
		if checkpoints != null: checkpoints.erase_auto()
	if kind == "management":
		_snapshot.clear()
		_visited.clear()
		if not _replaying:
			_journal.clear()
			_journal_base = native.campaign_checkpoint_bytes()
		_bootstrap.erase("battle_begins")
		_bootstrap.erase("snapshot")
	if kind in ["snapshot", "battle_begins", "deployment_begins"]:
		_snapshot = event.get("snapshot", {}).duplicate(true)
		if not _snapshot.get("deploying", false): _bootstrap.erase("deployment_begins")
	if net.role == "host" and kind in ["snapshot", "battle_begins", "deployment_begins", "management", "campaign_ended"]:
		_invalidate_threats(_threat_revision + 1)
	if net.role == "host":
		VisualVisibility.remember_exploration(_visited, event, _snapshot)

func _refresh_queries() -> void:
	_queries.clear()
	_forecasts.clear()
	for unit: Dictionary in _snapshot.get("units", []):
		if unit.get("side", "") != "first" or int(unit.get("player", 1)) != 2 or not unit.get("on_board", false): continue
		var id := int(unit.id)
		if _snapshot.get("deploying", false): _queries[_query_key("deploy", id, 0)] = native.query_tiles("deploy", id, 0)
		for kind: String in ["move", "attack", "talk"]:
			_queries[_query_key(kind, id, 0)] = native.query_tiles(kind, id, 0)
		for ability: Variant in unit.get("abilities", []):
			_queries[_query_key("ability", id, int(ability))] = native.query_tiles("ability", id, int(ability))
		for weapon: Variant in unit.get("weapons", []):
			_queries[_query_key("attack", id, int(weapon))] = native.query_tiles("attack", id, int(weapon))
		for target: Dictionary in _snapshot.get("units", []):
			if target.get("side", "") != "second" or not target.get("on_board", false): continue
			_forecasts[str(id) + ":" + str(target.id)] = native.forecast_attack(id, int(target.id))
			for weapon: Variant in unit.get("weapons", []):
				_forecasts[_forecast_key(id, int(target.id), int(weapon))] = native.forecast_attack(id, int(target.id), int(weapon))

func _query_key(kind: String, id: int, content: int) -> String: return kind + ":" + str(id) + ":" + str(content)
func _forecast_key(id: int, target: int, weapon: int) -> String:
	return str(id) + ":" + str(target) + (":" + str(weapon) if weapon != 0 else "")
func query_tiles(kind: String, id: int, content := 0) -> Array:
	if kind == "threat": return _query_threat(id)
	return native.query_tiles(kind, id, content) if net.role == "host" else _queries.get(_query_key(kind, id, content), [])
func forecast_attack(id: int, target: int, weapon := 0) -> Dictionary:
	return native.forecast_attack(id, target, weapon) if net.role == "host" else _forecasts.get(_forecast_key(id, target, weapon), {})

func _invalidate_threats(revision: int) -> void:
	_threat_revision = revision
	_threat_cache.clear()
	_threat_pending.clear()

func _query_threat(id: int) -> Array:
	# Ask only about the unit the guest inspects. Each board revision clears
	# the cache, including commands that do not end an activation.
	if _threat_cache.has(id):
		return _threat_cache[id]
	if net.role == "host":
		for unit: Dictionary in _snapshot.get("units", []):
			if int(unit.id) == id and unit.get("side") == "second" and unit.get("on_board", false):
				var tiles: Array = native.query_tiles("threat", id, 0)
				_threat_cache[id] = tiles
				return tiles
	elif net.connected and not net.game_paused and not _threat_pending.has(id):
		_threat_pending[id] = true
		net.send_message({
			"type": "threat_query", "unit": id,
			"revision": _threat_revision, "generation": _state_generation,
		})
	return []

func _can_command(id: int, seat: int) -> bool:
	for unit: Dictionary in _snapshot.get("units", []):
		if int(unit.get("id", 0)) == id:
			return unit.get("side", "") == "first" and int(unit.get("player", 1)) == seat + 1 and unit.get("on_board", false)
	return false

func _refuse(request: int, message: String) -> void:
	_events.append({"type": "refused", "request_id": request, "message": message})

func submit_intent(kind: String, unit := 0, target := 0, x := 0, y := 0, content := 0, request := 0, ground := 0, category := "item", carried := 0) -> void:
	if not net.connected or net.game_paused or _replaying:
		_refuse(request, Localization.text("lan.waiting"))
		return
	if kind not in ["move", "attack", "ability", "item", "talk", "wait", "deploy", "begin", "pick_up", "drop_carried", "exchange_carried", "finish_collection"]:
		_refuse(request, Localization.text("lan.invalid_command"))
		return
	if not _can_command(unit, net.local_seat()) and not (kind in ["begin", "finish_collection"] and net.role == "host"):
		_refuse(request, Localization.text("lan.other_army"))
		return
	if net.role == "host":
		_pending_journal[request] = {"kind": kind, "unit": unit, "target": target, "x": x, "y": y, "content": content, "ground": ground, "category": category, "carried": carried}
		native.submit_intent(kind, unit, target, x, y, content, request, ground, category, carried)
	else:
		net.send_message({"type": "intent", "kind": kind, "unit": unit, "target": target, "x": x, "y": y, "content": content, "ground": ground, "category": category, "carried": carried, "request": request, "generation": _state_generation})

func vote_retry(retry: bool) -> void:
	var prompt: Dictionary = _bootstrap.get("battle_retry", {})
	if prompt.is_empty() or not net.connected or net.game_paused or _replaying: return
	if net.role == "host":
		_apply_retry_vote(0, retry)
	else:
		net.send_message({"type": "retry_vote", "token": prompt.token, "retry": retry, "generation": _state_generation})


func _apply_retry_vote(seat: int, retry: bool) -> void:
	var prompt: Dictionary = _bootstrap.get("battle_retry", {})
	if prompt.is_empty() or _retry_in_flight: return
	if not retry:
		_retry_in_flight = true
		native.submit_intent("accept_defeat", 0, 0, 0, 0, 0, 0, 0, "item", 0)
	elif not prompt.votes[seat]:
		prompt.votes[seat] = true
		var event := prompt.duplicate(true)
		_events.append(event)
		net.send_message({"type": "retry_update", "prompt": event, "generation": _state_generation})
		if prompt.votes[0] and prompt.votes[1]:
			_retry_in_flight = true
			native.submit_intent("retry_battle", 0, 0, 0, 0, 0, 0, 0, "item", 0)


func buy_shop_offer(member: int, offer: int, player := 1) -> bool:
	if not net.connected or net.game_paused or _replaying or player != net.local_seat() + 1: return false
	if net.role == "host": return shop.buy(member, offer, 1)
	if _shop_waiting_request != 0 or not _guest_owns(member) or _shop_state.get("finished", true): return false
	return _send_shop_action({"kind":"buy", "member":member, "offer":offer})
func set_shop_ready(player: int, value: bool) -> bool:
	if not net.connected or net.game_paused or _replaying or player != net.local_seat() + 1: return false
	if net.role == "host": return shop.set_ready(1, value)
	if _shop_waiting_request != 0 or _shop_state.get("finished", true): return false
	return _send_shop_action({"kind":"ready", "ready":value})
func _guest_owns(member: int) -> bool:
	for hero: Dictionary in _bootstrap.get("management", {}).get("company", {}).get("roster", []):
		if int(hero.get("member_id", 0)) == member: return int(hero.get("local_player", 1)) == 2 and hero.get("availability") in ["available", "retired"]
	return false
func _send_shop_action(value: Dictionary) -> bool:
	if str(_shop_state.get("token", "")).is_empty(): return false
	_shop_next_request += 1
	_shop_waiting_request = _shop_next_request
	value.merge({"type":"shop_action", "request":_shop_next_request, "generation":_state_generation, "token":str(_shop_state.token)})
	net.send_message(value)
	return true

func submit_management(kind: String, member := 0, item := 0, stage := 0) -> bool:
	# Fixed-formation preparation is automatic in the player. On the guest the
	# same callback simply waits for the host's result instead of issuing it twice.
	if net.role != "host": return kind == "proceed"
	if kind == "proceed" and shop.active() and not shop.finished: return false
	return net.connected and not net.game_paused and native.submit_management(kind, member, item, stage)
func submit_player_name(id: int, value: String) -> bool:
	return net.role == "host" and native.submit_player_name(id, value)

func poll() -> Array:
	if net.role == "host":
		var events: Array = native.poll()
		for event: Dictionary in events:
			if not _replaying: shop.observe(event)
		if not _replaying and net.connected and not net.game_paused: shop.pump()
		events.append_array(shop.drain())
		if not events.is_empty():
			var changed := false
			for event: Dictionary in events:
				var request := int(event.get("request_id", 0))
				if _pending_journal.has(request) and event.get("type") in ["snapshot", "refused"]:
					if event.get("type") == "snapshot": _journal.append(_pending_journal[request])
					_pending_journal.erase(request)
				if _replaying and request == _replay_request and event.get("type") in ["snapshot", "refused"]:
					if event.get("type") == "refused":
						_fail_restore()
						return _drain()
					_replay_request = 0
				_remember(event)
				if _replaying and not _replay_matched and _replay_next == _replay_data.commands.size() and _replay_request == 0 and Checkpoint.same_state(_snapshot, _replay_data.snapshot):
					_replay_matched = true
				if event.get("type") in ["snapshot", "battle_begins", "deployment_begins"]: changed = true
			if _replaying:
				_replay_progress_at = Time.get_ticks_msec()
				_replay_step(events)
				return _drain()
			if changed: _refresh_queries()
			if checkpoints != null and _pending_journal.is_empty() and not _journal_base.is_empty():
				if not checkpoints.write(0, _journal_base, _journal, _snapshot):
					_events.append({"type": "network_save_failed"})
			var remote_events := _translate_requests(events, true)
			net.send_message({
				"type": "events", "events": remote_events, "queries": _queries, "forecasts": _forecasts,
				"generation": _state_generation, "threat_revision": _threat_revision,
			})
			_events.append_array(_translate_requests(events, false))
		elif _replaying:
			_replay_step([])
	return _drain()

func _drain() -> Array:
	var result := _events
	_events = []
	return result

func _translate_requests(events: Array, guest: bool) -> Array:
	var output := events.duplicate(true)
	for event: Dictionary in output:
		var request := int(event.get("request_id", 0))
		event.request_id = (request - REMOTE_REQUEST_BASE if request >= REMOTE_REQUEST_BASE else 0) if guest else (request if request < REMOTE_REQUEST_BASE else 0)
	return output

func peer_rejoined() -> void:
	_last_remote_request = 0
	_shop_last_remote_request = 0
	shop.reconnect()
	send_bootstrap()

func _shop_connection_changed() -> void:
	if net.connected:
		if net.game_paused: _threat_pending.clear()
		return
	_invalidate_threats(_threat_revision)
	_shop_waiting_request = 0
	if net.role == "host": shop.reconnect()
	else:
		_shop_state.clear()
		_events.append({"type":"shop_disconnected"})

func _bootstrap_events() -> Array:
	var events: Array = [{"type": "network_resync"}]
	for kind: String in BOOTSTRAP:
		if _bootstrap.has(kind):
			var event: Dictionary = _bootstrap[kind].duplicate(true)
			if kind == "battle_visual_visibility":
				event.recovered_positions = _visited.values()
			if kind == "battle_begins" and not _snapshot.is_empty():
				event.snapshot = _snapshot.duplicate(true)
				event.recovered = true
			event.request_id = 0
			events.append(event)
	return events

func send_bootstrap() -> void:
	if _replaying: return
	var events := _bootstrap_events()
	if shop.active(): events.append(shop.state())
	net.send_message({
		"type": "events", "events": events, "queries": _queries, "forecasts": _forecasts,
		"generation": _state_generation, "threat_revision": _threat_revision,
	})
	_send_language_state()

func _shop_response(request: int, token: String, successful: bool) -> void:
	var event := {"type":"shop_result", "player":2, "request":request, "token":token, "successful":successful}
	net.send_message({"type":"events", "events":[event], "queries":_queries, "forecasts":_forecasts, "generation":_state_generation})
func _receive_shop_action(value: Dictionary) -> void:
	# The authenticated peer is always player 2. No supplied seat/army can
	# widen that authority, including a valid ID belonging to player 1.
	if not value.get("request") is int: return
	var request := int(value.request)
	if request <= _shop_last_remote_request or request >= REMOTE_REQUEST_BASE: return
	_shop_last_remote_request = request
	var action: Variant = value.get("kind")
	var typed: bool = action is String and action in ["buy", "ready"] and value.get("generation") is int and value.get("token") is String
	for key: Variant in value:
		if key not in ["type", "kind", "request", "generation", "token", "member", "offer", "ready"]: typed = false
	if action == "buy": typed = typed and value.get("member") is int and value.get("offer") is int and not value.has("ready")
	if action == "ready": typed = typed and value.get("ready") is bool and not value.has("member") and not value.has("offer")
	if not typed or not net.connected or net.game_paused or _replaying or int(value.get("generation", -1)) != _state_generation or str(value.get("token", "")) != shop.token:
		_shop_response(request, str(value.get("token", "")), false)
		return
	if action == "buy":
		if not shop.buy(int(value.member), int(value.offer), 2, request): _shop_response(request, shop.token, false)
	else:
		_shop_response(request, shop.token, shop.set_ready(2, bool(value.ready)))

func _message(value: Dictionary) -> void:
	var kind := str(value.get("type", ""))
	if net.role == "host":
		if kind == "shop_action":
			_receive_shop_action(value)
		elif kind == "state_request":
			if Time.get_ticks_msec() < _next_state_request: return
			_next_state_request = Time.get_ticks_msec() + 250
			send_bootstrap()
		elif kind == "retry_vote":
			var prompt: Dictionary = _bootstrap.get("battle_retry", {})
			if not _replaying and not net.game_paused and not prompt.is_empty() and (
				value.get("generation") == _state_generation and value.get("token") == prompt.token and value.get("retry") is bool
			):
				_apply_retry_vote(1, value.retry)
		elif kind == "threat_query":
			if (
				_replaying or net.game_paused or not value.get("unit") is int
				or value.get("generation") != _state_generation or value.get("revision") != _threat_revision
			):
				return
			var id := int(value.unit)
			net.send_message({
				"type": "threat_result", "unit": id, "tiles": _query_threat(id),
				"revision": _threat_revision, "generation": _state_generation,
			})
		elif kind == "intent":
			var request := int(value.get("request", 0))
			if request <= _last_remote_request or request >= REMOTE_REQUEST_BASE: return
			_last_remote_request = request
			var action := str(value.get("kind", ""))
			var typed := Checkpoint.valid_command(value)
			if not typed or _replaying or net.game_paused or int(value.get("generation", -1)) != _state_generation or action not in ["move", "attack", "ability", "item", "talk", "wait", "deploy", "pick_up", "drop_carried", "exchange_carried"] or not _can_command(int(value.get("unit", 0)), 1):
				net.send_message({"type": "events", "events": [{"type": "refused", "request_id": request, "message": Localization.text("lan.invalid_command")}], "queries": _queries, "forecasts": _forecasts, "generation": _state_generation})
				return
			_pending_journal[REMOTE_REQUEST_BASE + request] = {"kind": action, "unit": int(value.unit), "target": int(value.get("target", 0)), "x": int(value.get("x", 0)), "y": int(value.get("y", 0)), "content": int(value.get("content", 0)), "ground": int(value.get("ground", 0)), "category": str(value.get("category", "item")), "carried": int(value.get("carried", 0))}
			native.submit_intent(action, int(value.unit), int(value.get("target", 0)), int(value.get("x", 0)), int(value.get("y", 0)), int(value.get("content", 0)), REMOTE_REQUEST_BASE + request, int(value.get("ground", 0)), str(value.get("category", "item")), int(value.get("carried", 0)))
	elif kind == "events" and value.get("events") is Array and value.get("queries") is Dictionary and value.get("forecasts") is Dictionary:
		_queries = value.queries
		_forecasts = value.forecasts
		_state_generation = int(value.get("generation", _state_generation))
		var revision := int(value.get("threat_revision", _threat_revision))
		if revision != _threat_revision:
			_invalidate_threats(revision)
		for event: Variant in value.events:
			if event is Dictionary:
				if event.get("type") == "shop_state":
					if str(event.get("token", "")) != str(_shop_state.get("token", "")): _shop_waiting_request = 0
					_shop_state = event.duplicate(true)
				if event.get("type") == "shop_result" and int(event.get("player", 0)) == 2 and int(event.get("request", 0)) == _shop_waiting_request:
					_shop_waiting_request = 0
				_remember(event)
				_events.append(event)
	elif kind == "retry_update" and value.get("generation") == _state_generation and value.get("prompt") is Dictionary:
		var prompt: Dictionary = value.prompt
		var current: Dictionary = _bootstrap.get("battle_retry", {})
		if prompt.get("token") == current.get("token") and prompt.get("votes") is Array and prompt.votes.size() == 2:
			_remember(prompt)
			_events.append(prompt)
	elif kind == "threat_result" and (
		value.get("revision") == _threat_revision and value.get("generation") == _state_generation
		and value.get("unit") is int and _threat_pending.has(value.unit) and value.get("tiles") is Array
	):
		_threat_pending.erase(value.unit)
		_threat_cache[value.unit] = value.tiles
		_events.append({"type": "threat_result"})
	elif kind == "reset_presentation":
		_events.clear()
		_events.append({"type": "network_resync"})
	elif kind == "language":
		net.metadata.language = str(value.get("language", "en"))
		_cache.localized = value.get("state", {})
		_events.append({"type": "network_language", "language": net.metadata.language, "state": _cache.localized})

func stop() -> void:
	if _stopped: return
	_stopped = true
	native.stop()
	if net.message_received.is_connected(_message): net.message_received.disconnect(_message)
	if net.status_changed.is_connected(_shop_connection_changed): net.status_changed.disconnect(_shop_connection_changed)
	if net.adapter == self: net.leave()


func _restore(saved: Dictionary) -> bool:
	if not native.restore_campaign_checkpoint(saved.base):
		_error = native.last_error()
		return false
	_clear_state()
	_pending_journal.clear()
	_journal = saved.commands.duplicate(true)
	_journal_base = saved.base
	_replay_data = saved
	_replay_next = 0
	_replay_request = 0
	_replay_matched = false
	_replay_progress_at = Time.get_ticks_msec()
	_replaying = true
	net.send_message({"type": "reset_presentation"})
	return true

func _replay_step(events: Array) -> void:
	if Time.get_ticks_msec() - _replay_progress_at > 30000:
		_fail_restore()
		return
	for event: Dictionary in events:
		if event.get("type") == "management":
			if _replay_data.commands.is_empty() and _replay_data.snapshot.is_empty():
				_finish_restore()
				return
			native.submit_management("proceed")
	if _snapshot.is_empty() or _replay_request != 0: return
	if _replay_next < _replay_data.commands.size():
		var command: Dictionary = _replay_data.commands[_replay_next]
		_replay_request = REPLAY_REQUEST_BASE + _replay_next
		_replay_next += 1
		native.submit_intent(str(command.kind), int(command.get("unit", 0)), int(command.get("target", 0)), int(command.get("x", 0)), int(command.get("y", 0)), int(command.get("content", 0)), _replay_request, int(command.get("ground", 0)), str(command.get("category", "item")), int(command.get("carried", 0)))
	elif _replay_matched or Checkpoint.same_state(_snapshot, _replay_data.snapshot):
		_finish_restore()
	elif _snapshot.get("active_side", "first") != "second":
		_fail_restore()

func _finish_restore() -> void:
	_replaying = false
	_replay_data.clear()
	if checkpoints != null and not checkpoints.write(0, _journal_base, _journal, _snapshot):
		_events.append({"type": "network_save_failed"})
	_refresh_queries()
	var host_bootstrap := _bootstrap_events()
	for event: Dictionary in host_bootstrap:
		shop.observe(event)
	host_bootstrap.append_array(shop.drain())
	_events.append_array(host_bootstrap)
	send_bootstrap()

func _fail_restore() -> void:
	_replaying = false
	_error = Localization.text("lan.invalid_save")
	native.stop()
	_events.append({"type": "session_failed", "message": _error})
	net.send_message({"type": "events", "events": [{"type": "session_failed", "message": _error}], "queries": {}, "forecasts": {}, "generation": _state_generation})

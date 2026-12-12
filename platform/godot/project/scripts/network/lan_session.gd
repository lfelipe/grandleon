# SPDX-License-Identifier: MIT
# Discovery is independent of the reliable session transport. Only the host
# runs the native campaign. No objects/scripts are deserialized from the wire.
extends Node
signal rooms_changed
signal status_changed
signal game_ready
signal message_received(message: Dictionary)
const PROTOCOL := 2
const DISCOVERY_PORT := 29531
const GAME_PORT := 29532
const MAGIC := "grandleon-lan"
const MAX_MESSAGE := 20 * 1024 * 1024
const CHUNK := 24 * 1024
const HANDSHAKE_TIMEOUT_MS := 15000
var role := ""
var connected := false
var game_paused := false
var status_key := "lan.idle"
var rooms: Dictionary = {}
var metadata: Dictionary = {}
var package_bytes := PackedByteArray()
var storage_root := "user://lan"
var peer: ENetMultiplayerPeer
var discovery: PacketPeerUDP
var discovering := false
var remote_peer := 0
var adapter: RefCounted
var address := ""
var port := GAME_PORT
var _discovery_port := DISCOVERY_PORT
var _next_discover := 0
var _started := 0
var _authenticated := false
var _challenged_room := ""
var _room: Dictionary = {}
var _queued_messages: Array = []
var _parts := PackedByteArray()
var _part_count := 0
var _part_next := 0
var _parts_started := 0
var _multicast_lock
var _candidates: Dictionary = {}
var _retry_at := 0
var _retry_delay := 1000

func _ready() -> void:
	process_mode = Node.PROCESS_MODE_ALWAYS

func active() -> bool: return role != ""
func public_room() -> bool: return metadata.get("public_sight", false) == true or weapon_condition_room()
func public_guest() -> bool: return role == "client" and public_room()
func weapon_condition_room() -> bool: return metadata.get("weapon_condition", false) == true
func is_connecting() -> bool: return peer != null and not connected and _started > 0
func local_seat() -> int: return 1 if role == "client" else 0
func _status(key: String) -> void:
	status_key = key
	status_changed.emit()

func _load_json(name: String) -> Dictionary:
	var path := storage_root.path_join(name)
	if not FileAccess.file_exists(path): return {}
	var value: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	return value if value is Dictionary else {}

func _save_json(name: String, value: Dictionary) -> bool:
	if DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(storage_root)) != OK: return false
	var path := storage_root.path_join(name)
	var file := FileAccess.open(path + ".tmp", FileAccess.WRITE)
	if file == null: return false
	file.store_string(JSON.stringify(value))
	file.flush()
	file.close()
	return DirAccess.rename_absolute(ProjectSettings.globalize_path(path + ".tmp"), ProjectSettings.globalize_path(path)) == OK

static func _hash(bytes: PackedByteArray) -> String:
	var context := HashingContext.new()
	context.start(HashingContext.HASH_SHA256)
	context.update(bytes)
	return context.finish().hex_encode()

func _token() -> String: return Crypto.new().generate_random_bytes(24).hex_encode()

func _host_room(scope: String, campaign: String, package_hash: String) -> Dictionary:
	var key := (scope + ":" + campaign).sha256_text()
	# Retain the existing seat for the first package served from a legacy room.
	# Once bound, each other package gets a separate persistent room and seat.
	var legacy_file := key + ".json"
	var legacy := _load_json(legacy_file)
	if not legacy.is_empty() and legacy.get("package_sha256", package_hash) == package_hash:
		legacy.package_sha256 = package_hash
		legacy.file = legacy_file
		return legacy
	var file := key + "-" + package_hash + ".json"
	var room := _load_json(file)
	if room.is_empty(): room = {"id": _token(), "seat_token": ""}
	room.file = file
	return room

func host(bytes: PackedByteArray, campaign: String, title: String, scope := "", game_port := GAME_PORT, discovery_port := DISCOVERY_PORT) -> bool:
	leave()
	var inspector = ClassDB.instantiate("GrandleonSession")
	var info: Dictionary = inspector.inspect_campaign(bytes, campaign)
	if not info.get("ok", false):
		_status("lan.invalid_campaign")
		return false
	var public_sight: bool = info.get("required_allied_sight", false)
	peer = ENetMultiplayerPeer.new()
	# Keep one extra handshake slot so the returning army can replace a stale
	# connection after Android kills its process without an ENet goodbye.
	if peer.create_server(game_port, 2) != OK:
		peer = null
		_status("lan.port_busy")
		return false
	role = "host"
	port = game_port
	_discovery_port = discovery_port
	package_bytes = bytes.duplicate()
	var package_hash := _hash(bytes)
	_room = _host_room(scope, campaign, package_hash)
	if not _save_json(str(_room.file), _room):
		leave()
		_status("lan.storage_error")
		return false
	var languages: Dictionary = inspector.package_languages(bytes)
	var language := str(languages.get("source", "en"))
	var interface_language: String = get_node("/root/Localization").current_language()
	if interface_language in languages.get("languages", []): language = interface_language
	metadata = {"campaign": campaign, "title": str(info.get("title", title)).left(120), "scope": scope + ":lan", "language": language, "room": str(_room.id)}
	if public_sight: metadata.public_sight = true
	if info.get("required_weapon_condition", false): metadata.weapon_condition = true
	if public_room():
		var presentation: Dictionary = inspector.package_presentation(bytes)
		metadata.merge({
			"source_language": languages.get("source", "en"),
			"languages": languages.get("languages", [language]),
			"battle_closeups": presentation.get("battle_closeups", true),
		})
	else:
		metadata.sha256 = package_hash
	peer.peer_connected.connect(_peer_connected)
	peer.peer_disconnected.connect(_peer_disconnected)
	discovery = PacketPeerUDP.new()
	if discovery.bind(discovery_port) != OK:
		leave()
		_status("lan.port_busy")
		return false
	_acquire_multicast_lock()
	_status("lan.waiting")
	return true

func browse(discovery_port := DISCOVERY_PORT) -> bool:
	if role == "host": return false
	if discovery != null: discovery.close()
	discovery = PacketPeerUDP.new()
	if discovery.bind(0) != OK:
		_status("lan.network_error")
		return false
	discovery.set_broadcast_enabled(true)
	discovering = true
	_discovery_port = discovery_port
	_next_discover = 0
	rooms.clear()
	_acquire_multicast_lock()
	_status("lan.searching")
	return true

func join(host_address: String, game_port := GAME_PORT) -> bool:
	_close_peer()
	role = "client"
	address = host_address.strip_edges()
	port = game_port
	# Optional IPv4/hostname port keeps direct joining useful when a host uses
	# a non-default listener (for example two development instances).
	if address.count(":") == 1:
		var fields := address.split(":")
		if not fields[1].is_valid_int():
			_status("lan.network_error")
			return false
		address = fields[0]
		port = int(fields[1])
	if address.is_empty() or port < 1 or port > 65535:
		_status("lan.network_error")
		return false
	peer = ENetMultiplayerPeer.new()
	_queued_messages.clear()
	game_paused = false
	if peer.create_client(address, port) != OK:
		peer = null
		_status("lan.network_error")
		return false
	peer.peer_disconnected.connect(_peer_disconnected)
	_started = Time.get_ticks_msec()
	_status("lan.connecting")
	return true

func rejoin() -> void:
	if role == "client" and not join(address, port):
		_schedule_rejoin()

func _peer_connected(id: int) -> void:
	if role != "host": return
	_candidates[id] = Time.get_ticks_msec()
	_send({"type": "challenge", "version": PROTOCOL, "room": str(_room.id)}, id)

func _peer_disconnected(id: int) -> void:
	_candidates.erase(id)
	if (role == "host" and id != remote_peer) or (role == "client" and id != 1): return
	connected = false
	_authenticated = false
	remote_peer = 0
	_started = 0
	_parts.clear()
	_status("lan.partner_left" if role == "host" else "lan.disconnected")
	_schedule_rejoin()

func _schedule_rejoin() -> void:
	# Only an already-running guest retries automatically. A failed initial
	# join remains an editable lobby; leaving the game cancels retries.
	if role != "client" or adapter == null or _retry_at > 0: return
	_retry_at = Time.get_ticks_msec() + _retry_delay
	_retry_delay = mini(8000, _retry_delay * 2)

func _process(_delta: float) -> void:
	var now := Time.get_ticks_msec()
	if _retry_at > 0 and now >= _retry_at and role == "client" and adapter != null and not connected:
		if not join(address, port): _schedule_rejoin()
	if discovery != null:
		if discovering and now >= _next_discover:
			_next_discover = now + 1200
			var destinations: PackedStringArray = ["255.255.255.255", "127.0.0.1"]
			for address: String in IP.get_local_addresses():
				if address.contains(":") or address == "127.0.0.1" or address.begins_with("169.254."):
					continue
				var parts := address.split(".")
				if parts.size() == 4:
					var bcast := "%s.%s.%s.255" % [parts[0], parts[1], parts[2]]
					if not destinations.has(bcast):
						destinations.append(bcast)
			for destination: String in destinations:
				discovery.set_dest_address(destination, _discovery_port)
				discovery.put_packet(JSON.stringify({"magic": MAGIC, "version": PROTOCOL, "type": "discover"}).to_utf8_buffer())
		for _index in mini(32, discovery.get_available_packet_count()):
			var bytes := discovery.get_packet()
			var ip := discovery.get_packet_ip()
			var source_port := discovery.get_packet_port()
			if bytes.size() > 2048: continue
			var value: Variant = JSON.parse_string(bytes.get_string_from_utf8())
			if not value is Dictionary or value.get("magic") != MAGIC or value.get("version") != PROTOCOL: continue
			if role == "host" and value.get("type") == "discover":
				discovery.set_dest_address(ip, source_port)
				discovery.put_packet(JSON.stringify({"magic": MAGIC, "version": PROTOCOL, "type": "room", "room": metadata.room, "title": metadata.title, "port": port, "occupied": connected or has_reserved_seat()}).to_utf8_buffer())
			elif discovering and value.get("type") == "room" and typeof(value.get("port")) in [TYPE_INT, TYPE_FLOAT]:
				var room_id := str(value.get("room", ""))
				if room_id.length() != 48 or rooms.size() > 64: continue
				var prior: Dictionary = rooms.get(room_id, {})
				var returning := not str(_load_json("joined.json").get(room_id, "")).is_empty()
				rooms[room_id] = {"address": ip, "port": int(value.port), "title": str(value.get("title", "Grandleon")).left(120), "occupied": bool(value.get("occupied", false)), "rejoin": returning, "seen": now}
				if prior.get("address") != ip or prior.get("port") != int(value.port) or prior.get("title") != rooms[room_id].title or prior.get("occupied") != rooms[room_id].occupied or prior.get("rejoin") != returning: rooms_changed.emit()
		var expired: Array = []
		for key: String in rooms:
			if now - int(rooms[key].seen) > 4500: expired.append(key)
		for key: String in expired: rooms.erase(key)
		if not expired.is_empty(): rooms_changed.emit()
	if peer == null: return
	if peer.get_connection_status() == MultiplayerPeer.CONNECTION_DISCONNECTED:
		if connected: _peer_disconnected(1)
		elif _started > 0 and now - _started > 1500:
			_close_peer()
			_status("lan.timeout" if now - _started > HANDSHAKE_TIMEOUT_MS else "lan.network_error")
			_schedule_rejoin()
		return
	peer.poll()
	if role == "host":
		for id: int in _candidates.keys():
			if now - int(_candidates[id]) > 10000:
				_candidates.erase(id)
				peer.disconnect_peer(id, true)
	for _index in mini(128, peer.get_available_packet_count()):
		if peer == null: break # A refusal packet can close the client mid-poll.
		var sender := peer.get_packet_peer()
		var packet := peer.get_packet()
		if packet.size() > CHUNK + 512: continue
		if role == "client" and sender != 1: continue
		if role == "host" and sender != remote_peer and not _candidates.has(sender): continue
		var value: Variant = bytes_to_var(packet)
		if not value is Dictionary: continue
		if role == "host" and sender != remote_peer and value.get("type") != "hello": continue
		_receive(value, sender)
	if not connected and _started > 0 and now - _started > HANDSHAKE_TIMEOUT_MS:
		if role == "host":
			var expired_peer := remote_peer
			_peer_disconnected(expired_peer)
			if expired_peer != 0: peer.disconnect_peer(expired_peer, true)
		else:
			_close_peer()
			_status("lan.timeout")
		_schedule_rejoin()
	if _parts_started > 0 and now - _parts_started > 10000:
		_parts.clear()
		_part_count = 0
		_parts_started = 0

func _send(value: Dictionary, target := 0) -> void:
	if peer == null or peer.get_connection_status() != MultiplayerPeer.CONNECTION_CONNECTED: return
	var recipient := target if target > 0 else (remote_peer if role == "host" else 1)
	if recipient <= 0: return
	# A server remains connected while a remote peer is already closing.
	# Do not enqueue a final shop update onto its destroyed ENet channels.
	var connection := peer.get_peer(recipient)
	if connection == null or connection.get_state() != ENetPacketPeer.STATE_CONNECTED: return
	peer.set_target_peer(recipient)
	peer.transfer_mode = MultiplayerPeer.TRANSFER_MODE_RELIABLE
	var bytes := var_to_bytes(value)
	if bytes.size() > MAX_MESSAGE:
		_status("lan.message_too_large")
		return
	if bytes.size() <= CHUNK:
		peer.put_packet(bytes)
		return
	var count := ceili(float(bytes.size()) / CHUNK)
	for index in count:
		peer.put_packet(var_to_bytes({"type": "chunk", "index": index, "count": count, "data": bytes.slice(index * CHUNK, mini(bytes.size(), (index + 1) * CHUNK))}))

func send_message(value: Dictionary) -> void:
	if connected: _send(value)

func _receive(value: Dictionary, sender := 0) -> void:
	var kind := str(value.get("type", ""))
	if kind == "chunk":
		var index := int(value.get("index", -1))
		var count := int(value.get("count", 0))
		var data: Variant = value.get("data")
		if not data is PackedByteArray or data.size() > CHUNK or count < 1 or count > ceili(float(MAX_MESSAGE) / CHUNK): return
		if index == 0:
			_parts.clear()
			_part_next = 0
			_part_count = count
			_parts_started = Time.get_ticks_msec()
		if count != _part_count or index != _part_next or _parts.size() + data.size() > MAX_MESSAGE: return
		_parts.append_array(data)
		_part_next += 1
		if _part_next == count:
			var result: Variant = bytes_to_var(_parts)
			_parts.clear()
			_part_count = 0
			_parts_started = 0
			if result is Dictionary and result.get("type") != "chunk": _receive(result, sender)
		return
	if role == "client" and kind == "challenge":
		if connected or not _challenged_room.is_empty(): return
		if value.get("version") != PROTOCOL:
			_close_peer()
			_status("lan.version_mismatch")
			return
		var room := str(value.get("room", ""))
		if room.length() != 48 or not room.is_valid_hex_number(false):
			_close_peer()
			_status("lan.network_error")
			return
		if adapter != null and room != str(metadata.get("room", "")):
			_close_peer()
			_status("lan.different_room")
			return
		_challenged_room = room
		# ENet connection setup can consume the first window on a device with
		# slow frames. Give the package and seat exchange its own bounded window.
		_started = Time.get_ticks_msec()
		var saved := _load_json("joined.json")
		_send({"type": "hello", "version": PROTOCOL, "token": str(saved.get(_challenged_room, "")), "public_sight": true, "weapon_condition": true})
		return
	if role == "host" and kind == "hello":
		if not _candidates.has(sender): return
		var error := ""
		if (value.get("version") != PROTOCOL
			or (metadata.get("public_sight", false) == true and value.get("public_sight") != true)
			or (weapon_condition_room() and value.get("weapon_condition") != true)):
			error = "lan.version_mismatch"
		elif not str(_room.seat_token).is_empty() and str(value.get("token", "")) != str(_room.seat_token):
			error = "lan.seat_reserved"
		if not error.is_empty():
			_send({"type": "error", "key": error}, sender)
			# Let the reason arrive before closing. Keep the candidate deadline
			# until ENet finishes, so an unresponsive device cannot hold a slot.
			peer.get_peer(sender).peer_disconnect_later()
			return
		if str(_room.seat_token).is_empty():
			_room.seat_token = _token()
			if not _save_json(str(_room.file), _room):
				_status("lan.storage_error")
				return
		var old_peer := remote_peer
		remote_peer = sender
		_candidates.erase(sender)
		connected = false
		_parts.clear()
		_parts_started = 0
		_started = Time.get_ticks_msec()
		_authenticated = true
		if old_peer != 0 and old_peer != sender: peer.disconnect_peer(old_peer, true)
		_status("lan.connecting")
		if public_room():
			var public_metadata := metadata.duplicate()
			public_metadata.erase("scope")
			_send({"type": "launch_public", "metadata": public_metadata, "token": str(_room.seat_token)})
		else:
			_send({"type": "launch", "metadata": metadata, "package": package_bytes, "token": str(_room.seat_token)})
		return
	if role == "client" and kind == "launch_public":
		var public_metadata := _check_public_launch(value)
		if public_metadata.is_empty():
			_close_peer()
			_status("lan.invalid_campaign")
			return
		_accept_launch(public_metadata, PackedByteArray(), value.token)
		return
	if role == "client" and kind == "launch":
		var meta: Variant = value.get("metadata")
		var bytes: Variant = value.get("package")
		if not meta is Dictionary or not bytes is PackedByteArray or bytes.size() > 16 * 1024 * 1024 or _hash(bytes) != meta.get("sha256", ""):
			_close_peer()
			_status("lan.invalid_campaign")
			return
		if adapter != null and (meta.get("campaign") != metadata.get("campaign") or meta.get("sha256") != metadata.get("sha256")):
			_close_peer()
			_status("lan.different_room")
			return
		var inspector = ClassDB.instantiate("GrandleonSession")
		var info: Dictionary = inspector.inspect_campaign(bytes, str(meta.get("campaign", "")))
		if not info.get("ok", false):
			_close_peer()
			_status("lan.invalid_campaign")
			return
		if info.get("required_allied_sight", false) or public_guest() or meta.get("public_sight") == true:
			_close_peer()
			_status("lan.allied_sight_unavailable")
			return
		if info.get("required_weapon_condition", false) or meta.get("weapon_condition", false) == true:
			_close_peer()
			_status("lan.version_mismatch")
			return
		_accept_launch(meta, bytes, str(value.get("token", "")))
		return
	if role == "host" and kind == "ready" and _authenticated and not connected:
		connected = true
		_started = 0
		_status("lan.connected")
		if adapter != null: adapter.peer_rejoined()
		else: game_ready.emit()
		_send({"type": "pause", "paused": game_paused})
		return
	if role == "client" and kind == "error":
		_close_peer()
		_status(str(value.get("key", "lan.network_error")))
		return
	if connected and kind == "pause" and role == "client":
		game_paused = bool(value.get("paused", false))
		_status("lan.host_paused" if game_paused else "lan.connected")
		return
	if connected:
		if adapter != null: message_received.emit(value)
		elif _queued_messages.size() < 32: _queued_messages.append(value)

func _check_public_launch(value: Dictionary) -> Dictionary:
	var meta: Variant = value.get("metadata")
	var token: Variant = value.get("token")
	if connected or not meta is Dictionary or value.has("package"):
		return {}
	var sight: Variant = meta.get("public_sight", false)
	var condition: Variant = meta.get("weapon_condition", false)
	if not sight is bool or not condition is bool or (not sight and not condition):
		return {}
	if not token is String or token.length() != 48 or not token.is_valid_hex_number(false):
		return {}
	if _challenged_room.length() != 48 or meta.get("room") != _challenged_room:
		return {}
	if adapter != null and (not public_guest() or metadata.get("room") != _challenged_room):
		return {}
	var campaign: Variant = meta.get("campaign")
	var title: Variant = meta.get("title")
	if not campaign is String or campaign.is_empty() or campaign.length() > 128 or not title is String or title.length() > 120:
		return {}
	var languages: Variant = meta.get("languages")
	if not languages is Array or languages.is_empty() or not meta.get("battle_closeups") is bool:
		return {}
	for code: Variant in languages:
		if not code is String or code.is_empty() or code.length() > 32:
			return {}
	if meta.get("source_language") not in languages or meta.get("language") not in languages:
		return {}
	var checked := {
		"room": _challenged_room, "campaign": campaign, "title": title,
		"language": meta.language, "source_language": meta.source_language,
		"languages": languages, "battle_closeups": meta.battle_closeups,
	}
	if sight: checked.public_sight = true
	if condition: checked.weapon_condition = true
	return checked

func _accept_launch(meta: Dictionary, bytes: PackedByteArray, token: String) -> void:
	var saved := _load_json("joined.json")
	saved[str(meta.get("room", ""))] = token
	if not _save_json("joined.json", saved):
		_status("lan.storage_error")
		return
	metadata = meta
	package_bytes = bytes
	# The launch reserves the seat. Wait for the host's pause state after
	# Ready before allowing input on the new connection.
	game_paused = true
	connected = true
	_retry_at = 0
	_retry_delay = 1000
	_status("lan.connecting")
	if adapter != null:
		# Ready makes the host send its bootstrap or start its campaign.
		# Requesting state again here rebuilds the same board a second time.
		adapter.prepare_rejoin()
	_send({"type": "ready"})
	if adapter == null: game_ready.emit()

func attach(value: RefCounted) -> void:
	adapter = value
	if role != "client": return
	if not connected:
		# The host can disconnect after launch but before the player attaches.
		if status_key == "lan.disconnected": _schedule_rejoin()
		return
	var request_state := _queued_messages.is_empty() or public_guest()
	for message: Dictionary in _queued_messages: message_received.emit(message)
	_queued_messages.clear()
	if request_state: _send({"type": "state_request"})

func _close_peer() -> void:
	if peer != null: peer.close()
	peer = null
	connected = false
	_authenticated = false
	_challenged_room = ""
	remote_peer = 0
	_started = 0
	_parts.clear()
	_parts_started = 0
	_candidates.clear()
	_retry_at = 0

func leave() -> void:
	_close_peer()
	if discovery != null: discovery.close()
	discovery = null
	discovering = false
	role = ""
	game_paused = false
	_queued_messages.clear()
	adapter = null
	package_bytes.clear()
	metadata.clear()
	_retry_delay = 1000
	_release_multicast_lock()

func set_host_paused(value: bool) -> void:
	if role != "host": return
	game_paused = value
	send_message({"type": "pause", "paused": value})
	# Android can suspend the frame loop before the next ENet poll.
	if connected and peer != null:
		peer.get_host().flush()

func has_reserved_seat() -> bool:
	return role == "host" and not str(_room.get("seat_token", "")).is_empty()

func release_seat() -> void:
	if role != "host" or connected or remote_peer != 0 or not _candidates.is_empty(): return
	_room.seat_token = ""
	if not _save_json(str(_room.file), _room): _status("lan.storage_error")
	else: _status("lan.waiting")

func _acquire_multicast_lock() -> void:
	if not OS.has_feature("android") or _multicast_lock != null or not Engine.has_singleton("AndroidRuntime"): return
	var runtime = Engine.get_singleton("AndroidRuntime")
	var context = runtime.getApplicationContext()
	if context == null: return
	var wifi = context.getSystemService("wifi")
	if wifi == null: return
	_multicast_lock = wifi.createMulticastLock("grandleon-lan")
	if _multicast_lock != null:
		_multicast_lock.setReferenceCounted(false)
		_multicast_lock.acquire()
		var jni = Engine.get_singleton("JavaClassWrapper")
		if jni != null and jni.get_exception() != null: _multicast_lock = null

func _release_multicast_lock() -> void:
	if _multicast_lock != null:
		_multicast_lock.release()
		_multicast_lock = null

func _exit_tree() -> void: leave()

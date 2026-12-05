# SPDX-License-Identifier: MIT
# Two independent ENet peers and real native campaign, not mocked networking.
extends SceneTree
const Checkpoint = preload("res://scripts/network/lan_checkpoint.gd")
const ProjectLibrary = preload("res://scripts/creator/project_library.gd")
const VisualVisibility = preload("res://scripts/visual_visibility.gd")

class LegacyRoomTransport extends "res://scripts/network/lan_session.gd":
	func _host_room(scope: String, campaign: String, _package_hash: String) -> Dictionary:
		var file := (scope + ":" + campaign).sha256_text() + ".json"
		var room := _load_json(file)
		room.file = file
		return room

class SlowChallengeTransport extends "res://scripts/network/lan_session.gd":
	var accepted_after_connect_deadline := false
	var duplicate_kept_deadline := false
	var _delayed_once := false

	func _receive(value: Dictionary, sender := 0) -> void:
		if value.get("type") != "challenge" or _delayed_once:
			super._receive(value, sender)
			return
		# Simulate a render stall before servicing the first challenge, while
		# still exercising the actual ENet connection and the host's response.
		_delayed_once = true
		_started = Time.get_ticks_msec() - HANDSHAKE_TIMEOUT_MS - 1000
		var elapsed_start := _started
		super._receive(value, sender)
		accepted_after_connect_deadline = not _challenged_room.is_empty() and _started > elapsed_start
		_started -= 2
		var launch_start := _started
		super._receive(value, sender)
		duplicate_kept_deadline = _started == launch_start

class DelayedRelay extends Node:
	const ONE_WAY_MS := 40
	const DUPLICATE_INTERVAL := 7
	var listener := UDPServer.new()
	var flows: Array[Array] = []
	var pending: Array[Array] = []
	var host_port := 0
	var drop_until := 0
	var forwarded := 0
	var duplicated := 0
	var dropped := 0
	var forwarded_bytes := 0

	func _process(_delta: float) -> void:
		listener.poll()
		while listener.is_connection_available():
			var downstream := listener.take_connection()
			var upstream := PacketPeerUDP.new()
			if upstream.bind(0, "127.0.0.1", 1024 * 1024) == OK and upstream.connect_to_host("127.0.0.1", host_port) == OK:
				flows.append([downstream, upstream])
		var now := Time.get_ticks_msec()
		for flow: Array in flows:
			_queue(flow[0], flow[1], now)
			_queue(flow[1], flow[0], now)
		var waiting: Array[Array] = []
		for packet: Array in pending:
			if now < drop_until:
				dropped += 1
			elif int(packet[0]) <= now:
				packet[1].put_packet(packet[2])
				forwarded_bytes += packet[2].size()
			else:
				waiting.append(packet)
		pending = waiting

	func _queue(source: PacketPeerUDP, destination: PacketPeerUDP, now: int) -> void:
		while source.get_available_packet_count() > 0:
			var payload := source.get_packet()
			if now < drop_until:
				dropped += 1
				continue
			pending.append([now + ONE_WAY_MS, destination, payload])
			forwarded += 1
			if forwarded % DUPLICATE_INTERVAL == 0:
				pending.append([now + ONE_WAY_MS + 4, destination, payload])
				duplicated += 1

var Transport
var Campaign
var failures := 0
var host_net: Node
var guest_net: Node
var host_game: RefCounted
var guest_game: RefCounted
var host_snapshot: Dictionary = {}
var guest_snapshot: Dictionary = {}
var requests := 1
var checks := 0
var host_events: Array = []
var guest_events: Array = []
func check(value: bool, message: String) -> void:
	checks += 1
	if not value:
		failures += 1
		push_error("LAN: " + message)
func _init() -> void: call_deferred("run")
func until(condition: Callable, seconds := 10.0) -> bool:
	var deadline := Time.get_ticks_msec() + int(seconds * 1000)
	while not condition.call() and Time.get_ticks_msec() < deadline:
		pump()
		await process_frame
	pump()
	return condition.call()
func pump() -> void:
	if host_game != null:
		for event: Dictionary in host_game.poll():
			host_events.append(event)
			if event.get("type") in ["snapshot", "battle_begins"]: host_snapshot = event.snapshot
			if event.get("type") == "management": host_game.submit_management("proceed")
	if guest_game != null:
		for event: Dictionary in guest_game.poll():
			guest_events.append(event)
			if event.get("type") in ["snapshot", "battle_begins"]: guest_snapshot = event.snapshot
func unit(snapshot: Dictionary, player: int) -> Dictionary:
	for item: Dictionary in snapshot.get("units", []):
		if item.get("side") == "first" and int(item.get("player", 1)) == player and item.get("on_board", false): return item
	return {}
func run() -> void:
	Transport = load("res://scripts/network/lan_session.gd")
	Campaign = load("res://scripts/network/lan_campaign.gd")
	var bytes := FileAccess.get_file_as_bytes("res://content/included/steel_and_cedar.gpk")
	check(not bytes.is_empty(), "real compiled campaign available")
	var base := "user://lan-test-" + str(Time.get_ticks_usec())
	var game_port := 47000 + OS.get_process_id() % 1000 * 2
	var join_port := game_port
	var relay: DelayedRelay
	var natural_timeout := OS.get_environment("GRANDLEON_LAN_TEST_NATURAL_TIMEOUT") == "1"
	if natural_timeout or OS.get_environment("GRANDLEON_LAN_TEST_RELAY") == "1":
		relay = DelayedRelay.new()
		relay.host_port = game_port
		join_port = game_port + 1000
		if relay.listener.listen(join_port, "127.0.0.1") != OK:
			push_error("LAN: could not bind the test relay")
			quit(1)
			return
		root.add_child(relay)
	host_net = Transport.new()
	var slow_guest := SlowChallengeTransport.new()
	guest_net = slow_guest
	host_net.storage_root = base + "/host"
	guest_net.storage_root = base + "/guest"
	root.add_child(host_net)
	root.add_child(guest_net)
	check(host_net.host(bytes, "steel_and_cedar", "Steel and Cedar", "", game_port, game_port + 1), "host real UDP listener")
	check(guest_net.browse(game_port + 1), "start automatic discovery")
	check(await until(func(): return not guest_net.rooms.is_empty()), "find host via discovery packets")
	var room: Dictionary = guest_net.rooms.values()[0]
	check(int(room.port) == game_port and room.title == "Steel and Cedar", "discovery advertises campaign and game port")
	var handshake_started := Time.get_ticks_msec()
	check(guest_net.join("127.0.0.1", join_port), "connect guest")
	var joined := await until(func(): return host_net.connected and guest_net.connected)
	check(joined, "version/package/seat handshake after a slow ENet connection")
	check(slow_guest.accepted_after_connect_deadline, "a valid challenge starts the package and seat exchange window")
	check(slow_guest.duplicate_kept_deadline, "repeating a challenge keeps the same deadline")
	if not joined:
		quit(1)
		return
	var handshake_ms := Time.get_ticks_msec() - handshake_started
	check(guest_net.package_bytes == bytes, "verified campaign transfer preserves exact bytes")
	if relay != null:
		await check_relay_protocol(join_port)
	host_game = Campaign.new(host_net)
	guest_game = Campaign.new(guest_net)
	var save_root := ProjectSettings.globalize_path(base + "/saves")
	check(host_game.start_package(bytes, "steel_and_cedar", 2, save_root, "en"), "start authoritative native campaign")
	check(await until(func(): return not host_snapshot.is_empty()), "the host reaches the co-op board before the guest attaches")
	var starting_peer: int = host_net.remote_peer
	guest_net.peer.close()
	check(await until(func(): return guest_net.status_key == "lan.disconnected")
		and guest_net.adapter == null, "the guest loses its connection before the player attaches")
	check(guest_game.start_package(bytes, "steel_and_cedar", 2, "", "en"), "attach guest presentation")
	var startup_recovered := await until(func(): return (
		host_net.connected and guest_net.connected and host_net.remote_peer != starting_peer
		and not guest_snapshot.is_empty()
	))
	check(startup_recovered, "attaching the player reconnects the guest and restores the co-op board")
	if not startup_recovered:
		quit(1)
		return
	check(host_snapshot == guest_snapshot, "snapshots agree, including 64-bit content IDs")
	var p1 := unit(host_snapshot, 1)
	var p2 := unit(guest_snapshot, 2)
	check(not p1.is_empty() and not p2.is_empty(), "distinct authored co-op armies")
	var tiles: Array = guest_game.query_tiles("move", int(p2.id), 0)
	check(tiles == host_game.query_tiles("move", int(p2.id), 0), "guest uses host legal movement tiles")
	var destination: Dictionary = {}
	for tile: Dictionary in tiles:
		if int(tile.x) != int(p2.x) or int(tile.y) != int(p2.y):
			destination = tile
			break
	check(not destination.is_empty(), "native P2 move exists")
	var move_started := Time.get_ticks_msec()
	var move_request := requests
	guest_game.submit_intent("move", int(p2.id), 0, int(destination.x), int(destination.y), 0, move_request)
	requests += 1
	check(await until(func(): return int(unit(guest_snapshot, 2).get("x", -1)) == int(destination.x) and int(unit(guest_snapshot, 2).get("y", -1)) == int(destination.y)), "guest command moves its native army")
	var move_ms := Time.get_ticks_msec() - move_started
	check(host_snapshot == guest_snapshot, "both peers see resulting move")
	var recovered_boards := guest_events.filter(func(event): return (
		event.get("type") == "battle_begins" and event.get("recovered", false)
	))
	check(recovered_boards.size() == 1, "reconnecting during player startup rebuilds the board once")
	if relay != null:
		var after_move := host_snapshot.duplicate(true)
		var barrier_request := requests
		check(not unit(after_move, 2).get("has_acted", true), "a follow-up guest wait would be legal")
		guest_net.send_message({"type": "intent", "kind": "wait", "unit": p2.id,
			"request": move_request, "generation": guest_game._state_generation})
		guest_net.send_message({"type": "intent", "kind": "invalid_test_action", "unit": p2.id,
			"request": barrier_request, "generation": guest_game._state_generation})
		requests += 1
		check(await until(func(): return guest_events.any(func(event):
			return event.get("type") == "refused" and event.get("request_id") == barrier_request
		)), "host processes the request ordered after a stale request")
		await create_timer(0.15).timeout
		pump()
		check(host_snapshot == after_move and guest_snapshot == after_move,
			"reusing a request ID cannot commit another legal action")
	# Resolve real combat before saving, including the native counterattack/RNG.
	host_game.submit_intent("move", int(p1.id), 0, 4, 1, 0, 100)
	check(await until(func(): return int(unit(host_snapshot, 1).get("x", -1)) == 4 and int(unit(host_snapshot, 1).get("y", -1)) == 1), "host army moves independently")
	var enemy_id := 0
	var health_before := 0
	for enemy: Dictionary in host_snapshot.get("units", []):
		if enemy.get("side") == "second" and host_game.forecast_attack(int(p1.id), int(enemy.id)).get("available", false):
			enemy_id = int(enemy.id)
			health_before = int(enemy.health)
			break
	check(enemy_id != 0, "native legal attack exists after host move")
	host_game.submit_intent("attack", int(p1.id), enemy_id, 5, 1, 0, 101)
	check(await until(func(): return unit(host_snapshot, 1).get("has_acted", false) and host_snapshot == guest_snapshot), "both peers receive native attack/counterattack result")
	var damaged := false
	for enemy: Dictionary in host_snapshot.get("units", []):
		if int(enemy.id) == enemy_id: damaged = int(enemy.health) < health_before
	check(damaged, "saved battle includes actual combat damage")
	var route_found := false
	for event: Dictionary in guest_events:
		if event.get("type") != "presentation": continue
		for motion: Dictionary in event.get("events", []):
			if motion.get("kind") == "unit_moved" and motion.get("unit_id") == p2.id:
				route_found = not motion.get("route", []).is_empty()
	check(route_found, "guest receives actual waypoint animation")
	var original := host_snapshot.duplicate(true)
	guest_game.submit_intent("wait", int(p1.id), 0, 0, 0, 0, requests)
	requests += 1
	pump()
	check(host_snapshot == original, "guest cannot control host army")
	# Bypass the guest UI guard to test the authoritative boundary as well.
	guest_net.send_message({"type": "intent", "kind": "wait", "unit": p1.id, "request": requests, "generation": 0})
	requests += 1
	check(await until(func(): return guest_events.any(func(e): return e.get("type") == "refused")), "host refuses foreign-army packets")
	check(host_snapshot == original, "forged command leaves the actual campaign unchanged")
	check(await until(func(): return host_game.checkpoint_save_ready()), "native shared checkpoint can be saved")
	check(host_game.save_checkpoint(1), "save both armies on host")
	if relay != null:
		var checkpoint: Dictionary = host_game.checkpoints.read(1)
		var guest_moves: Array = checkpoint.get("commands", []).filter(
			func(command: Dictionary) -> bool: return command.kind == "move" and command.unit == p2.id)
		check(guest_moves.size() == 1, "duplicate guest request appears once in the saved journal")
	check(not guest_game.save_checkpoint(1), "guest cannot overwrite host saves")
	var saved_p2 := unit(host_snapshot, 2).duplicate(true)
	var saved_snapshot := host_snapshot.duplicate(true)
	host_net.set_host_paused(true)
	check(await until(func(): return guest_net.game_paused), "host background pause reaches guest")
	guest_game.submit_intent("wait", int(p2.id), 0, 0, 0, 0, requests)
	requests += 1
	pump()
	check(host_snapshot == saved_snapshot, "paused host accepts no battle commands")
	host_net.set_host_paused(false)
	check(await until(func(): return not guest_net.game_paused), "host resume releases guest")
	# Android can restart before ENet notices that the old process vanished.
	# An unrelated device must not disturb the active army; the returning
	# device must reclaim it using the saved seat, without a socket timeout.
	var old_peer: int = host_net.remote_peer
	var intruder: Node = Transport.new()
	intruder.storage_root = base + "/unrelated-device"
	root.add_child(intruder)
	intruder.join("127.0.0.1", join_port)
	check(await until(func(): return intruder.status_key == "lan.seat_reserved"), "unrelated device cannot replace an occupied army")
	check(host_net.connected and guest_net.connected and host_net.remote_peer == old_peer, "refused candidate leaves the original connection intact")
	intruder.leave()
	intruder.queue_free()
	await process_frame
	var replacement: Node = Transport.new()
	replacement.storage_root = guest_net.storage_root
	root.add_child(replacement)
	replacement.browse(game_port + 1)
	check(await until(func(): return replacement.rooms.values().any(func(r): return r.occupied and r.rejoin)), "returning army can discover and rejoin its occupied room")
	replacement.join("127.0.0.1", join_port)
	check(await until(func(): return replacement.connected and host_net.connected and host_net.remote_peer != old_peer), "saved army identity replaces stale connection immediately")
	check(host_snapshot == saved_snapshot, "connection replacement preserves the actual battle")
	guest_game.stop()
	guest_game = null
	guest_net.queue_free()
	guest_net = replacement
	guest_snapshot = {}
	guest_game = Campaign.new(guest_net)
	guest_game.start_package(bytes, "steel_and_cedar", 2, "", "en")
	check(await until(func(): return guest_snapshot == saved_snapshot), "replacement guest receives current combat and action flags")
	host_net.set_host_paused(true)
	check(await until(func(): return guest_net.status_key == "lan.host_paused"), "host waits for explicit Resume before the interruption")
	var reconnect_refusals: Array[bool] = []
	var paused_request := requests
	requests += 1
	var observe_rejoin := func():
		if not guest_net.connected or not reconnect_refusals.is_empty(): return
		guest_game.submit_intent("wait", int(saved_p2.id), 0, 0, 0, 0, paused_request)
		reconnect_refusals.append(guest_net.game_paused and guest_game.poll().any(
			func(event: Dictionary) -> bool: return event.get("type") == "refused" and event.get("request_id") == paused_request))
	guest_net.status_changed.connect(observe_rejoin)
	var interrupted_peer: int = host_net.remote_peer
	var reconnect_started := Time.get_ticks_msec()
	if relay != null:
		relay.drop_until = reconnect_started + 300
		guest_net.send_message({"type": "state_request"})
		await create_timer(0.06).timeout
	guest_net.peer.close()
	check(await until(func(): return not guest_net.connected), "running guest observes network interruption")
	guest_snapshot = {}
	guest_events.clear()
	check(await until(func(): return guest_net.connected and host_net.connected and host_net.remote_peer != interrupted_peer), "running guest reconnects automatically without a menu action")
	guest_net.status_changed.disconnect(observe_rejoin)
	check(reconnect_refusals == [true], "the guest locally refuses a command from its first reconnected notification")
	check(await until(func(): return guest_snapshot == saved_snapshot and host_snapshot == saved_snapshot),
		"automatic reconnect sends a fresh copy of the unfinished battle")
	var reconnect_ms := Time.get_ticks_msec() - reconnect_started
	check(await until(func(): return guest_net.status_key == "lan.host_paused"), "the replacement connection stays paused until host Resume")
	if natural_timeout:
		await check_natural_rejoin(relay)
	host_net.set_host_paused(false)
	check(await until(func(): return not guest_net.game_paused and guest_net.status_key == "lan.connected"), "host Resume releases the reconnected guest")
	guest_net.peer.close()
	check(await until(func(): return not host_net.connected), "host detects disconnect")
	# A relaunched guest starts its local request sequence from one again.
	requests = 1
	guest_net.rejoin()
	check(await until(func(): return host_net.connected and guest_net.connected), "returning partner reclaims persistent seat")
	check(await until(func(): return host_snapshot == guest_snapshot and not guest_net.game_paused),
		"rejoin receives authoritative state and permission to play")
	check(unit(guest_snapshot, 2).x == saved_p2.x and unit(guest_snapshot, 2).y == saved_p2.y, "rejoin preserves moved army")
	guest_game.submit_intent("wait", int(p2.id), 0, 0, 0, 0, requests)
	requests += 1
	check(await until(func(): return unit(guest_snapshot, 2).get("has_acted", false)), "make real progress after manual checkpoint")
	check(host_game.load_checkpoint(1), "host loads shared checkpoint")
	check(await until(func(): return not host_game.is_restoring() and host_snapshot == saved_snapshot and guest_snapshot == saved_snapshot), "checkpoint restores combat, action flags and positions on both peers")
	var corrupt := FileAccess.open(host_game.checkpoints.root.path_join("slot-2.lan"), FileAccess.WRITE)
	corrupt.store_string("damaged save")
	corrupt.close()
	check(not host_game.load_checkpoint(2) and host_snapshot == saved_snapshot, "corrupt save is refused without replacing the live campaign")
	check(not host_game.native.restore_campaign_checkpoint(PackedByteArray([1,2,3,4])) and host_game.native.running(), "native boundary rejects damaged bytes before stopping the game")
	# Recreate the old on-disk layout using genuine checkpoints from this match.
	var legacy := Checkpoint.new(save_root, "steel_and_cedar", Checkpoint.hash_bytes(bytes))
	for slot in [0, 1]:
		var record: Dictionary = host_game.checkpoints.read(slot)
		check(not record.is_empty() and legacy.write(slot, record.base, record.commands, record.snapshot), "store actual legacy checkpoint")
		DirAccess.remove_absolute(host_game.checkpoints.root.path_join("auto.lan" if slot == 0 else "slot-1.lan"))
	DirAccess.remove_absolute(host_game.checkpoints.root.path_join(".legacy-checked"))
	# Restart only the host. Keep the guest adapter, retry state and saved
	# army token alive, as when Android stays open through a host restart.
	var original_guest: RefCounted = guest_game
	host_net.peer.disconnect_peer(host_net.remote_peer)
	check(await until(func(): return not guest_net.connected), "the running guest sees the host disconnect")
	host_game.stop()
	host_game = null
	host_snapshot = {}
	guest_snapshot = {}
	guest_events.clear()
	check(host_net.host(bytes, "steel_and_cedar", "Steel and Cedar", "", game_port, game_port + 1), "rehost same saved campaign")
	check(await until(func(): return host_net.connected and guest_net.connected), "running guest automatically rejoins its seat after host restart")
	host_game = Campaign.new(host_net)
	check(host_game.start_package(bytes, "steel_and_cedar", 2, save_root, "en"), "resume native campaign from host storage")
	check(legacy.exists(0) and legacy.exists(1) and host_game.checkpoints.exists(1), "legacy auto and manual saves migrate without removing the original files")
	check(await until(func(): return not host_game.is_restoring() and host_snapshot == saved_snapshot and guest_snapshot == saved_snapshot), "save/resume restores complete combat state on both peers")
	check(guest_game == original_guest and guest_events.any(func(e): return e.get("type") == "network_resync"),
		"the existing guest adapter receives the restarted host's bootstrap")
	var restored_moves: Array = host_game._journal.filter(
		func(command: Dictionary): return command.kind == "move" and command.unit == p2.id)
	check(restored_moves.size() == 1, "the returning guest's accepted move appears once in the restored journal")
	check(unit(guest_snapshot, 2).x == saved_p2.x and unit(guest_snapshot, 2).y == saved_p2.y, "restart restores saved P2 coordinates")
	# Journal replay must also reconstruct the automatic enemy turn, not just
	# isolated player moves. Finish the ready armies through native commands.
	var round_before := int(host_snapshot.round)
	var finish_request := 500
	var returning_guest_acted := false
	for ready: Dictionary in host_snapshot.units.duplicate(true):
		if ready.get("side") != "first" or ready.get("has_acted", false) or not ready.get("on_board", false): continue
		var owner: RefCounted = host_game if int(ready.player) == 1 else guest_game
		owner.submit_intent("wait", int(ready.id), 0, 0, 0, 0, finish_request)
		var accepted := await until(func(): return int(host_snapshot.round) > round_before or host_snapshot.units.any(func(u): return u.id == ready.id and u.has_acted))
		check(accepted, "army finishes a ready unit through its session")
		returning_guest_acted = returning_guest_acted or (owner == original_guest and accepted)
		finish_request += 1
	check(returning_guest_acted, "the same guest can submit a fresh command after the host restart")
	check(await until(func(): return int(host_snapshot.get("round", 0)) > round_before and host_snapshot == guest_snapshot), "automatic enemy turn advances shared campaign")
	var after_enemy: Dictionary = host_snapshot.duplicate(true)
	check(await until(func(): return host_game.checkpoint_save_ready()) and host_game.save_checkpoint(3), "save after full enemy turn")
	check(host_game.load_checkpoint(3), "restore journal containing automatic enemy turn")
	check(await until(func(): return not host_game.is_restoring() and host_snapshot == after_enemy and guest_snapshot == after_enemy), "enemy movement damage and new round replay exactly")
	var real_record: Dictionary = host_game.checkpoints.read(3)
	var during_enemy: Dictionary = {}
	for event: Dictionary in host_events:
		if event.get("type") == "snapshot" and event.snapshot.round == round_before and event.snapshot.active_side == "second":
			during_enemy = event.snapshot
			break
	check(not during_enemy.is_empty(), "capture a real snapshot from during the automatic enemy turn")
	if not during_enemy.is_empty():
		check(host_game.checkpoints.write(2, real_record.base, real_record.commands, during_enemy),
			"write the checkpoint a poll ending during the enemy turn would save")
		check(host_game.load_checkpoint(2), "restore the checkpoint taken during the enemy turn")
		check(await until(func() -> bool:
			return (host_game.running() and not host_game.is_restoring()
				and guest_game._state_generation == host_game._state_generation
				and host_snapshot == after_enemy and guest_snapshot == after_enemy)
		),
			"both peers complete the restored enemy turn even when replay batches differ")
	guest_game.stop()
	host_game.stop()
	guest_game = null
	host_game = null
	check_other_project(save_root, base, real_record, game_port)
	if relay != null:
		check(relay.duplicated > 0, "relay actually duplicated UDP datagrams")
		check(relay.dropped > 0, "relay actually dropped packets during the interrupted session")
		print("LAN_RELAY one_way_ms=%d handshake_ms=%d move_ms=%d reconnect_ms=%d queued=%d duplicated=%d dropped=%d forwarded_bytes=%d" % [
			DelayedRelay.ONE_WAY_MS, handshake_ms, move_ms, reconnect_ms, relay.forwarded,
			relay.duplicated, relay.dropped, relay.forwarded_bytes,
		])
		relay.queue_free()
	guest_net.queue_free()
	host_net.queue_free()
	await process_frame
	await check_room_recovery(base, game_port + 2000)
	await check_revision_recovery(base.path_join("revision"), game_port + 2002, false)
	await check_revision_recovery(base.path_join("public-revision"), game_port + 2004, true)
	await create_timer(0.15).timeout
	print("LAN_SESSION_", "PASS" if failures == 0 else "FAIL", " checks=", checks, " real_discovery=true real_enet=true native_campaign=true save_resume=true")
	quit(1 if failures else 0)

func check_natural_rejoin(relay: DelayedRelay) -> void:
	var snapshot := host_snapshot.duplicate(true)
	var journal: Array = host_game._journal.duplicate(true)
	var guest_carry: String = guest_net.storage_root.path_join("joined.json")
	var seat := FileAccess.get_file_as_bytes(guest_carry)
	var old_peer: int = host_net.remote_peer
	var short_started := Time.get_ticks_msec()
	var dropped := relay.dropped
	relay.drop_until = short_started + 3000
	guest_net.send_message({"type": "state_request"})
	check(await until(func(): return Time.get_ticks_msec() >= short_started + 3200, 5.0),
		"the brief UDP outage ends")
	check(relay.dropped > dropped and host_net.connected and guest_net.connected and host_net.remote_peer == old_peer,
		"the brief outage drops datagrams and keeps the original ENet connection")
	guest_snapshot = {}
	guest_net.send_message({"type": "state_request"})
	check(await until(func(): return guest_snapshot == snapshot, 5.0),
		"the original peer supplies the same battle after traffic returns")

	var long_started := Time.get_ticks_msec()
	var elapsed: Dictionary = {}
	var host_status := func():
		if not host_net.connected and not elapsed.has("host"):
			elapsed.host = Time.get_ticks_msec() - long_started
	var guest_status := func():
		if not guest_net.connected and not elapsed.has("guest"):
			elapsed.guest = Time.get_ticks_msec() - long_started
	host_net.status_changed.connect(host_status)
	guest_net.status_changed.connect(guest_status)
	relay.drop_until = long_started + 120000
	guest_net.send_message({"type": "state_request"})
	var timed_out := await until(func(): return elapsed.has("host") and elapsed.has("guest"), 70.0)
	host_net.status_changed.disconnect(host_status)
	guest_net.status_changed.disconnect(guest_status)
	check(timed_out, "both peers detect a complete UDP outage without an explicit socket close")
	var retry_timed_out_ms := -1
	if timed_out:
		var retry_started := await until(func(): return guest_net.is_connecting(), 8.0)
		check(retry_started, "the guest starts retrying while the relay still drops traffic")
		if retry_started:
			var retry_timed_out := await until(func(): return guest_net.status_key == "lan.timeout", 20.0)
			check(retry_timed_out, "a retry during the outage times out and leaves the campaign open")
			if retry_timed_out: retry_timed_out_ms = Time.get_ticks_msec() - long_started
	guest_snapshot = {}
	var restored := Time.get_ticks_msec()
	relay.drop_until = 0
	var rejoined := await until(func():
		return host_net.connected and guest_net.connected and host_net.remote_peer != old_peer and guest_snapshot == snapshot,
		35.0
	)
	check(rejoined, "returning traffic restores the same guest seat and complete snapshot")
	check(await until(func(): return guest_net.status_key == "lan.host_paused", 3.0),
		"the guest receives the host's current pause after a natural timeout")
	check(not seat.is_empty() and FileAccess.get_file_as_bytes(guest_carry) == seat
		and host_snapshot == snapshot and host_game._journal == journal,
		"the outage preserves the seat, host snapshot and accepted journal")
	print("LAN_NATURAL_TIMEOUT short_outage_ms=3000 host_ms=%d guest_ms=%d retry_timed_out_ms=%d recovery_ms=%d" % [
		elapsed.get("host", -1), elapsed.get("guest", -1), retry_timed_out_ms, Time.get_ticks_msec() - restored,
	])

func check_relay_protocol(port: int) -> void:
	var peer := ENetMultiplayerPeer.new()
	var refused := [false]
	check(peer.create_client("127.0.0.1", port) == OK, "connect a peer with a different protocol")
	check(await until(func() -> bool:
		peer.poll()
		while peer.get_available_packet_count() > 0:
			var message: Variant = bytes_to_var(peer.get_packet())
			if not message is Dictionary:
				continue
			if message.get("type") == "challenge":
				peer.set_target_peer(1)
				peer.transfer_mode = MultiplayerPeer.TRANSFER_MODE_RELIABLE
				peer.put_packet(var_to_bytes({"type": "hello", "version": int(message.version) + 1}))
			elif message.get("key") == "lan.version_mismatch":
				refused[0] = true
		return refused[0]
	), "incompatible protocol is refused through the relay")
	check(host_net.connected and guest_net.connected, "incompatible peer leaves the live seat alone")
	peer.close()

func check_room_recovery(base: String, port: int) -> void:
	var source: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://content/templates/starter_campaign.json"))
	# The four-step direct route costs seven. The lower six-step route costs six.
	source.classes[1].baseStats.movement = 7
	source.abilities = [{"id": "room_spark", "name": "Room Spark", "kind": "damage",
		"damageType": "magical", "areaShape": "single", "power": 2, "minimumRange": 1, "maximumRange": 5}]
	source.unitTypes[1].abilityIds = ["room_spark"]
	for x in range(2, 5): source.maps[0].terrain[4 * 8 + x] = "forest"
	source.maps[0].visualVisibility = {"revealRadius": 0, "hiddenCells": [{"x": 2, "y": 5}]}
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var compiled: Dictionary = compiler.compile_source_json(JSON.stringify(ProjectLibrary.new()._integer_numbers(source)))
	check(compiled.ok, "a campaign with a room along a movement route compiles")
	if not compiled.ok: return
	host_snapshot = {}
	guest_snapshot = {}
	host_net = Transport.new()
	guest_net = Transport.new()
	host_net.storage_root = base.path_join("room/host")
	guest_net.storage_root = base.path_join("room/guest")
	root.add_child(host_net)
	root.add_child(guest_net)
	check(host_net.host(compiled.package, "first_adventure", "Rooms", "", port, port + 1),
		"start a host for room recovery")
	guest_net.join("127.0.0.1", port)
	check(await until(func() -> bool: return host_net.connected and guest_net.connected),
		"connect the room recovery peers")
	host_game = Campaign.new(host_net)
	guest_game = Campaign.new(guest_net)
	host_game.start_package(compiled.package, "first_adventure", 2, ProjectSettings.globalize_path(base.path_join("room/saves")), "en")
	guest_game.start_package(compiled.package, "first_adventure", 2, "", "en")
	check(await until(func() -> bool: return not unit(guest_snapshot, 2).is_empty()),
		"the guest enters the room test battle")
	var mira := unit(guest_snapshot, 2)
	if not mira.is_empty():
		var ability := int(mira.abilities[0])
		var expected: Dictionary = host_game.forecast_ability(int(mira.id), ability, 6, 4)
		check(not expected.is_empty(), "the host calculates a real damage forecast")
		check(guest_game.forecast_ability(int(mira.id), ability, 6, 4).is_empty(),
			"the guest requests the forecast on first aim")
		check(await until(func() -> bool: return guest_game.forecast_ability(int(mira.id), ability, 6, 4) == expected),
			"the guest receives the exact host forecast with unit IDs intact")
		var before_pause := host_snapshot.duplicate(true)
		guest_game.movement_plan(int(mira.id), 2, 4)
		check(guest_game._aim_pending.has("move"), "a guest route request is outstanding when the host pauses")
		host_net.set_host_paused(true)
		check(await until(func() -> bool: return guest_net.game_paused and guest_game._aim_pending.is_empty()),
			"pause retires the guest request even when the host has no result")
		host_net.set_host_paused(false)
		check(await until(func() -> bool: return not guest_net.game_paused), "route test resumes the host")
		var resumed_route: Dictionary = host_game.movement_plan(int(mira.id), 3, 4)
		check(not resumed_route.get("tiles", []).is_empty() and await until(func() -> bool:
			return guest_game.movement_plan(int(mira.id), 3, 4) == resumed_route),
			"aiming at a different tile after resume returns the current host route")
		check(host_snapshot == before_pause, "pause and aim queries leave the actual battle unchanged")
		var preview: Dictionary = host_game.movement_plan(int(mira.id), 5, 4)
		check(preview.get("cost", 0) == 6 and guest_game.movement_plan(int(mira.id), 5, 4).is_empty(),
			"the guest requests the weighted route for the aimed tile")
		check(await until(func() -> bool: return guest_game.movement_plan(int(mira.id), 5, 4) == preview),
			"the guest receives the host's exact route and terrain cost")
		guest_events.clear()
		guest_game.submit_intent("move", int(mira.id), 0, 5, 4, 0, 1)
		check(await until(func() -> bool: return unit(guest_snapshot, 2).get("x") == 5),
			"the guest moves through the covered cell and stops outside it")
		check(guest_game.forecast_ability(int(mira.id), ability, 6, 4).is_empty(),
			"moving invalidates the cached ability forecast")
		var route: Array = []
		for event: Dictionary in guest_events:
			if event.get("type") != "presentation": continue
			for motion: Dictionary in event.get("events", []):
				if motion.get("kind") == "unit_moved" and motion.get("unit_id") == mira.id:
					route = motion.get("route", [])
		check(route == [{"x": 1, "y": 5}, {"x": 2, "y": 5}, {"x": 3, "y": 5},
			{"x": 4, "y": 5}, {"x": 5, "y": 5}, {"x": 5, "y": 4}],
			"LAN replays the longer path that spends fewer movement points")
		check(route == preview.get("tiles", []) and guest_game.movement_route(int(mira.id), 5, 4).is_empty(),
			"the accepted move follows the preview and invalidates it")
		check(host_game.save_checkpoint(1), "save shared exploration after the unit leaves the room")
		guest_events.clear()
		var previous_peer: int = host_net.remote_peer
		guest_net.peer.close()
		check(await until(func() -> bool:
			return guest_net.connected and host_net.connected and host_net.remote_peer != previous_peer and _guest_room_is_open()
		), "the room crossed earlier remains open after the guest reconnects")
		guest_events.clear()
		check(host_game.load_checkpoint(1), "load the checkpoint of the explored room")
		check(await until(func() -> bool: return not host_game.is_restoring() and _guest_room_is_open()),
			"the replay restores exploration from the movement path")
	var room: String = guest_net.metadata.get("room", "")
	host_game.stop()
	check(host_net.host(compiled.package, "first_adventure", "Rooms", "different-room", port, port + 1),
		"a different room starts on the previous address")
	guest_net.rejoin()
	check(await until(func() -> bool: return guest_net.status_key == "lan.different_room"),
		"a running guest refuses a different room during reconnect")
	check(not room.is_empty() and not host_net.has_reserved_seat() and not guest_net.connected and guest_net.metadata.get("room") == room,
		"the different room gains no seat reservation and the guest keeps the original room")
	guest_game.stop()
	guest_game = null
	host_game = null
	guest_net.queue_free()
	host_net.queue_free()
	await process_frame

func check_revision_recovery(base: String, port: int, public_sight: bool) -> void:
	var path := "res://content/templates/starter_campaign.json"
	if public_sight:
		path = get_script().resource_path.get_base_dir().path_join("../../../tests/fixtures/campaign_projects/night_watch.json")
	var source: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(path))
	var campaign: String = source.campaigns[0].id
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var library := ProjectLibrary.new()
	var original: Dictionary = compiler.compile_source_json(JSON.stringify(library._integer_numbers(source)))
	source.contentRevision = "0.1.1"
	source.campaigns[0].name = "Revised Adventure"
	var revised: Dictionary = compiler.compile_source_json(JSON.stringify(library._integer_numbers(source)))
	check(original.ok and revised.ok and original.package != revised.package, "compile two revisions of the same campaign")
	if not original.ok or not revised.ok: return

	var save_root := ProjectSettings.globalize_path(base.path_join("saves"))
	var legacy := await seed_legacy_native_save(original.package, campaign, save_root)
	if legacy.is_empty(): return

	var host: Node = Transport.new()
	var guest: Node = Transport.new()
	host.storage_root = base.path_join("host")
	guest.storage_root = base.path_join("guest")
	root.add_child(host)
	root.add_child(guest)
	var legacy_room := "a".repeat(48)
	var saved_seat := "b".repeat(48)
	var joined := {"id": legacy_room, "seat_token": saved_seat}
	check(host._save_json((":" + campaign).sha256_text() + ".json", joined)
		and guest._save_json("joined.json", {legacy_room: saved_seat}), "stage the pre-revision host room and saved guest seat")
	check(host.host(original.package, campaign, "Original", "", port, port + 1)
		and host.public_room() == public_sight, "host the original revision in the intended transport mode")
	guest.join("127.0.0.1", port)
	check(await until(func(): return host.connected and guest.connected)
		and guest.metadata.room == legacy_room and guest.package_bytes.is_empty() == public_sight,
		"preserve the legacy room and returning guest seat in the intended transport mode")
	if public_sight:
		guest.peer.close()
		check(await until(func(): return guest.status_key == "lan.disconnected")
			and guest.adapter == null, "the package-free guest can disconnect during player startup")
	var game: RefCounted = Campaign.new(guest)
	check(game.start_package(guest.package_bytes, campaign), "attach the running guest to the original revision")
	if public_sight:
		check(await until(func(): return host.connected and guest.connected)
			and guest.metadata.room == legacy_room and guest.package_bytes.is_empty(),
			"the package-free guest reconnects to the same room after attaching")
	check(await open_revision_battle(host, original.package, campaign, save_root),
		"the original LAN package resumes the native checkpoint")
	check(host_game.native.campaign_checkpoint_bytes(1) == legacy.bytes,
		"the numbered legacy native checkpoint is also available to the original package")
	host_game.stop()
	host_game = null

	if not public_sight:
		host.leave()
		var old_host := LegacyRoomTransport.new()
		old_host.storage_root = host.storage_root
		root.add_child(old_host)
		check(old_host.host(revised.package, campaign, "Revised", "", port, port + 1)
			and old_host.metadata.room == legacy_room, "an older host keeps the room ID for revised package bytes")
		guest.rejoin()
		check(await until(func(): return guest.connected or guest.status_key == "lan.different_room")
			and guest.status_key == "lan.different_room" and guest.package_bytes == original.package,
			"the guest refuses changed package bytes even when the host keeps the room ID")
		old_host.leave()
		old_host.queue_free()

	check(host.host(revised.package, campaign, "Revised", "", port, port + 1), "rehost the revised campaign at the same address")
	guest.rejoin()
	check(await until(func(): return guest.connected or guest.status_key == "lan.different_room")
		and guest.status_key == "lan.different_room" and not guest.connected,
		"the running guest refuses to reconnect to another package revision")
	check(guest.metadata.room == legacy_room and not host.has_reserved_seat(),
		"the old guest retains its identity and the revised room starts with a free seat")

	var fresh_guest: Node = Transport.new()
	fresh_guest.storage_root = guest.storage_root
	root.add_child(fresh_guest)
	fresh_guest.join("127.0.0.1", port)
	check(await until(func(): return host.connected and fresh_guest.connected)
		and fresh_guest.metadata.room != legacy_room, "a new LAN lobby join can enter the revised campaign")
	check(await open_revision_battle(host, revised.package, campaign, save_root),
		"the revised room reaches a native battle despite the incompatible original checkpoint")
	check(host_game.native.campaign_checkpoint_bytes(1).is_empty(),
		"the revised native save directory omits the incompatible numbered checkpoint")
	check(FileAccess.get_file_as_bytes(legacy.path) == legacy.bytes
		and FileAccess.get_file_as_bytes(legacy.manual_path) == legacy.bytes,
		"both original native saves remain byte-identical across the revised launch")
	host_game.stop()
	host_game = null
	fresh_guest.leave()
	fresh_guest.queue_free()

	check(host.host(original.package, campaign, "Original", "", port, port + 1), "reopen the original package")
	guest.rejoin()
	check(await until(func(): return host.connected and guest.connected)
		and guest.metadata.room == legacy_room and guest.adapter == game
		and guest._load_json("joined.json").get(legacy_room) == saved_seat,
		"the original package reclaims its unchanged seat and guest adapter after rollback")
	check(await open_revision_battle(host, original.package, campaign, save_root)
		and host_game.native.campaign_checkpoint_bytes(1) == legacy.bytes,
		"rolling back reopens the original native saves")
	host_game.stop()
	host_game = null
	game.stop()
	guest.queue_free()
	host.queue_free()
	await process_frame

func seed_legacy_native_save(bytes: PackedByteArray, campaign: String, save_root: String) -> Dictionary:
	var native = ClassDB.instantiate("GrandleonSession")
	check(native.start_package(bytes, campaign, 2, save_root, "en"), "create a native save before package scoping")
	var saved := await until(func():
		for event: Dictionary in native.poll():
			if event.get("type") == "management": native.submit_management("proceed")
		return not native.campaign_checkpoint_bytes(0).is_empty() or not native.running())
	native.stop()
	var checkpoint: PackedByteArray = native.campaign_checkpoint_bytes(0)
	check(saved and not checkpoint.is_empty(), "the old native player reached a durable checkpoint")
	if checkpoint.is_empty(): return {}
	var info: Dictionary = native.inspect_campaign(bytes, campaign)
	var directory := save_root.path_join(str(info.gameId))
	if info.playerMode == "choice": directory = directory.path_join("local-2")
	for file: String in DirAccess.get_files_at(directory):
		if not file.begins_with("campaign-") or not file.ends_with(".gls"): continue
		var path := directory.path_join(file)
		var manual_path := directory.path_join("slot-" + file.trim_prefix("campaign-").trim_suffix(".gls") + "-1.gls")
		check(DirAccess.copy_absolute(path, manual_path) == OK, "stage a numbered save from native checkpoint bytes")
		return {"bytes": checkpoint, "path": path, "manual_path": manual_path}
	check(false, "locate the legacy native checkpoint")
	return {}

func open_revision_battle(host: Node, bytes: PackedByteArray, campaign: String, save_root: String) -> bool:
	host_snapshot = {}
	host_game = Campaign.new(host)
	if not host_game.start_package(bytes, campaign, 2, save_root, "en"): return false
	await until(func(): return not host_snapshot.is_empty() or not host_game.native.running())
	return not host_snapshot.is_empty()

func _guest_room_is_open() -> bool:
	for event: Dictionary in guest_events:
		if event.get("type") != "battle_visual_visibility": continue
		var visibility := VisualVisibility.new()
		visibility.configure(event, [], 8, 6)
		if visibility.visibility_at(42) == 1.0 and visibility.is_covered(42): return true
	return false

func check_other_project(save_root: String, base: String, record: Dictionary, game_port: int) -> void:
	var library := ProjectLibrary.new(base.path_join("projects"))
	var template := FileAccess.get_file_as_string("res://content/templates/starter_campaign.json")
	var original: Dictionary = library.create_project("Sunrise", template)
	var other: Dictionary = library.create_project("Evening", template)
	if not original.ok or not other.ok:
		check(false, "two distinct template projects created")
		return
	var first: Dictionary = library.compiler.compile_source_json(original.source)
	var second: Dictionary = library.compiler.compile_source_json(other.source)
	if not first.ok or not second.ok or record.is_empty():
		check(false, "prepare two packages and a real checkpoint")
		return
	var foreign := Checkpoint.new(save_root, "first_adventure", Checkpoint.hash_bytes(first.package))
	check(foreign.write(0, record.base, record.commands, record.snapshot), "prepare legacy autosave under the shared default campaign key")
	check(host_net.host(second.package, "first_adventure", "Evening", "", game_port, game_port + 1), "host a different project that has the same campaign key")
	var game = Campaign.new(host_net)
	check(game.start_package(second.package, "first_adventure", 2, save_root, "en"), "another project can start despite the foreign legacy autosave")
	check(not game.is_restoring() and foreign.exists(0), "foreign autosave remains untouched and is never replayed")
	game.stop()

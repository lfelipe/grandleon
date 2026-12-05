# SPDX-License-Identifier: MIT
extends "lan_player_test.gd"

const GUARD := Vector2i(4, 2)
const SLOT := 20
const SCOPE := "/host/private/Night Watch"
var next_request := 31
var unknown_target := 17_001
var replies: Dictionary = {}
var proceed := true

class RecordingTransport extends "res://scripts/network/lan_session.gd":
	var sent: Array[Dictionary] = []
	func _send(value: Dictionary, target := 0) -> void:
		sent.append(value.duplicate(true))
		super._send(value, target)

class LegacyTransport extends "res://scripts/network/lan_session.gd":
	func _send(value: Dictionary, target := 0) -> void:
		if value.get("type") == "hello":
			value.erase("public_sight")
		super._send(value, target)


func wait_until(condition: Callable, seconds := 12.0) -> bool:
	var deadline := Time.get_ticks_msec() + int(seconds * 1000)
	while not condition.call() and Time.get_ticks_msec() < deadline:
		if host_game != null:
			for event: Dictionary in host_game.poll():
				match event.get("type"):
					"management":
						if proceed: host_game.submit_management("proceed")
					"battle_begins", "snapshot": state = event.snapshot
		if is_instance_valid(player):
			if player._dialogue_visible(): player._advance_dialogue()
			if player._stage_overview_active(): player.board.finish_stage_overview()
			if player.combat_cinematic.is_active(): player.combat_cinematic.skip_exchange()
		await process_frame
	return condition.call()


func both_see(expected: int) -> bool:
	return (is_instance_valid(player) and not state.is_empty() and player.snapshot == state
		and state.get("player_sight", []).size() > SLOT and int(state.player_sight[SLOT]) == expected)


func turn(id: int) -> bool:
	return int(state.get("active_unit_id", 0)) == id and player.snapshot == state


func package_free(value: Variant) -> bool:
	if value is PackedByteArray: return false
	if value is Dictionary:
		for key: Variant in value:
			if key in ["package", "sha256", "scope", "canonical_hash", "journal"] or not package_free(value[key]):
				return false
	if value is Array:
		for child: Variant in value:
			if not package_free(child): return false
	return true


func projected_messages() -> Dictionary:
	# Packet coalescing can change between two native-worker runs. Compare
	# every event in order and every distinct query/forecast envelope.
	var view := {"events": [], "queries": [], "direct": []}
	for message: Dictionary in host_net.sent:
		match message.type:
			"events":
				view.events.append_array(message.events)
				var queries := [message.get("queries", {}), message.get("forecasts", {})]
				if queries not in view.queries: view.queries.append(queries)
			_: view.direct.append(message)
	return view


func run() -> void:
	root.size = Vector2i(960, 540)
	var source_path: String = get_script().resource_path.get_base_dir().path_join(
		"../../../tests/fixtures/campaign_projects/night_watch.json")
	var source := FileAccess.get_file_as_string(source_path)
	source = source.replace('"contentRevision": "0.1.0",', '"contentRevision": "0.1.0",'
		+ '"translations": [{"language":"es","entries":[{"id":"unit_types.hidden_guard.name","source":"Guard","text":"Vigía"}]}],')
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var baseline: Dictionary = compiler.compile_source_json(source)
	var hidden := source.replace('"behavior": "hold", "x": 4, "y": 2}', '"behavior": "hold", "x": 4, "y": 2},'
		+ '{"id":"hidden_one","unitTypeId":"hidden_guard","side":"second","behavior":"patrol","x":0,"y":5,'
		+ '"patrolPoints":[{"x":1,"y":5},{"x":0,"y":5}]},'
		+ '{"id":"hidden_two","unitTypeId":"hidden_guard","side":"second","behavior":"hold","x":2,"y":5}')
	var variant: Dictionary = compiler.compile_source_json(hidden)
	check(baseline.get("ok", false) and variant.get("ok", false), "compile baseline and concealed-patrol packages")
	var first := source.find("{", source.find('"campaigns":'))
	var last := source.rfind("]")
	var ordinary := source.substr(first, last - first).strip_edges()
	ordinary = ordinary.replace('"id": "night_watch", "name": "Night Watch"', '"id": "ordinary", "name": "Ordinary"')
	ordinary = ordinary.replace('"alliedSightRadius": 2, ', "")
	var mixed: Dictionary = compiler.compile_source_json(source.insert(last, ",\n" + ordinary))
	check(mixed.get("ok", false), "compile a regular campaign alongside Night Watch")
	var base := "user://watch-lan-%d" % Time.get_ticks_usec()
	var port := 46700 + OS.get_process_id() % 750 * 2
	if mixed.get("ok", false): await check_legacy(mixed.package, base + "/legacy", port)
	if baseline.get("ok", false) and variant.get("ok", false):
		var original: Dictionary = await play_watch(baseline.package, base + "/baseline", port + 2, true)
		var extra: Dictionary = await play_watch(variant.package, base + "/variant", port + 4, false)
		check(not original.is_empty() and original == extra,
			"differing concealed opponents and an actual patrol leave the public startup, queries and turn packets equivalent")
	print("NIGHT_WATCH_LAN_", "FAIL" if failed else "PASS", " checks=", checks)
	root.get_node("PCAudio").request_quit(int(failed))


func check_legacy(bytes: PackedByteArray, base: String, port: int) -> void:
	host_net = RecordingTransport.new()
	host_net.storage_root = base + "/host"
	root.add_child(host_net)
	var old := LegacyTransport.new()
	old.storage_root = base + "/old"
	root.add_child(old)
	check(host_net.host(bytes, "ordinary", "Ordinary", SCOPE, port, port + 1) and host_net.public_room(),
		"ordinary selection in a mixed package uses the public room")
	check(old.join("127.0.0.1", port), "an older ENet client reaches the capability check")
	check(await wait_until(func(): return old.status_key == "lan.version_mismatch"),
		"an older client receives a friendly capability refusal")
	check(old.package_bytes.is_empty() and not host_net.has_reserved_seat() and host_net.sent.all(package_free),
		"older client receives no package and leaves the seat available")
	old.queue_free()
	host_net.queue_free()
	await process_frame


func play_watch(bytes: PackedByteArray, base: String, port: int, full_route: bool) -> Dictionary:
	var net := root.get_node("LANSession")
	root.get_node("Localization").select_language("en", false)
	net.storage_root = base + "/guest"
	var saves := ProjectSettings.globalize_path(base + "/saves")
	check(change_scene_to_file("res://home.tscn") == OK, "open normal lobby")
	await process_frame
	host_net = RecordingTransport.new()
	host_net.storage_root = base + "/host"
	root.add_child(host_net)
	check(host_net.host(bytes, "night_watch", "Night Watch", SCOPE, port, port + 1), "host starts public-sight ENet lobby")
	check(net.join("127.0.0.1", port), "guest joins through the real transport")
	var connected := await wait_until(func():
		return host_net.connected and net.connected and current_scene != null and current_scene.scene_file_path == "res://main.tscn"
	)
	check(connected and net.public_guest() and net.package_bytes.is_empty(), "normal lobby launches the package-free player")
	var adapter = load("res://scripts/network/lan_campaign.gd")
	if not connected:
		await cleanup()
		return {}
	player = current_scene
	host_game = adapter.new(host_net)
	check(host_game.start_package(bytes, "night_watch", 2, saves, str(host_net.metadata.language)), "native host loads the private campaign")
	check(await wait_until(func(): return both_see(0)), "guest boots into the same projected board as host")
	if not both_see(0):
		await cleanup()
		return {}
	check(player.campaign_key == "night_watch" and player.campaign_save_root.is_empty()
		and player.game_languages.has("es") and not player.session.native.running(),
		"normal guest uses public metadata and never starts a native campaign")
	var launch: Dictionary = host_net.sent.filter(func(msg): return msg.type == "launch_public")[0]
	var before: Dictionary = host_game._bootstrap_events().filter(func(event): return event.type == "battle_begins")[0]
	var opening: Dictionary = {"launch": launch, "board": before}
	opening.launch.metadata.erase("room")
	opening.launch.erase("token")
	var scout := int(own_unit(1).id)
	var patrol := int(own_unit(2).id)
	check(host_game.save_checkpoint(1), "host saves the opening's native journal")
	host_net.sent.clear()
	host_game.submit_intent("wait", scout)
	check(await wait_until(func(): return turn(patrol)), "host passes control to guest through ENet")
	player._submit("wait", patrol, 0, Vector2i.ZERO, 0, 1)
	check(await wait_until(func(): return turn(scout) and int(own_unit(1).health) == 10 and both_see(0)),
		"hidden opponent lands anonymous damage while both clients retain concealment")
	check(host_net.sent.all(package_free), "all observed action packets omit package bytes, hashes, journals and host scope")
	var transcript := {"opening": opening, "turn": projected_messages()}
	if full_route:
		await verify_restore(bytes, saves, port, scout, patrol)
	await cleanup()
	return transcript


func verify_restore(bytes: PackedByteArray, saves: String, port: int, scout: int, patrol: int) -> void:
	var net := root.get_node("LANSession")
	host_game.submit_intent("wait", scout)
	check(await wait_until(func(): return turn(patrol)), "guest receives another activation")
	player._submit("move", patrol, 0, Vector2i(5, 3), 0, 1)
	check(await wait_until(func(): return both_see(2) and player.board.cell_is_visible(GUARD)), "guest movement reveals the guard on both boards")
	var guard := 0
	for unit: Dictionary in state.units:
		if unit.side == "second": guard = int(unit.id)
	check(guard != 0 and not host_game._bootstrap.definitions.objectives.is_empty(), "native guard and objective become public")
	check(host_game.set_language("es"), "host can change the language of a package-free guest")
	check(await wait_until(func(): return player.game_language == "es" and player._unit_by_id(guard).get("name") == "Vigía"),
		"guest receives a localized guard while it is visible")
	player._submit("wait", patrol, 0, Vector2i.ZERO, 0, 1)
	check(await wait_until(func(): return turn(scout)), "host regains control after the visible exchange")
	host_game.submit_intent("wait", scout)
	check(await wait_until(func(): return turn(patrol)), "guest regains control to retreat")
	player._submit("move", patrol, 0, Vector2i(7, 3), 0, 1)
	check(await wait_until(func(): return both_see(1)), "retreat leaves remembered terrain in both views")
	check(not player.board.cell_is_visible(GUARD) and player._unit_by_id(guard).is_empty() and player.definitions.objectives.is_empty(),
		"retreat drops occupant, targeting and the objective")
	for target in [guard, unknown_target]:
		var request_id := next_request
		next_request += 1
		player.session.submit_intent("attack", patrol, target, 0, 0, 0, request_id)
		check(await wait_until(func(): return _has_reply(request_id)), "client gets a normal refusal for attack request %d" % request_id)
	check(replies.get(next_request - 2, {}) == replies.get(next_request - 1, {}) and not replies.is_empty(),
		"concealed and nonexistent target refusals are identical apart from request ID")

	var retreated := state.duplicate(true)
	var saved: PackedByteArray = host_game.native.campaign_checkpoint_bytes()
	check(host_game.save_checkpoint(2), "host saves a later numbered sight checkpoint")
	var old_peer: int = host_net.remote_peer
	host_net.peer.disconnect_peer(old_peer)
	host_game.stop()
	host_game = null
	state = {}
	check(await wait_until(func(): return not net.connected), "guest notices host shutdown")
	check(host_net.host(bytes, "night_watch", "Night Watch", SCOPE, port, port + 1), "new host process state opens the same room")
	check(await wait_until(func(): return host_net.connected and net.connected), "guest reconnects with the reserved seat")
	host_game = load("res://scripts/network/lan_campaign.gd").new(host_net)
	check(host_game.start_package(bytes, "night_watch", 2, saves, "es"), "new native host replays its private journal")
	check(await wait_until(func(): return both_see(1) and state == retreated), "cold host and guest restore the exact retreated view")
	check(host_game.native.campaign_checkpoint_bytes() == saved and player._unit_by_id(guard).is_empty()
		and net.package_bytes.is_empty() and host_net.sent.all(package_free),
		"reconnect sends projected state only and preserves every durable byte")
	check(host_game.load_checkpoint(1), "host reloads the numbered opening")
	check(await wait_until(func(): return both_see(0)), "guest adopts the opening's opaque terrain again")
	check(host_game.load_checkpoint(2), "host reloads the numbered retreat")
	check(await wait_until(func(): return both_see(1)), "guest adopts the numbered remembered terrain again")
	await finish_campaign(scout, patrol)
	await verify_failed_reconnect(saves)


func finish_campaign(scout: int, patrol: int) -> void:
	check(host_game.load_checkpoint(1), "restore the opening for the complete route")
	if not await wait_until(func(): return both_see(0)):
		check(false, "complete route starts from both original formations")
		return
	var yard := str(player.battle_route_identity.encounter_id)
	if not await defeat_guard(scout, patrol, Vector2i(3, 1), GUARD):
		return
	var gate := Vector2i(4, 4)
	var gate_slot := gate.y * 8 + gate.x
	var gate_open := await wait_until(func():
		return (player.battle_route_identity.get("encounter_id", yard) != yard and player.snapshot == state
			and state.get("player_sight", []).size() > gate_slot and state.player_sight[gate_slot] == 0)
	)
	check(gate_open, "co-op victory opens the Gate with its own unseen terrain")
	if not gate_open or not await defeat_guard(int(own_unit(1).id), int(own_unit(2).id), Vector2i(3, 4), gate):
		return
	check(await wait_until(func(): return host_game._bootstrap.has("campaign_ended") and player.session._bootstrap.has("campaign_ended")),
		"both receive campaign completion after winning the second encounter")
	var final_wire: Array = host_game._bootstrap_events()
	check(final_wire.all(package_free) and not host_game._bootstrap.has("battle_begins")
		and not host_game._bootstrap.has("definitions") and host_game._forecasts.is_empty()
		and not host_game.native.is_battle_checkpoint(host_game.native.campaign_checkpoint_bytes()),
		"terminal reconnect carries only the campaign result, and the host saves settlement")


func defeat_guard(scout: int, patrol: int, position: Vector2i, guard_cell: Vector2i) -> bool:
	host_game.submit_intent("move", scout, 0, position.x, position.y)
	var revealed := await wait_until(func(): return not player._visible_enemy(guard_cell).is_empty())
	check(revealed, "host approaches the guard on the regular board")
	if not revealed: return false
	var target := int(player._visible_enemy(guard_cell).id)
	host_game.submit_intent("attack", scout, target)
	var second_turn := await wait_until(func(): return turn(patrol))
	check(second_turn, "host strike passes control to guest")
	if not second_turn: return false
	player._submit("wait", patrol, 0, Vector2i.ZERO, 0, 1)
	var scout_turn := await wait_until(func(): return turn(scout) and str(state.get("outcome", "")) == "ongoing")
	check(scout_turn, "guest wait passes the visible exchange back to host")
	if not scout_turn: return false
	host_game.submit_intent("attack", scout, target)
	return true


func verify_failed_reconnect(saves: String) -> void:
	proceed = false
	check(host_game.reset_progress(), "start a fresh campaign in the disposable save directory")
	if not await wait_until(func(): return host_game._bootstrap.has("management")):
		check(false, "fresh campaign reaches management before recording the opening journal")
		return
	var offline := saves + "-offline"
	var removed := DirAccess.rename_absolute(saves, offline) == OK
	check(removed, "take the disposable save directory offline during normal campaign play")
	if not removed: return
	check(host_game.submit_management("proceed"), "proceed into the battle with its save directory unavailable")
	var failed_opening := await wait_until(func():
		return host_game._bootstrap.has("session_failed") and player.session._bootstrap.has("session_failed")
	)
	check(DirAccess.rename_absolute(offline, saves) == OK, "put the disposable save directory back")
	check(failed_opening and host_game.native.last_error() == "battle_save_failed",
		"failed native journal creation reports the fatal error to both players")
	if not failed_opening: return
	var net := root.get_node("LANSession")
	host_net.peer.disconnect_peer(host_net.remote_peer)
	check(await wait_until(func(): return not net.connected), "guest observes disconnection after the native failure")
	var rejoined := await wait_until(func():
		return (host_net.connected and net.connected and player.session._bootstrap.has("session_failed")
			and player.snapshot.is_empty() and player.unit_stats.text.contains("battle_save_failed"))
	)
	check(rejoined
		and host_game._forecasts.is_empty() and not player.session.localized_state().has("snapshot"),
		"reconnecting displays the terminal error without repopulating a board or forecasts")
	proceed = true


func _has_reply(request_id: int) -> bool:
	for message: Dictionary in host_net.sent:
		for event: Dictionary in message.get("events", []):
			if event.get("type") == "refused" and event.get("request_id") == request_id:
				replies[request_id] = event.duplicate()
				replies[request_id].erase("request_id")
				return true
	return false


func cleanup() -> void:
	proceed = true
	if host_game != null: host_game.stop()
	host_game = null
	player = null
	state = {}
	root.get_node("LANSession").leave()
	if is_instance_valid(host_net): host_net.queue_free()
	await process_frame

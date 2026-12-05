# SPDX-License-Identifier: MIT
extends SceneTree
var host_net: Node
var host_game: RefCounted
var player: Node
var state: Dictionary = {}
var failed := false
var checks := 0
func _init() -> void: call_deferred("run")
func check(value: bool, message: String) -> void:
	checks += 1
	if not value:
		failed = true
		push_error("LAN player: " + message)
func wait_until(condition: Callable, seconds := 15.0) -> bool:
	var deadline := Time.get_ticks_msec() + int(seconds * 1000)
	while not condition.call() and Time.get_ticks_msec() < deadline:
		if host_game != null:
			for event: Dictionary in host_game.poll():
				if event.get("type") == "management": host_game.submit_management("proceed")
				if event.get("type") in ["battle_begins", "snapshot"]: state = event.snapshot
		if player != null and player._dialogue_visible(): player._advance_dialogue()
		await process_frame
	return condition.call()
func own_unit(owner: int) -> Dictionary:
	for unit: Dictionary in state.get("units", []):
		if unit.get("side") == "first" and int(unit.get("player", 1)) == owner and unit.get("on_board", false): return unit
	return {}
func run() -> void:
	var transport = load("res://scripts/network/lan_session.gd")
	var adapter = load("res://scripts/network/lan_campaign.gd")
	var net: Node = root.get_node("LANSession")
	var base := "user://lan-player-" + str(Time.get_ticks_usec())
	host_net = transport.new()
	host_net.storage_root = base + "/host"
	net.storage_root = base + "/guest"
	root.add_child(host_net)
	var bytes := FileAccess.get_file_as_bytes("res://content/included/steel_and_cedar.gpk")
	var port := 51000 + OS.get_process_id() % 1000 * 2
	check(host_net.host(bytes, "steel_and_cedar", "Steel and Cedar", "", port, port + 1), "create actual host")
	net.join("127.0.0.1", port)
	check(await wait_until(func(): return host_net.connected and net.connected), "connect guest")
	host_game = adapter.new(host_net)
	host_game.start_package(bytes, "steel_and_cedar", 2, ProjectSettings.globalize_path(base + "/saves"), "en")
	root.get_node("LaunchContext").stage_package(bytes, "steel_and_cedar", false, 2, "", "", "en", "network-test")
	player = load("res://main.tscn").instantiate()
	root.add_child(player)
	check(await wait_until(func(): return not player.snapshot.is_empty() and not player._dialogue_visible()), "real player enters co-op guest battle")
	check(player.keyboard_seat == 1 and player.mobile_seat == 1 and player.seats[1].active and not player.seats[0].active, "guest keyboard and touch are assigned to P2 only")
	var p1 := own_unit(1)
	var p2 := own_unit(2)
	player.board.finish_stage_overview()
	var enemy: Dictionary = {}
	for unit: Dictionary in player.snapshot.get("units", []):
		if unit.get("side") == "second" and unit.get("on_board", false):
			enemy = unit
			break
	check(not enemy.is_empty(), "the battle has an opposing unit to inspect")
	if not enemy.is_empty():
		player._move_cursor(1, Vector2i(enemy.x, enemy.y) - Vector2i(player.seats[1].cursor))
		check(await wait_until(func(): return not player.board.threat_tiles.is_empty()),
			"guest receives the requested enemy threat from the host")
		check(player.board.threat_tiles == host_game.query_tiles("threat", int(enemy.id), 0),
			"guest draws the exact host range on the uncovered map")
		var pin := InputEventKey.new()
		pin.pressed = true
		pin.keycode = KEY_T
		player._input(pin)
	player.seats[1].cursor = Vector2i(int(p1.x), int(p1.y))
	player._accept_at(1)
	check(player.selected_units[1] == 0, "guest UI cannot select P1 for commands")
	player.seats[1].cursor = Vector2i(int(p2.x), int(p2.y))
	player._accept_at(1)
	check(player.selected_units[1] == int(p2.id), "guest selects its own army")
	if not enemy.is_empty():
		check(player.pinned_threat == int(enemy.id) and not player.board.highlight_tiles[1].is_empty(),
			"guest keeps the pin while choosing its own movement")
	var tile: Dictionary = {}
	for candidate: Dictionary in player.session.query_tiles("move", int(p2.id), 0):
		if int(candidate.x) != int(p2.x) or int(candidate.y) != int(p2.y): tile = candidate; break
	player.seats[1].cursor = Vector2i(int(tile.x), int(tile.y))
	player._accept_at(1)
	check(await wait_until(func(): return player.pending_requests.is_empty() and player.action_popups[1].get("open", false)), "remote request acknowledgement opens the P2 action menu")
	check(await wait_until(func(): return not player.board.is_unit_moving(int(p2.id))), "guest plays the real waypoint animation to completion")
	player._close_action_popup(1)
	var wait_key := InputEventKey.new()
	wait_key.pressed = true
	wait_key.keycode = KEY_F
	player._input(wait_key)
	check(await wait_until(func(): return player._unit_by_id(int(p2.id)).get("has_acted", false)), "guest keyboard Wait reaches authoritative campaign")
	check(not own_unit(1).get("has_acted", false), "guest Wait leaves host army ready")
	if not enemy.is_empty():
		check(await wait_until(func(): return not player.board.threat_tiles.is_empty() and player.board.threat_tiles == host_game.query_tiles("threat", int(enemy.id), 0)),
			"the pinned threat resolves against the new authoritative board")
	player._create_mobile_controls()
	player._update_mobile_controls()
	check(not player.mobile_buttons.seat.visible, "network touch UI has no hot-seat army switch")
	check(player.session_menu_save_load.disabled, "guest menu identifies host-owned saves")
	host_net.set_host_paused(true)
	check(await wait_until(func(): return net.game_paused), "the guest sees the host pause before losing its connection")
	var previous_peer: int = host_net.remote_peer
	var before_background: Dictionary = state.duplicate(true)
	var before_background_journal: Array = host_game._journal.duplicate(true)
	player._mobile_set_backgrounded(true)
	check(net.connected and host_net.remote_peer == previous_peer, "backgrounding leaves the original transport open")
	player._mobile_set_backgrounded(false)
	check(not net.connected and net.is_connecting(), "foregrounding begins a seat rejoin before a transport timeout")
	check(await wait_until(func(): return net.connected and host_net.connected and host_net.remote_peer != previous_peer and not player.snapshot.is_empty()), "the rejoin replaces the old peer and retains the guest army")
	check(player._session_menu_visible(), "reconnect preserves the explicit Resume menu")
	player._close_session_menu()
	check(await wait_until(func(): return net.status_key == "lan.host_paused"), "guest Resume keeps the host pause in force")
	check(host_net.game_paused and net.game_paused, "only the host can release the host pause")
	check(state == before_background and host_game._journal == before_background_journal,
		"foreground rejoin leaves the host snapshot and accepted command journal intact")
	host_net.set_host_paused(false)
	check(await wait_until(func(): return not net.game_paused), "host Resume restores guest controls")
	check(host_game.set_language("es"), "host can switch the shared campaign to Spanish")
	check(await wait_until(func(): return player.game_language == "es" and player.current_campaign_name == "Acero y Cedro"),
		"guest receives the live campaign translation")
	var translated_stage: String = player.current_stage_name
	check(not translated_stage.is_empty() and translated_stage.contains("Huerto"), "guest receives the translated stage title")
	# Recreate the entire guest scene/session as after closing the Android app.
	# Native host has no new events to emit: the join bootstrap must be enough.
	var resumed: Dictionary = player.snapshot.duplicate(true)
	player.queue_free()
	player = null
	await process_frame
	check(await wait_until(func(): return not host_net.connected), "host observes guest app closing")
	net.join("127.0.0.1", port)
	check(await wait_until(func(): return host_net.connected and net.connected), "fresh guest app reclaims its reserved army")
	root.get_node("LaunchContext").stage_package(bytes, "steel_and_cedar", false, 2, "", "", str(net.metadata.language), "network-test")
	player = load("res://main.tscn").instantiate()
	root.add_child(player)
	check(await wait_until(func(): return player.snapshot == resumed and player.board.visible), "fresh guest renders current battle without another native move")
	check(await wait_until(func(): return player.game_language == "es" and player.current_campaign_name == "Acero y Cedro" and player.current_stage_name == translated_stage),
		"fresh guest receives the host language, campaign and stage titles")
	player.queue_free()
	player = null
	await process_frame
	host_game.stop()
	host_game = null
	host_net.queue_free()
	await process_frame
	await reconnect_during_formation(net, transport, base, port + 2500)
	var audio := root.get_node("PCAudio")
	for stream_player in audio.get_children():
		if stream_player is AudioStreamPlayer:
			stream_player.stop()
			stream_player.stream = null
	audio.set("_streams", {})
	await create_timer(0.15).timeout
	print("LAN_PLAYER_", "FAIL" if failed else "PASS", " checks=", checks, " real_guest_ui=true keyboard_seat2=true native_move_wait=true")
	quit(1 if failed else 0)

func reconnect_during_formation(host: Node, transport: Script, base: String, port: int) -> void:
	var source := FileAccess.get_file_as_string("res://content/templates/starter_campaign.json")
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var compiled: Dictionary = compiler.compile_source_json(source)
	check(compiled.ok, "formation reconnect fixture compiles")
	if not compiled.ok: return
	var guest: Node = transport.new()
	host.storage_root = base.path_join("formation/host")
	guest.storage_root = base.path_join("formation/guest")
	root.add_child(guest)
	check(host.host(compiled.package, "first_adventure", "Formation", "", port, port + 1),
		"start a real host for automatic formation")
	guest.join("127.0.0.1", port)
	check(await wait_until(func(): return host.connected and guest.connected), "connect the formation guest")
	root.get_node("LaunchContext").stage_package(compiled.package, "first_adventure", false, 2, "", "", "en", "formation-reconnect")
	player = load("res://main.tscn").instantiate()
	root.add_child(player)
	var deadline := Time.get_ticks_msec() + 8000
	while player.pending_company.is_empty() and Time.get_ticks_msec() < deadline:
		await process_frame
	check(player._dialogue_visible() and not player.pending_company.is_empty() and not player._company_has_management_options(player.pending_company),
		"opening dialogue defers a real fixed formation")
	guest.leave()
	deadline = Time.get_ticks_msec() + 8000
	while host.connected and Time.get_ticks_msec() < deadline:
		await process_frame
	while player._dialogue_visible():
		player._advance_dialogue()
	await process_frame
	check(not host.connected and not player.pending_company.is_empty(), "disconnect keeps the fixed formation queued")
	guest.join("127.0.0.1", port)
	check(await wait_until(func(): return host.connected and guest.connected and not player.snapshot.is_empty()),
		"fixed formation starts after the guest returns")
	player._open_session_menu(true)
	check(not host.game_paused and not guest.game_paused, "an ordinary host menu leaves the guest active")
	player._close_session_menu()
	player._mobile_set_backgrounded(true)
	check(await wait_until(func(): return guest.game_paused, 3.0), "the guest receives the Android host pause")
	player._mobile_set_backgrounded(false)
	check(player._session_menu_visible() and host.game_paused, "the foreground host waits at the Resume menu")
	player._show_session_menu_page("settings")
	player._session_menu_back()
	await create_timer(0.15).timeout
	check(player.session_menu_page == "root" and player._session_menu_visible() and guest.game_paused,
		"leaving host settings keeps the guest paused at the root menu")
	player._session_menu_back()
	check(await wait_until(func(): return not guest.game_paused, 3.0), "resuming the host releases the guest")
	player.queue_free()
	player = null
	guest.queue_free()
	await process_frame

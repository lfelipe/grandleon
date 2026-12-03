# SPDX-License-Identifier: MIT
extends "personal_inventory_player_test.gd"

const GUARD_CELL := Vector2i(4, 2)
const GUARD_SLOT := 20
var seats_to_play := 1
var opening_profile := "pixel"
var screenshots := ""


func launch(bytes: PackedByteArray, scope: String) -> void:
	root.get_node("LaunchContext").stage_package(bytes, "night_watch", false, seats_to_play, "", "", "en", scope)
	player = load("res://main.tscn").instantiate()
	root.add_child(player)
	player._set_graphics_profile(opening_profile)
	player.battle_closeups_enabled = true


func find_actor(name: String) -> Dictionary:
	for unit: Dictionary in player.snapshot.get("units", []):
		if unit.name == name:
			return unit
	return {}


func sight() -> int:
	var tiles: Array = player.snapshot.get("player_sight", [])
	return int(tiles[GUARD_SLOT]) if tiles.size() > GUARD_SLOT else -1


func check_board(expected: int, message: String) -> void:
	var visible := expected == 2
	var recognized := expected != 0
	var board = player.board
	var actors: Dictionary = board.get("_last_units") if player.graphics_profile == "pixel" else board.get("_unit_nodes")
	var visibility: Dictionary = board.visibility_presentation_state()
	check(sight() == expected and str(visibility.source) == "native" and visibility.gameplay_effect
		and board.cell_is_visible(GUARD_CELL) == visible and board.outcome_cell_is_visible(GUARD_CELL) == visible,
		message + " applies native sight to board queries")
	check((int(board.terrain[GUARD_SLOT]) != 255) == recognized
		and board.terrain[GUARD_SLOT] == player.snapshot.sight_terrain[GUARD_SLOT],
		message + " displays only known authored terrain")
	var guard := find_actor("Guard")
	check((not guard.is_empty()) == visible and actors.size() == player.snapshot.units.size()
		and (not visible or actors.has(int(guard.id))),
		message + " keeps concealed occupants off the board")
	check((not player.definitions.get("objectives", []).is_empty()) == visible,
		message + " exposes the target objective only with current sight")


func capture(name: String) -> void:
	if screenshots.is_empty():
		return
	await create_timer(0.35).timeout
	await RenderingServer.frame_post_draw
	check(root.get_texture().get_image().save_png(screenshots.path_join(name + ".png")) == OK,
		"capture " + name)


func check_terrain_fallback() -> void:
	# Valid older packages can omit a presentation kind for known terrain.
	var unresolved: Dictionary = player.snapshot.duplicate(true)
	unresolved.sight_terrain[GUARD_SLOT] = 255
	var board = player.board
	board.update_snapshot(unresolved)
	var fallback := false
	if player.graphics_profile == "pixel":
		fallback = (board._neighbour_mask(3, 2, 9, 8, 6) & 4) != 0 and (board._neighbour_mask(3, 2, 3, 8, 6) & 4) == 0
	else:
		var at: Vector3 = board._cell_position(GUARD_CELL.x, GUARD_CELL.y)
		for tile: Node3D in board._terrain_root.get_children():
			if tile.position.is_equal_approx(at) and int(tile.get_meta("terrain_kind", -1)) == 9:
				fallback = true
				break
	check(fallback, "known terrain with unresolved art uses the grass fallback")
	board.update_snapshot(player.snapshot)


func check_lan(source: String, compiler) -> void:
	var first := source.find("{", source.find('"campaigns":'))
	var last := source.rfind("]")
	var ordinary := source.substr(first, last - first).strip_edges()
	ordinary = ordinary.replace('"id": "night_watch", "name": "Night Watch"', '"id": "ordinary", "name": "Ordinary"')
	ordinary = ordinary.replace('"alliedSightRadius": 2, ', "")
	var mixed: Dictionary = compiler.compile_source_json(source.insert(last, ",\n" + ordinary))
	check(mixed.get("ok", false), "compile the sight and ordinary campaigns into one package")
	if not mixed.get("ok", false):
		print(mixed.get("diagnostics", []))
		return
	var inspector = ClassDB.instantiate("GrandleonSession")
	var info: Dictionary = inspector.inspect_campaign(mixed.package, "ordinary")
	check(info.get("ok", false) and info.get("required_allied_sight", false),
		"selecting an ordinary campaign still reports the package's sight requirement")
	var net := root.get_node("LANSession")
	net.role = "client"
	net._receive({"type": "launch", "package": mixed.package, "token": "discard",
		"metadata": {"campaign": "ordinary", "sha256": net._hash(mixed.package), "room": "sight-test"}})
	check(not net.connected and net.package_bytes.is_empty() and net.metadata.is_empty()
		and net.status_key == "lan.allied_sight_unavailable",
		"LAN guest declines raw sight content before caching it or accepting a seat")
	net.leave()
	net.role = "host"
	var adapter = load("res://scripts/network/lan_campaign.gd").new(net)
	check(not adapter.start_package(mixed.package, "ordinary") and net.adapter == null,
		"LAN adapter also rejects raw sight content without a save directory")
	net.leave()


func run() -> void:
	root.size = Vector2i(960, 540)
	for option in OS.get_cmdline_user_args():
		if option.begins_with("--profile="):
			opening_profile = option.trim_prefix("--profile=")
		elif option.begins_with("--screenshots="):
			screenshots = option.trim_prefix("--screenshots=")
	var source_path: String = get_script().resource_path.get_base_dir().path_join(
		"../../../tests/fixtures/campaign_projects/night_watch.json")
	var source_text := FileAccess.get_file_as_string(source_path)
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var compiled: Dictionary = compiler.compile_source_json(source_text)
	check(compiled.get("ok", false), "compile the authored Night Watch fixture")
	if compiled.get("ok", false):
		check_lan(source_text, compiler)
		for players in [1, 2]:
			await play_watch(compiled.package, players)
	print("NIGHT_WATCH_PLAYER_", "PASS" if failures == 0 else "FAIL", " checks=", checks)
	root.get_node("PCAudio").request_quit(int(failures != 0))


func play_watch(bytes: PackedByteArray, players: int) -> void:
	seats_to_play = players
	var scope := "night-watch-%s-%d-%d" % [opening_profile, players, Time.get_ticks_usec()]
	launch(bytes, scope)
	var arrived := await until(func(): return sight() == 0 and not player.stage_overview_pending and not player._stage_overview_active())
	check(arrived and player.graphics_profile == opening_profile, "open Night Watch in the normal player")
	if not arrived:
		player.queue_free()
		await process_frame
		return

	check_board(0, "opening board")
	check(player.snapshot.get("native_battle_journal", false), "local player delegates battle persistence to the native journal")
	if players == 1:
		await capture(opening_profile + "-unseen")
	var scout := int(find_actor("Scout").id)
	player._submit("wait", scout)
	if players == 1:
		var surprised := await until(func():
			return int(find_actor("Scout").get("health", 15)) == 10 and int(player.snapshot.active_unit_id) == scout
		)
		check(surprised,
			"the hidden guard can hurt the scout while remaining concealed")
		check(player.pending_combat_presentation.is_empty() and not player.combat_cinematic.is_active(),
			"damage from a concealed attacker does not trigger a cinematic")
		var anonymous := [{"kind": "unit_damaged", "unit_id": scout, "related_unit_id": 0}]
		check(root.get_node("PCAudio").cues_for_events(anonymous, "attack", 0, {}, player.snapshot) == ["impact"],
			"anonymous damage plays the impact cue without identifying the weapon")
		check_board(0, "after concealed strike")
		player._submit("move", scout, 0, Vector2i(3, 1))
	else:
		var patrol := int(find_actor("Patrol").id)
		check(await until(func(): return int(player.snapshot.active_unit_id) == patrol), "player two receives control")
		player._submit("move", patrol, 0, Vector2i(5, 3), 0, 1)
	var revealed := await until(func(): return sight() == 2)
	check(revealed, "the approaching ally discovers the guard across the wall")
	if revealed:
		check_board(2, "after discovery")
		if players == 1:
			check_terrain_fallback()
			await capture(opening_profile + "-visible")
			player._submit("wait", scout)
			var acted := await until(func():
				return (not player._unit_is_pending(scout) and int(player.snapshot.active_unit_id) == scout
					and int(find_actor("Scout").get("health", 15)) < 10 and player.combat_board_snapshots.is_empty())
			)
			check(acted, "scout gets another turn after the visible exchange")
			player._submit("move", scout, 0, Vector2i(2, 2))
			check(await until(func(): return sight() == 1), "retreat remembers the terrain")
			check_board(1, "after retreat")
			check_terrain_fallback()
			await capture(opening_profile + "-remembered")
		else:
			check(player.seats.size() == 2 and player.snapshot.active_unit_id == find_actor("Patrol").id,
				"the second seat's discovery goes into the shared public snapshot")
	var expected := 1 if players == 1 else 2
	var before: Dictionary = player.snapshot.duplicate(true)
	var saved: PackedByteArray = player.session.native.campaign_checkpoint_bytes()
	check(player.session.native.is_battle_checkpoint(saved), "capture the native in-battle save")
	player._set_graphics_profile("voxel-sprites" if opening_profile == "pixel" else "pixel")
	check_board(expected, "after changing renderer")
	player._apply_localized_runtime_state(player.session.localized_state())
	check_board(expected, "after refreshing localized state")
	player.queue_free()
	await process_frame
	launch(bytes, scope)
	var restored := await until(func(): return sight() == expected)
	check(restored and player.session.native.started_from_battle_checkpoint()
		and not player.session.is_restoring() and not player.stage_overview_pending and not player._stage_overview_active(),
		"fresh player resumes the native view without replaying opening presentation")
	if restored:
		check(player.snapshot.player_sight == before.player_sight
			and player.session.native.campaign_checkpoint_bytes() == saved,
			"restoring preserves every sight tile and the exact durable bytes")
		check_board(expected, "after restoring the saved view")
	player.queue_free()
	await process_frame

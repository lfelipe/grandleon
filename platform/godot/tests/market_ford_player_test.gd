# SPDX-License-Identifier: MIT
extends "personal_inventory_player_test.gd"

var seats_to_play := 1

func launch(bytes: PackedByteArray, scope: String) -> void:
	root.get_node("LaunchContext").stage_package(bytes, "market_ford", false, seats_to_play, "", "", "en", scope)
	player = load("res://main.tscn").instantiate()
	root.add_child(player)

func find_actor(name: String) -> Dictionary:
	for unit: Dictionary in player.snapshot.get("units", []):
		if unit.name == name: return unit
	return {}

func merchant_row(seat: int) -> int:
	var rows: Array = player.action_popups[seat].get("options", [])
	for index in rows.size():
		if rows[index].get("mode") == "buy_battle_offer": return index
	return -1

func run() -> void:
	var source: String = get_script().resource_path.get_base_dir().path_join("../../../tests/fixtures/campaign_projects/market_ford.json")
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var built: Dictionary = compiler.compile_source_json(FileAccess.get_file_as_string(source))
	check(built.get("ok", false), "Market Ford source compiles through the Godot player extension")
	if built.get("ok", false):
		for players in [1, 2]:
			await play_ford(built.package, players)
	print("MARKET_FORD_PLAYER_", "PASS" if failures == 0 else "FAIL", " checks=", checks)
	root.get_node("PCAudio").request_quit(int(failures != 0))

func play_ford(bytes: PackedByteArray, players: int) -> void:
	seats_to_play = players
	var scope := "market-ford-player-%d-%d" % [players, Time.get_ticks_usec()]
	launch(bytes, scope)
	var arrived := await until(func(): return not find_actor("Toll Raider").is_empty() and not player.stage_overview_pending and not player._stage_overview_active())
	check(arrived, "normal player opens the toll battle")
	if arrived:
		player._submit("attack", int(find_actor("Aren").id), int(find_actor("Toll Raider").id))
		arrived = await until(func(): return not player.battle_merchant.is_empty() and not player.stage_overview_pending and not player._stage_overview_active())
		check(arrived, "winning the toll battle opens the authored merchant")
	if not arrived:
		player.queue_free()
		await process_frame
		return
	var buyer_name := "Aren" if players == 1 else "Mira"
	var buyer_id := int(find_actor(buyer_name).id)
	var seat := players - 1
	var adjacent_x := 1 if players == 1 else 3
	tonic = int(player.battle_merchant.item)
	hero_id = buyer_id
	check(await until(func(): return player.objective_overlay.drawn_merchant), "board draws the merchant badge at its on-map tile")
	check(player.battle_merchant.gold == 10 and player.battle_merchant.remaining == 1,
		"normal player shows the authoritative starting wallet and stock")
	player._open_action_popup(seat, buyer_id)
	check(merchant_row(seat) == -1, "the action menu does not offer a distant sale")
	player._close_action_popup(seat)
	player._submit("move", buyer_id, 0, Vector2i(adjacent_x, 1), 0, seat)
	var offered := await until(func(): return merchant_row(seat) >= 0)
	check(offered, "normal post-move menu offers the adjacent purchase")
	if offered:
		var row := merchant_row(seat)
		var offer: Dictionary = player.action_popups[seat].options[row]
		check(offer.label.contains("Tonic") and offer.label.contains("6") and offer.label.contains("10") and not offer.disabled,
			"the visible offer identifies the tonic, cost, and gold held")
		player.action_popups[seat].row = row
		if players == 1:
			for argument in OS.get_cmdline_user_args():
				if argument.begins_with("--market-ford-screenshot="):
					player._render_action_popup(seat)
					await create_timer(0.4).timeout
					await RenderingServer.frame_post_draw
					var merchant_point: Vector2 = player.board.screen_position_for_ground(Vector2i(2, 1))
					check(not player.action_popup_panels[seat].get_global_rect().grow(11).has_point(merchant_point),
						"the open action menu leaves the visible merchant badge clear")
					check(root.get_texture().get_image().save_png(argument.trim_prefix("--market-ford-screenshot=")) == OK,
						"capture the rendered merchant and action menu")
		player._activate_action_popup(seat)
		check(await until(func(): return player.battle_merchant.gold == 4 and player.battle_merchant.remaining == 0 and count(tonic) == 1 and not player._unit_is_pending(buyer_id)),
			"one normal purchase saves exactly one tonic, gold and stock")
		check(player.session.native.is_battle_checkpoint(player.session.native.campaign_checkpoint_bytes()), "native save owns the in-battle journal")
	player.queue_free()
	await process_frame
	launch(bytes, scope)
	var restored := await until(func(): return not player.battle_merchant.is_empty() and hero().get("has_acted", false) and count(tonic) == 1)
	check(restored and player.battle_merchant.get("gold") == 4 and player.battle_merchant.get("remaining") == 0,
		"fresh normal player resumes the buyer's purchase and spent action")
	if restored:
		check(hero().x == adjacent_x and player.session.native.started_from_battle_checkpoint() and not player.session.is_restoring(),
			"native recovery restored the move without replaying a GDScript journal")
		var starting_x := 0 if players == 1 else 4
		check(player.battle_visual_visibility.get("recovered_positions", []).has({"x": starting_x, "y": 1}),
			"native replay retains the buyer's earlier cells for visual exploration")
	player.queue_free()
	await process_frame

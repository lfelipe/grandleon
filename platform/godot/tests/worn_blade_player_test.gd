# SPDX-License-Identifier: MIT
extends "personal_inventory_player_test.gd"

func launch(bytes: PackedByteArray, scope: String) -> void:
	root.get_node("LaunchContext").stage_package(bytes, "worn_blade", false, 2, "", "", "en", scope)
	player = load("res://main.tscn").instantiate()
	root.add_child(player)

func actor(name: String) -> Dictionary:
	for unit: Dictionary in player.snapshot.get("units", []):
		if unit.name == name: return unit
	return {}

func held(name: String, identity: int) -> Dictionary:
	for entry: Dictionary in actor(name).get("pack_entries", []):
		if int(entry.get("weapon_copy_id", 0)) == identity: return entry
	return {}

func ground_copy(identity: int) -> Dictionary:
	for entry: Dictionary in player.snapshot.get("ground_items", []):
		if int(entry.get("weapon_copy_id", 0)) == identity: return entry
	return {}

func ready_to_play() -> bool:
	return not actor("Guard").is_empty() and not player.stage_overview_pending and not player._stage_overview_active() and not player._management_visible()

func choose_action(seat: int, unit: int, mode: String, copy := 0) -> bool:
	player._open_action_popup(seat, unit)
	var rows: Array = player.action_popups[seat].get("options", [])
	for index in rows.size():
		var row: Dictionary = rows[index]
		if row.mode != mode or int(row.get("weapon_copy", 0)) != copy or row.get("disabled", false): continue
		if copy != 0:
			var wear := "Ordinary copy" if copy == -1 else "uses left"
			check(str(row.label).contains("Knife") and str(row.label).contains(wear), "weapon choice names the actual copy and condition")
		player.action_popups[seat].row = index
		player._activate_action_popup(seat)
		return true
	return false

func drop_copy(copy: int) -> bool:
	for button: Button in player.player_pack.buttons:
		var action: Dictionary = button.get_meta("pack_action", {})
		if action.get("kind") == "drop_carried" and int(action.get("weapon_copy_id", 0)) == copy:
			button.pressed.emit()
			return true
	return false

func play_route(bytes: PackedByteArray) -> void:
	var scope := "worn-blade-player-%d" % Time.get_ticks_usec()
	launch(bytes, scope)
	var arrived := await until(ready_to_play)
	check(arrived, "ordinary two-seat player opens the first board")
	if not arrived: return
	var scout := int(actor("Scout").id)
	var patrol := int(actor("Patrol").id)
	var guard := int(actor("Guard").id)
	var by_uses := {}
	for entry: Dictionary in actor("Scout").get("pack_entries", []):
		by_uses[int(entry.get("uses", -1))] = int(entry.get("weapon_copy_id", 0))
	check(by_uses.size() == 4 and int(by_uses.get(-1, 0)) == -1, "the same Knife definition has three exact copies and an ordinary choice")
	if by_uses.size() != 4: return
	var before: PackedByteArray = player.session.native.campaign_checkpoint_bytes()
	check(not before.is_empty() and choose_action(0, scout, "attack", -1), "ordinary copy can be chosen separately")
	player._cancel(0)
	check(choose_action(0, scout, "pack") and drop_copy(-1), "regular pack drops the ordinary copy")
	var dropped := await until(func(): return not ground_copy(0).is_empty() and player.pending_requests.is_empty())
	check(dropped and not ground_copy(0).has("uses"), "ground shows the ordinary blade independently of its tracked siblings")
	if player.player_pack.visible: player.player_pack.leave.pressed.emit()
	if not dropped: return
	var automatic: Dictionary = player.session.forecast_attack(scout, guard)
	var initial_uses := 3
	var selected := int(by_uses[initial_uses])
	before = player.session.native.campaign_checkpoint_bytes()
	check(selected != int(automatic.get("weapon_copy_id", 0)) and choose_action(0, scout, "attack", selected), "Attack chooses a different physical copy than automatic selection")
	check(player.unit_stats.text.contains("%d uses left" % initial_uses), "ordinary player HUD forecasts the chosen copy")
	check(player._selected_action_text(0).contains("Knife #"), "aiming prompt retains the selected pack number")
	check(player._attack_weapon_copy(0) == selected and player._attack_weapon_copy(1) == 0, "aiming retains exact identity only for the selecting seat")
	player._cancel(0)
	check(player.session.native.campaign_checkpoint_bytes() == before, "preview and cancellation leave checkpoint bytes intact")
	check(choose_action(0, scout, "attack", selected), "the same copy can be reselected after cancelling")
	player._accept_at(0)
	var collecting := await until(func(): return player._collecting_loot() and player.pending_requests.is_empty() and not player.combat_cinematic.is_active())
	check(collecting and int(held("Scout", selected).get("uses", -1)) == initial_uses - 1, "accepted strike wears only the manually selected knife")
	if not collecting: return
	var other := int(by_uses[5 - initial_uses])
	check(int(held("Scout", other).get("uses", -1)) == 5 - initial_uses, "other tracked copy kept its uses")
	check(choose_action(0, scout, "pack"), "collection opens the same physical pack")
	var equal_wear: Array[String] = []
	for button: Button in player.player_pack.buttons:
		var action: Dictionary = button.get_meta("pack_action", {})
		if action.get("kind") == "drop_carried" and int(action.get("weapon_copy_id", 0)) in [selected, other]:
			if button.text.contains("2 uses left"): equal_wear.append(button.text)
	check(equal_wear.size() == 2 and equal_wear[0] != equal_wear[1], "same-definition copies with identical wear have distinguishable labels")
	check(drop_copy(selected), "collection pack drops the used copy for the other seat")
	var available := await until(func(): return not ground_copy(selected).is_empty() and player.pending_requests.is_empty())
	check(available and int(ground_copy(selected).get("uses", -1)) == initial_uses - 1, "the dropped copy keeps its current wear")
	if player.player_pack.visible: player.player_pack.leave.pressed.emit()
	if not available: return
	player._submit("move", scout, 0, Vector2i(1, 0), 0, 0)
	check(await until(func(): return int(actor("Scout").y) == 0 and player.pending_requests.is_empty()), "first seat vacates the pile")
	player._submit("move", patrol, 0, Vector2i(1, 1), 0, 1)
	check(await until(func(): return int(actor("Patrol").x) == 1 and player.pending_requests.is_empty()), "second seat reaches both ground copies")
	check(choose_action(1, patrol, "pack") and click("ground", int(ground_copy(selected).ground_item_id)), "second seat uses Pack to collect that specific copy")
	check(await until(func(): return int(held("Patrol", selected).get("uses", -1)) == initial_uses - 1 and player.pending_requests.is_empty()), "pickup changes ownership without repairing the blade")
	before = player.session.native.campaign_checkpoint_bytes()
	player.queue_free()
	await process_frame
	launch(bytes, scope)
	var recovered := await until(func(): return ready_to_play() and player._collecting_loot())
	check(recovered and player.session.native.campaign_checkpoint_bytes() == before and int(held("Patrol", selected).get("uses", -1)) == initial_uses - 1, "fresh player reopens exact wear, ownership and collection")
	if not recovered: return
	var stage := str(player.battle_route_identity.stage_id)
	player.collection_button.pressed.emit()
	var next := await until(func(): return ready_to_play() and str(player.battle_route_identity.stage_id) != stage and not player._collecting_loot())
	check(next and int(held("Patrol", selected).get("uses", -1)) == initial_uses - 1 and ground_copy(0).is_empty(), "next board keeps the collected copy and leaves the uncollected one behind")
	if not next: return
	check(choose_action(1, int(actor("Patrol").id), "attack", selected), "second player can attack with the transferred copy")
	player._accept_at(1)
	check(await until(func(): return int(held("Patrol", selected).get("uses", -1)) == initial_uses - 2), "second board spends one more use on the transferred copy")

func run() -> void:
	root.size = Vector2i(1280, 800)
	var source: String = get_script().resource_path.get_base_dir().path_join("../../../tests/fixtures/campaign_projects/worn_blade.json")
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var built: Dictionary = compiler.compile_source_json(FileAccess.get_file_as_string(source))
	check(built.get("ok", false), "Worn Blade compiles through the Godot bridge")
	if built.get("ok", false): await play_route(built.package)
	if is_instance_valid(player): player.queue_free()
	await process_frame
	print("WORN_BLADE_PLAYER_", "PASS" if failures == 0 else "FAIL", " checks=", checks)
	root.get_node("PCAudio").request_quit(int(failures != 0))

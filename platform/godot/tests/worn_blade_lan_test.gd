# SPDX-License-Identifier: MIT
extends "personal_inventory_lan_test.gd"

class LegacyGuest extends "res://scripts/network/lan_session.gd":
	func _send(value: Dictionary, target := 0) -> void:
		if value.get("type") == "hello": value.erase("weapon_condition")
		super._send(value, target)

const KEY := "worn_blade"

func find_copy(rows: Array, copy_id: int) -> Dictionary:
	for row: Dictionary in rows:
		if int(row.get("weapon_copy_id", 0)) == copy_id: return row
	return {}

func uses_left(copy_id: int) -> int:
	return int(find_copy(unit(2).get("pack_entries", []), copy_id).get("uses", -1))

func enemy() -> int:
	for value: Dictionary in host_state.get("units", []):
		if value.side == "second": return int(value.id)
	return 0

func command(game: RefCounted, kind: String, actor: int, target: int, weapon: int, ground_id: int, copy: int) -> int:
	game.submit_intent(kind, actor, target, 0, 0, weapon if kind == "attack" else 0, request, ground_id, "weapon", weapon, copy)
	request += 1
	return request - 1

func refuse(wanted: int) -> bool:
	return guest_events.any(func(event): return event.get("type") == "refused" and int(event.get("request_id", 0)) == wanted)

func play(bytes: PackedByteArray) -> void:
	var transport := load("res://scripts/network/lan_session.gd")
	var campaign := load("res://scripts/network/lan_campaign.gd")
	var base := "user://worn-blade-lan-%d" % Time.get_ticks_usec()
	var saves := ProjectSettings.globalize_path(base + "/saves")
	var port := 49300 + OS.get_process_id() % 500 * 2
	host_net = transport.new()
	host_net.storage_root = base + "/host"
	root.add_child(host_net)
	check(host_net.host(bytes, KEY, "Worn Blade", "", port, port + 1), "host opens a real ENet room")
	var old := LegacyGuest.new()
	old.storage_root = base + "/legacy"
	root.add_child(old)
	old.join("127.0.0.1", port)
	check(await until(func(): return old.status_key == "lan.version_mismatch"), "a peer missing copy support receives a version refusal")
	old.leave()
	old.queue_free()
	guest_net = transport.new()
	guest_net.storage_root = base + "/guest"
	root.add_child(guest_net)
	guest_net.join("127.0.0.1", port)
	var connected := await until(func(): return guest_net.connected and host_net.connected)
	check(connected and guest_net.public_guest() and guest_net.weapon_condition_room() and guest_net.package_bytes.is_empty(), "two capable peers negotiate exact copies without sending the source package")
	if not connected: return
	host_game = campaign.new(host_net)
	guest_game = campaign.new(guest_net)
	check(host_game.start_package(bytes, KEY, 2, saves, "en") and guest_game.start_package(PackedByteArray(), KEY, 2, "", "en"), "the real adapters start a native host and a package-free guest")
	var ready := await until(func(): return not unit(1).is_empty() and guest_state == host_state)
	check(ready and host_state.get("native_battle_journal", false), "the shared first board uses the native journal")
	if not ready: return
	var scout := int(unit(1).id)
	var patrol := int(unit(2).id)
	var by_uses := {}
	for entry: Dictionary in unit(1).get("pack_entries", []):
		by_uses[int(entry.get("uses", -1))] = entry
	check(by_uses.size() == 4, "pack tracks three named physical copies and an ordinary knife")
	if by_uses.size() != 4: return
	var worn := int(by_uses[1].weapon_copy_id)
	var backup := int(by_uses[3].weapon_copy_id)
	var spare := int(by_uses[2].weapon_copy_id)
	var knife := int(by_uses[3].id)
	command(host_game, "drop_carried", scout, 0, knife, 0, -1)
	check(await until(func(): return host_state.ground_items.size() == 1 and host_state == guest_state), "ordinary copy drop replicates independently from the tracked knives")
	command(host_game, "attack", scout, enemy(), knife, 0, worn)
	check(await until(func(): return host_state.get("collecting_loot", false) and host_state == guest_state), "first exact strike opens the collection phase")
	command(host_game, "drop_carried", scout, 0, knife, 0, backup)
	var dropped := await until(func(): return not find_copy(guest_state.ground_items, backup).is_empty() and host_state == guest_state)
	check(dropped and int(find_copy(guest_state.ground_items, backup).get("uses", -1)) == 3, "guest receives the specific three-use ground blade")
	if not dropped: return
	command(host_game, "drop_carried", scout, 0, knife, 0, spare)
	var dropped_spare := await until(func(): return not find_copy(guest_state.ground_items, spare).is_empty() and host_state == guest_state)
	check(dropped_spare, "guest receives the separate two-use ground blade")
	if not dropped_spare: return
	send(host_game, "move", scout, 0, 1, 0)
	check(await until(func(): return int(unit(1).y) == 0 and host_state == guest_state), "first player vacates the loot tile")
	send(guest_game, "move", patrol, 0, 1, 1)
	check(await until(func(): return int(unit(2).x) == 1 and host_state == guest_state), "guest reaches the dropped copy")
	send(guest_game, "pick_up", patrol, 0, 0, 0, int(find_copy(guest_state.ground_items, backup).ground_item_id))
	check(await until(func(): return uses_left(backup) == 3 and host_state == guest_state), "guest picks up the specific backup and keeps all three uses")
	send(guest_game, "pick_up", patrol, 0, 0, 0, int(find_copy(guest_state.ground_items, spare).ground_item_id))
	check(await until(func(): return uses_left(spare) == 2 and host_state == guest_state), "guest also picks up its same-definition sibling")
	send(host_game, "finish_collection")
	var at_gate := await until(func(): return host_state.get("outcome", "") == "ongoing" and not unit(2).is_empty() and int(unit(2).x) == 1 and host_state == guest_state)
	check(at_gate, "the next stage begins with the transferred copy")
	if not at_gate: return
	scout = int(unit(1).id)
	patrol = int(unit(2).id)
	var guard := enemy()
	var automatic: Dictionary = guest_game.forecast_attack(patrol, guard)
	var selected := spare if int(automatic.get("weapon_copy_id", 0)) == backup else backup
	var sibling := backup if selected == spare else spare
	var selected_uses := uses_left(selected)
	var sibling_uses := uses_left(sibling)
	var predicted: Dictionary = guest_game.forecast_attack(patrol, guard, knife, selected)
	check(int(automatic.get("weapon_copy_id", 0)) == sibling and predicted.get("weapon_uses", -1) == selected_uses and predicted == host_game.forecast_attack(patrol, guard, knife, selected), "package-free forecast differentiates the selected and automatic knives")
	check(not guest_game.query_tiles("attack", patrol, knife, selected).is_empty() and guest_game.query_tiles("attack", patrol, knife, worn).is_empty(), "copy-specific queries grant no reach for foreign copies")
	var before: PackedByteArray = host_game.native.campaign_checkpoint_bytes()
	var refused := command(guest_game, "attack", patrol, guard, knife, 0, worn)
	check(await until(func(): return refuse(refused)), "host refuses the guest's same-definition copy owned by the host player")
	var stale := request
	request += 1
	guest_net.send_message({"type": "intent", "kind": "attack", "unit": patrol, "target": guard,
		"content": knife, "weapon_copy_id": selected, "request": stale, "generation": guest_game._state_generation - 1})
	check(await until(func(): return refuse(stale)), "host refuses an otherwise legal exact-copy strike from a stale generation")
	check(host_game.native.campaign_checkpoint_bytes() == before, "refused foreign copy cannot change the native save")
	command(host_game, "drop_carried", scout, 0, knife, 0, worn)
	check(await until(func(): return host_state.ground_items.size() == 1 and host_state == guest_state), "host leaves an exhausted copy on the next board to hold collection open")
	var strike := command(guest_game, "attack", patrol, guard, knife, 0, selected)
	var accepted := await until(func(): return guest_events.any(func(event):
		return event.get("type") == "snapshot" and int(event.get("request_id", 0)) == strike
	))
	check(accepted and host_state.get("collecting_loot", false) and uses_left(selected) == selected_uses - 1 and uses_left(sibling) == sibling_uses, "the accepted strike wears only the explicitly selected copy")
	if not accepted: return
	var checkpoint: PackedByteArray = host_game.native.campaign_checkpoint_bytes()
	guest_state.clear()
	check(guest_net.join("127.0.0.1", port), "guest reconnects after the accepted strike")
	check(await until(func(): return guest_net.connected and host_net.connected and not guest_state.is_empty() and guest_state == host_state), "returning guest gets current state and copy condition")
	check(host_game.native.campaign_checkpoint_bytes() == checkpoint and uses_left(selected) == selected_uses - 1 and uses_left(sibling) == sibling_uses, "reconnect preserves both wear counts and checkpoint bytes")
	host_game.stop()
	guest_game.stop()
	host_game = null
	guest_game = null
	host_state = {}
	guest_state = {}
	check(host_net.host(bytes, KEY, "Worn Blade", "", port, port + 1) and guest_net.join("127.0.0.1", port), "a fresh host and the same guest reopen the room")
	var connected_again := await until(func(): return host_net.connected and guest_net.connected)
	check(connected_again, "fresh ENet host recognizes the returning seat")
	if not connected_again: return
	host_game = campaign.new(host_net)
	guest_game = campaign.new(guest_net)
	check(host_game.start_package(bytes, KEY, 2, saves, "en") and guest_game.start_package(PackedByteArray(), KEY, 2, "", "en"), "fresh native session opens the existing campaign")
	check(await until(func(): return host_state.get("collecting_loot", false) and host_state == guest_state), "fresh native host replays the same collection state")
	check(host_game.native.campaign_checkpoint_bytes() == checkpoint and uses_left(selected) == selected_uses - 1 and uses_left(sibling) == sibling_uses, "cold native replay preserves both wear counts and checkpoint bytes")

func run() -> void:
	var source_path: String = get_script().resource_path.get_base_dir().path_join("../../../tests/fixtures/campaign_projects/worn_blade.json")
	var source := FileAccess.get_file_as_string(source_path)
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var built: Dictionary = compiler.compile_source_json(source)
	check(built.get("ok", false), "compile the authored weapon copy fixture: " + str(built.get("diagnostics", [])))
	if built.get("ok", false): await play(built.package)
	if host_game != null: host_game.stop()
	if guest_game != null: guest_game.stop()
	if is_instance_valid(host_net): host_net.queue_free()
	if is_instance_valid(guest_net): guest_net.queue_free()
	await process_frame
	print("WORN_BLADE_LAN_", "PASS" if failures == 0 else "FAIL", " checks=", checks)
	root.get_node("PCAudio").request_quit(int(failures != 0))

# SPDX-License-Identifier: MIT
extends "personal_inventory_lan_test.gd"

var host_merchant := {}
var guest_merchant := {}

func pump() -> void:
	if host_game != null:
		for event: Dictionary in host_game.poll():
			match event.get("type"):
				"snapshot", "battle_begins": host_state = event.snapshot
				"battle_merchant": host_merchant = event
				"management": host_game.submit_management("proceed")
	if guest_game != null:
		for event: Dictionary in guest_game.poll():
			guest_events.append(event)
			match event.get("type"):
				"snapshot", "battle_begins": guest_state = event.snapshot
				"battle_merchant": guest_merchant = event

func market_matches(gold: int, stock: int) -> bool:
	return (not host_game.is_restoring() and host_state == guest_state and host_state.get("native_battle_journal", false)
		and host_merchant.get("gold") == gold and guest_merchant.get("gold") == gold
		and host_merchant.get("remaining") == stock and guest_merchant.get("remaining") == stock)

func refused(request_id: int) -> bool:
	return guest_events.any(func(event): return event.get("type") == "refused" and event.get("request_id") == request_id)

func run() -> void:
	var source: String = get_script().resource_path.get_base_dir().path_join("../../../tests/fixtures/campaign_projects/market_ford.json")
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var built: Dictionary = compiler.compile_source_json(FileAccess.get_file_as_string(source))
	check(built.get("ok", false), "the normal native compiler accepts the authored merchant campaign")
	if built.get("ok", false): await drive_ford(built.package)
	if host_game != null: host_game.stop()
	if guest_game != null: guest_game.stop()
	if host_net != null: host_net.queue_free()
	if guest_net != null: guest_net.queue_free()
	await process_frame
	print("MARKET_FORD_LAN_", "PASS" if failures == 0 else "FAIL", " checks=", checks)
	root.get_node("PCAudio").request_quit(int(failures != 0))

func drive_ford(bytes: PackedByteArray) -> void:
	var Transport = load("res://scripts/network/lan_session.gd")
	var Campaign = load("res://scripts/network/lan_campaign.gd")
	var base := "user://market-ford-lan-%d" % Time.get_ticks_usec()
	var save_root := ProjectSettings.globalize_path(base + "/saves")
	var port := 45500 + OS.get_process_id() % 500 * 2
	host_net = Transport.new(); guest_net = Transport.new()
	host_net.storage_root = base + "/host"; guest_net.storage_root = base + "/guest"
	root.add_child(host_net); root.add_child(guest_net)
	check(host_net.host(bytes, "market_ford", "Market Ford", "", port, port + 1), "host opens a real ENet listener")
	check(guest_net.join("127.0.0.1", port), "guest joins the authored campaign")
	check(await until(func(): return host_net.connected and guest_net.connected), "both peers authenticate")
	host_game = Campaign.new(host_net); guest_game = Campaign.new(guest_net)
	check(host_game.start_package(bytes, "market_ford", 2, save_root, "en"), "native host starts the persistent campaign")
	check(guest_game.start_package(bytes, "market_ford", 2, "", "en"), "guest attaches to native state")
	var opening := await until(func(): return not host_state.is_empty() and host_state == guest_state)
	check(opening, "both peers reach the toll battle")
	if not opening: return
	var enemy := 0
	for value: Dictionary in host_state.units:
		if value.side == "second": enemy = int(value.id)
	send(host_game, "attack", int(unit(1).id), enemy)
	var arrived := await until(func(): return market_matches(10, 1))
	check(arrived, "real victory opens the shared merchant with the same wallet and stock")
	if not arrived: return
	var before := host_state.duplicate(true)
	var offer := int(host_merchant.offer)
	var tonic_id := int(host_merchant.item)
	var first := int(unit(1).id)
	var second := int(unit(2).id)
	check(host_game.save_checkpoint(1), "a numbered LAN save works before either hero acts")
	var first_record: Dictionary = host_game.checkpoints.read(1)
	check(host_game.native.is_battle_checkpoint(first_record.get("base", PackedByteArray())) and first_record.get("commands", [0]).is_empty(),
		"the numbered envelope stores only the native opening journal")
	send(host_game, "move", first, 0, 1, 1)
	send(guest_game, "move", second, 0, 3, 1)
	check(await until(func(): return market_matches(10, 1) and unit(1).x == 1 and unit(2).x == 3), "both players approach through accepted native moves")
	var moved := host_state.duplicate(true)
	guest_net.send_message({"type": "intent", "kind": "buy_battle_offer", "unit": first, "content": offer,
		"request": request, "generation": guest_game._state_generation, "player": 1})
	var wrong_request := request
	request += 1
	check(await until(func(): return refused(wrong_request)), "host rejects a forged purchase for the other seat")
	check(host_state == moved and market_matches(10, 1), "forged purchase leaves both armies and the wallet intact")

	var moved_bytes: PackedByteArray = host_game.native.campaign_checkpoint_bytes()
	var offline := save_root + "-offline"
	var moved_offline := DirAccess.rename_absolute(save_root, offline) == OK
	check(moved_offline, "take only the disposable save directory offline")
	if moved_offline:
		var failed_request := request
		request += 1
		guest_game.submit_battle_purchase(second, offer, 2, failed_request)
		var refusal_arrived := await until(func(): return refused(failed_request))
		check(DirAccess.rename_absolute(offline, save_root) == OK, "restore the save directory after the forced refusal")
		check(refusal_arrived and host_game._pending_journal.is_empty() and host_state == moved and market_matches(10, 1),
			"a failed guest write acknowledges the refusal with neither seat changed")
		check(host_game.native.campaign_checkpoint_bytes() == moved_bytes, "failed purchase leaves the native journal byte-identical")

	var paid_request := request
	guest_game.submit_battle_purchase(second, offer, 2, paid_request)
	request += 1
	check(await until(func(): return market_matches(4, 0) and owned(2, tonic_id) == 1 and unit(2).has_acted),
		"guest buys exactly one tonic and spends a point through native ENet authority")
	check(owned(1, tonic_id) == 0 and not host_game.checkpoints.exists(0) and host_game._journal.is_empty(),
		"merchant battle keeps one durable command journal")
	var paid := host_state.duplicate(true)
	var paid_bytes: PackedByteArray = host_game.native.campaign_checkpoint_bytes()
	guest_net.send_message({"type": "intent", "kind": "buy_battle_offer", "unit": second, "content": offer,
		"request": paid_request, "generation": guest_game._state_generation})
	for frame in 8:
		pump()
		await process_frame
	check(market_matches(4, 0) and host_state == paid and host_game.native.campaign_checkpoint_bytes() == paid_bytes,
		"reusing the guest request ID changes neither seat nor the durable receipt")
	check(host_game.save_checkpoint(2), "host saves the exact post-purchase native board")

	host_net.peer.disconnect_peer(host_net.remote_peer)
	host_game.stop(); host_game = null
	host_state = {}; guest_state = {}; host_merchant = {}; guest_merchant = {}
	check(await until(func(): return not guest_net.connected), "guest stays open across native host restart")
	check(host_net.host(bytes, "market_ford", "Market Ford", "", port, port + 1), "host reopens the same campaign listener")
	check(await until(func(): return host_net.connected and guest_net.connected), "guest reclaims its seat without restarting")
	host_game = Campaign.new(host_net)
	check(host_game.start_package(bytes, "market_ford", 2, save_root, "en"), "host resumes the native campaign journal")
	check(await until(func(): return market_matches(4, 0) and host_state == paid), "native restart bootstraps both players to the exact purchased board")
	check(host_game.native.started_from_battle_checkpoint() and host_game.native.campaign_checkpoint_bytes() == paid_bytes,
		"host startup kept the journal at its original bytes")
	check(host_game._visited.has(Vector2i(0, 1)) and host_game._visited.has(Vector2i(4, 1)),
		"native replay gives reconnecting peers the original explored path")

	check(host_game.load_checkpoint(1), "host explicitly reloads the numbered opening")
	check(await until(func(): return market_matches(10, 1) and host_state == before and owned(2, tonic_id) == 0),
		"numbered opening restores original stock and packs in both peers")
	check(host_game.load_checkpoint(2), "host explicitly reloads the later numbered purchase")
	check(await until(func(): return market_matches(4, 0) and host_state == paid and owned(2, tonic_id) == 1),
		"later numbered reload preserves the exact receipt and does not buy twice")
	check(host_game.checkpoints.read(1).get("base") == first_record.get("base"), "subsequent play and loading never overwrite an earlier numbered save")

	var round_before := int(host_state.round)
	send(host_game, "wait", first)
	check(await until(func(): return market_matches(4, 0) and host_state.round > round_before), "native journal continues through the opposing turn")
	send(guest_game, "move", second, 0, 4, 1)
	check(await until(func(): return unit(2).x == 4 and host_state == guest_state), "restored guest can continue fighting")
	for value: Dictionary in host_state.units:
		if value.side == "second": enemy = int(value.id)
	send(guest_game, "attack", second, enemy)
	check(await until(func(): return host_game._bootstrap.has("campaign_ended") and guest_game._bootstrap.has("campaign_ended")),
		"both peers finish the ordinary authored campaign from the restored battle")
	check(not host_game._bootstrap.has("battle_merchant") and not guest_game._bootstrap.has("battle_merchant") and
		not host_game.native.is_battle_checkpoint(host_game.native.campaign_checkpoint_bytes()) and not host_game.checkpoints.exists(0),
		"campaign settlement drops the native journal and clears merchant presentation on both peers")

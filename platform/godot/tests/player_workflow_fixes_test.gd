# SPDX-License-Identifier: MIT
# Targeted regression suite for the Godot player workflow improvements across
# Home Menu, Catalog/Local Campaigns, LAN Lobby, Render Quality Selector,
# Shop/Pack, Company Prep, Battle History, Board Outcomes, Visual Visibility,
# Frame Timing, Combat Cinematics, Conversation Backdrops, and Main Player.
extends SceneTree

const BattleHistory = preload("res://scripts/battle_history.gd")
const BoardOutcomes = preload("res://scripts/board_outcomes.gd")
const CombatPresentationPlan = preload("res://scripts/combat_presentation_plan.gd")
const ConversationBackdrop = preload("res://scripts/conversation_backdrop.gd")
const FrameTiming = preload("res://scripts/frame_timing.gd")
const LocalCampaigns = preload("res://scripts/creator/local_campaigns.gd")
const VisualVisibility = preload("res://scripts/visual_visibility.gd")

var failures := 0
var checks := 0


func _init() -> void:
	call_deferred("_run")


func _expect(label: String, actual: Variant, expected: Variant) -> void:
	checks += 1
	if actual != expected:
		failures += 1
		push_error("PLAYER_FIXES_FAIL %s: expected=%s actual=%s" % [label, str(expected), str(actual)])


func _expect_true(label: String, condition: bool) -> void:
	_expect(label, condition, true)


func _settle(frames := 2) -> void:
	for _i in frames:
		await process_frame


func _run() -> void:
	var CampaignCatalog: Script = load("res://scripts/campaign_catalog.gd")
	var CampaignManager: Script = load("res://scripts/campaign_manager.gd")
	var CombatCinematic: Script = load("res://scripts/combat_cinematic.gd")
	var LanLobby: Script = load("res://scripts/network/lan_lobby.gd")
	var PlayerPack: Script = load("res://scripts/player_pack.gd")
	var PlayerShopPane: Script = load("res://scripts/player_shop_pane.gd")
	var RenderQualitySelector: Script = load("res://scripts/render_quality_selector.gd")
	var loc := root.get_node("Localization")
	loc.select_language("en", false)

	# 1. LAN Lobby opens cleanly on desktop without mobile_creator_layout.gd,
	# exposes Cancel Join & Host note, and sits above Home chrome.
	var lobby: Node = LanLobby.new()
	root.add_child(lobby)
	lobby.configure(root.get_node("LANSession"), func(): pass)
	await _settle()
	_expect_true("lan_lobby builds host note label", lobby.host_note != null)
	_expect_true("lan_lobby builds cancel join button", lobby.cancel_join_button != null)
	_expect_true("lan_lobby sits above home chrome (z_index >= 20)", lobby.z_index >= 20)
	lobby.queue_free()
	await _settle()

	# 2. RenderQualitySelector refreshes live when Localization.language_changed fires.
	var rqs: OptionButton = RenderQualitySelector.new()
	root.add_child(rqs)
	await _settle()
	var en_item := rqs.get_item_text(0)
	loc.select_language("es", false)
	await _settle()
	var es_item := rqs.get_item_text(0)
	_expect_true("RenderQualitySelector refreshes on live language switch", en_item != es_item and not es_item.is_empty())
	loc.select_language("en", false)
	rqs.queue_free()
	await _settle()

	# 3. CampaignCatalog remove_source / is_busy / uninstall & LocalCampaigns remove_entry.
	var catalog: Node = CampaignCatalog.new()
	catalog.storage_root = "user://player-fixes-catalog-%d" % Time.get_ticks_usec()
	root.add_child(catalog)
	await _settle()
	_expect("CampaignCatalog.is_busy() defaults false", catalog.is_busy(), false)
	var test_url := "https://example.invalid/grandleon-catalog.json"
	var added: Dictionary = catalog.add_source(test_url)
	_expect_true("CampaignCatalog.add_source succeeds", bool(added.get("ok", false)))
	var removed: Dictionary = catalog.remove_source(test_url)
	_expect_true("CampaignCatalog.remove_source succeeds", bool(removed.get("ok", false)))
	var removed_again: Dictionary = catalog.remove_source(test_url)
	_expect("CampaignCatalog.remove_source rejects already-removed URL", bool(removed_again.get("ok", false)), false)
	var uninstall_missing: Dictionary = catalog.uninstall({"source_key": "none", "id": "missing"})
	_expect("CampaignCatalog.uninstall reports not_installed for absent entry", str(uninstall_missing.get("error", "")), "not_installed")
	catalog.queue_free()
	await _settle()

	var local_campaigns := LocalCampaigns.new()
	_expect_true("LocalCampaigns has remove_entry", local_campaigns.has_method("remove_entry"))
	var local_remove: Dictionary = local_campaigns.remove_entry("nonexistent")
	_expect("LocalCampaigns.remove_entry returns dict with ok=true/false safely", local_remove.has("ok"), true)

	# 4. BattleHistory safety before attach() + expanded capacity & defeat/concealed records.
	var history := BattleHistory.new()
	history.clear()
	history.refresh()
	_expect("BattleHistory CAPACITY expanded to 40", BattleHistory.CAPACITY, 40)
	_expect("BattleHistory ROWS_PER_PAGE expanded to 6", BattleHistory.ROWS_PER_PAGE, 6)
	var units_map := {
		1: {"id": 1, "name": "Rowan", "x": 1, "y": 1},
		2: {"id": 2, "name": "Raider", "x": 2, "y": 1},
	}
	history.record(
		[
			{"kind": "unit_damaged", "unit_id": 1, "related_unit_id": 0, "amount": 4, "hp_lost": 4},
			{"kind": "unit_defeated", "unit_id": 2, "related_unit_id": 1},
		],
		func(id: int) -> Dictionary: return units_map.get(id, {}),
		func(_cell: Vector2i) -> bool: return true,
		3
	)
	_expect("BattleHistory records concealed strike and unit_defeated", history._entries.size(), 2)
	_expect("BattleHistory preserves round number", int(history._entries[0].get("round", 0)), 3)
	_expect("BattleHistory marks concealed attacker", str(history._entries[0].get("source", "")), "???")
	_expect("BattleHistory records defeat kind", str(history._entries[1].get("kind", "")), "unit_defeated")

	# 5. BoardOutcomes shows "0" on 0-damage hit and "DEFEATED" on defeat.
	var outcomes := BoardOutcomes.new()
	var loc_translate := func(k: String) -> String: return loc.text(k)
	var zero_hit: Dictionary = outcomes._outcome({"kind": "unit_damaged", "unit_id": 2, "amount": 0, "hp_lost": 0}, loc_translate)
	_expect("BoardOutcomes shows '0' for 0-damage hit", str(zero_hit.get("text", "")), "0")
	var defeat_out: Dictionary = outcomes._outcome({"kind": "unit_defeated", "unit_id": 2}, loc_translate)
	_expect("BoardOutcomes shows DEFEATED for unit_defeated", str(defeat_out.get("text", "")), "DEFEATED")
	outcomes.free()

	# 6. VisualVisibility unconditionally rejects out-of-bounds cells.
	var vis := VisualVisibility.new()
	vis.configure({}, [], 4, 4)
	_expect("VisualVisibility rejects negative x", vis.cell_is_visible(Vector2i(-1, 0)), false)
	_expect("VisualVisibility rejects negative y", vis.cell_is_visible(Vector2i(0, -1)), false)
	_expect("VisualVisibility rejects x >= width", vis.cell_is_visible(Vector2i(4, 0)), false)
	_expect("VisualVisibility rejects y >= height", vis.cell_is_visible(Vector2i(0, 4)), false)
	_expect("VisualVisibility accepts in-bounds cell", vis.cell_is_visible(Vector2i(2, 2)), true)

	# 7. FrameTiming ring-buffer stays accurate past compaction threshold.
	var timing := FrameTiming.new()
	for _i in 300:
		timing.sample(1.0 / 60.0)
	var metrics: Dictionary = timing.metrics()
	_expect_true("FrameTiming ready after 300 samples", bool(metrics.get("ready", false)))
	_expect("FrameTiming computes 60 FPS after compaction", roundi(float(metrics.get("fps", 0.0))), 60)

	# 8. CombatPresentationPlan routes self-damage to passthrough.
	var snap := {
		"width": 4,
		"height": 4,
		"units": [
			{"id": 1, "name": "Rowan", "side": "first", "x": 1, "y": 1, "hp": 10, "max_hp": 10, "on_board": true},
			{"id": 2, "name": "Raider", "side": "second", "x": 2, "y": 1, "hp": 10, "max_hp": 10, "on_board": true},
		],
	}
	var self_plan: Dictionary = CombatPresentationPlan.build(
		snap, snap,
		[{"kind": "unit_damaged", "unit_id": 1, "related_unit_id": 1, "amount": 2, "hp_lost": 2}],
		"item", 0
	)
	_expect("Self-damage produces no combat beats", self_plan.get("beats", []).size(), 0)
	_expect("Self-damage returns empty/no-closeup plan", self_plan.is_empty() or self_plan.get("passthrough_events", []).size() == 1, true)

	# 9. CombatCinematic: PHASE_EXITING preserves valid stage_render_state and fast-forward persists.
	var cine: Node = CombatCinematic.new()
	root.add_child(cine)
	await _settle()
	var beat_plan: Dictionary = CombatPresentationPlan.build(
		snap, snap,
		[{"kind": "unit_damaged", "unit_id": 2, "related_unit_id": 1, "amount": 3, "hp_lost": 3}],
		"attack", 0
	)
	var dummy_terrain: Array = []
	for _i in 16:
		dummy_terrain.append(0)
	cine.enqueue(beat_plan, dummy_terrain, 0)
	cine.enqueue(beat_plan, dummy_terrain, 0)
	cine.set_fast_forward(true)
	cine._beat_index = 1
	cine._begin_exit()
	_expect("CombatCinematic PHASE_EXITING clamps _beat_index", cine._beat_index, 0)
	_expect_true("CombatCinematic PHASE_EXITING keeps valid stage_render_state", not cine.stage_render_state().is_empty())
	cine._complete_exchange()
	_expect_true("CombatCinematic preserves fast-forward across queued exchanges", cine.is_fast_forwarding())
	cine.clear()
	cine.queue_free()
	await _settle()

	# 10. ConversationBackdrop handles partial lighting dictionary without error.
	var backdrop := ConversationBackdrop.new()
	root.add_child(backdrop)
	await _settle()
	var partial_ok := backdrop.present({
		"mode": "plate",
		"pack_id": "partial_test",
		"variant": 0,
		"lighting": {"tint": "#ddeeff"},
		"layer_paths": ["res://art/combat_backdrops/medieval_village/panorama_1.png"],
	})
	_expect_true("ConversationBackdrop accepts partial lighting dict", partial_ok)
	backdrop.queue_free()
	await _settle()

	# 11. PlayerPack never defaults focus to dropping an equipped weapon, and #N only numbers duplicates.
	var pack: Node = PlayerPack.new()
	root.add_child(pack)
	await _settle()
	var equipped_unit := {
		"id": 1,
		"name": "Rowan",
		"on_board": true,
		"x": 1,
		"y": 1,
		"hp": 5,
		"max_hp": 10,
		"pack_capacity": 4,
		"pack_entries": [
			{"id": 10, "category": "weapon", "content_id": 10, "name": "Iron Spear", "count": 1, "equipped": true, "weapon_copy_id": 1, "uses": 10, "max_uses": 10},
			{"id": 20, "category": "item", "content_id": 20, "name": "Herb", "usable": true, "count": 2, "uses": 2, "max_uses": 2},
		],
	}
	pack.present(equipped_unit, [], 0, false)
	await _settle()
	var focus_owner := root.get_viewport().gui_get_focus_owner()
	_expect_true("PlayerPack initial focus exists", focus_owner != null)
	if focus_owner != null:
		var focus_meta: Dictionary = focus_owner.get_meta("pack_action", {})
		_expect_true("PlayerPack initial focus is NOT Drop equipped weapon", not str(focus_owner.text).begins_with("Drop") and str(focus_meta.get("kind", "")) != "drop_carried")
	_expect("PlayerPack.weapon_label omits #N when number == 0", not PlayerPack.weapon_label({"name": "Iron Spear", "uses": 5, "max_uses": 10}, 0).contains("#"), true)
	_expect("PlayerPack.weapon_label includes #2 for duplicate", PlayerPack.weapon_label({"name": "Iron Spear", "uses": 5, "max_uses": 10}, 2).contains("#2"), true)
	pack.queue_free()
	await _settle()

	# 12. PlayerShopPane persists refusal feedback across _rebuild() & styles disabled cursor row.
	var pane: Node = PlayerShopPane.new()
	root.add_child(pane)
	await _settle()
	var shop_payload := {
		"local_players": 1,
		"node_id": 1,
		"gold": 5,
		"roster": [{"member_id": 1, "name": "Rowan", "availability": "available", "local_player": 1, "fielded": true, "carried": [], "carry_capacity": 4, "states_carry_capacity": true}],
		"shop_offers": [{"offer_id": 101, "name": "Steel Lance", "category": "weapon", "price": 50, "limited": true, "remaining": 1, "uses": 12}],
	}
	pane.present(shop_payload)
	await _settle()
	pane.submission_refused()
	var refusal_text: String = pane.feedback.text
	_expect_true("PlayerShopPane sets refusal feedback", not refusal_text.is_empty())
	pane.present(shop_payload)
	await _settle()
	_expect("PlayerShopPane preserves refusal feedback across rebuild", pane.feedback.text, refusal_text)
	pane.move_choice(Vector2i.DOWN)
	_expect_true("PlayerShopPane styles focused disabled offer row", pane.buttons.size() == 1 and pane.buttons[0].has_theme_stylebox_override("disabled"))
	pane.queue_free()
	await _settle()

	# 13. CampaignManager preserves _actions_open on same-node updates & isolates Name Entry focus.
	var manager: Node = CampaignManager.new()
	root.add_child(manager)
	await _settle()
	var company_state := {
		"node_index": 1,
		"stage_name": "Bell Orchard",
		"player_count": 1,
		"roster": [{"id": 1, "name": "Rowan", "default_name": "Rowan", "player_nameable": true, "unit_type_name": "Guard", "active": true, "alive": true, "can_bench": false, "can_field": false, "player": 1, "inventory": []}],
		"store": [],
		"can_proceed": true,
		"rename_eligible": [],
	}
	manager.present(company_state)
	await _settle()
	manager._actions_open = true
	manager.present(company_state)
	await _settle()
	_expect("CampaignManager preserves _actions_open on same-node refresh", manager._actions_open, true)
	manager._open_name_entry()
	await _settle()
	_expect("CampaignManager disables background focus during Name Entry", manager._normal_panel.focus_behavior_recursive, Control.FOCUS_BEHAVIOR_DISABLED)
	manager._close_name_entry()
	await _settle()
	_expect("CampaignManager restores background focus after Name Entry", manager._normal_panel.focus_behavior_recursive, Control.FOCUS_BEHAVIOR_INHERITED)
	manager.queue_free()
	await _settle()

	# 14. Main player: default battle_history, _ensure_keyboard_seat safety/1P fallback,
	# HSlider confirm safety in Settings, and non-destructive interface language matching.
	var player: Node = load("res://main.tscn").instantiate()
	player.campaign_progress_enabled = false
	root.add_child(player)
	await _settle(4)
	_expect_true("Main initializes battle_history by default", player.battle_history != null)
	player.seats = []
	player.keyboard_seat = -1
	_expect("Main._ensure_keyboard_seat safely returns -1 when seats is empty", player._ensure_keyboard_seat(), -1)
	player.player_count = 1
	player.seats = [{"active": true, "device": 42, "cursor": Vector2i.ZERO}]
	player.device_to_seat = {42: 0}
	player.keyboard_seat = -1
	_expect("Main._ensure_keyboard_seat falls back to seat 0 in 1P when gamepad occupies seat 0", player._ensure_keyboard_seat(), 0)
	player._open_session_menu(true)
	player._show_session_menu_page("settings")
	await _settle()
	if player.session_menu_music != null:
		player.session_menu_music.grab_focus()
		await _settle()
		player._activate_session_menu_focus()
		_expect("Confirm on Settings HSlider does not exit Settings", player.session_menu_page, "settings")
	loc.select_language("es", true)
	player._select_matching_interface_language("en")
	var persisted_raw := FileAccess.get_file_as_string("user://grandleon/language.json")
	_expect_true("Non-persistent game language match does not overwrite language.json", persisted_raw.contains("\"es\""))
	loc.select_language("en", true)
	player.queue_free()
	await _settle(2)

	print("PLAYER_WORKFLOW_FIXES_%s checks=%d failures=%d" % ["PASS" if failures == 0 else "FAIL", checks, failures])
	root.get_node("PCAudio").request_quit(0 if failures == 0 else 1)

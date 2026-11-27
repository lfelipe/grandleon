# SPDX-License-Identifier: MIT
extends SceneTree

var failures := 0

class FakeBoard:
	extends Node
	var snapshot: Dictionary
	var highlight_tiles := [[], []]
	var displayed_forecast: Dictionary = {}
	var covered: Array[Vector2i] = []
	var click_lookups := 0
	func cell_at(_position: Vector2) -> Vector2i:
		click_lookups += 1
		return Vector2i(1, 2)
	func cell_is_visible(cell: Vector2i) -> bool:
		return cell not in covered
	func set_selected(_seat: int, _unit: int, _mode: String) -> void:
		pass
	func set_seats(_seats: Array) -> void:
		pass
	func set_highlights(seat: int, tiles: Array, _style := "") -> void:
		highlight_tiles[seat] = tiles
	func set_attack_forecast(health_after: Dictionary) -> void:
		displayed_forecast = health_after
	func screen_position_for_cell(cell: Vector2i) -> Vector2:
		return Vector2(500, 250) + Vector2(cell) * 60.0
	func unit_at(cell: Vector2i) -> Dictionary:
		for unit: Dictionary in snapshot.units:
			if unit.on_board and Vector2i(int(unit.x), int(unit.y)) == cell:
				return unit
		return {}

func _init() -> void:
	call_deferred("_run")

func _run() -> void:
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var session = ClassDB.instantiate("GrandleonSession")
	var source: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://content/templates/starter_campaign.json"))
	var campaign: Dictionary = source.campaigns[0]
	campaign.erase("inventoryMode")
	campaign.flow.entryNodeId = "first_battle"
	campaign.flow.nodes[1].placements[2].x = 2
	campaign.flow.nodes[1].placements[1].erase("player")
	campaign.flow.nodes[1].placements[1].y = 0
	source.weapons[1].maximumRange = 1
	source.weapons[2].accuracy = 100
	source.classes[0].actsAfterAttacking = true
	source.abilities = [
		{"id": "spark", "name": "Spark", "kind": "damage", "damageType": "magical",
			"areaShape": "single", "power": 2, "minimumRange": 1, "maximumRange": 2},
		{"id": "mend", "name": "Mend", "kind": "restore", "damageType": "physical",
			"areaShape": "single", "power": 8, "minimumRange": 1, "maximumRange": 1},
	]
	source.unitTypes[1].abilityIds = ["spark", "mend"]
	source.itemTypes = [{"id": "tonic", "name": "Tonic"}]
	source.items = [{"id": "field_tonic", "name": "Field Tonic", "itemTypeId": "tonic", "stackLimit": 5, "kind": "restore", "power": 1}]
	source.unitTypes[0].startingItemIds = ["field_tonic"]
	for role: Dictionary in source.unitTypes: role.erase("carryCapacity")
	var compiled: Dictionary = compiler.compile_source_json(JSON.stringify(_integer_numbers(source)))
	_expect("fixture compiles", bool(compiled.get("ok", false)))
	if not bool(compiled.get("ok", false)):
		push_error(str(compiled))
		quit(1)
		return
	_expect("session starts", session.start_package(compiled.package, "first_adventure", 1, "", "en"))
	var snapshot: Dictionary = {}
	var definitions: Dictionary = {}
	for _frame in 600:
		await process_frame
		for event: Dictionary in session.poll():
			if event.type == "management":
				session.submit_management("proceed")
			elif event.type == "battle_begins":
				snapshot = event.snapshot
			elif event.type == "definitions":
				definitions = event
		if not snapshot.is_empty():
			break
	_expect("battle begins", not snapshot.is_empty())
	if snapshot.is_empty():
		session.stop()
		quit(1)
		return
	var actor: Dictionary = {}
	var target: Dictionary = {}
	var distant: Dictionary = {}
	var out_of_reach_actor: Dictionary = {}
	for unit: Dictionary in snapshot.units:
		if int(unit.x) == 1 and int(unit.y) == 1:
			actor = unit
		elif int(unit.x) == 2 and int(unit.y) == 1:
			target = unit
		elif unit.side == "second":
			distant = unit
		elif unit.side == "first":
			out_of_reach_actor = unit
	var forecast: Dictionary = session.forecast_attack(int(actor.id), int(target.id))
	_expect("near enemy is legal", bool(forecast.available))
	_expect("distant enemy is refused", not bool(session.forecast_attack(int(actor.id), int(distant.id)).available))
	_expect("friendly target is refused", not bool(session.forecast_attack(int(actor.id), int(actor.id)).available))
	var fixture_path: String = get_script().resource_path.get_base_dir().path_join("attack_targeting_player.gd")
	var player = load(fixture_path).new()
	root.add_child(player)
	player.session = session
	player.snapshot = snapshot
	player.definitions = definitions
	player.player_count = 1
	player.keyboard_seat = 0
	player.seats = [{"active": true, "cursor": Vector2i(int(actor.x), int(actor.y))}]
	var board = FakeBoard.new()
	board.snapshot = snapshot
	player.board = board
	player.add_child(board)
	player.unit_panel = PanelContainer.new()
	player.unit_panel.size = Vector2(350, 104)
	player.add_child(player.unit_panel)
	player.unit_name = Label.new()
	player.unit_panel.add_child(player.unit_name)
	player.unit_stats = RichTextLabel.new()
	player.unit_panel.add_child(player.unit_stats)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	root.size = Vector2i(1280, 720)
	var layer := CanvasLayer.new()
	player.add_child(layer)
	player._create_action_popups(layer)
	player._open_action_popup(0, int(out_of_reach_actor.id))
	var offered_modes: Array = []
	for option: Dictionary in player.action_popups[0].options:
		offered_modes.append(option.mode)
	_expect("Attack is absent without a legal enemy", "attack" not in offered_modes)
	await _click(Vector2(4, 4))
	_expect("clicking outside closes the action menu without a board command",
		not player.action_popups[0].get("open", false) and board.click_lookups == 0 and player.pending_requests.is_empty())
	var target_cell := Vector2i(int(target.x), int(target.y))
	board.covered.append(target_cell)
	player._open_action_popup(0, int(actor.id))
	_expect("the hidden enemy does not make Attack available",
		player.action_popups[0].options.all(func(option: Dictionary) -> bool: return option.mode != "attack"))
	player._close_action_popup(0)
	board.covered.clear()
	player.selected_units[0] = int(actor.id)
	player._cycle_mode(0, 1)
	_expect("action cycling also focuses legal enemy", Vector2i(player.seats[0].cursor) == Vector2i(int(target.x), int(target.y)))
	player.action_modes[0] = "move"
	player.seats[0].cursor = Vector2i(int(actor.x), int(actor.y))
	player._open_action_popup(0, int(actor.id))
	_expect("Attack is first legal action", player.action_popups[0].options[0].mode == "attack")
	await process_frame
	await process_frame
	var choices: RichTextLabel = player.action_popup_lists[0]
	await _click(choices.get_global_rect().position + Vector2(24, 10))
	_expect("clicking Attack activates the menu and never queries the board",
		player.action_modes[0] == "attack" and board.click_lookups == 0)
	_expect("Attack focuses legal enemy", Vector2i(player.seats[0].cursor) == Vector2i(int(target.x), int(target.y)))
	_expect("target name accompanies forecast", player.unit_name.text == target.name)
	_expect("HP forecast is visible", player.unit_stats.text.contains("%d → %d" % [int(target.health), int(forecast.target_health_after)]))
	_expect("counter forecast is visible", player.unit_stats.text.contains("%d → %d" % [int(actor.health), int(forecast.attacker_health_after)]))
	_expect("the board receives the forecast for both combatants",
		board.displayed_forecast.get(int(target.id), -1) == int(forecast.target_health_after) and
		board.displayed_forecast.get(int(actor.id), -1) == int(forecast.attacker_health_after))
	_expect("querying forecast preserves battle state", session.forecast_attack(int(actor.id), int(target.id)) == forecast)
	player._move_cursor(0, Vector2i.RIGHT)
	_expect("leaving the target clears the provisional board health", board.displayed_forecast.is_empty())
	player._accept_at(0)
	_expect("confirming an empty tile while aiming never submits a move", player.pending_requests.is_empty())
	player._move_cursor(0, Vector2i.LEFT)
	board.covered.append(target_cell)
	player._accept_at(0)
	_expect("confirming a hidden target never submits an attack", player.pending_requests.is_empty())
	board.covered.clear()
	var request := int(player.next_request_id)
	player._accept_at(0)
	var settled := await _wait_for_snapshot(session, request)
	_expect("attack is accepted", not settled.is_empty())
	for unit: Dictionary in settled.get("units", []):
		if int(unit.id) == int(target.id):
			_expect("target HP matches real exchange", int(unit.health) == int(forecast.target_health_after))
		elif int(unit.id) == int(actor.id):
			_expect("counter HP matches real exchange", int(unit.health) == int(forecast.attacker_health_after))
	if not settled.is_empty():
		player.pending_requests.clear()
		player.snapshot = settled
		board.snapshot = settled
		player._open_action_popup(0, int(actor.id))
		var actions: Array = player.action_popups[0].get("options", [])
		var item_row := -1
		for index in actions.size():
			if actions[index].mode == "item" and str(actions[index].label).contains("Field Tonic"):
				item_row = index
		_expect("a legacy campaign shows the held tonic in the real action menu", item_row >= 0)
		if item_row >= 0:
			request = int(player.next_request_id)
			player._choose_desktop_action(item_row, 0)
			var after_item := await _wait_for_snapshot(session, request)
			_expect("using a legacy potion accepts the native item command", not after_item.is_empty())
			for unit: Dictionary in after_item.get("units", []):
				if int(unit.id) == int(actor.id):
					_expect("the potion consumes a charge and restores HP", int(unit.items[0].count) == 0 and int(unit.health) == int(forecast.attacker_health_after) + 1)
			if not after_item.is_empty():
				player.snapshot = after_item
				board.snapshot = after_item
			player.pending_requests.clear()
		player._open_action_popup(0, int(out_of_reach_actor.id))
		var rows: Array = player.action_popups[0].options
		var mend_row := -1
		var labels: Array[String] = []
		for index in rows.size():
			if rows[index].mode == "ability":
				labels.append(rows[index].label)
				if rows[index].label == "Mend":
					mend_row = index
		_expect("both abilities have their own authored labels", "Spark" in labels and "Mend" in labels)
		if mend_row < 0:
			session.stop()
			player.free()
			quit(1)
			return
		var mend_id := int(rows[mend_row].ability)
		player._close_action_popup(0)
		player._cycle_mode(0, 1)
		_expect("cycling reaches the first available ability", player._selected_action_text(0) == "Spark")
		player._cycle_mode(0, 1)
		_expect("cycling reaches the next ability of the same actor", player._selected_action_text(0) == "Mend")
		player._open_action_popup(0, int(out_of_reach_actor.id))
		player.action_popups[0].row = mend_row
		player._activate_action_popup(0)
		_expect("aiming uses only the chosen ability's range", board.highlight_tiles[0] ==
			session.query_tiles("ability", int(out_of_reach_actor.id), mend_id))
		player.seats[0].cursor = Vector2i(int(actor.x), int(actor.y))
		request = int(player.next_request_id)
		player._accept_at(0)
		_expect("choosing an ally as a healing target keeps the healer selected",
			player.selected_units[0] == int(out_of_reach_actor.id))
		var healed := await _wait_for_snapshot(session, request)
		_expect("the native session accepted the healing cast", not healed.is_empty())
		for unit: Dictionary in healed.get("units", []):
			if int(unit.id) == int(actor.id):
				_expect("healing restores the ally's real health", int(unit.health) > int(forecast.attacker_health_after))
	session.stop()
	player.free()
	if failures == 0:
		print("native attack forecast, target visibility and named ability selection passed")
	quit(1 if failures else 0)


func _click(position: Vector2) -> void:
	var motion := InputEventMouseMotion.new()
	motion.position = position
	motion.global_position = position
	Input.parse_input_event(motion)
	for pressed in [true, false]:
		var event := InputEventMouseButton.new()
		event.button_index = MOUSE_BUTTON_LEFT
		event.position = position
		event.global_position = position
		event.pressed = pressed
		Input.parse_input_event(event)
		Input.flush_buffered_events()
		await process_frame


func _wait_for_snapshot(session: Object, request: int) -> Dictionary:
	var settled: Dictionary = {}
	for _frame in 600:
		await process_frame
		for event: Dictionary in session.poll():
			if event.type == "snapshot" and int(event.get("request_id", 0)) == request:
				settled = event.snapshot
		if not settled.is_empty():
			break
	return settled

func _expect(label: String, value: bool) -> void:
	if not value:
		failures += 1
		push_error(label)

func _integer_numbers(value: Variant) -> Variant:
	if value is Dictionary:
		var result: Dictionary = {}
		for key: Variant in value:
			result[key] = _integer_numbers(value[key])
		return result
	if value is Array:
		var result: Array = []
		for item: Variant in value:
			result.append(_integer_numbers(item))
		return result
	return int(value) if value is float else value

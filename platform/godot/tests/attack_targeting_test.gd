# SPDX-License-Identifier: MIT
extends SceneTree

var failures := 0

class FakeBoard:
	extends Node
	var snapshot: Dictionary
	var highlight_tiles := [[], []]
	var displayed_forecast: Dictionary = {}
	var displayed_area: Array = []
	var displayed_route: Array[Vector2i] = []
	var covered: Array[Vector2i] = []
	var click_lookups := 0
	var pointer_cell := Vector2i(1, 2)
	var figure_cell := Vector2i(-1, -1)
	func cell_at(_position: Vector2) -> Vector2i:
		click_lookups += 1
		return pointer_cell
	func unit_cell_at(_position: Vector2) -> Vector2i:
		return figure_cell
	func cell_is_visible(cell: Vector2i) -> bool:
		return cell not in covered
	func outcome_cell_is_visible(cell: Vector2i) -> bool:
		return cell_is_visible(cell)
	func set_selected(_seat: int, _unit: int, _mode: String) -> void:
		pass
	func set_seats(_seats: Array) -> void:
		pass
	func set_highlights(seat: int, tiles: Array, _style := "") -> void:
		highlight_tiles[seat] = tiles
	func set_attack_forecast(health_after: Dictionary) -> void:
		displayed_forecast = health_after
	func set_ability_area(_seat: int, tiles: Array) -> void:
		displayed_area = tiles
	func set_movement_route(_seat: int, cells: Array[Vector2i]) -> void:
		displayed_route = cells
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
	source.weapons[2].power = 2
	source.classes[0].actsAfterAttacking = true
	source.abilities = [
		{"id": "spark", "name": "Spark", "kind": "damage", "damageType": "magical",
			"areaShape": "diamond", "radius": 1, "power": 2, "minimumRange": 1, "maximumRange": 2},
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
	_check_initial_unit_shortcuts(player, [actor, out_of_reach_actor], [target, distant])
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
	var route_destination := Vector2i(1, 2)
	board.pointer_cell = route_destination
	player._input(InputEventMouseMotion.new())
	_expect("hover previews the native walk without submitting it",
		board.displayed_route == [Vector2i(int(actor.x), int(actor.y)), route_destination]
		and player.pending_requests.is_empty())
	board.covered.append(route_destination)
	player._update_move_route(0)
	_expect("covered destinations conceal their route", board.displayed_route.is_empty())
	board.pointer_cell = Vector2i(2, 2)
	player._input(InputEventMouseMotion.new())
	_expect("a visible aim suppresses the route when an intermediate tile is covered",
		session.movement_route(int(actor.id), 2, 2) == [{"x": 1, "y": 2}, {"x": 2, "y": 2}]
		and board.displayed_route.is_empty())
	board.covered.clear()
	player._update_move_route(0)
	_expect("the preview shows the complete bend through visible cells",
		board.displayed_route == [Vector2i(1, 1), Vector2i(1, 2), Vector2i(2, 2)])
	board.pointer_cell = route_destination
	player._mobile_tap(Vector2.ZERO)
	_expect("the first touch previews movement before sending a command",
		board.displayed_route == [Vector2i(1, 1), route_destination] and player.pending_requests.is_empty())
	_expect("the touched route offers a confirm button with its terrain cost",
		player._mobile_context_actions().has("confirm") and player._route_cost_text(0) == "Steps 1 · Cost 1")
	player._cycle_mode(0, 1)
	_expect("action cycling also focuses legal enemy", Vector2i(player.seats[0].cursor) == Vector2i(int(target.x), int(target.y)))
	player.action_modes[0] = "move"
	player.seats[0].cursor = Vector2i(int(actor.x), int(actor.y))
	player._open_action_popup(0, int(actor.id))
	_expect("Attack is first legal action", player.action_popups[0].options[0].mode == "attack")
	await process_frame
	await process_frame
	var choices: RichTextLabel = player.action_popup_lists[0]
	var lookups_before_attack_click := int(board.click_lookups)
	await _click(choices.get_global_rect().position + Vector2(24, 10))
	_expect("clicking Attack activates the menu and never queries the board",
		player.action_modes[0] == "attack" and board.click_lookups == lookups_before_attack_click)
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
	board.figure_cell = target_cell
	_expect("figure picking recognizes an enemy projected over an adjacent cell",
		player._pointer_cell(Vector2.ZERO, 0) == target_cell)
	board.figure_cell = Vector2i(-1, -1)
	player._cycle_unit_or_target(0, -1)
	_expect("cycling during Attack focuses a legal target and retains the selected attacker",
		Vector2i(player.seats[0].cursor) == target_cell and player.action_modes[0] == "attack"
		and player.selected_units[0] == int(actor.id))
	player._move_cursor(0, Vector2i.RIGHT)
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
			var price: Dictionary = session.forecast_item(int(actor.id), int(actions[item_row].item))
			_expect("legacy tonic shows the authoritative recovery and remaining count",
				price.get("restored") == 1 and price.get("remaining") == 0 and str(actions[item_row].label).contains("→ %d" % int(price.health_after)))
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
		var spark_id := int(player.selected_abilities[0])
		var splash_centre := Vector2i(2, 0)
		board.pointer_cell = splash_centre
		player._input(InputEventMouseMotion.new())
		var splash: Dictionary = session.forecast_ability(int(out_of_reach_actor.id), spark_id, 2, 0)
		_expect("hovering an empty aim cell previews damage to its visible neighbour",
			board.unit_at(splash_centre).is_empty() and splash.has(int(target.id))
			and board.displayed_forecast.get(int(target.id), -1) == int(splash.get(int(target.id), {}).get("health_after", -2)))
		_expect("the forecast omits allies spared by a damaging cast", not splash.has(int(out_of_reach_actor.id)))
		_expect("the board shows the footprint around an empty aim cell", board.displayed_area.size() > 1)
		var exchange := {"beats": [{"actor": out_of_reach_actor, "target": target}]}
		_expect("a visible exchange allows a close-up", player._combat_plan_visible(exchange))
		board.covered.append(target_cell)
		_expect("a close-up cannot expose a covered recipient", not player._combat_plan_visible(exchange))
		player._refresh_selected_panel(0)
		_expect("an empty aim cell does not preview damage to an obscured neighbour", board.displayed_forecast.is_empty())
		_expect("the footprint omits hidden tiles", board.displayed_area.all(
			func(tile: Dictionary) -> bool: return Vector2i(tile.x, tile.y) != target_cell))
		board.covered.clear()
		board.covered.append(Vector2i(int(out_of_reach_actor.x), int(out_of_reach_actor.y)))
		_expect("a close-up cannot expose a covered attacker", not player._combat_plan_visible(exchange))
		board.covered.clear()
		player.seats[0].cursor = Vector2i(int(out_of_reach_actor.x), int(out_of_reach_actor.y))
		player._mobile_tap(Vector2.ZERO)
		_expect("the first touch on a new aim cell previews its effect before casting",
			player.pending_requests.is_empty() and board.displayed_forecast.has(int(target.id)))
		player._cycle_mode(0, 1)
		_expect("cycling reaches the next ability of the same actor", player._selected_action_text(0) == "Mend")
		player._open_action_popup(0, int(out_of_reach_actor.id))
		player.action_popups[0].row = mend_row
		player._activate_action_popup(0)
		_expect("aiming uses only the chosen ability's range", board.highlight_tiles[0] ==
			session.query_tiles("ability", int(out_of_reach_actor.id), mend_id))
		player.seats[0].cursor = Vector2i(int(actor.x), int(actor.y))
		player._refresh_selected_panel(0)
		var predicted_health := int(board.displayed_forecast.get(int(actor.id), -1))
		_expect("the board and HUD preview the ally's healing",
			predicted_health > int(forecast.attacker_health_after)
			and player.unit_name.text == actor.name and player.unit_stats.text.contains("→ %d" % predicted_health))
		request = int(player.next_request_id)
		player._accept_at(0)
		_expect("choosing an ally as a healing target keeps the healer selected",
			player.selected_units[0] == int(out_of_reach_actor.id))
		var healed := await _wait_for_snapshot(session, request)
		_expect("the native session accepted the healing cast", not healed.is_empty())
		for unit: Dictionary in healed.get("units", []):
			if int(unit.id) == int(actor.id):
				_expect("healing matches the ally's projected health", int(unit.health) == predicted_health)
	var board_3d = load("res://scripts/board_view_3d.gd").new()
	_expect("a living 1/50 HP unit has a visible health segment", board_3d._health_step(1.0 / 50.0) == 1)
	var healing: Image = board_3d._make_health_texture(1, 1, true, 8).get_image()
	_expect("healing paints a mint stripe beyond the current health", healing.get_pixel(16, 4).is_equal_approx(Color("94f5b3")))
	var small_damage: Image = board_3d._make_health_texture(1, 1, false, 1, -1).get_image()
	_expect("a small damage forecast leaves part of the living bar visible",
		small_damage.get_pixel(10, 2).is_equal_approx(Color("69d9ff"))
		and not small_damage.get_pixel(12, 2).is_equal_approx(Color("69d9ff")))
	var trails = board_3d._health_trails
	var fighter := {"id": 1, "on_board": true, "health": 12}
	trails.observe([fighter], 100)
	fighter.health = 6
	trails.observe([fighter], 200)
	_expect("board damage starts at previous HP", trails.shown(1, 200) == 12.0)
	_expect("board damage drains halfway", trails.shown(1, 440) == 9.0)
	fighter.health = 3
	trails.observe([fighter], 440)
	_expect("a follow-up hit continues the visible trail", trails.shown(1, 440) == 9.0)
	fighter.health = 4
	trails.observe([fighter], 500)
	_expect("healing settles the board trail immediately", trails.active.is_empty())
	var trail_texture: Image = board_3d._make_health_texture(4, 1, false, 4, 0, 10).get_image()
	_expect("settled damage has a solid trail beyond current HP", trail_texture.get_pixel(30, 4).is_equal_approx(Color("ffe2aa")))
	board_3d.set_ambient_motion_enabled(false)
	fighter.health = 2
	trails.observe([fighter], 510)
	_expect("reduced motion shows settled HP", trails.active.is_empty())
	board_3d.free()
	session.stop()
	player.free()
	if failures == 0:
		print("native attack forecast, target visibility and named ability selection passed")
	root.get_node("PCAudio").request_quit(1 if failures else 0)


func _check_initial_unit_shortcuts(player, allies: Array, enemies: Array) -> void:
	var snapshot: Dictionary = player.snapshot
	var third: Dictionary = allies[0].duplicate(true)
	third.id = 1
	allies.append(third)
	player.controls = GrandleonControlProfile.new()
	player.device_to_seat = {3: 0}
	var key := InputEventKey.new()
	var pad := InputEventJoypadButton.new()
	pad.device = 3
	for count in [1, 2, 3]:
		player.snapshot = snapshot.duplicate()
		player.snapshot.units = allies.slice(0, count) + enemies
		for direction in [-1, 1]:
			var expected := int(allies[count - 1 if direction < 0 else 0].id)
			player.selected_units[0] = 0
			key.keycode = KEY_Q if direction < 0 else KEY_E
			player._handle_key(key)
			_expect("keyboard starts cycling from the correct end with %s allies" % count,
				player.selected_units[0] == expected)
			player.selected_units[0] = 0
			pad.button_index = JOY_BUTTON_LEFT_SHOULDER if direction < 0 else JOY_BUTTON_RIGHT_SHOULDER
			player._handle_pad_button(pad)
			_expect("controller starts cycling from the correct end with %s allies" % count,
				player.selected_units[0] == expected)
	player.snapshot = snapshot
	player.selected_units[0] = 0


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

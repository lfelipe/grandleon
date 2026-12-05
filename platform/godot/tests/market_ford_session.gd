# SPDX-License-Identifier: MIT
extends SceneTree

var native: Dictionary
var pending := true
var unread := PackedByteArray()
var seat := 1
var state := {}
var board: GridContainer
var summary: Label
var prompt: Label
var offer: VBoxContainer
var confirm: Button
var cancel: Button
var merchant_tile: Button
var hero_tiles: Dictionary
var tiles: Dictionary

func _initialize() -> void:
	call_deferred("_start")

func _start() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() not in [4, 5] or args[2] not in ["1", "2"] or args[3] not in ["new", "resume"]:
		printerr("Supply the Market Ford trial executable, scratch save directory, seat count, and new or resume.")
		quit(2)
		return
	native = OS.execute_with_pipe(args[0], PackedStringArray(["--session", args[1], args[2], args[3]]), false)
	if native.is_empty():
		_fail("The native Market Ford trial could not start.")
		return
	root.title = "Market Ford"
	root.size = Vector2i(800, 480)
	root.content_scale_size = Vector2i(800, 480)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_CANVAS_ITEMS
	root.close_requested.connect(_close)
	_build_controls()
	process_frame.connect(_read_native)
	if args.size() == 5:
		await _exercise(int(args[2]), args[3] == "resume", args[4])

func _build_controls() -> void:
	RenderingServer.set_default_clear_color(Color("101c2a"))
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for side in ["left", "top", "right", "bottom"]:
		margin.add_theme_constant_override("margin_" + side, 24)
	root.add_child(margin)
	var rows := VBoxContainer.new()
	rows.add_theme_constant_override("separation", 12)
	margin.add_child(rows)
	var title := Label.new()
	title.text = "Market Ford"
	title.add_theme_font_size_override("font_size", 30)
	rows.add_child(title)
	summary = Label.new()
	summary.text = "Opening checkpoint…"
	rows.add_child(summary)
	board = GridContainer.new()
	board.add_theme_constant_override("h_separation", 4)
	board.add_theme_constant_override("v_separation", 4)
	rows.add_child(board)
	offer = VBoxContainer.new()
	rows.add_child(offer)
	prompt = Label.new()
	offer.add_child(prompt)
	var actions := HBoxContainer.new()
	offer.add_child(actions)
	confirm = Button.new()
	confirm.text = "Buy potion"
	confirm.pressed.connect(_request.bind("buy"))
	actions.add_child(confirm)
	cancel = Button.new()
	cancel.text = "Back"
	cancel.pressed.connect(offer.hide)
	actions.add_child(cancel)
	offer.hide()

func _read_native() -> void:
	var pipe: FileAccess = native.stdio
	var available := mini(pipe.get_length(), 4096)
	if available > 0:
		unread.append_array(pipe.get_buffer(available))
		var newline := unread.find(10)
		if newline < 0:
			return
		var decoded = JSON.parse_string(unread.slice(0, newline).get_string_from_utf8())
		unread = unread.slice(newline + 1)
		if typeof(decoded) != TYPE_DICTIONARY or decoded.has("error"):
			_fail("The native trial refused its presentation request.")
			return
		var first := state.is_empty()
		state = decoded
		pending = false
		if first:
			_build_board()
		_refresh()
	elif not OS.is_process_running(native.pid):
		_fail("The native trial stopped before the window closed.")

func _build_board() -> void:
	var plan: Dictionary = state.board
	board.columns = int(plan.width)
	for y in int(plan.height):
		for x in int(plan.width):
			var tile := Button.new()
			tile.custom_minimum_size = Vector2(100, 58)
			tile.disabled = true
			board.add_child(tile)
			var cell := Vector2i(x, y)
			tiles[cell] = tile
			tile.pressed.connect(_board_pressed.bind(cell))
			if x == int(plan.merchant_x) and y == int(plan.merchant_y):
				merchant_tile = tile
	merchant_tile.grab_focus.call_deferred()

func _refresh() -> void:
	var buyer: Dictionary = state.heroes[seat - 1]
	summary.text = "Player %d   ·   %d gold   ·   AP %d   ·   Potions %d" % [seat, state.wallet, buyer.actions, buyer.potions]
	prompt.text = "Potion   ·   %d gold   ·   %d in stock\n%s" % [state.price, state.stock, state.message]
	confirm.disabled = pending or not bool(state.can_buy)
	for tile: Button in tiles.values():
		tile.text = ""
		tile.disabled = true
	for cell: Array in buyer.moves:
		var tile: Button = tiles[Vector2i(cell[0], cell[1])]
		tile.text = "Move"
		tile.disabled = pending
	merchant_tile.text = "Merchant"
	merchant_tile.disabled = pending
	for hero: Dictionary in state.heroes:
		var player := int(hero.seat)
		var tile: Button = tiles[Vector2i(hero.x, hero.y)]
		hero_tiles[player] = tile
		tile.disabled = pending
		tile.text = "Player %d%s" % [player, "  ✓" if player == seat else ""]

func _request(verb: String) -> void:
	var buyer: Dictionary = state.heroes[seat - 1]
	_send("%s %d %d %d" % [verb, seat, buyer.id, seat])

func _send(command: String) -> void:
	if pending:
		return
	var pipe: FileAccess = native.stdio
	if not pipe.store_string(command + "\n"):
		_fail("The native trial did not accept the request.")
		return
	pending = true
	_refresh()

func _board_pressed(cell: Vector2i) -> void:
	if pending:
		return
	var tile: Button = tiles[cell]
	if tile == merchant_tile:
		offer.show()
		_request("inspect")
		return
	for hero: Dictionary in state.heroes:
		if tile == hero_tiles[int(hero.seat)]:
			seat = int(hero.seat)
			_request("inspect")
			return
	offer.hide()
	var buyer: Dictionary = state.heroes[seat - 1]
	_send("move %d %d %d %d" % [seat, buyer.id, cell.x, cell.y])

func _close() -> void:
	process_frame.disconnect(_read_native)
	var pipe: FileAccess = native.stdio
	pipe.store_string("quit\n")
	native.clear()
	quit()

func _fail(message: String) -> void:
	printerr(message)
	quit(1)

func _wait_for_reply() -> void:
	while pending:
		await process_frame

func _exercise(players: int, resume: bool, screenshot: String) -> void:
	await _wait_for_reply()
	var adjacent := Vector2i(2, 0)
	hero_tiles[players].pressed.emit()
	await _wait_for_reply()
	if resume:
		merchant_tile.pressed.emit()
		await _wait_for_reply()
		var buyer: Dictionary = state.heroes[players - 1]
		if (state.wallet != 4 or state.stock != 0 or buyer.potions != 1 or buyer.actions != 0
				or not confirm.disabled or Vector2i(buyer.x, buyer.y) != adjacent or not buyer.moves.is_empty()):
			_fail("The resumed panel did not restore the purchase.")
			return
	else:
		var opening := str(state.battle_hash)
		var destination: Button = tiles[adjacent]
		if destination.disabled:
			_fail("The buyer cannot approach the merchant.")
			return
		destination.pressed.emit()
		await _wait_for_reply()
		var buyer: Dictionary = state.heroes[players - 1]
		if Vector2i(buyer.x, buyer.y) != adjacent or state.battle_hash == opening or not buyer.moves.is_empty():
			_fail("The native trial did not apply the move.")
			return
		var walked := str(state.battle_hash)
		merchant_tile.pressed.emit()
		await _wait_for_reply()
		cancel.pressed.emit()
		if offer.visible or state.wallet != 10 or state.battle_hash != walked:
			_fail("Leaving the merchant changed the buyer's state.")
			return
		merchant_tile.pressed.emit()
		await _wait_for_reply()
		_request("buy_refused_write")
		await _wait_for_reply()
		if not str(state.message).begins_with("Save failed") or state.wallet != 10 or state.battle_hash != walked:
			_fail("Save refusal changed the native state.")
			return
		confirm.pressed.emit()
		await _wait_for_reply()
		if state.wallet != 4 or state.stock != 0 or state.heroes[players - 1].actions != 0 or state.heroes[players - 1].potions != 1:
			_fail("The panel did not show the complete transaction.")
			return
	if DisplayServer.get_name() != "headless":
		await RenderingServer.frame_post_draw
		if root.get_texture().get_image().save_png(screenshot) != OK:
			_fail("Could not capture the Market Ford panel.")
			return
	print("MARKET_FORD_GODOT_PASS seats=%d resume=%s hash=%s" % [players, resume, state.battle_hash])
	_close()

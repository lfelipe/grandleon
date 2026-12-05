# SPDX-License-Identifier: MIT
extends SceneTree

var native: Dictionary
var unread := PackedByteArray()
var state: Dictionary
var pending := true
var pending_since := 0
var seat := 1
var actor := 1
var copy := 0

var board: GridContainer
var tiles: Dictionary
var seat_picker: OptionButton
var pack: ItemList
var hero_status: Label
var guard_status: Label
var status: Label
var preview: VBoxContainer
var forecast_label: Label
var strike_button: Button
var cancel: Button
var drop: Button
var ground: VBoxContainer
var pickups: Dictionary

func _initialize() -> void:
	call_deferred("_start")

func _start() -> void:
	var args := OS.get_cmdline_user_args()
	if (args.size() not in [4, 6] or args[2] not in ["1", "2"] or args[3] not in ["new", "resume"]
			or (args.size() == 6 and args[4] not in ["start", "continue", "verify"])):
		printerr("Supply the Worn Blade trial executable, scratch save directory, seat count and new or resume.")
		quit(2)
		return
	native = OS.execute_with_pipe(args[0], PackedStringArray(["--session", args[1], args[2], args[3]]), false)
	if native.is_empty():
		_finish(1, "The native Worn Blade trial could not start.")
		return
	root.title = "Worn Blade"
	root.size = Vector2i(920, 510)
	root.content_scale_size = root.size
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_CANVAS_ITEMS
	root.close_requested.connect(_finish.bind(0))
	_build_controls(int(args[2]))
	pending_since = Time.get_ticks_msec()
	process_frame.connect(_read_native)
	if args.size() == 6:
		await _exercise(int(args[2]), args[4], args[5], args[1])

func _build_controls(players: int) -> void:
	RenderingServer.set_default_clear_color(Color("132030"))
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for edge in ["left", "top", "right", "bottom"]:
		margin.add_theme_constant_override("margin_" + edge, 24)
	root.add_child(margin)
	var page := VBoxContainer.new()
	page.add_theme_constant_override("separation", 14)
	margin.add_child(page)
	var title := Label.new()
	title.text = "Worn Blade"
	title.add_theme_font_size_override("font_size", 30)
	page.add_child(title)
	var columns := HBoxContainer.new()
	columns.add_theme_constant_override("separation", 24)
	page.add_child(columns)
	var field := VBoxContainer.new()
	field.add_theme_constant_override("separation", 10)
	columns.add_child(field)
	seat_picker = OptionButton.new()
	for player in range(1, players + 1):
		seat_picker.add_item("Player %d" % player, player)
	seat_picker.visible = players == 2
	seat_picker.item_selected.connect(_choose_seat)
	field.add_child(seat_picker)
	board = GridContainer.new()
	board.add_theme_constant_override("h_separation", 4)
	board.add_theme_constant_override("v_separation", 4)
	field.add_child(board)
	ground = VBoxContainer.new()
	field.add_child(ground)
	var detail := VBoxContainer.new()
	detail.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	detail.add_theme_constant_override("separation", 10)
	columns.add_child(detail)
	hero_status = Label.new()
	hero_status.text = "Opening checkpoint…"
	detail.add_child(hero_status)
	pack = ItemList.new()
	pack.custom_minimum_size.y = 92
	pack.item_selected.connect(_choose_copy)
	detail.add_child(pack)
	drop = Button.new()
	drop.text = "Drop selected blade"
	drop.pressed.connect(func(): _action("drop", copy))
	detail.add_child(drop)
	guard_status = Label.new()
	detail.add_child(guard_status)
	preview = VBoxContainer.new()
	preview.add_theme_constant_override("separation", 8)
	detail.add_child(preview)
	forecast_label = Label.new()
	forecast_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	preview.add_child(forecast_label)
	var actions := HBoxContainer.new()
	preview.add_child(actions)
	strike_button = Button.new()
	strike_button.text = "Confirm strike"
	strike_button.pressed.connect(func(): _action("attack", copy))
	actions.add_child(strike_button)
	cancel = Button.new()
	cancel.text = "Cancel"
	cancel.pressed.connect(preview.hide)
	actions.add_child(cancel)
	preview.hide()
	status = Label.new()
	status.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	detail.add_child(status)

func _read_native() -> void:
	var pipe: FileAccess = native.stdio
	var count := mini(pipe.get_length(), 4096)
	if count > 0:
		unread.append_array(pipe.get_buffer(count))
		var newline := unread.find(10)
		if newline >= 0:
			var reply = JSON.parse_string(unread.slice(0, newline).get_string_from_utf8())
			unread = unread.slice(newline + 1)
			if typeof(reply) != TYPE_DICTIONARY or reply.has("error"):
				_finish(1, "The native Worn Blade trial refused a presentation request.")
				return
			state = reply
			copy = int(state.selection)
			pending = false
			if tiles.is_empty():
				_build_board()
			_refresh()
			return
	if not OS.is_process_running(native.pid):
		_finish(1, "The native Worn Blade trial stopped unexpectedly.")
	elif pending and Time.get_ticks_msec() - pending_since > 5000:
		_finish(1, "The native Worn Blade trial did not reply.")

func _build_board() -> void:
	board.columns = int(state.width)
	for y in int(state.height):
		for x in int(state.width):
			var cell := Vector2i(x, y)
			var tile := Button.new()
			tile.custom_minimum_size = Vector2(92, 54)
			tile.pressed.connect(_board_pressed.bind(cell))
			board.add_child(tile)
			tiles[cell] = tile

func _blade(value: Dictionary) -> String:
	var uses := int(value.uses)
	var suffix := " · Exhausted" if uses == 0 else ""
	return "#%d · %d %s%s" % [int(value.id), uses, "use" if uses == 1 else "uses", suffix]

func _unit_name(identity: int) -> String:
	return ["Scout", "Partner", "Guard"][identity - 1]

func _refresh() -> void:
	if state.is_empty():
		return
	seat_picker.disabled = pending
	for tile: Button in tiles.values():
		tile.disabled = true
		tile.text = ""
	for cell: Array in state.moves:
		var tile: Button = tiles[Vector2i(cell[0], cell[1])]
		tile.text = "Move"
		tile.disabled = pending
	var active: Dictionary
	for entry: Dictionary in state.units:
		var tile: Button = tiles[Vector2i(entry.x, entry.y)]
		var identity := int(entry.id)
		tile.text = "%s%s\n%d HP" % [_unit_name(identity), " ✓" if identity == actor else "", entry.hp]
		tile.disabled = pending
		if identity == actor:
			active = entry
	hero_status.text = "%s · Player %d · %d AP" % [_unit_name(actor), active.seat, active.actions]
	pack.clear()
	pack.add_item("Automatic blade" if not state.pack.is_empty() else "No blade carried")
	pack.set_item_metadata(0, 0)
	for blade: Dictionary in state.pack:
		var row := pack.add_item("Short blade " + _blade(blade))
		pack.set_item_metadata(row, int(blade.id))
	var index := _pack_row(copy)
	if index < 0:
		copy = 0
	pack.select(maxi(index, 0))
	for row in pack.item_count:
		pack.set_item_disabled(row, pending or not state.owned or state.pack.is_empty())
	drop.disabled = pending or not state.owned or copy == 0 or active.actions == 0
	guard_status.text = "Guard blade " + _blade(state.guard)
	status.text = str(state.message)
	var shot = state.forecast
	strike_button.disabled = pending or shot == null
	if pending:
		forecast_label.text = "Checking strike…"
	elif shot == null:
		forecast_label.text = "Strike unavailable."
	else:
		var strike := "Unarmed strike" if shot.strike.id == 0 else "Strike " + _blade(shot.strike)
		var counter := "No counter"
		if shot.counter != null:
			counter = "Counter %s · %d%% hit · %d damage" % [
				_blade(shot.counter.blade), shot.counter.hit, shot.counter.damage]
		forecast_label.text = "%s · %d%% hit\n%s" % [strike, shot.hit, counter]
	for child: Node in ground.get_children():
		ground.remove_child(child)
		child.queue_free()
	pickups.clear()
	for item: Dictionary in state.ground:
		var identity := int(item.id)
		var pickup := Button.new()
		pickup.text = "Pick up %s · tile (%d, %d)" % [_blade(item.blade), item.x, item.y]
		pickup.disabled = pending or not item.pickable
		pickup.pressed.connect(_action.bind("pick", identity))
		ground.add_child(pickup)
		pickups[identity] = pickup
		var tile: Button = tiles[Vector2i(item.x, item.y)]
		tile.text += "\nBlade %s" % int(item.blade.id)

func _choose_copy(index: int) -> void:
	copy = int(pack.get_item_metadata(index))
	_action("inspect", copy)

func _pack_row(identity: int) -> int:
	for row in pack.item_count:
		if int(pack.get_item_metadata(row)) == identity:
			return row
	return -1

func _choose_seat(index: int) -> void:
	seat = seat_picker.get_item_id(index)
	_select_hero(seat)

func _select_hero(identity: int) -> void:
	actor = identity
	copy = 0
	preview.hide()
	_action("inspect", copy)

func _board_pressed(cell: Vector2i) -> void:
	if pending:
		return
	for entry: Dictionary in state.units:
		if Vector2i(entry.x, entry.y) != cell:
			continue
		if int(entry.id) == 3:
			preview.show()
			_action("inspect", copy)
		else:
			_select_hero(int(entry.id))
		return
	preview.hide()
	_send("move %d %d %d %d" % [seat, actor, cell.x, cell.y])

func _action(verb: String, argument: int) -> void:
	_send("%s %d %d %d" % [verb, seat, actor, argument])

func _send(command: String) -> void:
	if pending:
		return
	var pipe: FileAccess = native.stdio
	if not pipe.store_string(command + "\n"):
		_finish(1, "The native Worn Blade trial could not receive a command.")
		return
	pending = true
	pending_since = Time.get_ticks_msec()
	_refresh()

func _finish(code: int, message := "") -> void:
	if not message.is_empty():
		printerr(message)
	if process_frame.is_connected(_read_native):
		process_frame.disconnect(_read_native)
	if not native.is_empty():
		var pipe: FileAccess = native.stdio
		pipe.store_string("quit\n")
		native.clear()
	var audio := root.get_node_or_null("PCAudio")
	if audio != null:
		audio.request_quit.call_deferred(code)
	else:
		quit.call_deferred(code)

func _wait() -> void:
	while pending:
		await process_frame

func _expect(ok: bool, message: String) -> bool:
	if not ok:
		_finish(1, "WORN_BLADE_GODOT_FAIL " + message)
	return ok

func _uses(identity: int) -> int:
	for blade: Dictionary in state.pack:
		if int(blade.id) == identity:
			return int(blade.uses)
	return -1

func _choose_for_trial(identity: int) -> void:
	var index := _pack_row(identity)
	pack.select(index)
	pack.item_selected.emit(index)
	await _wait()

func _capture(path: String) -> bool:
	if DisplayServer.get_name() == "headless":
		return true
	await RenderingServer.frame_post_draw
	return _expect(root.get_texture().get_image().save_png(path) == OK, "capture the sandbox")

func _exercise(players: int, phase: String, screenshot: String, save_root: String) -> void:
	await _wait()
	if phase == "start":
		var opening := str(state.hash)
		var slot := "worn-blade-session-%s.gls" % ("solo" if players == 1 else "coop")
		var save_path := save_root.path_join(slot)
		var saved := FileAccess.get_file_as_bytes(save_path)
		if not _expect(not saved.is_empty(), "the opening checkpoint exists"):
			return
		tiles[Vector2i(2, 1)].pressed.emit()
		await _wait()
		if not _expect(state.forecast.strike.id == 21 and state.forecast.counter.blade.uses == 1
				and forecast_label.text.contains("Counter #23"), "show the primary blade and one-use counter"):
			return
		await _choose_for_trial(22)
		if not _expect(state.forecast.strike.id == 22 and _uses(22) == 3, "show the exact backup copy"):
			return
		cancel.pressed.emit()
		if not _expect(not preview.visible and state.hash == opening
				and FileAccess.get_file_as_bytes(save_path) == saved, "cancelling preserves both blades and the checkpoint"):
			return
		_send("attack 2 1 21")
		await _wait()
		if not _expect(state.hash == opening and FileAccess.get_file_as_bytes(save_path) == saved
				and not state.owned and strike_button.disabled,
				"wrong-seat confirmation preserves the encounter"):
			return
		tiles[Vector2i(1, 1)].pressed.emit()
		await _wait()
		tiles[Vector2i(2, 1)].pressed.emit()
		await _wait()
		strike_button.pressed.emit()
		await _wait()
		if not _expect(_uses(21) == 1 and _uses(22) == 3 and state.guard.uses == 0
				and state.forecast.counter == null and status.text == "Strike missed. The guard's counter hit.",
				"the real miss and counter each spend one use"):
			return
		await _choose_for_trial(22)
		strike_button.pressed.emit()
		await _wait()
		if not _expect(_uses(21) == 1 and _uses(22) == 2, "explicit selection spends only the backup"):
			return
		await _choose_for_trial(21)
		strike_button.pressed.emit()
		await _wait()
		if not _expect(_uses(21) == 0 and strike_button.disabled
				and pack.get_item_text(_pack_row(21)).contains("Exhausted"), "keep the exhausted copy visible"):
			return
		await _choose_for_trial(0)
		if not _expect(state.forecast.strike.id == 22 and state.forecast.strike.uses == 2
				and forecast_label.text.contains("No counter"), "automatic forecast switches to the working blade"):
			return
		if not await _capture(screenshot):
			return
		await _choose_for_trial(22)
		drop.pressed.emit()
		await _wait()
		if not _expect(_uses(22) == -1 and state.ground.size() == 1
				and state.ground[0].blade.id == 22 and state.ground[0].blade.uses == 2,
				"the ground blade keeps its identity and two uses"):
			return
		tiles[Vector2i(1, 0)].pressed.emit()
		await _wait()
		await _select_partner(players)
		tiles[Vector2i(1, 1)].pressed.emit()
		await _wait()
		tiles[Vector2i(2, 1)].pressed.emit()
		await _wait()
		if not _expect(state.forecast != null and state.forecast.strike.id == 0
				and forecast_label.text.begins_with("Unarmed strike"), "describe an empty-handed strike"):
			return
		var pickup: Button = pickups[int(state.ground[0].id)]
		if not _expect(state.owned and not pickup.disabled, "the recipient's seat can pick up the blade"):
			return
		pickup.pressed.emit()
		await _wait()
		if not _expect(_uses(22) == 2 and state.ground.is_empty() and state.forecast.strike.id == 22
				and copy == 0, "picking up the blade refreshes the automatic forecast"):
			return
	else:
		await _select_partner(players)
		var expected := 2 if phase == "continue" else 1
		if not _expect(_uses(22) == expected and state.ground.is_empty(), "reopen the recipient's worn blade"):
			return
		tiles[Vector2i(2, 1)].pressed.emit()
		await _wait()
		if not _expect(state.forecast.strike.id == 22 and state.forecast.strike.uses == expected
				and state.forecast.counter == null, "forecast the restored copy and exhausted counter"):
			return
		if phase == "continue":
			strike_button.pressed.emit()
			await _wait()
			if not _expect(_uses(22) == 1, "spend the transferred copy after reopening"):
				return
		if not await _capture(screenshot):
			return
	print("WORN_BLADE_GODOT_PASS seats=%d phase=%s hash=%s" % [players, phase, state.hash])
	_finish(0)

func _select_partner(players: int) -> void:
	if players == 2:
		seat_picker.select(1)
		seat_picker.item_selected.emit(1)
	else:
		for entry: Dictionary in state.units:
			if int(entry.id) == 2:
				tiles[Vector2i(entry.x, entry.y)].pressed.emit()
				break
	await _wait()

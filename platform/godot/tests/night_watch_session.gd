# SPDX-License-Identifier: MIT
extends SceneTree

const FOG := {
	"?": [Color("182130"), ""],
	",": [Color("334456"), "Seen"],
	"w": [Color("46515d"), "Wall\nSeen"],
	".": [Color("344d43"), ""],
	"#": [Color("64594c"), "Wall"],
}
var native: Dictionary
var unread := PackedByteArray()
var state: Dictionary
var pending := true
var pending_since := 0
var seat := 1
var actor := 1
var target := 0
var board: GridContainer
var tiles: Array[Button]
var styles: Dictionary
var seat_picker: OptionButton
var initiative: Label
var objective: Label
var forecast: Label
var status: Label
var attack: Button
var wait_button: Button

func _initialize() -> void:
	call_deferred("_start")

func _start() -> void:
	var args := OS.get_cmdline_user_args()
	if (args.size() not in [5, 7] or args[2] not in ["1", "2"] or args[3] not in ["new", "resume", "revisit"]
			or args[4] not in ["courtyard", "gate"]):
		printerr("Supply the Night Watch trial executable, scratch saves, seat count, new/resume/revisit and courtyard/gate.")
		quit(2)
		return
	native = OS.execute_with_pipe(args[0], PackedStringArray(["--session", args[1], args[2], args[3], args[4]]), false)
	if native.is_empty():
		_finish(1, "The native Night Watch trial could not start.")
		return
	root.title = "Night Watch"
	root.size = Vector2i(980, 520)
	root.content_scale_size = root.size
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_CANVAS_ITEMS
	root.close_requested.connect(_finish.bind(0))
	_build_controls(int(args[2]), args[4])
	pending_since = Time.get_ticks_msec()
	process_frame.connect(_read_native)
	if args.size() == 7:
		await _exercise(int(args[2]), args[5], args[6], args[1])

func _build_controls(players: int, stage: String) -> void:
	RenderingServer.set_default_clear_color(Color("101a28"))
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for edge in ["left", "top", "right", "bottom"]:
		margin.add_theme_constant_override("margin_" + edge, 22)
	root.add_child(margin)
	var page := VBoxContainer.new()
	page.add_theme_constant_override("separation", 12)
	margin.add_child(page)
	var title := Label.new()
	title.text = "Night Watch · " + stage.capitalize()
	title.add_theme_font_size_override("font_size", 30)
	page.add_child(title)
	var columns := HBoxContainer.new()
	columns.add_theme_constant_override("separation", 24)
	page.add_child(columns)
	var field := VBoxContainer.new()
	field.add_theme_constant_override("separation", 9)
	columns.add_child(field)
	board = GridContainer.new()
	board.add_theme_constant_override("h_separation", 4)
	board.add_theme_constant_override("v_separation", 4)
	field.add_child(board)
	var legend := HBoxContainer.new()
	legend.add_theme_constant_override("separation", 14)
	field.add_child(legend)
	for entry in [["?", "Unseen"], [",", "Remembered"], [".", "In sight"], [".!", "Threat"]]:
		var label := Label.new()
		label.text = entry[1]
		var swatch := Panel.new()
		swatch.custom_minimum_size = Vector2(20, 20)
		swatch.add_theme_stylebox_override("panel", _style(entry[0]))
		var key := HBoxContainer.new()
		key.add_theme_constant_override("separation", 5)
		key.add_child(swatch)
		key.add_child(label)
		legend.add_child(key)
	var detail := VBoxContainer.new()
	detail.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	detail.add_theme_constant_override("separation", 11)
	columns.add_child(detail)
	seat_picker = OptionButton.new()
	for player in range(1, players + 1):
		seat_picker.add_item("Player %d" % player, player)
	seat_picker.visible = players == 2
	seat_picker.item_selected.connect(_change_seat)
	detail.add_child(seat_picker)
	initiative = Label.new()
	initiative.text = "Opening checkpoint…"
	initiative.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	detail.add_child(initiative)
	objective = Label.new()
	detail.add_child(objective)
	forecast = Label.new()
	forecast.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	detail.add_child(forecast)
	attack = Button.new()
	attack.text = "Confirm strike"
	attack.pressed.connect(func(): _intent("attack", " %d" % target))
	detail.add_child(attack)
	wait_button = Button.new()
	wait_button.text = "Wait"
	wait_button.pressed.connect(_intent.bind("wait"))
	detail.add_child(wait_button)
	status = Label.new()
	status.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	detail.add_child(status)

func _style(key: String) -> StyleBoxFlat:
	if not styles.has(key):
		var look := StyleBoxFlat.new()
		look.bg_color = FOG[key.substr(0, 1)][0]
		look.set_corner_radius_all(3)
		if key.ends_with("!"):
			look.set_border_width_all(2)
			look.border_color = Color("e4ae60")
		styles[key] = look
	return styles[key]

func _read_native() -> void:
	var pipe: FileAccess = native.stdio
	var available := mini(pipe.get_length(), 4096)
	if available > 0:
		unread.append_array(pipe.get_buffer(available))
		var newline := unread.find(10)
		if newline >= 0:
			var reply = JSON.parse_string(unread.slice(0, newline).get_string_from_utf8())
			unread = unread.slice(newline + 1)
			if typeof(reply) != TYPE_DICTIONARY or reply.has("error"):
				_finish(1, "The native Night Watch trial refused a presentation request.")
				return
			state = reply
			pending = false
			if tiles.is_empty():
				_build_board()
			_refresh()
			return
	if not OS.is_process_running(native.pid):
		var errors: FileAccess = native.get("stderr")
		if errors != null and errors.get_length() > 0:
			printerr(errors.get_buffer(mini(errors.get_length(), 4096)).get_string_from_utf8().strip_edges())
		_finish(1, "The native Night Watch trial stopped unexpectedly.")
	elif pending and Time.get_ticks_msec() - pending_since > 5000:
		_finish(1, "The native Night Watch trial did not reply.")

func _build_board() -> void:
	board.columns = int(state.width)
	for index in int(state.width * state.height):
		var tile := Button.new()
		tile.custom_minimum_size = Vector2(73, 54)
		tile.add_theme_font_size_override("font_size", 14)
		tile.add_theme_color_override("font_disabled_color", Color("d0dae6"))
		tile.pressed.connect(_press_cell.bind(index))
		board.add_child(tile)
		tiles.append(tile)

func _index(x: int, y: int) -> int:
	return y * int(state.width) + x

func _unit_at(index: int) -> Dictionary:
	for piece: Dictionary in state.units:
		if _index(int(piece.x), int(piece.y)) == index:
			return piece
	return {}

func _name_of(id: int) -> String:
	return ["Scout", "Partner", "Guard"][id - 1]

func _refresh() -> void:
	seat_picker.disabled = pending
	var moves := {}
	for index in state.moves:
		moves[int(index)] = true
	var danger := {}
	for index in state.threat:
		danger[int(index)] = true
	var selected_visible := false
	for index in tiles.size():
		var tile := tiles[index]
		var seen: String = state.cells[index]
		var unit := _unit_at(index)
		var key := seen + "!" if danger.has(index) else seen
		for property in ["normal", "hover", "pressed", "disabled"]:
			tile.add_theme_stylebox_override(property, _style(key))
		tile.text = FOG[seen][1]
		tile.tooltip_text = ""
		tile.disabled = pending or (unit.is_empty() and not moves.has(index))
		if moves.has(index):
			tile.text = "Move"
		if not unit.is_empty():
			tile.text = "%s%s\n%d HP" % [_name_of(int(unit.id)), " ✓" if unit.id == actor else "", unit.hp]
			selected_visible = selected_visible or int(unit.id) == target
		if state.objective != null and int(state.objective) == index:
			tile.tooltip_text = "Objective"
			tile.text += "\nGoal"
		elif danger.has(index):
			tile.tooltip_text = "Threat"
	if not selected_visible:
		target = 0
	var order := PackedStringArray()
	for identity in state.initiative:
		order.append(_name_of(int(identity)))
	initiative.visible = not order.is_empty()
	initiative.text = "Next visible turns\n" + " → ".join(order)
	objective.visible = state.objective != null
	objective.text = "Objective · Defeat the guard" if objective.visible else ""
	var preview = state.forecast
	forecast.visible = target != 0
	attack.visible = forecast.visible
	attack.disabled = pending or preview == null or int(preview.target) != target
	if preview != null and target == int(preview.target):
		var counter := "Counter · %d damage" % preview.counter_damage if preview.counter else "No counter"
		forecast.text = "%d%% hit · %d damage\n%s" % [preview.hit, preview.damage, counter]
	else:
		forecast.text = "Strike unavailable."
	wait_button.disabled = pending or not state.can_wait
	var messages := PackedStringArray()
	if state.outcome == "victory":
		messages.append("Victory")
	elif state.outcome == "defeat":
		messages.append("Defeat")
	if state.save_failed:
		messages.append("Save failed. The board is unchanged.")
	for report: Dictionary in state.events:
		if report.kind != "damage":
			continue
		var source := "Source unseen." if not report.has("attacker") else "By " + _name_of(int(report.attacker)) + "."
		messages.append("%s lost %d HP. %s" % [_name_of(int(report.unit)), report.hp_lost, source])
	status.text = "\n".join(messages)

func _change_seat(index: int) -> void:
	seat = seat_picker.get_item_id(index)
	actor = 0
	for unit: Dictionary in state.units:
		if int(unit.seat) == seat:
			actor = int(unit.id)
			break
	target = 0
	_intent("inspect")

func _press_cell(index: int) -> void:
	if pending:
		return
	var unit := _unit_at(index)
	if not unit.is_empty():
		if int(unit.seat) == 0:
			target = int(unit.id)
			_refresh()
		else:
			actor = int(unit.id)
			target = 0
			_intent("inspect")
		return
	target = 0
	var x := index % int(state.width)
	@warning_ignore("integer_division")
	var y := index / int(state.width)
	_intent("move", " %d %d" % [x, y])

func _intent(verb: String, argument := "") -> void:
	_send("%s %d %d%s" % [verb, seat, actor, argument])

func _send(command: String) -> void:
	if pending:
		return
	var pipe: FileAccess = native.stdio
	if not pipe.store_string(command + "\n"):
		_finish(1, "The native Night Watch trial could not receive a command.")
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
		_finish(1, "NIGHT_WATCH_GODOT_FAIL " + message)
	return ok

func _hidden(remembered: bool) -> bool:
	var former := _index(4, 2)
	return (state.cells[former] == ("," if remembered else "?") and _unit_at(former).is_empty()
			and state.units.all(func(piece): return int(piece.seat) > 0) and state.threat.is_empty()
			and state.initiative.all(func(id): return int(id) != 3) and state.forecast == null
			and state.objective == null and not objective.visible and not forecast.visible
			and tiles[former].tooltip_text.is_empty() and not state.has("hash") and not state.has("journal"))

func _capture(path: String) -> bool:
	if DisplayServer.get_name() == "headless":
		return true
	await RenderingServer.frame_post_draw
	return _expect(root.get_texture().get_image().save_png(path) == OK, "capture the sandbox")

func _switch_for_trial(index: int) -> void:
	seat_picker.select(index)
	seat_picker.item_selected.emit(index)
	await _wait()

func _exercise(players: int, phase: String, prefix: String, save_root: String) -> void:
	await _wait()
	var guard_cell := _index(4, 2)
	if phase == "start":
		if not _expect(_hidden(false) and state.cells[_index(3, 2)] == "#", "the visible wall conceals the guard"):
			return
		var slot := "night-watch-view-yard-%s.gls" % ("solo" if players == 1 else "coop")
		var path := save_root.path_join(slot)
		var opening := state.duplicate(true)
		var saved := FileAccess.get_file_as_bytes(path)
		_send("attack 1 1 3")
		await _wait()
		var hidden_refusal := state.duplicate(true)
		_send("attack 1 1 90")
		await _wait()
		if not _expect(state == opening and state == hidden_refusal and not saved.is_empty()
				and FileAccess.get_file_as_bytes(path) == saved, "hidden and absent attacks leave identical replies and save"):
			return
		_send("move 2 1 3 1")
		await _wait()
		if not _expect(not state.accepted and _hidden(false) and state.moves.is_empty()
				and FileAccess.get_file_as_bytes(path) == saved, "wrong-seat move cannot expose the guard"):
			return
		_intent("inspect")
		await _wait()
		if not await _capture(prefix + "-hidden.png"):
			return
		var approach := tiles[_index(3, 1)]
		if not _expect(not approach.disabled, "the host offers a visible route around the wall"):
			return
		approach.pressed.emit()
		await _wait()
		tiles[guard_cell].pressed.emit()
		if not _expect(state.accepted and state.objective == guard_cell and not state.threat.is_empty()
				and state.forecast != null and objective.visible and forecast.visible and not attack.disabled,
				"the revealed guard has a target, goal, threat and forecast"):
			return
		if not await _capture(prefix + "-revealed.png"):
			return
		if players == 2:
			var shared: String = state.cells
			await _switch_for_trial(1)
			if not _expect(state.cells == shared and state.objective == guard_cell and state.forecast == null,
					"player two shares the sight but cannot strike from their position"):
				return
			await _switch_for_trial(0)
			tiles[guard_cell].pressed.emit()
		attack.pressed.emit()
		await _wait()
		if not _expect(state.accepted and not state.events.is_empty(), "confirm the visible strike"):
			return
		if players == 2:
			await _switch_for_trial(1)
			wait_button.pressed.emit()
			await _wait()
			await _switch_for_trial(0)
		var retreat := tiles[_index(2, 2)]
		if not _expect(not retreat.disabled, "initiative returns to the scout after the guard resolves"):
			return
		retreat.pressed.emit()
		await _wait()
		if not _expect(state.accepted and _hidden(true) and tiles[guard_cell].text == "Seen",
				"retreat remembers the tile and removes enemy overlays"):
			return
	elif phase == "resume":
		if not _expect(_hidden(true) and int(_unit_at(_index(2, 2)).hp) < 15, "fresh resume restores health and remembered fog"):
			return
		if not await _capture(prefix + "-remembered.png"):
			return
		if players == 2:
			wait_button.pressed.emit()
			await _wait()
			await _switch_for_trial(1)
			tiles[_index(5, 3)].pressed.emit()
			await _wait()
			if not _expect(state.accepted and state.objective == guard_cell, "player two can reveal the guard after reload"):
				return
			await _switch_for_trial(0)
			if not _expect(state.objective == guard_cell and _unit_at(guard_cell).id == 3, "the reveal reaches player one"):
				return
	elif phase == "revisit":
		if not _expect(_hidden(true) and _unit_at(_index(2, 2)).hp == 15, "return to the opening battle with remembered terrain"):
			return
	elif phase == "gate":
		if not _expect(_hidden(false) and _unit_at(_index(1, 4)).id == 1, "the gate uses its own exploration and opening position"):
			return
	elif phase == "surprise":
		wait_button.pressed.emit()
		await _wait()
		if players == 2:
			await _switch_for_trial(1)
			wait_button.pressed.emit()
			await _wait()
		if not _expect(_hidden(false) and state.events.size() == 1 and state.events[0].unit == 1
				and not state.events[0].has("attacker") and state.events[0].hp_lost > 0
				and status.text.contains("Source unseen."), "the hidden attack discloses only the allied HP loss"):
			return
	elif phase == "victory":
		tiles[_index(3, 1)].pressed.emit()
		await _wait()
		for swing in 4:
			tiles[guard_cell].pressed.emit()
			if not _expect(not attack.disabled, "strike the visible guard before the battle ends"):
				return
			attack.pressed.emit()
			await _wait()
			if swing < 3 and players == 2:
				await _switch_for_trial(1)
				wait_button.pressed.emit()
				await _wait()
				await _switch_for_trial(0)
		if not _expect(state.outcome == "victory" and status.text.begins_with("Victory")
				and wait_button.disabled and not attack.visible, "show victory and close battle controls"):
			return
	elif phase == "defeat":
		for turn in 4:
			wait_button.pressed.emit()
			await _wait()
		if not _expect(state.outcome == "defeat" and status.text.begins_with("Defeat") and wait_button.disabled
				and state.units.is_empty() and state.events.all(func(report): return not report.has("attacker")),
				"show defeat without identifying the concealed attacker"):
			return
	else:
		_finish(2, "Unknown Night Watch test phase.")
		return
	if not await _capture(prefix + ".png"):
		return
	print("NIGHT_WATCH_GODOT_PASS seats=%d phase=%s cells=%s" % [players, phase, state.cells])
	_finish(0)

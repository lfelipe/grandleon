# SPDX-License-Identifier: MIT
# This view offers choices; only accepted native commands change ownership.
extends Control
signal command_requested(kind: String, ground_id: int, category: String, content_id: int, weapon_copy_id: int)
const Layout = preload("res://scripts/mobile_layout.gd")
var seat := 0
var unit_id := 0
var incoming_id := 0
var density_override := 0.0
var text_scale := 1.0
var panel: PanelContainer
var scroll: ScrollContainer
var rows: VBoxContainer
var leave: Button
var buttons: Array[Button] = []
var actor: Dictionary = {}
var piles: Array = []
var collecting := false
var item_forecast: Callable
var pending := false
var layout_queued := false

func _ready() -> void:
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.005, 0.01, 0.016, 0.85)
	add_child(shade)
	panel = PanelContainer.new()
	var style := StyleBoxFlat.new()
	style.bg_color = Color("0c1d29")
	style.border_color = Color("ffca63")
	style.set_border_width_all(2)
	style.set_corner_radius_all(12)
	style.set_content_margin_all(16)
	panel.add_theme_stylebox_override("panel", style)
	add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 12)
	panel.add_child(column)
	scroll = ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.follow_focus = true
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	column.add_child(scroll)
	rows = VBoxContainer.new()
	rows.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	rows.add_theme_constant_override("separation", 10)
	scroll.add_child(rows)
	rows.minimum_size_changed.connect(_queue_layout)
	leave = Button.new()
	leave.pressed.connect(_leave)
	column.add_child(leave)
	leave.minimum_size_changed.connect(_queue_layout)
	get_viewport().size_changed.connect(_layout)
	hide()

func _density() -> float:
	return density_override if density_override > 0 else (Layout.units_per_dp(get_viewport()) if OS.has_feature("android") else 1.0)

func set_text_scale(value: float) -> void:
	text_scale = clampf(value, 1.0, 1.20)
	if visible and not actor.is_empty():
		_rebuild()
	else:
		_queue_layout()

func _layout() -> void:
	layout_queued = false
	var safe := Layout.current_rect(get_viewport())
	var d := _density()
	var margin := 16.0 * d
	var button_height := maxf(54, 48 * d)
	var button_font := roundi(maxf(20.0, 17.0 * d) * text_scale)
	if leave.custom_minimum_size.y != button_height: leave.custom_minimum_size.y = button_height
	if leave.get_theme_font_size("font_size") != button_font: leave.add_theme_font_size_override("font_size", button_font)
	# The scroll area shrinks to a short list; long lists keep the same safe cap.
	var content_height := rows.get_combined_minimum_size().y + leave.get_combined_minimum_size().y + 44.0
	panel.size = Vector2(minf(safe.size.x - margin * 2, maxf(760, 390 * d)), minf(content_height, safe.size.y - margin * 2))
	panel.position = safe.position + (safe.size - panel.size) * 0.5

func _queue_layout() -> void:
	if layout_queued: return
	layout_queued = true
	call_deferred("_layout")

func present(unit: Dictionary, ground: Array, owner_seat: int, collection: bool) -> void:
	seat = owner_seat
	unit_id = int(unit.id)
	incoming_id = 0
	visible = true
	refresh(unit, ground, collection)

func refresh(unit: Dictionary, ground: Array, collection: bool) -> void:
	if unit.is_empty() or not unit.get("on_board", false):
		hide()
		return
	actor = unit.duplicate(true)
	piles = ground.filter(func(pile): return int(pile.x) == int(actor.x) and int(pile.y) == int(actor.y))
	collecting = collection
	pending = false
	_rebuild()

static func forecast_label(label: String, unit: Dictionary, forecast: Variant) -> String:
	if forecast == null or forecast.is_empty(): return label
	return label + " · " + Localization.text("player.pack.item_forecast", {
		"before": int(unit.health), "after": int(forecast.health_after), "remaining": int(forecast.remaining)
	})

static func weapon_label(entry: Dictionary, number := 0) -> String:
	var label := str(entry.name)
	if entry.has("uses"):
		var uses := Localization.text("player.pack.weapon_uses", {"uses": int(entry.uses)})
		return "%s #%d · %s" % [label, number, uses] if number > 0 else label + " · " + uses
	if int(entry.get("weapon_copy_id", 0)) == -1:
		return label + " · " + Localization.text("player.pack.ordinary_weapon")
	return label

func _text(key: String, values: Dictionary = {}) -> String:
	return Localization.text("player.pack." + key, values)

func _label(value: String, heading := false) -> void:
	var label := Label.new()
	label.text = value
	label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	label.add_theme_font_size_override("font_size", roundi(maxf(23.0 if heading else 18.0, (20.0 if heading else 16.0) * _density()) * text_scale))
	label.add_theme_color_override("font_color", Color("ffca63") if heading else Color("dcebf0"))
	rows.add_child(label)

func _entry_icon(category: String, item_name: String) -> Texture2D:
	var lowered := item_name.to_lower()
	var path := "res://art/icons/item_potion.png"
	if category == "weapon":
		if lowered.contains("bow") or lowered.contains("sling") or lowered.contains("rifle") or lowered.contains("crossbow"):
			path = "res://art/icons/weapon_bow.png"
		elif lowered.contains("staff") or lowered.contains("wand") or lowered.contains("rod") or lowered.contains("tome") or lowered.contains("focus"):
			path = "res://art/icons/weapon_staff.png"
		elif lowered.contains("halberd") or lowered.contains("spear") or lowered.contains("lance") or lowered.contains("glaive") or lowered.contains("axe"):
			path = "res://art/icons/weapon_polearm.png"
		else:
			path = "res://art/icons/weapon_sword.png"
	return ResourceLoader.load(path, "Texture2D") as Texture2D if ResourceLoader.exists(path, "Texture2D") else null


func _button(value: String, action: Callable, metadata: Dictionary = {}, icon: Texture2D = null) -> Button:
	var button := Button.new()
	button.text = value
	button.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	button.custom_minimum_size.y = maxf(54, 48 * _density())
	button.add_theme_font_size_override("font_size", roundi(maxf(18.0, 16.0 * _density()) * text_scale))
	if icon != null:
		button.icon = icon
		button.expand_icon = true
		button.add_theme_constant_override("icon_max_width", roundi(28.0 * text_scale))
	button.pressed.connect(action)
	button.set_meta("pack_action", metadata)
	rows.add_child(button)
	buttons.append(button)
	return button

func _rebuild() -> void:
	for child in rows.get_children():
		rows.remove_child(child)
		child.queue_free()
	buttons.clear()
	_layout()
	_label(_text("heading", {"name": actor.get("name", "")}), true)
	var held: Array = actor.get("pack_entries", actor.get("carried_inventory", []))
	var count := 0
	for stack: Dictionary in held: count += int(stack.get("count", 0))
	_label(_text("slots", {"used": count, "capacity": int(actor.get("carry_capacity", 0))}) if actor.get("states_carry_capacity", false) else _text("unlimited", {"used": count}))
	var incoming: Dictionary = {}
	var incoming_number := 0
	for index in piles.size():
		if int(piles[index].ground_item_id) == incoming_id:
			incoming = piles[index]
			incoming_number = index + 1
			break
	if incoming.is_empty(): incoming_id = 0
	var held_weapon_totals := {}
	for stack: Dictionary in held:
		if str(stack.get("category", "")) == "weapon" and stack.has("uses"):
			var key := str(stack.get("name", ""))
			held_weapon_totals[key] = int(held_weapon_totals.get(key, 0)) + 1
	var held_weapon_seen := {}
	if not incoming.is_empty():
		_label(_text("found", {"name": weapon_label(incoming, incoming_number)}), true)
		_label(_text("exchange_help"))
		for index in held.size():
			var stack: Dictionary = held[index]
			var copy := int(stack.get("weapon_copy_id", 0))
			var wnum := 0
			if str(stack.get("category", "")) == "weapon" and stack.has("uses"):
				var wkey := str(stack.get("name", ""))
				if int(held_weapon_totals.get(wkey, 0)) > 1:
					held_weapon_seen[wkey] = int(held_weapon_seen.get(wkey, 0)) + 1
					wnum = int(held_weapon_seen[wkey])
			_button(_text("exchange", {"name": weapon_label(stack, wnum)}),
				_send.bind("exchange_carried", incoming_id, str(stack.category), int(stack.id), copy),
				{"kind": "exchange_carried", "id": stack.id, "weapon_copy_id": copy})
	else:
		if not piles.is_empty():
			_label(_text("ground"), true)
			var pile_weapon_totals := {}
			for pile: Dictionary in piles:
				if str(pile.get("category", "")) == "weapon" and pile.has("uses"):
					var pkey := str(pile.get("name", ""))
					pile_weapon_totals[pkey] = int(pile_weapon_totals.get(pkey, 0)) + 1
			var pile_weapon_seen := {}
			for index in piles.size():
				var pile: Dictionary = piles[index]
				var pnum := 0
				if str(pile.get("category", "")) == "weapon" and pile.has("uses"):
					var pkey := str(pile.get("name", ""))
					if int(pile_weapon_totals.get(pkey, 0)) > 1:
						pile_weapon_seen[pkey] = int(pile_weapon_seen.get(pkey, 0)) + 1
						pnum = int(pile_weapon_seen[pkey])
				var full: bool = actor.get("states_carry_capacity", false) and count >= int(actor.get("carry_capacity", 0))
				_button(_text("choose_exchange" if full else "pickup", {"name": weapon_label(pile, pnum), "count": int(pile.count)}), _choose_ground.bind(int(pile.ground_item_id), full), {"kind": "ground", "ground": pile.ground_item_id}, _entry_icon(str(pile.get("category", "")), str(pile.get("name", ""))))
		_label(_text("carrying"), true)
		if held.is_empty(): _label(_text("empty"))
		for index in held.size():
			var stack: Dictionary = held[index]
			var copy := int(stack.get("weapon_copy_id", 0))
			var wnum := 0
			if str(stack.get("category", "")) == "weapon" and stack.has("uses"):
				var wkey := str(stack.get("name", ""))
				if int(held_weapon_totals.get(wkey, 0)) > 1:
					held_weapon_seen[wkey] = int(held_weapon_seen.get(wkey, 0)) + 1
					wnum = int(held_weapon_seen[wkey])
			var name := weapon_label(stack, wnum)
			var detail := _text("stack", {"name": name, "count": int(stack.count)})
			if stack.get("equipped", false): detail += " · " + _text("equipped")
			elif not stack.get("usable", true): detail += " · " + _text("cannot_use")
			_label(detail)
			if str(stack.category) == "item" and not collecting and bool(stack.get("usable", true)):
				var forecast: Variant = item_forecast.call(unit_id, int(stack.id)) if item_forecast.is_valid() else null
				var unusable_now: bool = forecast != null and forecast.is_empty()
				var label := forecast_label(_text("use", {"name": stack.name}), actor, forecast)
				if unusable_now and int(actor.get("health", 0)) >= int(actor.get("maximum_health", 1)):
					label += " · Full HP"
				_button(label, _send.bind("item", 0, "item", int(stack.id)), {"kind": "item", "id": stack.id}, _entry_icon("item", str(stack.name))).disabled = unusable_now
			_button(_text("drop", {"name": name}),
				_send.bind("drop_carried", 0, str(stack.category), int(stack.id), copy),
				{"kind": "drop_carried", "id": stack.id, "weapon_copy_id": copy})
	leave.text = _text("leave" if incoming_id != 0 else "back")
	leave.disabled = false
	buttons.append(leave)
	# Never default initial focus onto dropping a carried item/equipped weapon;
	# prefer pickup or a usable item, otherwise Back/Leave.
	var initial_focus: Button = leave
	if incoming_id == 0:
		for button: Button in buttons:
			if button.disabled or button == leave: continue
			var meta: Dictionary = button.get_meta("pack_action", {})
			if str(meta.get("kind", "")) != "drop_carried":
				initial_focus = button
				break
	call_deferred("_focus", initial_focus)

func _focus(button: Button) -> void:
	if visible and is_instance_valid(button) and button.is_inside_tree(): button.grab_focus()

func _choose_ground(identity: int, full: bool) -> void:
	if full:
		incoming_id = identity
		_rebuild()
	else: _send("pick_up", identity, "item", 0)

func _send(kind: String, ground: int, category: String, content: int, weapon_copy_id := 0) -> void:
	if pending: return
	pending = true
	for button: Button in buttons: button.disabled = true
	command_requested.emit(kind, ground, category, content, weapon_copy_id)

func _leave() -> void:
	if incoming_id != 0:
		incoming_id = 0
		_rebuild()
	else: hide()

func handle_input(event: InputEvent, controls) -> bool:
	if event is InputEventAction:
		for action: StringName in [&"ui_up", &"ui_down", &"ui_left", &"ui_right"]:
			if event.is_action(action):
				return true
		return false
	if pending:
		if (event is InputEventKey and event.pressed and event.keycode == KEY_ESCAPE) or (
			event is InputEventJoypadButton and event.pressed and controls.matches("cancel", event.button_index)
		):
			if LANSession.active() and not LANSession.connected:
				pending = false
				_leave()
		return true
	var direction := 0
	var accept := false
	var cancel := false
	if event is InputEventKey and event.pressed and not event.echo:
		direction = -1 if event.keycode in [KEY_UP, KEY_W] else 1 if event.keycode in [KEY_DOWN, KEY_S] else 0
		accept = event.keycode in [KEY_ENTER, KEY_SPACE]
		cancel = event.keycode == KEY_ESCAPE
	elif event is InputEventJoypadButton and event.pressed:
		direction = -1 if event.button_index == JOY_BUTTON_DPAD_UP else 1 if event.button_index == JOY_BUTTON_DPAD_DOWN else 0
		accept = controls.matches("confirm", event.button_index)
		cancel = controls.matches("cancel", event.button_index)
	if cancel: _leave()
	elif direction != 0:
		var available := buttons.filter(func(button: Button): return not button.disabled)
		if not available.is_empty():
			var focused := available.find(get_viewport().gui_get_focus_owner())
			available[wrapi(focused + direction, 0, available.size())].grab_focus()
	elif accept:
		var focused := get_viewport().gui_get_focus_owner()
		if focused is Button and focused in buttons and not focused.disabled: focused.pressed.emit()
	return event is InputEventKey or event is InputEventJoypadButton

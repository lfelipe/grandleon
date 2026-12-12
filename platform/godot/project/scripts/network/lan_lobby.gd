# SPDX-License-Identifier: MIT
extends Control
const LAST_ADDRESS_PATH := "user://grandleon/lan-last-address.txt"
var transport: Node
var status: Label
var room_list: VBoxContainer
var address_input: LineEdit
var host_note: Label
var reset_partner: Button
var cancel_join_button: Button
var back_button: Button
var panel: PanelContainer
var on_close: Callable

func configure(value: Node, close_callback: Callable) -> void:
	transport = value
	on_close = close_callback
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	z_index = 20
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.01, 0.025, 0.04, 0.97)
	add_child(shade)
	panel = PanelContainer.new()
	panel.position = Vector2(200, 64)
	panel.size = Vector2(1520, 952)
	var style := StyleBoxFlat.new()
	style.bg_color = Color("0a1823")
	style.border_color = Color("35899b")
	style.set_border_width_all(2)
	style.set_corner_radius_all(18)
	style.content_margin_left = 28
	style.content_margin_right = 28
	style.content_margin_top = 24
	style.content_margin_bottom = 24
	panel.add_theme_stylebox_override("panel", style)
	add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 16)
	panel.add_child(column)
	var heading := Label.new()
	heading.text = Localization.text("lan.title")
	heading.add_theme_font_size_override("font_size", 36)
	column.add_child(heading)
	status = Label.new()
	status.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	status.add_theme_font_size_override("font_size", 24)
	column.add_child(status)
	host_note = Label.new()
	host_note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	host_note.text = Localization.text("lan.host_saves")
	column.add_child(host_note)
	var scroll := ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.custom_minimum_size.y = 192
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	column.add_child(scroll)
	room_list = VBoxContainer.new()
	room_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	room_list.add_theme_constant_override("separation", 12)
	scroll.add_child(room_list)
	address_input = LineEdit.new()
	address_input.virtual_keyboard_type = LineEdit.KEYBOARD_TYPE_URL
	address_input.custom_minimum_size.y = 86
	address_input.placeholder_text = Localization.text("lan.address")
	if FileAccess.file_exists(LAST_ADDRESS_PATH):
		address_input.text = FileAccess.get_file_as_string(LAST_ADDRESS_PATH).strip_edges()
	address_input.text_submitted.connect(func(_text: String): _join_address())
	column.add_child(address_input)
	var direct := _button("lan.join_address")
	direct.pressed.connect(_join_address)
	column.add_child(direct)
	cancel_join_button = _button("common.cancel")
	cancel_join_button.visible = false
	cancel_join_button.pressed.connect(_cancel_join)
	column.add_child(cancel_join_button)
	reset_partner = _button("lan.new_partner")
	reset_partner.pressed.connect(transport.release_seat)
	column.add_child(reset_partner)
	back_button = _button("common.back")
	back_button.pressed.connect(on_close)
	column.add_child(back_button)
	transport.rooms_changed.connect(_rooms)
	transport.status_changed.connect(_status)
	resized.connect(_fit_panel)
	set_meta("direct_button", direct)
	_fit_panel()
	_status()
	_rooms()
	back_button.grab_focus()
	if OS.has_feature("android") and ResourceLoader.exists("res://scripts/creator/mobile_creator_layout.gd"):
		var mobile_layout: Variant = load("res://scripts/creator/mobile_creator_layout.gd")
		if mobile_layout != null and mobile_layout.has_method("install"):
			mobile_layout.install.call_deferred(self)

func _fit_panel() -> void:
	if panel == null: return
	var rect := Rect2(Vector2.ZERO, size if size.x > 0 and size.y > 0 else Vector2(1920, 1080))
	var margin_x := minf(200.0, rect.size.x * 0.04) if rect.size.x < 1600.0 else 200.0
	var margin_y := minf(64.0, rect.size.y * 0.04) if rect.size.y < 900.0 else 64.0
	panel.position = Vector2(margin_x, margin_y)
	panel.size = Vector2(maxf(320.0, rect.size.x - margin_x * 2.0), maxf(320.0, rect.size.y - margin_y * 2.0))

func _button(key: String) -> Button:
	var button := Button.new()
	button.text = Localization.text(key)
	button.custom_minimum_size.y = 86
	button.add_theme_font_size_override("font_size", 24)
	return button

func _join_address() -> void:
	if _joining(): return
	var target := address_input.text.strip_edges()
	if target.is_empty(): return
	_save_last_address(target)
	transport.join(target)

func _save_last_address(target: String) -> void:
	var absolute := ProjectSettings.globalize_path(LAST_ADDRESS_PATH)
	if DirAccess.make_dir_recursive_absolute(absolute.get_base_dir()) != OK: return
	var f := FileAccess.open(absolute, FileAccess.WRITE)
	if f != null:
		f.store_string(target + "\n")
		f.close()

func _cancel_join() -> void:
	transport.browse()
	_status()
	if back_button != null and back_button.is_inside_tree():
		back_button.grab_focus()

func _joining() -> bool:
	return transport.role == "client" and (transport.connected or transport.is_connecting())

func _local_ipv4_addresses() -> PackedStringArray:
	var found: PackedStringArray = []
	for address: String in IP.get_local_addresses():
		if address.contains(":") or address == "127.0.0.1" or address.begins_with("169.254."):
			continue
		if not found.has(address):
			found.append(address)
	return found

func _status() -> void:
	if not is_inside_tree(): return
	status.text = Localization.text(transport.status_key)
	var hosting: bool = transport.role == "host"
	var joining := _joining()
	address_input.visible = not hosting
	address_input.editable = not joining
	get_meta("direct_button").visible = not hosting
	get_meta("direct_button").disabled = joining
	if cancel_join_button != null:
		cancel_join_button.visible = not hosting and joining
	for button: Button in room_list.get_children():
		button.disabled = joining or bool(button.get_meta("occupied", false))
	host_note.visible = true
	if hosting:
		var ips := _local_ipv4_addresses()
		var addr_line := ""
		if not ips.is_empty():
			var joined_ips: PackedStringArray = []
			for ip: String in ips:
				joined_ips.append("%s:%d" % [ip, int(transport.port)])
			addr_line = "\nLAN: " + ", ".join(joined_ips)
		host_note.text = str(transport.metadata.get("title", "")) + addr_line + "\n" + Localization.text("lan.host_saves")
	reset_partner.visible = hosting and not transport.connected and transport.has_reserved_seat()

func _rooms() -> void:
	var focused := get_viewport().gui_get_focus_owner()
	var focused_room := str(focused.get_meta("room_key", "")) if focused != null and room_list.is_ancestor_of(focused) else ""
	var focus_was_in_list := focused != null and room_list.is_ancestor_of(focused)
	for child in room_list.get_children():
		room_list.remove_child(child)
		child.queue_free()
	if transport.role == "host": return
	var restore_target: Button = null
	for room_key: Variant in transport.rooms.keys():
		var room: Dictionary = transport.rooms[room_key]
		var button := _button("lan.join")
		var label := str(room.title) + "  ·  " + str(room.address)
		var unavailable := bool(room.occupied) and not bool(room.get("rejoin", false))
		if bool(room.get("rejoin", false)):
			label += "  ·  (%s)" % Localization.text("lan.rejoin")
		elif unavailable:
			label += "  ·  (%s)" % Localization.text("lan.seat_reserved")
		button.text = label
		button.set_meta("room_key", str(room_key))
		button.set_meta("occupied", unavailable)
		button.disabled = unavailable or _joining()
		if unavailable: button.tooltip_text = Localization.text("lan.seat_reserved")
		button.pressed.connect(func():
			_save_last_address(str(room.address))
			transport.join(str(room.address), int(room.port))
		)
		room_list.add_child(button)
		if not button.disabled and (str(room_key) == focused_room or restore_target == null):
			restore_target = button
	if focus_was_in_list:
		if restore_target != null: restore_target.grab_focus()
		elif back_button != null: back_button.grab_focus()

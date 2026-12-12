# SPDX-License-Identifier: MIT
class_name CreatorShell
extends RefCounted

const NAV_ITEMS := [
	{"id": "guide", "label": "Guide", "scene": "res://first_battle.tscn"},
	{"id": "outline", "label": "Outline", "scene": "res://campaign_editor.tscn"},
	{"id": "map", "label": "Map", "scene": "res://map_editor.tscn"},
	{"id": "army", "label": "Army", "scene": "res://army_editor.tscn"},
	{"id": "gear", "label": "Gear", "scene": "res://gear_editor.tscn"},
	{"id": "story", "label": "Story", "scene": "res://story_editor.tscn"},
	{"id": "shop", "label": "Shop", "scene": "res://shop_editor.tscn"},
	{"id": "translations", "label": "Translations", "scene": "res://translations_editor.tscn"},
	{"id": "settings", "label": "Settings", "scene": "res://game_settings.tscn"},
	{"id": "review", "label": "Review", "scene": "res://campaign_editor.tscn"},
	{"id": "export", "label": "Export", "scene": "res://creator.tscn"},
	{"id": "projects", "label": "All Projects", "scene": "res://creator.tscn"},
]

const TOAST_META := "_creator_shell_toast"
const TOAST_TIMER_META := "_creator_shell_toast_timer"
const NAV_META := "_creator_shell_nav_bar"


static func _text(key: String, fallback: String, args: Dictionary = {}) -> String:
	var value := Localization.text(key, args)
	if value.is_empty() or value == key or (value.begins_with("[") and value.ends_with("]")):
		return fallback
	return value


static func _nav_label(item: Dictionary) -> String:
	return _text("creator.nav." + str(item.id), str(item.label))


static func install_nav_bar(
	owner: Control, active_id: String, navigate_callback: Callable
) -> Control:
	if owner == null:
		return null
	if owner.has_meta(NAV_META):
		var existing: Variant = owner.get_meta(NAV_META)
		if existing is Control and is_instance_valid(existing):
			existing.queue_free()
	var picker := OptionButton.new()
	picker.name = "CreatorShellNavPicker"
	picker.position = Vector2(0, 8)
	picker.size = Vector2(320, 38)
	picker.custom_minimum_size = Vector2(300, 38)
	picker.fit_to_longest_item = false
	picker.clip_text = true
	picker.z_index = 15
	picker.focus_mode = Control.FOCUS_NONE
	picker.tooltip_text = "Jump directly to any screen in this project (Guide, Outline, Map, Army, Gear, Story, Shop, Translations, Settings, Review, Export)."
	picker.add_theme_font_size_override("font_size", 16)
	var style := StyleBoxFlat.new()
	style.bg_color = Color("0c1d29")
	style.border_color = Color("69d9ff")
	style.set_border_width_all(1)
	style.set_corner_radius_all(8)
	style.content_margin_left = 12
	style.content_margin_right = 12
	style.content_margin_top = 4
	style.content_margin_bottom = 4
	picker.add_theme_stylebox_override("normal", style)
	var selected := 0
	for index in NAV_ITEMS.size():
		var item: Dictionary = NAV_ITEMS[index]
		var label := _nav_label(item)
		var jump_prefix := _text("creator.nav.jump", "Jump")
		picker.add_item("%s: %s" % [jump_prefix, label] if str(item.id) == active_id else label)
		picker.set_item_metadata(index, str(item.id))
		if str(item.id) == active_id:
			selected = index
	picker.select(selected)
	picker.item_selected.connect(func(idx: int) -> void:
		var target_id := str(picker.get_item_metadata(idx))
		if target_id == active_id:
			return
		picker.select(selected)
		if navigate_callback.is_valid():
			navigate_callback.call(target_id)
		else:
			open_destination(owner, target_id)
	)
	if OS.has_feature("android"):
		OS.low_processor_usage_mode = true
	var toolbar: Container
	if OS.has_feature("android"):
		var scroll := owner.get_node_or_null("MobileEditorToolbar")
		if scroll != null and scroll.get_child_count() > 0:
			toolbar = scroll.get_child(0) as Container
		else:
			for child: Node in owner.get_children():
				if child is Container and child.get_meta("mobile_editor_toolbar", false):
					toolbar = child
					break
				if child is ScrollContainer and child.get_child_count() > 0:
					var inner := child.get_child(0)
					if inner is Container and inner.get_meta("mobile_editor_toolbar", false):
						toolbar = inner
						break
	if toolbar != null:
		picker.z_index = 0
		picker.custom_minimum_size.x = 340
		toolbar.add_child(picker)
		toolbar.move_child(picker, 0)
	else:
		owner.add_child(picker)
		picker.anchor_left = 1.0
		picker.anchor_right = 1.0
		if OS.has_feature("android"):
			var density: float = load("res://scripts/mobile_layout.gd").units_per_dp(owner.get_viewport())
			picker.offset_top = 12 * density
			picker.offset_bottom = 52 * density
			picker.offset_left = -220 * density
			picker.offset_right = -12 * density
			picker.add_theme_font_size_override("font_size", roundi(15 * density))
		else:
			picker.offset_left = -340.0
			picker.offset_right = -20.0
	owner.set_meta(NAV_META, picker)
	return picker


static func open_destination(owner: Node, destination_id: String, current_scene_path := "") -> void:
	if owner == null or owner.get_tree() == null:
		return
	var scene_path := current_scene_path
	if scene_path.is_empty() and owner.get_tree().current_scene != null:
		scene_path = owner.get_tree().current_scene.scene_file_path
	match destination_id:
		"guide":
			CreatorContext.guided_workflow = true
			owner.get_tree().change_scene_to_file("res://first_battle.tscn")
		"outline":
			CreatorContext.guided_workflow = false
			owner.get_tree().change_scene_to_file("res://campaign_editor.tscn")
		"map":
			owner.get_tree().change_scene_to_file("res://map_editor.tscn")
		"army":
			owner.get_tree().change_scene_to_file("res://army_editor.tscn")
		"gear":
			owner.get_tree().change_scene_to_file("res://gear_editor.tscn")
		"story":
			owner.get_tree().change_scene_to_file("res://story_editor.tscn")
		"shop":
			CreatorContext.shop_return_scene = scene_path
			owner.get_tree().change_scene_to_file("res://shop_editor.tscn")
		"translations":
			owner.get_tree().change_scene_to_file("res://translations_editor.tscn")
		"settings":
			owner.get_tree().change_scene_to_file("res://game_settings.tscn")
		"review":
			CreatorContext.hub_action = "review"
			CreatorContext.guided_workflow = false
			owner.get_tree().change_scene_to_file("res://campaign_editor.tscn")
		"export":
			CreatorContext.hub_action = "export"
			CreatorContext.hub_return_scene = scene_path
			owner.get_tree().change_scene_to_file("res://creator.tscn")
		"projects":
			# Preserve project_id so the Hub focuses the project the author just left.
			CreatorContext.hub_action = ""
			CreatorContext.hub_return_scene = ""
			owner.get_tree().change_scene_to_file("res://creator.tscn")


static func show_toast(owner: Control, message: String, failure := false) -> void:
	if owner == null or not is_instance_valid(owner) or not owner.is_inside_tree():
		return
	var clean := message.strip_edges()
	if clean.is_empty():
		return
	var panel: PanelContainer = null
	var label: Label = null
	if owner.has_meta(TOAST_META):
		var existing: Variant = owner.get_meta(TOAST_META)
		if existing is PanelContainer and is_instance_valid(existing):
			panel = existing
			label = panel.get_node_or_null("ToastLabel")
	if panel == null:
		panel = PanelContainer.new()
		panel.name = "CreatorShellToast"
		panel.z_index = 140
		panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
		panel.position = Vector2(360, 994)
		panel.size = Vector2(1200, 68)
		label = Label.new()
		label.name = "ToastLabel"
		label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		label.mouse_filter = Control.MOUSE_FILTER_IGNORE
		label.add_theme_font_size_override("font_size", 18)
		panel.add_child(label)
		owner.add_child(panel)
		if OS.has_feature("android"):
			var density: float = load("res://scripts/mobile_layout.gd").units_per_dp(owner.get_viewport())
			label.add_theme_font_size_override("font_size", roundi(16 * density))
			panel.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_WIDE)
			panel.offset_left = 16 * density
			panel.offset_right = -16 * density
			panel.offset_top = -64 * density
			panel.offset_bottom = -12 * density
		owner.set_meta(TOAST_META, panel)
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.16, 0.05, 0.07, 0.96) if failure else Color(0.05, 0.14, 0.19, 0.96)
	style.border_color = Color("ff7a83") if failure else Color("72e08f")
	style.set_border_width_all(2)
	style.set_corner_radius_all(12)
	style.content_margin_left = 20
	style.content_margin_right = 20
	style.content_margin_top = 10
	style.content_margin_bottom = 10
	panel.add_theme_stylebox_override("panel", style)
	label.text = clean
	label.add_theme_color_override("font_color", Color("ffd5d8") if failure else Color("d8f7e1"))
	panel.visible = true
	var timer: Timer = null
	if owner.has_meta(TOAST_TIMER_META):
		var existing_timer: Variant = owner.get_meta(TOAST_TIMER_META)
		if existing_timer is Timer and is_instance_valid(existing_timer):
			timer = existing_timer
	if timer == null:
		timer = Timer.new()
		timer.one_shot = true
		timer.timeout.connect(func() -> void:
			if is_instance_valid(panel):
				panel.visible = false
		)
		owner.add_child(timer)
		owner.set_meta(TOAST_TIMER_META, timer)
	timer.stop()
	timer.start(4.5 if failure else 2.5)


static func is_text_input_focused(owner: Node) -> bool:
	if owner == null or owner.get_viewport() == null:
		return false
	var focused := owner.get_viewport().gui_get_focus_owner()
	return focused is LineEdit or focused is TextEdit


static func handle_shortcuts(owner: Node, event: InputEvent, callbacks: Dictionary) -> bool:
	if not event is InputEventKey:
		return false
	var key_event: InputEventKey = event
	if not key_event.pressed or key_event.echo:
		return false
	var accel := key_event.ctrl_pressed or key_event.meta_pressed
	var editing_text := is_text_input_focused(owner)
	if accel and key_event.keycode == KEY_S:
		var save_cb: Variant = callbacks.get("save")
		if save_cb is Callable and save_cb.is_valid():
			save_cb.call()
			return true
	if accel and not editing_text and key_event.keycode == KEY_Z and not key_event.shift_pressed:
		var undo_cb: Variant = callbacks.get("undo")
		if undo_cb is Callable and undo_cb.is_valid():
			undo_cb.call()
			return true
	if accel and not editing_text and (key_event.keycode == KEY_Y or (key_event.keycode == KEY_Z and key_event.shift_pressed)):
		var redo_cb: Variant = callbacks.get("redo")
		if redo_cb is Callable and redo_cb.is_valid():
			redo_cb.call()
			return true
	if not accel and not key_event.alt_pressed and not editing_text:
		var tools: Variant = callbacks.get("tools", {})
		if tools is Dictionary and tools.has(key_event.keycode):
			var tool_cb: Variant = tools[key_event.keycode]
			if tool_cb is Callable and tool_cb.is_valid():
				tool_cb.call()
				return true
	return false


static func create_unsaved_dialog(
	owner: Control, on_save: Callable, on_discard: Callable, on_cancel: Callable
) -> Dictionary:
	var layer := Control.new()
	layer.name = "CreatorUnsavedDialog"
	layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	layer.visible = false
	layer.z_index = 130
	owner.add_child(layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.01, 0.02, 0.035, 0.88)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(500, 320)
	panel.size = Vector2(920, 380)
	var style := StyleBoxFlat.new()
	style.bg_color = Color("0c1d29")
	style.border_color = Color("69d9ff")
	style.set_border_width_all(2)
	style.set_corner_radius_all(18)
	style.content_margin_left = 28
	style.content_margin_right = 28
	style.content_margin_top = 24
	style.content_margin_bottom = 24
	panel.add_theme_stylebox_override("panel", style)
	layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 18)
	panel.add_child(column)
	var heading := Label.new()
	heading.text = _text("creator.unsaved.title", "UNSAVED CHANGES")
	heading.add_theme_font_size_override("font_size", 26)
	heading.add_theme_color_override("font_color", Color("69d9ff"))
	column.add_child(heading)
	var body := Label.new()
	body.text = _text("creator.unsaved.body", "You have unsaved changes. Save before leaving, discard them, or stay on this screen.")
	body.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	body.size_flags_vertical = Control.SIZE_EXPAND_FILL
	body.add_theme_font_size_override("font_size", 20)
	body.add_theme_color_override("font_color", Color("dbe8ee"))
	column.add_child(body)
	var actions := HBoxContainer.new()
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	var save_btn := Button.new()
	save_btn.text = _text("creator.unsaved.save", "SAVE & LEAVE")
	save_btn.custom_minimum_size = Vector2(0, 72)
	save_btn.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	save_btn.add_theme_font_size_override("font_size", 20)
	save_btn.pressed.connect(func() -> void:
		layer.visible = false
		if on_save.is_valid():
			on_save.call()
	)
	actions.add_child(save_btn)
	var discard_btn := Button.new()
	discard_btn.text = _text("creator.unsaved.discard", "DISCARD")
	discard_btn.custom_minimum_size = Vector2(0, 72)
	discard_btn.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	discard_btn.add_theme_font_size_override("font_size", 20)
	discard_btn.add_theme_color_override("font_color", Color("ff9fa6"))
	discard_btn.pressed.connect(func() -> void:
		layer.visible = false
		if on_discard.is_valid():
			on_discard.call()
	)
	actions.add_child(discard_btn)
	var cancel_btn := Button.new()
	cancel_btn.text = _text("creator.unsaved.stay", "STAY")
	cancel_btn.custom_minimum_size = Vector2(0, 72)
	cancel_btn.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	cancel_btn.add_theme_font_size_override("font_size", 20)
	cancel_btn.pressed.connect(func() -> void:
		layer.visible = false
		if on_cancel.is_valid():
			on_cancel.call()
	)
	actions.add_child(cancel_btn)
	return {
		"layer": layer,
		"save_button": save_btn,
		"discard_button": discard_btn,
		"cancel_button": cancel_btn,
	}

# SPDX-License-Identifier: MIT
extends Control
const Library = preload("res://scripts/creator/project_library.gd")
const Layout = preload("res://scripts/creator/mobile_creator_layout.gd")
const CreatorShell = preload("res://scripts/creator/creator_shell.gd")
var library
var compiler
var source := ""
var project: Dictionary = {}
var campaign: Dictionary = {}
var encounter: Dictionary = {}
var dirty := false
var unsaved_dialog: Dictionary = {}
var pending_nav_destination := ""
var enabled: CheckButton
var mode_help: Label
var enable_inventory: Button
var offers_column: VBoxContainer
var rows: Array[Dictionary] = []
var add_button: Button
var feedback: Label
var save_button: Button
var cancel_button: Button

func _ready() -> void:
	library = Library.new()
	compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var opened: Dictionary = library.load_source(CreatorContext.project_id)
	if opened.get("ok", false):
		source = opened.source
		project = opened.project
		for value: Dictionary in project.get("campaigns", []):
			if str(value.id) == CreatorContext.campaign_id: campaign = value
		for value: Dictionary in campaign.get("flow", {}).get("nodes", []):
			if str(value.id) == CreatorContext.encounter_id: encounter = value
	_build()
	for offer: Dictionary in encounter.get("shop", {}).get("offers", []): _add_row(offer, false)
	dirty = false
	_refresh()
	CreatorShell.install_nav_bar(self, "shop", _navigate_to)
	unsaved_dialog = CreatorShell.create_unsaved_dialog(
		self,
		func() -> void:
			if _save(false):
				_complete_pending_navigation(),
		func() -> void:
			dirty = false
			_complete_pending_navigation(),
		func() -> void:
			pending_nav_destination = ""
	)
	_fit()
	get_viewport().size_changed.connect(_fit)
	var first_control: Control = enabled if not enabled.disabled else cancel_button
	if enable_inventory.visible and not encounter.is_empty(): first_control = enable_inventory
	first_control.call_deferred("grab_focus")

func _build() -> void:
	var background := ColorRect.new()
	background.color = Color("07121c")
	background.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	add_child(background)
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for edge in ["left","top","right","bottom"]: margin.add_theme_constant_override("margin_" + edge, 48)
	add_child(margin)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.follow_focus = true
	margin.add_child(scroll)
	var column := VBoxContainer.new()
	column.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	column.add_theme_constant_override("separation", 18)
	scroll.add_child(column)
	column.add_child(_label(_t("creator.shop.heading", {"battle":encounter.get("name", "")}), 32))
	column.add_child(_label(_t("creator.shop.help") + " Players spend gold dropped by enemies (configured in Battle Setup → Opening Forces → Pack & Drops).", 20))
	mode_help = _label(_t("creator.shop.carried_help"), 21)
	column.add_child(mode_help)
	enable_inventory = _button(column, "inventory.enable", _enable_inventory)
	enabled = CheckButton.new()
	enabled.text = _t("creator.shop.enable")
	enabled.custom_minimum_size.y = 58
	enabled.button_pressed = encounter.has("shop")
	enabled.toggled.connect(func(_value: bool):
		dirty = true
		_refresh()
	)
	column.add_child(enabled)
	offers_column = VBoxContainer.new()
	offers_column.add_theme_constant_override("separation", 18)
	column.add_child(offers_column)
	add_button = _button(column, "creator.shop.add", _add_row.bind({}, true))
	feedback = _label("", 21)
	feedback.add_theme_color_override("font_color", Color("ffca63"))
	column.add_child(feedback)
	var actions := BoxContainer.new()
	actions.set_meta("mobile_wrap_actions", true)
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	save_button = _button(actions, "creator.shop.save_back", _save)
	cancel_button = _button(actions, "map.cancel", _cancel)

func _add_row(authored: Dictionary = {}, mark_dirty := true) -> void:
	var identity := str(authored.get("id", ""))
	if identity.is_empty():
		# Stock is saved by offer identity. A replacement row must not inherit
		# a deleted offer's sold-out count, even after reopening the editor.
		identity = "offer_" + Crypto.new().generate_random_bytes(12).hex_encode()
	if mark_dirty:
		dirty = true
	var panel := PanelContainer.new()
	var style := StyleBoxFlat.new()
	style.bg_color = Color("0c1d29")
	style.set_content_margin_all(20)
	style.set_corner_radius_all(12)
	panel.add_theme_stylebox_override("panel", style)
	offers_column.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 12)
	panel.add_child(column)
	var grid := GridContainer.new()
	grid.columns = 3
	grid.set_meta("mobile_fit_columns", true)
	grid.add_theme_constant_override("h_separation", 16)
	column.add_child(grid)
	var gear := VBoxContainer.new()
	gear.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	grid.add_child(gear)
	gear.add_child(_label(_t("creator.shop.equipment"), 21))
	var choice := OptionButton.new()
	choice.fit_to_longest_item = false
	choice.clip_text = true
	choice.custom_minimum_size = Vector2(420, 58)
	gear.add_child(choice)
	var selected := -1
	for pair: Array in [["items", "itemId", "Item"], ["weapons", "weaponId", "Weapon"]]:
		for asset: Dictionary in project.get(pair[0], []):
			var label := "[%s] %s" % [pair[2], str(asset.get("name", asset.id))]
			if pair[0] == "weapons":
				label += " (Pwr %d, Rng %d-%d)" % [int(asset.get("power", 0)), int(asset.get("minimumRange", 1)), int(asset.get("maximumRange", 1))]
			elif str(asset.get("effect", "")) == "restore":
				label += " (Heal %d)" % int(asset.get("power", 0))
			choice.add_item(label)
			choice.set_item_metadata(choice.item_count - 1, {"field":pair[1], "id":str(asset.id)})
			if str(authored.get(pair[1], "")) == str(asset.id): selected = choice.item_count - 1
	if selected >= 0: choice.select(selected)
	choice.item_selected.connect(func(_idx: int):
		dirty = true
		_refresh()
	)
	var price := _number(grid, "creator.shop.price", 32767, int(authored.get("price", 1)))
	price.value_changed.connect(func(_v: float): dirty = true)
	var stock_group := VBoxContainer.new()
	grid.add_child(stock_group)
	var unlimited := CheckButton.new()
	unlimited.text = _t("creator.shop.unlimited")
	unlimited.custom_minimum_size.y = 58
	unlimited.button_pressed = not authored.has("stock")
	stock_group.add_child(unlimited)
	var stock := _number(stock_group, "creator.shop.stock", 65535, int(authored.get("stock", 1)))
	stock.editable = not unlimited.button_pressed
	stock.value_changed.connect(func(_v: float): dirty = true)
	unlimited.toggled.connect(func(value: bool):
		stock.editable = not value
		dirty = true
	)
	var row := {"id":identity, "panel":panel, "choice":choice, "price":price, "stock":stock, "unlimited":unlimited}
	rows.append(row)
	_button(column, "creator.shop.remove", func():
		rows.erase(row)
		offers_column.remove_child(panel)
		panel.queue_free()
		dirty = true
		_refresh()
	)
	if is_instance_valid(save_button): _refresh()
	_fit()

func _number(parent: Container, key: String, maximum: int, value: int) -> SpinBox:
	var column := VBoxContainer.new()
	column.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	parent.add_child(column)
	column.add_child(_label(_t(key), 21))
	var number := SpinBox.new()
	number.min_value = 1
	number.max_value = maximum
	number.step = 1
	number.value = value
	number.custom_minimum_size = Vector2(260, 58)
	column.add_child(number)
	return number

func _refresh() -> void:
	var carried: bool = campaign.get("inventoryMode", "") == "carried"
	mode_help.visible = not carried
	enable_inventory.visible = not carried
	enabled.disabled = not carried or encounter.is_empty()
	offers_column.visible = carried and enabled.button_pressed
	add_button.visible = offers_column.visible
	var assets: int = project.get("items", []).size() + project.get("weapons", []).size()
	add_button.disabled = assets == 0 or rows.size() >= 32
	var notices: Array[String] = []
	if assets == 0 and enabled.button_pressed:
		notices.append(_t("creator.shop.need_gear"))
	elif enabled.button_pressed and carried and rows.is_empty():
		notices.append("Add at least one offer to save this shop, or turn the shop off.")
	if rows.size() >= 32:
		notices.append("Maximum of 32 shop offers reached.")
	var seen := {}
	var has_dup := false
	for row: Dictionary in rows:
		if row.choice.selected >= 0:
			var meta: Dictionary = row.choice.get_item_metadata(row.choice.selected)
			var key := "%s:%s" % [str(meta.get("field", "")), str(meta.get("id", ""))]
			if seen.has(key):
				has_dup = true
			seen[key] = true
	if has_dup and enabled.button_pressed:
		notices.append("Note: The same item or weapon is listed more than once.")
	feedback.text = "\n".join(notices)
	save_button.disabled = encounter.is_empty() or (enabled.button_pressed and (not carried or rows.is_empty() or assets == 0))

func _enable_inventory() -> void:
	var changed: Dictionary = compiler.set_campaign_inventory_mode(source, str(campaign.id), "carried")
	if not changed.get("ok", false):
		var detail := _t("inventory.remove_shared_supplies")
		var diags: Variant = changed.get("diagnostics", [])
		if diags is Array and not diags.is_empty() and diags[0] is Dictionary:
			var msg := str(diags[0].get("message", diags[0].get("detail", ""))).strip_edges()
			if not msg.is_empty():
				detail += " (%s)" % msg
		feedback.text = detail
		CreatorShell.show_toast(self, detail, true)
		return
	source = str(changed.source)
	campaign["inventoryMode"] = "carried"
	dirty = true
	_refresh()

func _save(leave_after := true) -> bool:
	var shop: Variant = null
	if enabled.button_pressed:
		var offers := []
		for row: Dictionary in rows:
			var selected: Dictionary = row.choice.get_item_metadata(row.choice.selected)
			var offer := {"id":row.id, "price":int(row.price.value)}
			offer[str(selected.field)] = str(selected.id)
			if not row.unlimited.button_pressed: offer["stock"] = int(row.stock.value)
			offers.append(offer)
		shop = {"offers":offers}
	var edited: Dictionary = compiler.set_campaign_node_shop(source, str(campaign.id), str(encounter.id), JSON.stringify(shop))
	if not edited.get("ok", false):
		var msg := _t("creator.shop.invalid")
		var diags: Variant = edited.get("diagnostics", [])
		if diags is Array and not diags.is_empty() and diags[0] is Dictionary:
			var detail := str(diags[0].get("message", diags[0].get("detail", ""))).strip_edges()
			if not detail.is_empty(): msg += "\n" + detail
		feedback.text = msg
		CreatorShell.show_toast(self, msg, true)
		return false
	var saved: Dictionary = library.save_source(CreatorContext.project_id, str(edited.source))
	if not saved.get("ok", false):
		feedback.text = _t("creator.shop.save_failed")
		CreatorShell.show_toast(self, feedback.text, true)
		return false
	source = str(edited.source)
	dirty = false
	if leave_after:
		_leave_to_parent()
	return true

func _navigate_to(destination_id: String) -> void:
	if dirty and not unsaved_dialog.is_empty():
		pending_nav_destination = destination_id
		unsaved_dialog.layer.visible = true
		unsaved_dialog.save_button.call_deferred("grab_focus")
		return
	CreatorShell.open_destination(self, destination_id, "res://shop_editor.tscn")

func _complete_pending_navigation() -> void:
	var dest := pending_nav_destination
	pending_nav_destination = ""
	if dest.is_empty() or dest == "__back__":
		_leave_to_parent()
	else:
		CreatorShell.open_destination(self, dest, "res://shop_editor.tscn")

func _leave_to_parent() -> void:
	var target := CreatorContext.shop_return_scene
	CreatorContext.shop_return_scene = ""
	get_tree().change_scene_to_file(target if not target.is_empty() else "res://first_battle.tscn")

func _cancel() -> void:
	_leave_to_parent()
func _t(key: String, values := {}) -> String: return Localization.text(key, values)
func _label(text: String, size: int) -> Label:
	var label := Label.new()
	label.text = text
	label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	label.add_theme_font_size_override("font_size", size)
	return label
func _button(parent: Container, key: String, action: Callable) -> Button:
	var button := Button.new()
	button.text = _t(key)
	button.custom_minimum_size.y = 58
	button.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	button.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	button.pressed.connect(action)
	parent.add_child(button)
	return button
func _fit() -> void:
	load("res://scripts/mobile_layout.gd").fit_canvas(self)
	if OS.has_feature("android"): Layout.install.call_deferred(self)
func _unhandled_input(event: InputEvent) -> void:
	if CreatorShell.handle_shortcuts(self, event, {"save": func():
		if not save_button.disabled: _save(false)
	}):
		get_viewport().set_input_as_handled()
		return
	if event.is_action_pressed("ui_cancel"):
		get_viewport().set_input_as_handled()
		if not unsaved_dialog.is_empty() and unsaved_dialog.layer.visible:
			unsaved_dialog.layer.visible = false
			pending_nav_destination = ""
			return
		_cancel()

func _notification(what: int) -> void:
	if what == NOTIFICATION_APPLICATION_PAUSED and OS.has_feature("android") and dirty and library != null:
		library.save_editor_draft(CreatorContext.project_id, source)
	if what == NOTIFICATION_WM_GO_BACK_REQUEST:
		_cancel()

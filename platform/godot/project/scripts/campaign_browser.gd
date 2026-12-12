# SPDX-License-Identifier: MIT
extends Control

signal launch_requested(launch: Dictionary)
signal closed

const PAGE_SIZE := 12
const PAGE_CARD_BATCH := 3
var catalog: Node
var rows: VBoxContainer
var scroll: ScrollContainer
var status: Label
var source_input: LineEdit
var add_source_button: Button
var sources_bar: HFlowContainer
var search_input: LineEdit
var installed_only: CheckButton
var previous_page: Button
var next_page: Button
var page_status: Label
var page := 0
var catalog_entries: Array = []
var refresh_button: Button
var back_button: Button
var busy := false
var refreshing := false
var _update_dialog: ConfirmationDialog
var _waiting_for_list := false
var _rendered_page_entries: Array = []
var _rendered_language := ""
var _rendered_empty_text := ""
var _page_render_generation := 0
var _play_buttons: Array[Button] = []
var _available_package_buttons: Array[Button] = []

func configure(value: Node) -> void:
	catalog = value
	catalog.entries_ready.connect(_display_entries)
	catalog.progress.connect(_progress)

func _ready() -> void:
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var shade := ColorRect.new()
	shade.color = Color("07111b")
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	add_child(shade)
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for side: String in ["left", "right", "top", "bottom"]:
		margin.add_theme_constant_override("margin_" + side, 44)
	add_child(margin)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 16)
	margin.add_child(column)
	var heading := Label.new()
	heading.text = _t("catalog.heading")
	heading.add_theme_font_size_override("font_size", 36)
	column.add_child(heading)
	var help := Label.new()
	help.text = _t("catalog.explanation")
	help.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(help)
	var source_row := HBoxContainer.new()
	column.add_child(source_row)
	source_input = LineEdit.new()
	source_input.placeholder_text = _t("catalog.url_hint")
	source_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	source_input.custom_minimum_size.y = 56
	source_input.text_submitted.connect(func(_text: String): _add_source())
	source_row.add_child(source_input)
	add_source_button = _button("catalog.add")
	add_source_button.pressed.connect(_add_source)
	source_row.add_child(add_source_button)
	sources_bar = HFlowContainer.new()
	sources_bar.visible = false
	column.add_child(sources_bar)
	var filters := HBoxContainer.new()
	column.add_child(filters)
	search_input = LineEdit.new()
	search_input.placeholder_text = _t("catalog.search")
	search_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	search_input.custom_minimum_size.y = 56
	search_input.clear_button_enabled = true
	search_input.text_changed.connect(func(_query: String): _show_page(0))
	filters.add_child(search_input)
	installed_only = CheckButton.new()
	installed_only.text = _t("catalog.installed_only")
	installed_only.toggled.connect(func(_enabled: bool): _show_page(0))
	filters.add_child(installed_only)
	scroll = ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.follow_focus = true
	scroll.scroll_deadzone = 10
	column.add_child(scroll)
	rows = VBoxContainer.new()
	rows.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	rows.add_theme_constant_override("separation", 12)
	scroll.add_child(rows)
	status = Label.new()
	status.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(status)
	var pages := HBoxContainer.new()
	column.add_child(pages)
	previous_page = _button("catalog.previous")
	previous_page.pressed.connect(func(): _show_page(page - 1, OS.has_feature("android")))
	pages.add_child(previous_page)
	page_status = Label.new()
	page_status.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	page_status.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	pages.add_child(page_status)
	next_page = _button("catalog.next")
	next_page.pressed.connect(func(): _show_page(page + 1, OS.has_feature("android")))
	pages.add_child(next_page)
	var footer := HFlowContainer.new()
	column.add_child(footer)
	refresh_button = _button("catalog.refresh")
	refresh_button.pressed.connect(refresh_catalog)
	footer.add_child(refresh_button)
	back_button = _button("common.back")
	back_button.pressed.connect(close)
	footer.add_child(back_button)
	visibility_changed.connect(_render_entries)
	_display_entries(catalog.entries_snapshot())
	catalog.request_entries()

func open() -> void:
	_render_sources()
	if not (catalog.has_method("is_busy") and catalog.is_busy()):
		refresh_catalog()
	show()
	if not _play_buttons.is_empty() and not _play_buttons[0].disabled:
		_play_buttons[0].grab_focus()
	elif not _available_package_buttons.is_empty() and not _available_package_buttons[0].disabled:
		_available_package_buttons[0].grab_focus()
	elif search_input != null and not OS.has_feature("android"):
		search_input.grab_focus()
	else:
		back_button.grab_focus()

func has_open_dialog() -> bool:
	return _update_dialog != null and is_instance_valid(_update_dialog) and _update_dialog.visible

func close() -> void:
	if busy and not refreshing: return
	if has_open_dialog():
		catalog.cancel_update()
		_update_dialog.queue_free()
		_update_dialog = null
	hide()
	closed.emit()

func _unhandled_input(event: InputEvent) -> void:
	if visible and event.is_action_pressed("ui_cancel"):
		get_viewport().set_input_as_handled()
		close()

func refresh_catalog() -> void:
	if busy: return
	if catalog.has_method("is_busy") and catalog.is_busy():
		return
	busy = true
	refreshing = true
	refresh_button.disabled = true
	if add_source_button != null: add_source_button.disabled = true
	status.text = _t("catalog.loading")
	_render_entries()
	var result: Dictionary = await catalog.refresh()
	_waiting_for_list = true
	await catalog.wait_for_entries()
	_waiting_for_list = false
	refreshing = false
	busy = false
	refresh_button.disabled = false
	if add_source_button != null: add_source_button.disabled = false
	var failed_details: PackedStringArray = []
	for source: Dictionary in result.get("sources", []):
		if not source.get("ok", false):
			var host := str(source.get("url", "")).get_slice("/", 2)
			var reason := _error({"error": source.get("error", "network_error")})
			failed_details.append(("%s: %s" % [host, reason]) if not host.is_empty() else reason)
	if result.get("ok", false):
		status.text = (_t("catalog.partial") + " (" + "; ".join(failed_details) + ")") if not failed_details.is_empty() else _t("catalog.ready")
	else:
		status.text = _error(result)
	_render_sources()
	_render_entries()

func _add_source() -> void:
	if busy: return
	var result: Dictionary = catalog.add_source(source_input.text.strip_edges())
	if not result.get("ok", false):
		status.text = _error(result)
		return
	source_input.clear()
	_render_sources()
	refresh_catalog()

func _remove_source(url: String) -> void:
	if busy or not catalog.has_method("remove_source"): return
	var result: Dictionary = catalog.remove_source(url)
	if not result.get("ok", false):
		status.text = _error(result)
		return
	_render_sources()
	_render_entries()

func _render_sources() -> void:
	if sources_bar == null or catalog == null or not catalog.has_method("sources"):
		return
	for child: Node in sources_bar.get_children():
		sources_bar.remove_child(child)
		child.queue_free()
	var list: Array = catalog.sources()
	var custom_count := 0
	for source: Dictionary in list:
		var url := str(source.get("url", ""))
		if url.is_empty(): continue
		custom_count += 1
		var host := url.get_slice("/", 2)
		var label := host if not host.is_empty() else url
		if str(source.get("status", "")) == "offline" and not str(source.get("reason", "")).is_empty():
			label += " (!)"
		var chip := Button.new()
		chip.text = "✕ " + label
		chip.tooltip_text = url
		chip.custom_minimum_size = Vector2(0, 42)
		chip.disabled = busy
		chip.pressed.connect(_remove_source.bind(url))
		sources_bar.add_child(chip)
	sources_bar.visible = custom_count > 1 or (custom_count == 1 and str(list[0].get("status", "")) == "offline")

func _display_entries(entries: Array) -> void:
	catalog_entries = entries
	if not _waiting_for_list:
		_render_entries()

func _show_page(index: int, incremental := false) -> void:
	page = index
	scroll.scroll_vertical = 0
	_render_entries(incremental)

func _filtered_entries() -> Array:
	var query := search_input.text.strip_edges().to_lower()
	var matches: Array = []
	for entry: Dictionary in catalog_entries:
		if installed_only.button_pressed and not entry.get("installed", false) and entry.get("repair_entry", {}).is_empty():
			continue
		if query.is_empty():
			matches.append(entry)
			continue
		var searchable := "\n".join([
			str(entry.get("title", "")), str(entry.get("author", "")),
			_source_name(entry), str(entry.get("source_url", "")),
		]).to_lower()
		if searchable.contains(query):
			matches.append(entry)
	return matches

func _render_entries(incremental := false) -> void:
	if rows == null: return
	if not is_visible_in_tree():
		_page_render_generation += 1
		if _rendered_page_entries.size() > rows.get_child_count():
			_rendered_page_entries.resize(rows.get_child_count())
		return
	var focused := get_viewport().gui_get_focus_owner()
	var action_key: Array = []
	if focused != null and rows.is_ancestor_of(focused):
		action_key = focused.get_meta("catalog_action", [])
	var entries := _filtered_entries()
	var pages := maxi(1, ceili(float(entries.size()) / PAGE_SIZE))
	page = clampi(page, 0, pages - 1)
	previous_page.disabled = page == 0
	next_page.disabled = page + 1 >= pages
	previous_page.get_parent().visible = pages > 1
	if focused == previous_page and previous_page.disabled and not next_page.disabled:
		next_page.grab_focus()
	elif focused == next_page and next_page.disabled and not previous_page.disabled:
		previous_page.grab_focus()
	elif pages == 1 and (focused == previous_page or focused == next_page):
		installed_only.grab_focus()
	page_status.text = _t("catalog.page", {"current": page + 1, "total": pages}) if pages > 1 else ""
	var visible_entries := entries.slice(page * PAGE_SIZE, (page + 1) * PAGE_SIZE)
	var language := Localization.current_language()
	var empty_text := ""
	if entries.is_empty():
		empty_text = _t("catalog.no_matches" if not catalog_entries.is_empty() else "catalog.empty")
	# Refresh and visibility changes can leave the visible catalog page intact.
	if visible_entries == _rendered_page_entries and language == _rendered_language and empty_text == _rendered_empty_text:
		_update_action_availability()
		if not action_key.is_empty() and focused is Button and focused.disabled:
			_focus_action(action_key)
		return
	_page_render_generation += 1
	var generation := _page_render_generation
	# Retain a matching card even when it moves to another row. Its buttons
	# can keep focus and their bound action data.
	var reusable: Dictionary[int, Node] = {}
	var previous_rows := rows.get_children()
	if language == _rendered_language:
		for index in mini(_rendered_page_entries.size(), previous_rows.size()):
			var next_index := visible_entries.find(_rendered_page_entries[index])
			if next_index >= 0:
				reusable[next_index] = previous_rows[index]
	var retained := reusable.values()
	for child: Node in previous_rows:
		if child in retained:
			continue
		rows.remove_child(child)
		child.queue_free()
	_play_buttons.assign(_play_buttons.filter(func(button: Button): return rows.is_ancestor_of(button)))
	_available_package_buttons.assign(_available_package_buttons.filter(
		func(button: Button): return rows.is_ancestor_of(button)
	))

	_rendered_page_entries = visible_entries.duplicate(true)
	_rendered_language = language
	_rendered_empty_text = empty_text
	if entries.is_empty():
		var empty := Label.new()
		empty.text = empty_text
		empty.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		rows.add_child(empty)
	var draw_in_batches := incremental and reusable.is_empty() and DisplayServer.get_name() != "headless"
	var tree := get_tree()
	for index in visible_entries.size():
		var card: Node = reusable.get(index)
		if card == null:
			card = _build_card(visible_entries[index])
			rows.add_child(card)
		if card.get_index() != index:
			rows.move_child(card, index)
		if draw_in_batches and (index + 1) % PAGE_CARD_BATCH == 0 and index + 1 < visible_entries.size():
			_update_action_availability()
			# Let the first cards draw before adding the next batch.
			await RenderingServer.frame_post_draw
			await tree.process_frame
			if generation != _page_render_generation or not is_visible_in_tree(): return
	_update_action_availability()
	if not action_key.is_empty() and (not draw_in_batches or get_viewport().gui_get_focus_owner() == null):
		_focus_action(action_key)

func _build_card(entry: Dictionary) -> PanelContainer:
	var panel := PanelContainer.new()
	# The styled card sits between the touch target and the scroll container.
	panel.mouse_filter = Control.MOUSE_FILTER_PASS
	var style := StyleBoxFlat.new()
	style.bg_color = Color("142735")
	style.set_content_margin_all(18)
	panel.add_theme_stylebox_override("panel", style)
	var column := VBoxContainer.new()
	panel.add_child(column)
	var title := Label.new()
	title.text = str(entry.get("title", ""))
	title.add_theme_font_size_override("font_size", 26)
	title.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(title)
	var detail := Label.new()
	detail.text = str(entry.get("description", ""))
	detail.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(detail)
	var play_details := Label.new()
	play_details.text = _entry_details(entry)
	play_details.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(play_details)
	var source := Label.new()
	source.text = _t("catalog.source", {"source": _source_name(entry)})
	source.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(source)
	var credit := Label.new()
	credit.text = _t("catalog.credit", {"author": str(entry.get("author", "")), "version": str(entry.get("version", ""))})
	credit.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(credit)
	var installed_version := str(entry.get("installed_version", ""))
	if bool(entry.get("update_available", false)) and not installed_version.is_empty():
		var installed := Label.new()
		installed.text = _t("catalog.installed_version", {"version": installed_version})
		installed.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		column.add_child(installed)
	var actions := HFlowContainer.new()
	column.add_child(actions)
	if bool(entry.get("installed", false)):
		var play := _button("catalog.play")
		play.mouse_filter = Control.MOUSE_FILTER_PASS
		play.set_meta("campaign_id", str(entry.get("id", "")))
		play.set_meta("catalog_action", [entry.get("key", ""), "catalog.play"])
		_play_buttons.append(play)
		play.pressed.connect(_play.bind(entry))
		actions.add_child(play)
		if catalog.has_method("uninstall"):
			var remove := Button.new()
			remove.text = "Remove"
			remove.custom_minimum_size = Vector2(0, 56)
			remove.mouse_filter = Control.MOUSE_FILTER_PASS
			remove.set_meta("catalog_action", [entry.get("key", ""), "catalog.remove"])
			_available_package_buttons.append(remove)
			remove.pressed.connect(_uninstall.bind(entry))
			actions.add_child(remove)
	var repair: Dictionary = entry.get("repair_entry", {})
	if not repair.is_empty():
		_add_package_action(actions, "catalog.repair", repair)
		_add_size(column, "catalog.repair_size", repair)
	if bool(entry.get("update_available", false)) and repair.get("version", "") != entry.get("version", ""):
		_add_package_action(actions, "catalog.update", entry)
		_add_size(column, "catalog.download_size", entry)
	elif not bool(entry.get("installed", false)) and repair.is_empty():
		_add_package_action(actions, "catalog.download", entry)
		_add_size(column, "catalog.download_size", entry)
	if not bool(entry.get("available", false)):
		var reason := Label.new()
		reason.text = _error({"error": entry.get("reason", "invalid_catalog")})
		if entry.get("reason") == "incompatible_player":
			reason.text = _t("catalog.requires_version", {
				"required": entry.get("minimumPlayerVersion", ""),
				"current": catalog.player_version(),
			})
		reason.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		column.add_child(reason)
	return panel


func _update_action_availability() -> void:
	for button in _play_buttons:
		button.disabled = busy and not refreshing
	for button in _available_package_buttons:
		button.disabled = busy

func _focus_action(key: Array) -> void:
	var same_entry: Button
	for button: Button in rows.find_children("*", "Button", true, false):
		var action: Array = button.get_meta("catalog_action", [])
		if button.disabled or action.is_empty() or action[0] != key[0]:
			continue
		if action == key:
			button.grab_focus()
			return
		if same_entry == null:
			same_entry = button
	if same_entry != null:
		same_entry.grab_focus()
	else:
		installed_only.grab_focus()

func _add_size(column: VBoxContainer, key: String, entry: Dictionary) -> void:
	if not entry.get("available", false):
		return
	var bytes := int(entry.get("package", {}).get("sizeBytes", 0))
	if bytes <= 0:
		return
	var size_label := Label.new()
	size_label.text = _t(key, {"size": String.humanize_size(bytes)})
	size_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(size_label)

func _add_package_action(actions: HFlowContainer, key: String, entry: Dictionary) -> void:
	var button := _button(key)
	button.mouse_filter = Control.MOUSE_FILTER_PASS
	button.set_meta("campaign_id", str(entry.get("id", "")))
	button.set_meta("catalog_action", [entry.get("key", ""), key])
	button.disabled = not bool(entry.get("available", false))
	if not button.disabled:
		_available_package_buttons.append(button)
	button.pressed.connect(_install.bind(entry))
	actions.add_child(button)

func _install(entry: Dictionary, accept_fresh_start := false) -> void:
	if _waiting_for_list:
		await catalog.wait_for_entries()
		if busy and is_inside_tree():
			await get_tree().process_frame
	if busy: return
	var focus := get_viewport().gui_get_focus_owner()
	var action_key: Array = focus.get_meta("catalog_action", []) if focus != null else []
	busy = true
	refresh_button.disabled = true
	back_button.disabled = true
	if add_source_button != null: add_source_button.disabled = true
	_render_entries()
	status.text = _t("catalog.downloading")
	var result: Dictionary = await catalog.install(entry, accept_fresh_start)
	_waiting_for_list = true
	await catalog.wait_for_entries()
	_waiting_for_list = false
	busy = false
	refresh_button.disabled = false
	back_button.disabled = false
	if add_source_button != null: add_source_button.disabled = false
	if result.get("error") == "save_incompatible":
		var dialog := ConfirmationDialog.new()
		_update_dialog = dialog
		dialog.exclusive = true
		dialog.title = _t("catalog.update_title", {"version": str(entry.version)})
		dialog.dialog_text = _t("catalog.update_incompatible")
		dialog.ok_button_text = _t("catalog.update_fresh")
		dialog.cancel_button_text = _t("catalog.keep_version")
		dialog.get_label().autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		dialog.get_label().custom_minimum_size.x = mini(520, maxi(180, int(size.x) - 80))
		for button: Button in [dialog.get_ok_button(), dialog.get_cancel_button()]:
			button.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
			button.custom_minimum_size = Vector2(mini(180, maxi(90, (int(size.x) - 80) / 2)), 56)
		dialog.confirmed.connect(func():
			_update_dialog = null
			dialog.queue_free()
			_install(entry, true))
		dialog.canceled.connect(func():
			_update_dialog = null
			catalog.cancel_update()
			dialog.queue_free())
		add_child(dialog)
		dialog.popup_centered(Vector2i(mini(640, int(size.x) - 32), 0))
		status.text = _t("catalog.update_incompatible")
	else:
		status.text = _t("catalog.updated_compatible" if result.get("save_compatible", true) else "catalog.updated_fresh") if result.get("ok", false) else _error(result)
	_render_entries()
	if not action_key.is_empty() and get_viewport().gui_get_focus_owner() == installed_only:
		_focus_action(action_key)

func _uninstall(entry: Dictionary) -> void:
	if busy or not catalog.has_method("uninstall"): return
	var result: Dictionary = catalog.uninstall(entry)
	if not result.get("ok", false):
		status.text = _error(result)
	_render_entries()

func _play(entry: Dictionary) -> void:
	var launch: Dictionary = catalog.read_launch(entry)
	if not launch.get("ok", false):
		status.text = _error(launch)
		return
	launch_requested.emit(launch)

func _progress(downloaded: int, total: int) -> void:
	if refreshing: return
	status.text = _t("catalog.progress", {"percent": str(clampi(downloaded * 100 / maxi(total, 1), 0, 100))}) if total > 0 else _t("catalog.downloading")

func _error(result: Dictionary) -> String:
	var code := str(result.get("error", "network_error"))
	if code not in ["invalid_url", "invalid_catalog", "unsupported_assets", "incompatible_player", "invalid_package", "checksum_mismatch", "size_mismatch", "network_error", "http_error", "busy", "not_installed", "storage_error", "source_limit"]:
		code = "network_error"
	return _t("catalog.error." + code)

func _button(key: String) -> Button:
	var button := Button.new()
	button.text = _t(key)
	button.custom_minimum_size = Vector2(160, 56)
	button.add_theme_font_size_override("font_size", 20)
	return button

func _t(key: String, values: Dictionary = {}) -> String:
	return Localization.text(key, values)


func _entry_details(entry: Dictionary) -> String:
	var codes: PackedStringArray = []
	for code: Variant in entry.get("languages", []):
		codes.append(str(code).to_upper())
	return _t("catalog.details", {
		"mode": _t("catalog.mode." + str(entry.get("playerMode", "one"))),
		"languages": ", ".join(codes),
	})


func _source_name(entry: Dictionary) -> String:
	var url := str(entry.get("source_url", ""))
	var parts := url.trim_prefix("https://").trim_prefix("http://").split("/")
	var origin := parts[0] if not parts.is_empty() else ""
	if origin in ["raw.githubusercontent.com", "github.com"] and parts.size() >= 3:
		origin = "github.com/" + parts[1] + "/" + parts[2]
	var title := str(entry.get("source_title", ""))
	return title + " · " + origin if not title.is_empty() else origin

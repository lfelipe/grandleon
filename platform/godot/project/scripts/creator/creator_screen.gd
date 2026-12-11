# SPDX-License-Identifier: MIT
extends Control

const ProjectLibrary = preload("res://scripts/creator/project_library.gd")
const CampaignReadiness = preload("res://scripts/creator/campaign_readiness.gd")
const PortableCampaignExporter = preload("res://scripts/creator/portable_campaign_exporter.gd")
const DocumentTransfer = preload("res://scripts/creator/document_transfer.gd")
const StandaloneExporter = preload("res://scripts/creator/standalone_exporter.gd")
const ConsoleBuilder = preload("res://scripts/creator/console_builder.gd")

var library
var portable_campaign_exporter
var document_transfer: Node
var export_campaign_button: Button
var standalone_exporter
var console_builder
var project_list: VBoxContainer
var status_label: Label
var first_button: Button
var language_select: OptionButton
var project_filter: LineEdit
var project_sort_select: OptionButton
var project_sort_mode := "recent"
var project_buttons: Dictionary = {}
var project_campaign_selects: Dictionary = {}
var project_notice_labels: Dictionary = {}
var migration_layer: Control
var migration_body: Label
var migration_confirm_button: Button
var migration_cancel_button: Button
var migration_project_id := ""
var migration_continue := Callable()
var pending_import: Dictionary = {}
var new_campaign_layer: Control
var new_campaign_title: LineEdit
var new_campaign_feedback: Label
var new_campaign_create_button: Button
var new_campaign_blank_button: Button
var project_actions_layer: Control
var project_actions_title: Label
var project_actions_first_button: Button
var project_actions_dismiss_backup_button: Button
var project_actions_id := ""
var project_actions_name := ""
var delete_project_layer: Control
var delete_project_body: Label
var delete_project_confirm_button: Button
var delete_project_cancel_button: Button
var delete_project_id := ""
var delete_project_name := ""
var export_layer: Control
var export_title: Label
var export_meta_label: Label
var export_warning_label: Label
var export_status_label: Label
var export_first_button: Button
var export_campaign_select: OptionButton
var export_linux_button: Button
var export_nintendo_64_button: Button
var export_playstation_button: Button
var export_review_button: Button
var export_open_folder_button: Button
var export_settings_button: Button
var export_last_output_dir := ""
var export_return_scene := ""
var export_last_elapsed := -1
var export_project_id := ""
var export_project_name := ""
var export_campaign_id := ""
var rename_layer: Control
var rename_input: LineEdit
var rename_feedback: Label
var rename_project_id := ""
var import_layer: Control
var import_list: VBoxContainer
var import_status_label: Label
var import_buttons: Array[Button] = []
var import_open_button: Button
var import_refresh_button: Button
var import_dialog: FileDialog
var hub_actions_panel: PanelContainer
var hub_projects_panel: PanelContainer
var hub_actions: BoxContainer
var hub_actions_title: Label
var hub_home_button: Button
var hub_hint: Label
var hub_explanation: Label
var screenshot_path := ""
var screenshot_frames := -1


func _ready() -> void:
	if OS.has_feature("android"): OS.low_processor_usage_mode = true
	_fit_mobile_canvas()
	get_viewport().size_changed.connect(_fit_mobile_canvas)
	PCNavigation.set_ui_button_bridge(true)
	_parse_arguments()
	if library == null:
		library = ProjectLibrary.new()
	portable_campaign_exporter = PortableCampaignExporter.new(library)
	document_transfer = DocumentTransfer.new()
	add_child(document_transfer)
	document_transfer.completed.connect(func(): _set_export_status(_t("creator.export.saved"), false))
	document_transfer.failed.connect(func(): _set_export_status(_t("creator.export.error.storage_error"), true))
	document_transfer.cancelled.connect(func(): _set_export_status(_t("creator.export.cancelled"), false))
	standalone_exporter = StandaloneExporter.new(library)
	console_builder = ConsoleBuilder.new(library)
	_build_interface()
	_refresh_projects()
	if first_button != null:
		first_button.grab_focus()
	if CreatorContext.hub_action == "export":
		CreatorContext.hub_action = ""
		export_return_scene = CreatorContext.hub_return_scene if CreatorContext.get("hub_return_scene") else ("res://first_battle.tscn" if CreatorContext.guided_workflow else "res://campaign_editor.tscn")
		if "hub_return_scene" in CreatorContext:
			CreatorContext.hub_return_scene = ""
		var loaded: Dictionary = library.load_source(CreatorContext.project_id)
		if bool(loaded.get("ok", false)):
			_open_export_center(CreatorContext.project_id, str(loaded.project.get("title", "")))
	elif not CreatorContext.project_id.is_empty() and project_buttons.has(CreatorContext.project_id):
		_focus_project(CreatorContext.project_id)


func _process(_delta: float) -> void:
	if console_builder != null and console_builder.busy():
		var build: Dictionary = console_builder.poll()
		if not bool(build.get("running", false)):
			export_last_elapsed = -1
			_finish_console_export(build)
		else:
			var elapsed := int(build.get("elapsed_seconds", 0))
			if elapsed != export_last_elapsed:
				export_last_elapsed = elapsed
				var target_title := "NINTENDO 64 ROM" if str(build.get("target", "")) == "nintendo64" else "PLAYSTATION BIN / CUE"
				_set_export_status("%s (%ds)" % [_t("creator.export.console_working", {"target": target_title}), elapsed], false)
	if screenshot_frames > 0:
		screenshot_frames -= 1
	elif screenshot_frames == 0:
		screenshot_frames = -1
		get_viewport().get_texture().get_image().save_png(screenshot_path)
		get_tree().quit()


func _exit_tree() -> void:
	DocumentTransfer.discard_staged(pending_import)


func _unhandled_input(event: InputEvent) -> void:
	if event.is_action_pressed("ui_cancel"):
		var viewport := get_viewport()
		if migration_layer != null and migration_layer.visible:
			_close_migration()
		elif delete_project_layer != null and delete_project_layer.visible:
			_close_delete_project()
		elif new_campaign_layer != null and new_campaign_layer.visible:
			_close_new_campaign()
		elif export_layer != null and export_layer.visible and console_builder != null and console_builder.busy():
			_set_export_status("BUILD IN PROGRESS  /  WAIT FOR THE CONSOLE ARTIFACT", false)
		elif export_layer != null and export_layer.visible:
			_close_export_center()
		elif project_actions_layer != null and project_actions_layer.visible:
			_close_project_actions()
		elif rename_layer != null and rename_layer.visible:
			_close_rename()
		elif import_layer != null and import_layer.visible:
			_close_import()
		else:
			_open_home()
		if viewport != null: viewport.set_input_as_handled()


func _parse_arguments() -> void:
	for argument: String in OS.get_cmdline_user_args():
		if argument.begins_with("--creator-screenshot="):
			screenshot_path = argument.trim_prefix("--creator-screenshot=")
			screenshot_frames = 12
		elif argument.begins_with("--creator-screenshot-frames="):
			screenshot_frames = int(argument.trim_prefix("--creator-screenshot-frames="))


func _build_interface() -> void:
	_fit_mobile_canvas()
	var background := ColorRect.new()
	background.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	background.color = Color("07111b")
	background.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(background)

	var header := Label.new()
	header.name = "CreatorHeading"
	header.text = _t("creator.header")
	header.position = Vector2(80, 54)
	header.size = Vector2(1760, 54)
	header.add_theme_font_size_override("font_size", 24)
	header.add_theme_color_override("font_color", Color("69d9ff"))
	add_child(header)
	language_select = OptionButton.new()
	language_select.position = Vector2(1500, 52)
	language_select.size = Vector2(340, 56)
	if OS.has_feature("android"):
		language_select.position = Vector2(1420, 32)
		language_select.size.x = 420
	language_select.add_theme_font_size_override("font_size", 17)
	language_select.tooltip_text = _t("language.label")
	var current_language := Localization.current_language()
	for language: Dictionary in Localization.available_languages():
		language_select.add_item(str(language.native_name))
		var item_index := language_select.item_count - 1
		language_select.set_item_metadata(item_index, str(language.code))
		if str(language.code) == current_language:
			language_select.select(item_index)
	language_select.item_selected.connect(_select_language)
	add_child(language_select)

	var title := Label.new()
	title.name = "CreatorTitle"
	title.text = _t("creator.title")
	title.position = Vector2(80, 112)
	title.size = Vector2(1760, 72)
	title.add_theme_font_size_override("font_size", 44)
	title.add_theme_color_override("font_color", Color("f2f7f9"))
	add_child(title)

	var explanation := Label.new()
	hub_explanation = explanation
	explanation.text = _t("creator.explanation")
	explanation.position = Vector2(84, 190)
	explanation.size = Vector2(1700, 70)
	if OS.has_feature("android"):
		explanation.position = Vector2(80, 176)
		explanation.size = Vector2(1760, 108)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	explanation.add_theme_font_size_override("font_size", 19)
	explanation.add_theme_color_override("font_color", Color("a9bdc9"))
	add_child(explanation)

	var actions_panel := PanelContainer.new()
	actions_panel.set_meta("mobile_keep_contents", true)
	hub_actions_panel = actions_panel
	actions_panel.position = Vector2(80, 280)
	actions_panel.size = Vector2(560, 650)
	if OS.has_feature("android"):
		actions_panel.position.y = 310
		actions_panel.size.y = 700
	actions_panel.add_theme_stylebox_override(
		"panel", _panel(Color("0c1d29"), 18, Color(0.20, 0.62, 0.78, 0.35))
	)
	add_child(actions_panel)
	actions_panel.resized.connect(_place_compact_project_list)
	var actions := BoxContainer.new()
	actions.vertical = true
	hub_actions = actions
	actions.add_theme_constant_override("separation", 18)
	actions_panel.add_child(actions)
	var actions_title := _label(_t("creator.create.heading"), 18, Color("69d9ff"))
	actions.add_child(actions_title)
	hub_actions_title = actions_title
	var campaign := _button(_t("creator.new_campaign"))
	campaign.tooltip_text = _t("creator.new_campaign.help")
	campaign.pressed.connect(_open_new_campaign)
	actions.add_child(campaign)
	first_button = campaign
	import_open_button = _button(_t("creator.import_project"))
	import_open_button.tooltip_text = _t("creator.import_project.help")
	import_open_button.pressed.connect(_open_import)
	actions.add_child(import_open_button)
	var home := _button(_t("creator.main_menu"))
	hub_home_button = home
	home.pressed.connect(_open_home)
	actions.add_child(home)
	var hint := _label(
		_t("creator.mobile_hint" if OS.has_feature("android") else "creator.controls_hint"),
		16, Color("718896")
	)
	hint.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	hint.custom_minimum_size.y = 86
	actions.add_child(hint)
	hub_hint = hint

	var projects_panel := PanelContainer.new()
	hub_projects_panel = projects_panel
	projects_panel.position = Vector2(680, 280)
	projects_panel.size = Vector2(1160, 650)
	if OS.has_feature("android"):
		projects_panel.position.y = 310
		projects_panel.size.y = 700
	projects_panel.add_theme_stylebox_override(
		"panel", _panel(Color("0c1d29"), 18, Color(0.20, 0.62, 0.78, 0.35))
	)
	add_child(projects_panel)
	var projects_column := VBoxContainer.new()
	projects_column.add_theme_constant_override("separation", 12)
	projects_panel.add_child(projects_column)
	projects_column.add_child(_label(_t("creator.projects.heading"), 18, Color("69d9ff")))
	var filter_row := HBoxContainer.new()
	filter_row.add_theme_constant_override("separation", 10)
	projects_column.add_child(filter_row)
	project_filter = LineEdit.new()
	project_filter.placeholder_text = "SEARCH PROJECTS"
	project_filter.clear_button_enabled = true
	project_filter.custom_minimum_size = Vector2(0 if OS.has_feature("android") else 790, 54)
	project_filter.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	project_filter.add_theme_font_size_override("font_size", 18)
	project_filter.text_changed.connect(_filter_projects)
	filter_row.add_child(project_filter)
	project_sort_select = OptionButton.new()
	project_sort_select.custom_minimum_size = Vector2(220, 54)
	project_sort_select.add_theme_font_size_override("font_size", 17)
	project_sort_select.add_item("RECENT")
	project_sort_select.set_item_metadata(0, "recent")
	project_sort_select.add_item("A – Z")
	project_sort_select.set_item_metadata(1, "name")
	project_sort_select.item_selected.connect(_select_project_sort)
	filter_row.add_child(project_sort_select)
	var scroll := ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	projects_column.add_child(scroll)
	project_list = VBoxContainer.new()
	project_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	project_list.add_theme_constant_override("separation", 10)
	scroll.add_child(project_list)
	status_label = _label(_t("creator.status.ready"), 17, Color("a9bdc9"))
	status_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	status_label.custom_minimum_size.y = 64
	projects_column.add_child(status_label)
	_build_new_campaign_layer()
	_build_project_actions_layer()
	_build_delete_project_layer()
	_build_export_layer()
	_build_rename_layer()
	_build_import_layer()
	_build_import_dialog()
	_build_migration_layer()
	_fit_mobile_canvas()


func _build_migration_layer() -> void:
	migration_layer = Control.new()
	migration_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	migration_layer.visible = false
	migration_layer.z_index = 40
	add_child(migration_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.01, 0.02, 0.035, 0.88)
	migration_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.set_anchors_and_offsets_preset(Control.PRESET_CENTER)
	panel.position = Vector2(-550, -330)
	panel.size = Vector2(1100, 660)
	panel.add_theme_stylebox_override("panel", _panel(Color("0c1d29"), 22, Color("69d9ff")))
	migration_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 20)
	panel.add_child(column)
	column.add_child(_label(_t("creator.migration.title"), 34, Color("f2f7f9")))
	var scroll := ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	column.add_child(scroll)
	migration_body = _label("", 24, Color("a9bdc9"))
	migration_body.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	migration_body.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.add_child(migration_body)
	var actions := BoxContainer.new()
	actions.set_meta("mobile_wrap_actions", true)
	actions.add_theme_constant_override("separation", 18)
	column.add_child(actions)
	migration_confirm_button = _button(_t("creator.migration.confirm"))
	migration_confirm_button.custom_minimum_size.x = 0
	migration_confirm_button.pressed.connect(_confirm_migration)
	actions.add_child(migration_confirm_button)
	migration_cancel_button = _button(_t("common.cancel"))
	migration_cancel_button.custom_minimum_size.x = 0
	migration_cancel_button.pressed.connect(_close_migration)
	actions.add_child(migration_cancel_button)


func _request_migration(project_id: String, migration: Dictionary, continuation: Callable) -> void:
	migration_project_id = project_id
	migration_continue = continuation
	var paragraphs: PackedStringArray = [_t("creator.migration.help")]
	for step: Dictionary in migration.get("steps", []):
		paragraphs.append(_t(str(step.message_key)))
	paragraphs.append(_t("creator.migration.backup"))
	migration_body.text = "\n\n".join(paragraphs)
	migration_layer.visible = true
	migration_cancel_button.grab_focus()


func _close_migration(restore_focus := true) -> void:
	var project_id := migration_project_id
	DocumentTransfer.discard_staged(pending_import)
	pending_import = {}
	migration_layer.visible = false
	migration_project_id = ""
	migration_continue = Callable()
	if not restore_focus: return
	if project_id.is_empty():
		_focus_import_inbox_now()
	else:
		_focus_project_now(project_id)


func _confirm_migration() -> void:
	var project_id := migration_project_id
	var continuation := migration_continue
	var staged := pending_import
	pending_import = {}
	_close_migration(false)
	if not staged.is_empty():
		_import_staged_project(staged)
		return
	if project_id.is_empty():
		if continuation.is_valid(): continuation.call()
		return
	var loaded := _prepare_project_open(project_id, Callable(), true)
	if loaded.ok and continuation.is_valid():
		continuation.call()


func _build_new_campaign_layer() -> void:
	new_campaign_layer = Control.new()
	new_campaign_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	new_campaign_layer.visible = false
	new_campaign_layer.z_index = 20
	add_child(new_campaign_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.01, 0.02, 0.035, 0.88)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	new_campaign_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(410, 190)
	panel.size = Vector2(1100, 700)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0c1d29"), 22, Color("69d9ff"))
	)
	new_campaign_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 18)
	panel.add_child(column)
	column.add_child(_label(_t("first_battle.new_heading"), 18, Color("69d9ff")))
	column.add_child(_label(_t("first_battle.new_question"), 38, Color("f2f7f9")))
	var explanation := _label(
		_t("first_battle.new_help"),
		19,
		Color("a9bdc9")
	)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	explanation.custom_minimum_size.y = 86
	column.add_child(explanation)
	column.add_child(_label(_t("first_battle.new_name"), 16, Color("69d9ff")))
	new_campaign_title = LineEdit.new()
	new_campaign_title.text = _t("first_battle.new_default")
	new_campaign_title.placeholder_text = _t("first_battle.new_default")
	new_campaign_title.max_length = 160
	new_campaign_title.custom_minimum_size = Vector2(980, 72)
	new_campaign_title.add_theme_font_size_override("font_size", 25)
	new_campaign_title.text_submitted.connect(_create_named_campaign_from_text)
	column.add_child(new_campaign_title)
	var guidance := _label(
		_t("first_battle.new_steps"),
		18,
		Color("72e08f")
	)
	guidance.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(guidance)
	new_campaign_feedback = _label("", 17, Color("ff7a83"))
	new_campaign_feedback.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	new_campaign_feedback.visible = false
	column.add_child(new_campaign_feedback)
	var actions := HBoxContainer.new()
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	new_campaign_create_button = _button(_t("first_battle.new_create"))
	new_campaign_create_button.custom_minimum_size = Vector2(400, 82)
	new_campaign_create_button.pressed.connect(_create_named_campaign)
	actions.add_child(new_campaign_create_button)
	new_campaign_blank_button = _button("BLANK PROJECT")
	new_campaign_blank_button.custom_minimum_size = Vector2(280, 82)
	new_campaign_blank_button.tooltip_text = "Start from an empty project with no starter heroes, maps, or campaigns."
	new_campaign_blank_button.pressed.connect(_create_empty_project)
	actions.add_child(new_campaign_blank_button)
	var cancel := _button(_t("common.back"))
	cancel.custom_minimum_size = Vector2(220, 82)
	cancel.pressed.connect(_close_new_campaign)
	actions.add_child(cancel)


func _build_project_actions_layer() -> void:
	project_actions_layer = Control.new()
	project_actions_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	project_actions_layer.visible = false
	project_actions_layer.z_index = 20
	add_child(project_actions_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.01, 0.02, 0.035, 0.86)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	project_actions_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(530, 60)
	panel.size = Vector2(860, 960)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0c1d29"), 22, Color("69d9ff"))
	)
	project_actions_layer.add_child(panel)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	panel.add_child(scroll)
	var column := VBoxContainer.new()
	column.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	column.add_theme_constant_override("separation", 10)
	scroll.add_child(column)
	column.add_child(_label(_t("creator.project_options.heading"), 18, Color("69d9ff")))
	project_actions_title = _label("CAMPAIGN", 34, Color("f2f7f9"))
	project_actions_title.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	project_actions_title.custom_minimum_size.y = 56
	column.add_child(project_actions_title)
	project_actions_first_button = _button(_t("creator.project_options.outline"))
	project_actions_first_button.custom_minimum_size.y = 68
	project_actions_first_button.pressed.connect(_campaign_selected_project)
	column.add_child(project_actions_first_button)
	var settings := _button(_t("creator.project_options.settings"))
	settings.custom_minimum_size.y = 68
	settings.pressed.connect(_settings_selected_project)
	column.add_child(settings)
	var army := _button(_t("creator.project_options.army"))
	army.custom_minimum_size.y = 68
	army.pressed.connect(_army_selected_project)
	column.add_child(army)
	var translations := _button(_t("creator.project_options.translations"))
	translations.custom_minimum_size.y = 68
	translations.pressed.connect(_translations_selected_project)
	column.add_child(translations)
	var rename := _button(_t("creator.project_options.rename"))
	rename.custom_minimum_size.y = 68
	rename.pressed.connect(_rename_selected_project)
	column.add_child(rename)
	var duplicate := _button(_t("creator.project_options.copy"))
	duplicate.custom_minimum_size.y = 68
	duplicate.pressed.connect(_duplicate_selected_project)
	column.add_child(duplicate)
	var export := _button(_t("creator.project_options.export"))
	export.custom_minimum_size.y = 68
	export.pressed.connect(_export_selected_project)
	column.add_child(export)
	project_actions_dismiss_backup_button = _button("CLEAR OLD MIGRATION BACKUP")
	project_actions_dismiss_backup_button.custom_minimum_size.y = 64
	project_actions_dismiss_backup_button.visible = false
	project_actions_dismiss_backup_button.pressed.connect(_dismiss_selected_migration_backup)
	column.add_child(project_actions_dismiss_backup_button)
	var delete_btn := _button("DELETE PROJECT")
	delete_btn.custom_minimum_size.y = 68
	delete_btn.add_theme_color_override("font_color", Color("ff9fa6"))
	delete_btn.pressed.connect(_request_delete_selected_project)
	column.add_child(delete_btn)
	var back := _button(_t("common.back"))
	back.custom_minimum_size.y = 68
	back.pressed.connect(_close_project_actions)
	column.add_child(back)


func _build_delete_project_layer() -> void:
	delete_project_layer = Control.new()
	delete_project_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	delete_project_layer.visible = false
	delete_project_layer.z_index = 45
	add_child(delete_project_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.01, 0.02, 0.035, 0.9)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	delete_project_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(460, 290)
	panel.size = Vector2(1000, 440)
	panel.add_theme_stylebox_override("panel", _panel(Color("0c1d29"), 22, Color("ff7a83")))
	delete_project_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 18)
	panel.add_child(column)
	column.add_child(_label("DELETE PROJECT", 26, Color("ff7a83")))
	delete_project_body = _label("", 20, Color("dbe8ee"))
	delete_project_body.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	delete_project_body.size_flags_vertical = Control.SIZE_EXPAND_FILL
	column.add_child(delete_project_body)
	var actions := HBoxContainer.new()
	actions.add_theme_constant_override("separation", 16)
	column.add_child(actions)
	delete_project_confirm_button = _button("DELETE PERMANENTLY")
	delete_project_confirm_button.custom_minimum_size = Vector2(420, 76)
	delete_project_confirm_button.add_theme_color_override("font_color", Color("ff9fa6"))
	delete_project_confirm_button.pressed.connect(_confirm_delete_project)
	actions.add_child(delete_project_confirm_button)
	delete_project_cancel_button = _button(_t("common.cancel"))
	delete_project_cancel_button.custom_minimum_size = Vector2(320, 76)
	delete_project_cancel_button.pressed.connect(_close_delete_project)
	actions.add_child(delete_project_cancel_button)


func _build_export_layer() -> void:
	export_layer = Control.new()
	export_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	export_layer.visible = false
	export_layer.z_index = 30
	add_child(export_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.01, 0.02, 0.035, 0.9)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	export_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(340, 90)
	panel.size = Vector2(1240, 900)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0c1d29"), 22, Color("69d9ff"))
	)
	export_layer.add_child(panel)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	panel.add_child(scroll)
	var column := VBoxContainer.new()
	column.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	column.add_theme_constant_override("separation", 12)
	scroll.add_child(column)
	column.add_child(_label(_t("creator.export.heading"), 18, Color("69d9ff")))
	export_title = _label("CAMPAIGN", 34, Color("f2f7f9"))
	export_title.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	export_title.custom_minimum_size.y = 48
	column.add_child(export_title)
	export_meta_label = _label("", 16, Color("a9bdc9"))
	export_meta_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(export_meta_label)
	export_warning_label = _label("", 17, Color("ffca63"))
	export_warning_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	export_warning_label.visible = false
	column.add_child(export_warning_label)
	var explanation := _label(
		_t("creator.export.explanation"),
		18,
		Color("a9bdc9")
	)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	explanation.custom_minimum_size.y = 50
	column.add_child(explanation)
	var campaign_row := HBoxContainer.new()
	campaign_row.add_theme_constant_override("separation", 14)
	column.add_child(campaign_row)
	var campaign_label := _label(_t("creator.export.starting"), 15, Color("69d9ff"))
	campaign_label.custom_minimum_size = Vector2(230, 54)
	campaign_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	campaign_row.add_child(campaign_label)
	export_campaign_select = OptionButton.new()
	export_campaign_select.custom_minimum_size = Vector2(0, 54)
	export_campaign_select.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	export_campaign_select.add_theme_font_size_override("font_size", 18)
	export_campaign_select.tooltip_text = "Choose the campaign a built game starts. The portable project keeps every campaign."
	export_campaign_select.item_selected.connect(_select_export_campaign)
	campaign_row.add_child(export_campaign_select)
	export_first_button = _button(
		_t("creator.export.source")
	)
	export_first_button.custom_minimum_size.y = 92
	export_first_button.pressed.connect(_export_portable_from_center)
	column.add_child(export_first_button)
	export_campaign_button = _button(_t("creator.export.campaign"))
	export_campaign_button.custom_minimum_size.y = 92
	export_campaign_button.pressed.connect(_export_campaign_from_center)
	column.add_child(export_campaign_button)
	export_linux_button = _button("PC GAME  /  CHECKING PLAYER SHELL")
	export_linux_button.custom_minimum_size.y = 92
	export_linux_button.pressed.connect(_export_linux_from_center)
	column.add_child(export_linux_button)
	export_nintendo_64_button = _button(
		_t("creator.export.console_missing", {"target": "NINTENDO 64 ROM"})
	)
	export_nintendo_64_button.custom_minimum_size.y = 92
	export_nintendo_64_button.disabled = true
	export_nintendo_64_button.pressed.connect(_start_console_export.bind("nintendo64"))
	column.add_child(export_nintendo_64_button)
	export_playstation_button = _button(
		_t("creator.export.console_missing", {"target": "PLAYSTATION BIN / CUE"})
	)
	export_playstation_button.custom_minimum_size.y = 92
	export_playstation_button.disabled = true
	export_playstation_button.pressed.connect(_start_console_export.bind("playstation"))
	column.add_child(export_playstation_button)
	export_status_label = _label("CHOOSE A FORMAT", 17, Color("72e08f"))
	export_status_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	export_status_label.custom_minimum_size.y = 50
	column.add_child(export_status_label)
	var utility_row := HBoxContainer.new()
	utility_row.add_theme_constant_override("separation", 12)
	column.add_child(utility_row)
	export_review_button = _button("REVIEW & FIX CAMPAIGN")
	export_review_button.custom_minimum_size = Vector2(0, 64)
	export_review_button.visible = false
	export_review_button.pressed.connect(_open_review_from_export)
	utility_row.add_child(export_review_button)
	export_settings_button = _button("GAME SETTINGS")
	export_settings_button.custom_minimum_size = Vector2(0, 64)
	export_settings_button.visible = false
	export_settings_button.pressed.connect(_open_settings_from_export)
	utility_row.add_child(export_settings_button)
	export_open_folder_button = _button("OPEN EXPORT FOLDER")
	export_open_folder_button.custom_minimum_size = Vector2(0, 64)
	export_open_folder_button.visible = false
	export_open_folder_button.pressed.connect(_open_last_export_folder)
	utility_row.add_child(export_open_folder_button)
	var back := _button("BACK")
	back.custom_minimum_size.y = 68
	back.pressed.connect(_close_export_center)
	column.add_child(back)


func _open_new_campaign() -> void:
	new_campaign_title.text = _t("first_battle.new_default")
	if new_campaign_feedback != null:
		new_campaign_feedback.text = ""
		new_campaign_feedback.visible = false
	new_campaign_layer.visible = true
	new_campaign_title.grab_focus()
	new_campaign_title.select_all()


func _close_new_campaign() -> void:
	new_campaign_layer.visible = false
	if first_button != null and first_button.is_inside_tree():
		first_button.call_deferred("grab_focus")


func _create_named_campaign_from_text(_value: String) -> void:
	_create_named_campaign()


func _create_named_campaign(open_editor := true) -> void:
	_create_campaign_from(
		"res://content/templates/starter_campaign.json",
		new_campaign_title.text,
		open_editor
	)


func _create_empty_project(open_editor := true) -> void:
	_create_campaign_from(
		"res://content/templates/blank_project.json",
		new_campaign_title.text,
		open_editor
	)


func _set_new_campaign_error(message: String) -> void:
	_set_status(message, true)
	if new_campaign_feedback != null:
		new_campaign_feedback.text = message
		new_campaign_feedback.visible = true


func _create_campaign_from(template_path: String, title: String, open_editor: bool) -> void:
	var clean_title := title.strip_edges()
	if clean_title.is_empty():
		_set_new_campaign_error("GIVE THE CAMPAIGN A NAME")
		new_campaign_title.grab_focus()
		return
	var source := FileAccess.get_file_as_string(template_path)
	if source.is_empty():
		_set_new_campaign_error("PROJECT TEMPLATE IS NOT AVAILABLE")
		return
	var created: Dictionary = library.create_project(clean_title, source)
	if not created.ok:
		_set_new_campaign_error("CREATE FAILED  /  %s" % created.message)
		new_campaign_title.grab_focus()
		return
	new_campaign_layer.visible = false
	_refresh_projects()
	_set_status("CREATED  /  %s  /  READY TO EDIT" % clean_title, false)
	if not open_editor:
		_focus_project(str(created.id))
		return
	CreatorContext.open_project(str(created.id))
	var created_project: Variant = JSON.parse_string(str(created.get("source", "{}")))
	if created_project is Dictionary and not created_project.get("campaigns", []).is_empty():
		CreatorContext.guided_workflow = true
		get_tree().change_scene_to_file("res://first_battle.tscn")
	else:
		get_tree().change_scene_to_file("res://map_editor.tscn")


func _open_project_actions(project_id: String, title: String) -> void:
	var loaded := _prepare_project_open(project_id, _open_project_actions.bind(project_id, title))
	if not loaded.ok:
		return
	title = str(loaded.project.get("title", title))
	project_actions_id = project_id
	project_actions_name = title
	project_actions_title.text = title
	if project_actions_dismiss_backup_button != null:
		var inspected: Dictionary = library.inspect_source(project_id)
		var has_old_backup := str(inspected.get("migration", {}).get("status", "")) == "previously_completed"
		project_actions_dismiss_backup_button.visible = has_old_backup
	project_actions_layer.visible = true
	project_actions_first_button.grab_focus()


func _dismiss_selected_migration_backup() -> void:
	if project_actions_id.is_empty():
		return
	var cleared: Dictionary = library.dismiss_migration_backup(project_actions_id)
	if not cleared.ok:
		_set_status("BACKUP CLEANUP FAILED  /  %s" % str(cleared.get("message", "")), true)
		return
	project_actions_dismiss_backup_button.visible = false
	_refresh_projects()
	_set_status("MIGRATION RECOVERY COPY REMOVED", false)


func _request_delete_selected_project() -> void:
	if project_actions_id.is_empty():
		return
	delete_project_id = project_actions_id
	delete_project_name = project_actions_name
	project_actions_layer.visible = false
	delete_project_body.text = (
		"Delete “%s” from this library?\n\nThis removes the editable project folder permanently. "
		+ "Export an editable backup first if you may want it later."
	) % delete_project_name
	delete_project_layer.visible = true
	delete_project_cancel_button.grab_focus()


func _close_delete_project() -> void:
	delete_project_layer.visible = false
	delete_project_id = ""
	delete_project_name = ""
	if not project_actions_id.is_empty():
		project_actions_layer.visible = true
		project_actions_first_button.call_deferred("grab_focus")


func _confirm_delete_project() -> void:
	var target_id := delete_project_id
	var target_name := delete_project_name
	delete_project_layer.visible = false
	delete_project_id = ""
	delete_project_name = ""
	project_actions_id = ""
	project_actions_name = ""
	var deleted: Dictionary = library.delete_project(target_id)
	if not deleted.ok:
		_set_status("DELETE FAILED  /  %s" % str(deleted.get("message", "")), true)
		return
	if CreatorContext.project_id == target_id:
		CreatorContext.clear()
	_refresh_projects()
	_set_status("DELETED PROJECT  /  %s" % target_name, false)
	if first_button != null and first_button.is_inside_tree():
		first_button.call_deferred("grab_focus")


func _close_project_actions() -> void:
	project_actions_layer.visible = false
	var project_id := project_actions_id
	project_actions_id = ""
	project_actions_name = ""
	_focus_project(project_id)


func _rename_selected_project() -> void:
	var project_id := project_actions_id
	var title := project_actions_name
	project_actions_layer.visible = false
	_open_rename(project_id, title)


func _campaign_selected_project() -> void:
	var project_id := project_actions_id
	project_actions_layer.visible = false
	project_actions_id = ""
	project_actions_name = ""
	_edit_campaign(project_id)


func _army_selected_project() -> void:
	var project_id := project_actions_id
	project_actions_layer.visible = false
	project_actions_id = ""
	project_actions_name = ""
	_edit_army(project_id)


func _settings_selected_project() -> void:
	var project_id := project_actions_id
	if not _prepare_project_open(project_id, _settings_selected_project).ok:
		return
	project_actions_layer.visible = false
	project_actions_id = ""
	project_actions_name = ""
	CreatorContext.open_project(project_id)
	get_tree().change_scene_to_file("res://game_settings.tscn")


func _translations_selected_project() -> void:
	var project_id := project_actions_id
	if not _prepare_project_open(project_id, _translations_selected_project).ok:
		return
	project_actions_layer.visible = false
	project_actions_id = ""
	project_actions_name = ""
	CreatorContext.open_project(project_id)
	get_tree().change_scene_to_file("res://translations_editor.tscn")


func _duplicate_selected_project() -> void:
	var project_id := project_actions_id
	project_actions_layer.visible = false
	_duplicate_project(project_id)
	project_actions_id = ""
	project_actions_name = ""


func _export_selected_project() -> void:
	project_actions_layer.visible = false
	_open_export_center(project_actions_id, project_actions_name)


func _open_export_center(project_id: String, title: String) -> void:
	export_project_id = project_id
	export_project_name = title
	export_title.text = title
	export_last_output_dir = ""
	if export_review_button != null:
		export_review_button.visible = false
	if export_open_folder_button != null:
		export_open_folder_button.visible = false
	export_layer.visible = true
	_refresh_export_campaigns()
	_refresh_export_center()
	export_first_button.grab_focus()


func _refresh_export_center() -> void:
	var busy: bool = console_builder != null and bool(console_builder.busy())
	export_campaign_button.disabled = export_campaign_id.is_empty() or busy
	var loaded: Dictionary = library.load_source(export_project_id)
	if loaded.ok:
		var revision := str(loaded.project.get("contentRevision", "0.1.0"))
		var game_id := str(loaded.project.get("gameId", ""))
		if export_meta_label != null:
			export_meta_label.text = "CONTENT REVISION %s  ·  ID: %s" % [revision, game_id]
		var warnings: PackedStringArray = []
		if bool(loaded.project.get("invulnerableForTesting", false)):
			warnings.append("WARNING: Testing invulnerability is ON in Game Settings. Turn it off before sharing a finished game.")
		if library.has_unsupported_player_assets(export_project_id):
			warnings.append("NOTE: Project has files in assets/. Playable, PC, and Console exports use built-in art and sound.")
		if export_warning_label != null:
			export_warning_label.text = "\n".join(warnings)
			export_warning_label.visible = not warnings.is_empty()
		if export_settings_button != null:
			export_settings_button.visible = bool(loaded.project.get("invulnerableForTesting", false)) or not revision.is_empty()
	if OS.has_feature("android"):
		export_linux_button.disabled = true
		export_linux_button.text = _t("creator.export.pc_only")
		_refresh_console_export_availability()
		_set_export_status(_t("creator.export.choose"), false)
		return
	var available: Dictionary = standalone_exporter.availability()
	export_linux_button.disabled = not bool(available.ok) or export_campaign_id.is_empty() or busy
	if available.ok:
		export_linux_button.text = (
			"PC GAME  /  READY\nStandalone player build without creator tools or saves"
		)
	else:
		export_linux_button.text = (
			"PC GAME  /  PLAYER SHELL NOT INSTALLED\n%s" % str(available.get("message", "Install the full PC release to enable this target"))
		)
	export_linux_button.tooltip_text = str(available.message)
	_refresh_console_export_availability()
	_set_export_status(_t("creator.export.choose"), false)


func _refresh_export_campaigns() -> void:
	export_campaign_select.clear()
	export_campaign_id = ""
	var loaded: Dictionary = library.load_source(export_project_id)
	if not loaded.ok:
		export_campaign_select.add_item("PROJECT COULD NOT BE OPENED")
		export_campaign_select.disabled = true
		return
	var campaigns: Array = loaded.project.get("campaigns", [])
	var preferred_index := -1
	for value: Variant in campaigns:
		if not value is Dictionary:
			continue
		var campaign_id := str(value.get("id", ""))
		if campaign_id.is_empty():
			continue
		var mode := str(value.get("playerMode", "one"))
		var mode_label: String = str({
			"one": "1 PLAYER",
			"two": "2 PLAYERS",
			"choice": "1 OR 2 PLAYERS",
		}.get(mode, "PLAYABLE"))
		export_campaign_select.add_item("%s  /  %s" % [
			str(value.get("name", campaign_id)).to_upper(), mode_label,
		])
		export_campaign_select.set_item_metadata(
			export_campaign_select.item_count - 1, campaign_id
		)
		if campaign_id == CreatorContext.campaign_id:
			preferred_index = export_campaign_select.item_count - 1
	if export_campaign_select.item_count == 0:
		export_campaign_select.add_item("ADD A CAMPAIGN BEFORE BUILDING")
		export_campaign_select.disabled = true
		return
	export_campaign_select.disabled = export_campaign_select.item_count <= 1
	export_campaign_select.select(preferred_index if preferred_index >= 0 else 0)
	_select_export_campaign(export_campaign_select.selected)


func _select_export_campaign(index: int) -> void:
	if index < 0 or index >= export_campaign_select.item_count:
		export_campaign_id = ""
		return
	export_campaign_id = str(export_campaign_select.get_item_metadata(index))
	CreatorContext.choose_campaign(export_campaign_id)
	if export_layer.visible:
		var busy: bool = console_builder != null and bool(console_builder.busy())
		export_campaign_button.disabled = export_campaign_id.is_empty() or busy
		_refresh_linux_export_availability()
		_refresh_console_export_availability()
		_set_export_status("STARTING CAMPAIGN  /  %s" % export_campaign_select.get_item_text(index), false)


func _close_export_center() -> void:
	if console_builder != null and console_builder.busy():
		_set_export_status("BUILD IN PROGRESS  /  WAIT FOR THE CONSOLE ARTIFACT", false)
		return
	export_layer.visible = false
	var return_scene := export_return_scene
	export_return_scene = ""
	export_campaign_id = ""
	if not return_scene.is_empty():
		get_tree().change_scene_to_file(return_scene)
		return
	if not project_actions_id.is_empty():
		project_actions_layer.visible = true
		project_actions_first_button.call_deferred("grab_focus")
	else:
		_focus_project(export_project_id)


func _open_review_from_export() -> void:
	if export_project_id.is_empty():
		return
	CreatorContext.open_project(export_project_id)
	if not export_campaign_id.is_empty():
		CreatorContext.choose_campaign(export_campaign_id)
	CreatorContext.hub_action = "review"
	get_tree().change_scene_to_file("res://campaign_editor.tscn")


func _open_settings_from_export() -> void:
	if export_project_id.is_empty():
		return
	CreatorContext.open_project(export_project_id)
	if not export_campaign_id.is_empty():
		CreatorContext.choose_campaign(export_campaign_id)
	get_tree().change_scene_to_file("res://game_settings.tscn")


func _open_last_export_folder() -> void:
	if OS.has_feature("android") or export_last_output_dir.is_empty():
		return
	OS.shell_open(export_last_output_dir)


func _export_portable_from_center() -> void:
	var exported: Dictionary = library.export_project(export_project_id)
	if not exported.ok:
		_set_export_status("EXPORT FAILED  /  %s" % exported.message, true)
		return
	if OS.has_feature("android"):
		document_transfer.save_document(str(exported.path), str(exported.name))
		return
	export_last_output_dir = str(exported.path).get_base_dir()
	if export_open_folder_button != null:
		export_open_folder_button.visible = true
	if export_review_button != null:
		export_review_button.visible = false
	var archive_name := str(exported.name).to_upper()
	_set_export_status("READY  /  %s" % archive_name, false)
	_set_status("EXPORTED  /  %s" % archive_name, false)


func _export_linux_from_center() -> void:
	if OS.has_feature("android"): return
	export_linux_button.disabled = true
	_set_export_status("BUILDING PC GAME…", false)
	call_deferred("_build_linux_export")


func _build_linux_export() -> void:
	if export_project_id.is_empty():
		_set_export_status("BUILD FAILED  /  NO PROJECT SELECTED", true)
		_refresh_export_center()
		return
	var built: Dictionary = standalone_exporter.export_player(
		export_project_id, export_campaign_id
	)
	if not built.ok:
		var detail := _first_diagnostic_message(built.get("diagnostics", []))
		var message := str(built.message)
		if not detail.is_empty():
			message += "\n" + detail
		_set_export_status("BUILD FAILED  /  %s" % message, true)
		if export_review_button != null:
			export_review_button.visible = true
		_refresh_linux_export_availability()
		return
	export_last_output_dir = str(built.path).get_base_dir()
	if export_open_folder_button != null:
		export_open_folder_button.visible = true
	if export_review_button != null:
		export_review_button.visible = false
	var bundle_name := str(built.name).to_upper()
	_set_export_status("READY  /  %s  /  PLAYER-ONLY PC GAME" % bundle_name, false)
	_set_status("BUILT PC GAME  /  %s" % bundle_name, false)
	_refresh_linux_export_availability()


func _refresh_linux_export_availability() -> void:
	if OS.has_feature("android"):
		export_linux_button.disabled = true
		return
	var available: Dictionary = standalone_exporter.availability()
	export_linux_button.disabled = not bool(available.ok) or export_campaign_id.is_empty()
	export_linux_button.tooltip_text = str(available.message)


func _refresh_console_export_availability() -> void:
	for target: String in ["nintendo64", "playstation"]:
		var button := (
			export_nintendo_64_button if target == "nintendo64"
			else export_playstation_button
		)
		if OS.has_feature("android"):
			button.disabled = true
			button.text = _t("creator.export.console_pc_only", {"platform": "Nintendo 64" if target == "nintendo64" else "PlayStation"})
			continue
		var available: Dictionary = console_builder.probe(target)
		button.disabled = (
			not bool(available.ok)
			or console_builder.busy()
			or export_campaign_id.is_empty()
		)
		button.tooltip_text = str(available.get("message", ""))
		if target == "nintendo64" and available.ok and not export_campaign_id.is_empty():
			var loaded: Dictionary = library.load_source(export_project_id)
			if loaded.ok:
				var preflight := CampaignReadiness.nintendo64_limits(loaded.project, export_campaign_id)
				if not preflight.ok:
					button.tooltip_text = str(preflight.message)
		var title := "NINTENDO 64 ROM" if target == "nintendo64" else "PLAYSTATION BIN / CUE"
		if available.ok:
			button.text = _t("creator.export.console_installed", {"target": title, "version": available.version})
		else:
			match available.get("code", ""):
				"builder_not_installed":
					button.text = _t("creator.export.console_missing", {"target": title})
				"builder_incompatible":
					button.text = _t("creator.export.console_incompatible", {"target": title})
				_:
					button.text = _t("creator.export.console_invalid", {"target": title})


func _start_console_export(target: String) -> void:
	if OS.has_feature("android"): return
	if export_project_id.is_empty():
		_set_export_status("BUILD FAILED  /  NO PROJECT SELECTED", true)
		return
	var started: Dictionary = console_builder.start(
		target, export_project_id, export_campaign_id
	)
	if not started.ok:
		var detail := _first_diagnostic_message(started.get("diagnostics", []))
		var message := str(started.message).to_upper()
		if not detail.is_empty():
			message += "\n" + detail
		_set_export_status("BUILD FAILED  /  %s" % message, true)
		if export_review_button != null:
			export_review_button.visible = true
		_refresh_console_export_availability()
		return
	export_last_elapsed = 0
	export_first_button.disabled = true
	export_campaign_button.disabled = true
	export_campaign_select.disabled = true
	export_linux_button.disabled = true
	if export_review_button != null:
		export_review_button.visible = false
	_refresh_console_export_availability()
	_set_export_status(_t("creator.export.console_working", {"target": started.message}), false)


func _finish_console_export(result: Dictionary) -> void:
	export_first_button.disabled = false
	export_campaign_button.disabled = export_campaign_id.is_empty()
	export_campaign_select.disabled = export_campaign_select.item_count <= 1
	_refresh_linux_export_availability()
	_refresh_console_export_availability()
	if not result.ok:
		_set_export_status("BUILD FAILED  /  %s" % str(result.get("message", "UNKNOWN ERROR")).to_upper(), true)
		if export_review_button != null:
			export_review_button.visible = true
		return
	if result.has("path") and not str(result.path).is_empty() and not OS.has_feature("android"):
		export_last_output_dir = str(result.path).get_base_dir()
		if export_open_folder_button != null:
			export_open_folder_button.visible = true
	if export_review_button != null:
		export_review_button.visible = false
	var target := "NINTENDO 64 ROM" if str(result.target) == "nintendo64" else "PLAYSTATION BIN / CUE"
	var status := "READY  /  %s  /  %s" % [str(result.name).to_upper(), target]
	var warnings := PackedStringArray(result.get("warnings", []))
	if not warnings.is_empty():
		status += "\n\n" + "\n".join(warnings)
	_set_export_status(status, false)
	if not warnings.is_empty():
		export_status_label.add_theme_color_override("font_color", Color("ffca63"))
	_set_status("BUILT %s  /  %s" % [target, str(result.name).to_upper()], false)


func _set_export_status(message: String, failure: bool) -> void:
	export_status_label.text = message
	export_status_label.add_theme_color_override(
		"font_color", Color("ff7a83") if failure else Color("72e08f")
	)


func _build_rename_layer() -> void:
	rename_layer = Control.new()
	rename_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	rename_layer.visible = false
	rename_layer.z_index = 20
	add_child(rename_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.01, 0.02, 0.035, 0.82)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	rename_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(470, 280)
	panel.size = Vector2(980, 480)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0c1d29"), 18, Color("69d9ff"))
	)
	rename_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 18)
	panel.add_child(column)
	column.add_child(_label("RENAME PROJECT", 24, Color("69d9ff")))
	var explanation := _label(
		"The portable title changes. Stable project and game identifiers stay the same.",
		18, Color("a9bdc9")
	)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(explanation)
	rename_input = LineEdit.new()
	rename_input.max_length = 160
	rename_input.placeholder_text = "Project title"
	rename_input.custom_minimum_size = Vector2(850, 70)
	rename_input.add_theme_font_size_override("font_size", 23)
	rename_input.text_submitted.connect(_apply_rename_from_text)
	column.add_child(rename_input)
	rename_feedback = _label("", 17, Color("ff7a83"))
	rename_feedback.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	rename_feedback.visible = false
	column.add_child(rename_feedback)
	var actions := HBoxContainer.new()
	actions.add_theme_constant_override("separation", 16)
	column.add_child(actions)
	var apply := _button("SAVE TITLE")
	apply.custom_minimum_size = Vector2(380, 78)
	apply.pressed.connect(_apply_rename)
	actions.add_child(apply)
	var cancel := _button("CANCEL")
	cancel.custom_minimum_size = Vector2(300, 78)
	cancel.pressed.connect(_close_rename)
	actions.add_child(cancel)


func _build_import_dialog() -> void:
	import_dialog = FileDialog.new()
	import_dialog.title = "Import a Grandleon project"
	import_dialog.file_mode = FileDialog.FILE_MODE_OPEN_FILE
	import_dialog.access = FileDialog.ACCESS_FILESYSTEM
	import_dialog.filters = PackedStringArray([
		"*.grandleon.zip ; Grandleon project archives",
	])
	import_dialog.current_dir = library.import_directory()
	import_dialog.use_native_dialog = OS.has_feature("android")
	import_dialog.file_selected.connect(_import_project)
	import_dialog.canceled.connect(_focus_import_inbox)
	add_child(import_dialog)


func _build_import_layer() -> void:
	import_layer = Control.new()
	import_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	import_layer.visible = false
	import_layer.z_index = 20
	add_child(import_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.01, 0.02, 0.035, 0.88)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	import_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(390, 150)
	panel.size = Vector2(1140, 780)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0c1d29"), 18, Color("69d9ff"))
	)
	import_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 14)
	panel.add_child(column)
	column.add_child(_label("IMPORT PROJECT  /  INBOX", 24, Color("69d9ff")))
	var explanation := _label(
		(
			"Place .grandleon.zip files in this game's import inbox, then choose one below. "
			+ "Only archive names are shown; local paths and private settings never enter the project."
		),
		18,
		Color("a9bdc9")
	)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	explanation.custom_minimum_size.y = 64
	column.add_child(explanation)
	var scroll := ScrollContainer.new()
	scroll.custom_minimum_size.y = 360
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	column.add_child(scroll)
	import_list = VBoxContainer.new()
	import_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	import_list.add_theme_constant_override("separation", 10)
	scroll.add_child(import_list)
	import_status_label = _label("READY", 17, Color("a9bdc9"))
	import_status_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	import_status_label.custom_minimum_size.y = 34
	column.add_child(import_status_label)
	var actions := HBoxContainer.new()
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	import_refresh_button = _button("REFRESH")
	import_refresh_button.custom_minimum_size = Vector2(250, 76)
	import_refresh_button.pressed.connect(_refresh_import_inbox)
	actions.add_child(import_refresh_button)
	var browse := _button("BROWSE FILES")
	browse.custom_minimum_size = Vector2(280, 76)
	browse.pressed.connect(_open_import_dialog)
	actions.add_child(browse)
	if not OS.has_feature("android"):
		var open_inbox := _button("OPEN INBOX FOLDER")
		open_inbox.custom_minimum_size = Vector2(260, 76)
		open_inbox.pressed.connect(func(): OS.shell_open(library.import_directory()))
		actions.add_child(open_inbox)
	var cancel := _button("BACK")
	cancel.custom_minimum_size = Vector2(230, 76)
	cancel.pressed.connect(_close_import)
	actions.add_child(cancel)


func _create_starter() -> void:
	_create_from("res://content/templates/starter_campaign.json", "Untitled Adventure")


func _create_blank() -> void:
	_create_from("res://content/templates/blank_project.json", "Untitled Game")


func _create_from(template_path: String, title: String) -> void:
	var source := FileAccess.get_file_as_string(template_path)
	if source.is_empty():
		_set_status("PROJECT TEMPLATE IS NOT AVAILABLE", true)
		return
	var created: Dictionary = library.create_project(title, source)
	if not created.ok:
		_set_status("CREATE FAILED  /  %s" % created.message, true)
		return
	_set_status("CREATED  /  %s" % title, false)
	_refresh_projects()


func _refresh_projects() -> void:
	project_buttons.clear()
	project_campaign_selects.clear()
	project_notice_labels.clear()
	for child in project_list.get_children():
		child.queue_free()
	var projects: Array[Dictionary] = library.list_projects(project_sort_mode)
	if projects.is_empty():
		var empty := _label(
			"No campaigns yet. Choose New Campaign to make one you can play immediately.",
			20, Color("718896")
		)
		empty.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		project_list.add_child(empty)
		return
	var query := "" if project_filter == null else project_filter.text.strip_edges().to_lower()
	var matches := 0
	for project: Dictionary in projects:
		var title := str(project.get("title", "Untitled Game"))
		var game_id := str(project.get("game_id", ""))
		if not query.is_empty() and not title.to_lower().contains(query) and not game_id.to_lower().contains(query):
			continue
		matches += 1
		var entry := VBoxContainer.new()
		entry.add_theme_constant_override("separation", 8)
		project_list.add_child(entry)
		var project_source: Dictionary = project.get("project", {})
		var progress := _project_progress(project_source)
		var edit := _button(("%s\n%s" if OS.has_feature("android") else "CONTINUE CREATING  /  %s\n%s") % [title, progress])
		edit.disabled = not bool(project.get("readable", false))
		edit.custom_minimum_size = Vector2(0 if OS.has_feature("android") else 1040, 86)
		if OS.has_feature("android"):
			edit.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		edit.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		edit.pressed.connect(_edit_project.bind(str(project.id)))
		entry.add_child(edit)
		project_buttons[str(project.id)] = edit
		var notice_text := str(project.get("notice", ""))
		if not notice_text.is_empty():
			var notice_kind := str(project.get("notice_kind", ""))
			var notice_colour := Color("f4c66a")
			if notice_kind == "failure":
				notice_colour = Color("ff7a83")
			elif notice_kind == "completed":
				notice_colour = Color("72e08f")
			var notice := _label(notice_text, 16, notice_colour)
			notice.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
			notice.tooltip_text = notice_text
			entry.add_child(notice)
			project_notice_labels[str(project.id)] = notice
		if edit.disabled:
			edit.tooltip_text = str(project.get("reason", "This project cannot be opened."))
			if project.recovery.get("backup_available", false):
				var recover := _button(_t("creator.recovery.copy"))
				recover.tooltip_text = _t("creator.recovery.help")
				recover.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
				recover.set_meta("recover_project", str(project.id))
				recover.pressed.connect(_recover_project.bind(str(project.id)))
				entry.add_child(recover)
			continue
		var actions := HBoxContainer.new()
		actions.add_theme_constant_override("separation", 10)
		entry.add_child(actions)
		var choices := _project_campaign_choices(project_source)
		var campaign_select: OptionButton = null
		if choices.size() > 1:
			campaign_select = OptionButton.new()
			campaign_select.custom_minimum_size = Vector2(0 if OS.has_feature("android") else 390, 58)
			campaign_select.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			campaign_select.add_theme_font_size_override("font_size", 17)
			for choice: Dictionary in choices:
				var mode := str(choice.get("player_mode", "1P/2P"))
				campaign_select.add_item("%s  ·  %s" % [str(choice.name), mode])
				campaign_select.set_item_metadata(
					campaign_select.item_count - 1, str(choice.id)
				)
			campaign_select.disabled = edit.disabled
			actions.add_child(campaign_select)
			project_campaign_selects[str(project.id)] = campaign_select
		var play := _button(_t("creator.projects.test_selected" if campaign_select != null else "creator.projects.test"))
		play.custom_minimum_size = Vector2(0 if OS.has_feature("android") else (280 if campaign_select != null else 310), 58)
		play.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		if campaign_select != null:
			play.pressed.connect(_play_selected_project.bind(str(project.id), campaign_select))
		else:
			play.pressed.connect(_play_project.bind(str(project.id)))
		actions.add_child(play)
		var more := _button(_t("creator.projects.more"))
		more.custom_minimum_size = Vector2(0 if OS.has_feature("android") else (270 if campaign_select != null else 470), 58)
		more.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		more.pressed.connect(_open_project_actions.bind(str(project.id), title))
		actions.add_child(more)
	if matches == 0:
		var empty_match := _label(
			_t("creator.projects.no_match", {"query": project_filter.text.strip_edges()}),
			20, Color("718896")
		)
		empty_match.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		project_list.add_child(empty_match)


func _filter_projects(_value: String) -> void:
	_refresh_projects()


func _select_project_sort(index: int) -> void:
	if project_sort_select == null or index < 0 or index >= project_sort_select.item_count:
		return
	project_sort_mode = str(project_sort_select.get_item_metadata(index))
	_refresh_projects()


func _project_campaign_choices(project: Dictionary) -> Array[Dictionary]:
	var choices: Array[Dictionary] = []
	for value: Variant in project.get("campaigns", []):
		if not value is Dictionary:
			continue
		var campaign: Dictionary = value
		var campaign_id := str(campaign.get("id", ""))
		if campaign_id.is_empty():
			continue
		choices.append({
			"id": campaign_id,
			"name": str(campaign.get("name", campaign_id)),
			"player_mode": str(campaign.get("playerMode", "1P/2P")),
		})
	return choices


func _project_progress(project: Dictionary) -> String:
	if project.is_empty():
		return "NEEDS REPAIR"
	var maps: Array = project.get("maps", [])
	var campaigns: Array = project.get("campaigns", [])
	var dialogues: Array = project.get("dialogues", [])
	if campaigns.is_empty():
		return "EMPTY PROJECT  ·  START WITH A MAP"
	var battles := 0
	for campaign_value: Variant in campaigns:
		if not campaign_value is Dictionary:
			continue
		var flow_value: Variant = campaign_value.get("flow", {})
		if flow_value is Dictionary:
			for node_value: Variant in flow_value.get("nodes", []):
				if node_value is Dictionary and str(node_value.get("kind", "")) == "encounter":
					battles += 1
	if battles == 0:
		battles = maps.size()
	var campaign_summary := ""
	if campaigns.size() > 1:
		campaign_summary = "%d CAMPAIGNS  ·  " % campaigns.size()
	var status_tag := "READY TO TEST"
	if campaigns.size() == 1 and campaigns[0] is Dictionary:
		var readiness := CampaignReadiness.playable_export(project, str(campaigns[0].get("id", "")))
		if not readiness.ok:
			status_tag = "NEEDS SETUP"
	return "%s  ·  %s%d BATTLE%s  ·  %d STORY SCENE%s" % [
		status_tag,
		campaign_summary,
		battles, "" if battles == 1 else "S",
		dialogues.size(), "" if dialogues.size() == 1 else "S",
	]


func _duplicate_project(project_id: String) -> void:
	var created: Dictionary = library.duplicate_project(project_id)
	if not created.ok:
		_set_status("COPY FAILED  /  %s" % created.message, true)
		return
	_refresh_projects()
	_set_status("COPIED  /  NEW PORTABLE PROJECT ID", false)
	_focus_project(str(created.id))


func _recover_project(project_id: String) -> void:
	var recovered: Dictionary = library.recover_project_copy(project_id)
	if not recovered.ok:
		_set_status(_t("creator.recovery.failed"), true)
		return
	if project_filter != null:
		project_filter.text = ""
	_refresh_projects()
	_set_status(_t("creator.recovery.saved"), false)
	_focus_project(str(recovered.id))


func _export_project(project_id: String) -> void:
	var exported: Dictionary = library.export_project(project_id)
	if not exported.ok:
		_set_status("EXPORT FAILED  /  %s" % exported.message, true)
		return
	_set_status("EXPORTED  /  %s" % str(exported.name).to_upper(), false)
	_focus_project(project_id)


func _open_import() -> void:
	import_layer.visible = true
	_refresh_import_inbox()


func _refresh_import_inbox() -> void:
	import_buttons.clear()
	for child in import_list.get_children():
		child.queue_free()
	var archives: Array[Dictionary] = library.list_import_archives()
	if archives.is_empty():
		var empty := _label(
			"No project archives are waiting in the import inbox.",
			20,
			Color("718896")
		)
		empty.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		empty.custom_minimum_size.y = 80
		import_list.add_child(empty)
		_set_import_status("BROWSE FOR AN ARCHIVE OR ADD IT TO THE INBOX", false)
	else:
		for archive_entry: Dictionary in archives:
			var archive_name := str(archive_entry.name)
			var display_name := archive_name
			if display_name.length() > 72:
				display_name = display_name.left(69) + "..."
			var button := _button(
				"IMPORT  /  %s\n%s" % [display_name, _format_bytes(int(archive_entry.bytes))]
			)
			button.custom_minimum_size.y = 82
			button.tooltip_text = archive_name
			button.pressed.connect(_import_project.bind(str(archive_entry.path)))
			import_list.add_child(button)
			import_buttons.append(button)
		_set_import_status("CHOOSE AN ARCHIVE  /  CONFIRM IMPORTS", false)
	_focus_import_inbox()


func _open_import_dialog() -> void:
	if not OS.has_feature("android"):
		import_dialog.current_dir = library.import_directory()
	import_dialog.popup_centered_ratio(0.78)


func _import_project(path: String) -> void:
	var staged := DocumentTransfer.stage_import(path, true)
	if not staged.ok:
		_set_import_status(_t("creator.export.error.storage_error"), true)
		return
	var opened: Dictionary = library.archive.read_archive(str(staged.path))
	if opened.ok:
		var upgrade: Dictionary = library._upgrade_legacy_source(str(opened.source))
		if upgrade.ok and str(upgrade.get("migration", {}).get("status", "")) == "pending":
			DocumentTransfer.discard_staged(pending_import)
			pending_import = staged
			_request_migration("", upgrade.migration, Callable())
			return
	_import_staged_project(staged)


func _import_staged_project(staged: Dictionary) -> void:
	var imported: Dictionary = library.import_project(str(staged.path))
	DocumentTransfer.discard_staged(staged)
	if not imported.ok:
		_set_status("IMPORT FAILED  /  %s" % imported.message, true)
		_set_import_status("IMPORT FAILED  /  %s" % imported.message, true)
		_focus_import_inbox()
		return
	import_layer.visible = false
	_refresh_projects()
	_set_status(
		"IMPORTED COPY  /  NEW PORTABLE IDS"
		if imported.identity_replaced
		else "IMPORTED  /  PORTABLE IDS PRESERVED",
		false
	)
	_focus_project(str(imported.id))


func _close_import() -> void:
	if import_dialog != null and import_dialog.visible:
		import_dialog.hide()
	import_layer.visible = false
	if import_open_button != null and import_open_button.is_inside_tree():
		import_open_button.call_deferred("grab_focus")


func _focus_import_inbox() -> void:
	call_deferred("_focus_import_inbox_now")


func _focus_import_inbox_now() -> void:
	if import_layer == null or not import_layer.visible:
		return
	if not import_buttons.is_empty():
		var button := import_buttons[0]
		if is_instance_valid(button) and button.is_inside_tree():
			button.grab_focus()
			return
	if import_refresh_button != null and import_refresh_button.is_inside_tree():
		import_refresh_button.grab_focus()


func _set_import_status(message: String, failure: bool) -> void:
	import_status_label.text = message
	import_status_label.add_theme_color_override(
		"font_color", Color("ff7a83") if failure else Color("72e08f")
	)


func _format_bytes(bytes: int) -> String:
	if bytes < 1024:
		return "%d BYTES" % bytes
	if bytes < 1024 * 1024:
		return "%.1f KiB" % (float(bytes) / 1024.0)
	return "%.1f MiB" % (float(bytes) / float(1024 * 1024))


func _open_rename(project_id: String, title: String) -> void:
	rename_project_id = project_id
	rename_input.text = title
	if rename_feedback != null:
		rename_feedback.text = ""
		rename_feedback.visible = false
	rename_layer.visible = true
	rename_input.grab_focus()
	rename_input.select_all()


func _close_rename() -> void:
	rename_layer.visible = false
	var project_id := rename_project_id
	rename_project_id = ""
	_focus_project(project_id)


func _apply_rename_from_text(_value: String) -> void:
	_apply_rename()


func _apply_rename() -> void:
	var renamed: Dictionary = library.rename_project(rename_project_id, rename_input.text)
	if not renamed.ok:
		var message := "RENAME FAILED  /  %s" % renamed.message
		_set_status(message, true)
		if rename_feedback != null:
			rename_feedback.text = message
			rename_feedback.visible = true
		rename_input.grab_focus()
		return
	var project_id := rename_project_id
	rename_layer.visible = false
	rename_project_id = ""
	_refresh_projects()
	_set_status("RENAMED  /  STABLE IDS PRESERVED", false)
	_focus_project(project_id)


func _focus_project(project_id: String) -> void:
	call_deferred("_focus_project_now", project_id)


func _focus_project_now(project_id: String) -> void:
	var button: Variant = project_buttons.get(project_id)
	if button is Button and is_instance_valid(button) and button.is_inside_tree():
		button.grab_focus()
	elif first_button != null and first_button.is_inside_tree():
		first_button.grab_focus()


func _prepare_project_open(project_id: String, continuation := Callable(), confirmed := false) -> Dictionary:
	if not confirmed:
		var inspected: Dictionary = library.inspect_source(project_id)
		if inspected.ok and str(inspected.get("migration", {}).get("status", "")) == "pending":
			_request_migration(project_id, inspected.migration, continuation)
			return {"ok": false, "code": "migration_pending"}
	var loaded: Dictionary = library.load_source(project_id)
	if not loaded.ok:
		_set_status("OPEN FAILED  /  %s" % loaded.message, true)
		return loaded
	var migration: Dictionary = loaded.get("migration", {})
	var recovery: Dictionary = loaded.get("recovery", {})
	var migration_completed := str(migration.get("status", "")) == "completed"
	var recovery_completed := bool(recovery.get("performed", false))
	if migration_completed or recovery_completed:
		_refresh_projects()
		if migration_completed and recovery_completed:
			_set_status(
				"RESTORED PREVIOUS COPY  /  UPDATED %s → %s  /  RECOVERY COPY KEPT" % [
					str(migration.from_schema).trim_suffix(".0"), str(migration.to_schema).trim_suffix(".0")
				],
				false
			)
		elif migration_completed:
			_set_status("UPDATED %s → %s  /  ORIGINAL RECOVERY COPY KEPT" % [
				str(migration.from_schema).trim_suffix(".0"), str(migration.to_schema).trim_suffix(".0")
			], false)
		else:
			_set_status("RESTORED PREVIOUS COPY  /  PRESERVED COPY STILL AVAILABLE", false)
	return loaded


func _edit_project(project_id: String) -> void:
	var loaded := _prepare_project_open(project_id, _edit_project.bind(project_id))
	if not loaded.ok:
		return
	CreatorContext.open_project(project_id)
	if not loaded.project.get("campaigns", []).is_empty():
		CreatorContext.guided_workflow = true
		get_tree().change_scene_to_file("res://first_battle.tscn")
	else:
		get_tree().change_scene_to_file("res://map_editor.tscn")


func _edit_campaign(project_id: String) -> void:
	if not _prepare_project_open(project_id, _edit_campaign.bind(project_id)).ok:
		return
	CreatorContext.open_project(project_id)
	get_tree().change_scene_to_file("res://campaign_editor.tscn")


func _edit_army(project_id: String) -> void:
	if not _prepare_project_open(project_id, _edit_army.bind(project_id)).ok:
		return
	CreatorContext.open_project(project_id)
	get_tree().change_scene_to_file("res://army_editor.tscn")


func _play_selected_project(project_id: String, selector: OptionButton) -> void:
	if selector == null or selector.selected < 0:
		_set_status("CHOOSE A CAMPAIGN TO TEST", true)
		return
	_play_project(project_id, str(selector.get_item_metadata(selector.selected)))


func _play_project(project_id: String, selected_campaign_id := "") -> void:
	var loaded: Dictionary = _prepare_project_open(project_id, _play_project.bind(project_id, selected_campaign_id))
	if not loaded.ok:
		return
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	if compiler == null:
		_set_status("NATIVE PROJECT COMPILER IS UNAVAILABLE", true)
		return
	var compiled: Dictionary = compiler.compile_source_json(loaded.source)
	if not compiled.ok:
		var first := "project_incomplete"
		var detail := _first_diagnostic_message(compiled.diagnostics)
		if not compiled.diagnostics.is_empty():
			first = str(compiled.diagnostics[0].get("code", first))
		_set_status("NOT PLAYABLE YET  /  %s" % (detail if not detail.is_empty() else first.to_upper()), true)
		return
	var campaigns: Array = loaded.project.get("campaigns", [])
	if campaigns.is_empty():
		_set_status("NOT PLAYABLE YET  /  ADD A CAMPAIGN", true)
		return
	if selected_campaign_id.is_empty() and campaigns.size() > 1:
		_set_status("CHOOSE WHICH CAMPAIGN TO TEST", true)
		return
	var campaign := ""
	var selected_campaign: Dictionary = {}
	for value: Variant in campaigns:
		if not value is Dictionary:
			continue
		var candidate := str(value.get("id", ""))
		if selected_campaign_id.is_empty() or candidate == selected_campaign_id:
			campaign = candidate
			selected_campaign = value
			break
	if campaign.is_empty():
		if selected_campaign_id.is_empty():
			_set_status("NOT PLAYABLE YET  /  CAMPAIGN NEEDS AN ID", true)
		else:
			_set_status("CAMPAIGN NOT FOUND  /  REFRESH THE PROJECT", true)
		return
	var mode := str(selected_campaign.get("playerMode", "choice"))
	var players := 2 if mode == "two" else 1
	var guidance := CampaignReadiness.guidance(selected_campaign, players, _t)
	if not guidance.is_empty():
		if mode == "choice" and players == 1:
			var coop_guidance := CampaignReadiness.guidance(selected_campaign, 2, _t)
			if coop_guidance.is_empty():
				players = 2
				guidance = ""
	if not guidance.is_empty():
		_set_status("NOT PLAYABLE YET  /  %s" % guidance, true)
		return
	CreatorContext.open_project(project_id)
	CreatorContext.choose_campaign(campaign)
	LaunchContext.stage_package(
		compiled.package,
		campaign,
		true,
		players,
		"res://creator.tscn",
		str(selected_campaign.get("name", campaign))
	)
	get_tree().change_scene_to_file("res://main.tscn")


func _first_diagnostic_message(diagnostics: Variant) -> String:
	if not diagnostics is Array or diagnostics.is_empty():
		return ""
	var first: Variant = diagnostics[0]
	if first is Dictionary:
		var message := str(first.get("message", "")).strip_edges()
		if not message.is_empty():
			return message
		var code := str(first.get("code", "")).strip_edges()
		if not code.is_empty():
			return code.replace("_", " ")
	return ""


func _open_home() -> void:
	LaunchContext.clear()
	CreatorContext.clear()
	get_tree().change_scene_to_file("res://home.tscn")


func _select_language(index: int) -> void:
	if language_select == null or index < 0 or index >= language_select.item_count:
		return
	var selected := str(language_select.get_item_metadata(index))
	if selected == Localization.current_language():
		return
	Localization.select_language(selected)
	call_deferred("_rebuild_localized_interface")


func _rebuild_localized_interface() -> void:
	DocumentTransfer.discard_staged(pending_import)
	pending_import = {}
	for child: Node in get_children():
		if child == document_transfer: continue
		remove_child(child)
		child.queue_free()
	first_button = null
	language_select = null
	project_filter = null
	project_sort_select = null
	project_list = null
	status_label = null
	project_buttons.clear()
	project_campaign_selects.clear()
	project_notice_labels.clear()
	new_campaign_layer = null
	new_campaign_feedback = null
	new_campaign_blank_button = null
	project_actions_layer = null
	project_actions_dismiss_backup_button = null
	project_actions_id = ""
	project_actions_name = ""
	delete_project_layer = null
	delete_project_id = ""
	delete_project_name = ""
	export_layer = null
	export_meta_label = null
	export_warning_label = null
	export_review_button = null
	export_open_folder_button = null
	export_settings_button = null
	export_project_id = ""
	export_project_name = ""
	export_campaign_id = ""
	rename_layer = null
	rename_feedback = null
	rename_project_id = ""
	import_layer = null
	import_buttons.clear()
	_build_interface()
	_refresh_projects()
	if first_button != null:
		first_button.grab_focus()


func _set_status(message: String, failure: bool) -> void:
	status_label.text = message
	status_label.add_theme_color_override(
		"font_color", Color("ff7a83") if failure else Color("72e08f")
	)


func _t(message_id: String, values: Dictionary = {}) -> String:
	return Localization.text(message_id, values)


func _label(value: String, size: int, colour: Color) -> Label:
	var label := Label.new()
	label.text = value
	label.add_theme_font_size_override("font_size", size)
	label.add_theme_color_override("font_color", colour)
	return label


func _button(value: String) -> Button:
	var button := Button.new()
	button.text = value
	button.custom_minimum_size = Vector2(500, 88)
	button.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	button.add_theme_font_size_override("font_size", 21)
	button.add_theme_color_override("font_color", Color("dcebf0"))
	button.add_theme_color_override("font_hover_color", Color("071018"))
	button.add_theme_color_override("font_pressed_color", Color("071018"))
	button.add_theme_color_override("font_focus_color", Color("071018"))
	button.add_theme_stylebox_override(
		"normal", _panel(Color("102633"), 12, Color(0.25, 0.62, 0.74, 0.34))
	)
	var active := _panel(Color("69d9ff"), 12, Color("b9f2ff"))
	button.add_theme_stylebox_override("hover", active)
	button.add_theme_stylebox_override("pressed", active)
	button.add_theme_stylebox_override("focus", active)
	return button


func _panel(fill: Color, radius: int, border: Color) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = fill
	style.border_color = border
	style.set_border_width_all(2)
	style.set_corner_radius_all(radius)
	style.content_margin_left = 24
	style.content_margin_right = 24
	style.content_margin_top = 22
	style.content_margin_bottom = 22
	return style


func _export_campaign_package(project_id: String, campaign_id: String, destination := "") -> Dictionary:
	return portable_campaign_exporter.export_campaign_package(project_id, campaign_id, destination)


func _export_campaign_from_center() -> void:
	var exported := _export_campaign_package(export_project_id, export_campaign_id)
	if not exported.get("ok", false):
		var code := str(exported.get("code", "project_not_playable"))
		if code not in [
			"native_compiler_unavailable", "campaign_selection_required",
			"solo_army_missing", "player_one_ownership_missing", "player_two_ownership_missing",
			"missing_opening_opponent", "unsupported_assets", "project_not_playable",
			"package_too_large", "storage_error"
		]:
			code = "project_not_playable"
		var message := _t("creator.export.error." + code)
		var gaps: Variant = exported.get("gaps", [])
		if gaps is Array and not gaps.is_empty():
			message += " (%s)" % ", ".join(PackedStringArray(gaps))
		else:
			var detail := _first_diagnostic_message(exported.get("diagnostics", []))
			if not detail.is_empty():
				message += "\n" + detail
		_set_export_status(message, true)
		if export_review_button != null:
			export_review_button.visible = code not in ["native_compiler_unavailable", "storage_error"]
		return
	if export_review_button != null:
		export_review_button.visible = false
	if OS.has_feature("android"):
		document_transfer.save_document(str(exported.bundle_path), str(exported.bundle_name))
	else:
		export_last_output_dir = str(exported.bundle_path).get_base_dir()
		if export_open_folder_button != null:
			export_open_folder_button.visible = true
		_set_export_status(_t("creator.export.ready", {"path": str(exported.bundle_path)}), false)


func _fit_mobile_canvas() -> void:
	if not OS.has_feature("android"):
		return
	var mobile := preload("res://scripts/mobile_layout.gd")
	var safe := mobile.current_rect(get_viewport())
	grow_horizontal = Control.GROW_DIRECTION_END
	grow_vertical = Control.GROW_DIRECTION_END
	set_anchors_and_offsets_preset(Control.PRESET_TOP_LEFT)
	position = safe.position
	size = safe.size
	load("res://scripts/creator/mobile_creator_layout.gd").install.call_deferred(self)
	var density: float = mobile.units_per_dp(get_viewport())
	_layout_mobile_hub(safe.size.x / density < 720, 48 * density)


func _layout_mobile_hub(compact: bool, touch_height := 126.0) -> void:
	if hub_actions_panel == null: return
	hub_explanation.visible = not compact
	hub_actions_title.visible = not compact
	hub_hint.visible = not compact
	hub_actions.vertical = not compact
	var margin := 40.0
	var width := maxf(size.x - 2 * margin, 1)
	var language_width := minf(420.0, width * 0.33)
	language_select.position = Vector2(size.x - margin - language_width, 32)
	language_select.size.x = language_width
	var heading := get_node(^"CreatorHeading") as Label
	heading.position.x = margin
	heading.size.x = maxf(1, width - language_width - 24)
	var title := get_node(^"CreatorTitle") as Label
	title.position.x = margin
	title.size.x = width
	hub_explanation.position.x = margin
	hub_explanation.size.x = width
	var action_top := 206.0 if compact else 286.0
	var height := maxf(size.y - action_top - margin, 1)
	hub_actions_panel.position = Vector2(margin, action_top)
	if compact:
		var chrome := hub_actions_panel.get_theme_stylebox("panel").get_minimum_size().y
		var action_height := maxf(128, touch_height + chrome)
		for child: Node in hub_actions.get_children():
			if child is Button:
				child.custom_minimum_size.x = 0
				child.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
				child.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		hub_actions_panel.size = Vector2(width, action_height)
		_place_compact_project_list()
	else:
		var sidebar := minf(560, width * 0.31)
		hub_actions_panel.size = Vector2(sidebar, height)
		hub_projects_panel.position = Vector2(margin + sidebar + 26, action_top)
		hub_projects_panel.size = Vector2(maxf(width - sidebar - 26, 1), height)


func _place_compact_project_list() -> void:
	if hub_projects_panel == null or hub_actions == null or hub_actions.vertical:
		return
	var actions_rect := hub_actions_panel.get_rect()
	var projects_top := actions_rect.end.y + 14
	hub_projects_panel.position = Vector2(actions_rect.position.x, projects_top)
	hub_projects_panel.size = Vector2(actions_rect.size.x, maxf(size.y - projects_top - actions_rect.position.x, 1))


func _notification(what: int) -> void:
	if what == NOTIFICATION_WM_GO_BACK_REQUEST:
		var cancel := InputEventAction.new()
		cancel.action = "ui_cancel"
		cancel.pressed = true
		_unhandled_input(cancel)

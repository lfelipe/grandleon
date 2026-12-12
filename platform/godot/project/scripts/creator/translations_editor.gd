# SPDX-License-Identifier: MIT
extends Control

const ProjectLibrary = preload("res://scripts/creator/project_library.gd")
const CreatorShell = preload("res://scripts/creator/creator_shell.gd")
const CampaignReadiness = preload("res://scripts/creator/campaign_readiness.gd")
const TranslationPO = preload("res://scripts/creator/translation_po.gd")
const LANGUAGE_PATTERN := "^[a-z]{2,3}(?:-[A-Za-z0-9]{2,8})*$"
const FILTERS := ["all", "missing", "outdated"]
const NAMED_COLLECTIONS := [
	"classes", "weaponTypes", "itemTypes", "unitTypes", "weapons", "items",
	"maps", "factions", "abilities", "objectives",
]

var library
var compiler
var project_id := ""
var source := ""
var project: Dictionary = {}
var messages: Array[Dictionary] = []
var visible_messages: Array[Dictionary] = []
var selected_language := ""
var selected_message_id := ""
var active_filter := "all"
var applied_search := ""
var loaded_translation_text := ""

var title_label: Label
var source_language_input: LineEdit
var language_select: OptionButton
var add_language_input: LineEdit
var filter_select: OptionButton
var search_input: LineEdit
var summary_label: Label
var message_list: ItemList
var source_label: Label
var translation_input: TextEdit
var preview_label: Label
var status_label: Label
var save_translation_button: Button
var discard_translation_button: Button
var clear_translation_button: Button
var remove_language_button: Button
var mobile_layout_pending := false
var export_po_button: Button
var import_po_button: Button
var export_po_dialog: FileDialog
var import_po_dialog: FileDialog
var preview_campaign_select: OptionButton
var preview_player_select: OptionButton
var play_language_button: Button


func _ready() -> void:
	_fit_mobile_canvas()
	get_viewport().size_changed.connect(_fit_mobile_canvas)
	library = ProjectLibrary.new()
	compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	project_id = CreatorContext.project_id
	_build_interface()
	CreatorShell.install_nav_bar(self, "translations", _navigate_to)
	_load_project()


func _navigate_to(destination_id: String) -> void:
	if not _commit_pending_translation():
		return
	CreatorShell.open_destination(self, destination_id, "res://translations_editor.tscn")


func _unhandled_input(event: InputEvent) -> void:
	if CreatorShell.handle_shortcuts(self, event, {"save": _save_translation}):
		var viewport := get_viewport()
		if viewport != null: viewport.set_input_as_handled()
		return
	if event.is_action_pressed("ui_cancel"):
		var viewport := get_viewport()
		_back_to_projects()
		if viewport != null: viewport.set_input_as_handled()


static func gather_player_strings(value: Dictionary) -> Array[Dictionary]:
	var gathered: Array[Dictionary] = []
	_add_message(gathered, "project.title", str(value.get("title", "")), "Game title")
	# Gather display copy only. Stable ids, transition keys, script values and
	# author notes are not presented to a player and must not become translation
	# work merely because they contain text.
	for collection: String in NAMED_COLLECTIONS:
		for entry_value: Variant in value.get(collection, []):
			if not entry_value is Dictionary:
				continue
			var entry: Dictionary = entry_value
			var identity: String = str(entry.get("id", ""))
			if identity.is_empty():
				continue
			_add_message(
				gathered,
				"%s.%s.name" % [_snake_case(collection), identity],
				str(entry.get("name", "")),
				"%s name" % _human_collection(collection)
			)
			if entry.has("description"):
				_add_message(
					gathered,
					"%s.%s.description" % [_snake_case(collection), identity],
					str(entry.get("description", "")),
					"%s description" % _human_collection(collection)
				)
	for dialogue_value: Variant in value.get("dialogues", []):
		if not dialogue_value is Dictionary:
			continue
		var dialogue: Dictionary = dialogue_value
		var dialogue_id: String = str(dialogue.get("id", ""))
		var dialogue_name: String = str(dialogue.get("name", dialogue_id))
		_add_message(
			gathered, "dialogues.%s.name" % dialogue_id,
			dialogue_name, "Scene name"
		)
		var lines: Array = dialogue.get("lines", [])
		for line_index: int in lines.size():
			if not lines[line_index] is Dictionary:
				continue
			var line: Dictionary = lines[line_index]
			var speaker := str(line.get("speaker", ""))
			_add_message(
				gathered,
				"dialogues.%s.lines.%d.speaker" % [dialogue_id, line_index],
				speaker, "Speaker / %s #%d" % [dialogue_name, line_index + 1]
			)
			_add_message(
				gathered,
				"dialogues.%s.lines.%d.text" % [dialogue_id, line_index],
				str(line.get("text", "")),
				"Dialogue / %s (%s) #%d" % [dialogue_name, speaker, line_index + 1]
			)
	for campaign_value: Variant in value.get("campaigns", []):
		if not campaign_value is Dictionary:
			continue
		var campaign: Dictionary = campaign_value
		var campaign_id: String = str(campaign.get("id", ""))
		_add_message(
			gathered, "campaigns.%s.name" % campaign_id,
			str(campaign.get("name", "")), "Campaign name"
		)
		_add_member_names(gathered, campaign_id, campaign.get("roster", []), "roster")
		var flow_value: Variant = campaign.get("flow", {})
		if not flow_value is Dictionary:
			continue
		for node_value: Variant in flow_value.get("nodes", []):
			if not node_value is Dictionary:
				continue
			var node: Dictionary = node_value
			var node_id: String = str(node.get("id", ""))
			var node_prefix := "campaigns.%s.nodes.%s" % [campaign_id, node_id]
			_add_message(gathered, node_prefix + ".name", str(node.get("name", "")), "Stage name")
			_add_member_names(gathered, campaign_id, node.get("recruits", []), "recruits")
			_add_placement_names(
				gathered, campaign_id, node_id,
				str(node.get("name", node_id)), node.get("placements", [])
			)
			for placement: Dictionary in node.get("placements", []):
				var talk: Dictionary = placement.get("talk", {})
				var prefix := "talk." + str(talk.get("replyFlagId", ""))
				for question: Dictionary in talk.get("questions", []):
					_add_message(gathered, "%s.questions.%d" % [prefix, int(question.id)],
						str(question.text), "Question / " + str(node.name))
					for answer: Dictionary in question.answers:
						_add_message(gathered, "%s.answers.%d" % [prefix, int(answer.id)],
							str(answer.text), "Answer / " + str(node.name))
	gathered.sort_custom(func(left: Dictionary, right: Dictionary) -> bool:
		return _natural_id_less(str(left.id), str(right.id))
	)
	return gathered


static func _natural_id_less(left: String, right: String) -> bool:
	var a := left.split(".")
	var b := right.split(".")
	var limit := mini(a.size(), b.size())
	for i in limit:
		if a[i] == b[i]:
			continue
		if a[i] == "questions" and b[i] == "answers":
			return true
		if a[i] == "answers" and b[i] == "questions":
			return false
		if a[i].is_valid_int() and b[i].is_valid_int():
			return int(a[i]) < int(b[i])
		return a[i] < b[i]
	return a.size() < b.size()


static func _add_placement_names(
	gathered: Array[Dictionary],
	campaign_id: String,
	node_id: String,
	node_name: String,
	values: Variant
) -> void:
	if campaign_id.is_empty() or node_id.is_empty() or not values is Array:
		return
	for placement_value: Variant in values:
		if not placement_value is Dictionary:
			continue
		var placement: Dictionary = placement_value
		var placement_id := str(placement.get("id", ""))
		var placement_name := str(placement.get("name", ""))
		if placement_id.is_empty() or placement_name.is_empty():
			continue
		_add_message(
			gathered,
			"campaigns.%s.nodes.%s.placements.%s.name" % [
				campaign_id, node_id, placement_id,
			],
			placement_name,
			"Named battle character / %s" % node_name
		)


static func _add_member_names(
	gathered: Array[Dictionary], campaign_id: String, values: Variant, kind: String
) -> void:
	if not values is Array:
		return
	for member_value: Variant in values:
		if not member_value is Dictionary:
			continue
		var member: Dictionary = member_value
		_add_message(
			gathered,
			"campaigns.%s.members.%s.name" % [campaign_id, str(member.get("id", ""))],
			str(member.get("name", "")),
			"Character name (%s)" % kind
		)


static func _add_message(
	gathered: Array[Dictionary], identity: String, text: String, context: String
) -> void:
	if identity.is_empty() or text.is_empty():
		return
	for existing: Dictionary in gathered:
		if str(existing.id) == identity:
			return
	gathered.append({"id": identity, "source": text, "context": context})


static func _snake_case(value: String) -> String:
	var result := ""
	for index: int in value.length():
		var character := value[index]
		if character == character.to_upper() and character != character.to_lower():
			result += "_" + character.to_lower()
		else:
			result += character
	return result


static func _human_collection(value: String) -> String:
	return _snake_case(value).replace("_", " ").trim_suffix("s").capitalize()


func translation_status(language: String, message_id: String) -> String:
	var message := _message_by_id(message_id)
	if message.is_empty():
		return "missing"
	return _entry_status(message, _entry(language, message_id))


static func _entry_status(message: Dictionary, entry: Dictionary) -> String:
	if entry.is_empty() or str(entry.get("text", "")).is_empty():
		return "missing"
	if entry.get("fuzzy", false) or str(entry.get("source", "")) != str(message.source):
		return "outdated"
	return "translated"


static func catalog_coverage(value: Dictionary) -> Array[Dictionary]:
	var rows: Array[Dictionary] = []
	var catalogs: Variant = value.get("translations", [])
	if not catalogs is Array or catalogs.is_empty():
		return rows
	var messages := gather_player_strings(value)
	for catalog: Variant in catalogs:
		if not catalog is Dictionary or str(catalog.get("language", "")).is_empty():
			continue
		var entries := {}
		var records: Variant = catalog.get("entries", [])
		if records is Array:
			for entry: Variant in records:
				if entry is Dictionary:
					var id := str(entry.get("id", ""))
					if not entries.has(id):
						entries[id] = entry
		var row := {"language": str(catalog.language), "missing": 0, "outdated": 0}
		for message: Dictionary in messages:
			var status := _entry_status(message, entries.get(message.id, {}))
			if status != "translated":
				row[status] += 1
		rows.append(row)
	return rows


func fallback_text(language: String, message_id: String) -> String:
	var message := _message_by_id(message_id)
	if message.is_empty():
		return ""
	if language == str(project.get("sourceLanguage", "en")):
		return str(message.source)
	var entry := _entry(language, message_id)
	if entry.get("fuzzy", false) or str(entry.get("source", "")) != str(message.source):
		return str(message.source)
	return str(entry.get("text", message.source))


func _load_project() -> void:
	if project_id.is_empty():
		_set_status(_t("translations.error.no_project"), true)
		return
	var loaded: Dictionary = library.load_source(project_id)
	if not bool(loaded.get("ok", false)):
		_set_status(_t("translations.error.open"), true)
		return
	source = str(loaded.source)
	project = loaded.project
	messages = gather_player_strings(project)
	title_label.text = "%s  /  %s" % [
		str(project.get("title", "Untitled Game")).to_upper(),
		_t("translations.heading")
	]
	source_language_input.text = str(project.get("sourceLanguage", "en"))
	var focus := CreatorContext.take_diagnostic_focus()
	if focus.get("screen") == "translations" and not _catalog(str(focus.get("language", ""))).is_empty():
		selected_language = str(focus.language)
		if focus.get("filter") in FILTERS:
			active_filter = str(focus.filter)
			filter_select.select(FILTERS.find(active_filter))
	_refresh_languages()
	_refresh_preview_campaigns()
	_refresh_messages()
	_set_status(_t("translations.ready"), false)


func _build_interface() -> void:
	_fit_mobile_canvas()
	var background := ColorRect.new()
	background.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	background.color = Color("07111b")
	background.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(background)
	var frame := MarginContainer.new()
	frame.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	frame.add_theme_constant_override("margin_left", 60)
	frame.add_theme_constant_override("margin_right", 60)
	frame.add_theme_constant_override("margin_top", 34)
	frame.add_theme_constant_override("margin_bottom", 30)
	add_child(frame)
	var contents := VBoxContainer.new()
	contents.add_theme_constant_override("separation", 12)
	frame.add_child(contents)
	title_label = _label(_t("translations.heading"), 30, Color("f2f7f9"))
	title_label.custom_minimum_size.y = 50
	title_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	title_label.max_lines_visible = 1
	title_label.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	contents.add_child(title_label)

	var top_scroll := _horizontal_actions(contents)
	var top: HBoxContainer = top_scroll.get_child(0)
	top.add_child(_label(_t("translations.source_language"), 17, Color("69d9ff")))
	source_language_input = LineEdit.new()
	source_language_input.custom_minimum_size = Vector2(150, 54)
	source_language_input.max_length = 35
	top.add_child(source_language_input)
	var save_source := _button(_t("translations.save_source"), 210)
	save_source.pressed.connect(_save_source_language)
	top.add_child(save_source)
	top.add_child(_label(_t("translations.language"), 17, Color("69d9ff")))
	language_select = OptionButton.new()
	language_select.custom_minimum_size = Vector2(250, 54)
	language_select.item_selected.connect(_select_catalog)
	top.add_child(language_select)
	add_language_input = LineEdit.new()
	add_language_input.placeholder_text = _t("translations.language_hint")
	add_language_input.custom_minimum_size = Vector2(150, 54)
	add_language_input.max_length = 35
	top.add_child(add_language_input)
	var add := _button(_t("translations.add_language"), 190)
	add.pressed.connect(_add_language)
	top.add_child(add)
	var portuguese := _button("+ PT-BR", 135)
	portuguese.tooltip_text = _t("translations.add_portuguese")
	portuguese.pressed.connect(_add_language_code.bind("pt-BR"))
	top.add_child(portuguese)
	remove_language_button = _button("REMOVE LANG", 160)
	remove_language_button.tooltip_text = "Remove the currently selected translation catalog."
	remove_language_button.pressed.connect(_remove_selected_language)
	top.add_child(remove_language_button)

	var filters_scroll := _horizontal_actions(contents)
	var filters: HBoxContainer = filters_scroll.get_child(0)
	filters.add_child(_label(_t("translations.show"), 17, Color("69d9ff")))
	filter_select = OptionButton.new()
	filter_select.custom_minimum_size = Vector2(250, 50)
	for filter: String in FILTERS:
		filter_select.add_item(_t("translations.filter.%s" % filter))
		filter_select.set_item_metadata(filter_select.item_count - 1, filter)
	filter_select.item_selected.connect(_select_filter)
	filters.add_child(filter_select)
	search_input = LineEdit.new()
	search_input.placeholder_text = _t("translations.search")
	search_input.clear_button_enabled = true
	search_input.custom_minimum_size = Vector2(440, 50)
	search_input.add_theme_font_size_override("font_size", 17)
	search_input.text_changed.connect(_search_messages)
	filters.add_child(search_input)
	summary_label = _label("", 17, Color("a9bdc9"))
	summary_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	filters.add_child(summary_label)
	export_po_button = _button(_t("translations.po.export"), 160)
	export_po_button.pressed.connect(_choose_po_export)
	filters.add_child(export_po_button)
	import_po_button = _button(_t("translations.po.import"), 160)
	import_po_button.pressed.connect(_choose_po_import)
	filters.add_child(import_po_button)

	var body := HBoxContainer.new()
	body.size_flags_vertical = Control.SIZE_EXPAND_FILL
	body.add_theme_constant_override("separation", 24)
	contents.add_child(body)
	var left := PanelContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	left.size_flags_stretch_ratio = 0.42
	left.add_theme_stylebox_override("panel", _panel(Color("0c1d29"), Color(0.20, 0.62, 0.78, 0.35)))
	body.add_child(left)
	message_list = ItemList.new()
	message_list.max_text_lines = 2
	message_list.add_theme_font_size_override("font_size", 17)
	message_list.item_selected.connect(_select_message)
	left.add_child(message_list)

	var right := PanelContainer.new()
	right.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	right.size_flags_stretch_ratio = 0.58
	right.add_theme_stylebox_override("panel", _panel(Color("0c1d29"), Color(0.20, 0.62, 0.78, 0.35)))
	body.add_child(right)
	var editor_scroll := ScrollContainer.new()
	editor_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	editor_scroll.follow_focus = true
	right.add_child(editor_scroll)
	var column := VBoxContainer.new()
	column.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	column.add_theme_constant_override("separation", 10)
	editor_scroll.add_child(column)
	column.add_child(_label(_t("translations.source_copy"), 16, Color("69d9ff")))
	source_label = _label(_t("translations.choose_string"), 20, Color("f2f7f9"))
	source_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	source_label.custom_minimum_size.y = 130
	column.add_child(source_label)
	column.add_child(_label(_t("translations.translation"), 16, Color("69d9ff")))
	translation_input = TextEdit.new()
	translation_input.custom_minimum_size.y = 190
	translation_input.wrap_mode = TextEdit.LINE_WRAPPING_BOUNDARY
	translation_input.text_changed.connect(_translation_changed)
	translation_input.theme_changed.connect(_schedule_mobile_list_metrics)
	column.add_child(translation_input)
	save_translation_button = _button(_t("translations.save_translation"), 0)
	save_translation_button.disabled = true
	save_translation_button.pressed.connect(_save_translation)
	column.add_child(save_translation_button)
	discard_translation_button = _button(_t("translations.discard"), 0)
	discard_translation_button.disabled = true
	discard_translation_button.pressed.connect(_discard_translation)
	column.add_child(discard_translation_button)
	clear_translation_button = _button("CLEAR TRANSLATION", 0)
	clear_translation_button.disabled = true
	clear_translation_button.pressed.connect(_clear_translation)
	column.add_child(clear_translation_button)
	column.add_child(_label(_t("translations.player_preview"), 16, Color("69d9ff")))
	preview_label = _label("", 19, Color("a9bdc9"))
	preview_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	preview_label.custom_minimum_size.y = 85
	column.add_child(preview_label)

	status_label = _label("", 16, Color("a9bdc9"))
	status_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	status_label.custom_minimum_size.y = 40
	contents.add_child(status_label)
	var preview_scroll := _horizontal_actions(contents)
	var preview_actions: HBoxContainer = preview_scroll.get_child(0)
	preview_campaign_select = OptionButton.new()
	preview_campaign_select.custom_minimum_size = Vector2(320, 62)
	preview_campaign_select.fit_to_longest_item = false
	preview_campaign_select.clip_text = true
	preview_campaign_select.tooltip_text = _t("translations.preview.campaign")
	preview_campaign_select.item_selected.connect(_select_preview_campaign)
	preview_actions.add_child(preview_campaign_select)
	preview_player_select = OptionButton.new()
	preview_player_select.custom_minimum_size = Vector2(110, 62)
	preview_player_select.tooltip_text = _t("translations.preview.players")
	preview_actions.add_child(preview_player_select)
	play_language_button = _button(_t("translations.preview.play"), 175)
	play_language_button.custom_minimum_size = Vector2(175, 62)
	play_language_button.pressed.connect(_preview_selected_language)
	preview_actions.add_child(play_language_button)
	var back := _button(_t("common.back"), 300)
	back.custom_minimum_size = Vector2(300, 62)
	back.pressed.connect(_back_to_projects)
	preview_actions.add_child(back)
	_build_po_dialogs()


func _horizontal_actions(parent: Container) -> ScrollContainer:
	var scroll := ScrollContainer.new()
	scroll.vertical_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.follow_focus = true
	parent.add_child(scroll)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	scroll.add_child(row)
	return scroll


func _schedule_mobile_list_metrics() -> void:
	if mobile_layout_pending:
		return
	mobile_layout_pending = true
	call_deferred("_apply_mobile_list_metrics")


func _apply_mobile_list_metrics() -> void:
	mobile_layout_pending = false
	if not is_inside_tree() or message_list == null:
		return
	# ItemList is not a form field in the shared adapter. Match the actual
	# editor's current density without accumulating overrides after resizes.
	var font_size := maxi(17, translation_input.get_theme_font_size("font_size"))
	message_list.add_theme_font_size_override("font_size", font_size)
	var line_height := message_list.get_theme_font("font").get_height(font_size)
	var gap := maxi(4, ceili(save_translation_button.custom_minimum_size.y - line_height))
	message_list.add_theme_constant_override("v_separation", gap)


func _refresh_languages() -> void:
	var keep := selected_language
	language_select.clear()
	for catalog_value: Variant in project.get("translations", []):
		if not catalog_value is Dictionary:
			continue
		var language: String = str(catalog_value.get("language", ""))
		language_select.add_item(_language_name(language))
		language_select.set_item_metadata(language_select.item_count - 1, language)
		if language == keep:
			language_select.select(language_select.item_count - 1)
	if language_select.item_count == 0:
		selected_language = ""
		language_select.add_item(_t("translations.no_language"))
		language_select.disabled = true
	else:
		language_select.disabled = false
		if keep.is_empty() or not _catalog(keep):
			language_select.select(0)
		selected_language = str(language_select.get_item_metadata(language_select.selected))
	if export_po_button != null:
		export_po_button.disabled = selected_language.is_empty()
	if import_po_button != null:
		import_po_button.disabled = selected_language.is_empty()
	if remove_language_button != null:
		remove_language_button.disabled = selected_language.is_empty()
	if play_language_button != null:
		play_language_button.disabled = selected_language.is_empty() or preview_campaign_select.item_count == 0


func _refresh_preview_campaigns() -> void:
	if preview_campaign_select == null:
		return
	var preferred := CreatorContext.campaign_id
	if preview_campaign_select.selected >= 0:
		preferred = str(preview_campaign_select.get_selected_metadata())
	preview_campaign_select.clear()
	for campaign_value: Variant in project.get("campaigns", []):
		if not campaign_value is Dictionary:
			continue
		var campaign: Dictionary = campaign_value
		var campaign_id := str(campaign.get("id", ""))
		if campaign_id.is_empty():
			continue
		preview_campaign_select.add_item(str(campaign.get("name", campaign_id)))
		preview_campaign_select.set_item_metadata(
			preview_campaign_select.item_count - 1, campaign_id
		)
		if campaign_id == preferred:
			preview_campaign_select.select(preview_campaign_select.item_count - 1)
	preview_campaign_select.disabled = preview_campaign_select.item_count <= 1
	_refresh_preview_players()


func _select_preview_campaign(_index: int) -> void:
	CreatorContext.choose_campaign(str(_selected_preview_campaign().get("id", "")))
	_refresh_preview_players()


func _refresh_preview_players() -> void:
	if preview_player_select == null:
		return
	var previous := int(preview_player_select.get_selected_metadata()) if preview_player_select.selected >= 0 else CreatorContext.map_preview_players
	preview_player_select.clear()
	var campaign := _selected_preview_campaign()
	var mode := str(campaign.get("playerMode", "one"))
	var players: Array[int] = []
	if mode == "two":
		players.append(2)
	elif mode == "choice":
		players.append_array([1, 2])
	else:
		players.append(1)
	for count: int in players:
		preview_player_select.add_item(_t("translations.preview.player_count", {"count": count}))
		preview_player_select.set_item_metadata(preview_player_select.item_count - 1, count)
		if count == previous:
			preview_player_select.select(preview_player_select.item_count - 1)
	preview_player_select.disabled = preview_player_select.item_count <= 1


func _selected_preview_campaign() -> Dictionary:
	if preview_campaign_select == null or preview_campaign_select.selected < 0:
		return {}
	var selected_id := str(
		preview_campaign_select.get_item_metadata(preview_campaign_select.selected)
	)
	for campaign_value: Variant in project.get("campaigns", []):
		if campaign_value is Dictionary and str(campaign_value.get("id", "")) == selected_id:
			return campaign_value
	return {}


func _refresh_messages() -> void:
	if not _commit_pending_translation():
		return
	visible_messages.clear()
	message_list.clear()
	var query := "" if search_input == null else search_input.text.strip_edges().to_lower()
	applied_search = search_input.text
	var missing := 0
	var outdated := 0
	var translated := 0
	for message: Dictionary in messages:
		var state := translation_status(selected_language, str(message.id))
		match state:
			"missing": missing += 1
			"outdated": outdated += 1
			_: translated += 1
		if active_filter != "all" and state != active_filter:
			continue
		var entry_for_search := _entry(selected_language, str(message.id))
		var searchable := "%s %s %s %s" % [
			str(message.get("id", "")),
			str(message.get("context", "")),
			str(message.get("source", "")),
			str(entry_for_search.get("text", "")),
		]
		if not query.is_empty() and not searchable.to_lower().contains(query):
			continue
		visible_messages.append(message)
		var marker := "✓" if state == "translated" else ("!" if state == "outdated" else "·")
		message_list.add_item("%s  %s · %s" % [marker, str(message.context), str(message.source)])
		message_list.set_item_metadata(message_list.item_count - 1, str(message.id))
	summary_label.text = _t(
		"translations.summary",
		{"translated": translated, "missing": missing, "outdated": outdated}
	)
	var chosen := -1
	for index: int in message_list.item_count:
		if str(message_list.get_item_metadata(index)) == selected_message_id:
			chosen = index
			break
	if chosen < 0 and message_list.item_count > 0:
		chosen = 0
	if chosen >= 0:
		message_list.select(chosen)
		_select_message(chosen)
	else:
		selected_message_id = ""
		source_label.text = _t("translations.no_strings")
		translation_input.text = ""
		loaded_translation_text = ""
		preview_label.text = ""
		save_translation_button.disabled = true


func _select_catalog(index: int) -> void:
	if language_select.disabled or index < 0:
		return
	if not _commit_pending_translation():
		for option: int in language_select.item_count:
			if str(language_select.get_item_metadata(option)) == selected_language:
				language_select.select(option)
		return
	selected_language = str(language_select.get_item_metadata(index))
	_refresh_messages()


func _select_filter(index: int) -> void:
	if index < 0:
		return
	if not _commit_pending_translation():
		filter_select.select(FILTERS.find(active_filter))
		return
	active_filter = str(filter_select.get_item_metadata(index))
	_refresh_messages()


func _search_messages(_value: String) -> void:
	if not _commit_pending_translation():
		search_input.text = applied_search
		return
	_refresh_messages()


func _select_message(index: int) -> void:
	if index < 0 or index >= message_list.item_count:
		return
	if not _commit_pending_translation():
		for option: int in message_list.item_count:
			if str(message_list.get_item_metadata(option)) == selected_message_id:
				message_list.select(option)
		return
	selected_message_id = str(message_list.get_item_metadata(index))
	var message := _message_by_id(selected_message_id)
	var entry := _entry(selected_language, selected_message_id)
	var source_text := "%s\n%s" % [str(message.context).to_upper(), str(message.source)]
	if translation_status(selected_language, selected_message_id) == "outdated" and not str(entry.get("source", "")).is_empty():
		source_text += "\n[Previous source: %s]" % str(entry.get("source", ""))
	source_label.text = source_text
	translation_input.text = str(entry.get("text", ""))
	loaded_translation_text = translation_input.text
	preview_label.text = "%s  /  %s" % [
		translation_status(selected_language, selected_message_id).to_upper(),
		fallback_text(selected_language, selected_message_id)
	]
	_update_translation_actions()


func _translation_is_dirty() -> bool:
	return (
		not selected_language.is_empty() and not selected_message_id.is_empty()
		and translation_input.text != loaded_translation_text
	)


func _update_translation_actions() -> void:
	translation_input.editable = not selected_language.is_empty() and not selected_message_id.is_empty()
	save_translation_button.disabled = (
		selected_language.is_empty() or selected_message_id.is_empty()
		or (not _translation_is_dirty() and translation_status(selected_language, selected_message_id) != "outdated")
	)
	discard_translation_button.disabled = not _translation_is_dirty()
	if clear_translation_button != null:
		clear_translation_button.disabled = selected_language.is_empty() or selected_message_id.is_empty() or _entry(selected_language, selected_message_id).is_empty()


func _clear_translation() -> void:
	if selected_language.is_empty() or selected_message_id.is_empty():
		return
	var candidate := project.duplicate(true)
	var catalogs: Array = candidate.get("translations", [])
	for catalog_index: int in catalogs.size():
		if not catalogs[catalog_index] is Dictionary or str(catalogs[catalog_index].get("language", "")) != selected_language:
			continue
		var entries: Array = catalogs[catalog_index].get("entries", [])
		var kept := []
		for entry: Variant in entries:
			if entry is Dictionary and str(entry.get("id", "")) == selected_message_id:
				continue
			kept.append(entry)
		catalogs[catalog_index]["entries"] = kept
		break
	if _save_candidate(candidate):
		loaded_translation_text = ""
		translation_input.text = ""
		_refresh_messages()
		_set_status("TRANSLATION CLEARED", false)


func _remove_selected_language() -> void:
	if selected_language.is_empty():
		return
	var removed := selected_language
	var candidate := project.duplicate(true)
	var catalogs := []
	for catalog_value: Variant in candidate.get("translations", []):
		if catalog_value is Dictionary and str(catalog_value.get("language", "")) == removed:
			continue
		catalogs.append(catalog_value)
	candidate["translations"] = catalogs
	if _save_candidate(candidate):
		selected_language = ""
		loaded_translation_text = ""
		_refresh_languages()
		_refresh_messages()
		_set_status("REMOVED LANGUAGE  /  %s" % removed, false)


func _discard_translation() -> void:
	translation_input.text = loaded_translation_text
	_update_translation_actions()
	_set_status(_t("translations.discarded"), false)


func _translation_changed() -> void:
	_update_translation_actions()
	if _translation_is_dirty():
		_set_status(_t("translations.pending"), false)


func _commit_pending_translation() -> bool:
	if not _translation_is_dirty():
		return true
	return _save_translation(false)


func _add_language() -> void:
	_add_language_code(add_language_input.text.strip_edges())


func _add_language_code(language: String) -> void:
	if not _commit_pending_translation():
		return
	var expression := RegEx.new()
	expression.compile(LANGUAGE_PATTERN)
	if expression.search(language) == null:
		_set_status(_t("translations.error.language_tag"), true)
		return
	if language == str(project.get("sourceLanguage", "en")):
		_set_status(_t("translations.error.source_catalog"), true)
		return
	if not _catalog(language).is_empty():
		selected_language = language
		_refresh_languages()
		_refresh_messages()
		_set_status(_t("translations.language_exists"), false)
		return
	var candidate := project.duplicate(true)
	var catalogs: Array = candidate.get("translations", []).duplicate(true)
	catalogs.append({"language": language, "entries": []})
	candidate["translations"] = catalogs
	if _save_candidate(candidate):
		selected_language = language
		add_language_input.text = ""
		_refresh_languages()
		_refresh_messages()
		_set_status(_t("translations.language_added", {"language": _language_name(language)}), false)


func _save_source_language() -> void:
	if not _commit_pending_translation():
		return
	var language := source_language_input.text.strip_edges()
	var expression := RegEx.new()
	expression.compile(LANGUAGE_PATTERN)
	if expression.search(language) == null:
		_set_status(_t("translations.error.language_tag"), true)
		return
	if not _catalog(language).is_empty():
		_set_status(_t("translations.error.source_catalog"), true)
		return
	var candidate := project.duplicate(true)
	candidate["sourceLanguage"] = language
	if _save_candidate(candidate):
		_set_status(_t("translations.source_saved", {"language": language}), false)


func _save_translation(refresh_messages := true) -> bool:
	if selected_language.is_empty() or selected_message_id.is_empty():
		return false
	var text := translation_input.text.strip_edges()
	if text.is_empty():
		_set_status(_t("translations.error.empty"), true)
		return false
	var message := _message_by_id(selected_message_id)
	var candidate := project.duplicate(true)
	var catalogs: Array = candidate.get("translations", [])
	for catalog_index: int in catalogs.size():
		if not catalogs[catalog_index] is Dictionary:
			continue
		if str(catalogs[catalog_index].get("language", "")) != selected_language:
			continue
		var catalog: Dictionary = catalogs[catalog_index]
		var entries: Array = catalog.get("entries", [])
		var replaced := false
		for entry_index: int in entries.size():
			if entries[entry_index] is Dictionary and str(entries[entry_index].get("id", "")) == selected_message_id:
				entries[entry_index] = {
					"id": selected_message_id,
					"source": str(message.source),
					"text": text,
				}
				replaced = true
				break
		if not replaced:
			entries.append({
				"id": selected_message_id,
				"source": str(message.source),
				"text": text,
			})
		entries.sort_custom(func(left: Dictionary, right: Dictionary) -> bool:
			return str(left.id) < str(right.id)
		)
		catalog["entries"] = entries
		catalogs[catalog_index] = catalog
		break
	candidate["translations"] = catalogs
	if _save_candidate(candidate):
		translation_input.text = text
		loaded_translation_text = text
		_update_translation_actions()
		if refresh_messages:
			_refresh_messages()
		_set_status(_t("translations.translation_saved"), false)
		return true
	return false


func _build_po_dialogs() -> void:
	export_po_dialog = FileDialog.new()
	export_po_dialog.title = _t("translations.po.export_title")
	export_po_dialog.file_mode = FileDialog.FILE_MODE_SAVE_FILE
	export_po_dialog.access = FileDialog.ACCESS_FILESYSTEM
	export_po_dialog.filters = PackedStringArray(["*.po ; gettext PO catalog"])
	export_po_dialog.use_native_dialog = OS.has_feature("android")
	export_po_dialog.file_selected.connect(_export_po_to)
	add_child(export_po_dialog)

	import_po_dialog = FileDialog.new()
	import_po_dialog.title = _t("translations.po.import_title")
	import_po_dialog.file_mode = FileDialog.FILE_MODE_OPEN_FILE
	import_po_dialog.access = FileDialog.ACCESS_FILESYSTEM
	import_po_dialog.filters = PackedStringArray(["*.po ; gettext PO catalog"])
	import_po_dialog.use_native_dialog = OS.has_feature("android")
	import_po_dialog.file_selected.connect(_import_po_from)
	add_child(import_po_dialog)


func _choose_po_export() -> void:
	if not _commit_pending_translation():
		return
	if selected_language.is_empty():
		_set_status(_t("translations.po.error.no_language"), true)
		return
	export_po_dialog.current_file = "%s-%s.po" % [
		_safe_file_stem(str(project.get("title", "grandleon"))), selected_language,
	]
	export_po_dialog.popup_centered_ratio(0.72)


func _choose_po_import() -> void:
	if not _commit_pending_translation():
		return
	if selected_language.is_empty():
		_set_status(_t("translations.po.error.no_language"), true)
		return
	import_po_dialog.popup_centered_ratio(0.72)


func _export_po_to(path: String) -> bool:
	if not _commit_pending_translation():
		return false
	if selected_language.is_empty():
		_set_status(_t("translations.po.error.no_language"), true)
		return false
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		_set_status(_t("translations.po.error.write"), true)
		return false
	file.store_string(TranslationPO.export_catalog(
		str(project.get("title", "Grandleon")),
		str(project.get("sourceLanguage", "en")),
		selected_language,
		messages,
		_catalog(selected_language)
	))
	file.flush()
	file.close()
	_set_status(_t("translations.po.exported", {"path": path}), false)
	return true


func _import_po_from(path: String) -> bool:
	if not _commit_pending_translation():
		return false
	if selected_language.is_empty():
		_set_status(_t("translations.po.error.no_language"), true)
		return false
	var reader := FileAccess.open(path, FileAccess.READ)
	if reader == null:
		_set_status(_t("translations.po.error.read"), true)
		return false
	var po_text := reader.get_as_text()
	reader.close()
	var imported: Dictionary = TranslationPO.import_catalog(
		po_text, selected_language, messages,
		_catalog(selected_language)
	)
	if not bool(imported.get("ok", false)):
		var error := str(imported.get("error", "invalid"))
		if error == "language_mismatch":
			_set_status(_t("translations.po.error.language_mismatch", {
				"language": str(imported.get("language", "")),
				"selected": selected_language,
			}), true)
		elif error == "placeholder_mismatch":
			_set_status(_t("translations.po.error.placeholder", {
				"id": str(imported.get("id", "")),
			}), true)
		else:
			_set_status(_t("translations.po.error.invalid"), true)
		return false
	var candidate := project.duplicate(true)
	var catalogs: Array = candidate.get("translations", []).duplicate(true)
	var replaced := false
	for catalog_index: int in catalogs.size():
		if (
			catalogs[catalog_index] is Dictionary
			and str(catalogs[catalog_index].get("language", "")) == selected_language
		):
			var catalog: Dictionary = catalogs[catalog_index]
			catalog["entries"] = imported.get("entries", [])
			catalogs[catalog_index] = catalog
			replaced = true
			break
	if not replaced:
		_set_status(_t("translations.po.error.no_language"), true)
		return false
	candidate["translations"] = catalogs
	if not _save_candidate(candidate):
		return false
	# Imported text replaces the saved catalog deliberately. Reload this field
	# before rebuilding the list so the old field is not mistaken for a draft.
	translation_input.text = str(_entry(selected_language, selected_message_id).get("text", ""))
	loaded_translation_text = translation_input.text
	_refresh_messages()
	_set_status(_t("translations.po.imported", {
		"count": int(imported.get("imported", 0)),
		"cleared": int(imported.get("cleared", 0)),
		"ignored": int(imported.get("ignored", 0)),
	}), false)
	return true


func _language_preview_request() -> Dictionary:
	if not _commit_pending_translation():
		return {"ok": false, "error": "pending_translation"}
	if selected_language.is_empty():
		return {"ok": false, "error": "no_language"}
	var campaign := _selected_preview_campaign()
	if campaign.is_empty():
		return {"ok": false, "error": "no_campaign"}
	if compiler == null:
		return {"ok": false, "error": "compiler"}
	var compiled: Dictionary = compiler.compile_source_json(source)
	if not bool(compiled.get("ok", false)):
		return {"ok": false, "error": "compile"}
	var players := 1
	if preview_player_select != null and preview_player_select.selected >= 0:
		players = int(preview_player_select.get_item_metadata(preview_player_select.selected))
	var guidance := CampaignReadiness.guidance(campaign, players, _t)
	if not guidance.is_empty():
		return {"ok": false, "error": "army", "detail": guidance}
	return {
		"ok": true,
		"package": compiled.get("package", PackedByteArray()),
		"campaign": str(campaign.get("id", "")),
		"players": players,
		"language": selected_language,
	}


func _preview_selected_language() -> void:
	var request := _language_preview_request()
	if not bool(request.get("ok", false)):
		var error := str(request.get("error", "compile"))
		if error == "pending_translation":
			return # Keep the actionable save error and the unsaved text visible.
		if error == "army":
			_set_status(str(request.detail), true)
			return
		_set_status(_t("translations.preview.error.%s" % error), true)
		return
	LaunchContext.stage_package(
		request.package,
		str(request.campaign),
		true,
		int(request.players),
		"res://translations_editor.tscn",
		_t("translations.preview.label"),
		str(request.language)
	)
	get_tree().change_scene_to_file("res://main.tscn")


func _safe_file_stem(value: String) -> String:
	var result := ""
	for character: String in value.to_lower():
		if character.to_ascii_buffer()[0] in range(97, 123) or character in "0123456789":
			result += character
		elif not result.ends_with("-"):
			result += "-"
	result = result.trim_prefix("-").trim_suffix("-")
	return result if not result.is_empty() else "grandleon"


func _save_candidate(candidate: Dictionary) -> bool:
	var portable: Dictionary = _integer_numbers(candidate)
	var candidate_source := JSON.stringify(portable, "  ", true) + "\n"
	var checked: Dictionary = compiler.compile_source_json(candidate_source)
	for diagnostic: Dictionary in checked.get("diagnostics", []):
		if str(diagnostic.get("phase", "")) == "source":
			_set_status(_t("translations.error.invalid"), true)
			return false
	var saved: Dictionary = library.save_source(project_id, candidate_source)
	if not bool(saved.get("ok", false)):
		_set_status(_t("translations.error.save"), true)
		return false
	project = portable
	source = candidate_source
	messages = gather_player_strings(project)
	return true


func _catalog(language: String) -> Dictionary:
	for value: Variant in project.get("translations", []):
		if value is Dictionary and str(value.get("language", "")) == language:
			return value
	return {}


func _entry(language: String, message_id: String) -> Dictionary:
	var catalog := _catalog(language)
	for value: Variant in catalog.get("entries", []):
		if value is Dictionary and str(value.get("id", "")) == message_id:
			return value
	return {}


func _message_by_id(message_id: String) -> Dictionary:
	for message: Dictionary in messages:
		if str(message.id) == message_id:
			return message
	return {}


func _language_name(language: String) -> String:
	match language:
		"en": return "English  /  en"
		"es": return "Español  /  es"
		"pt-BR": return "Português (Brasil)  /  pt-BR"
		_: return language


func _integer_numbers(value: Variant) -> Variant:
	if value is Dictionary:
		var dictionary: Dictionary = {}
		for key: Variant in value:
			dictionary[key] = _integer_numbers(value[key])
		return dictionary
	if value is Array:
		var array: Array = []
		for entry: Variant in value:
			array.append(_integer_numbers(entry))
		return array
	if typeof(value) == TYPE_FLOAT and value == floor(value):
		return int(value)
	return value


func _back_to_projects() -> void:
	if not _commit_pending_translation():
		return
	if CreatorContext.guided_workflow:
		get_tree().change_scene_to_file("res://first_battle.tscn")
		return
	CreatorContext.hub_action = ""
	CreatorContext.hub_return_scene = ""
	get_tree().change_scene_to_file("res://creator.tscn")


func _set_status(message: String, failure: bool) -> void:
	status_label.text = message
	status_label.add_theme_color_override("font_color", Color("ff7a83") if failure else Color("72e08f"))
	if failure and not message.strip_edges().is_empty():
		CreatorShell.show_toast(self, message, true)


func _t(message_id: String, values: Dictionary = {}) -> String:
	return Localization.text(message_id, values)


func _label(value: String, size: int, colour: Color) -> Label:
	var label := Label.new()
	label.text = value
	label.add_theme_font_size_override("font_size", size)
	label.add_theme_color_override("font_color", colour)
	return label


func _button(value: String, width: int) -> Button:
	var button := Button.new()
	button.text = value
	button.custom_minimum_size = Vector2(width, 54)
	button.add_theme_font_size_override("font_size", 17)
	return button


func _panel(fill: Color, border: Color) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = fill
	style.border_color = border
	style.set_border_width_all(1)
	style.set_corner_radius_all(16)
	style.set_content_margin_all(18)
	return style


func _fit_mobile_canvas() -> void:
	load("res://scripts/mobile_layout.gd").fit_canvas(self)
	if OS.has_feature("android"):
		load("res://scripts/creator/mobile_creator_layout.gd").install.call_deferred(self)


func _notification(what: int) -> void:
	if what == NOTIFICATION_APPLICATION_PAUSED and OS.has_feature("android") and library != null and not source.is_empty():
		library.save_editor_draft(project_id, source)
	if what == NOTIFICATION_WM_GO_BACK_REQUEST:
		var cancel := InputEventAction.new()
		cancel.action = "ui_cancel"
		cancel.pressed = true
		_unhandled_input(cancel)
